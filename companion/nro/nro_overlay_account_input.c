#include "nro_app_internal.h"

void handle_config_backup_input(UiState *ui, u64 down)
{
    int sel = ui->model.overlay_selection;
    if (down & HidNpadButton_B) {
        ptc_audio_play(PTC_SE_CANCEL);
        config_backup_action(ui, 15);
    } else if (down & HidNpadButton_X) {
        ptc_audio_play(PTC_SE_CONFIRM);
        config_backup_action(ui, 18);
    } else if (down & HidNpadButton_Y) {
        ptc_audio_play(PTC_SE_CONFIRM);
        open_config_backup(ui);
    } else if (down & HidNpadButton_L) {
        ptc_audio_play(PTC_SE_TAB);
        ui->model.config_backup_tab = 0;
        if (sel != 15 && sel != 16 && sel != 17) ui->model.overlay_selection = 13;
    } else if (down & HidNpadButton_R) {
        ptc_audio_play(PTC_SE_TAB);
        ui->model.config_backup_tab = 1;
        if (sel != 15 && sel != 16 && sel != 17) ui->model.overlay_selection = 14;
    } else if (down & HidNpadButton_Up) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (ui->model.config_backup_tab == 0) {
            if (sel == 16 || sel == 17) ui->model.overlay_selection = 15;
            else if (sel == 13) ui->model.overlay_selection = 16;
            else if (sel == 18) ui->model.overlay_selection = 17;
            else if (sel == 15) ui->model.overlay_selection = 13;
            else ui->model.overlay_selection = 13;
        } else {
            if (sel == 16 || sel == 17) ui->model.overlay_selection = 15;
            else if (sel == 0) ui->model.overlay_selection = 16;
            else if (sel == 1) ui->model.overlay_selection = 17;
            else if (sel == 2) ui->model.overlay_selection = 0;
            else if (sel == 3) ui->model.overlay_selection = 1;
            else if (sel == 4) ui->model.overlay_selection = 2;
            else if (sel == 5) ui->model.overlay_selection = 3;
            else if (sel == 6) ui->model.overlay_selection = 4;
            else if (sel == 7) ui->model.overlay_selection = 5;
            else if (sel == 8) ui->model.overlay_selection = 6;
            else if (sel == 9) ui->model.overlay_selection = 8;
            else if (sel == 10) ui->model.overlay_selection = 20;
            else if (sel == 21) ui->model.overlay_selection = 20;
            else if (sel == 20) ui->model.overlay_selection = 7;
            else if (sel == 11) ui->model.overlay_selection = 10;
            else if (sel == 12) ui->model.overlay_selection = 21;
            else if (sel == 19) ui->model.overlay_selection = 9;
            else if (sel == 14) ui->model.overlay_selection = 12;
            else if (sel == 15) ui->model.overlay_selection = 14;
            else ui->model.overlay_selection = 14;
        }
    } else if (down & HidNpadButton_Down) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (ui->model.config_backup_tab == 0) {
            if (sel == 16 || sel == 17) ui->model.overlay_selection = 13;
            else if (sel == 13 || sel == 18) ui->model.overlay_selection = 15;
            else if (sel == 15) ui->model.overlay_selection = 16;
            else ui->model.overlay_selection = 13;
        } else {
            if (sel == 16) ui->model.overlay_selection = 0;
            else if (sel == 17) ui->model.overlay_selection = 1;
            else if (sel == 0) ui->model.overlay_selection = 2;
            else if (sel == 1) ui->model.overlay_selection = 3;
            else if (sel == 2) ui->model.overlay_selection = 4;
            else if (sel == 3) ui->model.overlay_selection = 5;
            else if (sel == 4) ui->model.overlay_selection = 6;
            else if (sel == 5) ui->model.overlay_selection = 7;
            else if (sel == 6) ui->model.overlay_selection = 8;
            else if (sel == 7) ui->model.overlay_selection = 20;
            else if (sel == 20) ui->model.overlay_selection = 21;
            else if (sel == 8) ui->model.overlay_selection = 9;
            else if (sel == 9) ui->model.overlay_selection = 19;
            else if (sel == 10) ui->model.overlay_selection = 11;
            else if (sel == 21) ui->model.overlay_selection = 12;
            else if (sel == 19 || sel == 11 || sel == 12) ui->model.overlay_selection = 14;
            else if (sel == 14) ui->model.overlay_selection = 15;
            else if (sel == 15) ui->model.overlay_selection = 16;
            else ui->model.overlay_selection = 14;
        }
    } else if (down & HidNpadButton_Left) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel == 17) ui->model.overlay_selection = 16;
        else if (sel == 18 && ui->model.config_backup_tab == 0) ui->model.overlay_selection = 13;
        else if (ui->model.config_backup_tab == 1) {
            if (sel == 1) ui->model.overlay_selection = 0;
            else if (sel == 3) ui->model.overlay_selection = 2;
            else if (sel == 5) ui->model.overlay_selection = 4;
            else if (sel == 7) ui->model.overlay_selection = 6;
            else if (sel == 20) ui->model.overlay_selection = 8;
            else if (sel == 10) ui->model.overlay_selection = 9;
            else if (sel == 21) ui->model.overlay_selection = 10;
            else if (sel == 11) ui->model.overlay_selection = 19;
            else if (sel == 12) ui->model.overlay_selection = 11;
            else if (sel == 14) ui->model.overlay_selection = 12;
        }
    } else if (down & HidNpadButton_Right) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel == 16) ui->model.overlay_selection = 17;
        else if (sel == 13 && ui->model.config_backup_tab == 0) ui->model.overlay_selection = 18;
        else if (ui->model.config_backup_tab == 1) {
            if (sel == 0) ui->model.overlay_selection = 1;
            else if (sel == 2) ui->model.overlay_selection = 3;
            else if (sel == 4) ui->model.overlay_selection = 5;
            else if (sel == 6) ui->model.overlay_selection = 7;
            else if (sel == 8) ui->model.overlay_selection = 20;
            else if (sel == 9) ui->model.overlay_selection = 10;
            else if (sel == 10) ui->model.overlay_selection = 21;
            else if (sel == 19) ui->model.overlay_selection = 11;
            else if (sel == 11) ui->model.overlay_selection = 12;
            else if (sel == 1 || sel == 3 || sel == 5 || sel == 7 || sel == 8 || sel == 21 || sel == 12) ui->model.overlay_selection = 14;
        }
    } else if (down & (HidNpadButton_A | HidNpadButton_Plus)) {
        ptc_audio_play(PTC_SE_CONFIRM);
        if (sel == 16) {
            ui->model.config_backup_tab = 0;
            ui->model.overlay_selection = 13;
        } else if (sel == 17) {
            ui->model.config_backup_tab = 1;
            ui->model.overlay_selection = 14;
        } else {
            config_backup_action(ui, sel);
        }
    }
    return;
}

static void switch_activity_tab(PtcUiModel *model, int tab)
{
    model->activity_overlay_tab = tab == 1 ? 1 : 0;
    if (model->activity_overlay_tab == 0) {
        model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
        model->activity_focus_index = 0;
    } else {
        if (model->activity_history_filter < 0 ||
            model->activity_history_filter >= PTC_UI_ACTIVITY_FILTER_COUNT) {
            model->activity_history_filter = 0;
        }
        model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
        model->activity_focus_index = model->activity_history_filter;
    }
}

static void handle_activity_history_overlay_input(UiState *ui, u64 down)
{
    PtcUiModel *model = &ui->model;
    if (model->activity_overlay_tab == 1 && model->activity_detail_open) {
        if (down & (HidNpadButton_B | HidNpadButton_A)) {
            ptc_audio_play(PTC_SE_CANCEL);
            model->activity_detail_open = false;
        } else if (down & (HidNpadButton_Left | HidNpadButton_ZL)) {
            if (ptc_ui_activity_step_detail(model, -1)) ptc_audio_play(PTC_SE_STEP);
        } else if (down & (HidNpadButton_Right | HidNpadButton_ZR)) {
            if (ptc_ui_activity_step_detail(model, 1)) ptc_audio_play(PTC_SE_STEP);
        }
        return;
    }
    if (down & HidNpadButton_B) {
        ptc_ui_cancel_overlay(model);
        return;
    }
    if (down & HidNpadButton_L) {
        ptc_audio_play(PTC_SE_TAB);
        model->activity_detail_open = false;
        switch_activity_tab(model, 0);
        return;
    }
    if (down & HidNpadButton_R) {
        ptc_audio_play(PTC_SE_TAB);
        model->activity_detail_open = false;
        switch_activity_tab(model, 1);
        return;
    }

    if (model->activity_overlay_tab == 0) {
        int range_count = model->usage_history_range == 1 ? 30 : 7;
        int sel_offset = model->usage_history_selected_offset;
        if (sel_offset < 0) sel_offset = 0;
        if (sel_offset >= range_count) sel_offset = range_count - 1;
        bool has_timeline = model->usage_days[sel_offset].timeline_available;

        /* Tab 0 (Usage Stats) global shortcuts */
        if (down & HidNpadButton_ZL) {
            ptc_audio_play(PTC_SE_FOCUS);
            ptc_ui_step_usage_day(model, 1);
            int next_off = model->usage_history_selected_offset;
            if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE &&
                !model->usage_days[next_off].timeline_available) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
                model->activity_focus_index = 0;
            }
            return;
        }
        if (down & HidNpadButton_ZR) {
            ptc_audio_play(PTC_SE_FOCUS);
            ptc_ui_step_usage_day(model, -1);
            int next_off = model->usage_history_selected_offset;
            if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE &&
                !model->usage_days[next_off].timeline_available) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
                model->activity_focus_index = 0;
            }
            return;
        }
        if (down & HidNpadButton_Y) {
            ptc_audio_play(PTC_SE_TAB);
            ptc_ui_toggle_usage_range(model);
            if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_RANGE)
                model->activity_focus_index = model->usage_history_range;
            else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE &&
                     !model->usage_days[model->usage_history_selected_offset].timeline_available) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
                model->activity_focus_index = 0;
            }
            return;
        }

        /* Tab 0 directional navigation: TABS <-> RANGE <-> MAIN <-> TIMELINE <-> FOOTER */
        if (down & HidNpadButton_Up) {
            ptc_audio_play(PTC_SE_FOCUS);
            if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER) {
                if (has_timeline) {
                    model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_TIMELINE;
                    model->activity_focus_index = model->usage_timeline_selected_slot;
                } else {
                    model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
                    model->activity_focus_index = 0;
                }
            } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
                model->activity_focus_index = 0;
            } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_MAIN) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_RANGE;
                model->activity_focus_index = model->usage_history_range;
            } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_RANGE) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_TABS;
                model->activity_focus_index = model->activity_overlay_tab;
            }
            return;
        }
        if (down & HidNpadButton_Down) {
            ptc_audio_play(PTC_SE_FOCUS);
            if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TABS) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_RANGE;
                model->activity_focus_index = model->usage_history_range;
            } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_RANGE) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
                model->activity_focus_index = 0;
            } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_MAIN) {
                if (has_timeline) {
                    model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_TIMELINE;
                    model->activity_focus_index = model->usage_timeline_selected_slot;
                } else {
                    model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FOOTER;
                    model->activity_focus_index = 1;
                }
            } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FOOTER;
                model->activity_focus_index = 1;
            }
            return;
        }
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TABS) {
            if (down & (HidNpadButton_Left | HidNpadButton_Right)) {
                ptc_audio_play(PTC_SE_FOCUS);
                model->activity_focus_index = model->activity_focus_index == 0 ? 1 : 0;
            } else if (down & HidNpadButton_A) {
                ptc_audio_play(PTC_SE_TAB);
                switch_activity_tab(model, model->activity_focus_index);
            }
            return;
        }
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_RANGE) {
            if (down & (HidNpadButton_Left | HidNpadButton_Right)) {
                int next = model->activity_focus_index == 0 ? 1 : 0;
                ptc_audio_play(PTC_SE_TAB);
                model->activity_focus_index = next;
                model->usage_history_range = next;
                ptc_ui_select_usage_day(model, model->usage_history_selected_offset);
            } else if (down & HidNpadButton_A) {
                ptc_audio_play(PTC_SE_TAB);
                if (model->usage_history_range != model->activity_focus_index) {
                    model->usage_history_range = model->activity_focus_index;
                    ptc_ui_select_usage_day(model, model->usage_history_selected_offset);
                } else {
                    ptc_ui_toggle_usage_range(model);
                    model->activity_focus_index = model->usage_history_range;
                }
            }
            return;
        }
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE) {
            if (!has_timeline) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
                model->activity_focus_index = 0;
                return;
            }
            if (down & HidNpadButton_Left) {
                ptc_audio_play(PTC_SE_FOCUS);
                ptc_ui_step_usage_timeline_slot(model, -1);
                model->activity_focus_index = model->usage_timeline_selected_slot;
            } else if (down & HidNpadButton_Right) {
                ptc_audio_play(PTC_SE_FOCUS);
                ptc_ui_step_usage_timeline_slot(model, 1);
                model->activity_focus_index = model->usage_timeline_selected_slot;
            }
            return;
        }
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER) {
            if (down & HidNpadButton_Left) {
                ptc_audio_play(PTC_SE_FOCUS);
                model->activity_focus_index = model->activity_focus_index <= 0 ? 3 : model->activity_focus_index - 1;
            } else if (down & HidNpadButton_Right) {
                ptc_audio_play(PTC_SE_FOCUS);
                model->activity_focus_index = (model->activity_focus_index + 1) % 4;
            } else if (down & HidNpadButton_A) {
                if (model->activity_focus_index == 0) {
                    ptc_ui_cancel_overlay(model);
                } else if (model->activity_focus_index == 1) {
                    ptc_audio_play(PTC_SE_FOCUS);
                    ptc_ui_step_usage_day(model, 1);
                } else if (model->activity_focus_index == 2) {
                    ptc_audio_play(PTC_SE_FOCUS);
                    ptc_ui_step_usage_day(model, -1);
                } else if (model->activity_focus_index == 3) {
                    ptc_audio_play(PTC_SE_TAB);
                    ptc_ui_toggle_usage_range(model);
                }
            }
            return;
        }
        /* PTC_UI_ACTIVITY_FOCUS_MAIN (chart day selection) */
        if (down & HidNpadButton_Left) {
            ptc_audio_play(PTC_SE_FOCUS);
            ptc_ui_step_usage_day(model, 1);
        } else if (down & HidNpadButton_Right) {
            ptc_audio_play(PTC_SE_FOCUS);
            ptc_ui_step_usage_day(model, -1);
        } else if ((down & HidNpadButton_A) && has_timeline) {
            ptc_audio_play(PTC_SE_FOCUS);
            model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_TIMELINE;
            model->activity_focus_index = model->usage_timeline_selected_slot;
        }
        return;
    }

    /* Tab 1 (Activity Log) global shortcuts */
    int visible = ptc_ui_activity_visible_count(model);
    if (down & HidNpadButton_Y) {
        ptc_audio_play(PTC_SE_FOCUS);
        model->activity_history_filter =
            (model->activity_history_filter + 1) % PTC_UI_ACTIVITY_FILTER_COUNT;
        model->activity_history_page = 0;
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FILTER)
            model->activity_focus_index = model->activity_history_filter;
        else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST) {
            visible = ptc_ui_activity_visible_count(model);
            if (visible == 0) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
                model->activity_focus_index = model->activity_history_filter;
            } else if (model->activity_focus_index >= visible) {
                model->activity_focus_index = visible - 1;
            }
        }
        return;
    }
    if (down & HidNpadButton_ZL) {
        ptc_audio_play(PTC_SE_TAB);
        ptc_ui_change_activity_history_page(model, -1);
        visible = ptc_ui_activity_visible_count(model);
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST) {
            if (visible == 0) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
                model->activity_focus_index = model->activity_history_filter;
            } else if (model->activity_focus_index >= visible) {
                model->activity_focus_index = visible - 1;
            }
        }
        return;
    }
    if (down & HidNpadButton_ZR) {
        ptc_audio_play(PTC_SE_TAB);
        ptc_ui_change_activity_history_page(model, 1);
        visible = ptc_ui_activity_visible_count(model);
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST) {
            if (visible == 0) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
                model->activity_focus_index = model->activity_history_filter;
            } else if (model->activity_focus_index >= visible) {
                model->activity_focus_index = visible - 1;
            }
        }
        return;
    }
    if (down & HidNpadButton_X) {
        request_clear_activity_history(ui);
        return;
    }

    /* Tab 1 directional navigation: TABS <-> FILTER <-> LIST <-> FOOTER */
    if (down & HidNpadButton_Up) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER) {
            if (visible > 0) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_LIST;
                model->activity_focus_index = visible - 1;
            } else {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
                model->activity_focus_index = model->activity_history_filter;
            }
        } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST) {
            if (model->activity_focus_index > 0) {
                --model->activity_focus_index;
            } else {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
                model->activity_focus_index = model->activity_history_filter;
            }
        } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FILTER) {
            model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_TABS;
            model->activity_focus_index = model->activity_overlay_tab;
        }
        return;
    }
    if (down & HidNpadButton_Down) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TABS) {
            model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
            model->activity_focus_index = model->activity_history_filter;
        } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FILTER) {
            if (visible > 0) {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_LIST;
                model->activity_focus_index = 0;
            } else {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FOOTER;
                model->activity_focus_index = 1;
            }
        } else if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST) {
            if (model->activity_focus_index + 1 < visible) {
                ++model->activity_focus_index;
            } else {
                model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FOOTER;
                model->activity_focus_index = 1;
            }
        }
        return;
    }
    if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TABS) {
        if (down & (HidNpadButton_Left | HidNpadButton_Right)) {
            ptc_audio_play(PTC_SE_FOCUS);
            model->activity_focus_index = model->activity_focus_index == 0 ? 1 : 0;
        } else if (down & HidNpadButton_A) {
            ptc_audio_play(PTC_SE_TAB);
            switch_activity_tab(model, model->activity_focus_index);
        }
        return;
    }
    if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST) {
        if (visible <= 0) {
            model->activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
            model->activity_focus_index = model->activity_history_filter;
            return;
        }
        if (model->activity_focus_index < 0) model->activity_focus_index = 0;
        if (model->activity_focus_index >= visible) model->activity_focus_index = visible - 1;
        if (down & HidNpadButton_Left) {
            ptc_audio_play(PTC_SE_TAB);
            ptc_ui_change_activity_history_page(model, -1);
            visible = ptc_ui_activity_visible_count(model);
            if (model->activity_focus_index >= visible) model->activity_focus_index = visible > 0 ? visible - 1 : 0;
        } else if (down & HidNpadButton_Right) {
            ptc_audio_play(PTC_SE_TAB);
            ptc_ui_change_activity_history_page(model, 1);
            visible = ptc_ui_activity_visible_count(model);
            if (model->activity_focus_index >= visible) model->activity_focus_index = visible > 0 ? visible - 1 : 0;
        } else if (down & HidNpadButton_A) {
            int rec_idx = ptc_ui_activity_record_index_for_row(model, model->activity_focus_index);
            if (rec_idx >= 0) {
                ptc_audio_play(PTC_SE_POPUP);
                model->activity_detail_record_index = rec_idx;
                model->activity_detail_open = true;
            }
        }
        return;
    }
    if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER) {
        if (down & HidNpadButton_Left) {
            ptc_audio_play(PTC_SE_FOCUS);
            model->activity_focus_index = model->activity_focus_index <= 0 ? 3 : model->activity_focus_index - 1;
        } else if (down & HidNpadButton_Right) {
            ptc_audio_play(PTC_SE_FOCUS);
            model->activity_focus_index = (model->activity_focus_index + 1) % 4;
        } else if (down & HidNpadButton_A) {
            if (model->activity_focus_index == 0) {
                ptc_ui_cancel_overlay(model);
            } else if (model->activity_focus_index == 1) {
                ptc_audio_play(PTC_SE_TAB);
                ptc_ui_change_activity_history_page(model, -1);
            } else if (model->activity_focus_index == 2) {
                ptc_audio_play(PTC_SE_TAB);
                ptc_ui_change_activity_history_page(model, 1);
            } else if (model->activity_focus_index == 3) {
                request_clear_activity_history(ui);
            }
        }
        return;
    }
    /* PTC_UI_ACTIVITY_FOCUS_FILTER (category pills) */
    if (down & HidNpadButton_Left) {
        int next = model->activity_history_filter <= 0
            ? PTC_UI_ACTIVITY_FILTER_COUNT - 1 : model->activity_history_filter - 1;
        ptc_audio_play(PTC_SE_FOCUS);
        model->activity_history_filter = next;
        model->activity_focus_index = next;
        model->activity_history_page = 0;
    } else if (down & HidNpadButton_Right) {
        int next = (model->activity_history_filter + 1) % PTC_UI_ACTIVITY_FILTER_COUNT;
        ptc_audio_play(PTC_SE_FOCUS);
        model->activity_history_filter = next;
        model->activity_focus_index = next;
        model->activity_history_page = 0;
    } else if (down & HidNpadButton_A) {
        if (model->activity_focus_index >= 0 && model->activity_focus_index < PTC_UI_ACTIVITY_FILTER_COUNT) {
            ptc_audio_play(PTC_SE_FOCUS);
            model->activity_history_filter = model->activity_focus_index;
            model->activity_history_page = 0;
        }
    }
    return;
}

static void handle_redemption_history_overlay_input(UiState *ui, u64 down)
{
    PtcUiModel *model = &ui->model;
    int visible = ptc_ui_redemption_visible_count(model);
    if (model->redemption_detail_open) {
        if (down & (HidNpadButton_B | HidNpadButton_A)) {
            ptc_audio_play(PTC_SE_CANCEL);
            model->redemption_detail_open = false;
        } else if (down & (HidNpadButton_Left | HidNpadButton_ZL)) {
            if (ptc_ui_redemption_step_detail(model, -1)) ptc_audio_play(PTC_SE_STEP);
        } else if (down & (HidNpadButton_Right | HidNpadButton_ZR)) {
            if (ptc_ui_redemption_step_detail(model, 1)) ptc_audio_play(PTC_SE_STEP);
        }
        return;
    }
    if (down & HidNpadButton_B) {
        ptc_ui_cancel_overlay(model);
        return;
    }
    if (down & HidNpadButton_ZL) {
        ptc_audio_play(PTC_SE_TAB);
        ptc_ui_change_redemption_history_page(model, -1);
        visible = ptc_ui_redemption_visible_count(model);
        if (model->redemption_focus_zone == 0 && model->redemption_focus_index >= visible)
            model->redemption_focus_index = visible > 0 ? visible - 1 : 0;
        return;
    }
    if (down & HidNpadButton_ZR) {
        ptc_audio_play(PTC_SE_TAB);
        ptc_ui_change_redemption_history_page(model, 1);
        visible = ptc_ui_redemption_visible_count(model);
        if (model->redemption_focus_zone == 0 && model->redemption_focus_index >= visible)
            model->redemption_focus_index = visible > 0 ? visible - 1 : 0;
        return;
    }
    if (down & HidNpadButton_X) {
        request_clear_redemption_history(ui);
        return;
    }
    if (model->redemption_focus_zone == 0 && visible <= 0) {
        model->redemption_focus_zone = 1;
        model->redemption_focus_index = 0;
    }
    if (down & HidNpadButton_Up) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (model->redemption_focus_zone == 1) {
            if (visible > 0) {
                model->redemption_focus_zone = 0;
                model->redemption_focus_index = visible - 1;
            }
        } else if (model->redemption_focus_index > 0) {
            --model->redemption_focus_index;
        }
        return;
    }
    if (down & HidNpadButton_Down) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (model->redemption_focus_zone == 0) {
            if (model->redemption_focus_index + 1 < visible) {
                ++model->redemption_focus_index;
            } else {
                model->redemption_focus_zone = 1;
                model->redemption_focus_index = 1;
            }
        }
        return;
    }
    if (model->redemption_focus_zone == 0) {
        if (model->redemption_focus_index < 0) model->redemption_focus_index = 0;
        if (model->redemption_focus_index >= visible) model->redemption_focus_index = visible - 1;
        if (down & HidNpadButton_Left) {
            ptc_audio_play(PTC_SE_TAB);
            ptc_ui_change_redemption_history_page(model, -1);
            visible = ptc_ui_redemption_visible_count(model);
            if (model->redemption_focus_index >= visible) model->redemption_focus_index = visible > 0 ? visible - 1 : 0;
        } else if (down & HidNpadButton_Right) {
            ptc_audio_play(PTC_SE_TAB);
            ptc_ui_change_redemption_history_page(model, 1);
            visible = ptc_ui_redemption_visible_count(model);
            if (model->redemption_focus_index >= visible) model->redemption_focus_index = visible > 0 ? visible - 1 : 0;
        } else if (down & HidNpadButton_A) {
            int rec_idx = ptc_ui_redemption_record_index_for_row(model, model->redemption_focus_index);
            if (rec_idx >= 0) {
                ptc_audio_play(PTC_SE_POPUP);
                model->redemption_detail_record_index = rec_idx;
                model->redemption_detail_open = true;
            }
        }
        return;
    }
    /* Footer buttons: 0=back, 1=prev, 2=next, 3=clear */
    if (down & HidNpadButton_Left) {
        ptc_audio_play(PTC_SE_FOCUS);
        model->redemption_focus_index = model->redemption_focus_index <= 0 ? 3 : model->redemption_focus_index - 1;
    } else if (down & HidNpadButton_Right) {
        ptc_audio_play(PTC_SE_FOCUS);
        model->redemption_focus_index = (model->redemption_focus_index + 1) % 4;
    } else if (down & HidNpadButton_A) {
        if (model->redemption_focus_index == 0) {
            ptc_ui_cancel_overlay(model);
        } else if (model->redemption_focus_index == 1) {
            ptc_audio_play(PTC_SE_TAB);
            ptc_ui_change_redemption_history_page(model, -1);
        } else if (model->redemption_focus_index == 2) {
            ptc_audio_play(PTC_SE_TAB);
            ptc_ui_change_redemption_history_page(model, 1);
        } else if (model->redemption_focus_index == 3) {
            request_clear_redemption_history(ui);
        }
    }
    return;
}

/* 主题页两组单选：上方三列明暗模式，下方 2x2 设计风格，右侧联动实景对比预览窗。
 * 移动只改草稿并即时预览；A 一次提交并保存两组选择，B 放弃草稿。 */
static void handle_theme_overlay_input(UiState *ui, u64 down)
{
    if (down & HidNpadButton_B) {
        discard_theme_draft(ui);
        ptc_ui_cancel_overlay(&ui->model);
    } else if (down & HidNpadButton_Left) {
        if (ui->model.overlay_selection < 3) {
            theme_draft_select_mode(ui, (PtcUiThemePreference)(ui->model.overlay_selection <= 0 ? 2 : ui->model.overlay_selection - 1));
        } else {
            int style_idx = ui->model.overlay_selection - 3;
            theme_draft_select_style(ui, (PtcUiThemeStyle)(style_idx ^ 1));
        }
    } else if (down & HidNpadButton_Right) {
        if (ui->model.overlay_selection < 3) {
            theme_draft_select_mode(ui, (PtcUiThemePreference)((ui->model.overlay_selection + 1) % 3));
        } else {
            int style_idx = ui->model.overlay_selection - 3;
            theme_draft_select_style(ui, (PtcUiThemeStyle)(style_idx ^ 1));
        }
    } else if (down & HidNpadButton_Up) {
        if (ui->model.overlay_selection >= 5) {
            theme_draft_select_style(ui, (PtcUiThemeStyle)(ui->model.overlay_selection - 3 - 2));
        } else if (ui->model.overlay_selection >= 3) {
            int col = ui->model.overlay_selection - 3;
            theme_draft_select_mode(ui, (PtcUiThemePreference)(col == 0 ? 0 : 2));
        }
    } else if (down & HidNpadButton_Down) {
        if (ui->model.overlay_selection < 3) {
            int col = ui->model.overlay_selection <= 1 ? 0 : 1;
            theme_draft_select_style(ui, (PtcUiThemeStyle)col);
        } else if (ui->model.overlay_selection < 5) {
            theme_draft_select_style(ui, (PtcUiThemeStyle)(ui->model.overlay_selection - 3 + 2));
        }
    } else if (down & (HidNpadButton_A | HidNpadButton_Plus)) {
        if (commit_theme_draft(ui)) {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s: %s / %s",
                     ptc_ui_text(PTC_UI_T_APPEARANCE_THEME),
                     ptc_ui_theme_preference_label(ui->theme_preference),
                     ptc_ui_theme_style_label(ui->theme_style));
            ptc_ui_cancel_overlay(&ui->model);
        } else {
            snprintf(ui->model.message, sizeof(ui->model.message),
                     "%s", ptc_ui_text(PTC_UI_T_THE_THEME_SETTINGS_ARE_NOT_SAVED_AND));
        }
    }
    return;
}

static void handle_language_overlay_input(UiState *ui, u64 down)
{
    if (down & HidNpadButton_B) {
        ptc_ui_cancel_overlay(&ui->model);
    } else if (down & HidNpadButton_Left) {
        ptc_audio_play(PTC_SE_FOCUS);
        ui->model.overlay_selection = (ui->model.overlay_selection + 3) % 4;
    } else if (down & HidNpadButton_Right) {
        ptc_audio_play(PTC_SE_FOCUS);
        ui->model.overlay_selection = (ui->model.overlay_selection + 1) % 4;
    } else if (down & (HidNpadButton_A | HidNpadButton_Plus)) {
        PtcUiLanguagePreference preference = (PtcUiLanguagePreference)ui->model.overlay_selection;
        if (apply_language_preference(ui, preference)) {
            ptc_ui_cancel_overlay(&ui->model);
            char localized_label[64];
            const char *label = ptc_ui_localize(ptc_ui_language_preference_label(preference),
                localized_label, sizeof(localized_label));
            PtcUiTextArg args[] = {PTC_UI_TEXT_STRING("language", label)};
            (void)ptc_ui_text_format(PTC_UI_T_LANGUAGE_CHANGED, ui->model.message,
                sizeof(ui->model.message), args, 1);
        } else {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                ptc_ui_text(PTC_UI_T_LANGUAGE_SAVE_FAILED));
        }
    }
    return;
}

static void handle_album_manager_overlay_input(UiState *ui, u64 down)
{
    if (down & HidNpadButton_B) {
        ptc_ui_cancel_overlay(&ui->model);
    } else if (down & HidNpadButton_Y) {
        ptc_audio_play(PTC_SE_CONFIRM);
        refresh_album_restriction(ui);
        refresh_recovery_state(ui);
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_HOMEBREW_MENU_ADVANCED_ENTRY_STATUS_HAS_BEEN));
    } else if (down & (HidNpadButton_Left | HidNpadButton_Right)) {
        ui->model.overlay_selection = 1 - ui->model.overlay_selection;
    } else if (down & HidNpadButton_A) {
        if (ui->model.overlay_selection == 0 && ui->model.album_restriction_state == PTC_ALBUM_RESTRICTION_OFF) {
            open_confirm_overlay(ui, PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION, ptc_ui_text(PTC_UI_T_CONFIGURE_ADVANCED_ENTRY_TO_HOMEBREW_MENU),
                ptc_ui_text(PTC_UI_T_CURRENT_NOT_CONFIGURED_TARGET_ADVANCED_ENTRY_AVAILABLE));
        } else if (ui->model.overlay_selection == 1 && ui->model.album_restriction_state == PTC_ALBUM_RESTRICTION_CONFIGURED) {
            open_confirm_overlay(ui, PTC_UI_OPERATION_RESTORE_ALBUM_ENTRY, ptc_ui_text(PTC_UI_T_RESTORE_THE_ORIGINAL_STARTUP_MODE_2),
                ptc_ui_text(PTC_UI_T_WILL_RESTORE_THE_ORIGINAL_CONFIGURATION_ACCORDING_TO));
        } else if (ui->model.overlay_selection == 1 && ui->model.album_restriction_state == PTC_ALBUM_RESTRICTION_ANOMALY && ui->model.album_backup_valid) {
            char body[320];
            snprintf(body, sizeof(body), ptc_ui_text(PTC_UI_T_EXTERNAL_CHANGES_DETECTED_120S_CONTINUING_DISCARDS_THEM),
                     ui->model.album_restriction_detail[0] ? ui->model.album_restriction_detail : ptc_ui_text(PTC_UI_T_CONFIGURATION_IS_INCONSISTENT_WITH_RECORDS));
            open_danger_confirm_overlay(ui, PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY, ptc_ui_text(PTC_UI_T_FORCE_RESTORE_OF_TRUSTED_BACKUP), body);
        } else if (ui->model.album_restriction_state == PTC_ALBUM_RESTRICTION_EXTERNAL) {
            snprintf(ui->model.message, sizeof(ui->model.message),
                     "%s", ptc_ui_text(PTC_UI_T_THE_PORTAL_HAS_BEEN_CONFIGURED_EXTERNALLY_AND));
        } else {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_CURRENT_STATUS_DOES_NOT_ALLOW_THIS));
        }
    }
    return;
}

static void handle_auth_error_overlay_input(UiState *ui, u64 down)
{
    refresh_auth_error_cooldown(ui);
    bool cooldown = ui->model.auth_cooldown_seconds > 0;
    int sel = ui->model.overlay_selection;
    if (sel < 0 || sel > 2 || (cooldown && sel == 2)) {
        sel = cooldown ? 0 : 2;
        ui->model.overlay_selection = sel;
    }
    if (down & HidNpadButton_Left) {
        ptc_audio_play(PTC_SE_FOCUS);
        int max_sel = cooldown ? 1 : 2;
        ui->model.overlay_selection = sel <= 0 ? max_sel : sel - 1;
    } else if (down & HidNpadButton_Right) {
        ptc_audio_play(PTC_SE_FOCUS);
        int max_sel = cooldown ? 1 : 2;
        ui->model.overlay_selection = sel >= max_sel ? 0 : sel + 1;
    } else if (down & HidNpadButton_B) {
        close_auth_error(ui, true);
    } else if (down & HidNpadButton_Plus) {
        if (!cooldown) {
            AuthRetryAction action = ui->auth_retry_action;
            close_auth_error(ui, false);
            ui->auth_retry_action = AUTH_RETRY_NONE;
            dispatch_auth_retry(ui, action);
        }
    } else if (down & HidNpadButton_A) {
        if (sel == 0) {
            close_auth_error(ui, true);
        } else if (sel == 1) {
            close_auth_error(ui, true);
            ui->model.overlay = PTC_UI_OVERLAY_SUPPORT_GUIDE;
            ui->model.support_guide_page = 0;
            ui->model.support_guide_focus_zone = 2;
            ui->model.support_guide_focus_index = 2;
        } else if (!cooldown) {
            AuthRetryAction action = ui->auth_retry_action;
            close_auth_error(ui, false);
            ui->auth_retry_action = AUTH_RETRY_NONE;
            dispatch_auth_retry(ui, action);
        }
    } else if (down & HidNpadButton_X) {
        close_auth_error(ui, true);
        ui->model.overlay = PTC_UI_OVERLAY_SUPPORT_GUIDE;
        ui->model.support_guide_page = 0;
        ui->model.support_guide_focus_zone = 2;
        ui->model.support_guide_focus_index = 2;
    }
    return;
}

static void handle_shortcut_manager_overlay_input(UiState *ui, u64 down)
{
    /* overlay_selection: 0..2 = prefix (off / L+R / ZL+ZR), 3..16 = 14 combos (col0: 3..9, col1: 10..16),
       17 = child hint toggle, 18 = footer save button */
    int sel = ui->model.overlay_selection;
    if (sel < 0 || sel > 18) {
        sel = ui->model.shortcut_draft_enabled ? (3 + ui->model.setup_shortcut_index) : 0;
        ui->model.overlay_selection = sel;
    }
    if (down & HidNpadButton_B) {
        ptc_ui_cancel_overlay(&ui->model);
        refresh_custom_shortcut_label(ui);
    } else if (down & HidNpadButton_Up) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel >= 3 && sel <= 9) {
            if (sel == 3) sel = 0;
            else --sel;
        } else if (sel >= 10 && sel <= 16) {
            if (sel == 10) sel = 2;
            else --sel;
        } else if (sel == 17) {
            sel = 2;
        } else if (sel == 18) {
            sel = 17;
        } else {
            sel = 18;
        }
        ui->model.overlay_selection = sel;
        if (sel >= 3 && sel <= 16) ui->model.setup_shortcut_index = sel - 3;
    } else if (down & HidNpadButton_Down) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel >= 0 && sel <= 1) sel = 3;
        else if (sel == 2) sel = 10;
        else if (sel >= 3 && sel <= 8) ++sel;
        else if (sel == 9) sel = 18;
        else if (sel >= 10 && sel <= 15) ++sel;
        else if (sel == 16) sel = 18;
        else if (sel == 17) sel = 18;
        else sel = 0;
        ui->model.overlay_selection = sel;
        if (sel >= 3 && sel <= 16) ui->model.setup_shortcut_index = sel - 3;
    } else if (down & HidNpadButton_Left) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel >= 1 && sel <= 2) --sel;
        else if (sel >= 10 && sel <= 16) sel -= 7;
        else if (sel == 17) sel = 12;
        else if (sel == 18) sel = 17;
        ui->model.overlay_selection = sel;
        if (sel >= 3 && sel <= 16) ui->model.setup_shortcut_index = sel - 3;
    } else if (down & HidNpadButton_Right) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel >= 0 && sel <= 1) ++sel;
        else if (sel == 2) sel = 17;
        else if (sel >= 3 && sel <= 9) sel += 7;
        else if (sel >= 10 && sel <= 16) sel = 17;
        else if (sel == 17) sel = 18;
        ui->model.overlay_selection = sel;
        if (sel >= 3 && sel <= 16) ui->model.setup_shortcut_index = sel - 3;
    } else if (down & HidNpadButton_A) {
        if (sel == 0) {
            ptc_audio_play(PTC_SE_TOGGLE);
            ui->model.shortcut_draft_enabled = false;
        } else if (sel == 1) {
            select_setup_shortcut(ui, ui->model.setup_shortcut_index < 7
                ? ui->model.setup_shortcut_index : 0);
        } else if (sel == 2) {
            select_setup_shortcut(ui, ui->model.setup_shortcut_index >= 7
                ? ui->model.setup_shortcut_index : 7);
        } else if (sel >= 3 && sel <= 16) {
            select_setup_shortcut(ui, sel - 3);
        } else if (sel == 17) {
            ptc_audio_play(PTC_SE_TOGGLE);
            ui->model.shortcut_draft_show_hint = !ui->model.shortcut_draft_show_hint;
        } else if (sel == 18) {
            if (commit_shortcut_preferences(ui)) {
                ui->model.overlay = PTC_UI_OVERLAY_NONE;
                snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                         ui->model.custom_shortcut_enabled
                            ? ptc_ui_text(PTC_UI_T_THE_PARENT_AREA_SHORTCUT_KEYS_HAVE_BEEN)
                            : ptc_ui_text(PTC_UI_T_CUSTOM_SHORTCUT_KEYS_TURNED_OFF_FIXED_MINUS));
            } else {
                snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                         ptc_ui_text(PTC_UI_T_THE_SHORTCUT_KEY_SETTINGS_ARE_NOT_SAVED));
            }
        }
    } else if (down & HidNpadButton_Y) {
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.shortcut_draft_show_hint = !ui->model.shortcut_draft_show_hint;
    } else if (down & HidNpadButton_ZL) {
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.shortcut_draft_enabled = false;
    } else if (down & HidNpadButton_Plus) {
        if (commit_shortcut_preferences(ui)) {
            ui->model.overlay = PTC_UI_OVERLAY_NONE;
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                     ui->model.custom_shortcut_enabled
                        ? ptc_ui_text(PTC_UI_T_THE_PARENT_AREA_SHORTCUT_KEYS_HAVE_BEEN)
                        : ptc_ui_text(PTC_UI_T_CUSTOM_SHORTCUT_KEYS_TURNED_OFF_FIXED_MINUS));
        } else {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_SHORTCUT_KEY_SETTINGS_ARE_NOT_SAVED));
        }
    }
    return;
}

static void handle_credential_overlay_input(UiState *ui, u64 down)
{
    if (down & HidNpadButton_B) {
        if (strcmp(ui->model.credential_current, ui->model.credential_new) != 0) {
            ui->model.overlay = PTC_UI_OVERLAY_CREDENTIAL_LEAVE;
            ui->model.overlay_selection = 1;
            snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_GIVE_UP_MODIFYING_PAIRING_INFORMATION));
            snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
                     "%s", ptc_ui_text(PTC_UI_T_MANUAL_INPUT_AND_RANDOM_GENERATION_ONLY_MODIFY));
        } else {
            show_grant_manager(ui, ui->model.credential_kind == 1
                ? PTC_UI_GRANT_MANAGER_DEVICE : PTC_UI_GRANT_MANAGER_SECRET);
        }
    } else if (down & (HidNpadButton_Up | HidNpadButton_Left)) {
        ptc_ui_move_overlay_selection(&ui->model, -1, 0);
    } else if (down & (HidNpadButton_Down | HidNpadButton_Right)) {
        ptc_ui_move_overlay_selection(&ui->model, 1, 0);
    } else if (down & HidNpadButton_X) {
        ptc_audio_play(PTC_SE_KEYSTROKE);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_INPUT;
        edit_credential_input(ui);
    } else if (down & HidNpadButton_ZR) {
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_REVEAL;
        reveal_current_credential(ui);
    } else if (down & HidNpadButton_Y) {
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_RANDOM;
        randomize_credential(ui);
    } else if ((down & HidNpadButton_R) && ui->model.credential_kind == 2) {
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_DEMO;
        if (ptc_grant_secret_is_demo(ui->model.credential_current)) randomize_credential(ui);
        else snprintf(ui->model.credential_new, sizeof(ui->model.credential_new), "%s", PTC_DEMO_GRANT_SECRET);
        ui->model.credential_new_revealed = true;
    } else if (down & HidNpadButton_A) {
        if (ui->model.overlay_selection == PTC_UI_CREDENTIAL_RANDOM) randomize_credential(ui);
        else if (ui->model.overlay_selection == PTC_UI_CREDENTIAL_REVEAL && ui->model.credential_kind == 2) {
            handle_overlay_input(ui, HidNpadButton_ZR);
        } else if (ui->model.overlay_selection == PTC_UI_CREDENTIAL_DEMO && ui->model.credential_kind == 2) {
            handle_overlay_input(ui, HidNpadButton_R);
        } else if (ui->model.overlay_selection == PTC_UI_CREDENTIAL_SAVE) request_save_credential(ui);
        else edit_credential_input(ui);
    } else if (down & HidNpadButton_Plus) {
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_SAVE;
        request_save_credential(ui);
    }
    return;
}

static void handle_credential_leave_overlay_input(UiState *ui, u64 down)
{
    if (down & (HidNpadButton_Left | HidNpadButton_Right)) {
        ui->model.overlay_selection = ui->model.overlay_selection == 0 ? 1 : 0;
    } else if (down & (HidNpadButton_B | HidNpadButton_A)) {
        if ((down & HidNpadButton_A) && ui->model.overlay_selection == 0) {
            show_grant_manager(ui, ui->model.credential_kind == 1
                ? PTC_UI_GRANT_MANAGER_DEVICE : PTC_UI_GRANT_MANAGER_SECRET);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_UNSAVED_PAIRING_INFORMATION_MODIFICATIONS_WERE_ABANDONED));
        } else {
            ptc_ui_cancel_overlay(&ui->model);
        }
    } else if (down & HidNpadButton_X) {
        ptc_audio_play(PTC_SE_CANCEL);
        show_grant_manager(ui, ui->model.credential_kind == 1
            ? PTC_UI_GRANT_MANAGER_DEVICE : PTC_UI_GRANT_MANAGER_SECRET);
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_UNSAVED_PAIRING_INFORMATION_MODIFICATIONS_WERE_ABANDONED));
    }
    return;
}

static void handle_grant_manager_overlay_input(UiState *ui, u64 down)
{
    if (down & HidNpadButton_B) ptc_ui_cancel_overlay(&ui->model);
    else if (down & HidNpadButton_Left) ptc_ui_move_overlay_selection(&ui->model, -1, 0);
    else if (down & HidNpadButton_Right) ptc_ui_move_overlay_selection(&ui->model, 1, 0);
    else if (down & HidNpadButton_Up) ptc_ui_move_overlay_selection(&ui->model, 0, -1);
    else if (down & HidNpadButton_Down) ptc_ui_move_overlay_selection(&ui->model, 0, 1);
    else if (down & HidNpadButton_A) {
        if (ui->model.overlay_selection == PTC_UI_GRANT_MANAGER_DEVICE) open_credential_manager(ui, 1);
        else if (ui->model.overlay_selection == PTC_UI_GRANT_MANAGER_SECRET) open_credential_manager(ui, 2);
        else if (ui->model.overlay_selection == PTC_UI_GRANT_MANAGER_EDIT_URL) edit_pairing_base_url(ui);
        else if (ui->model.overlay_selection == PTC_UI_GRANT_MANAGER_RESET_URL) request_reset_pairing_base_url(ui);
    }
    return;
}

static void handle_grant_local_overlay_input(UiState *ui, u64 down)
{
    if (down & HidNpadButton_B) {
        ptc_ui_cancel_overlay(&ui->model);
    } else if (down & (HidNpadButton_L | HidNpadButton_ZL)) {
        ptc_audio_play(PTC_SE_TAB);
        select_grant_hub_mode(ui, 1);
    } else if (down & (HidNpadButton_R | HidNpadButton_ZR)) {
        ptc_audio_play(PTC_SE_TAB);
        select_grant_hub_mode(ui, 0);
    } else if (down & HidNpadButton_Y) {
        if (!ui->waiting) {
            ptc_audio_play(PTC_SE_CONFIRM);
            submit_status(ui);
        }
    } else if (down & (HidNpadButton_Left | HidNpadButton_Right)) {
        int current_idx = -1;
        for (int i = 0; i < 5; ++i) {
            if (ui->model.grant_minutes == ptc_ui_grant_preset_minutes(i)) current_idx = i;
        }
        int next_idx = (down & HidNpadButton_Right)
            ? (current_idx < 0 ? 1 : (current_idx + 1) % 5)
            : (current_idx <= 0 ? 4 : current_idx - 1);
        uint16_t candidate = ptc_ui_grant_preset_minutes(next_idx);
        if (ui->model.grant_max_minutes > 0 && candidate > ui->model.grant_max_minutes)
            candidate = ui->model.grant_max_minutes;
        ui->model.grant_minutes = candidate;
        ptc_audio_play(PTC_SE_STEP);
    } else if (down & HidNpadButton_Up) {
        ui->model.overlay_selection = ui->model.overlay_selection == PTC_UI_GRANT_LOCAL_BACK
            ? PTC_UI_GRANT_LOCAL_GENERATE : (ui->model.overlay_selection == PTC_UI_GRANT_LOCAL_GENERATE
                ? PTC_UI_GRANT_LOCAL_ADJUST_FIRST : PTC_UI_GRANT_LOCAL_BACK);
    } else if (down & HidNpadButton_Down) {
        ui->model.overlay_selection = ui->model.overlay_selection == PTC_UI_GRANT_LOCAL_ADJUST_FIRST
            ? PTC_UI_GRANT_LOCAL_GENERATE : (ui->model.overlay_selection == PTC_UI_GRANT_LOCAL_GENERATE
                ? PTC_UI_GRANT_LOCAL_BACK : PTC_UI_GRANT_LOCAL_ADJUST_FIRST);
    } else if (down & HidNpadButton_Plus) {
        ui->model.overlay_selection = PTC_UI_GRANT_LOCAL_GENERATE;
        generate_local_grant_code(ui);
    } else if (down & HidNpadButton_A) {
        int selection = ui->model.overlay_selection;
        if (selection == PTC_UI_GRANT_LOCAL_ADJUST_FIRST) edit_grant_minutes(ui);
        else if (selection == PTC_UI_GRANT_LOCAL_BACK) handle_overlay_input(ui, HidNpadButton_B);
        else generate_local_grant_code(ui);
    }
    return;
}

static void handle_qr_overlay_input(UiState *ui, u64 down)
{
    int active = ptc_ui_grant_hub_active_mode(&ui->model);
    if (down & HidNpadButton_B) {
        ptc_ui_cancel_overlay(&ui->model);
    } else if (down & (HidNpadButton_L | HidNpadButton_ZL | HidNpadButton_Up)) {
        ptc_audio_play(PTC_SE_TAB);
        select_grant_hub_mode(ui, (active + 2) % 3);
    } else if (down & (HidNpadButton_R | HidNpadButton_ZR | HidNpadButton_Down)) {
        ptc_audio_play(PTC_SE_TAB);
        select_grant_hub_mode(ui, (active + 1) % 3);
    } else if (down & HidNpadButton_Y) {
        if (!ui->waiting) {
            ptc_audio_play(PTC_SE_CONFIRM);
            submit_status(ui);
        }
    } else if (down & HidNpadButton_A) {
        if (active == 0) {
            toggle_pairing_qr(ui);
        } else {
            export_parent_import(ui);
        }
    }
    return;
}

static void handle_parent_export_result_overlay_input(UiState *ui, u64 down)
{
    if (down & (HidNpadButton_A | HidNpadButton_B)) {
        ui->model.overlay = PTC_UI_OVERLAY_NONE;
    }
    return;
}

bool handle_account_overlay_input(UiState *ui, u64 down)
{
    switch (ui->model.overlay) {
    case PTC_UI_OVERLAY_NOTIFICATIONS:
        handle_notification_preferences_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_ACTIVITY_HISTORY:
        handle_activity_history_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_REDEMPTION_HISTORY:
        handle_redemption_history_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_THEME:
        handle_theme_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_LANGUAGE:
        handle_language_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_ALBUM_MANAGER:
        handle_album_manager_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_AUTH_ERROR:
        handle_auth_error_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_SHORTCUT_MANAGER:
        handle_shortcut_manager_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_CREDENTIAL:
        handle_credential_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_CREDENTIAL_LEAVE:
        handle_credential_leave_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_GRANT_MANAGER:
        handle_grant_manager_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_GRANT_LOCAL:
        handle_grant_local_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_QR:
        handle_qr_overlay_input(ui, down);
        return true;
    case PTC_UI_OVERLAY_PARENT_EXPORT_RESULT:
        handle_parent_export_result_overlay_input(ui, down);
        return true;
    default:
        return false;
    }
}
