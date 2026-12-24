#include "redemption_history.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *find_value(const char *text, const char *key)
{
    char needle[64];
    const char *position;
    if (!text || !key || snprintf(needle, sizeof(needle), "\"%s\"", key) <= 0) return NULL;
    position = strstr(text, needle);
    if (!position) return NULL;
    position = strchr(position + strlen(needle), ':');
    if (!position) return NULL;
    return position + 1;
}

static bool parse_i64(const char *text, const char *key, int64_t *out)
{
    const char *value = find_value(text, key);
    char *end;
    long long parsed;
    if (!value || !out) return false;
    parsed = strtoll(value, &end, 10);
    if (end == value) return false;
    *out = (int64_t)parsed;
    return true;
}

static bool parse_bool(const char *text, const char *key, bool *out)
{
    const char *value = find_value(text, key);
    if (!value || !out) return false;
    if (strncmp(value, "true", 4) == 0) {
        *out = true;
        return true;
    }
    if (strncmp(value, "false", 5) == 0) {
        *out = false;
        return true;
    }
    return false;
}

static bool parse_optional_string(const char *text, const char *key, char *out, size_t out_size)
{
    const char *value = find_value(text, key);
    const char *end;
    size_t len;
    if (!out || out_size == 0u) return false;
    out[0] = '\0';
    if (!value) return true;
    while (*value == ' ' || *value == '\t') ++value;
    if (*value++ != '"' || !(end = strchr(value, '"'))) return false;
    len = (size_t)(end - value);
    if (len >= out_size) return false;
    memcpy(out, value, len);
    out[len] = '\0';
    return true;
}

bool ptc_redemption_history_parse_line(const char *line, PtcRedemptionHistoryRecord *out)
{
    int64_t version;
    int64_t day_index;
    int64_t token_version;
    int64_t grant_minutes;
    int64_t effective_add_minutes;
    int64_t passcode_id = 0;
    PtcRedemptionHistoryRecord parsed;
    memset(&parsed, 0, sizeof(parsed));
    if (!line || !out || !parse_i64(line, "version", &version) || version != 1 ||
        !parse_i64(line, "redeemed_at", &parsed.redeemed_at) || parsed.redeemed_at <= 0 ||
        !parse_i64(line, "day_index", &day_index) || day_index < 0 || day_index > UINT16_MAX ||
        !parse_i64(line, "token_version", &token_version) ||
        (token_version != 1 && token_version != 2 && token_version != 3) ||
        !parse_i64(line, "grant_minutes", &grant_minutes) || grant_minutes < 1 || grant_minutes > 1440 ||
        !parse_i64(line, "effective_add_minutes", &effective_add_minutes) ||
        effective_add_minutes < 0 || effective_add_minutes > grant_minutes ||
        !parse_bool(line, "remaining_after_available", &parsed.remaining_after_available) ||
        !parse_i64(line, "remaining_after_minutes", &parsed.remaining_after_minutes)) {
        return false;
    }
    if ((parsed.remaining_after_available &&
         (parsed.remaining_after_minutes < 0 || parsed.remaining_after_minutes > 1440)) ||
        (!parsed.remaining_after_available && parsed.remaining_after_minutes != -1)) {
        return false;
    }
    if (find_value(line, "passcode_id") != NULL) {
        if (!parse_i64(line, "passcode_id", &passcode_id) || passcode_id < 0 ||
            passcode_id > (int64_t)UINT32_MAX) {
            return false;
        }
        parsed.passcode_id = (uint32_t)passcode_id;
    }
    if (!parse_optional_string(line, "passcode_label", parsed.passcode_label, sizeof(parsed.passcode_label))) {
        return false;
    }
    parsed.day_index = (uint16_t)day_index;
    parsed.token_version = (unsigned int)token_version;
    parsed.grant_minutes = (uint16_t)grant_minutes;
    parsed.effective_add_minutes = (uint16_t)effective_add_minutes;
    *out = parsed;
    return true;
}

bool ptc_redemption_history_format_line(
    char *out,
    size_t out_size,
    const PtcRedemptionHistoryRecord *record)
{
    int written;
    PtcRedemptionHistoryRecord checked;
    if (!out || out_size == 0 || !record) return false;
    if (record->token_version == 3u || record->passcode_id != 0u) {
        char safe_label[sizeof(record->passcode_label)];
        size_t i = 0;
        size_t o = 0;
        while (record->passcode_label[i] && o + 1u < sizeof(safe_label)) {
            unsigned char ch = (unsigned char)record->passcode_label[i++];
            if (ch >= 0x20u && ch != 0x7fu && ch != '"' && ch != '\\') {
                safe_label[o++] = (char)ch;
            }
        }
        safe_label[o] = '\0';
        written = snprintf(
            out,
            out_size,
            "{\"version\":1,\"redeemed_at\":%lld,\"day_index\":%u,\"token_version\":%u,"
            "\"grant_minutes\":%u,\"effective_add_minutes\":%u,"
            "\"remaining_after_available\":%s,\"remaining_after_minutes\":%lld,"
            "\"passcode_id\":%u,\"passcode_label\":\"%s\"}",
            (long long)record->redeemed_at,
            (unsigned int)record->day_index,
            record->token_version,
            (unsigned int)record->grant_minutes,
            (unsigned int)record->effective_add_minutes,
            record->remaining_after_available ? "true" : "false",
            (long long)record->remaining_after_minutes,
            (unsigned int)record->passcode_id,
            safe_label);
    } else {
        written = snprintf(
            out,
            out_size,
            "{\"version\":1,\"redeemed_at\":%lld,\"day_index\":%u,\"token_version\":%u,"
            "\"grant_minutes\":%u,\"effective_add_minutes\":%u,"
            "\"remaining_after_available\":%s,\"remaining_after_minutes\":%lld}",
            (long long)record->redeemed_at,
            (unsigned int)record->day_index,
            record->token_version,
            (unsigned int)record->grant_minutes,
            (unsigned int)record->effective_add_minutes,
            record->remaining_after_available ? "true" : "false",
            (long long)record->remaining_after_minutes);
    }
    return written > 0 && (size_t)written < out_size &&
        ptc_redemption_history_parse_line(out, &checked);
}
