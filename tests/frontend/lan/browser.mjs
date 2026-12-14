import assert from "node:assert/strict";

export const actions = "/api/v1/actions";
export const results = "/api/v1/results/";
export const add = '[data-add="15"]';

export async function readDashboard(page, update) {
  const [response] = await Promise.all([
    page.waitForResponse(response => new URL(response.url()).pathname === "/api/v1/dashboard"
      && response.request().method() === "GET" && response.status() === 200),
    update(),
  ]);
  const dashboard = await response.json();
  assert.equal(dashboard.ok, true);
  await page.locator("#refresh:enabled").waitFor();
  return dashboard;
}

export async function openRule(page, title) {
  await page.getByRole("button", {name: "规则管理", exact: true}).click();
  await page.locator("#rule-picker").getByText(title, {exact: true}).click();
  await page.getByRole("heading", {name: title, exact: true}).waitFor();
  return page.locator("#rule-fields");
}

export async function pairedPage(browser, link, device, errors, width = 390, observe) {
  const url = new URL(link);
  assert.equal(url.hostname, "127.0.0.1");
  const page = await browser.newPage({viewport: {width, height: 844}, serviceWorkers: "block"});
  page.setDefaultTimeout(8000);
  observe?.(page);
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
  const response = await page.goto(url.href);
  assert.equal(response.status(), 200);
  assert.equal(response.headers()["content-encoding"], "gzip");
  await page.locator("#dashboard").waitFor();
  assert.ok(page.url() === url.origin + "/", "pairing fragment was not cleared");
  assert.equal(await page.locator("#connected-device").innerText(), device);
  return page;
}

// Match the signed browser submission, any receipt query and the rendered outcome.
export async function submit(page, selector, type, {errorCode = 0, pending = true} = {}) {
  const [post, result] = await Promise.all([
    page.waitForResponse("**" + actions),
    pending && page.waitForResponse(r => new URL(r.url()).pathname.startsWith(results) && r.status() === 200),
    page.locator(selector).click(),
  ]);
  const envelope = post.request().postDataJSON();
  assert.equal(post.status(), pending ? 202 : 200);
  assert.equal(envelope.payload.type, type);
  assert.equal(envelope.payload.request_id, envelope.request_id);
  const posted = await post.json();
  if (pending) {
    assert.equal(posted.request_id, envelope.request_id);
    assert.equal(new URL(result.url()).pathname, results + envelope.request_id);
  }
  const resolved = pending ? await result.json() : posted;
  assert.equal(resolved.status, "ready");
  const {receipt} = resolved;
  assert.equal(receipt.request_id, envelope.request_id);
  assert.equal(receipt.type, type);
  assert.equal(receipt.status, errorCode ? "error" : "ok");
  assert.equal(receipt.error?.code ?? 0, errorCode);
  await page.locator("#refresh:enabled").waitFor();
  if (!errorCode) assert.match(await page.locator("#receipt-text").innerText(), /操作已生效/);
  return {envelope, receipt};
}
