import assert from "node:assert/strict";
import {actions, add, pairedPage, results} from "./browser.mjs";

const actionType = "add_today_minutes";
const minutes = 15;
const previewDay = 2484; // 2026-10-20
const dashboard = "/api/v1/dashboard";
const pathname = entry => new URL(entry.url()).pathname;

function observe(page) {
  const posts = [], queries = [], receipts = [];
  page.on("request", request => {
    const path = pathname(request);
    if (path === actions && request.method() === "POST") posts.push(request);
    if (path.startsWith(results)) queries.push(path);
  });
  page.on("response", response => {
    if (pathname(response).startsWith(results)) receipts.push(response);
  });
  return {page, posts, queries, receipts};
}

async function readView(page) {
  const [response] = await Promise.all([
    page.waitForResponse(r => pathname(r) === dashboard && r.request().method() === "GET"),
    page.locator("#refresh").click(),
  ]);
  assert.equal(response.status(), 200);
  const data = await response.json();
  assert.equal(data.ok, true);
  assert.equal(data.state.day_index, previewDay);
  assert.match(data.rules_sha256, /^[a-f0-9]{64}$/);
  await page.locator("#refresh:enabled").waitFor();
  const balance = data.state.remaining_minutes;
  assert.equal(await page.locator("#balance").innerText(), String(balance));
  const rows = await page.locator("#activity-list li").allInnerTexts();
  assert.equal(rows.length, data.activity.length);
  return {balance, rows, hash: data.rules_sha256, activity: data.activity, time: data.remote.server_time};
}

async function race(pages) {
  let release;
  const start = new Promise(resolve => { release = resolve; });
  const arrived = new Set();
  // Each page signs its own POST. Release all four only after they reach the route.
  const routes = pages.map(page => ({
    page,
    url: new URL(actions, page.url()).href,
    async hold(route) {
      if (route.request().method() !== "POST") return route.continue();
      arrived.add(page);
      if (arrived.size === pages.length) release(true);
      return (await start) ? route.continue() : route.abort();
    },
  }));
  try {
    await Promise.all(routes.map(({page, url, hold}) => page.route(url, hold, {times: 1})));
    return await Promise.all(pages.map(async page => {
      const [post] = await Promise.all([
        page.waitForResponse(r => pathname(r) === actions && r.request().method() === "POST"),
        page.locator(add).click(),
      ]);
      return post;
    }));
  } finally {
    // A click or response timeout also releases any parked routes so cleanup can proceed.
    release(false);
    await Promise.all(routes.map(({page, url, hold}) => page.unroute(url, hold)));
  }
}

export async function runConcurrency(browser, links, errors, device = "preview-switch") {
  const clients = [];
  try {
    for (let i = 0; i < 4; i++) {
      clients.push(observe(await pairedPage(browser, links.normal, device, errors)));
    }
    const pages = clients.map(client => client.page);
    assert.equal(new Set(pages.map(page => page.context())).size, 4);
    const initial = await Promise.all(pages.map(readView));
    let [before] = initial;
    for (const view of initial) assert.deepEqual(view, before);
    assert.equal(before.balance, 55);

    const requestIds = new Set();
    // Pairing/initial reads plus two rounds use 36 of the Preview's 64 nonce slots.
    for (let round = 1; round <= 2; round++) {
      const posts = await race(pages);
      assert.deepEqual(posts.map(post => post.status()).sort(), [202, 409, 409, 409], `round ${round}`);
      const sessions = await Promise.all(posts.map(post => post.request().headerValue("x-playwise-session")));
      assert.ok(sessions.every(Boolean) && new Set(sessions).size === 4, "expected four authenticated sessions");

      await Promise.all(posts.map(async (post, i) => {
        const {page, queries, receipts} = clients[i];
        const envelope = post.request().postDataJSON();
        const id = envelope.request_id;
        assert.match(id, /^lan-[a-f0-9]{32}$/);
        assert.ok(!requestIds.has(id), "request ID reused across submissions");
        requestIds.add(id);
        assert.equal(envelope.expected_day_index, previewDay);
        assert.equal(envelope.expected_rules_sha256, before.hash);
        assert.equal(envelope.payload.request_id, id);
        assert.equal(envelope.payload.type, actionType);
        assert.deepEqual(envelope.payload.payload, {minutes});

        const posted = await post.json();
        const receiptText = page.locator("#receipt-text");
        if (post.status() === 202) {
          assert.deepEqual(posted, {ok: true, status: "pending", request_id: id});
          await receiptText.filter({hasText: "操作已生效"}).waitFor();
          assert.deepEqual(queries.splice(0), [results + id]);
          assert.equal(receipts.length, 1, "expected one ready receipt response");
          const [response] = receipts.splice(0);
          assert.equal(response.status(), 200);
          const {ok, status, receipt} = await response.json();
          assert.equal(ok, true);
          assert.equal(status, "ready");
          assert.equal(receipt.request_id, id);
          assert.equal(receipt.type, actionType);
          assert.equal(receipt.status, "ok");
          assert.equal(receipt.state.remaining_minutes, before.balance + minutes);
        } else {
          assert.deepEqual(posted, {ok: false, error_code: 606, reason: "remote_rules_conflict"});
          await receiptText.filter({hasText: "已刷新规则。请核对最新状态后再操作。"}).waitFor();
        }
        await page.locator("#refresh:enabled").waitFor();
        assert.ok(await page.locator("#check-receipt").isHidden());
      }));

      const views = await Promise.all(pages.map(readView));
      const [after] = views;
      for (const view of views) assert.deepEqual(view, after);
      assert.notEqual(after.hash, before.hash);
      assert.equal(after.balance, before.balance + minutes);
      assert.deepEqual(after.activity, [...before.activity, {
        version: 1, day_index: previewDay, occurred_at: after.time,
        action: "today_add", minutes, effective_minutes: minutes,
      }]);
      assert.deepEqual(after.rows.slice(1), before.rows);
      assert.match(after.rows[0], /^快速加时 · 15 分钟/);
      for (const client of clients) {
        assert.equal(client.posts.splice(0).length, 1, "unexpected Action POST after one click");
        assert.deepEqual(client.queries, [], "unexpected receipt query");
        assert.equal(client.receipts.length, 0, "unexpected receipt response");
      }
      before = after;
    }
  } finally {
    await Promise.all(clients.map(({page}) => page.close()));
  }
  console.log("PASS two four-session races: one receipt, three 409/606 conflicts and +15 minutes per round");
}
