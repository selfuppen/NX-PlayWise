import assert from "node:assert/strict";
import {actions, add, pairedPage, results, submit} from "./browser.mjs";

const dashboard = "/api/v1/dashboard";
const challenge = "/api/v1/challenge";
const session = "/api/v1/session";
const refresh = "#refresh";
const networkError = "无法读取 Switch 响应";

const pathname = request => new URL(request.url()).pathname;
const at = (page, path) => new URL(path, page.url()).href;

async function waitForConnection(page, label, notice) {
  await page.locator("#connection-label").getByText(label, {exact: true}).waitFor();
  if (notice) {
    await page.locator("#notice").filter({hasText: notice}).waitFor();
    assert.ok(await page.locator(add).isDisabled());
  } else {
    await page.locator(`${add}:enabled`).waitFor();
    assert.ok(await page.locator("#notice").isHidden());
  }
}

async function assertDashboard(page, balance, history) {
  assert.equal(await page.locator("#balance").innerText(), String(balance));
  assert.equal(await page.locator("#activity-list li").count(), history);
}

async function checkReceiptTimeout(page) {
  const balance = Number(await page.locator("#balance").innerText());
  const history = await page.locator("#activity-list li").count();
  const posts = [], queries = [];
  const track = request => {
    const path = pathname(request);
    if (path === actions) posts.push(request.postDataJSON().request_id);
    if (path.startsWith(results)) queries.push(path.slice(results.length));
  };
  page.on("request", track);
  try {
    // The write receives its 202. Only the first receipt GET hangs, with no upstream response.
    await page.route(at(page, results + "*"), () => {}, {times: 1});
    const [accepted, stalled] = await Promise.all([
      page.waitForResponse(at(page, actions)),
      page.waitForRequest(request => pathname(request).startsWith(results)),
      page.locator(add).click(),
    ]);
    const id = accepted.request().postDataJSON().request_id;
    assert.equal(accepted.status(), 202);
    assert.equal((await accepted.json()).request_id, id);
    assert.equal(pathname(stalled), results + id);
    assert.ok(await page.locator("#check-receipt").isHidden());
    assert.ok(await page.locator(add).isDisabled());

    const [failed] = await Promise.all([
      page.waitForEvent("requestfailed", request => request === stalled),
      page.clock.fastForward(12000),
    ]);
    assert.equal(failed.failure()?.errorText, "net::ERR_ABORTED");
    await page.locator("#check-receipt").waitFor();
    await page.locator("#receipt-text").filter({hasText: "尚未确认"}).waitFor();
    await page.locator("#notice").filter({hasText: networkError}).waitFor();
    assert.ok(await page.locator(add).isDisabled());
    await assertDashboard(page, balance, history);
    assert.deepEqual(posts, [id]);
    assert.deepEqual(queries, [id]);

    const [reply] = await Promise.all([
      page.waitForResponse(at(page, results + id)),
      page.locator("#check-receipt").click(),
    ]);
    assert.equal(reply.status(), 200);
    const {receipt} = await reply.json();
    assert.equal(receipt.request_id, id);
    assert.equal(receipt.type, "add_today_minutes");
    assert.equal(receipt.status, "ok");
    await page.locator("#receipt-text").filter({hasText: "操作已生效"}).waitFor();
    await waitForConnection(page, "已连接");
    await assertDashboard(page, balance + 15, history + 1);
    assert.deepEqual(posts, [id]);
    assert.deepEqual(queries, [id, id]);
  } finally {
    page.off("request", track);
  }
  console.log("PASS acknowledged write, receipt GET timeout and single execution");
}

async function checkOffline(page) {
  const context = page.context();
  await context.setOffline(true);
  try {
    const [failed] = await Promise.all([
      page.waitForEvent("requestfailed", request => pathname(request) === dashboard),
      page.locator(refresh).click(),
    ]);
    assert.equal(failed.failure()?.errorText, "net::ERR_INTERNET_DISCONNECTED");
    await waitForConnection(page, "连接中断", networkError);
  } finally {
    await context.setOffline(false);
  }
  const [response] = await Promise.all([
    page.waitForResponse(at(page, dashboard)),
    page.locator(refresh).click(),
  ]);
  assert.equal(response.status(), 200);
  await waitForConnection(page, "已连接");
  console.log("PASS browser offline and dashboard reconnect");
}

async function checkSessionLoss(page) {
  await page.route(at(page, dashboard), route => route.continue({
    headers: {...route.request().headers(), "x-playwise-session": "0".repeat(32)},
  }), {times: 1});
  const [rejected, handshake, exchanged, retried] = await Promise.all([
    page.waitForResponse(response => pathname(response) === dashboard && response.status() === 401),
    page.waitForResponse(at(page, challenge)),
    page.waitForResponse(at(page, session)),
    page.waitForResponse(response => pathname(response) === dashboard && response.status() === 200),
    page.locator(refresh).click(),
  ]);
  assert.equal((await rejected.json()).error_code, 600);
  assert.equal(handshake.status(), 200);
  assert.equal(exchanged.status(), 200);
  assert.equal(retried.request().headers()["x-playwise-session"], (await exchanged.json()).session_id);
  await waitForConnection(page, "已连接");
  console.log("PASS rejected session, fresh handshake and dashboard retry");
}

async function checkRotation(page, rotated, secret, device, errors) {
  const origin = new URL(page.url()).origin;
  page.on("request", request => {
    if ([request.url(), request.postData(), JSON.stringify(request.headers())].some(value => value?.includes(secret))) {
      errors.push("exposed rotated pairing secret");
    }
  });
  // Keep the document and stored pairing on the original origin. Only the API moves
  // to a fresh preview, whose own challenge/signature code rejects the old credentials.
  await page.route(origin + "/api/v1/**", async route => {
    const response = await route.fetch({
      url: rotated.origin + pathname(route.request()), maxRedirects: 0, timeout: 8000,
    });
    await route.fulfill({response});
  });
  const [stale, denied] = await Promise.all([
    page.waitForResponse(at(page, dashboard)),
    page.waitForResponse(at(page, session)),
    page.locator(refresh).click(),
  ]);
  assert.equal(stale.status(), 401);
  assert.equal((await stale.json()).error_code, 600);
  assert.equal(denied.status(), 401);
  assert.equal((await denied.json()).error_code, 601);
  await waitForConnection(page, "连接中断", "配对凭据或签名无效");

  await page.locator("#settings").click();
  await page.locator("#device-id").fill(device);
  await page.locator("#remote-secret").fill(secret);
  const [exchanged, recovered] = await Promise.all([
    page.waitForResponse(at(page, session)),
    page.waitForResponse(at(page, dashboard)),
    page.locator("#pair-submit").click(),
  ]);
  assert.equal(exchanged.status(), 200);
  assert.equal(recovered.status(), 200);
  await waitForConnection(page, "已连接");
  assert.equal(await page.locator("#remote-secret").inputValue(), "");
  const balance = Number(await page.locator("#balance").innerText());
  const history = await page.locator("#activity-list li").count();
  await submit(page, add, "add_today_minutes");
  await assertDashboard(page, balance + 15, history + 1);
  console.log("PASS rotated preview rejected old proof and accepted a newly paired write");
}

export async function runFaults(browser, links, errors, device = "preview-switch") {
  const normal = new URL(links.normal);
  assert.ok(links.rotated, "faults requires a second normal preview in links.rotated");
  const rotated = new URL(links.rotated);
  const secret = new URLSearchParams(rotated.hash.slice(1)).get("remote_secret");
  const oldSecret = new URLSearchParams(normal.hash.slice(1)).get("remote_secret");
  for (const url of [normal, rotated]) {
    assert.equal(url.protocol, "http:");
    assert.equal(url.hostname, "127.0.0.1");
  }
  assert.notEqual(rotated.origin, normal.origin);
  assert.ok(oldSecret && secret && secret !== oldSecret, "rotation requires two distinct fixture secrets");
  const page = await pairedPage(browser, links.normal, device, errors);
  try {
    // Reload so the application creates its timers under the virtual clock.
    await page.clock.install();
    await page.reload();
    await waitForConnection(page, "已连接");
    await checkReceiptTimeout(page);
    await checkOffline(page);
    await checkSessionLoss(page);
    await checkRotation(page, rotated, secret, device, errors);
  } finally {
    await page.context().close();
  }
}
