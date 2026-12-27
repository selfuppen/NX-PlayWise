(() => {
  "use strict";

  const API = "/api/v1";
  const PAIRING_KEY = "playwise.lan.pairing.v1";
  const PIN_SESSION_KEY = "playwise.lan.pin-session.v1";
  const PREFS_KEY = "playwise.lan.prefs.v1";
  const STALE_MS = 120000;
  const themes = ["slate", "paper", "teal", "dusk"];
  const modes = ["system", "light", "dark"];
  const reasonTones = {daily_allowance: "danger", bedtime: "night", school: "accent",
    eye_care: "warning", dock: "danger", disabled: "danger"};
  const activityNames = {today_add: "add_today_minutes", today_limit: "set_today_limit",
    today_unlimited: "disable_today_limit", today_restore: "restore_today_policy",
    bedtime_skip: "skip_bedtime", bedtime_skip_cleared: "clear_bedtime_skip",
    school_skip: "skip_school", school_skip_cleared: "clear_school_skip",
    eye_care_skip: "skip_eye_care_break", dock_waive: "waive_dock_policy_today"};
  const GRANT_ACTIONS = new Set(["offline_grant", "daily_buffer", "today_add", "passcode_redeem", "grant_lan_issue"]);
  const SAFETY_ACTIONS = new Set(["protection", "emergency_disabled", "control_resumed", "install_restored"]);
  const CONTROL_ACTIONS = new Set([
    "eye_care_rest_start", "eye_care_rest_end", "eye_care_skip",
    "bedtime_start", "bedtime_end", "bedtime_skip", "bedtime_skip_cleared", "bedtime_disable",
    "school_start", "school_end", "school_skip", "school_skip_cleared",
    "dock_limit_start", "dock_limit_end", "dock_waive",
    "daily_limit_reached", "daily_limit_cleared",
    "today_limit", "today_unlimited", "today_restore",
  ]);
  const activityCategory = action => GRANT_ACTIONS.has(action) ? "grant" :
    SAFETY_ACTIONS.has(action) ? "safety" :
    CONTROL_ACTIONS.has(action) ? "control" : "rule";
  const ruleLabels = {weekly: "weekly", scheduled: "scheduled_override", holiday: "holidayPlan",
    autonomy: "autonomy", bedtime: "bedtime", school: "schoolPlan", eye_care: "eye_care", dock: "dock"};
  const ruleActionLabels = {set_weekly_template: "weekly", set_scheduled_override: "scheduled_override",
    set_holiday_policy: "holidayPlan", set_autonomy_policy: "autonomy", set_bedtime_policy: "bedtime",
    set_school_policy: "schoolPlan", set_eye_care_policy: "eye_care", set_dock_policy: "dock",
    upsert_daily_passcode: "upsert_daily_passcode", set_daily_passcode_enabled: "set_daily_passcode_enabled",
    delete_daily_passcode: "delete_daily_passcode", issue_offline_code: "issue_offline_code",
    activate_holiday_calendar: "activate_holiday_calendar"};
  const weekdays = [1, 2, 3, 4, 5, 6, 0];
  const quotaModes = [["limit", "limited"], ["unlimited", "unlimited"]];
  const exceptions = [["inherit", "inherit"], ["disabled", "suspend"], ["custom", "custom"]];
  const bedtimePresets = [["early", 1230, 420], ["standard", 1260, 420], ["balanced", 1290, 420],
    ["weekend", 1320, 480], ["relaxed", 1350, 480]];
  const dockModes = new WeakMap();
  const $ = id => document.getElementById(id);
  const setText = (id, text) => { $(id).textContent = text; };
  const systemDark = matchMedia("(prefers-color-scheme: dark)");
  const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)");
  const activityKind = action =>
    ["passcode_delete", "protection", "emergency_disabled", "install_restored", "daily_limit_reached"].includes(action) ? "danger" :
    ["today_add", "daily_buffer", "offline_grant", "grant_lan_issue", "passcode_redeem", "passcode_enable", "control_resumed",
      "eye_care_rest_end", "eye_care_skip", "bedtime_end", "school_end",
      "dock_limit_end", "dock_waive", "daily_limit_cleared", "today_restore"].includes(action) ? "add" :
    ["today_limit", "today_unlimited", "eye_care_rest_start", "dock_limit_start"].includes(action) ? "limit" :
    ["bedtime_start", "bedtime_skip", "bedtime_skip_cleared", "bedtime_disable",
      "school_start", "school_skip", "school_skip_cleared"].includes(action) ? "policy" : "rule";
  const wallTime = () => Date.now() / 1000;
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  let storageUnavailable = false;
  let cryptoReady = false;
  let pairing = null;
  let session = null;
  let clockOffsetSec = 0;
  let snapshot = null;
  let snapshotAt = 0;
  let busy = false;
  let connection = "unpaired";
  let lockUntil = 0;
  let maintenance = false;
  let notice = null;
  let receipt = null;
  let pending = null;
  let toastTimer;
  let unlimitedSnapshot;
  let policyActions = {};
  let ruleEntries = {};
  let selectedRule = "weekly";
  let activeView = "today";
  let activityFilter = "all";
  let selectedDate = null;
  let renderedRule;
  let ruleViewState;
  let usagePeriod = 7;
  let usageTimeline = new Map();
  let selectedUsageDay = null;
  let passcodesData = null;
  let redemptionsData = null;
  let codesFilter = "all";
  let singleDateMode = "today";
  let onetimeMinutes = 30;
  let onetimeCount = 1;
  let sessionIssuedCodes = [];
  let extendedActivity = null;
  let activityTotalCount = 0;
  let activityHasMore = false;
  let activitySearchQuery = "";
  let calendarCache = new Map();
  let calendarMeta = null;
  let calendarViewYear = 0;
  let pendingCalendarOption = null;
  let lastAutoRefreshAt = performance.now();
  let passcodeDigitsVisible = false;
  let editingPasscodeId = 0;
  let deletingPasscode = null;
  const expandedDays = new Map();

  function load(key) {
    try {
      return JSON.parse(localStorage.getItem(key));
    } catch {
      storageUnavailable = true;
      return null;
    }
  }

  function save(key, value) {
    try {
      if (value === null) localStorage.removeItem(key);
      else localStorage.setItem(key, JSON.stringify(value));
    } catch {
      storageUnavailable = true;
    }
  }

  const autoRefreshOptions = ["off", "30", "60"];
  const prefIds = {appearance: "appearance", mode: "mode", language: "language", autoRefresh: "auto-refresh"};
  const saved = load(PREFS_KEY);
  const prefs = {
    appearance: themes.includes(saved?.appearance) ? saved.appearance : "slate",
    mode: modes.includes(saved?.mode) ? saved.mode : "system",
    language: LAN_LANGUAGES.includes(saved?.language) ? saved.language : "zh-Hans",
    autoRefresh: autoRefreshOptions.includes(saved?.autoRefresh) ? saved.autoRefresh : "off"
  };
  const t = (key, values) => lanText(prefs.language, key, values);
  const minutes = value => Number.isFinite(value) && value >= 0 ? t("minutes", {value}) : t("unknown");

  function applyPrefs() {
    const root = document.documentElement;
    root.lang = prefs.language;
    root.dataset.appearance = prefs.appearance;
    root.dataset.colorMode = prefs.mode === "system" ? (systemDark.matches ? "dark" : "light") : prefs.mode;
    $("theme-switch").setAttribute("aria-pressed", String(root.dataset.colorMode === "dark"));
    for (const element of document.querySelectorAll("[data-i18n]")) {
      element.textContent = t(element.dataset.i18n);
    }
    for (const element of document.querySelectorAll("[data-label]")) {
      element.setAttribute("aria-label", t(element.dataset.label));
    }
    for (const [key, id] of Object.entries(prefIds)) $(id).value = prefs[key];
    for (const button of $("palettes").children) {
      button.setAttribute("aria-pressed", String(button.dataset.palette === prefs.appearance));
      button.setAttribute("aria-label", t(button.dataset.palette));
      const previewCanvas = button.querySelector("canvas");
      if (previewCanvas) drawLandscape(previewCanvas, button.dataset.palette, root.dataset.colorMode === "dark", false, false, false);
      const label = button.querySelector(".palette-label");
      if (label) label.textContent = t(button.dataset.palette);
    }
    render();
  }

  function validPairing(value) {
    return typeof value?.device_id === "string" && /^[a-z\d_-]{1,32}$/i.test(value.device_id) &&
      typeof value.remote_secret === "string" && /^[a-f\d]{32,64}$/i.test(value.remote_secret);
  }

  function activeDeviceId() {
    return pairing?.device_id ?? (session?.fromPin ? session.deviceId : null);
  }

  function hasAuth() {
    return Boolean(pairing || session?.fromPin);
  }

  function clearPinSession() {
    try {
      sessionStorage.removeItem(PIN_SESSION_KEY);
    } catch {
      // Ignore unavailable sessionStorage.
    }
  }

  function savePinSession() {
    if (!session?.fromPin) return;
    try {
      sessionStorage.setItem(PIN_SESSION_KEY, JSON.stringify({
        device_id: session.deviceId,
        id: session.id,
        key_hex: toHex(session.key),
        expiresAt: session.expiresAt,
        seq: session.seq,
        clockOffsetSec
      }));
    } catch {
      // Keep the temporary session in memory if sessionStorage is unavailable.
    }
  }

  function loadPinSession() {
    try {
      const value = JSON.parse(sessionStorage.getItem(PIN_SESSION_KEY));
      if (!value || typeof value.device_id !== "string" || !/^[a-z\d_-]{1,32}$/i.test(value.device_id) ||
          typeof value.id !== "string" || !/^[a-f\d]{32}$/i.test(value.id) ||
          typeof value.key_hex !== "string" || !/^[a-f\d]{64}$/i.test(value.key_hex) ||
          !Number.isSafeInteger(value.expiresAt) || !Number.isSafeInteger(value.seq) || value.seq < 0 ||
          typeof value.clockOffsetSec !== "number" || !Number.isFinite(value.clockOffsetSec)) {
        clearPinSession();
        return null;
      }
      if (wallTime() + value.clockOffsetSec >= value.expiresAt - 2) {
        clearPinSession();
        return null;
      }
      clockOffsetSec = value.clockOffsetSec;
      return {id: value.id, expiresAt: value.expiresAt, seq: value.seq,
        key: fromHex(value.key_hex), fromPin: true, deviceId: value.device_id};
    } catch {
      return null;
    }
  }

  function expirePinSession(notify = true) {
    clearPinSession();
    session = snapshot = pending = receipt = null;
    policyActions = {};
    ruleEntries = {};
    maintenance = false;
    connection = "unpaired";
    if (notify) notice = {key: "pinSessionExpired", tone: "warning"};
  }

  function readPairing() {
    const params = new URLSearchParams(location.hash.slice(1));
    if (["device_id", "remote_secret", "d", "k"].some(key => params.has(key))) {
      history.replaceState(null, "", location.pathname + location.search);
      const value = {device_id: params.get("device_id") ?? params.get("d"),
        remote_secret: params.get("remote_secret") ?? params.get("k")};
      if (validPairing(value)) {
        save(PAIRING_KEY, value);
        return value;
      }
      notice = {key: "invalidPairing", tone: "warning"};
    }
    const value = load(PAIRING_KEY);
    return validPairing(value) ? value : null;
  }

  class ApiError extends Error {
    constructor(status, data = {}) {
      super(data.reason || data.error?.reason || "LAN request failed");
      this.status = status;
      this.code = data.error_code ?? data.error?.code;
      this.retryAfter = data.retry_after;
    }
  }

  async function request(method, path, body, signedHeaders = {}) {
    const headers = {...signedHeaders};
    if (body !== undefined) headers["Content-Type"] = "application/json";
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 12000);
    try {
      const response = await fetch(path, {method, headers, body, signal: controller.signal,
        cache: "no-store", credentials: "omit", redirect: "error"});
      const data = await response.json();
      if (!response.ok) throw new ApiError(response.status, data);
      return {status: response.status, data};
    } finally {
      clearTimeout(timer);
    }
  }

  function updateClock(data, started = wallTime()) {
    if (!Number.isSafeInteger(data?.server_time) || data.server_time <= 0) throw new Error("Missing server clock");
    clockOffsetSec = data.server_time - (started + wallTime()) / 2;
  }

  async function handshake() {
    const challengeStart = wallTime();
    const {data: challenge} = await request("GET", API + "/challenge");
    updateClock(challenge, challengeStart);
    const {device_id, remote_secret} = pairing;
    const lanKey = deriveLanKey(remote_secret, device_id);
    const clientNonce = randomHex(16);
    const proof = computeSessionProof(lanKey, device_id, challenge.challenge_id, challenge.challenge, clientNonce);
    const sessionStart = wallTime();
    const {data} = await request("POST", API + "/session",
      JSON.stringify({device_id, challenge_id: challenge.challenge_id, client_nonce: clientNonce, proof}));
    updateClock(data, sessionStart);
    if (!/^[a-f\d]{32}$/i.test(data.session_id) || !Number.isSafeInteger(data.expires_at)) {
      throw new Error("Invalid session");
    }
    session = {id: data.session_id, expiresAt: data.expires_at, seq: 0,
      key: deriveSessionKey(lanKey, data.session_id, challenge.challenge, clientNonce)};
  }

  function sessionRejected(error) {
    return error.status === 401 && [600, 601, 602].includes(error.code);
  }

  async function signedRequest(method, path, action) {
    // An explicit auth rejection precedes enqueue. A missing response does not.
    const maxAttempts = pairing ? 2 : 1;
    for (let attempt = 0; attempt < maxAttempts; attempt += 1) {
      if (!pairing) {
        if (!session?.fromPin || wallTime() + clockOffsetSec >= session.expiresAt - 2) {
          expirePinSession();
          const expired = new ApiError(401, {error_code: 600, reason: "remote_auth_required"});
          expired.beforeSubmit = true;
          expired.pinExpired = true;
          throw expired;
        }
      } else {
        try {
          if (!session || wallTime() + clockOffsetSec >= session.expiresAt - 2) await handshake();
        } catch (error) {
          if (attempt === 0 && error.status === 401 && error.code === 602) continue;
          error.beforeSubmit = true;
          throw error;
        }
      }
      const timestamp = Math.floor(wallTime() + clockOffsetSec);
      const httpNonce = randomHex(8);
      let body;
      if (action) {
        let actionNonce;
        do { actionNonce = randomHex(8); } while (actionNonce === httpNonce);
        const seq = ++session.seq;
        if (session.fromPin) savePinSession();
        body = buildSignedActionBody(session.key, {device_id: activeDeviceId(),
          request_id: action.payload.request_id, timestamp, nonce: actionNonce, seq,
          expected_day_index: action.day, expected_rules_sha256: action.hash}, action.payload);
      }
      try {
        return await request(method, path, body, {
          "X-PlayWise-Session": session.id,
          "X-PlayWise-Timestamp": String(timestamp),
          "X-PlayWise-Nonce": httpNonce,
          "X-PlayWise-Signature": computeHttpSignature(session.key, method, path, timestamp, httpNonce, utf8(body ?? ""))
        });
      } catch (error) {
        if (sessionRejected(error)) {
          if (!pairing) {
            expirePinSession();
            error.pinExpired = true;
            throw error;
          }
          session = null;
          if (attempt === 0) continue;
        }
        throw error;
      }
    }
  }

  function reportError(error) {
    if (error.pinExpired) {
      notice = {key: "pinSessionExpired", tone: "warning"};
      return "pinSessionExpired";
    }
    if (error.code === 604) {
      const seconds = Number.isFinite(error.retryAfter) ? error.retryAfter : 60;
      lockUntil = performance.now() + Math.max(1, seconds) * 1000;
    }
    if (error.code === 607) maintenance = true;
    const key = Object.prototype.hasOwnProperty.call(LAN_MESSAGES, "error" + error.code)
      ? "error" + error.code : error instanceof ApiError ? "serverError" : "network";
    if (error.code !== 604) notice = {key, tone: [606, 607].includes(error.code) ? "warning" : "danger"};
    return key;
  }

  async function readUsageTimeline() {
    try {
      const {data} = await signedRequest("GET", API + "/usage-timeline");
      if (!data?.ok || !Array.isArray(data.days)) return;
      const map = new Map();
      for (const row of data.days) {
        if (!Number.isInteger(row?.day_index) || !Array.isArray(row.slots)) continue;
        map.set(row.day_index, {
          day_index: row.day_index,
          total_s: Number.isFinite(row.total_s) ? row.total_s : 0,
          unattributed_s: Number.isFinite(row.unattributed_s) ? row.unattributed_s : 0,
          slots: row.slots.filter(pair => Array.isArray(pair) && pair.length === 2 &&
            Number.isInteger(pair[0]) && pair[0] >= 0 && pair[0] < 48 &&
            Number.isFinite(pair[1]) && pair[1] > 0 && pair[1] <= 1800)
        });
      }
      usageTimeline = map;
    } catch {
      // Keep the dashboard usable if timeline data is unavailable on older addons.
    }
  }

  async function readPasscodes() {
    if (!canConnect()) return;
    try {
      const {data} = await signedRequest("GET", API + "/passcodes");
      if (!data?.ok || !Array.isArray(data.passcodes)) return;
      passcodesData = data;
      renderPasscodes();
    } catch {
      // Keep dashboard usable if addon predates passcodes API.
    }
  }

  async function readRedemptions() {
    if (!canConnect()) return;
    try {
      const {data} = await signedRequest("GET", API + "/redemptions?limit=50");
      if (!data?.ok || !Array.isArray(data.redemptions)) return;
      redemptionsData = data;
      renderOnetimeControls();
      renderRedemptions();
    } catch {
      // Keep dashboard usable if addon predates redemptions API.
    }
  }

  async function loadMoreActivity() {
    if (!canConnect() || busy) return;
    const currentOffset = extendedActivity ? extendedActivity.length : 0;
    try {
      const {data} = await signedRequest("GET", `${API}/activity?limit=80&offset=${currentOffset}`);
      if (!data?.ok || !Array.isArray(data.activity)) return;
      extendedActivity = extendedActivity ? [...extendedActivity, ...data.activity] : [...data.activity];
      activityTotalCount = Number.isInteger(data.total_count) ? data.total_count : extendedActivity.length;
      activityHasMore = Boolean(data.has_more);
      renderActivity();
    } catch {
      showToast("serverError", undefined, "warning");
    }
  }

  function buildCalendarLookup(yearsData) {
    const map = new Map();
    for (const yearObj of yearsData ?? []) {
      for (const h of yearObj.holidays ?? []) {
        for (let day = h.start_day; day <= h.end_day; day++) {
          map.set(day, {type: "statutory_holiday", name: h.name || "", covered: true});
        }
      }
      for (const day of yearObj.makeup_workdays ?? []) {
        map.set(day, {type: "makeup_workday", name: "", covered: true});
      }
    }
    return map;
  }

  function activeCalendarLookup() {
    const merged = new Map();
    for (const entry of calendarCache.values()) {
      for (const [day, info] of entry.lookup.entries()) merged.set(day, info);
    }
    return merged.size ? merged : null;
  }

  async function ensureCalendarData(year = 0, force = false) {
    if (!canConnect()) return;
    const targetYear = year || Number((dayIndexToDateStr(snapshot?.state.day_index) || "").slice(0, 4)) || 2026;
    if (!force && calendarCache.has(targetYear)) {
      if (activeView === "planner") renderCalendarPanel();
      return;
    }
    try {
      const path = year ? `${API}/calendars?year=${year}` : `${API}/calendars`;
      const {data} = await signedRequest("GET", path);
      if (!data?.ok || !Array.isArray(data.years)) return;
      calendarMeta = {
        active_option_id: data.active_option_id || "builtin-cn",
        active_source: data.active_source || "builtin",
        catalog_sha256: data.catalog_sha256 || "",
        options: Array.isArray(data.options) ? data.options : []
      };
      for (const yObj of data.years) {
        if (!Number.isInteger(yObj?.year)) continue;
        calendarCache.set(yObj.year, {raw: yObj, lookup: buildCalendarLookup([yObj])});
      }
      if (activeView === "planner" && snapshot) {
        renderCalendarPanel();
        selectDate(selectedDate ?? snapshot.state.day_index);
      }
    } catch {
      // Keep planner usable if addon predates calendars API.
    }
  }

  async function readDashboard({withTimeline = true} = {}) {
    const {data} = await signedRequest("GET", API + "/dashboard");
    if (!data.ok || !data.state || data.remote?.device_id !== activeDeviceId()) {
      throw new ApiError(503);
    }
    updateClock(data.remote);
    if (selectedDate === snapshot?.state.day_index) selectedDate = null;
    snapshot = data;
    snapshotAt = performance.now();
    syncRuleDrafts();
    connection = "connected";
    maintenance = false;
    lastAutoRefreshAt = performance.now();
    if (withTimeline) await readUsageTimeline();
  }

  async function refresh() {
    if (!canConnect() || busy) return;
    busy = true;
    if (!snapshot) connection = "connecting";
    notice = null;
    render();
    try {
      await readDashboard();
      if (activeView === "passcodes") {
        await readPasscodes();
        await readRedemptions();
      }
    } catch (error) {
      connection = error.pinExpired ? "unpaired" : "disconnected";
      reportError(error);
    } finally {
      busy = false;
      render();
    }
  }

  function canConnect() {
    return Boolean(cryptoReady && hasAuth() && performance.now() >= lockUntil);
  }

  function canAct() {
    const day = snapshot?.state.day_index;
    return canConnect() && !busy && !pending && !maintenance && connection === "connected" &&
      snapshotFresh() && !snapshot?.disable_flag_present &&
      Number.isInteger(day) && day > 0 && day <= 65535 && /^[a-f\d]{64}$/i.test(snapshot.rules_sha256);
  }

  function snapshotFresh() {
    return Boolean(snapshot && connection === "connected" && performance.now() - snapshotAt < STALE_MS);
  }

  function windowText(start, end) {
    const from = minutesToHHMM(start);
    const to = minutesToHHMM(end);
    return from && to ? `${from}–${to}` : t("unknown");
  }

  function showBadge(id, key, tone) {
    $(id).dataset.tone = tone;
    setText(id, t(key));
  }

  function formatDate(seconds, options) {
    if (!Number.isFinite(seconds) || seconds <= 0 || seconds > 8640000000000) return t("unknown");
    return new Date(seconds * 1000).toLocaleString(prefs.language, options);
  }

  function positiveId(value) {
    return Number.isSafeInteger(value) && value > 0;
  }

  function renderPolicies(state) {
    const bed = state.bedtime ?? {};
    const school = state.school ?? {};
    const eye = state.eye_care ?? {};
    const dock = state.dock ?? {};
    const skippedBed = bed.skipped_window?.available ? bed.skipped_window : bed.skipped ? bed : null;
    const bedWindow = bed.active ? bed : skippedBed;
    const bedActive = state.restriction_reasons?.bedtime;
    showBadge("bedtime-status", bedActive ? "restricted" : skippedBed ? "skipped" :
      bed.enabled ? "enabled" : bed.enabled === false ? "off" : "unknown",
    bedActive ? "night" : skippedBed ? "accent" : bed.enabled ? "success" : "");
    const clockWindow = bedWindow && windowText(bedWindow.start_minute, bedWindow.end_minute);
    setText("bedtime-detail", bedWindow
      ? bed.active ? t("currentWindow", {value: clockWindow}) : t("skipped") + " · " + clockWindow
      : bed.next_available ? t("nextWindow", {value: windowText(bed.next_start_minute, bed.next_end_minute)}) : t("noWindow"));
    const schoolWindow = school.current ?? school.skipped ?? school.next;
    showBadge("school-status", school.current ? "restricted" : school.skipped ? "skipped" :
      school.enabled ? "enabled" : school.enabled === false ? "off" : "unknown",
    school.current ? "danger" : school.skipped ? "accent" : school.enabled ? "success" : "");
    setText("school-detail", !schoolWindow ? t("noWindow") :
      school.skipped && schoolWindow === school.skipped ? t("skipped") + " · " + windowText(schoolWindow.start, schoolWindow.end) :
        t(school.current ? "currentWindow" : "nextWindow", {value: windowText(schoolWindow.start, schoolWindow.end)}));
    const eyePhase = ["off", "playing", "resting", "paused", "unknown"].includes(eye.phase) ? eye.phase : "unknown";
    showBadge("eye-status", eyePhase, {playing: "success", resting: "warning", paused: "accent"}[eyePhase] ?? "");
    renderEyeCountdown();
    showBadge("dock-status", dock.available ? (dock.waived_today ? "waived" :
      ["docked", "undocked"].includes(dock.operation_mode) ? dock.operation_mode : "unknown") : "unknown",
    dock.waived_today ? "success" : state.restriction_reasons?.dock ? "danger" : "accent");
    setText("dock-detail", dock.available ? [
      dock.waived_today ? t(dock.operation_mode ?? "unknown") : t("notWaived"),
      t("handheldRemaining", {value: !dock.undocked_limit_enabled ? t("unlimited") :
        dock.usage_available ? minutes(dock.remaining_minutes) : t("unknown")})
    ].join(" · ") : t("unknown"));
    const dockMeter = $("dock-meter");
    const dockTrack = dock.available && !dock.force_docked && dock.undocked_limit_enabled &&
      dock.usage_available && positiveId(dock.undocked_daily_minutes);
    dockMeter.hidden = !dockTrack;
    if (dockTrack) {
      const pct = Math.min(100, Math.max(0, Math.round(100 * (dock.remaining_minutes ?? 0) / dock.undocked_daily_minutes)));
      dockMeter.firstElementChild.style.width = `${pct}%`;
      dockMeter.classList.toggle("low", pct <= 20);
    }

    policyActions = {
      "bedtime-action": skippedBed && !bedActive
        ? ["clear_bedtime_skip", "window_instance_id", skippedBed.window_instance_id, "clear_bedtime_skip"]
        : bed.active
          ? ["skip_bedtime", "window_instance_id", bed.window_instance_id, "skip_bedtime"]
          : bed.enabled && bed.next_available && positiveId(bed.next_window_instance_id)
            ? ["skip_bedtime", "window_instance_id", bed.next_window_instance_id, "skip_bedtime_next"]
            : ["skip_bedtime", "window_instance_id", 0, "skip_bedtime"],
      "school-action": school.skipped && !school.current
        ? ["clear_school_skip", "window_instance_id", school.skipped.id, "clear_school_skip"]
        : school.current?.id
          ? ["skip_school", "window_instance_id", school.current.id, "skip_school"]
          : school.enabled && positiveId(school.next?.id)
            ? ["skip_school", "window_instance_id", school.next.id, "skip_school_next"]
            : ["skip_school", "window_instance_id", 0, "skip_school"],
      "eye-action": ["skip_eye_care_break", "break_id", eye.phase === "resting" ? eye.break_id : 0, "skip_eye_care_break"],
      "dock-action": ["waive_dock_policy_today", "expected_day_index",
        dock.available && (dock.force_docked || dock.undocked_limit_enabled) && !dock.waived_today ? state.day_index : 0, "waive_dock_policy_today"]
    };
    for (const [id, [, , value, labelKey]] of Object.entries(policyActions)) {
      setText(id, t(labelKey));
      $(id).hidden = !positiveId(value);
    }
    const auto = state.autonomy ?? {};
    const autoStrip = $("autonomy-strip");
    const autoMins = auto.daily_buffer_minutes ?? 0;
    autoStrip.hidden = autoMins <= 0;
    if (!autoStrip.hidden) {
      const statusKey = auto.claimed_today ? "bufferClaimed" : auto.available ? "bufferAvailable" : "bufferUnavailable";
      const tone = auto.claimed_today ? "accent" : auto.available ? "success" : "warning";
      showBadge("autonomy-strip-badge", statusKey, tone);
      setText("autonomy-strip-detail", t("bufferPreview", {value: minutes(autoMins)}));
    }
  }

  function eyeSeconds() {
    const reported = snapshot?.state.eye_care?.rest_remaining_seconds;
    return Number.isFinite(reported) && reported >= 0 ? Math.max(0, reported - Math.floor((performance.now() - snapshotAt) / 1000)) : null;
  }

  function renderEyeCountdown() {
    const eye = snapshot?.state.eye_care;
    const meter = $("eye-meter");
    if (!eye) {
      meter.hidden = true;
      return setText("eye-detail", t("unknown"));
    }
    const seconds = snapshotFresh() ? eyeSeconds() : null;
    if (eye.phase === "resting") {
      const value = seconds > 0 ? `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}` : t("unknown");
      const totalSeconds = positiveId(eye.rest_minutes) ? eye.rest_minutes * 60 : 0;
      meter.hidden = !(seconds !== null && totalSeconds > 0);
      if (!meter.hidden) {
        meter.firstElementChild.style.width = `${Math.min(100, Math.max(0, Math.round(100 * seconds / totalSeconds)))}%`;
        meter.classList.add("resting");
      }
      return setText("eye-detail", t("restRemaining", {value}));
    }
    meter.classList.remove("resting");
    meter.hidden = !(eye.enabled && positiveId(eye.play_minutes) && Number.isFinite(eye.used_minutes));
    if (!meter.hidden) {
      meter.firstElementChild.style.width = `${Math.min(100, Math.max(0, Math.round(100 * eye.used_minutes / eye.play_minutes)))}%`;
    }
    setText("eye-detail", eye.enabled ? t("cycle", {used: minutes(eye.used_minutes), total: minutes(eye.play_minutes)}) : t("off"));
  }

  function renderAddPreview() {
    const input = $("custom-minutes");
    const amount = input.valueAsNumber;
    for (const button of document.querySelectorAll("[data-add]")) {
      button.setAttribute("aria-pressed", String(Number(button.dataset.add) === amount));
    }
    const {state, rules_summary: rules} = snapshot;
    const today = rules?.today ?? state.forecast?.[0];
    const used = state.played_minutes;
    const unlimited = [2, "unlimited"].includes(today?.mode);
    let message = "";
    const sim = $("add-sim");
    sim.hidden = true;
    if (!snapshotFresh() || !input.validity.valid) {
      message = "";
    } else if (Object.keys(reasonTones).some(key => key !== "daily_allowance" && state.restriction_reasons?.[key])) {
      message = t("addBlocked");
    } else if (unlimited) {
      message = t("replaceUnlimited");
    } else if (state.played_minutes_available && Number.isInteger(used) && used >= 0 &&
        Number.isInteger(today?.minutes) && today.minutes >= 0 && today.minutes <= 1440) {
      const limit = Math.min(1440, Math.max(today.minutes, used) + amount);
      const beforeRem = Math.max(0, today.minutes - used);
      const afterRem = Math.max(0, limit - used);
      message = t("addEstimate", {before: minutes(beforeRem), after: minutes(afterRem)});
      const total = Math.max(1, limit);
      const usedPct = Math.min(100, (used / total) * 100);
      const remPct = Math.min(100 - usedPct, (beforeRem / total) * 100);
      const deltaPct = Math.max(0, 100 - usedPct - remPct);
      sim.children[0].style.width = `${usedPct.toFixed(1)}%`;
      sim.children[1].style.width = `${remPct.toFixed(1)}%`;
      sim.children[2].style.width = `${deltaPct.toFixed(1)}%`;
      sim.hidden = false;
    }
    setText("add-preview", message);
  }

  function syncLimitPresets() {
    const val = $("limit-minutes").valueAsNumber;
    for (const button of document.querySelectorAll("[data-limit]")) {
      button.setAttribute("aria-pressed", String(Number(button.dataset.limit) === val));
    }
  }

  function slotTimeLabel(slotIndex) {
    const mins = slotIndex * 30;
    return `${String(Math.floor(mins / 60)).padStart(2, "0")}:${String(mins % 60).padStart(2, "0")}`;
  }

  function extractTimelineSpans(slotMap) {
    const spans = [];
    let i = 0;
    while (i < 48) {
      if (!slotMap.get(i)) { i++; continue; }
      const start = i;
      let active = 0;
      while (i < 48 && slotMap.get(i)) {
        active += slotMap.get(i);
        i++;
      }
      spans.push({start, end: i, minutes: Math.max(1, Math.round(active / 60))});
    }
    return spans;
  }

  function renderDayTimeline(container, day) {
    container.replaceChildren();
    const date = dayIndexToDateStr(day);
    const entry = usageTimeline.get(day);
    const heading = element("div", "card-heading", [
      element("h4", "", `${date ? date + " · " : ""}${t("timelineTitle")}`)
    ]);
    if (entry && entry.unattributed_s >= 60) {
      heading.append(element("span", "badge", t("timelineUnattributed", {value: Math.floor(entry.unattributed_s / 60)})));
    }
    container.append(heading);
    if (!entry || !entry.slots.length) {
      container.append(element("p", "quiet timeline-empty", t("timelineNoData")));
      return;
    }
    const slotMap = new Map(entry.slots);
    const detail = element("p", "timeline-detail quiet");
    detail.setAttribute("aria-live", "polite");
    const grid = element("div", "timeline-grid");
    let firstActive = null;
    for (let s = 0; s < 48; s++) {
      const sec = slotMap.get(s) ?? 0;
      const mins = Math.round(sec / 60);
      const start = slotTimeLabel(s);
      const end = slotTimeLabel(s + 1);
      const night = s < 12 || s >= 44;
      const desc = t("timelineSlotDetail", {start, end, value: mins});
      const cell = document.createElement("button");
      cell.type = "button";
      cell.className = "timeline-slot";
      cell.dataset.night = String(night);
      cell.dataset.active = String(sec > 0);
      cell.setAttribute("aria-label", desc);
      cell.title = desc;
      const fill = document.createElement("span");
      fill.className = "timeline-fill";
      fill.style.setProperty("--amount", `${sec > 0 ? Math.max(8, Math.round(100 * sec / 1800)) : 0}%`);
      cell.append(fill);
      cell.addEventListener("click", () => {
        for (const child of grid.children) child.setAttribute("aria-pressed", String(child === cell));
        detail.textContent = desc;
      });
      grid.append(cell);
      if (sec > 0 && !firstActive) firstActive = {cell, desc};
    }
    const axis = element("div", "timeline-axis", ["00:00", "06:00", "12:00", "18:00", "24:00"]
      .map(label => element("small", "", label)));
    const spans = extractTimelineSpans(slotMap);
    const spanList = element("div", "timeline-spans", [
      element("small", "quiet", t("timelineSpans") + "："),
      ...spans.map(sp => element("span", "badge",
        `${slotTimeLabel(sp.start)}–${slotTimeLabel(sp.end)} · ${minutes(sp.minutes)}`))
    ]);
    if (firstActive) {
      firstActive.cell.setAttribute("aria-pressed", "true");
      detail.textContent = firstActive.desc;
    }
    container.append(grid, axis, detail, spanList);
    if (snapshot?.rules_summary && dayIndexToDateStr(day)) {
      const rules = draftFromSnapshot(snapshot);
      const calHit = activeCalendarLookup()?.get(day);
      const overlayTrack = element("div", "timeline-schedule-overlay");
      overlayTrack.setAttribute("aria-hidden", "true");
      const addSeg = (cls, start, end) => {
        if (end <= start) return;
        const seg = element("span", cls);
        seg.style.left = `${(start / 14.4).toFixed(2)}%`;
        seg.style.width = `${((end - start) / 14.4).toFixed(2)}%`;
        overlayTrack.append(seg);
      };
      const isToday = day === snapshot.state.day_index;
      const dType = (isToday && snapshot.state.calendar_day_type) || calHit?.type || "ordinary";
      const dCov = Boolean((isToday && snapshot.state.calendar_covered) || calHit?.covered);
      if (rules.school.enabled) {
        const sWin = resolveSchoolForDay(rules.school, day, dCov, dType).windows;
        for (const [s, e] of sWin) addSeg("lesson", s, e);
      }
      if (rules.bedtime.enabled) {
        const prevB = resolveBedtimeForStartDay(rules.bedtime, day - 1, false, "ordinary").window;
        if (prevB?.enabled && prevB.end_minute < prevB.start_minute) addSeg("night", 0, prevB.end_minute);
        const curB = resolveBedtimeForStartDay(rules.bedtime, day, dCov, dType).window;
        if (curB?.enabled) addSeg("night", curB.start_minute, curB.end_minute < curB.start_minute ? 1440 : curB.end_minute);
      }
      if (overlayTrack.childElementCount) {
        container.append(element("div", "timeline-overlay-row", [
          element("small", "quiet", t("overlayTrackLabel")), overlayTrack
        ]));
      }
    }
  }

  function renderUsageInsights(today, data) {
    const box = $("usage-insights");
    if (!box) return;
    if (!data || !dayIndexToDateStr(today)) {
      box.hidden = true;
      return;
    }
    const series = data.direct.some(v => v !== null) ? data.direct : data.estimate;
    const recent7 = series.slice(-7).filter(v => v !== null);
    const prev7 = series.slice(-14, -7).filter(v => v !== null);
    let trendVal = t("insightNoPrev");
    if (recent7.length && prev7.length) {
      const rSum = recent7.reduce((a, b) => a + b, 0);
      const pSum = prev7.reduce((a, b) => a + b, 0);
      const diff = rSum - pSum;
      if (diff === 0) trendVal = t("insightEqual");
      else if (pSum > 0) {
        const pct = Math.round(100 * diff / pSum);
        trendVal = `${diff > 0 ? "+" : ""}${diff} ${t("minuteUnit")} (${pct > 0 ? "+" : ""}${pct}%)`;
      } else {
        trendVal = `${diff > 0 ? "+" : ""}${diff} ${t("minuteUnit")}`;
      }
    }
    const workVals = [], restVals = [];
    for (let i = 0; i < series.length; i++) {
      if (series[i] === null) continue;
      const wd = weekdayFromDayIndex(today - 29 + i);
      if (wd === 0 || wd === 6) restVals.push(series[i]);
      else workVals.push(series[i]);
    }
    const avg = arr => arr.length ? minutes(Math.round(arr.reduce((a, b) => a + b, 0) / arr.length)) : t("unknown");
    const targetDay = Number.isInteger(selectedUsageDay) && selectedUsageDay <= today ? selectedUsageDay : today;
    const tl = usageTimeline.get(targetDay);
    let nightText = t("unknown");
    if (tl && tl.slots.length) {
      let totalS = 0, nightS = 0;
      for (const [s, sec] of tl.slots) {
        totalS += sec;
        if (s < 12 || s >= 44) nightS += sec;
      }
      if (totalS > 0) nightText = `${Math.round(100 * nightS / totalS)}% (${minutes(Math.round(nightS / 60))})`;
    }
    box.replaceChildren(
      element("div", "insight-pill", [element("small", "quiet", t("insightTrendLabel")), element("strong", "", trendVal)]),
      element("div", "insight-pill", [element("small", "quiet", t("insightWorkRestLabel")), element("strong", "", `${avg(workVals)} / ${avg(restVals)}`)]),
      element("div", "insight-pill", [element("small", "quiet", t("insightNightLabel")), element("strong", "", nightText)])
    );
    box.hidden = false;
  }

  function renderUsage() {
    const root = $("trends");
    const today = snapshot.state.day_index;
    const data = usageSeries(snapshot);
    root.replaceChildren();
    $("week-range").setAttribute("aria-pressed", String(usagePeriod === 7));
    $("month-range").setAttribute("aria-pressed", String(usagePeriod === 30));
    if (!dayIndexToDateStr(today) || !data) {
      root.append(element("p", "quiet", t("usageUnavailable")));
      return;
    }
    const targetDay = Number.isInteger(selectedUsageDay) &&
      selectedUsageDay <= today && today - selectedUsageDay < usagePeriod ? selectedUsageDay : today;
    let renderedTimeline = false;
    for (const source of ["direct", "estimate"]) {
      const values = data[source].slice(-usagePeriod);
      const known = values.filter(n => n !== null);
      if (!known.length) continue;
      const heading = element("div", "card-heading", [element("h3", "", t(source === "direct" ? "directUsage" : "estimatedUsage")),
        element("small", "quiet", t("knownDays", {count: known.length, days: usagePeriod}))]);
      const chart = element("div", usagePeriod === 7 ? "usage-week" : "usage-month");
      const max = Math.max(1, ...known);
      const total = known.reduce((sum, value) => sum + value, 0);
      const mean = total / known.length;
      if (usagePeriod === 7) chart.style.setProperty("--mean", `${Math.min(100, 100 * mean / max).toFixed(1)}%`);
      const stats = element("dl", "usage-stats", [
        ["usageTotal", total], ["usageMean", Math.round(mean)], ["usagePeak", Math.max(...known)]
      ].map(([label, value]) => element("div", "", [element("dt", "", t(label)), element("dd", "", minutes(value))])));
      const detail = element("p", "usage-detail");
      detail.setAttribute("aria-live", "polite");
      const timelineBox = !renderedTimeline ? element("section", "usage-timeline") : null;
      if (timelineBox) renderedTimeline = true;
      for (const [index, value] of values.entries()) {
        const day = today - usagePeriod + index + 1;
        const date = dayIndexToDateStr(day);
        if (!date) continue;
        const description = date + " · " + (value === null ? t("missingDay") : minutes(value));
        const show = () => {
          selectedUsageDay = day;
          for (const child of chart.children) child.setAttribute("aria-pressed", String(child === button));
          detail.textContent = description;
          if (timelineBox) renderDayTimeline(timelineBox, day);
        };
        const button = ruleButton("", show);
        button.setAttribute("aria-label", description);
        button.title = description;
        button.classList.toggle("missing", value === null);
        if (usagePeriod === 30 && value !== null) {
          const ratio = value / max;
          button.dataset.level = value === 0 ? "0" : ratio < 0.28 ? "1" : ratio < 0.56 ? "2" : ratio < 0.82 ? "3" : "4";
        }
        const bar = element("span", "usage-bar");
        bar.style.setProperty("--amount", `${100 * (value ?? 0) / max}%`);
        const label = usagePeriod === 7 ? date.slice(5).replace("-", "/") : date.slice(-2);
        button.append(element("strong", "", value === null ? "—" : String(value)), bar, element("small", "", label));
        chart.append(button);
        if (day === targetDay) show();
      }
      const children = [heading, stats, chart, detail];
      if (timelineBox) children.push(timelineBox);
      root.append(element("section", "series", children));
    }
    if (!root.childElementCount) root.append(element("p", "quiet", t("noUsage")));
    else root.append(element("p", "quiet usage-note", t("usageNote")));
    renderUsageInsights(today, data);
  }

  function renderDashboard() {
    const {state} = snapshot;
    const flags = {...state.restriction_reasons, disabled: snapshot.disable_flag_present};
    const activeReasons = Object.keys(reasonTones).filter(key => flags[key]);
    const restricted = state.restricted_now === 1 || state.restricted_now === true || activeReasons.length > 0;
    const available = state.restricted_now === 0 || state.restricted_now === false;
    showBadge("availability", restricted ? "restricted" : available ? "available" : "unknown",
      restricted ? "danger" : available ? "success" : "warning");
    $("reasons").replaceChildren(...activeReasons.map(key => {
      const tag = document.createElement("li");
      tag.className = "badge";
      tag.dataset.tone = reasonTones[key];
      tag.textContent = t(key);
      return tag;
    }));
    const today = snapshot.rules_summary?.today ?? state.forecast?.[0];
    const unlimited = today?.mode === 2 || today?.mode === "unlimited" ||
      (!today && state.unrestricted_today === 1);
    const exhausted = !unlimited && (flags.daily_allowance ||
      (state.remaining_available && state.remaining_minutes === 0 && !activeReasons.length));
    const known = state.remaining_available && Number.isFinite(state.remaining_minutes) &&
      state.remaining_minutes >= 0 && !(state.remaining_minutes === 0 && activeReasons.some(key => key !== "daily_allowance"));
    const numeric = !unlimited && !exhausted && known;
    $("balance").toggleAttribute("data-numeric", numeric);
    setText("balance", unlimited ? t("unlimited") : exhausted ? t("exhausted") : numeric ? String(state.remaining_minutes) : t("unknown"));
    setText("balance-unit", numeric ? t("minuteUnit") : "");
    const meter = $("quota-meter");
    meter.hidden = !(numeric || exhausted) || !positiveId(today?.minutes);
    if (!meter.hidden) {
      const fraction = exhausted ? 0 : Math.min(1, state.remaining_minutes / today.minutes);
      meter.firstElementChild.style.width = `${fraction * 100}%`;
      meter.classList.toggle("low", fraction <= .2);
    }
    const nightScene = document.documentElement.dataset.colorMode === "dark" || flags.bedtime;
    drawLandscape($("scene"), prefs.appearance, {
      night: nightScene,
      resting: flags.eye_care || flags.bedtime,
      school: flags.school,
      dock: flags.dock
    });
    setLandscapeAnimation($("scene"), !reducedMotion.matches && activeView === "today");
    renderAddPreview();
    syncLimitPresets();
    const date = dayIndexToDateStr(state.day_index);
    setText("console-date", date ? date + " · " + t("weekday" + weekdayFromDayIndex(state.day_index)) : "");
    setText("today-quota", unlimited ? t("unlimited") : minutes(today?.minutes));
    setText("used", state.played_minutes_available ? minutes(state.played_minutes) : t("unknown"));
    setText("source", t(today?.rule_source ?? state.rule_source ?? "unknown"));
    setText("updated", formatDate(snapshot.remote.server_time, {hour: "2-digit", minute: "2-digit", second: "2-digit"}));
    $("temp-unlock-notice").hidden = !(state.temporary_unlocked_available && state.temporary_unlocked);
    $("calendar-warning-notice").hidden = !state.calendar_update_warning;
    renderPolicies(state);
    renderUsage();
    renderActivity();
  }

  function formatActivityLabel(record) {
    const key = activityNames[record.action] || record.action;
    const baseLabel = Object.prototype.hasOwnProperty.call(LAN_MESSAGES, key) ? t(key) : t("otherActivity");
    const label = record.label ? baseLabel + " · " + record.label : baseLabel;
    return Number.isFinite(record.minutes) && record.minutes > 0 ? label + " · " + minutes(record.minutes) : label;
  }

  function renderActivity() {
    for (const button of $("activity-filters").querySelectorAll("button[data-activity-filter]")) {
      button.setAttribute("aria-pressed", String(button.dataset.activityFilter === activityFilter));
    }
    const baseList = extendedActivity !== null ? extendedActivity :
      (Array.isArray(snapshot?.activity) ? snapshot.activity.slice().reverse() : []);
    const q = activitySearchQuery.trim().toLowerCase();
    const filtered = baseList.filter(record => {
      if (activityFilter !== "all" && activityCategory(record.action) !== activityFilter) return false;
      if (!q) return true;
      const text = (formatActivityLabel(record) + " " + formatDate(record.occurred_at, {month: "short", day: "numeric", hour: "2-digit", minute: "2-digit"})).toLowerCase();
      return text.includes(q);
    });
    const empty = $("no-activity");
    empty.hidden = filtered.length > 0;
    if (filtered.length === 0) {
      empty.textContent = t(baseList.length === 0 ? "noActivity" : "noActivityInFilter");
    }
    $("activity-list").replaceChildren(...filtered.map(record => {
      const row = document.createElement("li");
      row.dataset.kind = activityKind(record.action);
      const name = document.createElement("strong");
      const time = document.createElement("time");
      name.textContent = formatActivityLabel(record);
      time.textContent = formatDate(record.occurred_at, {month: "short", day: "numeric", hour: "2-digit", minute: "2-digit"});
      row.append(name, time);
      return row;
    }));
    const moreBtn = $("activity-load-more");
    moreBtn.hidden = extendedActivity === null ? baseList.length < 30 : !activityHasMore;
    moreBtn.disabled = !canConnect() || busy;
    const metaEl = $("activity-meta");
    if (extendedActivity !== null) {
      metaEl.textContent = t("activityLoadedCount", {shown: extendedActivity.length, total: activityTotalCount});
    } else {
      metaEl.textContent = "";
    }
  }

  function renderStatus() {
    const seconds = Math.max(0, Math.ceil((lockUntil - performance.now()) / 1000));
    $("lock").hidden = seconds === 0;
    if (seconds) setText("lock", t("error604", {seconds}));
    $("refresh").disabled = !canConnect() || busy;
    $("pair-submit").disabled = !cryptoReady || busy || seconds > 0;
    $("pin-submit").disabled = !cryptoReady || busy || seconds > 0;
    $("forget").disabled = !hasAuth() || busy;
    $("check-receipt").disabled = !canConnect() || busy;
    const locked = !canAct();
    $("action-fields").disabled = $("limit-fields").disabled = locked;
    for (const id of Object.keys(policyActions)) {
      $(id).disabled = locked || $(id).hidden || (id === "eye-action" && eyeSeconds() === 0);
    }
    const stale = snapshot && !snapshotFresh();
    const banner = notice ?? (maintenance ? {key: "error607", tone: "warning"} : stale ? {key: "stale", tone: "warning"} : null);
    $("notice").hidden = !banner;
    if (banner) {
      $("notice").dataset.tone = banner.tone;
      const label = t(banner.key);
      if ($("notice").textContent !== label) setText("notice", label);
    }
    if (session?.fromPin && connection === "connected") {
      const leftSec = Math.max(0, Math.ceil(session.expiresAt - (wallTime() + clockOffsetSec)));
      const mm = String(Math.floor(leftSec / 60)).padStart(2, "0");
      const ss = String(leftSec % 60).padStart(2, "0");
      setText("connection-label", `${t(connection)} · ${t("pinCountdown", {time: `${mm}:${ss}`})}`);
      $("connection").dataset.tone = leftSec < 120 ? "warning" : "success";
    } else {
      setText("connection-label", t(connection));
      $("connection").dataset.tone = {connected: "success", connecting: "accent", disconnected: "warning"}[connection] ?? "";
    }
    const viewState = [snapshotFresh(), busy, canAct()];
    if (viewState.some((value, i) => value !== ruleViewState?.[i])) {
      ruleViewState = viewState;
      if (snapshot) renderAddPreview();
      if (activeView === "rules" && snapshot) renderRuleStatus();
    }
  }

  function render() {
    $("self-test").hidden = cryptoReady;
    $("random").hidden = !randomStatus.fallback;
    $("storage").hidden = !storageUnavailable;
    $("welcome").hidden = hasAuth();
    $("dashboard").hidden = !snapshot;
    $("disabled").hidden = !snapshot?.disable_flag_present;
    setText("connected-device", activeDeviceId() ?? "");
    const forgetKey = !pairing && session?.fromPin ? "logoutTemp" : "forget";
    $("forget").dataset.i18n = forgetKey;
    setText("forget", t(forgetKey));
    setText("connection-label", t(connection));
    $("connection").dataset.tone = {connected: "success", connecting: "accent", disconnected: "warning"}[connection] ?? "";
    setText("refresh-label", t(busy && !pending ? "refreshing" : "refresh"));
    $("refresh").toggleAttribute("data-busy", busy && !pending);
    $("receipt").hidden = !receipt;
    $("receipt").dataset.tone = receipt?.key === "success" ? "success" : pending ? "warning" : "danger";
    $("apply-add").textContent = t(busy && pending?.payload.type === "add_today_minutes" ? "pending" : "confirmAdd");
    $("check-receipt").hidden = !pending || busy;
    if (receipt) setText("receipt-text", t(ruleActionLabels[receipt.type] ?? receipt.type) + " · " + t(receipt.key,
      {seconds: Math.max(0, Math.ceil((lockUntil - performance.now()) / 1000))}));
    if (snapshot) renderDashboard();
    renderRuleView();
    renderStatus();
  }

  function showToast(key, values, tone = "success") {
    const toast = $("toast");
    clearTimeout(toastTimer);
    toast.dataset.tone = tone;
    toast.textContent = t(key, values);
    toast.hidden = false;
    toastTimer = setTimeout(() => { toast.hidden = true; }, 3500);
  }

  function getReceipt(response, action) {
    const {data, status} = response;
    const id = action.payload.request_id;
    if (status === 202 && data.ok && data.status === "pending" && data.request_id === id) return null;
    const result = data.receipt ?? data.result;
    if (status !== 200 || !data.ok || data.status !== "ready" ||
      (data.request_id !== undefined && data.request_id !== id) ||
      result?.request_id !== id || result.type !== action.payload.type || !["ok", "error"].includes(result.status)) {
      throw new Error("Invalid action receipt");
    }
    return result;
  }

  async function pollReceipt(action, immediate = false) {
    for (const delay of immediate ? [0, 1000, 2000, 4000] : [500, 1000, 2000, 4000]) {
      if (delay) await sleep(delay);
      try {
        const response = await signedRequest("GET", API + "/results/" + action.payload.request_id);
        const result = getReceipt(response, action);
        if (result) return result;
      } catch (error) {
        if (error.status !== 404) throw error;
      }
    }
    return null;
  }

  async function finishAction(action, result) {
    if (!result) {
      receipt = {type: action.payload.type, key: "receiptUnknown"};
      return;
    }
    pending = null;
    const code = result.error?.code;
    if (result.status === "error" && code === 606) {
      flagRuleConflict(action);
    } else if (result.status === "ok" && action.kind) {
      const entry = ruleEntries[action.kind];
      entry.original = JSON.stringify(entry.draft);
      entry.conflict = false;
    } else if (result.status === "ok" && action.payload.type === "issue_offline_code" && result.issued) {
      const info = result.issued;
      if (Array.isArray(info.codes)) {
        const added = info.codes.map(code => ({
          code, minutes: info.minutes, day_index: info.day_index, issued_at: Math.floor(wallTime())
        }));
        sessionIssuedCodes = [...added, ...sessionIssuedCodes].slice(0, 20);
      }
      if (info.day_index === snapshot?.state.day_index && redemptionsData) {
        redemptionsData.issued_today_count = info.issued_count;
        redemptionsData.max_add_minutes = info.max_add_minutes;
      }
      renderOnetimeControls();
    } else if (result.status === "ok" && action.payload.type === "activate_holiday_calendar") {
      calendarCache.clear();
    }
    const key = result.status === "ok" ? "success" :
      Object.prototype.hasOwnProperty.call(LAN_MESSAGES, "error" + code) ? "error" + code : "serverError";
    receipt = {type: action.payload.type, key};
    if (result.status === "ok") showToast(key);
    try {
      const type = action.payload.type;
      const isPasscode = type === "upsert_daily_passcode" ||
        type === "set_daily_passcode_enabled" ||
        type === "delete_daily_passcode";
      const isIssue = type === "issue_offline_code";
      const isCalendar = type === "activate_holiday_calendar";
      await readDashboard({withTimeline: !isPasscode && !isIssue && !isCalendar && activeView === "today"});
      if (isPasscode) {
        await readPasscodes();
      } else if (isCalendar && result.status === "ok" && activeView === "planner") {
        await ensureCalendarData(calendarViewYear, true);
      }
    } catch (error) {
      if (!error.pinExpired) connection = "disconnected";
      reportError(error);
    }
  }

  async function submitAction(type, payload = {}, kind = null) {
    const allowWhenDisabled = type === "set_daily_passcode_enabled" && payload.enabled === false;
    const day = snapshot?.state.day_index;
    const canSubmit = allowWhenDisabled
      ? (canConnect() && !busy && !pending && !maintenance && connection === "connected" &&
         snapshotFresh() && Number.isInteger(day) && day > 0 && day <= 65535)
      : canAct();
    if (!canSubmit) return;
    busy = true;
    notice = null;
    const action = {day: snapshot.state.day_index, hash: snapshot.rules_sha256, kind,
      payload: {version: 1, request_id: "lan-" + randomHex(16), type,
        created_at: Math.floor(wallTime() + clockOffsetSec), payload}};
    if (kind) action.payload.expected_rules_sha256 = action.hash;
    pending = action;
    receipt = {type, key: "pending"};
    render();
    try {
      let result;
      try {
        const response = await signedRequest("POST", API + "/actions", action);
        result = getReceipt(response, action);
      } catch (error) {
        // An explicit protocol rejection permits a new user decision. A lost
        // response or persistence failure may follow an accepted enqueue.
        if (error.beforeSubmit || (error.status >= 400 && error.status < 500) || error.code === 607) {
          pending = null;
          const key = error.code === 101 && type === "set_today_limit" && payload.minutes === 0
            ? "zeroLimit" : reportError(error);
          receipt = error.pinExpired ? null : {type, key};
          if (sessionRejected(error) && !error.pinExpired) connection = "disconnected";
          if (error.code === 606 || error.code === 103) {
            if (error.code === 606) flagRuleConflict(action);
            connection = "disconnected";
            render();
            try {
              await readDashboard();
              if (error.code === 606) {
                notice = {key: "conflictRefreshed", tone: "warning"};
                receipt = {type, key: "conflictRefreshed"};
              }
            } catch {
              // Keep the original conflict visible until a fresh read succeeds.
            }
          }
          return;
        }
      }
      await finishAction(action, result ?? await pollReceipt(action));
    } catch (error) {
      reportError(error);
      receipt = error.pinExpired ? null : {type, key: "receiptUnknown"};
    } finally {
      busy = false;
      render();
    }
  }

  async function checkReceipt() {
    if (!pending || busy || !canConnect()) return;
    busy = true;
    const action = pending;
    receipt = {type: action.payload.type, key: "pending"};
    notice = null;
    render();
    try {
      await finishAction(action, await pollReceipt(action, true));
    } catch (error) {
      reportError(error);
      receipt = error.pinExpired ? null : {type: action.payload.type, key: "receiptUnknown"};
    } finally {
      busy = false;
      render();
    }
  }

  function resetPairing(value) {
    $("custom-minutes").value = "15";
    $("limit-minutes").value = "";
    $("pin-input").value = "";
    $("pin-error").hidden = true;
    expandedDays.clear();
    clearPinSession();
    pairing = value;
    session = snapshot = receipt = pending = notice = null;
    policyActions = {};
    ruleEntries = {};
    selectedRule = "weekly";
    activeView = "today";
    selectedDate = null;
    passcodesData = null;
    redemptionsData = null;
    codesFilter = "all";
    singleDateMode = "today";
    onetimeMinutes = 30;
    onetimeCount = 1;
    sessionIssuedCodes = [];
    extendedActivity = null;
    activityTotalCount = 0;
    activityHasMore = false;
    activitySearchQuery = "";
    if ($("activity-search")) $("activity-search").value = "";
    calendarCache.clear();
    calendarMeta = null;
    calendarViewYear = 0;
    pendingCalendarOption = null;
    passcodeDigitsVisible = false;
    editingPasscodeId = 0;
    deletingPasscode = null;
    maintenance = false;
    connection = value ? "connecting" : "unpaired";
    save(PAIRING_KEY, pairing);
    render();
  }

  async function submitPinLogin(event) {
    event.preventDefault();
    if ($("pin-submit").disabled || busy) return;
    const field = $("pin-input");
    const pin = field.value.trim();
    if (!/^\d{4,64}$/.test(pin)) {
      $("pin-error").hidden = false;
      setText("pin-error", t("invalidPin"));
      field.focus();
      return;
    }
    field.value = "";
    busy = true;
    notice = null;
    $("pin-error").hidden = true;
    render();
    try {
      const started = wallTime();
      const {data} = await request("POST", API + "/pin-session", JSON.stringify({pin}));
      if (typeof data.device_id !== "string" || !/^[a-z\d_-]{1,32}$/i.test(data.device_id) ||
          !/^[a-f\d]{32}$/i.test(data.session_id) || !/^[a-f\d]{64}$/i.test(data.session_key) ||
          !Number.isSafeInteger(data.expires_at)) {
        throw new ApiError(503);
      }
      updateClock(data, started);
      session = {id: data.session_id, expiresAt: data.expires_at, seq: 0,
        key: fromHex(data.session_key), fromPin: true, deviceId: data.device_id};
      savePinSession();
      connection = "connecting";
      await readDashboard();
    } catch (error) {
      clearPinSession();
      session = snapshot = null;
      connection = "unpaired";
      if (error.code === 601) {
        $("pin-error").hidden = false;
        setText("pin-error", t("pinWrong"));
      } else if (error.code === 101) {
        $("pin-error").hidden = false;
        setText("pin-error", t("invalidPin"));
      } else if (error.status === 503 && error.message === "pin_login_unavailable") {
        $("pin-error").hidden = false;
        setText("pin-error", t("pinUnavailable"));
      } else if (error.code === 604) {
        reportError(error);
        const seconds = Math.max(1, Math.ceil((lockUntil - performance.now()) / 1000));
        $("pin-error").hidden = false;
        setText("pin-error", t("error604", {seconds}));
      } else {
        reportError(error);
      }
    } finally {
      busy = false;
      render();
    }
  }

  function showDialog(dialog) {
    if (typeof dialog.showModal === "function") dialog.showModal();
    else dialog.setAttribute("open", "");
  }

  function closeDialog(dialog) {
    if (typeof dialog.close === "function") dialog.close();
    else dialog.removeAttribute("open");
    if (dialog.id === "settings-drawer") $("remote-secret").value = "";
  }

  function openSettings() {
    $("device-id").value = pairing?.device_id ?? "";
    $("remote-secret").value = pairing?.remote_secret ?? "";
    $("remote-secret").type = "password";
    $("toggle-secret").dataset.i18n = "show";
    setText("toggle-secret", t("show"));
    $("pair-error").hidden = true;
    showDialog($("settings-drawer"));
  }

  function numberAction(form, input, type) {
    $(form).addEventListener("submit", event => {
      event.preventDefault();
      const field = $(input);
      const value = field.valueAsNumber;
      if (!Number.isInteger(value) || !field.validity.valid) {
        showToast("invalidMinutes", {min: field.min, max: field.max}, "warning");
        field.focus();
      } else {
        submitAction(type, {minutes: value});
      }
    });
  }

  function ruleEntry(draft) {
    const baseline = JSON.stringify(draft);
    return {draft, baseline, original: baseline, conflict: false};
  }

  function ruleDirty(entry) {
    return entry.conflict || JSON.stringify(entry.draft) !== entry.original;
  }

  function syncRuleDrafts() {
    for (const [kind, latest] of Object.entries(draftFromSnapshot(snapshot))) {
      const next = ruleEntry(latest);
      const entry = ruleEntries[kind];
      if (!entry || !ruleDirty(entry)) {
        ruleEntries[kind] = entry?.baseline === next.baseline && entry.original === next.original ? entry : next;
      } else {
        entry.conflict ||= entry.baseline !== next.baseline;
        entry.baseline = next.baseline;
      }
    }
  }

  function flagRuleConflict(action) {
    if (action.kind) ruleEntries[action.kind].conflict = true;
  }

  function element(tag, className, content) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (typeof content === "string") node.textContent = content;
    else if (content) node.replaceChildren(...content);
    return node;
  }

  function ruleButton(label, onClick) {
    const button = element("button", "", label);
    button.type = "button";
    button.addEventListener("click", onClick);
    return button;
  }

  function ruleBadge(label, tone) {
    const node = element("span", "badge", label);
    node.dataset.tone = tone;
    return node;
  }

  function ruleNotice(label, tone) {
    const node = element("p", "notice", label);
    node.dataset.tone = tone;
    return node;
  }

  function dockSupported() {
    const dock = snapshot.state.dock;
    return dock?.dock_supported_available ? dock.dock_supported : undefined;
  }

  function selectDate(day, focus = false) {
    selectedDate = day;
    const entry = ruleEntries.scheduled;
    const existing = entry.draft.enabled || ruleDirty(entry);
    setText("plan-date", t(existing ? "existingPlan" : "planDate"));
    renderPlanner(snapshot, day, selectDate, {t, element, ruleButton, minutes, windowText, $, weekdays,
      language: prefs.language, calendarLookup: activeCalendarLookup()});
    if (focus) $("month-grid").querySelector('[aria-pressed="true"]').focus({preventScroll: true});
  }

  function legalTokenV2Minutes(maxMinutes) {
    const out = [1, 2, 3, 4];
    for (let m = 5; m <= 120; m += 5) out.push(m);
    out.push(150, 180, 210, 240);
    return out.filter(m => m <= maxMinutes);
  }

  async function copyText(text) {
    try {
      if (navigator.clipboard && typeof navigator.clipboard.writeText === "function") {
        await navigator.clipboard.writeText(text);
        showToast("onetimeCopied");
        return;
      }
    } catch {
      // Fallback below for insecure HTTP LAN contexts.
    }
    try {
      const area = document.createElement("textarea");
      area.value = text;
      area.setAttribute("readonly", "");
      area.style.position = "fixed";
      area.style.opacity = "0";
      document.body.append(area);
      area.select();
      const ok = document.execCommand("copy");
      area.remove();
      showToast(ok ? "onetimeCopied" : "onetimeCopyFailed", undefined, ok ? "success" : "warning");
    } catch {
      showToast("onetimeCopyFailed", undefined, "warning");
    }
  }

  function downloadTextFile(filename, content, mime) {
    const blob = new Blob([content], {type: mime});
    const url = URL.createObjectURL(blob);
    const link = document.createElement("a");
    link.href = url;
    link.download = filename;
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  function csvCell(value) {
    const s = String(value ?? "");
    const safe = /^[=+\-@\t\r]/.test(s) ? "'" + s : s;
    return `"${safe.replace(/"/g, '""')}"`;
  }

  function exportActivityCsv() {
    const rows = extendedActivity !== null ? extendedActivity :
      (Array.isArray(snapshot?.activity) ? snapshot.activity.slice().reverse() : []);
    const header = ["occurred_at", "date", "action", "label", "minutes", "effective_minutes"].map(csvCell).join(",");
    const body = rows.map(r => [
      formatDate(r.occurred_at, {year: "numeric", month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit", second: "2-digit"}),
      dayIndexToDateStr(r.day_index) || String(r.day_index ?? ""),
      formatActivityLabel(r),
      r.label || "",
      r.minutes ?? 0,
      r.effective_minutes ?? 0
    ].map(csvCell).join(","));
    const dayStr = dayIndexToDateStr(snapshot?.state.day_index) || "export";
    downloadTextFile(`playwise-activity-${dayStr}.csv`, "\uFEFF" + [header, ...body].join("\r\n"), "text/csv;charset=utf-8");
    showToast("exportCsvDone");
  }

  function exportRulesJson() {
    if (!snapshot?.rules_summary) return;
    const payload = {
      format: "playwise-lan-rules-export",
      version: 1,
      exported_at: Math.floor(wallTime()),
      device_id: activeDeviceId() || "",
      day_index: snapshot.state.day_index,
      rules_sha256: snapshot.rules_sha256,
      rules_summary: snapshot.rules_summary
    };
    const dayStr = dayIndexToDateStr(snapshot.state.day_index) || "export";
    downloadTextFile(`playwise-rules-${dayStr}.json`, JSON.stringify(payload, null, 2), "application/json;charset=utf-8");
    showToast("exportRulesDone");
  }

  function renderOnetimeControls() {
    const maxMins = Number.isInteger(redemptionsData?.max_add_minutes) ? redemptionsData.max_add_minutes : 240;
    const usedToday = Number.isInteger(redemptionsData?.issued_today_count) ? redemptionsData.issued_today_count : 0;
    const maxNonces = Number.isInteger(redemptionsData?.max_daily_nonces) ? redemptionsData.max_daily_nonces : 512;
    const disabledFlag = Boolean(snapshot?.disable_flag_present);
    const allowed = canAct();
    setText("onetime-quota", t("onetimeQuota", {used: usedToday, max: maxNonces}));
    setText("onetime-minutes-label", t("onetimeMinutesLabel", {max: maxMins}));
    const validMins = legalTokenV2Minutes(maxMins);
    if (!validMins.includes(onetimeMinutes)) onetimeMinutes = validMins[validMins.length - 1] ?? 15;
    const sel = $("onetime-minutes");
    const sig = validMins.join(",");
    if (sel.dataset.sig !== sig) {
      sel.replaceChildren(...validMins.map(m => new Option(minutes(m), String(m))));
      sel.dataset.sig = sig;
    }
    sel.value = String(onetimeMinutes);
    for (const btn of $("onetime-minute-presets").querySelectorAll("button")) {
      const m = Number(btn.dataset.otMin);
      btn.hidden = m > maxMins;
      btn.setAttribute("aria-pressed", String(m === onetimeMinutes));
      btn.disabled = !allowed;
    }
    for (const btn of $("onetime-date-mode").querySelectorAll("button")) {
      btn.setAttribute("aria-pressed", String(btn.dataset.otDate === singleDateMode));
      btn.disabled = !allowed;
    }
    const dateInput = $("onetime-date-input");
    dateInput.hidden = singleDateMode !== "custom";
    const today = snapshot?.state.day_index ?? 0;
    if (today > 0) {
      dateInput.min = dayIndexToDateStr(today) || "";
      dateInput.max = dayIndexToDateStr(today + 365) || "";
      if (!dateInput.value) dateInput.value = dayIndexToDateStr(today + 2) || dateInput.min;
    }
    dateInput.disabled = !allowed;
    for (const btn of $("onetime-count-group").querySelectorAll("button")) {
      btn.setAttribute("aria-pressed", String(Number(btn.dataset.otCount) === onetimeCount));
      btn.disabled = !allowed;
    }
    sel.disabled = !allowed;
    $("issue-code-btn").disabled = !allowed || disabledFlag;

    const resBox = $("issued-codes-result");
    resBox.hidden = sessionIssuedCodes.length === 0;
    if (!resBox.hidden) {
      $("issued-codes-list").replaceChildren(...sessionIssuedCodes.map(entry => {
        const grouped = entry.code.length === 8 ? `${entry.code.slice(0, 4)} ${entry.code.slice(4)}` : entry.code;
        const copyBtn = ruleButton(t("onetimeCopy"), () => copyText(entry.code));
        const row = element("li", "issued-code-item", [
          element("span", "issued-code-digits", grouped),
          element("span", "quiet", `${dayIndexToDateStr(entry.day_index) || entry.day_index} · +${minutes(entry.minutes)}`),
          copyBtn
        ]);
        return row;
      }));
    }
  }

  function renderRedemptions() {
    const items = Array.isArray(redemptionsData?.redemptions) ? redemptionsData.redemptions : [];
    setText("redemptions-count", String(items.length));
    $("redemptions-empty").hidden = items.length > 0;
    $("redemptions-list").replaceChildren(...items.map(rec => {
      const kindText = rec.token_version === 3
        ? `${t("redemptionRecurring")}${rec.passcode_label ? " · " + rec.passcode_label : ""}`
        : rec.token_version === 1 ? t("redemptionLegacy") : t("redemptionOnetime");
      const detailParts = [
        `+${minutes(rec.grant_minutes)}`,
        ...(rec.effective_add_minutes !== rec.grant_minutes ? [t("redemptionEffective", {value: rec.effective_add_minutes})] : []),
        ...(rec.remaining_after_available ? [t("redemptionRemaining", {value: minutes(rec.remaining_after_minutes)})] : [])
      ];
      return element("li", "redemption-item", [
        element("div", "redemption-main", [element("strong", "", kindText), element("span", "quiet", detailParts.join(" · "))]),
        element("time", "quiet", formatDate(rec.redeemed_at, {month: "short", day: "numeric", hour: "2-digit", minute: "2-digit"}))
      ]);
    }));
  }

  function renderCodesSections() {
    for (const btn of $("codes-filter").querySelectorAll("button[data-codes-filter]")) {
      btn.setAttribute("aria-pressed", String(btn.dataset.codesFilter === codesFilter));
    }
    $("onetime-section").hidden = codesFilter !== "all" && codesFilter !== "onetime";
    $("recurring-section").hidden = codesFilter !== "all" && codesFilter !== "recurring";
    $("redemptions-section").hidden = codesFilter !== "all" && codesFilter !== "redemptions";
  }

  function renderCalendarPanel() {
    const panel = $("calendar-panel");
    if (!panel || !snapshot) return;
    const todayYear = Number((dayIndexToDateStr(snapshot.state.day_index) || "").slice(0, 4)) || 2026;
    if (!calendarViewYear) calendarViewYear = todayYear;
    const activeId = calendarMeta?.active_option_id || snapshot.state.calendar_option_id || "builtin-cn";
    const activeOpt = calendarMeta?.options?.find(o => o.option_id === activeId);
    setText("calendar-active-badge", t("calendarActiveBadge", {name: activeOpt?.name || activeId}));
    setText("calendar-year-label", String(calendarViewYear));
    $("calendar-prev-year").disabled = calendarViewYear <= 2020;
    $("calendar-next-year").disabled = calendarViewYear >= 2198;

    const options = calendarMeta?.options ?? [];
    const switchRow = $("calendar-switch-row");
    switchRow.hidden = options.length <= 1;
    if (!switchRow.hidden) {
      const sel = $("calendar-select");
      const sig = options.map(o => `${o.option_id}:${o.name}`).join("|");
      if (sel.dataset.sig !== sig) {
        sel.replaceChildren(...options.map(o => new Option(o.name, o.option_id)));
        sel.dataset.sig = sig;
      }
      if (!sel.matches(":focus")) sel.value = activeId;
      $("calendar-activate").disabled = !canAct() || !calendarMeta?.catalog_sha256;
    }

    const body = $("calendar-body");
    const yearData = calendarCache.get(calendarViewYear)?.raw;
    if (!yearData || !yearData.covered) {
      body.replaceChildren(element("p", "quiet", t("calendarUncoveredYear")));
      return;
    }
    const holItems = (yearData.holidays ?? []).map(h => {
      const s = dayIndexToDateStr(h.start_day) || String(h.start_day);
      const e = dayIndexToDateStr(h.end_day) || String(h.end_day);
      const range = s === e ? s.slice(5) : `${s.slice(5)}–${e.slice(5)}`;
      return element("span", "badge", `${h.name} ${range}`);
    });
    const makeupItems = (yearData.makeup_workdays ?? []).map(day => {
      const ds = dayIndexToDateStr(day) || String(day);
      return element("span", "badge", ds.slice(5));
    });
    for (const h of holItems) h.dataset.tone = "danger";
    for (const m of makeupItems) m.dataset.tone = "warning";
    body.replaceChildren(
      element("div", "calendar-group", [
        element("strong", "", t("calendarHolidaysHeading")),
        element("div", "calendar-chips", holItems.length ? holItems : [element("span", "quiet", t("calendarNone"))])
      ]),
      element("div", "calendar-group", [
        element("strong", "", t("calendarMakeupHeading")),
        element("div", "calendar-chips", makeupItems.length ? makeupItems : [element("span", "quiet", t("calendarNone"))])
      ])
    );
  }

  function openHealthDialog() {
    if (!snapshot) return;
    const {state, setup = {}, environment: env, remote = {}, recent_events: events = []} = snapshot;
    const yesNo = v => v === true ? t("healthYes") : v === false ? t("healthNo") : t("unknown");
    const row = (k, v) => element("div", "health-row", [element("span", "quiet", t(k)), element("strong", "", v)]);
    const envBlock = element("section", "health-section", [
      element("h3", "", t("healthSystem")),
      row("healthModel", env?.model || t("unknown")),
      row("healthHos", env?.hos || t("unknown")),
      row("healthAms", env?.atmosphere_version || (env?.atmosphere ? t("healthYes") : t("unknown"))),
      row("healthCompat", setup.compatibility_status || t("unknown"))
    ]);
    const ctlBlock = element("section", "health-section", [
      element("h3", "", t("healthControls")),
      row("healthOfficialPctl", state.restriction_enabled_available ? yesNo(state.restriction_enabled) : t("unknown")),
      row("healthTempUnlock", state.temporary_unlocked_available
        ? t(state.temporary_unlocked ? "healthActive" : "healthNormal") : t("unknown")),
      row("healthBedtimeReady", `${yesNo(state.bedtime?.official_setting_confirmed)} / ${yesNo(state.bedtime?.overlay_verified)}`),
      row("healthLan", `${remote.device_id || ""} · :${remote.lan_port || "?"} · v${remote.protocol_version || 1} #${remote.key_epoch || 1}`)
    ]);
    const evtList = Array.isArray(events) && events.length
      ? element("ul", "health-events", events.slice().reverse().map(ev => element("li", "", [
          element("strong", "", `${ev.type || ""} · ${ev.event || ""}${ev.error && ev.error !== "ok" ? " (" + ev.error + ")" : ""}`),
          element("time", "quiet", formatDate(ev.ts, {month: "short", day: "numeric", hour: "2-digit", minute: "2-digit"}))
        ])))
      : element("p", "quiet", t("healthNoEvents"));
    const evtBlock = element("section", "health-section", [
      element("h3", "", t("healthRecentEvents")), evtList
    ]);
    $("health-content").replaceChildren(envBlock, ctlBlock, evtBlock);
    showDialog($("health-dialog"));
  }

  function passcodeStatus(item, today) {
    if (!item.enabled) return [t("passcodeStatusDisabled"), ""];
    if (item.start_day_index > 0 && today < item.start_day_index) return [t("passcodeStatusPending"), "warning"];
    if (item.end_day_index > 0 && today > item.end_day_index) return [t("passcodeStatusExpired"), "danger"];
    const maxUses = Number.isInteger(item.max_uses) && item.max_uses > 0 ? item.max_uses : 1;
    const usedCount = Number.isInteger(item.used_count) ? item.used_count : (item.used_today ? maxUses : 0);
    if (usedCount >= maxUses || item.used_today) {
      return [t(item.period === "total" ? "passcodeStatusExhausted" : "passcodeStatusUsed"), "warning"];
    }
    if (item.day_allowed === false) return [t("passcodeStatusNotToday"), "warning"];
    if (maxUses > 1) return [t("passcodeStatusUsesLeft", {left: maxUses - usedCount, max: maxUses}), "success"];
    return [t("passcodeStatusReady"), "success"];
  }

  function passcodePeriodText(item) {
    const period = item.period || "daily";
    const maxUses = Number.isInteger(item.max_uses) && item.max_uses > 0 ? item.max_uses : 1;
    const pText = period === "weekly" ? t("passcodePeriodWeekly")
      : period === "monthly" ? t("passcodePeriodMonthly")
      : period === "interval" ? t("passcodePeriodIntervalFmt", {days: item.interval_days || 2})
      : period === "total" ? t("passcodePeriodTotal")
      : t("passcodePeriodDaily");
    const filter = item.day_filter === "weekday" ? " · " + t("passcodeDaysWeekday")
      : item.day_filter === "weekend" ? " · " + t("passcodeDaysWeekend") : "";
    return `${pText} ×${maxUses}${filter}`;
  }

  function utf8ByteLength(text) {
    let bytes = 0;
    for (const ch of text) {
      const code = ch.codePointAt(0);
      bytes += code <= 0x7f ? 1 : code <= 0x7ff ? 2 : code <= 0xffff ? 3 : 4;
    }
    return bytes;
  }

  function renderPasscodes() {
    const items = Array.isArray(passcodesData?.passcodes) ? passcodesData.passcodes : [];
    const maxCount = Number.isInteger(passcodesData?.max_count) ? passcodesData.max_count : 8;
    const today = Number.isInteger(passcodesData?.today) ? passcodesData.today : (snapshot?.state.day_index ?? 0);
    const disabledFlag = Boolean(snapshot?.disable_flag_present);
    const baseAllowed = canConnect() && !busy && !pending && !maintenance && connection === "connected" && snapshotFresh();
    setText("passcodes-count", t("passcodesCount", {count: items.length, max: maxCount}));
    const toggleBtn = $("passcodes-toggle-digits");
    toggleBtn.dataset.i18n = passcodeDigitsVisible ? "passcodesHideDigits" : "passcodesShowDigits";
    setText("passcodes-toggle-digits", t(toggleBtn.dataset.i18n));
    $("passcodes-new").disabled = !baseAllowed || disabledFlag || items.length >= maxCount;
    $("passcodes-empty").hidden = items.length > 0;
    const list = $("passcodes-list");
    list.replaceChildren(...items.map(item => {
      const card = element("section", "card passcode-card");
      const head = element("div", "card-heading");
      const title = element("h3", "", item.label);
      const [statusLabel, tone] = passcodeStatus(item, today);
      head.append(title, ruleBadge(statusLabel, tone));
      const codeText = passcodeDigitsVisible ? item.code : "••••••••";
      const codeEl = element("div", "passcode-code", codeText);
      const meta = element("div", "passcode-meta");
      const validity = item.end_day_index > 0
        ? t("passcodeValidityRange", {
            start: dayIndexToDateStr(item.start_day_index) || String(item.start_day_index),
            end: dayIndexToDateStr(item.end_day_index) || String(item.end_day_index)
          })
        : t("passcodeValidityForever");
      meta.append(element("span", "", "+" + minutes(item.minutes)),
        element("span", "", passcodePeriodText(item)),
        element("span", "", validity));
      const actions = element("div", "passcode-actions");
      const editBtn = ruleButton(t("passcodeBtnEdit"), () => openPasscodeEditor(item));
      editBtn.disabled = !baseAllowed || disabledFlag;
      const toggleItemBtn = ruleButton(t(item.enabled ? "passcodeBtnDisable" : "passcodeBtnEnable"), () => {
        submitAction("set_daily_passcode_enabled", {id: item.id, enabled: !item.enabled});
      });
      toggleItemBtn.disabled = !baseAllowed || (!item.enabled && disabledFlag);
      const copyPcBtn = ruleButton(t("onetimeCopy"), () => copyText(item.code));
      const delBtn = ruleButton(t("passcodeBtnDelete"), () => {
        deletingPasscode = item;
        setText("passcode-delete-help", t("passcodeDeleteBody", {label: item.label}));
        showDialog($("passcode-delete-dialog"));
      });
      delBtn.classList.add("danger-btn");
      delBtn.disabled = !baseAllowed || disabledFlag;
      actions.append(copyPcBtn, editBtn, toggleItemBtn, delBtn);
      card.append(head, codeEl, meta, actions);
      return card;
    }));
  }

  function openPasscodeEditor(item = null) {
    const today = snapshot?.state.day_index ?? 0;
    editingPasscodeId = item ? item.id : 0;
    const titleKey = item ? "passcodesEdit" : "passcodesNew";
    $("passcode-dialog-title").dataset.i18n = titleKey;
    setText("passcode-dialog-title", t(titleKey));
    $("passcode-label").value = item ? item.label : "";
    $("passcode-code").value = item ? item.code : "";
    $("passcode-minutes").value = String(item ? item.minutes : 30);
    const period = item && item.period ? item.period : "daily";
    $("passcode-period").value = period;
    $("passcode-interval-wrap").hidden = period !== "interval";
    $("passcode-interval").value = String(item && item.interval_days >= 2 ? item.interval_days : 2);
    $("passcode-max-uses").value = String(item && item.max_uses >= 1 ? item.max_uses : 1);
    $("passcode-day-filter").value = item && item.day_filter ? item.day_filter : "any";
    const hasRange = Boolean(item && item.end_day_index > 0);
    $("passcode-validity").value = hasRange ? "range" : "forever";
    $("passcode-dates").hidden = !hasRange;
    const startDay = item && item.start_day_index > 0 ? item.start_day_index : today;
    const endDay = item && item.end_day_index > 0 ? item.end_day_index : today + 29;
    $("passcode-start").value = dayIndexToDateStr(startDay) || "";
    $("passcode-end").value = dayIndexToDateStr(endDay) || "";
    $("passcode-enabled").checked = item ? Boolean(item.enabled) : true;
    $("passcode-error").hidden = true;
    showDialog($("passcode-dialog"));
    $("passcode-label").focus();
  }

  function renderRuleView() {
    const plannerAvailable = Boolean(dayIndexToDateStr(snapshot?.state.day_index));
    if (activeView === "planner" && !plannerAvailable) activeView = "today";
    for (const view of ["today", "planner", "rules", "passcodes"]) {
      $(view + "-view").hidden = activeView !== view;
      $(view + "-tab").setAttribute("aria-pressed", String(activeView === view));
    }
    $("planner-tab").disabled = !plannerAvailable;
    if (activeView === "planner") {
      selectDate(selectedDate ?? snapshot.state.day_index);
      renderCalendarPanel();
    }
    if (activeView === "passcodes") {
      renderCodesSections();
      renderOnetimeControls();
      renderPasscodes();
      renderRedemptions();
    }
    setLandscapeAnimation($("scene"), Boolean(snapshot) && !reducedMotion.matches && activeView === "today");
    if (activeView === "rules" && snapshot) {
      const entry = ruleEntries[selectedRule];
      const signature = [entry, prefs.language, dockSupported()];
      if (signature.some((value, i) => value !== renderedRule?.[i])) renderRuleEditor();
      renderRuleStatus();
    }
  }

  function renderRulePicker() {
    const picker = $("rule-picker");
    if (!picker.childElementCount) {
      picker.replaceChildren(...Object.keys(ruleLabels).map(kind => {
        const button = ruleButton("", () => {
          if (selectedRule === kind) return;
          selectedRule = kind;
          renderRuleView();
        });
        button.replaceChildren(element("span", "rule-name"), ruleBadge("", ""));
        return button;
      }));
    }
    Object.entries(ruleLabels).forEach(([kind, key], index) => {
      const button = picker.children[index];
      button.dataset.rule = kind;
      const entry = ruleEntries[kind];
      const saved = JSON.parse(entry.baseline);
      const enabled = kind === "dock" ? saved.force_docked || saved.undocked_limit_enabled :
        kind === "autonomy" ? saved.daily_buffer_minutes > 0 : saved.enabled ?? true;
      const label = kind === "autonomy" && enabled ? minutes(saved.daily_buffer_minutes) :
        t(enabled ? "enabled" : "off");
      button.setAttribute("aria-pressed", String(selectedRule === kind));
      const dirty = ruleDirty(entry);
      button.toggleAttribute("data-dirty", dirty);
      if (dirty) button.setAttribute("aria-label", [t(key), label, t("editingDraft")].join(" · "));
      else button.removeAttribute("aria-label");
      button.firstElementChild.textContent = t(key);
      button.lastElementChild.textContent = label;
      button.lastElementChild.dataset.tone = enabled ? "success" : "";
    });
  }

  function renderRuleStatus() {
    const entry = ruleEntries[selectedRule];
    if (selectedRule === "weekly") syncWeekChart(entry.draft.days);
    for (const toggle of $("rule-fields").querySelectorAll("[data-weekday]")) {
      const item = entry.draft.days[toggle.dataset.weekday];
      const ranges = selectedRule === "school" ? item : item.enabled ? [[item.start_minute, item.end_minute]] : [];
      toggle.textContent = ranges.length ? ranges.map(span => windowText(...span)).join(" · ") : t("noWindow");
    }
    const validation = validateRuleDraft(selectedRule, entry.draft, {dockSupported: dockSupported()});
    if (selectedRule === "dock" && validation.errorKey === "invalidMinutes") validation.errorValues.min = 1;
    const dirty = ruleDirty(entry);
    const outcome = validation.ok ? previewRuleImpact(snapshot, selectedRule, entry.draft, snapshotFresh()) : null;
    renderRulePicker();
    $("rule-draft").hidden = !dirty;
    $("discard-draft").hidden = !dirty || entry.conflict;
    $("discard-draft").disabled = busy || pending?.kind === selectedRule;
    $("rule-conflict").hidden = !entry.conflict;
    $("load-latest").disabled = busy || Boolean(pending?.kind === selectedRule) || !snapshotFresh();
    $("rule-fields").disabled = busy || pending?.kind === selectedRule;
    $("rule-error").hidden = validation.ok;
    setText("rule-error", validation.ok ? "" : t(validation.errorKey, validation.errorValues));
    $("save-rule").disabled = !dirty || !validation.ok || !canAct();
    const state = snapshot.state;
    const hints = [];
    if (["holiday", "bedtime", "school"].includes(selectedRule)) {
      const source = state.calendar_source;
      const calendar = source === "builtin" ? "calendarBuiltin" : source === "user_import" ? "calendarImported" : "unknown";
      const dayType = state.calendar_covered === false ? "calendarUncovered" :
        {statutory_holiday: "calendarHoliday", makeup_workday: "calendarMakeup", ordinary: "calendarOrdinary"}[state.calendar_day_type] ?? "unknown";
      hints.push(t("calendarContext", {source: [t(calendar), state.calendar_option_id].filter(Boolean).join(" · "),
        day: t(dayType)}));
    }
    if (selectedRule === "autonomy") {
      const {claimed_today: claimed, available} = state.autonomy ?? {};
      hints.push(t("bufferToday", {status: !snapshotFresh() || claimed === undefined ? t("unknown") :
        t(claimed ? "bufferClaimed" : available ? "bufferAvailable" : "bufferUnavailable")}));
    }
    if (selectedRule === "dock") {
      if (dockSupported() === false) hints.push(t("error330"));
      const dock = state.dock;
      const used = snapshotFresh() && dock?.usage_available ? dock.used_minutes : null;
      hints.push(t("handheldUsed", {value: minutes(used)}));
    }
    $("rule-context").hidden = hints.length === 0;
    $("rule-context").replaceChildren(...hints.map(value => element("p", "", value)));
    renderRuleImpact(outcome);
  }

  function renderRuleImpact(outcome) {
    const panel = $("rule-impact");
    if (!outcome) {
      panel.replaceChildren(element("p", "quiet", t("previewInvalid")));
      return;
    }
    const quota = (label, value) => element("div", "", [
      element("dt", "", t(label)),
      element("dd", "", [element("span", "", value.mode === "unlimited" ? t("unlimited") : minutes(value.minutes)),
        element("small", "quiet quota-source", t(value.source))])
    ]);
    const {beforeQuota, afterQuota, quotaChanged, overriddenBy, estimatedRemainingMinutes, willExhaustImmediately} = outcome;
    const rows = [element("dl", "quota-comparison", [
      quota("beforeSave", beforeQuota), quota("afterSave", afterQuota)
    ]), ruleNotice(t("remainingEstimate", {value: afterQuota.mode === "unlimited" ? t("unlimited") :
      minutes(estimatedRemainingMinutes)}), willExhaustImmediately ? "danger" : "accent")];
    if (willExhaustImmediately) rows.push(ruleNotice(t("exhaustImmediately"), "danger"));
    if (overriddenBy) rows.push(ruleNotice(t("quotaOverridden", {source: t(overriddenBy)}), "warning"));
    else if (!quotaChanged) rows.push(element("p", "quiet", t("quotaUnchanged")));
    const {autonomy, bedtime, school, eye_care: eye, dock} = outcome;
    let summary = "";
    if (autonomy) summary = t("bufferPreview", {value: autonomy.minutes ? minutes(autonomy.minutes) : t("off")});
    if (bedtime) summary = t("bedtimePreview", {window: !bedtime.enabled ? t("off") :
      bedtime.window.enabled ? windowText(bedtime.window.start_minute, bedtime.window.end_minute) : t("noWindow"),
      activation: t(bedtime.activation)});
    if (school) summary = t("schoolPreview", {windows: !school.enabled ? t("off") : school.windows.length ?
      school.windows.map(([start, end]) => windowText(start, end)).join(" · ") : t("noWindow")});
    if (eye) summary = eye.enabled ? t("eyePreview", {play: minutes(eye.play_minutes), rest: minutes(eye.rest_minutes)}) : t("eyeOff");
    if (dock) {
      summary = t("handheldEstimate", {value: dock.tvOnly ? t("tvOnly") :
        dock.hasLimit ? minutes(dock.estimatedRemainingMinutes) : t("unlimited")});
      if (dock.willRestrictImmediately) rows.push(ruleNotice(t("dockImmediately"), "danger"));
    }
    if (summary) rows.push(element("p", "", summary));
    if (outcome.confirmationWarning) rows.push(ruleNotice(t("error319"), "warning"));
    panel.replaceChildren(...rows);
  }

  function updateRule(change, rebuild = false) {
    change();
    if (rebuild) renderRuleEditor();
    renderRuleStatus();
  }

  function ruleField(key, control) {
    return element("label", "rule-field", [element("span", "", t(key)), control]);
  }

  function inputField(key, type, value, onInput, attributes = {}) {
    const input = element("input");
    Object.assign(input, {type, value: value ?? ""}, attributes);
    if (onInput) input.addEventListener("input", () => updateRule(() => onInput(input)));
    return ruleField(key, input);
  }

  function numberField(key, model, property, min, max) {
    const field = inputField(key, "number", model[property], field => {
      model[property] = field.validity.valid && Number.isInteger(field.valueAsNumber) ? field.valueAsNumber : null;
    }, {min, max, step: 1, inputMode: "numeric"});
    if (selectedRule === "eye_care" || selectedRule === "dock") {
      const input = field.lastElementChild;
      const range = slider(t(key), min, max, input);
      return element("div", "slider-field", [field, range]);
    }
    return field;
  }

  function slider(label, min, max, input) {
    const range = element("input", "slider");
    Object.assign(range, {type: "range", min, max, value: input.value});
    const syncPct = () => {
      const val = Number(range.value);
      const pct = Number.isFinite(val) ? Math.min(100, Math.max(0, 100 * (val - min) / Math.max(1, max - min))) : 0;
      range.style.setProperty("--pct", `${pct.toFixed(1)}%`);
    };
    syncPct();
    range.setAttribute("aria-label", label + " · " + t("minuteUnit"));
    range.addEventListener("input", () => {
      input.value = range.value;
      syncPct();
      input.dispatchEvent(new Event("input"));
    });
    input.addEventListener("input", () => {
      range.value = input.value;
      syncPct();
    });
    return range;
  }

  function toggleField(key, value, onToggle, disabled = false) {
    const input = element("input");
    Object.assign(input, {type: "checkbox", checked: value, disabled});
    input.addEventListener("change", () => updateRule(() => onToggle(input.checked), true));
    return element("label", "rule-check", [input, element("span", "", t(key))]);
  }

  function selectField(key, value, options, onChange) {
    const select = element("select");
    select.replaceChildren(...options.map(([optionValue, label, disabled]) => {
      const option = element("option", "", t(label));
      option.value = optionValue;
      option.disabled = Boolean(disabled);
      return option;
    }));
    select.value = value;
    select.addEventListener("change", () => updateRule(() => {
      onChange(options.find(([option]) => String(option) === select.value)[0]);
    }, true));
    return ruleField(key, select);
  }

  function optionButtons(options, selected, onChoose, capsules = false) {
    return element("div", capsules ? "rule-options rule-capsules" : "rule-options", options.map(([value, label]) => {
      const button = ruleButton(label, () => updateRule(() => onChoose(value), true));
      if (selected !== undefined) button.setAttribute("aria-pressed", String(selected === value));
      return button;
    }));
  }

  function ruleRow(title, ...fields) {
    return element("section", "rule-row", [element("h3", "", t(title)), ...fields]);
  }

  function weekRows(renderDay) {
    return weekdays.map(day => {
      const title = "weekday" + day;
      if (selectedRule === "weekly") return ruleRow(title, ...renderDay(day));
      const key = selectedRule + day;
      const fields = element("div", "rule-stack", renderDay(day));
      fields.id = "fields-" + key;
      const toggle = ruleButton("", () => {
        fields.hidden = !fields.hidden;
        expandedDays.set(key, !fields.hidden);
        toggle.setAttribute("aria-expanded", String(!fields.hidden));
      });
      fields.hidden = !(expandedDays.get(key) ?? day === weekdayFromDayIndex(snapshot.state.day_index));
      toggle.dataset.weekday = day;
      toggle.setAttribute("aria-expanded", String(!fields.hidden));
      toggle.setAttribute("aria-controls", fields.id);
      const row = ruleRow(title, toggle, fields);
      row.classList.add("day-row");
      return row;
    });
  }

  function pairFields(...children) {
    return element("div", "rule-pair", children);
  }

  function quotaFields(rule) {
    const mode = selectField("quotaMode", rule.mode, quotaModes, value => {
      rule.mode = value;
      if (value === "limit" && (!Number.isInteger(rule.minutes) || rule.minutes < 1 || rule.minutes > 1440)) rule.minutes = 60;
    });
    return rule.mode === "limit" ? pairFields(mode, numberField("minuteUnit", rule, "minutes", 1, 1440)) : mode;
  }

  function dateFields(model, startKey, endKey) {
    const range = element("p", "quiet");
    const updateCount = () => {
      const count = Number.isInteger(model[startKey]) && Number.isInteger(model[endKey]) ?
        model[endKey] - model[startKey] + 1 : 0;
      range.textContent = count > 0 ? t("dateCount", {count}) : t("unknown");
    };
    const field = (key, property) => inputField(key, "date", dayIndexToDateStr(model[property]), input => {
      model[property] = dateStrToDayIndex(input.value);
      updateCount();
    }, {min: dayIndexToDateStr(0), max: dayIndexToDateStr(65535)});
    updateCount();
    return element("div", "rule-stack", [pairFields(field("startDate", startKey), field("endDate", endKey)), range]);
  }

  function initDateRange(model, start, end) {
    if ((!model[start] && !model[end]) || model[start] === null || model[end] === null) {
      model[start] = model[end] = snapshot.state.day_index;
    }
  }

  function timeField(key, value, apply) {
    return inputField(key, "time", minutesToHHMM(value), input => apply(hhmmToMinutes(input.value)));
  }

  function timeEditor(start, end, overnight) {
    const track = element("div", "time-track");
    const fill = element("div", "time-span");
    const duration = element("span", "time-duration badge");
    duration.dataset.tone = overnight ? "night" : "accent";
    const inputs = [start, end].map(field => field.querySelector("input"));
    const handles = inputs.map((input, index) => {
      if (!input) return null;
      const handle = element("input", "time-handle");
      Object.assign(handle, {type: "range", min: 0, max: 1439});
      handle.setAttribute("aria-label", t("dragTime") + " · " + t(index ? "endTime" : "startTime"));
      handle.addEventListener("input", () => {
        input.value = minutesToHHMM(handle.valueAsNumber);
        input.dispatchEvent(new Event("input"));
      });
      input.addEventListener("input", sync);
      return handle;
    });
    function formatSpan(spanMinutes) {
      if (!Number.isInteger(spanMinutes) || spanMinutes <= 0) return "";
      if (spanMinutes < 60) return minutes(spanMinutes);
      const hours = Math.floor(spanMinutes / 60);
      const rem = spanMinutes % 60;
      return rem ? t("durationHoursMinutes", {hours, minutes: rem}) : t("durationHours", {hours});
    }
    function sync() {
      const values = inputs.map(input => input ? hhmmToMinutes(input.value) : 1440);
      const [from, to] = values;
      track.classList.toggle("close-handles", Boolean(inputs[1]) && Math.abs(from - to) < 180);
      const invalid = from === null || to === null || (overnight ? from <= to : from >= to);
      fill.hidden = invalid;
      const span = invalid ? 0 : overnight ? 1440 - from + to : to - from;
      duration.hidden = span <= 0;
      duration.textContent = formatSpan(span);
      handles.forEach((handle, index) => {
        if (!handle) return;
        handle.value = values[index] ?? 0;
        handle.setAttribute("aria-valuetext", minutesToHHMM(values[index]) || t("unknown"));
      });
      fill.style.setProperty("--from", `${from / 14.4}%`);
      fill.style.setProperty("--to", `${to / 14.4}%`);
    }
    if (overnight) {
      fill.classList.add("overnight");
      end.firstElementChild.append(` · ${t("nextMorning")}`);
    }
    track.append(fill, ...handles.filter(Boolean));
    sync();
    const scale = element("div", "time-scale", ["00", "06", "12", "18", "24"].map(hour => element("span", "", hour)));
    const meta = element("div", "time-meta", [duration]);
    return element("div", "time-editor", [pairFields(start, end), track, scale, meta]);
  }

  function bedtimeTimes(model) {
    return timeEditor(timeField("startTime", model.start_minute, value => { model.start_minute = value; }),
      timeField("endTime", model.end_minute, value => { model.end_minute = value; }), true);
  }

  function restoreMissingBedtimeTimes(model) {
    model.start_minute ??= 1260;
    model.end_minute ??= 420;
  }

  function bedtimeException(model) {
    return [selectField("exceptionMode", model.mode, exceptions, mode => {
      model.mode = mode;
      restoreMissingBedtimeTimes(model);
      if (mode === "custom") model.enabled = true;
      else if (model.start_minute <= model.end_minute) model.enabled = false;
    }), ...(model.mode === "custom" || (model.enabled && model.start_minute <= model.end_minute) ? [bedtimeTimes(model)] : [])];
  }

  function bedtimeEditor(draft) {
    const scheduled = draft.scheduled;
    return [
      toggleField("bedtime", draft.enabled, value => { draft.enabled = value; }),
      selectField("activation", draft.activation, [["next_window", "next_window"], ["immediate", "immediate"]],
        value => { draft.activation = value; }),
      ruleRow("bedtimeWeekPresets", optionButtons(bedtimePresets.map(([key, start, end]) => [[start, end], t("bedtimePreset",
        {name: t(key), window: windowText(start, end)})]), undefined, ([start, end]) => {
          for (const day of draft.days) Object.assign(day, {enabled: true, start_minute: start, end_minute: end});
        })),
      ...weekRows(day => {
        const window = draft.days[day];
        return [toggleField("windowEnabled", window.enabled, enabled => {
          window.enabled = enabled;
          restoreMissingBedtimeTimes(window);
        }), ...(window.enabled ? [bedtimeTimes(window)] : [])];
      }),
      ruleRow("holidayPlan", toggleField("useCalendar", draft.calendar_enabled, value => { draft.calendar_enabled = value; }),
        ruleRow("statutory_holiday", ...bedtimeException(draft.holiday)),
        ruleRow("makeup_workday", ...bedtimeException(draft.makeup))),
      ruleRow("scheduled_override", toggleField("dateOverrideEnabled", scheduled.present, value => {
        scheduled.present = value;
        if (value) initDateRange(scheduled, "start_day_index", "end_day_index");
      }), ...(scheduled.present ? [dateFields(scheduled, "start_day_index", "end_day_index")] : []),
      ...bedtimeException(scheduled))
    ];
  }

  function schoolWindowsEditor(windows) {
    const slots = windows.map((span, index) => {
      const allDayEnd = span[1] === 1440;
      const start = timeField("startTime", span[0], value => { span[0] = value; });
      const end = allDayEnd ? ruleField("endTime", element("span", "end-midnight", "24:00")) :
        timeField("endTime", span[1], value => { span[1] = value; });
      const remove = ruleButton(t("removeWindow"), () => updateRule(() => windows.splice(index, 1), true));
      remove.setAttribute("aria-label", t("removeWindowIndex", {index: index + 1}));
      return element("div", "rule-slot", [timeEditor(start, end, false),
        toggleField("endAtMidnight", allDayEnd, value => { span[1] = value ? 1440 : 1439; }), remove]);
    });
    if (windows.length < 3) slots.push(ruleButton(t("addWindow"), () => updateRule(() => {
      const start = windows.length ? windows[windows.length - 1][1] ?? 0 : 480;
      windows.push(start < 1440 ? [start, Math.min(start + 60, 1440)] : [null, null]);
    }, true)));
    return slots;
  }

  function schoolEditor(draft) {
    const date = draft.date;
    const modes = exceptions.map(([, key], index) => [index, key]);
    return [
      toggleField("schoolPlan", draft.enabled, value => { draft.enabled = value; }),
      toggleField("pauseOnHolidays", draft.pause_on_holidays, value => { draft.pause_on_holidays = value; }),
      optionButtons([["copy", t("copyMonday")]], undefined, () => {
        for (const day of weekdays.slice(1, 5)) draft.days[day] = draft.days[1].map(span => [...span]);
      }),
      ...weekRows(day => schoolWindowsEditor(draft.days[day])),
      ruleRow("scheduled_override", selectField("exceptionMode", date.mode, modes, mode => {
        date.mode = mode;
        if (mode) initDateRange(date, "start", "end");
        else {
          date.start ??= 0;
          date.end ??= 0;
        }
      }), ...(date.mode ? [dateFields(date, "start", "end")] : []),
      ...(date.mode === 2 || date.windows.length ? schoolWindowsEditor(date.windows) : []))
    ];
  }

  function weekChart(rows) {
    const columns = rows.map((row, index) => {
      const day = t("weekday" + weekdays[index]);
      const input = row.querySelector('input[type="number"]');
      const bar = input ? slider(day, 1, 1440, input) : element("span", "unbounded", "∞");
      const label = prefs.language === "en" ? day.slice(0, 3) : day;
      return element("div", "week-column", [element("strong"), bar, element("span", "", label)]);
    });
    return element("div", "week-chart", columns);
  }

  function syncWeekChart(days) {
    const columns = $("rule-fields").querySelectorAll(".week-column");
    const max = Math.min(1440, Math.max(180, ...days.map(day => day.mode === "limit" ? day.minutes || 0 : 0)));
    columns.forEach((column, index) => {
      const rule = days[weekdays[index]];
      const range = column.querySelector("input");
      if (!range) return;
      column.firstChild.textContent = rule.minutes ?? "—";
      if (!range.matches(":active")) range.max = max;
      range.value = rule.minutes ?? 1;
      range.setAttribute("aria-valuetext", minutes(rule.minutes));
      range.style.setProperty("--level", `${100 * range.valueAsNumber / Number(range.max)}%`);
    });
  }

  function weeklyEditor(draft) {
    const rows = weekRows(day => [quotaFields(draft.days[day])]);
    return [optionButtons([["split", t("weeklySplit")], ["all", t("weeklyAll")], ["copy", t("copyMonday")]],
      undefined, preset => {
        const days = preset === "copy" ? weekdays.slice(1, 5) : weekdays;
        for (const day of days) {
          const weekend = day === 0 || day === 6;
          draft.days[day] = preset === "copy" ? {...draft.days[1]} :
            {mode: "limit", minutes: preset === "split" && weekend ? 120 : 60};
        }
      }), element("p", "quiet", t("dragWeek")), weekChart(rows), ...rows];
  }

  function dockEditor(draft) {
    const unsupported = dockSupported() === false;
    const enabled = draft.force_docked || draft.undocked_limit_enabled;
    const currentMode = draft.force_docked ? "tv" : "limit";
    const setMode = mode => {
      draft.force_docked = mode === "tv";
      draft.undocked_limit_enabled = mode === "limit";
      draft.undocked_daily_minutes ??= 30;
      if (mode !== "off") dockModes.set(draft, mode);
    };
    return [
      toggleField("dock", enabled, value => {
        if (!value) dockModes.set(draft, currentMode);
        setMode(value ? unsupported ? "limit" : dockModes.get(draft) ?? "limit" : "off");
      }),
      ...(enabled ? [selectField("quotaMode", currentMode,
        [["tv", "tvOnly", unsupported], ["limit", "handheldLimit"]], setMode)] : []),
      ...(draft.undocked_limit_enabled ? [numberField("handheldLimit", draft, "undocked_daily_minutes", 1, 1440)] : [])
    ];
  }

  const ruleEditors = {
    weekly: weeklyEditor,
    scheduled: draft => [toggleField("dateOverrideEnabled", draft.enabled, value => {
      draft.enabled = value;
      if (value) initDateRange(draft, "start_day_index", "end_day_index");
    }), ...(draft.enabled ? [dateFields(draft, "start_day_index", "end_day_index"), quotaFields(draft.rule)] : [])],
    holiday: draft => [toggleField("holidayPlan", draft.enabled, value => { draft.enabled = value; }),
      ruleRow("statutory_holiday", quotaFields(draft.holiday_rule)),
      ruleRow("makeup_workday", quotaFields(draft.makeup_workday_rule))],
    autonomy: draft => [optionButtons([0, 5, 10, 15].map(value => [value, value ? minutes(value) : t("off")]),
      draft.daily_buffer_minutes, value => { draft.daily_buffer_minutes = value; }, true)],
    bedtime: bedtimeEditor,
    school: schoolEditor,
    eye_care: draft => [toggleField("eye_care", draft.enabled, value => { draft.enabled = value; }),
      ...[["continuousPlay", "play_minutes", 240, [20, 30, 40, 60]], ["restTime", "rest_minutes", 60, [5, 10, 15]]]
        .map(([key, property, max, presets]) => ruleRow(key, numberField("minuteUnit", draft, property, 1, max),
          optionButtons(presets.map(value => [value, minutes(value)]), draft[property], value => { draft[property] = value; }, true)))],
    dock: dockEditor
  };

  function copySchedule(draft) {
    const source = element("select");
    for (const day of weekdays) source.add(new Option(t("weekday" + day), day));
    source.value = weekdayFromDayIndex(snapshot.state.day_index);
    const apply = days => updateRule(() => {
      const template = draft.days[source.value];
      for (const day of days) {
        draft.days[day] = Array.isArray(template) ? template.map(span => [...span]) : {...template};
      }
    }, true);
    const copy = element("div", "copy-schedule", [ruleField("copyDay", source),
      ruleButton(t("toWeekdays"), () => apply(weekdays.slice(0, 5))),
      ruleButton(t("toWeekend"), () => apply([6, 0]))]);
    return copy;
  }

  function renderRuleEditor() {
    const entry = ruleEntries[selectedRule];
    const fields = $("rule-fields");
    const controls = () => Array.from(fields.querySelectorAll("button, input, select"));
    const previous = document.activeElement;
    const focusedIndex = controls().indexOf(previous);
    const sameEditor = renderedRule?.[0] === entry;
    setText("rule-title", t(ruleLabels[selectedRule]));
    const parts = ruleEditors[selectedRule](entry.draft);
    if (entry.draft.days) parts.push(copySchedule(entry.draft));
    fields.replaceChildren(...parts);
    renderedRule = [entry, prefs.language, dockSupported()];
    if (sameEditor && focusedIndex >= 0) {
      const next = controls()[focusedIndex];
      if (next?.tagName === previous.tagName && next.type === previous.type) next.focus({preventScroll: true});
    }
  }

  for (const view of ["today", "planner", "rules", "passcodes"]) {
    $(view + "-tab").addEventListener("click", () => {
      activeView = view;
      renderRuleView();
      if (view === "planner") ensureCalendarData();
      if (view === "passcodes") {
        readPasscodes();
        readRedemptions();
      }
    });
  }
  $("codes-filter").addEventListener("click", event => {
    const btn = event.target.closest("button[data-codes-filter]");
    if (!btn) return;
    codesFilter = btn.dataset.codesFilter;
    renderCodesSections();
  });
  $("onetime-date-mode").addEventListener("click", event => {
    const btn = event.target.closest("button[data-ot-date]");
    if (!btn) return;
    singleDateMode = btn.dataset.otDate;
    $("onetime-error").hidden = true;
    renderOnetimeControls();
  });
  $("onetime-minute-presets").addEventListener("click", event => {
    const btn = event.target.closest("button[data-ot-min]");
    if (!btn) return;
    onetimeMinutes = Number(btn.dataset.otMin);
    renderOnetimeControls();
  });
  $("onetime-minutes").addEventListener("change", () => {
    onetimeMinutes = Number($("onetime-minutes").value);
    renderOnetimeControls();
  });
  $("onetime-count-group").addEventListener("click", event => {
    const btn = event.target.closest("button[data-ot-count]");
    if (!btn) return;
    onetimeCount = Number(btn.dataset.otCount);
    renderOnetimeControls();
  });
  $("onetime-form").addEventListener("submit", event => {
    event.preventDefault();
    const errEl = $("onetime-error");
    const today = snapshot?.state.day_index ?? 0;
    let targetDay = today;
    if (singleDateMode === "tomorrow") targetDay = today + 1;
    else if (singleDateMode === "custom") {
      const parsed = dateStrToDayIndex($("onetime-date-input").value);
      if (parsed === null || parsed < today || parsed > today + 365) {
        errEl.hidden = false;
        setText("onetime-error", t("onetimeInvalidDate"));
        return;
      }
      targetDay = parsed;
    }
    errEl.hidden = true;
    submitAction("issue_offline_code", {day_index: targetDay, minutes: onetimeMinutes, count: onetimeCount});
  });
  $("issued-copy-all").addEventListener("click", () => {
    if (!sessionIssuedCodes.length) return;
    copyText(sessionIssuedCodes.map(e => `${e.code} (${dayIndexToDateStr(e.day_index) || e.day_index} +${e.minutes}m)`).join("\n"));
  });
  $("issued-clear").addEventListener("click", () => {
    sessionIssuedCodes = [];
    renderOnetimeControls();
  });
  $("activity-search").addEventListener("input", () => {
    activitySearchQuery = $("activity-search").value;
    renderActivity();
  });
  $("activity-load-more").addEventListener("click", loadMoreActivity);
  $("activity-export-csv").addEventListener("click", exportActivityCsv);
  $("calendar-prev-year").addEventListener("click", () => {
    if (calendarViewYear > 2020) {
      calendarViewYear -= 1;
      renderCalendarPanel();
      ensureCalendarData(calendarViewYear);
    }
  });
  $("calendar-next-year").addEventListener("click", () => {
    if (calendarViewYear < 2198) {
      calendarViewYear += 1;
      renderCalendarPanel();
      ensureCalendarData(calendarViewYear);
    }
  });
  $("calendar-activate").addEventListener("click", () => {
    const chosen = $("calendar-select").value;
    const opt = calendarMeta?.options?.find(o => o.option_id === chosen);
    if (!opt || !calendarMeta?.catalog_sha256) return;
    if (chosen === calendarMeta.active_option_id) return;
    pendingCalendarOption = {option_id: chosen, catalog_sha256: calendarMeta.catalog_sha256, name: opt.name};
    setText("calendar-confirm-help", t("calendarSwitchConfirmBody", {name: opt.name}));
    showDialog($("calendar-confirm-dialog"));
  });
  $("calendar-confirm-cancel").addEventListener("click", () => {
    pendingCalendarOption = null;
    closeDialog($("calendar-confirm-dialog"));
  });
  $("calendar-confirm-ok").addEventListener("click", () => {
    const target = pendingCalendarOption;
    pendingCalendarOption = null;
    closeDialog($("calendar-confirm-dialog"));
    if (target) submitAction("activate_holiday_calendar", {
      option_id: target.option_id, catalog_sha256: target.catalog_sha256
    });
  });
  $("open-health").addEventListener("click", () => {
    closeDialog($("settings-drawer"));
    openHealthDialog();
  });
  $("connection").addEventListener("click", () => {
    if (snapshot) openHealthDialog();
  });
  $("close-health").addEventListener("click", () => closeDialog($("health-dialog")));
  $("export-rules-json").addEventListener("click", exportRulesJson);
  $("passcodes-toggle-digits").addEventListener("click", () => {
    passcodeDigitsVisible = !passcodeDigitsVisible;
    renderPasscodes();
  });
  $("passcodes-new").addEventListener("click", () => openPasscodeEditor(null));
  $("passcode-random").addEventListener("click", () => {
    const n = parseInt(randomHex(4), 16) % 100000000;
    $("passcode-code").value = String(n).padStart(8, "0");
  });
  for (const button of document.querySelectorAll("[data-pc-min]")) {
    button.addEventListener("click", () => {
      $("passcode-minutes").value = button.dataset.pcMin;
    });
  }
  $("passcode-period").addEventListener("change", () => {
    $("passcode-interval-wrap").hidden = $("passcode-period").value !== "interval";
  });
  $("passcode-validity").addEventListener("change", () => {
    $("passcode-dates").hidden = $("passcode-validity").value !== "range";
  });
  for (const id of ["passcode-cancel", "passcode-cancel-bottom"]) {
    $(id).addEventListener("click", () => closeDialog($("passcode-dialog")));
  }
  $("passcode-dialog").addEventListener("close", () => { $("passcode-code").value = ""; });
  $("passcode-form").addEventListener("submit", event => {
    event.preventDefault();
    const errEl = $("passcode-error");
    const label = $("passcode-label").value.trim();
    const code = $("passcode-code").value.trim();
    const mins = Number($("passcode-minutes").value);
    const period = $("passcode-period").value || "daily";
    const maxUses = Number($("passcode-max-uses").value);
    const intervalDays = period === "interval" ? Number($("passcode-interval").value) : 1;
    const dayFilter = $("passcode-day-filter").value || "any";
    const hasRange = $("passcode-validity").value === "range";
    const today = snapshot?.state.day_index ?? 0;
    let startDay = today;
    let endDay = 0;
    const fail = key => {
      errEl.hidden = false;
      setText("passcode-error", t(key));
    };
    if (!label || utf8ByteLength(label) > 24 || /["\\\x00-\x1f\x7f]/.test(label)) { fail("invalidPasscodeLabel"); return; }
    if (!/^\d{8}$/.test(code)) { fail("invalidPasscodeCode"); return; }
    if (!Number.isInteger(mins) || mins < 1 || mins > 240) { fail("invalidPasscodeMinutes"); return; }
    const maxAllowed = period === "total" ? 99 : 10;
    if (!Number.isInteger(maxUses) || maxUses < 1 || maxUses > maxAllowed) { fail("invalidPasscodePeriod"); return; }
    if (period === "interval" && (!Number.isInteger(intervalDays) || intervalDays < 2 || intervalDays > 365)) {
      fail("invalidPasscodePeriod"); return;
    }
    if (hasRange) {
      startDay = dateStrToDayIndex($("passcode-start").value);
      endDay = dateStrToDayIndex($("passcode-end").value);
      if (startDay === null || endDay === null || startDay <= 0 || endDay < startDay) { fail("invalidPasscodeDates"); return; }
    }
    errEl.hidden = true;
    const payload = {
      id: editingPasscodeId, label, code, minutes: mins,
      enabled: Boolean($("passcode-enabled").checked),
      start_day_index: startDay, end_day_index: endDay,
      period, interval_days: intervalDays, max_uses: maxUses, day_filter: dayFilter
    };
    closeDialog($("passcode-dialog"));
    submitAction("upsert_daily_passcode", payload);
  });
  $("passcode-delete-cancel").addEventListener("click", () => {
    deletingPasscode = null;
    closeDialog($("passcode-delete-dialog"));
  });
  $("passcode-delete-confirm").addEventListener("click", () => {
    const target = deletingPasscode;
    deletingPasscode = null;
    closeDialog($("passcode-delete-dialog"));
    if (target) submitAction("delete_daily_passcode", {id: target.id});
  });
  $("go-today").addEventListener("click", () => selectDate(snapshot.state.day_index));
  $("prev-month").addEventListener("click", () => selectDate(monthBounds(selectedDate).first - 1));
  $("next-month").addEventListener("click", () => selectDate(monthBounds(selectedDate).last + 1));
  $("month-grid").addEventListener("keydown", event => {
    const day = dateStrToDayIndex(event.target.dataset.date);
    const offset = {ArrowLeft: -1, ArrowRight: 1, ArrowUp: -7, ArrowDown: 7}[event.key];
    if (day === null || !Number.isInteger(offset) || event.altKey || event.ctrlKey || event.metaKey) return;
    const next = day + offset;
    if (!dayIndexToDateStr(next)) return;
    event.preventDefault();
    selectDate(next, true);
  });
  for (const [id, kind] of [["edit-school", "school"], ["edit-bedtime", "bedtime"], ["plan-date", "scheduled"]]) {
    $(id).addEventListener("click", () => {
      const entry = ruleEntries[kind];
      if (kind === "scheduled" && !entry.draft.enabled && !ruleDirty(entry) && !busy && pending?.kind !== kind) {
        Object.assign(entry.draft, {enabled: true, start_day_index: selectedDate, end_day_index: selectedDate});
        renderedRule = null;
      }
      selectedRule = kind;
      activeView = "rules";
      renderRuleView();
      $("rule-picker").querySelector('[aria-pressed="true"]').focus();
    });
  }
  function discardDraft() {
    ruleEntries[selectedRule] = ruleEntry(JSON.parse(ruleEntries[selectedRule].baseline));
    renderRuleView();
    $("rule-picker").querySelector('[aria-pressed="true"]')?.focus({preventScroll: true});
  }
  $("load-latest").addEventListener("click", discardDraft);
  $("discard-draft").addEventListener("click", discardDraft);
  $("rule-form").addEventListener("submit", event => {
    event.preventDefault();
    if ($("save-rule").disabled || !canAct()) return;
    const {type, payload} = buildRuleAction(selectedRule, ruleEntries[selectedRule].draft);
    submitAction(type, payload, selectedRule);
  });

  $("settings").addEventListener("click", openSettings);
  for (const [id, days] of [["week-range", 7], ["month-range", 30]]) {
    $(id).addEventListener("click", () => {
      usagePeriod = days;
      renderUsage();
    });
  }
  $("activity-filters").addEventListener("click", event => {
    const button = event.target.closest("button[data-activity-filter]");
    if (!button) return;
    activityFilter = button.dataset.activityFilter;
    renderActivity();
  });
  $("theme-switch").addEventListener("click", () => {
    prefs.mode = document.documentElement.dataset.colorMode === "dark" ? "light" : "dark";
    save(PREFS_KEY, prefs);
    applyPrefs();
  });
  $("toggle-pin").addEventListener("click", () => {
    const field = $("pin-input");
    field.type = field.type === "password" ? "text" : "password";
    $("toggle-pin").dataset.i18n = field.type === "text" ? "pinHide" : "pinShow";
    setText("toggle-pin", t($("toggle-pin").dataset.i18n));
  });
  $("pin-form").addEventListener("submit", submitPinLogin);
  $("pair-open").addEventListener("click", openSettings);
  $("close-settings").addEventListener("click", () => closeDialog($("settings-drawer")));
  $("settings-drawer").addEventListener("close", () => { $("remote-secret").value = ""; });
  $("toggle-secret").addEventListener("click", () => {
    const field = $("remote-secret");
    field.type = field.type === "password" ? "text" : "password";
    $("toggle-secret").dataset.i18n = field.type === "text" ? "hide" : "show";
    setText("toggle-secret", t($("toggle-secret").dataset.i18n));
  });
  $("pair-form").addEventListener("submit", event => {
    event.preventDefault();
    if ($("pair-submit").disabled) return;
    const value = {device_id: $("device-id").value.trim(), remote_secret: $("remote-secret").value.trim()};
    if (!validPairing(value)) {
      $("pair-error").hidden = false;
      setText("pair-error", t("invalidPairing"));
      return;
    }
    $("remote-secret").value = "";
    closeDialog($("settings-drawer"));
    resetPairing(value);
    refresh();
  });
  $("forget").addEventListener("click", () => {
    $("remote-secret").value = $("device-id").value = "";
    closeDialog($("settings-drawer"));
    resetPairing(null);
  });
  for (const [key, id] of Object.entries(prefIds)) {
    $(id).addEventListener("change", () => {
      prefs[key] = $(id).value;
      if (key === "autoRefresh") lastAutoRefreshAt = performance.now();
      save(PREFS_KEY, prefs);
      applyPrefs();
    });
  }
  if (typeof systemDark.addEventListener === "function") systemDark.addEventListener("change", applyPrefs);
  else systemDark.addListener(applyPrefs);
  if (typeof reducedMotion.addEventListener === "function") {
    reducedMotion.addEventListener("change", () => setLandscapeAnimation($("scene"), Boolean(snapshot) && !reducedMotion.matches && activeView === "today"));
  }
  $("refresh").addEventListener("click", refresh);
  $("check-receipt").addEventListener("click", checkReceipt);
  for (const button of document.querySelectorAll("[data-add]")) {
    button.addEventListener("click", () => {
      $("custom-minutes").value = button.dataset.add;
      renderAddPreview();
    });
  }
  for (const button of document.querySelectorAll("[data-limit]")) {
    button.addEventListener("click", () => {
      $("limit-minutes").value = button.dataset.limit;
      syncLimitPresets();
    });
  }
  $("limit-minutes").addEventListener("input", syncLimitPresets);
  $("custom-minutes").addEventListener("input", renderAddPreview);
  numberAction("add-form", "custom-minutes", "add_today_minutes");
  numberAction("limit-form", "limit-minutes", "set_today_limit");
  $("unlimited").addEventListener("click", () => {
    unlimitedSnapshot = snapshot;
    showDialog($("confirm-dialog"));
  });
  $("cancel-unlimited").addEventListener("click", () => closeDialog($("confirm-dialog")));
  $("confirm-unlimited").addEventListener("click", () => {
    closeDialog($("confirm-dialog"));
    if (snapshot === unlimitedSnapshot) submitAction("disable_today_limit");
  });
  $("restore").addEventListener("click", () => submitAction("restore_today_policy"));
  for (const id of ["bedtime-action", "school-action", "eye-action", "dock-action"]) {
    $(id).addEventListener("click", () => {
      const [type, field, value] = policyActions[id];
      if (!$(id).disabled && positiveId(value)) submitAction(type, {[field]: value});
    });
  }

  for (const theme of themes) {
    const button = ruleButton("", () => {
      $("appearance").value = theme;
      $("appearance").dispatchEvent(new Event("change"));
    });
    button.dataset.palette = theme;
    const canvas = element("canvas");
    canvas.width = 320;
    canvas.height = 160;
    const label = element("span", "palette-label", t(theme));
    button.append(canvas, label);
    $("palettes").append(button);
  }
  pairing = readPairing();
  try { cryptoReady = selfTestCrypto(); } catch { cryptoReady = false; }
  if (pairing) {
    clearPinSession();
    connection = cryptoReady ? "connecting" : "disconnected";
  } else {
    session = loadPinSession();
    if (session) connection = cryptoReady ? "connecting" : "disconnected";
  }
  applyPrefs();
  setInterval(() => {
    renderStatus();
    if (snapshot?.state.eye_care?.phase === "resting") renderEyeCountdown();
    if (prefs.autoRefresh !== "off" && !document.hidden && connection === "connected" &&
        !busy && !pending && !document.querySelector("dialog[open]") &&
        performance.now() - lastAutoRefreshAt >= Number(prefs.autoRefresh) * 1000) {
      lastAutoRefreshAt = performance.now();
      refresh();
    }
  }, 1000);
  refresh();
})();
