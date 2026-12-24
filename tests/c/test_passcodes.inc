static void seed_passcode_auth(PtcMemStorage *mem, const char *pin)
{
    uint8_t salt[16] = {
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
        0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x00
    };
    char salt_hex[33];
    char hash_hex[65];
    char json[512];
    check_true(ptc_hex_from_random(salt, sizeof(salt), salt_hex, sizeof(salt_hex)),
        "passcode test salt hex");
    check_true(ptc_remote_compute_pin_hash(pin, salt, hash_hex),
        "passcode test pin hash");
    snprintf(json, sizeof(json),
        "{\"version\":1,\"pin_salt\":\"%s\",\"pin_hash\":\"%s\",\"failed_attempts\":0,\"cooldown_until\":0,\"updated_at\":1783526400}\n",
        salt_hex, hash_hex);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, "app/auth.json", json),
        "seed passcode auth.json");
}

static void submit_and_process(PtcSysmodule *sysmodule, PtcMemStorage *mem,
                               const char *request_id, const char *json, char *result, size_t result_size)
{
    char pending_path[160];
    char result_path[160];
    snprintf(pending_path, sizeof(pending_path), "app/inbox/pending/%s.json", request_id);
    snprintf(result_path, sizeof(result_path), "app/results/%s.json", request_id);
    check_true(mem->storage.vtable->write_text_atomic(&mem->storage, pending_path, json),
        "write pending request");
    (void)ptc_sysmodule_process_all(sysmodule);
    result[0] = '\0';
    check_true(mem->storage.vtable->read_text(&mem->storage, result_path, result, result_size),
        "read result json");
}

static void test_daily_passcodes(void)
{
    PtcMemStorage mem;
    PtcPctlStub pctl;
    PtcFakeTime fake_time;
    PtcSysmodule sysmodule;
    PtcDailyPasscodeStore store;
    char req[640];
    char res[8192];
    char v2_code[PTC_TOKEN_V2_TEXT_SIZE];
    char text[4096];
    uint8_t tier = 0;

    /* 1. Pure C validation & JSON round-trip */
    check_true(ptc_passcode_code_valid("12345678"), "8 digits valid");
    check_true(ptc_passcode_code_valid("00000000"), "8 leading zeros valid");
    check_true(!ptc_passcode_code_valid("1234567"), "7 digits rejected");
    check_true(!ptc_passcode_code_valid("123456789"), "9 digits rejected");
    check_true(!ptc_passcode_code_valid("1234567a"), "non-digit rejected");
    check_true(ptc_passcode_label_valid("大宝"), "utf8 label valid");
    check_true(!ptc_passcode_label_valid("bad\"quote"), "quote in label rejected");
    check_true(!ptc_passcode_label_valid("bad\\slash"), "backslash in label rejected");
    check_true(!ptc_passcode_label_valid("1234567890123456789012345"), "25-byte label rejected");

    ptc_passcode_store_init(&store);
    store.next_id = 2u;
    store.count = 1u;
    store.items[0].id = 1u;
    snprintf(store.items[0].label, sizeof(store.items[0].label), "大宝");
    snprintf(store.items[0].code, sizeof(store.items[0].code), "11223344");
    store.items[0].minutes = 30u;
    store.items[0].enabled = true;
    store.items[0].start_day_index = 2380u;
    store.items[0].end_day_index = 0u;
    store.items[0].created_at = 1783526400;
    check_true(ptc_passcode_store_format(&store, text, sizeof(text)), "format passcode store");
    {
        PtcDailyPasscodeStore parsed;
        check_true(ptc_passcode_store_parse(text, &parsed), "parse passcode store");
        check_int((long)parsed.count, 1, "parsed count");
        check_int((long)parsed.next_id, 2, "parsed next_id");
        check_true(strcmp(parsed.items[0].code, "11223344") == 0, "parsed code");
    }

    /* 2. Support export defense-in-depth */
    check_true(!ptc_support_export_text_safe("passcodes.json"), "support export rejects passcodes.json");
    check_true(!ptc_support_export_text_safe("\"used_passcodes\""), "support export rejects used_passcodes");

    /* 3. Sysmodule end-to-end: multi-kid relay, cooldown isolation, rollback, expiry */
    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 1;
    pctl.played_minutes_today = 1;
    pctl.status.limited_today = true;
    pctl.status.unrestricted_today = false;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 0;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 1;
    pctl.status.play_timer_enabled = true;
    pctl.status.restricted_now = true;
    ptc_fake_time_init(&fake_time, 1783526401, 2380, 720);
    ptc_sysmodule_init(&sysmodule, "app", &mem.storage, &pctl.pctl, &fake_time.provider);
    seed_release_setup(&mem);
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/setup.json",
        "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
        "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"), "seed active setup");
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/rules.json",
        "{\"version\":2,\"week\":[{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1},"
        "{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1},"
        "{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1}],\"today_override_present\":false}"),
        "seed 1-min rules");
    seed_passcode_auth(&mem, "12345678");

    /* Reject passcode equal to parent PIN (215) */
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-pin\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783526401,"
        "\"payload\":{\"id\":0,\"label\":\"PIN\",\"code\":\"12345678\",\"minutes\":30,\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":0}}");
    submit_and_process(&sysmodule, &mem, "pc-pin", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":215") != NULL, "reject passcode matching parent PIN");

    /* Create Kid A (11223344, +30m, no expiry) and Kid B (55667788, +30m, 2 days) */
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-add-a\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783526401,"
        "\"payload\":{\"id\":0,\"label\":\"大宝\",\"code\":\"11223344\",\"minutes\":30,\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":0}}");
    submit_and_process(&sysmodule, &mem, "pc-add-a", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "create passcode A");

    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-dup\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783526401,"
        "\"payload\":{\"id\":0,\"label\":\"Dup\",\"code\":\"11223344\",\"minutes\":15,\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":0}}");
    submit_and_process(&sysmodule, &mem, "pc-dup", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":213") != NULL, "reject duplicate passcode code");

    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-add-b\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783526401,"
        "\"payload\":{\"id\":0,\"label\":\"二宝\",\"code\":\"55667788\",\"minutes\":30,\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":2380}}");
    submit_and_process(&sysmodule, &mem, "pc-add-b", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "create passcode B");

    /* Preview Kid A passcode: non-consuming and identifies source=passcode + label */
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-prev-a\",\"type\":\"preview_offline_code\",\"created_at\":1783526401,"
        "\"payload\":{\"code\":\"11223344\"}}");
    submit_and_process(&sysmodule, &mem, "pc-prev-a", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL &&
               strstr(res, "\"source\":\"passcode\"") != NULL &&
               strstr(res, "\"passcode_label\":\"大宝\"") != NULL,
        "preview returns source=passcode and label");
    check_true(strstr(res, "11223344") == NULL, "preview never leaks passcode digits");

    /* Redeem Kid A passcode (+30m) */
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-red-a\",\"type\":\"offline_code\",\"created_at\":1783526401,"
        "\"payload\":{\"code\":\"11223344\"}}");
    submit_and_process(&sysmodule, &mem, "pc-red-a", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "redeem passcode A succeeds");
    check_int(pctl.configured_minutes, 31, "passcode A adds 30 minutes onto 1m base");

    /* Re-using Kid A same day returns 209 without increasing cooldown failure count */
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-red-a2\",\"type\":\"offline_code\",\"created_at\":1783526402,"
        "\"payload\":{\"code\":\"11223344\"}}");
    submit_and_process(&sysmodule, &mem, "pc-red-a2", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":209") != NULL, "reuse same day returns 209");
    {
        PtcRuntimeState st;
        check_true(load_state(&sysmodule, &st), "load state after 209");
        check_int((long)st.v2_failed_attempts, 0, "209 does not increment v2_failed_attempts");
    }

    /* Kid B relays immediately after Kid A finishes */
    pctl.played_minutes_today = 31;
    pctl.status.remaining_minutes = 0;
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-red-b\",\"type\":\"offline_code\",\"created_at\":1783526403,"
        "\"payload\":{\"code\":\"55667788\"}}");
    submit_and_process(&sysmodule, &mem, "pc-red-b", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "redeem passcode B succeeds");
    check_int(pctl.configured_minutes, 61, "passcode B stacks 30 minutes after Kid A");

    /* Disable Kid A under disable.flag is still allowed (emergency revoke) */
    check_true(mem.storage.vtable->write_text_atomic(&mem.storage, "app/flags/disable.flag", "test\n"),
        "set disable flag");
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-dis-a\",\"type\":\"set_daily_passcode_enabled\",\"created_at\":1783526404,"
        "\"payload\":{\"id\":1,\"enabled\":false}}");
    submit_and_process(&sysmodule, &mem, "pc-dis-a", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "emergency disable allowed under disable.flag");
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-en-a\",\"type\":\"set_daily_passcode_enabled\",\"created_at\":1783526404,"
        "\"payload\":{\"id\":1,\"enabled\":true}}");
    submit_and_process(&sysmodule, &mem, "pc-en-a", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":300") != NULL, "re-enable blocked under disable.flag");
    (void)mem.storage.vtable->remove_path(&mem.storage, "app/flags/disable.flag");

    /* Advance to next day: disabled A returns 210, expired B returns 211 (neither adds cooldown) */
    ptc_fake_time_init(&fake_time, 1783612801, 2381, 720);
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-dis-chk\",\"type\":\"offline_code\",\"created_at\":1783612801,"
        "\"payload\":{\"code\":\"11223344\"}}");
    submit_and_process(&sysmodule, &mem, "pc-dis-chk", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":210") != NULL, "disabled passcode returns 210");
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-exp-chk\",\"type\":\"offline_code\",\"created_at\":1783612801,"
        "\"payload\":{\"code\":\"55667788\"}}");
    submit_and_process(&sysmodule, &mem, "pc-exp-chk", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":211") != NULL, "expired passcode returns 211");
    {
        PtcRuntimeState st;
        check_true(load_state(&sysmodule, &st), "load state after 210/211");
        check_int((long)st.v2_failed_attempts, 0, "210/211 do not increment v2_failed_attempts");
    }

    /* Re-enable A on next day: available again! */
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-re-en\",\"type\":\"set_daily_passcode_enabled\",\"created_at\":1783612802,"
        "\"payload\":{\"id\":1,\"enabled\":true}}");
    submit_and_process(&sysmodule, &mem, "pc-re-en", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "re-enable passcode A");

    /* Token v2 continues to work alongside passcodes */
    check_int(ptc_token_v2_tier_for_minutes(15, &tier), PTC_ERR_OK, "v2 tier for 15");
    check_int(ptc_token_v2_encode(tier, 77, "kid-switch",
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", 2381, v2_code),
        PTC_ERR_OK, "encode v2 token");
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-v2-ok\",\"type\":\"preview_offline_code\",\"created_at\":1783612803,"
        "\"payload\":{\"code\":\"%s\"}}", v2_code);
    submit_and_process(&sysmodule, &mem, "pc-v2-ok", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL &&
               strstr(res, "\"source\":\"offline_token\"") != NULL,
        "token v2 fallback works alongside passcodes");

    /* Write failure does not consume passcode A on day 2381 */
    pctl.write_error = PTC_ERR_PCTL_WRITE_FAILED;
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-fail-a\",\"type\":\"offline_code\",\"created_at\":1783612804,"
        "\"payload\":{\"code\":\"11223344\"}}");
    submit_and_process(&sysmodule, &mem, "pc-fail-a", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"error\"") != NULL, "PCTL write failure errors");
    pctl.write_error = PTC_ERR_OK;
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-retry-a\",\"type\":\"offline_code\",\"created_at\":1783612805,"
        "\"payload\":{\"code\":\"11223344\"}}");
    submit_and_process(&sysmodule, &mem, "pc-retry-a", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "passcode A still usable after PCTL rollback");

    /* Redemption history records token_version=3 + label without leaking digits */
    check_true(mem.storage.vtable->read_text(&mem.storage, "app/ledger/redemption-history.jsonl", text, sizeof(text)),
        "read redemption history");
    check_true(strstr(text, "\"token_version\":3") != NULL &&
               strstr(text, "\"passcode_label\":\"大宝\"") != NULL &&
               strstr(text, "11223344") == NULL,
        "redemption history stores label and never digits");

    /* Limit of 8 passcodes (212) */
    for (int i = 3; i <= 8; ++i) {
        char idbuf[32];
        snprintf(idbuf, sizeof(idbuf), "pc-lim-%d", i);
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"%s\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783612806,"
            "\"payload\":{\"id\":0,\"label\":\"K%d\",\"code\":\"9000000%d\",\"minutes\":10,\"enabled\":true,\"start_day_index\":2381,\"end_day_index\":0}}",
            idbuf, i, i);
        submit_and_process(&sysmodule, &mem, idbuf, req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "create passcode up to limit 8");
    }
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-lim-9\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783612806,"
        "\"payload\":{\"id\":0,\"label\":\"K9\",\"code\":\"90000009\",\"minutes\":10,\"enabled\":true,\"start_day_index\":2381,\"end_day_index\":0}}");
    submit_and_process(&sysmodule, &mem, "pc-lim-9", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":212") != NULL, "9th passcode rejected with 212");

    /* Delete passcode B (id=2), then deleting again returns 214 */
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-del-b\",\"type\":\"delete_daily_passcode\",\"created_at\":1783612807,"
        "\"payload\":{\"id\":2}}");
    submit_and_process(&sysmodule, &mem, "pc-del-b", req, res, sizeof(res));
    check_true(strstr(res, "\"status\":\"ok\"") != NULL, "delete passcode B");
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-del-b2\",\"type\":\"delete_daily_passcode\",\"created_at\":1783612807,"
        "\"payload\":{\"id\":2}}");
    submit_and_process(&sysmodule, &mem, "pc-del-b2", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":214") != NULL, "delete missing passcode returns 214");

    /* 5 invalid codes trigger cooldown 208 */
    for (int i = 0; i < 5; ++i) {
        char idbuf[32];
        snprintf(idbuf, sizeof(idbuf), "pc-bad-%d", i);
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"%s\",\"type\":\"preview_offline_code\",\"created_at\":1783612808,"
            "\"payload\":{\"code\":\"7777777%d\"}}", idbuf, i);
        submit_and_process(&sysmodule, &mem, idbuf, req, res, sizeof(res));
    }
    snprintf(req, sizeof(req),
        "{\"version\":1,\"request_id\":\"pc-cool\",\"type\":\"preview_offline_code\",\"created_at\":1783612809,"
        "\"payload\":{\"code\":\"11223344\"}}");
    submit_and_process(&sysmodule, &mem, "pc-cool", req, res, sizeof(res));
    check_true(strstr(res, "\"code\":208") != NULL, "5 invalid codes trigger 208 cooldown");

    /* 4. Phase 2 enhanced recurring passcodes: periods, max_uses, day_filter (216), compaction, legacy JSON & log_activity */
    {
        PtcMemStorage emem;
        PtcPctlStub epctl;
        PtcFakeTime etime;
        PtcSysmodule esys;
        PtcDailyPasscodeStore legacy;
        char hist[8192];
        char ledger_text[4096];
        /* Day 2380 = 2026-07-08? Check weekday helper directly so test is calendar-accurate */
        uint16_t base_day = 2380u;
        uint8_t base_wd = ptc_weekday_from_day_index(base_day);
        /* Find a Monday */
        uint16_t mon_day = (uint16_t)(base_day + (uint16_t)((8u - base_wd) % 7u));
        uint16_t sun_day = (uint16_t)(mon_day + 6u);
        uint16_t next_mon = (uint16_t)(mon_day + 7u);
        /* Confirm weekday/weekend day indices */
        check_int((long)ptc_weekday_from_day_index(mon_day), 1, "mon_day is Monday");
        check_int((long)ptc_weekday_from_day_index(sun_day), 0, "sun_day is Sunday");

        /* Legacy v1 JSON without period/interval_days/max_uses/day_filter loads with safe defaults */
        check_true(ptc_passcode_store_parse(
            "{\"version\":1,\"next_id\":2,\"items\":[{\"id\":1,\"label\":\"Legacy\",\"code\":\"12121212\","
            "\"minutes\":15,\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":0,\"created_at\":1}]}",
            &legacy), "parse legacy v1 passcode store");
        check_int((long)legacy.items[0].period_kind, PTC_PASSCODE_PERIOD_DAILY, "legacy default period=daily");
        check_int((long)legacy.items[0].interval_days, 1, "legacy default interval_days=1");
        check_int((long)legacy.items[0].max_uses, 1, "legacy default max_uses=1");
        check_int((long)legacy.items[0].day_filter, PTC_PASSCODE_DAYS_ANY, "legacy default day_filter=any");

        /* Pure helper checks for period windows and day filters */
        {
            PtcDailyPasscode pc;
            ptc_passcode_init_defaults(&pc);
            pc.start_day_index = mon_day;
            pc.period_kind = PTC_PASSCODE_PERIOD_WEEKLY;
            check_true(ptc_passcode_same_period(&pc, mon_day, sun_day), "weekly same Mon..Sun");
            check_true(!ptc_passcode_same_period(&pc, sun_day, next_mon), "weekly resets on next Monday");

            pc.period_kind = PTC_PASSCODE_PERIOD_INTERVAL;
            pc.interval_days = 3u;
            check_true(ptc_passcode_same_period(&pc, mon_day, (uint16_t)(mon_day + 2u)), "interval(3) same bucket");
            check_true(!ptc_passcode_same_period(&pc, mon_day, (uint16_t)(mon_day + 3u)), "interval(3) resets at +3");

            pc.period_kind = PTC_PASSCODE_PERIOD_TOTAL;
            check_true(ptc_passcode_same_period(&pc, mon_day, (uint16_t)(mon_day + 400u)), "total never resets");

            pc.period_kind = PTC_PASSCODE_PERIOD_MONTHLY;
            {
                uint16_t y1, y2, jan_end = 0, feb_start = 0;
                uint8_t m1, d1, m2, d2;
                for (uint16_t d = mon_day; d < (uint16_t)(mon_day + 40u); ++d) {
                    if (ptc_date_from_day_index(d, &y1, &m1, &d1) &&
                        ptc_date_from_day_index((uint16_t)(d + 1u), &y2, &m2, &d2) &&
                        m1 != m2) {
                        jan_end = d;
                        feb_start = (uint16_t)(d + 1u);
                        break;
                    }
                }
                check_true(jan_end > 0 && ptc_passcode_same_period(&pc, (uint16_t)(jan_end - 1u), jan_end),
                    "monthly same within month");
                check_true(feb_start > 0 && !ptc_passcode_same_period(&pc, jan_end, feb_start),
                    "monthly resets across month boundary");
            }

            pc.day_filter = PTC_PASSCODE_DAYS_WEEKDAY;
            check_true(ptc_passcode_matches_day_filter(&pc, mon_day), "weekday allows Monday");
            check_true(!ptc_passcode_matches_day_filter(&pc, sun_day), "weekday rejects Sunday");
            pc.day_filter = PTC_PASSCODE_DAYS_WEEKEND;
            check_true(ptc_passcode_matches_day_filter(&pc, sun_day), "weekend allows Sunday");
            check_true(!ptc_passcode_matches_day_filter(&pc, mon_day), "weekend rejects Monday");
        }

        /* Sysmodule end-to-end for multi-use weekly, weekend filter (216), compaction, activity labels & log_activity */
        ptc_mem_storage_init(&emem);
        ptc_pctl_stub_init(&epctl);
        epctl.model_elapsed_time = true;
        epctl.configured_minutes = 1;
        epctl.played_minutes_today = 1;
        epctl.status.limited_today = true;
        epctl.status.unrestricted_today = false;
        epctl.status.remaining_available = true;
        epctl.status.remaining_minutes = 0;
        epctl.status.configured_minutes_available = true;
        epctl.status.configured_minutes = 1;
        epctl.status.play_timer_enabled = true;
        epctl.status.restricted_now = true;
        ptc_fake_time_init(&etime, 1783526401, mon_day, 720);
        ptc_sysmodule_init(&esys, "app", &emem.storage, &epctl.pctl, &etime.provider);
        seed_release_setup(&emem);
        check_true(emem.storage.vtable->write_text_atomic(&emem.storage, "app/setup.json",
            "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\",\"restriction_cleared\":true,"
            "\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}"), "seed active setup e2e");
        check_true(emem.storage.vtable->write_text_atomic(&emem.storage, "app/rules.json",
            "{\"version\":2,\"week\":[{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1},"
            "{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1},"
            "{\"mode\":\"limit\",\"minutes\":1},{\"mode\":\"limit\",\"minutes\":1}],\"today_override_present\":false}"),
            "seed 1-min rules e2e");
        seed_passcode_auth(&emem, "99887766");

        /* Weekly 2-use card (id=1, label=WeekCard) */
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-wk\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783526401,"
            "\"payload\":{\"id\":0,\"label\":\"WeekCard\",\"code\":\"33445566\",\"minutes\":10,\"enabled\":true,"
            "\"start_day_index\":%u,\"end_day_index\":0,\"period\":\"weekly\",\"interval_days\":1,\"max_uses\":2,\"day_filter\":\"any\"}}",
            (unsigned)mon_day);
        submit_and_process(&esys, &emem, "epc-wk", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "create weekly 2-use passcode");

        /* Weekend-only total card (id=2, label=WkndCard) */
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-we\",\"type\":\"upsert_daily_passcode\",\"created_at\":1783526401,"
            "\"payload\":{\"id\":0,\"label\":\"WkndCard\",\"code\":\"44556677\",\"minutes\":15,\"enabled\":true,"
            "\"start_day_index\":%u,\"end_day_index\":0,\"period\":\"total\",\"interval_days\":1,\"max_uses\":2,\"day_filter\":\"weekend\"}}",
            (unsigned)mon_day);
        submit_and_process(&esys, &emem, "epc-we", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "create weekend total passcode");

        /* On Monday, weekend-only passcode returns 216 without consuming a use or triggering cooldown */
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-we-mon\",\"type\":\"offline_code\",\"created_at\":1783526402,"
            "\"payload\":{\"code\":\"44556677\"}}");
        submit_and_process(&esys, &emem, "epc-we-mon", req, res, sizeof(res));
        check_true(strstr(res, "\"code\":216") != NULL, "weekend passcode rejected with 216 on Monday");

        /* Weekly 2-use card: preview reports used=0/max=2, redeem twice same day succeeds, 3rd returns 209 */
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-wk-p0\",\"type\":\"preview_offline_code\",\"created_at\":1783526403,"
            "\"payload\":{\"code\":\"33445566\"}}");
        submit_and_process(&esys, &emem, "epc-wk-p0", req, res, sizeof(res));
        check_true(strstr(res, "\"passcode_used_count\":0") != NULL &&
                   strstr(res, "\"passcode_max_uses\":2") != NULL, "preview reports 0/2 uses");

        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-wk-u1\",\"type\":\"offline_code\",\"created_at\":1783526404,"
            "\"payload\":{\"code\":\"33445566\"}}");
        submit_and_process(&esys, &emem, "epc-wk-u1", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "weekly 1st use ok");

        epctl.played_minutes_today = epctl.configured_minutes;
        epctl.status.remaining_minutes = 0;
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-wk-u2\",\"type\":\"offline_code\",\"created_at\":1783526405,"
            "\"payload\":{\"code\":\"33445566\"}}");
        submit_and_process(&esys, &emem, "epc-wk-u2", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "weekly 2nd use ok same day (no folding loss)");

        /* Ensure both ledger lines survived compaction */
        check_true(emem.storage.vtable->read_text(&emem.storage, "app/ledger/used_passcodes.jsonl",
            ledger_text, sizeof(ledger_text)), "read passcode ledger");
        {
            const char *p1 = strstr(ledger_text, "\"passcode_id\":1");
            const char *p2 = p1 ? strstr(p1 + 1, "\"passcode_id\":1") : NULL;
            check_true(p1 != NULL && p2 != NULL, "ledger retains both uses within period window");
        }

        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-wk-u3\",\"type\":\"offline_code\",\"created_at\":1783526406,"
            "\"payload\":{\"code\":\"33445566\"}}");
        submit_and_process(&esys, &emem, "epc-wk-u3", req, res, sizeof(res));
        check_true(strstr(res, "\"code\":209") != NULL, "weekly 3rd use blocked with 209");

        /* Advance to Sunday: weekly still exhausted (209), weekend-only now allowed */
        ptc_fake_time_init(&etime, 1783526401 + 6 * 86400, sun_day, 720);
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-wk-sun\",\"type\":\"offline_code\",\"created_at\":%lld,"
            "\"payload\":{\"code\":\"33445566\"}}", (long long)(1783526401 + 6 * 86400));
        submit_and_process(&esys, &emem, "epc-wk-sun", req, res, sizeof(res));
        check_true(strstr(res, "\"code\":209") != NULL, "weekly stays exhausted on Sunday");

        epctl.played_minutes_today = epctl.configured_minutes;
        epctl.status.remaining_minutes = 0;
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-we-sun\",\"type\":\"offline_code\",\"created_at\":%lld,"
            "\"payload\":{\"code\":\"44556677\"}}", (long long)(1783526401 + 6 * 86400));
        submit_and_process(&esys, &emem, "epc-we-sun", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "weekend passcode succeeds on Sunday");

        /* Advance to next Monday: weekly resets! */
        ptc_fake_time_init(&etime, 1783526401 + 7 * 86400, next_mon, 720);
        epctl.played_minutes_today = epctl.configured_minutes;
        epctl.status.remaining_minutes = 0;
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-wk-nmon\",\"type\":\"offline_code\",\"created_at\":%lld,"
            "\"payload\":{\"code\":\"33445566\"}}", (long long)(1783526401 + 7 * 86400));
        submit_and_process(&esys, &emem, "epc-wk-nmon", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "weekly passcode resets on next Monday");

        /* Fine-grained activity records: edit/disable/enable/delete with label and zero digit leaks */
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-upd\",\"type\":\"upsert_daily_passcode\",\"created_at\":%lld,"
            "\"payload\":{\"id\":1,\"label\":\"WeekNew\",\"code\":\"33445566\",\"minutes\":12,\"enabled\":true,"
            "\"start_day_index\":%u,\"end_day_index\":0,\"period\":\"weekly\",\"interval_days\":1,\"max_uses\":3,\"day_filter\":\"any\"}}",
            (long long)(1783526402 + 7 * 86400), (unsigned)mon_day);
        submit_and_process(&esys, &emem, "epc-upd", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "update passcode records passcode_update");

        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-dis\",\"type\":\"set_daily_passcode_enabled\",\"created_at\":%lld,\"payload\":{\"id\":1,\"enabled\":false}}",
            (long long)(1783526403 + 7 * 86400));
        submit_and_process(&esys, &emem, "epc-dis", req, res, sizeof(res));
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-en\",\"type\":\"set_daily_passcode_enabled\",\"created_at\":%lld,\"payload\":{\"id\":1,\"enabled\":true}}",
            (long long)(1783526404 + 7 * 86400));
        submit_and_process(&esys, &emem, "epc-en", req, res, sizeof(res));
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-del\",\"type\":\"delete_daily_passcode\",\"created_at\":%lld,\"payload\":{\"id\":2}}",
            (long long)(1783526405 + 7 * 86400));
        submit_and_process(&esys, &emem, "epc-del", req, res, sizeof(res));

        /* log_activity: normal, allowed under disable.flag, rejects invalid action, rejects remote_auth */
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-log-ok\",\"type\":\"log_activity\",\"created_at\":%lld,"
            "\"payload\":{\"action\":\"grant_local_issue\",\"minutes\":30,\"label\":\"2026-07-15\"}}",
            (long long)(1783526406 + 7 * 86400));
        submit_and_process(&esys, &emem, "epc-log-ok", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "log_activity accepts grant_local_issue");

        check_true(emem.storage.vtable->write_text_atomic(&emem.storage, "app/flags/disable.flag", "test\n"),
            "set disable.flag for log_activity");
        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-log-dis\",\"type\":\"log_activity\",\"created_at\":%lld,"
            "\"payload\":{\"action\":\"grant_device_update\",\"minutes\":0,\"label\":\"kid-switch\"}}",
            (long long)(1783526407 + 7 * 86400));
        submit_and_process(&esys, &emem, "epc-log-dis", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"ok\"") != NULL, "log_activity allowed under disable.flag");
        (void)emem.storage.vtable->remove_path(&emem.storage, "app/flags/disable.flag");

        snprintf(req, sizeof(req),
            "{\"version\":1,\"request_id\":\"epc-log-bad\",\"type\":\"log_activity\",\"created_at\":%lld,"
            "\"payload\":{\"action\":\"offline_grant\",\"minutes\":30,\"label\":\"spoof\"}}",
            (long long)(1783526408 + 7 * 86400));
        submit_and_process(&esys, &emem, "epc-log-bad", req, res, sizeof(res));
        check_true(strstr(res, "\"status\":\"error\"") != NULL, "log_activity rejects non-audit action");

        check_true(!ptc_remote_request_allowed_lan_v1(PTC_REQUEST_LOG_ACTIVITY),
            "log_activity is denied on LAN v1 remote_auth boundary");

        check_true(emem.storage.vtable->read_text(&emem.storage, "app/activity/history.jsonl", hist, sizeof(hist)),
            "read activity history jsonl");
        check_true(strstr(hist, "\"action\":\"passcode_create\"") != NULL &&
                   strstr(hist, "\"action\":\"passcode_update\"") != NULL &&
                   strstr(hist, "\"action\":\"passcode_enable\"") != NULL &&
                   strstr(hist, "\"action\":\"passcode_disable\"") != NULL &&
                   strstr(hist, "\"action\":\"passcode_delete\"") != NULL &&
                   strstr(hist, "\"action\":\"passcode_redeem\"") != NULL &&
                   strstr(hist, "\"action\":\"grant_local_issue\"") != NULL &&
                   strstr(hist, "\"action\":\"grant_device_update\"") != NULL &&
                   strstr(hist, "\"label\":\"WeekCard\"") != NULL &&
                   strstr(hist, "\"label\":\"WeekNew\"") != NULL &&
                   strstr(hist, "\"label\":\"2026-07-15\"") != NULL &&
                   strstr(hist, "33445566") == NULL &&
                   strstr(hist, "44556677") == NULL,
            "activity history records fine-grained actions and labels without leaking passcode digits");
    }
}
