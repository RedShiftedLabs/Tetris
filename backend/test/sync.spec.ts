import { applyD1Migrations, env, SELF } from "cloudflare:test";
import { beforeEach, describe, expect, it } from "vitest";
import {
  flushQuotaMetrics,
  getUtcDayKey,
  resetIsolateRateLimitAndQuotaCache,
} from "../src/rateLimit";
import {
  handleSyncRoute,
  computeFrameCrc32,
  crc32,
  MAX_USER_STORAGE_BYTES,
  SaveKind,
} from "../src/sync/routes";
import { sha256Hex } from "../src/crypto";
import { Env } from "../src/types";

declare module "cloudflare:test" {
  interface ProvidedEnv extends Env {
    TEST_MIGRATIONS: D1Migration[];
  }
}

function buildTsav(options: {
  kind: number;
  payload: Uint8Array;
  version?: number;
  savedUnixMs?: bigint;
  usePayloadOnlyCrc?: boolean;
}): Uint8Array {
  const version = options.version ?? 1;
  const savedUnixMs = options.savedUnixMs ?? BigInt(Date.now());
  const totalLen = 24 + options.payload.length;
  const buf = new Uint8Array(totalLen);
  const view = new DataView(buf.buffer);

  // Magic "TSAV"
  buf[0] = 0x54;
  buf[1] = 0x53;
  buf[2] = 0x41;
  buf[3] = 0x56;

  view.setUint16(4, options.kind, true);
  view.setUint16(6, version, true);
  view.setUint32(8, options.payload.length, true);
  view.setBigUint64(16, savedUnixMs, true);
  buf.set(options.payload, 24);

  const checksum = options.usePayloadOnlyCrc
    ? crc32(options.payload)
    : computeFrameCrc32(buf);
  view.setUint32(12, checksum, true);
  return buf;
}

async function createGuestUser(
  displayName: string,
  ip = "198.51.100.80"
): Promise<{
  access_token: string;
  user: { id: string; handle: string; display_name: string };
  device: { id: string };
}> {
  const res = await SELF.fetch("https://example.com/auth/guest", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      "CF-Connecting-IP": ip,
    },
    body: JSON.stringify({
      display_name: displayName,
      device_name: `${displayName} Device`,
      platform: "macos",
    }),
  });
  expect(res.status).toBe(201);
  return res.json();
}

describe("Phase 2 Backend Sync & D1 Storage", () => {
  beforeEach(async () => {
    resetIsolateRateLimitAndQuotaCache();
    await applyD1Migrations(env.DB, env.TEST_MIGRATIONS);
  });

  describe("Authentication & cross-account isolation", () => {
    it("rejects all /sync/* routes without valid Bearer auth (401)", async () => {
      const dummyTsav = buildTsav({
        kind: SaveKind.Profile,
        payload: new Uint8Array([1, 2, 3]),
      });

      const manifestRes = await SELF.fetch("https://example.com/sync/manifest");
      expect(manifestRes.status).toBe(401);

      const uploadRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { "If-Match": "0" },
        body: dummyTsav,
      });
      expect(uploadRes.status).toBe(401);

      const downloadRes = await SELF.fetch("https://example.com/sync/download/profile");
      expect(downloadRes.status).toBe(401);

      const postEventsRes = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ events: [] }),
      });
      expect(postEventsRes.status).toBe(401);

      const getEventsRes = await SELF.fetch("https://example.com/sync/events");
      expect(getEventsRes.status).toBe(401);
    });

    it("isolates manifests, D1 chunks, and sync events strictly by JWT sub", async () => {
      const alice = await createGuestUser("AliceSync", "198.51.100.81");
      const bob = await createGuestUser("BobSync", "198.51.100.82");

      const aliceProfile = buildTsav({
        kind: SaveKind.Profile,
        payload: new TextEncoder().encode("alice-secret-profile"),
      });

      const upRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "If-Match": "0",
          "Content-Type": "application/octet-stream",
        },
        body: aliceProfile,
      });
      expect(upRes.status).toBe(200);

      const evRes = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({
          events: [
            {
              event_id: "ev-alice-1",
              kind: "stats_delta",
              payload: { runs: 3, lines: 42, combo: 7 },
            },
          ],
        }),
      });
      expect(evRes.status).toBe(200);

      // Bob sees empty manifest, 404 on Alice's slot, and empty events
      const bobManifestRes = await SELF.fetch("https://example.com/sync/manifest", {
        headers: { Authorization: `Bearer ${bob.access_token}` },
      });
      expect(bobManifestRes.status).toBe(200);
      const bobManifest = (await bobManifestRes.json()) as {
        slots: unknown[];
        used_bytes: number;
      };
      expect(bobManifest.slots).toEqual([]);
      expect(bobManifest.used_bytes).toBe(0);

      const bobDlRes = await SELF.fetch("https://example.com/sync/download/profile", {
        headers: { Authorization: `Bearer ${bob.access_token}` },
      });
      expect(bobDlRes.status).toBe(404);

      const bobEventsRes = await SELF.fetch("https://example.com/sync/events", {
        headers: { Authorization: `Bearer ${bob.access_token}` },
      });
      expect(bobEventsRes.status).toBe(200);
      const bobEvents = (await bobEventsRes.json()) as {
        events: unknown[];
        summary: { runs: number; lines: number; combo: number };
      };
      expect(bobEvents.events).toEqual([]);
      expect(bobEvents.summary.runs).toBe(0);
      expect(bobEvents.summary.lines).toBe(0);

      // Bob uploading to his own profile with If-Match: 0 does not affect Alice's profile
      const bobProfile = buildTsav({
        kind: SaveKind.Profile,
        payload: new TextEncoder().encode("bob-profile"),
      });
      const bobUpRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: {
          Authorization: `Bearer ${bob.access_token}`,
          "If-Match": "0",
        },
        body: bobProfile,
      });
      expect(bobUpRes.status).toBe(200);

      const aliceDlRes = await SELF.fetch("https://example.com/sync/download/profile", {
        headers: { Authorization: `Bearer ${alice.access_token}` },
      });
      expect(aliceDlRes.status).toBe(200);
      expect(new Uint8Array(await aliceDlRes.arrayBuffer())).toEqual(aliceProfile);
    });
  });

  describe("Upload, download, ETag 304, and manifest round-trip", () => {
    it("round-trips profile, records, winter, run-marathon, and replay-best-marathon with ETag 304", async () => {
      const user = await createGuestUser("RoundTripUser", "198.51.100.83");

      const slots: Array<{ slot: string; kind: SaveKind; data: Uint8Array }> = [
        { slot: "profile", kind: SaveKind.Profile, data: buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([10, 20, 30]) }) },
        { slot: "records", kind: SaveKind.Records, data: buildTsav({ kind: SaveKind.Records, payload: new Uint8Array([40, 50, 60, 70]) }) },
        { slot: "winter", kind: SaveKind.Seasonal, data: buildTsav({ kind: SaveKind.Seasonal, payload: new Uint8Array([80, 90]) }) },
        { slot: "run-marathon", kind: SaveKind.RunCheckpoint, data: buildTsav({ kind: SaveKind.RunCheckpoint, payload: new Uint8Array([1, 2, 3, 4, 5]) }) },
        { slot: "replay-best-marathon", kind: SaveKind.Replay, data: buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array([9, 8, 7, 6]) }) },
        { slot: "replay-best-sprint-40", kind: SaveKind.Replay, data: buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array([5, 4, 3]), usePayloadOnlyCrc: true }) },
      ];

      let expectedTotalBytes = 0;
      for (const item of slots) {
        expectedTotalBytes += item.data.byteLength;
        const putRes = await SELF.fetch(`https://example.com/sync/upload/${item.slot}`, {
          method: "PUT",
          headers: {
            Authorization: `Bearer ${user.access_token}`,
            "If-Match": "0",
            "Content-Type": "application/octet-stream",
          },
          body: item.data,
        });
        expect(putRes.status).toBe(200);
        const putJson = (await putRes.json()) as {
          slot_key: string;
          revision: number;
          sha256: string;
          size_bytes: number;
        };
        expect(putJson.slot_key).toBe(item.slot);
        expect(putJson.revision).toBe(1);
        expect(putJson.size_bytes).toBe(item.data.byteLength);

        const dlRes = await SELF.fetch(`https://example.com/sync/download/${item.slot}`, {
          headers: { Authorization: `Bearer ${user.access_token}` },
        });
        expect(dlRes.status).toBe(200);
        expect(dlRes.headers.get("Content-Type")).toBe("application/octet-stream");
        expect(dlRes.headers.get("Cache-Control")).toBe("no-store");
        expect(dlRes.headers.get("X-Sync-Revision")).toBe("1");
        expect(dlRes.headers.get("X-Sync-Sha256")).toBe(putJson.sha256);
        const etag = dlRes.headers.get("ETag")!;
        expect(etag).toBe(`"1-${putJson.sha256}"`);
        expect(new Uint8Array(await dlRes.arrayBuffer())).toEqual(item.data);

        // Conditional GET with If-None-Match returns 304 Not Modified
        const notModifiedRes = await SELF.fetch(
          `https://example.com/sync/download/${item.slot}`,
          {
            headers: {
              Authorization: `Bearer ${user.access_token}`,
              "If-None-Match": etag,
            },
          }
        );
        expect(notModifiedRes.status).toBe(304);
        expect(notModifiedRes.headers.get("ETag")).toBe(etag);
      }

      const manifestRes = await SELF.fetch("https://example.com/sync/manifest", {
        headers: { Authorization: `Bearer ${user.access_token}` },
      });
      expect(manifestRes.status).toBe(200);
      const manifest = (await manifestRes.json()) as {
        slots: Array<{ slot_key: string; revision: number; size_bytes: number }>;
        used_bytes: number;
        max_bytes: number;
        server_time_ms: number;
      };
      expect(manifest.slots).toHaveLength(slots.length);
      expect(manifest.used_bytes).toBe(expectedTotalBytes);
      expect(manifest.max_bytes).toBe(MAX_USER_STORAGE_BYTES);
      expect(manifest.server_time_ms).toBeGreaterThan(0);
    });
  });

  describe("Binary .tsav validation, slot validation, size caps & If-Match conflicts", () => {
    it("rejects invalid magic, CRC32 mismatch, SaveKind mismatch, bad version, truncated/extended .tsav, oversized slots, and invalid slot names", async () => {
      const user = await createGuestUser("ValidatorUser", "198.51.100.84");

      // Invalid slot names
      for (const badSlot of [
        "unknown",
        "replay-best-",
        "replay-best-UPPER",
        `replay-best-${"a".repeat(33)}`,
        "profile%2Fextra",
        "..%2Fprofile",
      ]) {
        const res = await SELF.fetch(`https://example.com/sync/upload/${badSlot}`, {
          method: "PUT",
          headers: {
            Authorization: `Bearer ${user.access_token}`,
            "If-Match": "0",
          },
          body: buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([1]) }),
        });
        expect(res.status).toBe(400);
      }

      // Truncated (< 24 bytes)
      const truncatedRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: new Uint8Array(12),
      });
      expect(truncatedRes.status).toBe(400);
      expect(((await truncatedRes.json()) as { error: string }).error).toBe("invalid_tsav");

      // Bad magic
      const badMagic = buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([1, 2, 3]) });
      badMagic[0] = 0x58; // 'X'
      const badMagicRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: badMagic,
      });
      expect(badMagicRes.status).toBe(400);
      expect(((await badMagicRes.json()) as { error: string }).error).toBe("invalid_tsav");

      // Wrong SaveKind for slot (Records sent to profile)
      const wrongKind = buildTsav({ kind: SaveKind.Records, payload: new Uint8Array([1, 2, 3]) });
      const wrongKindRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: wrongKind,
      });
      expect(wrongKindRes.status).toBe(400);
      expect(((await wrongKindRes.json()) as { error: string }).error).toBe("invalid_tsav");

      // Wrong version (!= 1)
      const wrongVersion = buildTsav({
        kind: SaveKind.Profile,
        version: 2,
        payload: new Uint8Array([1, 2, 3]),
      });
      const wrongVersionRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: wrongVersion,
      });
      expect(wrongVersionRes.status).toBe(400);
      expect(((await wrongVersionRes.json()) as { error: string }).error).toBe("invalid_tsav");

      // Tampered payload -> CRC32 mismatch
      const badCrc = buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([1, 2, 3, 4]) });
      badCrc[25] = (badCrc[25] ?? 0) ^ 0xff;
      const badCrcRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: badCrc,
      });
      expect(badCrcRes.status).toBe(400);
      expect(((await badCrcRes.json()) as { error: string }).error).toBe("invalid_tsav");

      // payloadSize mismatch with actual totalLength - 24
      const badLen = buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([1, 2, 3, 4]) });
      const extended = new Uint8Array(badLen.length + 2);
      extended.set(badLen, 0);
      const badLenRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: extended,
      });
      expect(badLenRes.status).toBe(400);
      expect(((await badLenRes.json()) as { error: string }).error).toBe("invalid_tsav");

      // Oversized run-marathon (> 8 KB payload) -> 413
      const oversizedRun = buildTsav({
        kind: SaveKind.RunCheckpoint,
        payload: new Uint8Array(8 * 1024 + 1),
      });
      const oversizedRes = await SELF.fetch("https://example.com/sync/upload/run-marathon", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: oversizedRun,
      });
      expect(oversizedRes.status).toBe(413);

      // Oversized profile (> 32 KB payload) -> 413
      const oversizedProfile = buildTsav({
        kind: SaveKind.Profile,
        payload: new Uint8Array(32 * 1024 + 1),
      });
      const oversizedProfileRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: oversizedProfile,
      });
      expect(oversizedProfileRes.status).toBe(413);
    });

    it("enforces If-Match optimistic locking and returns 409 with current server manifest on missing/mismatched If-Match", async () => {
      const user = await createGuestUser("ConflictUser", "198.51.100.85");
      const v1 = buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([1, 2, 3]) });
      const v2 = buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([4, 5, 6, 7]) });

      // Missing If-Match on new slot -> 409 with current: null
      const missingNew = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}` },
        body: v1,
      });
      expect(missingNew.status).toBe(409);
      const missingNewJson = (await missingNew.json()) as {
        error: string;
        current: unknown;
      };
      expect(missingNewJson.error).toBe("revision_conflict");
      expect(missingNewJson.current).toBeNull();

      // Upload revision 1 with If-Match: 0
      const up1 = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: v1,
      });
      expect(up1.status).toBe(200);
      const up1Json = (await up1.json()) as {
        revision: number;
        sha256: string;
        size_bytes: number;
        updated_at: number;
        updated_device_id: string;
      };

      // Missing If-Match when slot exists -> 409 with current manifest
      const missingExisting = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}` },
        body: v2,
      });
      expect(missingExisting.status).toBe(409);
      const missingExistingJson = (await missingExisting.json()) as {
        error: string;
        current: { revision: number; sha256: string; size_bytes: number };
      };
      expect(missingExistingJson.error).toBe("revision_conflict");
      expect(missingExistingJson.current.revision).toBe(1);
      expect(missingExistingJson.current.sha256).toBe(up1Json.sha256);

      // Stale If-Match: "0" -> 409 with current manifest
      const staleRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": '"0"' },
        body: v2,
      });
      expect(staleRes.status).toBe(409);
      const staleJson = (await staleRes.json()) as {
        error: string;
        current: { revision: number; sha256: string; size_bytes: number };
      };
      expect(staleJson.error).toBe("revision_conflict");
      expect(staleJson.current.revision).toBe(1);
      expect(staleJson.current.sha256).toBe(up1Json.sha256);
      expect(staleJson.current.size_bytes).toBe(v1.byteLength);

      // Matching If-Match: "1" -> 200 revision 2
      const up2 = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "1" },
        body: v2,
      });
      expect(up2.status).toBe(200);
      const up2Json = (await up2.json()) as { revision: number };
      expect(up2Json.revision).toBe(2);
    });
  });

  describe("Compressed D1 object storage", () => {
    async function uploader() {
      const user = await createGuestUser("BlobTester");
      const headers = { Authorization: `Bearer ${user.access_token}` };
      const origin = "https://example.com/sync/";
      const slot = "replay-best-marathon";
      return {
        upload: (body: Uint8Array, revision = 0, config: Env = env) => {
          const url = new URL(origin + "upload/" + slot);
          const request = new Request(url, {
            method: "PUT", headers: { ...headers, "If-Match": String(revision) }, body,
          });
          return handleSyncRoute(request, config, url) as Promise<Response>;
        },
        download: (config: Env = env) => {
          const url = new URL(origin + "download/" + slot);
          return handleSyncRoute(new Request(url, { headers }), config, url) as Promise<Response>;
        },
        chunks: () => env.DB.prepare(
          "SELECT part, codec, length(payload) AS bytes FROM object_chunks WHERE user_id = ? ORDER BY part"
        ).bind(user.user.id).all<{ part: number; codec: string; bytes: number }>(),
      };
    }

    it("packs press, hold and release spans and detects corruption before serving them", async () => {
      const client = await uploader();
      const count = 900;
      const payload = new Uint8Array(32 + count * 5);
      const view = new DataView(payload.buffer);
      view.setUint32(28, count, true);
      let state = 73;
      for (let i = 0; i < count; i++) {
        const off = 32 + 5 * i;
        state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
        payload[off] = i % 3 === 0 ? 1 : 2 + (state >>> 28);
        if (i % 3 === 0) {
          const mask = 1 << ((state >>> 24) % 10);
          view.setUint16(off + 1, mask, true);
          view.setUint16(off + 3, mask, true);
          view.setUint16(off + 8, mask, true);
        }
      }
      const original = buildTsav({ kind: SaveKind.Replay, payload });
      const baseline = await new Response(
        new Response(original).body!.pipeThrough(new CompressionStream("deflate"))
      ).arrayBuffer();
      expect((await client.upload(original)).status).toBe(200);
      const chunk = await env.DB.prepare("SELECT object_key, payload FROM object_chunks")
        .first<{ object_key: string; payload: number[] }>();
      expect(chunk!.object_key).toMatch(/^d1:r2:/);
      expect(chunk!.payload.length).toBeLessThan(baseline.byteLength);
      expect(new Uint8Array(await (await client.download()).arrayBuffer())).toEqual(original);
      const broken = new Uint8Array(chunk!.payload.slice(0, -1));
      await env.DB.prepare("UPDATE object_chunks SET payload = ?").bind(broken).run();
      await expect(client.download()).rejects.toMatchObject({ code: "storage_corrupt" });
    });

    it("reads wide timestamps in t1 and r1 files alongside newer compact saves", async () => {
      const user = await createGuestUser("WideTime");
      const headers = { Authorization: `Bearer ${user.access_token}` };
      const profile = new Uint8Array(281);
      for (let i = 0; i < profile.length; i += 4) profile[i] = i % 251;
      const replay = new Uint8Array(32 + 600 * 5);
      const view = new DataView(replay.buffer);
      view.setUint32(28, 600, true);
      for (let i = 0; i < 600; i++) {
        const off = 32 + i * 5;
        replay[off] = i % 2 ? i % 53 + 1 : 1;
        if (!(i % 2)) replay[off + 1] = replay[off + 3] = 1 << (i % 7);
      }
      for (const [slot, kind, payload, prefix] of [
        ["profile", SaveKind.Profile, profile, "d1:t1:"],
        ["replay-best-marathon", SaveKind.Replay, replay, "d1:r1:"],
        ["records", SaveKind.Records, profile, "d1:t2:"],
      ] as const) {
        const file = buildTsav({
          kind, payload, usePayloadOnlyCrc: true,
          savedUnixMs: kind === SaveKind.Records ? 0xffffffffffffn : 0xffffffffffffffffn,
        });
        const upload = await SELF.fetch("https://example.com/sync/upload/" + slot, {
          method: "PUT", headers: { ...headers, "If-Match": "0" }, body: file,
        });
        expect(upload.status).toBe(200);
        const key = await env.DB.prepare("SELECT r2_key FROM sync_manifests WHERE slot_key = ?")
          .bind(slot).first<string>("r2_key");
        expect(key?.slice(0, 6)).toBe(prefix);
        const result = await SELF.fetch("https://example.com/sync/download/" + slot, { headers });
        expect(result.status).toBe(200);
        expect(new Uint8Array(await result.arrayBuffer())).toEqual(file);
      }
    });

    it("reads legacy raw and DEFLATE objects alongside byte-shuffled profiles", async () => {
      const user = await createGuestUser("ProfileTest");
      const headers = { Authorization: `Bearer ${user.access_token}` };
      const payload = new Uint8Array(281);
      for (let i = 0; i < payload.length; i += 4) payload[i] = i % 251;
      const original = buildTsav({ kind: SaveKind.Profile, payload, savedUnixMs: 1712345678901n });
      const res = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT", headers: { ...headers, "If-Match": "0" }, body: original,
      });
      expect(res.status).toBe(200);
      const download = async () => {
        const file = await SELF.fetch("https://example.com/sync/download/profile", { headers });
        expect(file.status).toBe(200);
        return new Uint8Array(await file.arrayBuffer());
      };
      const key = await env.DB.prepare("SELECT r2_key FROM sync_manifests").first<string>("r2_key");
      expect(key).toMatch(/^d1:t2:/);
      expect(await download()).toEqual(original);
      const legacy = "d1:" + crypto.randomUUID();
      await env.DB.prepare("UPDATE sync_manifests SET r2_key = ?").bind(legacy).run();
      for (const codec of ["raw", "deflate"]) {
        const data = codec === "raw" ? original : new Uint8Array(await new Response(
          new Response(original).body!.pipeThrough(new CompressionStream("deflate"))
        ).arrayBuffer());
        await env.DB.prepare("UPDATE object_chunks SET object_key = ?, codec = ?, payload = ?")
          .bind(legacy, codec, data).run();
        expect(await download()).toEqual(original);
      }
    });

    it("compresses repetitive data, preserves SHA and rejects corrupt chunks without an R2 binding", async () => {
      const client = await uploader();
      const config: Env = { ...env, SAVES_BUCKET: undefined };
      const data = buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array(65536).fill(9) });
      const response = await client.upload(data, 0, config);
      expect(response.status).toBe(200);
      const stored = (await client.chunks()).results;
      expect(stored).toHaveLength(1);
      expect(stored[0]!.codec).toBe("deflate");
      expect(stored[0]!.bytes).toBeLessThan(200);
      const download = await client.download(config);
      expect(download.headers.get("X-Sync-Sha256")).toBe(await sha256Hex(data));
      expect(await sha256Hex(new Uint8Array(await download.arrayBuffer()))).toBe(await sha256Hex(data));
      await env.DB.prepare("UPDATE object_chunks SET payload = x'1234'").run();
      await expect(client.download(config)).rejects.toMatchObject({ code: "storage_corrupt" });
    });

    it("round-trips a full incompressible 2 MiB save plus header as bounded raw chunks", async () => {
      const client = await uploader();
      const payload = new Uint8Array(2 * 1024 * 1024);
      for (let offset = 0; offset < payload.length; offset += 65536) {
        crypto.getRandomValues(payload.subarray(offset, offset + 65536));
      }
      const data = buildTsav({ kind: SaveKind.Replay, payload });
      expect((await client.upload(data)).status).toBe(200);
      const stored = (await client.chunks()).results;
      expect(stored).toHaveLength(17);
      expect(stored.every(c => c.codec === "raw" && c.bytes <= 131072)).toBe(true);
      const download = await client.download();
      expect(await sha256Hex(new Uint8Array(await download.arrayBuffer()))).toBe(await sha256Hex(data));
    }, 15000);

    it("rolls back the manifest and keeps the previous save if a chunk insert fails", async () => {
      const client = await uploader();
      const data = buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array([1]) });
      await client.upload(data);
      await env.DB.prepare(`CREATE TRIGGER fail_chunk BEFORE INSERT ON object_chunks
        BEGIN SELECT RAISE(ABORT, 'simulated full database'); END`).run();
      await expect(client.upload(data, 1)).rejects.toThrow();
      const download = await client.download();
      expect(download.headers.get("X-Sync-Revision")).toBe("1");
      expect(new Uint8Array(await download.arrayBuffer())).toEqual(data);
    });

    it("keeps one complete object for identical concurrent writes", async () => {
      const client = await uploader();
      const data = buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array([1, 2, 3]) });
      const results = await Promise.all([client.upload(data), client.upload(data)]);
      expect(results.map(r => r.status).sort()).toEqual([200, 409]);
      expect((await client.chunks()).results).toHaveLength(1);
      expect(new Uint8Array(await (await client.download()).arrayBuffer())).toEqual(data);
    });

    it("reads earlier objects across D1 and R2 switches and prunes revisions in both stores", async () => {
      const client = await uploader();
      const r2: Env = { ...env, SAVE_STORAGE: "r2" };
      const data = buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array([4]) });
      await client.upload(data);
      expect(new Uint8Array(await (await client.download(r2)).arrayBuffer())).toEqual(data);
      await client.upload(data, 1, r2);
      expect((await env.SAVES_BUCKET!.list()).objects).toHaveLength(1);
      expect(new Uint8Array(await (await client.download()).arrayBuffer())).toEqual(data);
      await client.upload(data, 2, r2);
      expect((await client.chunks()).results).toHaveLength(0);
      await client.upload(data, 3);
      expect((await env.SAVES_BUCKET!.list()).objects).toHaveLength(1);
      expect((await client.chunks()).results).toHaveLength(1);
    });
  });

  describe("25 MB storage quota & D1 retention pruning", () => {
    it("serializes competing slot uploads at the limit and rolls back rejected growth", async () => {
      const user = await createGuestUser("QuotaRace");
      const file = buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array(150) });
      await env.DB.prepare(
        `INSERT INTO sync_manifests (user_id, slot_key, revision, sha256, size_bytes, r2_key, updated_at)
         VALUES (?, 'records', 1, 'fixture', ?, 'saves/fixture', ?)`
      ).bind(user.user.id, MAX_USER_STORAGE_BYTES - file.length, Date.now()).run();
      const upload = (slot: string, body: Uint8Array, revision: number) =>
        SELF.fetch("https://example.com/sync/upload/" + slot, {
          method: "PUT", body,
          headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": String(revision) },
        });
      const slots = ["replay-best-sprint", "replay-best-zen"];
      const attempts = await Promise.all(slots.map(slot => upload(slot, file, 0)));
      expect(attempts.map(res => res.status).sort()).toEqual([200, 413]);
      const winner = slots[attempts.findIndex(res => res.ok)]!;
      const larger = buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array(151) });
      const rejected = await upload(winner, larger, 1);
      expect(rejected.status).toBe(413);
      expect(await rejected.json()).toMatchObject({ error: "storage_quota_exceeded" });
      const chunks = await env.DB.prepare(
        "SELECT slot_key, revision FROM object_chunks WHERE user_id = ?"
      ).bind(user.user.id).all();
      expect(chunks.results).toEqual([{ slot_key: winner, revision: 1 }]);
      const smaller = buildTsav({ kind: SaveKind.Replay, payload: new Uint8Array(149) });
      expect((await upload(winner, smaller, 1)).status).toBe(200);
    });

    it("enforces 25 MB/user storage quota across slots (413 storage_quota_exceeded)", async () => {
      const user = await createGuestUser("QuotaUser", "198.51.100.86");
      const twoMbPayload = new Uint8Array(2 * 1024 * 1024);
      const twoMbTsav = buildTsav({ kind: SaveKind.Replay, payload: twoMbPayload });

      // Upload 12 replay slots = 12 * (2 MB + 24 B) = 25,166,112 bytes (< 26,214,400)
      for (let i = 0; i < 12; i++) {
        const res = await SELF.fetch(`https://example.com/sync/upload/replay-best-m${i}`, {
          method: "PUT",
          headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
          body: twoMbTsav,
        });
        expect(res.status).toBe(200);
      }

      // 13th 2 MB replay would exceed 25 MB -> 413 storage_quota_exceeded
      const overQuotaRes = await SELF.fetch("https://example.com/sync/upload/replay-best-m12", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: twoMbTsav,
      });
      expect(overQuotaRes.status).toBe(413);
      const err = (await overQuotaRes.json()) as { error: string };
      expect(err.error).toBe("storage_quota_exceeded");

      // Replacing an existing 2 MB slot with another 2 MB slot still fits inside 25 MB
      const updatedTwoMb = buildTsav({
        kind: SaveKind.Replay,
        payload: new Uint8Array(2 * 1024 * 1024).fill(7),
      });
      const replaceRes = await SELF.fetch("https://example.com/sync/upload/replay-best-m0", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "1" },
        body: updatedTwoMb,
      });
      expect(replaceRes.status).toBe(200);
    });

    it("prunes D1 objects per slot to keep only latest 2 revisions (numeric revision order)", async () => {
      const user = await createGuestUser("RetentionUser", "198.51.100.87");

      // Upload 11 revisions (tests r9 vs r10/r11 numeric sorting!)
      for (let rev = 1; rev <= 11; rev++) {
        const tsav = buildTsav({
          kind: SaveKind.Profile,
          payload: new Uint8Array([rev, rev + 1, rev + 2]),
        });
        const res = await SELF.fetch("https://example.com/sync/upload/profile", {
          method: "PUT",
          headers: {
            Authorization: `Bearer ${user.access_token}`,
            "If-Match": String(rev - 1),
          },
          body: tsav,
        });
        expect(res.status).toBe(200);
      }

      const listed = await env.DB.prepare(
        "SELECT DISTINCT revision FROM object_chunks WHERE user_id = ? AND slot_key = 'profile' ORDER BY revision"
      ).bind(user.user.id).all<{ revision: number }>();
      expect(listed.results.map(r => r.revision)).toEqual([10, 11]);

      // Latest download serves revision 11
      const dlRes = await SELF.fetch("https://example.com/sync/download/profile", {
        headers: { Authorization: `Bearer ${user.access_token}` },
      });
      expect(dlRes.status).toBe(200);
      expect(dlRes.headers.get("X-Sync-Revision")).toBe("11");
      expect((await dlRes.arrayBuffer()).byteLength).toBe(27);
    });
  });

  describe("Sync events deduplication & aggregation", () => {
    it("deduplicates by (user_id, event_id), SUMs cumulative counters, MAXes combo, and ORs unlockedBits[0..1]", async () => {
      const user = await createGuestUser("EventsUser", "198.51.100.88");

      const post1 = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${user.access_token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({
          events: [
            {
              event_id: "run-1",
              kind: "stats_delta",
              payload: {
                runs: 1,
                lines: 40,
                pieces: 100,
                quads: 4,
                spins: 2,
                perfects: 1,
                combo: 8,
                sprints: 1,
                wins: 0,
                doubles: 5,
                triples: 2,
                tSpinDoubles: 1,
                holds: 12,
                drops: 95,
                flips180: 4,
                garbageCanceled: 6,
                timeMs: 65000,
                unlockedBits: ["0x8000000000000005", 3],
              },
            },
            {
              event_id: "run-2",
              kind: "stats_delta",
              payload: {
                runs: 2,
                lines: 60,
                pieces: 150,
                quads: 6,
                spins: 1,
                perfects: 0,
                combo: 5, // Lower than 8 -> MAX stays 8
                sprints: 0,
                wins: 1,
                doubles: 7,
                triples: 3,
                tSpinDoubles: 1,
                holds: 20,
                drops: 140,
                flips180: 2,
                garbageCanceled: 10,
                timeMs: 90000,
                unlockedBits: [8, "0x0010000000000004"],
              },
            },
            // Duplicate within the same batch
            {
              event_id: "run-1",
              kind: "stats_delta",
              payload: { runs: 999, lines: 999, combo: 999 },
            },
          ],
        }),
      });
      expect(post1.status).toBe(200);
      const p1 = (await post1.json()) as {
        accepted_ids: string[];
        duplicate_ids: string[];
        summary: {
          event_count: number;
          runs: number;
          lines: number;
          pieces: number;
          quads: number;
          spins: number;
          perfects: number;
          combo: number;
          sprints: number;
          wins: number;
          doubles: number;
          triples: number;
          tSpinDoubles: number;
          holds: number;
          drops: number;
          flips180: number;
          garbageCanceled: number;
          timeMs: number;
          unlockedBits: [string, string];
        };
      };
      expect(p1.accepted_ids).toEqual(["run-1", "run-2"]);
      expect(p1.duplicate_ids).toEqual(["run-1"]);
      expect(p1.summary.event_count).toBe(2);
      expect(p1.summary.runs).toBe(3);
      expect(p1.summary.lines).toBe(100);
      expect(p1.summary.pieces).toBe(250);
      expect(p1.summary.quads).toBe(10);
      expect(p1.summary.spins).toBe(3);
      expect(p1.summary.perfects).toBe(1);
      expect(p1.summary.combo).toBe(8);
      expect(p1.summary.sprints).toBe(1);
      expect(p1.summary.wins).toBe(1);
      expect(p1.summary.doubles).toBe(12);
      expect(p1.summary.triples).toBe(5);
      expect(p1.summary.tSpinDoubles).toBe(2);
      expect(p1.summary.holds).toBe(32);
      expect(p1.summary.drops).toBe(235);
      expect(p1.summary.flips180).toBe(6);
      expect(p1.summary.garbageCanceled).toBe(16);
      expect(p1.summary.timeMs).toBe(155000);
      // 0x8000000000000005 | 0x8 = 0x800000000000000d ; 0x3 | 0x0010000000000004 = 0x10000000000007
      expect(BigInt(p1.summary.unlockedBits[0])).toBe(0x800000000000000dn);
      expect(BigInt(p1.summary.unlockedBits[1])).toBe(0x0010000000000007n);

      // Re-sending run-2 across requests is idempotent, while run-3 with higher bestCombo raises combo MAX
      const post2 = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${user.access_token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({
          events: [
            { event_id: "run-2", kind: "stats_delta", payload: { runs: 100 } },
            { event_id: "run-3", kind: "stats_delta", payload: { runs: 1, bestCombo: 14 } },
          ],
        }),
      });
      expect(post2.status).toBe(200);
      const p2 = (await post2.json()) as typeof p1;
      expect(p2.accepted_ids).toEqual(["run-3"]);
      expect(p2.duplicate_ids).toEqual(["run-2"]);
      expect(p2.summary.runs).toBe(4);
      expect(p2.summary.combo).toBe(14);

      const getRes = await SELF.fetch("https://example.com/sync/events?limit=10", {
        headers: { Authorization: `Bearer ${user.access_token}` },
      });
      expect(getRes.status).toBe(200);
      const getJson = (await getRes.json()) as {
        events: Array<{ event_id: string }>;
        summary: typeof p1.summary;
      };
      expect(getJson.events.map((e) => e.event_id)).toEqual(["run-1", "run-2", "run-3"]);
      expect(getJson.summary.runs).toBe(4);
      expect(getJson.summary.combo).toBe(14);
    });

    it("rejects > 50 events/batch and invalid event payloads", async () => {
      const user = await createGuestUser("BadEventsUser", "198.51.100.89");

      const tooMany = Array.from({ length: 51 }, (_, i) => ({
        event_id: `ev-${i}`,
        kind: "stats_delta",
        payload: { runs: 1 },
      }));
      const tooManyRes = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${user.access_token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({ events: tooMany }),
      });
      expect(tooManyRes.status).toBe(400);

      const negativeCounterRes = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${user.access_token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({
          events: [{ event_id: "bad-1", kind: "stats_delta", payload: { lines: -5 } }],
        }),
      });
      expect(negativeCounterRes.status).toBe(400);
    });
  });

  describe("Rate limiting & quota shedding exemption", () => {
    it("enforces 30/min/user rate limit on uploads and events (429)", async () => {
      const user = await createGuestUser("RateLimitSyncUser", "198.51.100.90");
      const tsav = buildTsav({ kind: SaveKind.RunCheckpoint, payload: new Uint8Array([1, 2]) });

      for (let i = 0; i < 30; i++) {
        const res = await SELF.fetch("https://example.com/sync/upload/run-zen", {
          method: "PUT",
          headers: {
            Authorization: `Bearer ${user.access_token}`,
            "If-Match": String(i),
          },
          body: tsav,
        });
        expect(res.status).toBe(200);
      }

      const blockedUpload = await SELF.fetch("https://example.com/sync/upload/run-zen", {
        method: "PUT",
        headers: {
          Authorization: `Bearer ${user.access_token}`,
          "If-Match": "30",
        },
        body: tsav,
      });
      expect(blockedUpload.status).toBe(429);
      expect(blockedUpload.headers.get("Retry-After")).toBeTruthy();

      for (let i = 0; i < 30; i++) {
        const res = await SELF.fetch("https://example.com/sync/events", {
          method: "POST",
          headers: {
            Authorization: `Bearer ${user.access_token}`,
            "Content-Type": "application/json",
          },
          body: JSON.stringify({
            events: [{ event_id: `rl-${i}`, kind: "stats_delta", payload: { runs: 1 } }],
          }),
        });
        expect(res.status).toBe(200);
      }

      const blockedEvents = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${user.access_token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({ events: [] }),
      });
      expect(blockedEvents.status).toBe(429);
    });

    it("does NOT shed /sync/* routes when daily quota >= 80% threshold and cascades on account deletion", async () => {
      const user = await createGuestUser("CoreSyncUser", "198.51.100.91");
      const dayKey = getUtcDayKey();

      await flushQuotaMetrics(env);
      await env.DB.prepare(
        `INSERT INTO quota_metrics (day_key, worker_requests) VALUES (?, 85000)
         ON CONFLICT(day_key) DO UPDATE SET worker_requests = 85000`
      )
        .bind(dayKey)
        .run();
      resetIsolateRateLimitAndQuotaCache();

      const tsav = buildTsav({ kind: SaveKind.Profile, payload: new Uint8Array([42]) });
      const upRes = await SELF.fetch("https://example.com/sync/upload/profile", {
        method: "PUT",
        headers: { Authorization: `Bearer ${user.access_token}`, "If-Match": "0" },
        body: tsav,
      });
      expect(upRes.status).toBe(200);

      const evRes = await SELF.fetch("https://example.com/sync/events", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${user.access_token}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({
          events: [{ event_id: "core-1", kind: "stats_delta", payload: { runs: 1 } }],
        }),
      });
      expect(evRes.status).toBe(200);

      const manifestRes = await SELF.fetch("https://example.com/sync/manifest", {
        headers: { Authorization: `Bearer ${user.access_token}` },
      });
      expect(manifestRes.status).toBe(200);

      // Account deletion purges sync_manifests, sync_events, and D1 chunks
      const delRes = await SELF.fetch("https://example.com/auth/account", {
        method: "DELETE",
        headers: { Authorization: `Bearer ${user.access_token}` },
      });
      expect(delRes.status).toBe(200);

      const manCount = await env.DB.prepare(
        `SELECT COUNT(*) AS c FROM sync_manifests WHERE user_id = ?`
      )
        .bind(user.user.id)
        .first<{ c: number }>();
      const evCount = await env.DB.prepare(
        `SELECT COUNT(*) AS c FROM sync_events WHERE user_id = ?`
      )
        .bind(user.user.id)
        .first<{ c: number }>();
      const chunks = await env.DB.prepare("SELECT COUNT(*) AS c FROM object_chunks WHERE user_id = ?")
        .bind(user.user.id).first<number>("c");
      expect(manCount?.c).toBe(0);
      expect(evCount?.c).toBe(0);
      expect(chunks).toBe(0);
    });
  });
});
