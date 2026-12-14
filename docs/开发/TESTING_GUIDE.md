[Documentation Index](../README_en.md) · [Development Index (Chinese)](README.md) · [Reusable Test Procedure (Chinese)](测试操作手册.md)

<div align="center">

  [English](TESTING_GUIDE.md) | [简体中文](测试指南.md)

</div>

# Testing Guide

This guide covers PlayWise's core testing gates, authoritative container builds, Eden emulator workflow, Device Lab isolation, and qualification criteria. For the complete per-feature Host/UI regression breakdown and hardware UI checklist (Chinese), see [Feature Regression Details](测试与模拟器/功能回归明细.md) and [Hardware UI Acceptance Checklist](真机与专题/UI实机验收清单.md).

> Maintenance rule: keep core workflows and gates at the top; place per-feature regression details under `## Feature & Visual Regression Notes` (and in the Chinese [Feature Regression Details](测试与模拟器/功能回归明细.md)) rather than stacking loose paragraphs before the first section.

## When to run tests

Use the [change and retest matrix](测试与模拟器/分层测试策略.md#什么时候运行什么测试) to select one gate for a batch of related changes. Combine the required checks across affected areas. The commands below are alternatives for different stages.

| Trigger | Scope |
| --- | --- |
| Review or prose-only change | Inspect existing evidence. Run `python tests/devkit/test_docs_integrity.py` after documentation changes and verify examples against the CLI. Treat executable assets and baselines according to their use. |
| Reproduction and editing | Run the smallest deterministic success and failure cases. Use `python tools/verify.py quick` when a full Python pass will help during development. |
| Handoff or merge | Preview `python tools/verify.py plan --base <starting-commit>` and apply the same base to `daily` for committed work. The default scope includes local changes. Review actual behavior against path selection. The devkitPro gate already runs Python, C and UI tests. |
| LAN integration | Select Chrome suites by risk. Use `python tools/verify.py feature lan` for the complete add-on and browser batch. Check platform-specific omissions in the child reports. |
| Push or PR | Review Host CI and the conditional golden-image job on the relevant revision. Complete any applicable local artifact checks. |
| Frozen release candidate | Review `plan --profile release` against the previous release. Run a single clean release build, the applicable browser suites, Eden `main` and affected extensions. Reuse verified artifacts when the release process has already built the candidate. Schedule physical checks for hardware risks and satisfy the candidate qualification contract. |
| Failure or follow-up | Stop dependent actions. Resume at the earliest affected layer and retain original results. Recheck reports offline. A focused emulator or hardware investigation may run earlier with a defined scope and the required authorization. |

Compare actual inputs, artifact hashes, environment, test versions and assertions before citing a prior result. Inspect `gate_complete`, `status`, workspace drift and child skips together. A successful command can still have platform gaps. Keep partial runs and independent follow-ups identifiable. See the [execution procedure](测试操作手册.md#平台缺项与失败续测).

## Batch execution and evidence

Select regression coverage for the change and use the [test procedure](测试操作手册.md) (Chinese) for execution and recovery. Keep stage progress, scheduling and pending confirmations in the relevant task documents. A failed prerequisite stops dependent deployment or commit commands. Read persisted JSON back and repeat offline verification before sealing; schema keys and types must follow the relevant contract.

Keep human statements in separate records bound to the gallery, image and machine-index hashes. Do not ask again for unchanged, already-confirmed frames or infer visible effects from machine state. Preserve successful business records when restoring test policy, while retaining failure rollback semantics. Host, Eden, hardware capability, candidate-specific observations and full qualification remain separate scopes.

## Local Regression

```bash
python tools/test.py
```

Review `SKIP` and `DEFERRED` entries even when the runner prints `PASS: local tests`. The following checks cover the local regression scope.

- Token v1/v2, 8-character codes, calendar dates, signatures, replay prevention, nonce submission ordering, and cooldown periods;
- Request/result schemas, atomic request queue, IPC deduplication, and stuck request recovery;
- First-time setup pre-flight check, installation snapshot, 5-second grace period, compatibility states, and recovery priorities;
- Standard PCTL transactions, failure injection, rollback, and result/ledger failure handling;
- Scheduled date quota 1/366-day boundaries, cross-week/month/year rules, priority hierarchy, and 7-day forecast; daily autonomous grace buffer disable/unlimited rejection, one-time claiming, day transitions, 1440-minute truncation, and PCTL/state/activity/result failure rollbacks;
- Family activity log capped at 200 entries, clear-history failure rollbacks, and offline code nonce preservation upon activity write failures; daily summary reliable balance, 7/30-day unique date aggregation, missing-date non-interpolation, future/duplicate/out-of-order records, and clock-rollback tolerance;
- Standalone read-only statistics adapter fixed to unavailable prior to evidence gate clearance, strictly scoped to local console without synthetic game entries;
- Enforce deduplication, `applied_pending_confirmation`, 30-second confirmation/rollback window, exact settings read-back submission when played time exceeds recovered weekly quota with 1455 already restored to false, UI/diagnostic retention of 306 error real runtime snapshots, and separation between active recovery and boot legacy transactions;
- PIN, rules, and setup template idempotent initialization, data retention across direct overwrite upgrades, and diagnostic sanitization;
- Standard hot-reload identity verification, journal phases with `.tmp` atomic recovery, empty flag staging/restoration, unknown backup/conflicting journal error handling, and static lifecycle contract forbidding process termination and dual-daemon concurrency;
- Isolation of contracts across standard package, complete package, and Device Lab, `package-artifacts.json` component sizes and SHA-256 hashes, and package helper failure branches;
- `version.h` and `version.mk` consistency, PWA official links, and external link security attributes;
- Single-file offline page consistency with modular source, inline CSP, zero runtime network dependencies, Web Crypto/built-in HMAC test vectors, and graceful degradation without persistent storage.
- Build-timing tool `stage_timer` record read/write, report formatting, and CLI pass-through (previously an orphan test wired into no entry point).
- Device Lab evidence round-trip `device_lab_roundtrip` (idempotent pull, SHA-256 verification, immutable-evidence tamper guard), machine assertions `assert_device_evidence` (no `start_timer` in `pctl_debug.jsonl`, 8-field/dedup `ipc-client.log`, log redaction, single nonce consumption), and manual-observation capture `capture_device_observations` (produces a gate-acceptable bedtime report, rejects invalid input, adds an eye-care advisory schema).
- Self-drive advisory assertions `assert_selfdrive_evidence`, the sys-botbase client wire protocol `sys_botbase_client`, and the input-smoke orchestration `input_smoke_harness` (all driven by an in-process fake server / fixtures, never a real device).

Tests must use fixed timestamps, deterministic fixtures, and host mock adapters without depending on real Switch system services.

## Continuous Integration Gate

`.github/workflows/ci.yml` runs `make test` on `ubuntu-latest` for push and pull requests: `test-host` builds and runs the C host suites plus `ui_preview --check-primitives` entirely with gcc/g++ (no devkitPro), and `test-python` runs every `tools/test.py` regression. A UI golden-image job runs `make ui-previews` (with a pinned preview display version `PTC_UI_PREVIEW_VERSION`) and compares decoded pixels against committed previews via `python3 tools/build/sync_doc_previews.py --check` when UI or preview inputs change, on manual dispatch, or when the comparison base is unavailable. The default golden check covers Chinese documentation images. Use the `docs` scope for bilingual updates. CI has no devkitPro container, so the authoritative gates for the NRO, Overlay, sysmodule, standard package, complete package, and Device Lab package must still run locally through `python tools/package_remote.py`.

## Authoritative Container Verification

Before handing off a batch affecting C, C++, Makefiles, NRO, Overlay, sysmodule or packaging, run this gate once, directly or through the scheduler.

```bash
python tools/package_remote.py
```

The default SSH session runs C Host, UI and Python regressions, incrementally builds the three production components, and verifies the standard Zip and Eden NRO. Use `--with-complete` for the complete delivery package and `--with-net-companion` for the separate LAN add-on. The package gate already runs the Python suite.

Distribution gate assertions:

- Complete delivery builds produce the current standard package, complete delivery package, and standalone `playwise-offline.html` in `build/packages/`. The standalone release asset is written after verification and matches the member of the same name inside the complete package byte for byte.
- Standard install Zip contains only standard distribution sysmodule, NRO, Overlay, `boot2.flag`, `build.json`, `package-artifacts.json`, immutable `defaults/*.json`, and empty runtime directories. It must not contain the six mutable root seeds, installers, or the offline web page; the manifest must match exact sizes and SHA-256 hashes of the three runtime binaries;
- Device Lab Zip retains the `atmosphere/contents/4200000000BD23F0/flags/` directory entry without including `boot2.flag`; first-time long-press toggle must atomically create the Lab flag even if the directory does not initially exist. When simulating an interrupted state with `standard_disabled` journal, standard flag staged, and Lab flag not yet created, Lab NRO does not connect to `pwtl:u` and displays recovery, while standard NRO does not connect to `pctc:u` when its flag is missing; neither may black-screen;
- Complete delivery Zip contains only the byte-identical standard package and `playwise-offline.html`, rejecting missing, duplicate, extra, path-traversal, or inconsistent entries;
- `build.json` in the Zip matches the externally generated release manifest byte-for-byte with profile `release`;
- All three binaries embed the same manifest; NRO and Overlay display the current build version; NRO embeds repository and PWA links;
- No LAB handlers, non-standard protocol requests, runtime control modes, `capabilities.json`, or placeholder secrets;
- Never seed `credentials.json`; first boot must generate a unique random secret; missing runtime files are created atomically from `defaults/`; existing files are never overwritten even if invalid;
- Merging the new package over an existing installation or using `tools/install/install_package_to_sd.ps1` / DBI MTP `tools/install/install_package_via_dbi_mtp.ps1` replaces binaries and manifest while preserving credentials, PIN, rules, state, ledger, logs, and backups byte-for-byte; installer scripts are not included in the runtime Zip. DBI MTP script rejects NSP/XCI installation paths and verifies SHA-256 read-backs via MTP;
- The Switch state adapter must first query `1455 restricted_now` via `pctl`; only when unavailable may it fall back to a short-lived `pctl:s` session reading private settings. It must never treat unknown as `false` due to primary query failure, nor skip runtime confirmation and rollback after direct writes.

Manual SSH, `docker exec`, or copying files manually must not replace this entry point.

## Standard In-Place Overwrite and Hot Reload

Host C/UI/package tests cover: matching and non-matching `release_id`, target profile/PID/boot ID mismatches, parent confirmation consumed only once, non-pending states without hidden buttons, no triggering buttons in child mode, pending states blocking other configuration changes, active recovery blocking reload, handover timeouts, source PID not exiting, flag/backup conflicts, journal phase recovery, missing/mismatched components, and at most one retry on missing target. Source code contracts must verify absence of `pmshellTerminateProcess`, proving source PID exit and flag restoration precede target process launch.

Physical console verification on OLED / HOS 22.5.0 / Atmosphère 1.11.2 using package tied to candidate commit hash:

1. Close NRO and Overlay with console powered on; overwrite `atmosphere` and `switch` using DBI/MTP, FTP, or USB.
2. Re-open NRO; verify child area only prompts "Enter Parent Zone to Resolve"; authenticating PIN presents hot-reload confirmation; canceling allows re-entry from "Software Info".
3. Upon confirmation, record old/new PID, release ID, and boot ID; concurrent requests during handover return `QUIESCING`; UI continuously displays phases 1/4 to 4/4 and blocks other settings submissions.
4. Upon completion, verify configuration, PIN, secrets, rules, nonces, balances, history, and recovery data are intact; open Overlay and confirm automatic reconnection to new IPC service.
5. Interrupt NRO at `prepared`, `boot_disabled`, `boot_restored`, and `target_launched` stages; verify empty flag restoration, current background daemon startup, and single PCTL owner invariant.
6. Inject unsupported quiesce, source process failure to exit, target identity mismatch, and target launch failure. The old process must remain active while still present; post-exit failures must preserve empty boot flags, prompt for a full reboot, and never auto-reboot or force-terminate.

Card reader removal/re-insertion requires shutdown and reboot, which is outside hot-reload acceptance. Device Lab remains independently tested per the next section.

## Eden Emulator Testing

Daily baseline testing uses deterministic Host tests, fault injection and the required unified build/artifact checks. Do not launch Eden or run emulator business or stability suites during daily development. Run Eden scenarios before release, bound to the candidate NRO and build identity: one minimum suite plus scenarios affected by the changes, including the corresponding rejection paths. Repeated stability batches are not a default daily or per-release requirement; schedule them only for a defined stability objective. Production build and hardware qualification gates remain mandatory for their applicable changes.

Host unit tests with Eden in their names remain daily tests. The unified build also retains its default Eden NRO compilation and artifact validation; neither action launches the emulator. Record daily emulator scenarios as not executed by policy, and keep incomplete or failed pre-release scenarios separate from artifact build success.

| Coverage | Preferred verification and limits |
| --- | --- |
| Boundaries, errors, rollback, day transitions and clock rollback | Host tests with fixed time, fixtures and fault injection; emulator wall-clock waits do not replace deterministic assertions |
| Three languages, both themes, navigation, focus, touch targets and confirmation/cancellation | Host UI regression and Eden interaction; hardware glyphs, readability and input experience still need hardware acceptance |
| PIN, offline codes, nonce reuse rejection, grace buffers and rule priority | Host success/failure cases plus Eden actions, receipts and persisted state |
| Eye care, bedtime, TV mode and combined restrictions | Simulated triggers, displayed reasons and recovery state machines; no evidence of actual system blocking or release |
| Save, backup/import and reopening the application | Isolated persistence; closing the NRO does not model a continuously running daemon |
| Cross-process `pctc:u` and atomic SD queue moves | Relevant Host tests and hardware paths; Eden uses synchronous in-process calls |
| PCTL private commands, 0x44 layout, 1952 usage and actual enforcement/recovery | Hardware evidence bound to the frozen production candidate |
| Tesla Overlay, daemon startup/hot reload, real sleep and physical docking | Hardware integration and physical actions; editing simulated operation mode is insufficient |

Reuse the verified candidate NRO and manifest. To prepare only the Eden artifact for a focused diagnostic run, use the following command.

```powershell
python -X utf8 tools/package_remote.py --only eden
```

Load `build/eden-test/pctc-eden.nro` in Eden. It runs the real `sysmodule_core` with mock PCTL inside one NRO, using `sdmc:/switch/playwise-eden`. Official setup confirmation and Overlay handshake checks have Eden-only exemptions. Keep production `sdmc:/switch/playwise` data untouched. The lower-level `make eden-test-nro` target is available inside devkitPro for iteration. Final verification of C/NRO/Overlay/package changes still uses the default `python tools/package_remote.py`, retaining standard package and Eden validation; `--only eden`, `--skip-tests` and `--no-eden` cannot replace that gate.

Select scenarios affected by the change, retaining success and corresponding rejection/failure cases:

1. Initial setup, valid/invalid PIN, cancellation and hold confirmation, languages, themes and input feedback.
2. Code preview/redemption/reuse rejection and grace-buffer claims, checking receipts, balances, nonce/eligibility and activity records together.
3. Weekly/holiday/scheduled/today rule priority, simulated eye-care/bedtime/TV restrictions, concurrent reasons and recovery that preserves remaining restrictions.
4. Rule persistence, backup/import and normal close/reopen. Reopening the NRO does not demonstrate daemon or console restart. Keep unsupported fault injection in Host coverage and mark it unexecuted in Eden.

The current direct-usage model continues counting in genuinely unlimited mode even with timer=false, for simulated eye-care/non-TV policies. Its 1440-minute counter ceiling does not install a 1440-minute allowance. BLOCKED and temporary unlock freeze usage; a stopped timer also freezes ordinary limited-mode usage. Day rollover resets simulated use. Without a recoverable same-day baseline, initialization seeds `min(30, minutes since midnight)`; otherwise it uses saved dock usage and reliable same-day eye-care/dock high-water counters, including fractions. Closed-NRO intervals do not accrue use, and unreadable rules/state do not trigger a guessed restore. These are model behaviors, not Horizon timing evidence.

Record artifact build/validation, emulator startup and scenario assertions separately. Bind each run to the loaded NRO SHA-256, matching generated manifest source/release identity, Eden version, isolated data prerequisites, actions, expected results, matching request ID/type receipts and persistence assertions. Keep necessary screenshots for visible effects. Startup logs, `status:ok` and counts of historical receipts do not prove complete scenarios. Eden seeds `build.json` only when missing, so a retained virtual-SD copy alone cannot identify the currently loaded NRO; do not overwrite business data to update identity. Distinguish passed, failed, unexecuted and unmet prerequisites; preserve original evidence and repeat offline verification before sealing. Emulator results do not grant hardware qualification.

The unified builder currently has no Eden scenario driver. Unattended regression requires separate isolated-data preparation, input driving, timeouts/failure limits, JSON assertions, necessary screenshots and bounded cleanup, with the selected scenarios actually executed. Producing the NRO alone is insufficient. The [Chinese Eden guide](测试指南.md#eden-模拟器快速测试) also documents fixed test credentials and detailed controls.

## Device Lab Isolated Qualification

Historical assumption: the existing campaign retains `original_pause_state` and suspension ON/OFF experiment slots. These do not establish a separate suspension switch on the current console. Standard status confirmation requires enabled Nintendo Parental Controls. Do not fabricate legacy field values or claim campaign qualification when hardware cannot establish prerequisites; record continued, suspended, or exited software behavior as observed.

Developers run in the devkitPro environment:

```bash
make device-lab-package
```

Verify:

- Output resides only in `build/device-lab/`, never in `build/packages/`;
- Title ID is `4200000000BD23F0`, IPC service is `pwtl:u`, SD directory is `switch/playwise-device-lab`;
- Manifest profile is `device-lab`;
- NRO features a Chinese 3-step card wizard recommending "Enable Lab Daemon", "Continue Overlay Forensics", "Restore Standard Daemon", or recovery based on boot journal, Lab service, session, and reports; all boot flag toggles require holding ZL+ZR+A; page refreshes during recovery waiting; boot flag toggles use persistent journals, execute idempotently, and avoid overwriting unknown files on conflict; host tests simulate Switch `rename` non-overwrite and journal recovery across existing/clean/corrupted `.tmp` states;
- First launch of NRO without Lab boot flag enabled does not query `pwtl:u`, rendering the home screen immediately; Lab Overlay uses persistent SD queue from boot, preventing blocks if the daemon service has not yet registered;
- Overlay uses a fixed dark Chinese interface offering "Focused Restriction Retest", "Timer Activation A/B (7 Stages)", and "Advanced Full Forensics (6 Stages)"; displays mode, stage progress, next action, countdown timer, auto-verdict, restoration status, and report path. General operations, 2-tier manual observation, and recovery support touch; restriction-writing stages strictly require holding physical controller A for 2 seconds; Simplified Chinese system shared font is enforced even under non-Chinese system locales;
- Zip contains `switch/playwise-device-lab/playwise-device-lab.nro`, `switch/.overlays/playwise-device-lab.ovl`, Lab sysmodule, and device-lab manifest;
- Package does not contain `boot2.flag` by default;
- `make packages` neither builds nor bundles any LAB artifacts.

### Guided Console Forensics

Qualification baseline is Nintendo Switch OLED, HOS 22.5.0, Atmosphère 1.11.2, with Tesla/Ultrahand installed. Configure an active non-empty schedule in Nintendo Parental Controls with at least 10 minutes remaining; prepare two non-critical games that tolerate brief interruptions without unsaved progress:

1. Install Device Lab Zip and launch `playwise-device-lab.nro`. Confirm the home screen shows "Prepare to Enable Lab Daemon" and hold `ZL+ZR+A` for 1 second. NRO checks the source process read-only via `pm:shell`. When seamless handover is possible, it transitions without rebooting; otherwise, it configures boot flags and requests a single reboot. Follow on-screen guidance on conflicts.
2. Open `playwise-device-lab.ovl` from Tesla/Ultrahand. Default selection is "Qualification Campaign". Record the legacy `original_pause_state` experiment field (see the historical assumption note in this section). Free focus, Timer A/B, and Advanced Forensics remain individually selectable. When the campaign starts, Overlay displays 4-step progress, anonymous games A/B, next action, countdown, verdict/recovery status, and report path; pressing `Minus` expands machine values, request IDs, and error codes.
3. Focused mode enters `restriction_effect` directly. Full mode executes `home_stopped`, `home_started`, `game_foreground`, `game_suspended`, `sleep_wake`, sampling each for 75 seconds. If the initial 0x44 buffer is all zeroes, stages 3–5 will warn of insufficient baseline prerequisites.
4. Under a safe game, enter "Observe Time Restriction Effect", verify no unsaved progress, and hold physical controller `A` for 2 seconds (touch only displays safety warnings). Close Overlay and observe within ~15 seconds whether time restriction prompts appear and whether the game continues, pauses/suspends, or exits. The background daemon auto-recovers without requiring Overlay to stay open. Re-open Overlay to record prompt visibility, then record actual game behavior.
5. Only when Overlay displays `exact_restore_proved` is recovery considered proven. If `restore_required` is shown, press `A` immediately to retry; Lab `disable.flag` blocks all subsequent forensic writes.
6. Before manual observations are submitted, only `lab/report-<run-id>.draft.json` is generated. Once final and `exact_restore_proved`, proceed to the next item. The four steps are Timer A/B, Game A with Suspend ON, Game B with Suspend ON, and Game B with Suspend OFF. Verify original Nintendo Parental Controls settings upon completion and retain four accepted reports plus `reports/<campaign-id>.campaign.json`. Closing Overlay or sleeping does not discard progress. Finally restore the standard daemon from NRO.

A/B mode requires an active Nintendo schedule with >=10 minutes remaining. HOME must stay illuminated for >=90 seconds; standby must last >=90 seconds, reopening Overlay immediately upon wake. Execute settings-only targets for restricted, extended, and unlimited in sequence. Reports record pre-state, settings-only results, fallback invocations, and readouts; correlation must not be reported as causality. If screen illumination time cannot be ruled out after wake, standby conclusions must be marked `inconclusive`.

Fault injection covers SD mount/mkdir failure, `pm:shell` unavailable, source process refusing exit, NRO interruption, target launch failure, stale/mismatched runtime-ready status, recovery timeout, missing reports, failure error codes, corrupted `session.json`, v1/v2 journal interruptions, and unknown flag/backup conflicts. Assert no second PCTL owner is ever started.

Reports must adhere to `schema_version:2` (retaining `version:2`), containing raw nanoseconds/booleans and Results for `1453/1454/1455/1952`, full 0x44 hex/hash before and after, `1006/1031/1035/1457/1458` raw vs libnx comparison, target-bound fallback, restriction event auxiliary evidence, environment/build identity, and byte-for-byte recovery proofs; focused/full modes include 2-tier manual observations.

## Device Automation Regression (advisory, non-authoritative)

Two automation lanes cut manual real-device effort, but both are advisory and never replace authoritative qualification; the human attestation (`context_confirmed`, `manual_observation`, physical dock replug, official-PIN clock changes, eyeball restriction visibility) stays the real-device backstop.

- Device self-drive (Device Lab): drop a `lab_selfdrive_start` request (optional `mode`, default `timer_activation_ab`) into `inbox/pending/` over FTP to start it remotely. The device-lab sysmodule's `lab_selfdrive.c` reuses `ptc_lab_process_request` to walk session→phase×N→observation→restore on the real phase deadlines, writing an advisory stream to `lab/selfdrive/<run_id>.selfdrive.json` and `lab/selfdrive/summary.json` (marked `self_driven`/`advisory`, never touching `reports/`, never setting `context_confirmed`; restriction visibility is honestly `self_driven_unobserved`). `device_lab_roundtrip.py pull` already fetches it with the `lab/` tree, and `python tools/lab/assert_selfdrive_evidence.py` asserts exact restore, no unexpected `0x44` offsets, no fabricated human observation, and no secret leakage.
- sys-botbase input smoke: the operator installs sys-botbase on the test console themselves (default port 6000; never shipped in any PlayWise package, never run against a managed child's device). `python tools/automation/input_smoke_harness.py --host <ip>` injects input via hiddbg (seen as a real controller, so it can drive the 1s held-A danger confirm; touch is still rejected at a dangerous confirm), optionally `--pull --ftp-url <url>` to fetch SD evidence and run `assert_device_evidence`. The danger "hold vs touch" distinction is expressed exactly on the wire as `clickSeq +A,W1200,-A` versus `touch x y`; the on-device accept/reject is confirmed by a human on real hardware.

The host-side encoding and assertions of both lanes are covered by `tests/devkit/test_sys_botbase_client.py`, `test_input_smoke_harness.py`, and `test_assert_selfdrive_evidence.py`, which need no real device.

## Screenshot Vision Verification (authoritative, replaces the campaign eyeball layer)

The campaign restriction matrix's human eyeball layer (close the Overlay, watch the restriction prompt and whether the game pauses/suspends/exits, then tap the on-device observation UI) is replaced by "sys-botbase capture + Claude Code local reading," and becomes **authoritative** evidence for `promote` -- the screenshots are retained and SHA-256-bound, more auditable than an ephemeral human glance. The machine SD evidence, the four-slot campaign structure, hash binding, and release isolation are unchanged; bedtime/eye-care visual items stay human-attested (a later iteration folds them into the same framework).

The loop (only slots 1-3 need vision; slot 0 `timer_activation_ab` is pure machine evidence):

1. `python tools/automation/vision_capture_driver.py drive --host <ip> --slot <pause_on_game_a|pause_on_game_b|pause_off_game_b> --sysbotbase-commit <sha> [--scenario nav.json]`: drive the normal campaign run by a button choreography, synchronized by polling `lab/session.json` over FTP to the `sampling` state, capturing one baseline frame plus dense frames (the danger confirm holds A for >= 2.0s as `clickSeq +A,W2300,-A`). Screenshots land under `device-reports/vision/<run_id>/` with a `pending.json` (per-frame SHA-256, wire-log hash, sys-botbase commit). The first frame must be a non-empty JPEG, else it fails before any PCTL mutation (`pixelPeek`/capssc 1204 returns empty on a console without the Atmosphère debug/debugunit flag). `--scenario` supplies the button path to the dangerous-confirm screen (same format as `input_smoke_harness`, tuned per firmware/overlay version).
2. Claude Code reads that run's screenshots and records the true `observation`/`runtime_effect`/`context_confirmed` (including `unsure`, never fabricated).
3. `python tools/automation/vision_verdict.py seal --run-id <run_id> --observation ... --runtime-effect ... --context-confirmed y --reasoning "<cited visual evidence>"`: seal the verdict into `device-reports/<run_id>.vision.json` with `method` explicitly `vision_ai`, re-hashing every frame; a missing or changed screenshot refuses to seal.
4. `python tools/automation/vision_capture_driver.py submit --host <ip> --run-id <run_id>`: drive the on-device observation UI per the sealed verdict so the device app writes the full schema-v2 report.
5. `python tools/lab/device_lab_roundtrip.py pull`, then `python tools/qualification/verify_device_qualification.py --observation-source vision_ai ...` (or `device_lab_roundtrip.py verify --observation-source vision_ai`). The gate requires each restriction_quick run to carry a valid `<run_id>.vision.json` whose verdict equals the report's `manual_observation`/`manual_runtime_effect`/`context_confirmed`, with every listed screenshot present and hash-matching, and records `observation_source: vision_ai` plus a new `vision_attestation` check in `verification.json`. A missing sidecar or hash mismatch fails closed; `--observation-source` defaults to `manual`, leaving the existing human flow untouched.

Honest boundary: the gate's "sidecar == report field" is an integrity check (the device selection was set from the sidecar, so they agree by construction), not a correctness oracle; correctness rests on multi-frame capture + an honest low-confidence `unsure` (which the device rejects → the campaign never completes → the gate fails) + cited visual evidence + the retained audit trail. sys-botbase stays lab-only, never shipped, never run against a managed child's device. The host side is covered by `tests/devkit/test_vision_verdict.py` and `test_vision_capture_driver.py`, no real device needed.

## Capability Probe (capability_probe, capture-only)

`tools/lab/capability_probe.py` is a real-device **capability probe** for quickly learning how a capability actually behaves on hardware; it does not produce a promotable qualification. It drives the whole lab session by writing `lab_*` requests over FTP into the Lab sysmodule's `inbox/pending` (equivalent to an Overlay submission), using sys-botbase only for `pixelPeek` screenshots; zero C changes, no Overlay navigation, no physical long-press. During a run it NEVER submits a `lab_observation`, never seals a verdict, never touches the qualification gate — it only collects evidence and defers all judgement to a human (who may then choose to hand it to an AI). It is therefore a probing/triage lane, not a replacement for `verify_device_qualification`.

- Preflight: `python tools/lab/capability_probe.py preflight --host <ip> --url ftp://<ip>:21/` checks FTP, sys-botbase, that the Lab sysmodule is booted and claiming the inbox, that `pixelPeek` works (needs the Atmosphère debug/debugunit flag), and whether a game is in the foreground.
- Probe: `python tools/lab/capability_probe.py probe --scenario {restriction_quick,timer_activation_ab,all} --host <ip> --url ftp://<ip>:21/`. `restriction_quick` blind-captures the 15s window to see whether the restriction appears and the game pauses; `timer_activation_ab` drives the 7 activation phases and collects the `1454/1952/0x44`/fallback machine numbers. Between scenarios it resets by deleting `lab/session.json` over FTP (start_session short-circuits its guard when the session file is absent).
- The standby leg needs a real sleep: add `--sleep-checkpoint`; after the `ab_sleep_wake` phase is submitted the tool asks the operator to power-sleep ≥95s and wake, then reconnects FTP/sys-botbase (sleep tears those sockets down). `sleep_excluded` uses a strict zero-change rule, so judge standby accrual from the raw `remaining_ns` delta in `phase-1.json`.
- Output: `device-reports/probe-<timestamp>/` with per-scenario screenshots, `wire.log`, the pulled machine JSON, and a self-contained `review.html` (screenshot grid + machine numbers + a blank "待你判定" block, banner stating no verdict was made) for a single pass of human review; `report --reports <dir>` regenerates the bundle from the recorded `scenario.json` files.
- `eye_care`/`bedtime` are **write-and-evaluate** probes (not autonomous enforcement): they read the device fingerprint to confirm the prerequisite, write the policy, then read `status` to verify evaluation (`eye_care.enabled`; `restriction_reasons.bedtime`), and **disable the policy again at the end** so no later standard boot is locked out. Key limitation: the Device Lab build compiles out the autonomous enforce tick (`sysmodule_core.c` `#ifndef PLAYWISE_DEVICE_LAB`), so the bedtime/eye-care block **does not appear in lab** (`status` shows `restriction_reasons.bedtime=true` but `recovery_phase=idle`); both enforce via the same PCTL BLOCKED path as `restriction_quick` (already proven), so visible enforcement must be checked on the standard build. `--scenario all` covers only `restriction_quick + timer_activation_ab`. The host side is covered by `tests/devkit/test_lab_wire_client.py`, `test_probe_report.py`, and `test_capability_probe.py`, all driven by in-process fake server / fixtures with no real device.

## PDM and Bedtime Evidence Gates

Before per-game statistics can be released, standalone read-only `pdm:qry` experiments must execute A/B runs across HOME, foreground game, suspended, standby, day transition, manual clock change, multi-account, and unknown titles. Reports must prove deduplication, reordering, missing events, and clock rollback degradation semantics, confirming statistics represent local console usage. If evidence is insufficient, the Release adapter remains unavailable and cannot display today's/7-day Top 3. The experiment must never invoke PCTL `1952`, write rules/state, or alter control states.

Bedtime is shipped disabled by default in standard packages and requires Device Lab evidence for qualification. Qualification gates must prove: triggers occur within 60 seconds of schedule arrival or within-window wake; modals block Game, Homebrew, HOME, System Settings, and PlayWise NRO; Overlay remains operable, sharing NRO PIN/attempts/cooldown, executing one-time authorization, skipping current window, disabling bedtime, or performing full install snapshot restoration. Each recovery action must submit a request, re-read PCTL, and dismiss modals; if daily quota remains exhausted, it must display "still restricted by daily quota" rather than misreporting failure or clearing all limits.

Standard extensions and autonomous grace buffers must be rejected within the bedtime window without consuming nonces/eligibility; balance recovery on the same day, new quotas on day transition, persistence across reboot, immediate recalculation on clock changes, entry/exit write failure handling, and recovery whitelisting under `disable.flag` must be verified. When the daemon is unreachable, Overlay displays "Request Unconfirmed" and external recovery instructions, and `restore_install_snapshot.flag` must not appear. If Overlay is missing or unhandshaked, standard NRO must require confirming Nintendo Parental Controls is enabled with clear risk warnings before first enablement.

Bedtime time boundaries must be verified on a physical console with official Nintendo Parental Controls enabled. Status confirmation checks only whether Nintendo Parental Controls is enabled. Record restriction prompts and actual software behavior without requiring a separate suspension switch. PlayWise PIN cannot replace official Nintendo PIN. Adjusting system clock across boundaries with official PIN must trigger daemon logging and immediate re-evaluation; the report must note that v1 does not maintain a trusted clock nor prevent clock-manipulation bypass.

## Qualification Verification

Target baseline:

- Nintendo Switch OLED;
- HOS 22.5.0;
- Atmosphère 1.11.2.

Use the following commands at the corresponding qualification stages. Skip the build step if the same frozen candidate already has a verified release package set. Check the exit code before each dependent action.

```powershell
python tools/package_remote.py --release --clean
if ($LASTEXITCODE -ne 0) { throw 'Candidate build failed' }
python tools/qualification/make_bedtime_qualification_template.py `
  --commit <candidate-commit> `
  --release-id <candidate-release-id> `
  --output .\device-reports\bedtime-qualification.json
# Add when shipping eye-care (candidate pending, not required by default):
python tools/qualification/make_eye_care_qualification_template.py `
  --commit <candidate-commit> `
  --release-id <candidate-release-id> `
  --output .\device-reports\eye-care-qualification.json
.\tools\lab\prepare_device_lab_sd.ps1 -SourceFolder .\build\packages -Drive E -WipeAll
.\tools\lab\prepare_device_lab_sd.ps1 -SourceFolder .\build\packages -Drive E -WipeAll -Apply
python tools/qualification/verify_device_qualification.py `
  --packages .\build\packages `
  --reports .\device-reports `
  --expected-model oled `
  --expected-hos 22.5.0 `
  --expected-atmosphere 1.11.2 `
  # add --require-eye-care when shipping eye-care
python tools/qualification/promote_qualified_build.py `
  --packages .\build\packages `
  --verification .\build\qualification\verification.json `
  --out .\build\qualified
```

The SD script defaults to dry-run; verify drive letter and console backup directory before `-Apply`. Device Lab qualification input includes the complete historical campaign plus the final `bedtime-qualification.json`. Template `null` values must be replaced by real console observations. Promotion copies original verified Zips matching calculated hashes without recompiling.

`python tools/lab/device_lab_roundtrip.py` chains the steps above into a card-swap-free FTP/MTP round-trip: `push` reuses the FTP installer to send the candidate (`--mode preserve` overlays files while keeping runtime data byte-for-byte), `pull` idempotently fetches `switch/playwise-device-lab/{reports,lab,logs,results}` into a flat `device-reports/` (exactly the `--reports` layout) and `switch/playwise/{logs,results,ledger,support}` into `device-reports/standard/`, and `verify`/`promote` chain the existing gate and hash-only promotion; the `all` subcommand prints the irreducibly-manual on-device checklist after push and waits for the operator before pulling. After pulling, `python tools/lab/assert_device_evidence.py --evidence device-reports/standard` machine-checks the decidable acceptance items (step 13 no `start_timer`, 8-field/redacted `ipc-client.log`, single nonce consumption, result state); it is advisory and never changes the authoritative gate. Manual observations are entered through `python tools/lab/capture_device_observations.py bedtime|eye-care|standard`: bedtime produces a `bedtime-qualification.json` that `verify_device_qualification.py` accepts, and eye-care now likewise produces an authoritative `eye-care-qualification.json` (template `make_eye_care_qualification_template.py`, verifier `verify_eye_care_report`, opt-in via `--require-eye-care`; eye-care is a candidate feature). A present eye-care report is fail-closed validated whether or not it is required. The manual core (restriction visibility and game pause/suspend, long-pressing `ZL+ZR+A` and `A` for two seconds, physical dock replug, official-PIN clock changes) can never be remoted; the automation only moves bytes, asserts machine evidence, and guides data entry.

The standard package must then execute the 17-step verification workflow:

1. Install on a console with official time limits enabled and reboot.
2. Confirm initial read-only pre-flight check succeeds with zero PCTL writes.
3. Create a PIN of chosen length, confirm generated secret is non-placeholder, and confirm 7-day schedule.
4. Confirm handover, verify install snapshot, clear current restriction, 5-second sync, and Active state.
5. Test status, daily total quota, quick grant fixed/custom values, unlimited today, clear daily adjustment, and weekly schedule saving; confirm clearing only removes `today_override` without affecting scheduled dates or bedtime skips. Temporarily unlock from Nintendo system settings, confirm limits and quotas persist, and verify restriction resumes after sleep/wake.
6. Redeem a candidate-generated 15-minute v2 grant code, confirming timer, remaining balance, and nonce commit exactly once.
7. Inject state sync latency, verify "Syncing" banner, and confirm resolution or contract rollback within 30 seconds.
8. Reboot to verify setup, rules, state, ledger, and in-flight transaction recovery.
9. Create `disable.flag`, confirm write kill-switch, verify diagnostics and install snapshot recovery.
10. Restore pre-install snapshot, verify exact raw/timer state restoration, and enter `restored` state.
11. In `restored`, verify Step 3 shows "Re-enable and Retake Control"; confirming runs pre-flight, deletes `disable.flag` on success, enters `active` after 5 seconds grace, or preserves disabled flag and `restored` state on failure without overwriting snapshot.
12. Inject Enforce propagation delay, verify scheduler in same process does not misidentify active recovery as boot legacy transaction within 30-second window; reboot within window, verify legacy transaction recovery, `disable.flag` creation, and safe recovery from `active` via "Re-enable and Retake Control".
13. Set next day to 60 minutes, leave console on HOME before day-end and sleep; keep screen and game off for >=90 minutes on next day. Verify `pctl_debug.jsonl` contains only Enforce `apply_target` without `stage:"start_timer"`, 1454 balance does not decrease from background day sync, and UI does not display false 60-minute quota consumption.
14. Record 1454/1952 A/B across HOME, System Settings, foreground game, suspended game, standby, and wake. Confirm HOME/Settings screen illumination counts toward official Nintendo usage semantics, standby does not accumulate, and wake resumes accumulation.
15. Configure scheduled date quotas across week, month, and year boundaries; verify 7-day preview and priority hierarchy "Today Adjustment > Scheduled Date > National Holidays > Weekly Plan"; rules persist across reboot.
16. Claim autonomous grace buffer once via controller and once via touch on limited days, verifying second attempt rejection, day transition reset, and 1440-minute truncation; confirm eligibility and PCTL pre-state recovery under failure injection.
17. In light and dark themes, verify family activity pagination/clear, 7/30-day reliable days, child zone today/tomorrow rule sources; verify statistics failures or corrupted logs do not impact time control.

## Failure Forensics

Export sanitized diagnostic bundles from the Support page. If NRO fails to boot, preserve:

- `build.json`, `setup.json`, `compatibility.json`, `environment.json`;
- `backups/install_pctl_snapshot.json`;
- `recovery/active/`;
- `results/`, `logs/`, and relevant crash reports.
- When Overlay or NRO reports SD transport, inspect `logs/YYYY-MM-DD/ipc-client.log`; verify entries contain `client`, `stage`, `rc`, `module`, `description`, `version`, and `expected`, without logging request bodies, PINs, secrets, or 8-character codes. A working connection records `client=overlay stage=connected` and displays "Transport: IPC".
- Open Overlay under normal, quota exhausted, bedtime active, and bedtime lifted but daily quota exhausted states: always displays grant code page first; `L` only submits buffer when available and not under bedtime; `R`/touch enters PIN page, `-` expands status; codes can be edited but not submitted during bedtime. Bedtime page allows skipping or restoring current window via `Y/X` and touch. PIN page supports joystick 8-direction `1`–`8`, deadzones, D-pad, `X/Y` for `0/9`, `ZL` backspace, `+` confirm, and `B` cancel. Touch supports backspace, confirm, and cancel only.

Never transmit `credentials.json`, `auth.json`, full ledger, or raw offline codes. To stop auto-boot, remove `atmosphere/contents/4200000000BD2300/flags/boot2.flag`.

## Feature & Visual Regression Notes

The checks below apply when the corresponding behavior changes. Combine them in one build. Add `--with-previews` for Chinese documentation images, `--preview-scope docs` for both documentation languages, or `--preview-scope all` for an explicit full visual matrix. Routine layout checks run in memory.

### Config import regression

Run `python tools/package_remote.py` (includes the Eden NRO). Host C regressions cover snapshots, selective merge/defaults, expired dates, PIN/key rotation, calendar restore, atomic overwrite, write/PCTL/readback/result failures and interrupted restart rollback. Check twelve selectors (including school hours), PIN/hold/cancel/failure flows, eight settings cards and four 90px independent plan cards in three languages and both themes. Eden simulation must preserve use while testing TV-only, exhausted non-TV, combined restrictions and restart. Production package gates must exclude simulation controls.

### TV mode policy acceptance

Deterministic C tests cover sub-minute consumption, conservative transition attribution, stable TV, sleep, restart, day rollover, zero/disabled allowance, first enable, shared unlimited cap, waiver dates, Lite, prerequisites, nonce/buffer preservation and write/result rollback. UI tests cover controller/touch entry and fields, three languages, missing old status, draft retention and immediate-restriction hold gates. The actual renderer produces `dock-*` dark/light previews in all three languages.

Run `python tools/package_remote.py`. This command must build and verify the standard Zip and `build/eden-test/pctc-eden.nro`. Add `--with-previews` for visual QA. Eden reads `sdmc:/switch/playwise-eden/operation-mode.txt`: `docked`, `undocked`, or other text for unknown; a missing file defaults to undocked. Changes are sampled on the next second and provide no hardware evidence.

Hardware acceptance must bind candidate Zip SHA-256 and model/HOS/Atmosphere, exercise dock transitions (begin within two seconds), HOME/game/sleep, fragmented use, midnight/restart, edits, waiver expiry, simultaneous total/bedtime/eye-care limits, grants without bypass, restricted Overlay single-use PIN recovery, unavailable readings, write/readback/restore failures, emergency disable and installation snapshot restore. Keep qualification pending until these pass; Host/Eden never substitute for real-device evidence.

### Eye care, bedtime and allowance safety regression

`tests/c/test_control_safety.c` runs through the C host entry point in `python tools/package_remote.py`, followed by standard package and Eden application builds and validation. Coverage includes exact nonce matching, all 512 v2 nonces, real filesystem oversized-ledger expiry cleanup and current-day normalization/deduplication, read failures, damaged tails, duplicate JSON keys, pending transaction isolation and timeout rollback, orphan pending protection, failed rules/state reads preventing writes, short and complete natural rests, recovered usage deltas, midnight cycles and read-only projections, protected recovery under lower new-day quotas, recovery write failures, bedtime result failures restoring snapshots and instance metadata, and BLOCKED targets avoiding 1451. Both memory and filesystem storage reject truncated reads; Device Lab tests read complete reports.

Bedtime timer regression uses fixed October 6–7, 2026 dates, a scheduled 120-minute allowance and a 22:30–07:30 window. It covers midnight restriction, backend restart, limited/unlimited next-day recovery and write-failure protection without autonomous 1451 or runtime activation waits. Same-day clock correction tests cover a historical enabled timer against a currently stopped timer, restore failures, mismatched readback and exact explicit parent recovery. Six stopped hours in the host model validate only the state machine, not real sleep semantics. After upgrading, keep bedtime enabled and record allowance before/after morning recovery and at first wake on both an unused night and a normal-use day; verify no autonomous `start_timer_fallback`, normal awake consumption and expiry restriction.

Additional hardware checks: a fresh cycle after the configured natural rest; a 10-minute break starting at 23:58 ending at 00:08; independent new-day allowance rollover; overlay PIN recovery for expired protected breaks while retaining deactivation. Eden and host tests cannot establish official 1440-minute timing, sleep exclusion or actual suspension semantics; candidate status remains pending.

### Eye care candidate checks

Verify default calendar positioning during holidays, between holidays, on makeup days, across years, with future-date ties, empty imports and unreadable data. Import help and full URLs must remain visible with both populated and empty lists in all three languages and themes. Today's skip-break card must match neighboring widths; its former right half must not activate it. The first reliable status read must provide a playing preview; missing readings, disabled timers or mismatched settings stay unknown. Status projection must neither write PCTL nor start timers. Full calendar format: https://github.com/selfuppen/NX-PlayWise/blob/main/docs/使用/CUSTOM_HOLIDAY_CALENDAR_FORMAT.md (Gitee mirror: https://gitee.com/selfuppen/nx-playwise/blob/main/docs/使用/CUSTOM_HOLIDAY_CALENDAR_FORMAT.md)

During a break, verify `daily_allowance:false` and `eye_care:true`, no false quota exhaustion in today's status or `X Details`, the break and cycle in the left preview, and the cycle in the persistent header. The temporary PCTL block must not disable skipping the current break. The Time Plan eye care switch should appear as a capsule slider with the same controller and touch action.

Host regression should cover default-off legacy rules, the 1–240/1–60 bounds, 40/10 cycles, unchanged usage during sleep, breaks spanning sleep and restart, day rollover, daily and bedtime priority, immediate policy changes, the 1440-minute unlimited mapping, current and stale `break_id` skips, and PCTL write, readback, and recovery failures. Run `python tools/package_remote.py`. This command builds and validates `build/eden-test/pctc-eden.nro` by default.

> [!NOTE]
> `python tools/package_remote.py --only eden` builds and validates the Eden artifact; it does not launch Eden or establish that UI or business scenarios passed. Eden runs in-process with mock PCTL and cannot validate real cross-process IPC (`pctc:u`), Horizon PCTL enforcement, or production Sysmodule and Tesla Overlay integration. See [Eden testing](#eden-emulator-testing) for scenario evidence. The standard production build gate remains `python tools/package_remote.py`.

Host UI regression should also check that the Time Plan Eye Care card badge follows its own switch regardless of the autonomy buffer, that ±1/±10 minute touch controls are distinct and reachable, and that Today's Schedule has eight navigable, touchable cards. Check the skip and TV waiver actions and disabled reasons, plus the details preview for minute-level use, break countdown, paused, unknown, stale, and elapsed states in all three languages and both themes. Verify the TV waiver under emergency disable and in the Overlay parent area. With 30 total and 180 non-TV minutes, usage must stop at 30, including when docking or waiving today's TV rules. Cover both weekly and today-override total sources. The seven-day forecast restores 44px rows at 51px spacing with matching touch and nearest-neighbor navigation.
Focused previews are named `eye-care-resting-*`, `parent-details-eye-care-playing-*`, and `parent-details-eye-care-resting-*` under `build/ui-previews/parent/`, `en/parent/`, and `zh_hant/parent/`.

For hardware A/B, record package hash, HOS/CFW, game, enabled Nintendo Parental Controls, and PCTL configured/remaining readings before and after awake HOME use and sleep. Compare original unlimited mode with the temporary 1440-minute mode; verify sleep does not consume use time. Observe actual software pause and resume when a break begins and ends, PIN-authorized overlay and Today's Schedule skips, handoff to daily allowance and bedtime restrictions, and restoration of the original unlimited rule after disabling. Check that an expired `break_id` after status refresh prompts a new look instead of releasing the wrong break. Keep the candidate `pending` until this evidence is complete.

### Three-step setup and diagnostic acceptance

Status confirmation checks only whether Nintendo Parental Controls is enabled. Enabled controls do not require a suspension check; disabled and unreadable controls show distinct guidance and allow continuing setup. Diagnostics retain `parental_control_enabled` as `1/0/-1` and omit `official_pause_setting`. Verify consistent setup, bedtime and eye care wording in all three languages. On step 1, controller and touch can open “Enable Controls Help”, showing Settings → Parent Control settings → Parental Controls settings (restrictions set by a parent or guardian) → I do not have a smart device → Next → Next. Closing preserves step and focus; the dialog blocks the underlying Continue action. Viewing help does not write control status or submit requests, and clock help remains reachable.

`make test-host` includes `test_nro_setup`, which runs the real NRO preferences, wizard, polling and export code against fixed time, memory storage and host libnx/input shims without including implementation files. Coverage includes four languages and glyph refreshes, session choices after failed writes, default PIN errors allowing progress, mismatched PIN preservation, reopening a skipped/completed guide, read-only Support without valid credentials, offline sanitized export, activation pending after 30 seconds with the original request retained, late success and explicit failure. UI C tests cover three-page hit targets, inert collapsed controls, reference matching and safe diagnostic categories.

Run `python tools/package_remote.py`; the default Eden NRO must still build and validate. Inspect all three pages in both themes and all three languages, expanded preferences, time help and error paths. Hardware checks cover system language, enabled/disabled/unreadable parental controls, current firmware, offline Support/export, touch and controller navigation. Host/Eden do not establish PCTL evidence.

### Console Application Visual Refresh Acceptance

Documentation selects normal use, breaks, unlimited quota, overlapping restrictions, stale status and Overlay PIN/usage examples using the [preview scene catalog (Chinese)](../images/README.md). Run `python tools/package_remote.py --with-previews --preview-scope docs` with the default Eden build, then `python tools/build/sync_doc_previews.py --scope docs --check` to verify both language image sets match the current render. Check document paths, language and captions; sample minutes are not hardware assertions. Historical review galleries are selection references, not build inputs.

The Companion NRO's light, dark, and follow-system themes use a unified semantic color palette covering both homepages, five parent tabs, secondary settings pages, first-time setup, and all modals. The visual refresh does not alter the web frontend, Overlay, Device Lab, or the control protocol. `python tools/test.py` provides fast local regressions, while authoritative C/Python/UI, text catalog, and package gates are executed via `python tools/package_remote.py`.

- **Palette Testing**: Verify that both light and dark themes maintain at least 4.5:1 text contrast and at least 3:1 focus and control border contrast against all background layers. Focus specifically on primary buttons, the main time card, and success, warning, and error banners.
- **Touch Testing**: Verify inner and outer hit boundaries of primary controls, button spacing, submission blocking during synchronization or disabled states, and modal dialogs preventing click-through to background elements. All visible "+ Save / Complete Input" buttons must trigger the same action as the physical controller `Plus` button. Controller navigation retains existing pagination, selection order, and shortcuts.
- **Unified Gate**: Uses the vendored Noto Sans SC font in the repository to generate structured preview subdirectories under `build/ui-previews/` (including `child/`, `parent/`, `grant/`, `redeem/`, `plan/`, `holiday/`, `scheduled/`, `bedtime/`, `autonomy/`, `settings/`, `support/`, `setup/`, `matrix/`, and `error/`). `matrix-overlay-01` through `matrix-overlay-41` cover all modal dialogs (including standard bedtime configuration and Eye Care time editing); indices 0 to 5 of `matrix-child-state-*` and `matrix-parent-state-*` represent unknown, zero quota, unlimited, expired, syncing, and maximum quota states respectively. Dedicated previews also cover today's adjustments active/cleared/unset, both tabs of detailed status, weekly plan changed/overridden/hazardous/unknown confirmation, holiday confirmation, bedtime main page/error feedback/scheduled date modes, autonomous grace buffer, and child claimed buffer states across light and dark themes.
- **Visual Inspection**: Check 1280x720 layout, title and digit hierarchy, text wrapping, focus margins, button boundaries, and feedback regions for all previews. QR codes must always render black-on-white; secrets remain masked per existing security rules. All previews are explicitly watermarked with `HOST PREVIEW / SAMPLE DATA`.
- **Physical Console Acceptance Needed**: Handheld touch controls, controller navigation and long-press confirmation, TV viewing distance readability, shared OS font rendering, immediate theme switching, and UI refresh smoothness during timer/redemption processing. Host previews and emulators cannot substitute for these checks, nor do they serve as PCTL qualification evidence.

Testing is split into deterministic host regression, devkitPro container builds, and physical device qualification. Standard distribution builds run automated tests covering full safety and recovery capabilities, but the console does not execute cyclic write/rollback self-tests.

### Console Home Visual Regression

- **Parent Dashboard Layout**: The first four cards on the right correspond to "Today Quota Adjustment (Today Only)", while the last two correspond to "Bedtime & Autonomous Buffer". Both light and dark themes must maintain non-overlapping focus/touch hitboxes, and group headers must be non-interactive. Unlimited today must clearly state that bedtime remains independently enforced.
- **Child Dashboard**: Remaining time readable at a glance; `A` one-step input, `X` buffer, `Y` refresh, `B` exit, and parent shortcut combo retain existing behaviors. Check buffer disabled, available, claimed, and deactivated states.
- **Parent Schedule Page**: Eight unified action cards on the right: Quick Grant, Today Quota, Unlimited Today, Clear Today Adjustment, Skip Eye Care, Skip Current Block (Bedtime/School by active/upcoming priority), Autonomous Buffer, and Today's TV Waiver. "Skip Current Block" acts as a quick shortcut to skip the active or upcoming bedtime/school window once. Today Quota card covers active, cleared in session, unset, pending, unconfirmed, disabled, recovering, and temporary unlock states. Quick grant fixed and custom values require confirmation via "Current Balance -> Balance After Operation" summary.
- **Unlimited Today Interaction**: Quick grant card is grayed out, displaying reason and re-enable prompt; neither `A` nor touch may initiate status refresh or grant requests. When both bedtime and school schedules are disabled, have no upcoming window, or the target window is already skipped, the block-skip card shows the exact unavailable reason. Stale states (>120 seconds) must refresh first before determining button availability.
- **Modals and Editors**: `+` and touch open details; parent details default to "Today Decision", switchable via touch or `L/R` to "Usage & Status". Decision chain covers all 4 rule levels, bedtime/school windows, and buffer status. Today quota editor supports `ZL` limited, `ZR` unlimited, and touch mode toggle; unlimited mode rejects minute input and submits unlimited request. Play-block Schedule (Bedtime / School Hours) pages verify D-pad navigation, `A` toggle, `-` shortcut, touch, and `L/R` tabs; shared status bar prompts `Y` at 120/121-second boundary.
- **Preview Generation**: The pinned font and sample clock (08:16) remain deterministic. `make test` and default `python tools/package_remote.py` omit documentation images. `--with-previews` or `--previews` selects only Chinese documentation references. Add `--preview-scope docs` for Chinese/English references, or `--preview-scope all` for the full language/style/theme/state matrix; `--release` defaults to `docs`. Parallelism and incremental reuse are enabled by default, with a budget of 8; `--jobs 1` runs serially. Renderer/font/scope/output metadata changes invalidate the render cache. PNG conversion handles only selected, updated images; layout checks still execute independently. Direct Make use accepts `PREVIEW_SCOPE=docs-zh PREVIEW_JOBS=8`. Synchronize or check Chinese references with `python3 tools/build/sync_doc_previews.py --scope docs-zh` (append `--check`); use `--scope docs` explicitly for both languages. Existing full-matrix files remain on disk and do not count toward the selected preview result. Fonts and previews are excluded from distribution ZIPs.

### Console UI Details and Curve Rendering Regression

- Bedtime full editor covers 7-day independent load/save, weekday/weekend copying, calendar toggles, statutory holiday/workday rules, scheduled date 1/366-day boundaries, `HHMM` direct input, 15/60-minute steps, overnight and adjacent overlap rejections.
- Bedtime skip covers current, tonight, future, already skipped, no schedule, stale status (>120s), PIN error/cancel, and stale daemon instance rejection. The confirmation modal displays the calendar date and exact time of the locked instance.
- Detail pages use key statistics and grouped cards; parent zone supports `L/R`, D-pad, and touch switching between "Today Decision" and "Usage & Status".
- Weekly schedule, national holidays, and bedtime top-level editor pages hide top-level tabs; `B` returns to the 5-card hub and restores source card focus. Support & Recovery is directly reachable via `L/R`.
- `test-host` runs `ui_preview --check-primitives` without fonts, validating anti-aliased rounded corners and rings, mirror symmetry, designated radii, stroke clipping, and 4x4 coverage sampling.
- Unified package gate generates real renderer previews: inspect `details-*`, `parent-details-*`, `child-details-*`, `settings-advanced-*`, `support-*`, and all modal matrices.
- Open console application and Overlay under System Traditional Chinese, Manual Simplified Chinese, Manual Traditional Chinese, and English; verify titles, decision reasons, plan save results, PIN error/cooldown countdowns, and confirmations use the selected locale without glyph corruption or clipping. `tests/devkit/test_ui_text_catalog.py` verifies all keyed messages across all three language catalogs.
- Weekly quota set to 1, 14, 15 minutes saves, persists across exit/re-entry, and rejects 0 or 1441 minutes.
- Conclude by running `python tools/package_remote.py`; physical console verification further inspects handheld and docked display edge rendering, controller/touch navigation hierarchy, and overall interaction smoothness.

Calendar UI regression: verify B back, Y refresh, X format help, L/R lists, ZL/ZR paging and matching touch buttons. Help must block touches on the underlying list and preserve selection/page when closed, including during refresh. Verify visible back/refresh geometry on every plan editor and the equal-width eye care skip/save buttons without footer overlap.

### Merged Today details and continuous-use estimates

Pure UI projection/navigation regression covers the fixed 16:00 example (16:15 break, 16:25 resume, 16:28 stop with 33 total minutes left), TV/non-TV consumption, unlimited total, TV-only rules, today's waiver, existing break deadlines, repeated cycles, simultaneous limits, previous-night windows with different rules, instance skips and midnight. Unsaved health drafts do not affect forecasts. Unknown, stale, cross-day, failed-refresh, recovery and pending-readback states suppress estimates. Refresh integration verifies status-only requests and preserved page/focus/expansion/drafts, including child failures staying in details. Missing consumption readings and next-day refreshes must not inherit cached numbers.

Run `python tools/package_remote.py`. Inspect all three languages and both themes for `today-planning`, `parent-details-rules`, `parent-details-rules-restricted`, `child-exhausted`, `plan/eye-care-switch-on`, `today-child-data`, `today-stale` and `today-multiple-limits`, including text, legends, concurrent restrictions, clipping and child privacy. The unified build must produce and validate production components, standard Zip and default Eden NRO.

### Bedtime and TV overview regression

`tests/c/test_policy_status.inc` runs in the host UI suite with explicit civil dates and seconds. It covers today's upcoming bedtime, overnight release, positive partial-minute rounding, boundary confirmation, future dates, instance skips, disabled policies, stale/cross-day snapshots, clock rollback and missing fields. TV cases cover mode changes, balances independent of wall time, empty non-TV allowance while on TV, active restrictions, waivers, TV-only and unknown usage. Layout checks cover the global bar with all policies enabled and the Overlay strip boundaries; existing touch, settings-return and focus tests remain active.

Run `python tools/package_remote.py`, including default Eden NRO and standard Zip build/validation. New previews include three-language NRO light/dark `child/policy-*` and `parent/policy-*` scenes and `overlay/overlay-policy-*` scenes. Inspect upcoming/overnight/skipped bedtime, empty allowance on TV, stale state, no bedtime today, simultaneous restrictions, expanded details and success/failure details.


### Child overview layout B

The home page separates current play status and confirmed continuous-use projection from the daily balance. The 320px status/balance row and 190px seven-day forecast retain a 14px gap and the shared bottom at 644. Three guardian rows fill the balance panel down to its 16px inset. Unknown, stale, cross-day, recovery and unconfirmed results never imply permission or expose old current balances; concurrent limits and countdown confirmation remain independent.

The four actions are code, buffer, details, and PIN-protected parent entry; a restricted snapshot promotes parent entry while preserving all four paths. Refresh keeps the existing map stable. Right enters the action column, up/down selects, left leaves, and A activates its shared touch rectangle. Existing shortcuts remain. Status warnings and operation feedback are preserved in the main status card. Host regressions cover the first eye boundary, remaining balance during rest, concurrent limits, expiry and PIN/waiting hit targets.


### Today details A regression

Host checks cover the five child/parent panels, separate balance, rules entry and footer, plus three non-overlapping event cells below the continuous-use rail and above its note. Production rendering covers TV/unlimited, rest, concurrent limits, dense cycles, stale/failed refresh, recovery and disabled guardians. Three-language, dual-theme previews check the child guide and shared bottom at 616. Existing projection tests retain timing, freshness and concurrent-reason behavior.

Use `python tools/package_remote.py` for C rendering/layout changes and add `--with-previews --preview-scope docs` when updating bilingual images, retaining default Eden NRO build and artifact validation. Daily emulator scenarios are not executed by policy.

### Weekly plan A layout and navigation regression

Host checks verify all seven summary cards only select dates, preserving protocol Sunday=0 order. Separate mode/quota fields target the selected day, including unlimited/read-only feedback. Navigation covers dates, mode, quota, discard/save, batch setup and footer restoration. Fields stay inside their editor and outside the overview, right save controls and footer. Existing source/unknown/exhausted/hold projections remain authoritative. Three-language, dual-theme production previews cover saved values, today's draft, a covering date rule, failures, confirmations and input. Use the unified package gate with default Eden NRO validation; daily emulator scenarios are not run by policy.

### Parent schedule combined layout

Today's Schedule combines the B status-first summary on the left with the A action layout on the right. Quick add spans the first row; set allowance, unlimited today and clear adjustment share the next three-column row. Eye/Play-block skips (Bedtime or School by active/upcoming priority) and buffer/TV waiver occupy two further rows. All eight protocol identities, unavailable reasons, PIN and hold confirmations remain intact. Guardian targets and action cards share their draw/touch geometry; directional navigation follows the visible rows and enters the existing footer from the bottom. Host checks cover containment, non-overlap, operation identities, disabled paths and navigation.

### Grant hub authentication regression

Opening the QR tab requires the parent PIN, including when returning from another tab after an earlier successful visit. The verified QR tab retains direct export. Export from the file pairing tab requires its own PIN verification. The Host NRO integration test covers authorized QR and file export, canceled re-entry to the QR tab, and canceled file export with a cached QR.

### Overlay large-text acceptance

Border pixel regression calls production surface rendering for code slots, keypad keys, refresh and footer buttons, and child/parent card dimensions. Check four-neighbor connectivity of normal 1px and emphasized 2px gray/blue/red outlines so all four corners join the horizontal and vertical strokes without gaps.

Child dashboard regression calls production rendering from `tests/overlay_preview/render.cpp`, recording visible text sizes and positions. Eye-care, bedtime and TV titles must share 32px type, summaries 28px and notes 24px. Short rows reserve icon space with edge-aligned values; long rows omit icons, stack and stay within text padding. Semantic color checks cover unknown/boundary states, exhausted allowance while connected to TV, active restrictions, disabled rules and the 15-minute bedtime warning boundary. Existing three-language scenes cover entry, refreshing, unknown/stale status, restrictions, redemption confirmation/success/failure and scrolling details. Common child pages must fit one screen and fixed buttons stay above Y=647. Run `python tools/package_remote.py` (Eden included by default); inspect chamfers, highlights, rule icons, time texture, status panels and focus, and inspect parent grouping, state rails, focus fills and PIN/confirmation/result panels. Hardware glyphs, readability and touch/controller behavior still require manual acceptance.

Run `python tools/package_remote.py`, including standard package and Eden build/verification. C regression covers measured scroll limits, all eight actions, clipped touch rejection, drag-release cancellation, page-change cancellation and enlarged keypad boundaries. Production rendering previews also check wrapping in three languages, blank lines, oversized words, emoji filtering, fixed-button text fit and full focus visibility of every measured action card.

The Overlay renders 56 scenes / 168 screenshots across Simplified Chinese, Traditional Chinese and English: parent list top/middle/bottom, PIN/errors, restore confirmation/results; child overview, full/unlimited/busy code entry, ordinary/dangerous/capped/changed previews, pending/failed outcomes, bedtime/eye-care/TV restrictions, maximum minute values, scrolled content and restriction activation during code entry. Inspect `build/ui-previews/{overlay,en/overlay,zh_hant/overlay}/`; the unified entrypoint synchronizes documentation images. The fixed Host font cannot replace verification of the Switch system font.

Child single-screen regression: three-language previews assert `scroll_max == 0` for child pages outside explicit details. Coverage includes overview, unknown/stale/maximum values, entry, ordinary/dangerous/capped/changed redemption, pending/failed outcomes and bedtime/eye-care/TV restrictions. Keep compact rule summaries separate from full details; warnings, confirmation and Back must be directly visible.

Hardware acceptance remains pending: handheld/TV readability, focus following, right-stick/touch scrolling, both PIN sticks, error visibility, fixed controls, dangerous holds and reconfirmation after background changes. PCTL and nonce contracts are unchanged; qualification remains `pending`.

Parent dashboard previews add pending outcomes, stale and busy action lists, and PIN cooldown in all three languages. Result titles assert warning/success/failure colors. Icons and wrapped long titles must stay inside card padding, and explanations inside the measured card height. Keep all eight actions, group order, the 96px minimum, focus scrolling, masked PIN, fixed Back/Confirm controls and hold authorization. Documentation previews also include PIN, restore confirmation and successful outcome pages.

Unified navigation and footer regression: every non-child-overview preview must draw the top path bar (`22px` at `Y=20`) with the current step as the final node (Verify / Parent zone / Confirm / Result / Status details / Extra time code); ancestors may not replace it. No 34px page title may appear above `Y=60`. The scrolling viewport is `Y=64..563` (`499px`); parent, confirm, result and grant footers use `Y=571..639` (`68px`), while the keypad submit key uses `Y=503..563` (`60px`) above its navigation row. All fixed controls end at or above `Y=639`. The child overview root identifies the root through its brand line instead of a path row, and its buffer/code buttons share the same rail. The bar is read-only and adds no `PtcOverlayPageLayout` hit rectangles. Header and published footer regions must also contain rendered pixels, so stale scissoring cannot hide fixed navigation. When a localized path exceeds the width, drop the root before the current node; the current node must stay visible.

### Overlay memory and lifecycle regression

`test-host` runs `tests/overlay_memory/test.cpp` against the production cache with 100,000 deterministic character/size/language-key changes. It checks the 512-entry/256 KiB bitmap limits, eviction before allocation, replacement, failure/retry, repeated cleanup and zero live bitmaps after destruction. `test_switch_ipc_lifecycle.py` checks atomic thread flags, UI-thread-only hide handling and event lifetime through thread join. Run `python tools/package_remote.py`, which also builds and verifies Eden by default; Host/Eden do not exercise Tesla/VI/HID hardware. See the [Overlay memory and freeze audit (Chinese)](../调研/Overlay内存与死机风险自查.md) for remaining synchronous IPC risks and device A/B evidence requirements.

### Overlay previews and troubleshooting regression

Child eye-care regression covers backend play minutes independent of wall time, rest seconds, boundary confirmation, paused/disabled states, missing instances or legacy fields, failed refreshes and stale/cross-day/clock-rollback snapshots. Inspect three-language `overlay-eye-*` overview, rest, details and concurrent-limit scenes. Common child pages must fit one screen with fixed entry, buffer and parent controls unobstructed. Run `python tools/package_remote.py` with standard Zip and default Eden NRO validation.

For three-language image review, run `python tools/package_remote.py --with-previews --preview-scope all`. Production Overlay previews are 448x720 in all three languages; documentation includes eye-care play and rest scenes. Support previews cover four help pages plus unknown, disabled and stale parental controls in light/dark themes. Run `python tools/build/sync_doc_previews.py --check` to check documentation freshness.

Host checks cover guide navigation with zero/three events, touch paging, wraparound, focus preservation, emergency-disable access, input blocking underneath and inactive-guide navigation. Inspect long text, page numbers, check status and buttons in all three languages/themes. Time sync is manual; unknown controls must not appear off. Verify controller/touch and unavailable-backend help on a Switch; manually refresh after DBI/QuickNTP sync and retest restrictions with a non-critical game.
