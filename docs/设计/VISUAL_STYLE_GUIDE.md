# Visual Style and Design Guide

[English](VISUAL_STYLE_GUIDE.md) | [简体中文](视觉风格与设计指南.md) | [Interactive Preview (HTML)](theme_preview.html) | [Design Index](../README_en.md#design)

This guide defines the visual design system, color palette, and layout principles for PlayWise on Nintendo Switch. It provides clear standards for Companion NRO pages, settings menus, overlays, and detail panels to ensure consistent aesthetics, high readability, and reliable rendering across handheld and docked modes. Open [`theme_preview.html`](theme_preview.html) in your browser for an interactive preview of the full light/dark palette and UI components.

> Maintenance rule: place new page layout or interaction contracts in the matching domain section (Sections 6–8) rather than stacking loose paragraphs before Section 1; process review mockups are archived under [UI Layout Optimization Archive](页面优化/README.md).

---

## 1. Design Philosophy & Runtime Contracts

### 1.1 Hardware & Viewing Distances
* **Handheld Mode (720p)**: 6.2 / 7.0-inch display viewed at 30–40 cm. Requires crisp typography (body $\ge$ 12px, captions $\ge$ 9px) and clear vector primitives with distinct contrast.
* **Docked Mode (1080p)**: TV screen viewed at 2–3 m. Requires moderate color saturation, zero harsh full-screen white glare, and prominent status pills and remaining-time indicators visible from afar.

### 1.2 Software Rasterization & Geometric Micro-Aesthetics
* **Pure CPU Software Rendering**: PlayWise relies on CPU rasterization directly to the frame buffer (no GPU shaders, no hardware MSAA).
* **Lightweight Geometric Micro-Texture**:
  * Cards and panels use smooth rounded rectangles (4px / 8px / 12px / 16px).
  * Icons are drawn procedurally as compact vector micro-icons (clock, crescent moon, eye, gamepad, calendar, gift, trend lines, etc.) with 1–2px line widths for crispness and performance.
  * Status pills use subtle 4px rounded corners for a modern, breathy, flat card feel.

### 1.3 Dual-Theme System Contract
All pages must adapt seamlessly to both color modes, matching system or user preferences:
* **Light Mode**: Warm paper, mist white and graphite-cool white surfaces with low-glare ink text for bright rooms and TV viewing.
* **Dark Mode**: Per-style warm charcoal, ink-green, near-black or aubergine layers with restrained semantic tints for low-light comfort.

---

## 2. Color Palette & Semantic System

### 2.1 Base Surface & UI Styles (`companion/nro/ui_theme.c`)

PlayWise supports real-time runtime switching across 4 calibrated UI styles with zero code changes, adhering strictly to the 4-bit RGBA4444 dark contract (each channel is a multiple of 0x11; the default Graphite dark body text reaches about 13.7:1 against its card surface, and every style meets its own contrast floors). Each style owns its neutral ramp, surface layers and semantic colors; the accent is reserved for focus and primary actions. Light NRO colors are defined in `companion/nro/ui_theme.c`. All four `DARK_*_PALETTE` entries (including `DARK_PALETTE` for Paper & Ink) retain the 4-bit RGBA4444 baseline. Color channels are multiples of `0x11` and match the corresponding mappings in `companion/overlay/source/render_types.hpp` exactly (Delta = 0).

| UI Style | Light Accent (`accent`) | Light Soft (`accent_soft`) | Dark Accent (4-bit) | Dark Soft (4-bit) | Aesthetic & Concept |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **0. Graphite (Default)** | `#3655CE` | `#E8EEFF` | `#88AAEE` | `#223344` | Cool graphite, clear blue, product-like near-black layers |
| **1. Paper & Ink** | `#2C4A6E` | `#E7EDF4` | `#99BBDD` | `#223344` | Warm paper, ink-blue, low glare, warm-charcoal night |
| **2. Mist Teal** | `#096E60` | `#DDF5EE` | `#77CCBB` | `#113333` | Mist green, porcelain teal, breathing room |
| **3. Dusk** | `#6D3FD1` | `#F0E8FF` | `#9988EE` | `#222244` | Modern lavender, iris accent, cool-toned night-friendly |

#### Global Surface & Structural Colors

The table below shows the default Graphite style. Switching styles changes the neutral layers, semantic colors and Overlay palette together.

| Semantic Role | Light Mode | Dark Mode | Usage Description |
| :--- | :--- | :--- | :--- |
| **Page Background (`page_bg`)** | `#EEF2FB` | `#111111` | Cool white / neutral charcoal canvas |
| **Base Surface (`surface`)** | `#FBFDFF` | `#222222` | Top-level cards, main panels (4-bit RGBA4444 safe) |
| **Raised Surface (`surface_raised`)** | `#E4ECF9` | `#333333` | Secondary containers, result summary cards |
| **Decorative Border (`border_decorative`)** | `#D5E0F1` | `#444444` | Subtle card dividers and panel strokes (1px) |
| **Control Border (`border_control`)** | `#677C9C` | `#888888` | Interactive buttons, inactive input frames |
| **Primary Text (`text_primary`)** | `#0F1A2E` | `#EEEEEE` | Key headlines, major numbers, body emphasis |
| **Secondary Text (`text_secondary`)** | `#455674` | `#BBBBBB` | Subtitles, labels, auxiliary metrics |
| **Disabled Text (`text_disabled`)** | `#71819B` | `#777777` | Disabled actions, placeholders, decorative glyphs |

---

### 2.2 Semantic Status Colors

The values below are for the default Graphite style. PlayWise pairs **saturated foregrounds with ultra-soft pastel backgrounds**. Muddy or grayish intermediate tones (such as legacy `#865600`) are strictly avoided.

#### A. Active / Success / Sufficient (Success)
* **Context**: Quota active, grant confirmed, rules satisfied, schedule running.
* **Light Mode**:
  * Soft Background (`UI_SUCCESS_SOFT`): `#DEF6EB` (restrained green)
  * Border: `#8FD8BA` (muted grass green, 1–2px)
  * Solid / Text / Foreground (`UI_SUCCESS`): `#087452` (calm green)
* **Dark Mode**:
  * Soft Background: `#113322` (deep green)
  * Border: `#336644`
  * Solid / Text / Foreground: `#77CC99` (soft bright green)

#### B. Warning / Rest / Pending (Warning)
* **Context**: Eye-care rest underway, quota running low, pending changes, bedtime approaching.
* **Light Mode**:
  * Soft Background (`UI_WARNING_SOFT`): `#FFF1D8` (warm amber cream)
  * Border: `#EFC98A` (warm amber border, 1–2px, reinforcing outer contour)
  * Solid / Text / Foreground (`UI_WARNING`): `#9C5508` (deep amber, WCAG AA >= 4.5:1 compliant)
  * Warning text on soft background (`warning_text`): `#824207`
* **Dark Mode**:
  * Soft Background: `#332211` (deep warm brown)
  * Border: `#775522`
  * Solid / Text / Foreground: `#EEBB66` (soft warm gold)

#### C. Restriction / Danger / Exhausted (Danger)
* **Context**: Daily limit reached, bedtime lock active, quota exhausted, safety error.
* **Light Mode**:
  * Soft Background (`UI_DANGER_SOFT`): `#FDE7EA` (soft red)
  * Border: `#F1ABB6` (red)
  * Solid / Text / Foreground (`UI_DANGER`): `#BA273D` (calm red)
* **Dark Mode**:
  * Soft Background: `#441122` (deep red)
  * Border: `#882233`
  * Solid / Text / Foreground: `#EE8899` (soft coral red)

#### D. Primary Accent & Information (Accent / Info)
* **Context**: Focus rings, decision sequence pills, keyframe dots, default active segments.
* **Light Mode**: Accent `#3655CE` (clear blue), Soft background `#E8EEFF`.
* **Dark Mode**: Accent `#88AAEE` (mist blue), Soft background `#223344`.

---


#### E. Night & Bedtime Schedule (Night)
* **Context**: Bedtime schedule active, nightly curfew countdown, peaceful wind-down.
* **Light Mode**: Solid `#5646BF` (night violet), Soft background `#ECE9FF`, Border `#C0B6F4`.
* **Dark Mode**: Solid `#BBAAFF`, Soft background `#221144`, Border `#554488`.

## 3. Spatial Typography & Dynamic Alignment Contracts

To prevent text collisions across variable font widths and multiple localizations (English, Simplified/Traditional Chinese), the following rules must be maintained:

### 3.1 Edge-to-Edge Card Layout
In list rows, health-care cards, and decision cells, content must strictly separate into a **left-anchored zone** and a **right-anchored zone**:
```
+---------------------------------------------------------------------------------+
| [Icon] Title Text [Adaptive Dynamic Pill]             Right Metric & Detail Text |
| (Left-anchored: icon_x -> title_x -> pill_x)           (Right-anchored: align-R) |
+---------------------------------------------------------------------------------+
```
1. **Left-Anchoring (Dynamic Following)**:
   * Pills follow dynamically immediately after the title text. Never use hardcoded absolute X offsets.
   * Formula:
     $$\text{pill\_x} = \text{title\_x} + \text{measure\_text}(\text{title}) + 8$$
2. **Right-Anchoring (Right Alignment)**:
   * Metric and descriptive text must first measure its text width, then subtract from the right inner padding.
   * Formula:
     $$\text{desc\_x} = \text{card\_x} + \text{card\_width} - \text{padding\_right} - \text{measure\_text}(\text{desc})$$
   * This contract guarantees zero overlapping between short 4-character CJK words and longer 25-character European text strings.

Measure and draw large values and units separately. `ui_large_value_size` steps down through 64 → 60 → 56 → 48 → 38 px using the available width and height and the gap to the unit. `ui_leading_width` reserves space for the measured trailing content and minimum gap before fitting the leading label.

### 3.2 Spacing & Grid System
* **Global Margin**: Fixed at 108px left and right; main cards occupy `1064px` width (centered across 1280px Switch resolution: $108 + 1064 + 108 = 1280$).
* **Card Padding**: Standard panels use 16px or 20px padding; compact sub-cards use 12px.
* **Vertical Rhythm**:
  * Major section gap: 16px / 20px
  * Header to sub-card gap: 12px
  * Inline icon-to-text gap: 6px / 8px


### 3.3 Classic 3-Section Console Shell Framing Contract
Across the Nintendo Switch 1280x720 global canvas, all main pages (Child Home, Parent Today) and second-level subpages (Time Plans, Settings, Offline Grants, Support & Recovery) uniformly follow the classic 3-section console shell framing:
1. **Top Header Bar (Y=0–104)**:
   * Anchored with a subtle elevated surface tint (blending 43% surface in Light mode, 47% surface in Dark mode), bounding the app icon, title, subtitle, and top-right time status capsule.
   * **Title & Subtitle Decoupling**: In the Parent Console root views, the top header title is unified to global identity **"Parent Console"** (`PTC_UI_T_PARENT_CONSOLE`, 30px font), eliminating the redundant 100% duplicate naming with the currently active tab; the subtitle (18px font) dynamically displays module context in `<module name> / <module description>` format (e.g. `Today's Schedule / Daily quota adjustments and one-off actions`). When navigating to secondary subpages (e.g., Weekly Plan, Bedtime), the header title smoothly switches to the subpage name.
   * A full-width 1px hairline divider rule (border_decorative) spans across Y=104, establishing an architectural boundary.
   * **Status Capsule Breathing Contract**: Base position is Y=18, height 66px (vertical center Y=51 aligns harmoniously with the left app icon Y=49). When active policy rows (such as TV mode or bedtime restrictions) expand capsule height to 82px, the bottom edge is strictly clamped to Y<=94, ensuring at least 10px of clear breathing clearance to the divider line at Y=104, eliminating crowding.
2. **Central Main Stage (Y=105–651)**:
   * **Segmented Rail Track for Level-1 Navigation & Stage Breathing Buffer**:
     * Parent Zone Level-1 navigation uses an integrated full-width segmented rail track (`ptc_ui_parent_tab_track_rect`): bounds X=54..1226 (width 1172px), Y=116..160 (height 44px), corner radius 14px, filled with `UI_SURFACE` and outlined with `1px UI_BORDER`.
     * Physical shoulder key caps are embedded at both ends (`ptc_ui_parent_shoulder_key_rect`): left end hosts `[L]` (X=66, Y=124, 34×28px), right end symmetrically hosts `[R]` (X=1178, Y=124, 34×28px), establishing strong handheld switching mental anchors.
     * The 5 navigation tabs are evenly distributed within the rail track (`ptc_ui_parent_tab_rect`): starting at X=118, each 196px wide with 14px gaps, Y=120..156 (height 36px), corner radius 10px; the active indicator pill smoothly slides along the rail, while inactive tabs use soft `UI_RAISED`. Touch input supports tapping tabs directly as well as tapping the physical `[L]` / `[R]` ends to switch pages.
     * A balanced 12–16px vertical breathing space is maintained between the top hairline (Y=104) and the rail track, and 16px between the track bottom (Y=160) and content cards (Y=176). Subpage back button start aligns with Y=120, preserving uniform visual rhythm across the application.
   * **Stage cards and buttons** share fills, borders, shadows, focus, and disabled states through `draw_control_surface`. In both handheld and docked modes, `draw_focus_ring` draws a solid 3 px `UI_FOCUS` ring outside the control. Only the glow pulses. Controls with press feedback change fill brightness for a 100 ms touch feedback window.
   * **Settings Secondary Pages Use the Full-Page Shell**: Appearance theme, UI language, parent shortcut keys, homebrew entry, family activity and software info no longer open as modal dialogs over the settings root. Each one repaints the whole console shell, then draws the page header and time capsule, the `B  Back to Safety & Preferences` pill and the `Safety & Preferences / <page>` breadcrumb, keeps content inside the `Y=176..651` stage and puts its actions on the footer row (`Y=664..708`). The header back pill, footer back and the B key share one rect, matching the time-plan subpages exactly.
   * **Appearance Theme Page: Two Radio Groups, One Commit**: Theme mode (Follow System / Light / Dark) and design style (Graphite / Paper & Ink / Mist Teal / Dusk) are each a radio group. Each card draws an 18px radio marker in its top-left corner: unselected is a 2px `border_control` ring, selected is a 3px accent ring with a 4px solid dot. Focus only adds the outer breathing ring and soft fill; it never changes selection semantics. Moving or tapping writes the draft and repaints the preview immediately (mode previews use the draft style). The footer primary "Confirm and save" and `A` commit both values together; `B` or the back pill discards the draft and restores the saved appearance. Above the footer the page shows `Saved: <mode> / <style>`, plus an amber `Pending: <mode> / <style>` segment on the same row while the draft differs. Per-card "Apply" buttons and "In use" badges are gone.
   * **Eye-Care Break Page (Plan A)**: Uses the left-edit / right-summary layout. The left column holds the master toggle card, duration configuration card (`20/30/40/60m` play and `5/10/15/20m` rest quick presets plus `- / min / +` capsule steppers), and a 3-cycle proportional rhythm bar with an on-demand 4-card "Rule guide" modal replacing the old footer wall of text. The right column summarizes live status, before/after comparison, `X Skip this break` (when resting), prerequisite notice, and a right-column `ZL Discard / + Save` action row.
   * **Dock Policy Page (Plan A)**: The left configuration card carries the title, mode pill, intent copy, and three illustrated mode rows (the third row integrates `15/30/45/60m` quick presets alongside the `- / min / +` capsule stepper). The right column pairs dual Handheld/Daily remaining metric cards and before/after impact above a Today's Exception card (with the "Rules explained" pill in its corner and `X Waive for today` inside) and a right-column `ZL Discard / + Save` action row, leaving the footer clean for button prompts.
   * **Autonomy Buffer Page (Plan A)**: Upgraded to the full 3-section subpage shell with header status capsule, `B Back`, and `Y Refresh`. The left stage shows an intro banner, a 2×2 grid of the four buffer options (`Off / 5 / 10 / 15m` with distinct `Active` and `Selected` badges), and three concise boundary chips; the right column presents today's claim status, before/after (and next-day effect) comparison, a child-side button preview, and `ZL Discard / + Save`.
   * **Setup Wizard: Measure Rows, Center Groups**: The setup panel (`Y=185..630`) never uses fixed row baselines. Rows are sized with the same wrapping rules the renderer draws with (`count_wrapped_lines`), each line taking `font size × 1.5`, and each of the two columns is measured at its own real width with the taller one winning. Step 1 keeps a fixed language card (`Y=185..298`) whose hints follow the measured title, and an environment card (`Y=312..618`) split by 24px padding into environment, parental control and console-time bands separated by 1px hairlines. Step 3 measures both cards first and centers the pair vertically in the panel; cards use `18px` padding, a shared `40px` title band, `12px` row gaps with the hairline on the gap's midline, and `8px` gaps between note blocks, counting a gap only when another block follows so an empty status note leaves no dead band. Page-level save failures never overprint card content: step 3 folds the message into the notes card, while steps 1 and 2 draw one fitted line in the strip between the card bottom (`Y=618`) and the stage divider (`Y=652`).
3. **Bottom Footer Bar (Y=652–720)**:
   * A full-width 1px hairline divider rule (border_decorative) spans across Y=652.
   * Y=653–719 provides a grounded dock bar surface tint (blending 70% surface_raised in Light mode, 55% surface_raised in Dark mode), with button prompts (Y=664, height 44px) perfectly vertically centered (12px top and bottom padding).
---

## 4. Key Component Standards

### 4.1 Hero Stat Cards
* **Grid**: 4 equal columns (Daily Quota, Remaining Time, Continuous Session, Current State).
* **Hierarchy**:
  * Top label: 8–9px muted uppercase tag (`UI_MUTED`).
  * Big metric: 20–24px bold figure (`UI_ACCENT` or semantic color).
  * Bottom badge: 4px rounded pill or micro-icon conveying status.

The child hero uses `fill_round_rect_gradient` for a two-color gradient. Interpolation uses the original rectangle's row positions. Vertical clipping limits the rows drawn and preserves the gradient and framebuffer channel order.

### 4.2 24-Hour Activity Track
* **Track Slot**: Height 14–18px, corner radius 8px, background `UI_RAISED`.
* **Segments**:
  * **Played Segment**: Primary accent (`UI_ACCENT`).
  * **Bedtime Lock Segment**: Dark slate / danger-soft diagonal strip with crescent moon icon.
  * **Remaining Playable**: Success border (`#8FD8BA`) or translucent accent.
* **Current Time Needle**: Vertical high-contrast line with subtle outer shadow and indicator tip.

### 4.3 Continuous Play Forecast Bar
* **Alternating Session & Rest Chunks**:
  * Play Session: Deep blue (`UI_ACCENT`, `#3655CE` in Graphite Light), rounded rectangle.
  * Rest Period: Warm amber (Graphite Light soft fill `#FFF1D8` and warning color `#9C5508`), displaying rest duration clearly.
  * Exhaustion Point: Pulsing micro-circle paired with an endpoint time balloon.

![Today: plan and status composite control preview](../images/usage-en/parent/today-planning-light.png)

### 4.4 Two-Stage Decision & Rule Matrix and Natural Guidance
The view moves beyond rigid and cramped layouts, adopting conversational, parent-friendly wording and an expansive, breathing visual architecture:

* **Top Verdict Banner**: Height 34px, utilizing soft semantic backgrounds (`UI_SUCCESS_SOFT` / `UI_WARNING_SOFT`) and full-color vector Emojis (✨ normal / 🌿 eye-care first) to provide an immediate plain-language verdict on whether gaming is currently permitted. An adaptive badge on the right highlights the next key milestone (e.g., bedtime at 21:00 or impending eye-care break).
* **Stage 1: Where Today's Quota Comes From (Pipeline)**:
  * **Direct Subtitle**: "Checked left to right — the first matching rule sets the daily quota."
  * **Four Rule Pipeline Cards**: "Today's Adjustment (P1)", "Specific Date (P2)", "Holiday (P3)", and "Weekly Plan (P4)". Each card features domain full-color vector Emojis (📅 / 📅 / 🎁 / 🕒) and high-contrast priority tags.
  * **Hero Active Rule Card**: The matching rule card stands out prominently with a light-green wash, 2px vivid green border, bold 16px quota digits, and an "Active Rule" badge; downstream overridden cards are cleanly dimmed with subtle borders.
  * **Cascade Arrows & Solid Downward Injection Arrow**: Horizontal directional arrows link the pipeline stages, cutting off downstream flow at the matching rule; the active card drops an indicator line and a solid triangle downward arrow (`support_draw_arrow_down`) into a full-width summary bar (with a ⏰ Emoji) confirming total approved minutes, rule source, played time, and remaining time.
* **Stage Transition Linker (Pipeline Flow Bridge)**: A spacious 68px vertical clearway featuring a centered causal pill (`① Determine daily quota ↓ Pass to ② 4 Guardians`), paired with an emphasized conduit line and a bold 20x14px solid triangle downward arrow with 38px of unobstructed channel beneath the text pill, powerfully injecting the quota into Stage 2 access evaluation without arrow obstruction.
* **Stage 2: Real-time Access & 4 Health Guardians**:
  * **Direct Subtitle**: "All 4 gates must show green; any trigger means pause and rest."
  * **Embedded Independent Protection Action Row**: An interactive row at the top of the module presenting "🛡️ Independent Protection: the 4 gates evaluate conditions independently without interference", with a `[ Rule Guide ❯ ]` pill button. Clicking or pressing X opens a fullscreen translucent modal dialog detailing the 4 core principles: independent protection, quota pipeline priority, convergence gate, and health baseline rules.
  * **Four Compact Guardian Cards (Height 76px)**:
    * **Total Daily Allowance** (`UI_ACCENT` blue bar + ⏰ Emoji + 14px bold remaining time + secondary used summary).
    * **Bedtime Schedule** (`UI_HERO` navy bar + 🌙 Emoji + 14px restriction time + overnight schedule).
    * **Eye-care Break** (`UI_SUCCESS` green bar + 🌿 Emoji + 14px elapsed/cycle metrics + rest countdown).
    * **Screen & Dock Mode** (`UI_WARNING` orange bar + 📺 Emoji + 14px mode display + remaining time).
    * Each card embeds a compact status pill in the top-right corner (green "✓ Pass", red "✕ Blocked", or gray "Off"), saving 40px of vertical space to accommodate long, clear downstream convergence channels.
  * **Long Convergence Leads & Master Injector Arrow**: Downward leads from all four cards drop 38px into a horizontal decision bus with status solder nodes. The bus center deploys a 50px vertical main channel and a bold 22x14px solid triangle downward arrow directly injecting into the centered master gate bar. Clear states show "All 4 gates green: healthy schedule clear, ready to play!", while any blockage displays a danger warning.
* **Adaptive Multi-Context Scaling**: In tighter modal viewports such as Forecast Day Details, card heights smoothly compress, uniformly rendering the `① Determine daily quota ↓ Pass to ② 4 Guardians` bridge pill, solid downward arrow, and independent protection interactive row, with the calendar explanatory card featuring a 📅 Emoji, ensuring consistent visual elegance across all screen modes.

![Decision and rules priority matrix preview](../images/usage-en/parent/parent-details-rules-light.png)

![Decision and rules restriction active preview](../images/usage-en/parent/parent-details-rules-restricted-light.png)

### 4.5 Tesla Overlay Current Design & Dark Baseline Contract
* **Tesla Host Dark Background & Own Panel Base**: The Tesla host layer is a translucent dark background (`ColorFrameBackground = 0x000D` / RGBA(0, 0, 0, 0.85)), but PlayWise never renders text directly on it. The full 448×720 panel is filled with the palette `panel_bg` (black, alpha `0xE`, ~93%), so bare areas such as the top path bar, rule-chain and group labels, explanation rows and footer gaps leak only ~7% of the game and stay readable over bright scenes. Do not draw an extra page-level `panel_bg` rectangle: libtesla adds alpha, so `0xE` over the `0xE` fill saturates to fully opaque. To guarantee seamless integration without ocular strain, **the Tesla Overlay strictly locks to the Dark palette (`PTC_UI_RESOLVED_DARK`)**, never inheriting or following the Switch system Light theme.
* **Tuned Overlay Surfaces**:
  * Child and parent cards, code slots, keypad keys and buttons share closed rounded outlines (radius r=4 for cards/buttons, full half-height for pills). CPU span calculations render smooth rounded fills and outer borders; both normal 1px and emphasized 2px borders remain continuous without jagged seams.
  * Card Surface: `#222222` at alpha `0xF` (opaque), forming a stable layer above the `0xE` panel base and shielding background game graphics.
  * Decorative Border: `#444444` with subtle `0xB0` opacity, providing restrained, clean edges.
  * Status Pills: Fully aligned with dark semantic rules (e.g. deep warm brown warning `#332211`, deep moss success `#113322`).
* **Font, Glyph & Handheld Legibility Contract**:
  * Due to Tesla sysmodule memory constraints (~6MB heap allocation), overlays cannot bundle external TTF/OTF fonts.
  * **Overlay text must never use Unicode 4-byte Emojis or miscellaneous Dingbats**, preventing mojibake or missing-glyph boxes on hardware.
  * Controller prompts must strictly use Nintendo Switch system font glyphs (e.g., `\uE0E0` for A button, `\uE0E1` for B button, `\uE0E2` for X button, `\uE0E3` for Y button, `\uE0E4` for L button, `\uE0E5` for R button, `\uE0E6` for ZL button, `\uE0B5` for + button, `\uE0B6` for - button; `\uE0EB`/`\uE0EC` are D-pad glyphs and must not be used for `+`/`-`).
  * The rendering layer includes a built-in UTF-8 runtime sanitizer (`ptc_overlay_sanitize_utf8`) that automatically strips out-of-range symbols before dispatching strings to `libtesla`.
  * **Layered Typography & State Hierarchy (Option B Status Banner + Rule Chain)**: Tokens live in `companion/overlay/layout.h`, establishing five clear visual tiers:
    1. **Primary Status Headline (`44px`) & Hero Metric / Countdown (`56px`)**: The top status banner claims primary focus; the headline uses `44px` semantic color (e.g. "Ready to Play", "Almost Time", "Time's Up for Today", "Time for Bed", "Rest Your Eyes", "Handheld Time Used Up"), while the remaining minutes or countdown uses `56px` hero type with a semantic soft background and 3px top semantic bar.
    2. **Brand Overline & Header Actions (`22px` brand, `24px` actions)**: The brand (`PlayWise` / `自律约定·任我玩` / `自律約定·任我玩`) sits on the top-left; compact ` Parent` and ` Refresh` buttons sit on the right (display language is managed solely in the main NRO app and inherited automatically). Measure every action with the active font and give the brand the remaining width. When the full slogan does not fit, show the complete short name (`PlayWise` / `任我玩`) on one line. Never wrap its suffix beneath the controls; native and host fonts must use their own measured widths.
    3. **Active Rule Chain Nodes (`28px` title, `26px` summary)**: Active or warning rules are connected in a vertical chain with a 10px solid colored dot, a 15px soft glow halo, and a subtle soft background surface; right-hand values are highlighted with green/orange/coral status colors.
    4. **Standby & Idle Rule De-noising (Standby `28/24px`, Idle `26/22px`)**:
       - **Standby**: Enabled rules outside active hours (e.g. daytime bedtime rule) use a 16px neutral hollow circle node with a 10px inner hole, secondary `28px` label, and `24px` secondary gray value;
       - **Idle / Off**: Disabled (`Currently off`) rules reduce to a muted 10px solid gray dot (`text_disabled`), `26px` secondary gray label, `22px` disabled gray value, and no background surface.
    5. **Action Buttons & Supporting Captions (`28px` / `24px` / `22px`)**: Bottom extra-time code button `28px`, autonomous buffer button auto-sizes across `28px / 26px / 24px`; status details entry `24px`, child guidance notes `22px`, code slot digits `40px`, and keypad digits `36px`.
* **Upward Viewport Shift & Measured Layouts**:
  * Stay inside the 448×720 sidebar, **moving the banner start up to `Y=6` and extending content down to `Y=639`**, reclaiming vertical space while strictly honoring the Tesla host footer boundary (`Y=647..720`). The top status banner and unrestricted bottom dual buttons stay fixed; intermediate guidance, rule chain, and status entries scroll in a scissored viewport.
  * Wrap Chinese at UTF-8 boundaries and English at word boundaries; split oversized words, preserve explicit newlines and blank lines.
  * Chain and banner heights adapt dynamically via font measurement in all three languages.
* **Unified Top Path Navigation & Bottom-Anchored Footer Contract (Option A: status-first)**:
  * Every page except the child overview root (parent PIN / actions / confirm / result, status details, extra-time keypad, grant confirm / result) shares one top path bar: `22px`, origin `(32,20)`, header height `44px`, divider at `Y=58`, scrolling viewport `Y=64..579` (`515px` tall). The last node is the current step in primary text; ancestors use secondary text; ASCII `>` separators use disabled text with 8px on either side, and a `4×16px` accent bar precedes the first node.
  * The root node is always “任我玩” (same in Traditional Chinese; `PlayWise` in English). Parent pages branch through “家长区”, extra-time pages through “加时码”, ending in “验证 / 确认 / 结果 / 状态详情” (`Verify / Confirm / Result / Status details`). When space is tight, truncate in the order full path → drop root → current node only; the current node never hides. The bar is read-only and adds no touch target.
  * The child overview root does not repeat a path row: its banner brand line already carries the root, and its layout stays unchanged.
  * All non-child pages share the fixed footer `Y=587..639` (`52px`, base `639`, Tesla safe line `647`): dual buttons use `154px` + `250px`, a single primary button spans `416px`. The keypad submit key occupies `Y=519..579` (`60px`) above its `Y=587..639` navigation row. Footer labels measure down `30 → 26 → 24px`; long English labels must not wrap or clip.
  * The parent status band uses `44px DISPLAY` semantic color, refresh age `24px`, group labels `22px`; action cards have a compact minimum height of `54px` (previously 96px/80px), with `28px` titles, `28px` values and `24px` reasons, inline right-aligning values when space permits. Icons and the first line of titles are mathematically centered on the same visual baseline, and all text rows align strictly to the left edge after the icon rail. Normal availability uses a card surface plus a 1px semantic border; only restricted / stale states use a semantic soft fill, so “everything is fine” never becomes the loudest element.
* **Child overview, restricted/unrestricted layout, and child-friendly phrasing**:
  * **Dark Dashboard Banner + Rule Chain**: Child overview renders smooth rounded banner surfaces, 3px colored semantic top strips, and connected node dots.
  * **Top-Right Dual Header Buttons & Minimal Home Rules**: When unrestricted, ` Parent` and ` Refresh` sit side by side in the banner top row; when restricted, the header keeps only ` Refresh` while the parent button spans the bottom rail. Display language follows the main NRO app and system settings with no separate overlay settings page. Disabled (idle) optional rules are hidden on the child home overview (and the empty rules header is omitted when all are off); all four rules and diagnostics remain in `-` Status Details.
  * **Single-Row Bottom Action Bar (Unrestricted)**: Autonomous buffer (`200px`) and extra-time code entry sit side by side in a single bottom row (`H=68`, base at `Y=639`), with L/A shortcut support and smooth controller focus navigation.
  * **No-Redundant Footer Layout (Restricted)**: The duplicate on-screen `B Back` button is completely eliminated (the Tesla footer already displays `B Back    A OK`, and physical B closes overlay), returning all bottom height to restriction cause, child next-step guidance, and recovery notes.
  * **Child-Friendly Result-Oriented Phrasing**:
    - Allowance exhausted: "Time's Up for Today", subtitle "All done today, take a break!";
    - Bedtime restriction: "Time for Bed", subtitle "Sleep well and play tomorrow";
    - Eye-care rest: "Rest Your Eyes", with live countdown and eye relaxation guidance;
    - Handheld exhausted: "Handheld Time Used Up", subtitle "Place in dock to keep playing on TV";
    - Mandatory TV mode: "TV Mode Required", subtitle "Place in dock to keep playing on TV";
    - Display "Want more time? Ask a parent" above the rule chain when restricted.
  * Eight 44×64px code slots have 5px gaps and 40px digits. The 3×4 keypad uses 124×56px keys, a 64px row step and 36px digits. Count and console date occupy separate lines; digits, submit and navigation remain accessible on one screen.
  * Confirmation and outcome comparisons prefer measured inline values with reduced repetition and padding. Common states fit on one screen in all three languages; full long rule explanations remain in status details, with scrolling reserved for details and oversized exceptional text. Minus opens independent status details from the overview or keypad; B / Minus returns.
* **Single-page contextual parent zone and scrolling contract**:
  * The overlay parent zone handles **today-only temporary actions** (7 actions: Quick Grant, No Limit Today, Skip Bedtime/School, Skip Eye-Care Break, Waive TV Mode Today, Restore Bedtime, Undo School Skip). Long-term rule edits (such as turning off bedtime plans), preferences (including language), and high-risk system recovery (restoring pre-install settings and disabling PlayWise) live solely in the main NRO app. The 3-tab bar, unavailable-action drawer, and emergency recovery banner are removed.
  * **Contextual action list**: Only actions that apply right now are shown. Active restriction waivers promote to slot 0 and receive default focus so parents can unlock with a single `A` press; blocked quota actions are replaced by a single secondary note ("Lift the active limit above to adjust today's time."). When no actions apply or status is stale, a gentle status card is shown, and a quiet footer note points long-term edits and recovery to the PlayWise app.
  * PIN entry, contextual actions, confirmation and result pages share dashboard surfaces and fixed button styling. Ordinary actions use blue; hold-confirmed actions (No Limit Today and restoring an active skip) use coral. Icons use a fixed 22px rail; titles and values measure the remaining width and wrap when needed.
  * Focus scrolling and touch hit-testing share measured geometry; dragging over 10px cancels clicks. PIN entry keeps the true 1:1 circular 8-way blind compass by default (uniform radius ring, circular stick hub, equal-weight nodes, and exact 45° diagonal spokes across normal, restricted, and error heights; `-` switches to the 3×4 numeric keypad), with errors and cooldown shown right below the masked dots.

---

## 5. Development Checklist for New Pages

Weekly and special bedtime window editors reserve two 18px guide lines at 26px line spacing before the mode row at dialog-relative Y=130. Time fields, the timeline, presets and footer notes share the shifted production geometry with touch hit testing. Measure the fine-adjustment or disabled hint and right-align it with 18px card padding; verify complete guides and separated time/hint text across all three languages, four styles and both light/dark modes. Host fixtures must use the real opening guide rather than an empty description.

The parent today page is named “今日安排” in both Chinese locales and `Today's Schedule` in English; detail titles and return prompts use the same name. Parent-entry PIN errors use the existing 760px by 360px dialog with theme-aware danger colors. Its three buttons are `B Back`, `X Support & Recovery`, and `A Re-enter`. During cooldown, retry shows remaining seconds and is disabled; back and support remain available. Measure and fit multilingual text, and share geometry between drawing and touch. The entry support button opens read-only Support & Recovery; other sensitive actions retain their troubleshooting guide button.

When authoring or updating Companion NRO pages or overlays:

- [ ] **Dual-Theme Compatible (NRO)**: All colors resolve through `palette->xxx`, `UI_xxx`, or dark/light ternaries; no hardcoded single-mode colors.
- [ ] **Overlay Dark Baseline**: Overlay strictly locks to the dark palette, fills its own panel with `panel_bg` (black alpha `0xE`) and keeps card surfaces opaque instead of drawing text on the bare `0xD` host background.
- [ ] **Overlay Zero-Emoji Contract**: Overlay strings contain no 4-byte emojis; controller prompts strictly use official Switch font glyphs (`\uE0E0`, etc.).
- [ ] **Contrast & Luminance**: Text passes legibility standards on handheld screens (Light mode primary text $\ge$ `#0F1A2E`, Dark mode primary text $\ge$ `#EEEEEE`).
- [ ] **Semantic Color Harmony**: Active/success uses calm green (`#087452` / `#DEF6EB`), rest/warning uses deep amber (`#9C5508` / `#FFF1D8`), limits use red (`#BA273D` / `#FDE7EA`). Avoid muddy yellow/brown tones.
- [ ] **Dynamic Text Measurement**: Adjacent items and badges calculate positions dynamically using `measure_text(...)`.
- [ ] **Edge-to-Edge Right Alignment**: Right-hand descriptions and metrics align strictly via `card_x + card_w - padding - desc_w`.
- [ ] **Text Overflow Protection**: Long strings or localized variations use `fit_text(...)` with ellipses to prevent layout breaking.
- [ ] **Gamepad Focus Feedback**: Selected elements have distinct 2–3px highlight borders (`UI_ACCENT`) matching Nintendo Switch controller navigation.

## 6. Policy information in overviews

The child hero separates continuous play from the daily balance. The right side shows the continuous-use projection, and the seven-day forecast has its own row below. The parent's TV card is 70px high and retains existing touch and focus-return behavior.

The global status bar adapts to eye-care and policy rows, with its bottom no lower than y=104. Bedtime and TV summaries share two columns when both are enabled. The Overlay displays policies in individual large overview cards and complete scrollable status details. Input, submit, parent access and the Tesla footer must remain unobstructed. Boundary confirmation uses warning colors; active backend restrictions use danger colors. An empty non-TV balance on TV uses warning colors. Existing measured multilingual layouts, overflow handling, NRO themes and the Overlay dark baseline remain mandatory.

Setup step two and Security & Preferences share the optional When play stops dialog. This dialog only controls notifications and preserves the existing sound preference. A top toggle, a large 16:9 screen showing the native restriction mask, and a separate environment summary share measured light/dark layouts. The overlay occupies the left 448/1280 of the screen at full height. L/R and touch switch between overlay and short-notice examples; receiver placement and appearance may vary. The illustrations are explicitly labelled as examples, not live state. Back, Check again and Try a notice occupy one footer row; Down reaches Check, Left/Right selects Check or Test, Up returns to the toggle, A acts and B returns. Touch uses the same geometry. Before enabling hints, explain preparation of Ultrahand's global notice setting and its effect on other apps. Saved configuration, resident loading and physical visibility remain separate states. Loaded PlayWise details take priority using the existing detail page and input lease; short notices are the fallback. Preserve measured multilingual light/dark layouts, semantic colors, neutral-input and sensitive-page gates. The setting is off by default and cannot block core setup.

Overlay policy freshness uses the backend civil clock and the bound request's monotonic age. Missing console usage keeps that reading's refresh warning but does not hide valid bedtime or TV rule states. TV allowance still requires its own usage reading. The thirty-second freshness limit, failed-refresh checks and unknown clock or request-origin handling remain in effect.

### Online updates and pre-update backups

Support & Recovery item 6 opens a unified single-page **Version & Updates** shell (removing the redundant `L Online updates | R Version & QR` dual-tab bar and the duplicate Parent Web QR that overlapped with `Offline Grants -> QR Pairing`). Tier 1 integrates the running version, app and backend build identities, hot-reload / capture-restart status badge and detail, download source, and contextual primary CTA; Tier 2 shows the read-only 4-step progress rail; Tier 3 hosts the `Check on startup` toggle, `Release track` segmented control (`Stable only | Include beta`), and `Backup history` card. The freed top-right breadcrumb slot holds a `[ - Project Repo & Docs ]` button (`-`, touch, or D-pad Up from the primary CTA) opening a centered `660×472` Project Repo QR modal (pure `#000000` on `#FFFFFF`, `GitHub | Gitee` toggle defaulting to Gitee for Chinese and GitHub for English). Checking, downloading, backing up, installing, reopening, loading the backend, safety confirmation, an unknown receipt and verified completion remain separate states. Success requires runtime identity and receipt verification; failures use danger semantics and ordinary progress uses the existing accent palette.

Eight actions and the Repo QR trigger share measured geometry, focus and touch handling. Disabled actions are rejected by the same projection used by the renderer. Checking and downloading permit cancellation; installation does not. Versions, approximate store size, release summaries and errors must fit their measured bounds without covering health indicators or the footer. Backups use a scrolling four-row list and existing selective restore, PIN and hold confirmation. History deletion also requires PIN and hold; active or unknown material is retained.

Multilingual light/dark previews: `settings/settings-software-info`, `settings/settings-online-update`, `settings/settings-update-repo-qr`, `settings/settings-online-update-reboot`, `settings/settings-upgrade-flow-done-reboot`, `settings/settings-online-update-downloading`, `settings/settings-online-update-recovery` and `settings/settings-update-backups`. Host previews do not establish network, SD, backend, Overlay or hardware acceptance.

The update card also shows the running backend identity. Y or touch opens full release notes; pagination and rendering share measured line breaks. Backup rows show verification, date and source; footer touch controls share ZL/ZR paging and PIN/hold deletion. Failed deletion retains material and explains the conflict. Reading and backup pages return to update details. Additional multilingual light/dark scenes: `settings/settings-online-update-notes[-next]`.

A quiet `New app version` hint sits independently below the upper-left page heading: secondary text, a soft surface and a CPU-rendered accent download icon, without blinking. It stays outside the upper-right data status card and does not reduce allowance text space. Read-only freshness says `Just refreshed` for less than a minute, then `Refreshed Nm ago`, without a ticking seconds counter; stale, failed and health states retain their own messages. Measured freshness reserves space from the rule badges. The software entry sits below the subtitle and above the header divider; its icon follows the measured label. A shared 128×20 anchor and bounded touch padding serve all three languages. Only eligible available versions show it; child taps use parent authentication. Pending work, recovery, modal pages and unsaved edits suppress navigation. The multilingual light/dark scenes `child/child-update-available` and `parent/parent-update-available` verify complete labels without overlap with the heading or data card.

### Overlay Dynamic Host Footer & Dual-Track Viewport

The Tesla host footer (`Y=648..719`) renders `24px` context-aware key hints (falling back to `22px`/`20px` via measured width when needed): the left `B` hint (`Close` / `Back` / `Cancel`) stays strictly inside libtesla's native `x < 150` touch-back hitbox, while the action hint starts at `x >= 152` and clears the right-aligned `HH:MM` clock, reflecting the exact key and semantic color of the focused control (e.g., `A Execute`, `A Continue`, `Hold A 1s`, `Unavailable`, `+ Verify`). Parent Actions and Status Details drop their redundant bottom rails to use the full `575px` viewport (down to `Y=639`), and Parent Actions compacts its top status banner into a measured single-line strip (`28px` status + right-aligned `22px` freshness, wrapping when needed) to surface more action cards above the fold; the area above the tab bar carries only read-only status/notice while all action cards (including any promoted restriction override automatically focused at the top of its owning `Rules` tab) stay strictly below the tab bar, and available cards without a right-hand metric show a trailing chevron cue. Parent PIN and Extra-Time Code Entry delegate `B Back`/`B Cancel` to the host footer while keeping their unified `52px` primary rail (full-width `+ Verify PIN` with no duplicate backspace on standard PIN numpad; single-row `R Parent` + `+ Redeem code` on code entry for roomier `64px` keys).



## 7. Runtime Refresh, Interaction & Specialized UI Contracts

### 7.1 Stale-Refresh Guidance, Software Update & Setup Review

All-page stale-refresh guidance: whenever status readings are stale (>120s), unloaded, date-mismatched, or failed while not `waiting`, the header status bar switches to a semantic warning/danger outline with a compact freshness pill, and every refresh action across Child Home, Parent tabs, Plan subpages, Today/Rules/Day-decision details, Config Backup, and Today-quota dialogs upgrades to an amber soft-filled capsule with breathing glow (or danger red on refresh error), demoting detail-view Back buttons so users refresh first. The Version & Updates module uses a unified two-tab full-page shell (`L Updates` / `R Version & QR`, breadcrumb `Support & Recovery / Version & Updates`, persistent footer `Y Check updates`): Tab 0 displays a split top card (left semantic status banner with explicit `Switch reboot needed` / `Reload overlay / reboot` pills, 3 version metric chips, and auto download source note; right release-notes summary with `X Release Notes` or live download/verify progress bar), a middle read-only 4-step pipeline paired with a single situational primary CTA and next-step guidance, and a 3-column bottom row (startup auto-check toggle, segmented `Release track` `[ Stable only | Include Beta ]`, and backup history); non-cancelable phases (settings backup, install publish, rollback recovery) raise a centered locked progress modal that blocks all pad/touch input and warns not to press HOME or power off. Both the Time Limit Rules Explanation and TV Mode Rules Explanation 4-card modals use a 44px tinted header band with built-in vector icons and right-aligned `01`..`04` badges, keeping body lines strictly clear of the header divider in all three languages. First-time Setup (Steps 1–3) uses shadow-elevated `UI_SURFACE` card decks directly on `UI_PAGE` with a numbered 3-step progress bar, separating Pre-flight Checks from System Environment in Step 1, grouping Parent PIN & Access on the left and Protection & Alerts (Eye Care, Bedtime, Restriction Alerts) on the right in Step 2, and presenting a 3×2 summary grid plus 3-pillar takeover reassurance in Step 3. Upgrade Setup Review (`setup_review_active`) presents a top pending-item queue bar, a split feature spotlight card (left tinted identity pane with built-in color emoji including `🔔`, category pill, title, and live Current Setting value; right option description and guidance), and 2+2 tiered independent buttons (Configure / Keep Current above; B Skip / X Skip Remaining docked in the footer) with non-blocking save warnings strictly outside buttons.

### 7.2 Overlay Concise Labels & Pre-Install Restore Entry

Disabled rules on the Overlay child home page use concise text to state that the corresponding rule is off. During eye rest, the complete rest advice, timer, other rules and status entry must fit on one screen in all three languages, verified by the production preview content-height check.

The configuration backup create page has a separate Restore pre-installation settings button. X, controller focus and touch open the same held confirmation. Theme danger colors and measured text apply. Missing installation snapshots, read-only support, active recovery or hot reload disable the action. Cancelling returns to the backup page.

### 7.3 PIN Inspector, Measured Badges & Hold Confirmation Gates

The PIN Inspector in all three languages follows the authentication constants: 1–64 digits, with cooldown starting on consecutive failure 5. Settings and plan card titles use the measured status badge bounds; a title that would collide moves below the badge. Fixed Overlay buttons measure both width and height, keep readable type, and bound oversized translations to the final line and button clip. Current buffer and grant-code labels remain complete in all three languages, above the Tesla footer.

A hold is a confirmation gate. Restoring only preferences, PIN, or pairing data explains that rules and consumed time stay unchanged while retaining current PIN, source PIN where applicable, and hold confirmation. Policy imports and dangerous quota or bedtime actions keep their actual impact warnings without inferring zero remaining time or immediate restriction from the generic hold flag.

### 7.4 Parent Support Tab Status Badge

When the parent Support & Recovery tab has an attention or incomplete status, stack the title and status badge within the tab. Measure the translated status text to size the badge within the tab padding; a fixed corner badge must not cover the title. Plan editor subpages that hide the root tabs must also hide this badge.

## 8. Finalized Page Layout Specifications

The subsections below summarize the finalized layout contracts across core Companion NRO pages; historical review iterations live in the [UI Layout Optimization Archive](页面优化/README.md).

### Today details A: two timelines and a separate balance

The left column contains the current verdict, the 24-hour bedtime and school schedule, and the continuous-use estimate for the current screen mode. The right column contains the daily balance, three independent guardians, and the existing rules entry. The child reading guide remains; both variants end at y=616 above the unchanged footer and source-separated history.

The continuous rail retains every play/rest segment. First rest, first resume and final stop have separate cells below it, avoiding overlapping leaders in dense cycles. A day without rest shows current time and final stop. Unknown, restricted, recovery and unconfirmed states retain the existing projection and pending reasons. The 24-hour rail has its own scale; its current-time bubble is measured and clamped to the rail.

Balance, usage, source and guardian state reuse existing projections and freshness rules. Titles and right-aligned badges are measured; text wraps or fits within each panel in all three languages and both themes. The rules page retains its current implementation.

If a sleep interval is too narrow for both times, show the full range below the tick labels. The forecast leads with the current restriction, prioritizing bedtime, eye rest, non-TV use, then daily quota. Keep all simultaneous reasons visible. Advise switching to TV to resume only when the non-TV limit is the sole confirmed reason play would stop.

### Time Plans root

The root retains the three-column Option A. Left-column quota cards advance by 144 px. The last card and the middle column end at `y=620`. Priority pills are centered between neighboring shared card rectangles and clear the 3 px focus ring. The weekly editor, date and holiday editors, Play-block Schedule, Eye Care, TV Mode, and Self Buffer share text measurement and control styling while keeping their draft, confirmation, and save interactions.

### Weekly plan A: seven-day overview and selected-day editor

Seven compact horizontal summary cards (`7×102×152`, top-aligned at `y=176` with the right impact card) show draft mode and quota. Touching a card only selects its date; the inline selected-day editor (`768×284`) below integrates the saved-vs-draft diff pill and `Batch setup` button into its header bar, and provides a segmented `Limited | Unlimited` switch, `-15 / A Adjust / +15` stepper, and five quick preset chips (`30 / 60 / 90 / 120 / 180 min`). The right impact column fills its lower section with a `Weekly Overview` summary micro-card (limited days, unlimited days, and weekly total) above `ZL Discard / + Save`. Draft values, today's actual source and projected save impact remain distinct.

Left/right selects a day; down enters mode, then the minutes stepper (`-15 / Value / +15`), then the five quick presets. Right moves from the editor to discard/save; up returns to the previous field or selected day. Up from dates reaches batch setup; down from the bottom presets reaches the existing footer, which restores the prior field on return. Existing A/X/+ and ZL operations, retained minutes when switching unlimited mode, input limits, PIN/hold confirmation, waiting/read-only guards, failure receipts and unsaved-leave flow remain intact. Touch keeps the corresponding field focused. Shared draw/hit rectangles end at 628; measured text and semantic colors support three languages and both themes.

### Child overview layout B

In the full-width NRO hero, the two-color gradient panel separates current play status and the continuous-play estimate or rest countdown from the daily balance. The large value and its unit are drawn separately. The balance shows used time, the daily total, and its source. The 10 px horizontal bar represents a confirmed positive time limit. Comparison in the same scene favored the horizontal bar because it leaves room for the primary value and projection. Unlimited, unknown, and zero totals have separate states. The right-side projection retains every segment in dense cycles. Short segments use solid or hatched fills, and key events sit below the track. Details retain separate daily and continuous-use timelines. The seven-day forecast starts today and distinguishes confirmed values, weekly baseline, and unknown dates. On the Overlay child overview and status details, upcoming school windows disambiguate the day (`Today HH:MM-HH:MM` highlighted in accent, `Tomorrow` / weekday name / `MM/DD` with time range dimmed to standby muted color across days). Unknown, stale, cross-day, recovery and unconfirmed results never imply permission or expose old current balances; concurrent limits and countdown confirmation remain independent.

The bottom row always shows code, buffer, details, and PIN-protected parent entry in that order. A confirmed daily-quota restriction highlights code entry when redemption is available. Other confirmed restrictions and states that need parental attention highlight parent entry. The D-pad follows the visible action positions. A activates the focused action, which shares its rectangle with touch. The buffer button, `X`, focused `A`, and touch use the same eligibility check. A stale snapshot prompts a refresh first. Pending work, disabled control, or lost eligibility blocks submission. Status warnings and operation feedback are preserved in the main status card. Host regressions cover the first eye boundary, remaining balance during rest, concurrent limits, expiry and PIN/waiting hit targets.


### Parent schedule combined layout

Today's Schedule combines the B status-first summary on the left with the A action layout on the right. The first full-width row holds `+15 / +30 / +60 / Custom`, with shared draw, navigation, and touch rectangles from `ptc_ui_today_quick_add_rect(0..3)`. Presets show estimated remaining time when current readings support it. Custom shows the 1–120 minute range before entry. Tap or focus and press `A` to refresh backend status and check eligibility. A preset then opens confirmation directly, and Custom opens its numeric keypad. The former `overlay=30` picker was removed. Set allowance, unlimited today, and clear adjustment share the next three-column row. Eye/Play-block skips (skipping the active or upcoming Bedtime/School window by priority) and buffer/TV waiver occupy two further rows. All eight protocol identities, unavailable reasons, PIN and hold confirmations remain intact. Guardian targets (Eye Care, Play-block Schedule, TV Mode) and action cards share their draw/touch geometry; directional navigation follows the visible rows and enters the existing footer from the bottom. Host checks cover containment, non-overlap, operation identities, disabled paths and navigation.

### Batch 3 schedule and bedtime layouts (2026-11-22)

Batch 3 implements the selected layouts for **Regional Holidays (Option B)**, **Scheduled Allowance (Option B)**, and **Bedtime (Option A)** using shared draw/hit rectangles in `ui_layout.c`, measured text fitting across three languages, four styles, and light/dark themes, and all existing PIN, hold-confirm, and unsaved-draft guards.

- **Regional Holidays B**: Left column stacks the master switch, calendar source with upcoming holiday/makeup preview, and the fixed priority summary. Right column presents two horizontal rule rows (each with inline Limit/Unlimited mode switch and quota edit button), a wide horizontal Today Save Impact card (expanding full-width when today's quota is unchanged to avoid duplicate captions), and `ZL Discard / + Save`. Disabling the master switch or selecting Unlimited preserves stored minute presets.
- **Scheduled Allowance B**: Promoted to the standard full-page console shell (`draw_subpage_shell`) with breadcrumb header, `Y Refresh`, and `B Back` footer. Left column organizes editing into two step cards: (1) Active Dates with master toggle, visual range bar, Start Date `-1 / A Date / +1` controls, and `3d / 7d / 14d / Custom` duration chips; (2) Daily Quota with Limit/Unlimited toggle, prominent readout, and `60 / 90 / 120 / 180 / Custom` quick chips. Right column displays range summary, Today Impact, and `ZL Discard / + Save Draft`.
- **Bedtime A**: Single-row top bar pairs the left Master Switch with right-aligned section tabs (`Weekly / Holiday Bedtime / Scheduled` plus `School Hours` inside Play-block Schedule). Right column anchors Tonight's Status & Impact with `Y Skip Once / X Restore Once` buttons above `ZL Discard / + Save Page`. Weekly uses seven compact day cards paired with an inline Selected-Day Editor (24h overnight timeline, direct Start/End time editing, Day On/Off toggle, Copy to Weekdays/Weekends, and five family preset chips). Holidays uses two equal-height side-by-side cards with three-state mode bars and mini timelines; Scheduled pairs a compact active-range card with a unified three-state rule card and mini timeline.
- **Play-block Schedule: School Hours & Combined View**: Shares the same micro-card and dynamic measurement system as Bedtime — top-left Master Switch card with state pill and breathing border, seven top day cards (Mon–Sun) showing segment count or first window plus changed markers, inline editor with a **24h dual-band combined timeline** (top `UI_NIGHT` bedtime band, bottom `UI_ACCENT` school-hours band) and up to three compact time-slot editors with direct deletion hints. Right column stacks `Holidays & Date Exceptions` (Statutory Holiday Pause / Makeup Workday as Monday switches, three-state date override bar, and Start Date / Duration cards), `Status Preview & Quick Skip` (weekly stats, today summary, confirmation hints), and `ZL Discard / + Save Page`. Header pills and Plan Root cards follow the active restriction reason; Overlay Child Home appends the `School` guard row on demand only when school hours are enabled and not already the active primary reason, while splitting skip undo actions into independent instance-locked `Undo Bedtime Skip` and `Undo School Skip`.

### Shared controls for account, connectivity, and recovery pages

Parent PIN, child offline redemption, the A2 pairing privacy mask, Security & Preferences, LAN remote control, first-time setup, and Support & Recovery share control surfaces, focus treatment, and measured text. PIN and redemption retain secure entry and confirmation. Pairing leaves room for the instructions and controls and restores the mask on exit. Long text in LAN remote control, first-time setup, and support stays clear of status and footer actions.

### Batch 5 input, pairing, issuance and confirmation layouts (2026-11-22)

Batch 5 implements the finalized Option A / A2 layouts across the four high-frequency input, pairing, issuance and confirmation workflows, preserving all existing PIN security constants, single-use token boundaries, pure `#000000` on `#FFFFFF` QR polarity, and measured multilingual light/dark fitting:

- **Parent PIN Workbench & Cooldown Dialog (Option A)**: Widened `1080×620` PIN workbench with top-right rule pill (`1-64 digits | Masked`), full-width masked dot bar with digit counter pill, left dual Joy-Con blind-entry diagram with expanded 196px legend card, and right 3×4 touch keypad (`ZL Backspace / 0 / System Keyboard`). Auth error and cooldown share an `820×400` structured danger dialog with an elevated `%d s` countdown box and `X Support & Recovery`.
- **Extra-Time Code 3-Step Closed Loop (Option A)**: Unified 3-step progress bar (`1 Enter 8-digit code > 2 Review preview > 3 Confirm result`) anchors the entire flow across the `1040×610` Step 1 two-column workbench (4+4 code slots + keypad on the left; Today Balance, Console Date, and Safe Redemption cards on the right), `860×476` Step 2 confirm dialog (code face-value tag, before/after comparison, and smooth rounded danger hold-to-confirm charge bar), and `860×476` Step 3 outcome dialog with semantic green/amber/red badges including `Code not consumed` on failure.
- **Offline Grant Type Switch & Full-Width Recurring Passcode Hub (Scheme B)**: `PTC_UI_PARENT_GRANT` directly hosts a top two-segment type switch (`ptc_ui_grant_type_tab_rect(0/1)`) separating **One-time Code** and **Recurring Passcode**. The One-time Code view keeps the left column with 3 channel cards (`QR Code Pairing`, `Config File Pairing`, `Issue on Console`) above 2 compact `76px` auxiliary cards (`Usage History`, `Code Settings`), and adds 3 effective-date chips (`Today`, `Tomorrow`, `Custom Date`, `ptc_ui_grant_local_date_rect(0..2)`) inside the on-console issuance workbench. The Recurring Passcode view uses a full-width `1172×420` workbench with 3 header action buttons (`History`, `Reveal/Hide`, `New`, `ptc_ui_passcode_action_rect(0..2)`), a 2×4 wide-card grid for up to 8 codes (masked digits, semantic status badges for period/uses/weekday filter), and a `920×652` 7-row editor overlay. Top-bar language switching does not intercept `ZL/ZR` inside the Recurring Passcode view. Mode 1 (`Config File Pairing`) pairs the sole SD export button (which atomically writes both `sdmc:/switch/playwise/parent-import.json` and the embedded standalone `sdmc:/switch/playwise/playwise-offline.html` without changing the 13-file `playwise-<version>.zip` update allowlist) with a public scannable `Offline Web Tool` download QR card (defaulting to Gitee for Chinese and GitHub Pages for English, switchable via `X`/touch; verified via `grant/grant-file-pairing`).
- **Today's Quota Editor & Plain-Language Confirmation (Option A)**: `960×630` editor pairs the `Limited / No Limit Today` top switch, 5 quick total presets (`30/60/90/120/180 min`), labeled Hours/Minutes fields, and 3×4 keypad on the left with a proportional Used vs. Estimated Left bar, before/after projection cards, and dedicated `R3` refresh strip on the right. `860×476` confirmation dialogs remove technical jargon in favor of plain parent-facing pills (`Review & save`, `Will pause play now | Hold 1s`, `Needs refresh | Hold 1s`, `No change today`), semantic impact boxes, and a cleanly separated `Y` refresh bar.

### Batch 6 settings, backup, support and history layouts (2026-11-22)

Batch 6 completes the full Companion NRO layout polish with Option A across the remaining four settings, backup, support, and ledger workflows, sharing standard full-page shells (`draw_subpage_shell`), dynamic edge-to-edge measurement, and all existing security gates:

- **Support & Recovery + Full-Page Troubleshooting Guide (Option A)**: The right panel of Support & Recovery is structured into a semantic System Health banner (`Healthy / Attention / Action needed`), an Environment & Freshness summary card, a calm Recent Events card (avoiding alarming red when events are simply unread on a healthy system), and a prominent guide CTA. `PTC_UI_OVERLAY_SUPPORT_GUIDE` is promoted to the standard `1280×720` three-section shell with a clickable 4-step top stepper, live Nintendo Parental Controls and clock check badges, `Y Refresh & retest`, and standard footer navigation.
- **Config Backup & Import (Option A)**: Adds the standard top-left back breadcrumb while placing the segmented `Create Backup / Restore Backup` track at the top right. Tab 0 replaces the mislabeled summary box with three module cards (`Play rules`, `Prefs & security`, `Integrity check`) and isolates `X Restore pre-install settings` (without trailing punctuation) inside a dedicated red Sensitive Recovery card. Tab 1 adds a `Rules only` quick preset alongside `Select all / Clear selection` and a semantic Before → After comparison strip that clearly distinguishes preferences-only restores from rule changes.
- **Parent Shortcut & Album Anti-Bypass (Option A)**: Parent Shortcut adds a Step 1 prefix switcher (`Custom off / L + R / ZL + ZR`) above the Step 2 combination matrix, paired with a right-column live combo preview card (including Saved vs. Draft diff), child-zone hint toggle card, and fixed Minus (`-`) guarantee note. Album Anti-Bypass replaces empty card space with a top semantic status banner and pure-CPU vector flow diagrams comparing Normal Album vs. protected `Controllers (Hold X + A) -> hbmenu` and original restoration.
- **Family Activity & Extra-Time Redemption Ledgers (Option A)**: Promotes `PTC_UI_OVERLAY_REDEMPTION_HISTORY` to the standard full-page shell matching `PTC_UI_OVERLAY_ACTIVITY_HISTORY`. Both pages display three top summary cards and dynamically measured edge-to-edge rows (eliminating all hardcoded X column offsets); the dual-tab tracks on Family Activity and Config Backup share the `786..1230` segmented track with embedded `[L]`/`[R]` shoulder key glyphs following Switch conventions (`L/R` switches tabs, `ZL/ZR` or D-pad steps days / pages); Activity Log provides `All / Grants & buffer / Rule changes / Protection` category filter pills (`Y` or touch) with color-coded badges while preserving 8 rows/page pagination. The 7-day usage bar chart renders in 4 strict layers (baseline → dashed daily average line breaking cleanly around bar-top label boxes → selected highlight & bars → bar-top numbers & date labels) so the reference line never crosses numeric labels.
- **UI Language Cross-Language Discoverability & 6-Root-Page Navigation**: The header language pill (`ptc_ui_header_language_rect`, gated by `ptc_ui_header_language_visible`) is displayed across all **6 top-level root pages** (Child Home plus all 5 Parent root tabs when no overlay or plan subpage is active) and hidden on secondary plan subpages and full-page overlays to avoid `ZL/ZR` shortcut conflicts; it shows a `ZL` keycap + globe glyph + universal script badge and supports touch, `ZL/ZR`, and upward D-pad focus from the top row of each root page (`A` or `ZL/ZR` opens UI Language, Down restores prior content). The Parent Security & Preferences bottom language strip (`ptc_ui_settings_language_rect`, index `6`) displays a bilingual title (`界面语言 / Language` or `UI Language / 语言`) and a universal `中 / EN` badge; `PTC_UI_OVERLAY_LANGUAGE` uses a bilingual header title, bilingual `AUTO` description, and native-language target descriptions for `简体中文`, `繁體中文`, and `English` so users can recognize and recover language settings even from an unfamiliar locale.
