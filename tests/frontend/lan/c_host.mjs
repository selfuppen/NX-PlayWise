import assert from "node:assert/strict";
import {add, pairedPage, submit} from "./browser.mjs";

export async function runCBackend(browser, links, errors, device, armPending) {
  const paths = new Set(["/", "/api/v1/challenge", "/api/v1/session", "/api/v1/dashboard"]);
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
  await page.close();
  return [denied, skipped, added].map(({envelope}) => envelope.request_id);
}
