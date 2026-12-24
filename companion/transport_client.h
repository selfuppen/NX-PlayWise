#ifndef PTC_COMPANION_TRANSPORT_CLIENT_H
#define PTC_COMPANION_TRANSPORT_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../common/rules/rules.h"
#include "../common/token/passcode.h"
#include "file_protocol.h"

typedef enum {
    PTC_TRANSPORT_NONE = 0,
    PTC_TRANSPORT_IPC = 1,
    PTC_TRANSPORT_FILE = 2,
} PtcCompanionTransportKind;

typedef enum {
    PTC_TRANSPORT_ROUTE_NONE = 0,
    PTC_TRANSPORT_ROUTE_IPC = 1,
    PTC_TRANSPORT_ROUTE_SD_QUEUE = 2,
    PTC_TRANSPORT_ROUTE_IPC_SD_RESULT = 3,
    PTC_TRANSPORT_ROUTE_LOCAL_SD_FLAG = 4,
} PtcCompanionTransportRoute;

typedef struct {
    bool (*connect)(void *ctx);
    PtcCompanionStatus (*submit)(void *ctx, const char *request_id, const char *json, void **wait_token);
    int (*event_status)(void *ctx, void *wait_token);
    PtcCompanionStatus (*get_result)(void *ctx, const char *request_id, char *out, size_t out_size);
    void (*close_wait)(void *ctx, void *wait_token);
    bool (*notify_storage_changed)(void *ctx);
} PtcCompanionIpcBackend;

typedef struct {
    PtcCompanionFileClient file;
    const PtcCompanionIpcBackend *ipc;
    void *ipc_ctx;
    PtcCompanionTransportKind active;
    char active_request_id[80];
    void *wait_token;
    int elapsed_ms;
    int next_file_poll_ms;
    int file_poll_delay_ms;
    PtcCompanionTransportRoute route;
    bool suspended;
} PtcCompanionTransportClient;

void ptc_companion_transport_init(PtcCompanionTransportClient *client, const char *app_root, PtcStorage *storage,
    const PtcCompanionIpcBackend *ipc, void *ipc_ctx);
PtcCompanionStatus ptc_companion_transport_submit_json(PtcCompanionTransportClient *client,
    const char *request_id, const char *json);
PtcCompanionStatus ptc_companion_transport_poll(PtcCompanionTransportClient *client, int elapsed_ms,
    int timeout_ms, char *out, size_t out_size);
void ptc_companion_transport_cancel(PtcCompanionTransportClient *client);
void ptc_companion_transport_set_suspended(PtcCompanionTransportClient *client, bool suspended);
bool ptc_companion_transport_notify_storage_changed(PtcCompanionTransportClient *client);
PtcCompanionTransportRoute ptc_companion_transport_route(const PtcCompanionTransportClient *client);
const char *ptc_companion_transport_route_label_zh(PtcCompanionTransportRoute route);
const char *ptc_companion_request_command_label_zh(const char *type);
PtcCompanionStatus ptc_companion_transport_submit_status(PtcCompanionTransportClient *client, const char *request_id, int64_t created_at);
PtcCompanionStatus ptc_companion_transport_submit_offline_code(PtcCompanionTransportClient *client, const char *request_id, int64_t created_at, const char *code);
PtcCompanionStatus ptc_companion_transport_submit_preview_offline_code(PtcCompanionTransportClient *client, const char *request_id, int64_t created_at, const char *code);
PtcCompanionStatus ptc_companion_transport_submit_set_today_limit(PtcCompanionTransportClient *client, const char *request_id, int64_t created_at, uint16_t minutes);
PtcCompanionStatus ptc_companion_transport_submit_add_today_minutes(PtcCompanionTransportClient *client, const char *request_id, int64_t created_at, uint16_t minutes);
PtcCompanionStatus ptc_companion_transport_submit_empty(PtcCompanionTransportClient *client, const char *request_id, int64_t created_at, const char *type);
PtcCompanionStatus ptc_companion_transport_submit_set_weekly_template(PtcCompanionTransportClient *client, const char *request_id, int64_t created_at, const PtcDayRule week[7]);
PtcCompanionStatus ptc_companion_transport_submit_set_holiday_policy(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, bool enabled, PtcDayRule holiday_rule, PtcDayRule makeup_workday_rule);
PtcCompanionStatus ptc_companion_transport_submit_set_scheduled_override(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const PtcScheduledOverride *scheduled_override);
PtcCompanionStatus ptc_companion_transport_submit_set_autonomy_policy(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const PtcAutonomyPolicy *policy);
PtcCompanionStatus ptc_companion_transport_submit_set_eye_care_policy(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const PtcEyeCarePolicy *policy);
PtcCompanionStatus ptc_companion_transport_submit_skip_eye_care_break(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, uint64_t break_id);
PtcCompanionStatus ptc_companion_transport_submit_set_bedtime_policy(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const PtcBedtimePolicy *policy, bool apply_immediately);
PtcCompanionStatus ptc_companion_transport_submit_set_school_policy(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const PtcSchoolPolicy *policy);
PtcCompanionStatus ptc_companion_transport_submit_school_skip(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, uint64_t window_instance_id, bool clear);
PtcCompanionStatus ptc_companion_transport_submit_skip_bedtime(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, uint64_t window_instance_id);
PtcCompanionStatus ptc_companion_transport_submit_clear_bedtime_skip(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, uint64_t window_instance_id);
PtcCompanionStatus ptc_companion_transport_submit_confirm_bedtime_requirements(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, bool official_setting_confirmed,
    bool overlay_risk_accepted, uint16_t confirmation_version, const char *environment_fingerprint);
PtcCompanionStatus ptc_companion_transport_submit_overlay_ready(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const char *release_id,
    const char *boot_id, const char *environment_fingerprint);

PtcCompanionStatus ptc_companion_transport_submit_set_dock_policy(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const PtcDockPolicy *policy);

PtcCompanionStatus ptc_companion_transport_submit_waive_dock_policy(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, uint16_t day_index);

PtcCompanionStatus ptc_companion_transport_submit_upsert_daily_passcode(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const PtcDailyPasscode *passcode);
PtcCompanionStatus ptc_companion_transport_submit_set_daily_passcode_enabled(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, uint32_t id, bool enabled);
PtcCompanionStatus ptc_companion_transport_submit_delete_daily_passcode(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, uint32_t id);
PtcCompanionStatus ptc_companion_transport_submit_log_activity_bg(PtcCompanionTransportClient *client,
    const char *request_id, int64_t created_at, const char *action,
    uint16_t minutes, const char *label);

#endif
