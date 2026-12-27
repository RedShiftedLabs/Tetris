// A disposable guest and synthetic TSAV files only. Never open a desktop save.
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { crc32 } from "node:zlib";

const base = new URL(process.argv[2] ?? "http://127.0.0.1:8789");
const local = ["127.0.0.1", "[::1]", "localhost"].includes(base.hostname);
assert(local || base.protocol === "https:", "Remote checks require HTTPS");
assert(!base.username && !base.password && base.pathname === "/" && !base.search && !base.hash);
let token;
async function request(path, status, options = {}) {
  const headers = new Headers(options.headers);
  if (token) headers.set("authorization", "Bearer " + token);
  const response = await fetch(new URL(path, base), {
    ...options, headers, redirect: "error", signal: AbortSignal.timeout(20000),
  });
  if (response.status !== status) {
    const error = await response.json().catch(() => ({}));
    throw new Error(`${path} returned HTTP ${response.status} (${error.error ?? "unknown"}), expected ${status}`);
  }
  return response;
}

function post(body) {
  return { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) };
}

function frame(kind, payload, timestamp) {
  const bytes = Buffer.alloc(24 + payload.length);
  bytes.write("TSAV");
  bytes.writeUInt16LE(kind, 4);
  bytes.writeUInt16LE(1, 6);
  bytes.writeUInt32LE(payload.length, 8);
  bytes.writeBigUInt64LE(BigInt(timestamp), 16);
  payload.copy(bytes, 24);
  bytes.writeUInt32LE(crc32(bytes.subarray(16), crc32(bytes.subarray(4, 12))), 12);
  return bytes;
}

function replayBody() {
  const count = 900;
  const bytes = Buffer.alloc(32 + count * 5);
  bytes.writeUInt32LE(count, 28);
  let seed = 73;
  for (let i = 0; i < count; i++) {
    const off = 32 + 5 * i;
    seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
    bytes[off] = i % 3 === 0 ? 1 : 2 + (seed >>> 28);
    if (i % 3 === 0) {
      const mask = 1 << ((seed >>> 24) % 10);
      bytes.writeUInt16LE(mask, off + 1);
      bytes.writeUInt16LE(mask, off + 3);
      bytes.writeUInt16LE(mask, off + 8);
    }
  }
  return bytes;
}

async function roundTrip(slot, bytes, revision) {
  const upload = await request("/sync/upload/" + slot, 200, {
    method: "PUT", headers: { "If-Match": String(revision) }, body: bytes,
  });
  const ack = await upload.json();
  assert.equal(ack.revision, revision + 1);
  assert.equal(ack.sha256, createHash("sha256").update(bytes).digest("hex"));
  const download = await request("/sync/download/" + slot, 200);
  assert.equal(download.headers.get("X-Sync-Sha256"), ack.sha256);
  assert(Buffer.from(await download.arrayBuffer()).equals(bytes), "Download differs from upload");
}

const health = await (await request("/health", 200)).json();
assert(health.ok && health.environment === (local ? "development" : "staging"),
  "Only a local development or remote staging Worker can run this check");
if (!local) {
  await request("/ops/quota", 401);
  await request("/auth/mock/authorize", 404);
}
await request("/sync/manifest", 401);
const guest = await (await request("/auth/guest", 201, post({ display_name: "D1 check" }))).json();
assert(guest.user.is_guest && guest.access_token && guest.refresh_token);
token = guest.access_token;
try {
  const refresh = await (await request("/auth/refresh", 200, post({ refresh_token: guest.refresh_token }))).json();
  assert(refresh.access_token && refresh.user.id === guest.user.id);
  token = refresh.access_token;
  const now = Date.now();
  const profile = frame(1, Buffer.alloc(281, 7), now);
  await roundTrip("profile", profile, 0);
  await request("/sync/upload/profile", 409, { method: "PUT", headers: { "If-Match": "0" }, body: profile });
  const replay = replayBody();
  for (let i = 0; i < 3; i++) {
    await roundTrip("replay-best-marathon", frame(4, replay, now + i), i);
  }
  const manifest = await (await request("/sync/manifest", 200)).json();
  assert.equal(manifest.slots.length, 2);
  assert.equal(manifest.used_bytes, profile.length + 24 + replay.length);
  assert.equal(manifest.max_bytes, 25 * 1024 * 1024);
  console.log("Passed guest refresh, save and replay round trips, conflict, retention and quota checks.");
} finally {
  const deleted = await (await request("/auth/account", 200, { method: "DELETE" })).json();
  assert.equal(deleted.deleted_user_id, guest.user.id);
  await request("/sync/manifest", 401);
  console.log("Removed the temporary guest and confirmed session revocation.");
}
