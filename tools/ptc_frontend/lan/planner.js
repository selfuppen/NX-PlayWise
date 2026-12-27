// Calendar dates follow the console's day index, independent of the browser time zone.
function monthBounds(day) {
  const date = dayIndexToDateStr(day);
  const first = day - Number(date.slice(-2)) + 1;
  const month = date.slice(0, 7);
  let last = day;
  while (dayIndexToDateStr(last + 1)?.startsWith(month)) last++;
  return {first, last};
}

function usageSeries(snapshot) {
  const data = snapshot.usage_days;
  const valid = series => Array.isArray(series) && series.length === 30 && series.every(n =>
    n === null || (Number.isInteger(n) && n >= 0 && n <= 1440));
  return valid(data?.direct) && valid(data?.estimate) ? data : null;
}

function calendarPlan(snapshot, rules, day, calendarLookup = null) {
  const {state, rules_summary: raw = {}} = snapshot;
  const today = day === state.day_index;
  const forecast = (today && raw.today) || state.forecast?.find(row => row.day_index === day);
  const calHit = calendarLookup?.get(day) ?? null;
  // A weekly quota alone cannot identify a holiday. Only apply a reported classification or fetched calendar.
  const type = (today && state.calendar_day_type) || calHit?.type || forecast?.rule_source;
  const covered = Boolean((today && state.calendar_covered) || calHit?.covered || forecast?.calendar_covered);
  const quota = forecast || (raw.week?.length === 7 ? resolveQuotaForDay(rules, day, covered, type) : null);
  const school = raw.school?.days?.length === 7 ? resolveSchoolForDay(rules.school, day, covered, type).windows : null;
  const bedtime = raw.bedtime_week?.length === 7 && rules.bedtime.enabled ?
    resolveBedtimeForStartDay(rules.bedtime, day, covered, type).window : null;
  return {quota, forecast: Boolean(forecast), school, bedtime, calHit};
}

function renderPlanner(snapshot, selected, selectDay, ui) {
  const {t, element, ruleButton, minutes, windowText, $, weekdays, language, calendarLookup} = ui;
  const today = snapshot.state.day_index;
  const rules = draftFromSnapshot(snapshot);
  const data = usageSeries(snapshot);
  const knownPast = data?.direct.filter(v => Number.isFinite(v) && v > 0) ?? [];
  const maxPast = Math.max(1, ...knownPast);
  const {first, last} = monthBounds(selected);
  const format = (day, options) => new Date(dayIndexToDateStr(day)).toLocaleDateString(language, {timeZone: "UTC", ...options});
  const shortName = day => t("weekday" + day).slice(0, 3);
  const dayLabel = day => format(day, {month: "short", day: "numeric", weekday: "short"});
  const amount = quota => [2, "unlimited"].includes(quota?.mode) ? "∞" : String(quota?.minutes ?? "—");
  $("month-title").textContent = format(selected, {year: "numeric", month: "long"});
  $("prev-month").disabled = !dayIndexToDateStr(first - 1);
  $("next-month").disabled = !dayIndexToDateStr(last + 1);
  const grid = $("month-grid");
  grid.replaceChildren(...weekdays.map(day => element("small", "quiet", shortName(day))));
  for (let day = first; day <= last; day++) {
    const button = ruleButton("", () => selectDay(day, true));
    const date = dayIndexToDateStr(day);
    button.dataset.date = date;
    button.setAttribute("aria-pressed", String(day === selected));
    if (day === first) button.style.gridColumnStart = weekdays.indexOf(weekdayFromDayIndex(day)) + 1;
    if (day === today) button.setAttribute("aria-current", "date");
    let label, value;
    if (day < today) {
      const recorded = data?.direct[29 + day - today];
      value = String(recorded ?? "—");
      label = recorded == null ? t("missingDay") : t("directUsage") + " · " + minutes(recorded);
      button.className = "past";
      if (Number.isFinite(recorded) && recorded > 0) {
        button.style.setProperty("--usage-pct", `${Math.min(100, Math.round(100 * recorded / maxPast))}%`);
      }
    } else {
      const plan = calendarPlan(snapshot, rules, day, calendarLookup);
      value = amount(plan.quota);
      label = t(plan.forecast ? "consoleForecast" : "ruleEstimate") + " · " +
        (value === "∞" ? t("unlimited") : minutes(plan.quota?.minutes));
      button.classList.toggle("forecast", plan.forecast);
      button.classList.toggle("projected", !plan.forecast);
    }
    const calEntry = calendarLookup?.get(day);
    if (calEntry?.type === "statutory_holiday") {
      button.dataset.cal = "holiday";
      label += " · " + (calEntry.name ? t("calendarHoliday") + " " + calEntry.name : t("calendarHoliday"));
    } else if (calEntry?.type === "makeup_workday") {
      button.dataset.cal = "makeup";
      label += " · " + t("calendarMakeup");
    }
    button.setAttribute("aria-label", date + " · " + label);
    button.append(element("strong", "", String(day - first + 1)), element("small", "", value));
    grid.append(button);
  }
  $("day-title").textContent = dayLabel(selected);
  const detail = $("day-detail");
  const fact = (key, value) => element("div", "day-fact", [element("small", "quiet", t(key)), element("strong", "", value)]);
  const index = 29 + selected - today;
  detail.replaceChildren();
  if (selected <= today) {
    for (const [source, key] of [["direct", "directUsage"], ["estimate", "estimatedUsage"]]) {
      const value = data?.[source][index];
      detail.append(fact(key, value == null ? t("missingDay") : minutes(value)));
    }
  }
  if (selected >= today) {
    const {quota, forecast, school, bedtime, calHit} = calendarPlan(snapshot, rules, selected, calendarLookup);
    const source = quota?.rule_source || quota?.source;
    const limit = amount(quota) === "∞" ? t("unlimited") : minutes(quota?.minutes);
    if (calHit?.type === "statutory_holiday") {
      detail.append(fact("calendarHoliday", calHit.name || t("calendarHoliday")));
    } else if (calHit?.type === "makeup_workday") {
      detail.append(fact("calendarMakeup", t("calendarMakeup")));
    }
    detail.append(fact(forecast ? "consoleForecast" : "ruleEstimate", source ? limit + " · " + t(source) : limit),
      fact("school", school ? school.map(span => windowText(...span)).join(" · ") || t("noWindow") : t("unknown")),
      fact("bedtime", bedtime?.enabled ? windowText(bedtime.start_minute, bedtime.end_minute) +
        (bedtime.end_minute < bedtime.start_minute ? " · " + t("nextMorning") : "") :
        t(snapshot.rules_summary?.bedtime_week ? "noWindow" : "unknown")));
  }
  $("plan-date").hidden = selected < today;
  const table = $("week-timetable");
  const ticks = [0, 6, 12, 18, 24].map(hour => element("small", "", String(hour).padStart(2, "0")));
  table.replaceChildren(element("div", "axis", ticks));
  const selectedWeekday = weekdayFromDayIndex(selected);
  for (const day of weekdays) {
    const track = element("div", "schedule-track");
    track.setAttribute("aria-hidden", "true");
    const block = (kind, start, end) => {
      if (end <= start) return;
      const bar = element("span", kind);
      bar.style.left = start / 14.4 + "%";
      bar.style.width = (end - start) / 14.4 + "%";
      track.append(bar);
    };
    const labels = [];
    if (snapshot.rules_summary?.school?.days && rules.school.enabled) {
      for (const [start, end] of rules.school.days[day]) {
        block("lesson", start, end);
        labels.push(t("school") + " " + windowText(start, end));
      }
    }
    if (snapshot.rules_summary?.bedtime_week && rules.bedtime.enabled) {
      const previous = rules.bedtime.days[(day + 6) % 7];
      const night = rules.bedtime.days[day];
      if (previous.enabled && previous.end_minute < previous.start_minute) {
        block("night", 0, previous.end_minute);
        if (previous.end_minute) labels.push(t("bedtime") + " " + windowText(0, previous.end_minute));
      }
      if (night.enabled) {
        const end = night.end_minute < night.start_minute ? 1440 : night.end_minute;
        block("night", night.start_minute, end);
        labels.push(t("bedtime") + " " + windowText(night.start_minute, end));
      }
    }
    const name = element("strong", "", shortName(day));
    const description = element("small", "quiet", labels.join(" · ") || t("noWindow"));
    const row = element("div", "schedule-row", [name, track, description]);
    row.classList.toggle("selected", day === selectedWeekday);
    row.addEventListener("click", () => {
      const offset = (weekdays.indexOf(day) - weekdays.indexOf(selectedWeekday));
      const candidate = selected + offset;
      if (candidate >= first && candidate <= last && dayIndexToDateStr(candidate)) {
        selectDay(candidate, false);
      } else {
        for (let d = first; d <= last; d++) {
          if (weekdayFromDayIndex(d) === day) {
            selectDay(d, false);
            break;
          }
        }
      }
    });
    table.append(row);
  }
}
