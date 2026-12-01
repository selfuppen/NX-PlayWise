#ifndef PTC_SWITCH_PLAY_TIMER_SETTINGS_LAYOUT_H
#define PTC_SWITCH_PLAY_TIMER_SETTINGS_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* HOS 21.0.0+ 0x44-byte PlayTimerSettings layout (34 little-endian uint16_t words):
   - 0x00..0x03 (words[0..1]): enabled, restrictionMode, timerMode (0=daily, 1=weekly), reserved
   - 0x04..0x0B (words[2..5]): 8-byte daily DaySetting (used only when timerMode==0)
   - 0x0C..0x43 (words[6..33]): 7 x 8-byte weekly DaySettings (Sun=0..Sat=6).
     For day d (base = 7 + 4*d), each 8-byte block spans:
       words[base-1]: lo=bedtimeEnabled, hi=bedtimeAlarmTimeHour
       words[base+0]: lo=bedtimeAlarmTimeMinute, hi=bedtimeAlarmResetTimeHour (default 6)
       words[base+1]: lo=bedtimeAlarmResetTimeMinute, hi=limitTimeEnabled
       words[base+2]: limitTime in minutes (0..1440, or 0xffff for unlimited) */
#define PTC_PLAY_TIMER_SETTINGS_WORDS 34U
#define PTC_PLAY_TIMER_HEADER_WORDS 7U
#define PTC_PLAY_TIMER_DAY_COUNT 7U
#define PTC_PLAY_TIMER_DAY_WORDS 4U
#define PTC_PLAY_TIMER_DAY_FLAG_WORD 0U
#define PTC_PLAY_TIMER_DAY_ENABLE_WORD 1U
#define PTC_PLAY_TIMER_DAY_MINUTES_WORD 2U
#define PTC_PLAY_TIMER_DAY_CONFIGURED 0x0600U
#define PTC_PLAY_TIMER_DAY_RESTRICTED 0x0100U
#define PTC_PLAY_TIMER_MAX_LIMIT_MINUTES 1440U
#define PTC_PLAY_TIMER_UNLIMITED 0xffffU

typedef enum {
    PTC_PLAY_TIMER_DAY_MODE_UNKNOWN = 0,
    PTC_PLAY_TIMER_DAY_MODE_LIMIT = 1,
    PTC_PLAY_TIMER_DAY_MODE_UNLIMITED = 2,
    PTC_PLAY_TIMER_DAY_MODE_BLOCKED = 3
} PtcPlayTimerDayMode;

bool ptc_play_timer_settings_valid(const uint16_t *words, size_t word_count);
bool ptc_play_timer_settings_get_minutes(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    uint16_t *minutes);
bool ptc_play_timer_settings_get_day(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    bool *restricted,
    uint16_t *minutes);
/* True only when the weekday's play-time limit is cleanly unconfigured
   (limitTimeEnabled==0 and limitTime==0): Nintendo has no daily play-time limit
   configured for that day. Distinct from the 0xffff unlimited sentinel and from
   a disabled slot carrying residual non-zero limitTime bytes. */
bool ptc_play_timer_settings_day_is_unconfigured(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday);
bool ptc_play_timer_settings_get_mode(
    const uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    PtcPlayTimerDayMode *mode,
    uint16_t *minutes);
bool ptc_play_timer_settings_set_day(
    uint16_t *words,
    size_t word_count,
    uint8_t weekday,
    bool restricted,
    uint16_t minutes);
void ptc_play_timer_settings_hex(
    char *out,
    size_t out_size,
    const uint16_t *words,
    size_t word_count);
void ptc_play_timer_settings_summary(
    char *out,
    size_t out_size,
    const uint16_t *words,
    size_t word_count);

#endif
