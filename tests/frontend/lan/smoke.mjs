import assert from "node:assert/strict";
import {actions, add, pairedPage, results, submit} from "./browser.mjs";

async function checkPlanner(page) {
  await page.setViewportSize({width: 768, height: 1024});
  await page.locator("#planner-tab").click();
  const current = page.locator('#month-grid [aria-current="date"]');
  const today = await current.getAttribute("data-date");
  await page.locator("#next-month").click();
  const selected = page.locator('#month-grid [aria-pressed="true"]');
  const first = await selected.getAttribute("data-date");
  assert.equal(first.slice(-2), "01");
  await page.locator("#prev-month").click();
  assert.equal((await selected.getAttribute("data-date")).slice(0, 7), today.slice(0, 7));
  await page.locator("#go-today").click();
  assert.equal(await selected.getAttribute("data-date"), today);
  await selected.press("ArrowRight");
  assert.notEqual(await selected.getAttribute("data-date"), today);
  await selected.press("ArrowLeft");
  assert.equal(await selected.getAttribute("data-date"), today);
  assert.match(await page.locator("#day-detail").innerText(), /35 分钟/);
  assert.equal(await page.locator(".schedule-row.selected").count(), 1);
  assert.ok(await page.locator('#month-grid button.past[style*="--usage-pct"]').count() > 0,
    "past days with recorded usage should expose --usage-pct bar");
  const targetRow = page.locator(".schedule-row").nth(2);
  await targetRow.click();
  assert.ok((await targetRow.getAttribute("class")).includes("selected"),
    "clicking a schedule row selects that weekday");
  const syncedDate = await selected.getAttribute("data-date");
  assert.equal(new Date(syncedDate + "T00:00:00Z").getUTCDay(), 3,
    "schedule row click syncs calendar selection to Wednesday");
  await page.locator("#go-today").click();
  assert.ok(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  await page.locator("#next-month").click();
  await page.locator("#month-grid button").nth(2).click();
  assert.match(await page.locator("#day-detail").innerText(), /规则预览额度/);
  const requested = await selected.getAttribute("data-date");
  await page.locator("#plan-date").click();
  const dates = page.locator('#rule-fields input[type="date"]');
  assert.deepEqual(await dates.evaluateAll(nodes => nodes.map(n => n.value)), [requested, requested]);
  await page.locator("#planner-tab").click();
  await page.locator("#go-today").click();
  await page.locator("#plan-date").click();
  assert.equal(await dates.first().inputValue(), requested, "opening a second date must preserve a draft");
  await page.locator("#discard-draft").click();
  assert.ok(await page.locator("#save-rule").isDisabled());
  await page.locator("#rule-picker button").first().click();
  const values = page.locator('.rule-row input[type="number"]');
  await values.first().fill("77");
  await page.locator(".copy-schedule select").selectOption("1");
  await page.getByRole("button", {name: "应用到周末"}).click();
  assert.deepEqual(await values.evaluateAll(nodes => nodes.map(n => n.value)), ["77", "90", "90", "90", "90", "77", "77"]);
  await page.locator("#discard-draft").click();
  await page.locator("#settings").click();
  for (const palette of ["teal", "paper", "dusk", "slate"]) {
    await page.locator('[data-palette="' + palette + '"]').click();
    assert.equal(await page.locator("html").getAttribute("data-appearance"), palette);
  }
  await page.locator("#close-settings").click();
  await page.locator("#today-tab").click();
  await page.setViewportSize({width: 390, height: 844});
}

async function checkRecovery(page) {
  const balance = Number(await page.locator("#balance").innerText());
  const history = await page.locator("#activity-list li").count();
  const posts = [], queries = [];
  page.on("request", request => {
    const pathname = new URL(request.url()).pathname;
    if (pathname === actions) posts.push(request.postDataJSON().request_id);
    if (pathname.startsWith(results)) queries.push(pathname.slice(results.length));
  });
  await page.locator("#unlimited").click();
  await page.locator("#cancel-unlimited").click();
  await checkPlanner(page);
  assert.deepEqual(await page.locator(".usage-stats dd").allTextContents(), ["269 分钟", "45 分钟", "85 分钟"]);
  assert.equal(await page.locator(".usage-week button").count(), 7);
  await page.locator(".usage-timeline").waitFor();
  assert.equal(await page.locator(".usage-timeline .timeline-slot").count(), 48);
  assert.ok(await page.locator(".usage-timeline .timeline-spans .badge").count() >= 2);
  assert.match(await page.locator(".usage-timeline .timeline-detail").innerText(), /10:00–10:30 · 10 分钟/);
  const slot33 = page.locator(".usage-timeline .timeline-slot").nth(33);
  await slot33.click();
  assert.equal(await slot33.getAttribute("aria-pressed"), "true");
  assert.match(await page.locator(".usage-timeline .timeline-detail").innerText(), /16:30–17:00 · 30 分钟/);
  await page.locator(".usage-week button").nth(5).click();
  assert.match(await page.locator(".usage-timeline .card-heading .badge").innerText(), /未分时段 3 分钟/);
  await page.locator(".usage-week .missing").click();
  assert.match(await page.locator(".usage-detail").innerText(), /无记录/);
  assert.ok(await page.locator(".usage-timeline .timeline-empty").isVisible());
  assert.match(await page.locator(".usage-timeline .timeline-empty").innerText(), /暂无时段明细/);
  await page.locator(".usage-week button").nth(3).click();
  assert.match(await page.locator(".usage-detail").innerText(), /0 分钟/);
  await page.locator("#month-range").click();
  assert.equal(await page.locator(".usage-month").count(), 2);
  assert.deepEqual(await page.locator(".usage-stats").last().locator("dd").allTextContents(), ["136 分钟", "45 分钟", "60 分钟"]);
  assert.equal(await page.locator(".usage-month button").count(), 60);
  const heatLevels = await page.locator(".usage-month button[data-level]").evaluateAll(
    nodes => [...new Set(nodes.map(n => n.dataset.level))]);
  assert.ok(heatLevels.length >= 2, "30-day heatmap should render multiple intensity levels");
  await page.locator(".usage-month button").first().click();
  assert.ok(await page.locator(".usage-timeline .timeline-empty").isVisible());
  await page.locator("#week-range").click();
  assert.ok(await page.locator("#quota-meter").isVisible(), "quota progress bar should be visible");
  assert.ok(await page.locator("#eye-meter").isVisible(), "eye-care progress bar should be visible");
  await page.locator('#limit-presets button[data-limit="90"]').click();
  assert.equal(await page.locator("#limit-minutes").inputValue(), "90");
  assert.equal(await page.locator('#limit-presets button[data-limit="90"]').getAttribute("aria-pressed"), "true");
  await page.locator('[data-add="30"]').click();
  assert.equal(await page.locator("#custom-minutes").inputValue(), "30");
  assert.match(await page.locator("#add-preview").innerText(), /55.*85/);
  assert.ok(await page.locator("#add-sim").isVisible(), "3-segment add simulation bar should be visible");
  assert.ok(await page.locator("#add-sim .add-sim-delta").evaluate(el => parseFloat(el.style.width) > 0),
    "add simulation delta segment should have positive width");
  await page.locator("#custom-minutes").fill("241");
  await page.locator(add).click();
  assert.equal(await page.locator("#add-preview").innerText(), "");
  await page.locator('[data-add="15"]').click();
  assert.equal(posts.length, 0);

  // Lose the response after the server applies the action, then lose the first poll.
  let accepted;
  await page.route(new URL(actions, page.url()).href, async route => {
    accepted = (await route.fetch()).status();
    await route.abort();
  }, {times: 1});
  await page.route("**" + results + "*", route => route.abort(), {times: 1});
  await page.locator(add).click();
  await page.locator("#check-receipt").waitFor();
  assert.equal(accepted, 202);
  assert.match(await page.locator("#receipt-text").innerText(), /尚未确认/);
  assert.ok(await page.locator(add).isDisabled());
  await page.locator("#check-receipt").click();
  await page.locator("#receipt-text").filter({hasText: "操作已生效"}).waitFor();
  assert.equal(posts.length, 1);
  assert.deepEqual(queries, [posts[0], posts[0]]);
  assert.equal(await page.locator("#activity-list li").count(), history + 1);
  for (const [filter, expected] of [
    ["grant", history + 1],
    ["control", 0],
    ["rule", 0],
    ["safety", 0],
    ["all", history + 1],
  ]) {
    const btn = page.locator(`#activity-filters button[data-activity-filter="${filter}"]`);
    await btn.click();
    assert.equal(await btn.getAttribute("aria-pressed"), "true");
    assert.equal(await page.locator("#activity-list li").count(), expected,
      `activity filter "${filter}" row count`);
    assert.equal(await page.locator("#no-activity").isVisible(), expected === 0,
      `activity empty notice for filter "${filter}"`);
  }
  await page.reload();
  await page.locator("#dashboard").waitFor();
  assert.equal(await page.locator("#balance").innerText(), String(balance + 15));
}

async function editBuffer(page, minutes) {
  await page.locator("#rules-tab").click();
  await page.locator("#rule-picker button").filter({hasText: "自主缓冲"}).click();
  await page.getByRole("button", {name: minutes + " 分钟", exact: true}).click();
  await page.locator("#rule-draft").waitFor();
}

async function checkConflict(first, second) {
  await editBuffer(first, 5);
  await editBuffer(second, 10);
  const {envelope: saved} = await submit(first, "#save-rule", "set_autonomy_policy");
  const [conflict] = await Promise.all([
    second.waitForResponse("**" + actions),
    second.locator("#save-rule").click(),
  ]);
  assert.equal(conflict.status(), 409);
  assert.equal((await conflict.json()).error_code, 606);
  await second.locator("#rule-conflict").waitFor();
  await second.locator("#load-latest:enabled").waitFor();
  const selection = second.locator('#rule-fields [aria-pressed="true"]');
  assert.equal(await selection.innerText(), "10 分钟");
  await second.locator("#load-latest").click();
  assert.equal(await selection.innerText(), "5 分钟");
  assert.ok(await second.locator("#save-rule").isDisabled());
  await editBuffer(second, 10);
  const {envelope: updated} = await submit(second, "#save-rule", "set_autonomy_policy");
  assert.notEqual(updated.expected_rules_sha256, saved.expected_rules_sha256);
  assert.equal(updated.payload.expected_rules_sha256, updated.expected_rules_sha256);
  await first.locator("#refresh").click();
  await first.locator('#rule-fields [aria-pressed="true"]').filter({hasText: "10 分钟"}).waitFor();
}

async function checkPasscodes(page, disabled = false) {
  await page.locator("#passcodes-tab").click();
  await page.locator("#passcodes-view").waitFor();
  await page.locator("#onetime-section").waitFor();
  await page.locator("#passcodes-count", {hasText: "2 / 8"}).waitFor();
  await page.locator("#passcodes-list .passcode-card").first().waitFor();
  await page.locator("#redemptions-list .redemption-item").first().waitFor();
  const initialText = await page.locator("#passcodes-list").innerText();
  assert.ok(initialText.includes("••••••••"), "passcode digits must be masked by default");
  assert.ok(!initialText.includes("11223344"), "passcode digits must not leak while masked");

  if (disabled) {
    assert.ok(await page.locator("#issue-code-btn").isDisabled(), "onetime issue must be disabled under protection");
    assert.ok(await page.locator("#passcodes-new").isDisabled(), "new passcode must be disabled under protection");
    const firstCard = page.locator("#passcodes-list .passcode-card").first();
    assert.ok(await firstCard.getByRole("button", {name: "编辑"}).isDisabled());
    assert.ok(await firstCard.getByRole("button", {name: "删除"}).isDisabled());
    const disableBtn = firstCard.getByRole("button", {name: "停用"});
    assert.ok(await disableBtn.isEnabled(), "emergency disable must stay enabled under protection");
    await submit(page, '#passcodes-list .passcode-card >> nth=0 >> button:has-text("停用")', "set_daily_passcode_enabled");
    await firstCard.locator(".badge", {hasText: "已停用"}).waitFor();
    return;
  }

  // Test segmented filter tabs
  await page.locator('#codes-filter button[data-codes-filter="onetime"]').click();
  assert.ok(await page.locator("#onetime-section").isVisible());
  assert.ok(await page.locator("#recurring-section").isHidden());
  assert.ok(await page.locator("#redemptions-section").isHidden());

  // Issue single code for today
  await page.locator('#onetime-minute-presets button[data-ot-min="30"]').click();
  await submit(page, "#issue-code-btn", "issue_offline_code");
  await page.locator("#issued-codes-result").waitFor();
  assert.equal(await page.locator("#issued-codes-list .issued-code-item").count(), 1);
  // Issue batch of 2 codes for tomorrow
  await page.locator('#onetime-date-mode button[data-ot-date="tomorrow"]').click();
  await page.locator('#onetime-count-group button[data-ot-count="2"]').click();
  await submit(page, "#issue-code-btn", "issue_offline_code");
  assert.equal(await page.locator("#issued-codes-list .issued-code-item").count(), 3);
  await page.locator("#issued-clear").click();
  assert.ok(await page.locator("#issued-codes-result").isHidden());

  await page.locator('#codes-filter button[data-codes-filter="all"]').click();
  assert.ok(await page.locator("#recurring-section").isVisible());
  assert.ok(await page.locator("#redemptions-section").isVisible());

  await page.locator("#passcodes-toggle-digits").click();
  assert.ok((await page.locator("#passcodes-list").innerText()).includes("11223344"));
  await page.locator("#passcodes-toggle-digits").click();
  assert.ok(!(await page.locator("#passcodes-list").innerText()).includes("11223344"));

  await page.locator("#passcodes-new").click();
  await page.locator("#passcode-dialog").waitFor();
  await page.locator("#passcode-label").fill("三宝");
  await page.locator("#passcode-code").fill("1234567");
  await page.locator("#passcode-save").click();
  await page.locator("#passcode-error").waitFor();
  await page.locator("#passcode-code").fill("22334455");
  await page.locator("#passcode-period").selectOption("weekly");
  await page.locator("#passcode-max-uses").fill("3");
  await page.locator("#passcode-day-filter").selectOption("any");
  await submit(page, "#passcode-save", "upsert_daily_passcode");
  await page.locator("#passcodes-count", {hasText: "3 / 8"}).waitFor();

  const card = page.locator("#passcodes-list .passcode-card").filter({hasText: "三宝"});
  await card.locator(".badge", {hasText: "可用 3/3"}).waitFor();
  await submit(page, '#passcodes-list .passcode-card:has-text("三宝") button:has-text("停用")', "set_daily_passcode_enabled");
  await card.locator(".badge", {hasText: "已停用"}).waitFor();
  await submit(page, '#passcodes-list .passcode-card:has-text("三宝") button:has-text("启用")', "set_daily_passcode_enabled");
  await card.locator(".badge", {hasText: "可用 3/3"}).waitFor();
  await card.getByRole("button", {name: "删除"}).click();
  await page.locator("#passcode-delete-dialog").waitFor();
  await submit(page, "#passcode-delete-confirm", "delete_daily_passcode");
  await page.locator("#passcodes-count", {hasText: "2 / 8"}).waitFor();
}

export async function runSmoke(browser, links, errors) {
  const paired = (scenario, width) => pairedPage(browser, links[scenario], "preview-switch", errors, width);
  const first = await paired("normal");
  await checkRecovery(first);
  console.log("PASS pairing, cancellation, interrupted receipt recovery and reload");
  await checkPasscodes(first, false);
  console.log("PASS daily passcodes CRUD, mask toggle and validation");
  const second = await paired("normal", 1280);
  await checkConflict(first, second);
  await first.locator("#settings").click();
  await first.locator("#forget").click();
  await first.reload();
  await first.locator("#welcome").waitFor();
  assert.ok(await first.evaluate(() => localStorage.getItem("playwise.lan.pairing.v1") === null));
  assert.ok(await first.locator("#dashboard").isHidden());
  await first.close();
  await second.close();
  console.log("PASS concurrent rule edits, draft protection and forget pairing");

  const extPage = await paired("extended");
  await checkExtendedFeatures(extPage);
  await extPage.close();

  for (const [scenario, button, type, code, message] of [
    ["bedtime", "#bedtime-action", "skip_bedtime", 317, "就寝限制"],
    ["school", "#school-action", "skip_school", 331, "上课限制"],
    ["eye_care", "#eye-action", "skip_eye_care_break", 324, "护眼休息"],
    ["dock", "#dock-action", "waive_dock_policy_today", 326, "电视模式限制"],
  ]) {
    const page = await paired(scenario);
    assert.equal(await page.locator("#availability").innerText(), "当前受限");
    const balance = await page.locator("#balance").innerText();
    await submit(page, add, "add_today_minutes", {errorCode: code});
    assert.ok((await page.locator("#receipt-text").innerText()).includes(message));
    assert.equal(await page.locator("#balance").innerText(), balance);
    await submit(page, button, type);
    assert.equal(await page.locator("#availability").innerText(), "当前可用");
    await page.close();
    console.log("PASS", scenario, "rejected add and", type);
  }

  const page = await paired("disabled");
  await page.locator("#disabled").waitFor();
  assert.ok(await page.locator(add).isDisabled());
  await editBuffer(page, 5);
  assert.ok(await page.locator("#save-rule").isDisabled());
  await checkPasscodes(page, true);
  await page.close();
  console.log("PASS disabled controls, rule save and emergency passcode disable");

  await checkPinLogin(browser, links, errors);
}

async function checkPinLogin(browser, links, errors) {
  const origin = new URL(links.normal).origin;
  const page = await browser.newPage({viewport: {width: 390, height: 844}, serviceWorkers: "block"});
  page.setDefaultTimeout(8000);
  page.on("pageerror", error => errors.push(error.message));
  await page.route("**/*", route => {
    if (new URL(route.request().url()).origin === origin) return route.continue();
    errors.push("unexpected origin");
    return route.abort();
  });
  await page.goto(origin + "/");
  await page.locator("#welcome").waitFor();
  assert.ok(await page.locator("#dashboard").isHidden());

  await page.locator("#pin-input").fill("110");
  await page.locator("#pin-submit").click();
  await page.locator("#pin-error").filter({hasText: "4–64"}).waitFor();

  await page.locator("#pin-input").fill("9999");
  const [wrong] = await Promise.all([
    page.waitForResponse(r => new URL(r.url()).pathname === "/api/v1/pin-session"),
    page.locator("#pin-submit").click(),
  ]);
  assert.equal(wrong.status(), 401);
  await page.locator("#pin-error").filter({hasText: "PIN 不正确"}).waitFor();

  await page.locator("#pin-input").fill("123456");
  const [ok, dash] = await Promise.all([
    page.waitForResponse(r => new URL(r.url()).pathname === "/api/v1/pin-session"),
    page.waitForResponse(r => new URL(r.url()).pathname === "/api/v1/dashboard"),
    page.locator("#pin-submit").click(),
  ]);
  assert.equal(ok.status(), 200);
  assert.equal(dash.status(), 200);
  await page.locator("#dashboard").waitFor();
  assert.ok(await page.locator("#welcome").isHidden());
  assert.equal(await page.locator("#connected-device").innerText(), "preview-switch");
  assert.ok(await page.evaluate(() => localStorage.getItem("playwise.lan.pairing.v1") === null));
  assert.ok(await page.evaluate(() => sessionStorage.getItem("playwise.lan.pin-session.v1") !== null));

  const balance = Number(await page.locator("#balance").innerText());
  await page.reload();
  await page.locator("#dashboard").waitFor();
  await submit(page, add, "add_today_minutes");
  assert.equal(await page.locator("#balance").innerText(), String(balance + 15));

  await page.locator("#settings").click();
  assert.equal(await page.locator("#forget").innerText(), "退出临时登录");
  await page.locator("#forget").click();
  await page.locator("#welcome").waitFor();
  assert.ok(await page.evaluate(() => sessionStorage.getItem("playwise.lan.pin-session.v1") === null));
  await page.close();
  console.log("PASS welcome PIN login, sessionStorage reload, signed action and sign out");
}

async function checkExtendedFeatures(page) {
  await page.locator("#today-tab").click();
  // Skip next bedtime/school window ahead of time and undo
  await submit(page, "#bedtime-action", "skip_bedtime");
  await submit(page, "#bedtime-action", "clear_bedtime_skip");
  await submit(page, "#school-action", "skip_school");
  await submit(page, "#school-action", "clear_school_skip");

  // Activity keyword search & CSV export button
  const totalRows = await page.locator("#activity-list li").count();
  assert.ok(totalRows >= 1);
  await page.locator("#activity-search").fill("加时");
  assert.ok(await page.locator("#activity-list li").count() >= 1);
  await page.locator("#activity-search").fill("no-matching-keyword-xyz");
  assert.equal(await page.locator("#activity-list li").count(), 0);
  assert.ok(await page.locator("#no-activity").isVisible());
  await page.locator("#activity-search").fill("");
  assert.equal(await page.locator("#activity-list li").count(), totalRows);
  await page.locator("#activity-export-csv").click();

  // Health dialog from settings drawer
  await page.locator("#settings").click();
  await page.locator("#open-health").click();
  await page.locator("#health-dialog").waitFor();
  assert.ok((await page.locator("#health-content").innerText()).length > 0);
  await page.locator("#close-health").click();

  // Calendar panel year navigation and region switch with confirmation dialog
  await page.locator("#planner-tab").click();
  await page.locator("#calendar-body .calendar-group").first().waitFor();
  const initialYear = await page.locator("#calendar-year-label").innerText();
  await page.locator("#calendar-next-year").click();
  assert.notEqual(await page.locator("#calendar-year-label").innerText(), initialYear);
  await page.locator("#calendar-prev-year").click();
  assert.equal(await page.locator("#calendar-year-label").innerText(), initialYear);
  await page.locator("#calendar-select").selectOption("demo-jp");
  await page.locator("#calendar-activate").click();
  await page.locator("#calendar-confirm-dialog").waitFor();
  await submit(page, "#calendar-confirm-ok", "activate_holiday_calendar");
  await page.locator("#calendar-active-badge").filter({hasText: "日本"}).waitFor();
  await page.locator("#calendar-select").selectOption("builtin-cn");
  await page.locator("#calendar-activate").click();
  await page.locator("#calendar-confirm-dialog").waitFor();
  await submit(page, "#calendar-confirm-ok", "activate_holiday_calendar");
  console.log("PASS extended features: next-window skip, activity search/CSV, health dialog, calendar switch");
}
