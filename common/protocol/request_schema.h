#ifndef PTC_REQUEST_SCHEMA_H
#define PTC_REQUEST_SCHEMA_H

#include <stdbool.h>
#include <stdint.h>

#include "../rules/rules.h"
#include "../token/passcode.h"
#include "error_code.h"
#include "request_type.h"
#include "../../third_party/cjson/cJSON.h"

#define PTC_ISSUE_OFFLINE_CODE_MAX_COUNT 5u

typedef struct {
    PtcRequestType type;
    char request_id[80];
    char type_text[40];
    int64_t created_at;
    char expected_rules_sha256[65];
    char code[80];
    uint16_t minutes;
    PtcDayRule week[7];
    bool holiday_enabled;
    PtcDayRule holiday_rule;
    PtcDayRule makeup_workday_rule;
    PtcScheduledOverride scheduled_override;
    PtcAutonomyPolicy autonomy_policy;
    PtcEyeCarePolicy eye_care_policy;
    PtcDockPolicy dock_policy;
    uint16_t config_groups;
    char config_stage_id[80];
    char config_sha256[65];
    uint16_t dock_expected_day_index;
    uint64_t eye_care_break_id;
    PtcBedtimePolicy bedtime_policy;
    PtcSchoolPolicy school_policy;
    uint64_t bedtime_window_instance_id;
    bool bedtime_apply_immediately;
    bool bedtime_official_setting_confirmed;
    bool bedtime_overlay_risk_accepted;
    uint16_t bedtime_confirmation_version;
    char environment_fingerprint[65];
    char overlay_release_id[65];
    char overlay_boot_id[65];
    char calendar_file_name[81];
    char calendar_sha256[65];
    char calendar_option_id[17];
    char calendar_catalog_sha256[65];
    PtcDailyPasscode passcode;
    struct {
        char action[40];
        uint16_t minutes;
        char label[PTC_PASSCODE_LABEL_SIZE];
    } activity_log;
    struct {
        uint16_t day_index;
        uint16_t minutes;
        uint8_t count;
    } issue_offline_code;
#ifdef PLAYWISE_DEVICE_LAB
    char lab_mode[32];
    char phase[32];
    char observation[32];
    char runtime_effect[32];
    char original_pause_state[8];
    char campaign_id[48];
    char campaign_slot[40];
    char game_slot[8];
    char official_pause_expected[16];
    bool context_confirmed;
    /* Set only in-process by the lab self-driver when it synthesizes a
       session_start; never parsed from external request JSON. Redirects the
       run's report into the advisory lab/selfdrive/ tree. */
    bool self_driven;
#endif
} PtcRequest;

PtcErrorCode ptc_request_parse(const char *text, PtcRequest *out);
bool ptc_request_id_is_valid(const char *request_id);
bool ptc_school_policy_decode(const cJSON *json, PtcSchoolPolicy *out);
cJSON *ptc_school_policy_encode(const PtcSchoolPolicy *policy);

#endif
