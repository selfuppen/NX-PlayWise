#include "play_timer_settings_layout.h"

#include <stdio.h>

static size_t day_base(uint8_t weekday)
{
    return PTC_PLAY_TIMER_HEADER_WORDS + ((size_t)weekday * PTC_PLAY_TIMER_DAY_WORDS);
}

static uint8_t day_bedtime_enabled(const uint16_t *words, uint8_t weekday)
{
    return (uint8_t)(words[day_base(weekday) - 1U] & 0xffU);
}

static uint8_t day_bedtime_start_hour(const uint16_t *words, uint8_t weekday)
{
    return (uint8_t)(words[day_base(weekday) - 1U] >> 8);
}

static uint8_t day_bedtime_start_minute(const uint16_t *words, uint8_t weekday)
{
    return (uint8_t)(words[day_base(weekday) + PTC_PLAY_TIMER_DAY_FLAG_WORD] & 0xffU);
}

static uint8_t day_bedtime_reset_hour(const uint16_t *words, uint8_t weekday)
{
    return (uint8_t)(words[day_base(weekday) + PTC_PLAY_TIMER_DAY_FLAG_WORD] >> 8);
}

static uint8_t day_bedtime_reset_minute(const uint16_t *words, uint8_t weekday)
{
    return (uint8_t)(words[day_base(weekday) + PTC_PLAY_TIMER_DAY_ENABLE_WORD] & 0xffU);
}

static uint8_t day_limit_enabled(const uint16_t *words, uint8_t weekday)
{
    return (uint8_t)(words[day_base(weekday) + PTC_PLAY_TIMER_DAY_ENABLE_WORD] >> 8);
}

bool ptc_play_timer_settings_valid(const uint16_t *words, size_t word_count)
{
    unsigned int day;
    uint8_t enabled_header;
    uint8_t timer_mode;
    uint8_t reserved;
    if (!words || word_count != PTC_PLAY_TIMER_SETTINGS_WORDS) {
        return false;
    }
    enabled_header = (uint8_t)(words[0] & 0xffU);
    timer_mode = (uint8_t)(words[1] & 0xffU);
    reserved = (uint8_t)(words[1] >> 8);
    if (timer_mode > 1U || reserved != 0U) {
        return false;
    }
    /* Reject active DAILY mode (enabled==1, timerMode==0 with non-zero daily
       block at 0x04..0x0B): PlayWise manages weekly[0..6] and must not misread
       a DAILY allowance as unconfigured. */
    if (enabled_header == 1U && timer_mode == 0U &&
        (words[2] != 0U || words[3] != 0U || words[4] != 0U || words[5] != 0U)) {
        return false;
    }
    for (day = 0; day < PTC_PLAY_TIMER_DAY_COUNT; ++day) {
        uint8_t d = (uint8_t)day;
        size_t base = day_base(d);
        uint8_t bed_en = day_bedtime_enabled(words, d);
        uint8_t bed_start_h = day_bedtime_start_hour(words, d);
        uint8_t bed_start_m = day_bedtime_start_minute(words, d);
        uint8_t bed_reset_h = day_bedtime_reset_hour(words, d);
        uint8_t bed_reset_m = day_bedtime_reset_minute(words, d);
        uint8_t lim_en = day_limit_enabled(words, d);
        uint16_t minutes = words[base + PTC_PLAY_TIMER_DAY_MINUTES_WORD];
        if (bed_en > 1U || bed_start_h > 23U || bed_start_m > 59U ||
            bed_reset_h > 23U || bed_reset_m > 59U || lim_en > 1U) {
            return false;
        }
        /* Active limits must be within 0..1440. Disabled slots (lim_en==0) are
           ignored by HOS and may carry residual bytes after firmware upgrades. */
        if (lim_en == 1U && minutes > PTC_PLAY_TIMER_MAX_LIMIT_MINUTES) {
            return false;
        }
    }
    return true;
}

bool ptc_play_timer_settings_get_minutes(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    uint16_t *minutes)
{
    bool restricted;
    return ptc_play_timer_settings_get_day(words, word_count, weekday, &restricted, minutes);
}

bool ptc_play_timer_settings_get_day(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    bool *restricted,
    uint16_t *minutes)
{
    size_t base;
    if (!restricted || !minutes || weekday >= PTC_PLAY_TIMER_DAY_COUNT ||
        !ptc_play_timer_settings_valid(words, word_count)) {
        return false;
    }
    base = day_base(weekday);
    *restricted = day_limit_enabled(words, weekday) == 1U;
    *minutes = words[base + PTC_PLAY_TIMER_DAY_MINUTES_WORD];
    return true;
}

bool ptc_play_timer_settings_get_mode(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    PtcPlayTimerDayMode *mode,
    uint16_t *minutes)
{
    bool restricted;
    if (!mode || !minutes ||
        !ptc_play_timer_settings_get_day(words, word_count, weekday, &restricted, minutes)) {
        return false;
    }
    *mode = PTC_PLAY_TIMER_DAY_MODE_UNKNOWN;
    if (restricted && *minutes == 0U) {
        *mode = PTC_PLAY_TIMER_DAY_MODE_BLOCKED;
    } else if (restricted && *minutes <= PTC_PLAY_TIMER_MAX_LIMIT_MINUTES) {
        *mode = PTC_PLAY_TIMER_DAY_MODE_LIMIT;
    } else if (!restricted && *minutes == PTC_PLAY_TIMER_UNLIMITED) {
        *mode = PTC_PLAY_TIMER_DAY_MODE_UNLIMITED;
    } else {
        return false;
    }
    return true;
}

bool ptc_play_timer_settings_day_is_unconfigured(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday)
{
    size_t base;
    if (weekday >= PTC_PLAY_TIMER_DAY_COUNT ||
        !ptc_play_timer_settings_valid(words, word_count)) {
        return false;
    }
    base = day_base(weekday);
    return day_limit_enabled(words, weekday) == 0U &&
        words[base + PTC_PLAY_TIMER_DAY_MINUTES_WORD] == 0U;
}

bool ptc_play_timer_settings_set_day(
    uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    bool restricted,
    uint16_t minutes)
{
    size_t base;
    bool preserve_bedtime;
    if (weekday >= PTC_PLAY_TIMER_DAY_COUNT ||
        !ptc_play_timer_settings_valid(words, word_count) ||
        (restricted && minutes > PTC_PLAY_TIMER_MAX_LIMIT_MINUTES) ||
        (!restricted && minutes != PTC_PLAY_TIMER_UNLIMITED)) {
        return false;
    }
    base = day_base(weekday);
    preserve_bedtime = day_bedtime_enabled(words, weekday) == 1U;
    if (restricted) {
        words[0] = 0x0101U;
        words[1] = 0x0001U;
        if (preserve_bedtime) {
            words[base + PTC_PLAY_TIMER_DAY_ENABLE_WORD] =
                (uint16_t)((words[base + PTC_PLAY_TIMER_DAY_ENABLE_WORD] & 0x00ffU) |
                           PTC_PLAY_TIMER_DAY_RESTRICTED);
        } else {
            words[base + PTC_PLAY_TIMER_DAY_FLAG_WORD] = PTC_PLAY_TIMER_DAY_CONFIGURED;
            words[base + PTC_PLAY_TIMER_DAY_ENABLE_WORD] = PTC_PLAY_TIMER_DAY_RESTRICTED;
        }
    } else {
        if (preserve_bedtime) {
            words[base + PTC_PLAY_TIMER_DAY_ENABLE_WORD] =
                (uint16_t)(words[base + PTC_PLAY_TIMER_DAY_ENABLE_WORD] & 0x00ffU);
        } else {
            words[base + PTC_PLAY_TIMER_DAY_FLAG_WORD] = 0U;
            words[base + PTC_PLAY_TIMER_DAY_ENABLE_WORD] = 0U;
        }
    }
    words[base + PTC_PLAY_TIMER_DAY_MINUTES_WORD] = minutes;
    return true;
}

void ptc_play_timer_settings_hex(
    char *out,
    size_t out_size,
    const uint16_t *words,
    size_t word_count)
{
    size_t used = 0;
    size_t i;
    if (!out || out_size == 0) {
        return;
    }
    out[0] = '\0';
    if (!words || word_count != PTC_PLAY_TIMER_SETTINGS_WORDS) {
        return;
    }
    for (i = 0; i < word_count && used + 5 < out_size; ++i) {
        int written = snprintf(out + used, out_size - used, "%04x", (unsigned int)words[i]);
        if (written < 0 || (size_t)written >= out_size - used) {
            break;
        }
        used += (size_t)written;
    }
}

void ptc_play_timer_settings_summary(
    char *out,
    size_t out_size,
    const uint16_t *words,
    size_t word_count)
{
    size_t used = 0;
    unsigned int day;
    int written;
    if (!out || out_size == 0) {
        return;
    }
    out[0] = '\0';
    if (!words || word_count != PTC_PLAY_TIMER_SETTINGS_WORDS) {
        return;
    }
    written = snprintf(
        out,
        out_size,
        "h:%u,%u,%u,%u,%u,%u,%u",
        (unsigned int)words[0],
        (unsigned int)words[1],
        (unsigned int)words[2],
        (unsigned int)words[3],
        (unsigned int)words[4],
        (unsigned int)words[5],
        (unsigned int)words[6]);
    if (written < 0 || (size_t)written >= out_size) {
        return;
    }
    used = (size_t)written;
    for (day = 0; day < PTC_PLAY_TIMER_DAY_COUNT; ++day) {
        size_t base = day_base((uint8_t)day);
        written = snprintf(
            out + used,
            out_size - used,
            ";d%u:flag=%u,enabled=%u,m=%u",
            day,
            (unsigned int)words[base + PTC_PLAY_TIMER_DAY_FLAG_WORD],
            (unsigned int)words[base + PTC_PLAY_TIMER_DAY_ENABLE_WORD],
            (unsigned int)words[base + PTC_PLAY_TIMER_DAY_MINUTES_WORD]);
        if (written < 0 || (size_t)written >= out_size - used) {
            break;
        }
        used += (size_t)written;
    }
}
