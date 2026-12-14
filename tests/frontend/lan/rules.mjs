import assert from "node:assert/strict";
import {actions, openRule, pairedPage, readDashboard, submit} from "./browser.mjs";

const previewDay = 2484; // 2026-10-20
const hashPattern = /^[a-f0-9]{64}$/i;
const limit = minutes => ({mode: "limit", minutes});
const row = (fields, name) => fields.locator(".rule-row").filter({
  has: fields.page().getByRole("heading", {name, exact: true}),
});
const minutes = fields => fields.getByLabel("分钟", {exact: true});
const button = (fields, name) => fields.getByRole("button", {name, exact: true});
const time = (fields, name) => fields.getByLabel(name).and(fields.locator('input[type="time"]'));

const edits = [
  {
    title: "每周计划",
    type: "set_weekly_template",
    payload: {days: [120, 60, 105, 60, 60, 60, 120].map(limit)},
    async edit(fields) {
      await button(fields, "工作日 60／周末 120").click();
      const bar = fields.locator(".week-chart input").nth(1);
      await bar.fill("98");
      assert.equal(await minutes(row(fields, "周二")).inputValue(), "98");
      await minutes(row(fields, "周二")).fill("105");
      assert.equal(await bar.inputValue(), "105");
    },
    async verify(fields) {
      const weekdays = ["周日", "周一", "周二", "周三", "周四", "周五", "周六"];
      const values = await Promise.all(weekdays.map(day => minutes(row(fields, day)).inputValue()));
      assert.deepEqual(values, ["120", "60", "105", "60", "60", "60", "120"]);
    },
  },
  {
    title: "指定日期计划",
    type: "set_scheduled_override",
    payload: {enabled: true, start_day_index: 2484, end_day_index: 2486, rule: limit(72)},
    async edit(fields) {
      await fields.getByLabel("启用指定日期").check();
      await fields.getByLabel("开始日期").fill("2026-10-20");
      await fields.getByLabel("结束日期").fill("2026-10-22");
      await minutes(fields).fill("72");
    },
    async verify(fields) {
      assert.ok(await fields.getByLabel("启用指定日期").isChecked());
      assert.equal(await fields.getByLabel("开始日期").inputValue(), "2026-10-20");
      assert.equal(await fields.getByLabel("结束日期").inputValue(), "2026-10-22");
      assert.equal(await minutes(fields).inputValue(), "72");
    },
  },
  {
    title: "节假日计划",
    type: "set_holiday_policy",
    payload: {enabled: true, holiday_rule: limit(155), makeup_workday_rule: limit(47)},
    async edit(fields) {
      await fields.getByLabel("节假日计划", {exact: true}).check();
      const holiday = row(fields, "法定假日计划");
      await holiday.getByLabel("模式").selectOption({label: "限时"});
      await minutes(holiday).fill("155");
      await minutes(row(fields, "调休工作日计划")).fill("47");
    },
    async verify(fields) {
      assert.ok(await fields.getByLabel("节假日计划", {exact: true}).isChecked());
      assert.equal(await minutes(row(fields, "法定假日计划")).inputValue(), "155");
      assert.equal(await minutes(row(fields, "调休工作日计划")).inputValue(), "47");
    },
  },
  {
    title: "自主缓冲",
    type: "set_autonomy_policy",
    payload: {daily_buffer_minutes: 15},
    async edit(fields) {
      await button(fields, "15 分钟").click();
    },
    async verify(fields) {
      assert.equal(await button(fields, "15 分钟").getAttribute("aria-pressed"), "true");
    },
  },
  {
    title: "就寝",
    type: "set_bedtime_policy",
    payload: {
      bedtime_enabled: true,
      bedtime_days: [1260, 1260, 1335, 1260, 1260, 1260, 1260].map((start_minute, day) => ({
        enabled: true, start_minute, end_minute: day === 2 ? 405 : 420,
      })),
      bedtime_calendar_enabled: true,
      bedtime_holiday_mode: "custom", bedtime_holiday_enabled: true,
      bedtime_holiday_start_minute: 1320, bedtime_holiday_end_minute: 480,
      bedtime_makeup_mode: "custom", bedtime_makeup_enabled: true,
      bedtime_makeup_start_minute: 1260, bedtime_makeup_end_minute: 420,
      bedtime_scheduled_present: false,
      bedtime_scheduled_start_day_index: 0, bedtime_scheduled_end_day_index: 0,
      bedtime_scheduled_mode: "inherit", bedtime_scheduled_enabled: false,
      bedtime_scheduled_start_minute: 1260, bedtime_scheduled_end_minute: 420,
      activation: "immediate",
    },
    async edit(fields) {
      await fields.getByLabel("生效时机").selectOption({label: "立即生效"});
      await fields.getByLabel("启用节假日就寝安排").check();
      const tuesday = row(fields, "周二");
      await tuesday.locator(".time-handle").first().fill("1335");
      assert.equal(await time(tuesday, "开始时间").inputValue(), "22:15");
      await time(tuesday, "结束时间").fill("06:45");
      assert.equal(await tuesday.locator(".time-handle").last().inputValue(), "405");
    },
    async verify(fields) {
      assert.ok(await fields.getByLabel("启用节假日就寝安排").isChecked());
      const tuesday = row(fields, "周二");
      assert.equal(await time(tuesday, "开始时间").inputValue(), "22:15");
      assert.equal(await time(tuesday, "结束时间").inputValue(), "06:45");
    },
  },
  {
    title: "上课／禁玩",
    type: "set_school_policy",
    payload: {school: {
      enabled: true, pause_on_holidays: true,
      days: Array.from({length: 7}, (_, day) => day === 2 ? [[780, 840], [915, 960]] : [[780, 840]]),
      date: {mode: 0, start: 0, end: 0, windows: []},
    }},
    async edit(fields) {
      await fields.getByLabel("法定假日暂停，调休工作日按周一课表").check();
      const tuesday = row(fields, "周二");
      await button(tuesday, "添加时段").click();
      const second = tuesday.locator(".rule-slot").nth(1);
      await second.getByLabel("当天 24:00 结束").check();
      assert.equal(await second.locator(".time-handle").count(), 1);
      await second.getByLabel("当天 24:00 结束").uncheck();
      await time(second, "结束时间").fill("16:00");
      await time(second, "开始时间").fill("15:15");
    },
    async verify(fields) {
      assert.ok(await fields.getByLabel("法定假日暂停，调休工作日按周一课表").isChecked());
      const slots = row(fields, "周二").locator(".rule-slot");
      assert.equal(await slots.count(), 2);
      assert.equal(await time(slots.nth(1), "开始时间").inputValue(), "15:15");
      assert.equal(await time(slots.nth(1), "结束时间").inputValue(), "16:00");
    },
  },
  {
    title: "护眼",
    type: "set_eye_care_policy",
    payload: {enabled: true, play_minutes: 30, rest_minutes: 8},
    async edit(fields) {
      await button(row(fields, "连续游玩"), "30 分钟").click();
      await minutes(row(fields, "休息时间")).fill("8");
    },
    async verify(fields) {
      assert.equal(await minutes(row(fields, "连续游玩")).inputValue(), "30");
      assert.equal(await minutes(row(fields, "休息时间")).inputValue(), "8");
    },
  },
  {
    title: "电视模式",
    type: "set_dock_policy",
    payload: {force_docked: false, undocked_limit_enabled: true, undocked_daily_minutes: 45},
    async edit(fields) {
      await fields.getByLabel("掌机每日限额", {exact: true}).fill("45");
    },
    async verify(fields) {
      assert.equal(await fields.getByRole("combobox", {name: /^模式/}).inputValue(), "limit");
      assert.equal(await fields.getByLabel("掌机每日限额", {exact: true}).inputValue(), "45");
    },
  },
];

async function dashboardHash(page, update) {
  const dashboard = await readDashboard(page, update);
  assert.equal(dashboard.state.day_index, previewDay);
  assert.match(dashboard.rules_sha256, hashPattern);
  return dashboard.rules_sha256;
}

export async function runRules(browser, links, errors, device = "preview-switch") {
  const page = await pairedPage(browser, links.normal, device, errors);
  try {
    let posts = 0;
    page.on("request", request => {
      if (request.method() === "POST" && new URL(request.url()).pathname === actions) posts++;
    });
    const refresh = () => page.locator("#refresh").click();
    let hash = await dashboardHash(page, refresh);

    const fields = await openRule(page, "每周计划");
    const invalidMinutes = minutes(row(fields, "周二"));
    await invalidMinutes.fill("1441");
    const error = page.locator("#rule-error");
    await error.waitFor();
    assert.equal(await error.innerText(), "请输入 1–1440 之间的整数分钟数。");
    assert.ok(await page.locator("#save-rule").isDisabled());
    await invalidMinutes.press("Enter");
    assert.equal(await dashboardHash(page, refresh), hash);
    assert.equal(posts, 0, "invalid draft sent an Action POST");
    console.log("PASS invalid weekly draft blocked before POST");

    for (const {title, type, payload, edit, verify} of edits) {
      const before = posts;
      await edit(await openRule(page, title));
      const {envelope} = await submit(page, "#save-rule", type);
      assert.equal(envelope.expected_day_index, previewDay);
      assert.match(envelope.signature, hashPattern);
      assert.equal(envelope.expected_rules_sha256, hash, type);
      assert.equal(envelope.payload.expected_rules_sha256, hash, type);
      assert.deepEqual(envelope.payload.payload, payload, type);

      const savedHash = await dashboardHash(page, () => page.reload());
      assert.notEqual(savedHash, hash, type);
      hash = savedHash;
      await verify(await openRule(page, title));
      assert.ok(await page.locator("#rule-draft").isHidden());
      assert.ok(await page.locator("#save-rule").isDisabled());
      assert.equal(posts, before + 1, type);
      console.log("PASS", type, "signed payload, receipt and reloaded form");
    }
  } finally {
    await page.close();
  }
}
