// Optional Playwright driver. The launcher supplies private fixture links on stdin.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import path from "node:path";
import {pathToFileURL} from "node:url";

const suites = new Map([
  ["smoke", async () => (await import("./lan/smoke.mjs")).runSmoke],
  ["faults", async () => (await import("./lan/faults.mjs")).runFaults],
  ["concurrency", async () => (await import("./lan/concurrency.mjs")).runConcurrency],
  ["rules", async () => (await import("./lan/rules.mjs")).runRules],
]);

const input = JSON.parse(readFileSync(0, "utf8"));
const {suite = "smoke", links = input, device} = input;
const {chromium} = await import(process.argv[2]
  ? pathToFileURL(path.join(process.argv[2], "playwright/index.mjs")).href
  : "playwright");

const errors = [];
const browser = await chromium.launch({channel: "chrome", headless: true});
try {
  const loadSuite = suites.get(suite);
  assert.ok(loadSuite, "Unknown browser suite");
  const run = await loadSuite();
  const evidence = await run(browser, links, errors, device);
  assert.deepEqual(errors, []);
  if (evidence) console.log(JSON.stringify(evidence));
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
