// Optional Playwright driver. run_lan_browser.py supplies isolated preview links on stdin.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import path from "node:path";
import {pathToFileURL} from "node:url";

const links = JSON.parse(readFileSync(0, "utf8"));
const {chromium} = await import(process.argv[2]
  ? pathToFileURL(path.join(process.argv[2], "playwright/index.mjs")).href
  : "playwright");
const actions = "/api/v1/actions";
const results = "/api/v1/results/";
const add = '[data-add="15"]';
const errors = [];

async function paired(browser, scenario, width = 390) {
  const url = new URL(links[scenario]);
  assert.equal(url.hostname, "127.0.0.1");
  const page = await browser.newPage({viewport: {width, height: 844}, serviceWorkers: "block"});
  page.setDefaultTimeout(8000);
  page.on("pageerror", error => errors.push(error.message));
  const secret = new URLSearchParams(url.hash.slice(1)).get("remote_secret");
  page.on("request", request => {
    if ([request.url(), request.postData(), JSON.stringify(request.headers())].some(s => s?.includes(secret))) {
      errors.push("exposed pairing secret");
    }
  });
  await page.route("**/*", route => {
    if (new URL(route.request().url()).origin === url.origin) return route.continue();
    errors.push("unexpected origin");
    return route.abort();
  });
  await page.goto(url.href);
  await page.locator("#dashboard").waitFor();
  assert.ok(page.url() === url.origin + "/", "pairing fragment was not cleared");
  assert.equal(await page.locator("#connected-device").innerText(), "preview-switch");
  return page;
}

// Match the browser's own signed submission and subsequent read to the rendered receipt.
async function submit(page, selector, type, errorCode = 0) {
  const [post, result] = await Promise.all([
    page.waitForResponse("**" + actions),
    page.waitForResponse(r => new URL(r.url()).pathname.startsWith(results) && r.status() === 200),
    page.locator(selector).click(),
  ]);
  const envelope = post.request().postDataJSON();
  assert.equal(post.status(), 202);
  assert.equal(envelope.payload.type, type);
  assert.equal((await post.json()).request_id, envelope.request_id);
  assert.equal(new URL(result.url()).pathname, results + envelope.request_id);
  const {receipt} = await result.json();
  assert.equal(receipt.request_id, envelope.request_id);
  assert.equal(receipt.type, type);
  assert.equal(receipt.status, errorCode ? "error" : "ok");
  assert.equal(receipt.error?.code ?? 0, errorCode);
  await page.locator("#refresh:enabled").waitFor();
  if (!errorCode) assert.match(await page.locator("#receipt-text").innerText(), /操作已生效/);
  return envelope;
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
  const saved = await submit(first, "#save-rule", "set_autonomy_policy");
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
  const updated = await submit(second, "#save-rule", "set_autonomy_policy");
  assert.notEqual(updated.expected_rules_sha256, saved.expected_rules_sha256);
  assert.equal(updated.payload.expected_rules_sha256, updated.expected_rules_sha256);
  await first.locator("#refresh").click();
  await first.locator('#rule-fields [aria-pressed="true"]').filter({hasText: "10 分钟"}).waitFor();
}

async function run(browser) {
  const first = await paired(browser, "normal");
  await checkRecovery(first);
  console.log("PASS pairing, cancellation, interrupted receipt recovery and reload");
  const second = await paired(browser, "normal", 1280);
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
    const page = await paired(browser, scenario);
    assert.equal(await page.locator("#availability").innerText(), "当前受限");
    const balance = await page.locator("#balance").innerText();
    await submit(page, add, "add_today_minutes", code);
    assert.ok((await page.locator("#receipt-text").innerText()).includes(message));
    assert.equal(await page.locator("#balance").innerText(), balance);
    await submit(page, button, type);
    assert.equal(await page.locator("#availability").innerText(), "当前可用");
    await page.close();
    console.log("PASS", scenario, "rejected add and", type);
  }

  const page = await paired(browser, "disabled");
  await page.locator("#disabled").waitFor();
  assert.ok(await page.locator(add).isDisabled());
  await editBuffer(page, 5);
  assert.ok(await page.locator("#save-rule").isDisabled());
  await page.close();
  assert.deepEqual(errors, []);
  console.log("PASS disabled controls and rule save");
}

const browser = await chromium.launch({channel: "chrome", headless: true});
try {
  await run(browser);
} catch (error) {
  let message = String(error.stack ?? error);
  for (const link of Object.values(links)) {
    const secret = new URLSearchParams(new URL(link).hash.slice(1)).get("remote_secret");
    message = message.replaceAll(secret, "[redacted]");
  }
  console.error(message);
  process.exitCode = 1;
} finally {
  await browser.close();
}
