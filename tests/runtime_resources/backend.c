#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sysmodule/sysmodule_internal.h"
#include "platform/host/mem_storage.h"
#include "platform/host/fake_time.h"
#include "platform/host/pctl_stub.h"
#include "third_party/cjson/cJSON.h"

extern unsigned ptc_resource_rules_parses, ptc_resource_state_parses;
static int failures;
static unsigned reads, library_reads, config_reads, config_metadata;
static bool fail_metadata;
static const PtcStorageVTable *original;
static PtcStorageVTable counted;
static size_t json_allocations, json_allocated_bytes;
static void *json_allocate(size_t size)
{
    ++json_allocations;
    json_allocated_bytes += size;
    return malloc(size);
}

static void check(bool value, const char *label)
{
    if (!value) { fprintf(stderr, "FAIL resource regression: %s\n", label); ++failures; }
}

/* 空闲轮次成本统计：包装全部读写入口，供"旧节奏 vs 到期探测"对比。 */
static unsigned storage_calls;
static unsigned setup_reads;
static unsigned storage_writes;
static unsigned summary_writes;
static unsigned storage_appends;
static unsigned storage_renames;
static unsigned clock_reads;
static PtcTimeProviderVTable counted_clock;
static const PtcTimeProviderVTable *original_clock;

static PtcClockSnapshot read_clock(PtcTimeProvider *provider)
{
    ++clock_reads;
    return original_clock->now(provider);
}

static bool read_text(PtcStorage *s, const char *path, char *out, size_t size)
{
    ++reads;
    ++storage_calls;
    if (strstr(path, "/calendars/library/")) ++library_reads;
    if (!strcmp(path, "idle/config.json")) ++config_reads;
    return original->read_text(s, path, out, size);
}

static bool write_text_atomic(PtcStorage *s, const char *path, const char *text)
{
    ++storage_calls;
    ++storage_writes;
    if (!strcmp(path, "idle/stats/daily-summaries-current.jsonl")) ++summary_writes;
    return original->write_text_atomic(s, path, text);
}

static bool append_line(PtcStorage *s, const char *path, const char *line)
{
    ++storage_calls;
    ++storage_appends;
    return original->append_line(s, path, line);
}

static bool rename_path(PtcStorage *s, const char *from, const char *to)
{
    ++storage_calls;
    ++storage_renames;
    return original->rename_path(s, from, to);
}

static bool exists(PtcStorage *s, const char *path)
{
    ++storage_calls;
    return original->exists(s, path);
}

static bool list_json(PtcStorage *s, const char *dir, char names[][128], size_t max, size_t *count)
{
    ++storage_calls;
    return original->list_json(s, dir, names, max, count);
}

static bool list_entries(PtcStorage *s, const char *dir, PtcStorageEntry *entries, size_t max, size_t *count)
{
    ++storage_calls;
    return original->list_entries(s, dir, entries, max, count);
}

static bool visit_entries(PtcStorage *s, const char *dir, PtcStorageEntryVisitor visit, void *ctx)
{
    ++storage_calls;
    return original->visit_entries ? original->visit_entries(s, dir, visit, ctx) : false;
}

static bool metadata(PtcStorage *s, const char *path, PtcStorageMetadata *out)
{
    ++storage_calls;
    if (!strcmp(path, "idle/config.json")) ++config_metadata;
    return !fail_metadata && original->metadata(s, path, out);
}

static PtcStorageReadResult read_status(PtcStorage *s, const char *path, char *out, size_t size)
{
    PtcStorageMetadata info;
    if (!strcmp(path, "idle/setup.json")) ++setup_reads;
    if (read_text(s, path, out, size)) return PTC_STORAGE_READ_OK;
    return metadata(s, path, &info) && info.type == PTC_STORAGE_ENTRY_MISSING
        ? PTC_STORAGE_READ_MISSING : PTC_STORAGE_READ_FAILED;
}

static void put(PtcMemStorage *mem, const char *path, const char *text)
{
    check(mem->storage.vtable->write_text_atomic(&mem->storage, path, text), "write fixture");
}

/* 常驻后台空闲轮次：同一 fixture 上对比“每次唤醒都执行完整轮次”（旧节奏）与
   “先做不触碰存储的到期探测、再按需执行”（新节奏）的存储调用次数。 */
typedef struct {
    PtcMemStorage *mem;
    PtcSysmodule *core;
    PtcPctlStub *pctl;
    PtcFakeTime *clock;
} IdleFixture;

static bool idle_fixture_init(IdleFixture *f)
{
    char build[256];
    const char *environment = "{\"read_ok\":true,\"hos\":\"22.5.0\","
        "\"model\":\"mariko-oled\",\"firmware_hash\":\"fixture\","
        "\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\",\"release_id\":\"fixture\"}";
    f->mem = malloc(sizeof(*f->mem));
    f->core = calloc(1, sizeof(*f->core));
    f->pctl = malloc(sizeof(*f->pctl));
    f->clock = malloc(sizeof(*f->clock));
    if (!f->mem || !f->core || !f->pctl || !f->clock) return false;
    ptc_mem_storage_init(f->mem);
    f->mem->storage.vtable = &counted;
    ptc_pctl_stub_init(f->pctl);
    ptc_fake_time_init(f->clock, 1783526401, 2380, 720);
    original_clock = f->clock->provider.vtable;
    counted_clock = *original_clock;
    counted_clock.now = read_clock;
    f->clock->provider.vtable = &counted_clock;
    snprintf(build, sizeof(build), "{\"profile\":\"%s\",\"playwise_version\":\"%s\","
        "\"release_id\":\"fixture\"}", PLAYWISE_PROFILE_NAME, PLAYWISE_VERSION);
    if (!f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/config.json",
            "{\"version\":1,\"device_id\":\"probe\",\"max_add_minutes\":240}") ||
        !f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/credentials.json",
            "{\"version\":1,\"grant_secret\":\"resource-fixture-secret\"}") ||
        !f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/setup.json",
            "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\","
            "\"restriction_cleared\":true,\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}") ||
        !f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/build.json", build) ||
        !f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/environment.json", environment) ||
        !f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/compatibility.json", environment) ||
        !f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/rules.json",
            "{\"version\":1,\"daily_buffer_minutes\":10}") ||
        !f->mem->storage.vtable->write_text_atomic(&f->mem->storage, "idle/state.json",
            "{\"version\":1,\"summary_grant_minutes\":17}")) return false;
    ptc_sysmodule_init(f->core, "idle", &f->mem->storage, &f->pctl->pctl, &f->clock->provider);
    /* 建立完整轮次基线，之后的迭代都对应真实空闲状态。 */
    (void)ptc_sysmodule_scheduler_tick(f->core, false);
    return true;
}

static void idle_measure(IdleFixture *f, unsigned iterations, bool use_probe,
    unsigned *calls_out, unsigned *ticks_out, unsigned *writes_out)
{
    unsigned i;
    uint32_t since_last = 0;
    storage_calls = 0;
    storage_writes = 0;
    *ticks_out = 0;
    for (i = 0; i < iterations; ++i) {
        (void)ptc_sysmodule_next_wait_ms(f->core);
        if (!use_probe || ptc_sysmodule_tick_due(f->core, since_last)) {
            (void)ptc_sysmodule_scheduler_tick(f->core, false);
            ++*ticks_out;
            since_last = 0;
        }
        since_last += 250;
    }
    *calls_out = storage_calls;
    *writes_out = storage_writes;
}

static void measure_summary_and_status(IdleFixture *f)
{
    unsigned pctl_reads;
    char result[8192];
    f->pctl->direct_usage_model = true;
    f->pctl->played_minutes_today = 3;
    f->core->coalesce_summary = true;

    unsigned full_ticks = 0;
    uint32_t elapsed_ms = 0;
    storage_calls = storage_writes = summary_writes = 0;
    setup_reads = 0;
    pctl_reads = f->pctl->read_status_calls;
    for (unsigned second = 1; second <= 3600; ++second) {
        ++f->clock->snapshot.unix_seconds;
        if (second % 60 == 0) ++f->clock->snapshot.minute_of_day;
        f->pctl->status.usage_captured_at = f->clock->snapshot.unix_seconds;
        f->pctl->status.usage_day_index = f->clock->snapshot.day_index;
        elapsed_ms += 1000;
        if (!ptc_sysmodule_tick_due(f->core, elapsed_ms)) continue;
        (void)ptc_sysmodule_scheduler_tick(f->core, false);
        ++full_ticks;
        elapsed_ms = 0;
    }
    fprintf(stderr, "Idle hour: %u full ticks, %u storage calls, %u replacements, %u summary writes, %u PCTL reads\n",
        full_ticks, storage_calls, storage_writes, summary_writes, f->pctl->read_status_calls - pctl_reads);
    check(full_ticks <= 720 && storage_calls <= 23280 && setup_reads >= full_ticks,
        "idle hour saves a setup existence check each tick and retains fresh reads");
    check(storage_writes == 4 && summary_writes == 4 && f->pctl->read_status_calls - pctl_reads == 60,
        "one hour of stationary direct usage needs four writes and one observation per minute");

    put(f->mem, "idle/inbox/pending/perf-status.json",
        "{\"version\":1,\"request_id\":\"perf-status\",\"type\":\"status\","
        "\"created_at\":1783530001,\"payload\":{}}");
    storage_calls = storage_writes = storage_appends = storage_renames = clock_reads = 0;
    pctl_reads = f->pctl->read_status_calls;
    check(ptc_sysmodule_process_all(f->core) == 1, "process one queued status for measurement");
    fprintf(stderr, "One queued status after submit: %u storage calls, %u replacements, %u renames, "
        "%u append calls, %u clocks, %u PCTL reads\n", storage_calls, storage_writes,
        storage_renames, storage_appends, clock_reads, f->pctl->read_status_calls - pctl_reads);
    check(storage_writes == 1 && storage_renames == 2 && storage_appends == 4,
        "status retains result, queue transitions and both event lines including host copies");
    check(original->read_text(&f->mem->storage, "idle/results/perf-status.json", result, sizeof(result)) &&
        strstr(result, "\"status\":\"ok\""), "measured status succeeded with original result ID");

    clock_reads = 0;
    append_event(f->core, NULL, "resource_probe", PTC_ERR_OK, "");
    check(clock_reads == 1, "event timestamp and log directory share a single clock read");
}

int main(void)
{
    PtcMemStorage *mem = malloc(sizeof(*mem));
    PtcSysmodule *core = calloc(1, sizeof(*core));
    PtcCalendarRuntime *runtime = calloc(1, sizeof(*runtime));
    PtcCalendarIndex *selection = calloc(1, sizeof(*selection));
    PtcFakeTime clock;
    PtcRules rules, roundtrip;
    PtcRuntimeState state, state_roundtrip;
    char saved_rules[6144], saved_state[4096], path[320], text[320];
    unsigned cold_rules, cold_state, warm_reads, warm_rules, warm_state;
    unsigned legacy_calendar_reads, single_calendar_reads;
    size_t legacy_allocations, single_allocations, legacy_bytes, single_bytes;
    static const unsigned IDLE_ITERATIONS = 200;
    IdleFixture idle_legacy, idle_probe;
    unsigned idle_legacy_calls = 0, idle_legacy_ticks = 0, idle_legacy_writes = 0;
    unsigned idle_probe_calls = 0, idle_probe_ticks = 0, idle_probe_writes = 0;
    unsigned idle_wake_calls;
    unsigned i;
    size_t cache_bytes = sizeof(core->rules_cache) + sizeof(core->state_cache);
    if (!mem || !core || !runtime || !selection) return 1;
    check(10240u - cache_bytes >= 8192u, "replace 10KiB text caches with at least 8KiB net savings");
    ptc_mem_storage_init(mem);
    original = mem->storage.vtable;
    counted = *original;
    counted.read_text = read_text;
    counted.read_text_status = read_status;
    counted.metadata = metadata;
    counted.write_text_atomic = write_text_atomic;
    counted.append_line = append_line;
    counted.rename_path = rename_path;
    counted.exists = exists;
    counted.list_json = list_json;
    counted.list_entries = list_entries;
    counted.visit_entries = visit_entries;
    mem->storage.vtable = &counted;
    ptc_fake_time_init(&clock, 1000, 2380, 496);
    core->storage = &mem->storage;
    core->time_provider = &clock.provider;
    snprintf(core->app_root, sizeof(core->app_root), "app");
    put(mem, "app/rules.json", "{\"version\":1,\"daily_buffer_minutes\":10}");
    put(mem, "app/state.json", "{\"version\":1,\"summary_grant_minutes\":17}");
    check(load_rules(core, &rules) && load_state(core, &state), "cold valid load");
    cold_rules = ptc_resource_rules_parses;
    cold_state = ptc_resource_state_parses;
    reads = 0;
    for (int i = 0; i < 1000; ++i) {
        check(load_rules(core, &rules) && load_state(core, &state), "warm valid load");
        check(rules.autonomy_policy.daily_buffer_minutes == 10 && state.summary_grant_minutes == 17,
            "warm values match disk");
        check(rules.calendar == &core->calendar_runtime.set && core->rules_cache.calendar == NULL,
            "rule cache cannot own stale calendar pointers");
    }
    warm_reads = reads;
    warm_rules = ptc_resource_rules_parses - cold_rules;
    warm_state = ptc_resource_state_parses - cold_state;
    check(!warm_reads && !warm_rules && !warm_state, "warm cache avoids text reads and reparsing");
    rules.autonomy_policy.daily_buffer_minutes = 15;
    state.summary_grant_minutes = 19;
    check(save_rules(core, &rules) && save_state(core, &state, 1000), "save both caches");
    check(load_rules(core, &rules) && load_state(core, &state), "read saved values from cache");
    check(original->read_text(&mem->storage, "app/rules.json", saved_rules, sizeof(saved_rules)) &&
        original->read_text(&mem->storage, "app/state.json", saved_state, sizeof(saved_state)), "saved JSON exists");
    invalidate_all_caches(core);
    check(load_rules(core, &roundtrip) && load_state(core, &state_roundtrip), "disk roundtrip");
    /* C structure padding is not semantic state. Compare the complete persisted
       representation of the cached value with a fresh parse of the same file. */
    check(save_rules(core, &rules) && save_state(core, &state, 1000), "serialize cached values");
    check(original->read_text(&mem->storage, "app/rules.json", saved_rules, sizeof(saved_rules)) &&
        original->read_text(&mem->storage, "app/state.json", saved_state, sizeof(saved_state)), "read cached serialization");
    check(save_rules(core, &roundtrip) && save_state(core, &state_roundtrip, 1000), "serialize disk roundtrip");
    {
        char disk_rules[6144], disk_state[4096];
        check(original->read_text(&mem->storage, "app/rules.json", disk_rules, sizeof(disk_rules)) &&
            original->read_text(&mem->storage, "app/state.json", disk_state, sizeof(disk_state)) &&
            !strcmp(saved_rules, disk_rules) && !strcmp(saved_state, disk_state),
            "cache equals serialized/parsed values");
    }
    fail_metadata = true;
    check(!load_rules(core, &rules) && !load_state(core, &state), "unknown metadata rejects cached success");
    fail_metadata = false;
    mem->fail_reads = true;
    check(!load_state(core, &state), "read failure cannot return stale state");
    mem->fail_reads = false;
    check(load_rules(core, &rules) && load_state(core, &state), "recover after failed metadata/read");
    put(mem, "app/rules.json", "{\"version\":99}");
    put(mem, "app/state.json", "{\"version\":99}");
    for (int i = 0; i < 2; ++i)
        check(!load_rules(core, &rules) && !load_state(core, &state), "bad JSON never publishes success cache");
    put(mem, "app/rules.json", saved_rules);
    put(mem, "app/state.json", saved_state);
    check(load_rules(core, &rules) && load_state(core, &state), "repair loads current data");
    mem->fail_writes = true;
    rules.autonomy_policy.daily_buffer_minutes = 5;
    state.summary_grant_minutes = 999;
    check(!save_rules(core, &rules) && !save_state(core, &state, 1000), "failed saves rejected");
    mem->fail_writes = false;
    check(load_rules(core, &rules) && load_state(core, &state) &&
        rules.autonomy_policy.daily_buffer_minutes == 15 && state.summary_grant_minutes == 19,
        "failed saves do not publish candidate values");
    check(original->remove_path(&mem->storage, "app/rules.json") &&
        original->remove_path(&mem->storage, "app/state.json"), "delete cached files");
    check(load_rules(core, &rules) && load_state(core, &state) &&
        rules.autonomy_policy.daily_buffer_minutes == 0 && state.summary_grant_minutes == 0,
        "missing files restore defaults");
    put(mem, "app/rules.json", ""); put(mem, "app/state.json", "");
    check(!load_rules(core, &rules) && !load_state(core, &state), "empty files are not missing defaults");

    /* 常驻后台空闲轮次：到期探测必须至少把存储调用减半且跳过大多数完整轮次，
       被跳过的轮次不产生任何写入，唤醒计算本身不触碰存储。 */
    check(idle_fixture_init(&idle_legacy) && idle_fixture_init(&idle_probe), "seed idle scheduler fixtures");
    idle_measure(&idle_legacy, IDLE_ITERATIONS, false, &idle_legacy_calls, &idle_legacy_ticks, &idle_legacy_writes);
    idle_measure(&idle_probe, IDLE_ITERATIONS, true, &idle_probe_calls, &idle_probe_ticks, &idle_probe_writes);
    check(!idle_legacy_writes && !idle_probe_writes, "idle iterations perform no storage write");
    check(idle_probe_calls * 2u <= idle_legacy_calls, "idle probe halves idle storage calls");
    check(idle_probe_ticks < idle_legacy_ticks / 2u, "idle probe skips most full ticks");
    storage_calls = 0;
    for (i = 0; i < IDLE_ITERATIONS; ++i) (void)ptc_sysmodule_next_wait_ms(idle_probe.core);
    idle_wake_calls = storage_calls;
    check(!idle_wake_calls, "wake computation performs no storage access");
    measure_summary_and_status(&idle_legacy);
    PtcSetupState setup;
    storage_calls = 0;
    check(load_setup_state(idle_legacy.core, &setup) && storage_calls == 1 && !strcmp(setup.phase, "active"),
        "existing setup needs one bounded read");
    idle_legacy.mem->fail_read_path_contains = "setup.json";
    check(!load_setup_state(idle_legacy.core, &setup), "setup read failure cannot become absence");
    idle_legacy.mem->fail_read_path_contains = NULL;
    check(original->remove_path(&idle_legacy.mem->storage, "idle/setup.json") &&
        load_setup_state(idle_legacy.core, &setup) && !strcmp(setup.phase, "unconfigured"),
        "confirmed missing setup uses defaults");
    free(idle_legacy.mem); free(idle_legacy.core); free(idle_legacy.pctl); free(idle_legacy.clock);

    snprintf(selection->option_id, sizeof(selection->option_id), "JP");
    selection->count = 4;
    for (unsigned i = 0; i < 4; ++i) {
        PtcCalendarIndexEntry *entry = &selection->entries[i];
        entry->year = (uint16_t)(2026 + i);
        snprintf(entry->region_id, sizeof(entry->region_id), "JP");
        snprintf(entry->region_name, sizeof(entry->region_name), "Japan");
        snprintf(text, sizeof(text), "{\"format_version\":1,\"region_id\":\"JP\",\"region_name\":\"Japan\","
            "\"year\":%u,\"holidays\":[],\"workdays\":[]}", entry->year);
        ptc_calendar_sha256_hex(text, strlen(text), entry->sha256);
        snprintf(path, sizeof(path), "app/calendars/library/JP-%u-%s.json", entry->year, entry->sha256);
        put(mem, path, text);
        snprintf(path, sizeof(path), "idle/calendars/library/JP-%u-%s.json", entry->year, entry->sha256);
        put(idle_probe.mem, path, text);
    }
    check(ptc_calendar_index_save(&mem->storage, "app", true, selection), "save four-year calendar");
    uint16_t day;
    check(ptc_day_index_from_date(2027, 12, 31, &day), "fixed calendar day");
    check(ptc_calendar_index_save(&idle_probe.mem->storage, "idle", true, selection), "select four years for scheduler");
    put(idle_probe.mem, "idle/rules.json", "{\"version\":1,\"force_docked\":true}");
    idle_probe.clock->snapshot.day_index = day;
    (void)ptc_sysmodule_scheduler_tick(idle_probe.core, false);
    uint64_t reason_revision = idle_probe.core->reason_observation.revision;
    ++idle_probe.clock->snapshot.unix_seconds;
    library_reads = 0;
    config_reads = config_metadata = 0;
    check(ptc_sysmodule_tick_due(idle_probe.core, 1000), "television policy triggers the same-minute tick");
    (void)ptc_sysmodule_scheduler_tick(idle_probe.core, false);
    check(idle_probe.core->reason_observation.revision == reason_revision + 1 &&
        idle_probe.core->dock_last_sample_at == idle_probe.clock->snapshot.unix_seconds &&
        library_reads == 4, "television tick validates every calendar year only once for enforcement");
    check(config_reads == 0 && config_metadata > 0 && !idle_probe.core->config_read_in_tick,
        "unchanged television tick has no fresh config to share");
    library_reads = 0;
    config_reads = config_metadata = 0;
    (void)ptc_sysmodule_scheduler_tick(idle_probe.core, true);
    check(config_reads == 0 && config_metadata > 0 && !idle_probe.core->config_read_in_tick,
        "IPC wake alone has no fresh config to share");
    check(library_reads == 4, "summary reuses the validated calendar from unchanged-target enforcement");
    put(idle_probe.mem, "idle/config.json",
        "{\"version\":1,\"device_id\":\"probe\",\"reason_notifications_enabled\":true}");
    config_reads = config_metadata = 0;
    (void)ptc_sysmodule_scheduler_tick(idle_probe.core, true);
    check(config_reads == 1 && config_metadata > 0 && idle_probe.core->config_read_in_tick,
        "changed config can overlap the notification refresh on IPC wake");
    snprintf(path, sizeof(path), "idle/calendars/library/JP-2029-%s.json", selection->entries[3].sha256);
    put(idle_probe.mem, path, "{}");
    ++idle_probe.clock->snapshot.minute_of_day;
    idle_probe.clock->snapshot.unix_seconds += 60;
    (void)ptc_sysmodule_scheduler_tick(idle_probe.core, false);
    check(!idle_probe.core->reason_observation.reliable && !idle_probe.core->calendar_runtime.set.count,
        "later scheduler tick rejects a changed distant-year calendar without stale rules");
    free(idle_probe.mem); free(idle_probe.core); free(idle_probe.pctl); free(idle_probe.clock);
    snprintf(path, sizeof(path), "app/calendars/library/JP-2029-%s.json", selection->entries[3].sha256);
    cJSON_Hooks hooks = {json_allocate, free};
    cJSON_InitHooks(&hooks);
    json_allocations = json_allocated_bytes = 0;
    library_reads = 0;
    check(ptc_calendar_index_load(&mem->storage, "app", true, selection, NULL) &&
        ptc_calendar_selection_validate(&mem->storage, "app", selection) &&
        ptc_calendar_runtime_from_selection(&mem->storage, "app", selection, day, runtime), "legacy two-pass composition");
    legacy_calendar_reads = library_reads;
    legacy_allocations = json_allocations; legacy_bytes = json_allocated_bytes;
    json_allocations = json_allocated_bytes = 0;
    library_reads = 0;
    PtcCalendarValidation validation = {0};
    check(ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation) && runtime->set.count == 3,
        "single pass retains nearby three years");
    single_calendar_reads = library_reads;
    single_allocations = json_allocations; single_bytes = json_allocated_bytes;
    json_allocations = json_allocated_bytes = 0;
    library_reads = 0;
    check(ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation) &&
        library_reads == 4 && runtime->set.count == 3 && json_allocations < single_allocations &&
        json_allocated_bytes < single_bytes, "warm calendar checks all files but avoids reparsing years");
    size_t warm_allocations = json_allocations, warm_bytes = json_allocated_bytes;
    cJSON_InitHooks(NULL);
    check(single_allocations < legacy_allocations && single_bytes < legacy_bytes,
        "single-pass calendar reduces JSON allocation count and cumulative allocated bytes");
    check(legacy_calendar_reads == 7 && single_calendar_reads == 4, "each selected file read once");
    check(runtime->set.years[0] == &runtime->years[0] && runtime->years[0].year == 2026,
        "runtime year pointers bind to destination");
    check(ptc_calendar_runtime_refresh(&mem->storage, "app", (uint16_t)(day + 1), runtime, &validation) &&
        runtime->set.count == 3 && runtime->years[0].year == 2027, "new year shifts retained window");
    selection->count = 3;
    check(ptc_calendar_index_save(&mem->storage, "app", true, selection) &&
        ptc_calendar_runtime_refresh(&mem->storage, "app", (uint16_t)(day + 1), runtime, &validation) &&
        runtime->set.count == 2, "changed index rebuilds the window immediately");
    selection->count = 4;
    check(ptc_calendar_index_save(&mem->storage, "app", true, selection) &&
        ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation), "restore four-year index");
    text[2] = 'X';
    put(mem, path, text);
    check(!ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation) &&
        !runtime->set.count && !validation.index_sha256[0], "same-length distant-year edit clears cached years");
    text[2] = 'f';
    put(mem, path, text);
    check(ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation) &&
        runtime->set.count == 3, "repaired calendar parses again after invalidation");
    memset(runtime, 0, sizeof(*runtime));
    check(ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation) &&
        runtime->set.count == 3 && runtime->set.years[0] == &runtime->years[0] &&
        runtime->years[0].year == 2026, "cleared runtime with warm key reparses safely");
    runtime->set.years[0] = NULL;
    check(ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation) &&
        runtime->set.count == 3 && runtime->set.years[0] == &runtime->years[0],
        "corrupted runtime year pointer triggers reparse");
    mem->fail_read_path_contains = "calendars/active.json";
    check(!ptc_calendar_runtime_refresh(&mem->storage, "app", day, runtime, &validation) &&
        !runtime->set.count && !validation.index_sha256[0], "unreadable index cannot select builtin or reuse imports");
    mem->fail_read_path_contains = NULL;
    put(mem, path, "{}"); /* 2029 is outside the first runtime's nearby window. */
    check(!ptc_calendar_runtime_load(&mem->storage, "app", day, runtime) &&
        runtime->set.count == 0 && runtime->option_id[0] == '\0', "far-year corruption clears prior runtime");
    put(mem, path, text);
    mem->fail_read_path_contains = "JP-2029-";
    check(!ptc_calendar_runtime_load(&mem->storage, "app", day, runtime), "far-year read failure is not skipped");
    mem->fail_read_path_contains = NULL;
    put(mem, "app/calendars/active.json", "{}");
    check(!ptc_calendar_runtime_load(&mem->storage, "app", day, runtime) && !runtime->set.count,
        "invalid index leaves no stale calendar");
    printf("{\"schema_version\":1,\"cache_before_bytes\":10240,\"cache_after_bytes\":%zu,"
        "\"warm_loads\":1000,\"warm_rules_parses\":%u,\"warm_state_parses\":%u,\"warm_text_reads\":%u,"
        "\"calendar_reads_before\":%u,\"calendar_reads_after\":%u,"
        "\"calendar_json_allocations_before\":%zu,\"calendar_json_allocations_after\":%zu,"
        "\"calendar_json_allocated_bytes_before\":%zu,\"calendar_json_allocated_bytes_after\":%zu,"
        "\"calendar_json_allocations_warm\":%zu,\"calendar_json_allocated_bytes_warm\":%zu,"
        "\"idle_iterations\":%u,\"idle_legacy_storage_calls\":%u,\"idle_legacy_full_ticks\":%u,"
        "\"idle_probe_storage_calls\":%u,\"idle_probe_full_ticks\":%u,\"idle_wake_storage_calls\":%u,"
        "\"failures\":%d}\n",
        cache_bytes, warm_rules, warm_state, warm_reads, legacy_calendar_reads, single_calendar_reads,
        legacy_allocations, single_allocations, legacy_bytes, single_bytes,
        warm_allocations, warm_bytes,
        IDLE_ITERATIONS, idle_legacy_calls, idle_legacy_ticks,
        idle_probe_calls, idle_probe_ticks, idle_wake_calls, failures);
    free(selection); free(runtime); free(core); free(mem);
    return failures ? 1 : 0;
}
