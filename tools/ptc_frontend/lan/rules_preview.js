const {
  dayIndexToDateStr, dateStrToDayIndex, weekdayFromDayIndex, minutesToHHMM, hhmmToMinutes,
  draftFromSnapshot, validateRuleDraft, buildRuleAction, resolveQuotaForDay,
  resolveBedtimeForStartDay, resolveSchoolForDay, previewRuleImpact
} = (() => {
  "use strict";

  const EPOCH = Date.UTC(2020, 0, 1);
  const DAY_MS = 86400000;
  const DAY_MINUTES = 1440;
  const MAX_DAY = 65535;
  const inRange = (value, min, max) => Number.isInteger(value) && value >= min && value <= max;
  const isBool = value => typeof value === "boolean";
  const week = makeDay => Array.from({length: 7}, (_, day) => makeDay(day));
  const isWeek = days => Array.isArray(days) && days.length === 7 && !days.includes(undefined);
  const containsDay = (day, start, end) => inRange(day, start, end);
  const validDayIndex = value => inRange(value, 0, MAX_DAY);
  const validDates = (start, end) => validDayIndex(start) &&
    inRange(end, start, Math.min(start + 365, MAX_DAY));
  const window = (enabled, start_minute, end_minute) => ({enabled, start_minute, end_minute});
  const dayRule = (mode, minutes) => ({mode: mode === "unlimited" || mode === 2 ? "unlimited" : "limit", minutes});

  function dayIndexToDateStr(dayIndex) {
    return validDayIndex(dayIndex) ? new Date(EPOCH + dayIndex * DAY_MS).toISOString().slice(0, 10) : null;
  }

  function dateStrToDayIndex(dateStr) {
    if (typeof dateStr !== "string" || dateStr.length !== 10 || !/^\d{4}-\d{2}-\d{2}$/.test(dateStr)) return null;
    const day = (Date.parse(dateStr + "T00:00:00Z") - EPOCH) / DAY_MS;
    return dayIndexToDateStr(day) === dateStr ? day : null;
  }

  function weekdayFromDayIndex(dayIndex) {
    return (3 + dayIndex) % 7;
  }

  function minutesToHHMM(min) {
    if (!inRange(min, 0, DAY_MINUTES)) return "";
    return [Math.floor(min / 60), min % 60].map(value => String(value).padStart(2, "0")).join(":");
  }

  function hhmmToMinutes(str, allow2400 = false) {
    if (str === "24:00") return allow2400 ? DAY_MINUTES : null;
    if (typeof str !== "string" || str.length !== 5 || !/^(?:[01]\d|2[0-3]):[0-5]\d$/.test(str)) return null;
    const [hours, minutes] = str.split(":").map(Number);
    return hours * 60 + minutes;
  }

  function draftFromSnapshot(snapshot) {
    const raw = snapshot?.rules_summary ?? {};
    const state = snapshot?.state ?? {};
    const today = raw.today ?? state.forecast?.[0];
    const school = raw.school ?? {};
    const schoolDate = school.date ?? {};
    const copyWindows = windows => windows.map(span => [...span]);
    const special = (key, mode, enabled, start, end) => ({
      mode: raw[key + "_mode"] ?? mode,
      ...window(raw[key + "_enabled"] ?? enabled, raw[key + "_start_minute"] ?? start,
        raw[key + "_end_minute"] ?? end)
    });
    return {
      weekly: {days: week(day => {
        const row = raw.week?.[day] ?? (today?.rule_source === "weekly" &&
          day === weekdayFromDayIndex(state.day_index) ? today : null);
        const weekend = day === 0 || day === 6;
        return dayRule(row?.mode ?? (weekend ? "unlimited" : "limit"), row?.minutes ?? (weekend ? 120 : 60));
      })},
      scheduled: {
        enabled: raw.scheduled_override_enabled ?? false,
        start_day_index: raw.scheduled_override_start_day_index ?? 0,
        end_day_index: raw.scheduled_override_end_day_index ?? 0,
        rule: dayRule(raw.scheduled_override_mode, raw.scheduled_override_minutes ?? 60)
      },
      holiday: {
        enabled: raw.holiday_enabled ?? false,
        holiday_rule: dayRule(raw.holiday_mode ?? "unlimited", raw.holiday_minutes ?? 120),
        makeup_workday_rule: dayRule(raw.makeup_workday_mode, raw.makeup_workday_minutes ?? 60)
      },
      autonomy: {daily_buffer_minutes: raw.daily_buffer_minutes ?? state.autonomy?.daily_buffer_minutes ?? 0},
      bedtime: {
        enabled: raw.bedtime_enabled ?? state.bedtime?.enabled ?? false,
        days: week(day => {
          const row = raw.bedtime_week?.[day];
          const lateNight = day === 5 || day === 6;
          return window(row?.enabled ?? true, row?.start_minute ?? (lateNight ? 1320 : 1260),
            row?.end_minute ?? (lateNight ? 480 : 420));
        }),
        calendar_enabled: raw.bedtime_calendar_enabled ?? true,
        holiday: special("bedtime_holiday", "custom", true, 1320, 480),
        makeup: special("bedtime_makeup", "custom", true, 1260, 420),
        scheduled: {
          present: raw.bedtime_scheduled_present ?? false,
          start_day_index: raw.bedtime_scheduled_start_day_index ?? 0,
          end_day_index: raw.bedtime_scheduled_end_day_index ?? 0,
          ...special("bedtime_scheduled", "inherit", false, 1260, 420)
        },
        activation: "next_window"
      },
      school: {
        enabled: school.enabled ?? state.school?.enabled ?? false,
        pause_on_holidays: school.pause_on_holidays ?? false,
        days: week(day => copyWindows(school.days?.[day] ?? (day >= 1 && day <= 5 ? [[480, 720], [840, 1020]] : []))),
        date: {mode: schoolDate.mode ?? 0, start: schoolDate.start ?? 0, end: schoolDate.end ?? 0,
          windows: copyWindows(schoolDate.windows ?? [])}
      },
      eye_care: {enabled: raw.eye_care_enabled ?? state.eye_care?.enabled ?? false,
        play_minutes: raw.eye_care_play_minutes ?? state.eye_care?.play_minutes ?? 40,
        rest_minutes: raw.eye_care_rest_minutes ?? state.eye_care?.rest_minutes ?? 10},
      dock: {force_docked: raw.force_docked ?? state.dock?.force_docked ?? false,
        undocked_limit_enabled: raw.undocked_limit_enabled ?? state.dock?.undocked_limit_enabled ?? false,
        undocked_daily_minutes: raw.undocked_daily_minutes ?? state.dock?.undocked_daily_minutes ?? 30}
    };
  }

  const validRule = rule => rule?.mode === "unlimited" ||
    (rule?.mode === "limit" && inRange(rule.minutes, 1, DAY_MINUTES));
  const validWindow = (value, max) => isBool(value?.enabled) &&
    inRange(value.start_minute, 0, max) && inRange(value.end_minute, 0, max) &&
    (!value.enabled || (value.start_minute < DAY_MINUTES && value.end_minute < value.start_minute));
  const canFollow = (prev, next) => !prev.enabled || !next.enabled || prev.end_minute <= next.start_minute;

  function validSchoolWindows(windows) {
    return Array.isArray(windows) && windows.length <= 3 && !windows.includes(undefined) && windows.every((span, index) =>
      Array.isArray(span) && span.length === 2 && inRange(span[0], index ? windows[index - 1][1] : 0, 1439) &&
      inRange(span[1], span[0] + 1, DAY_MINUTES));
  }

  function validateRuleDraft(kind, draft, context = {}) {
    const ok = {ok: true, errorKey: null, errorValues: {}};
    const bad = (errorKey, errorValues = {}) => ({ok: false, errorKey, errorValues});
    const invalid = () => bad("error101");
    const bounds = (min, max) => bad("invalidMinutes", {min, max});
    const d = draft ?? {};
    switch (kind) {
      case "weekly":
        if (!isWeek(d.days)) return invalid();
        return d.days.every(validRule) ? ok : bounds(1, DAY_MINUTES);
      case "scheduled":
        if (!isBool(d.enabled)) return invalid();
        if (!d.enabled) return ok;
        if (!validDates(d.start_day_index, d.end_day_index)) return bad("invalidDates");
        return validRule(d.rule) ? ok : bounds(1, DAY_MINUTES);
      case "holiday":
        if (!isBool(d.enabled)) return invalid();
        return validRule(d.holiday_rule) && validRule(d.makeup_workday_rule) ? ok : bounds(1, DAY_MINUTES);
      case "autonomy":
        return [0, 5, 10, 15].includes(d.daily_buffer_minutes) ? ok : bad("invalidBuffer");
      case "bedtime": {
        if (!isBool(d.enabled) || !isWeek(d.days) || !isBool(d.calendar_enabled) ||
            !isBool(d.scheduled?.present) || !["next_window", "immediate"].includes(d.activation)) return invalid();
        const specials = [d.holiday, d.makeup, d.scheduled];
        if (!d.days.every(value => validWindow(value, 65535)) ||
            !specials.every(value => ["inherit", "disabled", "custom"].includes(value?.mode) &&
              validWindow(value, 1439) && (value.mode !== "custom" || value.enabled))) return bad("invalidBedtime");
        const {present, start_day_index: start, end_day_index: end} = d.scheduled;
        if (!validDayIndex(start ?? 0) || !validDayIndex(end ?? 0) || (present && !validDates(start, end))) {
          return bad("invalidDates");
        }
        // Any custom window can neighbor any weekday or special, including itself.
        const custom = specials.filter(value => value.mode === "custom");
        if (!d.days.every((day, i) => canFollow(day, d.days[(i + 1) % 7])) ||
            !custom.every(value => d.days.every(day => canFollow(value, day) && canFollow(day, value)) &&
              custom.every(other => canFollow(value, other)))) return bad("overlappingBedtime");
        return ok;
      }
      case "school":
        if (!isBool(d.enabled) || !isBool(d.pause_on_holidays) || !isWeek(d.days) ||
            !inRange(d.date?.mode, 0, 2)) return invalid();
        if (!d.days.every(validSchoolWindows) || !validSchoolWindows(d.date.windows)) return bad("invalidSchool");
        if (!validDayIndex(d.date.start) || !validDayIndex(d.date.end) ||
            (d.date.mode && !validDates(d.date.start, d.date.end))) return bad("invalidDates");
        return d.date.mode === 2 && !d.date.windows.length ? bad("emptySchoolOverride") : ok;
      case "eye_care":
        if (!isBool(d.enabled)) return invalid();
        if (!inRange(d.play_minutes, 1, 240)) return bounds(1, 240);
        return inRange(d.rest_minutes, 1, 60) ? ok : bounds(1, 60);
      case "dock":
        if (!isBool(d.force_docked) || !isBool(d.undocked_limit_enabled)) return invalid();
        if (d.force_docked && context.dockSupported === false) return bad("error330");
        return inRange(d.undocked_daily_minutes, 0, DAY_MINUTES) ? ok : bounds(0, DAY_MINUTES);
      default:
        return invalid();
    }
  }

  function buildRuleAction(kind, draft) {
    const rulePayload = rule => dayRule(rule.mode, inRange(rule.minutes, 0, 65535) ? rule.minutes : 0);
    const windowPayload = value => window(value.enabled, value.start_minute, value.end_minute);
    const specialFields = (prefix, value) => ({
      [prefix + "_mode"]: value.mode,
      [prefix + "_enabled"]: value.enabled,
      [prefix + "_start_minute"]: value.start_minute,
      [prefix + "_end_minute"]: value.end_minute
    });
    const d = draft;
    switch (kind) {
      case "weekly":
        return {type: "set_weekly_template", payload: {days: d.days.map(rulePayload)}};
      case "scheduled":
        return {type: "set_scheduled_override", payload: d.enabled ? {
          enabled: true, start_day_index: d.start_day_index, end_day_index: d.end_day_index, rule: rulePayload(d.rule)
        } : {enabled: false}};
      case "holiday":
        return {type: "set_holiday_policy", payload: {enabled: d.enabled,
          holiday_rule: rulePayload(d.holiday_rule), makeup_workday_rule: rulePayload(d.makeup_workday_rule)}};
      case "autonomy":
        return {type: "set_autonomy_policy", payload: {daily_buffer_minutes: d.daily_buffer_minutes}};
      case "bedtime":
        return {type: "set_bedtime_policy", payload: {
          bedtime_enabled: d.enabled, bedtime_days: d.days.map(windowPayload), bedtime_calendar_enabled: d.calendar_enabled,
          ...specialFields("bedtime_holiday", d.holiday), ...specialFields("bedtime_makeup", d.makeup),
          bedtime_scheduled_present: d.scheduled.present,
          bedtime_scheduled_start_day_index: d.scheduled.start_day_index ?? 0,
          bedtime_scheduled_end_day_index: d.scheduled.end_day_index ?? 0,
          ...specialFields("bedtime_scheduled", d.scheduled), activation: d.activation
        }};
      case "school": {
        const {mode, start, end, windows} = d.date;
        return {type: "set_school_policy", payload: {school: {enabled: d.enabled, pause_on_holidays: d.pause_on_holidays,
          days: d.days, date: {mode, start, end, windows}}}};
      }
      case "eye_care":
        return {type: "set_eye_care_policy", payload: {enabled: d.enabled, play_minutes: d.play_minutes, rest_minutes: d.rest_minutes}};
      case "dock":
        return {type: "set_dock_policy", payload: {force_docked: d.force_docked,
          undocked_limit_enabled: d.undocked_limit_enabled, undocked_daily_minutes: d.undocked_daily_minutes}};
      default:
        throw new RangeError("Unknown rule kind");
    }
  }

  function resolveQuotaForDay(rules, day, covered, dayType) {
    const effective = (rule, source) => ({...rule, source});
    const today = rules.today_override;
    if (today?.present && today.day_index === day) return effective(today.rule, "today_override");
    const {scheduled, holiday} = rules;
    if (scheduled.enabled && containsDay(day, scheduled.start_day_index, scheduled.end_day_index)) {
      return effective(scheduled.rule, "scheduled_override");
    }
    if (holiday.enabled && covered && dayType === "statutory_holiday") return effective(holiday.holiday_rule, dayType);
    if (holiday.enabled && covered && dayType === "makeup_workday") return effective(holiday.makeup_workday_rule, dayType);
    return effective(rules.weekly.days[weekdayFromDayIndex(day)], "weekly");
  }

  function resolveBedtimeForStartDay(bedtime, day, covered, dayType) {
    const weekly = bedtime.days[weekdayFromDayIndex(day)];
    const applySpecial = (special, source, calendar_covered) => special.mode === "inherit"
      ? {window: weekly, source: "weekly", calendar_covered}
      : {window: special.mode === "custom" ? window(true, special.start_minute, special.end_minute) : window(false, 0, 0),
        source, calendar_covered};
    const scheduled = bedtime.scheduled;
    if (scheduled.present && containsDay(day, scheduled.start_day_index, scheduled.end_day_index)) {
      return applySpecial(scheduled, "scheduled_override", false);
    }
    if (bedtime.calendar_enabled && covered && dayType === "statutory_holiday") {
      return applySpecial(bedtime.holiday, dayType, true);
    }
    if (bedtime.calendar_enabled && covered && dayType === "makeup_workday") {
      return applySpecial(bedtime.makeup, dayType, true);
    }
    return {window: weekly, source: "weekly", calendar_covered: covered};
  }

  function resolveSchoolForDay(school, day, covered, dayType) {
    if (!school.enabled) return {windows: [], source: "weekly"};
    const date = school.date;
    if (date.mode && containsDay(day, date.start, date.end)) {
      return {windows: date.mode === 2 ? date.windows : [], source: "scheduled_override"};
    }
    if (school.pause_on_holidays && covered && dayType === "statutory_holiday") return {windows: [], source: dayType};
    if (school.pause_on_holidays && covered && dayType === "makeup_workday") return {windows: school.days[1], source: dayType};
    return {windows: school.days[weekdayFromDayIndex(day)], source: "weekly"};
  }

  function previewRuleImpact(snapshot, kind, draft, isFresh) {
    const state = snapshot.state ?? {};
    const raw = snapshot.rules_summary ?? {};
    const day = state.day_index;
    const today = raw.today ?? state.forecast?.[0];
    const dayType = state.calendar_day_type ?? today?.rule_source;
    const covered = state.calendar_covered ?? today?.calendar_covered ?? false;
    const rules = draftFromSnapshot(snapshot);
    rules.today_override = {
      present: raw.today_override_present ?? ((today?.rule_source ?? state.rule_source) === "today_override" && Boolean(today)),
      day_index: raw.today_override_day_index ?? day,
      rule: dayRule(raw.today_override_mode ?? today?.mode, raw.today_override_minutes ?? today?.minutes ?? 60)
    };
    const beforeQuota = resolveQuotaForDay(rules, day, covered, dayType);
    const afterQuota = resolveQuotaForDay({...rules, [kind]: draft}, day, covered, dayType);
    const quotaChanged = beforeQuota.mode !== afterQuota.mode ||
      (afterQuota.mode === "limit" && beforeQuota.minutes !== afterQuota.minutes);
    const higher = {
      weekly: ["today_override", "scheduled_override", "statutory_holiday", "makeup_workday"],
      scheduled: ["today_override"], holiday: ["today_override", "scheduled_override"]
    };
    const used = isFresh && state.played_minutes_available && Number.isFinite(state.played_minutes) &&
      state.played_minutes >= 0 ? state.played_minutes : null;
    const estimatedRemainingMinutes = used !== null && afterQuota.mode === "limit" ? Math.max(0, afterQuota.minutes - used) : null;
    const enablingHealth = (kind === "bedtime" && !rules.bedtime.enabled && draft.enabled) ||
      (kind === "school" && !rules.school.enabled && draft.enabled) ||
      (kind === "eye_care" && !rules.eye_care.enabled && draft.enabled) ||
      (kind === "dock" && !(rules.dock.force_docked || rules.dock.undocked_limit_enabled) &&
        (draft.force_docked || draft.undocked_limit_enabled));
    const result = {beforeQuota, afterQuota, quotaChanged,
      overriddenBy: higher[kind]?.includes(afterQuota.source) ? afterQuota.source : null,
      estimatedRemainingMinutes, willExhaustImmediately: estimatedRemainingMinutes === 0,
      confirmationWarning: enablingHealth && state.bedtime?.official_setting_confirmed === false};
    if (kind === "autonomy") {
      result.autonomy = {minutes: draft.daily_buffer_minutes,
        claimedToday: isFresh ? state.autonomy?.claimed_today ?? null : null};
    }
    if (kind === "bedtime") {
      result.bedtime = {enabled: draft.enabled, activation: draft.activation,
        ...resolveBedtimeForStartDay(draft, day, covered, dayType)};
    }
    if (kind === "school") {
      result.school = {enabled: draft.enabled, ...resolveSchoolForDay(draft, day, covered, dayType)};
    }
    if (kind === "eye_care") result.eye_care = {...draft};
    if (kind === "dock") {
      const dock = state.dock;
      const usedMinutes = isFresh && dock?.usage_available && Number.isFinite(dock.used_minutes) &&
        dock.used_minutes >= 0 ? dock.used_minutes : null;
      const remaining = draft.undocked_limit_enabled && usedMinutes !== null
        ? Math.max(0, draft.undocked_daily_minutes - usedMinutes) : null;
      const enabled = draft.force_docked || draft.undocked_limit_enabled;
      const immediate = enabled && isFresh && dock?.operation_mode === "undocked" && !dock.waived_today &&
        (draft.force_docked || remaining === 0);
      result.dock = {enabled, tvOnly: draft.force_docked, hasLimit: draft.undocked_limit_enabled,
        usedMinutes, estimatedRemainingMinutes: remaining, willRestrictImmediately: immediate};
    }
    return result;
  }

  return {dayIndexToDateStr, dateStrToDayIndex, weekdayFromDayIndex, minutesToHHMM, hhmmToMinutes,
    draftFromSnapshot, validateRuleDraft, buildRuleAction, resolveQuotaForDay,
    resolveBedtimeForStartDay, resolveSchoolForDay, previewRuleImpact};
})();

if (typeof module !== "undefined" && module.exports) {
  module.exports = {dayIndexToDateStr, dateStrToDayIndex, weekdayFromDayIndex, minutesToHHMM, hhmmToMinutes,
    draftFromSnapshot, validateRuleDraft, buildRuleAction, resolveQuotaForDay,
    resolveBedtimeForStartDay, resolveSchoolForDay, previewRuleImpact};
}
