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
}
