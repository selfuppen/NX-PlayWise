import assert from "node:assert/strict";
import {actions, add, pairedPage, results, submit} from "./browser.mjs";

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
  assert.equal(await page.locator(".usage-week button").count(), 7);
  await page.locator(".usage-week .missing").click();
  assert.match(await page.locator(".usage-detail").innerText(), /无记录/);
  await page.locator(".usage-week button").nth(3).click();
  assert.match(await page.locator(".usage-detail").innerText(), /0 分钟/);
  await page.locator("#month-range").click();
  assert.equal(await page.locator(".usage-month").count(), 2);
  assert.equal(await page.locator(".usage-month button").count(), 60);
  await page.locator("#week-range").click();
  await page.locator('[data-add="30"]').click();
  assert.equal(await page.locator("#custom-minutes").inputValue(), "30");
  assert.match(await page.locator("#add-preview").innerText(), /55.*85/);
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

export async function runSmoke(browser, links, errors) {
  const paired = (scenario, width) => pairedPage(browser, links[scenario], "preview-switch", errors, width);
  const first = await paired("normal");
  await checkRecovery(first);
  console.log("PASS pairing, cancellation, interrupted receipt recovery and reload");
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
  await page.close();
  console.log("PASS disabled controls and rule save");
}
