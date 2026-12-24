#include "nro_app_internal.h"
#include "offline_html_data.h"

static bool read_pairing_values(UiState *ui, char *device_id, size_t device_size, char *secret, size_t secret_size)
{
    char config_text[4096];
    char credentials_text[512];
    cJSON *config;
    cJSON *credentials;
    const char *device;
    const char *grant_secret;
    if (!ui->client.storage->vtable->read_text(ui->client.storage, CONFIG_PATH, config_text, sizeof(config_text)) ||
        !ui->client.storage->vtable->read_text(ui->client.storage, CREDENTIALS_PATH, credentials_text, sizeof(credentials_text))) {
        return false;
    }
    config = cJSON_Parse(config_text);
    credentials = cJSON_Parse(credentials_text);
    device = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(config, "device_id"));
    grant_secret = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(credentials, "grant_secret"));
    if (!device || !grant_secret) {
        cJSON_Delete(config);
        cJSON_Delete(credentials);
        return false;
    }
    if (device_id && device_size) snprintf(device_id, device_size, "%s", device);
    if (secret && secret_size) snprintf(secret, secret_size, "%s", grant_secret);
    cJSON_Delete(config);
    cJSON_Delete(credentials);
    return true;
}
static bool read_pairing_config(UiState *ui, char *base_url, size_t base_size, uint16_t *max_add_minutes)
{
    char text[4096];
    cJSON *root;
    const cJSON *base;
    const cJSON *maximum;
    if (!ui || !base_url || base_size == 0U || !max_add_minutes ||
        !ui->client.storage->vtable->read_text(ui->client.storage, CONFIG_PATH, text, sizeof(text))) return false;
    root = cJSON_Parse(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    base = cJSON_GetObjectItemCaseSensitive(root, "pairing_base_url");
    maximum = cJSON_GetObjectItemCaseSensitive(root, "max_add_minutes");
    snprintf(base_url, base_size, "%s",
             cJSON_IsString(base) && base->valuestring && ptc_pairing_base_url_valid(base->valuestring)
                 ? base->valuestring : PTC_PAIRING_BASE_URL);
    *max_add_minutes = cJSON_IsNumber(maximum) && maximum->valueint >= 1
        ? (uint16_t)maximum->valueint : PTC_TOKEN_V2_MAX_MINUTES;
    if (*max_add_minutes > PTC_TOKEN_V2_MAX_MINUTES) *max_add_minutes = PTC_TOKEN_V2_MAX_MINUTES;
    cJSON_Delete(root);
    return true;
}
static bool save_pairing_base_url(UiState *ui, const char *base_url)
{
    char text[4096];
    cJSON *root;
    char *rendered;
    bool ok;
    if (!ptc_pairing_base_url_valid(base_url) ||
        !ui->client.storage->vtable->read_text(ui->client.storage, CONFIG_PATH, text, sizeof(text))) return false;
    root = cJSON_Parse(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    cJSON_DeleteItemFromObject(root, "pairing_base_url");
    cJSON_AddStringToObject(root, "pairing_base_url", base_url);
    rendered = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    ok = rendered && ui->client.storage->vtable->write_text_atomic(ui->client.storage, CONFIG_PATH, rendered);
    free(rendered);
    return ok;
}
static uint16_t legal_grant_minutes(uint16_t requested, uint16_t maximum)
{
    uint8_t tier;
    if (maximum > PTC_TOKEN_V2_MAX_MINUTES) maximum = PTC_TOKEN_V2_MAX_MINUTES;
    if (requested > maximum) requested = maximum;
    while (requested > 1U && ptc_token_v2_tier_for_minutes(requested, &tier) != PTC_ERR_OK) --requested;
    return requested > 0U ? requested : 1U;
}
static void load_consumed_nonces(uint16_t day_index, bool used[PTC_TOKEN_V2_MAX_NONCE + 1U])
{
    FILE *file = fopen(LEDGER_PATH, "r");
    char line[256];
    if (!file) return;
    while (fgets(line, sizeof(line), file)) {
        unsigned int day;
        unsigned int nonce;
        if (sscanf(line, "{\"day_index\":%u,\"nonce\":%u,\"token_version\":2", &day, &nonce) == 2 &&
            day == day_index && nonce <= PTC_TOKEN_V2_MAX_NONCE) used[nonce] = true;
    }
    fclose(file);
}
static bool load_issued_nonces_map(UiState *ui, uint16_t target_day, uint16_t today,
                                   bool issued[PTC_TOKEN_V2_MAX_NONCE + 1U], cJSON **map_out)
{
    char text[16384];
    cJSON *root;
    cJSON *days;
    const cJSON *version;
    if (map_out) *map_out = NULL;
    if (!ui->client.storage->vtable->exists(ui->client.storage, ISSUED_NONCES_PATH)) {
        if (map_out) *map_out = cJSON_CreateObject();
        return true;
    }
    if (!ui->client.storage->vtable->read_text(ui->client.storage, ISSUED_NONCES_PATH, text, sizeof(text))) {
        return false;
    }
    root = cJSON_Parse(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    version = cJSON_GetObjectItemCaseSensitive(root, "version");
    days = cJSON_GetObjectItemCaseSensitive(root, "days");
    if (cJSON_IsNumber(version) && version->valueint == 2 && cJSON_IsObject(days)) {
        char day_key[16];
        const cJSON *arr;
        cJSON *clean = cJSON_CreateObject();
        cJSON *entry = NULL;
        cJSON_ArrayForEach(entry, days) {
            if (!entry->string || !cJSON_IsArray(entry)) continue;
            unsigned long d = strtoul(entry->string, NULL, 10);
            if (d < today || d > UINT16_MAX) continue;
            if (cJSON_GetArraySize(clean) < 16) {
                cJSON_AddItemToObject(clean, entry->string, cJSON_Duplicate(entry, true));
            }
        }
        snprintf(day_key, sizeof(day_key), "%u", (unsigned int)target_day);
        arr = cJSON_GetObjectItemCaseSensitive(clean, day_key);
        if (cJSON_IsArray(arr)) {
            const cJSON *item;
            cJSON_ArrayForEach(item, arr) {
                if (cJSON_IsNumber(item) && item->valueint >= 0 &&
                    (unsigned int)item->valueint <= PTC_TOKEN_V2_MAX_NONCE) {
                    issued[item->valueint] = true;
                }
            }
        }
        cJSON_Delete(root);
        if (map_out) *map_out = clean;
        else cJSON_Delete(clean);
        return true;
    }
    /* Backward compatibility: read legacy v1 single-day format. */
    {
        const cJSON *stored_day = cJSON_GetObjectItemCaseSensitive(root, "day_index");
        const cJSON *nonces = cJSON_GetObjectItemCaseSensitive(root, "nonces");
        cJSON *clean = cJSON_CreateObject();
        if (!cJSON_IsNumber(stored_day) || !cJSON_IsArray(nonces)) {
            cJSON_Delete(clean);
            cJSON_Delete(root);
            return false;
        }
        if (stored_day->valueint >= today && stored_day->valueint <= UINT16_MAX) {
            char old_key[16];
            snprintf(old_key, sizeof(old_key), "%d", stored_day->valueint);
            cJSON_AddItemToObject(clean, old_key, cJSON_Duplicate(nonces, true));
        }
        if (stored_day->valueint == target_day) {
            const cJSON *item;
            cJSON_ArrayForEach(item, nonces) {
                if (cJSON_IsNumber(item) && item->valueint >= 0 &&
                    (unsigned int)item->valueint <= PTC_TOKEN_V2_MAX_NONCE) {
                    issued[item->valueint] = true;
                }
            }
        }
        cJSON_Delete(root);
        if (map_out) *map_out = clean;
        else cJSON_Delete(clean);
        return true;
    }
}

static bool save_issued_nonces_map(UiState *ui, uint16_t target_day,
                                   const bool issued[PTC_TOKEN_V2_MAX_NONCE + 1U], cJSON *days_map)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *days = days_map ? days_map : cJSON_CreateObject();
    cJSON *nonces = cJSON_CreateArray();
    char day_key[16];
    char *rendered;
    bool ok;
    unsigned int nonce;
    if (!root || !days || !nonces) {
        cJSON_Delete(root);
        if (!days_map) cJSON_Delete(days);
        cJSON_Delete(nonces);
        return false;
    }
    for (nonce = 0; nonce <= PTC_TOKEN_V2_MAX_NONCE; ++nonce) {
        if (issued[nonce]) cJSON_AddItemToArray(nonces, cJSON_CreateNumber(nonce));
    }
    snprintf(day_key, sizeof(day_key), "%u", (unsigned int)target_day);
    cJSON_DeleteItemFromObject(days, day_key);
    cJSON_AddItemToObject(days, day_key, nonces);
    cJSON_AddNumberToObject(root, "version", 2);
    cJSON_AddItemToObject(root, "days", days);
    rendered = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    ok = rendered && ui->client.storage->vtable->write_text_atomic(ui->client.storage, ISSUED_NONCES_PATH, rendered);
    free(rendered);
    return ok;
}

void submit_audit_activity_log(UiState *ui, const char *action, uint16_t minutes, const char *label)
{
    char req_id[80];
    if (!ui || !action || !action[0]) return;
    make_next_request_id(req_id, sizeof(req_id));
    (void)ptc_companion_transport_submit_log_activity_bg(
        &ui->transport, req_id, (int64_t)time(NULL), action, minutes, label);
}

void select_grant_local_date_mode(UiState *ui, int mode)
{
    uint16_t today;
    if (!ui || mode < 0 || mode > 2) return;
    today = ui->model.day_index > 0 ? ui->model.day_index : 1u;
    if (mode == 0) {
        ui->model.grant_date_mode = 0;
        ui->model.grant_target_day_index = today;
        ui->model.grant_notice[0] = '\0';
    } else if (mode == 1) {
        ui->model.grant_date_mode = 1;
        ui->model.grant_target_day_index = today < UINT16_MAX ? (uint16_t)(today + 1u) : today;
        ui->model.grant_notice[0] = '\0';
    } else {
        char buf[16];
        uint16_t init_day = ui->model.grant_target_day_index >= today
            ? ui->model.grant_target_day_index : today;
        uint16_t y, parsed_day;
        uint8_t m, d;
        if (ptc_date_from_day_index(init_day, &y, &m, &d)) {
            snprintf(buf, sizeof(buf), "%04u%02u%02u", (unsigned)y, (unsigned)m, (unsigned)d);
        } else {
            buf[0] = '\0';
        }
        if (keyboard_input(ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_LABEL),
                ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_INVALID),
                buf, sizeof(buf), false, true, false)) {
            if (strlen(buf) == 8 && ptc_ui_parse_date_yyyymmdd(buf, today, &parsed_day) && parsed_day >= today) {
                ui->model.grant_date_mode = 2;
                ui->model.grant_target_day_index = parsed_day;
                ui->model.grant_notice[0] = '\0';
            } else {
                snprintf(ui->model.grant_notice, sizeof(ui->model.grant_notice), "%s",
                         ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_INVALID));
            }
        }
    }
}
void refresh_security_state(UiState *ui)
{
    char secret[PTC_GRANT_SECRET_MAX_LEN + 1];
    ui->model.demo_secret_enabled = read_pairing_values(ui, NULL, 0, secret, sizeof(secret)) &&
        ptc_grant_secret_is_demo(secret);
}
bool commit_credential(UiState *ui)
{
    const char *path = ui->model.credential_kind == 1 ? CONFIG_PATH : CREDENTIALS_PATH;
    const char *field = ui->model.credential_kind == 1 ? "device_id" : "grant_secret";
    char text[4096];
    cJSON *root;
    char *rendered;
    bool ok;
    if (!ui->client.storage->vtable->read_text(ui->client.storage, path, text, sizeof(text))) return false;
    root = cJSON_Parse(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    cJSON_DeleteItemFromObject(root, field);
    cJSON_AddStringToObject(root, field, ui->model.credential_new);
    rendered = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    ok = rendered && ui->client.storage->vtable->write_text_atomic(ui->client.storage, path, rendered);
    free(rendered);
    if (!ok) return false;
    snprintf(ui->model.credential_current, sizeof(ui->model.credential_current), "%s", ui->model.credential_new);
    ptc_ui_clear_pairing_qr(&ui->model);
    show_grant_manager(ui, ui->model.credential_kind == 1
        ? PTC_UI_GRANT_MANAGER_DEVICE : PTC_UI_GRANT_MANAGER_SECRET);
    refresh_security_state(ui);
    if (ui->model.credential_kind == 1) {
        char short_dev[PTC_PASSCODE_LABEL_MAX_BYTES + 1];
        snprintf(short_dev, sizeof(short_dev), "%.24s", ui->model.credential_new);
        submit_audit_activity_log(ui, "grant_device_update", 0u, short_dev);
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_THE_DEVICE_NAME_HAS_BEEN_UPDATED_THE));
    } else {
        submit_audit_activity_log(ui, "grant_secret_update", 0u,
                                  ptc_grant_secret_is_demo(ui->model.credential_new) ? "demo" : "");
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_THE_GRANT_CODE_KEY_HAS_BEEN_UPDATED));
    }
    return true;
}
void open_credential_manager(UiState *ui, int kind)
{
    char device[PTC_DEVICE_ID_MAX_LEN + 1];
    char secret[PTC_GRANT_SECRET_MAX_LEN + 1];
    if (!read_pairing_values(ui, device, sizeof(device), secret, sizeof(secret))) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_READ_CURRENT_DEVICE_PAIRING_INFORMATION));
        return;
    }
    ui->model.credential_kind = kind;
    ui->model.credential_revealed = false;
    ui->model.credential_new_revealed = kind == 1;
    snprintf(ui->model.credential_current, sizeof(ui->model.credential_current), "%s", kind == 1 ? device : secret);
    snprintf(ui->model.credential_new, sizeof(ui->model.credential_new), "%s", kind == 1 ? device : secret);
    ui->model.overlay = PTC_UI_OVERLAY_CREDENTIAL;
    ui->model.overlay_selection = PTC_UI_CREDENTIAL_INPUT;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s",
             kind == 1 ? ptc_ui_text(PTC_UI_T_MANAGES_THE_TIME_CODE_DEVICE_NAME) : ptc_ui_text(PTC_UI_T_MANAGE_GRANT_CODE_KEYS));
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body), "%s",
             kind == 1 ? ptc_ui_text(PTC_UI_T_THE_CURRENT_VALUE_IS_READ_ONLY_A) :
                         ptc_ui_text(PTC_UI_T_THE_CURRENT_KEY_IS_BLOCKED_BY_DEFAULT));
}
void edit_credential_input(UiState *ui)
{
    char value[80];
    const char *header = ui->model.credential_kind == 1 ? ptc_ui_text(PTC_UI_T_ENTER_NEW_DEVICE_NAME) : ptc_ui_text(PTC_UI_T_ENTER_NEW_PLUS_TIME_CODE_KEY);
    const char *guide = ui->model.credential_kind == 1
        ? ptc_ui_text(PTC_UI_T_1_TO_32_DIGITS_LETTERS_NUMBERS)
        : ptc_ui_text(PTC_UI_T_RECOMMENDED_RANDOM_GENERATION_MANUALLY_ENTER_32_TO);
    if (!keyboard_input(header, guide, value, sizeof(value), ui->model.credential_kind == 2, false, false)) return;
    snprintf(ui->model.credential_new, sizeof(ui->model.credential_new), "%s", value);
}
void randomize_credential(UiState *ui)
{
    uint8_t bytes[32];
    randomGet(bytes, sizeof(bytes));
    if (ui->model.credential_kind == 1) {
        (void)ptc_random_device_id(bytes, ui->model.credential_new, sizeof(ui->model.credential_new));
    } else {
        (void)ptc_hex_from_random(bytes, sizeof(bytes), ui->model.credential_new, sizeof(ui->model.credential_new));
        ui->model.credential_new_revealed = true;
    }
}
void request_save_credential(UiState *ui)
{
    bool valid = ui->model.credential_kind == 1
        ? ptc_device_id_valid(ui->model.credential_new)
        : ptc_grant_secret_valid(ui->model.credential_new);
    if (!valid) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                 ui->model.credential_kind == 1
                    ? ptc_ui_text(PTC_UI_T_THE_DEVICE_NAME_MUST_BE_1_TO)
                    : ptc_ui_text(PTC_UI_T_THE_KEY_MUST_BE_32_TO_64));
        return;
    }
    if (strcmp(ui->model.credential_current, ui->model.credential_new) == 0) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_NEW_VALUE_IS_THE_SAME_AS));
        return;
    }
    if (ui->model.credential_kind == 2 && ptc_grant_secret_is_demo(ui->model.credential_new)) {
        open_danger_confirm_overlay(ui, PTC_UI_OPERATION_SAVE_CREDENTIAL, ptc_ui_text(PTC_UI_T_ENABLE_PUBLIC_DEMO_KEY),
            ptc_ui_text(PTC_UI_T_ANYONE_WHO_KNOWS_THE_DEVICE_NAME_CAN));
        return;
    }
    if (ui->model.credential_kind == 2) {
        open_danger_confirm_overlay(ui, PTC_UI_OPERATION_SAVE_CREDENTIAL,
            ptc_ui_text(PTC_UI_T_CONFIRM_SAVE_SECRET_TITLE),
            ptc_ui_text(PTC_UI_T_CONFIRM_SAVE_SECRET_BODY));
        return;
    }
    open_confirm_overlay(ui, PTC_UI_OPERATION_SAVE_CREDENTIAL,
        ptc_ui_text(PTC_UI_T_CONFIRM_SAVE_DEVICE_TITLE),
        ptc_ui_text(PTC_UI_T_CONFIRM_SAVE_DEVICE_BODY));
}
void show_grant_manager(UiState *ui, int selection)
{
    ui->model.overlay = PTC_UI_OVERLAY_GRANT_MANAGER;
    ui->model.overlay_selection = selection >= 0 && selection < PTC_UI_GRANT_MANAGER_COUNT ? selection : 0;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_EXTRA_TIME_CODE_GENERATION_MANAGEMENT));
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
             "%s", ptc_ui_text(PTC_UI_T_MANAGES_THE_DEVICE_INFORMATION_EXPORT_CONFIGURATION_AND));
}
void open_grant_manager(UiState *ui)
{
    ui->model.message[0] = '\0';
    show_grant_manager(ui, PTC_UI_GRANT_MANAGER_DEVICE);
}
void enter_grant_page(UiState *ui)
{
    uint16_t maximum = PTC_TOKEN_V2_MAX_MINUTES;
    if (!ui) return;
    if (!read_pairing_config(ui, ui->model.pairing_base_url, sizeof(ui->model.pairing_base_url), &maximum)) {
        snprintf(ui->model.pairing_base_url, sizeof(ui->model.pairing_base_url), "%s", PTC_PAIRING_BASE_URL);
        maximum = PTC_TOKEN_V2_MAX_MINUTES;
    }
    ui->model.grant_max_minutes = maximum;
    if (ui->model.grant_minutes == 0 || ui->model.grant_minutes > maximum) {
        ui->model.grant_minutes = legal_grant_minutes(20U, maximum);
    }
    ui->model.grant_hub_mode = 0;
    ui->model.grant_last_onetime_mode = 0;
    ui->model.grant_date_mode = 0;
    ui->model.grant_target_day_index = ui->model.day_index;
    ui->model.selected_index = 0;
    ui->model.grant_notice[0] = '\0';
    ui->model.grant_status_refresh_failed = false;
    ptc_ui_clear_pairing_qr(&ui->model);
    (void)load_redemption_history(ui);
    load_daily_passcodes(ui);
    refresh_security_state(ui);
    refresh_status_on_navigation(ui);
}
void open_local_grant(UiState *ui)
{
    enter_grant_page(ui);
    select_grant_hub_mode(ui, 2);
}
void select_grant_hub_mode(UiState *ui, int mode)
{
    uint16_t maximum = PTC_TOKEN_V2_MAX_MINUTES;
    if (!ui || mode < 0 || mode > 3) return;
    if (mode != 0) {
        ptc_ui_clear_pairing_qr(&ui->model);
    }
    if (mode == 3) {
        load_daily_passcodes(ui);
    }
    if (mode == 2) {
        if (read_pairing_config(ui, ui->model.pairing_base_url, sizeof(ui->model.pairing_base_url), &maximum)) {
            ui->model.grant_max_minutes = maximum;
            if (ui->model.grant_minutes == 0 || ui->model.grant_minutes > maximum)
                ui->model.grant_minutes = legal_grant_minutes(20U, maximum);
        } else if (ui->model.grant_minutes == 0) {
            ui->model.grant_max_minutes = PTC_TOKEN_V2_MAX_MINUTES;
            ui->model.grant_minutes = 20U;
        }
        if (!ui->waiting && !ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL))) {
            refresh_status_on_navigation(ui);
        }
    }
    if (mode != 3) {
        ui->model.grant_last_onetime_mode = mode;
    }
    ui->model.grant_hub_mode = mode;
}
void edit_pairing_base_url(UiState *ui)
{
    char value[PTC_PAIRING_BASE_URL_MAX_LEN + 1];
    char body[512];
    if (!keyboard_input(ptc_ui_text(PTC_UI_T_QR_CODE_JUMP_ADDRESS), ptc_ui_text(PTC_UI_T_FILL_IN_THE_OFFICIAL_OR_TRUSTED_PARENT),
                        value, sizeof(value), false, false, false)) return;
    if (!ptc_pairing_base_url_valid(value)) {
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_INVALID_ADDRESS_256_CHARACTERS_MAXIMUM_NO_ACCOUNT));
        return;
    }
    if (strcmp(ui->model.pairing_base_url, value) == 0) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_NEW_VALUE_IS_THE_SAME_AS));
        return;
    }
    snprintf(ui->model.pending_pairing_base_url, sizeof(ui->model.pending_pairing_base_url), "%s", value);
    snprintf(body, sizeof(body), ptc_ui_text(PTC_UI_T_CONFIRM_SAVE_URL_BODY), value);
    open_danger_confirm_overlay(ui, PTC_UI_OPERATION_SAVE_PAIRING_URL,
        ptc_ui_text(PTC_UI_T_CONFIRM_SAVE_URL_TITLE), body);
}
bool commit_pairing_base_url(UiState *ui)
{
    if (!ui || !ptc_pairing_base_url_valid(ui->model.pending_pairing_base_url)) return false;
    if (!save_pairing_base_url(ui, ui->model.pending_pairing_base_url)) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_SAVE_THE_QR_CODE_JUMP));
        show_grant_manager(ui, PTC_UI_GRANT_MANAGER_EDIT_URL);
        return false;
    }
    snprintf(ui->model.pairing_base_url, sizeof(ui->model.pairing_base_url), "%s", ui->model.pending_pairing_base_url);
    ui->model.pending_pairing_base_url[0] = '\0';
    ptc_ui_clear_pairing_qr(&ui->model);
    submit_audit_activity_log(ui, "grant_url_update", 0u, "");
    snprintf(ui->model.message, sizeof(ui->model.message),
             "%s", ptc_ui_text(PTC_UI_T_THE_QR_CODE_JUMP_ADDRESS_HAS_BEEN));
    show_grant_manager(ui, PTC_UI_GRANT_MANAGER_EDIT_URL);
    return true;
}
void apply_default_pairing_base_url(UiState *ui)
{
    if (!save_pairing_base_url(ui, PTC_PAIRING_BASE_URL)) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_RESTORE_THE_OFFICIAL_QR_CODE));
    } else {
        snprintf(ui->model.pairing_base_url, sizeof(ui->model.pairing_base_url), "%s", PTC_PAIRING_BASE_URL);
        ptc_ui_clear_pairing_qr(&ui->model);
        submit_audit_activity_log(ui, "grant_url_update", 0u, "default");
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_DEFAULT_ADDRESS_FOR_QR_CODE_JUMP));
    }
    show_grant_manager(ui, PTC_UI_GRANT_MANAGER_RESET_URL);
}
void request_reset_pairing_base_url(UiState *ui)
{
    char body[320];
    snprintf(body, sizeof(body), ptc_ui_text(PTC_UI_T_RESTORE_THE_QR_DESTINATION_TO_ITS_DEFAULT), PTC_PAIRING_BASE_URL);
    open_confirm_overlay(ui, PTC_UI_OPERATION_RESET_PAIRING_URL,
                         ptc_ui_text(PTC_UI_T_RESTORE_THE_DEFAULT_ADDRESS_OF_QR_CODE), body);
}
void generate_local_grant_code(UiState *ui)
{
    bool consumed[PTC_TOKEN_V2_MAX_NONCE + 1U] = {false};
    bool issued[PTC_TOKEN_V2_MAX_NONCE + 1U] = {false};
    cJSON *days_map = NULL;
    char device[PTC_DEVICE_ID_MAX_LEN + 1];
    char secret[PTC_GRANT_SECRET_MAX_LEN + 1];
    char next_code[9];
    char date_label[16] = "";
    uint16_t start;
    uint16_t target_day;
    uint16_t nonce = 0;
    uint8_t tier;
    bool found = false;
    if (ui->waiting) return;
    ui->model.grant_notice[0] = '\0';
    if (!ui->model.status_loaded) {
        snprintf(ui->model.grant_notice, sizeof(ui->model.grant_notice), "%s", ptc_ui_text(PTC_UI_T_UNABLE_TO_CONFIRM_THE_DEVICE_DATE_PLEASE));
        return;
    }
    target_day = ui->model.grant_target_day_index >= ui->model.day_index
        ? ui->model.grant_target_day_index : ui->model.day_index;
    if (ui->model.grant_date_mode == 0) target_day = ui->model.day_index;
    else if (ui->model.grant_date_mode == 1) {
        target_day = ui->model.day_index < UINT16_MAX
            ? (uint16_t)(ui->model.day_index + 1u) : ui->model.day_index;
    }
    if (!read_pairing_values(ui, device, sizeof(device), secret, sizeof(secret)) ||
        ptc_token_v2_tier_for_minutes(ui->model.grant_minutes, &tier) != PTC_ERR_OK) {
        snprintf(ui->model.grant_notice, sizeof(ui->model.grant_notice), "%s", ptc_ui_text(PTC_UI_T_THE_PAIRING_INFORMATION_IS_INVALID_PLEASE_RETURN));
        return;
    }
    load_consumed_nonces(target_day, consumed);
    if (!load_issued_nonces_map(ui, target_day, ui->model.day_index, issued, &days_map)) {
        snprintf(ui->model.grant_notice, sizeof(ui->model.grant_notice), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_READ_THE_ISSUANCE_RECORD_PLEASE));
        return;
    }
    randomGet(&start, sizeof(start));
    found = ptc_token_v2_find_available_nonce(consumed, issued, start, &nonce);
    if (!found) {
        cJSON_Delete(days_map);
        snprintf(ui->model.grant_notice, sizeof(ui->model.grant_notice),
                 "%s", ptc_ui_text(PTC_UI_T_THE_UPPER_LIMIT_OF_512_COINS_HAS));
        return;
    }
    if (ptc_token_v2_encode(tier, nonce, device, secret, target_day, next_code) != PTC_ERR_OK) {
        cJSON_Delete(days_map);
        snprintf(ui->model.grant_notice, sizeof(ui->model.grant_notice), "%s", ptc_ui_text(PTC_UI_T_GENERATION_FAILED_PLEASE_GO_BACK_AND_CHECK));
        return;
    }
    issued[nonce] = true;
    if (!save_issued_nonces_map(ui, target_day, issued, days_map)) {
        snprintf(ui->model.grant_notice, sizeof(ui->model.grant_notice),
                 "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_SAVE_PLEASE_GO_BACK_AND));
        return;
    }
    snprintf(ui->model.grant_code, sizeof(ui->model.grant_code), "%s", next_code);
    ui->model.grant_day_index = target_day;
    ui->model.grant_target_day_index = target_day;
    ui->model.grant_has_code = true;
    ui->model.grant_issued_minutes = ui->model.grant_minutes;
    if (target_day == ui->model.day_index) {
        ui->model.grant_estimate_minutes = ptc_ui_grant_estimate_remaining(
            &ui->model, ui->model.grant_minutes, &ui->model.grant_estimate_capped);
        ui->model.grant_estimate_available = ui->model.grant_estimate_minutes >= 0 &&
            ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL));
    } else {
        ui->model.grant_estimate_minutes = -1;
        ui->model.grant_estimate_available = false;
        ui->model.grant_estimate_capped = false;
    }
    ui->model.grant_estimate_unrestricted = ui->model.unrestricted_today == 1;
    ui->model.grant_estimated_at = (int64_t)time(NULL);
    ui->model.selected_index = 6;
    (void)ptc_format_date(target_day, date_label);
    submit_audit_activity_log(ui, "grant_local_issue", ui->model.grant_minutes, date_label);
    snprintf(ui->model.message, sizeof(ui->model.message), ptc_ui_text(PTC_UI_T_GENERATED_A_U_MIN_CODE_VALID_TODAY),
             (unsigned int)ui->model.grant_minutes);
}
void toggle_pairing_qr(UiState *ui)
{
    char device[PTC_DEVICE_ID_MAX_LEN + 1];
    char secret[PTC_GRANT_SECRET_MAX_LEN + 1];
    uint8_t temp[qrcodegen_BUFFER_LEN_MAX];
    uint16_t maximum;
    if (!ui) return;
    ui->model.grant_hub_mode = 0;
    if (ptc_ui_pairing_qr_visible(&ui->model)) {
        ptc_ui_clear_pairing_qr(&ui->model);
        return;
    }
    if (!read_pairing_values(ui, device, sizeof(device), secret, sizeof(secret)) ||
        !read_pairing_config(ui, ui->model.pairing_base_url, sizeof(ui->model.pairing_base_url), &maximum) ||
        !ptc_build_pairing_url_with_base(ui->model.pairing_base_url, device, secret,
                                        ui->model.pairing_url, sizeof(ui->model.pairing_url)) ||
        !qrcodegen_encodeText(ui->model.pairing_url, temp, ui->model.qr_code,
            qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
            qrcodegen_Mask_AUTO, true)) {
        ptc_ui_clear_pairing_qr(&ui->model);
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_GENERATE_MATCHING_QR_CODE));
        return;
    }
}
void export_parent_import(UiState *ui)
{
    char device[PTC_DEVICE_ID_MAX_LEN + 1];
    char secret[PTC_GRANT_SECRET_MAX_LEN + 1];
    cJSON *root;
    char *json;
    bool ok;
    ui->export_return_overlay = PTC_UI_OVERLAY_NONE;
    ui->model.parent_export_succeeded = false;
    ui->model.parent_export_html_written = false;
    ui->model.overlay = PTC_UI_OVERLAY_PARENT_EXPORT_RESULT;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_EXPORT_MOBILE_PHONE_COMPUTER_CONFIGURATION));
    ui->model.overlay_body[0] = '\0';
    if (!read_pairing_values(ui, device, sizeof(device), secret, sizeof(secret))) {
        snprintf(ui->model.message, sizeof(ui->model.message),
            "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_READ_DEVICE_NAME_OR_TIME));
        return;
    }
    root = cJSON_CreateObject();
    if (!root) {
        snprintf(ui->model.message, sizeof(ui->model.message),
            "%s", ptc_ui_text(PTC_UI_T_INSUFFICIENT_MEMORY_AND_THE_CONFIGURATION_FILE_WAS));
        return;
    }
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddStringToObject(root, "device_id", device);
    cJSON_AddStringToObject(root, "grant_secret", secret);
    json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    ok = json && ui->client.storage->vtable->write_text_atomic(
        ui->client.storage, APP_ROOT "/parent-import.json", json);
    free(json);
    if (ok && ptc_offline_html_data_size > 0u) {
        ui->model.parent_export_html_written = ui->client.storage->vtable->write_text_atomic(
            ui->client.storage, APP_ROOT "/playwise-offline.html", (const char *)ptc_offline_html_data);
    }
    ui->model.parent_export_succeeded = ok;
    snprintf(ui->model.message, sizeof(ui->model.message), "%s",
        ok ? ptc_ui_text(PTC_UI_T_CONFIGURATION_FILE_HAS_BEEN_EXPORTED) : ptc_ui_text(PTC_UI_T_FAILED_TO_WRITE_TO_THE_SD_CARD));
}
void reveal_current_credential(UiState *ui)
{
    if (!ui) return;
    ui->model.credential_revealed = !ui->model.credential_revealed;
    ui->model.credential_new_revealed = ui->model.credential_revealed;
}
