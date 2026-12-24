<div align="center">
  <img src="tools/ptc_frontend/playwise_logo.svg" alt="PlayWise Logo" width="180">

  # PlayWise

  **Play Wise. Play More.**

  [English](README_en.md) | [简体中文](README.md)
</div>

**PlayWise** (Repository: [GitHub](https://github.com/selfuppen/NX-PlayWise) · [Gitee Mirror](https://gitee.com/selfuppen/nx-playwise), Chinese name: 任我玩) is a local playtime management tool for Nintendo Switch consoles running Custom Firmware (Atmosphère recommended). Parents can configure weekly schedules, holiday allowances, and bedtime rules, or generate daily 8-character grant codes for children to redeem on the Switch. Generating and redeeming grant codes requires no internet connection on the Switch, nor any Nintendo Account or PlayWise backend servers.

> **Design Philosophy**: Fixed schedules provide clear, predictable routines; temporary adjustments allow flexibility for special occasions. Even when parents are away, extra playtime can be granted as a reward for children to redeem independently without constantly altering long-term rules. Temporary adjustments are valid only for the current day, automatically reverting to regular schedules the next day.
>
> **Prerequisites**: Requires a Nintendo Switch running Custom Firmware (official HOS `21.0.0+` with a matching Atmosphère `1.10.0+` release) and Nintendo's native Parental Controls enabled; stock retail consoles are not supported. See [Environment Requirements & Important Notes](#environment-requirements--important-notes).

## Key Features

### Quotas & Long-Term Schedules

- **Long-Term Schedules**: Configure weekly schedules, statutory holiday allowances (with [manual JSON calendar import](docs/使用/CUSTOM_HOLIDAY_CALENDAR_FORMAT.md)), and specific date overrides; preview the impact on today's allowance before saving.
- **Daily Dispatch**: Adjust today's playtime limit, apply quick grants, set unlimited play for today, reset today's adjustments, skip/undo the current or next bedtime/school period, and skip the current eye-rest break.
- **Today's Schedule & Rule Preview**: Inspect a dual daily timeline for bedtime and school hours, continuous-play projections under the current console mode, total daily and non-TV balances, and countdowns for eye care, bedtime, and school hours—with expandable rule sources and overlapping restriction causes.
- **Self-Buffer**: Optional once-per-day 5/10/15-minute grace buffer, with rule-source breakdowns for today and tomorrow (disabled by default).

### Bedtime, School Hours & Eye Care

- **Blocked Play Hours (Bedtime & School Hours)**: Manage overnight **bedtime** (weekly, holiday bedtime, and date overrides) and daytime multi-period **school hours** (multiple daily blocked slots, weekday/weekend templates, public-holiday auto-pause, and date-specific schedule overrides/cancellations) from a unified entry; both are disabled by default on fresh installs. Parents can skip or restore the current/next period in the main app or via quick actions in the in-game overlay.
- **Eye Protection Break**: Configure custom play/break cycles (1–240 min continuous use / 1–60 min break; disabled by default with a 40/10-minute preset). When the continuous-play limit is reached, play pauses until the break ends and no other restrictions apply. Both the Child portal and the overlay display countdowns, and parents can verify their PIN to skip the current break from Today's Schedule or the overlay.
- **TV Mode Rules (Vision Care)**: Encourage TV play over handheld/tabletop screens with TV-only mode, a daily non-TV limit (0–1440 min counted into the daily total), and a PIN-authorized today waiver (disabled by default).

### Offline Grant Codes & In-Game Experience

- **Offline Grant Codes**: Generate 8-character grant codes on the Switch or via the parent web app; each code is invalidated after a single successful redemption. Daily hard limits may cap added minutes below the face value.
- **In-Game Overlay (Tesla Overlay)**: When daily playtime runs out or a restriction takes effect, press your Ultrahand/Tesla shortcut to open the overlay, redeem grant codes, or claim a self-buffer. Parents can enter their PlayWise PIN in the overlay to grant one-time minutes, enable unlimited play for today, skip/restore restrictions, or revert to pre-installation settings.
- **Play Restriction Reminders (Experimental)**: When daily time runs out, blocked hours (bedtime or school hours) begin, an eye-rest break is due, or TV mode rules prevent play, PlayWise can explain the reason automatically. **Detailed view** shows the current state and available actions first; **Brief notice** falls back to the upper-left corner with the reason, remaining time at the moment of the notice, and an entry to open details. Ongoing eye-rest, bedtime, and school-hour restrictions receive remaining-time brief notices at minute intervals, with built-in setup checks and test notices; see [setup steps](docs/使用/USER_GUIDE.md#hint-previews-and-setup).
- **LAN Remote Control (Experimental, Off by Default)**: The LAN companion module and web bundle are now bundled inside the standard PlayWise package (no separate add-on download needed). Once enabled explicitly, parents on the same LAN can use a phone or PC browser to view Today's Dashboard, 7/30-day usage trends, calendar & weekly schedule, and perform quick grants, limit changes, skips/waivers, and 8 rule editors (19 LAN actions total) via QR pairing or ≥4-digit PlayWise PIN 15-minute temporary sessions. **Disabled by default**; running the extra network sysmodule may impact console stability, memory headroom, or battery life, and all local/offline features work without it. See [LAN Remote Control (Experimental)](docs/使用/USER_GUIDE.md#lan-remote-control-experimental).

### Backup, Privacy & Local Experience

- **Configuration Backup & Import**: Full backups, twelve selective restore groups, PIN and long-press confirmation, transactional rollback, calendar restore, and pairing key rotation under Security & Preferences.
- **Activity History**: Local family activity logs and 7/30-day playtime allowance analytics. Scoped to total console screen time; missing dates remain unknown; per-title breakdown is currently pending.
- **UI & Interaction Preferences**: Supports Simplified Chinese, Traditional Chinese, and English; light, dark, or system-matched themes with four visual styles, parent-portal entry shortcut presets, and 12 Switch-native interactive sound effects.
- **Support & Recovery**: Includes [in-app online updates](docs/使用/USER_GUIDE.md#in-app-online-updates) (automatic/manual checks, version channels, independent pre-update backups, and failure rollback), diagnostics export, emergency disable, rollback to pre-installation settings, and safe backend reload after in-place upgrades.

Daily quotas, blocked play hours (bedtime and school hours), eye-protection breaks, and TV mode rules are enforced independently; grant codes, quick grants, self-buffer, and "unlimited play today" never automatically bypass other active restrictions. For detailed walkthroughs and [core time control logic](docs/使用/USER_GUIDE.md#core-time-control-logic) (four-tier priority pipeline and four independent gates), see the [User Guide](docs/使用/USER_GUIDE.md).

### Interface & Scenario Previews

| Child checks today's balance and rules | Parent reviews the daily timeline and eye care projection |
| --- | --- |
| ![Child home screen](docs/images/usage-en/child/child-light.png) | ![Dark daily schedule preview](docs/images/usage-en/parent/today-planning-dark.png) |

| Four quota sources and independent restrictions | Identify the causes when multiple limits overlap |
| --- | --- |
| ![Decision and rules preview](docs/images/usage-en/parent/parent-details-rules-light.png) | ![Overlapping restrictions preview](docs/images/usage-en/parent/today-multiple-limits-light.png) |

| Reminder settings and detailed-view example (Experimental) | Upper-left brief-notice example (Experimental) |
| --- | --- |
| ![Play restriction reminders with automatic reasons enabled and a detailed-view preview](docs/images/usage-en/settings/settings-notifications-ready-light.png) | ![Upper-left brief-notice preview in dark settings](docs/images/usage-en/settings/settings-notifications-short-dark.png) |

UI previews rendered from current code. See the User Guide for [normal use, breaks, bedtime and unconfirmed status](docs/使用/USER_GUIDE.md#viewing-todays-rule-details), plus [overlay redemption, PIN checks and usage details](docs/使用/USER_GUIDE.md#in-game-overlay-tesla-overlay).

## Roadmap

| Feature | Status | Schedule / Progress |
| :--- | :--- | :--- |
| Play restriction reminders (Experimental) | Experimental; automatic detailed overlay and upper-left brief notices are available, while visibility over Nintendo's native lock dialog is still being refined | Ongoing |
| LAN remote control (Experimental) | Experimental (off by default); optional add-on, web dashboard, rule editor, and QR/PIN login are available while long-term hardware stability and performance impact remain under evaluation | Ongoing |
| Custom shortcut recording | In validation; presets available, recording entry unreleased | TBD |
| Per-title playtime statistics | TODO; `pdm:qry` hardware verification gated, currently marked unavailable | TBD |

<details>
<summary>View Implemented Milestones (15 items)</summary>

| Feature | Status | Implementation Date |
| :--- | :--- | :--- |
| Blocked play hours (bedtime + multi-slot school hours) | Implemented; unified entry managing overnight bedtime and daytime multi-period school curfews, holiday auto-pause, date exceptions, dual timeline, and single-period skip/undo | 2026-12 |
| [In-app online updates](docs/使用/USER_GUIDE.md#in-app-online-updates) | Implemented; automatic/manual checks, version channels, PIN/hold installation, independent pre-update backups and failure rollback; new-version hints displayed separately from data refresh status | 2026-10-28 |
| Eye protection break | Implemented; continuous play/break cycles with skip in overlay and Today's Schedule | 2026-10 |
| Configuration backup & import | Implemented; full backup, 12 selective restore groups, PIN/hold confirmation, transactional rollback, calendar restore, and pairing key rotation | 2026-10-06 |
| TV mode rules | Implemented; TV-only mode, daily non-TV limit (0–1440 min, counted into daily total), and PIN today waiver; disabled by default | 2026-10-06 |
| Region holiday calendars | Implemented; Mainland China 2026–2027 built in, with online imports for later years and [manual JSON import](docs/使用/CUSTOM_HOLIDAY_CALENDAR_FORMAT.md) | 2026-10-04 |
| Multi-language internationalization (Traditional Chinese & English) | Implemented; bilingual interface & docs, language decoupling | 2026-10-02 |
| Destructive action long-press charge-up & safety protection | Implemented; charge-up confirmation with continuous audio feedback, instant cancel | 2026-10-02 |
| Switch-native interactive sound effects (audout engine) | Implemented; 12 Switch-style sound effects and dial audio; existing sound preference preserved | 2026-10-01 |
| Daily dispatch dashboard & decision breakdown preview | Implemented; card grouping, temporary quota preview, decision flow drill-down | 2026-09-29 |
| In-game overlay: child redemption & parent quick actions | Implemented; redeem grant codes, claim self-buffer, and quick unlock via overlay | 2026-09-28 |
| Bedtime schedule | Implemented; overnight schedules, background restriction, overlay recovery; disabled by default | 2026-09-11 |
| Date schedules, rule preview, daily self-buffer | Implemented; self-buffer disabled by default | 2026-08-24 |
| Family activity history & 7/30-day allowance analytics | Implemented; missing dates marked as unknown | 2026-08-24 |
| Main app dark mode / 3-state theme | Implemented (overlay retains fixed dark theme) | 2026-08-13 |

</details>

## Quick Start

1. Enable Nintendo Parental Controls: Settings → Parent Control settings → Parental Controls settings (restrictions set by a parent or guardian) → I do not have a smart device → Next → Next. Complete the system prompts, then verify time tracking and restriction behavior. The setup wizard also offers “Enable Controls Help” with these steps.
2. Ensure you have Atmosphère, Homebrew Menu, and Ultrahand Overlay (or another Tesla overlay menu). Note: PlayWise packages do not include overlay loaders.
3. For first-time installation, download `playwise-complete-<version>.zip`: extract `playwise-<version>.zip` for the Switch, while `playwise-offline.html` serves as a standalone offline parent web tool. Copy and merge the `atmosphere` and `switch` folders from the standard package to the root of your SD card, then reboot.
4. Launch **PlayWise** from Homebrew Menu, follow the onboarding wizard to configure the language & environment check, PlayWise PIN, and confirm takeover. When children need extra playtime, redeem codes via the homebrew app or the in-game overlay.

See the [User Guide](docs/使用/USER_GUIDE.md) for full instructions on [installation, initial setup, usage, and upgrades](docs/使用/USER_GUIDE.md).

Existing users can follow the [manual hot-update steps](docs/使用/USER_GUIDE.md#manual-hot-update-steps), then load the new backend through **Support & Recovery → Software information**. The guide also explains [versions and build IDs](docs/使用/USER_GUIDE.md#version-and-build-information-after-updating).

## Core Workflows

### Generating Grant Codes (Parents): Mobile QR Scan or Offline Web App

> **Generating Grant Codes**:
> When scanning the QR code to open the public web generator, the parent's phone or PC needs access to GitHub Pages (`selfuppen.github.io`).
> Alternatively, you can use the standalone `playwise-offline.html` from `playwise-complete-<version>.zip`. In offline mode, your phone/PC requires no internet connection at all; once configured, the pairing key and device ID are saved locally in browser storage for repeated use. See [User Guide: Generating on Phone or PC](docs/使用/USER_GUIDE.md#generating-on-phone-or-pc) for setup and secret protection guidelines.

In the Switch Parent Portal, navigate to **Offline Grant → Generate on Phone/PC**, verify your PlayWise PIN, and display the pairing QR code. Scan it with a trusted smartphone or computer to open the [Parent Web App](https://selfuppen.github.io/NX-PlayWise/), confirm **Import Device**, select the date (matching your Switch's local date) and grant minutes, and generate the 8-character code locally. The code is calculated entirely inside your browser without uploading secrets or codes to any server, eliminating the need to rescan every time.

<details open>
<summary>View Mobile Pairing & Web App Preview</summary>

| ![Mobile/PC QR pairing page, displaying public demo configuration](docs/images/usage-en/parent/pairing-qr-demo-light.png) | ![Historical preview of the web code generator](docs/images/usage/parent/web-code-demo.jpg) |
| :---: | :---: |

</details>

The QR code in the first screenshot uses a **public demo configuration**; do not use it on a real device. If GitHub Pages is unreachable on your network, use `playwise-offline.html` from the complete delivery bundle or generate codes directly on the Switch. Setup and security details are in [User Guide: Generating on Phone or PC](docs/使用/USER_GUIDE.md#generating-on-phone-or-pc).

### Redeeming Grant Codes (Children): In-Game Overlay When Restricted

> **Grant Codes**: Generating and redeeming grant codes on the Switch does not require any network connection.

Once the daily limit is reached, Nintendo's native restriction dialog may prevent Homebrew Menu and the PlayWise main app from opening. Press your configured Ultrahand/Tesla shortcut to open the overlay menu, select **PlayWise** (`playwise.ovl`), enter the 8-character code from the parent, verify the previewed result, and confirm redemption. Parents can also enter the PlayWise PIN directly in the overlay to grant one-time minutes or set unlimited play for today. Bedtime restrictions can be skipped for the current session, turned off, or reverted to pre-installation settings.

<details open>
<summary>View In-Game Overlay Preview</summary>

| ![Historical hardware capture: Selecting PlayWise overlay in Ultrahand](docs/images/usage/overlay/ultrahand-entry.jpg) | ![Current code-rendered overlay code-entry preview](docs/images/usage/overlay/playwise-code-entry-snapshot.jpg) |
| :---: | :---: |
| ![In-game overlay eye-rest preview](docs/images/usage/overlay/overlay-eye-rest.jpg) | ![In-game overlay general overview preview](docs/images/usage/overlay/overlay-general.jpg) |

</details>

> Preview screenshots of the overlay menu and PlayWise overlay (partially rendered from current code); see [Using In-Game Overlay When Restricted](docs/使用/USER_GUIDE.md#using-in-game-overlay-when-restricted) for details.

### Enabling Play Restriction Reminders (Experimental)

Enable **Show restriction reasons automatically** (off by default) in setup step two or **Security & Preferences → Play restriction reminders**. Use **1 Check setup → 2 Test brief notice** below to verify dependencies and send a test notice; press `B` to skip if anything is not ready.

Automatic details require PlayWise to stay loaded and hidden, and never interrupt PIN or code entry. When the overlay is not ready, PlayWise sends a compatible Ultrahand brief notice instead. If a test notice does not appear, reopen the overlay manager once—no console reboot is needed.

This feature is experimental and tested on **Ultrahand 2.5.3 + nx-ovlloader 2.0.2** (brief notices require Ultrahand `v2.3.0+`, `2.5.3+` recommended; incompatible with original Tesla—see [Overlay manager compatibility and version requirements](docs/使用/USER_GUIDE.md#overlay-manager-compatibility-and-version-requirements)). Brief-notice visibility over Nintendo's native lock dialog is still being refined. See [Play restriction reminders](docs/使用/USER_GUIDE.md#play-restriction-reminders-experimental), [Hint previews and setup](docs/使用/USER_GUIDE.md#hint-previews-and-setup), and the [latest hardware test record](docs/开发/验收记录/2026-11/自动化与交互/驻留简要提示修复与远程续验-20261114.md).

### LAN Remote Control (Experimental)

> [!WARNING]
> **Experimental risk warning (off by default)**: LAN Remote Control runs an extra network sysmodule (`4200000000BD2301`) listening on your local network. Because this feature is experimental, keeping it active may affect console stability, available memory headroom, or battery life. Use it only on a trusted home LAN—never expose it to the public internet. If you only need on-device schedules and offline grant codes, **keep it off**.

1. **Bundled in the standard package (off by default)**: The LAN companion module (`atmosphere/contents/4200000000BD2301/exefs.nsp`) and web bundle (`switch/playwise/web/index.html.gz`) are included inside `playwise-<version>.zip` and stay in sync via in-app online updates. The standard package omits `boot2.flag`, so the module stays inactive until enabled.
2. **Enable on Switch**: Open the LAN management screen from step 2 of initial setup, the post-update **Review setup options** queue, or **Parent Zone → Security & Preferences → LAN control**. Turn on **LAN access** and choose a preset port (`8787 / 8788 / 8080 / 8888`) if needed. First-time activation creates a pairing secret and writes the sysmodule `boot2.flag`; **reboot the Switch normally** for listening to start.
3. **Pair or sign in with Parent PIN**: Connect your phone or PC to the same LAN. Either select **Show pairing QR** on Switch and scan privately (never screenshot or forward the QR code), or open the non-secret address shown on screen and enter a PlayWise Parent PIN of at least 4 digits (default `110` is rejected) for a 15-minute session. Installation, backups, calendar import, and pre-install rollback remain console-only. See [LAN Remote Control (Experimental)](docs/使用/USER_GUIDE.md#lan-remote-control-experimental) for full instructions.

## Environment Requirements & Important Notes

### Recommended Environment & Compatibility

- **Minimum requirements**: **Official Horizon OS (HOS) `21.0.0+`** with a matching **Atmosphère `1.10.0+`** release (core PCTL reads/writes require the HOS `21.0.0+` `0x44`-byte `145601`/`195101` layout, and hot reload / in-app online updates also rely on Atmosphère `1.10.0+`'s `pm:shell` process lookup; consoles below HOS `21.0.0` fail boot preflight—see the [minimum version dependency analysis (Chinese)](docs/调研/系统与大气层最低版本依赖调研.md)).
- **Reference environment & compatibility**: The reference test environment is **Nintendo Switch OLED, HOS 22.5.0, and Atmosphère 1.11.2**. Other HOS / Atmosphère versions meeting the minimum requirements above (including `23.0.1` / `1.12.1`) also work: PlayWise activates once on-device Parental Controls and recovery checks pass, showing a compatibility note when versions differ. Release verification details are recorded in each package's `build.json` and `qualification.json` (see [Development Environment Guide](docs/开发/DEVELOPMENT_ENVIRONMENT_GUIDE.md#full-switch-build)).
- **Overlay manager compatibility**: Manual overlay use works on standard Tesla and Ultrahand, while experimental brief restriction notices require **Ultrahand `v2.3.0+`** (`2.5.3` + `nx-ovlloader 2.0.2` tested and recommended; incompatible with original Tesla). See [Overlay manager compatibility and version requirements](docs/使用/USER_GUIDE.md#overlay-manager-compatibility-and-version-requirements).
- **External tools**: We recommend [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay) to manage the PlayWise in-game overlay. You may also refer to the community [Atmosphère Installation & Setup Guide](https://docs.qq.com/doc/DVW9PVE5sU0FEd0tP) (QQ Group `1051287661`). External tools must be installed separately and are not bundled with PlayWise.

### Important Notes Before Use

> [!IMPORTANT]
> **PlayWise runs on top of Nintendo's native Parental Controls—enable it first and keep the Switch clock synchronized.** Verify Parental Controls, date, time, and time zone in System Settings; sync time online with DBI or QuickNTP if needed, then refresh PlayWise and retry. Steps: [Enable Nintendo Parental Controls](docs/使用/USER_GUIDE.md#enable-nintendo-parental-controls) · [Synchronize the Switch Clock](docs/使用/USER_GUIDE.md#synchronize-the-switch-clock).

> [!WARNING]
> **Stock (unmodified) retail consoles are not supported.** Before installing, verify time tracking and restriction behavior on a non-critical game. Once a restriction takes effect, the PlayWise homebrew app may not be launchable; make sure to install and test the in-game overlay (Tesla Overlay) beforehand.

- **Independent PIN & Nintendo screen-on tracking**: The PlayWise PIN is separate from Nintendo's official Parental Controls PIN—it protects only PlayWise's Parent Portal and leaves your Nintendo PIN and mobile app link untouched. Nintendo's native timer tracks total screen-on time, including HOME and System Settings ([Nintendo Support](https://support.nintendo.com/jp/switch/parentalcontrols/app/setting_change.html)).
- **Avoid running alongside other time-control software**: PlayWise directly manages Nintendo's system play-timer settings and does not automatically disable other time-control tools. Before installing, disable or remove other resident third-party time-control sysmodules, stop pushing limits from the official Nintendo smartphone app, avoid leaving native "same limit every day" (DAILY mode) active (which preflight rejects), and turn off overlapping native bedtime alarms. See [Existing Time-Control Software and Native Settings](docs/使用/USER_GUIDE.md#existing-time-control-software-and-native-settings).
- **Emergency unlock & recovery**: Besides the in-game overlay, you can temporarily unlock Nintendo's native dialog with your official Nintendo PIN, or recover via PC and SD card if both the overlay and background service are unavailable.

## FAQ

**Which Switch firmware (HOS), Atmosphère, and overlay manager versions are compatible?**
The minimum requirement is **official HOS `21.0.0+`** with a matching **Atmosphère `1.10.0+`** release (consoles below HOS `21.0.0` fail boot preflight); after a system update, re-detect and resume takeover under **Support & Recovery** if prompted. Manual overlay use works on standard Tesla and Ultrahand, while experimental brief notices require **Ultrahand `v2.3.0+`** (`2.5.3` + `nx-ovlloader 2.0.2` tested and recommended; incompatible with original Tesla). See [Recommended Environment & Compatibility](#recommended-environment--compatibility), [Overlay manager compatibility and version requirements](docs/使用/USER_GUIDE.md#overlay-manager-compatibility-and-version-requirements), and the [minimum version dependency analysis (Chinese)](docs/调研/系统与大气层最低版本依赖调研.md).

**Will PlayWise stop working if I boot into Stock OFW instead of Atmosphère emuMMC?**
PlayWise enforces limits through Nintendo's native Parental Controls while relying on Atmosphère to load its background service. Even on a Switch with Atmosphère installed, whenever you boot into pure official firmware (Stock / OFW without Atmosphère), PlayWise's automatic rules, 8-digit offline grant code redemption, and in-game overlay will not run. Minimum firmware requirements are **official HOS `21.0.0+`** with a matching **Atmosphère `1.10.0+`** release. We recommend disabling the boot-time OS selection menu and setting your console to boot directly into Atmosphère emuMMC by default. See [User Guide: FAQ](docs/使用/USER_GUIDE.md#frequently-asked-questions-faq).

**Why is the game still playable when PlayWise shows "Limit Reached" / 0 minutes remaining?**
First verify that Nintendo official Parental Controls is enabled and not temporarily unlocked. Next, synchronize the Switch clock via NTP using DBI's **Tools → NTP Time Sync** or [QuickNTP](https://github.com/ppkantorski/QuickNTP), refresh PlayWise status, and retest with a non-critical game. If the issue persists, export diagnostics and see [User Guide: FAQ](docs/使用/USER_GUIDE.md#frequently-asked-questions-faq) and [Issue #1](https://github.com/selfuppen/NX-PlayWise/issues/1).

## Documentation

See the [documentation index](docs/README_en.md) ([简体中文](docs/README.md)) for the complete catalog and reading paths, grouped by usage, development, design, and research.

- Installation and daily use: [User Guide](docs/使用/USER_GUIDE.md) ([简体中文](docs/使用/使用指南.md))
- Getting started with development: [Development Environment Guide](docs/开发/DEVELOPMENT_ENVIRONMENT_GUIDE.md) ([简体中文](docs/开发/开发环境指南.md))

## Acknowledgements & License

Implementation concepts referenced [gmaitxqqq/switch-pctltcp-remoteandlocal](https://github.com/gmaitxqqq/switch-pctltcp-remoteandlocal) and [tailiang2008/NX-Pctl-Manager](https://github.com/tailiang2008/NX-Pctl-Manager). Released under the Apache License 2.0. PlayWise is an independent project and is not affiliated with or endorsed by Nintendo, Atmosphère, libnx, or Ultrahand Overlay.

## Download Statistics

[![Total Downloads](https://img.shields.io/github/downloads/selfuppen/NX-PlayWise/total?style=flat-square&color=6f42c1)](https://github.com/selfuppen/NX-PlayWise/releases)
[![Latest Release Downloads](https://img.shields.io/github/downloads/selfuppen/NX-PlayWise/latest/total?style=flat-square&color=blue)](https://github.com/selfuppen/NX-PlayWise/releases/latest)
[![playwise-complete.zip Downloads](https://img.shields.io/badge/dynamic/json?style=flat-square&color=green&label=playwise-complete.zip&query=$.assets[1].download_count&url=https://api.github.com/repos/selfuppen/NX-PlayWise/releases/latest)](https://github.com/selfuppen/NX-PlayWise/releases/latest)
[![playwise.zip Downloads](https://img.shields.io/badge/dynamic/json?style=flat-square&color=orange&label=playwise.zip&query=$.assets[0].download_count&url=https://api.github.com/repos/selfuppen/NX-PlayWise/releases/latest)](https://github.com/selfuppen/NX-PlayWise/releases/latest)

Users in mainland China can also access the repository and downloads via the [Gitee Mirror](https://gitee.com/selfuppen/nx-playwise) and [Gitee Releases](https://gitee.com/selfuppen/nx-playwise/releases).
