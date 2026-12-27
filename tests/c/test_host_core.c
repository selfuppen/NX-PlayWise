#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../third_party/cjson/cJSON.h"
#include <sys/stat.h>

#include "../../common/version.h"
#include "../../common/crypto/sha256.h"
#include "../../common/protocol/request_schema.h"
#include "../../common/protocol/remote_auth.h"
#include "../../common/protocol/activity_history.h"
#include "../../common/protocol/redemption_history.h"
#include "../../common/protocol/result_builder.h"
#include "../../common/protocol/ipc_protocol.h"
#include "../../common/support/support_export.h"
#include "../../common/security/credential_policy.h"
#include "../../third_party/qrcodegen/qrcodegen.h"
#include "../../common/time/ptc_time.h"
#include "../../common/rules/holiday_calendar.h"
#include "../../common/usage/daily_summary.h"
#include "../../common/usage/usage_timeline.h"
#include "../../common/token/token_v1.h"
#include "../../common/token/token_v2.h"
#include "../../common/token/passcode.h"
#include "../../companion/auth.h"
#include "../../companion/album_restriction.h"
#include "../../companion/file_protocol.h"
#include "../../companion/hot_reload_guard.h"
#include "../../companion/request_client.h"
#include "../../companion/transport_client.h"
#include "../../companion/result_summary.h"
#include "../../companion/policy_status.h"
#include "../../companion/ui_status_trace.h"
#include "../../companion/pin_stick_input.h"
#include "../../companion/overlay/bridge.h"
#include "../../companion/overlay/input_model.h"
#include "../../companion/overlay/layout.h"
#include "../../platform/host/fake_time.h"
#include "../../platform/host/mem_storage.h"
#include "../../platform/host/pctl_stub.h"
#include "../../platform/install_defaults.h"
#include "../../platform/calendar_store.h"
#include "../../platform/switch/play_timer_settings_layout.h"
#include "../../platform/switch/usage_stats_adapter.h"
#include "../../sysmodule/sysmodule_core.h"
#include "../../sysmodule/sysmodule_internal.h"
bool save_activity_history(PtcSysmodule *sysmodule, const PtcActivityHistoryRecord *record);

static int failures;
int ptc_test_control_safety(void);

static void check_true(bool value, const char *label)
{
    if (!value) {
        fprintf(stderr, "FAIL: %s\n", label);
        ++failures;
    }
}

static void check_int(long actual, long expected, const char *label)
{
    if (actual != expected) {
        fprintf(stderr, "FAIL: %s expected %ld got %ld\n", label, expected, actual);
        ++failures;
    }
}

static int count_lines(const char *text)
{
    int count = 0;
    while (text && *text) {
        if (*text++ == '\n') ++count;
    }
    return count;
}

static bool write_host_file(const char *path, const char *text)
{
    FILE *file = fopen(path, "wb");
    size_t length = text ? strlen(text) : 0;
    bool ok;
    if (!file) return false;
    ok = length == 0 || fwrite(text, 1, length, file) == length;
    if (fclose(file) != 0) ok = false;
    return ok;
}

static bool host_file_exists(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0;
}

static void clear_hot_reload_fixture(void)
{
    (void)remove("build/test-hot-reload-guard/boot2.flag");
    (void)remove("build/test-hot-reload-guard/boot2.flag.backup");
    (void)remove("build/test-hot-reload-guard/reload.json");
    (void)remove("build/test-hot-reload-guard/reload.json.tmp");
}

static void test_hot_reload_guard(void)
{
    static const PtcHotReloadPaths paths = {
        "build/test-hot-reload-guard/boot2.flag",
        "build/test-hot-reload-guard/boot2.flag.backup",
        "build/test-hot-reload-guard/reload.json",
        NULL, NULL,
    };
    static const char *const phases[] = {
        "prepared", "boot_disabled", "boot_restored", "target_launched"
    };
    PtcHotReloadIdentity identity;
    PtcHotReloadJournal journal;
    PtcHotReloadJournal parsed;
    PtcHotReloadPaths temporary_paths = paths;
    size_t index;

    (void)mkdir("build", 0777);
    (void)mkdir("build/test-hot-reload-guard", 0777);
    clear_hot_reload_fixture();
    check_true(ptc_hot_reload_parse_identity(
        "{\"profile\":\"release\",\"release_id\":\"new-build\",\"boot_id\":\"boot-new\","
        "\"pid\":42,\"ipc_version\":2}", &identity),
        "hot reload parses a complete runtime identity");
    check_true(ptc_hot_reload_identity_matches(&identity, 42, "release", "new-build"),
        "hot reload identity binds PID, profile, release and boot ID");
    check_true(!ptc_hot_reload_identity_matches(&identity, 41, "release", "new-build") &&
        !ptc_hot_reload_identity_matches(&identity, 42, "device-lab", "new-build") &&
        !ptc_hot_reload_identity_matches(&identity, 42, "release", "other-build"),
        "hot reload rejects mismatched target identity");
    check_true(!ptc_hot_reload_parse_identity(
        "{\"profile\":\"release\",\"release_id\":\"new-build\",\"pid\":42,\"ipc_version\":2}",
        &identity), "hot reload rejects an identity without a new boot ID");

    memset(&journal, 0, sizeof(journal));
    snprintf(journal.transaction_id, sizeof(journal.transaction_id), "reload-1");
    snprintf(journal.source_release_id, sizeof(journal.source_release_id), "old-build");
    snprintf(journal.target_release_id, sizeof(journal.target_release_id), "new-build");
    snprintf(journal.phase, sizeof(journal.phase), "prepared");
    journal.source_pid = 41;
    check_true(write_host_file(paths.boot_flag, ""), "seed empty standard boot flag");
    check_true(ptc_hot_reload_write_journal(&paths, &journal),
        "persist reload intent before touching the boot flag");
    check_int(ptc_hot_reload_disable_boot(&paths, &journal), PTC_HOT_RELOAD_FLAG_OK,
        "hot reload atomically disables the standard boot flag");
    check_true(!host_file_exists(paths.boot_flag) && host_file_exists(paths.boot_flag_backup),
        "disabled boot flag path remains absent while backup owns the original name");
    check_true(ptc_hot_reload_read_journal(&paths, &parsed) &&
        strcmp(parsed.phase, "boot_disabled") == 0,
        "boot disable phase is durable");
    check_int(ptc_hot_reload_restore_boot(&paths, &parsed), PTC_HOT_RELOAD_FLAG_OK,
        "hot reload restores the original empty boot flag");
    check_true(ptc_hot_reload_finish_journal(&paths), "completed reload journal is removable");

    clear_hot_reload_fixture();
    check_true(write_host_file(paths.boot_flag, "") && write_host_file(paths.boot_flag_backup, ""),
        "seed conflicting flag and backup");
    check_int(ptc_hot_reload_restore_boot(&paths, &journal), PTC_HOT_RELOAD_FLAG_CONFLICT,
        "flag and backup conflict is never overwritten");
    clear_hot_reload_fixture();
    check_true(write_host_file(paths.boot_flag, "not-empty"), "seed non-empty boot flag");
    check_int(ptc_hot_reload_disable_boot(&paths, &journal), PTC_HOT_RELOAD_FLAG_CONFLICT,
        "non-empty boot flag cannot be claimed by hot reload");

    clear_hot_reload_fixture();
    check_true(write_host_file(paths.journal, "{\"version\":1,\"phase\":\"unknown\"}\n"),
        "seed malformed reload journal");
    check_true(!ptc_hot_reload_read_journal(&paths, &parsed),
        "malformed reload journal is never treated as recoverable");

    clear_hot_reload_fixture();
    for (index = 0; index < sizeof(phases) / sizeof(phases[0]); ++index) {
        snprintf(journal.phase, sizeof(journal.phase), "%s", phases[index]);
        check_true(ptc_hot_reload_write_journal(&paths, &journal), "write each reload recovery phase");
        check_true(ptc_hot_reload_read_journal(&paths, &parsed) &&
            strcmp(parsed.phase, phases[index]) == 0,
            "read each reload recovery phase");
    }
    check_true(rename(paths.journal, "build/test-hot-reload-guard/reload.json.tmp") == 0,
        "simulate interruption before journal rename");
    check_true(ptc_hot_reload_read_journal(&paths, &parsed) &&
        strcmp(parsed.transaction_id, "reload-1") == 0,
        "valid temporary journal is promoted during recovery");

    snprintf(journal.transaction_id, sizeof(journal.transaction_id), "reload-current");
    snprintf(journal.phase, sizeof(journal.phase), "prepared");
    check_true(ptc_hot_reload_write_journal(&paths, &journal), "seed current reload journal");
    temporary_paths.journal = "build/test-hot-reload-guard/reload.json.tmp";
    snprintf(journal.transaction_id, sizeof(journal.transaction_id), "reload-conflict");
    check_true(ptc_hot_reload_write_journal(&temporary_paths, &journal), "seed contradictory temporary journal");
    check_true(!ptc_hot_reload_read_journal(&paths, &parsed),
        "contradictory journals require manual recovery");

    clear_hot_reload_fixture();
    check_true(write_host_file(paths.boot_flag_backup, ""), "seed unknown backup without journal");
    check_true(!ptc_hot_reload_read_journal(&paths, &parsed),
        "unknown backup has no trusted transaction identity");
    clear_hot_reload_fixture();
    (void)remove("build/test-hot-reload-guard");
}


static void test_capture_restart_guard(void)
{
    const char *config = "{\"schema_version\":1,\"run_id\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\",\"commit\":\"cccccccccccccccccccccccccccccccccccccccc\",\"release_id\":\"same-build\",\"duration_s\":900}";
    const char *request = "{\"schema_version\":1,\"purpose\":\"usage_evidence\",\"request_id\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",\"source_boot_id\":\"dddddddddddddddd\",\"release_id\":\"same-build\",\"run_id\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\",\"config_sha256\":\"57c2e610d3935e0d9ae0074f8185594502a8b056423dfa577f8383054796ec35\"}";
    const char *commit = "cccccccccccccccccccccccccccccccccccccccc";
    const char *boot = "dddddddddddddddd";
    PtcCaptureRestartBinding binding;
    check_true(ptc_hot_reload_capture_request(request, config, commit, "same-build", boot, &binding),
        "explicit capture restart binds config bytes, run, release and source boot");
    const char *keys[] = {"purpose", "source_boot_id", "release_id", "run_id", "config_sha256", "request_id"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        cJSON *root = cJSON_Parse(request);
        cJSON_ReplaceItemInObjectCaseSensitive(root, keys[i], cJSON_CreateString("changed"));
        char *changed = cJSON_PrintUnformatted(root);
        check_true(!ptc_hot_reload_capture_request(changed, config, commit, "same-build", boot, &binding),
            "capture restart rejects a changed purpose or identity field");
        cJSON_free(changed); cJSON_Delete(root);
    }
    char changed[1024];
    snprintf(changed, sizeof(changed), "%s ", config);
    check_true(!ptc_hot_reload_capture_request(request, changed, commit, "same-build", boot, &binding),
        "semantically equal config with different bytes rejects the prepared hash");
    snprintf(changed, sizeof(changed), "{\"purpose\":\"usage_evidence\",%s", request + 1);
    check_true(!ptc_hot_reload_capture_request(changed, config, commit, "same-build", boot, &binding),
        "duplicate purpose is not an authorization");
    check_true(!ptc_hot_reload_capture_request(request, config, commit, "same-build", "eeeeeeeeeeeeeeee", &binding),
        "capture request cannot restart another source boot");
    check_true(ptc_hot_reload_capture_request(request, config, commit, "same-build", boot, &binding), "restore valid binding");
    PtcHotReloadJournal journal = {0}, parsed;
    PtcHotReloadPaths paths = {NULL, NULL, "build/test-capture-restart-journal.json", NULL, NULL};
    (void)remove(paths.journal); (void)remove("build/test-capture-restart-journal.json.tmp");
    snprintf(journal.transaction_id, sizeof(journal.transaction_id), "capture-transaction");
    snprintf(journal.phase, sizeof(journal.phase), "prepared");
    snprintf(journal.source_release_id, sizeof(journal.source_release_id), "same-build");
    snprintf(journal.target_release_id, sizeof(journal.target_release_id), "same-build");
    snprintf(journal.source_boot_id, sizeof(journal.source_boot_id), "%s", boot);
    journal.source_pid = 41; journal.capture = binding;
    check_true(ptc_hot_reload_write_journal(&paths, &journal) && ptc_hot_reload_read_journal(&paths, &parsed) &&
        ptc_hot_reload_capture_binding_equal(&parsed.capture, &binding), "same-candidate recovery retains the capture purpose binding");
    PtcHotReloadPaths pending = paths;
    pending.journal = "build/test-capture-restart-journal.json.tmp";
    journal.capture.config_sha256[0] = journal.capture.config_sha256[0] == '0' ? '1' : '0';
    check_true(ptc_hot_reload_write_journal(&pending, &journal), "seed contradictory capture generation");
    check_true(!ptc_hot_reload_read_journal(&paths, &parsed), "recovery refuses a changed config binding across journal generations");
    (void)remove(paths.journal); (void)remove(pending.journal);
    memset(&journal.capture, 0, sizeof(journal.capture));
    check_true(ptc_hot_reload_write_journal(&paths, &journal) && !ptc_hot_reload_read_journal(&paths, &parsed),
        "same-candidate journal without capture purpose is not recoverable authorization");
    (void)remove(paths.journal);
}

typedef struct {
    int failures;
    unsigned int calls;
    unsigned int waits;
    uint32_t commit_result;
} ReloadFault;

static int reload_fault_remove(void *ctx, const char *path)
{
    ReloadFault *fault = ctx;
    ++fault->calls;
    if (fault->failures != 0) {
        if (fault->failures > 0) --fault->failures;
        errno = EBUSY;
        return -1;
    }
    return remove(path);
}

static uint32_t reload_fault_commit(void *ctx)
{
    return ((ReloadFault *)ctx)->commit_result;
}

static void reload_fault_wait(void *ctx, unsigned int milliseconds)
{
    ReloadFault *fault = ctx;
    check_int(milliseconds, 10, "sharing retry uses a bounded ten millisecond interval");
    ++fault->waits;
}

static void test_hot_reload_io(void)
{
    ReloadFault fault = {0};
    const PtcHotReloadIo io = {&fault, reload_fault_remove, NULL, reload_fault_commit, reload_fault_wait};
    PtcHotReloadIoError error;
    PtcHotReloadPaths paths = {NULL, NULL, "build/test-hot-reload-io.json", &io, &error};
    PtcHotReloadJournal journal = {0}, recovered;
    (void)remove(paths.journal);
    (void)remove("build/test-hot-reload-io.json.tmp");
    snprintf(journal.transaction_id, sizeof(journal.transaction_id), "io-case");
    snprintf(journal.phase, sizeof(journal.phase), "prepared");
    snprintf(journal.source_release_id, sizeof(journal.source_release_id), "old");
    snprintf(journal.target_release_id, sizeof(journal.target_release_id), "new");
    journal.source_pid = 41;
    check_true(ptc_hot_reload_write_journal(&paths, &journal), "seed journal for injected sharing errors");
    fault.failures = 2;
    snprintf(journal.phase, sizeof(journal.phase), "boot_disabled");
    check_true(ptc_hot_reload_write_journal(&paths, &journal), "transient reader sharing failure recovers");
    check_int(fault.waits, 2, "only failed mutations are retried");
    check_int(error.retries, 2, "successful recovery retains retry evidence");
    fault.failures = -1;
    unsigned int previous_calls = fault.calls;
    snprintf(journal.phase, sizeof(journal.phase), "boot_restored");
    check_true(!ptc_hot_reload_write_journal(&paths, &journal), "persistent reader cannot block indefinitely");
    check_int(fault.calls - previous_calls, 51, "persistent sharing failure has a finite attempt limit");
    check_int(error.system_errno, EBUSY, "native sharing errno is retained");
    check_true(host_file_exists(paths.journal) && host_file_exists("build/test-hot-reload-io.json.tmp"),
        "old and complete pending journals survive a failed replacement");
    fault.failures = 0;
    check_true(ptc_hot_reload_read_journal(&paths, &recovered) && strcmp(recovered.phase, "boot_restored") == 0,
        "reopening promotes the same owned interrupted transaction");
    fault.commit_result = 7;
    check_true(!ptc_hot_reload_write_journal(&paths, &journal), "failed commit cannot report durable success");
    check_int(error.result, 7, "native commit Result is retained");
    fault.commit_result = 0;
    check_true(ptc_hot_reload_read_journal(&paths, &recovered), "commit failure leaves a recoverable pending generation");
    paths.boot_flag = "build/test-hot-reload-io.flag";
    paths.boot_flag_backup = "build/test-hot-reload-io.flag.backup";
    (void)remove(paths.boot_flag);
    (void)remove(paths.boot_flag_backup);
    snprintf(journal.phase, sizeof(journal.phase), "prepared");
    check_true(ptc_hot_reload_write_journal(&paths, &journal), "seed flag transaction before commit failure");
    check_true(write_host_file(paths.boot_flag, ""), "seed original empty flag");
    fault.commit_result = 7;
    check_int(ptc_hot_reload_disable_boot(&paths, &journal), PTC_HOT_RELOAD_FLAG_IO_ERROR,
        "commit failure after flag rename is not reported as success");
    check_true(host_file_exists(paths.boot_flag_backup) && !host_file_exists(paths.boot_flag),
        "post-rename commit failure retains the original flag for recovery");
    fault.commit_result = 0;
    check_true(ptc_hot_reload_read_journal(&paths, &recovered), "post-rename failure keeps owned journal");
    check_int(ptc_hot_reload_restore_boot(&paths, &recovered), PTC_HOT_RELOAD_FLAG_OK,
        "recovery restores the original flag after a post-rename commit failure");
    (void)remove(paths.boot_flag);
    (void)remove(paths.boot_flag_backup);
    (void)remove(paths.journal);
    (void)remove("build/test-hot-reload-io.json.tmp");
}

static int transport_connect_calls;
static bool suspended_transport_connect(void *ctx)
{
    (void)ctx;
    ++transport_connect_calls;
    return false;
}

static void test_suspended_transport(void)
{
    static PtcMemStorage mem;
    PtcCompanionTransportClient client;
    const PtcCompanionIpcBackend ipc = {suspended_transport_connect, NULL, NULL, NULL, NULL, NULL};
    ptc_mem_storage_init(&mem);
    ptc_companion_transport_init(&client, "/transport", &mem.storage, &ipc, NULL);
    transport_connect_calls = 0;
    ptc_companion_transport_set_suspended(&client, true);
    check_int(ptc_companion_transport_submit_status(&client, "reload-status", 1000), PTC_COMPANION_QUIESCING,
        "lifecycle suspension refuses status without connecting or enqueuing");
    check_int(transport_connect_calls, 0, "suspension never queries a missing service");
    check_true(!mem.storage.vtable->exists(&mem.storage, "/transport/inbox/pending/reload-status.json"),
        "suspension cannot downgrade to SD queue");
    check_true(!ptc_companion_transport_notify_storage_changed(&client), "suspended notify does not reconnect");
    ptc_companion_transport_set_suspended(&client, false);
    check_int(ptc_companion_transport_submit_status(&client, "reload-status", 1000), PTC_COMPANION_OK,
        "verified lifecycle completion restores normal submission");
    check_int(transport_connect_calls, 1, "resumption permits one connection attempt");
    check_true(mem.storage.vtable->exists(&mem.storage, "/transport/inbox/pending/reload-status.json"),
        "ordinary missing IPC can still use the supported durable queue");
}

static bool fixed_random(uint8_t *out, size_t out_size, void *ctx)
{
    size_t index;
    uint8_t seed = *(uint8_t *)ctx;
    for (index = 0; index < out_size; ++index) out[index] = (uint8_t)(seed + index);
    return true;
}

static void test_tokens(void)
{
    PtcTokenPayload v1 = {1, PTC_TOKEN_ACTION_ADD_TODAY_MINUTES, 30, 2380, 4660};
    PtcTokenPayload decoded_v1;
    PtcTokenV2Payload decoded_v2;
    char long_code[PTC_TOKEN_TEXT_SIZE];
    char short_code[PTC_TOKEN_V2_TEXT_SIZE];
    bool consumed[PTC_TOKEN_V2_MAX_NONCE + 1U] = {false};
    bool issued[PTC_TOKEN_V2_MAX_NONCE + 1U] = {false};
    uint16_t selected_nonce = 0;

    check_int(ptc_token_encode(&v1, "test-device", "test-secret", long_code), PTC_ERR_OK, "v1 token encode");
    check_true(strcmp(long_code, "241W-2AC0-04HM-7YW5") == 0, "v1 fixture parity");
    check_int(ptc_token_verify(long_code, "test-device", "test-secret", 2380, 240, NULL, NULL, &decoded_v1),
        PTC_ERR_OK, "v1 token verify");
    check_int(decoded_v1.minutes, 30, "v1 token minutes");
    check_int(ptc_token_v2_encode(5, 7, "test-device", "test-secret", 2380, short_code),
        PTC_ERR_OK, "v2 token encode");
    check_true(strcmp(short_code, "10514680") == 0, "v2 eight-digit fixture parity");
    check_int(ptc_token_v2_verify(short_code, "test-device", "test-secret", 2380, 240, NULL, NULL, &decoded_v2),
        PTC_ERR_OK, "v2 token verify");
    check_int(decoded_v2.minutes, 30, "v2 token minutes");

    uint8_t t31;
    check_int(ptc_token_v2_tier_for_minutes(240, &t31), PTC_ERR_OK, "tier for 240 minutes");
    check_int(t31, 31, "tier 31 index");
    check_int(ptc_token_v2_encode(31, 7, "test-device", "test-secret", 2380, short_code), PTC_ERR_OK, "v2 tier 31 encode");
    check_int(ptc_token_v2_verify(short_code, "test-device", "test-secret", 2380, 240, NULL, NULL, &decoded_v2), PTC_ERR_OK, "v2 tier 31 verify");
    check_int(decoded_v2.minutes, 240, "v2 tier 31 decoded minutes");

    consumed[7] = true;
    issued[8] = true;
    check_true(ptc_token_v2_find_available_nonce(consumed, issued, 7, &selected_nonce),
               "nonce selection finds an unused issued slot");
    check_int(selected_nonce, 9, "nonce selection skips consumed and already-issued values");
    memset(consumed, 1, sizeof(consumed));
    check_true(!ptc_token_v2_find_available_nonce(consumed, issued, 0, &selected_nonce),
               "nonce selection refuses generation after all 512 values are unavailable");
}

static void test_release_request_contract(void)
{
    static const char *const removed_types[] = {
        "block_today", "set_bedtime", "set_limit_action", "parent_unlock_start", "parent_unlock_end",
        "probe_raw_block", "probe_suspend", "probe_play_timer_write", "probe_apply_today_limit",
        "probe_play_timer_effect", "prepare_device_test"
    };
    static const char *const release_requests[] = {
        "{\"version\":1,\"request_id\":\"status-1\",\"type\":\"status\",\"created_at\":1,\"payload\":{}}",
        "{\"version\":1,\"request_id\":\"preview-1\",\"type\":\"preview_offline_code\",\"created_at\":1,\"payload\":{\"code\":\"10514680\"}}",
        "{\"version\":1,\"request_id\":\"code-1\",\"type\":\"offline_code\",\"created_at\":1,\"payload\":{\"code\":\"10514680\"}}",
        "{\"version\":1,\"request_id\":\"limit-1\",\"type\":\"set_today_limit\",\"created_at\":1,\"payload\":{\"minutes\":60}}",
        "{\"version\":1,\"request_id\":\"add-1\",\"type\":\"add_today_minutes\",\"created_at\":1,\"payload\":{\"minutes\":15}}",
        "{\"version\":1,\"request_id\":\"unlimited-1\",\"type\":\"disable_today_limit\",\"created_at\":1,\"payload\":{}}",
        "{\"version\":1,\"request_id\":\"restore-1\",\"type\":\"restore_today_policy\",\"created_at\":1,\"payload\":{}}",
        "{\"version\":1,\"request_id\":\"clear-history-1\",\"type\":\"clear_redemption_history\",\"created_at\":1,\"payload\":{}}",
        "{\"version\":1,\"request_id\":\"setup-1\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}",
        "{\"version\":1,\"request_id\":\"retry-1\",\"type\":\"retry_setup_release\",\"created_at\":1,\"payload\":{}}",
        "{\"version\":1,\"request_id\":\"snapshot-1\",\"type\":\"restore_install_snapshot\",\"created_at\":1,\"payload\":{}}"
        ,"{\"version\":1,\"request_id\":\"schedule-1\",\"type\":\"set_scheduled_override\",\"created_at\":1,\"payload\":{\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":2381,\"rule\":{\"mode\":\"limit\",\"minutes\":90}}}"
        ,"{\"version\":1,\"request_id\":\"autonomy-1\",\"type\":\"set_autonomy_policy\",\"created_at\":1,\"payload\":{\"daily_buffer_minutes\":10}}"
        ,"{\"version\":1,\"request_id\":\"buffer-1\",\"type\":\"claim_daily_buffer\",\"created_at\":1,\"payload\":{}}"
        ,"{\"version\":1,\"request_id\":\"activity-1\",\"type\":\"clear_activity_history\",\"created_at\":1,\"payload\":{}}"
    };
    PtcRequest request;
    char json[320];
    size_t index;

    for (index = 0; index < sizeof(release_requests) / sizeof(release_requests[0]); ++index) {
        check_int(ptc_request_parse(release_requests[index], &request), PTC_ERR_OK, "release request parses");
    }
    for (index = 0; index < sizeof(removed_types) / sizeof(removed_types[0]); ++index) {
        snprintf(json, sizeof(json),
            "{\"version\":1,\"request_id\":\"removed-%u\",\"type\":\"%s\",\"created_at\":1,\"payload\":{}}",
            (unsigned int)index, removed_types[index]);
        check_int(ptc_request_parse(json, &request), PTC_ERR_UNKNOWN_REQUEST_TYPE, "removed request is unreachable");
    }
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"weekly-blocked\",\"type\":\"set_weekly_template\",\"created_at\":1,"
        "\"payload\":{\"week\":[{\"mode\":\"blocked\",\"minutes\":0},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":0}]}}", &request),
        PTC_ERR_BAD_REQUEST, "blocked weekly rule is rejected");
    /* A single-day LIMIT quota must be 1..1440; out-of-range or zero is rejected
       at the inbox so it can never be persisted and then fail every enforce. */
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"limit-max\",\"type\":\"set_today_limit\",\"created_at\":1,"
        "\"payload\":{\"minutes\":1440}}", &request),
        PTC_ERR_OK, "set_today_limit of 1440 is accepted");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"limit-zero\",\"type\":\"set_today_limit\",\"created_at\":1,"
        "\"payload\":{\"minutes\":0}}", &request),
        PTC_ERR_BAD_REQUEST, "set_today_limit of 0 is rejected");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"limit-over\",\"type\":\"set_today_limit\",\"created_at\":1,"
        "\"payload\":{\"minutes\":1441}}", &request),
        PTC_ERR_BAD_REQUEST, "set_today_limit above 1440 is rejected");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"add-over\",\"type\":\"add_today_minutes\",\"created_at\":1,"
        "\"payload\":{\"minutes\":5000}}", &request),
        PTC_ERR_BAD_REQUEST, "add_today_minutes above 1440 is rejected");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"weekly-ok\",\"type\":\"set_weekly_template\",\"created_at\":1,"
        "\"payload\":{\"days\":[{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":0}]}}", &request),
        PTC_ERR_OK, "valid weekly template is accepted");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"weekly-zero\",\"type\":\"set_weekly_template\",\"created_at\":1,"
        "\"payload\":{\"days\":[{\"mode\":\"limit\",\"minutes\":0},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":0}]}}", &request),
        PTC_ERR_BAD_REQUEST, "weekly LIMIT day of 0 is rejected");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"weekly-over\",\"type\":\"set_weekly_template\",\"created_at\":1,"
        "\"payload\":{\"days\":[{\"mode\":\"limit\",\"minutes\":1441},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":0}]}}", &request),
        PTC_ERR_BAD_REQUEST, "weekly LIMIT day above 1440 is rejected");
}

static void test_expected_rules_hash_parsing(void)
{
#define HASH "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define UPPER_HASH "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"
#define REQUEST "{\"version\":1,\"request_id\":\"cas\",\"type\":\"status\",\"created_at\":1,\"payload\":"
    static const struct { const char *text, *expected; } cases[] = {
        {REQUEST "{}}", ""},
        {REQUEST "{},\"expected_rules_sha256\":\"\"}", ""},
        {REQUEST "{},\"expected_rules_sha256\":\"" HASH "\"}", HASH},
        {REQUEST "{},\"expected_rules_sha256\":\"" UPPER_HASH "\"}", HASH},
        {REQUEST "{},\"expected_rules_sha\\u003256\":\"" UPPER_HASH "\"}", HASH},
        {REQUEST "{\"note\":\"expected_rules_sha256\"}}", ""},
        {REQUEST "{},\"expected_rules_sha256\":\"a\"}", NULL},
        {REQUEST "{},\"expected_rules_sha256\":\"" HASH "0\"}", NULL},
        {REQUEST "{},\"expected_rules_sha256\":\"g" "123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}", NULL},
        {REQUEST "{},\"expected_rules_sha256\":\"\\u0000\"}", NULL},
        {REQUEST "{},\"expected_rules_sha256\":null}", NULL},
        {REQUEST "{},\"expected_rules_sha256\":42}", NULL},
        {REQUEST "{\"nested\":[{\"expected_rules_sha256\":\"" HASH "\"}]}}", NULL},
        {REQUEST "{\"expected_rules_sha\\u003256\":\"\"},\"expected_rules_sha256\":\"" HASH "\"}", NULL},
        {REQUEST "{},\"expected_rules_sha256\":\"\",\"expected_rules_sha\\u003256\":\"\"}", NULL},
        {REQUEST "{},\"expected_rules_sha256\":\"" HASH "\",\"created_at\":2}", NULL},
    };
#undef REQUEST
#undef UPPER_HASH
#undef HASH
    PtcRequest request;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        PtcErrorCode error = ptc_request_parse(cases[i].text, &request);
        check_int(error, cases[i].expected ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST, cases[i].text);
        if (cases[i].expected) check_true(strcmp(request.expected_rules_sha256, cases[i].expected) == 0,
            "top-level rules hash is normalized");
    }
}

static void test_2027_holiday_calendar(void)
{
    static const unsigned holiday_ranges[][2] = {
        {101, 103}, {205, 213}, {403, 405}, {501, 505}, {609, 609}, {915, 915}, {1001, 1007}
    };
    static const unsigned workdays[] = {131, 214, 508, 926, 1009};
    uint16_t first, last;
    check_true(ptc_day_index_from_date(2027, 1, 1, &first) &&
        ptc_day_index_from_date(2027, 12, 31, &last), "2027 endpoints convert");
    for (uint16_t index = first; index <= last; ++index) {
        uint16_t year;
        uint8_t month, day;
        bool covered;
        (void)ptc_date_from_day_index(index, &year, &month, &day);
        unsigned date = month * 100u + day;
        PtcCalendarDayType expected = PTC_CALENDAR_DAY_ORDINARY;
        for (size_t i = 0; i < sizeof(holiday_ranges) / sizeof(holiday_ranges[0]); ++i)
            if (date >= holiday_ranges[i][0] && date <= holiday_ranges[i][1])
                expected = PTC_CALENDAR_DAY_STATUTORY_HOLIDAY;
        for (size_t i = 0; i < sizeof(workdays) / sizeof(workdays[0]); ++i)
            if (date == workdays[i]) expected = PTC_CALENDAR_DAY_MAKEUP_WORKDAY;
        check_int(ptc_holiday_calendar_classify(index, &covered), expected, "2027 date matches the notice");
        check_true(covered, "all 2027 dates are covered");
    }
    bool covered;
    (void)ptc_holiday_calendar_classify((uint16_t)(last + 1u), &covered);
    check_true(!covered, "2028 requires an online publication");
}

static void test_holiday_calendar_and_priority(void)
{
    PtcRules rules;
    PtcEffectiveRule effective;
    PtcRequest request;
    uint16_t holiday = 0;
    uint16_t makeup = 0;
    uint16_t next_makeup = 0;
    uint16_t ordinary = 0;
    uint16_t uncovered = 0;
    bool covered = false;
    PtcHolidayCalendarMatch match;
    check_true(ptc_day_index_from_date(2026, 10, 1, &holiday), "2026 National Day index converts");
    check_true(ptc_day_index_from_date(2026, 10, 10, &makeup), "2026 makeup day index converts");
    check_true(ptc_day_index_from_date(2026, 9, 20, &next_makeup), "2026 next makeup day index converts");
    check_true(ptc_day_index_from_date(2026, 8, 11, &ordinary), "2026 ordinary day index converts");
    check_true(ptc_day_index_from_date(2025, 12, 31, &uncovered), "2025 uncovered day index converts");
    check_int(ptc_holiday_calendar_classify(holiday, &covered), PTC_CALENDAR_DAY_STATUTORY_HOLIDAY,
        "National Day is classified as a statutory holiday");
    check_true(covered, "2026 is covered by the embedded calendar");
    check_int(ptc_holiday_calendar_classify(makeup, &covered), PTC_CALENDAR_DAY_MAKEUP_WORKDAY,
        "National Day makeup Saturday is classified as a workday");
    check_int(ptc_holiday_calendar_classify(ordinary, &covered), PTC_CALENDAR_DAY_ORDINARY,
        "ordinary covered date stays ordinary");
    check_int((long)ptc_holiday_calendar_arrangement_count(2026), 7,
        "calendar exposes seven authoritative 2026 holiday groups");
    check_true(ptc_holiday_calendar_arrangement(2026, 1) != NULL &&
        strcmp(ptc_holiday_calendar_arrangement(2026, 1)->display_name, "春节") == 0 &&
        strcmp(ptc_holiday_calendar_arrangement(2026, 1)->makeup_workdays, "2月14日、2月28日") == 0,
        "calendar arrangement carries display name and related makeup days");
    check_true(ptc_holiday_calendar_arrangement_count(2028) == 0 &&
        ptc_holiday_calendar_arrangement(2028, 0) == NULL,
        "uncovered year does not invent official arrangements");
    check_true(ptc_holiday_calendar_find(PTC_CALENDAR_DAY_STATUTORY_HOLIDAY, holiday, &match) &&
        match.day_index == holiday && match.arrangement != NULL &&
        strcmp(match.arrangement->display_name, "国庆节") == 0,
        "calendar query returns today's statutory holiday and authoritative name");
    check_true(ptc_holiday_calendar_find(PTC_CALENDAR_DAY_MAKEUP_WORKDAY, ordinary, &match) &&
        match.day_index == next_makeup && match.arrangement != NULL &&
        strcmp(match.arrangement->display_name, "中秋节") == 0,
        "calendar query returns the next makeup workday and related holiday name");
    check_true(ptc_holiday_calendar_find(PTC_CALENDAR_DAY_STATUTORY_HOLIDAY, (uint16_t)(makeup + 1u), &match) &&
        match.arrangement && match.arrangement->year == 2027 &&
        strcmp(match.arrangement->holiday_id, "new_year") == 0,
        "calendar query crosses into the next covered year");
    check_true(!ptc_holiday_calendar_find(PTC_CALENDAR_DAY_STATUTORY_HOLIDAY, uncovered, &match),
        "calendar query does not cross from an uncovered year into embedded arrangements");

    ptc_rules_default(&rules);
    rules.holiday_enabled = true;
    rules.holiday_rule.mode = PTC_RULE_MODE_LIMIT;
    rules.holiday_rule.minutes = 180;
    rules.makeup_workday_rule.mode = PTC_RULE_MODE_LIMIT;
    rules.makeup_workday_rule.minutes = 45;
    effective = ptc_rules_resolve(&rules, holiday, ptc_weekday_from_day_index(holiday));
    check_int(effective.source, PTC_RULE_SOURCE_STATUTORY_HOLIDAY, "holiday rule overrides weekly plan");
    check_int(effective.rule.minutes, 180, "holiday quota is selected");
    effective = ptc_rules_resolve(&rules, makeup, ptc_weekday_from_day_index(makeup));
    check_int(effective.source, PTC_RULE_SOURCE_MAKEUP_WORKDAY, "makeup workday overrides weekend plan");
    check_int(effective.rule.minutes, 45, "makeup workday quota is selected");
    rules.today_override.present = true;
    rules.today_override.day_index = holiday;
    rules.today_override.rule.mode = PTC_RULE_MODE_LIMIT;
    rules.today_override.rule.minutes = 90;
    effective = ptc_rules_resolve(&rules, holiday, ptc_weekday_from_day_index(holiday));
    check_int(effective.source, PTC_RULE_SOURCE_TODAY_OVERRIDE, "today override remains highest priority");
    check_int(effective.rule.minutes, 90, "today override quota is preserved");

    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"holiday-1\",\"type\":\"set_holiday_policy\",\"created_at\":1,"
        "\"payload\":{\"enabled\":true,\"holiday_rule\":{\"mode\":\"unlimited\",\"minutes\":0},"
        "\"makeup_workday_rule\":{\"mode\":\"limit\",\"minutes\":60}}}", &request),
        PTC_ERR_OK, "holiday policy request parses");
    check_true(request.holiday_enabled && request.makeup_workday_rule.minutes == 60,
        "holiday request fields map into the request model");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"holiday-bad\",\"type\":\"set_holiday_policy\",\"created_at\":1,"
        "\"payload\":{\"enabled\":true,\"holiday_rule\":{\"mode\":\"limit\",\"minutes\":0},"
        "\"makeup_workday_rule\":{\"mode\":\"limit\",\"minutes\":60}}}", &request),
        PTC_ERR_BAD_REQUEST, "zero-minute limited holiday rule is rejected");

    rules.today_override.present = false;
    rules.scheduled_override.enabled = true;
    rules.scheduled_override.start_day_index = holiday;
    rules.scheduled_override.end_day_index = (uint16_t)(holiday + 1u);
    rules.scheduled_override.rule.mode = PTC_RULE_MODE_LIMIT;
    rules.scheduled_override.rule.minutes = 75;
    effective = ptc_rules_resolve(&rules, holiday, ptc_weekday_from_day_index(holiday));
    check_int(effective.source, PTC_RULE_SOURCE_SCHEDULED_OVERRIDE,
        "scheduled override has priority over a holiday");
    check_int(effective.rule.minutes, 75, "scheduled override begins inclusively");
    effective = ptc_rules_resolve(&rules, (uint16_t)(holiday + 1u),
        ptc_weekday_from_day_index((uint16_t)(holiday + 1u)));
    check_int(effective.source, PTC_RULE_SOURCE_SCHEDULED_OVERRIDE,
        "scheduled override ends inclusively");
    effective = ptc_rules_resolve(&rules, (uint16_t)(holiday + 2u),
        ptc_weekday_from_day_index((uint16_t)(holiday + 2u)));
    check_true(effective.source != PTC_RULE_SOURCE_SCHEDULED_OVERRIDE,
        "scheduled override stops after its inclusive end");
    rules.today_override.present = true;
    rules.today_override.day_index = holiday;
    rules.today_override.rule.minutes = 35;
    effective = ptc_rules_resolve(&rules, holiday, ptc_weekday_from_day_index(holiday));
    check_int(effective.source, PTC_RULE_SOURCE_TODAY_OVERRIDE,
        "today override has priority over scheduled override");

    rules.scheduled_override.start_day_index = 100;
    rules.scheduled_override.end_day_index = 100;
    check_true(ptc_scheduled_override_is_valid(&rules.scheduled_override),
        "one-day scheduled override is valid");
    rules.scheduled_override.end_day_index = 465;
    check_true(ptc_scheduled_override_is_valid(&rules.scheduled_override),
        "366-day scheduled override is valid");
    rules.scheduled_override.end_day_index = 466;
    check_true(!ptc_scheduled_override_is_valid(&rules.scheduled_override),
        "367-day scheduled override is rejected");
    rules.scheduled_override.start_day_index = 465;
    rules.scheduled_override.end_day_index = 100;
    check_true(!ptc_scheduled_override_is_valid(&rules.scheduled_override),
        "reversed scheduled override is rejected");

    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"schedule-366\",\"type\":\"set_scheduled_override\","
        "\"created_at\":1,\"payload\":{\"enabled\":true,\"start_day_index\":100,"
        "\"end_day_index\":465,\"rule\":{\"mode\":\"unlimited\",\"minutes\":0}}}", &request),
        PTC_ERR_OK, "366-day scheduled request parses");
    check_int(request.type, 30, "scheduled request keeps protocol id 30");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"schedule-367\",\"type\":\"set_scheduled_override\","
        "\"created_at\":1,\"payload\":{\"enabled\":true,\"start_day_index\":100,"
        "\"end_day_index\":466,\"rule\":{\"mode\":\"limit\",\"minutes\":60}}}", &request),
        PTC_ERR_BAD_REQUEST, "367-day scheduled request is rejected");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"autonomy-valid\",\"type\":\"set_autonomy_policy\","
        "\"created_at\":1,\"payload\":{\"daily_buffer_minutes\":15}}", &request),
        PTC_ERR_OK, "supported autonomy interval parses");
    check_int(request.type, 31, "autonomy request keeps protocol id 31");
    check_int(ptc_request_parse(
        "{\"version\":1,\"request_id\":\"autonomy-invalid\",\"type\":\"set_autonomy_policy\","
        "\"created_at\":1,\"payload\":{\"daily_buffer_minutes\":6}}", &request),
        PTC_ERR_BAD_REQUEST, "unsupported autonomy interval is rejected");
    check_int(ptc_request_type_from_string("claim_daily_buffer"), 32,
        "buffer claim keeps protocol id 32");
    check_int(ptc_request_type_from_string("clear_activity_history"), 33,
        "activity clear keeps protocol id 33");
}

static void sha256_hex(const char *text, char out[65])
{
    static const char HEX[] = "0123456789abcdef";
    PtcSha256Ctx hash;
    uint8_t digest[PTC_SHA256_DIGEST_SIZE];
    size_t index;
    ptc_sha256_init(&hash);
    ptc_sha256_update(&hash, (const uint8_t *)text, strlen(text));
    ptc_sha256_final(&hash, digest);
    for (index = 0; index < sizeof(digest); ++index) {
        out[index * 2] = HEX[digest[index] >> 4];
        out[index * 2 + 1] = HEX[digest[index] & 0x0fu];
    }
    out[64] = '\0';
}

static void test_bedtime_rules_and_protocol(void)
{
    PtcRules rules;
    PtcBedtimeEvaluation evaluation;
    PtcEffectiveBedtime effective;
    PtcRequest request;
    char json[4096];
    uint16_t holiday = 0;
    uint64_t instance;

    ptc_rules_default(&rules);
    check_true(!rules.bedtime.enabled, "bedtime defaults off for old and new installations");
    check_true(rules.bedtime.week[0].start_minute == 1260 &&
        rules.bedtime.week[4].end_minute == 420 &&
        rules.bedtime.week[5].start_minute == 1320 &&
        rules.bedtime.week[6].end_minute == 480,
        "bedtime defaults keep seven explicit weekday values");
    rules.bedtime.week[1].start_minute = 1300;
    check_int(rules.bedtime.week[2].start_minute, 1260,
        "editing one weekday does not create an implicit mapping");

    rules.bedtime.enabled = true;
    evaluation = ptc_bedtime_evaluate(&rules, 100, 1, 1320);
    instance = ptc_bedtime_window_instance_id(100, 1300);
    check_true(evaluation.active && evaluation.start_day_index == 100 &&
        evaluation.window_instance_id == instance,
        "a bedtime window belongs to its starting date and gets a stable id");
    evaluation = ptc_bedtime_evaluate(&rules, 101, 2, 300);
    check_true(evaluation.active && evaluation.start_day_index == 100 &&
        evaluation.window_instance_id == instance,
        "the next-day part resolves to the previous start-date instance");
    evaluation = ptc_bedtime_evaluate(&rules, 101, 2, 500);
    check_true(!evaluation.active, "the cross-night window ends at minute precision");

    check_true(ptc_day_index_from_date(2026, 10, 1, &holiday),
        "holiday bedtime test date converts");
    effective = ptc_bedtime_resolve_start_day(&rules, holiday,
        ptc_weekday_from_day_index(holiday));
    check_int(effective.source, PTC_BEDTIME_SOURCE_STATUTORY_HOLIDAY,
        "independent bedtime holiday calendar overrides weekday data");
    rules.bedtime.scheduled_override.present = true;
    rules.bedtime.scheduled_override.start_day_index = holiday;
    rules.bedtime.scheduled_override.end_day_index = holiday;
    rules.bedtime.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_DISABLED;
    effective = ptc_bedtime_resolve_start_day(&rules, holiday,
        ptc_weekday_from_day_index(holiday));
    check_true(effective.source == PTC_BEDTIME_SOURCE_SCHEDULED_OVERRIDE &&
        !effective.window.enabled,
        "date override has priority and can disable a holiday bedtime");
    rules.bedtime.scheduled_override.end_day_index = (uint16_t)(holiday + 365u);
    check_true(ptc_bedtime_policy_is_valid(&rules.bedtime),
        "bedtime date override accepts the longest 366-day range");
    rules.bedtime.scheduled_override.end_day_index = (uint16_t)(holiday + 366u);
    check_true(!ptc_bedtime_policy_is_valid(&rules.bedtime),
        "bedtime date override rejects 367 days");
    rules.bedtime.scheduled_override.present = false;
    rules.bedtime.week[0].end_minute = 800;
    rules.bedtime.week[1].start_minute = 700;
    check_true(!ptc_bedtime_policy_is_valid(&rules.bedtime),
        "adjacent cross-night bedtime windows may not overlap");

    ptc_rules_default(&rules);
    rules.bedtime.holiday_rule.window.end_minute = 1300;
    check_true(!ptc_bedtime_policy_is_valid(&rules.bedtime),
        "a special-date bedtime may not overlap any possible following weekday");

    ptc_rules_default(&rules);
    rules.bedtime.enabled = true;
    check_true(ptc_companion_set_bedtime_policy_request_json(
        json, sizeof(json), "bedtime-policy-1", 1, &rules.bedtime, false) > 0,
        "bedtime policy request formats");
    check_int(ptc_request_parse(json, &request), PTC_ERR_OK,
        "bedtime policy request parses");
    check_true(request.type == PTC_REQUEST_SET_BEDTIME_POLICY &&
        !request.bedtime_apply_immediately &&
        request.bedtime_policy.week[5].start_minute == 1320,
        "bedtime policy preserves activation and independent weekday values");
    rules.bedtime.holiday_rule.mode = PTC_BEDTIME_OVERRIDE_INHERIT;
    rules.bedtime.holiday_rule.window = (PtcBedtimeWindow){true, 1300, 400};
    rules.bedtime.makeup_workday_rule.mode = PTC_BEDTIME_OVERRIDE_DISABLED;
    rules.bedtime.makeup_workday_rule.window = (PtcBedtimeWindow){false, 1350, 450};
    rules.bedtime.scheduled_override.present = false;
    rules.bedtime.scheduled_override.start_day_index = 2489;
    rules.bedtime.scheduled_override.end_day_index = 2490;
    rules.bedtime.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
    rules.bedtime.scheduled_override.rule.window = (PtcBedtimeWindow){true, 1380, 480};
    check_true(ptc_companion_set_bedtime_policy_request_json(json, sizeof(json), "inactive-windows", 1, &rules.bedtime, true) > 0 &&
        ptc_request_parse(json, &request) == PTC_ERR_OK && request.bedtime_policy.holiday_rule.window.enabled &&
        request.bedtime_policy.holiday_rule.window.start_minute == 1300 &&
        !request.bedtime_policy.makeup_workday_rule.window.enabled && request.bedtime_policy.makeup_workday_rule.window.end_minute == 450 &&
        !request.bedtime_policy.scheduled_override.present && request.bedtime_policy.scheduled_override.start_day_index == 2489 &&
        request.bedtime_policy.scheduled_override.end_day_index == 2490 &&
        request.bedtime_policy.scheduled_override.rule.window.start_minute == 1380,
        "complete policy roundtrip preserves inherited, disabled and absent-date window values");
    rules.bedtime.holiday_rule.window.start_minute = 1440;
    check_true(ptc_companion_set_bedtime_policy_request_json(json, sizeof(json), "invalid-inactive-window", 1, &rules.bedtime, true) > 0 &&
        ptc_request_parse(json, &request) == PTC_ERR_BAD_REQUEST,
        "inactive window optional minutes still reject out-of-range values");
    check_true(ptc_companion_skip_bedtime_request_json(
        json, sizeof(json), "bedtime-skip-1", 1, instance) > 0 &&
        ptc_request_parse(json, &request) == PTC_ERR_OK &&
        request.bedtime_window_instance_id == instance,
        "skip request binds exactly one stable window instance");
    check_true(ptc_companion_clear_bedtime_skip_request_json(
        json, sizeof(json), "bedtime-clear-1", 1, instance) > 0 &&
        ptc_request_parse(json, &request) == PTC_ERR_OK &&
        request.type == PTC_REQUEST_CLEAR_BEDTIME_SKIP &&
        request.bedtime_window_instance_id == instance,
        "clear-skip request binds the skipped window instance");
    check_true(ptc_companion_confirm_bedtime_requirements_request_json(
        json, sizeof(json), "bedtime-confirm-1", 1, true, true, 1, "environment-1") > 0 &&
        ptc_request_parse(json, &request) == PTC_ERR_OK &&
        request.bedtime_official_setting_confirmed && request.bedtime_overlay_risk_accepted,
        "manual official-setting and overlay-risk confirmation share a versioned environment binding");
    check_true(ptc_companion_overlay_ready_request_json(
        json, sizeof(json), "overlay-ready-1", 1, "release-1", "overlay-boot-1", "environment-1") > 0 &&
        ptc_request_parse(json, &request) == PTC_ERR_OK &&
        request.type == PTC_REQUEST_OVERLAY_READY,
        "overlay readiness handshake is a distinct request without PIN data");
    check_true(strstr(json, "pin") == NULL, "overlay handshake never serializes a PIN");
}

static void test_daily_summary_and_read_only_stats_boundary(void)
{
    PtcDailySummaryRecord records[7];
    PtcDailySummaryRecord parsed;
    PtcDailySummaryAggregate aggregate;
    PtcSwitchUsageStats adapter;
    PtcUsageStatsSnapshot snapshot;
    char line[PTC_DAILY_SUMMARY_LINE_SIZE];

    memset(records, 0, sizeof(records));
    records[0] = (PtcDailySummaryRecord){2380, 1000, "weekly", true, 60, true, 40, true, 20, 0, false, 0, 0, false};
    records[1] = (PtcDailySummaryRecord){2374, 900, "weekly", true, 60, true, 30, true, 30, 0, false, 0, 0, false};
    records[2] = (PtcDailySummaryRecord){2373, 800, "weekly", true, 60, true, 20, true, 40, 0, false, 0, 0, false};
    records[3] = (PtcDailySummaryRecord){2380, 1100, "today_override", true, 75, true, 35, true, 40, 15, false, 0, 0, false};
    records[4] = (PtcDailySummaryRecord){2381, 1200, "weekly", true, 60, true, 60, true, 0, 0, false, 0, 0, false};
    records[5] = (PtcDailySummaryRecord){2379, 950, "weekly", true, 60, false, 0, false, 0, 0, false, 0, 0, false};
    records[6] = (PtcDailySummaryRecord){2380, 1050, "weekly", true, 60, true, 30, true, 30, 0, false, 0, 0, false};

    check_true(ptc_daily_summary_format_line(line, sizeof(line), &records[3]),
        "daily summary with reliable remaining time formats");
    check_true(ptc_daily_summary_parse_line(line, &parsed) && parsed.remaining_available &&
        parsed.remaining_minutes == 35 && parsed.granted_minutes == 15,
        "daily summary preserves remaining time and grants");
    ptc_daily_summary_aggregate(records, 7, 2380, &aggregate);
    check_int(aggregate.known_days_7, 2,
        "seven-day summary counts known unique days without interpolation");
    check_int(aggregate.consumed_minutes_7, 70,
        "newest duplicate wins despite event order and clock rollback");
    check_int(aggregate.known_days_30, 3,
        "thirty-day summary excludes unknown and future days");
    check_int(aggregate.consumed_minutes_30, 110,
        "thirty-day summary totals only trustworthy unique rows");

    ptc_switch_usage_stats_init(&adapter);
    memset(&snapshot, 0xff, sizeof(snapshot));
    check_int(ptc_switch_usage_stats_as_stats(&adapter)->vtable->read_day(
        ptc_switch_usage_stats_as_stats(&adapter), 2380, &snapshot),
        PTC_USAGE_STATS_UNAVAILABLE, "per-game adapter stays unavailable before Device Lab evidence");
    check_true(snapshot.local_device_scope && snapshot.day_index == 2380 && snapshot.title_count == 0,
        "unavailable statistics retain explicit local-device scope without guessing titles");
}

static void test_support_redaction(void)
{
    size_t index;
    check_int((long)ptc_support_export_file_count(), 10, "support export uses a fixed allowlist");
    bool network_report_seen = false;
    bool power_ledger_seen = false;
    bool overlay_receiver_seen = false;
    for (index = 0; index < ptc_support_export_file_count(); ++index) {
        const char *name = ptc_support_export_file(index);
        if (name && !strcmp(name, "support/update-network.json")) network_report_seen = true;
        if (name && !strcmp(name, "support/power-ledger.json")) power_ledger_seen = true;
        if (name && !strcmp(name, "support/reason-brief-receiver.json")) overlay_receiver_seen = true;
        check_true(name && strcmp(name, "credentials.json") != 0 && strcmp(name, "auth.json") != 0,
            "support allowlist excludes credential files");
    }
    check_true(network_report_seen, "support export includes the bounded network worker snapshot");
    check_true(power_ledger_seen, "support export includes the backend freeze ledger");
    check_true(overlay_receiver_seen, "support export includes the hidden overlay receiver snapshot");
    check_true(ptc_support_export_text_safe("{\"version\":1,\"ready_channel\":\"ipc\",\"ready_ipc_ok_count\":\"12\",\"ready_sd_fallback_count\":\"0\"}"),
        "hidden overlay receiver telemetry exports without credential material");
    check_true(ptc_support_export_text_safe("{\"kind\":\"online_update_network\",\"tls_backend\":\"libnx\",\"curl_result_available\":false}"),
        "network result availability exports without credential material");
    check_true(ptc_support_export_text_safe("{\"version\":1,\"device_id\":\"kid-switch\"}"),
        "ordinary support data is exportable");
    check_true(!ptc_support_export_text_safe("{\"grant_secret\":\"secret\"}"), "support rejects secret fields");
    check_true(!ptc_support_export_text_safe("{\"pin_hash\":\"hash\"}"), "support rejects PIN material");
    check_true(!ptc_support_export_text_safe("{\"nonce\":4660}"), "support rejects complete nonce fields");
    check_true(!ptc_support_export_text_safe("{\"offline_code\":\"10514680\"}"), "support rejects offline codes");
}

static void test_result_summary_unlimited_state(void)
{
    const char *result =
        "{\"version\":1,\"request_id\":\"status-unlimited\",\"type\":\"status\",\"status\":\"ok\","
        "\"state\":{\"day_index\":2380,\"limited_today\":0,\"blocked_today\":0,\"unrestricted_today\":1,"
        "\"remaining_available\":false,\"remaining_minutes\":-1,\"played_minutes_available\":false,"
        "\"played_minutes\":-1,\"play_timer_enabled\":0,\"restricted_now\":0},\"completed_at\":1}";
    PtcCompanionResultSummary summary;
    char formatted[256];

    check_true(ptc_companion_result_summary_parse(result, &summary), "unlimited result summary parses");
    {
        cJSON *document = NULL;
        PtcCompanionResultSummary shared;
        check_true(ptc_companion_result_summary_parse_document(result, &shared, &document) &&
            document && !memcmp(&summary, &shared, sizeof(summary)) &&
            cJSON_GetObjectItemCaseSensitive(document, "state"),
            "shared result tree preserves validated summary and caller owns document");
        cJSON_Delete(document);
        document = (cJSON *)&shared;
        check_true(!ptc_companion_result_summary_parse_document("{}", &shared, &document) && !document,
            "invalid result clears document without weakening validation");
    }
    check_int(summary.unrestricted_today, 1, "unlimited state reaches compact result summary");
    check_int(summary.day_index, 2380, "result summary carries the console day index for code generation");
    check_true(ptc_companion_result_summary_format(&summary, formatted, sizeof(formatted)) &&
        strstr(formatted, "额度剩余：不限时") && strstr(formatted, "计时器：未启动"),
        "unlimited result summary distinguishes quota and a confirmed stopped timer");
}

static void test_result_summary_access_recovery(void)
{
    const char *daily_locked =
        "{\"version\":1,\"request_id\":\"status-daily-locked\",\"type\":\"status\",\"status\":\"ok\","
        "\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":0,\"played_minutes_available\":true,"
        "\"played_minutes\":60,\"play_timer_enabled\":0,\"restricted_now\":1,"
        "\"temporary_unlocked_available\":true,\"temporary_unlocked\":false,"
        "\"restriction_reasons\":{\"daily_allowance\":true},"
        "\"bedtime\":{\"active\":false,\"skipped\":false}},\"completed_at\":1}";
    const char *native_unlocked =
        "{\"version\":1,\"request_id\":\"status-native-unlocked\",\"type\":\"status\",\"status\":\"ok\","
        "\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":0,\"played_minutes_available\":true,"
        "\"played_minutes\":60,\"play_timer_enabled\":0,\"restricted_now\":1,"
        "\"temporary_unlocked_available\":true,\"temporary_unlocked\":true,"
        "\"restriction_reasons\":{\"daily_allowance\":true},"
        "\"bedtime\":{\"active\":false,\"skipped\":false}},\"completed_at\":1}";
    const char *bedtime_locked =
        "{\"version\":1,\"request_id\":\"status-bedtime-locked\",\"type\":\"status\",\"status\":\"ok\","
        "\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":30,\"played_minutes_available\":true,"
        "\"played_minutes\":30,\"play_timer_enabled\":0,\"restricted_now\":1,"
        "\"temporary_unlocked_available\":false,\"temporary_unlocked\":false,"
        "\"restriction_reasons\":{\"daily_allowance\":false},"
        "\"bedtime\":{\"active\":true,\"skipped\":false}},\"completed_at\":1}";
    const char *bedtime_skipped =
        "{\"version\":1,\"request_id\":\"status-bedtime-skipped\",\"type\":\"status\",\"status\":\"ok\","
        "\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":30,\"played_minutes_available\":true,"
        "\"played_minutes\":30,\"play_timer_enabled\":1,\"restricted_now\":0,"
        "\"bedtime\":{\"active\":false,\"skipped\":false,\"skipped_window\":{\"available\":true,"
        "\"window_instance_id\":155977020,\"start_day_index\":2380,\"start_minute\":1320,"
        "\"end_minute\":420,\"source\":\"weekly\"}}},\"completed_at\":1}";
    PtcCompanionResultSummary summary;

    check_true(ptc_companion_result_summary_parse(daily_locked, &summary) &&
        summary.daily_restriction_active && summary.access_recovery_required,
        "daily allowance lock enters Overlay access recovery");
    check_true(ptc_companion_result_summary_parse(native_unlocked, &summary) &&
        summary.temporary_unlocked && !summary.access_recovery_required,
        "Nintendo temporary unlock suppresses the PlayWise lock screen");
    check_true(ptc_companion_result_summary_parse(bedtime_locked, &summary) &&
        summary.bedtime_active && summary.access_recovery_required,
        "bedtime lock enters the same Overlay access recovery path");
    check_true(ptc_companion_result_summary_parse(bedtime_skipped, &summary) &&
        summary.bedtime_skipped_window_available &&
        summary.bedtime_skipped_window_instance_id == 155977020ULL &&
        summary.bedtime_skipped_start_day_index == 2380 &&
        strcmp(summary.bedtime_skipped_source, "weekly") == 0,
        "result summary projects the backward-compatible skipped bedtime window");
    check_true(ptc_companion_result_summary_parse(bedtime_locked, &summary) &&
        !summary.bedtime_skipped_window_available,
        "older results without skipped_window remain valid and treat it as unavailable");
    {
        const char *autonomy_json =
            "{\"version\":1,\"request_id\":\"status-autonomy\",\"type\":\"status\",\"status\":\"ok\","
            "\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
            "\"remaining_available\":true,\"remaining_minutes\":0,\"played_minutes_available\":true,"
            "\"played_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":1,"
            "\"autonomy\":{\"daily_buffer_minutes\":10,\"claimed_today\":false,\"available\":true,\"reason\":\"available\"}},"
            "\"completed_at\":1}";
        check_true(ptc_companion_result_summary_parse(autonomy_json, &summary) &&
            summary.daily_buffer_minutes == 10 && !summary.daily_buffer_claimed &&
            summary.daily_buffer_available && strcmp(summary.daily_buffer_reason, "available") == 0,
            "result summary projects autonomy daily buffer fields");
    }
}

static void test_install_defaults_preserve_runtime_data(void)
{
    static const char *const names[] = {
        "config.json", "auth.json", "rules.json", "state.json", "compatibility.json", "setup.json"
    };
    static const char *const defaults[] = {
        "{\"version\":1,\"device_id\":\"kid-switch\"}",
        "{\"version\":1,\"pin_hash\":\"\"}",
        "{\"version\":1,\"week\":[]}",
        "{\"version\":1,\"apply_status\":\"idle\"}",
        "{\"version\":1,\"status\":\"pending\"}",
        "{\"version\":1,\"phase\":\"unconfigured\"}",
    };
    PtcMemStorage mem;
    char path[160];
    char text[1024];
    size_t index;

    ptc_mem_storage_init(&mem);
    for (index = 0; index < sizeof(names) / sizeof(names[0]); ++index) {
        snprintf(path, sizeof(path), "app/defaults/%s", names[index]);
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, path, defaults[index]),
            "seed immutable install default");
    }
    check_true(ptc_install_materialize_defaults(&mem.storage, "app"),
        "fresh install materializes all runtime defaults");
    for (index = 0; index < sizeof(names) / sizeof(names[0]); ++index) {
        snprintf(path, sizeof(path), "app/%s", names[index]);
        check_true(mem.storage.vtable->read_text(&mem.storage, path, text, sizeof(text)) &&
            strcmp(text, defaults[index]) == 0, "materialized default matches immutable template");
    }

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/config.json", "not-json"),
        "seed malformed existing config");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/defaults/config.json", "replacement"),
        "change immutable config template");
    check_true(ptc_install_materialize_defaults(&mem.storage, "app"),
        "repeat initialization succeeds with existing runtime data");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/config.json", text, sizeof(text)) &&
        strcmp(text, "not-json") == 0, "existing malformed config is never overwritten");

    check_true(mem.storage.vtable->remove_path(&mem.storage, "app/auth.json"),
        "remove one runtime file for partial initialization");
    mem.fail_write_path_contains = "app/auth.json";
    check_true(!ptc_install_materialize_defaults(&mem.storage, "app"),
        "partial initialization reports an atomic write failure");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/auth.json"),
        "failed materialization does not create the missing runtime file");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/config.json", text, sizeof(text)) &&
        strcmp(text, "not-json") == 0, "failed materialization preserves existing runtime files");
    mem.fail_write_path_contains = NULL;
    check_true(ptc_install_materialize_defaults(&mem.storage, "app") &&
        mem.storage.vtable->exists(&mem.storage, "app/auth.json"),
        "partial initialization can be retried safely");
}

static void test_auth_and_queue(void)
{
    PtcMemStorage mem;
    PtcCompanionAuth auth;
    PtcCompanionFileClient client;
    uint8_t seed = 0x21;
    char request_id[PTC_COMPANION_REQUEST_ID_SIZE];
    char text[1024];
    char long_pin[PTC_AUTH_PIN_MAX_LEN + 2];
    int64_t retry_after = 0;
    int attempt;

    ptc_mem_storage_init(&mem);
    ptc_companion_auth_init(&auth, "app", &mem.storage);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/auth.json",
        "{\"version\":1,\"pin_hash\":\"\",\"pin_salt\":\"\",\"hash\":\"hmac-sha256\",\"updated_at\":0}"),
        "seed empty auth");
    check_int(ptc_companion_auth_state(&auth), PTC_AUTH_EMPTY, "fresh install starts with empty PIN state");
    check_int(ptc_companion_auth_set_pin(&auth, "110", 1, fixed_random, &seed), PTC_AUTH_OK,
              "onboarding default PIN can be created through the hashed auth path");
    check_int(ptc_companion_auth_verify_pin(&auth, "110", 2, &retry_after), PTC_AUTH_OK,
              "onboarding default PIN verifies without storing plaintext");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/auth.json", text, sizeof(text)) &&
               strstr(text, "\"110\"") == NULL && strstr(text, "pin_hash") != NULL,
               "default PIN plaintext is absent from auth storage");
    mem.fail_write_path_contains = "auth.json";
    check_int(ptc_companion_auth_set_pin(&auth, "110", 3, fixed_random, &seed), PTC_AUTH_WRITE_FAILED,
              "default PIN creation reports storage failure");
    mem.fail_write_path_contains = NULL;
    check_int(ptc_companion_auth_set_pin(&auth, "7", 1, fixed_random, &seed), PTC_AUTH_OK, "one-digit PIN accepted");
    check_int(ptc_companion_auth_verify_pin(&auth, "7", 100, &retry_after), PTC_AUTH_OK, "variable-length PIN verifies");
    check_int(ptc_companion_auth_set_pin(&auth, "12a", 1, fixed_random, &seed), PTC_AUTH_BAD_ARGUMENT, "non-digit PIN rejected");
    memset(long_pin, '8', PTC_AUTH_PIN_MAX_LEN);
    long_pin[PTC_AUTH_PIN_MAX_LEN] = '\0';
    check_int(ptc_companion_auth_set_pin(&auth, long_pin, 2, fixed_random, &seed), PTC_AUTH_OK, "64-digit PIN accepted");
    long_pin[PTC_AUTH_PIN_MAX_LEN] = '8';
    long_pin[PTC_AUTH_PIN_MAX_LEN + 1] = '\0';
    check_int(ptc_companion_auth_set_pin(&auth, long_pin, 2, fixed_random, &seed), PTC_AUTH_BAD_ARGUMENT, "65-digit PIN rejected");
    check_int(ptc_companion_auth_set_pin(&auth, "123456", 3, fixed_random, &seed), PTC_AUTH_OK, "six-digit PIN remains compatible");
    for (attempt = 0; attempt < PTC_AUTH_FAILURE_LIMIT - 1; ++attempt) {
        check_int(ptc_companion_auth_verify_pin(&auth, "000000", 100, &retry_after), PTC_AUTH_DENIED, "wrong PIN counted");
    }
    check_int(ptc_companion_auth_verify_pin(&auth, "000000", 100, &retry_after), PTC_AUTH_COOLDOWN, "fifth failure starts cooldown");
    check_int(retry_after, 30, "initial PIN cooldown is 30 seconds");
    check_int(ptc_companion_auth_check_cooldown(&auth, 100, &retry_after), PTC_AUTH_COOLDOWN, "cooldown active at t=100");
    check_int(retry_after, 30, "cooldown remaining is 30 at t=100");
    check_int(ptc_companion_auth_check_cooldown(&auth, 110, &retry_after), PTC_AUTH_COOLDOWN, "cooldown active at t=110");
    check_int(retry_after, 20, "cooldown remaining is 20 at t=110");
    check_int(ptc_companion_auth_check_cooldown(&auth, 130, &retry_after), PTC_AUTH_OK, "cooldown expired at t=130");
    check_int(retry_after, 0, "cooldown remaining is 0 at t=130");
    check_int(ptc_companion_auth_verify_pin(&auth, "123456", 110, &retry_after), PTC_AUTH_COOLDOWN, "correct PIN waits for cooldown");
    check_int(ptc_companion_auth_verify_pin(&auth, "123456", 130, &retry_after), PTC_AUTH_OK, "successful PIN clears cooldown");

    ptc_companion_file_client_init(&client, "app", &mem.storage);
    check_int(ptc_companion_make_request_id(request_id, sizeof(request_id), 1000, 0x12), PTC_COMPANION_OK, "request id created");
    check_int(ptc_companion_submit_status(&client, request_id, 1), PTC_COMPANION_OK, "status queued atomically");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/inbox/pending/1000-0012.json"), "pending request visible");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/inbox/pending/1000-0012.json.tmp"), "temporary request hidden");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/inbox/pending/1000-0012.json", text, sizeof(text)) &&
        strstr(text, "\"type\":\"status\"") != NULL, "queued request has release type");
    check_int(ptc_companion_set_disable_flag(&client, true), PTC_COMPANION_OK, "emergency disable enabled");
    check_int(ptc_companion_set_disable_flag(&client, false), PTC_COMPANION_OK, "emergency disable cleared");
}

static void test_overlay_bridge_claim_daily_buffer(void)
{
    PtcMemStorage mem;
    PtcOverlayBridge bridge;
    char text[1024];
    char path[128];
    ptc_mem_storage_init(&mem);
    ptc_overlay_bridge_init(&bridge, "app", &mem.storage);
    check_int(ptc_overlay_bridge_claim_daily_buffer(&bridge, 100, 1), PTC_COMPANION_OK,
              "overlay bridge submits claim_daily_buffer");
    check_true(bridge.waiting, "bridge marks request waiting");
    snprintf(path, sizeof(path), "app/inbox/pending/%s.json", bridge.request_id);
    check_true(mem.storage.vtable->read_text(&mem.storage, path, text, sizeof(text)),
               "claim_daily_buffer request file exists");
    check_true(strstr(text, "\"type\":\"claim_daily_buffer\"") != NULL,
               "claim_daily_buffer request type matches");
    ptc_overlay_bridge_exit(&bridge);
}

static void test_overlay_result_classification(void)
{
    PtcOverlayBridge bridge;
    memset(&bridge, 0, sizeof(bridge));
    bridge.summary.valid = true;
    bridge.summary.ok = true;
    snprintf(bridge.summary.type, sizeof(bridge.summary.type), "status");
    check_true(ptc_overlay_bridge_status_succeeded(&bridge), "overlay accepts a successful status refresh");
    check_true(!ptc_overlay_bridge_offline_code_succeeded(&bridge), "status refresh is not treated as code redemption");

    snprintf(bridge.summary.type, sizeof(bridge.summary.type), "offline_code");
    check_true(ptc_overlay_bridge_offline_code_succeeded(&bridge), "successful code result is accepted even at zero remaining");
    check_true(!ptc_overlay_bridge_status_succeeded(&bridge), "code redemption is not treated as status refresh");

    snprintf(bridge.summary.type, sizeof(bridge.summary.type), "preview_offline_code");
    bridge.summary.preview_available = true;
    check_true(ptc_overlay_bridge_preview_succeeded(&bridge), "preview result is classified separately");
    check_true(!ptc_overlay_bridge_offline_code_succeeded(&bridge), "preview never counts as redemption");
}

static void test_overlay_request_action_gate(void)
{
    check_true(ptc_overlay_request_action_enabled(false),
               "overlay enables request actions while idle");
    check_true(!ptc_overlay_request_action_enabled(true),
               "overlay blocks overlapping requests while preserving local input");
}

static void test_overlay_hold_progress(void)
{
    PtcOverlayHoldState hold = {0};
    check_int(ptc_overlay_hold_progress(&hold, 1000), 0, "hold starts with an empty progress bar");
    check_true(!ptc_overlay_hold_update(&hold, true, 250, 1000),
               "a short hold does not submit");
    check_int(ptc_overlay_hold_progress(&hold, 1000), 250,
              "hold progress follows elapsed milliseconds");
    check_true(!ptc_overlay_hold_update(&hold, true, 749, 1000),
               "hold remains incomplete before one second");
    check_int(ptc_overlay_hold_progress(&hold, 1000), 999,
              "progress does not reach full before the threshold");
    check_true(ptc_overlay_hold_update(&hold, true, 1, 1000),
               "hold submits exactly at one second");
    check_int(ptc_overlay_hold_progress(&hold, 1000), 1000,
              "completed progress fills the button");
    check_true(!ptc_overlay_hold_update(&hold, true, 1000, 1000),
               "continued hold cannot submit a second time");
    check_true(!ptc_overlay_hold_update(&hold, false, 0, 1000),
               "release clears the one-shot latch");
    check_int(ptc_overlay_hold_progress(&hold, 1000), 0,
              "release clears visible progress");
    check_true(!ptc_overlay_hold_update(&hold, true, 600, 1000),
               "a new hold can begin after release");
    ptc_overlay_hold_reset(&hold);
    check_int(ptc_overlay_hold_progress(&hold, 1000), 0,
              "cancel or action switch clears visible progress");
    check_true(!ptc_overlay_hold_update(&hold, false, 500, 1000),
               "a disabled action cannot accumulate hold time");
    check_true(ptc_overlay_hold_update(&hold, true, 2000, 1000),
               "a delayed input frame still completes the hold once");
    check_int(ptc_overlay_hold_progress(&hold, 1000), 1000,
              "a delayed frame never overfills the button");
}

static void test_overlay_parent_actions_and_input(void)
{
    PtcCompanionResultSummary summary;
    PtcOverlayInput code;
    PtcOverlayInput pin;
    PtcOverlayDirectionRepeat repeat = {0};
    char masked[65];
    memset(&summary, 0, sizeof(summary));
    check_int(PTC_OVERLAY_PARENT_ACTION_COUNT, 7,
        "overlay keeps only the 7 temporary parent actions");
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_ADD_MINUTES) != NULL,
        "parent quick add waits for current status");
    summary.valid = true;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_ADD_MINUTES) == NULL &&
        ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_UNLIMITED) == NULL,
        "parent daily actions are available before exhaustion");
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_SKIP_BEDTIME) != NULL,
        "parent bedtime skip explains disabled state");
    summary.bedtime_enabled = true;
    summary.bedtime_next_available = true;
    summary.bedtime_next_window_instance_id = 101;
    check_int((long)ptc_overlay_parent_skip_instance_id(&summary), 101,
        "parent can skip the next bedtime window");
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_SKIP_BEDTIME) == NULL,
        "bedtime skip becomes available with a plan");
    summary.bedtime_active = true;
    summary.bedtime_window_instance_id = 202;
    summary.daily_restriction_active = true;
    check_int((long)ptc_overlay_parent_skip_instance_id(&summary), 202,
        "current restriction takes precedence over next window");
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_ADD_MINUTES) != NULL &&
        ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_UNLIMITED) != NULL,
        "daily actions wait until bedtime restriction is removed");
    summary.bedtime_skipped = true;
    summary.bedtime_skipped_window_available = true;
    summary.bedtime_skipped_window_instance_id = 202;
    summary.school.available = true;
    summary.school.enabled = true;
    summary.school.skipped = (PtcScheduleWindow){true, 2380, 480, 720, (UINT64_C(1) << 38) | ((uint64_t)2380 << 22) | ((uint64_t)480 << 11) | 720, PTC_BEDTIME_SOURCE_WEEKLY};
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP) == NULL,
        "parent can restore the saved skipped bedtime window");
    check_int((long)ptc_overlay_parent_skip_instance_id(&summary), 0,
        "skipped bedtime hides skip-next-bedtime so only restore appears");
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_SKIP_BEDTIME) != NULL,
        "skip bedtime is unavailable while the current bedtime skip can be restored");
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP) == NULL,
        "parent can restore the saved skipped school window independently");
    summary.school.skipped = (PtcScheduleWindow){0};
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP) != NULL,
        "school undo reports unavailable without a skipped school period");
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_ADD_MINUTES) == NULL,
        "daily actions become available after bedtime skip");
    summary.unrestricted_today = 1;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_ADD_MINUTES) != NULL,
        "quick add cannot replace an unlimited day with a limit");
    summary.unrestricted_today = 0;
    summary.eye_care_enabled = true;
    snprintf(summary.eye_care_phase, sizeof(summary.eye_care_phase), "resting");
    summary.eye_care_break_id = 123;
    summary.eye_care_rest_remaining_seconds = 59;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_SKIP_EYE_CARE) == NULL &&
        ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_ADD_MINUTES) != NULL,
        "PIN-authorized eye care skip is available only during the break and grants stay blocked");
    summary.eye_care_break_id = 0;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_SKIP_EYE_CARE) != NULL,
        "overlay never offers a skip without the current break instance");

    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_WAIVE_DOCK) != NULL, "overlay TV waiver requires dock status");
    summary.dock_available = true;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_WAIVE_DOCK) != NULL, "overlay TV waiver explains disabled policy");
    summary.force_docked = true;
    summary.disable_flag_present = true;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_WAIVE_DOCK) == NULL,
        "overlay TV recovery remains available alongside other restrictions and disable flag");
    summary.force_docked = false;
    summary.undocked_limit_enabled = true;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_WAIVE_DOCK) == NULL, "overlay can waive the non-TV quota alone");
    summary.dock_waived_today = true;
    check_true(ptc_overlay_parent_action_unavailable_reason(&summary,
        PTC_OVERLAY_PARENT_WAIVE_DOCK) != NULL, "overlay TV waiver cannot be repeated");

    ptc_overlay_input_init(&code);
    ptc_overlay_input_init(&pin);
    (void)ptc_overlay_input_handle(&code, PTC_OVERLAY_BUTTON_A, 0, 0);
    (void)ptc_overlay_input_handle(&pin, PTC_OVERLAY_BUTTON_A, 0, 0);
    (void)ptc_overlay_input_handle(&pin, PTC_OVERLAY_BUTTON_Y, 0, 0);
    check_int(code.length, 1, "opening parent PIN preserves the code entry");
    check_int(pin.length, 0, "PIN input has an independent buffer");
    check_true(ptc_overlay_pin_mask(3, masked, sizeof(masked)) &&
        strcmp(masked, "***") == 0,
        "PIN display contains only masked input");
    check_true(!ptc_overlay_pin_mask(65, masked, sizeof(masked)),
        "PIN masking rejects an undersized output buffer");
    check_int(ptc_overlay_pin_digit_from_vector(0, 20000, 16000), 1,
        "overlay PIN stick up enters one");
    check_int(ptc_overlay_pin_digit_from_vector(20000, 20000, 16000), 2,
        "overlay PIN stick diagonal enters two");
    check_int(ptc_overlay_pin_digit_from_vector(-20000, -20000, 16000), 6,
        "overlay PIN stick diagonal enters six");
    check_int(ptc_overlay_pin_digit_from_vector(0, 1000, 16000), -1,
        "overlay PIN stick deadzone prevents accidental entry");
    check_int(ptc_overlay_pin_digit_from_vector(22000, 8000, 16000), 2,
        "overlay PIN widened diagonal sector accepts 20-degree upper-right push as two");
    check_int(ptc_overlay_pin_digit_from_vector(22000, 6000, 16000), 3,
        "overlay PIN cardinal sector keeps 15-degree right push as three");
    check_int(ptc_overlay_pin_digit_from_vector(8000, 22000, 16000), 2,
        "overlay PIN widened diagonal sector accepts 70-degree upper-right push as two");
    check_int(ptc_overlay_pin_digit_from_vector(6000, 22000, 16000), 1,
        "overlay PIN cardinal sector keeps 75-degree up push as one");

    {
        PtcPinStickState stick;
        ptc_pin_stick_init(&stick);
        /* Curved push toward diagonal 2: crosses ENGAGE near horizontal, peaks at 45 deg, commits on release. */
        check_int(ptc_pin_stick_update(&stick, 21500, 4000, 20), -1,
            "initial curved push past engage does not prematurely commit cardinal digit");
        check_int(ptc_pin_stick_update(&stick, 23000, 23000, 20), -1,
            "reaching 45-degree peak updates tracked peak without committing while held");
        check_int(ptc_pin_stick_update(&stick, 15000, 12000, 20), -1,
            "hysteresis holds stroke above release threshold without jitter commit");
        check_int(ptc_pin_stick_update(&stick, 19000, 14000, 20), -1,
            "mid-release jitter back up does not overwrite higher peak or double commit");
        check_int(ptc_pin_stick_update(&stick, 4000, 2000, 20), 2,
            "returning below release commits peak diagonal digit two");

        /* Immediate opposite-direction snap-back within 80ms guard is suppressed. */
        check_int(ptc_pin_stick_update(&stick, -23000, -23000, 20), -1,
            "opposite-hemisphere snapback within guard does not start a stroke");
        check_int(ptc_pin_stick_update(&stick, 0, 0, 20), -1,
            "snapback settling to neutral does not emit opposite digit");

        /* Intentional opposite push after guard expires commits normally. */
        check_int(ptc_pin_stick_update(&stick, 0, 0, 80), -1,
            "guard window expires in neutral");
        check_int(ptc_pin_stick_update(&stick, -24000, -24000, 20), -1,
            "intentional opposite diagonal engages after guard");
        check_int(ptc_pin_stick_update(&stick, 0, 0, 20), 6,
            "intentional opposite diagonal commits six on release");

        /* Opening PIN with stick already tilted requires neutral before accepting input. */
        ptc_pin_stick_latch_current(&stick, 24000, 0);
        check_int(ptc_pin_stick_update(&stick, 24000, 0, 20), -1,
            "pre-latched off-center stick does not engage");
        check_int(ptc_pin_stick_update(&stick, 0, 0, 20), -1,
            "pre-latched stick returning to neutral emits no phantom digit");
        check_int(ptc_pin_stick_update(&stick, -24000, 24000, 20), -1,
            "fresh stroke after neutral engages normally");
        check_int(ptc_pin_stick_update(&stick, 0, 0, 20), 8,
            "fresh stroke commits eight on release");
    }
    check_int(ptc_overlay_pin_digit_from_direction(PTC_OVERLAY_BUTTON_LEFT), 7,
        "overlay PIN dpad left enters seven");
    check_int(ptc_overlay_pin_digit_from_direction(
        PTC_OVERLAY_BUTTON_UP | PTC_OVERLAY_BUTTON_RIGHT), -1,
        "overlay PIN ambiguous dpad direction enters nothing");

    check_int(ptc_overlay_direction_step(&repeat, PTC_OVERLAY_BUTTON_DOWN,
        PTC_OVERLAY_BUTTON_DOWN, 0), PTC_OVERLAY_BUTTON_DOWN,
        "stick first push moves once");
    check_int(ptc_overlay_direction_step(&repeat, 0, PTC_OVERLAY_BUTTON_DOWN, 399), 0,
        "stick hold waits before repeating");
    check_int(ptc_overlay_direction_step(&repeat, 0, PTC_OVERLAY_BUTTON_DOWN, 1),
        PTC_OVERLAY_BUTTON_DOWN, "stick repeats after 400 ms");
    check_int(ptc_overlay_direction_step(&repeat, 0, PTC_OVERLAY_BUTTON_DOWN, 179), 0,
        "stick repeat waits for its interval");
    check_int(ptc_overlay_direction_step(&repeat, 0, PTC_OVERLAY_BUTTON_DOWN, 1),
        PTC_OVERLAY_BUTTON_DOWN, "stick repeats after 180 ms");
    check_int(ptc_overlay_direction_step(&repeat, 0, PTC_OVERLAY_BUTTON_DOWN, 1000),
        PTC_OVERLAY_BUTTON_DOWN, "a delayed frame causes only one navigation step");
    check_int(ptc_overlay_direction_step(&repeat, 0, 0, 0), 0,
        "releasing stick clears repeat state");
    check_int(ptc_overlay_direction_step(&repeat, PTC_OVERLAY_BUTTON_UP | PTC_OVERLAY_BUTTON_RIGHT,
        PTC_OVERLAY_BUTTON_UP | PTC_OVERLAY_BUTTON_RIGHT, 0), 0,
        "diagonal stick movement cannot jump focus");
}

static void test_overlay_keypad_navigation(void)
{
    PtcOverlayInput input;
    int focus = -1;
    char code[PTC_OVERLAY_CODE_SYMBOLS + 1];
    const unsigned int down = PTC_OVERLAY_BUTTON_DOWN;
    const unsigned int right = PTC_OVERLAY_BUTTON_RIGHT;
    const unsigned int left = PTC_OVERLAY_BUTTON_LEFT;
    const unsigned int up = PTC_OVERLAY_BUTTON_UP;
    ptc_overlay_input_init(&input);
    (void)ptc_overlay_keypad_navigate(&input, &focus, right, 0, 0);
    for (int i = 0; i < 3; ++i)
        (void)ptc_overlay_keypad_navigate(&input, &focus, down, 0, 0);
    check_true(focus == -1 && input.cursor == 0,
        "code page reaches zero from 2 via 5 and 8 without entering the footer");
    (void)ptc_overlay_input_handle(&input, PTC_OVERLAY_BUTTON_A, 0, 0);
    check_true(ptc_overlay_input_format(&input, code, sizeof(code)) && strcmp(code, "0") == 0,
        "controller confirmation enters the selected zero");
    (void)ptc_overlay_keypad_navigate(&input, &focus, left, 0, 0);
    check_int(focus, 10, "zero moves left to adjacent backspace");
    (void)ptc_overlay_keypad_navigate(&input, &focus, up, 0, 0);
    check_true(focus == -1 && input.cursor == 7, "backspace returns to seven above it");
    (void)ptc_overlay_keypad_navigate(&input, &focus, down, 0, 0);
    check_int(focus, 10, "seven reaches backspace only after the third numeric row");
    (void)ptc_overlay_keypad_navigate(&input, &focus, right, 0, 0);
    check_true(focus == -1 && input.cursor == 0, "backspace moves right to zero");
    (void)ptc_overlay_keypad_navigate(&input, &focus, right, 0, 0);
    check_int(focus, 11, "zero moves right to clear");
    (void)ptc_overlay_keypad_navigate(&input, &focus, up, 0, 0);
    check_true(focus == -1 && input.cursor == 9, "clear returns to nine above it");
    (void)ptc_overlay_keypad_navigate(&input, &focus, down, 0, 0);
    check_int(focus, 11, "nine reaches clear");
    (void)ptc_overlay_keypad_navigate(&input, &focus, down, 0, 0);
    check_int(focus, 13, "fourth row clear reaches submit");
    (void)ptc_overlay_keypad_navigate(&input, &focus, left, 0, 0);
    check_int(focus, 12, "submit moves left to parent zone");
    (void)ptc_overlay_keypad_navigate(&input, &focus, up, 0, 0);
    check_int(focus, 10, "parent zone returns to backspace above it");
    (void)ptc_overlay_keypad_navigate(&input, &focus, down, 0, 0);
    check_int(focus, 12, "backspace reaches parent zone below it");
    (void)ptc_overlay_keypad_navigate(&input, &focus, right, 0, 0);
    check_int(focus, 13, "parent zone moves right to submit");
    (void)ptc_overlay_keypad_navigate(&input, &focus, up, 0, 0);
    check_true(focus == -1 && input.cursor == 0, "submit returns to zero above it");

    input.cursor = 2;
    (void)ptc_overlay_keypad_navigate(&input, &focus, down, down, 0);
    (void)ptc_overlay_keypad_navigate(&input, &focus, 0, down, 399);
    check_int(input.cursor, 5, "held direction waits before repeating");
    (void)ptc_overlay_keypad_navigate(&input, &focus, 0, down, 1);
    check_int(input.cursor, 8, "first repeat stays on third numeric row");
    (void)ptc_overlay_keypad_navigate(&input, &focus, 0, down, 180);
    check_true(focus == -1 && input.cursor == 0, "held direction also reaches zero");
    check_true(ptc_overlay_keypad_navigate(&input, &focus, down | right, down | right, 1000),
        "ambiguous directions are consumed before confirm handling");
    check_true(focus == -1 && input.cursor == 0 && input.length == 1,
        "diagonal input changes neither focus nor code");
    (void)ptc_overlay_keypad_navigate(&input, &focus, 0, 0, 0);
    (void)ptc_overlay_keypad_navigate(&input, &focus, 0, down, 180);
    check_true(focus == -1 && input.cursor == 0, "release resets the repeat delay");

    /* Traverse the production focus graph; every digit and visible action must
       be reachable without touch (including television output). */
    bool seen[14] = {false};
    int queue[14], count = 1;
    queue[0] = 1;
    seen[1] = true;
    const unsigned int directions[] = {up, down, left, right};
    for (int next = 0; next < count; ++next) {
        for (unsigned int i = 0; i < 4; ++i) {
            ptc_overlay_input_init(&input);
            focus = queue[next] < 10 ? -1 : queue[next];
            if (focus == -1) input.cursor = (unsigned int)queue[next];
            (void)ptc_overlay_keypad_navigate(&input, &focus, directions[i], 0, 0);
            int target = focus == -1 ? (int)input.cursor : focus;
            check_true(target >= 0 && target < 14, "keypad navigation stays inside visible focus targets");
            if (target >= 0 && target < 14 && !seen[target]) {
                seen[target] = true;
                queue[count++] = target;
            }
        }
    }
    check_int(count, 14, "all ten digits and four actions are controller reachable");
}

static void test_pending_redemption_recovery_marker(void)
{
    PtcMemStorage mem;
    PtcCompanionFileClient client;
    PtcPendingRedemption pending;
    PtcPendingRedemption loaded;
    bool found = false;
    char text[1024];
    ptc_mem_storage_init(&mem);
    ptc_companion_file_client_init(&client, "app", &mem.storage);
    memset(&pending, 0, sizeof(pending));
    snprintf(pending.request_id, sizeof(pending.request_id), "redeem-recovery-1");
    pending.confirmed_at = 100;
    pending.grant_minutes = 30;
    pending.before_remaining_available = true;
    pending.before_remaining_minutes = 20;
    pending.after_remaining_available = true;
    pending.after_remaining_minutes = 50;
    pending.effective_add_minutes = 30;
    check_int(ptc_companion_pending_redemption_save(&client, &pending), PTC_COMPANION_OK,
              "prepared redemption marker persisted");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/pending-redemption.json", text, sizeof(text)) &&
               strstr(text, "10514680") == NULL && strstr(text, "\"request_id\":\"redeem-recovery-1\"") != NULL,
               "redemption marker stores request identity without the code");
    check_int(ptc_companion_pending_redemption_load(&client, &loaded, &found), PTC_COMPANION_OK,
              "redemption marker reloads");
    check_true(found && loaded.grant_minutes == 30 && loaded.after_remaining_minutes == 50,
               "redemption preview snapshot survives restart");
    check_true(!ptc_companion_pending_redemption_has_submission(&client, &loaded),
               "prepared marker alone is not mistaken for submission");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/processing/redeem-recovery-1.json", "{}"),
               "seed durable request evidence");
    check_true(ptc_companion_pending_redemption_has_submission(&client, &loaded),
               "durable queue evidence recovers an interrupted acceptance reply");
    pending.submitted = true;
    check_int(ptc_companion_pending_redemption_save(&client, &pending), PTC_COMPANION_OK,
              "accepted redemption marker persisted");
    check_int(ptc_companion_pending_redemption_clear(&client), PTC_COMPANION_OK,
              "handled redemption marker cleared");
    found = true;
    check_int(ptc_companion_pending_redemption_load(&client, &loaded, &found), PTC_COMPANION_OK,
              "missing marker is a normal state");
    check_true(!found, "handled redemption is not recovered again");
}

static void test_overlay_layout_geometry(void)
{
    unsigned visited = 0;
    int action = PTC_OVERLAY_PARENT_ADD_MINUTES;
    for (int i = 0; i < PTC_OVERLAY_PARENT_ACTION_COUNT; ++i) {
        check_true(!(visited & (1u << action)), "overlay traversal visits each action once");
        visited |= 1u << action;
        int next = ptc_overlay_parent_action_move(action, 1);
        check_int(ptc_overlay_parent_action_move(next, -1), action, "overlay up reverses down in visual order");
        action = next;
    }
    check_int(visited, (1u << PTC_OVERLAY_PARENT_ACTION_COUNT) - 1u, "all seven overlay actions remain reachable");
    check_int(action, PTC_OVERLAY_PARENT_ADD_MINUTES, "overlay action traversal wraps");
    check_int(ptc_overlay_parent_action_move(PTC_OVERLAY_PARENT_WAIVE_DOCK, 1),
        PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP, "TV waiver precedes skip-undo actions");
    const int prioritized = PTC_OVERLAY_PARENT_WAIVE_DOCK;
    check_int(ptc_overlay_parent_action_at(0, prioritized), prioritized, "active waiver moves to the first slot");
    check_int(ptc_overlay_parent_action_at(1, prioritized), PTC_OVERLAY_PARENT_ADD_MINUTES, "quick add follows the promoted action");
    check_int(ptc_overlay_parent_action_move_with_priority(PTC_OVERLAY_PARENT_ADD_MINUTES, -1, prioritized),
        prioritized, "up from quick add follows the visible order");
    check_int(ptc_overlay_parent_action_at(PTC_OVERLAY_PARENT_ACTION_COUNT - 1, prioritized),
        PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP, "school skip undo stays last after promotion");
    PtcOverlayRect viewport = ptc_overlay_rect(16, 104, 416, 452);
    PtcOverlayRect first = ptc_overlay_rect(20, 104, 404, 104);
    PtcOverlayRect last = ptc_overlay_rect(20, 1004, 404, 156);
    int maximum = ptc_overlay_scroll_max(last.y + last.h - viewport.y, viewport.h);
    check_int(maximum, 604, "scroll maximum comes from actual content height");
    check_int(ptc_overlay_scroll_max(104, 452), 0, "short content needs no scrolling");
    PtcOverlayPageLayout snap = {0};
    snap.viewport = viewport;
    snap.scroll_max = 604;
    snap.actions[4] = ptc_overlay_rect(20, 304, 404, 90);
    check_int(ptc_overlay_snap_parent_scroll(&snap, 220), 200, "snap shows the whole leading action");
    check_int(ptc_overlay_snap_parent_scroll(&snap, 272), 290, "snap crosses a card scrolled mostly out of view");
    check_int(ptc_overlay_snap_parent_scroll(&snap, 294), 294, "group gaps keep their scroll position");
    check_int(ptc_overlay_snap_parent_scroll(&snap, 604), 604, "end of the list remains reachable");
    PtcOverlayGesture gesture = {0};
    PtcOverlayGestureEvent touch = ptc_overlay_gesture_update(&gesture, true, 30, 300, 1, viewport);
    check_true(!touch.clicked, "touch-down never executes an action");
    touch = ptc_overlay_gesture_update(&gesture, false, 0, 0, 1, viewport);
    check_true(touch.clicked && touch.x == 30 && touch.y == 300,
        "a stationary touch clicks its original location on release");
    (void)ptc_overlay_gesture_update(&gesture, true, 30, 300, 1, viewport);
    touch = ptc_overlay_gesture_update(&gesture, true, 30, 260, 1, viewport);
    check_int(touch.scroll_delta, 40, "upward drag scrolls the content down");
    touch = ptc_overlay_gesture_update(&gesture, false, 0, 0, 1, viewport);
    check_true(!touch.clicked, "drag release cannot activate a card or confirmation");
    (void)ptc_overlay_gesture_update(&gesture, true, 30, 580, 1, viewport);
    touch = ptc_overlay_gesture_update(&gesture, true, 30, 300, 1, viewport);
    check_int(touch.scroll_delta, 0, "drag beginning on a fixed button cannot scroll content");
    touch = ptc_overlay_gesture_update(&gesture, false, 0, 0, 1, viewport);
    check_true(!touch.clicked, "drag from a fixed button cannot become a click");
    (void)ptc_overlay_gesture_update(&gesture, true, 30, 300, 1, viewport);
    touch = ptc_overlay_gesture_update(&gesture, false, 0, 0, 2, viewport);
    check_true(!touch.clicked, "page transition cancels a pending touch");
    check_int(ptc_overlay_scroll_to_rect(viewport, first, maximum, maximum), 0,
        "navigation to the first card restores the top");
    check_int(ptc_overlay_scroll_to_rect(viewport, last, 0, maximum), maximum,
        "navigation to the last card reveals its full height");
    check_true(ptc_overlay_scrolled_hit(viewport, last, maximum, 30, 500),
        "scrolled touch maps to the visible card");
    check_true(!ptc_overlay_scrolled_hit(viewport, last, maximum, 30, 560),
        "clipped card cannot intercept the fixed footer");
    check_true(!ptc_overlay_scrolled_hit(viewport, first, maximum, 30, 110),
        "offscreen card cannot receive a touch");
    check_true(!ptc_overlay_scrolled_hit(viewport, first, 0, 30, 103),
        "card cannot intercept the fixed heading");
    check_int(PTC_OVERLAY_FONT_SECONDARY, 24, "overlay supporting text uses large type");
    check_int(PTC_OVERLAY_FONT_BODY_LG, 32, "confirmation explanations approach twice the old size");
    check_int(PTC_OVERLAY_FONT_CODE, 40, "code slot digits use their own large token");
    PtcOverlayRect first_slot = ptc_overlay_code_slot_rect(16, 12, 416, 0);
    PtcOverlayRect last_slot = ptc_overlay_code_slot_rect(16, 12, 416, 7);
    PtcOverlayRect fourth_slot = ptc_overlay_code_slot_rect(16, 12, 416, 3);
    PtcOverlayRect fifth_slot = ptc_overlay_code_slot_rect(16, 12, 416, 4);
    check_int(fifth_slot.x - fourth_slot.x - fourth_slot.w, 14, "code groups have a visible center gap");
    check_int(first_slot.x - 16, 432 - last_slot.x - last_slot.w, "both code groups fit with symmetric margins");
    check_int(PTC_OVERLAY_SLOT_H, 64, "code slots have room for 40px digits");
    check_int(PTC_OVERLAY_SLOT_Y, 112, "code slots sit below the path header with breathing room");
    check_int(PTC_OVERLAY_KEYPAD_Y, 264, "keypad starts below count and date");
    check_int(PTC_OVERLAY_RAIL_Y, 575, "footer rail starts at 587 absolute");
    check_int(PTC_OVERLAY_RAIL_BOTTOM, 627, "footer rail ends at 639 absolute");
    check_int(PTC_OVERLAY_VIEWPORT_BOTTOM, 567, "rail viewport ends at 579 absolute");
    check_int(PTC_OVERLAY_FULL_VIEWPORT_BOTTOM, 627, "full viewport ends at 639 absolute");
    check_true(PTC_OVERLAY_FOOTER_SAFE_X >= 150, "footer action slot clears libtesla x<150 touch-back zone");
    check_int(PTC_OVERLAY_SUBMIT_Y, PTC_OVERLAY_RAIL_Y, "submit shares the unified footer rail");
    check_int(PTC_OVERLAY_SUBMIT_H, PTC_OVERLAY_RAIL_H, "submit matches the unified rail height");
    check_true(PTC_OVERLAY_SLOT_Y + PTC_OVERLAY_SLOT_H < PTC_OVERLAY_KEYPAD_Y,
        "input count and date fit between slots and keypad");
    check_true(PTC_OVERLAY_KEYPAD_Y - (PTC_OVERLAY_SLOT_Y + PTC_OVERLAY_SLOT_H) >= 72,
        "slot-to-keypad band comfortably fits count and console date");
    check_true(PTC_OVERLAY_KEYPAD_Y + 3 * PTC_OVERLAY_KEY_ROW_STEP + PTC_OVERLAY_KEY_H <=
        PTC_OVERLAY_VIEWPORT_BOTTOM, "keypad ends cleanly above the footer rail");
    const int keypad_origin_y = PTC_OVERLAY_CONTENT_Y;
    for (unsigned i = 0; i < PTC_OVERLAY_KEY_COUNT; ++i) {
        PtcOverlayRect key = ptc_overlay_key_rect(16, keypad_origin_y, i);
        check_int(key.w, 124, "keypad key width stays comfortable");
        check_int(key.h, 64, "keypad key height uses the reclaimed vertical room");
        check_true(key.y + key.h <= keypad_origin_y + PTC_OVERLAY_VIEWPORT_BOTTOM,
            "all ten digit keys end above the footer rail");
        check_true(ptc_overlay_rect_contains(key, key.x + key.w - 1, key.y + key.h - 1),
            "visible key edges receive touches");
        check_true(!ptc_overlay_rect_contains(key, key.x + key.w, key.y),
            "key touch target ends at the visible edge");
    }
    PtcOverlayRect parent = ptc_overlay_keypad_nav_parent_rect(16, keypad_origin_y, 416);
    PtcOverlayRect submit = ptc_overlay_submit_rect(16, keypad_origin_y, 416);
    check_int(parent.y, submit.y, "parent zone and submit share the unified rail row");
    check_true(parent.x + parent.w < submit.x, "rail buttons remain cleanly separated");
    check_int(submit.y + submit.h, 639, "fixed keypad buttons align with the rail bottom");
    check_true(submit.y + submit.h <= PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_CONTENT_H,
        "fixed keypad buttons stay above the Tesla footer");
    check_true(ptc_overlay_remaining_refresh_pending(true, true),
        "submitted code never displays stale remaining time as final");
    check_true(!ptc_overlay_remaining_refresh_pending(true, false), "ordinary refresh keeps its status behavior");
    check_int(ptc_overlay_preview_visual_level(true, 30, false, false), PTC_OVERLAY_PREVIEW_NEUTRAL,
        "normal redemption preview remains neutral");
    check_int(ptc_overlay_preview_visual_level(true, 30, true, false), PTC_OVERLAY_PREVIEW_WARNING,
        "capped redemption preview remains a warning");
    check_int(ptc_overlay_preview_visual_level(false, 0, false, false), PTC_OVERLAY_PREVIEW_DANGER,
        "unknown redemption still requires a hold");
    check_int(ptc_overlay_preview_visual_level(true, 0, false, false), PTC_OVERLAY_PREVIEW_DANGER,
        "zero redemption still requires a hold");
    check_int(ptc_overlay_preview_visual_level(true, 30, false, true), PTC_OVERLAY_PREVIEW_DANGER,
        "unlimited to limited redemption still requires a hold");
}

static void test_overlay_eye_care_display(void)
{
    PtcCompanionResultSummary s = {0};
    PtcOverlayEyeCareDisplay eye;
    s.valid = s.eye_care_available = s.eye_care_enabled = true;
    s.eye_care_play_minutes = 40;
    s.eye_care_rest_minutes = 10;
    s.eye_care_used_minutes = 15;
    snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "playing");
    ptc_overlay_project_eye_care(&s, true, 0, &eye);
    check_true(strstr(eye.compact, "25") && strstr(eye.detail, "40") && strstr(eye.detail, "10"),
        "overlay shows confirmed play minutes and configured cycle");
    char before[160];
    snprintf(before, sizeof(before), "%s", eye.compact);
    ptc_overlay_project_eye_care(&s, true, 29, &eye);
    check_true(strcmp(before, eye.compact) == 0 && !eye.warning,
        "overlay never decrements play usage with wall clock");
    snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "resting");
    s.eye_care_break_id = 123;
    s.eye_care_rest_remaining_seconds = 65;
    ptc_overlay_project_eye_care(&s, true, 6, &eye);
    check_true(eye.rest_seconds == 59 && strstr(eye.compact, "00:59") && eye.warning,
        "overlay rest countdown subtracts confirmed snapshot age");
    ptc_overlay_project_eye_care(&s, true, 65, &eye);
    check_true(eye.rest_seconds == -1 && strcmp(eye.compact, ptc_ui_text(PTC_UI_T_POLICY_BOUNDARY)) == 0,
        "rest expiry waits for backend instead of claiming unlocked");
    ptc_overlay_project_eye_care(&s, false, 6, &eye);
    check_true(eye.rest_seconds == -1 && !eye.detail[0], "unusable eye snapshot hides countdown and rule");
    s.eye_care_rest_remaining_seconds = 600;
    ptc_overlay_project_eye_care(&s, true, 121, &eye);
    check_true(eye.rest_seconds == 479 && strstr(eye.compact, "07:59"),
        "known rest deadline continues beyond freshness thresholds");
    ptc_overlay_project_eye_care(&s, true, -1, &eye);
    check_true(eye.rest_seconds == -1, "clock rollback cannot manufacture eye countdown");
    s.eye_care_break_id = 0;
    ptc_overlay_project_eye_care(&s, true, 6, &eye);
    check_true(eye.rest_seconds == -1, "missing rest instance cannot show countdown");
    snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "paused");
    ptc_overlay_project_eye_care(&s, true, 0, &eye);
    check_true(strcmp(eye.compact, ptc_ui_text(PTC_UI_T_OVERLAY_EYE_PAUSED)) == 0,
        "higher priority limits show paused eye cycle");
    snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "playing");
    s.eye_care_used_minutes = 40;
    ptc_overlay_project_eye_care(&s, true, 0, &eye);
    check_true(strcmp(eye.compact, ptc_ui_text(PTC_UI_T_POLICY_BOUNDARY)) == 0,
        "play boundary needs refresh, not a fabricated rest instance");
    s.eye_care_enabled = false;
    snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "off");
    ptc_overlay_project_eye_care(&s, true, 0, &eye);
    check_true(strcmp(eye.compact, ptc_ui_text(PTC_UI_T_CURRENTLY_OFF)) == 0 && !eye.warning,
        "confirmed disabled eye care is explicit");
    s.eye_care_phase[0] = '\0';
    ptc_overlay_project_eye_care(&s, true, 0, &eye);
    check_true(eye.warning && strcmp(eye.compact, ptc_ui_text(PTC_UI_T_POLICY_BOUNDARY)) == 0,
        "legacy missing eye fields are unknown, not disabled");

    PtcResultState state;
    char json[8192];
    ptc_result_state_default(&state, 2380);
    state.day_index = 2380;
    state.eye_care_enabled = true;
    state.eye_care_phase = "playing";
    check_true(ptc_result_ok_json(json, sizeof(json), "eye-display", "status", "release",
        false, &state, 1000) == 0 && ptc_companion_result_summary_parse(json, &s) && s.eye_care_available,
        "wire parser records complete eye-care fields");
    cJSON *root = cJSON_Parse(json);
    cJSON *wire = cJSON_GetObjectItemCaseSensitive(root, "state");
    cJSON *cycle = cJSON_GetObjectItemCaseSensitive(wire, "eye_care");
    cJSON_DeleteItemFromObjectCaseSensitive(cycle, "used_minutes");
    check_true(cJSON_PrintPreallocated(root, json, sizeof(json), false) &&
        ptc_companion_result_summary_parse(json, &s) && !s.eye_care_available,
        "missing cycle usage cannot be treated as zero minutes");
    ptc_overlay_project_eye_care(&s, true, 0, &eye);
    check_true(eye.warning && !eye.detail[0] && strcmp(eye.compact, ptc_ui_text(PTC_UI_T_POLICY_BOUNDARY)) == 0,
        "partial wire cycle suppresses fabricated play countdown");
    cJSON_Delete(root);
}

static void test_overlay_countdown_expiry(void)
{
    PtcCompanionResultSummary s = {0};
    PtcPolicyCountdown countdown;
    PtcOverlayCountdownWatch watch;

    /* Eye-care rest is the countdown the child sees run down. */
    s.valid = s.eye_care_available = s.eye_care_enabled = true;
    s.day_index = 2380;
    s.local_clock_available = true;
    s.completed_at = 1783526400;
    s.local_second_of_day = 720;
    s.eye_care_break_id = 77;
    s.eye_care_rest_minutes = 10;
    snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "resting");
    s.eye_care_rest_remaining_seconds = 120;
    ptc_policy_status_countdown(&s, true, 30, -1, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_EYE_REST, "resting eye care exposes its rest countdown");
    check_int(countdown.seconds, 90, "rest countdown subtracts the confirmed snapshot age");
    check_true(countdown.instance_id == 77, "rest countdown binds its break instance");
    ptc_policy_status_countdown(&s, true, 120, -1, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_EYE_REST, "a recognized rest instance stays identified at zero");
    check_int(countdown.seconds, 0, "an elapsed rest instance reports zero, never a negative countdown");
    ptc_policy_status_countdown(&s, true, 500, -1, &countdown);
    check_int(countdown.seconds, 0, "a long-past rest instance still reports zero, not a wrapped value");
    s.eye_care_rest_remaining_seconds = -1;
    ptc_policy_status_countdown(&s, true, 30, -1, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE, "unknown rest remaining seconds are not counted down");
    s.eye_care_rest_remaining_seconds = 86401;
    ptc_policy_status_countdown(&s, true, 30, -1, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE, "implausible rest remaining seconds are rejected");
    s.eye_care_rest_remaining_seconds = 120;
    s.eye_care_break_id = 0;
    ptc_policy_status_countdown(&s, true, 30, -1, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE, "missing break instance cannot carry a countdown");
    s.eye_care_break_id = 77;
    ptc_policy_status_countdown(&s, false, 30, 30, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE, "unusable snapshot cannot carry a countdown");
    ptc_policy_status_countdown(&s, true, -1, 0, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE, "clock rollback cannot carry a countdown");

    /* Bedtime ends at a known local second and must survive status staleness. */
    memset(&s, 0, sizeof(s));
    s.valid = s.bedtime_available = s.bedtime_enabled = s.bedtime_active = true;
    s.day_index = 2380;
    s.local_clock_available = true;
    s.completed_at = 1783526400;
    s.local_second_of_day = 1259 * 60 + 15;
    s.bedtime_start_day_index = 2380;
    s.bedtime_start_minute = 1260;
    s.bedtime_end_minute = 420;
    s.bedtime_window_instance_id = (2380ULL << 16) | 1260;
    ptc_policy_status_countdown(&s, true, 0, 0, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_BEDTIME_END, "running bedtime exposes its window end");
    check_int(countdown.seconds, 10 * 3600 + 45, "bedtime countdown ends at the window end second");
    ptc_policy_status_countdown(&s, true, 0, 45, &countdown);
    check_int(countdown.seconds, 10 * 3600, "bedtime countdown subtracts snapshot age");
    check_true(countdown.instance_id == s.bedtime_window_instance_id,
        "bedtime countdown binds its window instance");
    s.bedtime_skipped = true;
    ptc_policy_status_countdown(&s, true, 0, 0, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE, "a skipped window ends without a countdown");
    s.bedtime_skipped = false;
    s.bedtime_window_instance_id = 123;
    ptc_policy_status_countdown(&s, true, 0, 45, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE,
        "a window whose instance does not match its bounds is not counted down");
    s.bedtime_window_instance_id = (2380ULL << 16) | 1260;
    s.local_clock_available = false;
    ptc_policy_status_countdown(&s, true, 0, 45, &countdown);
    check_int(countdown.kind, PTC_POLICY_COUNTDOWN_NONE,
        "missing local clock cannot invent a bedtime end");

    /* One refresh per countdown instance, re-armed by the next real countdown. */
    ptc_overlay_countdown_watch_init(&watch);
    check_true(!ptc_overlay_countdown_watch_elapsed(&watch, 0, -1), "no countdown never fires");
    check_true(!ptc_overlay_countdown_watch_elapsed(&watch, 0, 0), "no countdown never fires at zero either");
    check_true(!ptc_overlay_countdown_watch_elapsed(&watch, 77, 90), "a running countdown only arms");
    check_true(ptc_overlay_countdown_watch_elapsed(&watch, 77, 0), "the same instance fires once at zero");
    check_true(!ptc_overlay_countdown_watch_elapsed(&watch, 77, 0), "a fired instance never fires twice");
    check_true(!ptc_overlay_countdown_watch_elapsed(&watch, 78, 0),
        "another instance cannot borrow a fired countdown");
    check_true(!ptc_overlay_countdown_watch_elapsed(&watch, 77, 30), "a re-observed countdown re-arms");
    check_true(ptc_overlay_countdown_watch_elapsed(&watch, 77, 0), "the re-armed countdown fires again");
    ptc_overlay_countdown_watch_init(&watch);
    check_true(!ptc_overlay_countdown_watch_elapsed(&watch, 5, 0),
        "a zero countdown never observed running cannot fire");

    /* The new origin keeps its own auditable bit in the trace schema. */
    check_int(PTC_UI_STATUS_COUNTDOWN_END, 32, "countdown origin keeps a distinct bit");
}

static void test_overlay_child_quota_and_restriction_details(void)
{
    char label[32], val[32], note[128], line[128];
    PtcCompanionResultSummary summary;

    /* 1. 规则来源友好标签映射 */
    check_true(strcmp(ptc_overlay_rule_source_label("weekly"), "周计划") == 0,
        "rule source weekly maps to 周计划");
    check_true(strcmp(ptc_overlay_rule_source_label("today_override"), "今日调整") == 0,
        "rule source today_override maps to 今日调整");
    check_true(strcmp(ptc_overlay_rule_source_label("scheduled_override"), "指定日期额度") == 0,
        "rule source scheduled_override maps to 指定日期额度");
    check_true(strcmp(ptc_overlay_rule_source_label("statutory_holiday"), "法定假日") == 0,
        "rule source statutory_holiday maps to 法定假日");
    check_true(strcmp(ptc_overlay_rule_source_label("makeup_workday"), "调休工作日") == 0,
        "rule source makeup_workday maps to 调休工作日");
    check_true(strcmp(ptc_overlay_rule_source_label(""), "常规计划") == 0,
        "empty rule source fallback to 常规计划");

    /* 2. 今日总额度拆分展示 (用于顶部横幅) */
    memset(&summary, 0, sizeof(summary));
    ptc_overlay_format_child_quota_parts(&summary, label, sizeof(label), val, sizeof(val), note, sizeof(note));
    check_true(strcmp(label, "今日总额度") == 0 && strcmp(val, "-- 分钟") == 0,
        "invalid summary shows fallback total quota");

    summary.valid = true;
    summary.unrestricted_today = 1;
    summary.played_minutes_available = true;
    summary.played_minutes = 25;
    ptc_overlay_format_child_quota_parts(&summary, label, sizeof(label), val, sizeof(val), note, sizeof(note));
    check_true(strcmp(val, "不限时") == 0 && strstr(note, "25") != NULL,
        "unrestricted today shows 不限时 with played note");

    summary.unrestricted_today = 0;
    summary.eye_care_unlimited_capped = true;
    ptc_overlay_format_child_quota_parts(&summary, label, sizeof(label), val, sizeof(val), note, sizeof(note));
    check_true(strcmp(val, "不限时") == 0 && strstr(note, "24 小时") != NULL,
        "eye care temporary 1440-minute target retains original unlimited label");
    summary.eye_care_unlimited_capped = false;

    summary.unrestricted_today = 0;
    summary.remaining_available = true;
    summary.remaining_minutes = 45;
    summary.played_minutes = 15;
    summary.daily_rule_available = true;
    summary.daily_rule_minutes = 60;
    ptc_overlay_format_child_quota_parts(&summary, label, sizeof(label), val, sizeof(val), note, sizeof(note));
    check_true(strcmp(val, "60 分钟") == 0 && strstr(note, "15") != NULL,
        "total quota uses authoritative daily rule");
    summary.remaining_minutes = 0;
    summary.played_minutes = 100;
    ptc_overlay_format_child_quota_parts(&summary, label, sizeof(label), val, sizeof(val), note, sizeof(note));
    check_true(strcmp(val, "60 分钟") == 0, "excess consumption does not inflate displayed quota");
    summary.dock_unlimited_capped = true;
    ptc_overlay_format_child_quota_parts(&summary, label, sizeof(label), val, sizeof(val), note, sizeof(note));
    check_true(strcmp(val, "不限时") == 0, "dock-only proxy remains unlimited in Overlay");

    /* 3. 受限时间与护眼提醒 (用于 cy + 94 引导行) */
    memset(&summary, 0, sizeof(summary));
    summary.valid = true;
    summary.day_index = 2380;
    summary.bedtime_active = true;
    summary.bedtime_skipped = false;
    ptc_overlay_format_child_restriction_guidance(&summary, line, sizeof(line));
    check_true(strstr(line, "就寝限制生效中") != NULL,
        "bedtime active shows prominent restriction guidance");

    summary.bedtime_active = false;
    summary.school.current.active = true;
    ptc_overlay_format_child_restriction_summary(&summary, line, sizeof(line));
    check_true(strstr(line, "上课限制生效中") != NULL && strstr(line, "就寝") == NULL,
        "school active summary identifies school block without mislabeling bedtime");
    ptc_overlay_format_child_restriction_detail(&summary, line, sizeof(line));
    check_true(strstr(line, "上课限制生效中") != NULL && strstr(line, "就寝") == NULL,
        "school active detail identifies school block without mislabeling bedtime");
    summary.school.current.active = false;

    summary.eye_care_enabled = true;
    summary.eye_care_rest_remaining_seconds = 119;
    snprintf(summary.eye_care_phase, sizeof(summary.eye_care_phase), "resting");
    ptc_overlay_format_child_restriction_guidance(&summary, line, sizeof(line));
    check_true(strstr(line, "正在护眼休息") != NULL && strstr(line, "2 分钟") != NULL,
        "eye care break guidance shows rounded remaining time");
    summary.remaining_available = true;
    summary.remaining_minutes = 0;
    ptc_overlay_format_child_restriction_detail(&summary, line, sizeof(line));
    check_true(strstr(line, "正在护眼休息") != NULL && strstr(line, "今日额度") == NULL,
        "eye care restriction detail does not mislabel a blocked PCTL day as daily exhaustion");
    summary.eye_care_enabled = false;
    summary.remaining_available = false;

    summary.bedtime_skipped = true;
    ptc_overlay_format_child_restriction_guidance(&summary, line, sizeof(line));
    check_true(strstr(line, "今晚就寝限制已跳过") != NULL,
        "bedtime skipped notes that bedtime restriction will not trigger tonight");

    summary.bedtime_skipped = false;
    summary.remaining_available = true;
    summary.remaining_minutes = 0;
    summary.daily_restriction_active = true;
    summary.daily_buffer_available = true;
    summary.daily_buffer_minutes = 15;
    ptc_overlay_format_child_restriction_guidance(&summary, line, sizeof(line));
    check_true(strstr(line, "今日额度已耗尽") != NULL && strstr(line, "15 分钟") != NULL,
        "exhausted allowance with available buffer guides child to claim buffer");

    summary.daily_restriction_active = false;
    summary.remaining_minutes = 40;
    summary.bedtime_next_available = true;
    summary.bedtime_next_start_day_index = 2380;
    summary.bedtime_next_start_minute = 21 * 60 + 30;
    ptc_overlay_format_child_restriction_guidance(&summary, line, sizeof(line));
    check_true(strstr(line, "今晚 21:30") != NULL && strstr(line, "限制使用") != NULL,
        "tonight bedtime informs child of exact cutoff time");

    summary.bedtime_next_start_day_index = 2381;
    ptc_overlay_format_child_restriction_guidance(&summary, line, sizeof(line));
    check_true(strstr(line, "明晚 21:30") != NULL,
        "tomorrow bedtime indicates 明晚");

    /* 4. 折叠状态栏精简受限提炼 */
    summary.bedtime_next_start_day_index = 2380;
    ptc_overlay_format_child_restriction_summary(&summary, line, sizeof(line));
    check_true(strstr(line, "今晚 21:30 起限制使用") != NULL,
        "collapsed status bar highlights tonight bedtime restriction");

    summary.bedtime_next_available = false;
    summary.unrestricted_today = 1;
    ptc_overlay_format_child_restriction_summary(&summary, line, sizeof(line));
    check_true(strstr(line, "今日不限时") != NULL,
        "collapsed status bar notes unrestricted status when no bedtime configured");

    /* 5. 展开状态栏详细受限规则与缓冲状态 */
    summary.unrestricted_today = 0;
    summary.bedtime_next_available = true;
    summary.bedtime_next_start_day_index = 2380;
    summary.bedtime_next_start_minute = 21 * 60;
    ptc_overlay_format_child_restriction_detail(&summary, line, sizeof(line));
    check_true(strstr(line, "今晚 21:00 起限制使用") != NULL && strstr(line, "额度用完后限制使用") != NULL,
        "expanded detail explains both allowance exhaustion and bedtime cutoff");

    ptc_overlay_format_child_buffer_status(&summary, line, sizeof(line));
    check_true(strstr(line, "+15 分钟可用") != NULL,
        "buffer status shows available minutes");

    summary.daily_buffer_available = false;
    summary.daily_buffer_claimed = true;
    ptc_overlay_format_child_buffer_status(&summary, line, sizeof(line));
    check_true(strstr(line, "今日已使用") != NULL,
        "buffer status notes already claimed today");
}


static void seed_release_setup(PtcMemStorage *mem)
{
    const char *rules =
        "{\"version\":1,\"week\":[{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":0}],\"today_override_present\":false}";
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/config.json",
        "{\"version\":1,\"device_id\":\"kid-switch\",\"max_add_minutes\":240}"), "seed release config");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/credentials.json",
        "{\"version\":1,\"grant_secret\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}"),
        "seed generated credentials");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/auth.json",
        "{\"version\":1,\"pin_hash\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",\"pin_salt\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"}"),
        "seed configured PIN");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/rules.json", rules), "seed weekly plan");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"unconfigured\",\"compatibility_status\":\"pending\",\"restriction_cleared\":false,"
        "\"snapshot_available\":false,\"activate_after\":0,\"last_error\":\"\"}"), "seed setup");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/build.json",
        "{\"playwise_version\":\"" PLAYWISE_VERSION "\",\"profile\":\"release\","
        "\"release_id\":\"playwise-" PLAYWISE_VERSION "+test\"}"), "seed build manifest");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/environment.json",
        "{\"read_ok\":true,\"hos\":\"22.5.0\",\"firmware_hash\":\"test-hash\",\"model\":\"mariko-oled\",\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"}"),
        "seed verified environment");
}

static void seed_active_buffer_fixture(PtcMemStorage *mem, PtcPctlStub *pctl,
    PtcFakeTime *fake_time, PtcSysmodule *sysmodule, uint16_t weekly_minutes,
    uint16_t buffer_minutes, bool limited_today)
{
    char rules[2048];
    ptc_mem_storage_init(mem);
    ptc_pctl_stub_init(pctl);
    pctl->model_elapsed_time = true;
    pctl->configured_minutes = weekly_minutes;
    pctl->played_minutes_today = 20;
    pctl->status.limited_today = limited_today;
    pctl->status.unrestricted_today = !limited_today;
    pctl->status.remaining_available = limited_today;
    pctl->status.remaining_minutes = limited_today && weekly_minutes > 20u
        ? weekly_minutes - 20u : 0u;
    pctl->status.configured_minutes_available = limited_today;
    pctl->status.configured_minutes = limited_today ? weekly_minutes : 0u;
    pctl->status.play_timer_enabled = true;
    ptc_fake_time_init(fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(sysmodule, "app", &mem->storage, &pctl->pctl, &fake_time->provider);
    seed_release_setup(mem);
    snprintf(rules, sizeof(rules),
        "{\"version\":1,\"week\":[{\"mode\":\"limit\",\"minutes\":%u},"
        "{\"mode\":\"limit\",\"minutes\":%u},{\"mode\":\"limit\",\"minutes\":%u},"
        "{\"mode\":\"limit\",\"minutes\":%u},{\"mode\":\"limit\",\"minutes\":%u},"
        "{\"mode\":\"limit\",\"minutes\":%u},{\"mode\":\"limit\",\"minutes\":%u}],"
        "\"today_override_present\":false,\"scheduled_override_enabled\":false,"
        "\"daily_buffer_minutes\":%u}",
        weekly_minutes, weekly_minutes, weekly_minutes, weekly_minutes,
        weekly_minutes, weekly_minutes, weekly_minutes, buffer_minutes);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/rules.json", rules),
        "seed autonomy rules");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\","
        "\"restriction_cleared\":true,\"snapshot_available\":true,\"activate_after\":0,"
        "\"last_error\":\"\"}"), "seed active setup for autonomy");
}

static void test_serial_rules_cas(void)
{
    static const struct { const char *type, *payload; } stale[] = {
        {"set_today_limit", "{\"minutes\":100}"},
        {"disable_today_limit", "{}"},
        {"set_school_policy", "{\"school\":{\"enabled\":false,\"pause_on_holidays\":false,"
            "\"days\":[[],[],[],[],[],[],[]],\"date\":{\"mode\":0,\"start\":0,\"end\":0,\"windows\":[]}}}"},
        {"set_dock_policy", "{\"force_docked\":false,\"undocked_limit_enabled\":false,\"undocked_daily_minutes\":45}"},
    };
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime clock;
    PtcSysmodule core;
    char rules[6145], committed[6145], receipt[8193], hash[65], request[768];
    seed_active_buffer_fixture(&mem, &pctl, &clock, &core, 60, 10, true);
    const PtcStorageVTable *ops = mem.storage.vtable;
    check_true(ops->read_text(&mem.storage, "app/rules.json", rules, sizeof(rules)) &&
        ptc_remote_sha256_hex((const uint8_t *)rules, strlen(rules), hash), "hash original rules bytes");
    snprintf(request, sizeof(request), "{\"version\":1,\"request_id\":\"cas-ok\",\"type\":\"set_today_limit\","
        "\"created_at\":1,\"expected_rules_sha256\":\"%s\",\"payload\":{\"minutes\":90}}", hash);
    PtcStorageVTable text_only = *ops;
    text_only.read_range = NULL;
    mem.storage.vtable = &text_only;
    check_true(ops->write_text_atomic(&mem.storage, "app/inbox/pending/cas-ok.json", request), "queue matching CAS");
    check_int(ptc_sysmodule_process_all(&core), 1, "matching CAS processes with read_text fallback");
    mem.storage.vtable = ops;
    check_true(ops->read_text(&mem.storage, "app/results/cas-ok.json", receipt, sizeof(receipt)) &&
        strstr(receipt, "\"status\":\"ok\""), "matching CAS succeeds");
    check_true(ops->read_text(&mem.storage, "app/rules.json", committed, sizeof(committed)) &&
        strstr(committed, "\"today_override_minutes\":90"), "matching CAS writes new rules");
    check_true(pctl.apply_target_calls > 0, "matching CAS applies target");
    unsigned writes = pctl.apply_target_calls, starts = pctl.start_timer_calls;
    for (size_t i = 0; i < sizeof(stale) / sizeof(stale[0]); ++i) {
        char path[128];
        snprintf(request, sizeof(request), "{\"version\":1,\"request_id\":\"stale-%s\",\"type\":\"%s\","
            "\"created_at\":1,\"expected_rules_sha256\":\"%s\",\"payload\":%s}",
            stale[i].type, stale[i].type, hash, stale[i].payload);
        snprintf(path, sizeof(path), "app/inbox/pending/stale-%s.json", stale[i].type);
        check_true(ops->write_text_atomic(&mem.storage, path, request), "queue stale CAS");
        mem.fail_write_path_contains_once = "recovery/active/";
        check_int(ptc_sysmodule_process_all(&core), 1, "stale CAS processes");
        snprintf(path, sizeof(path), "app/results/stale-%s.json", stale[i].type);
        check_true(ops->read_text(&mem.storage, path, receipt, sizeof(receipt)) &&
            strstr(receipt, "\"code\":606,\"reason\":\"remote_rules_conflict\""), stale[i].type);
        check_true(ops->read_text(&mem.storage, "app/rules.json", rules, sizeof(rules)) &&
            strcmp(rules, committed) == 0, "stale CAS preserves rules byte for byte");
        check_true(mem.fail_write_path_contains_once && !ops->exists(&mem.storage, "app/recovery/active/meta.json"),
            "stale CAS never opens a recovery transaction");
        check_int(pctl.apply_target_calls, writes, "stale CAS performs no PCTL write");
        check_int(pctl.start_timer_calls, starts, "stale CAS never starts the timer");
        check_true(!pctl.restore_called && !pctl.timer_stopped, "stale CAS never restores or stops the timer");
    }
    memset(rules, ' ', sizeof(rules));
    check_true(ptc_remote_sha256_hex((const uint8_t *)rules, sizeof(rules) - 1u, hash),
        "hash the truncated prefix for the oversized rules fixture");
    check_true(ptc_mem_storage_write_bytes(&mem, "app/rules.json", rules, sizeof(rules)), "seed oversized rules");
    snprintf(request, sizeof(request), "{\"version\":1,\"request_id\":\"cas-read\",\"type\":\"set_today_limit\","
        "\"created_at\":1,\"expected_rules_sha256\":\"%s\",\"payload\":{\"minutes\":100}}", hash);
    check_true(ops->write_text_atomic(&mem.storage, "app/inbox/pending/cas-read.json", request), "queue oversized CAS");
    check_int(ptc_sysmodule_process_all(&core), 1, "oversized CAS processes");
    check_true(ops->read_text(&mem.storage, "app/results/cas-read.json", receipt, sizeof(receipt)) &&
        strstr(receipt, "\"code\":500,\"reason\":\"storage_read_failed\""), "oversized rules fail before comparison");
    check_true(mem.fail_write_path_contains_once, "an oversized rules file never starts recovery");
    check_int(pctl.apply_target_calls, writes, "an oversized rules file performs no PCTL write");
}

static void test_status_calendar_day_type(void)
{
    static const struct { uint16_t year; uint8_t month, day; const char *expected; } cases[] = {
        {2027, 1, 1, "statutory_holiday"}, {2027, 1, 31, "makeup_workday"},
        {2027, 1, 4, "ordinary"}, {2028, 1, 1, "ordinary"},
    };
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime clock;
    PtcSysmodule core;
    char receipt[8193], expected[64], request[256], path[128];
    seed_active_buffer_fixture(&mem, &pctl, &clock, &core, 60, 10, true);
    const PtcStorageVTable *ops = mem.storage.vtable;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        check_true(ptc_day_index_from_date(cases[i].year, cases[i].month, cases[i].day, &clock.snapshot.day_index),
            "calendar fixture date is representable");
        clock.snapshot.unix_seconds = PTC_DAY_INDEX_EPOCH_UNIX + 86400 * (int64_t)clock.snapshot.day_index + 43200;
        snprintf(request, sizeof(request), "{\"version\":1,\"request_id\":\"cal-status-%u\",\"type\":\"status\","
            "\"created_at\":1,\"payload\":{}}", (unsigned)i);
        snprintf(path, sizeof(path), "app/inbox/pending/cal-status-%u.json", (unsigned)i);
        check_true(ops->write_text_atomic(&mem.storage, path, request), "queue calendar status request");
        check_int(ptc_sysmodule_process_all(&core), 1, "calendar status processes");
        snprintf(expected, sizeof(expected), "\"calendar_day_type\":\"%s\"", cases[i].expected);
        snprintf(path, sizeof(path), "app/results/cal-status-%u.json", (unsigned)i);
        check_true(ops->read_text(&mem.storage, path, receipt, sizeof(receipt)) &&
            strstr(receipt, expected), "status classifies dates even with holiday rules disabled");
    }
}

static void test_daily_buffer_transactions(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[32768];
    unsigned int apply_calls;

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 10, true);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-ok.json",
        "{\"version\":1,\"request_id\":\"buffer-ok\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":1,\"payload\":{}}"), "queue daily buffer claim");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "daily buffer claim is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-ok.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"claimed_today\":true") &&
        strstr(text, "\"forecast\":["), "buffer result contains claim state and forecast");
    check_int(pctl.last_target.minutes, 70, "buffer extends the active limit");
    check_int((long)pctl.start_timer_calls, 0,
        "interactive allowance update does not restart an already-running timer");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", text, sizeof(text)) &&
        strstr(text, "\"buffer_claimed\":true") && strstr(text, "\"buffer_claim_day_index\":2380") &&
        strstr(text, "\"buffer_claimed_minutes\":10"), "successful buffer persists daily eligibility");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", text, sizeof(text)) &&
        count_lines(text) == 1 && strstr(text, "\"action\":\"daily_buffer\"") &&
        strstr(text, "\"effective_minutes\":10"), "successful buffer creates a redacted family activity row");

    apply_calls = pctl.apply_target_calls;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-repeat.json",
        "{\"version\":1,\"request_id\":\"buffer-repeat\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":2,\"payload\":{}}"), "queue repeated buffer claim");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "repeated buffer claim is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-repeat.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"daily_buffer_already_claimed\""),
        "second claim on the same day is rejected");
    check_int(pctl.apply_target_calls, apply_calls, "repeated claim performs no PCTL write");

    fake_time.snapshot.day_index = 2381;
    fake_time.snapshot.unix_seconds += 86400;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-next.json",
        "{\"version\":1,\"request_id\":\"buffer-next\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":3,\"payload\":{}}"), "queue next-day buffer claim");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "next-day buffer claim is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-next.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\""), "daily eligibility resets on the next day");

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 1440, 15, true);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-cap.json",
        "{\"version\":1,\"request_id\":\"buffer-cap\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":4,\"payload\":{}}"), "queue capped buffer claim");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "capped buffer claim is processed");
    check_int(pctl.apply_target_calls, 0, "zero-effective buffer performs no PCTL write");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/state.json") ||
        (mem.storage.vtable->read_text(&mem.storage, "app/state.json", text, sizeof(text)) &&
         strstr(text, "\"buffer_claimed\":false")),
        "zero-effective capped claim preserves daily eligibility");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-cap-repeat.json",
        "{\"version\":1,\"request_id\":\"buffer-cap-repeat\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":5,\"payload\":{}}"), "queue repeated capped claim");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "repeated capped claim is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-cap-repeat.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"minutes_exceed_limit\""),
        "repeat at the ceiling still rejects without consuming eligibility");

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 0, true);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-disabled.json",
        "{\"version\":1,\"request_id\":\"buffer-disabled\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":6,\"payload\":{}}"), "queue disabled buffer claim");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "disabled buffer claim is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-disabled.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"autonomy_disabled\""), "disabled policy rejects a claim");

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 10, false);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-unlimited.json",
        "{\"version\":1,\"request_id\":\"buffer-unlimited\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":7,\"payload\":{}}"), "queue unlimited-day buffer claim");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unlimited-day buffer claim is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-unlimited.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"daily_buffer_limited_only\""),
        "unlimited day rejects a buffer claim");

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 10, true);
    pctl.status.play_timer_enabled = false;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-fallback.json",
        "{\"version\":1,\"request_id\":\"buffer-fallback\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":8,\"payload\":{}}"), "queue buffer claim requiring activation");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "buffer activation fallback is processed");
    check_int((long)pctl.start_timer_calls, 1,
        "inactive interactive allowance uses exactly one activation fallback");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-fallback.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\""), "successful activation fallback commits the allowance");

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 10, true);
    pctl.status.temporary_unlocked_available = true;
    pctl.status.temporary_unlocked = true;
    pctl.status.play_timer_enabled = false;
    pctl.status.restricted_now = false;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/buffer-unlocked.json",
        "{\"version\":1,\"request_id\":\"buffer-unlocked\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":9,\"payload\":{}}"), "queue buffer claim during temporary unlock");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "temporary-unlock buffer claim is processed");
    check_int((long)pctl.start_timer_calls, 0,
        "temporary unlock preserves Nintendo's paused timer without calling 1451");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/buffer-unlocked.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"temporary_unlocked\":true"),
        "temporary unlock accepts the new setting while preserving its runtime state");
}

static void test_daily_buffer_failure_rollbacks(void)
{
    static const struct {
        const char *request_id;
        const char *fail_path;
        bool fail_pctl;
    } CASES[] = {
        {"buffer-pctl-fail", NULL, true},
        {"buffer-state-fail", "app/state.json", false},
        {"buffer-activity-fail", "activity/history.jsonl", false},
        {"buffer-result-fail", "results/buffer-result-fail.json", false},
    };
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char request[320];
    char text[4096];
    size_t index;

    for (index = 0; index < sizeof(CASES) / sizeof(CASES[0]); ++index) {
        seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 10, true);
        snprintf(request, sizeof(request),
            "{\"version\":1,\"request_id\":\"%s\",\"type\":\"claim_daily_buffer\","
            "\"created_at\":1,\"payload\":{}}", CASES[index].request_id);
        snprintf(text, sizeof(text), "app/inbox/pending/%s.json", CASES[index].request_id);
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, text, request),
            "queue buffer failure injection");
        if (CASES[index].fail_pctl) pctl.write_error = PTC_ERR_PCTL_WRITE_FAILED;
        mem.fail_write_path_contains_once = CASES[index].fail_path;
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "buffer failure injection is processed");
        mem.fail_write_path_contains_once = NULL;
        pctl.write_error = PTC_ERR_OK;
        check_true(!mem.storage.vtable->exists(&mem.storage, "app/state.json"),
            "failed buffer does not consume the claimed-day state");
        check_true(!mem.storage.vtable->exists(&mem.storage, "app/activity/history.jsonl"),
            "failed buffer leaves no family activity row");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
            strstr(text, "\"today_override_present\":false"),
            "failed buffer restores the previous rules");
        check_true(pctl.restore_called, "failed buffer restores the PCTL snapshot");
    }

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 10, true);
    pctl.status.play_timer_enabled = false;
    pctl.start_timer_error = PTC_ERR_PCTL_WRITE_FAILED;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/buffer-start-fail.json",
        "{\"version\":1,\"request_id\":\"buffer-start-fail\",\"type\":\"claim_daily_buffer\","
        "\"created_at\":2,\"payload\":{}}"), "queue failed activation fallback");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failed activation fallback is processed");
    check_int((long)pctl.start_timer_calls, 1, "failed activation is attempted only once");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/state.json") &&
        !mem.storage.vtable->exists(&mem.storage, "app/activity/history.jsonl"),
        "failed activation does not consume buffer eligibility or write activity");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
        strstr(text, "\"today_override_present\":false") && pctl.restore_called,
        "failed activation restores rules and the exact PCTL snapshot");
}

static void test_usage_timeline(void)
{
    PtcUsageTimelineDay day, parsed, other;
    PtcUsageTimelineTracker tracker;
    PtcUsageTimelineSpan spans[8];
    char line[PTC_USAGE_TIMELINE_LINE_SIZE];
    memset(&day, 0, sizeof(day));
    memset(&tracker, 0, sizeof(tracker));

    /* 首次采样已有 120s：无法归因到具体槽，计入 unattributed_seconds */
    check_true(ptc_usage_timeline_apply_sample(&tracker, &day, 2380, 960, 0,
        UINT64_C(120) * UINT64_C(1000000000), 1000, 1000),
        "timeline records initial baseline");
    check_int((long)day.total_seconds, 120, "timeline initial total");
    check_int((long)day.unattributed_seconds, 120, "timeline initial unattributed");

    /* 连续同槽 +60s (16:00 -> 16:01, slot 32) */
    check_true(ptc_usage_timeline_apply_sample(&tracker, &day, 2380, 961, 0,
        UINT64_C(180) * UINT64_C(1000000000), 1060, 1060),
        "timeline records same-slot delta");
    check_int((long)day.slot_seconds[32], 60, "timeline slot 32 updated");

    /* 跨半小时边界 (16:29:30 -> 16:30:30, +60s) */
    check_true(ptc_usage_timeline_apply_sample(&tracker, &day, 2380, 989, 30,
        UINT64_C(180) * UINT64_C(1000000000), 2770, 2770),
        "timeline records gap without delta");
    check_true(ptc_usage_timeline_apply_sample(&tracker, &day, 2380, 990, 30,
        UINT64_C(240) * UINT64_C(1000000000), 2830, 2830),
        "timeline splits cross-slot delta");
    check_int((long)day.slot_seconds[32], 90, "timeline slot 32 gets half");
    check_int((long)day.slot_seconds[33], 30, "timeline slot 33 gets half");

    /* 超过 180s 间隔 (如休眠/重启) +60s 计入未分时段 */
    check_true(ptc_usage_timeline_apply_sample(&tracker, &day, 2380, 1000, 30,
        UINT64_C(300) * UINT64_C(1000000000), 3430, 3430),
        "timeline treats >180s gap as unattributed");
    check_int((long)day.slot_seconds[33], 30, "timeline gap does not pollute slot 33");
    check_int((long)day.unattributed_seconds, 180, "timeline gap increments unattributed");

    /* JSONL 格式化与严格解析往返 */
    check_true(ptc_usage_timeline_format_line(line, sizeof(line), &day), "timeline formats line");
    check_true(ptc_usage_timeline_parse_line(line, &parsed) &&
        parsed.day_index == 2380 && parsed.total_seconds == 300 &&
        parsed.unattributed_seconds == 180 &&
        parsed.slot_seconds[32] == 90 && parsed.slot_seconds[33] == 30,
        "timeline parses formatted line");

    /* 拒绝重复键、非法槽、越界秒数和尾随字符 */
    check_true(!ptc_usage_timeline_parse_line(
        "{\"version\":1,\"version\":1,\"day_index\":2380,\"total_s\":0,\"unattributed_s\":0,"
        "\"captured_at\":1,\"updated_at\":1,\"slots\":[]}", &other),
        "timeline rejects duplicate keys");
    check_true(!ptc_usage_timeline_parse_line(
        "{\"version\":1,\"day_index\":2380,\"total_s\":10,\"unattributed_s\":0,"
        "\"captured_at\":1,\"updated_at\":1,\"slots\":[[48,10]]}", &other),
        "timeline rejects out-of-range slot");
    check_true(!ptc_usage_timeline_parse_line(
        "{\"version\":1,\"day_index\":2380,\"total_s\":2000,\"unattributed_s\":0,"
        "\"captured_at\":1,\"updated_at\":1,\"slots\":[[0,1801]]}", &other),
        "timeline rejects slot exceeding 1800s");
    check_true(!ptc_usage_timeline_parse_line(
        "{\"version\":1,\"day_index\":2380,\"total_s\":10,\"unattributed_s\":0,"
        "\"captured_at\":1,\"updated_at\":1,\"slots\":[]} garbage", &other),
        "timeline rejects trailing junk");

    /* 连续时段提取 */
    check_int((long)ptc_usage_timeline_extract_spans(&day, spans, 8), 1, "timeline extracts merged span");
    check_int((long)spans[0].start_minute, 960, "span starts at 16:00");
    check_int((long)spans[0].end_minute, 1020, "span ends at 17:00");
    check_int((long)spans[0].active_seconds, 120, "span active seconds");

    /* 合并逻辑 */
    memset(&other, 0, sizeof(other));
    other.day_index = 2380;
    other.total_seconds = 360;
    other.slot_seconds[32] = 120;
    other.slot_seconds[35] = 60;
    other.last_captured_at = 4000;
    other.updated_at = 4000;
    ptc_usage_timeline_merge(&parsed, &other);
    check_int((long)parsed.slot_seconds[32], 120, "merge takes max slot 32");
    check_int((long)parsed.slot_seconds[33], 30, "merge keeps slot 33");
    check_int((long)parsed.slot_seconds[35], 60, "merge keeps slot 35");
    check_int((long)parsed.total_seconds, 360, "merge takes max total");

    /* 时钟回退与累计用量倒退保护：墙钟倒退但 total_ns 升高时不丢弃累计值，保守记入 unattributed_s 且不污染槽位；
     * total_ns 下降时不降低累计值。 */
    {
        PtcUsageTimelineDay guarded = day;
        uint32_t before_slot32 = guarded.slot_seconds[32];
        uint32_t before_unattr = guarded.unattributed_seconds;
        check_true(ptc_usage_timeline_apply_sample(&tracker, &guarded, 2380, 1005, 0,
            UINT64_C(360) * UINT64_C(1000000000), 3400, 3400),
            "timeline records higher total as unattributed on backward captured_at");
        check_int((long)guarded.slot_seconds[32], (long)before_slot32, "slot 32 not polluted on backward clock");
        check_int((long)guarded.total_seconds, 360, "total advances monotonically on backward clock");
        check_int((long)guarded.unattributed_seconds, (long)(before_unattr + 60u),
            "delta under backward clock goes to unattributed");

        before_unattr = guarded.unattributed_seconds;
        check_true(!ptc_usage_timeline_apply_sample(&tracker, &guarded, 2380, 1005, 0,
            UINT64_C(240) * UINT64_C(1000000000), 3400, 3400),
            "timeline ignores decreasing total_ns");
        check_int((long)guarded.slot_seconds[32], (long)before_slot32, "slot 32 preserved on decreasing total_ns");
        check_int((long)guarded.total_seconds, 360, "total preserved on decreasing total_ns");
        check_int((long)guarded.unattributed_seconds, (long)before_unattr,
            "unattributed preserved on decreasing total_ns");
    }
}

static int count_substring(const char *haystack, const char *needle)
{
    int count = 0;
    size_t len = strlen(needle);
    const char *cursor = haystack;
    while (len > 0 && (cursor = strstr(cursor, needle)) != NULL) {
        ++count;
        cursor += len;
    }
    return count;
}

static PtcOperationModeStatus test_activity_op_mode_read(void *ctx)
{
    PtcOperationModeStatus status = {0};
    status.mode = *(const PtcOperationMode *)ctx;
    status.dock_supported_available = true;
    status.dock_supported = true;
    return status;
}

static void test_sysmodule_usage_timeline_persistence(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char *text = (char *)calloc(PTC_USAGE_TIMELINE_FILE_SIZE, 1);
    char current_text[PTC_USAGE_TIMELINE_CURRENT_FILE_SIZE];
    char archive_seed[PTC_USAGE_TIMELINE_FILE_SIZE];
    size_t used = 0;
    int i;
    check_true(text != NULL, "allocate timeline persistence buffer");
    if (!text) return;

    /* 1. 非合并模式：即时落盘 stats/daily-timeline-current.jsonl 并记录对应半小时槽 */
    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 120, 0, true);
    pctl.direct_usage_model = true;
    pctl.played_minutes_today = 20;
    pctl.usage_fraction_ns = 0;
    fake_time.snapshot.minute_of_day = 960; /* 16:00 -> slot 32 */
    fake_time.snapshot.second_of_minute = 0;
    pctl.status.usage_day_index = fake_time.snapshot.day_index;
    pctl.status.usage_captured_at = fake_time.snapshot.unix_seconds;
    check_int(usage_summary_tick(&sysmodule, fake_time.snapshot, NULL), 1,
        "timeline immediate baseline tick succeeds");
    fake_time.snapshot.unix_seconds += 60;
    fake_time.snapshot.minute_of_day = 961;
    pctl.played_minutes_today = 21;
    pctl.status.usage_captured_at = fake_time.snapshot.unix_seconds;
    check_int(usage_summary_tick(&sysmodule, fake_time.snapshot, NULL), 1,
        "timeline immediate delta tick succeeds");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/stats/daily-timeline-current.jsonl", current_text, sizeof(current_text)) &&
        strstr(current_text, "\"day_index\":2380") &&
        strstr(current_text, "[32,60]"),
        "non-coalesced tick writes slot 32 seconds to daily-timeline-current.jsonl");

    /* 2. 合并模式：首次基线零写盘、未满 300s 仅置脏、刷盘失败置 retry、清除故障后刷盘成功 */
    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 120, 0, true);
    sysmodule.coalesce_summary = true;
    pctl.direct_usage_model = true;
    pctl.played_minutes_today = 10;
    fake_time.snapshot.minute_of_day = 600; /* 10:00 -> slot 20 */
    fake_time.snapshot.second_of_minute = 0;
    pctl.status.usage_day_index = fake_time.snapshot.day_index;
    pctl.status.usage_captured_at = fake_time.snapshot.unix_seconds;
    check_int(usage_summary_tick(&sysmodule, fake_time.snapshot, NULL), 1,
        "coalesced baseline tick succeeds");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/stats/daily-timeline-current.jsonl"),
        "coalesced fresh baseline performs no SD write");
    fake_time.snapshot.unix_seconds += 60;
    fake_time.snapshot.minute_of_day = 601;
    pctl.played_minutes_today = 11;
    pctl.status.usage_captured_at = fake_time.snapshot.unix_seconds;
    check_int(usage_summary_tick(&sysmodule, fake_time.snapshot, NULL), 1,
        "coalesced delta before 300s succeeds");
    check_true(sysmodule.timeline_dirty &&
        !mem.storage.vtable->exists(&mem.storage, "app/stats/daily-timeline-current.jsonl"),
        "coalesced delta stays dirty without writing before 300s");
    mem.fail_write_path_contains_once = "daily-timeline-current.jsonl";
    check_true(!ptc_sysmodule_flush_timeline(&sysmodule) && sysmodule.timeline_retry && sysmodule.timeline_dirty,
        "failed timeline flush keeps dirty and sets retry");
    mem.fail_write_path_contains_once = NULL;
    check_true(ptc_sysmodule_flush_timeline(&sysmodule) && !sysmodule.timeline_retry && !sysmodule.timeline_dirty,
        "subsequent timeline flush clears retry and dirty");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/stats/daily-timeline-current.jsonl", current_text, sizeof(current_text)) &&
        strstr(current_text, "[20,60]"),
        "flushed timeline persists slot 20 seconds");

    /* 3. 满 300s 自动落盘与跨日滚动归档（30 天上限淘汰最旧一天） */
    archive_seed[0] = '\0';
    for (i = 0; i < (int)PTC_USAGE_TIMELINE_MAX_DAYS; ++i) {
        PtcUsageTimelineDay old_day;
        char row[PTC_USAGE_TIMELINE_LINE_SIZE];
        size_t len;
        memset(&old_day, 0, sizeof(old_day));
        old_day.day_index = (uint16_t)(2350 + i); /* 2350..2379 */
        old_day.total_seconds = 60u;
        old_day.slot_seconds[10] = 60u;
        old_day.last_captured_at = 1000 + i;
        old_day.updated_at = 1000 + i;
        check_true(ptc_usage_timeline_format_line(row, sizeof(row), &old_day), "format archive seed day");
        len = strlen(row);
        check_true(used + len + 2u <= sizeof(archive_seed), "archive seed fits buffer");
        memcpy(archive_seed + used, row, len);
        used += len;
        archive_seed[used++] = '\n';
        archive_seed[used] = '\0';
    }
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/stats/daily-timeline.jsonl", archive_seed), "seed 30-day timeline archive");
    fake_time.snapshot.unix_seconds += 300;
    fake_time.snapshot.minute_of_day = 606;
    pctl.played_minutes_today = 12;
    pctl.status.usage_captured_at = fake_time.snapshot.unix_seconds;
    check_int(usage_summary_tick(&sysmodule, fake_time.snapshot, NULL), 1,
        "coalesced tick after 300s auto-flushes");
    check_true(!sysmodule.timeline_dirty &&
        mem.storage.vtable->read_text(&mem.storage,
            "app/stats/daily-timeline-current.jsonl", current_text, sizeof(current_text)) &&
        strstr(current_text, "\"total_s\":720") &&
        strstr(current_text, "[20,60]"),
        "coalesced 300s tick writes updated current timeline");

    /* 跨日到 2381：旧的 2380 必须归档并淘汰最旧的 2350，保持 30 天 */
    fake_time.snapshot.day_index = 2381;
    fake_time.snapshot.unix_seconds += 86400;
    fake_time.snapshot.minute_of_day = 600;
    pctl.played_minutes_today = 5;
    pctl.status.usage_day_index = 2381;
    pctl.status.usage_captured_at = fake_time.snapshot.unix_seconds;
    sysmodule.coalesce_summary = false;
    check_int(usage_summary_tick(&sysmodule, fake_time.snapshot, NULL), 1,
        "rollover tick writes new day timeline");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/stats/daily-timeline.jsonl", text, PTC_USAGE_TIMELINE_FILE_SIZE) &&
        count_lines(text) == (int)PTC_USAGE_TIMELINE_MAX_DAYS &&
        strstr(text, "\"day_index\":2350,") == NULL &&
        strstr(text, "\"day_index\":2351,") != NULL &&
        strstr(text, "\"day_index\":2380,") != NULL,
        "rollover archives previous day and evicts oldest beyond 30-day cap");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/stats/daily-timeline-current.jsonl", current_text, sizeof(current_text)) &&
        strstr(current_text, "\"day_index\":2381,") != NULL &&
        strstr(current_text, "\"day_index\":2380,") == NULL,
        "current timeline file contains only the new day after rollover");
    free(text);
}

static void test_activity_history_retention_and_clear_rollback(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    PtcActivityHistoryRecord record;
    char line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    char *history = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
    char *before = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
    size_t used = 0;
    int index;

    check_true(history && before, "allocate activity retention buffers");
    if (!history || !before) { free(history); free(before); return; }
    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 0, true);
    memset(&record, 0, sizeof(record));
    record.day_index = 2380;
    snprintf(record.action, sizeof(record.action), "today_add");
    record.minutes = 5;
    record.effective_minutes = 5;
    history[0] = '\0';
    for (index = 0; index < (int)PTC_ACTIVITY_HISTORY_MAX_RECORDS; ++index) {
        size_t length;
        record.occurred_at = 1000 + index;
        check_true(ptc_activity_history_format_line(line, sizeof(line), &record),
            "activity retention fixture formats");
        length = strlen(line);
        check_true(used + length + 2u <= PTC_ACTIVITY_HISTORY_FILE_SIZE, "activity retention fixture fits");
        memcpy(history + used, line, length);
        used += length;
        history[used++] = '\n';
        history[used] = '\0';
    }
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/activity/history.jsonl", history), "seed max activity rows");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/activity-cap.json",
        "{\"version\":1,\"request_id\":\"activity-cap\",\"type\":\"set_autonomy_policy\","
        "\"created_at\":1,\"payload\":{\"daily_buffer_minutes\":10}}"),
        "queue activity that exceeds retention");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "activity retention update is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        count_lines(history) == (int)PTC_ACTIVITY_HISTORY_MAX_RECORDS && strstr(history, "\"occurred_at\":1000,") == NULL &&
        strstr(history, "\"occurred_at\":1001,") != NULL &&
        strstr(history, "\"action\":\"autonomy_update\""),
        "activity history keeps the newest max rows");
    snprintf(before, PTC_ACTIVITY_HISTORY_FILE_SIZE, "%s", history);

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/activity-clear-fail.json",
        "{\"version\":1,\"request_id\":\"activity-clear-fail\",\"type\":\"clear_activity_history\","
        "\"created_at\":2,\"payload\":{}}"), "queue activity clear with result failure");
    mem.fail_write_path_contains = "results/activity-clear-fail.json";
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failed activity clear is processed");
    mem.fail_write_path_contains = NULL;
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        strcmp(history, before) == 0, "unconfirmed activity clear restores every row");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/activity/history.clear-backup.tmp"),
        "activity clear rollback removes temporary backup file");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/activity-clear-read-fail.json",
        "{\"version\":1,\"request_id\":\"activity-clear-read-fail\",\"type\":\"clear_activity_history\","
        "\"created_at\":3,\"payload\":{}}"), "queue activity clear with source read failure");
    mem.fail_read_path_contains = "activity/history.jsonl";
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "read-failed activity clear is processed");
    mem.fail_read_path_contains = NULL;
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        strcmp(history, before) == 0, "read-failed activity clear preserves every row");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/activity/history.clear-backup.tmp"),
        "read-failed activity clear leaves no temporary backup file");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/activity-clear-ok.json",
        "{\"version\":1,\"request_id\":\"activity-clear-ok\",\"type\":\"clear_activity_history\","
        "\"created_at\":4,\"payload\":{}}"), "queue successful activity clear");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "successful activity clear is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        history[0] == '\0', "successful activity clear empties history file");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/activity/history.clear-backup.tmp"),
        "successful activity clear removes temporary backup file");

    /* Fast-path append below the cap must use append_line and keep metadata.size accurate. */
    {
        PtcStorageMetadata meta = {0};
        record.occurred_at = 2000;
        check_true(ptc_activity_history_format_line(line, sizeof(line), &record), "format seed activity row");
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/activity/history.jsonl", ""),
            "reset activity file before append fast path");
        check_true(save_activity_history(&sysmodule, &record), "first row writes empty file");
        record.occurred_at = 2001;
        mem.fail_appends = true;
        check_true(!save_activity_history(&sysmodule, &record),
            "below-cap save uses append_line fast path");
        mem.fail_appends = false;
        check_true(save_activity_history(&sysmodule, &record),
            "below-cap save succeeds via append_line fast path");
        check_true(mem.storage.vtable->metadata(&mem.storage, "app/activity/history.jsonl", &meta) &&
            meta.size_valid && mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            meta.size == (uint64_t)strlen(history) && count_lines(history) == 2,
            "append fast path updates metadata size and keeps both lines");

        /* Missing trailing newline must fall back to atomic rewrite instead of joining lines. */
        record.occurred_at = 2002;
        check_true(ptc_activity_history_format_line(line, sizeof(line), &record), "format no-eol row");
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/activity/history.jsonl", line),
            "seed row without trailing newline");
        record.occurred_at = 2003;
        check_true(save_activity_history(&sysmodule, &record),
            "row without trailing newline rewrites cleanly");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            count_lines(history) == 2 && strstr(history, "\"occurred_at\":2002") &&
            strstr(history, "\"occurred_at\":2003"),
            "no-eol rewrite separates both JSONL records");

        /* Corrupt existing line must still be rejected. */
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/activity/history.jsonl",
            "{\"version\":99}\n"), "seed corrupt activity row");
        record.occurred_at = 2004;
        check_true(!save_activity_history(&sysmodule, &record),
            "corrupt activity history is still rejected");
    }
    free(history);
    free(before);
}

static void test_control_enforcement_activity_records(void)
{
    static const char *const NEW_ACTIONS[] = {
        "eye_care_rest_start", "eye_care_rest_end",
        "bedtime_start", "bedtime_end",
        "school_start", "school_end",
        "dock_limit_start", "dock_limit_end",
        "daily_limit_reached", "daily_limit_cleared",
        "dock_update", "dock_waive",
        "emergency_disabled", "control_resumed", "install_restored"
    };
    size_t i;
    for (i = 0; i < sizeof(NEW_ACTIONS) / sizeof(NEW_ACTIONS[0]); ++i) {
        PtcActivityHistoryRecord src = {0}, dst = {0};
        char line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
        src.occurred_at = 1700000000 + (int64_t)i;
        src.day_index = 2380;
        snprintf(src.action, sizeof(src.action), "%s", NEW_ACTIONS[i]);
        src.minutes = (i == 0 || i == 6 || i == 8 || i == 10) ? 10 : 0;
        src.effective_minutes = src.minutes;
        check_true(ptc_activity_history_format_line(line, sizeof(line), &src) &&
            ptc_activity_history_parse_line(line, &dst) &&
            strcmp(dst.action, NEW_ACTIONS[i]) == 0,
            "new control activity action round-trips cleanly");
    }
    {
        PtcActivityHistoryRecord bad = {0};
        check_true(!ptc_activity_history_parse_line(
            "{\"version\":1,\"occurred_at\":1,\"day_index\":2380,\"action\":\"unknown_ctrl\",\"minutes\":0,\"effective_minutes\":0}",
            &bad), "unknown activity action is rejected");
    }
    {
        PtcMemStorage mem;
        PtcPctlStub pctl;
        PtcFakeTime fake_time;
        PtcSysmodule sysmodule;
        char *history = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
        char *first_pass = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
        check_true(history && first_pass, "allocate enforcement activity buffers");
        if (!history || !first_pass) { free(history); free(first_pass); return; }
        seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 0, true);
        pctl.status.remaining_available = true;
        pctl.status.remaining_minutes = 0;
        pctl.status.remaining_ns_available = true;
        pctl.status.remaining_ns = 0;
        pctl.played_minutes_today = 60;
        check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "daily limit exhaustion enforce succeeds");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            strstr(history, "\"action\":\"daily_limit_reached\""),
            "daily limit exhaustion writes activity record");
        snprintf(first_pass, PTC_ACTIVITY_HISTORY_FILE_SIZE, "%s", history);
        (void)ptc_sysmodule_enforce_tick(&sysmodule);
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            strcmp(history, first_pass) == 0,
            "repeated ticks in exhausted state do not duplicate daily_limit_reached");
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/unl.json",
            "{\"version\":1,\"request_id\":\"unl\",\"type\":\"disable_today_limit\",\"created_at\":2,\"payload\":{}}"),
            "queue disable_today_limit");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "disable_today_limit succeeds");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            strstr(history, "\"action\":\"today_unlimited\""),
            "disable_today_limit records today_unlimited");
        (void)ptc_sysmodule_enforce_tick(&sysmodule);
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            strstr(history, "\"action\":\"daily_limit_cleared\""),
            "lifting exhausted limit records daily_limit_cleared");
        free(history);
        free(first_pass);
    }
    {
        PtcMemStorage mem;
        PtcPctlStub pctl;
        PtcFakeTime fake_time;
        PtcSysmodule sysmodule;
        char *history = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
        check_true(history != NULL, "allocate disable flag activity buffer");
        if (!history) return;
        seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 0, true);
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/compatibility.json",
            "{\"version\":1,\"status\":\"verified\",\"release_id\":\"playwise-" PLAYWISE_VERSION "+test\","
            "\"environment\":{\"hos\":\"22.5.0\",\"firmware_hash\":\"test-hash\",\"model\":\"mariko-oled\","
            "\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"},\"accepted_at\":1783526401}"),
            "seed verified compatibility for disable.flag transition test");
        (void)ptc_sysmodule_scheduler_tick(&sysmodule, false);
        check_true(!mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
            "healthy tick leaves disable.flag absent");
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/flags/disable.flag", "manual\n"),
            "create external disable.flag");
        (void)ptc_sysmodule_scheduler_tick(&sysmodule, false);
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            strstr(history, "\"action\":\"emergency_disabled\""),
            "external disable.flag records emergency_disabled");
        check_true(mem.storage.vtable->remove_path(&mem.storage, "app/flags/disable.flag"),
            "remove external disable.flag");
        (void)ptc_sysmodule_scheduler_tick(&sysmodule, false);
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            strstr(history, "\"action\":\"control_resumed\""),
            "removing external disable.flag records control_resumed");
        free(history);
    }
    {
        PtcMemStorage mem;
        PtcPctlStub pctl;
        PtcFakeTime fake_time;
        PtcSysmodule sysmodule;
        seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 0, true);
        pctl.status.remaining_available = true;
        pctl.status.remaining_minutes = 0;
        pctl.status.remaining_ns_available = true;
        pctl.status.remaining_ns = 0;
        pctl.played_minutes_today = 60;
        mem.fail_write_path_contains_once = "activity/history.jsonl";
        (void)ptc_sysmodule_enforce_tick(&sysmodule);
        mem.fail_write_path_contains_once = NULL;
        check_true(!mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
            "best-effort auto activity failure never triggers disable.flag");
    }
}

static void test_control_enforcement_activity_transitions(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    PtcOperationMode mode = PTC_OPERATION_MODE_DOCKED;
    PtcOperationModeProvider op_provider = {test_activity_op_mode_read, &mode};
    PtcRules rules;
    char *history = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
    char result_text[8192];
    int d;
    check_true(history != NULL, "allocate activity transitions buffer");
    if (!history) return;

    /* 1. bedtime_start / bedtime_end 与重复轮次去重 */
    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 120, 0, true);
    ptc_rules_default(&rules);
    for (d = 0; d < 7; ++d) {
        rules.week[d].mode = PTC_RULE_MODE_LIMIT;
        rules.week[d].minutes = 120;
        rules.bedtime.week[d].enabled = true;
        rules.bedtime.week[d].start_minute = 1320; /* 22:00 */
        rules.bedtime.week[d].end_minute = 420;    /* 07:00 next morning (must be overnight) */
        rules.school.week[d].count = 1;
        rules.school.week[d].windows[0].start_minute = 600;
        rules.school.week[d].windows[0].end_minute = 660;
    }
    rules.bedtime.enabled = true;
    rules.school.enabled = true;
    rules.eye_care.enabled = true;
    rules.eye_care.play_minutes = 30;
    rules.eye_care.rest_minutes = 10;
    check_true(save_rules(&sysmodule, &rules), "seed bedtime/school/eye_care rules");
    fake_time.snapshot.minute_of_day = 1325; /* inside bedtime 22:00..07:00 */
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "bedtime start enforce succeeds");
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    fake_time.snapshot.day_index = 2381;
    fake_time.snapshot.minute_of_day = 430; /* 07:10 next morning, past bedtime end */
    fake_time.snapshot.unix_seconds += 32700;
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "bedtime end enforce succeeds");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        count_substring(history, "\"action\":\"bedtime_start\"") == 1 &&
        count_substring(history, "\"action\":\"bedtime_end\"") == 1,
        "bedtime transition records start and end exactly once");

    /* 2. school_start / school_end 与重复轮次去重 */
    fake_time.snapshot.minute_of_day = 610; /* inside school 10:00..11:00 */
    fake_time.snapshot.unix_seconds += 10800;
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "school start enforce succeeds");
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    fake_time.snapshot.minute_of_day = 670; /* past school end */
    fake_time.snapshot.unix_seconds += 3600;
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "school end enforce succeeds");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        count_substring(history, "\"action\":\"school_start\"") == 1 &&
        count_substring(history, "\"action\":\"school_end\"") == 1,
        "school transition records start and end exactly once");

    /* 3. eye_care_rest_start / eye_care_rest_end 与重复轮次去重 */
    fake_time.snapshot.minute_of_day = 720; /* outside school & bedtime */
    fake_time.snapshot.unix_seconds += 3000;
    pctl.played_minutes_today = 10;
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    pctl.played_minutes_today = 40; /* +30m reaches threshold */
    fake_time.snapshot.unix_seconds += 1800;
    fake_time.snapshot.minute_of_day = 750;
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "eye care rest start enforce succeeds");
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    fake_time.snapshot.unix_seconds += 660; /* past 10m rest deadline */
    fake_time.snapshot.minute_of_day = 761;
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "eye care rest end enforce succeeds");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        count_substring(history, "\"action\":\"eye_care_rest_start\"") == 1 &&
        count_substring(history, "\"action\":\"eye_care_rest_end\"") == 1,
        "eye care transition records rest start and end exactly once");

    /* 4. dock_update / dock_limit_start / dock_limit_end / dock_waive */
    {
        static const char ENVIRONMENT[] =
            "{\"read_ok\":true,\"hos\":\"22.5.0\",\"firmware_hash\":\"test-hash\","
            "\"model\":\"mariko-oled\",\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"}";
        char fingerprint[65];
        char request[4096];
        history[0] = '\0';
        seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 120, 0, true);
        sysmodule.operation_mode_provider = &op_provider;
        mode = PTC_OPERATION_MODE_DOCKED;
        sha256_hex(ENVIRONMENT, fingerprint);
        check_true(ptc_companion_confirm_bedtime_requirements_request_json(request, sizeof(request),
            "dock-confirm", 1, true, true, 1, fingerprint) > 0 &&
            mem.storage.vtable->write_text_atomic(&mem.storage,
                "app/inbox/pending/dock-confirm.json", request),
            "queue confirmation before enabling dock policy");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "dock confirmation succeeds");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/dock-confirm.json", result_text, sizeof(result_text)) &&
            strstr(result_text, "\"status\":\"ok\""), "dock confirmation receipt ok");
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/dock-set.json",
            "{\"version\":1,\"request_id\":\"dock-set\",\"type\":\"set_dock_policy\",\"created_at\":2,"
            "\"payload\":{\"force_docked\":true,\"undocked_limit_enabled\":false,\"undocked_daily_minutes\":30}}"),
            "queue set_dock_policy");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "set_dock_policy succeeds");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/dock-set.json", result_text, sizeof(result_text)) &&
            strstr(result_text, "\"status\":\"ok\""), "set_dock_policy receipt ok");
        mode = PTC_OPERATION_MODE_UNDOCKED;
        fake_time.snapshot.unix_seconds += 5;
        check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "undocked triggers dock limit");
        (void)ptc_sysmodule_enforce_tick(&sysmodule);
        mode = PTC_OPERATION_MODE_DOCKED;
        fake_time.snapshot.unix_seconds += 5;
        check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "redocked ends dock limit");
        mode = PTC_OPERATION_MODE_UNDOCKED;
        fake_time.snapshot.unix_seconds += 5;
        check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "undocked triggers dock limit before waive");
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/dock-waive.json",
            "{\"version\":1,\"request_id\":\"dock-waive\",\"type\":\"waive_dock_policy_today\",\"created_at\":3,"
            "\"payload\":{\"expected_day_index\":2380}}"),
            "queue waive_dock_policy_today");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "waive_dock_policy_today succeeds");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/dock-waive.json", result_text, sizeof(result_text)) &&
            strstr(result_text, "\"status\":\"ok\""), "dock waive receipt ok");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
            count_substring(history, "\"action\":\"dock_update\"") == 1 &&
            count_substring(history, "\"action\":\"dock_limit_start\"") == 2 &&
            count_substring(history, "\"action\":\"dock_limit_end\"") == 1 &&
            count_substring(history, "\"action\":\"dock_waive\"") == 1,
            "dock policy update, limit start/end and waive all emit activity records");
    }

    /* 5. install_restored */
    history[0] = '\0';
    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 120;
    pctl.played_minutes_today = 10;
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = true;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 120;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 110;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-act.json",
        "{\"version\":1,\"request_id\":\"setup-act\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}"),
        "queue setup activation for install_restored");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "setup activation processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-act.json", result_text, sizeof(result_text)) &&
        strstr(result_text, "\"status\":\"ok\""), "setup activation receipt ok");
    fake_time.snapshot.unix_seconds += 5;
    check_int(ptc_sysmodule_bootstrap_setup(&sysmodule), 0, "direct takeover needs no delayed activation");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/restore-act.json",
        "{\"version\":1,\"request_id\":\"restore-act\",\"type\":\"restore_install_snapshot\",\"created_at\":2,\"payload\":{}}"),
        "queue restore_install_snapshot");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "restore_install_snapshot processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/restore-act.json", result_text, sizeof(result_text)) &&
        strstr(result_text, "\"status\":\"ok\""), "restore_install_snapshot receipt ok");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", history, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        strstr(history, "\"action\":\"install_restored\""),
        "restore_install_snapshot records install_restored");

    free(history);
}

static void test_setup_preflight_and_recovery(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[PTC_IPC_MAX_RESULT_SIZE];
    char install_snapshot[4096];
    unsigned int apply_calls_after_activation;

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 150;
    pctl.played_minutes_today = 30;
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = true;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 120;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    check_int(fake_time.snapshot.second_of_minute, 0, "fake civil clock initializes seconds");
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-1.json",
        "{\"version\":1,\"request_id\":\"setup-1\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}"),
        "queue setup completion");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "complete setup processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"active\"") && strstr(text, "\"compatibility_status\":\"verified\"") &&
        strstr(text, "\"restriction_cleared\":false") && strstr(text, "\"activate_after\":0"),
        "preflight directly adopts the verified current allowance");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/backups/install_pctl_snapshot.json"), "installation snapshot persisted");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/backups/install_pctl_snapshot.json",
        install_snapshot, sizeof(install_snapshot)), "installation snapshot readable");
    check_true(pctl.status.limited_today && pctl.status.remaining_minutes == 120 && !pctl.status.restricted_now,
        "setup leaves the current allowance unchanged");
    check_int((int)pctl.apply_target_calls, 0, "direct takeover performs no PCTL settings write");
    check_int((int)pctl.start_timer_calls, 0, "direct takeover does not start the private play timer");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
        strstr(text, "\"today_override_present\":true") &&
        strstr(text, "\"today_override_day_index\":2380") &&
        strstr(text, "\"today_override_minutes\":150"),
        "fresh takeover persists the existing daily total instead of the default rule");

    fake_time.snapshot.unix_seconds = 1783526406;
    check_int(ptc_sysmodule_bootstrap_setup(&sysmodule), 0, "direct takeover needs no delayed activation");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"active\""), "setup remains active");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", text, sizeof(text)) &&
        strstr(text, "\"last_enforced_mode\":1") && strstr(text, "\"last_enforced_minutes\":150"),
        "direct takeover records the adopted daily total without rewriting it");

    apply_calls_after_activation = pctl.apply_target_calls;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-active-repeat.json",
        "{\"version\":1,\"request_id\":\"setup-active-repeat\",\"type\":\"complete_setup\",\"created_at\":2,\"payload\":{}}"),
        "queue repeated setup completion after activation");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "active setup completion is idempotent");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-active-repeat.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"active\"") &&
        strstr(text, "\"activate_after\":0"), "active setup retry returns current state without restarting grace");
    check_int((int)pctl.apply_target_calls, (int)apply_calls_after_activation,
        "active setup retry performs no PCTL target write");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/backups/install_pctl_snapshot.json", text, sizeof(text)) &&
        strcmp(text, install_snapshot) == 0, "active setup retry preserves installation snapshot");

    apply_calls_after_activation = pctl.apply_target_calls;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/holiday-policy.json",
        "{\"version\":1,\"request_id\":\"holiday-policy\",\"type\":\"set_holiday_policy\",\"created_at\":2,"
        "\"payload\":{\"enabled\":true,\"holiday_rule\":{\"mode\":\"unlimited\",\"minutes\":0},"
        "\"makeup_workday_rule\":{\"mode\":\"limit\",\"minutes\":45}}}"),
        "queue holiday policy update");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "holiday policy update is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
        strstr(text, "\"holiday_enabled\":true") && strstr(text, "\"makeup_workday_minutes\":45"),
        "holiday policy persists without clearing today's override");
    check_true(pctl.apply_target_calls > apply_calls_after_activation,
        "holiday policy update immediately reapplies today's effective rule");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/holiday-policy.json", text, sizeof(text)) &&
        strstr(text, "\"rule_source\":\"today_override\"") &&
        strstr(text, "\"recovery_active\":false"),
        "holiday update reports the effective source without a committed recovery transaction");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/recovery/active/meta.json"),
        "holiday update clears its committed recovery transaction");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/flags/disable.flag", "startup_transaction_restored\n"),
        "write automatic disable flag while active");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-active-disabled.json",
        "{\"version\":1,\"request_id\":\"setup-active-disabled\",\"type\":\"complete_setup\",\"created_at\":2,\"payload\":{}}"),
        "queue safe takeover while active and disabled");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "active disabled takeover is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-active-disabled.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"released\""),
        "active disabled takeover reruns preflight and release");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "active disabled takeover clears flag only after preflight");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/backups/install_pctl_snapshot.json", text, sizeof(text)) &&
        strcmp(text, install_snapshot) == 0, "active disabled takeover preserves installation snapshot");
    fake_time.snapshot.unix_seconds += 5;
    check_int(ptc_sysmodule_bootstrap_setup(&sysmodule), 1, "active disabled takeover returns to active");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/flags/disable.flag", "emergency\n"), "write disable flag");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/holiday-disabled.json",
        "{\"version\":1,\"request_id\":\"holiday-disabled\",\"type\":\"set_holiday_policy\",\"created_at\":2,"
        "\"payload\":{\"enabled\":false,\"holiday_rule\":{\"mode\":\"limit\",\"minutes\":120},"
        "\"makeup_workday_rule\":{\"mode\":\"limit\",\"minutes\":60}}}"),
        "queue holiday policy while disabled");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "disabled holiday policy request is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/holiday-disabled.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"disabled\""), "disable flag rejects holiday policy writes");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/status-disabled.json",
        "{\"version\":1,\"request_id\":\"status-disabled\",\"type\":\"status\",\"created_at\":2,\"payload\":{}}"),
        "queue status under disable");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "status remains available under disable");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/status-disabled.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\""), "disabled status query succeeds");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/restore-snapshot.json",
        "{\"version\":1,\"request_id\":\"restore-snapshot\",\"type\":\"restore_install_snapshot\",\"created_at\":3,\"payload\":{}}"),
        "queue restore under disable");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "restore remains available under disable");
    check_true(pctl.status.limited_today && pctl.status.remaining_minutes == 120, "installation snapshot restored exactly");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"restored\""), "snapshot restore records restored phase");

    pctl.read_error = PTC_ERR_PCTL_READ_FAILED;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-preflight-failed.json",
        "{\"version\":1,\"request_id\":\"setup-preflight-failed\",\"type\":\"complete_setup\",\"created_at\":4,\"payload\":{}}"),
        "queue restored setup with failed preflight");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "restored setup preflight failure processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-preflight-failed.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"pctl_backup_failed\""), "restored setup reports preflight failure");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "failed restored preflight keeps emergency disable enabled");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"restored\""), "failed restored preflight keeps the resumable phase");

    pctl.read_error = PTC_ERR_OK;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-restored.json",
        "{\"version\":1,\"request_id\":\"setup-restored\",\"type\":\"complete_setup\",\"created_at\":5,\"payload\":{}}"),
        "queue setup after snapshot restore");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "setup restarts after snapshot restore");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-restored.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"released\""),
        "restored setup returns to release grace");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "successful restored preflight clears emergency disable before takeover");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/backups/install_pctl_snapshot.json", text, sizeof(text)) &&
        strcmp(text, install_snapshot) == 0, "re-enable preserves the original installation snapshot");
    check_true(pctl.status.unrestricted_today, "re-enabled setup releases the restored restriction");

    fake_time.snapshot.unix_seconds += 5;
    check_int(ptc_sysmodule_bootstrap_setup(&sysmodule), 1, "re-enabled setup grace activates control");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"active\""), "re-enabled setup becomes active");
}

static void test_setup_refuses_unknown_handover_total(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[8192];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = true;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 120;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-unknown-total.json",
        "{\"version\":1,\"request_id\":\"setup-unknown-total\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}"),
        "queue setup with an unconvertible current allowance");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unknown handover setup is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-unknown-total.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"handover_state_unavailable\""),
        "unknown total reports a dedicated no-takeover error");
    check_int((int)pctl.apply_target_calls, 0, "unknown total leaves the current PCTL allowance untouched");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"protection\""), "unknown total enters retryable protection mode");
}

static void test_setup_takes_over_unconfigured_today_when_restriction_enabled(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[8192];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    /* Parental control is ON, but today's native play-timer slot is cleanly
       unconfigured -- the common CFW case where no numeric limit can be set. */
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = false;
    pctl.status.blocked_today = false;
    pctl.status.today_unconfigured = true;
    pctl.status.remaining_available = false;
    pctl.status.restricted_now = false;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-unconfigured.json",
        "{\"version\":1,\"request_id\":\"setup-unconfigured\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}"),
        "queue setup over a cleanly unconfigured today slot");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unconfigured-today setup is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-unconfigured.json", text, sizeof(text)) &&
        !strstr(text, "\"reason\":\"handover_state_unavailable\""),
        "enabled-but-unconfigured today no longer refuses takeover");
    check_true(pctl.apply_target_calls >= 1 && pctl.last_target.mode == PTC_PCTL_TARGET_UNLIMITED,
        "takeover applies an unlimited baseline for the unconfigured day");
    check_true(pctl.status.unrestricted_today, "today is left unrestricted after the unlimited-baseline handover");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"released\"") && strstr(text, "\"restriction_cleared\":true"),
        "unconfigured-today takeover reaches released (then activates after the grace)");
}

static void test_setup_refuses_unknown_handover_when_slot_not_unconfigured(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[8192];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    /* Restriction is enabled but today's slot is unreadable AND not the clean
       all-zero case: the guard must still refuse, never clobber it as unlimited. */
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = false;
    pctl.status.blocked_today = false;
    pctl.status.today_unconfigured = false;
    pctl.status.remaining_available = false;
    pctl.status.restricted_now = false;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-malformed.json",
        "{\"version\":1,\"request_id\":\"setup-malformed\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}"),
        "queue setup over an unreadable, non-unconfigured today slot");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "malformed-today setup is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-malformed.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"handover_state_unavailable\""),
        "an unreadable, non-unconfigured today still refuses takeover");
    check_int((int)pctl.apply_target_calls, 0, "unreadable today leaves the current PCTL allowance untouched");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"protection\""), "unreadable today stays in retryable protection");
}

static void test_live_enforce_recovery_is_not_startup_recovery(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    PtcSysmodule restarted;
    char text[8192];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_int(ptc_sysmodule_bootstrap_setup(&sysmodule), 0, "initial bootstrap completes startup recovery scan");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"), "seed active setup");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/compatibility.json",
        "{\"version\":1,\"status\":\"verified\",\"environment\":{\"hos\":\"22.5.0\","
        "\"firmware_hash\":\"test-hash\",\"model\":\"mariko-oled\",\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"},"
        "\"release_id\":\"playwise-" PLAYWISE_VERSION "+test\",\"accepted_at\":1783526401}"),
        "seed accepted runtime fingerprint");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/state.json",
        "{\"version\":1,\"last_enforced_day_index\":0,\"last_enforced_mode\":0,\"last_enforced_minutes\":0,"
        "\"apply_status\":\"idle\",\"apply_pending_confirmation\":false,\"apply_confirmation_deadline\":0,"
        "\"pending_mode\":0,\"pending_minutes\":0,\"updated_at\":0}"), "seed enforce state");
    pctl.runtime_effect_succeeds = false;

    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "unobserved enforce enters pending confirmation");
    check_int((long)pctl.start_timer_calls, 0,
        "daily enforce never starts the private play timer while confirming settings");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/recovery/active/meta.json"),
        "pending enforce keeps live recovery transaction");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", text, sizeof(text)) &&
        strstr(text, "\"apply_pending_confirmation\":true"), "pending enforce state is persisted");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/status-live-recovery.json",
        "{\"version\":1,\"request_id\":\"status-live-recovery\",\"type\":\"status\",\"created_at\":1,\"payload\":{}}"),
        "queue status while enforce recovery is live");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "status reads the live enforce recovery");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/status-live-recovery.json", text, sizeof(text)) &&
        strstr(text, "\"recovery_active\":true"),
        "unrelated live recovery remains visible in status results");

    (void)ptc_sysmodule_scheduler_tick(&sysmodule, false);
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "scheduler does not classify live recovery as startup recovery");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/recovery/active/meta.json"),
        "scheduler preserves live recovery through confirmation window");

    ptc_sysmodule_init(&restarted, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    check_int(ptc_sysmodule_bootstrap_setup(&restarted), 1, "new sysmodule instance restores abandoned transaction");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "real restart creates startup transaction disable flag");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/recovery/active/meta.json"),
        "real restart clears restored transaction");
}

static void test_played_time_status(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[4096];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = false;
    pctl.status.unrestricted_today = true;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);

    pctl.status.played_minutes_available = false;
    pctl.status.unrestricted_today = true;
    pctl.status.limited_today = false;
    pctl.status.remaining_available = false;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/status-unlimited-unknown.json",
        "{\"version\":1,\"request_id\":\"status-unlimited-unknown\",\"type\":\"status\",\"created_at\":2,\"payload\":{}}"),
        "queue unlimited status without direct spent time");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unlimited status without direct spent time processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/status-unlimited-unknown.json", text, sizeof(text)) &&
        strstr(text, "\"played_minutes_available\":false") &&
        strstr(text, "\"played_minutes\":-1"),
        "unlimited status degrades when direct spent time is unavailable");

    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = true;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 30;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 60;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/status-limited-fallback.json",
        "{\"version\":1,\"request_id\":\"status-limited-fallback\",\"type\":\"status\",\"created_at\":3,\"payload\":{}}"),
        "queue limited status for remaining-time fallback");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "limited status fallback processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/status-limited-fallback.json", text, sizeof(text)) &&
        strstr(text, "\"played_minutes_available\":true") &&
        strstr(text, "\"played_minutes\":30"),
        "limited status retains configured-minus-remaining fallback");

    pctl.status.temporary_unlocked = true;
    pctl.status.remaining_minutes = 0;
    pctl.status.play_timer_enabled = false;
    pctl.status.restricted_now = false;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/status-temporary-unlock.json",
        "{\"version\":1,\"request_id\":\"status-temporary-unlock\",\"type\":\"status\",\"created_at\":4,\"payload\":{}}"),
        "queue status while Nintendo restrictions are temporarily unlocked");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "temporary-unlock status processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/status-temporary-unlock.json", text, sizeof(text)) &&
        strstr(text, "\"temporary_unlocked\":true") &&
        strstr(text, "\"limited_today\":1") && strstr(text, "\"unrestricted_today\":0") &&
        strstr(text, "\"remaining_available\":true") && strstr(text, "\"remaining_minutes\":0") &&
        strstr(text, "\"play_timer_enabled\":0"),
        "temporary unlock preserves the daily policy, quota and confirmed stopped timer");

    pctl.status.play_timer_enabled_available = false;
    pctl.status.restricted_now_available = false;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/status-runtime-unknown.json",
        "{\"version\":1,\"request_id\":\"status-runtime-unknown\",\"type\":\"status\",\"created_at\":5,\"payload\":{}}"),
        "queue status with unavailable runtime queries");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unavailable runtime status processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/status-runtime-unknown.json", text, sizeof(text)) &&
        strstr(text, "\"play_timer_enabled\":-1") && strstr(text, "\"restricted_now\":-1"),
        "unavailable runtime queries remain unknown instead of becoming false");
}

static void test_setup_direct_takeover_recovers_exhausted_failed_release(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[4096];
    unsigned int apply_calls;
    unsigned int start_calls;

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 31;
    pctl.played_minutes_today = 31;
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = true;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 0;
    pctl.status.play_timer_enabled = false;
    pctl.status.restricted_now_available = false;
    pctl.status.restricted_now = false;
    ptc_fake_time_init(&fake_time, 1787304750, 2424, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-expired.json",
        "{\"version\":1,\"request_id\":\"setup-expired\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}"),
        "queue exhausted allowance takeover");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "exhausted allowance takeover is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-expired.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"active\"") &&
        strstr(text, "\"remaining_minutes\":0"),
        "exhausted allowance becomes active without requiring 1455");
    check_int((int)pctl.apply_target_calls, 0, "exhausted direct takeover does not rewrite PCTL");
    check_int((int)pctl.start_timer_calls, 0, "exhausted direct takeover does not start 1451");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"failed\",\"compatibility_status\":\"accepted_unknown\","
        "\"restriction_cleared\":false,\"snapshot_available\":true,\"activate_after\":0,"
        "\"handover_today_pending\":true,\"handover_day_index\":2424,\"handover_unlimited\":false,"
        "\"handover_minutes\":31,\"handover_remaining_available\":true,\"handover_remaining_minutes\":0,"
        "\"last_error\":\"pctl_effect_not_observed\"}"),
        "reproduce the field setup_release_failed state");
    check_true(mem.storage.vtable->write_text_atomic(
        &mem.storage, "app/flags/disable.flag", "setup_release_failed\n"),
        "reproduce the field setup release circuit breaker");
    apply_calls = pctl.apply_target_calls;
    start_calls = pctl.start_timer_calls;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-expired-retry.json",
        "{\"version\":1,\"request_id\":\"setup-expired-retry\",\"type\":\"complete_setup\",\"created_at\":2,\"payload\":{}}"),
        "queue direct retry from setup_release_failed");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failed release retry is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-expired-retry.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"active\""),
        "failed release retry directly resumes active control instead of returning 300");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "successful direct retry clears setup_release_failed only after verification");
    check_int((int)pctl.apply_target_calls, (int)apply_calls, "failed release retry performs no PCTL write");
    check_int((int)pctl.start_timer_calls, (int)start_calls, "failed release retry performs no timer start");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"failed\",\"compatibility_status\":\"accepted_unknown\","
        "\"restriction_cleared\":false,\"snapshot_available\":true,\"activate_after\":0,"
        "\"handover_today_pending\":true,\"handover_day_index\":2424,\"handover_unlimited\":false,"
        "\"handover_minutes\":31,\"handover_remaining_available\":true,\"handover_remaining_minutes\":0,"
        "\"last_error\":\"pctl_effect_not_observed\"}"),
        "seed another failed release before a concurrent allowance change");
    check_true(mem.storage.vtable->write_text_atomic(
        &mem.storage, "app/flags/disable.flag", "setup_release_failed\n"),
        "restore the failed release circuit breaker");
    pctl.status.remaining_minutes = 3;
    pctl.played_minutes_today = 28; /* Keep the simulated ns counter consistent with 31 - 3. */
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-expired-changed.json",
        "{\"version\":1,\"request_id\":\"setup-expired-changed\",\"type\":\"complete_setup\",\"created_at\":3,\"payload\":{}}"),
        "queue retry after the observed allowance changed");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "changed allowance retry is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-expired-changed.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"handover_state_unavailable\""),
        "changed allowance is refused instead of being overwritten");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "failed direct verification keeps the circuit breaker in place");
    check_int((int)pctl.apply_target_calls, (int)apply_calls, "changed allowance refusal performs no PCTL write");
    check_int((int)pctl.start_timer_calls, (int)start_calls, "changed allowance refusal performs no timer start");
}

static const PtcPctlVTable *setup_snapshot_delegate;
static unsigned int setup_snapshot_reads;

static PtcErrorCode setup_snapshot_drift_during_confirmation(PtcPctl *pctl, PtcPctlSettingsSnapshot *out)
{
    PtcErrorCode err = setup_snapshot_delegate->snapshot_settings(pctl, out);
    if (err == PTC_ERR_OK && ++setup_snapshot_reads == 2U) out->data[2] ^= 2U;
    return err;
}

static void test_setup_direct_takeover_zero_with_temporary_unlock(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    PtcPctlSettingsSnapshot native_original;
    char text[8192];
    char original_snapshot[4096];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 0;
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = false;
    pctl.status.blocked_today = true;
    pctl.status.configured_minutes_available = false;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 0;
    pctl.status.play_timer_enabled = false;
    pctl.status.restricted_now = true;
    pctl.status.temporary_unlocked = true;
    ptc_fake_time_init(&fake_time, 1792941922, 2489, 1405);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-zero.json",
        "{\"version\":1,\"request_id\":\"setup-zero\",\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}"),
        "queue zero-minute first setup after normal official PIN unlock");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "zero-minute setup is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-zero.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"active\""),
        "native BLOCKED readback satisfies the preserved zero-minute daily rule");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/backups/install_pctl_snapshot.json",
        original_snapshot, sizeof(original_snapshot)), "zero-minute takeover saves its installation snapshot");
    check_int(pctl.pctl.vtable->snapshot_settings(&pctl.pctl, &native_original), PTC_ERR_OK,
        "keep full weekly native settings for next-day status simulation");
    check_int((int)pctl.apply_target_calls, 0, "zero-minute takeover never rewrites native settings");
    check_int((int)pctl.start_timer_calls, 0, "zero-minute takeover never starts 1451");
    check_true(pctl.status.temporary_unlocked && pctl.status.blocked_today,
        "takeover preserves both the official unlock and blocked daily policy");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"pending\",\"compatibility_status\":\"verified\","
        "\"restriction_cleared\":false,\"snapshot_available\":false,\"activate_after\":0,"
        "\"handover_today_pending\":true,\"handover_day_index\":2489,\"handover_unlimited\":false,"
        "\"handover_minutes\":0,\"handover_remaining_available\":true,\"handover_remaining_minutes\":0,"
        "\"last_error\":\"\"}"), "reproduce the field 313 pending state without erasing credentials or snapshot");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-zero-retry.json",
        "{\"version\":1,\"request_id\":\"setup-zero-retry\",\"type\":\"complete_setup\",\"created_at\":2,\"payload\":{}}"),
        "queue zero-minute pending retry");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "zero-minute pending retry is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-zero-retry.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"active\""),
        "existing zero-minute pending installation can finish normally");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/backups/install_pctl_snapshot.json", text, sizeof(text)) &&
        strcmp(text, original_snapshot) == 0, "pending retry does not replace the original installation snapshot");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"pending\",\"compatibility_status\":\"verified\","
        "\"restriction_cleared\":false,\"snapshot_available\":true,\"activate_after\":0,"
        "\"handover_today_pending\":true,\"handover_day_index\":2489,\"handover_unlimited\":false,"
        "\"handover_minutes\":0,\"handover_remaining_available\":true,\"handover_remaining_minutes\":0,"
        "\"last_error\":\"\"}"), "seed yesterday's pending takeover for a next-day retry");
    pctl.status.play_timer_enabled = true;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-zero-same-day-drift.json",
        "{\"version\":1,\"request_id\":\"setup-zero-same-day-drift\",\"type\":\"complete_setup\",\"created_at\":3,\"payload\":{}}"),
        "queue same-day retry after timer drift");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "same-day timer drift retry is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-zero-same-day-drift.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"handover_state_unavailable\""),
        "same-day retry still refuses changed timer instead of treating it as a day rollover");
    /* Model a later day's valid native settings and running timer.  Keep the
       installation image immutable even when current settings have changed. */
    pctl.raw_settings_override_enabled = true;
    memcpy(pctl.raw_settings, native_original.data, sizeof(pctl.raw_settings));
    pctl.raw_settings[0] ^= 2U;
    pctl.status.unrestricted_today = true;
    pctl.status.blocked_today = false;
    pctl.status.restricted_now = false;
    pctl.status.play_timer_enabled = true;
    pctl.status.temporary_unlocked = false;
    ptc_fake_time_init(&fake_time, 1793028322, 2490, 1405);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-zero-next-day.json",
        "{\"version\":1,\"request_id\":\"setup-zero-next-day\",\"type\":\"complete_setup\",\"created_at\":3,\"payload\":{}}"),
        "queue normal parent-confirmed next-day retry");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "next-day pending retry is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-zero-next-day.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"active\""),
        "next-day retry captures today's unlimited allowance and running timer");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
        strstr(text, "\"today_override_day_index\":2490"), "next-day retry persists only today's override");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/backups/install_pctl_snapshot.json", text, sizeof(text)) &&
        strcmp(text, original_snapshot) == 0, "next-day retry preserves the original installation snapshot");
    check_true(pctl.status.unrestricted_today && pctl.status.play_timer_enabled && !pctl.status.temporary_unlocked,
        "next-day retry preserves today's native mode, timer and expired official temporary unlock");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"pending\",\"compatibility_status\":\"verified\","
        "\"restriction_cleared\":false,\"snapshot_available\":true,\"activate_after\":0,"
        "\"handover_today_pending\":true,\"handover_day_index\":2489,\"handover_unlimited\":false,"
        "\"handover_minutes\":0,\"handover_remaining_available\":true,\"handover_remaining_minutes\":0,"
        "\"last_error\":\"\"}"), "seed guarded next-day retry for snapshot drift");
    PtcPctlVTable drifting_vtable = *pctl.pctl.vtable;
    setup_snapshot_delegate = pctl.pctl.vtable;
    setup_snapshot_reads = 0;
    drifting_vtable.snapshot_settings = setup_snapshot_drift_during_confirmation;
    pctl.pctl.vtable = &drifting_vtable;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/setup-zero-drift.json",
        "{\"version\":1,\"request_id\":\"setup-zero-drift\",\"type\":\"complete_setup\",\"created_at\":3,\"payload\":{}}"),
        "queue next-day retry while native settings change during confirmation");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "zero-minute drift retry is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/setup-zero-drift.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"handover_state_unavailable\""),
        "next-day recapture rejects settings changing between this attempt's paired reads");
    pctl.pctl.vtable = setup_snapshot_delegate;
    check_int((int)pctl.apply_target_calls, 0, "all zero-minute takeover paths avoid PCTL writes");
    check_int((int)pctl.start_timer_calls, 0, "all zero-minute takeover paths avoid 1451");
}

static void test_offline_code_preview_is_non_consuming(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char code[PTC_TOKEN_V2_TEXT_SIZE];
    char request[512];
    char result[4096];
    uint8_t tier = 0;
    unsigned int apply_calls;

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 60;
    pctl.played_minutes_today = 20;
    pctl.status.limited_today = true;
    pctl.status.unrestricted_today = false;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 40;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 60;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"), "seed active setup for preview");
    check_int(ptc_token_v2_tier_for_minutes(30, &tier), PTC_ERR_OK, "preview token tier selected");
    check_int(ptc_token_v2_encode(tier, 7, "kid-switch",
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", 2380, code),
        PTC_ERR_OK, "preview token encoded");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"preview-code\",\"type\":\"preview_offline_code\","
        "\"created_at\":1,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/preview-code.json", request), "queue code preview");
    apply_calls = pctl.apply_target_calls;
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "code preview processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/preview-code.json", result, sizeof(result)) &&
        strstr(result, "\"type\":\"preview_offline_code\"") &&
        strstr(result, "\"grant_minutes\":30") &&
        strstr(result, "\"remaining_after_minutes\":70") &&
        strstr(result, "\"forecast\":[{\"day_index\":2380,\"mode\":1,\"minutes\":60"),
        "preview exposes current, estimated and future rule state");
    check_int((int)pctl.apply_target_calls, (int)apply_calls, "preview performs no PCTL write");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/ledger/used_nonces.jsonl"),
        "preview does not consume nonce");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/ledger/redemption-history.jsonl"),
        "preview does not create redemption history");

    pctl.status.limited_today = false;
    pctl.status.unrestricted_today = true;
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"preview-unlimited\",\"type\":\"preview_offline_code\","
        "\"created_at\":1,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/preview-unlimited.json", request), "queue unlimited-day preview");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unlimited-day preview processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/preview-unlimited.json", result, sizeof(result)) &&
        strstr(result, "\"reason\":\"unlimited_not_allowed\""),
        "unlimited day rejects preview without consuming code");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"redeem-unlimited\",\"type\":\"offline_code\","
        "\"created_at\":1,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/redeem-unlimited.json", request), "queue unlimited-day redemption");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unlimited-day redemption processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/redeem-unlimited.json", result, sizeof(result)) &&
        strstr(result, "\"reason\":\"unlimited_not_allowed\"") &&
        !mem.storage.vtable->exists(&mem.storage, "app/ledger/used_nonces.jsonl"),
        "unlimited day rejects commit without consuming nonce");
    check_int((int)pctl.apply_target_calls, (int)apply_calls,
        "unlimited code rejection does not write PCTL");
    pctl.status.limited_today = true;
    pctl.status.unrestricted_today = false;

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"redeem-code\",\"type\":\"offline_code\","
        "\"created_at\":2,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/redeem-code.json", request), "queue confirmed redemption");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "confirmed code processed");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/ledger/used_nonces.jsonl"),
        "confirmed successful redemption consumes nonce");
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/redemption-history.jsonl", result, sizeof(result)) &&
        strstr(result, "\"redeemed_at\":1783526401") &&
        strstr(result, "\"day_index\":2380") &&
        strstr(result, "\"token_version\":2") &&
        strstr(result, "\"grant_minutes\":30") &&
        strstr(result, "\"effective_add_minutes\":30") &&
        strstr(result, "\"remaining_after_available\":true") &&
        strstr(result, "\"remaining_after_minutes\":70") &&
        strstr(result, code) == NULL && strstr(result, "\"nonce\"") == NULL,
        "successful redemption records only the parent-visible audit fields");
    check_true(pctl.apply_target_calls > apply_calls, "confirmed redemption writes PCTL");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"preview-used\",\"type\":\"preview_offline_code\","
        "\"created_at\":3,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/preview-used.json", request), "queue used-code preview");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "used code preview processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/preview-used.json", result, sizeof(result)) &&
        strstr(result, "\"reason\":\"used_token\""), "used code is rejected before confirmation");
}

static void test_redemption_history_transaction_and_clear(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char code[PTC_TOKEN_V2_TEXT_SIZE];
    char request[512];
    char result[4096];
    char history_before[4096];
    char ledger_before[4096];
    char text[4096];
    char *large_history = (char *)calloc(PTC_REDEMPTION_HISTORY_FILE_SIZE, 1);
    char history_line[PTC_REDEMPTION_HISTORY_LINE_SIZE];
    PtcRedemptionHistoryRecord history_record;
    size_t history_used = 0;
    int index;
    uint8_t tier = 0;

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 60;
    pctl.played_minutes_today = 20;
    pctl.status.limited_today = true;
    pctl.status.unrestricted_today = false;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 40;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 60;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"),
        "seed active setup for redemption-history transaction");
    check_int(ptc_token_v2_tier_for_minutes(30, &tier), PTC_ERR_OK,
        "history transaction token tier selected");
    check_int(ptc_token_v2_encode(tier, 8, "kid-switch",
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", 2380, code),
        PTC_ERR_OK, "history transaction token encoded");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"history-write-fail\",\"type\":\"offline_code\","
        "\"created_at\":1,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/history-write-fail.json", request), "queue redemption with failed history write");
    mem.fail_write_path_contains = "ledger/redemption-history.jsonl";
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failed history write is processed");
    mem.fail_write_path_contains = NULL;
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/results/history-write-fail.json", result, sizeof(result)) &&
        strstr(result, "\"reason\":\"storage_write_failed\""),
        "history persistence failure returns a storage error");
    check_true(pctl.restore_called, "history persistence failure restores the PCTL snapshot");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/ledger/redemption-history.jsonl") &&
        !mem.storage.vtable->exists(&mem.storage, "app/ledger/used_nonces.jsonl"),
        "history persistence failure records neither audit row nor nonce");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
        strstr(text, "\"today_override_present\":false"),
        "history persistence failure restores the previous rules");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"history-retry\",\"type\":\"offline_code\","
        "\"created_at\":2,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/history-retry.json", request), "retry code after history failure");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "code remains reusable after history failure");
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/redemption-history.jsonl", history_before, sizeof(history_before)) &&
        count_lines(history_before) == 1, "retry creates exactly one history row");
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/used_nonces.jsonl", ledger_before, sizeof(ledger_before)),
        "retry consumes the nonce once");

    check_int(ptc_token_v2_encode(tier, 10, "kid-switch",
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", 2380, code),
        PTC_ERR_OK, "activity failure token encoded");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"activity-write-fail\",\"type\":\"offline_code\","
        "\"created_at\":2,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/activity-write-fail.json", request),
        "queue redemption with failed family activity write");
    mem.fail_write_path_contains_once = "activity/history.jsonl";
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failed family activity write is processed");
    mem.fail_write_path_contains_once = NULL;
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/used_nonces.jsonl", text, sizeof(text)) &&
        strcmp(text, ledger_before) == 0,
        "family activity failure does not consume the offline-code nonce");
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/redemption-history.jsonl", text, sizeof(text)) &&
        strcmp(text, history_before) == 0,
        "family activity failure rolls the redemption audit row back");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/clear-history.json",
        "{\"version\":1,\"request_id\":\"clear-history\",\"type\":\"clear_redemption_history\","
        "\"created_at\":3,\"payload\":{}}"), "queue history clear");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "history clear is processed");
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/redemption-history.jsonl", text, sizeof(text)) && text[0] == '\0',
        "history clear empties the audit file");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/ledger/redemption-history.clear-backup.tmp"),
        "history clear removes temporary backup file");
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/used_nonces.jsonl", text, sizeof(text)) &&
        strcmp(text, ledger_before) == 0, "history clear preserves the nonce ledger");

    check_true(mem.storage.vtable->write_text_atomic(
        &mem.storage, "app/ledger/redemption-history.jsonl", history_before),
        "restore a history row before failed clear");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/clear-history-fail.json",
        "{\"version\":1,\"request_id\":\"clear-history-fail\",\"type\":\"clear_redemption_history\","
        "\"created_at\":4,\"payload\":{}}"), "queue failed history clear");
    mem.fail_write_path_contains = "ledger/redemption-history.jsonl";
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failed history clear is processed");
    mem.fail_write_path_contains = NULL;
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/redemption-history.jsonl", text, sizeof(text)) &&
        strcmp(text, history_before) == 0, "failed clear preserves all history rows");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/ledger/redemption-history.clear-backup.tmp"),
        "failed history clear removes temporary backup file");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/clear-result-fail.json",
        "{\"version\":1,\"request_id\":\"clear-result-fail\",\"type\":\"clear_redemption_history\","
        "\"created_at\":5,\"payload\":{}}"), "queue clear with failed result write");
    mem.fail_write_path_contains = "results/clear-result-fail.json";
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "clear result failure is processed");
    mem.fail_write_path_contains = NULL;
    check_true(mem.storage.vtable->read_text(
            &mem.storage, "app/ledger/redemption-history.jsonl", text, sizeof(text)) &&
        strcmp(text, history_before) == 0, "unconfirmed clear rolls history back");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/ledger/redemption-history.clear-backup.tmp"),
        "unconfirmed clear removes temporary backup file");

    memset(&history_record, 0, sizeof(history_record));
    history_record.day_index = 2380;
    history_record.token_version = 2;
    history_record.grant_minutes = 15;
    history_record.effective_add_minutes = 15;
    history_record.remaining_after_available = true;
    history_record.remaining_after_minutes = 60;
    large_history[0] = '\0';
    for (index = 0; index < (int)PTC_REDEMPTION_HISTORY_MAX_RECORDS; ++index) {
        size_t length;
        history_record.redeemed_at = 1000 + index;
        check_true(ptc_redemption_history_format_line(
            history_line, sizeof(history_line), &history_record), "capped history fixture formats");
        length = strlen(history_line);
        check_true(history_used + length + 2u <= PTC_REDEMPTION_HISTORY_FILE_SIZE, "capped history fixture fits");
        memcpy(large_history + history_used, history_line, length);
        history_used += length;
        large_history[history_used++] = '\n';
        large_history[history_used] = '\0';
    }
    check_true(mem.storage.vtable->write_text_atomic(
        &mem.storage, "app/ledger/redemption-history.jsonl", large_history),
        "seed max redemption-history rows");
    check_true(mem.storage.vtable->read_text(&mem.storage,
            "app/ledger/redemption-history.jsonl", large_history, PTC_REDEMPTION_HISTORY_FILE_SIZE) &&
        count_lines(large_history) == (int)PTC_REDEMPTION_HISTORY_MAX_RECORDS,
        "max seeded redemption-history rows are readable");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"limit\",\"minutes\":1435},{\"mode\":\"limit\",\"minutes\":1435},"
        "{\"mode\":\"limit\",\"minutes\":1435},{\"mode\":\"limit\",\"minutes\":1435},"
        "{\"mode\":\"limit\",\"minutes\":1435},{\"mode\":\"limit\",\"minutes\":1435},"
        "{\"mode\":\"limit\",\"minutes\":1435}],\"today_override_present\":false}"),
        "seed near-cap weekly rule");
    fake_time.snapshot.unix_seconds = 1783526401;
    check_int(ptc_token_v2_encode(tier, 9, "kid-switch",
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", 2380, code),
        PTC_ERR_OK, "capped history token encoded");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"history-cap\",\"type\":\"offline_code\","
        "\"created_at\":6,\"payload\":{\"code\":\"%s\"}}", code);
    check_true(mem.storage.vtable->write_text_atomic(
        &mem.storage, "app/inbox/pending/history-cap.json", request),
        "queue redemption against full history");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "full redemption history accepts a new success");
    check_true(mem.storage.vtable->read_text(&mem.storage,
            "app/results/history-cap.json", result, sizeof(result)) && strstr(result, "\"status\":\"ok\""),
        "full redemption history request commits successfully");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/ledger/redemption-history.jsonl", large_history, PTC_REDEMPTION_HISTORY_FILE_SIZE),
        "full redemption history remains readable");
    check_int(count_lines(large_history), (int)PTC_REDEMPTION_HISTORY_MAX_RECORDS,
        "full redemption history stays capped at max rows");
    check_true(strstr(large_history, "\"redeemed_at\":1000,") == NULL,
        "full redemption history drops the oldest row");
    check_true(strstr(large_history, "\"redeemed_at\":1001,") != NULL,
        "full redemption history keeps the next-oldest row");
    check_true(strstr(large_history, "\"effective_add_minutes\":5,") != NULL,
        "full redemption history records the effective capped credit");
    free(large_history);
}

static void test_play_timer_layout(void)
{
    uint16_t words[PTC_PLAY_TIMER_SETTINGS_WORDS] = {
        0x0101U, 0x0001U, 0U, 0U, 0U, 0U, 0U,
        0x0600U, 0x0100U, 60U, 0U,
        0x0600U, 0x0100U, 60U, 0U,
        0x0600U, 0x0100U, 60U, 0U,
        0x0600U, 0x0100U, 60U, 0U,
        0x0600U, 0x0100U, 60U, 0U,
        0x0600U, 0x0100U, 60U, 0U,
        0x0600U, 0x0100U, 60U
    };
    uint16_t minutes = 0;
    PtcPlayTimerDayMode mode = PTC_PLAY_TIMER_DAY_MODE_UNKNOWN;
    check_true(ptc_play_timer_settings_valid(words, PTC_PLAY_TIMER_SETTINGS_WORDS), "0x44 PCTL layout accepted");
    check_true(ptc_play_timer_settings_get_minutes(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4, &minutes), "weekday minutes readable");
    check_int(minutes, 60, "weekday minutes preserve units");
    check_true(ptc_play_timer_settings_get_mode(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4, &mode, &minutes) &&
        mode == PTC_PLAY_TIMER_DAY_MODE_LIMIT && minutes == 60,
        "daily mode is derived from the configured settings independently of runtime overrides");
    check_true(ptc_play_timer_settings_set_day(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4, false,
        PTC_PLAY_TIMER_UNLIMITED) &&
        ptc_play_timer_settings_get_mode(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4, &mode, &minutes) &&
        mode == PTC_PLAY_TIMER_DAY_MODE_UNLIMITED,
        "configured unlimited day is classified explicitly");
    check_true(ptc_play_timer_settings_set_day(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4, true, 0U) &&
        ptc_play_timer_settings_get_mode(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4, &mode, &minutes) &&
        mode == PTC_PLAY_TIMER_DAY_MODE_BLOCKED,
        "configured blocked day is classified explicitly");
    words[23] = 0U;
    words[24] = 0U;
    words[25] = 60U;
    check_true(!ptc_play_timer_settings_get_mode(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4, &mode, &minutes),
        "ambiguous disabled-day layout is not guessed as unlimited");
    check_true(!ptc_play_timer_settings_day_is_unconfigured(words, PTC_PLAY_TIMER_SETTINGS_WORDS, 4),
        "disabled day with residual minutes is not classified as unconfigured");
    words[24] = PTC_PLAY_TIMER_DAY_RESTRICTED;
    words[25] = 1500;
    check_true(!ptc_play_timer_settings_valid(words, PTC_PLAY_TIMER_SETTINGS_WORDS),
        "active day with out-of-range minutes rejected");
    words[24] = 0x0200U;
    words[25] = 60U;
    check_true(!ptc_play_timer_settings_valid(words, PTC_PLAY_TIMER_SETTINGS_WORDS),
        "invalid limitTimeEnabled byte rejected");
    words[24] = PTC_PLAY_TIMER_DAY_RESTRICTED;
    words[23] = 60U; /* bedStartMin == 60 invalid */
    check_true(!ptc_play_timer_settings_valid(words, PTC_PLAY_TIMER_SETTINGS_WORDS),
        "out-of-range bedtime minute rejected");
    words[23] = (uint16_t)(24U << 8); /* bedResetHour == 24 invalid */
    check_true(!ptc_play_timer_settings_valid(words, PTC_PLAY_TIMER_SETTINGS_WORDS),
        "out-of-range bedtime reset hour rejected");

    /* Real-device upgraded HOS 22.5.0 fixture: residual bytes in disabled Sun/Mon
       slots and Tue active limit with bedResetHour==0 (bedStartHour==6). */
    {
        uint16_t upgraded[PTC_PLAY_TIMER_SETTINGS_WORDS] = {
            0x0101U, 0x0001U, 0U, 0U, 0U, 0U, 0U,
            0x0000U, 0x0000U, 0x0600U, 0x0100U,
            0x003bU, 0x0000U, 0x0000U, 0x0600U,
            0x0000U, 0x0100U, 0x003cU, 0x0000U,
            0U, 0U, 0U, 0U,
            0U, 0U, 0U, 0U,
            0U, 0U, 0U, 0U,
            0U, 0U, 0U
        };
        check_true(ptc_play_timer_settings_valid(upgraded, PTC_PLAY_TIMER_SETTINGS_WORDS),
            "upgraded HOS 22.5.0 0x44 layout with disabled residual bytes accepted");
        check_true(ptc_play_timer_settings_get_mode(upgraded, PTC_PLAY_TIMER_SETTINGS_WORDS, 2, &mode, &minutes) &&
            mode == PTC_PLAY_TIMER_DAY_MODE_LIMIT && minutes == 60U,
            "active Tuesday limit with bedResetHour==0 decoded accurately");
        check_true(ptc_play_timer_settings_day_is_unconfigured(upgraded, PTC_PLAY_TIMER_SETTINGS_WORDS, 1),
            "Monday with limitTimeEnabled==0 and limitTime==0 classified as unconfigured");
        check_true(!ptc_play_timer_settings_get_mode(upgraded, PTC_PLAY_TIMER_SETTINGS_WORDS, 0, &mode, &minutes) &&
            !ptc_play_timer_settings_day_is_unconfigured(upgraded, PTC_PLAY_TIMER_SETTINGS_WORDS, 0),
            "Sunday disabled slot with residual limitTime==1536 is neither unlimited nor unconfigured");
        check_true(ptc_play_timer_settings_set_day(upgraded, PTC_PLAY_TIMER_SETTINGS_WORDS, 2, true, 90U) &&
            ptc_play_timer_settings_get_mode(upgraded, PTC_PLAY_TIMER_SETTINGS_WORDS, 2, &mode, &minutes) &&
            mode == PTC_PLAY_TIMER_DAY_MODE_LIMIT && minutes == 90U,
            "upgraded layout remains writable on active day");
    }

    /* Official bedtime (21:30 -> 07:30) with active play-time limit is accepted
       and preserved when PlayWise updates the day's play-time limit. */
    {
        uint16_t bedtime_words[PTC_PLAY_TIMER_SETTINGS_WORDS] = {0};
        bedtime_words[0] = 0x0101U;
        bedtime_words[1] = 0x0001U;
        /* Day 3 (Wed): base=19; words[18]=bedEn(1)|bedStartH(21<<8),
           words[19]=bedStartM(30)|bedResetH(7<<8), words[20]=bedResetM(30)|limEn(1<<8), words[21]=60 */
        bedtime_words[18] = (uint16_t)(1U | (21U << 8));
        bedtime_words[19] = (uint16_t)(30U | (7U << 8));
        bedtime_words[20] = (uint16_t)(30U | (1U << 8));
        bedtime_words[21] = 60U;
        check_true(ptc_play_timer_settings_valid(bedtime_words, PTC_PLAY_TIMER_SETTINGS_WORDS),
            "official bedtime fields accepted by 0x44 layout validator");
        check_true(ptc_play_timer_settings_get_mode(bedtime_words, PTC_PLAY_TIMER_SETTINGS_WORDS, 3, &mode, &minutes) &&
            mode == PTC_PLAY_TIMER_DAY_MODE_LIMIT && minutes == 60U,
            "day with custom bedtime parses play-time limit");
        check_true(ptc_play_timer_settings_set_day(bedtime_words, PTC_PLAY_TIMER_SETTINGS_WORDS, 3, true, 90U) &&
            bedtime_words[18] == (uint16_t)(1U | (21U << 8)) &&
            bedtime_words[19] == (uint16_t)(30U | (7U << 8)) &&
            bedtime_words[20] == (uint16_t)(30U | (1U << 8)) &&
            bedtime_words[21] == 90U,
            "updating limited day preserves active native bedtime fields");
        check_true(ptc_play_timer_settings_set_day(bedtime_words, PTC_PLAY_TIMER_SETTINGS_WORDS, 3, false,
                PTC_PLAY_TIMER_UNLIMITED) &&
            bedtime_words[19] == (uint16_t)(30U | (7U << 8)) &&
            bedtime_words[20] == 30U &&
            bedtime_words[21] == PTC_PLAY_TIMER_UNLIMITED &&
            ptc_play_timer_settings_get_mode(bedtime_words, PTC_PLAY_TIMER_SETTINGS_WORDS, 3, &mode, &minutes) &&
            mode == PTC_PLAY_TIMER_DAY_MODE_UNLIMITED,
            "clearing limit on bedtime day preserves native bedtime fields");
    }

    /* Active DAILY mode (enabled==1, timerMode==0, non-zero daily block) is rejected
       so PlayWise never misreads daily settings as unconfigured weekly slots. */
    {
        uint16_t daily_words[PTC_PLAY_TIMER_SETTINGS_WORDS] = {0};
        daily_words[0] = 0x0101U;
        daily_words[1] = 0x0000U;
        daily_words[4] = PTC_PLAY_TIMER_DAY_RESTRICTED;
        daily_words[5] = 60U;
        check_true(!ptc_play_timer_settings_valid(daily_words, PTC_PLAY_TIMER_SETTINGS_WORDS),
            "active DAILY timerMode layout rejected");
    }
}

static void test_credential_policy(void)
{
    const uint8_t random_bytes[3] = {0xabU, 0xcdU, 0xefU};
    char device_id[PTC_DEVICE_ID_MAX_LEN + 1];
    char secret[PTC_GRANT_SECRET_MAX_LEN + 1];
    char url[768];
    uint8_t temp[qrcodegen_BUFFER_LEN_MAX];
    uint8_t qr[qrcodegen_BUFFER_LEN_MAX];
    memset(secret, 'a', 32U);
    secret[32] = '\0';
    check_true(ptc_device_id_valid("kid-switch"), "device ID accepts safe characters");
    check_true(!ptc_device_id_valid("kid switch"), "device ID rejects whitespace");
    check_true(ptc_grant_secret_valid(secret), "32-character secret accepted");
    check_true(ptc_grant_secret_is_demo(PTC_DEMO_GRANT_SECRET), "public demo secret recognized");
    check_true(ptc_random_device_id(random_bytes, device_id, sizeof(device_id)) &&
        strcmp(device_id, "playwise-abcdef") == 0, "random device ID is readable");
    check_true(ptc_build_pairing_url("kid-switch", secret, url, sizeof(url)) &&
        strstr(url, PTC_PAIRING_BASE_URL "#device_id=kid-switch&grant_secret=") == url,
        "pairing URL uses fragment fields");
    check_true(ptc_pairing_base_url_valid("https://parent.example/playwise?source=switch"), "custom HTTPS pairing base accepted");
    check_true(ptc_pairing_base_url_valid("http://192.168.1.8:8080/playwise"), "private HTTP pairing base accepted");
    check_true(!ptc_pairing_base_url_valid("http://example.com/playwise"), "public HTTP pairing base rejected");
    check_true(!ptc_pairing_base_url_valid("https://user:pass@example.com/playwise"), "pairing URL userinfo rejected");
    check_true(!ptc_pairing_base_url_valid("https://example.com/playwise#old"), "existing fragment rejected");
    check_true(!ptc_pairing_base_url_valid("https://:443/playwise"), "empty pairing host rejected");
    check_true(!ptc_pairing_base_url_valid("https://example.com:bad/playwise"), "invalid pairing port rejected");
    check_true(ptc_build_pairing_url_with_base("https://parent.example/app?source=switch", "kid-switch", secret, url, sizeof(url)) &&
        strstr(url, "https://parent.example/app?source=switch#device_id=kid-switch&grant_secret=") == url,
        "custom pairing URL preserves path and query before fragment");
    check_true(qrcodegen_encodeText(url, temp, qr, qrcodegen_Ecc_MEDIUM,
        qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true) &&
        qrcodegen_getSize(qr) > 0, "pairing URL encodes as QR");
}

static void test_album_restriction_transaction(void)
{
    PtcMemStorage mem;
    PtcAlbumRestrictionStatus status;
    char transformed[1024];
    char restored[1024];
    char error[160];
    const char *original = "[default_config]\r\nvalue=true\r\n[hbl_config]\r\noverride_any_app=true\r\n[other]\r\nkeep=yes\r\n";
    ptc_mem_storage_init(&mem);
    check_true(ptc_album_restriction_transform_ini(original, transformed, sizeof(transformed)),
               "album INI transforms safely");
    check_true(strstr(transformed, "[other]\r\nkeep=yes") != NULL &&
               strstr(transformed, "program_id_0=0100000000001003") != NULL &&
               strstr(transformed, "override_key_0=X") != NULL &&
               strstr(transformed, "override_key_0=!R+X") == NULL &&
               strstr(transformed, "override_any_app=true") == NULL,
               "controller INI preserves unrelated sections and replaces hbl config with a supported key");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, original),
               "seed Atmosphere override config");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_PACKAGE_PATH, "[package]\nname=Album\n"),
               "seed More Menu package");
    check_true(ptc_album_restriction_enable(&mem.storage, error, sizeof(error)), "album restriction enables transactionally");
    check_true(!mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_PACKAGE_PATH) &&
               mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_PACKAGE_BACKUP_PATH) &&
               mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_OVERRIDE_BACKUP_PATH) &&
               mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_STATE_PATH),
               "album files are backed up beside their originals");
    check_true(ptc_album_restriction_get_status(&mem.storage, &status) &&
               status.state == PTC_ALBUM_RESTRICTION_CONFIGURED && status.backup_valid,
               "configured album restriction is detected with valid backup");
    check_true(ptc_album_restriction_restore(&mem.storage, false, error, sizeof(error)), "album restriction restores backup");
    check_true(mem.storage.vtable->read_text(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, restored, sizeof(restored)) &&
               strcmp(restored, original) == 0 && mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_PACKAGE_PATH),
               "album restore is byte exact and restores removed package");
    check_true(ptc_album_restriction_get_status(&mem.storage, &status) &&
               status.state == PTC_ALBUM_RESTRICTION_OFF &&
               !mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_STATE_PATH) &&
               !mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_OVERRIDE_BACKUP_PATH) &&
               !mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_PACKAGE_BACKUP_PATH),
               "completed restore consumes adjacent recovery files and reports off");

    ptc_mem_storage_init(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, transformed),
               "seed externally configured album entry");
    check_true(ptc_album_restriction_get_status(&mem.storage, &status) &&
               status.state == PTC_ALBUM_RESTRICTION_EXTERNAL && !status.backup_valid,
               "matching external config without a PlayWise transaction is not an anomaly");
    check_true(!ptc_album_restriction_enable(&mem.storage, error, sizeof(error)) &&
               !mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_STATE_PATH),
               "external config is not adopted using a false pre-change backup");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
                   PTC_ALBUM_STATE_PATH, "invalid\n") &&
               ptc_album_restriction_get_status(&mem.storage, &status) &&
               status.state == PTC_ALBUM_RESTRICTION_ANOMALY,
               "configured PlayWise transaction with a missing backup remains anomalous");

    ptc_mem_storage_init(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, original),
               "seed rollback config");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_PACKAGE_PATH, "package"),
               "seed rollback package");
    mem.fail_rename_path_contains = "Photo Album/package.ini";
    check_true(!ptc_album_restriction_enable(&mem.storage, error, sizeof(error)), "package backup failure rejects album restriction");
    mem.fail_rename_path_contains = NULL;
    check_true(mem.storage.vtable->read_text(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, restored, sizeof(restored)) &&
               strcmp(restored, original) == 0 && mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_PACKAGE_PATH) &&
               !mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_STATE_PATH),
               "package backup failure rolls both files back");

    ptc_mem_storage_init(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, original) &&
               ptc_album_restriction_enable(&mem.storage, error, sizeof(error)), "seed configured conflict case");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, "[external]\nkeep=me\n"),
               "simulate external override edit");
    check_true(!ptc_album_restriction_restore(&mem.storage, false, error, sizeof(error)),
               "ordinary restore refuses external edits");
    check_true(ptc_album_restriction_restore(&mem.storage, true, error, sizeof(error)) &&
               mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_OVERRIDE_CONFLICT_PATH),
               "forced restore first preserves an external-edit rescue copy");

    ptc_mem_storage_init(&mem);
    check_true(ptc_album_restriction_enable(&mem.storage, error, sizeof(error)),
               "album entry supports both original files being absent");
    check_true(!mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_OVERRIDE_BACKUP_PATH) &&
               !mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_PACKAGE_BACKUP_PATH) &&
               ptc_album_restriction_restore(&mem.storage, false, error, sizeof(error)) &&
               !mem.storage.vtable->exists(&mem.storage, PTC_ALBUM_OVERRIDE_PATH),
               "restore removes a PlayWise-created override when no original existed");

    ptc_mem_storage_init(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, original) &&
               mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_BACKUP_PATH, "occupied") &&
               !ptc_album_restriction_enable(&mem.storage, error, sizeof(error)),
               "enable never overwrites an existing adjacent backup");

    ptc_mem_storage_init(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, original),
               "seed first-rename rollback case");
    mem.fail_rename_path_contains = "override_config.ini";
    check_true(!ptc_album_restriction_enable(&mem.storage, error, sizeof(error)),
               "first backup rename failure rejects enable");
    mem.fail_rename_path_contains = NULL;
    check_true(mem.storage.vtable->read_text(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, restored, sizeof(restored)) &&
               strcmp(restored, original) == 0,
               "first backup rename failure leaves the original in place");

    ptc_mem_storage_init(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, original) &&
               ptc_album_restriction_enable(&mem.storage, error, sizeof(error)),
               "seed corrupt backup case");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_BACKUP_PATH, "corrupt") &&
               ptc_album_restriction_get_status(&mem.storage, &status) &&
               status.state == PTC_ALBUM_RESTRICTION_ANOMALY &&
               !ptc_album_restriction_restore(&mem.storage, true, error, sizeof(error)),
               "corrupt adjacent backup blocks all restoration");

    ptc_mem_storage_init(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, original) &&
               ptc_album_restriction_enable(&mem.storage, error, sizeof(error)) &&
               mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_PATH, "[external]\n") &&
               mem.storage.vtable->write_text_atomic(&mem.storage, PTC_ALBUM_OVERRIDE_CONFLICT_PATH, "occupied") &&
               !ptc_album_restriction_restore(&mem.storage, true, error, sizeof(error)),
               "forced restore never overwrites an existing conflict rescue file");
}

static void test_eye_care_cycle_and_stale_skip(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime clock;
    PtcSysmodule sysmodule;
    char request[512];
    char result[8192];
    PtcEyeCarePolicy invalid = {true, 0, 10};
    unsigned long long current_break_id = 0;

    check_true(!ptc_eye_care_policy_is_valid(&invalid), "eye care rejects zero play minutes");
    invalid.play_minutes = 40;
    invalid.rest_minutes = 61;
    check_true(!ptc_eye_care_policy_is_valid(&invalid), "eye care rejects rest over 60 minutes");
    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 60;
    pctl.status.limited_today = true;
    pctl.status.unrestricted_today = false;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 60;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 60;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&clock, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &clock.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\","
        "\"restriction_cleared\":true,\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"),
        "seed active setup for eye care");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60}],\"eye_care_enabled\":true,"
        "\"eye_care_play_minutes\":2,\"eye_care_rest_minutes\":1}"),
        "seed eye care rule");
    for (int sample = 0; sample < 4; ++sample) {
        PtcCompanionResultSummary summary;
        char pending[128], completed[128];
        pctl.status.remaining_available = sample != 1;
        pctl.status.play_timer_enabled = sample != 2;
        pctl.configured_minutes = sample == 3 ? 90 : 60;
        snprintf(pending, sizeof(pending), "app/inbox/pending/eye-first-%d.json", sample);
        snprintf(completed, sizeof(completed), "app/results/eye-first-%d.json", sample);
        snprintf(request, sizeof(request),
            "{\"version\":1,\"request_id\":\"eye-first-%d\",\"type\":\"status\",\"created_at\":1,\"payload\":{}}",
            sample);
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage, pending, request),
            "queue first eye care status before scheduler baseline");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "process first eye care status");
        check_true(mem.storage.vtable->read_text(&mem.storage, completed, result, sizeof(result)) &&
            ptc_companion_result_summary_parse(result, &summary) &&
            strcmp(summary.eye_care_phase, sample == 0 ? "playing" : "unknown") == 0 &&
            summary.eye_care_used_minutes == 0,
            "first refresh projects reliable usage; missing or mismatched reads stay unknown");
        check_int((int)pctl.apply_target_calls, 0, "status projection never applies PCTL targets");
        check_int((int)pctl.start_timer_calls, 0, "status projection never starts the timer");
    }
    pctl.status.remaining_available = true;
    pctl.status.play_timer_enabled = true;
    pctl.configured_minutes = 60;
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    {
        PtcCompanionResultSummary summary;
        char baseline[8192];
        unsigned int writes = pctl.apply_target_calls;
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", baseline,
            sizeof(baseline)), "capture established eye care baseline");
        pctl.played_minutes_today = 1;
        pctl.status.remaining_minutes = 59;
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
            "app/inbox/pending/eye-fresh-delta.json",
            "{\"version\":1,\"request_id\":\"eye-fresh-delta\",\"type\":\"status\",\"created_at\":1,\"payload\":{}}"),
            "queue fresh usage before the next scheduler tick");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "fresh usage status is processed");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/eye-fresh-delta.json",
            result, sizeof(result)) && ptc_companion_result_summary_parse(result, &summary) &&
            strcmp(summary.eye_care_phase, "playing") == 0 && summary.eye_care_used_minutes == 1,
            "fresh result includes the usage delta before the scheduler persists it");
        check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", result,
            sizeof(result)) && strcmp(result, baseline) == 0,
            "status projection preserves the persisted cycle baseline");
        check_int((int)pctl.apply_target_calls, (int)writes,
            "fresh usage projection does not apply a control target");
    }
    pctl.played_minutes_today = 2;
    pctl.status.remaining_minutes = 58;
    clock.snapshot.unix_seconds += 120;
    pctl.write_error = PTC_ERR_PCTL_WRITE_FAILED;
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    check_true(!pctl.status.blocked_today, "failed eye care write keeps previous target");
    pctl.write_error = PTC_ERR_OK;
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    check_true(pctl.status.blocked_today && pctl.last_target.mode == PTC_PCTL_TARGET_BLOCKED,
        "eye care blocks after configured host usage");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/eye-rest-status.json",
        "{\"version\":1,\"request_id\":\"eye-rest-status\",\"type\":\"status\",\"created_at\":1,\"payload\":{}}"),
        "queue eye care rest status");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "eye care rest status is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/eye-rest-status.json", result, sizeof(result)) &&
        strstr(result, "\"daily_allowance\":false") && strstr(result, "\"eye_care\":true"),
        "eye care break is not reported as exhausted daily allowance");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", result, sizeof(result)) &&
        strstr(result, "\"eye_care_resting\":true"), "eye care break persists across restart");
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &clock.provider);
    check_true(ptc_companion_skip_eye_care_break_request_json(request, sizeof(request),
        "stale-eye-skip", clock.snapshot.unix_seconds, 999) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/stale-eye-skip.json", request),
        "queue stale eye care skip");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "stale eye care skip is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/stale-eye-skip.json", result, sizeof(result)) &&
        strstr(result, "\"status\":\"error\""), "stale eye care skip is rejected");
    check_true(pctl.status.blocked_today, "stale skip never releases restriction");
    clock.snapshot.unix_seconds += 60;
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    check_true(pctl.status.limited_today && !pctl.status.blocked_today &&
        pctl.last_target.minutes == 60, "elapsed rest restores daily target");
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    clock.snapshot.unix_seconds += 600;
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    check_true(!pctl.status.blocked_today,
        "sleep without PCTL usage change does not consume eye care play time");
    pctl.played_minutes_today = 4;
    pctl.status.remaining_minutes = 56;
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    check_true(pctl.status.blocked_today, "eye care starts the next break after more usage");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", result, sizeof(result)) &&
        strstr(result, "\"eye_care_break_id\":") &&
        sscanf(strstr(result, "\"eye_care_break_id\":"),
            "\"eye_care_break_id\":%llu", &current_break_id) == 1 && current_break_id != 0,
        "new eye care break has a persisted nonzero instance id");
    check_true(ptc_companion_skip_eye_care_break_request_json(request, sizeof(request),
        "current-eye-skip", clock.snapshot.unix_seconds, current_break_id) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/current-eye-skip.json", request),
        "queue current eye care skip");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "current eye care skip is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/current-eye-skip.json", result, sizeof(result)) &&
        strstr(result, "\"status\":\"ok\""), "current eye care skip succeeds once");
    check_true(pctl.status.limited_today && !pctl.status.blocked_today,
        "successful eye care skip begins a new play cycle");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"unlimited\",\"minutes\":0},"
        "{\"mode\":\"unlimited\",\"minutes\":0},{\"mode\":\"unlimited\",\"minutes\":0},"
        "{\"mode\":\"unlimited\",\"minutes\":0},{\"mode\":\"unlimited\",\"minutes\":0},"
        "{\"mode\":\"unlimited\",\"minutes\":0},{\"mode\":\"unlimited\",\"minutes\":0}],"
        "\"eye_care_enabled\":true,\"eye_care_play_minutes\":2,\"eye_care_rest_minutes\":1}"),
        "change original rule to unlimited while eye care is active");
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    check_true(pctl.status.unrestricted_today && pctl.last_target.mode == PTC_PCTL_TARGET_UNLIMITED,
        "unlimited rule remains truly unlimited during eye care");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"unlimited\",\"minutes\":0},"
        "{\"mode\":\"unlimited\",\"minutes\":0},{\"mode\":\"unlimited\",\"minutes\":0},"
        "{\"mode\":\"unlimited\",\"minutes\":0},{\"mode\":\"unlimited\",\"minutes\":0},"
        "{\"mode\":\"unlimited\",\"minutes\":0},{\"mode\":\"unlimited\",\"minutes\":0}],"
        "\"eye_care_enabled\":false,\"eye_care_play_minutes\":2,\"eye_care_rest_minutes\":1}"),
        "disable eye care on original unlimited rule");
    (void)ptc_sysmodule_enforce_tick(&sysmodule);
    check_true(pctl.status.unrestricted_today && pctl.last_target.mode == PTC_PCTL_TARGET_UNLIMITED,
        "disabling eye care restores original unlimited target");
}

static void test_daily_enforce_does_not_start_play_timer(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[8192];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 1);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"),
        "seed active setup for passive daily enforce");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/state.json",
        "{\"version\":1,\"last_enforced_day_index\":2379,\"last_enforced_mode\":1,\"last_enforced_minutes\":60,"
        "\"apply_status\":\"idle\",\"apply_pending_confirmation\":false,\"apply_confirmation_deadline\":0,"
        "\"pending_mode\":0,\"pending_minutes\":0,\"updated_at\":0}"),
        "seed previous-day enforce state");

    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1,
        "new day synchronizes its configured rule");
    check_int((long)pctl.apply_target_calls, 1,
        "new day writes the configured PCTL target once");
    check_int((long)pctl.start_timer_calls, 0,
        "new day does not start a wall-clock timer without application lifecycle evidence");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/state.json", text, sizeof(text)) &&
        strstr(text, "\"last_enforced_day_index\":2380") &&
        strstr(text, "\"apply_pending_confirmation\":false"),
        "passive settings confirmation persists the new day as enforced");
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 0,
        "unchanged today rule needs no second synchronization");
    check_int((long)pctl.start_timer_calls, 0,
        "unchanged today rule never activates the timer");

    /* Drifted or reset PCTL status (e.g. emulator restart or external reset) must be re-enforced */
    pctl.status.unrestricted_today = true;
    pctl.status.limited_today = false;
    pctl.status.configured_minutes = 0;
    pctl.status.remaining_available = false;
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1,
        "drifted PCTL status triggers re-synchronization even on same day");
    check_int((long)pctl.apply_target_calls, 2,
        "drifted PCTL status writes target again");
    check_true(pctl.status.limited_today && pctl.status.configured_minutes == 60,
        "PCTL status is restored to today configured limit");
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 0,
        "restored PCTL status needs no further synchronization");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/future-weekly.json",
        "{\"version\":1,\"request_id\":\"future-weekly\",\"type\":\"set_weekly_template\","
        "\"created_at\":2,\"payload\":{\"days\":[{\"mode\":\"limit\",\"minutes\":90},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":0}]}}"),
        "queue a weekly template containing a future rule change");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "future weekly rule change is persisted");
    check_int((long)pctl.start_timer_calls, 0,
        "future weekly rule modification never activates the timer");

    long apply_calls_before_today_weekly = (long)pctl.apply_target_calls;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/today-weekly.json",
        "{\"version\":1,\"request_id\":\"today-weekly\",\"type\":\"set_weekly_template\","
        "\"created_at\":3,\"payload\":{\"days\":[{\"mode\":\"limit\",\"minutes\":90},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":45},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":0}]}}"),
        "queue a weekly template modifying today's rule from 60 to 45 mins");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "today weekly rule change is processed");
    check_true((long)pctl.apply_target_calls > apply_calls_before_today_weekly,
        "modifying today's rule via weekly template applies target to PCTL synchronously");
    check_int((long)pctl.last_target.mode, (long)PTC_PCTL_TARGET_LIMIT,
        "PCTL target mode reflects updated today limit");
    check_int((long)pctl.last_target.minutes, 45,
        "PCTL target minutes reflects updated today limit of 45");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/today-weekly.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") &&
        strstr(text, "\"remaining_minutes\":45"),
        "result JSON immediately reflects updated remaining minutes for today");
}

static void test_overlay_handshake_large_manifest(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char manifest[4097];
    char request[1024];
    char result[8192];
    char ready[512], after[512];
    char fingerprint[65];
    size_t length;
    unsigned int writes, starts;
    static const char ENVIRONMENT[] =
        "{\"read_ok\":true,\"hos\":\"22.5.0\",\"firmware_hash\":\"test-hash\","
        "\"model\":\"mariko-oled\",\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"}";

    seed_active_buffer_fixture(&mem, &pctl, &fake_time, &sysmodule, 60, 10, true);
    ptc_sysmodule_set_boot_id(&sysmodule, "manifest-capacity-boot");
    sha256_hex(ENVIRONMENT, fingerprint);
    writes = pctl.apply_target_calls;
    starts = pctl.start_timer_calls;
    snprintf(manifest, sizeof(manifest),
        "{\"playwise_version\":\"" PLAYWISE_VERSION "\",\"profile\":\"release\","
        "\"release_id\":\"playwise-" PLAYWISE_VERSION "+test\","
        "\"build\":{\"source_fingerprint\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",\"source_dirty\":false}}");
    length = strlen(manifest);
    /* A valid JSON manifest at preflight's maximum, beyond the old 1 KiB cap. */
    memset(manifest + length, ' ', 4095U - length);
    manifest[4095] = '\0';
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/build.json", manifest),
        "seed maximum supported source-identity manifest");
    check_true(ptc_companion_overlay_ready_request_json(request, sizeof(request),
        "large-ready", 1, "playwise-" PLAYWISE_VERSION "+test", "overlay-large", fingerprint) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/large-ready.json", request),
        "queue matching Overlay handshake with a manifest larger than 1 KiB");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "large-manifest handshake is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/large-ready.json", result, sizeof(result)) &&
        strstr(result, "\"status\":\"ok\"") && strstr(result, "\"overlay_verified\":true"),
        "large manifest is accepted by both handshake and persisted readiness validation");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/overlay/ready.json", ready, sizeof(ready)),
        "save successful large-manifest readiness preimage");

    check_true(ptc_companion_overlay_ready_request_json(request, sizeof(request),
        "large-wrong-release", 2, "other-release", "overlay-wrong", fingerprint) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/large-wrong-release.json", request),
        "queue mismatched release with a readable large manifest");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "mismatched large-manifest handshake is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/large-wrong-release.json", result, sizeof(result)) &&
        strstr(result, "\"reason\":\"overlay_unverified\""),
        "larger read capacity does not bypass release identity binding");

    manifest[4095] = ' ';
    manifest[4096] = '\0';
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/build.json", manifest),
        "seed manifest beyond the preflight capacity");
    check_true(ptc_companion_overlay_ready_request_json(request, sizeof(request),
        "large-overflow", 3, "playwise-" PLAYWISE_VERSION "+test", "overlay-overflow", fingerprint) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/large-overflow.json", request),
        "queue handshake with an oversized manifest");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "oversized manifest handshake is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/large-overflow.json", result, sizeof(result)) &&
        strstr(result, "\"reason\":\"overlay_unverified\"") && strstr(result, "\"overlay_verified\":false"),
        "oversized reads fail closed instead of accepting a truncated release field");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/overlay/ready.json", after, sizeof(after)) &&
        strcmp(ready, after) == 0, "refused handshakes preserve the successful readiness preimage");
    check_int(pctl.apply_target_calls, writes, "handshake capacity checks never apply PCTL targets");
    check_int(pctl.start_timer_calls, starts, "handshake capacity checks never start the timer");
}

static void test_bedtime_enforcement_and_overlay_recovery(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    PtcRules rules;
    char request[4096];
    char text[8192];
    char fingerprint[65];
    uint64_t instance;
    unsigned int start_timer_calls_before_enforce;
    unsigned int apply_calls;
    static const char ENVIRONMENT[] =
        "{\"read_ok\":true,\"hos\":\"22.5.0\",\"firmware_hash\":\"test-hash\","
        "\"model\":\"mariko-oled\",\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"}";

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.status.limited_today = true;
    pctl.status.unrestricted_today = false;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 0;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 60;
    pctl.status.restricted_now = true;
    pctl.status.play_timer_enabled = false;
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 60;
    pctl.played_minutes_today = 60;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 1400);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    ptc_sysmodule_set_boot_id(&sysmodule, "sysmodule-boot-1");
    seed_release_setup(&mem);
    sha256_hex(ENVIRONMENT, fingerprint);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\","
        "\"restriction_cleared\":true,\"snapshot_available\":true,\"activate_after\":0,"
        "\"last_error\":\"\"}"), "seed active setup for bedtime");

    check_true(ptc_companion_confirm_bedtime_requirements_request_json(request, sizeof(request),
        "bedtime-confirm", 1, true, false, 1, fingerprint) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage,
            "app/inbox/pending/bedtime-confirm.json", request),
        "queue bedtime risk confirmation");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "bedtime risk confirmation is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-confirm.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\""),
        "bedtime confirmation commits its result and redacted activity");

    ptc_rules_default(&rules);
    rules.bedtime.enabled = true;
    check_true(ptc_companion_set_bedtime_policy_request_json(request, sizeof(request),
        "bedtime-policy-unverified", 2, &rules.bedtime, true) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage,
            "app/inbox/pending/bedtime-policy-unverified.json", request),
        "queue first enable without an Overlay handshake or risk acknowledgement");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "unverified first enable is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-policy-unverified.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"overlay_unverified\""),
        "first enable requires an Overlay handshake or explicit risk acknowledgement");

    check_true(ptc_companion_overlay_ready_request_json(request, sizeof(request),
        "overlay-ready", 3, "playwise-" PLAYWISE_VERSION "+test", "overlay-boot-1", fingerprint) > 0 &&
        mem.storage.vtable->write_text_atomic(&mem.storage,
            "app/inbox/pending/overlay-ready.json", request),
        "queue overlay readiness handshake");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "overlay handshake is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/overlay/ready.json", text, sizeof(text)) &&
        strstr(text, "sysmodule-boot-1") && strstr(text, "playwise-" PLAYWISE_VERSION "+test"),
        "overlay handshake is bound to release and current sysmodule boot");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/environment.json",
        "{\"read_ok\":true,\"hos\":\"22.5.1\",\"firmware_hash\":\"changed\","
        "\"model\":\"mariko-oled\",\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"}"),
        "change environment after manual confirmation");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-status-changed.json",
        "{\"version\":1,\"request_id\":\"bedtime-status-changed\","
        "\"type\":\"status\",\"created_at\":4,\"payload\":{}}"),
        "queue status after the environment fingerprint changes");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "changed-environment status is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-status-changed.json", text, sizeof(text)) &&
        strstr(text, "\"official_setting_confirmed\":false") &&
        strstr(text, "\"overlay_verified\":false"),
        "environment change invalidates both persisted safety confirmations");

    check_true(ptc_companion_set_bedtime_policy_request_json(request, sizeof(request),
        "bedtime-policy", 4, &rules.bedtime, true) > 0,
        "format active bedtime policy");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-policy.json", request), "queue bedtime policy");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "bedtime policy is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-policy.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"bedtime_confirmation_required\"") &&
        strstr(text, "\"overlay_verified\":false"),
        "environment change invalidates both confirmation and Overlay handshake");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/environment.json", ENVIRONMENT),
        "restore confirmed environment");
    check_true(ptc_companion_set_bedtime_policy_request_json(request, sizeof(request),
        "bedtime-policy-retry", 5, &rules.bedtime, true) > 0,
        "format confirmed bedtime policy retry");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-policy-retry.json", request), "retry bedtime policy");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "confirmed bedtime policy is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-policy-retry.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\""),
        "confirmed environment accepts the bedtime policy");
    start_timer_calls_before_enforce = pctl.start_timer_calls;
    check_int(ptc_sysmodule_enforce_tick(&sysmodule), 1, "active bedtime enters restriction");
    check_int(pctl.last_target.mode, PTC_PCTL_TARGET_BLOCKED,
        "bedtime is a blocked overlay over the daily quota");
    check_int((long)pctl.start_timer_calls, (long)start_timer_calls_before_enforce,
        "bedtime does not use the unqualified 1451 fallback");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/backups/bedtime_pctl_snapshot.json"),
        "bedtime entry persists an exact rollback snapshot");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/backups/bedtime_pctl_snapshot.json", text, sizeof(text)) &&
        mem.storage.vtable->write_text_atomic(&mem.storage,
            "app/backups/install_pctl_snapshot.json", text),
        "seed the full recovery fixture from the exact pre-bedtime snapshot");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-code.json",
        "{\"version\":1,\"request_id\":\"bedtime-code\",\"type\":\"offline_code\","
        "\"created_at\":4,\"payload\":{\"code\":\"00000000\"}}"),
        "queue ordinary grant during bedtime");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "grant during bedtime is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-code.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"bedtime_active\""),
        "bedtime rejects ordinary grants before token or nonce consumption");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/ledger.json"),
        "bedtime rejection does not create or consume a nonce ledger");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-quick-add.json",
        "{\"version\":1,\"request_id\":\"bedtime-quick-add\",\"type\":\"add_today_minutes\","
        "\"created_at\":4,\"payload\":{\"minutes\":15}}"),
        "queue parent quick add during bedtime");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "quick add during bedtime is processed without a write");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-quick-add.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"bedtime_active\""),
        "bedtime rejects parent quick add before modifying daily rules");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-unlimited.json",
        "{\"version\":1,\"request_id\":\"bedtime-unlimited\",\"type\":\"disable_today_limit\","
        "\"created_at\":4,\"payload\":{}}"),
        "queue parent unlimited action during bedtime");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "unlimited action during bedtime is processed without a write");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-unlimited.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"bedtime_active\"") &&
        pctl.last_target.mode == PTC_PCTL_TARGET_BLOCKED,
        "bedtime rejects unlimited action and preserves the PCTL block");

    instance = ptc_bedtime_evaluate(&rules, 2380,
        ptc_weekday_from_day_index(2380), 1400).window_instance_id;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/flags/disable.flag",
        "manual-protection\n"), "seed protection state before overlay recovery");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-skip\",\"type\":\"skip_bedtime\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-skip.json", request), "queue overlay skip in protection state");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "bedtime recovery remains whitelisted while control is disabled");
    check_true(pctl.restore_called && !pctl.status.blocked_today,
        "same-day skip restores the exact pre-bedtime PCTL snapshot");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-skip.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"bedtime\"") &&
        strstr(text, "\"skipped\":true") && strstr(text, "\"skipped_window\":{\"available\":true") &&
        strstr(text, "\"daily_allowance\":true"),
        "recovery result reports a skipped bedtime while preserving exhausted daily quota");
    check_true(!mem.storage.vtable->exists(&mem.storage,
        "app/flags/restore_install_snapshot.flag"),
        "overlay recovery never creates an automatic startup restore flag");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-clear-disabled\",\"type\":\"clear_bedtime_skip\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-clear-disabled.json", request),
        "queue clear-skip while control is disabled");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "disabled clear-skip processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-clear-disabled.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"disabled\""),
        "disabled control refuses a new bedtime restriction write");
    check_true(mem.storage.vtable->remove_path(&mem.storage, "app/flags/disable.flag"),
        "enable control before restoring skipped bedtime");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-clear-stale\",\"type\":\"clear_bedtime_skip\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)(instance + 1));
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-clear-stale.json", request), "queue stale clear-skip");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "stale clear-skip processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-clear-stale.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"bedtime_instance_not_active\""),
        "stale instance cannot clear the saved skip");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-clear-fail\",\"type\":\"clear_bedtime_skip\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-clear-fail.json", request), "queue failing clear-skip");
    pctl.write_error = PTC_ERR_PCTL_WRITE_FAILED;
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failing clear-skip processed");
    pctl.write_error = PTC_ERR_OK;
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-clear-fail.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"error\""),
        "failed restriction write reports an error");
    snprintf(request, sizeof(request), "\"bedtime_skipped_instance_id\":%llu",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/state.json", text, sizeof(text)) && strstr(text, request),
        "failed restriction write retains the skipped window in durable state");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-clear-state-fail\",\"type\":\"clear_bedtime_skip\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-clear-state-fail.json", request),
        "queue clear-skip with a state write failure");
    mem.fail_write_path_contains_once = "app/state.json";
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "state-write failure processed");
    mem.fail_write_path_contains_once = NULL;
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-clear-state-fail.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"error\"") && !pctl.status.blocked_today,
        "state write failure reports an error without a PCTL write");
    snprintf(request, sizeof(request), "\"bedtime_skipped_instance_id\":%llu",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/state.json", text, sizeof(text)) && strstr(text, request),
        "state write failure preserves the saved skip");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-clear\",\"type\":\"clear_bedtime_skip\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-clear.json", request), "queue clear-skip retry");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "clear-skip retry processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-clear.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") &&
        strstr(text, "\"skipped\":false") && pctl.status.blocked_today,
        "current window becomes restricted before clear-skip succeeds");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-reskip\",\"type\":\"skip_bedtime\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-reskip.json", request), "queue skip after restore");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "skip after restore processed");
    fake_time.snapshot.minute_of_day = 1200;
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"bedtime-clear-future\",\"type\":\"clear_bedtime_skip\","
        "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
        (unsigned long long)instance);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-clear-future.json", request),
        "queue clear-skip before the same bedtime window begins");
    apply_calls = pctl.apply_target_calls;
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "future clear-skip processed");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-clear-future.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") &&
        (unsigned int)pctl.apply_target_calls == apply_calls,
        "future-window clear-skip updates eligibility without writing PCTL early");

    {
        PtcEffectiveBedtime later = ptc_bedtime_resolve_start_day(
            &rules, 2381, ptc_weekday_from_day_index(2381));
        uint64_t later_instance = ptc_bedtime_window_instance_id(2381, later.window.start_minute);
        check_true(later.window.enabled, "following bedtime window is available");
        snprintf(request, sizeof(request),
            "{\"version\":1,\"request_id\":\"bedtime-skip-later\",\"type\":\"skip_bedtime\","
            "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
            (unsigned long long)later_instance);
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
            "app/inbox/pending/bedtime-skip-later.json", request),
            "queue skip for the window after tonight");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "later skip processed");
        snprintf(request, sizeof(request),
            "{\"version\":1,\"request_id\":\"bedtime-clear-later\",\"type\":\"clear_bedtime_skip\","
            "\"created_at\":5,\"payload\":{\"window_instance_id\":%llu}}",
            (unsigned long long)later_instance);
        check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
            "app/inbox/pending/bedtime-clear-later.json", request),
            "queue clear for the window after tonight");
        check_int(ptc_sysmodule_process_all(&sysmodule), 1, "later clear processed");
        check_true(mem.storage.vtable->read_text(&mem.storage,
            "app/results/bedtime-clear-later.json", text, sizeof(text)) &&
            strstr(text, "\"status\":\"ok\"") &&
            (unsigned int)pctl.apply_target_calls == apply_calls,
            "a later skipped window can be restored without a premature PCTL write");
    }

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/bedtime-full-restore.json",
        "{\"version\":1,\"request_id\":\"bedtime-full-restore\","
        "\"type\":\"restore_install_snapshot\",\"created_at\":6,\"payload\":{}}"),
        "queue complete installation snapshot recovery from Overlay");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "complete snapshot recovery is accepted in protection state");
    check_true(mem.storage.vtable->read_text(&mem.storage,
        "app/results/bedtime-full-restore.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"enabled\":false") &&
        strstr(text, "\"active\":false") && strstr(text, "\"recovery_phase\":\"idle\""),
        "complete snapshot recovery disables PlayWise bedtime state in its refreshed result");
}

static void test_restore_exhausted_weekly_limit_accepts_transient_restriction(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[4096];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 770;
    pctl.played_minutes_today = 745;
    pctl.hide_restricted_now = true;
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = true;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 25;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 770;
    pctl.status.play_timer_enabled = true;
    pctl.status.restricted_now = false;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"),
        "seed active setup before restoring an exhausted weekly limit");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60}],"
        "\"today_override_present\":true,\"today_override_day_index\":2380,"
        "\"today_override_mode\":\"limit\",\"today_override_minutes\":770}"),
        "seed a weekly rule covered by today's 770-minute override");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/state.json",
        "{\"version\":1,\"last_enforced_day_index\":2380,\"last_enforced_mode\":1,\"last_enforced_minutes\":770,"
        "\"apply_status\":\"idle\",\"apply_pending_confirmation\":false,\"apply_confirmation_deadline\":0,"
        "\"pending_mode\":0,\"pending_minutes\":0,\"updated_at\":0}"),
        "seed enforced state before restoring the weekly rule");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/restore-exhausted.json",
        "{\"version\":1,\"request_id\":\"restore-exhausted\",\"type\":\"restore_today_policy\","
        "\"created_at\":1,\"payload\":{}}"),
        "queue weekly restore after played time exceeds its allowance");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1,
        "exhausted weekly restore is processed despite transient 1455=false");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/restore-exhausted.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"rule_source\":\"weekly\"") &&
        strstr(text, "\"remaining_minutes\":0") && strstr(text, "\"restricted_now\":0"),
        "exact 60-minute settings readback commits without a false 306");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
        strstr(text, "\"today_override_present\":false"),
        "successful restore permanently clears today's override");
    check_int(pctl.configured_minutes, 60,
        "successful restore keeps the weekly target instead of rolling back to 770 minutes");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/recovery/active/meta.json"),
        "successful exhausted restore clears its recovery transaction");
}

static void test_pctl_stub_unrestricted_snapshot_round_trip(void)
{
    PtcPctlStub pctl;
    PtcPctlSettingsSnapshot original;
    PtcPctlSettingsSnapshot restored;
    PtcPctlStatus status;
    PtcPctlTarget blocked;

    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.played_minutes_today = 30;
    pctl.status.unrestricted_today = true;
    pctl.status.remaining_available = false;
    pctl.status.play_timer_enabled = true;

    memset(&original, 0, sizeof(original));
    memset(&restored, 0, sizeof(restored));
    memset(&status, 0, sizeof(status));
    check_int(pctl.pctl.vtable->snapshot_settings(&pctl.pctl, &original), PTC_ERR_OK,
        "Eden-like unlimited PCTL state can be snapshotted");
    blocked.mode = PTC_PCTL_TARGET_BLOCKED;
    blocked.minutes = 0;
    blocked.weekday = ptc_weekday_from_day_index(2465);
    check_int(pctl.pctl.vtable->apply_target(&pctl.pctl, &blocked), PTC_ERR_OK,
        "bedtime fixture can apply a temporary block");
    check_int(pctl.pctl.vtable->restore_settings(&pctl.pctl, &original), PTC_ERR_OK,
        "Eden-like unlimited raw settings restore after bedtime");
    check_int(pctl.pctl.vtable->start_timer(&pctl.pctl), PTC_ERR_OK,
        "Eden-like enabled timer state restores after bedtime");
    check_int(pctl.pctl.vtable->snapshot_settings(&pctl.pctl, &restored), PTC_ERR_OK,
        "restored Eden-like PCTL state can be verified");
    check_int(pctl.pctl.vtable->read_status(&pctl.pctl, blocked.weekday, &status), PTC_ERR_OK,
        "restored Eden-like PCTL status is readable");
    check_true(original.size == restored.size &&
        memcmp(original.data, restored.data, original.size) == 0 &&
        original.timer_enabled == restored.timer_enabled &&
        status.unrestricted_today && !status.blocked_today && status.play_timer_enabled,
        "exact bedtime recovery preserves unlimited flags and the enabled timer");
}

static void test_runtime_preflight_failure_can_be_reconfirmed(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char text[4096];

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.status.unrestricted_today = true;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"),
        "seed active setup before runtime change");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/compatibility.json",
        "{\"version\":1,\"status\":\"accepted_unknown\",\"environment\":{\"hos\":\"20.5.0\","
        "\"firmware_hash\":\"old-hash\",\"model\":\"mariko\",\"atmosphere\":true,\"atmosphere_version\":\"1.10.0\"},"
        "\"release_id\":\"playwise-" PLAYWISE_VERSION "+test\",\"accepted_at\":1}"),
        "seed old accepted runtime fingerprint");

    pctl.snapshot_error = PTC_ERR_PCTL_READ_FAILED;
    check_int(ptc_sysmodule_bootstrap_setup(&sysmodule), -1, "actual PCTL preflight failure enters protection");
    pctl.snapshot_error = PTC_ERR_OK;
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/flags/disable.flag", text, sizeof(text)) &&
        strstr(text, "runtime_fingerprint_changed"), "runtime change records a specific disable reason");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"protection\""), "runtime change records protection phase");

    pctl.read_error = PTC_ERR_PCTL_READ_FAILED;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/reconfirm-runtime-failed.json",
        "{\"version\":1,\"request_id\":\"reconfirm-runtime-failed\",\"type\":\"complete_setup\","
        "\"created_at\":2,\"payload\":{}}"), "queue failed runtime recheck");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "failed runtime recheck request is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/reconfirm-runtime-failed.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"pctl_backup_failed\""), "failed runtime recheck reports preflight error");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "failed runtime recheck keeps control disabled");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"protection\""), "failed runtime recheck remains retryable");

    pctl.read_error = PTC_ERR_OK;
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/reconfirm-runtime.json",
        "{\"version\":1,\"request_id\":\"reconfirm-runtime\",\"type\":\"complete_setup\","
        "\"created_at\":2,\"payload\":{}}"), "queue parent-confirmed runtime recheck");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "runtime recheck request is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/reconfirm-runtime.json", text, sizeof(text)) &&
        strstr(text, "\"status\":\"ok\"") && strstr(text, "\"phase\":\"released\""),
        "successful runtime recheck resumes takeover grace");
    check_true(!mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "successful runtime recheck clears its disable flag");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/compatibility.json", text, sizeof(text)) &&
        strstr(text, "\"hos\":\"22.5.0\"") && strstr(text, "\"status\":\"verified\""),
        "successful runtime recheck records the current fingerprint");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", text, sizeof(text)) &&
        strstr(text, "\"today_override_present\":false"),
        "runtime reconfirmation preserves the configured rules without recapturing today");

    /* Prime the scheduler while setup is still in its grace. The activation
       happens five seconds later within the same minute, with no queue work,
       notification, reload or disable transition to trigger Enforce. */
    (void)ptc_sysmodule_scheduler_tick(&sysmodule, false);
    unsigned int before_activation = pctl.apply_target_calls;
    fake_time.snapshot.unix_seconds += 5;
    check_true(ptc_sysmodule_scheduler_tick(&sysmodule, false) > 0,
        "setup grace activation creates scheduler work without a minute change");
    check_true(pctl.apply_target_calls > before_activation &&
        pctl.last_target.mode == PTC_PCTL_TARGET_LIMIT && pctl.last_target.minutes == 60,
        "setup activation applies the configured weekly policy in the same tick");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/setup.json", text, sizeof(text)) &&
        strstr(text, "\"phase\":\"active\""), "same-tick policy application leaves setup active");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"protection\",\"compatibility_status\":\"protection\","
        "\"restriction_cleared\":false,\"snapshot_available\":true,\"activate_after\":0,"
        "\"last_error\":\"recovery_failed\"}"), "seed unrelated protection state");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/flags/disable.flag",
        "transaction_restore_failed\n"), "seed unrelated disable reason");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/reconfirm-refused.json",
        "{\"version\":1,\"request_id\":\"reconfirm-refused\",\"type\":\"complete_setup\","
        "\"created_at\":3,\"payload\":{}}"), "queue unsafe protection takeover");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "unsafe protection takeover is processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/reconfirm-refused.json", text, sizeof(text)) &&
        strstr(text, "\"reason\":\"disabled\""), "unrelated protection reason remains blocked");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/flags/disable.flag"),
        "unrelated protection reason remains disabled");
}

static void test_eden_simulated_usage_clock(void)
{
    PtcPctlStub pctl;
    uint64_t carry_ns = 0;
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 32;
    pctl.played_minutes_today = 30;
    pctl.status.unrestricted_today = false;
    pctl.status.limited_today = true;
    pctl.status.play_timer_enabled = true;
    pctl.status.remaining_minutes = 2;

    check_true(!ptc_pctl_stub_advance_usage_ns(&pctl, 30000000000ULL, &carry_ns) &&
        pctl.status.remaining_minutes == 2, "Eden partial minute does not spend allowance early");
    check_true(ptc_pctl_stub_advance_usage_ns(&pctl, 30000000000ULL, &carry_ns) &&
        pctl.played_minutes_today == 31 && pctl.status.remaining_minutes == 1,
        "Eden elapsed minute updates played and remaining time");
    check_true(ptc_pctl_stub_advance_usage_ns(&pctl, 60000000000ULL, &carry_ns) &&
        pctl.played_minutes_today == 32 && pctl.status.remaining_minutes == 0 &&
        pctl.status.restricted_now, "Eden timer reaches the daily limit");
    check_true(!ptc_pctl_stub_advance_usage_ns(&pctl, 60000000000ULL, &carry_ns) &&
        pctl.played_minutes_today == 32, "Eden exhausted timer stops advancing");

    ptc_pctl_stub_reset_daily_usage(&pctl);
    check_true(pctl.played_minutes_today == 0 && pctl.status.remaining_minutes == 32 &&
        !pctl.status.restricted_now, "Eden next day restores the available allowance");
    pctl.status.play_timer_enabled = false;
    check_true(!ptc_pctl_stub_advance_usage_ns(&pctl, 60000000000ULL, &carry_ns) &&
        pctl.played_minutes_today == 0, "Eden stopped timer does not consume allowance");
    pctl.status.play_timer_enabled = true;
    pctl.status.temporary_unlocked = true;
    check_true(!ptc_pctl_stub_advance_usage_ns(&pctl, 60000000000ULL, &carry_ns) &&
        pctl.played_minutes_today == 0, "Eden temporary unlock does not consume allowance");
    pctl.status.temporary_unlocked = false;
    pctl.status.limited_today = false;
    pctl.status.unrestricted_today = true;
    check_true(!ptc_pctl_stub_advance_usage_ns(&pctl, 60000000000ULL, &carry_ns) &&
        pctl.played_minutes_today == 0, "Eden unlimited day does not consume allowance");
}

static void test_imported_region_calendar(void)
{
    static const char *jp =
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan test\","
        "\"year\":2028,\"holidays\":[{\"name\":\"Leap day\",\"from\":\"2028-02-29\","
        "\"to\":\"2028-02-29\"}],\"workdays\":[\"2028-03-01\"]}";
    static const char *jp_updated =
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan test\","
        "\"year\":2028,\"holidays\":[{\"name\":\"Leap day\",\"from\":\"2028-02-29\","
        "\"to\":\"2028-03-01\"}],\"workdays\":[]}";
    static const char *empty =
        "{\"format_version\":1,\"region_id\":\"US-CA\",\"region_name\":\"California\","
        "\"year\":2028,\"holidays\":[],\"workdays\":[]}";
    static const char *invalid_date =
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan test\","
        "\"year\":2027,\"holidays\":[{\"name\":\"Bad\",\"from\":\"2027-02-29\","
        "\"to\":\"2027-02-29\"}],\"workdays\":[]}";
    static const char *overlap =
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan test\","
        "\"year\":2028,\"holidays\":[{\"name\":\"A\",\"from\":\"2028-01-01\","
        "\"to\":\"2028-01-03\"},{\"name\":\"B\",\"from\":\"2028-01-03\","
        "\"to\":\"2028-01-04\"}],\"workdays\":[]}";
    PtcImportedCalendarYear *parsed = malloc(sizeof(*parsed));
    PtcCalendarRuntime *runtime = malloc(sizeof(*runtime));
    PtcCalendarIndex *catalog = malloc(sizeof(*catalog));
    PtcCalendarIndex *selected = malloc(sizeof(*selected));
    PtcMemStorage *mem = malloc(sizeof(*mem));
    PtcRules rules;
    PtcEffectiveRule quota;
    PtcEffectiveBedtime bedtime;
    uint16_t leap = 0, workday = 0, uncovered = 0;
    char hash[65], original_hash[65], path[320];
    bool covered = false;
    if (!parsed || !runtime || !catalog || !selected || !mem) {
        check_true(false, "allocate region calendar fixtures");
        goto done;
    }
    check_true(ptc_holiday_calendar_parse_import(jp, strlen(jp), parsed), "accept valid leap-year region calendar");
    check_int(parsed->holiday_day_count, 1, "count inclusive holiday range");
    check_int(parsed->workday_count, 1, "count special workday");
    check_true(ptc_holiday_calendar_parse_import(empty, strlen(empty), parsed), "accept empty date lists");
    check_true(!ptc_holiday_calendar_parse_import(invalid_date, strlen(invalid_date), parsed),
        "reject nonexistent leap date");
    check_true(!ptc_holiday_calendar_parse_import(overlap, strlen(overlap), parsed),
        "reject overlapping holidays");
    {
        static const char *bad_utf8 =
            "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"\xc0\xaf\","
            "\"year\":2028,\"holidays\":[],\"workdays\":[]}";
        check_true(!ptc_holiday_calendar_parse_import(bad_utf8, strlen(bad_utf8), parsed),
            "reject malformed UTF-8 in otherwise valid calendar");
    }
    check_true(!ptc_holiday_calendar_parse_import(
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan\",\"year\":2028,"
        "\"holidays\":[{\"name\":\"Conflict\",\"from\":\"2028-01-01\",\"to\":\"2028-01-01\"}],"
        "\"workdays\":[\"2028-01-01\"]}",
        strlen("{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan\",\"year\":2028,"
        "\"holidays\":[{\"name\":\"Conflict\",\"from\":\"2028-01-01\",\"to\":\"2028-01-01\"}],"
        "\"workdays\":[\"2028-01-01\"]}"), parsed), "reject holiday/workday conflict");
    ptc_mem_storage_init(mem);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage,
        "app/calendar-import/JP-2028.json", jp), "stage region calendar");
    ptc_calendar_sha256_hex(jp, strlen(jp), hash);
    snprintf(original_hash, sizeof(original_hash), "%s", hash);
    check_true(ptc_calendar_index_load(&mem->storage, "app", false, catalog, NULL) &&
        ptc_calendar_import_file(&mem->storage, "app", "JP-2028.json", hash, catalog) &&
        ptc_calendar_index_save(&mem->storage, "app", false, catalog), "import region calendar");
    check_true(ptc_calendar_build_selection(catalog, "JP", selected) &&
        ptc_calendar_index_save(&mem->storage, "app", true, selected), "apply imported region snapshot");
    check_true(ptc_day_index_from_date(2028, 2, 29, &leap) &&
        ptc_day_index_from_date(2028, 3, 1, &workday) &&
        ptc_day_index_from_date(2027, 2, 28, &uncovered), "convert region calendar dates");
    check_true(ptc_calendar_runtime_load(&mem->storage, "app", leap, runtime), "load applied region with hash check");
    check_int(ptc_holiday_calendar_classify_in(&runtime->set, leap, &covered),
        PTC_CALENDAR_DAY_STATUTORY_HOLIDAY, "classify imported holiday");
    check_true(covered, "imported year is covered");
    check_int(ptc_holiday_calendar_classify_in(&runtime->set, workday, &covered),
        PTC_CALENDAR_DAY_MAKEUP_WORKDAY, "classify imported special workday");
    (void)ptc_holiday_calendar_classify_in(&runtime->set, uncovered, &covered);
    check_true(!covered, "missing selected year is explicitly uncovered");
    ptc_rules_default(&rules);
    rules.calendar = &runtime->set;
    rules.holiday_enabled = true;
    rules.holiday_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 45};
    rules.makeup_workday_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 75};
    rules.bedtime.enabled = true;
    rules.bedtime.calendar_enabled = true;
    rules.bedtime.holiday_rule.mode = PTC_BEDTIME_OVERRIDE_DISABLED;
    rules.bedtime.makeup_workday_rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
    rules.bedtime.makeup_workday_rule.window = (PtcBedtimeWindow){true, 21 * 60, 7 * 60};
    quota = ptc_rules_resolve(&rules, leap, ptc_weekday_from_day_index(leap));
    bedtime = ptc_bedtime_resolve_start_day(&rules, leap, ptc_weekday_from_day_index(leap));
    check_int(quota.rule.minutes, 45, "holiday quota uses imported classification");
    check_true(!bedtime.window.enabled, "holiday bedtime uses same classification");
    quota = ptc_rules_resolve(&rules, workday, ptc_weekday_from_day_index(workday));
    bedtime = ptc_bedtime_resolve_start_day(&rules, workday, ptc_weekday_from_day_index(workday));
    check_int(quota.rule.minutes, 75, "workday quota uses imported classification");
    check_true(bedtime.window.enabled && bedtime.window.start_minute == 21 * 60,
        "workday bedtime uses same classification");
    {
        PtcBedtimeSource school_source;
        PtcSchoolStatus projected;
        rules.school.enabled = true;
        rules.school.pause_on_holidays = true;
        rules.school.week[1] = (PtcSchoolDay){1, {{510, 690}}};
        const PtcSchoolDay *holiday_school = ptc_school_resolve_day(&rules, leap,
            ptc_weekday_from_day_index(leap), &school_source);
        check_true(holiday_school == NULL && school_source == PTC_BEDTIME_SOURCE_STATUTORY_HOLIDAY,
            "statutory holiday pauses school when holiday switch is on");
        const PtcSchoolDay *workday_school = ptc_school_resolve_day(&rules, workday,
            ptc_weekday_from_day_index(workday), &school_source);
        check_true(workday_school == &rules.school.week[1] &&
            school_source == PTC_BEDTIME_SOURCE_MAKEUP_WORKDAY &&
            workday_school->count == 1 && workday_school->windows[0].start_minute == 510,
            "makeup workday automatically uses Monday school schedule");
        ptc_school_project_status(&rules, workday, ptc_weekday_from_day_index(workday), 480, NULL, &projected);
        check_true(projected.available && projected.enabled && !projected.current.active &&
            projected.next.active && projected.next.start_minute == 510 && projected.forecast_count[0] == 1,
            "single-pass school status projection matches resolved schedule");
    }
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage,
        "app/calendar-import/JP-2028.json", jp_updated), "stage same-year replacement");
    ptc_calendar_sha256_hex(jp_updated, strlen(jp_updated), hash);
    check_true(ptc_calendar_import_file(&mem->storage, "app", "JP-2028.json", hash, catalog) &&
        ptc_calendar_index_save(&mem->storage, "app", false, catalog), "replace catalog entry without format bump");
    check_true(strcmp(selected->entries[0].sha256, original_hash) == 0 &&
        strcmp(catalog->entries[0].sha256, hash) == 0,
        "catalog replacement does not change applied manifest");
    snprintf(path, sizeof(path), "app/calendars/library/JP-2028-%s.json", original_hash);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, path, "{}"),
        "simulate corruption of applied content-addressed file");
    check_true(!ptc_calendar_runtime_load(&mem->storage, "app", leap, runtime),
        "corrupt active file fails closed instead of selecting latest catalog entry");
done:
    free(mem);
    free(selected);
    free(catalog);
    free(runtime);
    free(parsed);
}

static void queue_calendar_import(PtcMemStorage *mem, const char *request_id,
    const char *file_name, const char *hash)
{
    char request[640], path[320];
    snprintf(path, sizeof(path), "app/inbox/pending/%s.json", request_id);
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"import_holiday_calendar\","
        "\"created_at\":1,\"payload\":{\"file_name\":\"%s\",\"sha256\":\"%s\"}}",
        request_id, file_name, hash);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, path, request),
        "queue calendar import request");
}

static void queue_calendar_activation(PtcMemStorage *mem, const char *request_id,
    const char *option_id, const char *digest)
{
    char request[640], path[320];
    snprintf(path, sizeof(path), "app/inbox/pending/%s.json", request_id);
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"activate_holiday_calendar\","
        "\"created_at\":1,\"payload\":{\"option_id\":\"%s\",\"catalog_sha256\":\"%s\"}}",
        request_id, option_id, digest);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, path, request),
        "queue calendar activation request");
}

static void test_calendar_import_activation_transactions(void)
{
    static const char *first =
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan test\","
        "\"year\":2028,\"holidays\":[{\"name\":\"Leap\",\"from\":\"2028-02-29\","
        "\"to\":\"2028-02-29\"}],\"workdays\":[]}";
    static const char *second =
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan test\","
        "\"year\":2028,\"holidays\":[],\"workdays\":[\"2028-02-29\"]}";
    static const char *us =
        "{\"format_version\":1,\"region_id\":\"US-CA\",\"region_name\":\"California\","
        "\"year\":2028,\"holidays\":[],\"workdays\":[]}";
    PtcMemStorage *mem = malloc(sizeof(*mem));
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule *sysmodule = malloc(sizeof(*sysmodule));
    PtcCalendarIndex *catalog = malloc(sizeof(*catalog));
    PtcCalendarIndex *active = malloc(sizeof(*active));
    uint16_t leap = 0;
    char first_hash[65], second_hash[65], us_hash[65], digest[65], result[8192];
    if (!mem || !sysmodule || !catalog || !active) {
        check_true(false, "allocate calendar transaction fixtures");
        goto done;
    }
    seed_active_buffer_fixture(mem, &pctl, &fake_time, sysmodule, 120, 0, true);
    check_true(ptc_day_index_from_date(2028, 2, 29, &leap), "convert transaction day");
    fake_time.snapshot.day_index = leap;
    fake_time.snapshot.unix_seconds = 1835395200;
    pctl.played_minutes_today = 20;
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},"
        "{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},"
        "{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120}],"
        "\"holiday_enabled\":true,\"holiday_mode\":\"limit\",\"holiday_minutes\":10,"
        "\"makeup_workday_mode\":\"limit\",\"makeup_workday_minutes\":75}"),
        "seed calendar transaction rules");
    ptc_calendar_sha256_hex(first, strlen(first), first_hash);
    ptc_calendar_sha256_hex(second, strlen(second), second_hash);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage,
        "app/calendar-import/JP-2028.json", first), "stage first transaction calendar");
    queue_calendar_import(mem, "cal-import-one", "JP-2028.json", first_hash);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "calendar import processed");
    check_true(mem->storage.vtable->read_text(&mem->storage,
        "app/results/cal-import-one.json", result, sizeof(result)) &&
        strstr(result, "\"status\":\"ok\""), "calendar import result succeeds");
    check_true(!mem->storage.vtable->exists(&mem->storage, "app/calendars/active.json") &&
        pctl.apply_target_calls == 0, "import does not apply PCTL or active calendar");
    check_true(ptc_calendar_index_load(&mem->storage, "app", false, catalog, digest),
        "load catalog digest for activation");
    queue_calendar_activation(mem, "cal-activate-one", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "calendar activation processed");
    check_true(mem->storage.vtable->read_text(&mem->storage,
        "app/results/cal-activate-one.json", result, sizeof(result)) &&
        strstr(result, "\"status\":\"ok\""), "calendar activation succeeds");
    check_true(ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(active->option_id, "JP") == 0 &&
        strcmp(active->entries[0].sha256, first_hash) == 0,
        "activation pins imported digest");
    check_true(pctl.apply_target_calls > 0 && pctl.last_target.minutes == 10,
        "activation immediately applies today's holiday quota");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage,
        "app/calendar-import/JP-2028.json", second), "stage current-region update");
    queue_calendar_import(mem, "cal-import-two", "JP-2028.json", second_hash);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "current-region update imported");
    check_true(ptc_calendar_index_load(&mem->storage, "app", false, catalog, digest) &&
        ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(catalog->entries[0].sha256, second_hash) == 0 &&
        strcmp(active->entries[0].sha256, first_hash) == 0,
        "current-region import remains pending until separately applied");
    pctl.write_error = PTC_ERR_PCTL_WRITE_FAILED;
    queue_calendar_activation(mem, "cal-activate-fail", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "failed calendar activation processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(active->entries[0].sha256, first_hash) == 0,
        "PCTL write failure rolls back active manifest");
    pctl.write_error = PTC_ERR_OK;
    mem->fail_write_path_contains_once = "activity/history.jsonl";
    queue_calendar_activation(mem, "cal-activity-fail", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "activity failure activation processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(active->entries[0].sha256, first_hash) == 0,
        "activity failure rolls back active manifest");
    mem->fail_write_path_contains_once = "results/cal-result-fail.json";
    queue_calendar_activation(mem, "cal-result-fail", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "result failure activation processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(active->entries[0].sha256, first_hash) == 0,
        "result failure rolls back active manifest");
    mem->fail_write_path_contains_once = "calendars/active.json";
    queue_calendar_activation(mem, "cal-file-fail", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "active file failure processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(active->entries[0].sha256, first_hash) == 0,
        "active file failure retains previous selection");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage,
        "app/flags/disable.flag", "parent_disabled\n"), "set disabled flag for calendar test");
    queue_calendar_activation(mem, "cal-disabled", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "disabled activation processed");
    check_true(mem->storage.vtable->read_text(&mem->storage,
        "app/results/cal-disabled.json", result, sizeof(result)) &&
        strstr(result, "\"reason\":\"disabled\""), "disabled flag rejects activation");
    check_true(mem->storage.vtable->remove_path(&mem->storage, "app/flags/disable.flag"),
        "clear disabled flag for region switch");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage,
        "app/calendar-import/US-CA-2028.json", us), "stage second region");
    ptc_calendar_sha256_hex(us, strlen(us), us_hash);
    mem->fail_write_path_contains_once = "calendars/catalog.json";
    queue_calendar_import(mem, "cal-import-file-fail", "US-CA-2028.json", us_hash);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "catalog write failure import processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", false, catalog, NULL) &&
        catalog->count == 1, "catalog write failure preserves previous catalog");
    queue_calendar_import(mem, "cal-import-us", "US-CA-2028.json", us_hash);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "second region import processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", false, catalog, digest),
        "load catalog with both regions");
    queue_calendar_activation(mem, "cal-activate-us", "US-CA", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "cross-region activation processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(active->option_id, "US-CA") == 0 && active->count == 1 &&
        strcmp(active->entries[0].sha256, us_hash) == 0 &&
        pctl.last_target.minutes == 120,
        "cross-region switch applies selected year and weekly fallback");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/rules.json",
        "{\"version\":2,\"week\":[{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},"
        "{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},"
        "{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120}],"
        "\"holiday_enabled\":true,\"holiday_mode\":\"limit\",\"holiday_minutes\":10,"
        "\"makeup_workday_mode\":\"limit\",\"makeup_workday_minutes\":75,"
        "\"bedtime_enabled\":true,\"bedtime_week\":["
        "{\"enabled\":false,\"start_minute\":0,\"end_minute\":0},"
        "{\"enabled\":false,\"start_minute\":0,\"end_minute\":0},"
        "{\"enabled\":false,\"start_minute\":0,\"end_minute\":0},"
        "{\"enabled\":false,\"start_minute\":0,\"end_minute\":0},"
        "{\"enabled\":false,\"start_minute\":0,\"end_minute\":0},"
        "{\"enabled\":false,\"start_minute\":0,\"end_minute\":0},"
        "{\"enabled\":false,\"start_minute\":0,\"end_minute\":0}],"
        "\"bedtime_calendar_enabled\":true,\"bedtime_holiday_mode\":\"inherit\","
        "\"bedtime_makeup_mode\":\"custom\",\"bedtime_makeup_enabled\":true,"
        "\"bedtime_makeup_start_minute\":1260,\"bedtime_makeup_end_minute\":420,"
        "\"bedtime_scheduled_present\":false}"),
        "seed selected-calendar bedtime window");
    fake_time.snapshot.minute_of_day = 1380;
    queue_calendar_activation(mem, "cal-bedtime-jp", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "calendar bedtime switch processed");
    check_true(pctl.last_target.mode == PTC_PCTL_TARGET_BLOCKED &&
        mem->storage.vtable->exists(&mem->storage, "app/backups/bedtime_pctl_snapshot.json"),
        "switching into selected workday starts bedtime restriction with snapshot");
    queue_calendar_activation(mem, "cal-activate-builtin", "builtin-cn", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "builtin activation processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", true, active, NULL) &&
        strcmp(active->option_id, "builtin-cn") == 0 && active->count == 0 &&
        pctl.last_target.mode == PTC_PCTL_TARGET_LIMIT &&
        !mem->storage.vtable->exists(&mem->storage, "app/backups/bedtime_pctl_snapshot.json"),
        "built-in calendar remains independent and ends changed bedtime window");
done:
    free(active);
    free(catalog);
    free(sysmodule);
    free(mem);
}

static void test_calendar_activation_dock_unlimited_timer(void)
{
    /* Calendar activation must compose existing dock restrictions while keeping
       the underlying unlimited rule free of counting-only quotas. */
    static const char *empty =
        "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan test\","
        "\"year\":2026,\"holidays\":[],\"workdays\":[]}";
    PtcMemStorage *mem = malloc(sizeof(*mem));
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule *sysmodule = malloc(sizeof(*sysmodule));
    PtcCalendarIndex *catalog = malloc(sizeof(*catalog));
    char hash[65], digest[65], result[8192];
    if (!mem || !sysmodule || !catalog) {
        check_true(false, "allocate dock-unlimited calendar fixtures");
        goto done;
    }
    seed_active_buffer_fixture(mem, &pctl, &fake_time, sysmodule, 120, 0, true);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"unlimited\"},{\"mode\":\"unlimited\"},"
        "{\"mode\":\"unlimited\"},{\"mode\":\"unlimited\"},{\"mode\":\"unlimited\"},"
        "{\"mode\":\"unlimited\"},{\"mode\":\"unlimited\"}],"
        "\"force_docked\":false,\"undocked_limit_enabled\":true,\"undocked_daily_minutes\":30}"),
        "seed unlimited week with dock policy");
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage,
        "app/calendar-import/JP-2026.json", empty), "stage empty dock calendar");
    ptc_calendar_sha256_hex(empty, strlen(empty), hash);
    queue_calendar_import(mem, "cal-dock-import", "JP-2026.json", hash);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "dock calendar import processed");
    check_true(ptc_calendar_index_load(&mem->storage, "app", false, catalog, digest),
        "load catalog digest for dock activation");
    queue_calendar_activation(mem, "cal-dock-activate", "JP", digest);
    check_int(ptc_sysmodule_process_all(sysmodule), 1, "dock calendar activation processed");
    check_true(mem->storage.vtable->read_text(&mem->storage,
        "app/results/cal-dock-activate.json", result, sizeof(result)) &&
        strstr(result, "\"status\":\"ok\""), "dock calendar activation succeeds");
    check_true(pctl.last_target.mode == PTC_PCTL_TARGET_BLOCKED,
        "calendar activation preserves dock restriction when mode is unknown");
done:
    free(catalog);
    free(sysmodule);
    free(mem);
}

 #include "test_config_backup.inc"
 #include "test_result_capacity.inc"
 #include "test_firmware_compatibility.inc"

static void test_quiescing_scheduler(void)
{
    static PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime clock;
    PtcSysmodule sysmodule;
    sysmodule.quiescing = true;
    seed_active_buffer_fixture(&mem, &pctl, &clock, &sysmodule, 60, 5, true);
    check_true(!sysmodule.quiescing, "initialization clears a previous quiesce state");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/inbox/pending/quiesce-status.json",
        "{\"version\":1,\"request_id\":\"quiesce-status\",\"type\":\"status\",\"created_at\":1,\"payload\":{}}"),
        "queue a durable request at the quiesce boundary");
    sysmodule.quiescing = true;
    unsigned int calls = pctl.apply_target_calls;
    check_int(ptc_sysmodule_scheduler_tick(&sysmodule, true), 0, "quiescing stops scheduler work");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/inbox/pending/quiesce-status.json") &&
        !mem.storage.vtable->exists(&mem.storage, "app/results/quiesce-status.json"),
        "quiescing preserves the original pending request without acknowledging it");
    check_int(pctl.apply_target_calls, calls, "quiescing cannot autonomously write PCTL");
    sysmodule.quiescing = false;
    check_true(ptc_sysmodule_scheduler_tick(&sysmodule, true) > 0, "cancelled handoff resumes normal work");
    check_true(mem.storage.vtable->exists(&mem.storage, "app/results/quiesce-status.json") &&
        !mem.storage.vtable->exists(&mem.storage, "app/inbox/pending/quiesce-status.json"),
        "resumption processes the same ID instead of inventing a new request");
}

#include "test_reason_notification.inc"
#include "test_reason_detail_serialization.inc"
#include "test_handoff_ready.inc"
#include "test_overlay_brief.inc"

#include "../../sysmodule/power_ledger.h"

/* The ledger replays the 2026-10-20 physical POWER sleep capture shape: five
   second rounds, then one 138 second freeze during which no round ran. */
static void test_power_ledger(void)
{
    PtcPowerLedger ledger;
    char text[2560], small[64];
    uint64_t ns = UINT64_C(5000000000);
    int64_t wall = 1000;
    unsigned i;
    memset(&ledger, 0, sizeof(ledger));
    ptc_power_ledger_observe(&ledger, ns, wall, 1000, true);
    check_true(ledger.started && ledger.started_at == 1000 && ledger.loops == 0 && !ledger.unsaved,
        "first observation only establishes the baseline");
    for (i = 0; i < 60; ++i) {
        ns += UINT64_C(1000000000); ++wall;
        ptc_power_ledger_observe(&ledger, ns, wall, 1000, i % 5 == 0);
    }
    check_true(ledger.gaps == 0 && ledger.loops == 60 && ledger.ticks == 12 &&
        ptc_power_ledger_seconds(ledger.awake_ns) == 60 && !ptc_power_ledger_due(&ledger),
        "ordinary one second rounds accumulate awake time and no gap");
    /* A slow round below the threshold (long SD stall, effect wait) is not a freeze. */
    ns += UINT64_C(15000000000); wall += 15;
    ptc_power_ledger_observe(&ledger, ns, wall, 1000, true);
    check_true(ledger.gaps == 0 && ptc_power_ledger_seconds(ledger.awake_ns) == 75,
        "a round fourteen seconds late stays below the freeze threshold");
    ns += UINT64_C(139000000000); wall += 139;
    ptc_power_ledger_observe(&ledger, ns, wall, 1000, true);
    check_true(ledger.gaps == 1 && ledger.count == 1 && ledger.unsaved &&
        ledger.episodes[0].suspended_s == 138 && ledger.episodes[0].awake_s == 76 &&
        ledger.episodes[0].wall_s == 139 && ledger.episodes[0].resumed_at == wall &&
        ptc_power_ledger_seconds(ledger.suspended_ns) == 138 && ledger.run_ns == 0,
        "a 138 second freeze is recorded with the awake stretch that preceded it");
    check_true(!ptc_power_ledger_due(&ledger), "nothing is written right after resume");
    for (i = 0; i < 119; ++i) {
        ns += UINT64_C(1000000000); ++wall;
        ptc_power_ledger_observe(&ledger, ns, wall, 1000, false);
    }
    check_true(!ptc_power_ledger_due(&ledger), "a short wake never reaches the write threshold");
    ns += UINT64_C(1000000000); ++wall;
    ptc_power_ledger_observe(&ledger, ns, wall, 1000, false);
    check_true(ptc_power_ledger_due(&ledger), "two continuous awake minutes make the ledger due");
    ptc_power_ledger_failed(&ledger);
    check_true(!ptc_power_ledger_due(&ledger), "a failed write is not retried on every round");
    for (i = 0; i < 60; ++i) {
        ns += UINT64_C(1000000000); ++wall;
        ptc_power_ledger_observe(&ledger, ns, wall, 1000, false);
    }
    check_true(ptc_power_ledger_due(&ledger), "the retry becomes due one minute later");
    check_true(ptc_power_ledger_format(&ledger, "release1", "0123456789abcdef", wall, text, sizeof(text)) &&
        strstr(text, "\"release_id\":\"release1\"") && strstr(text, "\"backend_boot_id\":\"0123456789abcdef\"") &&
        strstr(text, "\"gaps\":1") && strstr(text, "\"suspended_s\":138") &&
        strstr(text, "\"episodes\":[{\"resumed_at\":1214,\"awake_s\":76,\"suspended_s\":138,\"wall_s\":139}]}"),
        "the exported ledger carries the totals and each freeze");
    {
        cJSON *parsed = cJSON_Parse(text);
        check_true(cJSON_IsObject(parsed) && ptc_support_export_text_safe(text),
            "the ledger is one valid JSON object that passes support redaction");
        cJSON_Delete(parsed);
    }
    check_true(!ptc_power_ledger_format(&ledger, "release1", "0123456789abcdef", wall, small, sizeof(small)),
        "a truncated ledger is rejected instead of written");
    ptc_power_ledger_saved(&ledger);
    check_true(!ptc_power_ledger_due(&ledger), "a saved ledger waits for the next freeze");
    /* A clock change during the freeze shows up as a wall/monotonic mismatch. */
    ns += UINT64_C(601000000000); wall += 4201;
    ptc_power_ledger_observe(&ledger, ns, wall, 1000, true);
    check_true(ledger.gaps == 2 && ledger.episodes[1].suspended_s == 600 && ledger.episodes[1].wall_s == 4201,
        "wall and monotonic spans are both retained");
    /* The ring keeps the newest episodes; totals keep counting. */
    for (i = 0; i < PTC_POWER_LEDGER_EPISODES + 3; ++i) {
        ns += UINT64_C(31000000000); wall += 31;
        ptc_power_ledger_observe(&ledger, ns, wall, 1000, false);
    }
    check_true(ledger.count == PTC_POWER_LEDGER_EPISODES && ledger.gaps == PTC_POWER_LEDGER_EPISODES + 5 &&
        ptc_power_ledger_format(&ledger, "release1", "0123456789abcdef", wall, text, sizeof(text)),
        "a night of many short wakes stays bounded and still fits the buffer");
    ptc_power_ledger_observe(&ledger, ns - 1, wall, 1000, false);
    check_true(ledger.gaps == PTC_POWER_LEDGER_EPISODES + 5 && ledger.last_ns == ns - 1,
        "a monotonic regression only rebuilds the baseline");
}

static void test_issue_offline_code(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    char request[512];
    char result[6144];
    char issued_json[16384];
    char activity_text[8192];
    char code1[9] = "", code_batch[3][9] = {"", "", ""};
    char full_nonces[4096];
    size_t pos = 0;
    cJSON *parsed, *issued, *codes_arr;
    int i;

    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 60;
    pctl.played_minutes_today = 10;
    pctl.status.limited_today = true;
    pctl.status.unrestricted_today = false;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 50;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 60;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"), "seed active setup for issue");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/config.json",
        "{\"version\":1,\"device_id\":\"kid-switch\",\"max_add_minutes\":120}"), "seed config for issue");

    /* 1. Issue single code for today */
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"issue-1\",\"type\":\"issue_offline_code\","
        "\"created_at\":1,\"payload\":{\"day_index\":2380,\"minutes\":30,\"count\":1}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/issue-1.json", request), "queue single issue");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "single issue processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/issue-1.json", result, sizeof(result)),
        "read single issue result");
    check_int(ptc_result_validate(result), PTC_ERR_OK, "single issue receipt valid");
    parsed = cJSON_Parse(result);
    issued = cJSON_GetObjectItemCaseSensitive(parsed, "issued");
    codes_arr = cJSON_GetObjectItemCaseSensitive(issued, "codes");
    check_true(cJSON_IsArray(codes_arr) && cJSON_GetArraySize(codes_arr) == 1 &&
        cJSON_GetObjectItemCaseSensitive(issued, "issued_count")->valueint == 1 &&
        cJSON_GetObjectItemCaseSensitive(issued, "remaining_nonces")->valueint == 511 &&
        strlen(cJSON_GetStringValue(cJSON_GetArrayItem(codes_arr, 0))) == 8u,
        "single issue returns 1 valid 8-digit code and updated quota");
    snprintf(code1, sizeof(code1), "%s", cJSON_GetStringValue(cJSON_GetArrayItem(codes_arr, 0)));
    cJSON_Delete(parsed);

    /* 2. Issue batch of 3 codes for tomorrow */
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"issue-batch\",\"type\":\"issue_offline_code\","
        "\"created_at\":2,\"payload\":{\"day_index\":2381,\"minutes\":15,\"count\":3}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/issue-batch.json", request), "queue batch issue");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "batch issue processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/issue-batch.json", result, sizeof(result)),
        "read batch issue result");
    parsed = cJSON_Parse(result);
    issued = cJSON_GetObjectItemCaseSensitive(parsed, "issued");
    codes_arr = cJSON_GetObjectItemCaseSensitive(issued, "codes");
    check_true(cJSON_GetArraySize(codes_arr) == 3 &&
        cJSON_GetObjectItemCaseSensitive(issued, "issued_count")->valueint == 3 &&
        cJSON_GetObjectItemCaseSensitive(issued, "remaining_nonces")->valueint == 509,
        "batch issue returns 3 codes");
    for (i = 0; i < 3; ++i) {
        snprintf(code_batch[i], sizeof(code_batch[i]), "%s",
            cJSON_GetStringValue(cJSON_GetArrayItem(codes_arr, i)));
    }
    check_true(strcmp(code_batch[0], code_batch[1]) != 0 &&
        strcmp(code_batch[0], code_batch[2]) != 0 &&
        strcmp(code_batch[1], code_batch[2]) != 0, "batch codes are distinct");
    cJSON_Delete(parsed);

    /* 3. Verify issued_nonces.json v2 format & activity audit redaction */
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/issued_nonces.json",
        issued_json, sizeof(issued_json)) &&
        strstr(issued_json, "\"version\":2") &&
        strstr(issued_json, "\"2380\"") && strstr(issued_json, "\"2381\""),
        "issued_nonces.json persisted in v2 format");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl",
        activity_text, sizeof(activity_text)) &&
        strstr(activity_text, "\"action\":\"grant_lan_issue\"") &&
        !strstr(activity_text, code1) && !strstr(activity_text, code_batch[0]) &&
        !strstr(activity_text, "0123456789abcdef0123456789abcdef"),
        "activity records grant_lan_issue without leaking codes or secret");

    /* 4. Redeem issued code once, reject replay with used_token */
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"redeem-issued\",\"type\":\"offline_code\","
        "\"created_at\":3,\"payload\":{\"code\":\"%s\"}}", code1);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/redeem-issued.json", request), "queue redeem issued");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "redeem issued processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/redeem-issued.json",
        result, sizeof(result)) && strstr(result, "\"status\":\"ok\""),
        "issued code redeems cleanly");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"redeem-again\",\"type\":\"offline_code\","
        "\"created_at\":4,\"payload\":{\"code\":\"%s\"}}", code1);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/redeem-again.json", request), "queue replay redeem");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "replay redeem processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/redeem-again.json",
        result, sizeof(result)) && strstr(result, "\"code\":206") &&
        strstr(result, "\"reason\":\"used_token\""), "replaying issued code returns 206");

    /* 5. Validation & failure paths */
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"issue-past\",\"type\":\"issue_offline_code\","
        "\"created_at\":5,\"payload\":{\"day_index\":2379,\"minutes\":15,\"count\":1}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/issue-past.json", request), "queue past date issue");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "past date issue processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/issue-past.json",
        result, sizeof(result)) && strstr(result, "\"code\":205"), "past date returns 205");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"issue-cap\",\"type\":\"issue_offline_code\","
        "\"created_at\":6,\"payload\":{\"day_index\":2380,\"minutes\":150,\"count\":1}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/issue-cap.json", request), "queue over-cap issue");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "over-cap issue processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/issue-cap.json",
        result, sizeof(result)) && strstr(result, "\"code\":207"), "over max_add_minutes returns 207");

    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"issue-bad-tier\",\"type\":\"issue_offline_code\","
        "\"created_at\":7,\"payload\":{\"day_index\":2380,\"minutes\":7,\"count\":1}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/issue-bad-tier.json", request), "queue invalid tier issue");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "invalid tier issue processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/issue-bad-tier.json",
        result, sizeof(result)) && strstr(result, "\"code\":101"), "invalid tier returns 101");

    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/flags/disable.flag", "test\n"),
        "set disable flag");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"issue-dis\",\"type\":\"issue_offline_code\","
        "\"created_at\":8,\"payload\":{\"day_index\":2380,\"minutes\":15,\"count\":1}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/issue-dis.json", request), "queue disabled issue");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "disabled issue processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/issue-dis.json",
        result, sizeof(result)) && strstr(result, "\"code\":300"), "disable flag returns 300");
    check_true(mem.storage.vtable->remove_path(&mem.storage, "app/flags/disable.flag"),
        "clear disable flag");

    /* 6. Quota exhaustion (510 issued, request 3 -> 217 and original file preserved) */
    pos = (size_t)snprintf(full_nonces, sizeof(full_nonces), "{\"version\":2,\"days\":{\"2382\":[");
    for (i = 0; i < 510; ++i) {
        pos += (size_t)snprintf(full_nonces + pos, sizeof(full_nonces) - pos, "%s%d", i == 0 ? "" : ",", i);
    }
    (void)snprintf(full_nonces + pos, sizeof(full_nonces) - pos, "]}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/issued_nonces.json", full_nonces),
        "seed 510 issued nonces");
    snprintf(request, sizeof(request),
        "{\"version\":1,\"request_id\":\"issue-exhaust\",\"type\":\"issue_offline_code\","
        "\"created_at\":9,\"payload\":{\"day_index\":2382,\"minutes\":15,\"count\":3}}");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage,
        "app/inbox/pending/issue-exhaust.json", request), "queue quota exhaust issue");
    check_int(ptc_sysmodule_process_all(&sysmodule), 1, "quota exhaust issue processed");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/results/issue-exhaust.json",
        result, sizeof(result)) && strstr(result, "\"code\":217") &&
        strstr(result, "\"reason\":\"offline_code_quota_exhausted\""),
        "quota exhaustion returns 217");
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/issued_nonces.json",
        issued_json, sizeof(issued_json)) && strcmp(issued_json, full_nonces) == 0,
        "quota exhaustion leaves issued_nonces.json untouched");
}

#include "test_result_polling.inc"

#include "test_passcodes.inc"

int main(void)
{
    test_result_polling();
    test_reason_events();
    test_overlay_brief();
    test_overlay_brief_suppression();
    test_overlay_reason_wake();
    test_notification_dependency();
    test_reason_detail_transport();
    test_reason_detail_serialization();
    test_handoff_ready();
    test_reason_idle_cost();
    test_power_ledger();
    test_reason_transport();
    test_reason_ipc_memory_ready_lease();
    test_reason_wake_reshow();
    test_reason_policy_observation();
    test_reason_snapshot_text();
    test_result_capacity_and_complete_recent_events();
    test_result_builder_refuses_small_receipts();
    test_config_backup();
    failures += ptc_test_control_safety();
    test_eden_simulated_usage_clock();
    test_hot_reload_guard();
    test_capture_restart_guard();
    test_hot_reload_io();
    test_suspended_transport();
    test_quiescing_scheduler();
    test_result_summary_unlimited_state();
    test_result_summary_access_recovery();
    test_tokens();
    test_release_request_contract();
    test_2027_holiday_calendar();
    test_expected_rules_hash_parsing();
    test_status_calendar_day_type();
    test_holiday_calendar_and_priority();
    test_imported_region_calendar();
    test_calendar_import_activation_transactions();
    test_calendar_activation_dock_unlimited_timer();
    test_bedtime_rules_and_protocol();
    test_daily_summary_and_read_only_stats_boundary();
    test_support_redaction();
    test_install_defaults_preserve_runtime_data();
    test_auth_and_queue();
    test_overlay_bridge_claim_daily_buffer();
    test_overlay_result_classification();
    test_overlay_request_action_gate();
    test_overlay_hold_progress();
    test_overlay_parent_actions_and_input();
    test_overlay_keypad_navigation();
    test_pending_redemption_recovery_marker();
    test_overlay_layout_geometry();
    test_overlay_child_quota_and_restriction_details();
    test_overlay_eye_care_display();
    test_overlay_countdown_expiry();
    test_setup_preflight_and_recovery();
    test_daily_buffer_transactions();
    test_daily_buffer_failure_rollbacks();
    test_usage_timeline();
    test_sysmodule_usage_timeline_persistence();
    test_activity_history_retention_and_clear_rollback();
    test_control_enforcement_activity_records();
    test_control_enforcement_activity_transitions();
    test_serial_rules_cas();
    test_setup_direct_takeover_recovers_exhausted_failed_release();
    test_setup_direct_takeover_zero_with_temporary_unlock();
    test_setup_refuses_unknown_handover_total();
    test_setup_takes_over_unconfigured_today_when_restriction_enabled();
    test_setup_refuses_unknown_handover_when_slot_not_unconfigured();
    test_runtime_preflight_failure_can_be_reconfirmed();
    test_firmware_compatibility();
    test_eye_care_cycle_and_stale_skip();
    test_daily_enforce_does_not_start_play_timer();
    test_overlay_handshake_large_manifest();
    test_bedtime_enforcement_and_overlay_recovery();
    test_live_enforce_recovery_is_not_startup_recovery();
    test_played_time_status();
    test_restore_exhausted_weekly_limit_accepts_transient_restriction();
    test_pctl_stub_unrestricted_snapshot_round_trip();
    test_offline_code_preview_is_non_consuming();
    test_issue_offline_code();
    test_daily_passcodes();
    test_redemption_history_transaction_and_clear();
    test_play_timer_layout();
    test_credential_policy();
    test_album_restriction_transaction();
    if (failures) {
        fprintf(stderr, "%d C host tests failed\n", failures);
        return 1;
    }
    puts("C host release tests passed");
    return 0;
}
