import assert from "node:assert/strict";
import {createHash} from "node:crypto";
import {mkdir, readFile, writeFile} from "node:fs/promises";
import path from "node:path";
import {actions, pairedPage} from "./browser.mjs";

const fixedTime = Date.UTC(2026, 9, 20, 12);
const locales = {
  "zh-Hans": {today: "今日总览", rules: "规则管理", school: "上课／禁玩", add: "添加时段",
    days: ["周一", "周二", "周三", "周四", "周五", "周六", "周日"]},
  "zh-Hant": {today: "今日總覽", rules: "規則管理", school: "上課／禁玩", add: "新增時段",
    days: ["週一", "週二", "週三", "週四", "週五", "週六", "週日"]},
  en: {today: "Today", rules: "Manage rules", school: "School & no-play hours", add: "Add window",
    days: ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]},
};

async function applyPreferences(page, language, mode) {
  await page.locator("#settings").click();
  // Force an actual language change even for the default locale.
  if (language === "zh-Hans") await page.locator("#language").selectOption("en");
  await page.locator("#language").selectOption(language);
  await page.locator("#mode").selectOption(mode);
  await page.locator("#close-settings").click();
}

async function checkPreferences(page, language, mode, labels) {
  const root = page.locator("html");
  assert.equal(await root.getAttribute("lang"), language);
  assert.equal(await root.getAttribute("data-color-mode"), mode);
  assert.equal(await root.evaluate(el => getComputedStyle(el).colorScheme), mode);
  assert.equal(await page.locator("#language").inputValue(), language);
  assert.equal(await page.locator("#mode").inputValue(), mode);
  assert.equal(await page.locator("#rules-tab").innerText(), labels.rules);
  assert.ok(await page.locator("#settings-drawer").isHidden(), "settings drawer must be closed before capture");
  return root.evaluate(el => getComputedStyle(el).backgroundColor);
}

const layoutGroups = [
  ".topbar-inner", ".header-tools", ".view-switch", "#today-view", ".hero", ".facts > div",
  ".policies", ".autonomy-strip", ".usage-insights", ".card-heading", ".quick", ".action-grid", ".input-row",
  ".activity-filters", ".activity li", ".activity-tools",
  "#planner-view", "#month-grid", ".month-nav", ".schedule-row", ".usage-stats", ".usage-timeline", ".timeline-spans", ".copy-schedule",
  ".calendar-panel", ".calendar-controls",
  "#rule-picker", "#rule-picker button", ".rule-workspace", ".quota-comparison", ".rule-row",
  ".rule-slot", ".rule-pair", ".rule-check", ".rule-field", ".rule-footer",
  ".codes-filter", ".onetime-card", ".redemptions-card",
].join(", ");

async function checkLayout(page, width, view) {
  const issues = await page.evaluate(({width, view, groups}) => {
    const root = document.documentElement;
    const problems = [];
    const tolerance = 1;
    const name = element => element.id || `${element.tagName.toLowerCase()}.${element.className}`;
    const visible = element => element.getClientRects().length && getComputedStyle(element).visibility === "visible";
    const contains = (outer, inner) => inner.left >= outer.left - tolerance && inner.right <= outer.right + tolerance;
    const overlaps = (a, b) => Math.min(a.right, b.right) - Math.max(a.left, b.left) > tolerance &&
      Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top) > tolerance;

    if (window.innerWidth !== width || root.scrollWidth > root.clientWidth + tolerance) {
      problems.push(`horizontal page overflow or wrong viewport (${window.innerWidth}/${root.clientWidth}/${root.scrollWidth})`);
    }
    for (const parent of [...document.querySelectorAll(groups)].filter(visible)) {
      const bounds = parent.getBoundingClientRect();
      const children = [...parent.children].filter(child => child.id !== "scene" && visible(child));
      const boxes = children.map(child => child.getBoundingClientRect());
      if (!contains({left: 0, right: root.clientWidth}, bounds) || parent.scrollWidth > parent.clientWidth + tolerance) {
        problems.push(`horizontal overflow in ${name(parent)}`);
      }
      boxes.forEach((box, i) => {
        if (!contains(bounds, box)) problems.push(`${name(children[i])} escapes ${name(parent)}`);
        for (let j = i + 1; j < boxes.length; j++) {
          if (overlaps(box, boxes[j])) problems.push(`${name(children[i])} overlaps ${name(children[j])} in ${name(parent)}`);
        }
      });
    }
    for (const button of [...document.querySelectorAll(".topbar button, #dashboard button")].filter(visible)) {
      if (button.getBoundingClientRect().height < 44 || button.scrollWidth > button.clientWidth + tolerance ||
          button.scrollHeight > button.clientHeight + tolerance) problems.push(`clipped or undersized button ${button.textContent}`);
    }
    if (view === "rules") {
      const preview = document.querySelector(".rule-preview").getBoundingClientRect();
      const form = document.querySelector("#rule-form").getBoundingClientRect();
      if (width < 680 ? form.top < preview.bottom - tolerance :
        preview.left < form.right - tolerance || Math.abs(preview.top - form.top) > tolerance) {
        problems.push("rule preview and form do not follow the responsive layout");
      }
    }
    return problems;
  }, {width, view, groups: layoutGroups});
  assert.deepEqual(issues, [], `${view} layout at ${width}px: ${issues.join("; ")}`);
}

async function showToday(page, labels) {
  await page.locator("#today-tab").click();
  assert.equal(await page.locator("#today-tab").getAttribute("aria-pressed"), "true");
  assert.ok(await page.locator("#rules-view").isHidden());
  assert.ok(await page.getByRole("heading", {name: labels.today, exact: true}).isVisible());
  assert.equal(await page.locator("#balance").innerText(), "55");
  for (const selector of ["#availability", "#source", "#updated", "#activity-list time", "#custom-minutes", "#limit-minutes", "#unlimited"]) {
    assert.ok(await page.locator(selector).isVisible(), `today control or status missing: ${selector}`);
  }
  assert.ok(await page.locator('[data-add="15"]').isEnabled());
  assert.equal(await page.locator('[data-add="15"]').getAttribute("aria-pressed"), "true");
  assert.match(await page.locator("#add-preview").innerText(), /55.*70/);
  assert.ok(await page.locator("#quota-meter").isVisible());
  assert.ok(await page.locator(".usage-timeline").isVisible());
  assert.equal(await page.locator(".usage-timeline .timeline-slot").count(), 48);
  const apply = await page.locator("#apply-add").boundingBox();
  assert.ok(apply.y + apply.height <= 844, "quick extension must fit on the first screen");
}

async function showRules(page, labels) {
  await page.locator("#rules-tab").click();
  assert.equal(await page.locator("#rules-tab").getAttribute("aria-pressed"), "true");
  assert.ok(await page.locator("#today-view").isHidden());
  const picker = page.locator("#rule-picker");
  assert.equal(await picker.getByRole("button").count(), 8);
  await picker.getByText(labels.school, {exact: true}).click();
  assert.equal(await picker.locator('[aria-pressed="true"] .rule-name').innerText(), labels.school);
  assert.ok(await page.getByRole("heading", {name: labels.school, exact: true}).isVisible());
  const fields = page.locator("#rule-fields");
  assert.deepEqual((await fields.locator(".rule-row h3").allTextContents()).slice(0, 7), labels.days);
  const tuesday = fields.locator(".rule-row").filter({has: page.getByRole("heading", {name: labels.days[1], exact: true})});
  assert.equal(await tuesday.locator(".rule-slot").count(), 1);
  // Keep the sticky desktop preview at the top instead of scrolling to the editor.
  const addWindow = tuesday.getByRole("button", {name: labels.add, exact: true});
  assert.ok(await addWindow.isVisible());
  await addWindow.evaluate(button => button.focus({preventScroll: true}));
  await page.keyboard.press("Enter");
  assert.equal(await tuesday.locator(".rule-slot").count(), 2);
  const times = tuesday.locator('.rule-slot input[type="time"]');
  assert.equal(await times.count(), 4);
  for (const input of await times.all()) assert.ok(await input.isVisible());
  for (const selector of ["#preview-title", ".quota-comparison", "#rule-draft", "#save-rule"]) {
    assert.ok(await page.locator(selector).isVisible(), `rule control or preview missing: ${selector}`);
  }
  assert.ok(await page.locator("#save-rule").isEnabled());
}

async function capture(page, width, view) {
  await page.mouse.move(0, 0);
  await page.evaluate(async () => {
    document.activeElement?.blur();
    window.scrollTo(0, 0);
    await document.fonts.ready;
    await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  });
  await checkLayout(page, width, view);
  const options = {fullPage: true, animations: "disabled", caret: "hide", scale: "css"};
  // Prime Chrome's full-page raster before sampling. Early captures can differ at rounded corners.
  await page.screenshot(options);
  await page.screenshot(options);
  return page.screenshot(options);
}

async function renderViews(page, width, labels) {
  await showToday(page, labels);
  const today = await capture(page, width, "today");
  await page.locator("#planner-tab").click();
  await page.locator("#calendar-body .calendar-group").first().waitFor();
  assert.equal(await page.locator("#month-grid .forecast").count(), 7);
  assert.equal(await page.locator("#month-grid [aria-current=date]").getAttribute("data-date"), "2026-10-20");
  assert.equal(await page.locator(".schedule-row .lesson").count(), 7);
  assert.equal(await page.locator(".schedule-row .night").count(), 14);
  const planner = await capture(page, width, "planner");
  await showRules(page, labels);
  const rules = await capture(page, width, "rules");
  return {today, planner, rules};
}

const sha256 = bytes => createHash("sha256").update(bytes).digest("hex");

function assertSamePng(actual, expected, name, kind) {
  assert.ok(actual.equals(expected), `${name}: ${kind} PNG mismatch (expected ${sha256(expected)}, got ${sha256(actual)})`);
}

export async function runVisual(browser, links, errors, device = "preview-switch") {
  const output = process.env.PLAYWISE_LAN_VISUAL_OUTPUT_DIR;
  const baseline = process.env.PLAYWISE_LAN_VISUAL_BASELINE_DIR;
  if (output) await mkdir(output, {recursive: true});
  const sha256ByImage = {};
  for (const width of [390, 1280]) {
    for (const [language, labels] of Object.entries(locales)) {
      let lightBackground;
      for (const mode of ["light", "dark"]) {
        const variant = `${width}-${language}-${mode}`;
        const opposite = mode === "light" ? "dark" : "light";
        const viewportBrowser = {async newPage(options) {
          const page = await browser.newPage({...options, isMobile: width === 390, hasTouch: width === 390,
            timezoneId: "UTC", colorScheme: opposite, reducedMotion: "reduce", deviceScaleFactor: 1});
          await page.clock.setFixedTime(fixedTime);
          return page;
        }};
        let page;
        try {
          const link = width === 1280 && links.normal_1280 ? links.normal_1280 : links.normal;
          page = await pairedPage(viewportBrowser, link, device, errors, width);
          let actionPosts = 0;
          page.on("request", request => {
            if (request.method() === "POST" && new URL(request.url()).pathname === actions) actionPosts++;
          });
          await applyPreferences(page, language, mode);
          const background = await checkPreferences(page, language, mode, labels);
          if (mode === "light") lightBackground = background;
          else assert.notEqual(background, lightBackground, "light and dark page backgrounds must differ");
          const first = await renderViews(page, width, labels);

          const [dashboard] = await Promise.all([
            page.waitForResponse(response => new URL(response.url()).pathname === "/api/v1/dashboard"
              && response.request().method() === "GET" && response.status() === 200),
            page.reload(),
          ]);
          const fixture = await dashboard.json();
          assert.equal(fixture.state.day_index, 2484);
          assert.equal(fixture.remote.server_time, fixedTime / 1000);
          await page.locator("#dashboard").waitFor();
          assert.equal(await checkPreferences(page, language, mode, labels), background);
          const second = await renderViews(page, width, labels);
          assert.equal(actionPosts, 0, "visual suite must leave Preview rules unchanged");
          assert.deepEqual(errors, []);

          for (const [view, image] of Object.entries(second)) {
            const name = `${variant}-${view}.png`;
            assertSamePng(image, first[view], name, "repeat render");
            if (output) await writeFile(path.join(output, name), image, {flag: "wx"});
            if (baseline) assertSamePng(image, await readFile(path.join(baseline, name)), name, "baseline");
            sha256ByImage[name] = sha256(image);
          }
        } catch (error) {
          throw new Error(`${variant}: ${error.message}`, {cause: error});
        } finally {
          await page?.close();
        }
      }
    }
  }
  return {suite: "visual", comparisons: baseline ? "repeat-render-and-baseline" : "repeat-render-only", sha256ByImage};
}
