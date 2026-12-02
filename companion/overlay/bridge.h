#ifndef PTC_OVERLAY_BRIDGE_H
#define PTC_OVERLAY_BRIDGE_H

#include <stdbool.h>

#include "../transport_client.h"
#include "../switch_ipc_client.h"
#include "../result_summary.h"

typedef struct {
    PtcCompanionTransportClient transport;
#ifdef __SWITCH__
    PtcSwitchIpcClient ipc;
#endif
    char request_id[PTC_COMPANION_REQUEST_ID_SIZE];
    char result_json[8192];
    PtcCompanionResultSummary summary;
    int elapsed_ms;
    bool waiting;
    PtcCompanionStatus last_status;
} PtcOverlayBridge;

typedef enum {
    PTC_OVERLAY_PARENT_ADD_MINUTES = 0,
    PTC_OVERLAY_PARENT_UNLIMITED,
    PTC_OVERLAY_PARENT_SKIP_BEDTIME,
    PTC_OVERLAY_PARENT_SKIP_EYE_CARE,
    PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP,
    PTC_OVERLAY_PARENT_DISABLE_BEDTIME,
    PTC_OVERLAY_PARENT_RESTORE_SNAPSHOT,
    PTC_OVERLAY_PARENT_WAIVE_DOCK,
    PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP,
    PTC_OVERLAY_PARENT_ACTION_COUNT
} PtcOverlayParentAction;

const char *ptc_overlay_parent_action_unavailable_reason(
    const PtcCompanionResultSummary *summary, PtcOverlayParentAction action);
uint64_t ptc_overlay_parent_skip_instance_id(const PtcCompanionResultSummary *summary);

void ptc_overlay_bridge_init(PtcOverlayBridge *bridge, const char *app_root, PtcStorage *storage);
void ptc_overlay_bridge_exit(PtcOverlayBridge *bridge);
PtcCompanionStatus ptc_overlay_bridge_submit(
    PtcOverlayBridge *bridge,
    const char *code,
    int64_t created_at,
    uint16_t random16,
    const PtcCompanionResultSummary *preview);
PtcCompanionStatus ptc_overlay_bridge_preview(PtcOverlayBridge *bridge, const char *code, int64_t created_at, uint16_t random16);
PtcCompanionStatus ptc_overlay_bridge_submit_status(PtcOverlayBridge *bridge, int64_t created_at, uint16_t random16);
PtcCompanionStatus ptc_overlay_bridge_submit_overlay_ready(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16, const char *release_id,
    const char *boot_id, const char *environment_fingerprint);
PtcCompanionStatus ptc_overlay_bridge_skip_bedtime(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16, uint64_t window_instance_id);
PtcCompanionStatus ptc_overlay_bridge_waive_dock(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16, uint16_t day_index);
PtcCompanionStatus ptc_overlay_bridge_skip_eye_care(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16, uint64_t break_id);
PtcCompanionStatus ptc_overlay_bridge_clear_bedtime_skip(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16, uint64_t window_instance_id);
PtcCompanionStatus ptc_overlay_bridge_disable_bedtime(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16);
PtcCompanionStatus ptc_overlay_bridge_add_today_minutes(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16, uint16_t minutes);
PtcCompanionStatus ptc_overlay_bridge_disable_today_limit(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16);
PtcCompanionStatus ptc_overlay_bridge_restore_install_snapshot(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16);
PtcCompanionStatus ptc_overlay_bridge_claim_daily_buffer(PtcOverlayBridge *bridge,
    int64_t created_at, uint16_t random16);

PtcCompanionStatus ptc_overlay_bridge_poll(PtcOverlayBridge *bridge, int elapsed_ms, int timeout_ms);
PtcCompanionTransportRoute ptc_overlay_bridge_transport_state(const PtcOverlayBridge *bridge);
const char *ptc_overlay_bridge_transport_label(const PtcOverlayBridge *bridge);
const char *ptc_overlay_bridge_error_message_zh(const PtcOverlayBridge *bridge);
bool ptc_overlay_bridge_status_succeeded(const PtcOverlayBridge *bridge);
bool ptc_overlay_bridge_offline_code_succeeded(const PtcOverlayBridge *bridge);
bool ptc_overlay_bridge_preview_succeeded(const PtcOverlayBridge *bridge);

const char *ptc_overlay_rule_source_label(const char *source);
typedef struct {
    char compact[160];
    char detail[256];
    int rest_seconds; /* -1 means no confirmed rest countdown. */
    bool warning;
} PtcOverlayEyeCareDisplay;

/* Only rest uses elapsed time; play minutes always come from the backend. */
void ptc_overlay_project_eye_care(const PtcCompanionResultSummary *summary,
    bool snapshot_usable, int64_t age_seconds, PtcOverlayEyeCareDisplay *out);
void ptc_overlay_format_child_quota_parts(
    const PtcCompanionResultSummary *summary,
    char *label_out, size_t label_size,
    char *val_out, size_t val_size,
    char *note_out, size_t note_size);
void ptc_overlay_format_child_restriction_guidance(
    const PtcCompanionResultSummary *summary,
    char *out, size_t out_size);
void ptc_overlay_format_child_restriction_summary(
    const PtcCompanionResultSummary *summary,
    char *out, size_t out_size);
void ptc_overlay_format_child_restriction_detail(
    const PtcCompanionResultSummary *summary,
    char *out, size_t out_size);
void ptc_overlay_format_child_buffer_status(
    const PtcCompanionResultSummary *summary,
    char *out, size_t out_size);
void ptc_overlay_format_dock_usage(const PtcCompanionResultSummary *summary,
    char *out, size_t out_size);

#endif

