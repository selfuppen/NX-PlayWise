/* LAN v1 uses the same byte-oriented SHA-256 core as the offline page. */
const SHA256_BLOCK_SIZE = 64;
const SHA256_INITIAL = new Uint32Array([
  0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
  0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
]);
const SHA256_ROUND = new Uint32Array([
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
]);

function rotateRight(value, shift) {
  return (value >>> shift) | (value << (32 - shift));
}

function concatenateBytes(...parts) {
  const result = new Uint8Array(parts.reduce((total, part) => total + part.length, 0));
  let offset = 0;
  for (const part of parts) {
    result.set(part, offset);
    offset += part.length;
  }
  return result;
}

function sha256(bytes) {
  const paddedLength = Math.ceil((bytes.length + 9) / SHA256_BLOCK_SIZE) * SHA256_BLOCK_SIZE;
  const padded = new Uint8Array(paddedLength);
  padded.set(bytes);
  padded[bytes.length] = 0x80;
  const bitLength = bytes.length * 8;
  const view = new DataView(padded.buffer);
  view.setUint32(paddedLength - 8, Math.floor(bitLength / 2 ** 32), false);
  view.setUint32(paddedLength - 4, bitLength >>> 0, false);

  const hash = new Uint32Array(SHA256_INITIAL);
  const words = new Uint32Array(64);
  for (let block = 0; block < paddedLength; block += SHA256_BLOCK_SIZE) {
    for (let index = 0; index < 16; index += 1) {
      words[index] = view.getUint32(block + index * 4, false);
    }
    for (let index = 16; index < 64; index += 1) {
      const left = words[index - 15];
      const right = words[index - 2];
      const sigma0 = rotateRight(left, 7) ^ rotateRight(left, 18) ^ (left >>> 3);
      const sigma1 = rotateRight(right, 17) ^ rotateRight(right, 19) ^ (right >>> 10);
      words[index] = (words[index - 16] + sigma0 + words[index - 7] + sigma1) >>> 0;
    }

    let [a, b, c, d, e, f, g, h] = hash;
    for (let index = 0; index < 64; index += 1) {
      const sum1 = rotateRight(e, 6) ^ rotateRight(e, 11) ^ rotateRight(e, 25);
      const choice = (e & f) ^ (~e & g);
      const temp1 = (h + sum1 + choice + SHA256_ROUND[index] + words[index]) >>> 0;
      const sum0 = rotateRight(a, 2) ^ rotateRight(a, 13) ^ rotateRight(a, 22);
      const majority = (a & b) ^ (a & c) ^ (b & c);
      const temp2 = (sum0 + majority) >>> 0;
      h = g;
      g = f;
      f = e;
      e = (d + temp1) >>> 0;
      d = c;
      c = b;
      b = a;
      a = (temp1 + temp2) >>> 0;
    }
    hash[0] = (hash[0] + a) >>> 0;
    hash[1] = (hash[1] + b) >>> 0;
    hash[2] = (hash[2] + c) >>> 0;
    hash[3] = (hash[3] + d) >>> 0;
    hash[4] = (hash[4] + e) >>> 0;
    hash[5] = (hash[5] + f) >>> 0;
    hash[6] = (hash[6] + g) >>> 0;
    hash[7] = (hash[7] + h) >>> 0;
  }

  const digest = new Uint8Array(32);
  const digestView = new DataView(digest.buffer);
  hash.forEach((value, index) => digestView.setUint32(index * 4, value, false));
  return digest;
}

function hmacSha256(key, message) {
  const normalizedKey = key.length > SHA256_BLOCK_SIZE ? sha256(key) : key;
  const innerPad = new Uint8Array(SHA256_BLOCK_SIZE);
  const outerPad = new Uint8Array(SHA256_BLOCK_SIZE);
  for (let index = 0; index < SHA256_BLOCK_SIZE; index += 1) {
    const value = normalizedKey[index] || 0;
    innerPad[index] = value ^ 0x36;
    outerPad[index] = value ^ 0x5c;
  }
  return sha256(concatenateBytes(outerPad, sha256(concatenateBytes(innerPad, message))));
}

function utf8(text) {
  const bytes = [];
  for (const character of text) {
    let code = character.codePointAt(0);
    if (code >= 0xd800 && code <= 0xdfff) code = 0xfffd;
    if (code < 0x80) bytes.push(code);
    else if (code < 0x800) bytes.push(0xc0 | (code >> 6), 0x80 | (code & 63));
    else if (code < 0x10000) bytes.push(0xe0 | (code >> 12), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
    else bytes.push(0xf0 | (code >> 18), 0x80 | ((code >> 12) & 63), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
  }
  return Uint8Array.from(bytes);
}

function toHex(bytes) {
  return Array.from(bytes, byte => byte.toString(16).padStart(2, "0")).join("");
}

function fromHex(text) {
  if (!/^(?:[a-f\d]{2})*$/i.test(text)) throw new TypeError("Invalid hex");
  return Uint8Array.from(text.match(/../g) || [], pair => parseInt(pair, 16));
}

const randomStatus = {fallback: false};
let fallbackCounter = 0;
let fallbackSeed;

function randomHex(size, cryptoApi = globalThis.crypto) {
  const bytes = new Uint8Array(size);
  try {
    if (cryptoApi && !randomStatus.fallback) return toHex(cryptoApi.getRandomValues(bytes));
  } catch {
    // The nonce fallback is marked in the UI and scoped to this page.
  }
  randomStatus.fallback = true;
  fallbackSeed ??= `${Date.now()}:${Math.random()}`;
  for (let offset = 0; offset < size; offset += 32) {
    const block = sha256(utf8(`${fallbackSeed}:${++fallbackCounter}`));
    bytes.set(block.subarray(0, size - offset), offset);
  }
  return toHex(bytes);
}

function deriveLanKey(remoteSecret, deviceId) {
  return hmacSha256(utf8(remoteSecret), utf8(`playwise:remote:lan:v1:${deviceId}`));
}

function computeSessionProof(lanKey, deviceId, challengeId, challenge, clientNonce) {
  return toHex(hmacSha256(lanKey, utf8(`session:${deviceId}:${challengeId}:${challenge}:${clientNonce}`)));
}

function deriveSessionKey(lanKey, sessionId, challenge, clientNonce) {
  return hmacSha256(lanKey, utf8(`skey:${sessionId}:${challenge}:${clientNonce}`));
}

function computeHttpSignature(sessionKey, method, path, timestamp, nonce, bodyBytes) {
  const message = [method, path, timestamp, nonce, toHex(sha256(bodyBytes))].join("\n");
  return toHex(hmacSha256(sessionKey, utf8(message)));
}

function computeEnvelopeSignature(sessionKey, meta, payloadRawBytes) {
  const message = ["env:v1", meta.device_id, meta.request_id, meta.timestamp, meta.nonce, meta.seq,
    meta.expected_day_index, meta.expected_rules_sha256, toHex(sha256(payloadRawBytes))].join("\n");
  return toHex(hmacSha256(sessionKey, utf8(message)));
}

function buildSignedActionBody(sessionKey, meta, payloadObj) {
  const payloadRaw = JSON.stringify(payloadObj);
  const signature = computeEnvelopeSignature(sessionKey, meta, utf8(payloadRaw));
  // Preserve the exact object bytes located by ptc_remote_extract_raw_object_member.
  const header = JSON.stringify({envelope_version: 1, device_id: meta.device_id,
    request_id: meta.request_id, timestamp: meta.timestamp, nonce: meta.nonce, seq: meta.seq,
    expected_day_index: meta.expected_day_index, expected_rules_sha256: meta.expected_rules_sha256,
    signature});
  return `${header.slice(0, -1)},"payload":${payloadRaw}}`;
}

function selfTestCrypto() {
  const device = "preview-switch";
  const challenge = "ab".repeat(16);
  const nonce = "12".repeat(8);
  const lanKey = deriveLanKey("0123456789abcdef0123456789ABCDEF", device);
  const key = deriveSessionKey(lanKey, challenge, challenge, nonce);
  const meta = {device_id: device, request_id: "req-1", timestamp: 123, nonce, seq: 1,
    expected_day_index: 1, expected_rules_sha256: ""};
  return toHex(fromHex("00ABCDEF")) === "00abcdef" &&
    toHex(sha256(utf8("abc"))) === "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" &&
    toHex(lanKey) === "29e5a9efc1742a79e34f0ad640e26ee54fd8a293fc8a294357f6ec198f44d7b0" &&
    computeSessionProof(lanKey, device, challenge, challenge, nonce) ===
      "511fcbbed6012c5706e171d0fb9c8474e73b1a64ef0dcd9fed23aa1e294f2617" &&
    toHex(key) === "10797ec15aa6c53fd67deb7cc83107dca946bc4f066958c9dd0fdf0c8e3298aa" &&
    computeHttpSignature(key, "GET", "/api/v1/dashboard", 123, nonce, utf8("")) ===
      "bc43ef124e046e42d94fdea70daab97be629e83921c2388a6ddacd30de2ee9b2" &&
    computeEnvelopeSignature(key, meta, utf8("{}")) ===
      "0d3d3e9dd0bcec7607e487fb412ab66df3d32c8d2107faf4985b96c5b71be43c";
}

if (typeof module !== "undefined" && module.exports) {
  module.exports = {utf8, sha256, hmacSha256, toHex, fromHex, randomHex, randomStatus, deriveLanKey,
    computeSessionProof, deriveSessionKey, computeHttpSignature, computeEnvelopeSignature,
    buildSignedActionBody, selfTestCrypto};
}

