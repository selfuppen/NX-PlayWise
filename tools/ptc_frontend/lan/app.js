(() => {
  "use strict";

  const API = "/api/v1";
  const PAIRING_KEY = "playwise.lan.pairing.v1";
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
    eye_care_skip: "skip_eye_care_break"};
  const $ = id => document.getElementById(id);
  const setText = (id, text) => { $(id).textContent = text; };
  const systemDark = matchMedia("(prefers-color-scheme: dark)");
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

  const saved = load(PREFS_KEY);
  const prefs = {
    appearance: themes.includes(saved?.appearance) ? saved.appearance : "slate",
    mode: modes.includes(saved?.mode) ? saved.mode : "system",
    language: LAN_LANGUAGES.includes(saved?.language) ? saved.language : "zh-Hans"
  };
  const t = (key, values) => lanText(prefs.language, key, values);
  const minutes = value => Number.isFinite(value) && value >= 0 ? t("minutes", {value}) : t("unknown");

  function applyPrefs() {
    const root = document.documentElement;
    root.lang = prefs.language;
    root.dataset.appearance = prefs.appearance;
    root.dataset.colorMode = prefs.mode === "system" ? (systemDark.matches ? "dark" : "light") : prefs.mode;
    for (const element of document.querySelectorAll("[data-i18n]")) {
      element.textContent = t(element.dataset.i18n);
    }
    for (const element of document.querySelectorAll("[data-label]")) {
      element.setAttribute("aria-label", t(element.dataset.label));
    }
    for (const key of Object.keys(prefs)) $(key).value = prefs[key];
    render();
  }

  function validPairing(value) {
    return typeof value?.device_id === "string" && /^[a-z\d_-]{1,32}$/i.test(value.device_id) &&
      typeof value.remote_secret === "string" && /^[a-f\d]{32,64}$/i.test(value.remote_secret);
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
      super(data.reason || "LAN request failed");
      this.status = status;
      this.code = data.error_code;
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
    for (let attempt = 0; attempt < 2; attempt += 1) {
      try {
        if (!session || wallTime() + clockOffsetSec >= session.expiresAt - 2) await handshake();
      } catch (error) {
        if (attempt === 0 && error.status === 401 && error.code === 602) continue;
        error.beforeSubmit = true;
        throw error;
      }
      const timestamp = Math.floor(wallTime() + clockOffsetSec);
      const httpNonce = randomHex(8);
      let body;
      if (action) {
        let actionNonce;
        do { actionNonce = randomHex(8); } while (actionNonce === httpNonce);
        body = buildSignedActionBody(session.key, {device_id: pairing.device_id,
          request_id: action.payload.request_id, timestamp, nonce: actionNonce, seq: ++session.seq,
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
          session = null;
          if (attempt === 0) continue;
        }
        throw error;
      }
    }
  }

  function reportError(error) {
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

  async function readDashboard() {
    const {data} = await signedRequest("GET", API + "/dashboard");
    if (!data.ok || !data.state || data.remote?.device_id !== pairing.device_id) {
      throw new ApiError(503);
    }
    updateClock(data.remote);
    snapshot = data;
    snapshotAt = performance.now();
    connection = "connected";
    maintenance = false;
  }

  async function refresh() {
    if (!canConnect() || busy) return;
    busy = true;
    if (!snapshot) connection = "connecting";
    notice = null;
    render();
    try {
      await readDashboard();
    } catch (error) {
      connection = "disconnected";
      reportError(error);
    } finally {
      busy = false;
      render();
    }
  }

  function canConnect() {
    return Boolean(cryptoReady && pairing && performance.now() >= lockUntil);
  }

  function canAct() {
    const day = snapshot?.state.day_index;
    return canConnect() && !busy && !pending && !maintenance && connection === "connected" &&
      performance.now() - snapshotAt < STALE_MS && !snapshot?.disable_flag_present &&
      Number.isInteger(day) && day > 0 && day <= 65535 && /^[a-f\d]{64}$/i.test(snapshot.rules_sha256);
  }

  function timeOfDay(value) {
    return `${String(Math.floor(value / 60) % 24).padStart(2, "0")}:${String(value % 60).padStart(2, "0")}`;
  }

  function windowText(start, end) {
    return Number.isInteger(start) && Number.isInteger(end) ? `${timeOfDay(start)}–${timeOfDay(end)}` : t("unknown");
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

    policyActions = {
      "bedtime-action": skippedBed && !bedActive
        ? ["clear_bedtime_skip", "window_instance_id", skippedBed.window_instance_id]
        : ["skip_bedtime", "window_instance_id", bed.active ? bed.window_instance_id : 0],
      "school-action": school.skipped && !school.current
        ? ["clear_school_skip", "window_instance_id", school.skipped.id]
        : ["skip_school", "window_instance_id", school.current?.id],
      "eye-action": ["skip_eye_care_break", "break_id", eye.phase === "resting" ? eye.break_id : 0],
      "dock-action": ["waive_dock_policy_today", "expected_day_index",
        dock.available && (dock.force_docked || dock.undocked_limit_enabled) && !dock.waived_today ? state.day_index : 0]
    };
    for (const [id, [type, , value]] of Object.entries(policyActions)) {
      setText(id, t(type));
      $(id).disabled = !positiveId(value);
    }
  }

  function eyeSeconds() {
    const reported = snapshot?.state.eye_care?.rest_remaining_seconds;
    return Number.isFinite(reported) && reported >= 0 ? Math.max(0, reported - Math.floor((performance.now() - snapshotAt) / 1000)) : null;
  }

  function renderEyeCountdown() {
    const eye = snapshot?.state.eye_care;
    if (!eye) return setText("eye-detail", t("unknown"));
    const seconds = eyeSeconds();
    if (eye.phase === "resting") {
      const value = seconds > 0 ? `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}` : t("unknown");
      return setText("eye-detail", t("restRemaining", {value}));
    }
    setText("eye-detail", eye.enabled ? t("cycle", {used: minutes(eye.used_minutes), total: minutes(eye.play_minutes)}) : t("off"));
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
    const today = snapshot.rules_summary?.today;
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
    setText("used", state.played_minutes_available ? minutes(state.played_minutes) : t("unknown"));
    setText("source", t(today?.rule_source ?? state.rule_source ?? "unknown"));
    setText("updated", formatDate(snapshot.remote.server_time, {hour: "2-digit", minute: "2-digit", second: "2-digit"}));
    renderPolicies(state);
    const activity = Array.isArray(snapshot.activity) ? snapshot.activity : [];
    $("no-activity").hidden = activity.length > 0;
    $("activity-list").replaceChildren(...activity.slice().reverse().map(record => {
      const row = document.createElement("li");
      const name = document.createElement("strong");
      const time = document.createElement("time");
      const key = activityNames[record.action] || record.action;
      const label = Object.prototype.hasOwnProperty.call(LAN_MESSAGES, key) ? t(key) : t("otherActivity");
      name.textContent = Number.isFinite(record.minutes) && record.minutes > 0 ? label + " · " + minutes(record.minutes) : label;
      time.textContent = formatDate(record.occurred_at, {month: "short", day: "numeric", hour: "2-digit", minute: "2-digit"});
      row.append(name, time);
      return row;
    }));
  }

  function renderStatus() {
    const seconds = Math.max(0, Math.ceil((lockUntil - performance.now()) / 1000));
    $("lock").hidden = seconds === 0;
    if (seconds) setText("lock", t("error604", {seconds}));
    $("refresh").disabled = !canConnect() || busy;
    $("pair-submit").disabled = !cryptoReady || busy || seconds > 0;
    $("forget").disabled = !pairing || busy;
    $("check-receipt").disabled = !canConnect() || busy;
    $("action-fields").disabled = !canAct();
    if (policyActions["eye-action"]) $("eye-action").disabled =
      !positiveId(policyActions["eye-action"][2]) || eyeSeconds() === 0;
    const stale = snapshot && (performance.now() - snapshotAt >= STALE_MS || connection !== "connected");
    const banner = notice ?? (maintenance ? {key: "error607", tone: "warning"} : stale ? {key: "stale", tone: "warning"} : null);
    $("notice").hidden = !banner;
    if (banner) {
      $("notice").dataset.tone = banner.tone;
      const label = t(banner.key);
      if ($("notice").textContent !== label) setText("notice", label);
    }
  }

  function render() {
    $("self-test").hidden = cryptoReady;
    $("random").hidden = !randomStatus.fallback;
    $("storage").hidden = !storageUnavailable;
    $("welcome").hidden = Boolean(pairing);
    $("dashboard").hidden = !snapshot;
    $("disabled").hidden = !snapshot?.disable_flag_present;
    setText("connected-device", pairing?.device_id ?? "");
    setText("connection-label", t(connection));
    $("connection").dataset.tone = {connected: "success", connecting: "accent", disconnected: "warning"}[connection] ?? "";
    setText("refresh", t(busy && !pending ? "refreshing" : "refresh"));
    $("receipt").hidden = !receipt;
    $("check-receipt").hidden = !pending || busy;
    if (receipt) setText("receipt-text", t(receipt.type) + " · " + t(receipt.key,
      {seconds: Math.max(0, Math.ceil((lockUntil - performance.now()) / 1000))}));
    if (snapshot) renderDashboard();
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
    const result = data.receipt;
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
    const key = result.status === "ok" ? "success" :
      Object.prototype.hasOwnProperty.call(LAN_MESSAGES, "error" + code) ? "error" + code : "serverError";
    receipt = {type: action.payload.type, key};
    if (result.status === "ok") showToast(key);
    try {
      await readDashboard();
    } catch (error) {
      connection = "disconnected";
      reportError(error);
    }
  }

  async function submitAction(type, payload = {}) {
    if (!canAct()) return;
    busy = true;
    notice = null;
    const action = {day: snapshot.state.day_index, hash: snapshot.rules_sha256,
      payload: {version: 1, request_id: "lan-" + randomHex(16), type,
        created_at: Math.floor(wallTime() + clockOffsetSec), payload}};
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
          receipt = {type, key};
          if (sessionRejected(error)) connection = "disconnected";
          if (error.code === 606 || error.code === 103) {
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
      receipt = {type, key: "receiptUnknown"};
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
      receipt = {type: action.payload.type, key: "receiptUnknown"};
    } finally {
      busy = false;
      render();
    }
  }

  function resetPairing(value) {
    pairing = value;
    session = snapshot = receipt = pending = notice = null;
    policyActions = {};
    maintenance = false;
    connection = value ? "connecting" : "unpaired";
    save(PAIRING_KEY, pairing);
    render();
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

  $("settings").addEventListener("click", openSettings);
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
  for (const key of Object.keys(prefs)) {
    $(key).addEventListener("change", () => {
      prefs[key] = $(key).value;
      save(PREFS_KEY, prefs);
      applyPrefs();
    });
  }
  if (typeof systemDark.addEventListener === "function") systemDark.addEventListener("change", applyPrefs);
  else systemDark.addListener(applyPrefs);
  $("refresh").addEventListener("click", refresh);
  $("check-receipt").addEventListener("click", checkReceipt);
  for (const button of document.querySelectorAll("[data-add]")) {
    button.addEventListener("click", () => submitAction("add_today_minutes", {minutes: Number(button.dataset.add)}));
  }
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

  pairing = readPairing();
  try { cryptoReady = selfTestCrypto(); } catch { cryptoReady = false; }
  if (pairing) connection = cryptoReady ? "connecting" : "disconnected";
  applyPrefs();
  setInterval(() => {
    renderStatus();
    if (snapshot?.state.eye_care?.phase === "resting") renderEyeCountdown();
  }, 1000);
  refresh();
})();
