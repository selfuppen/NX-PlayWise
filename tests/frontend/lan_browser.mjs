// Optional Playwright driver. The launcher supplies private fixture links on stdin.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import path from "node:path";
import {createInterface} from "node:readline";
import {pathToFileURL} from "node:url";

const suites = new Map([
  ["smoke", async () => (await import("./lan/smoke.mjs")).runSmoke],
  ["faults", async () => (await import("./lan/faults.mjs")).runFaults],
  ["concurrency", async () => (await import("./lan/concurrency.mjs")).runConcurrency],
  ["visual", async () => (await import("./lan/visual.mjs")).runVisual],
  ["rules", async () => (await import("./lan/rules.mjs")).runRules],
  ["c-host", async () => (await import("./lan/c_host.mjs")).runCBackend],
]);

const cHostMode = process.argv.at(-1) === "--c-host";
const control = cHostMode ? createInterface({input: process.stdin, crlfDelay: Infinity}) : null;
const lines = control?.[Symbol.asyncIterator]();
const input = JSON.parse(lines ? (await lines.next()).value : readFileSync(0, "utf8"));
const {suite = "smoke", links = input, device} = input;
const nodeModules = process.argv[2] === "--c-host" ? undefined : process.argv[2];
const {chromium} = await import(nodeModules
  ? pathToFileURL(path.join(nodeModules, "playwright/index.mjs")).href
  : "playwright");

const errors = [];
const browser = await chromium.launch({channel: "chrome", headless: true});
try {
  const loadSuite = suites.get(suite);
  assert.ok(loadSuite, "Unknown browser suite");
  const run = await loadSuite();
  const evidence = cHostMode ? await run(browser, links, errors, device, async () => {
    console.log("ARM");
    assert.ok((await lines.next()).value === "ARMED", "C Host fixture did not arm the pending request");
  }) : await run(browser, links, errors, device);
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
  control?.close();
  if (control) process.stdin.pause();
  await browser.close();
}
