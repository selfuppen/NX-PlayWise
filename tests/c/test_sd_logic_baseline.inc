/* The fixture uses PtcMemStorage. Count successful operations at its public
 * storage boundary, including one logical remove per successful tree removal. */
typedef struct {
    PtcStorageVTable vtable;
    const PtcStorageVTable *base;
    size_t write_atomic_count, write_transient_count, append_count;
    size_t rename_count, remove_count, bytes_written;
    size_t current_summary_writes, current_timeline_writes, recovery_begin_count, recovery_clear_count;
} SdLogicCounter;

static bool count_sd_atomic(PtcStorage *s, const char *path, const char *text)
{
    SdLogicCounter *counter = (SdLogicCounter *)s->vtable;
    if (!counter->base->write_text_atomic(s, path, text)) return false;
    ++counter->write_atomic_count;
    counter->bytes_written += strlen(text);
    counter->current_summary_writes += strcmp(path, "app/stats/daily-summaries-current.jsonl") == 0;
    counter->current_timeline_writes += strcmp(path, "app/stats/daily-timeline-current.jsonl") == 0;
    counter->recovery_begin_count += strcmp(path, "app/recovery/active/meta.json") == 0;
    return true;
}

static bool count_sd_transient(PtcStorage *s, const char *path, const char *text)
{
    SdLogicCounter *counter = (SdLogicCounter *)s->vtable;
    /* The memory adapter uses the same replacement for either durability class. */
    if (!counter->base->write_text_atomic(s, path, text)) return false;
    ++counter->write_transient_count;
    counter->bytes_written += strlen(text);
    return true;
}

static bool count_sd_append(PtcStorage *s, const char *path, const char *line)
{
    SdLogicCounter *counter = (SdLogicCounter *)s->vtable;
    if (!counter->base->append_line(s, path, line)) return false;
    ++counter->append_count;
    counter->bytes_written += strlen(line) + 1;
    return true;
}

static bool count_sd_rename(PtcStorage *s, const char *from, const char *to)
{
    SdLogicCounter *counter = (SdLogicCounter *)s->vtable;
    bool ok = counter->base->rename_path(s, from, to);
    counter->rename_count += ok;
    return ok;
}

static bool count_sd_remove(PtcStorage *s, const char *path)
{
    SdLogicCounter *counter = (SdLogicCounter *)s->vtable;
    bool ok = counter->base->remove_path(s, path);
    counter->remove_count += ok;
    return ok;
}

static bool count_sd_remove_tree(PtcStorage *s, const char *path)
{
    SdLogicCounter *counter = (SdLogicCounter *)s->vtable;
    bool ok = counter->base->remove_tree(s, path);
    counter->remove_count += ok;
    counter->recovery_clear_count += ok && strcmp(path, "app/recovery/active") == 0;
    return ok;
}

static void count_sd_begin(SdLogicCounter *counter, PtcStorage *s)
{
    *counter = (SdLogicCounter){0};
    counter->base = s->vtable;
    counter->vtable = *s->vtable;
    counter->vtable.write_text_atomic = count_sd_atomic;
    counter->vtable.write_text_transient = count_sd_transient;
    counter->vtable.append_line = count_sd_append;
    counter->vtable.rename_path = count_sd_rename;
    counter->vtable.remove_path = count_sd_remove;
    counter->vtable.remove_tree = count_sd_remove_tree;
    s->vtable = &counter->vtable;
}

static void print_sd_baseline(const char *scenario, const SdLogicCounter *counter)
{
    printf("Host SD logical I/O %s: write_atomic_count=%zu write_transient_count=%zu "
           "append_count=%zu rename_count=%zu remove_count=%zu bytes_written=%zu\n",
           scenario, counter->write_atomic_count, counter->write_transient_count,
           counter->append_count, counter->rename_count, counter->remove_count, counter->bytes_written);
}

static void test_sd_logical_status(void)
{
    Fixture f;
    SdLogicCounter counter;
    PtcCompanionFileClient client;
    init_fixture(&f);
    PtcStorage *s = &f.mem->storage;
    ptc_companion_file_client_init(&client, "app", s);
    count_sd_begin(&counter, s);
    expect(ptc_companion_submit_status(&client, "1000-0001", f.clock.snapshot.unix_seconds) == PTC_COMPANION_OK &&
        s->vtable->exists(s, "app/inbox/pending/1000-0001.json"), "baseline status enters pending");
    expect(ptc_sysmodule_process_all(&f.core) == 1 &&
        s->vtable->exists(s, "app/inbox/done/1000-0001.json") &&
        result_has(&f, "1000-0001", "\"type\":\"status\"") &&
        result_has(&f, "1000-0001", "\"status\":\"ok\""), "baseline status produces matching result and done file");
    expect(counter.write_atomic_count >= 2 && counter.rename_count >= 2 && counter.bytes_written > 0 &&
        f.pctl.apply_target_calls == 0, "baseline status exercises queue and result writes only");
    print_sd_baseline("status", &counter);
    free(f.mem);
}

static void test_sd_logical_usage(bool growing)
{
    Fixture f;
    SdLogicCounter counter;
    PtcDailySummaryRecord rows[PTC_DAILY_SUMMARY_MAX_RECORDS + 2u];
    init_fixture(&f);
    f.core.coalesce_summary = true;
    count_sd_begin(&counter, &f.mem->storage);
    for (unsigned minute = 1; minute <= 60; ++minute) {
        /* Both scenarios have a fresh 1952 read each minute. The constant
         * case advances observed_at even though total_ns stays the same. */
        direct_sample(&f, (growing ? (uint64_t)minute : 1u) * PTC_USAGE_MINUTE_NS, 60);
        f.clock.snapshot.minute_of_day = (uint16_t)(720 + minute);
        expect(usage_summary_tick(&f.core, f.clock.snapshot, NULL) == 1, "baseline minute stores current summary");
    }
    size_t budget = growing ? 12u : 4u;
    expect(counter.current_summary_writes == budget &&
        (growing ? (counter.current_timeline_writes >= 10u && counter.current_timeline_writes <= 12u)
                 : counter.current_timeline_writes == 0u) &&
        counter.write_atomic_count == counter.current_summary_writes + counter.current_timeline_writes &&
        counter.bytes_written > 0 &&
        counter.append_count == 0 && !f.mem->storage.vtable->exists(&f.mem->storage, "app/stats/daily-summaries.jsonl"),
        "one hour of direct usage respects the active/idle write budget");
    print_sd_baseline(growing ? "usage_60m_increasing" : "usage_60m_constant", &counter);
    expect(f.core.summary_dirty, "last minutes remain visible in memory until flush");
    char needle[96];
    snprintf(needle, sizeof(needle), "\"last_observed_at\":%lld", (long long)f.clock.snapshot.unix_seconds);
    request(&f, "cached-summary", "status", "{}");
    expect(result_has(&f, "cached-summary", needle) && counter.current_summary_writes == budget,
        "status sees pending observation without forcing a write");
    f.mem->fail_write_path_contains = "daily-summaries-current";
    expect(!ptc_sysmodule_flush_summary(&f.core) && f.core.summary_dirty, "failed summary flush retains the sample");
    direct_sample(&f, 61 * PTC_USAGE_MINUTE_NS, 60);
    expect(!usage_summary_tick(&f.core, f.clock.snapshot, NULL) && f.core.summary_retry &&
        f.core.summary_latest.total_ns == 61 * PTC_USAGE_MINUTE_NS, "persistent failure retains newer reliable usage");
    f.mem->fail_write_path_contains = NULL;
    expect(ptc_sysmodule_flush_summary(&f.core) && ptc_sysmodule_flush_summary(&f.core) &&
        !f.core.summary_dirty && counter.current_summary_writes == budget + 1, "summary retry writes only once");
    expect(read_usage_rows(&f, rows) == 1 && rows[0].direct_source && rows[0].latest_available &&
        rows[0].observed_at == f.clock.snapshot.unix_seconds &&
        rows[0].captured_at == f.clock.snapshot.unix_seconds &&
        rows[0].total_ns == 61 * PTC_USAGE_MINUTE_NS, "baseline retains actual 1952 sample and receipt");
    direct_sample(&f, 62 * PTC_USAGE_MINUTE_NS, 60);
    expect(usage_summary_tick(&f.core, f.clock.snapshot, NULL) && f.core.summary_dirty, "usage before midnight");
    ++f.clock.snapshot.day_index;
    direct_sample(&f, 0, 60);
    expect(usage_summary_tick(&f.core, f.clock.snapshot, NULL) && read_usage_rows(&f, rows) == 2 &&
        rows[0].total_ns == 62 * PTC_USAGE_MINUTE_NS && rows[1].total_ns == 0, "rollover archives latest pending total");
    free(f.mem);
}

static void test_sd_logical_enforce(void)
{
    Fixture f;
    SdLogicCounter counter;
    PtcRules rules;
    init_fixture(&f);
    expect(load_rules(&f.core, &rules), "load baseline school rules");
    rules.school.enabled = true;
    rules.school.week[ptc_weekday_from_day_index(f.clock.snapshot.day_index)] = (PtcSchoolDay){1, {{750, 810}}};
    expect(save_rules(&f.core, &rules), "seed baseline school rules");
    school_test_time(&f, 750);
    count_sd_begin(&counter, &f.mem->storage);
    expect(ptc_sysmodule_enforce_tick(&f.core) == 1 && f.pctl.apply_target_calls == 1 && f.pctl.status.blocked_today,
        "baseline enforce enters school restriction");
    expect(counter.recovery_begin_count == 1 && counter.recovery_clear_count == 1 &&
        !recovery_path_exists(&f.core) && counter.write_atomic_count > 1 && counter.bytes_written > 0,
        "baseline enforce saves recovery preimage and clears the transaction");
    print_sd_baseline("enforce_school_enter", &counter);
    free(f.mem);
}

static void test_sparse_recovery(void)
{
    Fixture f;
    SdLogicCounter counter;
    char text[1024];
    init_fixture(&f);
    PtcStorage *storage = &f.mem->storage;
    count_sd_begin(&counter, storage);
    expect(recovery_begin(&f.core, NULL, f.clock.snapshot) && counter.write_atomic_count == 6,
        "only config, credentials, rules, state, PCTL and meta need preimages");
    print_sd_baseline("recovery_four_files", &counter);
    expect(storage->vtable->read_text(storage, "app/recovery/active/meta.json", text, sizeof(text)) &&
        strstr(text, "\"ledger_existed\":false") && !storage->vtable->exists(storage, "app/recovery/active/ledger.before"),
        "absent ledger is recorded without writing an empty file");
    expect(storage->vtable->write_text_atomic(storage, "app/ledger/used_nonces.jsonl", "new") &&
        storage->vtable->write_text_atomic(storage, "app/recovery/active/auth.before", "") &&
        storage->vtable->write_text_atomic(storage, "app/auth.json", "new") &&
        recovery_rollback(&f.core) && !storage->vtable->exists(storage, "app/ledger/used_nonces.jsonl") &&
        !storage->vtable->exists(storage, "app/auth.json"),
        "rollback removes newly created files with or without legacy placeholders");
    expect(storage->vtable->write_text_atomic(storage, "app/ledger/used_nonces.jsonl", ""), "seed empty ledger");
    f.mem->fail_write_path_contains = "ledger.before";
    expect(!recovery_begin(&f.core, NULL, f.clock.snapshot) && !recovery_path_exists(&f.core),
        "failure to back up a present empty file stops the transaction");
    f.mem->fail_write_path_contains = NULL;
    expect(recovery_begin(&f.core, NULL, f.clock.snapshot) &&
        storage->vtable->write_text_atomic(storage, "app/ledger/used_nonces.jsonl", "new") &&
        recovery_rollback(&f.core) &&
        storage->vtable->read_text(storage, "app/ledger/used_nonces.jsonl", text, sizeof(text)) && !text[0],
        "an existing empty ledger is restored as an empty file");
    free(f.mem);
}

static void test_sd_logic_baseline(void)
{
    test_sd_logical_status();
    test_sd_logical_usage(true);
    test_sd_logical_usage(false);
    test_sd_logical_enforce();
    test_sparse_recovery();
}
