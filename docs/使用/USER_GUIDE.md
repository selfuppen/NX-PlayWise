[Documentation index](../README_en.md)

<div align="center">

  [English](USER_GUIDE.md) | [简体中文](使用指南.md)

</div>

# User Guide

This guide is intended for parents and children using **PlayWise** (Repository: `NX-PlayWise`, Chinese name: 任我玩) on a Nintendo Switch running Custom Firmware. For first-time installation, using the complete delivery bundle is recommended; when parents generate grant codes on a phone or PC, pairing via network QR code scan as described below is recommended.

> [!IMPORTANT]
> PlayWise relies on Nintendo's native Parental Controls for playtime tracking and restrictions (screen-on time in HOME and System Settings also counts). Before installing, enable official Parental Controls and verify on a non-critical game that playtime counts down and restrictions trigger as expected. If your Switch clock is out of sync, Parental Controls may not enforce limits properly—sync time online with DBI or QuickNTP if needed ([Enable Nintendo Parental Controls](#enable-nintendo-parental-controls) · [Synchronize the Switch Clock](#synchronize-the-switch-clock)).

> [!WARNING]
> Once daily playtime is exhausted or blocked play hours (bedtime or school hours) take effect, Nintendo's native lock screen dialog may prevent games, Homebrew Menu, HOME menu, System Settings, and the PlayWise console app from being opened. On the Switch side, PlayWise provides the in-game overlay (Tesla Overlay) as the primary on-device access and recovery interface; make sure to install and test the overlay before configuring strict limits. The native Nintendo dialog can still be temporarily unlocked using your official Nintendo Parental Controls PIN; this is a completely separate authorization from the PlayWise PIN.

## Installation

### Prerequisites & Clean Installation

You will need a Nintendo Switch running **official HOS `21.0.0+`**, a matching **Atmosphère `1.10.0+`** release, and Homebrew Menu, a computer-readable SD card, and an independently installed overlay manager such as Ultrahand Overlay or Tesla Menu. The PlayWise package includes the PlayWise overlay binary (`playwise.ovl`), but does not bundle an overlay manager/loader.

| Component | Minimum requirement | Tested reference | Notes |
| --- | --- | --- | --- |
| Official Firmware (HOS) | **`21.0.0+`** | `22.5.0` (newer releases such as `23.0.1` also work) | Versions below `21.0.0` use a different native PCTL play-timer layout and fail boot preflight |
| Atmosphère | **`1.10.0+`** (matching your HOS) | `1.11.2` (`1.12.1` for `23.0.1`) | `1.10.0` is the first release supporting HOS `21.0.0`, the 21.0.0 TLS ABI, and the `pm:shell` query used by hot reload |
| Overlay manager (external) | Tesla / Ultrahand + `nx-ovlloader` | `Ultrahand 2.5.3` + `nx-ovlloader 2.0.2` | Manual overlay works on standard Tesla; experimental brief restriction notices require Ultrahand `v2.3.0+` |

See the [minimum HOS and Atmosphère version dependency analysis (Chinese)](../调研/系统与大气层最低版本依赖调研.md) for the full component-by-component breakdown.

1. Complete the Nintendo official Parental Controls verification described above, and back up any existing PlayWise data on your SD card.
2. For first-time setup, extract `playwise-complete-<version>.zip`. It contains the standard Switch package `playwise-<version>.zip` and the parent offline tool `playwise-offline.html`.
3. Power off your Switch and remove the SD card. Extract the standard package and verify that the top level contains two folders: `atmosphere` and `switch`. Merge both into the root of your SD card, overwriting any identical files.
4. Safely eject the SD card, reinsert it into the Switch, and reboot. Open Homebrew Menu, launch **PlayWise** (任我玩), and complete the onboarding wizard in the next section.
5. Open your installed overlay manager (e.g. Ultrahand) and confirm that **PlayWise** (`playwise.ovl`) appears in the list. Familiarize yourself with the overlay hotkey while games are still accessible.

> [!TIP]
> Make sure to boot into a system running **Atmosphère** (we recommend disabling the boot-time OS selection menu so the console boots into Atmosphère emuMMC by default). Whenever you boot into pure official firmware (Stock / OFW), PlayWise's background service, automatic rules, 8-digit offline code redemption, and in-game overlay will not run; see [Frequently Asked Questions (FAQ)](#frequently-asked-questions-faq).

The standard installation package does not place PINs, encryption keys, or operating rules in the root `switch/playwise/` directory. Existing installations should follow the [Upgrades](#upgrades) section to preserve user data; do not use full-clean options during standard upgrades. The experimental [LAN Remote Control (Experimental)](#lan-remote-control-experimental) companion module and web bundle are now included inside the standard package (no `boot2.flag`, off by default; no separate add-on download needed).

### Existing Time-Control Software and Native Settings

PlayWise manages daily quotas and timer state directly through Nintendo's system Parental Controls service (Horizon PCTL). It **does not automatically scan for, identify, or disable other third-party time-control software**. Check the following items before installation to prevent rule conflicts or takeover failures:

- **Other resident third-party time-control sysmodules/plugins**: **Cannot run alongside PlayWise.** If another background daemon also reads or writes PCTL, both tools will overwrite each other's settings—causing remaining time to jump, initial takeover to fail with `313` (`handover_state_unavailable`), or failed readback/rollback to trigger protection mode (`flags/disable.flag`)—while increasing Atmosphère memory pressure. Before installing, **power off completely**, remove the SD card, inspect `atmosphere/contents/` and `switch/.overlays/`, and uninstall other time-control daemons or remove their `flags/boot2.flag`.
- **On-demand third-party PCTL tools (e.g. manual NRO managers)**: If used before installation and not opened afterward, PlayWise can normally take over as long as the remaining native configuration is a valid weekly layout or cleanly unconfigured. After installing PlayWise, do not use other tools to edit play-timer limits, as changes will be overwritten or interfere with recovery snapshots.
- **Nintendo official Parental Controls smartphone app and native settings**:
  - **Smartphone app sync**: If the console is linked to the official *Nintendo Switch Parental Controls* smartphone app and stays online, settings pushed from the app will overwrite PlayWise rules and cause conflicts. Unlink the app or stop changing playtime settings from it.
  - **"Same limit every day" (DAILY mode)**: PlayWise manages per-weekday slots only and rejects active DAILY mode during preflight (`pctl_layout_mismatch`, staying in read-only protection mode). Switch to per-day limits or clear native daily limits before retrying takeover.
  - **Native bedtime alarm**: PlayWise preserves existing native bedtime-alarm bytes when writing daily limits. If you also enable PlayWise's **Blocked Play Hours**, both bedtime restrictions will stack; turn off the native bedtime alarm to manage schedules solely in PlayWise.
- **Other non-PCTL plugins**: Avoid mixing plugins that automatically change the system clock (which affects daily rollover, blocked play hours, eye-care cycles, and 8-digit grant-code date checks), force-suspend game processes, or also use `boot_package.ini` to claim `nx-ovlloader`'s single overlay preload slot.

> [!NOTE]
> The pre-installation snapshot saved before initial takeover (`backups/install_pctl_snapshot.json`) stores only the `0x44` play-timer settings and timer state—not the Nintendo official PIN, age/communication restrictions, or smartphone app pairing. If limits fluctuate unexpectedly or protection mode triggers repeatedly after enabling PlayWise, use **Support & Recovery** to emergency-disable or restore pre-installation settings and export diagnostics.

### Qualification Status

The reference test environment is **Nintendo Switch OLED, HOS 22.5.0, and Atmosphère 1.11.2**. Full release verification records are published in `qualification.json` alongside each release Zip and verified by SHA-256.

## Initial Setup

The wizard has three steps. Check or save issues appear inline without blocking navigation; playtime management activates once you choose **Enable & enter parent area** in step three. Saved progress resumes if you exit partway through.

On the right side of step two, both **Play restriction reminders** and **LAN remote control (Experimental)** are **off by default**. Play restriction reminders lets you optionally enable automatic restriction notices (tap or press `A` to open and `B` to return; see [Hint previews and setup](#hint-previews-and-setup)). LAN remote control displays a prominent experimental stability and performance risk warning; its required files are bundled inside the standard package and stay inactive until enabled on its management screen (see [LAN Remote Control (Experimental)](#lan-remote-control-experimental)).

After core setup—or when an update adds new options—**Review setup options** walks through language, theme, shortcut, play restriction reminders, eye rest, bedtime, and LAN remote control (experimental). For each item you can configure it, keep current settings, press `B` to skip it, or press `X` to skip the rest (touch works too). Confirmed or skipped items will not prompt again; to keep LAN remote control off, simply choose **Keep current settings and continue** or skip it. You can adjust any setting later in Parent Zone.

Editing uses the standard setting screens and PIN checks; after editing eye rest or bedtime in Time Plans, return to the child page to continue. Skipping or keeping defaults off never enables extra features; if saving progress fails, you can continue this session and review again next time.

1. **Environment & preparation**: Choose Follow System (default), 简体中文, 繁體中文, or English. The language selector title and help remain bilingual Chinese/English; the rest of the wizard changes immediately. Compare your console with the reference environment (OLED, HOS 22.5.0, Atmosphère 1.11.2), check that Nintendo Parental Controls is enabled, and test the overlay. Disabled or unreadable controls offer “Enable Controls Help” with the system settings steps and allow continuing. The card directly displays console date, time and time zone alongside DBI / QuickNTP time sync guidance without requiring network or manual toggle.
2. **Parent settings**: Fresh installs use PlayWise PIN `110`; change it if possible. Existing PINs stay unchanged. Uses a dual-column card layout: the left card manages parent PIN security, appearance theme, and overlay shortcut; the right card provides switches for Eye Care Rest and Bedtime Schedule plus entries for Play restriction reminders and LAN remote control (experimental). All four right-column options default to **Off**; toggling Eye Care or Bedtime on presets 40m play / 10m rest or 21:00 weekdays / 22:00 weekends respectively (fully customizable later in Parent Zone), while the LAN card stays off by default with an inline experimental risk warning.
3. **Confirm & enter parent area**: The summary board provides an overview of environment, quota, PIN, eye care, and bedtime status. Choose “Enable & enter parent area” or “Enter parent area without enabling”. Enabling saves pre-install settings and safely preserves today’s total and remaining allowance. Confirmed success enters Today's Schedule. Skipping, failure or an unconfirmed result enters Support & Recovery with Export diagnostics focused. You can enter Support while activation is pending; the original request keeps being checked without resubmission.

If you run into a problem, select **Support & Recovery → Export diagnostics** and attach the saved file to your issue report. Even without a configured PIN or after a failed PIN attempt, you can open read-only Support to view help and export diagnostics (PINs and keys are excluded); changing controls still requires the parent PIN.

Use left/right to change language, up/down to select actions, A to activate, and Plus to continue. Step 1 reviews environment and time guidance; on step 2, press X or select with A to edit PIN, or navigate right to switch themes, shortcuts, and toggle eye care / bedtime; on step 3, X enters Support without enabling. PIN entry retains its existing touch, stick and numeric keyboard controls.

When entering the parent area, an incorrect PIN opens a choice dialog: press `A` or tap **Re-enter**, `X` or tap **Support & Recovery** for read-only help, or `B` or tap **Back** to return to the previous page. The fifth consecutive failure starts a cooldown that counts down to zero before retrying (closing the dialog or reopening the app does not clear it). Read-only Support provides help and diagnostics without modifying controls.

![Parent entry PIN error](../images/usage-en/settings/parent-pin-error-light.png)

![Parent entry PIN cooldown](../images/usage-en/settings/parent-pin-cooldown-dark.png)

![Parent PIN joystick blind-input layout](../images/diagrams/pin-joystick-layout.svg)

<details>
<summary>Three setup screens and Child Zone preview</summary>

![Language, environment and preparation](../images/usage-en/setup/setup-step-1-light.png)
![Enable Nintendo Parental Controls help dialog](../images/usage-en/setup/setup-pctl-help-light.png)
![Parent settings](../images/usage-en/setup/setup-step-2-light.png)
![Confirmation and diagnostic guidance](../images/usage-en/setup/setup-step-3-light.png)
![Post-upgrade setup review](../images/usage-en/setup/setup-review-light.png)

Child Zone home screen preview:
![Child Zone home screen preview](../images/usage-en/child/child-light.png)
![Child Zone exhausted and restricted preview](../images/usage-en/child/child-exhausted-light.png)
![Child Zone details panel preview](../images/usage-en/child/child-details-light.png)
![Child Zone claimed autonomy buffer preview](../images/usage-en/child/child-buffer-claimed-light.png)

Parent Zone today schedule preview:
![Parent Zone today schedule preview](../images/usage-en/today/parent-dark.png)
</details>

These UI previews are rendered from current code to illustrate layout and navigation.

### Enable Nintendo Parental Controls

If Nintendo Parental Controls has not been configured, set it up on the console:

1. From Switch HOME, open System Settings → Parental Controls → Parental Controls Settings.
2. Choose “If You Do Not Have a Smart Device”, then select Next → Next.
3. Follow the system prompts to configure restrictions and a Nintendo Parental Controls PIN, then save. Keep this PIN separately from the PlayWise PIN.
4. Return to PlayWise, close help, and press `Y` to refresh. Confirm that official Parental Controls shows enabled; if it stays unknown, export diagnostics from Support & Recovery.
5. Confirm controls are not temporarily unlocked with the official PIN, then test counting and expiry restrictions with a non-critical game.

If an official PIN or Nintendo Parental Controls phone app link already exists, follow the system prompts to check your existing settings.

On setup step 1, select **Enable Controls Help** (press `A` or tap) anytime to view these steps, and press `A` / `B` to close.

### Synchronize the Switch Clock

From Switch HOME, open **System Settings → System → Date and Time** and verify that date, time, and time zone match your location. If the clock is inaccurate or unsynced, sync it online using either tool below:

**Using DBI:**

1. Connect the Switch to a network with NTP access and open DBI from Homebrew Menu.
2. Open **Tools → NTP Time Sync** and wait for synchronization to complete.
3. Verify date, time, and time zone in System Settings, then return to PlayWise, press `Y` to refresh, and retry.

**Using the QuickNTP overlay:**

1. Install [QuickNTP](https://github.com/ppkantorski/QuickNTP) alongside Ultrahand / Tesla and connect the Switch to a network with NTP access.
2. Open the overlay manager, select QuickNTP, and follow its prompts to sync time.
3. Close the overlay, verify date, time, and time zone in System Settings, then return to PlayWise, press `Y` to refresh, and retry.

When troubleshooting counting or expiry restrictions, retest with a non-critical game after syncing and refreshing. Internet access is only needed for clock sync; grant code generation and redemption remain completely offline.

## Complete Removal and Reinstallation

### Simplest Reinstall Without Keeping Old Configuration

For the standard release, use these four steps to discard old PINs, plans, and records and start again. No configuration backup or import is required.

1. **Power off completely:** Hold POWER, choose Power Options → Turn Off, then remove the SD card and connect it to your computer. Sleep is insufficient.
2. **Delete three paths:** Remove the entire `switch/playwise/` directory, the `switch/.overlays/playwise.ovl` file, and the entire `atmosphere/contents/4200000000BD2300/` directory from the SD card (plus `atmosphere/contents/4200000000BD2301/` if you previously installed the LAN add-on). Keep all other files.
3. **Copy the new package:** Extract `playwise-<version>.zip` and merge its `atmosphere` and `switch` directories into the SD root. If using the complete bundle, extract the standard package inside it first.
4. **Start and configure again:** Safely eject and reinstall the SD card, boot Atmosphère, open PlayWise, complete initial setup, and change the parent PIN. Pair the parent phone/computer again and discard old grant codes. Check that the PlayWise overlay opens.

This method **does not restore pre-installation Nintendo Parental Controls settings**. Current system restrictions and today's official usage may remain. If still restricted after reinstalling, temporarily unlock with the Nintendo Parental Controls PIN before configuring allowances. Deleting the old installation snapshot means PlayWise can no longer recover the original settings saved before this deletion.

Any advanced homebrew menu entry configuration remains in place. Keep `override_config.ini`, the Photo Album `package.ini`, and adjacent `.playwise.*` files. Existing fatal errors, failed recovery, or unconfirmed transactions require preserving the scene and troubleshooting before any wipe.

<details>
<summary>Full workflow for restoring pre-installation system settings or keeping plans</summary>

This procedure deletes PlayWise PINs, pairing secrets, plans, claim and redemption records, activity history, and the installation snapshot. For a version update, use a [data-preserving upgrade](#upgrades). Deleting SD files does not restore Nintendo Parental Controls settings or reset official usage for today.

1. **Prepare backups and the installation package:** To keep plans, create a backup under Security & Preferences → Configuration backup and import, then transfer `switch/playwise/backups/config-backup.json` to your computer before deletion. Export diagnostics first when troubleshooting. Prepare a complete standard package from one build; extract `playwise-<version>.zip` from the complete bundle first.
2. **Restore the homebrew menu entry, if configured:** If PlayWise configured the advanced homebrew menu entry, choose “Restore the original startup mode” in its parent management page and confirm that saving succeeds. Its changes to `atmosphere/config/override_config.ini` and `switch/.packages/More Menu/Photo Album/package.ini` are outside the PlayWise data directory and require separate restoration. Do not manually delete those files or adjacent `.playwise.bak`, `.playwise.state`, or `.playwise.conflict` files. The required reboot can be combined with startup after the card is reinstalled below. “Externally configured” entries must be handled through their original configuration tool.
3. **Restore pre-installation parental settings and disable PlayWise:** If playtime management was enabled, open Support & Recovery → Configuration backup in the main PlayWise app, then choose Restore pre-installation settings (X) on the create page. If currently restricted, first use the overlay parent shortcut to temporarily skip or waive the active limit, or launch the main app directly to run recovery. Verify the PlayWise PIN and hold to confirm when prompted. Wait for success, then refresh to confirm restoration and disabled control; the restored Nintendo rules may still restrict use. Emergency disable alone does not restore settings. If PlayWise never took control, first confirm there are no pending requests or recovery transactions. Missing snapshots, an unavailable backend, failed or unknown restoration, or a fatal error require preserving data and diagnostics and troubleshooting before deletion.
4. **Power off completely, then remove and back up the card:** Exit the app and overlay, select Power Options → Turn Off, and confirm shutdown. Sleep from a short POWER press is insufficient. Connect the SD card to your computer, copy the entire `switch/playwise/` directory to a secure location, and check that required configuration backups and diagnostics can be read. Backups contain PIN material and grant secrets; do not share them publicly. The backend remains resident while powered on, so do not delete and reinstall through live DBI/MTP or FTP.
5. **Delete only the standard release paths below:** All paths are relative to the **SD card root**. Confirm backups before deleting.

   | Path to delete | Contents |
   | --- | --- |
   | Entire `switch/playwise/` directory | Console app, runtime data, backups, logs, and recovery material |
   | `switch/.overlays/playwise.ovl` | PlayWise overlay |
   | Entire `atmosphere/contents/4200000000BD2300/` directory | Standard backend and its startup flag |
   | Entire `atmosphere/contents/4200000000BD2301/` directory (if LAN add-on was installed) | LAN companion sysmodule and its startup flag |

   Keep the parent `switch/`, `.overlays/`, `atmosphere/`, and `atmosphere/contents/` directories, Ultrahand/Tesla, other plugins, and Nintendo data. This list covers the standard release only. Device Lab has separate paths and a separate backend; restore any existing Lab installation through its own workflow first. To uninstall without reinstalling, safely eject and reinstall the SD card, then power on after this step.
6. **Reinstall the complete standard package:** Keep Switch powered off. Merge the package's `atmosphere` and `switch` directories into the SD root, including the app, overlay, backend, `boot2.flag`, and default templates. Safely eject and reinstall the card, boot Atmosphère, open PlayWise from Homebrew Menu, and follow [Initial Setup](#initial-setup) to set a parent PIN and authorize control. If setup does not appear or old PINs and plans remain, check that the actual SD data directory was removed.
7. **Pair again and verify:** Scan a fresh QR code or import newly exported pairing data on the parent webpage. A fresh installation uses a new secret, so old pairing data and grant codes no longer work. To restore plans, copy only the configuration backup to `switch/playwise/backups/config-backup.json` and select the required groups through Configuration backup and import. Do not copy the old directory back, which would restore old state and recovery transactions. Configuration import does not recover deleted usage, claim, or replay-prevention records; do not use reinstallation to reset today's allowance. Finally, check matching app/backend build IDs in Software information, open the PlayWise overlay, and verify counting and restrictions with a game that has no unsaved progress.

</details>

## Configuration backup and import

Open Parent → Security & Preferences → Config backup & import. Back up all rules, preferences, PIN/pairing data and saved calendars to `sdmc:/switch/playwise/backups/config-backup.json`. Keep it private: it contains the grant key. Verify the PIN and confirm overwriting an existing backup; a failed write preserves the previous file.

Preview the timestamp and source device, then choose among twelve groups. Ordinary groups (including school hours) start selected; PIN and pairing do not. Select all/clear are available; expired today adjustments cannot be selected. Unselected settings, played time, non-TV use, buffer eligibility and replay records stay local. Review today's merged allowance/restrictions, verify the current PIN, and hold to import immediately.

Selecting PIN also requires the backup PIN and ends the parent session after success. Selecting pairing restores the device name/URL and generates a fresh grant key: pair the phone again; old codes expire. Environment qualifications, setup authorization, PCTL snapshots, external hbmenu configuration and logs do not migrate. First restriction enable requires local Nintendo-control/overlay confirmation. Invalid files change nothing; write/readback failures roll back the whole import, with recovery materials retained in protection if rollback fails.

![Twelve import groups and preview](../images/usage-en/support/config-backup-light.png)

<details>
<summary>Backup and restore: creating a backup, sensitive data and invalid files</summary>

| Create a backup: check the destination and existing backup | Restore sensitive data: review PIN and pairing notices |
| --- | --- |
| ![Create configuration backup](../images/usage-en/support/config-backup-create-light.png) | ![Restore preview with security groups selected](../images/usage-en/support/config-backup-security-dark.png) |

![Invalid backup warning and unavailable restore button](../images/usage-en/support/config-backup-invalid-dark.png)

</details>

## Daily Playtime Management

Parent Zone consists of five top-level tabs: **Today's Schedule, Time Plans, Offline Grants, Security & Preferences, Support & Recovery**. Press controller `L/R` shoulder buttons to cycle through tabs. The top status bar displays console local time, remaining playtime for today, and last update timestamp; if status has not updated for over 120 seconds, it displays the rule category and timestamp labeled "Last Confirmed" with a prompt to press `Y` to refresh, hiding outdated remaining minutes. When status has not yet been fetched on first launch, it likewise prompts pressing `Y` to refresh.

- **Today's Schedule**: The default landing page in Parent Zone, designed for immediate, highest-priority temporary interventions for today's playtime;
- **Time Plans**: Edit long-term rules including weekly schedules, national holidays, scheduled date limits, blocked play hours (bedtime and school hours), eye care breaks, TV mode rules, and autonomy buffer policies;
- **Offline Grants**: Generate 8-digit offline grant codes on the Switch console or parental phone/PC for children to redeem when restricted;
- **Security & Preferences**: Modify PIN, theme, Parent Zone shortcut, and view on-device family activity history;
- **Support & Recovery**: Independent top-level tab offering playtime management activation, retry repair, emergency disable, restore pre-installation settings, and diagnostic log export.

#### Child Zone Home and Usage Details

The Child Zone home screen separates the continuous-play estimate and today's balance in its two-color gradient card. The estimate reflects the current screen mode and rules. The balance shows remaining time, the daily allowance, time used, and the rule source. A horizontal bar appears for a confirmed positive time limit. The right panel projects continuous use. The seven-day forecast below distinguishes confirmed days, the weekly plan baseline, and unknown days. The bottom row offers Enter Code, the buffer claim, Usage details, and Parent area in that order. The buffer button reflects current eligibility, and the Parent area requires a PIN.

Press `+` or tap **Usage details** to open the read-only breakdown showing today's total, used, and remaining time along with each independent rule's status. Readings older than 120 seconds or after a failed refresh show as unconfirmed until you press `Y` to refresh.

### Core Time Control Logic

PlayWise employs a robust **two-stage adjudication** pipeline paired with **four independent gates**, seamlessly harmonizing long-term plans, single-day flexibility, healthy habits, and screen modes. Before diving into specific tabs, parents can review the full-screen "Today's Schedule Details" dialog to quickly understand how the system manages playtime:

#### 1. Decision & Rule Pipeline: Quota Calculation & Multi-Gate Enforcement

![Decision and rules preview](../images/usage-en/today/parent-details-rules-light.png)

- **Step ① Calculate Total Playtime (How long can the child play today?)**:
  Evaluated strictly from left to right across four priority tiers—**the first matching rule dictates today's total quota**: `[1] Today's Adjustment` > `[2] Specific Date Quota` > `[3] Statutory Holidays` > `[4] Weekly Plan`. A higher-priority rule automatically overrides lower tiers.
- **Step ② Multi-Gate Enforcement (Can the child play right now?)**:
  After calculating today's total quota, the session passes through 4 independent verification gates—**all gates must show green to allow play; any red gate immediately halts gameplay**:
  1. **Daily Total Allowance**: Whether cumulative playtime today has reached the daily limit;
  2. **Blocked Play Hours (Bedtime & School Hours)**: Whether current clock falls within a nighttime bedtime curfew or daytime school period;
  3. **Eye Care Breaks**: Whether continuous screen time has reached the limit;
  4. **TV Mode Rules**: Whether handheld / tabletop small-screen quota is exhausted (encouraging docking to the TV to protect eyesight).
- **Three Core Principles**:
  - **Gates Operate Independently**: Triggering any single restriction immediately restricts gameplay; waiving or adjusting one does not bypass the others;
  - **Grants Only Add Total Time**: Offline grant codes, quick grants, and autonomy buffers only replenish total daily quota; bedtime, school hours, and eye care breaks still apply at their scheduled times;
  - **Docked Play Preserves Handheld Quota**: Docking to a TV only consumes total daily allowance without deducting from the handheld quota; undocking resumes counting against the handheld limit.

#### 2. Daily Schedule & Continuous Usage Projection: 24-Hour Horizon at a Glance

![Today's plan and status preview](../images/usage-en/today/today-planning-light.png)

- **Today's 24-Hour Schedule Timeline**: Visually renders bedtime and daytime school lockout bands across the day alongside the current clock cursor, during which gameplay is prohibited regardless of remaining quota.
- **Continuous Usage Projection**: Simulates playtime progression based on current mode and eye care intervals (e.g., play starts at 16:00 → 10-minute eye break at 16:15 → gameplay resumes at 16:25 → handheld quota exhausted at 16:28; docking to TV allows using the remaining 33 minutes of total allowance).
- **Health Management Dashboard**: Synchronously presents total allowance balance, handheld quota remaining, eye care phase/countdown, and blocked play hours (bedtime/school) status on a single screen.

### Today's Schedule

"Today's Schedule" is the central command deck for managing your child's playtime for the current day. Its core design principles are:

- **Highest-Priority Temporary Override**: Temporary adjustments made here take absolute precedence over scheduled date limits, national holiday allowances, and regular weekly schedules;
- **Single-Day Validity Without Disrupting Long-Term Plans**: All adjustments made on this page apply only to the current day. At 00:00 midnight, they automatically expire and revert smoothly to normal regular schedules without altering or corrupting your established routine.

Daily playtime limits and blocked play hours (bedtime/school) operate independently: setting "Unlimited Play Today" or adding minutes does not bypass bedtime or school restrictions; clearing today's adjustment reinstates underlying plans, which may decrease remaining time. Review the rule origin and projected outcome on the confirmation dialog before submitting.

The first row on the right of Today's Schedule shows `+15 / +30 / +60 / Custom`. Set Today's Limit, Unlimited Play Today, and Clear Today's Adjustments share the next row. These adjustments apply only today. The other actions cover bedtime or school skip, eye care skip, buffer status, and today's TV rule waiver. Bedtime, school hours, eye care, and TV rules apply independently. The buffer adds to today's allowance when eligible. Press `+` to open the full-screen details.

1. **Set Today's Limit (Total Playtime for Today)**:
   - **Status Badge**: The top-right badge indicates current limit status: "Active", "Unlimited", "Unset" (determined by long-term schedule), "Cleared" (temporary adjustment just removed), "Pending", "Awaiting Confirmation", "Bedtime", "School", or "Disabled".
   - **Underlying Inheritance Explanation**: When no temporary limit is set today, the dynamic subtitle clearly explains which rule layer governs today (e.g. "Determined by weekly schedule", "Determined by national holiday", or "Determined by scheduled date limit").
   - **Adjustment & Safe Confirmation**: Press `A` or tap to enter the editor. Choose "Limited" to set total minutes, or choose "Unlimited Today"; switch modes using `ZL/ZR`. When opening the limit editor, if status is older than 120 seconds or unconfirmed, it automatically refreshes; you can also tap "Refresh Latest Status" or click right stick `R3` to refresh manually. Pressing `+` to save re-reads console status: if transitioning from unlimited back to limited today, a confirmation dialog appears first; if the new limit is less than or equal to already played time, the confirmation requires a 1-second deliberate hold. If already limited and the new limit exceeds played time, it submits directly. If refresh fails or played time is unavailable, inputs are preserved without submitting. Unlimited play, quick grants, and clearing adjustments follow their respective confirmation workflows.

   ![Set today's total limit numeric keypad preview](../images/usage-en/today/quota-editor-light.png)
   ![Set today's total limit confirmation preview](../images/usage-en/today/quota-positive-confirm-light.png)

2. **Quick Grant**:
   - Choose `+15`, `+30`, `+60`, or `Custom` directly in the first row. With current readings, each preset shows the estimated time left after the grant. The Custom option shows the `1–120 min` input range.
   - Tap an option, or focus it with the D-pad and press `A`, to refresh backend status automatically. If the safety checks pass, a preset goes straight to confirmation and Custom opens the numeric keypad. Enter 1–120 minutes to review the custom grant. The former option picker was removed. The confirmation dialog compares the current and estimated remaining time. If the grant would hit the 1,440-minute daily cap, an amber notice shows the estimated minutes that can be added. A failed refresh blocks submission.
   - When today is already unlimited, all four options are grayed out and displays "Unlimited today, grant not needed"; use "Set Today's Limit" to restore limits. In this state, neither controller confirmation nor touch will initiate a grant request.

   ![Quick grant confirmation preview](../images/usage-en/today/quick-add-confirm-dark.png)

3. **Unlimited Play Today**:
   - Ideal for weekend gatherings, holiday celebrations, or special reward days.
   - Once confirmed, daily playtime limits are removed for today and status displays "Unlimited"; bedtime and school schedules remain independently active. At 00:00 midnight, this adjustment expires and normal routines resume.

   ![Unlimited play today confirmation preview](../images/usage-en/today/unlimited-confirm-dark.png)
4. **Clear Today's Adjustments**:
   - One-click rollback of all temporary adjustments for today (including total limit, quick grants, and unlimited mode), reverting to the underlying schedule (e.g. Friday plan or holiday schedule).
   - If no temporary adjustments exist today, this card is automatically disabled and will not submit redundant requests; if cleared during the current console session, the subtitle indicates "Cleared in this session, using underlying rule".
5. **Skip Bedtime / Skip School Period**:
   - A single-instance release card for blocked play hours (bedtime or school hours), automatically prioritizing the currently active or earliest upcoming period (and switching to "Undo school period skip" when the current/next school period has already been skipped).
   - Skips only that single lockout session/period, never modifying or disabling long-term bedtime or school plans. Subsequent sessions will automatically lock again.
   - Clicking refreshes status, locks the window instance, prompts for PlayWise Admin PIN verification, and confirms after reviewing the release window.
   - If both bedtime and school schedules are turned off, no skippable window remains today, or the session has already been skipped, the card is grayed out with the corresponding reason; expired status triggers a refresh before evaluating availability.
6. **Autonomy Buffer**:
   - Displays the status of today's autonomy bonus (configured by parents in "Time Plans → Autonomy Buffer", offering a once-daily 5, 10, or 15-minute claim).
   - The dynamic subtitle indicates: "Eligible for X min today", "Claimed today, eligible again tomorrow", "Currently disabled, configure in Time Plans", or "Currently not eligible today". When eligible, children can independently claim this buffer from the in-game overlay; the daily 1440-minute cap may result in fewer added minutes or 0, but a successful claim consumes today's eligibility. Claims cannot be made during active bedtime or school restrictions.
7. **Skip This Eye Care Break**:
   - Available only while the current eye care break is active. Selecting it refreshes status, locks the current break instance, verifies the PlayWise parent PIN again, and asks for confirmation. A successful skip ends only this break; eye care remains enabled and a new cycle begins.
   - The card explains why it cannot submit when eye care is off, no break is active, status is older than 120 seconds, the countdown reaches zero during normal operation, or daily quota, bedtime, or school hours take priority. Protection or deactivation retains a recovery entry for the same break. Press `Y` to refresh status.

#### Viewing Today's Rule Details

On the Today's Schedule tab, press controller `+` button or tap "+ View Details" to open the full-screen details sheet to inspect system decision logic:

- **Today: plan and status** shows total remaining, non-TV remaining, continuous-use time and health rules together. The schedule timeline shows actual bedtime and school windows. Continuous-use estimates keep the current mode and observe prescribed breaks, without assuming TV switching or buffer claiming. Future times are estimates; backend status takes precedence.
- **Decision and rules** opens with touch or focused A and explains allowance-source priority and the four parallel restrictions: total, blocked play hours (bedtime & school), eye care and TV. Expand Data and runtime status for actual 7/30-day estimates, recorded-day counts and timers; parents also see execution details.
- Y refreshes either page. B returns from the nested page to planning with entry focus restored, then back to Today. ZL/ZR or touch dragging scrolls expanded data. Child details remain read-only and hide parent execution data.
- TV counts toward the total; non-TV counts toward both limits. Non-TV is not extra allowance. TV can use the total left; breaks and blocked play hours still apply. Unlimited use, extra time and buffers do not waive health rules.

These previews cover common daily scenarios using sample data; check live status on your console, and use the preinstalled overlay when restricted.

<details open>
<summary>Plan today's play: timeline, eye care breaks and unlimited quota</summary>

| Light: review bedtime windows and available time in the current mode | Dark: review break, resume and handheld quota exhaustion events |
| --- | --- |
| ![Light daily plan and status](../images/usage-en/today/today-planning-light.png) | ![Dark continuous usage projection](../images/usage-en/today/today-planning-dark.png) |

| During an eye care break: total time remains, but the break must end first | Unlimited today: eye care, bedtime and TV mode rules still apply |
| --- | --- |
| ![Today's details during an eye care break](../images/usage-en/today/parent-details-eye-care-resting-dark.png) | ![Unlimited quota with health rules enabled](../images/usage-en/today/today-unlimited-tv-dark.png) |

</details>

<details>
<summary>Find out why play is blocked: bedtime, overlapping limits and stale status</summary>

| Bedtime: remaining quota does not allow play until bedtime is addressed | Overlapping restrictions: check the other causes after lifting one |
| --- | --- |
| ![Rules while bedtime is active](../images/usage-en/today/parent-details-rules-bedtime-active-dark.png) | ![Daily quota bedtime eye care and handheld limits overlap](../images/usage-en/today/today-multiple-limits-light.png) |

| Stale status: remaining time and projection await confirmation; press Y | The rules page also awaits confirmation; unknown gates do not grant access |
| --- | --- |
| ![Today's details with stale status](../images/usage-en/today/today-stale-light.png) | ![Rules with stale status](../images/usage-en/today/today-rules-stale-light.png) |

</details>

<details>
<summary>Understand rule sources and disabled states: quota priority and independent guards</summary>

| Check which quota source wins, from today's adjustment to the weekly plan | Read the rule explanation: grants add quota; health rules apply separately |
| --- | --- |
| ![Four quota sources and independent gates](../images/usage-en/today/parent-details-rules-light.png) | ![Rule priority and independent guards explained](../images/usage-en/today/today-rules-explanation-light.png) |

| Health rules off and unlimited today: each disabled policy is identified | Control disabled: configured rules do not confirm active protection |
| --- | --- |
| ![Health rules off with unlimited quota](../images/usage-en/today/today-policies-off-light.png) | ![Rules while control is disabled](../images/usage-en/today/today-rules-control-off-light.png) |

</details>

### Long-Term & Date Plans

Weekly schedules are edited day by day; national holidays support official statutory holidays and substitute workdays; scheduled date limits support custom ranges from 1 to 366 days (replacing daily total playtime during the range, with already played time still counting, rather than granting bonus time). Edits form a draft first; review the projected impact on today before saving. If another rule takes priority today, the page explains that today's limit remains unchanged; when saving could immediately restrict gameplay or status is unconfirmed, a deliberate hold confirmation is required. Failed saves preserve drafts.

To import a region calendar, place a UTF-8 JSON file in SD `/switch/playwise/calendar-import/`. In Parent Zone, open Time Plans → Holiday Schedule → Manage Calendars, preview and confirm the import, then select a saved region and hold to apply. Re-importing the active region also requires applying again. The mainland China option includes 2026 and 2027. Open Manage Calendars → Calendar Updates and press `A` to check and import new years. Press `Y` to toggle the separate startup check. A selected custom region continues to use its own calendar. Uncovered years use the weekly plan. Use `B` to return, `Y` to refresh and `X` for brief format help; these buttons also support touch. Help preserves your list selection. See the [custom calendar format, complete example, and invalid example](CUSTOM_HOLIDAY_CALENDAR_FORMAT.md).

Import Files displays brief steps, the save directory, and the full format-document URL. View Holiday Schedule opens the page nearest the current console date (including makeup days; ties prefer upcoming dates), and supports manual paging. The status bar and summary card use the latest reliable reading for the next-break preview; unavailable readings show as unknown.

Bedtime schedules can be configured across weekly, holiday, and scheduled date tiers, supporting overnight windows; each of the three sub-pages saves independently. When switching or exiting with unsaved changes, prompt dialogs allow saving, discarding, or continuing edits. Autonomy buffer is disabled by default and can be configured as a once-daily 5, 10, or 15-minute allowance; it adds to today's playtime without altering bedtime windows.

The "Master Bedtime Switch" controls all bedtime rules across weekly, holiday, and scheduled date tiers. Turning it off and saving suspends all bedtime restrictions while preserving saved time windows for future reactivation. The interface displays the "Currently active" state by default and only presents an "Unsaved (press + to apply)" badge when the switch is toggled; toggling the switch modifies only the draft until saved with `+`. Use D-pad to highlight the master switch and press `A` to toggle, press `-`, or tap. `L/R` flips between sub-pages. After skipping tonight's bedtime, both Today's Schedule and Bedtime tabs display "Skipped tonight" with timestamps. On the Bedtime tab, press `Y` to skip or `X` to restore tonight's session, or tap corresponding buttons; restoring requires verifying PlayWise PIN and reviewing impact in a confirmation dialog. If currently within the bedtime window, a deliberate hold confirmation is required, immediately re-enforcing restrictions upon success. The in-game overlay's "Restore Tonight's Bedtime" action also displays a confirmation sheet, requiring a 1-second hold on `A` when currently inside the window.

<details>
<summary>View Time Plans & Editor Previews</summary>

![Time plans root preview](../images/usage-en/plan/plan-root-light.png)
![Weekly plan draft preview](../images/usage-en/plan/plan-draft-today-light.png)
![Weekly plan minute adjustment preview](../images/usage-en/plan/plan-minute-editor-light.png)
![Weekly plan save confirmation preview](../images/usage-en/plan/weekly-confirm-change-light.png)
![National holidays preview](../images/usage-en/plan/holiday-draft-light.png)
![Holiday makeup workday minute adjustment preview](../images/usage-en/plan/holiday-makeup-duration-editor-light.png)
![Holiday plan save confirmation preview](../images/usage-en/plan/holiday-confirm-light.png)
![Region holiday calendar manager preview](../images/usage-en/plan/calendar-schedule-light.png)
![Custom holiday calendar import preview](../images/usage-en/plan/calendar-import-light.png)
![Custom holiday calendar format help preview](../images/usage-en/plan/calendar-format-light.png)
![Scheduled date limits preview](../images/usage-en/plan/scheduled-draft-light.png)
![Scheduled date limit minute adjustment preview](../images/usage-en/plan/scheduled-duration-editor-light.png)
![Weekly bedtime schedule preview](../images/usage-en/plan/bedtime-section-0-dark.png)
![Holiday bedtime schedule preview](../images/usage-en/plan/bedtime-section-1-dark.png)
![Scheduled date bedtime schedule preview](../images/usage-en/plan/bedtime-section-2-dark.png)
![Weekly bedtime window editor preview](../images/usage-en/plan/bedtime-window-input-dark.png)
![Bedtime start/end time editor preview](../images/usage-en/plan/bedtime-time-editor-dark.png)
![Scheduled date custom bedtime rule preview](../images/usage-en/plan/bedtime-special-custom-dark.png)
![Autonomy buffer policy preview](../images/usage-en/plan/autonomy-policy-light.png)
![Eye care break schedule settings preview](../images/usage-en/plan/eye-care-switch-on-light.png)
![TV Mode policy preview](../images/usage-en/plan/dock-policy-light.png)

</details>

## Scheduled play restrictions

Open **Time Plans → Blocked play hours** in the Parent Zone. Bedtime and school hours have independent switches. School hours start off and support up to three periods per day. Use a date exception to pause school restrictions or set replacement hours. An optional holiday switch pauses school restrictions on recognized statutory holidays and automatically applies Monday's weekday schedule on substitute workdays (date exceptions still take priority).

A parent can use their PlayWise PIN to skip one school period or undo the skip. Any other active restriction continues to apply.

| Weekly school hours | Replacement hours for selected dates |
| --- | --- |
| ![Morning and afternoon school hours with a break between them](../images/usage-en/plan/school-week-light.png) | ![School hours editor for selected dates](../images/usage-en/plan/school-date-dark.png) |

| Child Zone | In-game overlay |
| --- | --- |
| ![Child Zone showing school hours and when the current period ends](../images/usage-en/child/school-child-light.png) | ![In-game overlay showing the school restriction and end time](../images/usage-en/overlay/overlay-school.png) |

## TV mode rules

Open Parent → Time plans → TV mode to require TV mode or enable a uniform daily non-TV allowance of 0–1440 minutes. Both features default off on new installs and upgrades. Disabled means no non-TV ceiling; enabled zero means handheld is restricted. Lite cannot require TV mode but supports the allowance. First enable requires Nintendo parental-control and recovery-overlay confirmation. Saves that may restrict immediately require a hold; refreshes and failed saves retain drafts, and leaving offers discard confirmation.

TV mode is the system-reported operation mode. Handheld and tabletop share the non-TV ceiling within the daily total: with 120 total and 30 non-TV minutes, docking after using 30 lets the child use the remaining daily total. Docking does not clear exhausted total, bedtime or eye-care restrictions. Child view, today details and Overlay show mode and estimated non-TV use/remaining, with docking or parent recovery guidance when restricted.

Choose “Waive TV mode rules today” in Today's Schedule, the dock page or Overlay, verify the parent PIN and confirm. This waives TV-only and non-TV rules together until the next local day. It adds no total allowance and does not skip bedtime or eye care. A non-TV allowance above today's total never increases that total: with 30 total and 180 non-TV minutes, use still stops at 30 total minutes. Unlimited today, grant codes and self-buffer do not waive these rules. Stale-date requests are rejected. Today's Schedule places the waiver to the right of the buffer card; it is unavailable when rules are off, already waived or status is unknown/stale. Recovery remains available with emergency disable.

Use is estimated from Nintendo console time; HOME may count, while sleep is never charged by wall time. First enable starts now. Restart, allowance edits, switches and waivers preserve today's count. Unlimited days remain truly unlimited, with non-TV usage counted separately. Unknown readings restrict conservatively; confirmed TV follows the daily total, and parents can waive today.


| TV Mode Rules (Eyesight Protection Bento Dashboard) | Child View (Handheld Restricted) |
| --- | --- |
| ![TV mode policy](../images/usage-en/plan/dock-policy-light.png) | ![Handheld restricted on child screen](../images/usage-en/child/dock-restricted-light.png) |

| Overlay Handheld Quota Exhausted | Overlay Parent Waiver |
| --- | --- |
| ![Overlay handheld quota exhausted](../images/usage-en/overlay/overlay-dock-restricted.png) | ![Dock recovery Overlay](../images/usage-en/overlay/overlay-dock-waiver.png) |

## Eye care breaks

In the parent's Time Plan, enable Eye Care and set 1–240 minutes of use and 1–60 minutes of rest. Tap ±1 or ±10 minute buttons, or use the controller's left/right buttons for one-minute steps and ZL/ZR for ten-minute steps. It is off by default, with 40 minutes of use and 10 minutes of rest preset. The Time Plan card's badge shows the Eye Care switch state. Before first enablement, confirm Nintendo Parental Controls is enabled and verify that the overlay is available. Status confirmation checks whether Nintendo Parental Controls is enabled.

![Eye care break schedule settings preview](../images/usage-en/plan/eye-care-switch-on-light.png)

Enabling starts a new cycle at current usage. Reducing the use period may start a break immediately; disabling releases the eye care restriction immediately. Awake HOME use counts, sleep pauses usage accumulation, and sleep counts toward a break. The child view and overlay show remaining use or break time; an unavailable reading is shown as unknown. During a break, a parent can verify their PIN in the overlay or Today's Schedule and choose “Skip this break”; this applies only to the current break and starts a new cycle. Daily allowance and bedtime restrictions take precedence and reset the eye care cycle.

An unlimited daily allowance remains truly unlimited with eye care enabled; actual usage determines the eye-care cycle. Use pauses during a break and returns to unlimited afterward when no other restriction applies. Disabling eye care does not clear daily allowance, bedtime, or TV mode restrictions.

Ordinary idle time reaching the configured rest duration also begins a new cycle. After 30 minutes of use and a full 10-minute rest, another 10 minutes counts as only 10 minutes in the new cycle; shorter rests retain the previous cycle. Minute polling of official usage may delay recognition by about one minute. Unchanged reliable readings after wake can prove rest even without ticks during sleep; unknown readings cannot prove natural rest. Midnight preserves accumulated usage and unfinished breaks; only the daily allowance changes.

During protection or deactivation, a parent may verify their PIN and skip the same unfinished eye-care break even when its countdown has reached zero. Recovery retains deactivation; resuming management still requires parental confirmation in Support & Recovery. Bedtime and genuine daily allowance restrictions take precedence. New operations awaiting an earlier setting's confirmation prompt a status refresh and retry without replacing that pending setting.

## Offline Grants

Grant codes are 8-digit numbers determined by parents and valid only for the current day. Generating a code does not immediately add playtime; extra time is applied only when the child successfully redeems it on the console, and each code can be redeemed successfully only once. If daily limits are reached, the actual increase may be less than the code face value. Parents can relay the code via phone call, messaging app, or in person—PlayWise requires no intermediary servers.

### Grant Code Mechanics & Multi-Console Configuration

#### How It Works
1. **Pure Offline HMAC-SHA256 Signatures**: Offline grant codes are calculated using standard HMAC-SHA256 cryptography. When generating a code, the parent device (Switch console or parental phone/PC browser) signs a payload combining the target console's unique device identifier (`device_id`), the local date on the Switch (Day Index, counted from 2020-01-01), the grant minutes (`minutes`), and an anti-replay counter (`nonce`) using the high-entropy shared secret (`grant_secret`), truncating the digest into an 8-digit human-readable number.
2. **Zero-Network On-Device Verification**: When the child enters the 8-digit code on the Switch, the console performs identical cryptographic verification completely offline using its stored secret. If the signature matches, the date corresponds to today, and the nonce has not been consumed in the anti-replay ledger, the extra time is safely applied and the nonce is marked spent.
3. **Privacy & Offline Guarantee**: Code generation and redemption occur entirely locally on both ends without internet access, third-party relay servers, or cloud accounts, eliminating privacy leakage and connectivity failures.

#### Why Each Console Must Export Its Own parent-import.json
- **Unique Secrets & Device Binding**: Every Switch console generates a unique device identifier and a high-entropy random signing secret (`grant_secret`) during initial PlayWise setup.
- **Cross-Console Rejection**: Because grant codes are strictly bound to a specific console's `device_id` and `grant_secret`, **a grant code generated for Console A will fail verification on Console B (displaying code invalid)**.
- **Managing Multiple Consoles**: If your family has two or more Switch consoles, you must export `parent-import.json` separately on each Switch (or scan QR codes individually). The parental web app (including the single-file offline version) supports saving and switching between multiple paired consoles—simply select the appropriate Switch from the top dropdown before generating codes.

### Generating on Switch

1. In Parent Zone, open **Offline Grants → One-time Code → Issue on Console**, optionally pick the effective date (Today / Tomorrow / Custom Date) and duration, then generate. Switch to the **Recurring Passcode** tab at the top to manage up to 8 reusable 8-digit passcodes with period rules (daily, weekly Mon–Sun, monthly, every N days, or total uses), use limits (1–10 per period or 1–99 total), and weekday filters (any / weekdays / weekends). All passcode actions and local one-time issuances are recorded in Family Activity with sanitized labels only (never digits or secrets).
2. Verify the valid date and duration, then share the 8-digit code with your child. Generating a new code on the same day does not invalidate previously issued codes; changing "Next Grant Duration" does not modify issued codes.
3. If generation fails, follow on-screen hints to inspect configuration, SD card, and system clock. Never assume previous codes are revoked.

![Console generation entry preview](../images/usage-en/grant/grant-entry-light.png)
![Grant code duration editor preview](../images/usage-en/grant/grant-duration-editor-light.png)
![Issued grant code preview (sample data)](../images/usage-en/grant/grant-issued-light.png)
![Offline file pairing export preview](../images/usage-en/grant/grant-file-pairing-light.png)

| Recurring passcodes list | Recurring passcode editor | Blind stick keypad (child zone) |
| --- | --- | --- |
| ![Recurring passcodes list preview](../images/usage-en/grant/passcode-list-light.png) | ![Recurring passcode editor preview](../images/usage-en/grant/passcode-editor-light.png) | ![Blind stick keypad preview](../images/usage-en/child/redeem-blind-stick-light.png) |

### Generating on Phone or PC

The parental web generator calculates 8-digit codes locally inside your browser, never transmitting device IDs, secrets, or codes to any PlayWise backend. Regardless of pairing method, always select the **Switch console's local date**; if your parental device date differs from the Switch, the date displayed on the Switch takes precedence.

#### Method 1 (Recommended): Online QR Code Pairing

1. Connect your trusted phone or PC to the internet and ensure you can access the [Public Parental Web App](https://selfuppen.github.io/NX-PlayWise/). Hosted on GitHub Pages, this URL may be unreachable in some network environments; you can also deploy `tools/ptc_frontend` to your own trusted HTTPS static host.
2. In the Switch Parent Zone, open "Offline Grants → QR Code Pairing" and press `A` to reveal the code. If you use a self-hosted web app, set its HTTPS URL under "Offline Grants → Generator Settings → Edit QR Code Target URL" first.
3. Scan the QR code with your parental device to open the web page, verify the device ID, and tap "Import This Device". If the browser already has a key for the same device ID, verify the device and confirm the update. The QR code contains your grant secret and must only be scanned by trusted parental devices.
4. Select the Switch local date and duration, generate the 8-digit code, and share it via phone, message, or in person. Children redeem codes completely offline on the Switch.

![Phone or PC QR code pairing preview (demo secret)](../images/usage-en/grant/pairing-qr-demo-light.png)

The QR code shown in the image uses a public demo configuration and cannot be used on real home consoles. Scanning simply imports settings into your browser; code calculation is performed entirely client-side. If the webpage is unreachable, use the standalone offline file below or [generate directly on the Switch](#generating-on-switch).

#### Method 2 (Fallback): Standalone Offline Single-File HTML

1. In the Switch Parent Zone, open "Offline Grants → Config File Pairing" and press `A` to export `parent-import.json` and `playwise-offline.html`. Check the export confirmation, then copy the files from `/switch/playwise/` on the SD card to your trusted phone or PC. If export fails, check that the SD card is writable and retry.
2. A connected phone can also scan "Download Offline Page". With GitHub, tap the filename on the download page to save the HTML. With Gitee, download `playwise-offline.html` from the release matching the app version. Select GitHub if that release is still pending. Both options still require the `parent-import.json` exported by your Switch. On a phone, save the files and open the HTML in your system browser.
3. On the webpage, tap "Import Config File", choose `parent-import.json`, verify device ID, and confirm import. Then pick the Switch date and duration to generate 8-digit codes offline; redeeming on the Switch requires no network.

You can also download `playwise-offline.html` directly from the release assets. For older releases without a standalone asset, extract the file of the same name from the complete delivery ZIP.

![Earlier standalone offline webpage (demo secret)](../images/web/offline-code-generator.png)

The standalone offline file requires no installed apps, Python, frontend toolchains, or local servers, but cannot serve as a QR code destination URL or be installed as a PWA. If your browser restricts local file persistence, re-import the configuration file next time you open it. Both `parent-import.json` and QR codes contain sensitive cryptographic secrets; never publish them, share them with children, or upload to untrusted sites. If you regenerate or change your grant secret on the Switch, parental devices must be re-paired and codes signed with old secrets will no longer validate.

### Redeeming in Console App (Child Zone)

When unrestricted and Homebrew Menu can still be launched, open PlayWise, enter Child Zone, select "Enter Grant Code", and type the 8-digit code. Compare current and projected playtime before confirming; high-risk operations will require a deliberate hold. The success screen shows actual added minutes and confirmed remaining playtime. If the result is still pending confirmation, wait or reopen to review the transaction rather than submitting repeatedly.

<details>
<summary>View Input, Confirmation, Hold-to-Confirm, and Success Previews</summary>

![Enter grant code preview](../images/usage-en/child/redeem-input-light.png)
![Redeem confirmation preview](../images/usage-en/child/redeem-confirm-light.png)
![High-risk redeem hold-to-confirm preview](../images/usage-en/child/redeem-confirm-hold-dark.png)
![Redeem success preview](../images/usage-en/child/redeem-success-light.png)

</details>

<details>
<summary>Redemption: hold progress, capped additions, pending results and failure</summary>

| High-risk redemption: hold until confirmation completes | Daily cap: the success page shows the actual added minutes |
| --- | --- |
| ![Redemption hold progress](../images/usage-en/child/redeem-confirm-hold-progress-light.png) | ![Successful redemption capped to five added minutes](../images/usage-en/child/redeem-success-capped-light.png) |

| Pending result: wait for the same transaction to finish | Confirmed failure: follow the error message |
| --- | --- |
| ![Grant result pending confirmation](../images/usage-en/child/redeem-pending-light.png) | ![Redemption failed with status awaiting confirmation](../images/usage-en/child/redeem-failed-light.png) |

</details>

### Using In-Game Overlay When Restricted

When daily limits expire or blocked play hours (bedtime or school hours) take effect, Nintendo's native system dialog may prevent ordinary software and the PlayWise console app from opening. Use your configured Tesla/Ultrahand hotkey to bring up the overlay menu, and select **PlayWise** (`playwise.ovl`). When playtime has run out, you can redeem 8-digit codes or claim the autonomy buffer if eligible; if bedtime or school restrictions are active, ask a parent to skip the current window or adjust plans in the overlay first. Full overlay controls and shortcuts are detailed in [In-Game Overlay](#in-game-overlay-tesla-overlay).

## In-Game Overlay (Tesla Overlay)

<details>
<summary>Overlay previews generated from the current code</summary>

| Code entry | Grant confirmation | Grant succeeded |
| --- | --- | --- |
| ![Overlay code entry](../images/usage-en/overlay/overlay-code-entry.png) | ![Overlay confirmation](../images/usage-en/overlay/overlay-code-confirm.png) | ![Overlay redemption succeeded](../images/usage-en/overlay/overlay-code-success.png) |

| Parent PIN entry | Parent actions | Bedtime recovery |
| --- | --- | --- |
| ![Overlay parent PIN entry](../images/usage-en/overlay/overlay-parent-pin.png) | ![Overlay parent actions](../images/usage-en/overlay/overlay-parent-actions.png) | ![Overlay bedtime recovery](../images/usage-en/overlay/overlay-bedtime.png) |

| Playing overview | Eye-care break |
| --- | --- |
| ![Overlay playing overview](../images/usage-en/overlay/overlay-eye-playing.png) | ![Overlay eye-care break](../images/usage-en/overlay/overlay-eye-care.png) |

</details>

<details>
<summary>Typical overlay scenarios: redemption warnings, PIN checks and unavailable usage</summary>

| High-risk redemption: check the projected remainder and warning, then hold controller A | Restore bedtime skip: review the impact before confirming |
| --- | --- |
| ![Overlay redemption warning with no projected playable time](../images/usage-en/overlay/overlay-code-danger.png) | ![Overlay restore confirmation](../images/usage-en/overlay/overlay-parent-restore-confirm.png) |

| Incorrect PIN: check your input before verifying again | Repeated failures: wait for cooldown; scroll to read long messages |
| --- | --- |
| ![Overlay incorrect parent PIN](../images/usage-en/overlay/overlay-parent-pin-error.png) | ![Overlay parent PIN cooldown](../images/usage-en/overlay/overlay-parent-pin-cooldown.png) |

| Usage details: cumulative usage and quota are separate; bedtime still applies | Unknown usage: press Y to refresh; missing readings are not zero |
| --- | --- |
| ![Overlay cumulative usage and original capture time](../images/usage-en/overlay/overlay-console-details.png) | ![Overlay usage temporarily unavailable](../images/usage-en/overlay/overlay-console-details-unknown.png) |

</details>

<details>
<summary>Overlay workflow: quick actions, confirming results, and break boundaries</summary>

| Parent quick actions (only currently available items) | Pending redemption: wait for the same request's final result |
| --- | --- |
| ![Overlay parent quick actions](../images/usage-en/overlay/overlay-parent-top.png) | ![Overlay redemption pending confirmation](../images/usage-en/overlay/overlay-code-pending.png) |

| Failed redemption: follow the confirmed result and error | Stale break status: retain the countdown and refresh reminder |
| --- | --- |
| ![Overlay confirmed redemption failure](../images/usage-en/overlay/overlay-code-failed.png) | ![Overlay break countdown with stale status](../images/usage-en/overlay/overlay-rest-stale.png) |

![Overlay break ended awaiting confirmation](../images/usage-en/overlay/overlay-rest-expired.png)

</details>

These overlay previews are rendered from current code and updated with `python tools/package_remote.py --previews`.


The in-game overlay resides at `sdmc:/switch/.overlays/playwise.ovl` and requires an independently installed overlay loader such as Tesla Menu or Ultrahand Overlay. During gameplay, it enables status checks, grant code redemption, autonomy buffer claims, and single-instance parental recovery actions.

> [!IMPORTANT]
> **Verify overlay accessibility before relying on restrictions**:
>
> 1. **Seamless In-Game Access**: Press your overlay loader shortcut (Tesla default is typically `L + D-Pad Down + Right Stick Click R3`), then select "PlayWise" to inspect playtime or enter grant codes without closing your game. Test this hotkey before setting strict limits.
> 2. **PlayWise Recovery Interface When Restricted**: Once daily limits expire or blocked play hours take effect, Nintendo's native lock screen dialog may prevent games, Homebrew Menu, System Settings, and the PlayWise console app from being opened. PlayWise relies on the overlay for on-device interaction and recovery. Temporarily unlocking via the official PIN on Nintendo's native dialog remains an alternate system-level pathway.

### Child Grant Code Main Page (All States)

Every time the overlay is invoked, it opens directly to the grant code page optimized for handheld play and controller input; this entrance is maintained even when playtime expires, bedtime applies, or school hours apply, displaying active restriction causes:

1. **Top Status Capsule & Limit Bar**:
   - **Usage & Mode**: Left side displays today's estimated playtime and limit mode (e.g. "Used ~45 min today" or "Unlimited play today");
   - **Playtime Remaining**: Central area displays remaining minutes in bold 22px green digits (max 1440 min) or "Unlimited";
   - **Refresh button and status age**. The overlay shows how recently it refreshed. It asks for confirmation or a refresh when the displayed status reaches 45 seconds, a known school period starts or ends, or a refresh fails. Parent actions still require status newer than 30 seconds. Press `Y` or tap Refresh to request the current status.
2. **Warning & Break Guidance**:
   - Dynamic prompt displayed below the limit bar (e.g. "Plenty of time left", "Please take a short break", or bedtime reminders).
3. **8-Digit Grant Code Slots**:
   - Eight centered card slots, with the active cursor slot pulsing with a cursor indicator `_` and teal border;
   - Displays entered digit count (e.g. "Entered 4/8 digits"), currently highlighted number, and **console local date** (guarding against cross-timezone or mismatched date issuance).
4. **3×4 Touch / D-Pad Soft Keypad**:
   - Grid layout featuring digits `0`–`9`, fourth row left `X Backspace` (amber border), and fourth row right `Tap to Clear` (red border);
   - **Dual-Mode Control**: Move focus using Left Stick or D-Pad, press `A` to input, and press `X` to backspace; or tap keypad buttons directly on the Switch touchscreen.
5. **Action & Submission Bar**:
   - Highlights and activates once all 8 digits are entered; press controller `+` button or tap to submit;
   - **Background Processing**: While requests are being processed, you can continue editing digits or close the overlay; new submission actions are temporarily disabled. If submission results are pending, do not re-enter the same code.
6. **Two-Phase Safe Redemption & Deliberate Hold Confirmation**:
   - Submitting enters the **Grant Preview Panel** (non-consuming verification), showing grant face value, current remaining time, and projected remaining time;
   - **High-Risk Hold-to-Confirm Mechanism**: If remaining time after redemption is still 0 minutes or remaining time cannot be verified, the interface displays a dark red warning banner, requiring a **deliberate 1-second hold on physical controller `A` button** to confirm. Touch taps are intercepted with a prompt to use physical controller hold, preventing accidental confirmation; ordinary safe grants require only a short press on `A` or `+`; press `B` at any time to cancel without consuming the code;
   - **Resilience Across Interruption**: If interrupted before confirmation, the code is unconsumed and can be re-entered; if the console powers off after submission, reopening the overlay attempts to reconcile the original transaction. Do not re-enter the same code while verification is in progress.
7. **Collapsible Command & Status Bar**:
   - Press controller `-` button or tap status bar to expand or collapse;
   - When expanded, inspect recent command execution, transport routing (IPC or SD card request queue), and detailed backend error codes.
8. **Autonomy & Parent Zone Entry**: Press `L` or tap bottom button to claim available autonomy buffer; press `R` or tap "Parent Zone" to enter PlayWise PIN verification. When bedtime or school restrictions are active, 8-digit codes can still be entered, but submission remains disabled until a parent skips or turns off the active block schedule. When unlimited today, displays "Grant code not applicable", preventing accidental reversion to limited play.

### Child Actions When Restricted

When limits expire, the overlay still opens directly to the grant code page. Children can enter and confirm 8-digit codes directly; if autonomy buffer is eligible, press `L` or tap to claim. When bedtime or school restrictions take effect, codes can be edited, but clear prompts instruct having a parent lift the restriction first. Once one restriction is lifted, PCTL status is re-queried; if another restriction remains active, the interface truthfully displays the remaining condition.

### Parent Zone in Overlay

On the grant code page, press `R` or tap "Parent Zone", enter your PlayWise PIN, and enter the Action Page. The PIN page uses identical directional mapping as the main app: left/right stick 8 directions map to `1`–`8`, D-pad up/down/left/right map to `1/5/7/3`, `X` enters `0`, `Y` enters `9`; each stick push enters one digit and must return to center before accepting the next. `ZL` backspaces, `+` verifies, and `B` returns. The screen displays static directional hints, masked dots, and digit count without highlighting selected numbers; touch allows backspace, verification, or return without entering digits directly. Failed attempts and cooldowns follow standard PlayWise rules. Navigating to Parent Zone does not discard unsubmitted grant codes; each successful PIN verification authorizes exactly one action.

The Action Page lists the following operations; unavailable actions display explanations without submitting requests:

| Action | Availability & Controls |
| --- | --- |
| Quick Grant | Today is limited, and no unskipped bedtime or school restriction active; D-Pad Left/Right adjusts in 5-min steps (5–120 min), press `A` to execute |
| Unlimited Play Today | Today is limited, and no unskipped bedtime or school restriction active; hold controller `A` for 1 second to confirm |
| Skip Bedtime / Skip School Period | Active or upcoming skippable bedtime or school window exists; press `A` to execute |
| Restore Bedtime / Undo School Skip | Current bedtime or school period was skipped; hold `A` for 1 second if inside active window, press `A` if upcoming |

Long-term rule edits (such as disabling bedtime plans), language/theme preferences, and restoring pre-installation settings are managed exclusively in the main PlayWise app.

When bedtime, school hours, and daily limits overlap, skip the active block period or disable the schedule first, then address daily limits based on refreshed status. If an operation fails, press `Y` to re-verify PIN and retry; if the backend is unreachable, troubleshoot from SD card or external environment.

High-risk grant redemptions and parental actions requiring a 1-second hold on controller `A` display an animated progress bar inside the confirmation button or action card; releasing, cancelling, or switching actions resets the gauge to zero. Touch buttons for dangerous redemptions remind you to use physical controller hold rather than substituting touch input.

### Overlay Button Quick Reference

| Button / Input | Child Grant Code Page | Parent PIN / Action Page |
| --- | --- | --- |
| Left Stick / D-Pad | Move soft keypad focus; sustained push repeats slowly | Direct digit input on PIN page; navigate actions & adjust quick grant minutes on Action page |
| Right Stick | — | 8-directional direct digit input on PIN page |
| `A` | Input highlighted digit | Execute action on Action page; dangerous items require 1-sec hold |
| `B` | Close overlay | Return to grant code page |
| `X` | Backspace one grant code digit | Input `0` on PIN page |
| `Y` | Refresh status; retry upon error | Input `9` on PIN page; re-verify on result page |
| `ZL` | — | Backspace on PIN page |
| `+` | Preview grant code once 8 digits entered | Verify PIN on PIN page |
| `L` / `R` | Claim autonomy buffer / Enter Parent Zone | — |
| `-` | Expand / collapse status details | — |
| Touch | Digits, backspace, clear, refresh, submit, buffer, and Parent Zone entry | Backspace, verify, and return on PIN page; tap action buttons (dangerous actions still require physical controller hold) |

> [!NOTE]
> **Nintendo System Dialog vs. PlayWise Overlay**:
> Software suspension is enforced by Nintendo's native system dialog. The prompt on that dialog to "Enter PIN to temporarily unlock" uses your **official Nintendo Parental Controls PIN**; actions inside the PlayWise overlay use your **PlayWise PIN**. The two authorization mechanisms operate independently without conflict.

Refer to the buttons and prompts shown in your installed version. If both the overlay and background service are unavailable, temporarily unlock with your official Nintendo PIN or recover via PC and SD card; removing the overlay file alone does not stop background rules.

## LAN Remote Control (Experimental)

> [!WARNING]
> **Experimental risk warning (off by default)**: LAN Remote Control runs an extra resident network sysmodule (Title ID `4200000000BD2301`) that listens for HTTP connections on your Switch. Because this feature is **experimental**, enabling it may affect console stability, available memory headroom, or battery life. It is **off by default** on fresh installs and updates—if you only use on-device schedules and offline grant codes, keep this feature disabled.

### 1. Included in the Standard Package

1. Installing or extracting `playwise-<version>.zip` already places `atmosphere/contents/4200000000BD2301/exefs.nsp` and `switch/playwise/web/index.html.gz` on your SD card—no separate add-on download or `net-addon-manifest.json` is needed.
2. When upgrading from `3.5.5` or earlier (`online_update_version: 1`), extract the standard package manually once. Later versions update the LAN companion module and web bundle together via in-app online updates while preserving your enabled flag and `remote.json`.
3. The standard package omits `4200000000BD2301/flags/boot2.flag`, so the module stays inactive until enabled. If required files are missing, Switch shows Installation as **Files missing**.

### 2. Enable and Configure on Switch

You can open the **LAN remote control** screen from any of three places (existing PlayWise PIN authorization is required):
- Step 2 of initial setup (bottom card in the right column);
- The post-update **Review setup options** queue;
- **Parent Zone → Security & Preferences → LAN control** shortcut card (press `A`).

A prominent experimental warning banner stays pinned at the top of the screen. The left column provides 4 actions above an Installation / Autostart / Service status summary, while the right column handles browser QR pairing:

1. **LAN access**: Enabling verifies that `exefs.nsp` and `web/index.html.gz` are present, saves `switch/playwise/remote.json`, generates `remote_secret` in `credentials.json`, and writes the sysmodule autostart flag `atmosphere/contents/4200000000BD2301/flags/boot2.flag`. If the sysmodule is not yet running, the screen instructs you to **reboot the Switch** normally for listening to begin.
2. **Change port**: Cycles through four preset ports (`8787`, `8788`, `8080`, `8888`) to avoid LAN conflicts; rescan the pairing QR code after the service syncs a new port.
3. **Show pairing QR**: Once the status shows **Listening** with a valid LAN IP, reveal the pairing QR code containing the device ID and remote secret. The QR matrix remains masked by default and clears automatically when refreshing, closing, changing ports, or opening key rotation; only the non-secret base URL (such as `http://192.168.1.25:8787/`) is shown as plain text.
4. **Rotate remote key**: After confirmation, generates a fresh secret and increments `key_epoch`, immediately invalidating all previously paired browser sessions.

| Switch LAN control (off with risk warning) | Switch LAN control (listening with demo QR) |
| --- | --- |
| ![LAN remote control off preview](../images/usage-en/settings/lan-remote-off-light.png) | ![LAN remote control listening preview](../images/usage-en/settings/lan-remote-listening-dark.png) |

### 3. Browser Sign-In and Web Features

Connect your parent phone or PC browser to the **same home LAN** as the Switch and sign in using either method:

- **Method A — QR pairing (persistent convenience)**: Select **Show pairing QR** on Switch, scan with your phone camera, and confirm pairing in the browser. **The QR code contains your remote secret—scan privately and never screenshot or share it.** Paired browsers use challenge-response handshakes and signed HTTP/action requests with 15-minute (900-second) renewable sessions (up to 4 concurrent sessions).
- **Method B — PIN temporary login (no QR needed)**: Open the non-secret LAN URL displayed on Switch directly in your browser and enter a **PlayWise Parent PIN of at least 4 digits** to start a 15-minute temporary session stored only in the current tab's `sessionStorage` (cleared when the tab closes). To avoid weak-credential exposure, **the default PIN `110` is rejected**, and consecutive wrong attempts trigger independent escalating lockouts (`60 / 300 / 900 / 1800` seconds on failures 3 / 4 / 5 / 6+) without locking the Switch's local PIN.

The web app provides three navigation tabs—**Dashboard**, **Calendar & Timetable**, and **Rules**:
- **Dashboard**: View remaining playtime, active restrictions, recent family activity, a 7-day bar chart, and a 30-day usage heatmap; perform quick grants (`+15 / +30 / +60` or custom `1–240` min), set today's limit, enable unlimited play today, reset today's adjustments, skip/restore bedtime or school slots, skip an eye-rest break, or waive TV mode for today.
- **Calendar & Timetable**: Inspect the console-date monthly calendar (7-day quota forecasts and recorded past usage) alongside the 24-hour weekly bedtime/school timetable.
- **Rules**: Edit 8 rule categories (weekly limits, holiday policy, date override, self-buffer, bedtime, school hours, eye care, and TV mode) with live today-impact previews and dual-layer SHA-256 conflict protection (if rules were changed on Switch meanwhile, the browser preserves your unsaved draft and prompts you to refresh and review before resubmitting).

| Web dashboard | Calendar & 24-hour timetable | Rules editor |
| --- | --- | --- |
| ![LAN web dashboard preview](../images/web/lan-dashboard.png) | ![LAN web calendar and timetable preview](../images/web/lan-schedule.png) | ![LAN web rules editor preview](../images/web/lan-rules.png) |

> [!NOTE]
> **Scope & Security Boundaries**:
> - High-sensitivity actions remain **console-only**: offline grant code generation/redemption, changing the PlayWise PIN, configuration backup/import, calendar import/activation, Photo Album redirect, online updates, and **restoring pre-installation settings**.
> - LAN traffic uses plain HTTP over your local network with per-request HMAC-SHA256 anti-tamper and anti-replay signatures; it does not defend against passive sniffing on the same Wi-Fi, so **never forward ports or expose the Switch to the public internet**.
> - Sleep mode pauses the LAN listener; upon waking, the sysmodule re-checks network connectivity and settings automatically.

### 4. Disabling or Removing

- **Disable**: Toggle **LAN access** off in **Security & Preferences → LAN control**. PlayWise disables `remote.json` and removes `boot2.flag`; reboot Switch normally to stop the currently running sysmodule immediately.
- **Uninstall**: Power off Switch completely, remove the SD card, and delete `atmosphere/contents/4200000000BD2301/`, `switch/playwise/web/`, and (if no longer needed) `switch/playwise/remote.json` (plus any legacy `switch/playwise/net-addon-manifest.json` if present).

## Security & Preferences

"Security & Preferences" safeguards management authority on the console, customizes interaction preferences, and provides audit tracking:

- **Change PlayWise PIN**: Modify the dedicated PIN used to enter Parent Zone and authorize sensitive operations;
- **Theme** lets you choose Follow System, Light, or Dark and select Graphite, Paper & Ink, Mist Teal, or Dusk. In Light mode, the default Graphite pairs cool white with clear blue. Paper & Ink pairs warm paper with ink blue, Mist Teal pairs mist green with teal, and Dusk pairs soft lavender with iris purple. Moving the selection previews it. Press `A` or Confirm Save to keep both choices, or `B` to return to your saved appearance.
- **Interface Language**: Switch between Follow System, Simplified Chinese (简体中文), Traditional Chinese (繁體中文), and English;
- **Play restriction reminders**: Optionally show restriction reasons automatically, check reminder setup, and send a test brief notice (off by default). A loaded, hidden PlayWise overlay shows detailed explanations first, falling back to a compatible Ultrahand brief notice; see [setup steps and previews](#hint-previews-and-setup);
- **LAN control (Experimental)**: Manage the optional LAN companion toggle (off by default), preset ports, pairing QR reveal, and key rotation—also accessible during initial setup and supplemental review with experimental risk warnings; see [LAN Remote Control (Experimental)](#lan-remote-control-experimental);
- **Parent Zone Entry**: Customize the shortcut held in Child Zone to enter Parent Zone directly (default `-` Minus button);
- **Album & Capture Restrictions**: Restrict children from directly injecting or launching unrestricted homebrew via the Photo Album applet;
- **Family Activity History**: Dual-tab dialog—**Usage Statistics** displays a 7/30-day daily play bar chart, average line, and a 24-hour play timeline (30-minute slots distinguishing night hours and active spans; unplaced time across sleep/restarts is labeled separately); **Activity Log** audits the most recent 500 playtime adjustments, offline grants, and protection events on this console. Use `L / R` to switch tabs; on Usage Statistics use `ZL / ZR` or Left/Right to change days and `Y` to toggle 7/30 days; on Activity Log use `ZL / ZR` or Left/Right to page and `Y` to cycle filters;
- **Offline Grant Redemption History**: View the most recent 300 offline grant redemption records on this console;
- **Offline Grant Generation Settings**: Manage console device ID, signing secret, and pairing QR code target URL.

<details>
<summary>View Security & Preferences Previews</summary>

![Security & preferences root preview](../images/usage-en/settings/settings-root-dark.png)
![Change PlayWise PIN preview](../images/usage-en/settings/settings-pin-dark.png)
![Theme settings preview](../images/usage-en/settings/settings-theme-dark.png)
![Language preferences preview](../images/usage-en/settings/settings-language-dark.png)
![Parent Zone entry and shortcut settings preview](../images/usage-en/settings/settings-shortcut-dark.png)
![Album and capture restriction preview](../images/usage-en/settings/settings-album-dark.png)
![Usage statistics and 24-hour play timeline preview](../images/usage-en/settings/settings-usage-dark.png)
![Family activity history preview](../images/usage-en/settings/settings-activity-dark.png)
![Offline grant redemption history preview](../images/usage-en/settings/settings-redemption-dark.png)
![Offline grant generation manager preview](../images/usage-en/settings/grant-manager-dark.png)

</details>

## Support & Recovery

**Version & Updates** (formerly Software information) is the sixth action card under **Parent Zone → Support & Recovery**, combining the **Updates** and **Version & QR** tabs (`L/R` to switch, `Y` to check for updates). It shows the app version, app/backend build IDs and loading status, QR shortcuts, and provides the [manual hot-update entry](#manual-hot-update-steps).

![Software info and version check preview](../images/usage-en/support/settings-software-info-dark.png)

> [!IMPORTANT]
> **If an error occurs, check that Nintendo Parental Controls is enabled and the Switch clock is synchronized.** Complete system setup or sync time online with DBI / QuickNTP, then return to PlayWise, press `Y` to refresh, and retry. For counting or expiry issues, retest with a non-critical game.
> Steps: [Enable Nintendo Parental Controls](#enable-nintendo-parental-controls) · [Synchronize the Switch Clock](#synchronize-the-switch-clock).

Open **Support & recovery → Troubleshooting & FAQ** in Parent Zone (use `ZL/ZR` or Left/Right to flip pages, `A/B` to close; touch supported). It remains readable even when the backend is unavailable, emergency disable is active, or Support is in read-only mode.

| Item to check | What to do |
| --- | --- |
| Nintendo Parental Controls | Close help and press `Y` to refresh. If off, enable it via System Settings → Parental Controls → Parental Controls Settings → If You Do Not Have a Smart Device → Next → Next (or follow prompts if linked to the phone app). |
| Date, time, and time zone | Verify settings in System Settings. Sync online via DBI (Tools → NTP Time Sync) or QuickNTP, then refresh and retest with a non-critical game. |
| Actual expiry restrictions | Rule out Nintendo temporary unlock (counting pauses while unlocked; brief sleep restores limits), then retest game blocking. |
| Environment and overlay | Check model, HOS, Atmosphère, and Software info; re-detect controls after system updates. Test opening PlayWise in Ultrahand / Tesla before setting strict limits. |

The four help pages also cover invalid/used/date-mismatched codes, bedtime and eye-care restrictions, backend loading, protection and recovery transactions, and diagnostic exports. Optional clock sync needs network access; offline code generation and redemption remain offline.

![In-app controls and clock checks](../images/usage-en/support/support-guide-1-light.png)

<details>
<summary>In-app FAQ pages</summary>

![0 minutes but games open](../images/usage-en/support/support-guide-2-light.png)
![Grant failures and blocked app](../images/usage-en/support/support-guide-3-light.png)
![Backend and environment troubleshooting](../images/usage-en/support/support-guide-4-light.png)

</details>


Parent Zone "Support & Recovery" displays active issues and recommended remedies; emergency disable halts new playtime and schedule writes, but permits viewing status, exporting diagnostics, and restoring backups. After firmware updates, if "System environment changed" appears, follow on-screen instructions to re-detect and resume takeover; successful takeover preserves your PIN, secrets, and rules. When "Syncing" appears, wait for completion before refreshing to verify.

<details>
<summary>View Healthy, Fault, and Event Details Previews</summary>

![Support and recovery healthy state preview](../images/usage-en/support/support-healthy-dark.png)
![Support and recovery fault state preview](../images/usage-en/support/support-failed-light.png)
![Support events and fault details preview](../images/usage-en/support/support-event-details-light.png)
![System environment changed or protection error page preview](../images/usage-en/support/error-page-light.png)

</details>

When reporting issues, export diagnostics from this page. **Start your troubleshooting record with whether system Parental Controls is enabled or temporarily unlocked, and whether the clock has been synchronized (method, success, and results after refreshing and retrying); mark anything you cannot confirm as unknown.** Then note reproduction steps, firmware and Atmosphère versions, PlayWise version and error codes, and submit to [Project Issues (GitHub)](https://github.com/selfuppen/NX-PlayWise/issues) or [Gitee Issues](https://gitee.com/selfuppen/nx-playwise/issues) with diagnostics attached. Never publish `credentials.json`, `auth.json`, full ledgers, real grant codes, or parental export files.

## Upgrades

### In-Place Data-Preserving Upgrades & Live Hot-Reload

Standard installation packages overwrite only program binaries and default templates, never overwriting PINs, secrets, rules, ledgers, logs, or pre-installation backup states stored under `switch/playwise/`. Before upgrading, backing up SD card data is still recommended; always merge both `atmosphere` and `switch` folders from the new package completely rather than copying individual binaries.

> [!WARNING]
> **Never delete existing PlayWise directories on the SD card while the Switch is powered on!**
> The standard backend (Title ID `4200000000BD2300`) may still be running and accessing data. Merge and overwrite files; do not delete them first or remove an active SD card. Power off completely before uninstalling or wiping data. If a fatal error occurs or recovery is uncertain, preserve diagnostics and stop updating until the situation has been checked.

### Manual Hot-Update Steps

Use a standard package with a running backend that supports safe handover. The console must be unrestricted and able to open the NRO. Wait for pending requests and recovery to finish, and allow enough time before quota, bedtime or eye-care restrictions could activate. The Overlay is not a hot-update entry; handle restrictions through existing parent authorization first.

1. **Prepare the complete standard package.** Extract `playwise-<version>.zip`. If you downloaded `playwise-complete-<version>.zip`, first extract the standard ZIP inside it, then unpack that ZIP. Keep all files from the same build.
2. **Close the frontends.** Exit the PlayWise NRO and Overlay while keeping the console and existing backend running. Do not manually stop the backend or change boot flags.
3. **Merge onto the SD root.** Transfer both `atmosphere` and `switch` through DBI/MTP, FTP or USB, merging and overwriting. Wait for all transfers to finish and exit the transfer tool. The package includes these program and identity files:

   | SD-relative path | Purpose |
   | --- | --- |
   | `switch/playwise/pctc.nro` | Console app |
   | `switch/.overlays/playwise.ovl` | In-game Overlay |
   | `atmosphere/contents/4200000000BD2300/exefs.nsp` | Standard backend |
   | `switch/playwise/build.json` | Installed build information |
   | `switch/playwise/package-artifacts.json` | Three-component size/SHA-256 checks |

   Also copy the package's `atmosphere/contents/4200000000BD2300/flags/boot2.flag` and default templates. Copy both full directories rather than individual files from this table.
4. **Reopen the app and authenticate.** Launch PlayWise again from Homebrew Menu, enter the Parent Zone and verify the PlayWise parent PIN. An NRO already open during transfer keeps its old executable; refreshing its page does not load the new app. A different build offers a loading confirmation after parent authentication.
5. **Open the manual entry.** If you dismissed the automatic prompt, use `L/R` to select **Support & Recovery**, open the sixth card **Version & Updates** with `A` or touch, press `R` for **Version & QR**, then select **A Load new version** when the status is pending. Confirm the handover dialog; `B` cancels. Read-only support access cannot start an update.
6. **Wait for completion.** The app verifies the installed components first, then asks the old backend to stop accepting requests, finish current work and exit voluntarily. It starts the new backend, checks its identity and reconnects. Keep the app open; do not repeat confirmation or continue transferring files. Handover, exit and startup have respective deadlines of 10, 10 and 30 seconds; follow the displayed result if a stage fails.
7. **Check the result.** Reopen **Support & Recovery → Version & Updates** (`Version & QR` tab). The status should be loaded, and the build ID beside the app version should match the current backend ID. If prompted about an environment change, re-detect and confirm control, wait for synchronization and refresh with `Y`. Finally reopen the Overlay and check rules and status.

Successful handover requires no console reboot. Reopening the app, restarting the backend and rebooting the console are separate operations.

### Version and Build Information After Updating

| Field | Source and expected behavior |
| --- | --- |
| App version | Compiled into the running NRO. Reopen the app after copying; hot-update does not automatically increment the version. |
| App build ID (`release_id`) | Embedded in the NRO manifest; includes the version, source commit and source/toolchain fingerprint. |
| Current backend | The reliably identified running backend build ID. It can remain old after copying until handover succeeds, then should match the app. |
| Loading status | Different IDs with valid installed components allow pending load; matching IDs show loaded. File transfer alone does not update the running backend. |

Changed source rebuilt under the same version can have a different build ID. Reinstalling a package with the same identity normally does not offer another load. Maintainers update `common/version.h` and `common/version.mk` together when releasing a version; hot-update does not modify them. Do not edit `build.json`, forge IDs or delete backend files to force a reload. Same-build capture restart is a separate bounded maintainer workflow in the [Unattended Update and Testing Guide (Chinese)](../开发/真机与专题/无人值守更新与测试指南.md).

### Missing Load Button or Failed Update

- **Loaded but unchanged version:** Compare complete build IDs. Different builds can share a version. Exit and reopen the NRO, then confirm app/backend IDs match.
- **Incomplete installation:** Re-copy the same complete standard package. Do not mix components from different builds.
- **Operation or recovery unfinished:** Wait for the original operation; do not resubmit business requests with unknown outcomes.
- **Unavailable or recovery required:** Save the details and follow the displayed recovery instructions. If startup still fails after the boot flag is confirmed restored, reboot when instructed. Flag recovery failure, unknown conflicts or fatal errors require preserving the scene first; do not manually delete journals, backups or handover files. PlayWise does not forcibly terminate the old backend or reboot automatically.

### Powered-Off Card Reader Upgrade and Windows Installer

For a card reader, fully power off Switch before removing the SD card. Merge both directories on your computer, safely eject, reinstall the card and power on. Follow any re-detection prompts. Removing the card is not part of the reboot-free workflow.

On Windows, DBI/MTP data-preserving scripts can be previewed before applying:

```powershell
.\tools\install\install_package_via_dbi_mtp.ps1 -SourceFolder .\build\packages
.\tools\install\install_package_via_dbi_mtp.ps1 -SourceFolder .\build\packages -Apply
```

Do not use `-Clean`, `-Full`, or `-CleanAll` flags during standard upgrades. FTP full-clean and Device Lab installations alter existing data and control environments and are reserved strictly for developers following the [Testing Guide](../开发/TESTING_GUIDE.md). Standard users should install only standard release packages and never run both background daemons simultaneously.

## Frequently Asked Questions (FAQ)

> [!IMPORTANT]
> **If an error occurs, first check whether Nintendo system Parental Controls is enabled and the Switch clock has been synchronized.** See [Support & Recovery](#support--recovery) for checks, clock sync methods and troubleshooting record requirements. Refresh status and retry after checking; if the issue persists, record check results and error codes, and export diagnostics.
> Steps: [Enable Nintendo Parental Controls](#enable-nintendo-parental-controls) · [Synchronize the Switch Clock](#synchronize-the-switch-clock).

- **Which HOS and Atmosphère versions are compatible? Will PlayWise work below `21.0.0` or after a firmware update?**: The hard minimum requirement is **official HOS `21.0.0+`** with a matching **Atmosphère `1.10.0+`** release. Core PCTL timer reads and writes require the HOS `21.0.0+` `0x44`-byte layout, so consoles below `21.0.0` fail boot preflight and stay in read-only protection mode; Atmosphère below `1.10.0` cannot boot HOS `21.0.0+` and lacks the `pm:shell` process lookup used by hot reload and in-app updates. The tested reference environment is **Switch OLED + HOS `22.5.0` + Atmosphère `1.11.2`**, and other versions meeting the minimum requirements (including newer releases such as `23.0.1` / `1.12.1`) also work—differing versions only display a compatibility note. After updating HOS or Atmosphère, if "System environment changed" appears, follow the prompts in **Support & Recovery** to re-detect and resume takeover; your PIN, secrets, and rules are preserved. See [Prerequisites & Clean Installation](#prerequisites--clean-installation) and the [minimum HOS and Atmosphère version dependency analysis (Chinese)](../调研/系统与大气层最低版本依赖调研.md).
- **Will PlayWise stop working if I boot into Stock OFW instead of Atmosphère emuMMC?**: Yes. PlayWise enforces limits through Nintendo's native Parental Controls while relying on Atmosphère to load its background service. Even on a Switch that already has Atmosphère installed, whenever you boot into pure official firmware (Stock / OFW without Atmosphère), PlayWise's automatic rules, 8-digit offline grant code redemption, and in-game overlay will not run. Hard firmware requirements are **official HOS `21.0.0+`** with a matching **Atmosphère `1.10.0+`** release (and official Nintendo Parental Controls must be enabled on the booted system; sysMMC and emuMMC maintain separate system environments and Parental Controls settings). We recommend disabling the boot-time OS selection menu (e.g., configuring Hekate autoboot) and defaulting directly into Atmosphère emuMMC to prevent booting back into pure Stock OFW.
- **What overlay manager (Tesla / Ultrahand) versions are compatible?**: Manual overlay use (viewing status, redeeming grant codes, and parent quick unlocks) works with standard **Tesla-Menu** and **Ultrahand** (with `nx-ovlloader`). For the experimental **Play restriction reminders** upper-left **brief notices**, **original Tesla-Menu is not compatible**; **Ultrahand `v2.3.0+`** is required (below `v2.1.0` is unsupported, `v2.1.0–v2.2.x` is incomplete), and **Ultrahand `2.5.3` + `nx-ovlloader 2.0.2`** is tested and recommended. See [Overlay manager compatibility and version requirements](#overlay-manager-compatibility-and-version-requirements).
- **What if other playtime-control software was installed earlier, or the Nintendo Parental Controls smartphone app is linked?**: PlayWise writes directly to system PCTL settings and does not automatically disable other time-control tools. Running another resident time-control sysmodule—or continuing to push limits from the official smartphone app online—causes settings to overwrite each other, makes remaining time jump, blocks takeover (`313` / `pctl_layout_mismatch`), or triggers protection mode. Native "same limit every day" (DAILY mode) is rejected at preflight, and native bedtime alarms stack with PlayWise blocked hours. Follow [Existing Time-Control Software and Native Settings](#existing-time-control-software-and-native-settings) to disable other resident tools, switch off DAILY mode or clear native limits, and stop syncing limits from the smartphone app before enabling PlayWise.
- **Console errors or crashes after reinstalling/updating:** Record the error, preserve existing data and diagnostics, and check whether files were deleted while the Switch was powered on. For incomplete files, merge the same complete standard package via the [upgrade workflow](#upgrades); for a full wipe, power off completely first and follow [Complete Removal and Reinstallation](#complete-removal-and-reinstallation).
- **Status displays "Official Parental Controls: Temporarily Unlocked" after reboot/setup**: This is standard Nintendo native Parental Controls (PCTL) behavior. Whenever the official PIN is verified in system settings, parental rules are adjusted, or initial setup completes, the OS enters a temporary unlock state (play timers pause and games are not blocked). **A second reboot is NOT required.** Official Nintendo design specifies that entering sleep mode clears the temporary unlock: simply **press the Switch Power button to put the console into sleep mode (screen off for 3–5 seconds), then press Power again to wake it up**. Parental controls will immediately restore normal supervision and countdown timers.
- **Code displays invalid, date mismatch, or already used**: Verify console local date displayed on Switch, device configuration, and entered numbers. If explicitly reported as already used, have parents generate a fresh code; failed attempts or cancelled previews do not consume codes.
- **Playtime limit still reflects old numbers**: Wait for background synchronization to finish, then press `Y` to refresh. Status older than 120 seconds or missing readings shows as unconfirmed until refreshed.
- **Set daily limit shows "Limit Reached" and 0 min remaining, but games still launch**: Verify that Nintendo official Parental Controls is enabled and not temporarily unlocked. Next, sync your Switch clock online using DBI (**Tools → NTP Time Sync**) or [QuickNTP](https://github.com/ppkantorski/QuickNTP), refresh PlayWise status, and retest with a non-critical game (see [Issue #1](https://github.com/selfuppen/NX-PlayWise/issues/1)). If games still launch, proceed to the next item and export diagnostics under **Support & Recovery**.
- **Official countdown or time restrictions not functioning**: Temporarily pause PlayWise, check whether Nintendo official Parental Controls is enabled, and re-verify on a non-critical game. PlayWise relies on native Parental Controls for timing and enforcement.
- **Parent webpage cannot save configuration**: Open the standalone file in a standard mobile system browser; if the browser restricts local storage, re-import next time. For QR code pairing and desktop installation, use a trusted HTTPS site.
- **LAN Remote Control shows "Files missing", "Waiting for service", or cannot connect**: The LAN companion module and web bundle are now included inside the standard PlayWise package (if updating from `3.5.5` or earlier, manually extract the latest standard package once). Confirm you toggled **LAN access** on and **rebooted the Switch normally** after first enabling it or after a LAN binary update. Verify that your phone/PC and Switch are on the same Wi-Fi network without router AP isolation (switching among the 4 preset ports and rescanning can also resolve port conflicts). Browser PIN sign-in requires a PIN of at least 4 digits and rejects the default `110`. To stop the feature completely, turn **LAN access** off under **Security & Preferences → LAN control** and reboot.

## Documentation & Screenshot Maintenance

The [documentation preview scene catalog](../images/README.md) lists preview scenes and generated paths. `--with-previews`, `--previews`, and `--release` share one sync list and render from current code.

Documentation images fall into two categories (paths relative to repository root):

| Source | Image Paths | Update Method |
| --- | --- | --- |
| Automatically Generated Console and Overlay UI Previews (Chinese / English) | 8 navigation folders under `docs/images/usage/` and `docs/images/usage-en/` (`setup/`, `child/`, `today/`, `plan/`, `grant/`, `settings/`, `support/`, `overlay/`), listed in `tools/build/sync_doc_previews.py` | Run `python tools/package_remote.py --with-previews --preview-scope docs` to re-render, sync, and prune stale files. |
| Manually Captured Web Screenshots | `docs/images/web/` (`offline-code-generator.png`, `lan-dashboard.png`, `lan-schedule.png`, `lan-rules.png`) | Re-capture against local demo servers; never include real secrets or household data. |
| Manually Captured Hardware Photo & Diagram | `docs/images/device/ultrahand-entry.jpg`, `docs/images/diagrams/pin-joystick-layout.svg` | Maintain separately when hardware menus or key mappings change. |

Run `python tools/package_remote.py` for standard routine builds, or `python tools/package_remote.py --release` for full release gating. See [Testing Guide](../开发/TESTING_GUIDE.md) for details.

See also [Development Environment Guide](../开发/DEVELOPMENT_ENVIRONMENT_GUIDE.md), [Development Guide](../开发/DEVELOPER_GUIDE.md), [Protocol Specification](../设计/PROTOCOL.md), and [PCTL Integration Architecture](../设计/PCTL_ARCHITECTURE.md).

## In-app online updates

After manually installing a version with online-update support, open **Parent area → Support and recovery → Version & Updates** to check/install updates directly (`Y` to check for updates, `L/R` to switch between **Updates** and **Version & QR**). You can toggle "Check on startup" (enabled by default) or switch the segmented **Release track** between **Stable only** and **Include Beta**. Startup checks are asynchronous and optional; installation always requires the parent's PIN and hold confirmation. Equal and older versions are not installed. Download sources route automatically (Gitee first, GitHub fallback); the page shows the resolved source and package size, and downloads/installs never start automatically. Install the new updater in full once to migrate from the old store source.

The app checks the complete package, independently backs up settings and old program files, and installs only program assets. Existing settings, PIN, pairing keys, usage and ledgers remain intact. Checking and downloading can be canceled with `B`; non-cancelable stages (settings backup, file install, rollback recovery) display a centered locked progress modal with live file counts and block input until finished—keep the app open and do not press HOME or power off. Exit and reopen the app after file installation (`A Exit & reopen app`, no Switch reboot needed), then hot-reload the new backend and complete any safety recheck. An unsupported older package requires manual installation.

When a release requires a full Switch console reboot for all features, or when the update replaces the in-game overlay (`playwise.ovl`), the update status banner ("Switch reboot needed" or "Reload overlay / reboot"), summary box, workflow heading, and completion dialog highlight an amber prompt. Finish hot-reloading the background service with rules and allowance preserved, then hold POWER → Power Options → Restart (or exit and reopen the overlay with `B` when only the overlay changed).

<details>
<summary>View online update, release notes, backups, and reboot prompt previews</summary>

![Online update main page preview](../images/usage-en/support/settings-online-update-light.png)
![Full release notes preview](../images/usage-en/support/settings-online-update-notes-light.png)
![Pre-update backups management preview](../images/usage-en/support/settings-update-backups-dark.png)
![Online update preview for a release requiring reboot](../images/usage-en/support/settings-online-update-reboot-light.png)
![Post-update completion dialog with reboot guidance](../images/usage-en/support/settings-upgrade-flow-done-reboot-dark.png)

</details>

Pre-update backups reuse selective restoration. Restoring pairing information rotates its key and requires pairing the phone again; restoration does not refund usage. If a backup receipt is unknown, wait for the original receipt rather than submitting again. Preserve the update directory after interrupted installation and follow Support and recovery. Restored files and a restored running process are separate outcomes. [Implementation and recovery contract (Chinese)](../设计/在线更新.md).

Press `X` or tap release notes to read the complete bounded description; use `ZL/ZR` or footer controls to page and `B` to return. Pre-update backups show verification, date and source, with `ZL/ZR` and touch paging and deletion controls.

When an eligible newer version is found, a quiet Update hint appears in the upper-right status card. Tap it to open update details; children must pass the existing parent PIN first. Offline checks and failures show no update hint. Pending work and unsaved edits keep their current page.

<a id="automatic-reason-notices-experimental"></a>

### Play restriction reminders (experimental)

When daily time runs out, blocked play hours (bedtime or school hours) begin, an eye-rest break is due, or TV mode rules prevent play, PlayWise can explain the reason automatically. This feature is experimental and **off by default**; hardware testing uses **Ultrahand 2.5.3 + nx-ovlloader 2.0.2** (overlay manager installed separately; see [hardware test record](../开发/验收记录/2026-11/自动化与交互/3.1.8-beta.1简要提示未显示排查与合批复测-20261114.md)).

When a new restriction starts, PlayWise triggers an automatic reminder; during ongoing eye-rest, bedtime, or school-hour restrictions, brief remaining-time reminders repeat at most once per minute. There are two formats:

- **Detailed view**: when the PlayWise overlay is already loaded and hidden, it opens the child home page, refreshes status, and shows the restriction and available actions. It works without Ultrahand notifications, stays clear of other overlays, and never interrupts PIN entry, code entry, or parent actions.
- **Brief notice**: if the overlay is unavailable, has not picked up the request within about two seconds, or has not drawn the details within about two seconds of pickup, PlayWise sends a compatible Ultrahand brief notice showing the reason, remaining time at that moment, and how to open details.

Brief notices use child-friendly lines such as “Play time is up today”, “Time for bed”, “Let your eyes rest”, or “Please connect a TV”. Displayed times are a snapshot from when the notice was sent; open PlayWise and refresh to see live countdowns or other active limits.

The shortcut hint in a brief notice comes from PlayWise's saved overlay config (e.g., `L+DDOWN` shows “L + Down Info”), or defaults to opening PlayWise from the overlay manager. An automatically opened details view stays open until you press `B` to hide it; rest and bedtime countdowns update locally and recheck status once when time expires. Brief notices request about 10 seconds of display time (actual duration is controlled by the overlay manager). See the [notification contract (Chinese)](../设计/自动原因通知.md) for technical details.

#### Overlay manager compatibility and version requirements

**Original Tesla (Tesla-Menu + nx-ovlloader) compatibility:**

- **Manual overlay use**: works normally. Opening `playwise.ovl` manually to check status, redeem offline codes, or unlock with the parent PIN is unaffected.
- **Automatic detailed view**: does not depend on Ultrahand's notification settings in code. As long as `playwise.ovl` is already loaded and **hidden with your overlay combo** (not exited with `B` back to the menu, and not paused by `HOME` / `POWER`), the backend can open it directly. However, this path has **not been hardware-verified on original Tesla-Menu**.
- **Upper-left brief notices (fallback notices, per-minute eye-rest/bedtime countdown repeats, and Test brief notice)**: **not compatible**. Original Tesla-Menu has no external `.notify` receiver and no `[ultrahand] notifications` entry in `sdmc:/config/ultrahand/config.ini`. The settings page reports “Notice setting: unknown”, and PlayWise skips publishing `.notify` files when that toggle is not `true`—so neither the PlayWise resident brief-notice renderer nor **2 Test brief notice** will fire, and shortcut hints fall back to the generic open-PlayWise prompt.

**Ultrahand version requirements** (based on [Ultrahand-Overlay Releases](https://github.com/ppkantorski/Ultrahand-Overlay/releases) checked on 2026-11-24 and the `title`, `text`, `font_size`, `duration`, `show_time`, and `priority` JSON fields emitted by PlayWise):

| Ultrahand version | Brief-notice compatibility | Notes |
| --- | --- | --- |
| Below `v2.1.0` | **Unsupported** | Predates `/config/ultrahand/notifications/*.notify` external notifications. |
| `v2.1.0` – `v2.2.x` | **Incomplete** | Early builds only handled `text`, `font_size`, and `priority`, lacking `title`, `duration`, `show_time`, 4-line titled layout, and `MINUS`/touch dismissal (builds before `v2.1.7` also had transparent hidden-text rendering issues). |
| `v2.3.0` and later | **Meets protocol baseline** | Introduces the full API Notifications JSON fields (`title`, `duration`, `show_time`, `priority`, `font_size`), 4-line titled layout, the Notifications menu, and `MINUS`/touch dismissal; `v2.5.2` fixes notification alignment/translation issues. |
| `v2.5.3` + `nx-ovlloader 2.0.2` | **Tested & recommended** | Currently the only hardware-verified and source-audited combination. Newer releases should remain compatible as long as the INI and `.notify` contract is unchanged, though they have not been separately hardware-verified. |

> [!TIP]
> When enabling **Show restriction reasons automatically**, PlayWise inspects your Ultrahand version and `nx-ovlloader` setup, and when compatible (`Ultrahand v2.3.0+`) attempts to switch an existing `[ultrahand] notifications` key from `false` to `true` (also rechecked on subsequent boots, along with `playwise.flag` per-app mute detection). Reopen Ultrahand once afterward so it reloads the setting—no console reboot is required.

#### Hint previews and setup

These UI previews are rendered from current code to show the setup layout and notice placement:

| Optional entry in setup | Enabled reminder page (light) |
| --- | --- |
| ![Play restriction reminders selected in setup step two](../images/usage-en/setup/setup-notifications-light.png) | ![Play restriction reminders page with automatic reminders enabled](../images/usage-en/settings/settings-notifications-ready-light.png) |

1. **Open the page**: select **Play restriction reminders** in setup step two, or **Security & Preferences → Play restriction reminders**. Press `B` anytime to go back.
2. **Enable automatic reminders**: toggle **Show restriction reasons automatically** with `A` or touch. Enabling also turns on Ultrahand's global notification setting (which allows notices from other apps). If only the notification setup is not ready, your PlayWise toggle still saves and the page shows what to check.
3. **Check reminder setup**: select **1 Check reminder setup** to inspect notification config, shortcut, overlay file, and automatic-detail readiness.
4. **Test brief notice**: with notifications enabled, select **2 Test brief notice** to send “PlayWise · Test notice / This is a test notice / Play time rules are unchanged” and check the upper-left corner of the screen. If you do not see it, reopen the overlay manager once and wait 10 seconds before retrying—no console reboot is needed. Any unready item or failed test can be skipped.

Use **Switch example** (`L` / `R` or tap) to preview both reminder styles and their guides. Both **1 Check reminder setup** and **2 Test brief notice** can be run independently, even while automatic reminders are off.

| State | Meaning and next step |
| --- | --- |
| Notice setting: on | Notifications are enabled. If brief notices do not appear, reopen Ultrahand once so it reloads its config—no reboot needed. “API notifications enabled.” is Ultrahand's own global toggle message. |
| Notice setting: off | Turn **Show restriction reasons automatically** off and on to retry; if it stays off, check Ultrahand and your SD card. |
| Notice setting: unknown | Ultrahand's config is missing or unrecognized. Install a compatible overlay manager separately; core parental controls still work normally. |

| Automatic reminders off | Notice setting unknown |
| --- | --- |
| ![Page example with automatic restriction reasons disabled](../images/usage-en/settings/settings-notifications-off-light.png) | ![Unknown manager notice setting with a generic manual detail entry](../images/usage-en/settings/settings-notifications-unknown-light.png) |

| Test sent: check the upper-left corner | Test failed: read the reason or return to setup |
| --- | --- |
| ![Test-sent action result preview](../images/usage-en/settings/settings-notifications-test-sent-light.png) | ![Failed test-notice example in dark settings](../images/usage-en/settings/settings-notifications-test-failed-dark.png) |

| Upper-left brief notice (dark settings) |
| --- |
| ![Upper-left brief-notice example in dark settings](../images/usage-en/settings/settings-notifications-short-dark.png) |

**Make automatic details ready (with optional boot preload)**:
- **Manual method**: while unrestricted, open PlayWise once and confirm status refreshes, then use your overlay loader's hide shortcut to keep it loaded in the background.
- **Optional boot preload (Ultrahand `v2.3.0+` only)**: once **Show restriction reasons automatically** is enabled, press `X` (or tap the pill on the Detailed view card) in **Play restriction reminders** to enable boot preload. PlayWise maintains a marked managed block under `[on-boot]` in `sdmc:/switch/.packages/boot_package.ini` so `playwise.ovl` starts silently hidden on future boots and pops up automatically on restrictions without manual priming; turning it off removes only PlayWise's managed block while preserving all other entries.
- **Single-slot tradeoff & daily navigation**: because `nx-ovlloader` hosts one overlay at a time, pressing your overlay combo while PlayWise is preloaded opens PlayWise directly; pressing `B` at a manually opened root exits PlayWise and hands the slot back to Ultrahand/Tesla (on Ultrahand 2.5.3 this returns cleanly to HOME so the next combo press opens the full Ultrahand overlay list), while pressing your overlay combo hides PlayWise and keeps it resident. Pressing `B` on an automatically opened restriction detail hides and keeps it resident. Pressing `HOME` (3 s) or sleeping/waking with `POWER` (8 s post-wake) briefly pauses automatic popups and resumes automatically once the cooldown elapses—no manual reopen needed.

| Eye rest after automatic opening | Bedtime end on the child home page |
| --- | --- |
| ![Eye-rest preview on the child home page](../images/usage-en/overlay/overlay-auto-detail-eye.png) | ![Bedtime end time and time remaining on the child home page](../images/usage-en/overlay/overlay-bedtime.png) |

Disabling **Show restriction reasons automatically** turns off PlayWise reminders only and leaves Ultrahand's global notification setting unchanged. Restoring a preference backup likewise restores PlayWise settings only.
