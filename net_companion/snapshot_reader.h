#ifndef PTC_NET_SNAPSHOT_READER_H
#define PTC_NET_SNAPSHOT_READER_H

#include "net_config.h"
#include "../common/protocol/request_type.h"
#include "../common/protocol/activity_history.h"
#include "../common/usage/daily_summary.h"
#include "../common/usage/usage_timeline.h"

#define PTC_NET_ACTIVITY_COUNT 30u
#define PTC_NET_RULES_BUFFER_SIZE 6145u

typedef struct {
    union {
        char rules[PTC_NET_RULES_BUFFER_SIZE];
        PtcDailySummaryRecord days[2][30];
        PtcUsageTimelineDay timeline[PTC_USAGE_TIMELINE_MAX_DAYS];
    } workspace;
    char chunk[4096];
    PtcActivityHistoryRecord activity[PTC_NET_ACTIVITY_COUNT];
} PtcNetSnapshotScratch;

bool ptc_net_compute_rules_sha256(PtcStorage *storage, const char *app_root, char out_hex[65]);
bool ptc_net_hash_rules(PtcStorage *storage, const char *app_root,
    char rules[PTC_NET_RULES_BUFFER_SIZE], size_t *length, char out_hex[65]);
bool ptc_net_build_dashboard_json(PtcStorage *storage, const char *app_root,
    const char *status_receipt, const PtcNetConfig *config, const char *device_id,
    int64_t server_time, PtcNetSnapshotScratch *scratch, char *out, size_t size);
bool ptc_net_build_usage_timeline_json(PtcStorage *storage, const char *app_root,
    uint16_t today, PtcNetSnapshotScratch *scratch, char *out, size_t size);
bool ptc_net_build_passcodes_json(PtcStorage *storage, const char *app_root,
    uint16_t today, PtcNetSnapshotScratch *scratch, char *out, size_t size);
bool ptc_net_build_redemptions_json(PtcStorage *storage, const char *app_root,
    uint16_t today, unsigned limit, PtcNetSnapshotScratch *scratch, char *out, size_t size);
bool ptc_net_build_activity_json(PtcStorage *storage, const char *app_root,
    unsigned limit, unsigned offset, PtcNetSnapshotScratch *scratch, char *out, size_t size);
bool ptc_net_build_calendars_json(PtcStorage *storage, const char *app_root,
    uint16_t today, uint16_t requested_year, PtcNetSnapshotScratch *scratch, char *out, size_t size);
bool ptc_net_receipt_validate(const char *receipt, const char *request_id, bool raw, PtcRequestType *type);

#endif
