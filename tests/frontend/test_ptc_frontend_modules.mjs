import assert from "node:assert/strict";
import {webcrypto} from "node:crypto";
import {readFileSync} from "node:fs";
import {
  MAX_NONCE,
  chooseUnusedNonce,
  dayIndexFor,
  encodeToken,
  runSelfTest,
  tierForMinutes,
  todayLocal,
} from "../../tools/ptc_frontend/token.js";
import {
  CONFIG_KEY,
  DEMO_ACK_KEY,
  DEFAULT_CONFIG,
  LANG_KEY,
  NONCES_KEY,
  clearFrontendState,
  loadConfig,
  loadDevices,
  issuedFor,
  loadLanguage,
  rememberNonce,
  saveConfig,
  saveLanguage,
  usedNoncesFor,
} from "../../tools/ptc_frontend/storage.js";
import {
  DEMO_SECRET,
  isDemoSecret,
  maskedSecret,
  pairingFromFragment,
  pairingFromImportText,
  validatePairing,
} from "../../tools/ptc_frontend/pairing.js";
import {
  DEFAULT_LANG,
  SUPPORTED_LANGS,
  detectBrowserLanguage,
  t,
} from "../../tools/ptc_frontend/i18n.js";

class MemoryStorage {
  constructor() { this.values = new Map(); }
  getItem(key) { return this.values.has(key) ? this.values.get(key) : null; }
  setItem(key, value) { this.values.set(key, String(value)); }
  removeItem(key) { this.values.delete(key); }
}

assert.equal(await runSelfTest(webcrypto), true);
assert.equal(await runSelfTest({}), true);
assert.equal(dayIndexFor("2026-07-08"), 2380);
assert.equal(todayLocal(new Date(2026, 6, 8, 12, 0, 0).getTime()), "2026-07-08");
assert.throws(() => dayIndexFor("2026-02-30"), /日期无效/);

for (let minutes = 5; minutes <= 120; minutes += 5) {
  assert.equal(tierForMinutes(minutes), minutes / 5 - 1);
}
assert.equal(tierForMinutes(150), 28);
assert.equal(tierForMinutes(240), 31);
assert.throws(() => tierForMinutes(7), /150\/180\/210\/240/);

assert.equal(DEMO_SECRET.length, 32);
assert.equal(DEFAULT_CONFIG.secret, DEMO_SECRET);
assert.equal(isDemoSecret(DEMO_SECRET), true);
assert.equal(maskedSecret(DEMO_SECRET).startsWith("play"), true);
assert.deepEqual(
  pairingFromFragment(`#device_id=kid-switch&grant_secret=${DEMO_SECRET}`),
  {deviceId: "kid-switch", secret: DEMO_SECRET},
);
assert.throws(() => pairingFromFragment("#device_id=kid-switch"), {message: "err_pairing_qr"});
assert.deepEqual(
  pairingFromImportText(JSON.stringify({version: 1, device_id: "family_switch", grant_secret: "a".repeat(64)})),
  {deviceId: "family_switch", secret: "a".repeat(64)},
);
assert.deepEqual(
  pairingFromImportText(readFileSync(new URL("../fixtures/parent_import_fixture.json", import.meta.url), "utf8")),
  {deviceId: "browser-test", secret: "a".repeat(64)},
);
assert.throws(() => pairingFromImportText("{"), {message: "err_pairing_json"});
assert.throws(() => validatePairing({deviceId: "bad space", secret: "a".repeat(32)}), {message: "err_pairing_device"});
assert.throws(() => validatePairing({deviceId: "ok", secret: "short"}), {message: "err_pairing_secret"});

assert.equal(await encodeToken({
  deviceId: "test-device",
  secret: "test-secret",
  dayIndex: 2380,
  tierIndex: 0,
  nonce: 0,
}, webcrypto), "00002848");
assert.equal(await encodeToken({
  deviceId: "test-device",
  secret: "test-secret",
  dayIndex: 2380,
  tierIndex: 0,
  nonce: 0,
}, {}), "00002848");
for (let tierIndex = 0; tierIndex < 32; tierIndex += 1) {
  for (const nonce of [0, tierIndex, MAX_NONCE]) {
    const input = {
      deviceId: "browser-test",
      secret: "a".repeat(64),
      dayIndex: 2380,
      tierIndex,
      nonce,
    };
    assert.equal(await encodeToken(input, {}), await encodeToken(input, webcrypto));
  }
}
assert.rejects(() => encodeToken({
  deviceId: "test-device",
  secret: "test-secret",
  dayIndex: 2380,
  tierIndex: 0,
  nonce: MAX_NONCE + 1,
}, webcrypto), /0\.\.511/);
assert.rejects(() => encodeToken({
  deviceId: "中".repeat(27),
  secret: "test-secret",
  dayIndex: 2380,
  tierIndex: 0,
  nonce: 0,
}, webcrypto), /79 字节/);

const deterministicCrypto = {
  subtle: webcrypto.subtle,
  values: [5, 5, 9],
  getRandomValues(array) {
    array[0] = this.values.shift();
    return array;
  },
};
assert.equal(chooseUnusedNonce(new Set([5]), deterministicCrypto), 9);
const fallbackNonce = chooseUnusedNonce(new Set([0, 1, 2]), {});
assert.equal(Number.isInteger(fallbackNonce) && fallbackNonce >= 3 && fallbackNonce <= MAX_NONCE, true);
assert.throws(() => chooseUnusedNonce(new Set(Array.from({length: 512}, (_, index) => index)), webcrypto), /512/);

const storage = new MemoryStorage();
assert.deepEqual(loadConfig(storage), DEFAULT_CONFIG);
storage.setItem(CONFIG_KEY, JSON.stringify({deviceId: "old-switch", secret: "old-secret", tierMinutes: 3}));
assert.equal(loadDevices(storage).get("old-switch").tierMinutes, 3);
saveConfig(storage, {deviceId: "family-switch", secret: "family-secret", tierMinutes: 45});
assert.deepEqual(loadConfig(storage), {deviceId: "family-switch", secret: "family-secret", tierMinutes: 45});
assert.ok(storage.getItem(CONFIG_KEY).includes("family-secret"));
assert.equal(loadDevices(storage).get("old-switch").secret, "old-secret");
assert.equal(loadDevices(storage).get("family-switch").tierMinutes, 45);

assert.equal(loadLanguage(storage), null);
saveLanguage(storage, "en");
assert.equal(loadLanguage(storage), "en");
assert.equal(storage.getItem(LANG_KEY), "en");
saveLanguage(storage, "zh");
assert.equal(loadLanguage(storage), "zh");

assert.equal(t("page_title", {}, "zh"), "生成加时码");
assert.equal(t("page_title", {}, "en"), "Generate a Playtime Code");
assert.equal(t("minutes_unit", {m: 30}, "zh"), "30 分钟");
assert.equal(t("minutes_unit", {m: 30}, "en"), "30 min");
assert.equal(DEFAULT_LANG, "zh");
assert.deepEqual(SUPPORTED_LANGS, ["zh", "en"]);

rememberNonce(storage, "family-switch", "2026-07-08", 7);
const receipt = {time: 1783500000000, minutes: 45, suffix: "0009"};
assert.equal(rememberNonce(storage, "family-switch", "2026-07-08", 7, receipt), false);
assert.equal(rememberNonce(storage, "family-switch", "2026-07-08", 11, receipt), true);
assert.deepEqual([...usedNoncesFor(storage, "family-switch", "2026-07-08")], [7, 11]);
assert.deepEqual(issuedFor(storage, "family-switch", "2026-07-08"), [receipt]);
assert.deepEqual(issuedFor(storage, "family-switch", "2026-07-09"), []);
assert.deepEqual(issuedFor(storage, "old-switch", "2026-07-08"), []);
assert.ok(storage.getItem(NONCES_KEY));

clearFrontendState(storage);
assert.equal(storage.getItem(CONFIG_KEY), null);
assert.equal(storage.getItem(NONCES_KEY), null);
assert.equal(storage.getItem(DEMO_ACK_KEY), null);
assert.deepEqual(loadConfig(storage), DEFAULT_CONFIG);
assert.equal(loadDevices(storage).size, 0);

console.log("PTC frontend JavaScript tests passed");
