import assert from "node:assert/strict";
import {actions, add, openRule, pairedPage, readDashboard, results, submit} from "./browser.mjs";

async function saveWeeklyRule(page, armPending) {
  const before = await readDashboard(page, () => page.locator("#refresh").click());
  assert.equal(before.state.day_index, 2484);
  assert.match(before.rules_sha256, /^[a-f0-9]{64}$/);
  const title = "每周计划";
  const tuesdayMinutes = async () => (await openRule(page, title)).locator(".rule-row").filter({
    has: page.getByRole("heading", {name: "周二", exact: true}),
  }).getByLabel("分钟", {exact: true});
  const field = await tuesdayMinutes();
  assert.equal(await field.inputValue(), "60");
  await field.fill("105");

  const posts = [], queries = [];
  page.on("request", request => {
    const {pathname} = new URL(request.url());
    if (pathname === actions && request.method() === "POST") posts.push(request.postDataJSON().request_id);
    if (pathname.startsWith(results)) queries.push(pathname);
  });
  await armPending();
  const {envelope} = await submit(page, "#save-rule", "set_weekly_template");
  const id = envelope.request_id;
  assert.equal(envelope.expected_day_index, before.state.day_index);
  assert.equal(envelope.expected_rules_sha256, before.rules_sha256);
  assert.equal(envelope.payload.expected_rules_sha256, before.rules_sha256);
  assert.match(envelope.signature, /^[a-f0-9]{64}$/);
  const week = [60, 60, 105, 60, 60, 60, 60].map(minutes => ({mode: "limit", minutes}));
  assert.deepEqual(envelope.payload.payload, {days: week});

  const after = await readDashboard(page, () => page.reload());
  assert.equal(after.state.day_index, before.state.day_index);
  assert.match(after.rules_sha256, /^[a-f0-9]{64}$/);
  assert.notEqual(after.rules_sha256, before.rules_sha256);
  assert.deepEqual(after.rules_summary.week, week);
  assert.equal(await (await tuesdayMinutes()).inputValue(), "105");
  assert.ok(await page.locator("#rule-draft").isHidden());
  assert.ok(await page.locator("#save-rule").isDisabled());
  assert.deepEqual(posts, [id]);
  assert.deepEqual(queries, [results + id]);
  return {id, before: before.rules_sha256, after: after.rules_sha256};
}

export async function runCBackend(browser, links, errors, device, armPending) {
  const paths = new Set(["/", "/api/v1/challenge", "/api/v1/session", "/api/v1/dashboard", "/api/v1/usage-timeline"]);
  const requests = [];
  const page = await pairedPage(browser, links.host, device, errors, 390, page => {
    page.on("response", response => {
      const {pathname} = new URL(response.url());
      if (paths.has(pathname)) requests.push(`${pathname} ${response.status()}`);
    });
    page.on("requestfailed", request => {
      const {pathname} = new URL(request.url());
      if (paths.has(pathname)) requests.push(`${pathname} failed`);
    });
  }).catch(error => {
    console.error("C Host pairing requests:", requests.join(", "));
    throw error;
  });
  const balance = page.locator("#balance");
  const availability = page.locator("#availability");
  const activity = page.locator("#activity-list li");
  const initialHistory = await activity.count();
  assert.equal(await balance.innerText(), "待确认");
  assert.equal(await availability.innerText(), "当前受限");
  await page.locator(".usage-timeline").waitFor();
  assert.equal(await page.locator(".usage-timeline .timeline-slot").count(), 48);
  assert.match(await page.locator(".usage-timeline .timeline-detail").innerText(), /16:00–16:30 · 15 分钟/);
  assert.match(await page.locator(".usage-timeline .card-heading .badge").innerText(), /未分时段 1 分钟/);

  await armPending();
  const denied = await submit(page, add, "add_today_minutes", {errorCode: 324});
  assert.equal(denied.receipt.error.reason, "eye_care_active");
  assert.match(await page.locator("#receipt-text").innerText(), /护眼休息正在生效/);
  assert.equal(await balance.innerText(), "待确认");
  assert.equal(await activity.count(), initialHistory);

  const skipped = await submit(page, "#eye-action", "skip_eye_care_break", {pending: false});
  assert.equal(await availability.innerText(), "当前可用");
  assert.equal(await balance.innerText(), "60");
  const beforeAdd = await activity.count();
  const added = await submit(page, add, "add_today_minutes", {pending: false});
  assert.equal(added.receipt.state.remaining_minutes, 75);
  assert.equal(await balance.innerText(), "75");
  assert.equal(await activity.count(), beforeAdd + 1);
  await page.reload();
  await page.locator("#dashboard").waitFor();
  assert.equal(await balance.innerText(), "75");
  assert.equal(await activity.count(), beforeAdd + 1);
  const weekly = await saveWeeklyRule(page, armPending);
  await page.locator("#today-tab").click();
  const totalAfter = await page.locator("#activity-list li").count();
  for (const [filter, checkCount] of [
    ["grant", n => n >= 1],
    ["rule", n => n >= 1],
    ["control", n => n >= 1],
    ["safety", n => n === 0],
    ["all", n => n === totalAfter],
  ]) {
    const btn = page.locator(`#activity-filters button[data-activity-filter="${filter}"]`);
    await btn.click();
    assert.equal(await btn.getAttribute("aria-pressed"), "true");
    const count = await page.locator("#activity-list li").count();
    assert.ok(checkCount(count), `C Host activity filter "${filter}" unexpected count: ${count}`);
    assert.equal(await page.locator("#no-activity").isVisible(), count === 0);
  }
  await page.close();
  return {
    request_ids: [...[denied, skipped, added].map(({envelope}) => envelope.request_id), weekly.id],
    rules_before: weekly.before,
    rules_after: weekly.after,
  };
}
