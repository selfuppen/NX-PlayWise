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

const args = process.argv.slice(2);
const checkMode = args.at(-1) === "--check-browser";
const cHostMode = args.at(-1) === "--c-host";
const visualMode = args.at(-1) === "--visual";
if (checkMode || cHostMode || visualMode) args.pop();
const [nodeModules] = args;
const control = cHostMode ? createInterface({input: process.stdin, crlfDelay: Infinity}) : null;
const lines = control?.[Symbol.asyncIterator]();

function redact(error, links) {
  let message = String(error.stack ?? error).replace(/https?:\/\/[^\s'"<>]+#[^\s'"<>]*/g, "[pairing URL]");
  for (const link of Object.values(links)) {
    const secret = new URLSearchParams(new URL(link).hash.slice(1)).get("remote_secret");
    if (secret) message = message.replaceAll(secret, "[redacted]");
  }
  return message.replace(/\b[0-9a-f]{32,64}\b/gi, "[redacted]");
}

async function runDriver() {
  let chromium;
  try {
    ({chromium} = await import(nodeModules
      ? pathToFileURL(path.join(nodeModules, "playwright/index.mjs")).href
      : "playwright"));
    assert.equal(typeof chromium?.launch, "function");
  } catch {
    console.error("Playwright could not be loaded");
    return 2;
  }

  let browser;
  try {
    // Partial software raster can shift antialiased corner channels by ±1 between frames.
    browser = await chromium.launch({channel: "chrome", headless: true, timeout: 20000,
      args: visualMode ? ["--disable-gpu", "--disable-partial-raster"] : []});
  } catch {
    console.error("Headless Google Chrome could not be launched");
    return 3;
  }

  let links = {};
  try {
    if (checkMode) return 0;
    const input = JSON.parse(lines ? (await lines.next()).value : readFileSync(0, "utf8"));
    const {suite = "smoke", device} = input;
    links = input.links ?? input;
    const loadSuite = suites.get(suite);
    assert.ok(loadSuite, "Unknown browser suite");
    const run = await loadSuite();
    const errors = [];
    const evidence = cHostMode ? await run(browser, links, errors, device, async () => {
      console.log("ARM");
      assert.equal((await lines.next()).value, "ARMED", "C Host fixture did not arm the pending request");
    }) : await run(browser, links, errors, device);
    assert.deepEqual(errors, []);
    if (evidence) console.log(JSON.stringify(evidence));
    return 0;
  } catch (error) {
    console.error(redact(error, links));
    return 1;
  } finally {
    await browser.close();
  }
}

try {
  process.exitCode = await runDriver();
} finally {
  control?.close();
  if (control) process.stdin.pause();
}
