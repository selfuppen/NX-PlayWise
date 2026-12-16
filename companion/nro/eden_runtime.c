#include "eden_runtime.h"
#include "eden_timer.h"
#include "eden_observe.h"

#ifdef PLAYWISE_EDEN

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <switch.h>

#include "../../common/time/ptc_time.h"
#include "../../common/version.h"
#include "../../platform/host/operation_mode_file.h"
#include "release_manifest.h"

static PtcStorage *eden_observe_storage;
static PtcEdenInputObservation eden_input;
static uint64_t eden_observe_instance, trace_bytes, trace_sequence, trace_last_tick;
static unsigned trace_frames, trace_failures;
static bool trace_checked, trace_enabled;
static bool input_checked, input_enabled;
static uint64_t input_last_tick, input_bytes;
static unsigned input_failures;

void ptc_eden_trace_stage(unsigned stage, int detail)
{
    char line[384];
    if (!trace_enabled || (!trace_frames && stage != PTC_EDEN_TRACE_REQUEST_BEGIN &&
            stage != PTC_EDEN_TRACE_REQUEST_END) || trace_bytes + sizeof(line) > 16ULL * 1024 * 1024) return;
    uint64_t tick = svcGetSystemTick();
    if (!eden_observe_instance) eden_observe_instance = tick;
    if (ptc_eden_format_progress(line, sizeof(line), &eden_input, stage, detail,
            eden_observe_instance, ++trace_sequence, tick)) {
        if (eden_observe_storage->vtable->append_line(eden_observe_storage,
                PLAYWISE_EDEN_SD_ROOT "/support/automation-progress.jsonl", line))
            trace_bytes += strlen(line) + 1;
        else if (++trace_failures >= 3) trace_enabled = false;
    }
}

void ptc_eden_observe_input(bool active)
{
    /* No key mask, touch coordinates or PIN digits leave the input loop. */
    bool changed = eden_input.active != active;
    ptc_eden_sample_input(&eden_input, active);
    if (!input_checked && eden_observe_storage) {
        input_enabled = eden_observe_storage->vtable->exists(eden_observe_storage,
            PLAYWISE_EDEN_SD_ROOT "/support/automation-observe.flag");
        input_checked = true;
    }
    if (input_enabled) {
        uint64_t tick = svcGetSystemTick();
        char line[384];
        /* Publish accepted HID edges before dispatch/rendering can block.
           UI presentation is a separate channel, never the release handshake. */
        if ((changed || !input_last_tick || armTicksToNs(tick - input_last_tick) >= 200000000ULL) &&
            input_bytes + sizeof(line) <= 16ULL * 1024 * 1024) {
            input_last_tick = tick;
            if (!eden_observe_instance) eden_observe_instance = tick;
            if (ptc_eden_format_input(line, sizeof(line), &eden_input, eden_observe_instance, tick)) {
                if (eden_observe_storage->vtable->append_line(eden_observe_storage,
                        PLAYWISE_EDEN_SD_ROOT "/support/automation-input.jsonl", line))
                    input_bytes += strlen(line) + 1;
                else if (++input_failures >= 3) input_enabled = false;
            }
        }
    }
    if (!trace_checked && eden_observe_storage) {
        trace_enabled = eden_observe_storage->vtable->exists(eden_observe_storage,
            PLAYWISE_EDEN_SD_ROOT "/support/automation-trace.flag");
        trace_checked = true;
    }
    if (trace_enabled) {
        uint64_t tick = svcGetSystemTick();
        if (changed) trace_frames = 3;
        else if (trace_frames) --trace_frames;
        if (!trace_last_tick || armTicksToNs(tick - trace_last_tick) >= 1000000000ULL) {
            if (!trace_frames) trace_frames = 1;
            trace_last_tick = tick;
        }
        ptc_eden_trace_stage(PTC_EDEN_TRACE_INPUT, 0);
    }
}

void ptc_eden_observe_ui(const PtcUiModel *model)
{
    static uint64_t last_tick, sequence, stream_bytes;
    uint64_t tick = svcGetSystemTick();
    char ui[8192], text[8704];
    int n;
    if (!eden_observe_storage || (last_tick && armTicksToNs(tick - last_tick) < 100000000ULL)) return;
    last_tick = tick;
    if (!eden_observe_storage->vtable->exists(eden_observe_storage,
            PLAYWISE_EDEN_SD_ROOT "/support/automation-observe.flag")) return;
    if (!ptc_eden_format_ui(model, ui, sizeof(ui))) {
        ptc_eden_trace_stage(PTC_EDEN_TRACE_FORMAT_FAILED, 0);
        return;
    }
    if (!eden_observe_instance) eden_observe_instance = tick;
    n = snprintf(text, sizeof(text),
        "{\"schema_version\":1,\"presentation_version\":1,\"release_id\":\"%s\",\"instance\":\"%llx\","
        "\"sequence\":%llu,\"tick\":\"%llu\",\"input_sampling_version\":2,"
        "\"input_sequence\":%llu,\"input_active\":%s,\"ui\":%s}",
        PLAYWISE_BUILD_RELEASE_ID, (unsigned long long)eden_observe_instance,
        (unsigned long long)++sequence, (unsigned long long)tick,
        (unsigned long long)eden_input.sequence, eden_input.active ? "true" : "false", ui);
    if (n > 0 && (size_t)n < sizeof(text) && stream_bytes + (uint64_t)n + 1 <= 128ULL * 1024 * 1024) {
        /* Host readers can overlap the emulator's remove/rename publication.
           A bounded test run retains complete newline-delimited observations
           without replacing a path that the host is currently reading. */
        ptc_eden_trace_stage(PTC_EDEN_TRACE_OBSERVE_BEGIN, 0);
        bool ok = eden_observe_storage->vtable->append_line(eden_observe_storage,
                PLAYWISE_EDEN_SD_ROOT "/support/automation-ui.jsonl", text);
        ptc_eden_trace_stage(PTC_EDEN_TRACE_OBSERVE_END, ok ? 1 : 0);
        if (ok)
            stream_bytes += (uint64_t)n + 1;
    }
}

/* The emulator has no reliable time service wrapper for the sysmodule path, but
   newlib's time(NULL) already works in the NRO, so reuse it instead of
   depending on timeInitialize(). */
static PtcClockSnapshot eden_now(PtcTimeProvider *provider)
{
    PtcClockSnapshot snapshot;
    time_t now = time(NULL);
    struct tm local;
    (void)provider;
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.unix_seconds = (int64_t)now;
    if (localtime_r(&now, &local) == NULL || !ptc_day_index_from_date(
            (uint16_t)(local.tm_year + 1900), (uint8_t)(local.tm_mon + 1),
            (uint8_t)local.tm_mday, &snapshot.day_index)) return snapshot;
    snapshot.minute_of_day = (uint16_t)(local.tm_hour * 60 + local.tm_min);
    return snapshot;
}

static void eden_sleep_ms(PtcTimeProvider *provider, uint32_t milliseconds)
{
    (void)provider;
    svcSleepThread((int64_t)milliseconds * 1000000LL);
}

static const PtcTimeProviderVTable EDEN_TIME_VTABLE = {
    eden_now,
    eden_sleep_ms,
};

static PtcErrorCode eden_read_grant_status(PtcPctl *pctl, uint8_t weekday, PtcPctlStatus *out)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)pctl->ctx;
    PtcClockSnapshot now = eden_now(&runtime->time_provider);
    uint64_t tick = armGetSystemTick();
    uint64_t elapsed = tick >= runtime->last_usage_tick
        ? armTicksToNs(tick - runtime->last_usage_tick) : 0;
    runtime->last_usage_tick = tick;
    return ptc_eden_read_grant_sample(&runtime->pctl, runtime->base_pctl_vtable,
        weekday, now, elapsed, &runtime->usage_carry_ns, out);
}

static PtcOperationModeStatus eden_operation_mode(void *ctx)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)ctx;
    PtcFileOperationMode provider = {runtime->sysmodule.storage, PLAYWISE_EDEN_SD_ROOT};
    return ptc_file_operation_mode_read(&provider);
}

static bool eden_ipc_connect(void *ctx)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)ctx;
    return runtime && runtime->initialized;
}

static void eden_process_request(void *ctx, const char *request_id, const char *json)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)ctx;
    static unsigned recorded_requests;
    PtcRequest parsed;
    char request_path[320];
    /* Bounded test-only raw evidence for non-secret plan writes. Failure to
     * record never changes execution; the runner separately rejects missing evidence. */
    if (recorded_requests < 32 && eden_observe_storage &&
        eden_observe_storage->vtable->exists(eden_observe_storage,
            PLAYWISE_EDEN_SD_ROOT "/support/automation-observe.flag") &&
        ptc_request_parse(json, &parsed) == PTC_ERR_OK && ptc_eden_plan_request_recordable(parsed.type) &&
        ptc_request_id_is_valid(request_id)) {
        ++recorded_requests;
        snprintf(request_path, sizeof(request_path), PLAYWISE_EDEN_SD_ROOT "/support/automation-request-%s.json", request_id);
        if (!eden_observe_storage->vtable->exists(eden_observe_storage, request_path))
            (void)eden_observe_storage->vtable->write_text_atomic(eden_observe_storage, request_path, json);
    }
    ptc_eden_trace_stage(PTC_EDEN_TRACE_REQUEST_BEGIN, 0);
    ptc_sysmodule_process_request_direct(&runtime->sysmodule, json, request_id);
    ptc_eden_trace_stage(PTC_EDEN_TRACE_REQUEST_END, 0);
}

static PtcCompanionStatus eden_ipc_submit(
    void *ctx, const char *request_id, const char *json, void **wait_token)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)ctx;
    PtcRequest request;
    char result_path[320];
    if (!runtime || !runtime->initialized || !request_id || !json || !wait_token ||
        runtime->request.state != PTC_EDEN_REQUEST_IDLE || !ptc_request_id_is_valid(request_id) ||
        strlen(request_id) >= PTC_COMPANION_REQUEST_ID_SIZE || strlen(json) > PTC_IPC_MAX_REQUEST_SIZE) {
        return PTC_COMPANION_BAD_ARGUMENT;
    }
    if (ptc_request_parse(json, &request) != PTC_ERR_OK || request.type != PTC_REQUEST_STATUS) {
        if (!ptc_eden_request_submit(&runtime->request, request_id, json)) return PTC_COMPANION_BAD_ARGUMENT;
        *wait_token = runtime;
        return PTC_COMPANION_OK; /* Accepted, not completed: result is still polled by the same ID. */
    }
    /* Keep cheap read-only status synchronous so the pre-HID ready-result
       drain cannot acquire a new artificial background-poll waiting window. */
    const char *fixture_path = PLAYWISE_EDEN_SD_ROOT "/support/automation-quota-status.txt";
    PtcStorage *storage = runtime->sysmodule.storage;
    char fixture[32];
    /* A private Eden run can change one status sample or fail its transport.
       Consume before applying so a later refresh always uses the normal path. */
    if (storage->vtable->exists(storage, PLAYWISE_EDEN_SD_ROOT "/support/automation-observe.flag") &&
        storage->vtable->read_text(storage, fixture_path, fixture, sizeof(fixture)) &&
        storage->vtable->remove_path(storage, fixture_path)) {
        if (!strcmp(fixture, "fail")) return PTC_COMPANION_WRITE_FAILED;
        /* Only a read-only status may outlive its waiter in the refresh fixture.
           Keep the original ID and dispatch normally after navigation detaches. */
        if (!strcmp(fixture, "after_cancel")) {
            if (!ptc_eden_request_submit(&runtime->request, request_id, json)) return PTC_COMPANION_BAD_ARGUMENT;
            runtime->request.state = PTC_EDEN_STATUS_WAIT_FOR_CANCEL;
            *wait_token = runtime;
            return PTC_COMPANION_OK;
        }
        if (!strcmp(fixture, "advance"))
            (void)ptc_pctl_stub_advance_usage_ns(&runtime->pctl, 60000000000ULL,
                &runtime->usage_carry_ns);
        else if (!strcmp(fixture, "temp_unlock_on")) {
            runtime->pctl.status.temporary_unlocked_available = true;
            runtime->pctl.status.temporary_unlocked = true;
        } else if (!strcmp(fixture, "temp_unlock_off")) {
            runtime->pctl.status.temporary_unlocked_available = true;
            runtime->pctl.status.temporary_unlocked = false;
        }
    }
    eden_process_request(runtime, request_id, json);
    snprintf(result_path, sizeof(result_path), "%s/results/%s.json", PLAYWISE_EDEN_SD_ROOT, request_id);
    if (!runtime->sysmodule.storage->vtable->exists(runtime->sysmodule.storage, result_path)) {
        return PTC_COMPANION_PENDING;
    }
    *wait_token = runtime;
    return PTC_COMPANION_OK;
}

static int eden_ipc_event_status(void *ctx, void *wait_token)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)ctx;
    if (!runtime || !runtime->initialized || wait_token != runtime) return -1;
    return runtime->request.state == PTC_EDEN_REQUEST_IDLE ? 1 : 0;
}

static PtcCompanionStatus eden_ipc_get_result(
    void *ctx, const char *request_id, char *out, size_t out_size)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)ctx;
    char path[320];
    if (!runtime || !runtime->initialized || !request_id || !out || out_size == 0) {
        return PTC_COMPANION_BAD_ARGUMENT;
    }
    snprintf(path, sizeof(path), "%s/results/%s.json", PLAYWISE_EDEN_SD_ROOT, request_id);
    return runtime->sysmodule.storage->vtable->read_text(
        runtime->sysmodule.storage, path, out, out_size)
        ? PTC_COMPANION_OK : PTC_COMPANION_PENDING;
}

static void eden_ipc_close_wait(void *ctx, void *wait_token)
{
    PtcEdenRuntime *runtime = ctx;
    if (runtime && wait_token == runtime && runtime->request.state == PTC_EDEN_STATUS_WAIT_FOR_CANCEL)
        runtime->request.state = PTC_EDEN_REQUEST_QUEUED;
}

static bool eden_ipc_notify_storage_changed(void *ctx)
{
    PtcEdenRuntime *runtime = (PtcEdenRuntime *)ctx;
    if (!runtime || !runtime->initialized) return false;
    (void)ptc_sysmodule_scheduler_tick(&runtime->sysmodule, true);
    return true;
}

static const PtcCompanionIpcBackend EDEN_IPC_BACKEND = {
    eden_ipc_connect,
    eden_ipc_submit,
    eden_ipc_event_status,
    eden_ipc_get_result,
    eden_ipc_close_wait,
    eden_ipc_notify_storage_changed,
};

static bool ensure_directory(const char *path)
{
    return mkdir(path, 0777) == 0 || errno == EEXIST;
}

/* Existing files are test data the operator may have edited, so never clobber
   them. This mirrors ptc_install_materialize_defaults' idempotence rule. */
static bool write_missing(PtcStorage *storage, const char *relative, const char *text)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", PLAYWISE_EDEN_SD_ROOT, relative);
    return storage->vtable->exists(storage, path) ||
        storage->vtable->write_text_atomic(storage, path, text);
}

static bool seed_files(PtcStorage *storage)
{
    static const char *DIRECTORIES[] = {
        PLAYWISE_EDEN_SD_ROOT,
        PLAYWISE_EDEN_SD_ROOT "/inbox",
        PLAYWISE_EDEN_SD_ROOT "/inbox/pending",
        PLAYWISE_EDEN_SD_ROOT "/inbox/processing",
        PLAYWISE_EDEN_SD_ROOT "/inbox/done",
        PLAYWISE_EDEN_SD_ROOT "/results",
        PLAYWISE_EDEN_SD_ROOT "/logs",
        PLAYWISE_EDEN_SD_ROOT "/logs/undated",
        PLAYWISE_EDEN_SD_ROOT "/ledger",
        PLAYWISE_EDEN_SD_ROOT "/backups",
        PLAYWISE_EDEN_SD_ROOT "/recovery",
        PLAYWISE_EDEN_SD_ROOT "/recovery/active",
        PLAYWISE_EDEN_SD_ROOT "/flags",
        PLAYWISE_EDEN_SD_ROOT "/support",
    };
    static const char CONFIG[] =
        "{\"version\":1,\"device_id\":\"" PTC_EDEN_TEST_DEVICE_ID "\",\"max_add_minutes\":240,"
        "\"default_request_timeout_ms\":60000,\"update_check_on_startup\":true,"
        "\"pairing_base_url\":\"https://selfuppen.github.io/NX-PlayWise/\"}\n";
    static const char AUTH[] =
        "{\"version\":1,\"pin_hash\":\"\",\"pin_salt\":\"\",\"hash\":\"hmac-sha256\","
        "\"updated_at\":0,\"failed_attempts\":0,\"cooldown_until\":0}\n";
    static const char RULES[] =
        "{\"version\":1,\"week\":[{\"mode\":\"unlimited\",\"minutes\":120},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"unlimited\",\"minutes\":120}],"
        "\"today_override_present\":false,\"today_override_day_index\":0,"
        "\"today_override_mode\":\"limit\",\"today_override_minutes\":60}\n";
    static const char STATE[] =
        "{\"version\":1,\"last_enforced_day_index\":0,\"last_enforced_mode\":0,"
        "\"last_enforced_minutes\":0,\"apply_status\":\"idle\",\"updated_at\":0}\n";
    static const char COMPATIBILITY[] =
        "{\"version\":1,\"status\":\"pending\",\"accepted_fingerprint\":null,\"accepted_at\":0}\n";
    static const char SETUP[] =
        "{\"version\":1,\"phase\":\"unconfigured\",\"compatibility_status\":\"pending\","
        "\"restriction_cleared\":false,\"snapshot_available\":false,\"activate_after\":0,"
        "\"last_error\":\"\"}\n";
    static const char CREDENTIALS[] =
        "{\"version\":1,\"grant_secret\":\"" PTC_EDEN_TEST_GRANT_SECRET "\"}\n";
    /* read_ok stays false so the preflight records accepted_unknown instead of
       claiming a verified hardware environment. */
    static const char ENVIRONMENT[] =
        "{\"version\":1,\"read_ok\":false,\"hos\":\"eden\",\"firmware_hash\":\"eden-test\","
        "\"model\":\"eden-emulator\",\"atmosphere\":false}\n";
    size_t index;

    for (index = 0; index < sizeof(DIRECTORIES) / sizeof(DIRECTORIES[0]); ++index) {
        if (!ensure_directory(DIRECTORIES[index])) return false;
    }
    return write_missing(storage, "config.json", CONFIG) &&
        write_missing(storage, "auth.json", AUTH) &&
        write_missing(storage, "rules.json", RULES) &&
        write_missing(storage, "state.json", STATE) &&
        write_missing(storage, "compatibility.json", COMPATIBILITY) &&
        write_missing(storage, "setup.json", SETUP) &&
        write_missing(storage, "credentials.json", CREDENTIALS) &&
        write_missing(storage, "environment.json", ENVIRONMENT) &&
        write_missing(storage, "build.json", PLAYWISE_RELEASE_MANIFEST_JSON);
}

bool ptc_eden_runtime_init(PtcEdenRuntime *runtime, PtcStorage *storage)
{
    char boot_id[24];
    if (!runtime || !storage || !seed_files(storage)) return false;
    memset(runtime, 0, sizeof(*runtime));
    ptc_pctl_stub_init(&runtime->pctl);
    runtime->base_pctl_vtable = runtime->pctl.pctl.vtable;
    runtime->pctl_vtable = *runtime->base_pctl_vtable;
    runtime->pctl_vtable.read_grant_status = eden_read_grant_status;
    runtime->pctl.pctl.vtable = &runtime->pctl_vtable;
    runtime->time_provider.vtable = &EDEN_TIME_VTABLE;
    runtime->time_provider.ctx = runtime;
    runtime->last_usage_tick = armGetSystemTick();
    ptc_sysmodule_init(&runtime->sysmodule, PLAYWISE_EDEN_SD_ROOT, storage,
        ptc_pctl_stub_as_pctl(&runtime->pctl), &runtime->time_provider);
    if (!ptc_eden_restore_timer(&runtime->sysmodule, &runtime->pctl,
            eden_now(&runtime->time_provider), &runtime->usage_carry_ns)) return false;
    snprintf(boot_id, sizeof(boot_id), "eden-%08llx",
        (unsigned long long)(randomGet64() & 0xffffffffULL));
    ptc_sysmodule_set_boot_id(&runtime->sysmodule, boot_id);
    (void)ptc_sysmodule_bootstrap_setup(&runtime->sysmodule);
    runtime->operation_mode_provider.read = eden_operation_mode;
    runtime->operation_mode_provider.ctx = runtime;
    runtime->sysmodule.operation_mode_provider = &runtime->operation_mode_provider;
    (void)ptc_sysmodule_scheduler_tick(&runtime->sysmodule, false);
    runtime->initialized = true;
    eden_observe_storage = storage;
    return true;
}

bool ptc_eden_runtime_tick(PtcEdenRuntime *runtime)
{
    PtcClockSnapshot now;
    uint64_t tick;
    bool usage_changed = false;
    if (!runtime || !runtime->initialized) return false;
    (void)ptc_eden_request_dispatch(&runtime->request, eden_input.active, runtime, eden_process_request);
    now = eden_now(&runtime->time_provider);
    tick = armGetSystemTick();
    usage_changed = ptc_eden_refresh_usage(&runtime->pctl, now,
        tick >= runtime->last_usage_tick ? armTicksToNs(tick - runtime->last_usage_tick) : 0,
        &runtime->usage_carry_ns);
    runtime->last_usage_tick = tick;
    (void)ptc_sysmodule_scheduler_tick(&runtime->sysmodule, false);
    return usage_changed;
}

const PtcCompanionIpcBackend *ptc_eden_runtime_ipc_backend(void)
{
    return &EDEN_IPC_BACKEND;
}

#endif
