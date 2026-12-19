#ifndef PTC_USAGE_TIMELINE_H
#define PTC_USAGE_TIMELINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PTC_USAGE_TIMELINE_SLOTS 48u
#define PTC_USAGE_TIMELINE_SLOT_MINUTES 30u
#define PTC_USAGE_TIMELINE_SLOT_MAX_SECONDS 1800u
#define PTC_USAGE_TIMELINE_MAX_DAYS 30u
#define PTC_USAGE_TIMELINE_DAY_SECONDS 86400u
#define PTC_USAGE_TIMELINE_MAX_INTERVAL_SECONDS 180
#define PTC_USAGE_TIMELINE_LINE_SIZE 640u
#define PTC_USAGE_TIMELINE_FILE_SIZE \
    (PTC_USAGE_TIMELINE_MAX_DAYS * PTC_USAGE_TIMELINE_LINE_SIZE + 1u)
#define PTC_USAGE_TIMELINE_CURRENT_FILE_SIZE \
    (2u * PTC_USAGE_TIMELINE_LINE_SIZE + 1u)

typedef struct {
    uint16_t day_index;
    uint32_t total_seconds;
    uint32_t unattributed_seconds;
    uint16_t slot_seconds[PTC_USAGE_TIMELINE_SLOTS];
    int64_t last_captured_at;
    int64_t updated_at;
} PtcUsageTimelineDay;

typedef struct {
    bool initialized;
    uint16_t day_index;
    uint64_t last_total_ns;
    int64_t last_captured_at;
    uint16_t last_minute_of_day;
    uint8_t last_second_of_minute;
} PtcUsageTimelineTracker;

typedef struct {
    uint16_t start_minute;
    uint16_t end_minute;
    uint32_t active_seconds;
} PtcUsageTimelineSpan;

bool ptc_usage_timeline_parse_line(const char *line, PtcUsageTimelineDay *out);
bool ptc_usage_timeline_format_line(
    char *out, size_t out_size, const PtcUsageTimelineDay *day);
void ptc_usage_timeline_merge(
    PtcUsageTimelineDay *stored, const PtcUsageTimelineDay *incoming);
/* 将可靠直读采样归因到 48 个半小时槽；长间隔、重启或异常跳变计入 unattributed_seconds。 */
bool ptc_usage_timeline_apply_sample(
    PtcUsageTimelineTracker *tracker,
    PtcUsageTimelineDay *day,
    uint16_t day_index,
    uint16_t minute_of_day,
    uint8_t second_of_minute,
    uint64_t total_ns,
    int64_t captured_at,
    int64_t observed_at);
size_t ptc_usage_timeline_extract_spans(
    const PtcUsageTimelineDay *day,
    PtcUsageTimelineSpan *out,
    size_t max_spans);

#endif
