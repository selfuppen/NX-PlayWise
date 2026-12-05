// Included inside the production GUI and deterministic host preview view.
// Keep drawings here so documentation follows the installed Overlay code.

    // Draws a rounded outline and filled surface using CPU spans for smooth corners.
    // Decoration stays strictly inside the published rectangle.
    static void draw_round_rect_surface(tsl::gfx::Renderer *renderer, s32 x, s32 y,
        s32 w, s32 h, s32 r, tsl::Color bg, tsl::Color border, s32 border_width = 1)
    {
        if (w <= 0 || h <= 0) return;
        if (r > w / 2) r = w / 2;
        if (r > h / 2) r = h / 2;
        if (r < 0) r = 0;

        // Radii offsets precomputed for radius 4 (standard overlay corner)
        // For r = 4, corner offsets per row i in [0..3]:
        // row 0: inset 3 (dx=3)
        // row 1: inset 2 (dx=2)
        // row 2: inset 1 (dx=1)
        // row 3: inset 0 (dx=0)
        // For general r, we compute standard circle inset: r - sqrt(r*r - (r-1-i)^2)
        const auto a_border = renderer->a(border);
        const auto a_bg = renderer->a(bg);
        const bool has_border = border_width > 0 && border.a > 0;

        // Middle body (between top and bottom curved bands)
        if (h > 2 * r) {
            if (has_border) {
                renderer->drawRect(x, y + r, border_width, h - 2 * r, a_border);
                renderer->drawRect(x + w - border_width, y + r, border_width, h - 2 * r, a_border);
                renderer->drawRect(x + border_width, y + r, w - 2 * border_width, h - 2 * r, a_bg);
            } else {
                renderer->drawRect(x, y + r, w, h - 2 * r, a_bg);
            }
        }

        // Top and bottom rounded bands
        for (int i = 0; i < r; ++i) {
            // Compute horizontal inset from circle equation
            int dy = r - 1 - i;
            int dx = 0;
            if (r == 4) {
                dx = (i == 0) ? 3 : ((i == 1) ? 2 : ((i == 2) ? 1 : 0));
            } else if (r == 3) {
                dx = (i == 0) ? 2 : ((i == 1) ? 1 : 0);
            } else if (r <= 2) {
                dx = (i == 0) ? 1 : 0;
            } else {
                dx = r - (int)std::round(std::sqrt(std::max(0, r * r - dy * dy)));
            }

            for (const int row_y : {y + i, y + h - 1 - i}) {
                int row_w = w - 2 * dx;
                if (row_w <= 0) continue;
                if (!has_border) {
                    renderer->drawRect(x + dx, row_y, row_w, 1, a_bg);
                } else if (i < border_width || (h - 1 - (row_y - y)) < border_width) {
                    // Fully border rows at extreme top/bottom
                    renderer->drawRect(x + dx, row_y, row_w, 1, a_border);
                } else {
                    int inner_dx = dx + border_width;
                    int inner_w = w - 2 * inner_dx;
                    if (inner_w > 0) {
                        renderer->drawRect(x + dx, row_y, border_width, 1, a_border);
                        renderer->drawRect(x + dx + border_width, row_y, inner_w, 1, a_bg);
                        renderer->drawRect(x + w - dx - border_width, row_y, border_width, 1, a_border);
                    } else {
                        renderer->drawRect(x + dx, row_y, row_w, 1, a_border);
                    }
                }
            }
        }
    }

    static void draw_outline(
        tsl::gfx::Renderer *renderer,
        s32 x,
        s32 y,
        s32 width,
        s32 height,
        s32 thickness,
        tsl::Color color)
    {
        renderer->drawRect(x, y, width, thickness, renderer->a(color));
        renderer->drawRect(x, y + height - thickness, width, thickness, renderer->a(color));
        renderer->drawRect(x, y, thickness, height, renderer->a(color));
        renderer->drawRect(x + width - thickness, y, thickness, height, renderer->a(color));
    }

    static void draw_card(
        tsl::gfx::Renderer *renderer,
        s32 x,
        s32 y,
        s32 width,
        s32 height,
        tsl::Color bg,
        tsl::Color border,
        s32 border_width = 1)
    {
        draw_round_rect_surface(renderer, x, y, width, height, 4, bg, border, border_width);
    }

    static void draw_pill(
        tsl::gfx::Renderer *renderer,
        s32 x,
        s32 y,
        s32 width,
        s32 height,
        tsl::Color bg,
        tsl::Color border,
        s32 border_width = 1)
    {
        draw_round_rect_surface(renderer, x, y, width, height, height / 2, bg, border, border_width);
    }

    const OverlayPalette &current_palette() const
    {
        return get_overlay_palette(theme_);
    }

    static bool same_color(tsl::Color left, tsl::Color right)
    {
        return left.r == right.r && left.g == right.g && left.b == right.b;
    }

    tsl::Color policy_color(const PtcPolicyDisplay &policy) const
    {
        const auto &pal = current_palette();
        if (policy.state == PTC_POLICY_ACTIVE) return pal.danger;
        if (policy.state == PTC_POLICY_UNKNOWN || policy.state == PTC_POLICY_WAITING ||
            policy.state == PTC_POLICY_EXHAUSTED ||
            (policy.state == PTC_POLICY_PENDING && policy.minutes <= 15)) return pal.warning;
        if (policy.state == PTC_POLICY_AVAILABLE || policy.state == PTC_POLICY_TV_ONLY ||
            policy.state == PTC_POLICY_SKIPPED || policy.state == PTC_POLICY_WAIVED) return pal.success;
        return pal.text_secondary;
    }

    tsl::Color bedtime_policy_color(const PtcPolicyDisplay &policy) const
    {
        const auto &pal = current_palette();
        if (policy.state == PTC_POLICY_ACTIVE) return pal.night;
        return policy_color(policy);
    }

    tsl::Color dashboard_soft(tsl::Color color) const
    {
        const auto &pal = current_palette();
        if (same_color(color, pal.danger)) return pal.danger_soft;
        if (same_color(color, pal.warning)) return pal.warning_soft;
        if (same_color(color, pal.success)) return pal.success_soft;
        if (same_color(color, pal.night)) return pal.night_soft;
        return pal.accent_soft;
    }

    tsl::Color semantic_border(tsl::Color color) const
    {
        const auto &pal = current_palette();
        if (same_color(color, pal.danger)) return pal.danger_border;
        if (same_color(color, pal.warning)) return pal.warning_border;
        if (same_color(color, pal.success)) return pal.success_border;
        if (same_color(color, pal.night)) return pal.night_border;
        if (same_color(color, pal.accent)) return pal.accent;
        return pal.border_control;
    }

    void draw_progress_bar(tsl::gfx::Renderer *renderer, int x, int y, int w, int h,
        int permille, tsl::Color fill_color) const
    {
        if (w <= 4 || h <= 2) return;
        const auto &pal = current_palette();
        const int clamped = permille < 0 ? 0 : permille > 1000 ? 1000 : permille;
        draw_round_rect_surface(renderer, x, y, w, h, h / 2, pal.card_bg, pal.border_decorative, 1);
        const int inner_w = w - 2;
        const int fill_w = clamped <= 0 ? 0 : std::max(4, inner_w * clamped / 1000);
        if (fill_w > 0) {
            draw_round_rect_surface(renderer, x + 1, y + 1, std::min(inner_w, fill_w), h - 2,
                std::max(1, (h - 2) / 2), fill_color, fill_color, 0);
        }
    }

    static void draw_line_2px(tsl::gfx::Renderer *renderer, int x0, int y0, int x1, int y1,
        tsl::Color color)
    {
        const auto ink = renderer->a(color);
        int dx = std::abs(x1 - x0);
        int sx = x0 < x1 ? 1 : -1;
        int dy = -std::abs(y1 - y0);
        int sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        while (true) {
            renderer->drawRect(x0, y0, 2, 2, ink);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }

    // Unified 3-step micro stepper shared by Code Entry -> Preview -> Result.
    void draw_code_stepper(tsl::gfx::Renderer *renderer, int x, int y, int w, int active_step)
    {
        const auto &pal = current_palette();
        const PtcUiTextId labels[3] = {
            PTC_UI_T_OVERLAY_STEP_ENTER_CODE,
            PTC_UI_T_OVERLAY_STEP_PREVIEW,
            PTC_UI_T_OVERLAY_STEP_DONE,
        };
        const int gap = 6;
        const int cell_w = (w - gap * 2) / 3;
        const int cell_h = 26;
        for (int i = 0; i < 3; ++i) {
            const int rx = x + i * (cell_w + gap);
            const int rw = (i == 2) ? (w - i * (cell_w + gap)) : cell_w;
            const bool cur = i == active_step;
            const bool done = i < active_step;
            const auto bg = cur ? pal.accent_soft : done ? pal.success_soft : pal.card_bg;
            const auto bd = cur ? pal.accent : done ? pal.success_border : pal.border_decorative;
            const auto fg = cur ? pal.accent : done ? pal.success : pal.text_disabled;
            draw_round_rect_surface(renderer, rx, y, rw, cell_h, 4, bg, bd, cur ? 2 : 1);
            if (cur) {
                renderer->drawRect(rx + 6, y + cell_h - 3, rw - 12, 2, renderer->a(pal.accent));
            }
            const char *txt = ptc_ui_text(labels[i]);
            draw_localized_center(renderer, txt, rx + 4, y, rw - 8, cell_h, PTC_OVERLAY_FONT_CAPTION, fg);
        }
    }

    // Switch-native L/R segmented folder-style tab bar for Parent Quick Menu.
    // Built with strong tab affordance: recessed track, L/R shoulder keycaps,
    // full-width bottom rule, elevated active folder tab with 4px top/bottom accent
    // and open connection into the content pane below.
    void draw_parent_tab_bar(tsl::gfx::Renderer *renderer, int x, int y, int w,
        int active_tab, const int tab_available_counts[3], PtcOverlayRect out_tabs[3])
    {
        const auto &pal = current_palette();
        const PtcUiTextId labels[3] = {
            PTC_UI_T_OVERLAY_TAB_ALLOWANCE,
            PTC_UI_T_OVERLAY_TAB_RULES,
            PTC_UI_T_OVERLAY_TAB_RECOVERY,
        };
        const int bar_h = 50;
        const int shoulder_w = 32;
        const int shoulder_gap = 6;
        const int tabs_x = x + shoulder_w + shoulder_gap;
        const int tabs_w = w - 2 * (shoulder_w + shoulder_gap);
        const int tab_gap = 4;
        const int tab_w = (tabs_w - tab_gap * 2) / 3;

        // Recessed tab rail container background
        draw_round_rect_surface(renderer, x, y, w, bar_h - 2, 6, pal.panel_bg, pal.border_decorative, 1);

        // Full-width bottom baseline separating tab header from content pane
        renderer->drawRect(x, y + bar_h - 2, w, 2, renderer->a(pal.border_control));

        // Left L and Right R shoulder keycap badges
        const int cap_y = y + 7;
        const int cap_h = 34;
        draw_round_rect_surface(renderer, x + 3, cap_y, shoulder_w - 3, cap_h, 6,
            pal.card_raised, pal.accent, 1);
        draw_localized_center(renderer, "\uE0E4", x + 3, cap_y, shoulder_w - 3, cap_h,
            PTC_OVERLAY_FONT_CAPTION, pal.accent);

        const int r_cap_x = x + w - shoulder_w;
        draw_round_rect_surface(renderer, r_cap_x, cap_y, shoulder_w - 3, cap_h, 6,
            pal.card_raised, pal.accent, 1);
        draw_localized_center(renderer, "\uE0E5", r_cap_x, cap_y, shoulder_w - 3, cap_h,
            PTC_OVERLAY_FONT_CAPTION, pal.accent);

        for (int i = 0; i < 3; ++i) {
            const int tx = tabs_x + i * (tab_w + tab_gap);
            const int tw = (i == 2) ? (tabs_w - i * (tab_w + tab_gap)) : tab_w;
            const bool active = i == active_tab;
            const auto tab_accent = (i == 2) ? pal.danger : pal.accent;
            const auto tab_soft = (i == 2) ? pal.danger_soft : pal.accent_soft;

            out_tabs[i] = ptc_overlay_rect(tx, y + 2, tw, bar_h - 2);

            if (active) {
                // Elevated folder tab flush with the bottom pane:
                // bright top/side border, open bottom joining content, bold top cap + bottom bar.
                draw_round_rect_surface(renderer, tx, y + 2, tw, bar_h - 4, 6,
                    tab_soft, tab_accent, 2);
                // Square off the bottom corners so the active tab connects seamlessly to the rule
                renderer->drawRect(tx, y + bar_h - 8, 2, 8, renderer->a(tab_accent));
                renderer->drawRect(tx + tw - 2, y + bar_h - 8, 2, 8, renderer->a(tab_accent));
                renderer->drawRect(tx + 2, y + bar_h - 8, tw - 4, 8, renderer->a(tab_soft));
                // Bold 4px active tab underline along the baseline
                renderer->drawRect(tx + 2, y + bar_h - 4, tw - 4, 4, renderer->a(tab_accent));
                // Crisp 3px top accent cap
                renderer->drawRect(tx + 6, y + 2, tw - 12, 3, renderer->a(tab_accent));
            } else {
                // Recessed inactive tab sitting clearly behind the baseline
                draw_round_rect_surface(renderer, tx, y + 7, tw, bar_h - 11, 5,
                    pal.card_bg, pal.border_decorative, 1);
            }

            const char *label = ptc_ui_text(labels[i]);
            int font_size = PTC_OVERLAY_FONT_SECONDARY;
            if (static_cast<int>(measure_localized(renderer, label, font_size).first) > tw - 14) {
                font_size = PTC_OVERLAY_FONT_CAPTION;
            }
            const int text_y = active ? (y + 3) : (y + 7);
            const int text_h = active ? (bar_h - 9) : (bar_h - 11);
            draw_localized_center(renderer, label, tx + 4, text_y, tw - 8, text_h,
                font_size, active ? pal.text_primary : pal.text_secondary);

            // Small status dot on inactive tab if it has active/available actions
            if (!active && tab_available_counts && tab_available_counts[i] > 0) {
                const auto dot_col = (i == 2) ? pal.danger : pal.accent;
                renderer->drawRect(tx + tw - 9, y + 12, 4, 4, renderer->a(dot_col));
            }
        }
    }

    // Smooth rounded dashboard surface using Tesla's drawRect CPU spans.
    // Decoration stays strictly inside the published rectangle and needs no textures.
    void draw_dashboard_surface(tsl::gfx::Renderer *renderer, PtcOverlayRect rect,
        tsl::Color bg, tsl::Color border, bool emphasized = false)
    {
        if (rect.w <= 0 || rect.h <= 0) return;
        const int edge = emphasized ? 2 : 1;

        // Central body between top and bottom corner bands
        renderer->drawRect(rect.x, rect.y + 2, rect.w, rect.h - 4, renderer->a(border));
        renderer->drawRect(rect.x + edge, rect.y + 3, rect.w - edge * 2,
            rect.h - 6, renderer->a(bg));

        // Smooth rounded corner spans (circular arc: clips (0,0), (1,0), (0,1))
        // Top and bottom symmetric bands
        for (const int y : {rect.y, rect.y + rect.h - 1}) {
            // Row 0 / Row h-1: starts at x+2 to create smooth circular curve
            renderer->drawRect(rect.x + 2, y, rect.w - 4, 1, renderer->a(border));
        }

        for (const int y : {rect.y + 1, rect.y + rect.h - 2}) {
            // Row 1 / Row h-2: outer starts at x+1
            renderer->drawRect(rect.x + 1, y, rect.w - 2, 1, renderer->a(border));
            if (edge == 1) {
                // For 1px border, inner starts at x+3 so border is 2px wide (x+1, x+2) to 4-connect to row 0 (x+2)
                renderer->drawRect(rect.x + 3, y, rect.w - 6, 1, renderer->a(bg));
            }
            // For edge == 2, row 1 remains solid border
        }

        for (const int y : {rect.y + 2, rect.y + rect.h - 3}) {
            // Row 2 / Row h-3: outer starts at x+0
            // Border is at x+0, x+1 (inner at x+2 for edge=1, x+3 for edge=2)
            const int inner = edge == 1 ? 2 : 3;
            renderer->drawRect(rect.x + inner, y, rect.w - inner * 2, 1, renderer->a(bg));
        }

        // Subtly recessed top decorative highlight line
        renderer->drawRect(rect.x + 6, rect.y + edge, rect.w - 12, 1,
            renderer->a(current_palette().border_decorative));
    }

    void draw_child_icon(tsl::gfx::Renderer *renderer, ChildCardKind kind,
        int x, int y, tsl::Color color)
    {
        const auto ink = renderer->a(color);
        if (kind == ChildCardKind::Eye) {
            for (int row = 0; row < 12; ++row) {
                const int inset = std::abs(row * 2 - 11) - 1;
                renderer->drawRect(x + inset, y + row + 4, 2, 1, ink);
                renderer->drawRect(x + 20 - inset, y + row + 4, 2, 1, ink);
            }
            renderer->drawRect(x + 9, y + 8, 4, 6, ink);
        } else if (kind == ChildCardKind::Bedtime) {
            for (int row = 0; row < 20; ++row) {
                const int inset = std::abs(row - 9) / 2;
                const int width = row < 4 || row > 15 ? 16 - inset * 2 : 4;
                renderer->drawRect(x + inset + 2, y + row, width, 1, ink);
            }
        } else if (kind == ChildCardKind::Dock) {
            draw_outline(renderer, x, y + 2, 22, 14, 2, color);
            renderer->drawRect(x + 10, y + 16, 2, 3, ink);
            renderer->drawRect(x + 5, y + 19, 12, 2, ink);
        }
    }

    // Read-only top path bar shared by every non-child page (方案 A). The last
    // node is the current step; the root is dropped first when space is tight.
    struct PtcFlowPath {
        const char *nodes[3] = {nullptr, nullptr, nullptr};
        int count = 0;
    };

    int fit_rail_button_size(tsl::gfx::Renderer *renderer, const char *text, int width)
    {
        const int sizes[] = {PTC_OVERLAY_FONT_BTN, 26, PTC_OVERLAY_FONT_SECONDARY};
        for (const int size : sizes)
            if (overlay_text_height(renderer, text, width - 24, size) <= PTC_OVERLAY_RAIL_H - 8)
                return size;
        return PTC_OVERLAY_FONT_SECONDARY;
    }

    int draw_flow_bar(tsl::gfx::Renderer *renderer, int x, int y, int width,
        const PtcFlowPath &flow)
    {
        const auto &pal = current_palette();
        int count = flow.count < 0 ? 0 : flow.count > 3 ? 3 : flow.count;
        if (count == 0) return 0;
        const int line_h = (PTC_OVERLAY_FONT_CAPTION * 6 + 4) / 5;
        auto node_width = [&](const char *key) {
            return static_cast<int>(measure_localized(renderer, key,
                PTC_OVERLAY_FONT_CAPTION).first);
        };
        auto total_width = [&](int start) {
            int total = 4 + 8;
            for (int i = start; i < count; ++i) {
                if (i > start) total += 8 + node_width(">") + 8;
                total += node_width(flow.nodes[i]);
            }
            return total;
        };
        int start = 0;
        if (total_width(0) > width && count > 2) start = 1;
        if (total_width(start) > width && count - start > 1) start = count - 1;
        renderer->drawRect(x, y + 5, 4, 16, renderer->a(pal.accent));
        int cursor = x + 12;
        for (int i = start; i < count; ++i) {
            if (i > start) {
                // Keep 8px on both sides of the separator. Drawing it at the slot
                // start left 0px before and 16px after, which crowded the node text.
                const int sep = node_width(">");
                overlay_text(renderer, ">", cursor + 8, y, 16, PTC_OVERLAY_FONT_CAPTION,
                    pal.text_disabled);
                cursor += 8 + sep + 8;
            }
            const int available = width - (cursor - x);
            const bool current = i == count - 1;
            overlay_text(renderer, flow.nodes[i], cursor, y, available,
                PTC_OVERLAY_FONT_CAPTION, current ? pal.text_primary : pal.text_secondary);
            cursor += node_width(flow.nodes[i]);
        }
        return line_h;
    }

    void dashboard_panel(tsl::gfx::Renderer *renderer,
        std::initializer_list<OverlayPanelLine> lines, tsl::Color color, bool quiet = false)
    {
        const auto &vp = page_layout_.viewport;
        const int gap = (parent_view_ == ParentView::Child || parent_view_ == ParentView::Pin) ? 6 : 12;
        int height = 0;
        for (const auto &line : lines)
            height += overlay_text_height(renderer, line.text, vp.w - 36, line.size) + gap;
        draw_dashboard_surface(renderer, ptc_overlay_rect(vp.x + 4,
            flow_y_ - static_cast<int>(page_scroll_), vp.w - 8, height + 8),
            quiet ? tsl::Color{1, 2, 3, 15} : dashboard_soft(color),
            quiet ? color : current_palette().border_decorative, false);
        renderer->drawRect(vp.x + 4, flow_y_ + 6 - static_cast<int>(page_scroll_),
            quiet ? 1 : 3, height - 4, renderer->a(color));
        flow_y_ += 4;
        for (const auto &line : lines) flow_text(renderer, line.text, line.size, line.color);
        flow_y_ += 8;
    }

    void draw_parent_action_icon(tsl::gfx::Renderer *renderer,
        PtcOverlayParentAction action, int x, int y, tsl::Color color)
    {
        if (action == PTC_OVERLAY_PARENT_SKIP_EYE_CARE)
            draw_child_icon(renderer, ChildCardKind::Eye, x, y, color);
        else if (action == PTC_OVERLAY_PARENT_WAIVE_DOCK)
            draw_child_icon(renderer, ChildCardKind::Dock, x, y, color);
        else if (action == PTC_OVERLAY_PARENT_SKIP_BEDTIME ||
                 action == PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP ||
                 action == PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP ||
                 action == PTC_OVERLAY_PARENT_DISABLE_BEDTIME)
            draw_child_icon(renderer, ChildCardKind::Bedtime, x, y, color);
        else if (action == PTC_OVERLAY_PARENT_RESTORE_SNAPSHOT) {
            draw_outline(renderer, x + 4, y + 4, 16, 14, 2, color);
            renderer->drawRect(x, y + 5, 10, 2, renderer->a(color));
            for (int step = 0; step < 4; ++step) {
                renderer->drawRect(x + step, y + 5 - step, 2, 1, renderer->a(color));
                renderer->drawRect(x + step, y + 6 + step, 2, 1, renderer->a(color));
            }
        }
        else {
            draw_outline(renderer, x + 1, y + 1, 20, 20, 2, color);
            renderer->drawRect(x + 10, y + 5, 2, 7, renderer->a(color));
            renderer->drawRect(x + 10, y + 10, 6, 2, renderer->a(color));
        }
    }

    void format_overlay_school_next(const PtcScheduleWindow &next, int today_day_index,
        char *out, size_t out_size, bool *out_is_today = nullptr) const
    {
        if (out_is_today) *out_is_today = false;
        if (!out || out_size == 0) return;
        const unsigned sh = next.start_minute / 60u;
        const unsigned sm = next.start_minute % 60u;
        const unsigned eh = next.end_minute / 60u;
        const unsigned em = next.end_minute % 60u;
        if (today_day_index >= 0 && static_cast<int>(next.start_day_index) == today_day_index) {
            if (out_is_today) *out_is_today = true;
            std::snprintf(out, out_size, ptc_ui_text(PTC_UI_T_OVERLAY_SCHOOL_TODAY_NEXT_FMT), sh, sm, eh, em);
            return;
        }
        if (today_day_index >= 0 && static_cast<unsigned>(next.start_day_index) == static_cast<unsigned>(today_day_index) + 1u) {
            std::snprintf(out, out_size, ptc_ui_text(PTC_UI_T_OVERLAY_SCHOOL_TOMORROW_NEXT_FMT), sh, sm, eh, em);
            return;
        }
        if (today_day_index >= 0 && static_cast<int>(next.start_day_index) > today_day_index &&
            static_cast<unsigned>(next.start_day_index - today_day_index) < 7u) {
            const char *weekday = ptc_ui_weekday_label(ptc_weekday_from_day_index(next.start_day_index));
            std::snprintf(out, out_size, ptc_ui_text(PTC_UI_T_OVERLAY_SCHOOL_WEEKDAY_NEXT_FMT), weekday, sh, sm, eh, em);
            return;
        }
        uint16_t year = 0;
        uint8_t month = 0, dom = 0;
        if (ptc_date_from_day_index(next.start_day_index, &year, &month, &dom)) {
            std::snprintf(out, out_size, ptc_ui_text(PTC_UI_T_OVERLAY_SCHOOL_DATE_NEXT_FMT),
                static_cast<unsigned>(month), static_cast<unsigned>(dom), sh, sm, eh, em);
            return;
        }
        std::snprintf(out, out_size, ptc_ui_text(PTC_UI_T_SCHOOL_NEXT_FMT), sh, sm, eh, em);
    }

    static const char *transport_stage(const PtcOverlayBridge *bridge)
    {
        if (bridge->waiting) {
            if (ptc_overlay_bridge_transport_state(bridge) == PTC_TRANSPORT_ROUTE_IPC_SD_RESULT)
                return ptc_ui_text(PTC_UI_T_READING_BACKGROUND_RESULTS);
            return ptc_ui_text(PTC_UI_T_WAITING_FOR_BACKGROUND_PROCESSING);
        }
        return "";
    }

    bool bedtime_restricted() const
    {
        return displayed_summary_.valid && displayed_summary_.bedtime_active &&
            !displayed_summary_.bedtime_skipped;
    }

    bool school_restricted() const
    {
        return displayed_summary_.valid && displayed_summary_.school.current.active;
    }

    bool eye_care_restricted() const
    {
        return displayed_summary_.valid && displayed_summary_.eye_care_enabled &&
            std::strcmp(displayed_summary_.eye_care_phase, "resting") == 0;
    }

    bool access_recovery_visible() const
    {
        return parent_view_ != ParentView::Child;
    }

    // Single source for "what is happening right now". The parent band and the
    // status-details hero must never disagree about the current restriction.
    struct OverlayCurrentState {
        const char *text;
        tsl::Color color;
        bool normal;
    };

    bool control_disabled() const
    {
        return has_status_snapshot_ && displayed_summary_.valid && displayed_summary_.disable_flag_present;
    }

    OverlayCurrentState current_state_line(bool stale) const
    {
        const auto &pal = current_palette();
        if (control_disabled()) {
            // Control status is independent of console-usage availability. Old
            // or failed refreshes retain only the last confirmed disabled state.
            const bool old = !last_refresh_tick_ || status_snapshot_is_stale(status_display_age_ns) ||
                (error_ && last_request_kind_ == OverlayRequestKind::Status);
            return {ptc_ui_text(old ? PTC_UI_T_OVERLAY_DISABLED_LAST_KNOWN :
                PTC_UI_T_OVERLAY_CONTROL_DISABLED), pal.warning, false};
        }
        if (stale) return {ptc_ui_text(PTC_UI_T_STATUS_PENDING_REFRESH), pal.warning, false};
        if (bedtime_restricted()) return {ptc_ui_text(PTC_UI_T_BEDTIME_ACTIVE_3), pal.danger, false};
        if (school_restricted()) return {ptc_ui_text(PTC_UI_T_SCHOOL_ACTIVE), pal.danger, false};
        if (eye_care_restricted()) return {ptc_ui_text(PTC_UI_T_EYE_CARE_RESTING), pal.warning, false};
        if (displayed_summary_.dock_restriction_active) return {ptc_ui_text(PTC_UI_T_DOCK_TITLE), pal.danger, false};
        if (displayed_summary_.daily_restriction_active)
            return {ptc_ui_text(PTC_UI_T_DAILY_LIMIT_REACHED_2), pal.danger, false};
        return {ptc_ui_text(PTC_UI_T_NORMAL_PLAY_AVAILABLE), pal.success, true};
    }

    PtcUiTextId parent_action_label_id(int action) const
    {
        switch (action) {
        case PTC_OVERLAY_PARENT_ADD_MINUTES: return PTC_UI_T_QUICK_GRANT;
        case PTC_OVERLAY_PARENT_UNLIMITED: return PTC_UI_T_NO_LIMIT_TODAY;
        case PTC_OVERLAY_PARENT_SKIP_BEDTIME: return ptc_schedule_id_is_school(
            ptc_overlay_parent_skip_instance_id(&displayed_summary_)) ? PTC_UI_T_SCHOOL_SKIP : PTC_UI_T_SKIP_BEDTIME;
        case PTC_OVERLAY_PARENT_SKIP_EYE_CARE: return PTC_UI_T_EYE_CARE_SKIP;
        case PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP: return PTC_UI_T_RESTORE_THIS_BEDTIME;
        case PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP: return PTC_UI_T_SCHOOL_UNSKIP;
        case PTC_OVERLAY_PARENT_DISABLE_BEDTIME: return PTC_UI_T_TURN_OFF_BEDTIME_PLAN;
        case PTC_OVERLAY_PARENT_WAIVE_DOCK: return PTC_UI_T_DOCK_WAIVE;
        case PTC_OVERLAY_PARENT_RESTORE_SNAPSHOT: return PTC_UI_T_RESTORE_PRE_INSTALL_SETTINGS_DEACTIVATE;
        default: return PTC_UI_T_ACTION_NOT_AVAILABLE;
        }
    }

    PtcScheduleWindow school_action_window(int action) const
    {
        const auto &school = displayed_summary_.school;
        if (action == PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP) return school.skipped;
        if (action == PTC_OVERLAY_PARENT_SKIP_BEDTIME &&
            ptc_schedule_id_is_school(ptc_overlay_parent_skip_instance_id(&displayed_summary_)))
            return school.current.active ? school.current : school.next;
        return {};
    }

    bool parent_confirm_requires_hold() const
    {
        // A skipped school period may already be active when the backend handles the request.
        if (parent_action_ == PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP) return true;
        if (parent_action_ != PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP) return false;
        if (parent_bedtime_window_id_ != 0 &&
            displayed_summary_.bedtime_window_instance_id != parent_bedtime_window_id_) return false;
        return displayed_summary_.bedtime_active && displayed_summary_.bedtime_skipped;
    }

    bool parent_confirm_requested(bool pressed, bool held, bool touched, int elapsed_ms)
    {
        if (parent_confirm_requires_hold())
            return ptc_overlay_hold_update(&confirm_hold_, held, elapsed_ms, 1000);
        ptc_overlay_hold_reset(&confirm_hold_);
        return pressed || touched;
    }

    void invalidate_school_window(uint64_t instance_id)
    {
        auto &school = displayed_summary_.school;
        for (auto *window : {&school.current, &school.next, &school.skipped}) {
            if (window->window_instance_id == instance_id) *window = {};
        }
        last_refresh_tick_ = 0;
    }

    bool is_keypad_mode() const
    {
        return keypad_active_ || (input_ != nullptr && input_->length > 0);
    }

    const char *parent_action_reason(PtcOverlayParentAction action) const
    {
        if (bridge_->waiting) return ptc_ui_text(PTC_UI_T_BACKGROUND_PROCESSING);
        if (action != PTC_OVERLAY_PARENT_RESTORE_SNAPSHOT &&
            (!has_status_snapshot_ || last_refresh_tick_ == 0 || status_is_stale()))
            return ptc_ui_text(PTC_UI_T_PLEASE_REFRESH_THE_STATUS_FIRST);
        return ptc_overlay_parent_action_unavailable_reason(&displayed_summary_, action);
    }

    bool parent_action_requires_hold(PtcOverlayParentAction action) const
    {
        if (action == PTC_OVERLAY_PARENT_ADD_MINUTES ||
            action == PTC_OVERLAY_PARENT_SKIP_BEDTIME ||
            action == PTC_OVERLAY_PARENT_SKIP_EYE_CARE || action == PTC_OVERLAY_PARENT_WAIVE_DOCK ||
            action == PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP ||
            action == PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP) return false;
        return true;
    }

    const char *request_label() const
    {
        OverlayRequestKind kind = active_request_kind_ != OverlayRequestKind::None
            ? active_request_kind_ : last_request_kind_;
        switch (kind) {
        case OverlayRequestKind::Status: return ptc_ui_text(PTC_UI_T_REFRESH_TODAY_S_STATUS);
        case OverlayRequestKind::PreviewOfflineCode: return ptc_ui_text(PTC_UI_T_PREVIEW_TODAY_S_GRANT);
        case OverlayRequestKind::OfflineCode: return ptc_ui_text(PTC_UI_T_SUBMIT_TODAY_S_GRANT);
        case OverlayRequestKind::ClaimDailyBuffer: return ptc_ui_text(PTC_UI_T_RECEIVE_INDEPENDENT_BUFFERING);
        case OverlayRequestKind::AddTodayMinutes: return ptc_ui_text(PTC_UI_T_QUICK_GRANT);
        case OverlayRequestKind::DisableTodayLimit: return ptc_ui_text(PTC_UI_T_NO_LIMIT_TODAY);
        case OverlayRequestKind::SkipBedtime: return ptc_ui_text(PTC_UI_T_SKIP_BEDTIME);
        case OverlayRequestKind::SkipSchool: return ptc_ui_text(PTC_UI_T_SCHOOL_SKIP);
        case OverlayRequestKind::SkipEyeCare: return ptc_ui_text(PTC_UI_T_EYE_CARE_SKIP);
        case OverlayRequestKind::WaiveDock: return ptc_ui_text(PTC_UI_T_DOCK_WAIVE);
        case OverlayRequestKind::ClearBedtimeSkip: return ptc_ui_text(PTC_UI_T_RESTORE_THIS_BEDTIME);
        case OverlayRequestKind::ClearSchoolSkip: return ptc_ui_text(PTC_UI_T_SCHOOL_UNSKIP);
        case OverlayRequestKind::DisableBedtime: return ptc_ui_text(PTC_UI_T_TURN_OFF_BEDTIME_PLAN);
        case OverlayRequestKind::RestoreInstallSnapshot:
            return ptc_ui_text(PTC_UI_T_RESTORE_PRE_INSTALL_SETTINGS_DEACTIVATE);
        default: return ptc_ui_text(PTC_UI_T_NOT_STARTED);
        }
    }

    void format_refresh_age(char *out, size_t out_size) const
    {
        if (!out || out_size == 0) return;
        if (active_request_kind_ == OverlayRequestKind::Status && bridge_->waiting) {
            std::snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_REFRESHING));
            return;
        }
        if (!has_status_snapshot_ || last_refresh_tick_ == 0) {
            std::snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_HAS_NOT_BEEN_REFRESHED_YET));
            return;
        }
        const u64 age_seconds = armTicksToNs(armGetSystemTick() - last_refresh_tick_) / 1000000000ULL;
        if (age_seconds < 2) {
            std::snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_JUST_REFRESHED));
        } else if (age_seconds < 60) {
            std::snprintf(out, out_size, ptc_ui_text(PTC_UI_T_LLU_SEC_AGO), static_cast<unsigned long long>(age_seconds));
        } else {
            std::snprintf(out, out_size, ptc_ui_text(PTC_UI_T_LLU_MIN_AGO), static_cast<unsigned long long>(age_seconds / 60));
        }
    }

    static constexpr u64 status_action_age_ns = 30000000000ULL;
    static constexpr u64 status_display_age_ns = 45000000000ULL;

    bool status_snapshot_is_stale(u64 max_age_ns) const
    {
        if (!has_status_snapshot_ || last_refresh_tick_ == 0) return false;
        const u64 tick = armGetSystemTick();
        return tick < last_refresh_tick_ ||
            armTicksToNs(tick - last_refresh_tick_) >= max_age_ns;
    }

    bool status_is_stale(u64 max_age_ns = status_action_age_ns) const
    {
        return status_snapshot_is_stale(max_age_ns) ||
            (displayed_summary_.usage_present && !displayed_summary_.played_minutes_available);
    }

    bool needs_refresh() const
    {
        return !has_status_snapshot_ || last_refresh_tick_ == 0 || status_is_stale(status_display_age_ns);
    }

    bool child_snapshot_usable(const PtcCompanionResultSummary &summary, int &day, int &second) const
    {
        day = second = -1;
        bool clock_fresh = true;
#ifdef PTC_OVERLAY_PREVIEW_CLOCK
        if (preview_clock_) {
            day = 2469;
            second = 496 * 60;
        } else
#endif
        {
            const u64 tick = armGetSystemTick();
            const uint64_t age = usage_snapshot_tick_ != 0 && tick >= usage_snapshot_tick_
                ? armTicksToNs(tick - usage_snapshot_tick_) / 1000000000ULL : UINT64_MAX;
            clock_fresh = ptc_policy_snapshot_clock(&summary, age, &day, &second);
        }
        return summary.valid && summary.day_index == day && clock_fresh && has_status_snapshot_ && last_refresh_tick_ != 0;
    }

    bool child_status_fresh(const PtcCompanionResultSummary &summary, int &day, int &second) const
    {
        // Missing console usage does not invalidate independently reported rules.
        if (!child_snapshot_usable(summary, day, second) || status_snapshot_is_stale(status_display_age_ns) ||
            (error_ && last_request_kind_ == OverlayRequestKind::Status)) return false;
        const auto &current = summary.school.current;
        const auto &next = summary.school.next;
        // A known school boundary takes precedence over the age of the display snapshot.
        return (!current.active || current.start_day_index != day || second < current.end_minute * 60) &&
            (!next.active || next.start_day_index != day || second < next.start_minute * 60);
    }

    PtcOverlayEyeCareDisplay child_eye_care_status(const PtcCompanionResultSummary &summary) const
    {
        int day, second;
        const bool usable = child_snapshot_usable(summary, day, second);
        const auto age = last_refresh_tick_ ? armTicksToNs(armGetSystemTick() - last_refresh_tick_) / 1000000000ULL : 0;
        PtcOverlayEyeCareDisplay eye;
        ptc_overlay_project_eye_care(&summary, usable, static_cast<int64_t>(age), &eye);
        return eye;
    }

    PtcPolicyStatus child_policy_status(const PtcCompanionResultSummary &summary) const
    {
        int day, second;
        const bool fresh = child_status_fresh(summary, day, second);
        const bool usable = child_snapshot_usable(summary, day, second);
        PtcPolicyStatus policies;
        ptc_policy_status_project(usable ? &summary : nullptr, fresh, day, second, &policies);
        return policies;
    }

    // Countdown expiry is the one transition the child watches happen, so it is
    // the one place where reading status immediately is expected rather than an
    // extra request. The watcher fires at most once per break/window instance.
    void observe_child_countdown()
    {
        int day = -1, second = -1;
        const auto reason = ptc_overlay_detail_reason(&displayed_summary_);
        const bool usable = (reason == PTC_REASON_BEDTIME || reason == PTC_REASON_EYE) &&
            child_snapshot_usable(displayed_summary_, day, second);
        // Eye-care rest ages from the status receipt, exactly like the countdown
        // the child sees. The bedtime clock ages from the request start that
        // produced local_second_of_day; previews pin their own clock.
        const uint64_t rest_elapsed = last_refresh_tick_ != 0 &&
            armGetSystemTick() >= last_refresh_tick_
            ? armTicksToNs(armGetSystemTick() - last_refresh_tick_) / 1000000000ULL : UINT64_MAX;
        const int64_t rest_age = rest_elapsed > static_cast<uint64_t>(INT64_MAX)
            ? -1 : static_cast<int64_t>(rest_elapsed);
        int64_t clock_age = 0;
#ifndef PTC_OVERLAY_PREVIEW_CLOCK
        const uint64_t clock_elapsed = usage_snapshot_tick_ != 0 &&
            armGetSystemTick() >= usage_snapshot_tick_
            ? armTicksToNs(armGetSystemTick() - usage_snapshot_tick_) / 1000000000ULL : UINT64_MAX;
        clock_age = clock_elapsed > static_cast<uint64_t>(INT64_MAX)
            ? -1 : static_cast<int64_t>(clock_elapsed);
#endif
        PtcPolicyCountdown countdown;
        ptc_policy_status_countdown(&displayed_summary_, usable, rest_age, clock_age, &countdown);
        if (ptc_overlay_countdown_watch_elapsed(&countdown_watch_,
                countdown.instance_id, countdown.seconds))
            countdown_recheck_pending_ = true;
    }

#include "render_pages.hpp"
