#include "ui_state.h"
#include "ui_layout.h"
#include "ui_layout_internal.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../file_protocol.h"
#include "../../common/protocol/error_code.h"
#include "../../common/time/ptc_time.h"
#include "../../third_party/cjson/cJSON.h"

static bool rect_contains_row_cell(PtcUiRect rect, int cell_height, int x, int y)
{
    if (cell_height > rect.h) rect.h = cell_height;
    return ptc_ui_rect_contains(rect, x, y);
}

static bool rect_contains_with_padding(PtcUiRect rect, int padding, int x, int y)
{
    rect.x -= padding;
    rect.y -= padding;
    rect.w += padding * 2;
    rect.h += padding * 2;
    return ptc_ui_rect_contains(rect, x, y);
}

static PtcUiHit make_hit(PtcUiHitKind kind, int index)
{
    PtcUiHit hit;
    hit.kind = kind;
    hit.index = index;
    return hit;
}

/* Only the live entry supplies a target. Geometry queries remain side-effect free. */
static bool control_contains(PtcUiRect rect, int x, int y, PtcUiRect *target)
{
    if (!ptc_ui_rect_contains(rect, x, y)) return false;
    if (target) *target = rect;
    return true;
}

static PtcUiHit hit_test_overlay(const PtcUiModel *model, int x, int y, int64_t now, PtcUiRect *target)
{
    int i;
    if (model->overlay == PTC_UI_OVERLAY_UPGRADE_FLOW) {
        if (ptc_ui_upgrade_flow_busy(model)) return make_hit(PTC_UI_HIT_NONE, 0);
        if (model->upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_RECONFIRM_READY) {
            if (control_contains(ptc_ui_confirm_rect(model->overlay), x, y, target))
                return make_hit(PTC_UI_HIT_OVERLAY_CONFIRM, 0);
            if (control_contains(ptc_ui_cancel_rect(model->overlay), x, y, target))
                return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        } else if (model->upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_DONE ||
                   model->upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_FAILED) {
            if (control_contains(ptc_ui_upgrade_flow_close_rect(), x, y, target))
                return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->waiting && model->overlay == PTC_UI_OVERLAY_SCHEDULED)
        return make_hit(PTC_UI_HIT_NONE, 0);
    if (model->overlay == PTC_UI_OVERLAY_SUPPORT_GUIDE) {
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target) ||
            control_contains(ptc_ui_cancel_rect(model->overlay), x, y, target) ||
            ptc_ui_rect_contains(ptc_ui_settings_page_back_rect(), x, y))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        if (ptc_ui_rect_contains(ptc_ui_support_guide_refresh_rect(), x, y))
            return make_hit(PTC_UI_HIT_PARENT_REFRESH, 0);
        for (i = 0; i < 4; ++i)
            if (ptc_ui_rect_contains(ptc_ui_support_guide_step_rect(i), x, y))
                return make_hit(PTC_UI_HIT_SUPPORT_GUIDE_STEP, i);
        for (i = 0; i < 2; ++i)
            if (ptc_ui_rect_contains(ptc_ui_support_guide_nav_rect(i), x, y))
                return make_hit(i == 0 ? PTC_UI_HIT_HISTORY_PREV : PTC_UI_HIT_HISTORY_NEXT, 0);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_HOLIDAY_CALENDAR) {
        for (i = 0; i < 3; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_holiday_page_action_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_HOLIDAY_PAGE_ACTION, i);
            }
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_CALENDAR_MANAGER) {
        int tab = model->calendar_manager_tab;
        if (ptc_ui_rect_contains(ptc_ui_calendar_manager_back_rect(), x, y))
            return make_hit(PTC_UI_HIT_CALENDAR_MANAGER_NAV, PTC_UI_CALENDAR_BACK);
        for (i = 0; i < 3; ++i)
            if (ptc_ui_rect_contains(ptc_ui_calendar_manager_tab_rect(i), x, y))
                return make_hit(PTC_UI_HIT_CALENDAR_MANAGER_TAB, i);
        if (ptc_ui_rect_contains(ptc_ui_calendar_manager_shoulder_rect(-1), x, y))
            return make_hit(PTC_UI_HIT_CALENDAR_MANAGER_TAB, (tab + 2) % 3);
        if (ptc_ui_rect_contains(ptc_ui_calendar_manager_shoulder_rect(1), x, y))
            return make_hit(PTC_UI_HIT_CALENDAR_MANAGER_TAB, (tab + 1) % 3);
        for (i = 0; tab != 0 && i < ptc_ui_calendar_list_page_size(tab); ++i) {
            PtcUiRect row = tab == 1 ? ptc_ui_calendar_manager_row_rect(i) : ptc_ui_calendar_import_row_rect(i);
            if (ptc_ui_calendar_row_index(model, i) >= 0 && ptc_ui_rect_contains(row, x, y))
                return make_hit(PTC_UI_HIT_CALENDAR_MANAGER_ROW, i);
        }
        for (i = 0; i < PTC_UI_CALENDAR_ACTION_COUNT; ++i)
            if (ptc_ui_calendar_action_enabled(model, i, now) &&
                ptc_ui_rect_contains(ptc_ui_calendar_manager_nav_rect(tab, i), x, y))
                return make_hit(PTC_UI_HIT_CALENDAR_MANAGER_NAV, i);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_CALENDAR_FORMAT) {
        return control_contains(ptc_ui_cancel_rect(model->overlay), x, y, target)
            ? make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0) : make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_SETUP_PCTL_HELP) {
        if (control_contains(ptc_ui_cancel_rect(model->overlay), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        for (i = 0; i < 6; ++i)
            if (ptc_ui_rect_contains(ptc_ui_setup_pctl_step_rect(i), x, y))
                return make_hit(PTC_UI_HIT_SETUP_PCTL_STEP, i);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_CONFIG_BACKUP) {
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_CONFIG_BACKUP_FIELD, 15);
        for (int i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_config_backup_shoulder_rect(i), x, y))
                return make_hit(PTC_UI_HIT_CONFIG_BACKUP_FIELD, 16 + i);
        }
        for (int i = 0; i <= 21; ++i) {
            if (model->config_backup_tab == 0) {
                if (i != 16 && i != 17 && i != 13 && i != 15 && i != 18) continue;
            } else {
                if (i == 13 || i == 18) continue;
            }
            if (control_contains(ptc_ui_config_backup_field_rect(i), x, y, target))
                return make_hit(PTC_UI_HIT_CONFIG_BACKUP_FIELD, i);
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_HOME_DETAILS) {
        if (model->rules_dialog_open) {
            if (ptc_ui_rect_contains(ptc_ui_rules_dialog_close_rect(), x, y) ||
                !ptc_ui_rect_contains(ptc_ui_rules_dialog_rect(), x, y))
                return make_hit(PTC_UI_HIT_HOME_DETAILS_ACTION, 2);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        for (int i = 0; i < 3; ++i) {
            if (i == 1 && model->waiting) continue;
            if (i == 0 && model->home_details_page == 1 &&
                !ptc_ui_rect_contains(ptc_ui_home_details_body_rect(), x, y)) continue;
            if (control_contains(ptc_ui_home_details_action_rect(model, i), x, y, target))
                return make_hit(PTC_UI_HIT_HOME_DETAILS_ACTION, i);
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_NOTICE_DETAILS) {
        return control_contains(ptc_ui_cancel_rect(model->overlay), x, y, target)
            ? make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0) : make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_DAY_DECISION) {
        if (model->rules_dialog_open) {
            if (ptc_ui_rect_contains(ptc_ui_rules_dialog_close_rect(), x, y) ||
                !ptc_ui_rect_contains(ptc_ui_rules_dialog_rect(), x, y))
                return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        if (control_contains(ptc_ui_cancel_rect(model->overlay), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        if (ptc_ui_rect_contains(ptc_ui_rules_independent_tip_rect(model), x, y))
            return make_hit(PTC_UI_HIT_DAY_DECISION_REFRESH, 1);
        if (control_contains(ptc_ui_day_decision_refresh_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_DAY_DECISION_REFRESH, 0);
        if (ptc_ui_rect_contains(ptc_ui_day_decision_prev_rect(), x, y))
            return make_hit(PTC_UI_HIT_DAY_DECISION_PREV, 0);
        if (ptc_ui_rect_contains(ptc_ui_day_decision_next_rect(), x, y))
            return make_hit(PTC_UI_HIT_DAY_DECISION_NEXT, 0);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_ONLINE_UPDATE || model->overlay == PTC_UI_OVERLAY_SOFTWARE_INFO) {
        if (model->update_repo_qr_open) {
            for (i = 0; i < 2; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_update_repo_qr_source_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_SOFTWARE_INFO_REPO_SOURCE, i);
            }
            if (control_contains(ptc_ui_update_repo_qr_close_rect(), x, y, target) ||
                !ptc_ui_rect_contains(ptc_ui_update_repo_qr_dialog_rect(), x, y))
                return make_hit(PTC_UI_HIT_UPDATE_REPO_QR_CLOSE, 0);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_settings_page_back_rect(), x, y) ||
            control_contains(ptc_ui_advanced_back_rect(), x, y, target)) return make_hit(PTC_UI_HIT_UPDATE_ACTION, 12);
        if (model->update_notes_open) {
            if (control_contains(ptc_ui_settings_page_footer_rect(2), x, y, target)) return make_hit(PTC_UI_HIT_UPDATE_ACTION, 9);
            if (control_contains(ptc_ui_settings_page_primary_rect(), x, y, target)) return make_hit(PTC_UI_HIT_UPDATE_ACTION, 10);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        if (!model->update_busy && ptc_ui_rect_contains(ptc_ui_update_repo_qr_button_rect(), x, y))
            return make_hit(PTC_UI_HIT_UPDATE_REPO_QR_OPEN, 0);
        if (control_contains(ptc_ui_update_check_footer_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_UPDATE_CHECK_REFRESH, 0);
        if (ptc_ui_rect_contains(ptc_ui_update_notes_rect(), x, y)) return make_hit(PTC_UI_HIT_UPDATE_ACTION, 8);
        if (ptc_ui_rect_contains(ptc_ui_update_primary_rect(), x, y))
            return make_hit(PTC_UI_HIT_UPDATE_ACTION, ptc_ui_update_primary_action(model));
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_update_track_rect(i), x, y))
                return make_hit(PTC_UI_HIT_UPDATE_TRACK_OPTION, i);
        }
        for (i = 2; i <= 4; ++i) if (ptc_ui_rect_contains(ptc_ui_update_action_rect(i), x, y))
            return make_hit(PTC_UI_HIT_UPDATE_ACTION, i);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_UPDATE_BACKUPS) {
        if (ptc_ui_rect_contains(ptc_ui_settings_page_back_rect(), x, y) ||
            control_contains(ptc_ui_advanced_back_rect(), x, y, target)) return make_hit(PTC_UI_HIT_UPDATE_ACTION, 12);
        for (int i = 1; i < 4; ++i) if (control_contains(ptc_ui_settings_page_footer_rect(i), x, y, target))
            return make_hit(PTC_UI_HIT_UPDATE_ACTION, i == 1 ? 11 : (i == 2 ? 9 : 10));
        if (control_contains(ptc_ui_update_backup_action_rect(0), x, y, target))
            return make_hit(PTC_UI_HIT_UPDATE_ACTION, 13);
        if (control_contains(ptc_ui_update_backup_action_rect(1), x, y, target))
            return make_hit(PTC_UI_HIT_UPDATE_ACTION, 11);
        for (int i = 0; i < 4; ++i) if (ptc_ui_rect_contains(ptc_ui_update_backup_rect(i), x, y))
            return make_hit(PTC_UI_HIT_UPDATE_ACTION, i);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY) {
        if (model->activity_detail_open) {
            if (control_contains(ptc_ui_history_detail_prev_rect(), x, y, target))
                return make_hit(PTC_UI_HIT_HISTORY_DETAIL_PREV, 0);
            if (control_contains(ptc_ui_history_detail_next_rect(), x, y, target))
                return make_hit(PTC_UI_HIT_HISTORY_DETAIL_NEXT, 0);
            if (control_contains(ptc_ui_history_detail_close_rect(), x, y, target) ||
                !ptc_ui_rect_contains(ptc_ui_history_detail_dialog_rect(), x, y))
                return make_hit(PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target) ||
            control_contains(ptc_ui_settings_page_back_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        for (i = 0; i < 2; ++i)
            if (ptc_ui_rect_contains(ptc_ui_activity_tab_rect(i), x, y) ||
                ptc_ui_rect_contains(ptc_ui_activity_shoulder_rect(i), x, y))
                return make_hit(PTC_UI_HIT_ACTIVITY_TAB, i);
        if (model->activity_overlay_tab == 0) {
            int count = model->usage_history_range == 1 ? 30 : 7;
            int sel_offset = model->usage_history_selected_offset;
            if (sel_offset < 0) sel_offset = 0;
            if (sel_offset >= count) sel_offset = count - 1;
            for (i = 0; i < 2; ++i)
                if (ptc_ui_rect_contains(ptc_ui_usage_range_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_USAGE_RANGE, i);
            for (i = 0; i < count; ++i)
                if (ptc_ui_rect_contains(ptc_ui_usage_day_bar_rect(model->usage_history_range, i), x, y))
                    return make_hit(PTC_UI_HIT_USAGE_DAY, count - 1 - i);
            if (model->usage_days[sel_offset].timeline_available) {
                for (i = 0; i < (int)PTC_USAGE_TIMELINE_SLOTS; ++i) {
                    PtcUiRect sr = ptc_ui_usage_timeline_slot_rect(i);
                    sr.x -= 1;
                    sr.w += 2;
                    if (ptc_ui_rect_contains(sr, x, y))
                        return make_hit(PTC_UI_HIT_USAGE_TIMELINE_SLOT, i);
                }
            }
            if (control_contains(ptc_ui_settings_page_footer_rect(1), x, y, target))
                return make_hit(PTC_UI_HIT_HISTORY_PREV, 0);
            if (control_contains(ptc_ui_settings_page_footer_rect(2), x, y, target))
                return make_hit(PTC_UI_HIT_HISTORY_NEXT, 0);
            if (control_contains(ptc_ui_settings_page_primary_rect(), x, y, target))
                return make_hit(PTC_UI_HIT_USAGE_RANGE, model->usage_history_range == 1 ? 0 : 1);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        for (i = 0; i < PTC_UI_ACTIVITY_FILTER_COUNT; ++i)
            if (ptc_ui_rect_contains(ptc_ui_activity_filter_rect(i), x, y))
                return make_hit(PTC_UI_HIT_ACTIVITY_FILTER, i);
        {
            int visible = ptc_ui_activity_visible_count(model);
            for (i = 0; i < visible; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_activity_row_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_ACTIVITY_ROW, i);
            }
        }
        if (control_contains(ptc_ui_settings_page_footer_rect(1), x, y, target))
            return make_hit(PTC_UI_HIT_HISTORY_PREV, 0);
        if (control_contains(ptc_ui_settings_page_footer_rect(2), x, y, target))
            return make_hit(PTC_UI_HIT_HISTORY_NEXT, 0);
        if (control_contains(ptc_ui_settings_page_primary_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CONFIRM, 0);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY && model->redemption_detail_open) {
        if (control_contains(ptc_ui_history_detail_prev_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_HISTORY_DETAIL_PREV, 0);
        if (control_contains(ptc_ui_history_detail_next_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_HISTORY_DETAIL_NEXT, 0);
        if (control_contains(ptc_ui_history_detail_close_rect(), x, y, target) ||
            !ptc_ui_rect_contains(ptc_ui_history_detail_dialog_rect(), x, y))
            return make_hit(PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->overlay == PTC_UI_OVERLAY_CONFIRM &&
        (model->operation == PTC_UI_OPERATION_SET_TODAY_LIMIT ||
         model->operation == PTC_UI_OPERATION_ADD_TODAY_MINUTES ||
         model->operation == PTC_UI_OPERATION_DISABLE_TODAY_LIMIT ||
         model->operation == PTC_UI_OPERATION_RESTORE_TODAY_POLICY) &&
        ptc_ui_rect_contains(ptc_ui_quota_refresh_rect(), x, y))
        return make_hit(PTC_UI_HIT_QUOTA_REFRESH, 0);
    if (model->overlay != PTC_UI_OVERLAY_ALBUM_MANAGER &&
        control_contains(ptc_ui_confirm_rect(model->overlay), x, y, target)) {
        return make_hit(PTC_UI_HIT_OVERLAY_CONFIRM, 0);
    }
    if (model->overlay != PTC_UI_OVERLAY_CREDENTIAL_LEAVE &&
        control_contains(ptc_ui_cancel_rect(model->overlay), x, y, target)) {
        return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
    }
    if ((model->overlay == PTC_UI_OVERLAY_WEEKLY_LEAVE ||
         model->overlay == PTC_UI_OVERLAY_HOLIDAY_LEAVE ||
         model->overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE ||
         model->overlay == PTC_UI_OVERLAY_CREDENTIAL_LEAVE ||
         model->overlay == PTC_UI_OVERLAY_SCHEDULED ||
         model->overlay == PTC_UI_OVERLAY_AUTONOMY) &&
        control_contains(ptc_ui_discard_rect(model->overlay), x, y, target)) {
        return make_hit(PTC_UI_HIT_OVERLAY_DISCARD, 0);
    }
    switch (model->overlay) {
    case PTC_UI_OVERLAY_REDEMPTION_HISTORY: {
        int visible = ptc_ui_redemption_visible_count(model);
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        }
        for (i = 0; i < visible; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_redemption_row_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_REDEMPTION_ROW, i);
            }
        }
        if (ptc_ui_rect_contains(ptc_ui_redemption_history_prev_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_HISTORY_PREV, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_redemption_history_next_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_HISTORY_NEXT, 0);
        }
        break;
    }
    case PTC_UI_OVERLAY_BEDTIME_WINDOW:
    case PTC_UI_OVERLAY_BEDTIME_SPECIAL: {
        for (i = 0; i < 3; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_bedtime_overlay_field_rect(model->overlay, i), x, y))
                return make_hit(PTC_UI_HIT_BEDTIME_OVERLAY_FIELD, i);
        }
        bool presets_enabled = model->overlay == PTC_UI_OVERLAY_BEDTIME_WINDOW;
        if (model->overlay == PTC_UI_OVERLAY_BEDTIME_SPECIAL) {
            const PtcBedtimeSpecialRule *rule = model->bedtime_special_kind == 0
                ? &model->draft_bedtime_policy.holiday_rule
                : (model->bedtime_special_kind == 1
                    ? &model->draft_bedtime_policy.makeup_workday_rule
                    : &model->draft_bedtime_policy.scheduled_override.rule);
            presets_enabled = rule->mode == PTC_BEDTIME_OVERRIDE_CUSTOM;
        }
        if (presets_enabled) {
            for (i = 0; i < 5; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_bedtime_preset_rect(model->overlay, i), x, y))
                    return make_hit(PTC_UI_HIT_BEDTIME_PRESET, i);
            }
        }
        break;
    }
    case PTC_UI_OVERLAY_BEDTIME: {
        PtcUiRect dialog = ptc_ui_dialog_for(model->overlay);
        for (i = 0; i < 4; ++i) {
            PtcUiRect row = {dialog.x + 42, dialog.y + 118 + i * 70, dialog.w - 84, 56};
            if (ptc_ui_rect_contains(row, x, y)) return make_hit(PTC_UI_HIT_BEDTIME_OVERLAY_FIELD, i);
        }
        break;
    }
    case PTC_UI_OVERLAY_SCHEDULED:
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        }
        if (control_contains(ptc_ui_scheduled_refresh_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_PARENT_REFRESH, 0);
        }
        for (i = 0; i < 14; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_scheduled_quick_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_SCHEDULED_QUICK, i);
            }
        }
        for (i = 0; i < 4; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_scheduled_field_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_SCHEDULED_FIELD, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_AUTONOMY:
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        }
        if (control_contains(ptc_ui_scheduled_refresh_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_PARENT_REFRESH, 0);
        }
        for (i = 0; i < 4; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_autonomy_option_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_AUTONOMY_OPTION, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_EYE_CARE:
        for (i = 0; i < 9; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_eye_care_field_rect(i), x, y))
                return make_hit(PTC_UI_HIT_EYE_CARE_FIELD, i);
        }
        break;
    case PTC_UI_OVERLAY_MINUTE_EDITOR:
        if (model->numpad_purpose == PTC_UI_NUMPAD_MINUTES &&
            model->operation == PTC_UI_OPERATION_SET_TODAY_LIMIT) {
            if (ptc_ui_rect_contains(ptc_ui_today_limit_refresh_rect(), x, y))
                return make_hit(PTC_UI_HIT_TODAY_LIMIT_REFRESH, 0);
            for (i = 0; i < 2; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_today_mode_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_TODAY_MODE, i);
            }
        }
        if (model->today_limit_unlimited_draft &&
            model->operation == PTC_UI_OPERATION_SET_TODAY_LIMIT) break;
        if (model->numpad_purpose == PTC_UI_NUMPAD_MINUTES &&
            model->operation == PTC_UI_OPERATION_SET_TODAY_LIMIT) {
            for (i = 0; i < 5; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_today_quota_preset_rect(i), x, y)) {
                    return make_hit(PTC_UI_HIT_TODAY_QUOTA_PRESET, i);
                }
            }
        }
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_minute_editor_field_rect((PtcUiDurationField)i), x, y)) {
                return make_hit(PTC_UI_HIT_DURATION_FIELD, i);
            }
        }
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_minute_editor_quick_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_NUMPAD_QUICK, i);
            }
        }
        for (i = 0; i < 12; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_minute_editor_key_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_NUMPAD_KEY, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_PIN:
        for (i = 0; i < 10; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_pin_key_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PIN_KEY, i);
            }
        }
        if (control_contains(ptc_ui_pin_backspace_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_PIN_BACKSPACE, 0);
        }
        if (control_contains(ptc_ui_pin_confirm_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_PIN_CONFIRM, 0);
        }
        if (control_contains(ptc_ui_pin_cancel_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_PIN_CANCEL, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_pin_keyboard_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_PIN_KEYBOARD, 0);
        }
        break;
    case PTC_UI_OVERLAY_WEEKLY_BULK:
        for (i = 0; i < 2; ++i) {
            if (control_contains(ptc_ui_weekly_bulk_target_rect(i), x, y, target)) {
                return make_hit(PTC_UI_HIT_WEEKLY_BULK_TARGET, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_ALBUM_MANAGER:
        if (ptc_ui_rect_contains(ptc_ui_album_refresh_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_ALBUM_REFRESH, 0);
        }
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_album_action_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_ALBUM_ACTION, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_MINUTES:
        if (ptc_ui_rect_contains(ptc_ui_minutes_value_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_MINUTES_VALUE, 0);
        }
        if (control_contains(ptc_ui_minutes_dec_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_MINUTES_DEC, 0);
        }
        if (control_contains(ptc_ui_minutes_inc_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_MINUTES_INC, 0);
        }
        if (control_contains(ptc_ui_minutes_dec_large_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_MINUTES_DEC_LARGE, 0);
        }
        if (control_contains(ptc_ui_minutes_inc_large_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_MINUTES_INC_LARGE, 0);
        }
        break;
    case PTC_UI_OVERLAY_WEEKLY:
        for (i = 0; i < 7; ++i) {
            int weekday = ptc_ui_weekday_for_display_slot(i);
            if (model->draft_week[weekday].mode == PTC_RULE_MODE_LIMIT &&
                ptc_ui_rect_contains(ptc_ui_weekly_day_minutes_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_WEEKLY_MIN_INPUT, weekday);
            }
            if (ptc_ui_rect_contains(ptc_ui_weekly_day_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_WEEKLY_DAY, weekday);
            }
        }
        if (ptc_ui_rect_contains(ptc_ui_weekly_mode_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_WEEKLY_MODE, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_weekly_min_up_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_WEEKLY_MIN_UP, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_weekly_min_down_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_WEEKLY_MIN_DOWN, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_weekly_min_dec_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_WEEKLY_MIN_DEC, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_weekly_min_inc_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_WEEKLY_MIN_INC, 0);
        }
        if (model->draft_week[model->editor_index].mode == PTC_RULE_MODE_LIMIT &&
            ptc_ui_rect_contains(ptc_ui_weekly_min_input_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_WEEKLY_MIN_INPUT, model->editor_index);
        }
        break;
    case PTC_UI_OVERLAY_NUMPAD:
        if (model->numpad_purpose == PTC_UI_NUMPAD_OFFLINE_CODE) {
            for (i = 0; i < 2; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_numpad_mode_toggle_rect(i), x, y)) {
                    return make_hit(PTC_UI_HIT_NUMPAD_MODE_TOGGLE, i);
                }
            }
            if (model->numpad_code_stick_mode) break;
        }
        if (model->numpad_purpose == PTC_UI_NUMPAD_MINUTES ||
            model->numpad_purpose == PTC_UI_NUMPAD_WEEKLY_MINUTES ||
            model->numpad_purpose == PTC_UI_NUMPAD_HOLIDAY_MINUTES ||
            model->numpad_purpose == PTC_UI_NUMPAD_MAKEUP_MINUTES ||
            ptc_ui_numpad_is_date(model->numpad_purpose) ||
            ptc_ui_numpad_is_integer(model->numpad_purpose)) {
            for (i = 0; i < 4; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_numpad_quick_rect(i), x, y)) {
                    return make_hit(PTC_UI_HIT_NUMPAD_QUICK, i);
                }
            }
        }
        for (i = 0; i < 12; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_numpad_key_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_NUMPAD_KEY, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_CREDENTIAL:
        if (ptc_ui_rect_contains(ptc_ui_credential_input_rect(), x, y)) return make_hit(PTC_UI_HIT_CREDENTIAL_INPUT, 0);
        if (control_contains(ptc_ui_credential_random_rect(), x, y, target)) return make_hit(PTC_UI_HIT_CREDENTIAL_RANDOM, 0);
        if (model->credential_kind == 2 && control_contains(ptc_ui_credential_reveal_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_CREDENTIAL_REVEAL, 0);
        }
        if (model->credential_kind == 2 && control_contains(ptc_ui_credential_demo_rect(), x, y, target)) {
            return make_hit(PTC_UI_HIT_CREDENTIAL_DEMO, 0);
        }
        break;
    case PTC_UI_OVERLAY_PASSCODE_EDITOR:
        for (i = 0; i < 4; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_passcode_editor_minute_chip_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PASSCODE_EDITOR_MINUTE, i);
            }
        }
        for (i = 0; i < 5; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_passcode_editor_period_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PASSCODE_EDITOR_PERIOD, i);
            }
        }
        for (i = 0; i < 3; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_passcode_editor_day_filter_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PASSCODE_EDITOR_DAY_FILTER, i);
            }
        }
        for (i = 0; i < 5; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_passcode_editor_preset_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PASSCODE_EDITOR_PRESET, i);
            }
        }
        if (model->passcode_draft.id != 0u &&
            ptc_ui_rect_contains(ptc_ui_passcode_editor_delete_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_PASSCODE_EDITOR_FIELD, 12);
        }
        for (i = 0; i <= 10; ++i) {
            if (i == 2 || i == 3 || i == 8) continue;
            if (i == 10 && model->passcode_draft.period_kind != PTC_PASSCODE_PERIOD_INTERVAL) continue;
            if ((i == 4 || i == 7) && model->passcode_validity_preset != 4) continue;
            if (ptc_ui_rect_contains(ptc_ui_passcode_editor_field_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PASSCODE_EDITOR_FIELD, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_GRANT_MANAGER:
        for (i = 0; i < PTC_UI_GRANT_MANAGER_COUNT; ++i) {
            if (control_contains(ptc_ui_grant_manager_card_rect(i), x, y, target)) {
                return make_hit(PTC_UI_HIT_GRANT_MANAGER_CARD, i);
            }
        }
        break;
    case PTC_UI_OVERLAY_SHORTCUT_MANAGER:
        if (ptc_ui_rect_contains(ptc_ui_shortcut_disable_rect(), x, y)) return make_hit(PTC_UI_HIT_SHORTCUT_DISABLE, 0);
        for (i = 1; i < 3; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_shortcut_prefix_rect(i), x, y))
                return make_hit(PTC_UI_HIT_SHORTCUT_PREFIX, i);
        }
        for (i = 0; i < PTC_UI_SHORTCUT_PRESET_COUNT; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_shortcut_option_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_SHORTCUT_OPTION, i);
            }
        }
        if (ptc_ui_rect_contains(ptc_ui_shortcut_hint_rect(), x, y)) return make_hit(PTC_UI_HIT_SHORTCUT_HINT, 0);
        break;
    case PTC_UI_OVERLAY_LAN_REMOTE:
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        for (i = 0; i <= PTC_UI_LAN_REMOTE_REFRESH; ++i)
            if (ptc_ui_rect_contains(ptc_ui_lan_remote_action_rect(i), x, y))
                return make_hit(PTC_UI_HIT_LAN_REMOTE_ACTION, i);
        break;
    case PTC_UI_OVERLAY_NOTIFICATIONS:
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        if (ptc_ui_rect_contains(ptc_ui_notification_preload_rect(), x, y))
            return make_hit(PTC_UI_HIT_NOTIFICATION_PRELOAD, 0);
        for (i = 0; i < 2; ++i)
            if (ptc_ui_rect_contains(ptc_ui_notification_preview_tab_rect(i), x, y))
                return make_hit(PTC_UI_HIT_NOTIFICATION_PREVIEW, i);
        for (i = 0; i < PTC_UI_NOTIFICATION_OPTION_COUNT; ++i)
            if (ptc_ui_rect_contains(ptc_ui_notification_option_rect(i), x, y))
                return make_hit(PTC_UI_HIT_NOTIFICATION_OPTION, i);
        break;
    case PTC_UI_OVERLAY_THEME:
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        for (i = 0; i < 3; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_theme_option_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_THEME_OPTION, i);
            }
        }
        for (i = 0; i < 4; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_theme_style_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_THEME_OPTION, 3 + i);
            }
        }
        break;
    case PTC_UI_OVERLAY_LANGUAGE:
        if (control_contains(ptc_ui_advanced_back_rect(), x, y, target))
            return make_hit(PTC_UI_HIT_OVERLAY_CANCEL, 0);
        for (i = 0; i < 4; ++i) {
            if (control_contains(ptc_ui_language_option_rect(i), x, y, target))
                return make_hit(PTC_UI_HIT_LANGUAGE_OPTION, i);
        }
        break;
    case PTC_UI_OVERLAY_QR:
        break;
    case PTC_UI_OVERLAY_PARENT_EXPORT_RESULT:
    case PTC_UI_OVERLAY_WEEKLY_LEAVE:
    case PTC_UI_OVERLAY_CREDENTIAL_LEAVE:
    case PTC_UI_OVERLAY_CODE_RESULT:
    case PTC_UI_OVERLAY_AUTH_ERROR:
        if (ptc_ui_rect_contains(ptc_ui_auth_error_guide_rect(), x, y))
            return make_hit(PTC_UI_HIT_SUPPORT_GUIDE, 0);
        break;
    case PTC_UI_OVERLAY_SOFTWARE_INFO:
    case PTC_UI_OVERLAY_HOLIDAY_LEAVE:
    case PTC_UI_OVERLAY_SUPPORT_EVENT:
        break;
    case PTC_UI_OVERLAY_CONFIRM:
    case PTC_UI_OVERLAY_NONE:
    default:
        break;
    }
    /* Overlay is modal: taps on empty space do nothing, never fall through. */
    return make_hit(PTC_UI_HIT_NONE, 0);
}

static PtcUiHit child_action_hit(const PtcUiModel *model, int index, int64_t now)
{
    PtcUiHitKind kind = ptc_ui_child_action_kind(index);
    if (model->waiting) return make_hit(PTC_UI_HIT_NONE, 0);
    if (kind == PTC_UI_HIT_CHILD_BUFFER || kind == PTC_UI_HIT_CHILD_SUBMIT_CODE) {
        bool confirmed = ptc_ui_child_forecast_source(model, 0, now) == PTC_UI_CHILD_FORECAST_CONFIRMED;
        bool limited = confirmed && model->forecast[0].mode == PTC_RULE_MODE_LIMIT &&
            model->forecast[0].minutes < 1440;
        if (model->disable_flag_present || model->recovery_active || model->apply_pending_confirmation ||
            model->temporary_unlocked || (model->setup_phase[0] && strcmp(model->setup_phase, "active") != 0) ||
            (ptc_ui_status_is_fresh(model, now) && (model->dock_restriction_active ||
             model->unrestricted_today == 1 || model->eye_care_unlimited_capped || model->dock_unlimited_capped)) ||
            (confirmed && !limited)) return make_hit(PTC_UI_HIT_NONE, 0);
        if (kind == PTC_UI_HIT_CHILD_BUFFER && (!limited || !model->daily_buffer_available ||
            model->daily_buffer_claimed || !model->daily_buffer_minutes || strcmp(model->setup_phase, "active") != 0))
            return make_hit(PTC_UI_HIT_NONE, 0);
    }
    return make_hit(kind, 0);
}

static PtcUiHit hit_test(const PtcUiModel *model, int x, int y, int64_t now, PtcUiRect *target)
{
    int i;
    int count;
    if (!model) {
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (ptc_ui_busy_modal_blocks_input(model)) {
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (ptc_ui_update_badge_visible(model) && rect_contains_with_padding(ptc_ui_update_badge_rect(model), 4, x, y))
        return make_hit(PTC_UI_HIT_UPDATE_BADGE, 0);
    if (model->overlay != PTC_UI_OVERLAY_NONE) {
        return hit_test_overlay(model, x, y, now, target);
    }
    {
        PtcUiNoticeProjection notice;
        ptc_ui_project_notice(model, &notice);
        bool notice_visible = notice.visible &&
            (ptc_ui_operation_feedback_visible(model) || !ptc_ui_parent_status_alert_visible(model));
        if (notice_visible &&
            !(model->view == PTC_UI_PARENT && model->parent_page == PTC_UI_PARENT_SUPPORT &&
              model->diagnostic_status != PTC_UI_DIAGNOSTIC_IDLE) &&
            !(model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page == PTC_UI_PLAN_PAGE_DOCK)) {
            if (notice.has_details &&
                ptc_ui_rect_contains(ptc_ui_notice_details_rect_for_model(model), x, y)) {
                return make_hit(PTC_UI_HIT_NOTICE_DETAILS, 0);
            }
            if (ptc_ui_rect_contains(ptc_ui_notice_rect_for_model(model), x, y)) {
                return make_hit(PTC_UI_HIT_NONE, 0);
            }
        }
    }
    if (ptc_ui_header_language_visible(model) &&
        ptc_ui_rect_contains(ptc_ui_header_language_rect(), x, y)) {
        return make_hit(PTC_UI_HIT_LANGUAGE_SWITCH, 0);
    }
    if (model->view == PTC_UI_CHILD) {
        for (i = 0; i < (int)PTC_RESULT_FORECAST_DAYS; ++i) {
            if (control_contains(ptc_ui_child_forecast_day_rect(i, 1), x, y, target) &&
                ptc_ui_child_forecast_source(model, i, now) != PTC_UI_CHILD_FORECAST_UNKNOWN)
                return make_hit(PTC_UI_HIT_CHILD_FORECAST, i);
        }
        for (i = 0; i < 4; ++i) {
            if (control_contains(ptc_ui_child_action_rect(i), x, y, target))
                return child_action_hit(model, i, now);
        }
        if (control_contains(ptc_ui_child_refresh_rect(), x, y, target)) return make_hit(PTC_UI_HIT_CHILD_REFRESH, 0);
        if (ptc_ui_rect_contains(ptc_ui_child_footer_rect(0), x, y)) {
            if (model->header_language_focused) return make_hit(PTC_UI_HIT_LANGUAGE_SWITCH, 0);
            if (!model->child_actions_focused && model->child_forecast_focus > 0) {
                int offset = model->child_forecast_focus - 1;
                if (ptc_ui_child_forecast_source(model, offset, now) == PTC_UI_CHILD_FORECAST_UNKNOWN)
                    return make_hit(PTC_UI_HIT_NONE, 0);
                return make_hit(PTC_UI_HIT_CHILD_FORECAST, offset);
            }
            return child_action_hit(model, model->child_actions_focused ? model->child_action_focus : 0, now);
        }
        if (ptc_ui_rect_contains(ptc_ui_child_footer_rect(1), x, y)) {
            if (model->show_parent_shortcut_hint && model->custom_shortcut_enabled) {
                return make_hit(PTC_UI_HIT_CHILD_PARENT, 0);
            }
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_child_footer_rect(2), x, y)) {
            return make_hit(PTC_UI_HIT_CHILD_EXIT, 0);
        }
        /* Parent entry still uses the existing PIN flow. */
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->view == PTC_UI_SETUP) {
        if (model->setup_review_active) {
            for (i = 0; i < 4; ++i)
                if (ptc_ui_rect_contains(ptc_ui_setup_review_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_SETUP_PRIMARY, i);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        int step = model->setup_step > 0 ? model->setup_step : PTC_UI_SETUP_PREPARE;
        if (ptc_ui_rect_contains(ptc_ui_setup_back_rect(), x, y)) return make_hit(PTC_UI_HIT_SETUP_BACK, 0);
        if (step == PTC_UI_SETUP_PREPARE) {
            if (ptc_ui_rect_contains(ptc_ui_setup_pctl_help_rect(), x, y))
                return make_hit(PTC_UI_HIT_SETUP_PCTL_HELP, 0);
            for (i = 0; i < 4; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_setup_language_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_SETUP_LANGUAGE, i);
            }
            if (ptc_ui_rect_contains(ptc_ui_setup_time_help_rect(), x, y))
                return make_hit(PTC_UI_HIT_SETUP_TIME_HELP, 0);
        } else if (step == PTC_UI_SETUP_PARENT) {
            if (ptc_ui_rect_contains(ptc_ui_setup_notifications_rect(), x, y))
                return make_hit(PTC_UI_HIT_SETUP_NOTIFICATIONS, 0);
            if (ptc_ui_rect_contains(ptc_ui_setup_lan_remote_rect(), x, y))
                return make_hit(PTC_UI_HIT_SETUP_LAN_REMOTE, 0);
            if (ptc_ui_rect_contains(ptc_ui_setup_pin_rect(), x, y)) return make_hit(PTC_UI_HIT_SETUP_PIN, 0);
            for (i = 0; i < 3; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_setup_theme_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_SETUP_THEME_OPTION, i);
            }
            if (ptc_ui_rect_contains(ptc_ui_setup_shortcut_rect(), x, y))
                return make_hit(PTC_UI_HIT_SETUP_SHORTCUT, 0);
            if (ptc_ui_rect_contains(ptc_ui_setup_eye_care_rect(), x, y))
                return make_hit(PTC_UI_HIT_SETUP_EYE_CARE, 0);
            if (ptc_ui_rect_contains(ptc_ui_setup_bedtime_rect(), x, y))
                return make_hit(PTC_UI_HIT_SETUP_BEDTIME, 0);
            if (ptc_ui_rect_contains(ptc_ui_setup_more_rect(), x, y)) return make_hit(PTC_UI_HIT_SETUP_MORE, 0);
        } else if (step == PTC_UI_SETUP_CONFIRM && ptc_ui_rect_contains(ptc_ui_setup_skip_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_SETUP_SKIP, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_setup_primary_rect(), x, y)) return make_hit(PTC_UI_HIT_SETUP_PRIMARY, 0);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->view == PTC_UI_ERROR) {
        if (ptc_ui_rect_contains(ptc_ui_error_retry_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_ERROR_RETRY, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_error_back_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_ERROR_BACK, 0);
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->parent_page == PTC_UI_PARENT_TODAY) {
        for (i = 8; i <= 10; ++i)
            if (ptc_ui_rect_contains(ptc_ui_today_status_rect(i), x, y))
                return make_hit(PTC_UI_HIT_PARENT_CARD, i);
    }
    bool plan_subpage = !ptc_ui_parent_footer_shortcuts(model);
    bool compact_left = plan_subpage || ptc_ui_parent_footer_feedback(model);
    if (!plan_subpage) {
        if (ptc_ui_rect_contains(ptc_ui_parent_shoulder_hit_rect(0), x, y)) {
            return make_hit(PTC_UI_HIT_PARENT_PREV_PAGE, 0);
        }
        if (ptc_ui_rect_contains(ptc_ui_parent_shoulder_hit_rect(1), x, y)) {
            return make_hit(PTC_UI_HIT_PARENT_NEXT_PAGE, 0);
        }
        for (i = 0; i < PTC_UI_PARENT_PAGE_COUNT; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_parent_tab_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PARENT_TAB, i);
            }
        }
        if (!compact_left && ptc_ui_rect_contains(ptc_ui_parent_footer_rect(0), x, y)) {
            return make_hit(PTC_UI_HIT_PARENT_PREV_PAGE, 0);
        }
        if (!compact_left && ptc_ui_rect_contains(ptc_ui_parent_footer_rect(1), x, y)) {
            return make_hit(PTC_UI_HIT_PARENT_NEXT_PAGE, 0);
        }
    }
    if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page != PTC_UI_PLAN_PAGE_ROOT &&
        control_contains(ptc_ui_advanced_back_rect(), x, y, target)) {
        return make_hit(PTC_UI_HIT_PARENT_BACK, 0);
    }
    if (ptc_ui_rect_contains(compact_left ? ptc_ui_parent_subpage_footer_rect(0) :
                             ptc_ui_parent_footer_rect(2), x, y)) {
        return make_hit(PTC_UI_HIT_PARENT_BACK, 0);
    }
    if (control_contains(compact_left ? ptc_ui_parent_subpage_footer_rect(1) :
                         ptc_ui_parent_footer_rect(3), x, y, target)) {
        return make_hit(PTC_UI_HIT_PARENT_REFRESH, 0);
    }
    if (ptc_ui_parent_footer_status_visible(model) &&
        control_contains(ptc_ui_parent_status_footer_rect(model), x, y, target)) {
        return make_hit(PTC_UI_HIT_PARENT_STATUS, 0);
    }
    if (!plan_subpage && !model->waiting) {
        if (ptc_ui_rect_contains(ptc_ui_parent_footer_details_rect(), x, y))
            return make_hit(PTC_UI_HIT_HOME_DETAILS, 0);
        if (ptc_ui_rect_contains(ptc_ui_parent_footer_rules_rect(), x, y))
            return make_hit(PTC_UI_HIT_HOME_RULES, 0);
    }
    if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page == PTC_UI_PLAN_PAGE_DOCK) {
        for (i = 0; i < 4; ++i)
            if (ptc_ui_rect_contains(ptc_ui_dock_preset_rect(i), x, y)) return make_hit(PTC_UI_HIT_DOCK_PRESET, i);
        for (i = 0; i < 2; ++i)
            if (ptc_ui_rect_contains(ptc_ui_dock_step_rect(i), x, y)) return make_hit(PTC_UI_HIT_DOCK_STEP, i);
        if (ptc_ui_rect_contains(ptc_ui_dock_value_rect(), x, y)) return make_hit(PTC_UI_HIT_DOCK_VALUE, 0);
        for (i = 0; i <= 5; ++i)
            if (ptc_ui_rect_contains(ptc_ui_dock_field_rect(i), x, y)) return make_hit(PTC_UI_HIT_DOCK_FIELD, i);
        if (ptc_ui_rect_contains(ptc_ui_dock_field_rect(9), x, y)) return make_hit(PTC_UI_HIT_DOCK_FIELD, 9);
        if (model->eden_mode_controls) for (i = 7; i <= 8; ++i)
            if (ptc_ui_rect_contains(ptc_ui_dock_field_rect(i), x, y)) return make_hit(PTC_UI_HIT_DOCK_FIELD, i);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page == PTC_UI_PLAN_PAGE_WEEKLY) {
        for (i = 0; i < 7; ++i)
            if (ptc_ui_rect_contains(ptc_ui_weekly_day_rect(i), x, y))
                return make_hit(PTC_UI_HIT_WEEKLY_DAY, ptc_ui_weekday_for_display_slot(i));
        for (i = 0; i < 2; ++i)
            if (ptc_ui_rect_contains(ptc_ui_weekly_page_mode_segment_rect(i), x, y))
                return make_hit(PTC_UI_HIT_WEEKLY_MODE_SEG, i);
        if (ptc_ui_rect_contains(ptc_ui_weekly_page_mode_rect(), x, y)) return make_hit(PTC_UI_HIT_WEEKLY_MODE, model->editor_index);
        for (i = 0; i < 2; ++i)
            if (ptc_ui_rect_contains(ptc_ui_weekly_step_rect(i), x, y))
                return make_hit(PTC_UI_HIT_WEEKLY_STEP, i);
        if (ptc_ui_rect_contains(ptc_ui_weekly_page_minutes_rect(), x, y)) return make_hit(PTC_UI_HIT_WEEKLY_MIN_INPUT, model->editor_index);
        for (i = 0; i < 5; ++i)
            if (ptc_ui_rect_contains(ptc_ui_weekly_preset_rect(i), x, y))
                return make_hit(PTC_UI_HIT_WEEKLY_PRESET, i);
        if (control_contains(ptc_ui_weekly_save_rect(), x, y, target)) return make_hit(PTC_UI_HIT_WEEKLY_SAVE, 0);
        if (control_contains(ptc_ui_weekly_discard_rect(), x, y, target)) return make_hit(PTC_UI_HIT_WEEKLY_DISCARD, 0);
        if (control_contains(ptc_ui_weekly_bulk_rect(), x, y, target)) return make_hit(PTC_UI_HIT_WEEKLY_BULK, 0);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page == PTC_UI_PLAN_PAGE_HOLIDAY) {
        if (rect_contains_with_padding(ptc_ui_holiday_enable_rect(), 4, x, y)) {
            return make_hit(PTC_UI_HIT_HOLIDAY_ENABLE, 0);
        }
        for (i = 0; i < 2; ++i) {
            if (rect_contains_with_padding(ptc_ui_holiday_mode_rect(i), 4, x, y)) {
                return make_hit(PTC_UI_HIT_HOLIDAY_MODE, i);
            }
            if (ptc_ui_rect_contains(ptc_ui_holiday_minutes_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_HOLIDAY_MINUTES, i);
            }
        }
        if (ptc_ui_rect_contains(ptc_ui_holiday_manage_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_CALENDAR_MANAGER, 0);
        }
        for (i = 0; i < 6; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_holiday_card_rect(i), x, y)) {
                return make_hit(PTC_UI_HIT_PARENT_CARD, i);
            }
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page == PTC_UI_PLAN_PAGE_BEDTIME) {
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_block_primary_tab_rect(i), x, y) ||
                ptc_ui_rect_contains(ptc_ui_block_shoulder_key_rect(i), x, y))
                return make_hit(PTC_UI_HIT_BEDTIME_SECTION, i == 0
                    ? model->last_bedtime_sub_section : PTC_UI_BEDTIME_SCHOOL);
        }
        if (model->bedtime_section == PTC_UI_BEDTIME_SCHOOL) {
            for (i = 0; i < PTC_UI_SCHOOL_FIELD_COUNT; ++i)
                if (ptc_ui_school_field_visible(model, i) &&
                    !(i == PTC_UI_SCHOOL_CALENDAR && model->waiting) &&
                    ptc_ui_rect_contains(ptc_ui_school_field_rect(model, i), x, y))
                    return make_hit(PTC_UI_HIT_BEDTIME_FIELD, i);
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        for (i = 0; i <= PTC_UI_BEDTIME_SCHEDULED; ++i)
            if (ptc_ui_rect_contains(ptc_ui_bedtime_section_rect(i), x, y))
                return make_hit(PTC_UI_HIT_BEDTIME_SECTION, i);
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_bedtime_sub_shoulder_key_rect(i), x, y)) {
                int next = ((int)model->bedtime_section + (i == 1 ? 1 : 2)) % 3;
                return make_hit(PTC_UI_HIT_BEDTIME_SECTION, next);
            }
        }
        for (int i = 0; i < 2; ++i)
            if (ptc_ui_rect_contains(ptc_ui_bedtime_manage_rect(i), x, y))
                return make_hit(PTC_UI_HIT_BEDTIME_MANAGE, i);
        if (ptc_ui_rect_contains(ptc_ui_bedtime_master_switch_rect(), x, y)) {
            return make_hit(PTC_UI_HIT_BEDTIME_MASTER_SWITCH, 0);
        }
        int fields = model->bedtime_section == PTC_UI_BEDTIME_WEEKLY ? 19 :
            (model->bedtime_section == PTC_UI_BEDTIME_CALENDAR ? PTC_UI_BEDTIME_CALENDAR_FIELD_COUNT : 6);
        for (i = 0; i < fields; ++i) {
            if (model->bedtime_section == PTC_UI_BEDTIME_CALENDAR &&
                i == PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD && model->waiting) continue;
            if (ptc_ui_rect_contains(ptc_ui_bedtime_field_rect(model->bedtime_section, i), x, y)) {
                return make_hit(PTC_UI_HIT_BEDTIME_FIELD, i);
            }
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page == PTC_UI_PLAN_PAGE_EYE_CARE) {
        if (ptc_ui_rect_contains(ptc_ui_eye_care_page_master_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_MASTER, 0);
        for (int p = 0; p < 4; ++p) {
            if (ptc_ui_rect_contains(ptc_ui_eye_care_play_preset_rect(p), x, y))
                return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_PLAY_PRESET, p);
            if (ptc_ui_rect_contains(ptc_ui_eye_care_rest_preset_rect(p), x, y))
                return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_REST_PRESET, p);
        }
        if (ptc_ui_rect_contains(ptc_ui_eye_care_play_dec_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_PLAY_DEC, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_play_value_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_PLAY_VAL, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_play_inc_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_PLAY_INC, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_rest_dec_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_REST_DEC, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_rest_value_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_REST_VAL, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_rest_inc_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_REST_INC, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_page_rules_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_RULES, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_page_discard_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_DISCARD, 0);
        if (ptc_ui_rect_contains(ptc_ui_eye_care_page_save_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_SAVE, 0);
        if (strcmp(model->eye_care_phase, "resting") == 0 &&
            ptc_ui_rect_contains(ptc_ui_eye_care_page_skip_rect(), x, y))
            return make_hit(PTC_UI_HIT_EYE_CARE_PAGE_SKIP, 0);
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page == PTC_UI_PLAN_PAGE_ROOT) {
        if (model->forecast_available) {
            for (i = 0; i < 7; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_forecast_day_row_rect(i), x, y)) {
                    return make_hit(PTC_UI_HIT_FORECAST_DAY, i);
                }
            }
        }
    }
    if (model->parent_page == PTC_UI_PARENT_SUPPORT) {
        if (ptc_ui_rect_contains(ptc_ui_support_guide_rect(), x, y))
            return make_hit(PTC_UI_HIT_SUPPORT_GUIDE, 0);
        for (i = 0; i < model->recent_event_count; ++i) {
            if (rect_contains_row_cell(ptc_ui_support_event_rect(i), 42, x, y)) {
                return make_hit(PTC_UI_HIT_SUPPORT_EVENT, model->recent_event_count - 1 - i);
            }
        }
    }
    if (model->parent_page == PTC_UI_PARENT_SETTINGS) {
        if (ptc_ui_rect_contains(ptc_ui_settings_language_rect(), x, y))
            return make_hit(PTC_UI_HIT_PARENT_CARD, 6);
        if (ptc_ui_rect_contains(ptc_ui_settings_lan_rect(), x, y))
            return make_hit(PTC_UI_HIT_PARENT_CARD, 7);
        if (ptc_ui_rect_contains(ptc_ui_settings_help_cta_rect(), x, y)) {
            int selected = model->selected_index;
            return make_hit(PTC_UI_HIT_PARENT_CARD, selected >= 0 && selected <= 7 ? selected : 0);
        }
    }
    if (model->parent_page == PTC_UI_PARENT_GRANT) {
        int active_mode = ptc_ui_grant_hub_active_mode(model);
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_grant_type_tab_rect(i), x, y) ||
                ptc_ui_rect_contains(ptc_ui_grant_type_shoulder_key_rect(i), x, y))
                return make_hit(PTC_UI_HIT_GRANT_TYPE_TAB, i);
        }
        if (active_mode == 3) {
            for (i = 0; i < 3; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_passcode_action_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_PASSCODE_ACTION, i);
            }
            for (i = 0; i < (int)model->passcodes.count && i < (int)PTC_PASSCODE_MAX_COUNT; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_passcode_row_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_PASSCODE_ROW, i);
            }
            return make_hit(PTC_UI_HIT_NONE, 0);
        }
        for (i = 0; i < 3; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_grant_hub_mode_rect(i), x, y))
                return make_hit(PTC_UI_HIT_GRANT_HUB_MODE, i);
        }
        for (i = 0; i < 2; ++i) {
            if (ptc_ui_rect_contains(ptc_ui_grant_aux_rect(i), x, y))
                return make_hit(PTC_UI_HIT_GRANT_AUX, i);
        }
        if (active_mode == 0) {
            if (ptc_ui_rect_contains(ptc_ui_qr_reveal_rect(), x, y) ||
                ptc_ui_rect_contains(ptc_ui_qr_code_rect(), x, y))
                return make_hit(PTC_UI_HIT_QR_REVEAL, 0);
        } else if (active_mode == 1) {
            for (i = 0; i < 2; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_grant_offline_source_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_GRANT_OFFLINE_SOURCE, i);
            }
            if (ptc_ui_rect_contains(ptc_ui_qr_export_rect(), x, y))
                return make_hit(PTC_UI_HIT_QR_EXPORT, 0);
        } else if (active_mode == 2) {
            for (i = 0; i < 3; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_grant_local_date_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_GRANT_LOCAL_DATE, i);
            }
            for (i = 0; i < 5; ++i) {
                if (ptc_ui_rect_contains(ptc_ui_grant_preset_rect(i), x, y))
                    return make_hit(PTC_UI_HIT_GRANT_PRESET, i);
            }
            if (ptc_ui_rect_contains(ptc_ui_grant_adjust_rect(0), x, y))
                return make_hit(PTC_UI_HIT_GRANT_ADJUST, 0);
            if (!model->waiting && ptc_ui_rect_contains(ptc_ui_grant_generate_rect(), x, y))
                return make_hit(PTC_UI_HIT_GRANT_GENERATE, 0);
        }
        return make_hit(PTC_UI_HIT_NONE, 0);
    }
    count = ptc_ui_parent_action_count(model->parent_page);
    for (i = 0; i < count; ++i) {
        PtcUiRect card_rect = model->parent_page == PTC_UI_PARENT_SUPPORT
            ? ptc_ui_support_card_rect(i)
            : (model->parent_page == PTC_UI_PARENT_TODAY ? ptc_ui_today_card_rect(i) :
               (model->parent_page == PTC_UI_PARENT_PLAN ? ptc_ui_plan_card_rect(i) :
                (model->parent_page == PTC_UI_PARENT_SETTINGS ? ptc_ui_settings_card_rect(i) : ptc_ui_parent_card_rect(i))));
        if (model->parent_page == PTC_UI_PARENT_TODAY &&
            ((model->disable_flag_present && i != 6 && i != 7) || model->waiting ||
             (i == 3 && ptc_ui_status_is_fresh(model, now) &&
              !model->today_override_present) ||
             ptc_ui_today_action_unavailable_reason(model, i, now))) continue;
        if (model->parent_page == PTC_UI_PARENT_TODAY && i == 1) {
            for (int option = 0; option < 4; ++option) {
                if (ptc_ui_rect_contains(ptc_ui_today_quick_add_rect(option), x, y))
                    return make_hit(PTC_UI_HIT_QUICK_ADD_OPTION, option);
            }
            continue;
        }
        if ((model->parent_page != PTC_UI_PARENT_SUPPORT ||
             (ptc_ui_safety_action_visible(model, i) &&
              ptc_ui_safety_action_available(model, i) != PTC_UI_ACTION_DISABLED)) &&
            control_contains(card_rect, x, y, target)) {
            return make_hit(PTC_UI_HIT_PARENT_CARD, i);
        }
    }
    return make_hit(PTC_UI_HIT_NONE, 0);
}

PtcUiHit ptc_ui_hit_test_at(const PtcUiModel *model, int x, int y, int64_t now)
{
    return hit_test(model, x, y, now, NULL);
}

PtcUiHit ptc_ui_hit_test(const PtcUiModel *model, int x, int y)
{
    PtcUiRect target = {0};
    PtcUiHit hit = hit_test(model, x, y, (int64_t)time(NULL), &target);
#ifdef __SWITCH__
    if (hit.kind == PTC_UI_HIT_NONE || model->waiting) target = (PtcUiRect){0};
    ptc_ui_note_touch(target);
#endif
    return hit;
}
