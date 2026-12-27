#include <switch.h>
#include <string.h>

#include <stdbool.h>
#include <stdio.h>

#include "../../platform/switch/fs_storage.h"
#include "../../platform/switch/pctl_adapter.h"
#include "../../platform/switch/time_provider.h"
#include "../../platform/switch/time_client.h"
#include "../../platform/switch/operation_mode.h"
#include "../../platform/switch/usage_stats_adapter.h"
#include "../../platform/install_defaults.h"
#include "../../platform/update_fs.h"
#include "../../common/time/ptc_time.h"
#include "../../common/protocol/atmosphere_version.h"
#include "../../common/version.h"
#include "environment.h"
#include "../sysmodule_core.h"
#include "../ipc_server.h"
#include "../../common/protocol/ipc_protocol.h"
#include "release_manifest.h"
#include "../usage_evidence.h"
#include "../reason_notification.h"
#include "../idle_wait.h"
#include "../handoff_ready.h"
#include "../power_ledger.h"
#include "../../companion/input_owner.h"
#include "../../companion/notification_preferences.h"
#include "../../platform/ultrahand_config.h"
#ifdef PLAYWISE_PCTL_CAPTURE
#include "../pctl_usage_tap.h"
static void capture_tick(PtcSysmodule *sysmodule, const char *stage, bool force)
{
    PtcClockSnapshot now=sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    pctl_usage_tap_tick(stage,(long long)now.unix_seconds,now.day_index,force);
}
#endif

#define PTC_APP_ROOT PLAYWISE_SD_ROOT
/* 500-entry activity compaction uses streaming read_lines (~185 KiB peak);
   288 KiB keeps >100 KiB headroom while reducing System Pool footprint. */
#define PTC_INNER_HEAP_SIZE 0x48000
#define PTC_STARTUP_DELAY_NS 15000000000LL

__attribute__((used)) const char PLAYWISE_EMBEDDED_MANIFEST[] = PLAYWISE_RELEASE_MANIFEST_JSON;

u32 __nx_applet_type = AppletType_None;
u32 __nx_fs_num_sessions = 1;

void __libnx_initheap(void)
{
    static u8 inner_heap[PTC_INNER_HEAP_SIZE];
    extern void *fake_heap_start;
    extern void *fake_heap_end;

    fake_heap_start = inner_heap;
    fake_heap_end = inner_heap + sizeof(inner_heap);
}

void __appInit(void)
{
    Result rc;

    rc = smInitialize();
    if (R_FAILED(rc)) {
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
    }

    rc = fsInitialize();
    if (R_FAILED(rc)) {
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_FS));
    }
    (void)fsdevMountSdmc();

    rc = ptc_switch_time_init();
    if (R_FAILED(rc)) {
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_Time));
    }
}

void __appExit(void)
{
    ptc_switch_operation_mode_exit();
    ptc_switch_time_exit();
    fsdevUnmountAll();
    fsExit();
    smExit();
}

static void append_boot_log(PtcSysmodule *sysmodule, const char *message)
{
    char date[11];
    char event_path[320];
    char log_path[320];
    char line[160];
    PtcClockSnapshot now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    if (now.unix_seconds >= PTC_DAY_INDEX_EPOCH_UNIX && ptc_format_date(now.day_index, date)) {
        snprintf(event_path, sizeof(event_path), PTC_APP_ROOT "/logs/%s/events.jsonl", date);
        snprintf(log_path, sizeof(log_path), PTC_APP_ROOT "/logs/%s/sysmodule.log", date);
    } else {
        snprintf(event_path, sizeof(event_path), PTC_APP_ROOT "/logs/undated/%s/events.jsonl", sysmodule->boot_id);
        snprintf(log_path, sizeof(log_path), PTC_APP_ROOT "/logs/undated/%s/sysmodule.log", sysmodule->boot_id);
    }
    snprintf(line, sizeof(line), "{\"ts\":%lld,\"event\":\"boot\",\"message\":\"%s\"}", (long long)now.unix_seconds, message);
    (void)sysmodule->storage->vtable->append_line(sysmodule->storage, event_path, line);
    (void)sysmodule->storage->vtable->append_line(sysmodule->storage, log_path, message);
}

static void ensure_credentials(PtcStorage *storage)
{
    static const char HEX[] = "0123456789abcdef";
    uint8_t secret[32];
    char secret_hex[65];
    char json[128];
    size_t i;
    if (storage->vtable->exists(storage, PTC_APP_ROOT "/credentials.json")) return;
    randomGet(secret, sizeof(secret));
    for (i = 0; i < sizeof(secret); ++i) {
        secret_hex[i * 2] = HEX[secret[i] >> 4];
        secret_hex[i * 2 + 1] = HEX[secret[i] & 0x0f];
    }
    secret_hex[64] = '\0';
    snprintf(json, sizeof(json), "{\"version\":1,\"grant_secret\":\"%s\"}\n", secret_hex);
    (void)storage->vtable->write_text_atomic(storage, PTC_APP_ROOT "/credentials.json", json);
}

static bool handoff_json_string(const char *text, const char *key, char *out, size_t out_size)
{
    char pattern[64];
    const char *pos;
    const char *end;
    size_t length;
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    pos = strstr(text, pattern);
    if (!pos || !(pos = strchr(pos, ':'))) return false;
    while (*++pos == ' ' || *pos == '\t') {}
    if (*pos++ != '"' || !(end = strchr(pos, '"'))) return false;
    length = (size_t)(end - pos);
    if (length == 0 || length >= out_size) return false;
    memcpy(out, pos, length);
    out[length] = '\0';
    return true;
}

static void write_runtime_ready(PtcSysmodule *sysmodule, bool ipc_available)
{
    uint64_t pid = 0;
    char path[320];
    char json[1024];
    (void)svcGetProcessId(&pid, CUR_PROCESS_HANDLE);
    snprintf(path, sizeof(path), PTC_APP_ROOT "/handover/runtime-ready.json");
    snprintf(json, sizeof(json),
        "{\"version\":1,\"handover_version\":1,\"profile\":\"%s\",\"title_id\":\"%s\",\"pid\":%llu,"
        "\"boot_id\":\"%s\",\"release_id\":\"%s\",\"ipc_version\":%u,\"ipc_available\":%s}\n",
        PLAYWISE_PROFILE_NAME, PLAYWISE_TITLE_ID, (unsigned long long)pid, sysmodule->boot_id,
        PLAYWISE_BUILD_RELEASE_ID, (unsigned int)PTC_IPC_INTERFACE_VERSION, ipc_available ? "true" : "false");
    if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, json)) return;
#ifndef PLAYWISE_DEVICE_LAB
    char observed[sizeof(json)];
    if (sysmodule->storage->vtable->read_text(sysmodule->storage, path, observed, sizeof(observed)) &&
        strcmp(json, observed) == 0) {
        sysmodule->overlay_input_cleanup_pending = true;
    }
#endif
}

static bool handoff_tick(PtcSysmodule *sysmodule, PtcIpcServer *ipc_server,
    bool ipc_available, unsigned int *quiesce_ticks)
{
    static bool ready_write_retry;
    char intent_path[320];
    char ack_path[320];
    char recovery_path[320];
    char boot_flag_path[320];
    char text[768];
    char transaction_id[64];
    char action[24];
    uint64_t source_pid = 0;
    snprintf(intent_path, sizeof(intent_path), PTC_APP_ROOT "/handover/intent.json");
    snprintf(ack_path, sizeof(ack_path), PTC_APP_ROOT "/handover/ready.json");
    snprintf(recovery_path, sizeof(recovery_path), PTC_APP_ROOT "/recovery/active/meta.json");
    snprintf(boot_flag_path, sizeof(boot_flag_path),
        "sdmc:/atmosphere/contents/%s/flags/boot2.flag", PLAYWISE_TITLE_ID);
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, intent_path, text, sizeof(text)) ||
        !handoff_json_string(text, "transaction_id", transaction_id, sizeof(transaction_id)) ||
        !handoff_json_string(text, "action", action, sizeof(action)) || strcmp(action, "quiesce") != 0) {
        *quiesce_ticks = 0;
        sysmodule->quiescing = false;
        if (ipc_available) ipc_server->accepting = true;
        return false;
    }
    if (ipc_available) ipc_server->accepting = false;
    if (sysmodule->storage->vtable->exists(sysmodule->storage, recovery_path)) return false;
    /* Coalesced usage samples must reach state.json before autonomous writes
       freeze. A failed flush leaves the handoff unacknowledged for a retry. */
    if (!sysmodule->quiescing && !ptc_sysmodule_flush_state(sysmodule)) return false;
#ifndef PLAYWISE_DEVICE_LAB
    /* A damaged statistics file must not prevent a controlled handoff. */
    if (!sysmodule->quiescing) {
        (void)ptc_sysmodule_flush_summary(sysmodule);
        (void)ptc_sysmodule_flush_timeline(sysmodule);
    }
#endif
    /* The current serial transaction has finished. Freeze both SD consumption
       and autonomous writes until this handoff exits or its intent is removed. */
    sysmodule->quiescing = true;
    (void)svcGetProcessId(&source_pid, CUR_PROCESS_HANDLE);
    snprintf(text, sizeof(text),
        "{\"version\":1,\"handover_version\":1,\"transaction_id\":\"%s\",\"status\":\"ready\","
        "\"title_id\":\"%s\",\"profile\":\"%s\",\"boot_id\":\"%s\","
        "\"release_id\":\"%s\",\"source_pid\":%llu}\n",
        transaction_id, PLAYWISE_TITLE_ID, PLAYWISE_PROFILE_NAME, sysmodule->boot_id,
        PLAYWISE_BUILD_RELEASE_ID, (unsigned long long)source_pid);
    (void)ptc_handoff_ready_write(sysmodule->storage, ack_path, text, &ready_write_retry);
    if (!sysmodule->storage->vtable->exists(sysmodule->storage, boot_flag_path)) {
        (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, intent_path);
        (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, ack_path);
        return true;
    }
    if (++*quiesce_ticks >= 120U) {
        /* A launcher that vanished before committing the flag journal must not
           leave the source permanently unavailable. */
        (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, intent_path);
        (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, ack_path);
        *quiesce_ticks = 0;
        sysmodule->quiescing = false;
        if (ipc_available) ipc_server->accepting = true;
    }
    return false;
}

int main(int argc, char **argv)
{
    /* Process-lifetime singletons kept in .bss, not on the stack: PtcIpcServer is
       ~36 KiB (result_cache[4] of 8 KiB each) and PtcSysmodule ~28 KiB, which left
       too little of the main thread stack for the retention and request paths. */
    static PtcFsStorage fs;
    static PtcSwitchPctl pctl;
    static PtcSwitchTimeProvider time_provider;
    static PtcSwitchUsageStats usage_stats;
    static PtcSysmodule sysmodule;
#ifndef PLAYWISE_DEVICE_LAB
    static PtcUsageEvidence usage_evidence;
    static PtcReasonNotification reason_notification;
    static PtcInputOwnerReader reason_owner;
    static PtcReasonPreferences reason_preferences;
    static char reason_config[sizeof(reason_preferences.parsed_config)];
    static PtcPowerLedger power_ledger;
    static char power_ledger_text[3072];
    uint64_t reason_config_ns = 0;
#endif
    static PtcIpcServer ipc_server;
    PtcStorage *storage;
    bool ipc_available;
    int recovered;
    char boot_id[24];
    unsigned int quiesce_ticks = 0;
    bool exit_for_handoff = false;
    (void)argc;
    (void)argv;

    svcSleepThread(PTC_STARTUP_DELAY_NS);

    ptc_fs_storage_init(&fs);
    ptc_switch_pctl_init(&pctl);
    ptc_switch_time_provider_init(&time_provider);
    ptc_switch_usage_stats_init(&usage_stats);
    storage = ptc_fs_storage_as_storage(&fs);
#ifndef PLAYWISE_DEVICE_LAB
    /* A partial multi-file update must not bootstrap defaults or write PCTL. */
    if (ptc_update_fs_busy(storage, PTC_APP_ROOT, true)) {
        (void)storage->vtable->write_text_atomic(storage, PTC_APP_ROOT "/updates/startup-blocked.json",
            "{\"version\":1,\"reason\":\"incomplete_online_update\"}\n");
        return 0;
    }
#endif
#ifndef PLAYWISE_DEVICE_LAB
    /* Package defaults live outside mutable paths so an archive overlay cannot
       replace user data. Do not start the control loop until missing live data
       has been materialized successfully. */
    while (!ptc_install_materialize_defaults(storage, PTC_APP_ROOT)) {
        svcSleepThread(1000000000LL);
    }
#endif
    ensure_credentials(storage);
    (void)ptc_switch_write_environment(storage, PTC_APP_ROOT "/environment.json");
    ptc_sysmodule_init(
        &sysmodule,
        PTC_APP_ROOT,
        storage,
        ptc_switch_pctl_as_pctl(&pctl),
        ptc_switch_time_provider_as_provider(&time_provider));
    snprintf(boot_id, sizeof(boot_id), "%016llx", (unsigned long long)randomGet64());
    ptc_sysmodule_set_boot_id(&sysmodule, boot_id);
#ifndef PLAYWISE_DEVICE_LAB
    /* 用量采样合并落盘：电视模式策略每秒采样一次，逐秒原子重写 state.json 会让
       SD 卡持续处于写入状态。用量增长按 30 秒、仅采样时间前进按 60 秒合并。任何控制相关
       变化、恢复事务开始、交接静默与退出仍立即落盘。Device Lab 保持逐次写入。 */
    sysmodule.state_persist_interval_s = 30;
    sysmodule.timestamp_persist_interval_s = 60;
    sysmodule.coalesce_summary = true;
#endif
#ifndef PLAYWISE_DEVICE_LAB
    ptc_reason_notification_init(&reason_notification, storage, PTC_APP_ROOT,
        PLAYWISE_BUILD_RELEASE_ID, boot_id);
    {
        bool boot_notify_enabled = false;
        bool boot_preload_enabled = false;
        bool cfg_ok = storage->vtable->read_text(storage, PTC_APP_ROOT "/config.json",
            reason_config, sizeof(reason_config));
        (void)ptc_reason_notification_preferences_ex(cfg_ok ? reason_config : NULL,
            &boot_notify_enabled, &boot_preload_enabled, NULL);
        ptc_overlay_env_boot_reconcile(storage, PTC_APP_ROOT,
            boot_notify_enabled, boot_preload_enabled, NULL);
    }
    ptc_input_owner_reader_init(&reason_owner, storage, PTC_APP_ROOT, PLAYWISE_BUILD_RELEASE_ID);
    (void)ptc_usage_evidence_init(&usage_evidence, storage, PTC_APP_ROOT, boot_id,
        PLAYWISE_BUILD_COMMIT, PLAYWISE_BUILD_RELEASE_ID, armTicksToNs(armGetSystemTick()),
        ptc_switch_pctl_read_evidence, &pctl);
    ptc_usage_evidence_set_append_diagnostics(&usage_evidence,
        ptc_fs_storage_append_diagnostics, &fs);
    ptc_usage_evidence_tick(&usage_evidence, armTicksToNs(armGetSystemTick()));
#endif
#ifdef PLAYWISE_PCTL_CAPTURE
    pctl_usage_tap_init(boot_id);
    capture_tick(&sysmodule,"before_standard_bootstrap",true);
#endif

    (void)ptc_sysmodule_rollover_legacy_logs(&sysmodule);
    append_boot_log(&sysmodule, "playwise sysmodule started");
    (void)ptc_sysmodule_bootstrap_setup(&sysmodule);
    recovered = ptc_sysmodule_recover_processing(&sysmodule);
    if (recovered > 0) {
        append_boot_log(&sysmodule, "recovered processing requests");
    }
    (void)ptc_sysmodule_cleanup(&sysmodule);
    PtcOperationModeProvider operation_mode_provider;
    ptc_switch_operation_mode_init(&operation_mode_provider);
    sysmodule.operation_mode_provider = &operation_mode_provider;
    (void)ptc_sysmodule_scheduler_tick(&sysmodule, false);
    uint64_t last_full_tick = armGetSystemTick();
    bool resume_tick = false;
    ipc_available = ptc_ipc_server_start(&ipc_server, &sysmodule);
#ifndef PLAYWISE_DEVICE_LAB
    if (ipc_available) {
        reason_notification.wake = ptc_ipc_server_signal_reason;
        reason_notification.wake_ctx = &ipc_server;
        reason_notification.read_ready = ptc_ipc_server_read_reason_ready;
        reason_notification.read_ready_ctx = &ipc_server;
    }
#endif
    if (!ipc_available) append_boot_log(&sysmodule, PLAYWISE_IPC_SERVICE " unavailable; using file transport only");
    write_runtime_ready(&sysmodule, ipc_available);
#ifdef PLAYWISE_PCTL_CAPTURE
    capture_tick(&sysmodule,"after_standard_bootstrap",true);
#endif

    while (!exit_for_handoff) {
        bool notified;
        bool wake_recheck = false;
        bool due;
        uint64_t elapsed_ms;
        uint32_t wait_ms;
#ifndef PLAYWISE_DEVICE_LAB
        PtcReasonObservation reason_sample;
        bool reason_stopping;
#endif
        wait_ms = ptc_sysmodule_next_wait_ms(&sysmodule);
        bool fast_poll = sysmodule.quiescing;
#if defined(PLAYWISE_DEVICE_LAB) || defined(PLAYWISE_PCTL_CAPTURE)
        fast_poll = true;
#else
        /* 仅开启原因通知不再强制 250ms：受限观察由完整轮次产生并在同一轮次处理，
           只有待撤回、待确认或尚未处理完的受限变化才需要快速轮询。 */
        fast_poll = fast_poll || usage_evidence.active ||
            ptc_reason_notification_busy(&reason_notification);
#endif
        wait_ms = ptc_sysmodule_idle_wait_ms(wait_ms, fast_poll);
        notified = ipc_available ? ptc_ipc_server_wait(&ipc_server, wait_ms) : false;
        if (!ipc_available) svcSleepThread((int64_t)wait_ms * 1000000LL);
        if (ipc_available) ptc_ipc_server_lock_storage(&ipc_server);
#ifndef PLAYWISE_DEVICE_LAB
        wake_recheck = ipc_available && ptc_ipc_server_take_reason_wake_recheck(&ipc_server);
#endif
        elapsed_ms = armTicksToNs(armGetSystemTick() - last_full_tick) / 1000000ULL;
        if (elapsed_ms > UINT32_MAX) elapsed_ms = UINT32_MAX;
        /* 无通知时先做一次轻量到期探测：队列为空、标志与分钟未变、
           未到护眼或 setup 宽限期限、也未到扫描退避间隔时，完整轮次不会产生
           任何可观察动作，跳过它即可避免反复重读规则/日历与身份文件。
           交接取消后立即补一次完整轮次，恢复节奏与原来一致。 */
        due = notified || wake_recheck || resume_tick || ptc_sysmodule_tick_due(&sysmodule, (uint32_t)elapsed_ms);
        if (due) {
            (void)ptc_sysmodule_scheduler_tick(&sysmodule, notified || wake_recheck);
            last_full_tick = armGetSystemTick();
            resume_tick = false;
        }
#ifndef PLAYWISE_DEVICE_LAB
        ptc_usage_evidence_tick(&usage_evidence, armTicksToNs(armGetSystemTick()));
#endif
#ifdef PLAYWISE_PCTL_CAPTURE
        capture_tick(&sysmodule,"standard_running",false);
#endif
        {
            bool was_quiescing = sysmodule.quiescing;
            exit_for_handoff = handoff_tick(&sysmodule, &ipc_server, ipc_available, &quiesce_ticks);
            if (was_quiescing && !sysmodule.quiescing) resume_tick = true;
        }
#ifndef PLAYWISE_DEVICE_LAB
        reason_sample = sysmodule.reason_observation;
        reason_stopping = exit_for_handoff || sysmodule.quiescing;
#endif
        if (ipc_available) ptc_ipc_server_unlock_storage(&ipc_server);
        if (ipc_available) ptc_ipc_server_signal_completed(&ipc_server);
#ifndef PLAYWISE_DEVICE_LAB
        /* Dedicated paths only, outside the control transaction/storage lock.
           Run even when the full scheduler tick was skipped: detail ACK and
           expiry retain their 250ms polling opportunity without a PCTL read.
           Slow SD can still delay this serial loop. */
        uint64_t reason_ns = armTicksToNs(armGetSystemTick());
        if (notified || reason_ns >= reason_config_ns) {
            /* Only a full read in this iteration can replace a preference refresh. */
            bool read_ok = due && sysmodule.config_read_in_tick && sysmodule.config_cache_valid;
            if (read_ok) snprintf(reason_config, sizeof(reason_config), "%s", sysmodule.config_cache_text);
            else read_ok = storage->vtable->read_text(storage, PTC_APP_ROOT "/config.json",
                reason_config, sizeof(reason_config));
            ptc_reason_preferences_update(&reason_preferences, read_ok ? reason_config : NULL);
            /* Presentation preferences may lag five seconds after an external SD
               edit; IPC notification still forces a fresh read immediately. */
            reason_config_ns = reason_ns + 5000000000ULL;
        }
        PtcClockSnapshot reason_clock = time_provider.provider.vtable->now(&time_provider.provider);
        bool reason_suppressed = reason_preferences.enabled && !reason_stopping &&
            reason_sample.reliable && reason_sample.restricted &&
            ptc_input_owner_suppress_notification(&reason_owner, reason_ns);
        if (wake_recheck && reason_preferences.enabled && !reason_stopping)
            ptc_reason_notification_request_wake_recheck(&reason_notification);
        ptc_reason_notification_tick(&reason_notification, &reason_sample, reason_ns / 1000000,
            reason_clock.unix_seconds, reason_preferences.enabled, reason_suppressed, reason_stopping,
            reason_preferences.language);
        uint64_t reason_io_ms = (armTicksToNs(armGetSystemTick()) - reason_ns) / 1000000;
        if (reason_io_ms > reason_notification.io_max_ms) reason_notification.io_max_ms = reason_io_ms;
        /* 冻结账本复用本轮已取得的单调与墙钟读数，不增加任何周期 I/O。写出只在
           出现过冻结且主机已连续运行两分钟之后进行一次，交接静默期间不写。 */
        ptc_power_ledger_observe(&power_ledger, reason_ns, reason_clock.unix_seconds, wait_ms, due);
        if (!reason_stopping && ptc_power_ledger_due(&power_ledger)) {
            if (ptc_power_ledger_format(&power_ledger, PLAYWISE_BUILD_RELEASE_ID, boot_id,
                    reason_clock.unix_seconds, power_ledger_text, sizeof(power_ledger_text)) &&
                storage->vtable->write_text_atomic(storage, PTC_APP_ROOT "/support/power-ledger.json",
                    power_ledger_text)) ptc_power_ledger_saved(&power_ledger);
            else ptc_power_ledger_failed(&power_ledger);
        }
#endif
    }

    /* Nothing may stay only in memory once the control loop has ended. */
    if (ipc_available) ptc_ipc_server_lock_storage(&ipc_server);
    (void)ptc_sysmodule_flush_state(&sysmodule);
#ifndef PLAYWISE_DEVICE_LAB
    (void)ptc_sysmodule_flush_summary(&sysmodule);
    (void)ptc_sysmodule_flush_timeline(&sysmodule);
#endif
    if (ipc_available) ptc_ipc_server_unlock_storage(&ipc_server);
#ifndef PLAYWISE_DEVICE_LAB
    ptc_usage_evidence_stop(&usage_evidence, "process_handoff");
#endif
    if (ipc_available) ptc_ipc_server_stop(&ipc_server);
    ptc_switch_pctl_exit(&pctl);
    return 0;
}
