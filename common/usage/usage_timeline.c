#include "usage_timeline.h"
#include "daily_summary.h"

#include <stdio.h>
#include <string.h>

#define NS_PER_SECOND UINT64_C(1000000000)

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}

static bool parse_uint(const char **cursor, uint64_t max, uint64_t *out)
{
    const char *p = *cursor;
    const char *start = p;
    uint64_t value = 0;
    if (!*p || (*p < '0' || *p > '9')) return false;
    if (*p == '0' && p[1] >= '0' && p[1] <= '9') return false;
    while (*p >= '0' && *p <= '9') {
        uint64_t digit = (uint64_t)(*p - '0');
        if (value > max / 10u || (value == max / 10u && digit > max % 10u)) return false;
        value = value * 10u + digit;
        ++p;
    }
    if (p == start) return false;
    *cursor = p;
    *out = value;
    return true;
}

static bool parse_slots(const char **cursor, uint16_t slot_seconds[PTC_USAGE_TIMELINE_SLOTS])
{
    const char *p = skip_ws(*cursor);
    int last_index = -1;
    uint32_t sum = 0;
    if (*p++ != '[') return false;
    p = skip_ws(p);
    if (*p == ']') {
        *cursor = p + 1;
        return true;
    }
    for (;;) {
        uint64_t idx = 0, sec = 0;
        if (*p++ != '[') return false;
        p = skip_ws(p);
        if (!parse_uint(&p, PTC_USAGE_TIMELINE_SLOTS - 1u, &idx)) return false;
        if ((int)idx <= last_index) return false;
        p = skip_ws(p);
        if (*p++ != ',') return false;
        p = skip_ws(p);
        if (!parse_uint(&p, PTC_USAGE_TIMELINE_SLOT_MAX_SECONDS, &sec) || sec == 0) return false;
        p = skip_ws(p);
        if (*p++ != ']') return false;
        if (sum + (uint32_t)sec > PTC_USAGE_TIMELINE_DAY_SECONDS) return false;
        sum += (uint32_t)sec;
        slot_seconds[idx] = (uint16_t)sec;
        last_index = (int)idx;
        p = skip_ws(p);
        if (*p == ']') {
            *cursor = p + 1;
            return true;
        }
        if (*p++ != ',') return false;
        p = skip_ws(p);
    }
}

bool ptc_usage_timeline_parse_line(const char *line, PtcUsageTimelineDay *out)
{
    PtcUsageTimelineDay day;
    const char *p;
    uint32_t slot_sum = 0;
    unsigned seen = 0;
    size_t i;
    if (!line || !out) return false;
    memset(&day, 0, sizeof(day));
    p = skip_ws(line);
    if (*p++ != '{') return false;
    p = skip_ws(p);
    if (*p == '}') return false;
    for (;;) {
        const char *name;
        size_t name_len;
        uint64_t num = 0;
        if (*p++ != '"') return false;
        name = p;
        while (*p && *p != '"' && *p != '\\' && (unsigned char)*p >= 32u) ++p;
        if (*p != '"') return false;
        name_len = (size_t)(p++ - name);
        p = skip_ws(p);
        if (*p++ != ':') return false;
        p = skip_ws(p);
        if (name_len == 7 && memcmp(name, "version", 7) == 0) {
            if ((seen & 0x01u) || !parse_uint(&p, 1u, &num) || num != 1u) return false;
            seen |= 0x01u;
        } else if (name_len == 9 && memcmp(name, "day_index", 9) == 0) {
            if ((seen & 0x02u) || !parse_uint(&p, UINT16_MAX, &num)) return false;
            day.day_index = (uint16_t)num;
            seen |= 0x02u;
        } else if (name_len == 7 && memcmp(name, "total_s", 7) == 0) {
            if ((seen & 0x04u) || !parse_uint(&p, PTC_USAGE_TIMELINE_DAY_SECONDS, &num)) return false;
            day.total_seconds = (uint32_t)num;
            seen |= 0x04u;
        } else if (name_len == 14 && memcmp(name, "unattributed_s", 14) == 0) {
            if ((seen & 0x08u) || !parse_uint(&p, PTC_USAGE_TIMELINE_DAY_SECONDS, &num)) return false;
            day.unattributed_seconds = (uint32_t)num;
            seen |= 0x08u;
        } else if (name_len == 11 && memcmp(name, "captured_at", 11) == 0) {
            if ((seen & 0x10u) || !parse_uint(&p, INT64_MAX, &num)) return false;
            day.last_captured_at = (int64_t)num;
            seen |= 0x10u;
        } else if (name_len == 10 && memcmp(name, "updated_at", 10) == 0) {
            if ((seen & 0x20u) || !parse_uint(&p, INT64_MAX, &num)) return false;
            day.updated_at = (int64_t)num;
            seen |= 0x20u;
        } else if (name_len == 5 && memcmp(name, "slots", 5) == 0) {
            if ((seen & 0x40u) || !parse_slots(&p, day.slot_seconds)) return false;
            seen |= 0x40u;
        } else {
            return false;
        }
        p = skip_ws(p);
        if (*p == '}') {
            ++p;
            break;
        }
        if (*p++ != ',') return false;
        p = skip_ws(p);
    }
    if (*skip_ws(p) != '\0' || seen != 0x7fu) return false;
    if (day.updated_at < day.last_captured_at) return false;
    for (i = 0; i < PTC_USAGE_TIMELINE_SLOTS; ++i) slot_sum += day.slot_seconds[i];
    if (slot_sum > day.total_seconds) return false;
    if (day.unattributed_seconds > day.total_seconds - slot_sum) return false;
    *out = day;
    return true;
}

bool ptc_usage_timeline_format_line(
    char *out, size_t out_size, const PtcUsageTimelineDay *day)
{
    size_t used = 0;
    size_t i;
    bool first = true;
    int written;
    PtcUsageTimelineDay checked;
    if (!out || out_size == 0 || !day) return false;
    written = snprintf(out, out_size,
        "{\"version\":1,\"day_index\":%u,\"total_s\":%lu,\"unattributed_s\":%lu,"
        "\"captured_at\":%lld,\"updated_at\":%lld,\"slots\":[",
        (unsigned)day->day_index,
        (unsigned long)day->total_seconds,
        (unsigned long)day->unattributed_seconds,
        (long long)day->last_captured_at,
        (long long)day->updated_at);
    if (written < 0 || (size_t)written >= out_size) return false;
    used = (size_t)written;
    for (i = 0; i < PTC_USAGE_TIMELINE_SLOTS; ++i) {
        if (day->slot_seconds[i] == 0) continue;
        written = snprintf(out + used, out_size - used, "%s[%u,%u]",
            first ? "" : ",", (unsigned)i, (unsigned)day->slot_seconds[i]);
        if (written < 0 || (size_t)written >= out_size - used) return false;
        used += (size_t)written;
        first = false;
    }
    if (used + 3u > out_size) return false;
    out[used++] = ']';
    out[used++] = '}';
    out[used] = '\0';
    return ptc_usage_timeline_parse_line(out, &checked);
}

void ptc_usage_timeline_merge(
    PtcUsageTimelineDay *stored, const PtcUsageTimelineDay *incoming)
{
    uint32_t slot_sum = 0;
    uint32_t max_total;
    uint32_t max_unattributed;
    size_t i;
    if (!stored || !incoming || stored->day_index != incoming->day_index) return;
    for (i = 0; i < PTC_USAGE_TIMELINE_SLOTS; ++i) {
        if (incoming->slot_seconds[i] > stored->slot_seconds[i])
            stored->slot_seconds[i] = incoming->slot_seconds[i];
        slot_sum += stored->slot_seconds[i];
    }
    if (slot_sum > PTC_USAGE_TIMELINE_DAY_SECONDS) slot_sum = PTC_USAGE_TIMELINE_DAY_SECONDS;
    max_total = incoming->total_seconds > stored->total_seconds
        ? incoming->total_seconds : stored->total_seconds;
    if (max_total < slot_sum) max_total = slot_sum;
    if (max_total > PTC_USAGE_TIMELINE_DAY_SECONDS) max_total = PTC_USAGE_TIMELINE_DAY_SECONDS;
    max_unattributed = incoming->unattributed_seconds > stored->unattributed_seconds
        ? incoming->unattributed_seconds : stored->unattributed_seconds;
    if (max_unattributed > max_total - slot_sum) max_unattributed = max_total - slot_sum;
    stored->total_seconds = max_total;
    stored->unattributed_seconds = max_unattributed;
    if (incoming->last_captured_at > stored->last_captured_at)
        stored->last_captured_at = incoming->last_captured_at;
    if (incoming->updated_at > stored->updated_at)
        stored->updated_at = incoming->updated_at;
    if (stored->updated_at < stored->last_captured_at)
        stored->updated_at = stored->last_captured_at;
}

static uint32_t sum_slots(const PtcUsageTimelineDay *day)
{
    uint32_t sum = 0;
    size_t i;
    for (i = 0; i < PTC_USAGE_TIMELINE_SLOTS; ++i) sum += day->slot_seconds[i];
    return sum;
}

static void add_to_slot(PtcUsageTimelineDay *day, size_t slot, uint32_t seconds, uint32_t *unattributed)
{
    uint32_t room;
    if (slot >= PTC_USAGE_TIMELINE_SLOTS || seconds == 0) return;
    room = PTC_USAGE_TIMELINE_SLOT_MAX_SECONDS - day->slot_seconds[slot];
    if (seconds <= room) {
        day->slot_seconds[slot] = (uint16_t)(day->slot_seconds[slot] + seconds);
    } else {
        day->slot_seconds[slot] = PTC_USAGE_TIMELINE_SLOT_MAX_SECONDS;
        *unattributed += seconds - room;
    }
}

static void distribute_delta(PtcUsageTimelineDay *day, uint32_t prev_sod, uint32_t cur_sod,
    uint32_t sec_delta, uint32_t *overflow)
{
    uint32_t wall_span = cur_sod - prev_sod;
    uint32_t remaining = sec_delta;
    uint32_t pos = prev_sod;
    while (pos < cur_sod && remaining > 0) {
        size_t slot = pos / PTC_USAGE_TIMELINE_SLOT_MAX_SECONDS;
        uint32_t slot_end = (uint32_t)(slot + 1u) * PTC_USAGE_TIMELINE_SLOT_MAX_SECONDS;
        uint32_t seg_end = cur_sod < slot_end ? cur_sod : slot_end;
        uint32_t seg_len = seg_end - pos;
        uint32_t alloc;
        if (seg_end == cur_sod) {
            alloc = remaining;
        } else {
            uint64_t scaled = ((uint64_t)sec_delta * (uint64_t)seg_len) / (uint64_t)wall_span;
            alloc = scaled > remaining ? remaining : (uint32_t)scaled;
        }
        add_to_slot(day, slot, alloc, overflow);
        remaining -= alloc;
        pos = seg_end;
    }
    if (remaining > 0) *overflow += remaining;
}

bool ptc_usage_timeline_apply_sample(
    PtcUsageTimelineTracker *tracker,
    PtcUsageTimelineDay *day,
    uint16_t day_index,
    uint16_t minute_of_day,
    uint8_t second_of_minute,
    uint64_t total_ns,
    int64_t captured_at,
    int64_t observed_at)
{
    uint32_t total_s;
    uint32_t cur_sod;
    uint32_t prev_sum;
    bool changed = false;
    if (!tracker || !day || minute_of_day >= 1440u || second_of_minute >= 60u ||
        total_ns > PTC_DAILY_SUMMARY_DAY_NS || captured_at <= 0 || observed_at < captured_at) {
        return false;
    }
    total_s = (uint32_t)(total_ns / NS_PER_SECOND);
    cur_sod = (uint32_t)minute_of_day * 60u + (uint32_t)second_of_minute;

    if (day->day_index != day_index) {
        memset(day, 0, sizeof(*day));
        day->day_index = day_index;
        changed = true;
    }

    prev_sum = sum_slots(day);
    if (total_s > day->total_seconds) {
        day->total_seconds = total_s;
        changed = true;
    }
    if (captured_at > day->last_captured_at) {
        day->last_captured_at = captured_at;
        changed = true;
    }
    if (observed_at > day->updated_at) {
        day->updated_at = observed_at;
        changed = true;
    }

    if (!tracker->initialized || tracker->day_index != day_index) {
        /* 首次采样或跨日首帧无法确定此前用量发生的具体时段，归入未分时段。 */
        uint32_t gap = day->total_seconds > prev_sum ? day->total_seconds - prev_sum : 0;
        if (gap > day->unattributed_seconds) {
            day->unattributed_seconds = gap;
            changed = true;
        }
        tracker->initialized = true;
        tracker->day_index = day_index;
        tracker->last_total_ns = total_ns;
        tracker->last_captured_at = captured_at;
        tracker->last_minute_of_day = minute_of_day;
        tracker->last_second_of_minute = second_of_minute;
        return changed;
    }

    {
        uint32_t prev_total_s = (uint32_t)(tracker->last_total_ns / NS_PER_SECOND);
        uint32_t prev_sod = (uint32_t)tracker->last_minute_of_day * 60u +
            (uint32_t)tracker->last_second_of_minute;
        int64_t wall_delta = captured_at - tracker->last_captured_at;

        if (total_s > prev_total_s) {
            uint32_t sec_delta = total_s - prev_total_s;
            bool continuous = wall_delta > 0 &&
                wall_delta <= PTC_USAGE_TIMELINE_MAX_INTERVAL_SECONDS &&
                cur_sod > prev_sod &&
                (int64_t)sec_delta <= wall_delta + 5;
            if (continuous) {
                uint32_t overflow = 0;
                uint32_t cur_sum;
                distribute_delta(day, prev_sod, cur_sod, sec_delta, &overflow);
                cur_sum = sum_slots(day);
                if (overflow > 0) {
                    uint32_t max_u = day->total_seconds > cur_sum ? day->total_seconds - cur_sum : 0;
                    uint64_t next_u = (uint64_t)day->unattributed_seconds + overflow;
                    day->unattributed_seconds = next_u > max_u ? max_u : (uint32_t)next_u;
                }
                changed = true;
            } else {
                uint32_t cur_sum = sum_slots(day);
                uint32_t max_u = day->total_seconds > cur_sum ? day->total_seconds - cur_sum : 0;
                uint64_t next_u = (uint64_t)day->unattributed_seconds + sec_delta;
                day->unattributed_seconds = next_u > max_u ? max_u : (uint32_t)next_u;
                changed = true;
            }
        }
        /* 确保 total_s 不会小于已记录槽之和（防范单日计数器异常回退后出现不一致）。 */
        {
            uint32_t cur_sum = sum_slots(day);
            if (day->total_seconds < cur_sum) day->total_seconds = cur_sum;
            if (day->unattributed_seconds > day->total_seconds - cur_sum)
                day->unattributed_seconds = day->total_seconds - cur_sum;
        }
        if (captured_at >= tracker->last_captured_at && total_ns >= tracker->last_total_ns) {
            tracker->last_total_ns = total_ns;
            tracker->last_captured_at = captured_at;
            tracker->last_minute_of_day = minute_of_day;
            tracker->last_second_of_minute = second_of_minute;
        } else if (captured_at > tracker->last_captured_at ||
                   (total_ns < tracker->last_total_ns && wall_delta > 0)) {
            /* 计数器或时钟出现回退，重新建立基线避免下次错误归因。 */
            tracker->last_total_ns = total_ns;
            tracker->last_captured_at = captured_at;
            tracker->last_minute_of_day = minute_of_day;
            tracker->last_second_of_minute = second_of_minute;
        }
    }
    return changed;
}

size_t ptc_usage_timeline_extract_spans(
    const PtcUsageTimelineDay *day,
    PtcUsageTimelineSpan *out,
    size_t max_spans)
{
    size_t count = 0;
    size_t i = 0;
    if (!day || !out || max_spans == 0) return 0;
    while (i < PTC_USAGE_TIMELINE_SLOTS && count < max_spans) {
        uint32_t active = 0;
        size_t start;
        if (day->slot_seconds[i] == 0) {
            ++i;
            continue;
        }
        start = i;
        while (i < PTC_USAGE_TIMELINE_SLOTS && day->slot_seconds[i] > 0) {
            active += day->slot_seconds[i];
            ++i;
        }
        out[count].start_minute = (uint16_t)(start * PTC_USAGE_TIMELINE_SLOT_MINUTES);
        out[count].end_minute = (uint16_t)(i * PTC_USAGE_TIMELINE_SLOT_MINUTES);
        out[count].active_seconds = active;
        ++count;
    }
    return count;
}
