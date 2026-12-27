import { GUEST_LIFETIME, maintainAccounts } from "../src/maintenance";
import { applyD1Migrations, env, SELF } from "cloudflare:test";
import { beforeEach, describe, expect, it } from "vitest";
import {
  getActivePeriodKey,
  getUtcDayKey,
  handleLeaderboardRoute,
  resetLeaderboardCacheForTests,
} from "../src/leaderboards/routes";
import { MAX_RANKED_REPLAY_BYTES } from "../src/leaderboards/replayVerifier";
import {
  flushQuotaMetrics,
  resetIsolateRateLimitAndQuotaCache,
} from "../src/rateLimit";
import { computeFrameCrc32, MAX_USER_STORAGE_BYTES } from "../src/sync/routes";
import { Env } from "../src/types";

declare module "cloudflare:test" {
  interface ProvidedEnv extends Env {
    TEST_MIGRATIONS: D1Migration[];
  }
}

function decodeBase64(b64: string): Uint8Array {
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) {
    out[i] = bin.charCodeAt(i);
  }
  return out;
}

function withSavedUnixMs(tsav: Uint8Array, savedUnixMs: bigint): Uint8Array {
  const copy = new Uint8Array(tsav);
  const view = new DataView(copy.buffer);
  view.setBigUint64(16, savedUnixMs, true);
  view.setUint32(12, computeFrameCrc32(copy), true);
  return copy;
}

// Golden C++ fixtures from TetrisGame + PlayerInput + ReplayRecorder
const MARATHON_RICH_B64 =
  "VFNBVgQAAQBqCgAAnZukvCTm3q+iAQAAAGMCAAABKABkAB4AFAAbwQAASgAAAClgAAAJAEFMSUNFX1BSTw0CAAADAQAAAAEgAAAAAQIAAAABIAAAAAECAAAAASAAAAABCAAAAAEBAAAAAQQABAAsAAAEAAEQAAAAASAAAAADAgAAAAEiAAAAAUAAAQABCAABAA8AAAEAAQgAAAABAQAAAAEhAAAAAUAAAAABEgAAAAECAAAAASIAAAARAAABAAFAAAAAAQICAAACAgAAAAEiAAAAAQkAAAABAQAAAAEhAAAAAUAAAAABAgIAAAICAAAAASIAAAABIAIAAAEBAAAAASEAAAABAgIAAAEiAAAAAREAAAACAQAAAAEhAAAAEQAAAQABEgAAAAMCAAAAASIAAAABIAAAABEAAAEAAQEAAAABIQAAAAFAAAAAAQICAAABIgAAAAECAgAAAQIAAAABIgAAAAEBAgAAASEAAAABQAAAAAEgAAAAAQkAAAADAQAAAAEhAAAAEQAAAQABAgAAAAEiAAAAAwIAAAABIgAAABEAAAEAAUAAAAABCQAAAAIBAAAAASEAAAABEgAAAAICAAAAASIAAAABIQAAABEAAAEAAUAAAAABAQAAAAEhAAAAAUAAAAABAgAAAAEiAAAAAUAAAAABEgAAAAMCAAAAASIAAAARAAABAAEgAAAAEQAAAQABQAAAAAESAAAAAwIAAAABIgAAAAIBAAAAASEAAAABQAAAAAEiAgAAAQoAAAABAgAAAAEiAAAAASEAAAABCQAAAAEBAAAAASEAAAABIgIAAAERAAAAAgEAAAABIQAAABEAAAEAAUAAAAABEQAAAAEhAAAAAUAAAAADAgAAAAEiAAAAASACAAABQAAAAAEgAAAAAUAAAAABCgAAAAEiAAAAEQAAAQABQAAAAAMCAAAAASIAAAABQAAAAAEBAAAAASEAAAABQAAAAAECAAAAASIAAAABCQAAAAMBAAAAASEAAAARAAABAAEiAgAAEQAAAQABIQAAAAFAAAAAAQICAAABIgAAAAIBAAAAASEAAAABEgAAAAMCAAAAASIAAAARAAABAAEKAAAAAQIAAAABIgAAABEAAAEAAUAAAAABIgIAAAIBAAAAASEAAAARAAABAAEhAAAAAwEAAAABIQAAAAESAAAAAgIAAAABIgAAAAEgAgAAARIAAAABAgAAAAEiAAAAAUAAAAABCgAAAAICAAAAASIAAAARAAABAAESAAAAASIAAAACAgAAAAEiAAAAAUAAAAABEgAAAAMCAAAAASIAAAADAQAAAAEhAAAAASECAAARAAABAAFAAAAAAQoAAAABAgAAAAEiAAAAAUAAAAABMgAAAAFAAAAAAQECAAABAQAAAAEhAAAAEQAAAQABQAAAAAESAAAAAgIAAAABIgAAAAESAAAAASIAAAABMQAAAAIBAAAAASEAAAARAAABAAFAAAAAAQECAAABAQAAAAEhAAAAASAAAAABEQAAAAIBAAAAASEAAAABAgAAAAEiAAAAAQECAAABIQAAAAESAAAAAwIAAAABIgAAABEAAAEAAQkAAAABIQAAAAEqAAAAATAAAAARAAABAAMBAAAAASEAAAABQAAAAAECAgAAAQIAAAABIgAAAAFAAAAAARIAAAADAgAAAAEiAAAAEQAAAQABIgIAAAFAAAAAAQECAAABAQAAAAEhAAAAATAAAAARAAABAAESAAAAAgIAAAABIgAAAAECAAAAASIAAAABMQAAAAERAAAAAgEAAAABIQAAAAFAAAAAAQoAAAACAgAAAAEiAAAAEQAAAQABEQAAAAEBAAAAASEAAAARAAABAAFAAAAAASIAAAABIQIAABEAAAEAAUAAAAABAgIAAAICAAAAASIAAAARAAABAAEJAAAAAQEAAAABIQAAAAFAAAAAAwIAAAABIgAAAAExAAAAAQICAAABIgAAAAEoAAAAAQoAAAABAgAAAAEiAAAAAREAAAACAQAAAAEhAAAAEQAAAQABAQIAAAEhAAAAASICAAABEgAAAAMCAAAAASIAAAARAAABAAECAAAAASIAAAARAAABAAECAAAAASIAAAABMgAAAAExAAAAAREAAAABIQAAAAFAAAAAAQoAAAACAgAAAAEiAAAAAREAAAACAQAAAAEhAAAAEQAAAQABIgAAAAFAAAAAAQECAAABIQAAAAFAAAAAARIAAAACAgAAAAEiAAAAAUAAAAABAQIAAAEBAAAAASEAAAABQAAAAAEhAAAAAQoAAAABAgAAAAEiAAAAEQAAAQABKAAAABEAAAEAAREAAAACAQAAAAEhAAAAAQkAAAABAQAAAAEhAAAAAQIAAAABIgAAAAFAAAAAAQICAAABIgAAAAEoAAAAATEAAAACAgAAAAEiAAAAAUAAAAABEQAAAAIBAAAAASEAAAABEgAAAAEiAAAAARIAAAADAgAAAAEiAAAAEQAAAQABAgAAAAEiAAAAAUAAAAABAQAAAAEhAAAAASgAAAABKQAAAAFAAAAAARIAAAADAgAAAAEiAAAAEQAAAQABEgAAAAICAAAAASIAAAARAAABAAEBAgAAAQEAAAABIQAAABEAAAEAASICAAABAgAAAAEiAAAAAUAAAAABCQAAAAIBAAAAASEAAAARAAABAAIhAAAAAUAAAAABEgAAAAICAAAAASIAAAABAgIAAAEiAAAAAQECAAABAQAAAAEhAAAAAQoAAAACAgAAAAEiAAAAEQAAAQABAgIAAAEiAAAAAwEAAAABIQAAAAFAAAAAAgIAAAABIgAAAAEgAAAAAQkAAAABIQAAABEAAAEAAUAAAAABIgAAAAEBAAAAASEAAAABEQAAAAIBAAAAASEAAAABEgAAAAMCAAAAASIAAAARAAABAAFAAAAAAQEAAAABIQAAAAFAAAAAAQIAAAABIgAAAAFAAAAAAgIAAAABIgAAAAEKAAAAAgIAAAABIgAAABEAAAEAAUAAAAABIAIAABEAAAEAAgEAAAABIQAAAAESAAAAASIAAAABEgAAAAICAAAAASIAAAABIAAAAAEhAAAAAREAAAABAQAAAAEhAAAAEQAAAQABCQAAAAMBAAAAASEAAAARAAABAAEBAgAAASEAAAABIgAAAAEgAAAAAQoAAAACAgAAAAEiAAAAAUAAAAABAgAAAAEiAAAAARIAAAADAgAAAAEiAAAAEQAAAQACAQAAAAEhAAAAATEAAAARAAABAAFAAAAAAREAAAABIQAAAAEBAAAAASEAAAABQAAAAAESAAAAAgIAAAABIgAAABEAAAEAARIAAAADAgAAAAEiAAAAAUAAAAABAgAAAAEiAAAAATIAAAABCQAAAAIBAAAAASEAAAARAAABAAEgAAAAARIAAAABAgAAAAEiAAAAEQAAAQACAQAAAAEhAAAAAwIAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAA=";

const MARATHON_20G_B64 =
  "VFNBVgQAAQBgBAAAnaQ33/jm3q+iAQAAADJ5BgAUKAB4ABQAFABBoAAADwAAAFQkAAAIAFNQRUVEMjBH2AAAAAICAAAAASIAAAABIAAAAAEAAgAAAgIAAAABIgAAAAFAAAAAAQACAAACAQAAAAEhAAAAAQgAAAAGAgAAAAEiAAAABQIAAAABIgAAAAFAAAAAAQgAAAABIQAAAAEIAAAABgIAAAABIgAAAAEQAAAAAwEAAAABIQAAAAICAAAAASIAAAABEAAAAAYCAAAAASIAAAABAAIAAAYBAAAAASEAAAABEAAAAAIBAAAAASEAAAABEAAAAAECAAAAASIAAAABCAAAAAICAAAAASIAAAARAAAAAAEAAgAAASAAAAABEAAAAAICAAAAASIAAAABAAIAAAICAAAAASIAAAADAQAAAAEhAAAAARAAAAABAgAAAAEiAAAAARAAAAAIAgAAAAEiAAAAAQgAAAAGAgAAAAEiAAAAARAAAAABAQAAAAEhAAAAAUAAAAABCAAAAAYCAAAAASIAAAAFAQAAAAEhAAAAARAAAAADAgAAAAEiAAAAARAAAAADAQAAAAEhAAAAEQAAAAABEAAAAAIBAAAAASEAAAARAAAAAAFAAAAAARAAAAADAQAAAAEhAAAAEQAAAAABCAAAAAYCAAAAASIAAAABCAAAAAIBAAAAASEAAAABCAAAAAIBAAAAASEAAAABEAAAAAMCAAAAASIAAAADAgAAAAEiAAAAAQACAAAGAgAAAAEiAAAAAwIAAAABIgAAAAEQAAAAAQIAAAABIgAAAAEQAAAABgEAAAABIQAAAAFAAAAAARAAAAAGAgAAAAEiAAAAAUAAAAABEAAAAAMCAAAAASIAAAABEAAAAAMBAAAAASEAAAABEAAAAAICAAAAASIAAAABQAAAAAIBAAAAASEAAAARAAAAAAEIAAAAASEAAAADAgAAAAEiAAAAAQgAAAAEAgAAAAEiAAAAAQACAAAGAQAAAAEhAAAAAwIAAAABIgAAAAFAAAAAARAAAAACAQAAAAEhAAAAEQAAAAABQAAAAAEIAAAAAgEAAAABIQAAABEAAAAAARAAAAADAgAAAAEiAAAAARAAAAABAgAAAAEiAAAAAQACAAACAQAAAAEhAAAAEQAAAAABQAAAAAEBAAAAASEAAAARAAAAAAFAAAAAAwEAAAABIQAAAAEAAgAAASIAAAABQAAAAAEQAAAAASAAAAARAAAAAAEIAAAACAEAAAABIQAAAAECAAAAASIAAAABQAAAAAEIAAAACAIAAAABIgAAAAMCAAAAASIAAAABQAAAAAMCAAAAASIAAAABCAAAAAEhAAAAEQAAAAABCAAAAAIBAAAAASEAAAABQAAAAAEIAAAAASEAAAABQAAAAAEIAAAAASAAAAABQAAAAAEQAAAAASIAAAABCAAAAAEBAAAAASEAAAARAAAAAAEIAAAACAIAAAABIgAAAAEQAAAAAwEAAAACIQAAAAEQAAAABgIAAAABIgAAAA==";

const SPRINT_20L_B64 =
  "VFNBVgQAAQDkAgAAZy4PQJTn3q+iAQAAAaGGAQABFACCAB4AFAD/JQAAFAAAAFgbAAAIAFJVTk5FUjIwjAAAAAFAAAAAAQICAAABAgAAAAEiAAAAAUAAAAABEgAAAAEiAAAAARIAAAACAgAAAAEiAAAAASEAAAABAQAAAAEhAAAAAUAAAAABCgAAAAICAAAAASIAAAABEQAAAAIBAAAAASEAAAARAAAAAAEJAAAAAQEAAAABIQAAABEAAAAAASAAAAARAAAAAAECAAAAASIAAAABAQIAAAEBAAAAASEAAAABQAAAAAEBAgAAASEAAAABIAAAAAESAAAAAgIAAAABIgAAABEAAAAAARIAAAADAgAAAAEiAAAAEQAAAAABEgAAAAEiAAAAAUAAAAABAQIAAAEhAAAAAQkAAAACAQAAAAEhAAAAEQAAAAABQAAAAAEhAgAAAgIAAAABIgAAABEAAAAAAUAAAAABCgAAAAEiAAAAEQAAAAABCgAAAAICAAAAASIAAAACAQAAAAEhAAAAASIAAAARAAAAAAFAAAAAAQICAAABIgAAAAICAAAAASIAAAABAQIAAAEBAAAAASEAAAABQAAAAAESAAAAAwIAAAABIgAAAAFAAAAAASEAAAARAAAAAAEhAgAAEQAAAAABMgAAAAFAAAAAAgIAAAABIgAAAAFAAAAAASEAAAACAQAAAAEhAAAAEQAAAAABAQIAAAEBAAAAASEAAAARAAAAAAFAAAAAAgEAAAABIQAAAAFAAAAAAQICAAACAgAAAAEiAAAAAwEAAAABIQAAAAFAAAAAARIAAAABIgAAAAEgAAAAEQAAAAABCgAAAAECAAAAASIAAAABIQAAAAECAgAAASIAAAABEgAAAAMCAAAAASIAAAARAAAAAAEyAAAAAQEAAAACIQAAAAFAAAAAAREAAAACAQAAAAEhAAAAEQAAAAACAQAAAAEhAAAAAUAAAAABAgAAAAEiAAAAASEAAAABEgAAAAICAAAAASIAAAA=";

const SPRINT_40L_B64 =
  "VFNBVgQAAQA4BQAAeMu+puHo3q+iAQAAAWopNQEBKACCAB4AFAA4SQAAKAAAAKgvAAAJAFNQUklOVFBSTwMBAAABQAAAAAEiAgAAASkAAAACAQAAAAEhAAAAAQkAAAACAQAAAAEhAAAAAwIAAAABIgAAABEAAAAAARIAAAABIgAAAAESAAAAAgIAAAABIgAAABEAAAAAASEAAAABCgAAAAECAAAAASIAAAADAQAAAAEhAAAAASECAAABIgAAAAIBAAAAASEAAAABEgAAAAMCAAAAASIAAAARAAAAAAFAAAAAAQICAAABAgAAAAEiAAAAEQAAAAABAgIAAAECAAAAASIAAAABIgIAAAMBAAAAASEAAAABQAAAAAEpAAAAAQkAAAABIQAAAAEKAAAAAgIAAAABIgAAABEAAAAAARIAAAACAgAAAAEiAAAAAwEAAAABIQAAAAECAAAAASIAAAABCgAAAAEiAAAAAUAAAAABIQAAAAEgAgAAAgEAAAABIQAAAAESAAAAAwIAAAABIgAAABEAAAAAAUAAAAABEgAAAAEiAAAAARIAAAACAgAAAAEiAAAAAUAAAAABIAAAAAEBAAAAASEAAAARAAAAAAFAAAAAAQECAAABAQAAAAEhAAAAAUAAAAABIQAAAAECAgAAAQIAAAABIgAAAAFAAAAAAQoAAAACAgAAAAEiAAAAEQAAAAABQAAAAAERAAAAASEAAAABQAAAAAExAAAAASIAAAABEQAAAAEBAAAAASEAAAARAAAAAAEiAgAAAgIAAAABIgAAAAFAAAAAAQEAAAABIQAAAAEiAgAAAQkAAAACAQAAAAEhAAAAEQAAAAADAQAAAAEhAAAAAUAAAAABEgAAAAMCAAAAASIAAAARAAAAAAICAAAAASIAAAARAAAAAAEiAAAAEQAAAAABCgAAAAICAAAAASIAAAARAAAAAAFAAAAAAQICAAACIgAAAAFAAAAAAQkAAAACAQAAAAEhAAAAAUAAAAABEgAAAAMCAAAAASIAAAABQAAAAAECAgAAAQIAAAABIgAAAAFAAAAAASkAAAADAgAAAAEiAAAAAQkAAAABAQAAAAEhAAAAEQAAAAABQAAAAAMBAAAAASEAAAABQAAAAAECAgAAAQIAAAABIgAAAAFAAAAAASEAAAARAAAAAAEgAAAAATEAAAARAAAAAAFAAAAAATEAAAABCQAAAAIBAAAAASEAAAABAgIAAAECAAAAASIAAAABIgIAAAECAgAAAQIAAAABIgAAAAICAAAAASIAAAABEQAAAAEBAAAAASEAAAABEgAAAAMCAAAAASIAAAARAAAAAAFAAAAAASkAAAARAAAAAAExAAAAAQECAAABAQAAAAEhAAAAARIAAAABIgAAABEAAAAAASIAAAABEgAAAAECAAAAASIAAAABEgAAAAICAAAAASIAAAACAQAAAAEhAAAAAUAAAAABEQAAAAEBAAAAASEAAAABAQAAAAEhAAAAASAAAAABCgAAAAICAAAAASIAAAARAAAAAAECAgAAASIAAAACAQAAAAIhAAAAAUAAAAABIAAAAAMBAAAAASEAAAABCgAAAAMCAAAAASIAAAARAAAAAAFAAAAAAQICAAACAgAAAAEiAAAAEQAAAAABAgIAAAICAAAAASIAAAABQAAAAAEhAAAAASICAAARAAAAAAEhAAAAAwEAAAABIQAAAAEqAAAAEQAAAAABQAAAAAEKAAAAAgIAAAABIgAAAAICAAAAASIAAAARAAAAAAFAAAAAAQoAAAABAgAAAAEiAAAAAgEAAAACIQAAAA==";

const DAILY_RUN_B64 =
  "VFNBVgQAAQCCCAAAb9ym9oDv3q+iAQAABNVVG/8BKACWADIAFADDggAAPQAAAFdQAAALAERBSUxZUExBWUVSqwEAAAFAAAAAAgIAAAABIgAAAAECAgAAAQIAAAABIgAAAAFAAAAAASACAAABEgAAAAEiAAAAAgEAAAABIQAAAAICAAAAASIAAAABAQAAAAEhAAAAAUAAAAABEgAAAAMCAAAAASIAAAARAAAAAAEJAAAAAgEAAAABIQAAAAEyAAAAEQAAAAABQAAAAAEhAAAAAQkAAAABAQAAAAEhAAAAEQAAAAABIQAAAAMBAAAAASEAAAABAgIAAAECAAAAASIAAAABCgAAAAICAAAAASIAAAARAAAAAAFAAAAAASACAAABQAAAAAECAAAAASIAAAABQAAAAAEBAAAAASEAAAABEgAAAAICAAAAASIAAAARAAAAAAERAAAAAgEAAAABIQAAABEAAAAAAQEAAAABIQAAAAFAAAAAASIAAAABEgAAAAMCAAAAASIAAAARAAAAAAECAgAAAiIAAAACAgAAAAEiAAAAATEAAAARAAAAAAFAAAAAASICAAABAgIAAAECAAAAASIAAAADAQAAAAEhAAAAEQAAAAABEgAAAAMCAAAAASIAAAABIQAAABEAAAAAAREAAAABAQAAAAEhAAAAEQAAAAABIAIAAAExAAAAASgAAAABCQAAAAIBAAAAASEAAAARAAAAAAICAAAAASIAAAABEgAAAAEiAAAAAQoAAAACAgAAAAEiAAAAEQAAAAABAQAAAAEhAAAAEQAAAAABAgIAAAECAAAAASIAAAABCQAAAAMBAAAAASEAAAARAAAAAAEgAAAAAQICAAABAgAAAAEiAAAAAUAAAAABEgAAAAMCAAAAASIAAAABIQAAAAIBAAAAASEAAAARAAAAAAEBAAAAASEAAAABAgIAAAEiAAAAEQAAAAABEQAAAAEBAAAAASEAAAABQAAAAAEpAAAAATIAAAACAgAAAAEiAAAAAQICAAABAgAAAAEiAAAAAUAAAAABMQAAAAFAAAAAARIAAAADAgAAAAEiAAAAAREAAAACAQAAAAEhAAAAEQAAAAABQAAAAAEgAAAAAgEAAAABIQAAAAESAAAAASIAAAABQAAAAAEgAAAAAUAAAAABCQAAAAIBAAAAASEAAAABCQAAAAEBAAAAASEAAAABQAAAAAESAAAAAQIAAAABIgAAAAEKAAAAAgIAAAABIgAAABEAAAAAAQIAAAABIgAAAAFAAAAAAwIAAAABIgAAAAEhAAAAEQAAAAABIAIAABEAAAAAAgEAAAABIQAAAAERAAAAAgEAAAABIQAAAAFAAAAAAQIAAAABIgAAAAMCAAAAASIAAAARAAAAAAFAAAAAAQIAAAABIgAAAAFAAAAAAgIAAAABIgAAAAFAAAAAAQoAAAACAgAAAAEiAAAAASEAAAARAAAAAAExAAAAEQAAAAABIgAAAAIBAAAAASEAAAARAAAAAAEiAAAAEQAAAAABQAAAAAEBAAAAASEAAAABIQIAAAECAgAAAgIAAAABIgAAAAFAAAAAASIAAAABQAAAAAEJAAAAAwEAAAABIQAAABEAAAAAAQoAAAABIgAAAAEBAAAAASEAAAABEgAAAAMCAAAAASIAAAARAAAAAAEoAAAAAQICAAABIgAAAAIBAAAAASEAAAABQAAAAAEBAAAAASEAAAADAQAAAAEhAAAAAQoAAAADAgAAAAEiAAAAEQAAAAABEgAAAAICAAAAASIAAAABIQAAAAEyAAAAAQIAAAABIgAAABEAAAAAAQkAAAABIQAAAAEJAAAAAgEAAAABIQAAAAECAAAAASIAAAABMAAAAAECAgAAAgIAAAACIgAAAAERAAAAAgEAAAABIQAAABEAAAAAAwIAAAABIgAAABEAAAAAASAAAAABAgIAAAECAAAAASIAAAABAQIAAAEBAAAAASEAAAABAgIAAAICAAAAASIAAAARAAAAAAEJAAAAAQEAAAABIQAAABEAAAAAAQICAAABIgAAAAEpAAAAASAAAAABIgIAAAFAAAAAAREAAAABAQAAAAEhAAAAAQoAAAADAgAAAAEiAAAAAgIAAAABIgAAAAEJAAAAAwEAAAABIQAAABEAAAAAASEAAAABAgAAAAEiAAAAASECAAABEQAAAAIBAAAAASEAAAABAgIAAAICAAAAASIAAAARAAAAAAFAAAAAAQoAAAABIgAAAAESAAAAAwIAAAABIgAAABEAAAAAAwIAAAACIgAAAAEBAAAAASEAAAARAAAAAAFAAAAAAREAAAACAQAAAAEhAAAAASECAAARAAAAAAIBAAAAASEAAAABQAAAAAEiAAAAARIAAAACAgAAAAEiAAAAEQAAAAABAgIAAAECAAAAASIAAAABKgAAAAEwAAAAARIAAAADAgAAAAEiAAAAEQAAAAABAQIAAAEhAAAAEQAAAAABQAAAAAECAgAAASIAAAADAQAAAAEhAAAAASICAAABCQAAAAEhAAAAEQAAAAABQAAAAAEpAAAAAgEAAAABIQAAAAFAAAAAAgEAAAABIQAAAAExAAAAAwIAAAABIgAAABEAAAAAAUAAAAABCQAAAAMBAAAAASEAAAABQAAAAAECAgAAASIAAAADAgAAAAEiAAAAEQAAAAABCgAAAAEiAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAAAQAAAAABIAAAAAEAAAAAASAAAAABAAAAAAEgAAAA";

const ZEN_UNRANKED_B64 =
  "VFNBVgQAAQBcAgAAMc4KVwzw3q+iAQAAAwPZAAABKACWADIAFAD3EwAAEQAAAIgTAAAHAFpFTlVTRVJxAAAAAUAAAAABAgIAAAECAAAAASIAAAABQAAAAAESAAAAASIAAAACAQAAAAIhAAAAAQkAAAABAQAAAAEhAAAAARIAAAADAgAAAAEiAAAAEQAAAAABQAAAAAIhAAAAAgIAAAABIgAAAAESAAAAAwIAAAABIgAAAAEJAAAAAgEAAAABIQAAABEAAAAAAUAAAAABCgAAAAECAAAAAiIAAAABQAAAAAICAAAAASIAAAABIQAAABEAAAAAAQICAAABAgAAAAEiAAAAAwEAAAABIQAAAAFAAAAAASkAAAABMgAAAAEKAAAAAgIAAAABIgAAABEAAAAAAgEAAAABIQAAAAEyAAAAAQkAAAABIQAAAAECAgAAAQIAAAABIgAAAAEJAAAAAgEAAAABIQAAABEAAAAAASAAAAARAAAAAAEBAgAAASEAAAADAgAAAAEiAAAAASICAAABQAAAAAESAAAAAQIAAAABIgAAAAESAAAAAwIAAAABIgAAAAFAAAAAASAAAAABQAAAAAMCAAAAASIAAAABAQIAAAEhAAAAAQkAAAACAQAAAAEhAAAAEQAAAAABQAAAAAEiAgAAASkAAAARAAAAAAFAAAAAAREAAAABAQAAAAEhAAAAEQAAAAABQAAAAAEJAAAAAQEAAAABIQAAAAFAAAAAASICAAADAgAAAAEiAAAAAQIAAAABIgAAAAEhAAAAAQEAAAABIQAAAAEJAAAAAwEAAAABIQAAABEAAAAAAQoAAAABAgAAAA==";

async function createGuestUser(
  displayName: string,
  ip = "198.51.100.120"
): Promise<{
  access_token: string;
  user: { id: string; handle: string; display_name: string };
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

describe("Phase 3 Backend Leaderboards, Daily Challenges & Replays", () => {
  beforeEach(async () => {
    resetIsolateRateLimitAndQuotaCache();
    resetLeaderboardCacheForTests();
    await applyD1Migrations(env.DB, env.TEST_MIGRATIONS);
  });

  describe("Daily Challenge endpoints", () => {
    it("returns deterministic HMAC seed for /daily/today and /daily/seed/:date", async () => {
      const todayRes1 = await SELF.fetch("https://example.com/daily/today");
      expect(todayRes1.status).toBe(200);
      const today1 = (await todayRes1.json()) as {
        day_key: string;
        seed: number;
        ruleset: number;
        starts_at: number;
        ends_at: number;
      };
      expect(today1.day_key).toBe(getUtcDayKey());
      expect(today1.seed).toBeGreaterThan(0);
      expect(today1.seed).toBeLessThanOrEqual(0xffffffff);
      expect(today1.ruleset).toBe(0);
      expect(today1.ends_at - today1.starts_at).toBe(86_399_999);

      const todayRes2 = await SELF.fetch("https://example.com/daily/today");
      expect(todayRes2.status).toBe(200);
      const today2 = (await todayRes2.json()) as typeof today1;
      expect(today2.seed).toBe(today1.seed);

      // Past date returns deterministic seed; same date always yields identical seed
      const past1 = await SELF.fetch("https://example.com/daily/seed/2026-01-15");
      expect(past1.status).toBe(200);
      const pastJson1 = (await past1.json()) as typeof today1;
      const past2 = await SELF.fetch("https://example.com/daily/seed/2026-01-15");
      const pastJson2 = (await past2.json()) as typeof today1;
      expect(pastJson1.seed).toBe(pastJson2.seed);
      expect(pastJson1.seed).not.toBe(today1.seed);
    });

    it("rejects malformed, invalid calendar, and future dates with 400 invalid_date", async () => {
      for (const badDate of ["not-a-date", "2026-02-30", "2026-13-01", "2099-01-01"]) {
        const res = await SELF.fetch(`https://example.com/daily/seed/${badDate}`);
        expect(res.status).toBe(400);
        const json = (await res.json()) as { error: string };
        expect(json.error).toBe("invalid_date");
      }
    });
  });

  describe("POST /leaderboards/submit", () => {
    it("requires authentication (401), enforces 256 KB limit (413), and rejects Zen/tampered replays", async () => {
      const sprint40 = decodeBase64(SPRINT_40L_B64);

      const unauth = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        body: sprint40,
      });
      expect(unauth.status).toBe(401);

      const alice = await createGuestUser("AliceLB", "198.51.100.121");

      const oversized = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/octet-stream",
        },
        body: new Uint8Array(MAX_RANKED_REPLAY_BYTES + 1),
      });
      expect(oversized.status).toBe(413);

      const zenRes = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/octet-stream",
        },
        body: decodeBase64(ZEN_UNRANKED_B64),
      });
      expect(zenRes.status).toBe(400);
      expect(((await zenRes.json()) as { error: string }).error).toBe("unranked_mode");

      // Tampered score with valid CRC
      const tampered = new Uint8Array(sprint40);
      new DataView(tampered.buffer).setInt32(24 + 14, 999999, true);
      new DataView(tampered.buffer).setUint32(12, computeFrameCrc32(tampered), true);
      const tamperRes = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/octet-stream",
        },
        body: tampered,
      });
      expect(tamperRes.status).toBe(400);
      expect(((await tamperRes.json()) as { error: string }).error).toBe(
        "replay_verification_failed"
      );
    });

    it("enforces Daily server seed and submission window, and rejects seed mismatch / expired window", async () => {
      const alice = await createGuestUser("AliceDaily", "198.51.100.122");
      const todayKey = getUtcDayKey();

      // Seed mismatch: set today's daily_challenges seed to something else
      await env.DB.prepare(
        `INSERT INTO daily_challenges (day_key, seed, ruleset, starts_at, ends_at)
         VALUES (?, 111111, 0, ?, ?)
         ON CONFLICT(day_key) DO UPDATE SET seed = 111111, starts_at = excluded.starts_at, ends_at = excluded.ends_at`
      )
        .bind(todayKey, Date.now() - 60_000, Date.now() + 60_000)
        .run();

      const mismatchRes = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/octet-stream",
        },
        body: decodeBase64(DAILY_RUN_B64),
      });
      expect(mismatchRes.status).toBe(400);
      expect(((await mismatchRes.json()) as { error: string }).error).toBe(
        "daily_seed_mismatch"
      );

      // Expired window: set ends_at in the past
      await env.DB.prepare(
        `UPDATE daily_challenges SET seed = 4279981525, ends_at = ? WHERE day_key = ?`
      )
        .bind(Date.now() - 1000, todayKey)
        .run();

      const expiredRes = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/octet-stream",
        },
        body: decodeBase64(DAILY_RUN_B64),
      });
      expect(expiredRes.status).toBe(400);
      expect(((await expiredRes.json()) as { error: string }).error).toBe("daily_expired");

      // Valid window & matching seed -> 201
      await env.DB.prepare(
        `UPDATE daily_challenges SET ends_at = ? WHERE day_key = ?`
      )
        .bind(Date.now() + 60_000, todayKey)
        .run();

      const okRes = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/octet-stream",
        },
        body: decodeBase64(DAILY_RUN_B64),
      });
      expect(okRes.status).toBe(201);
      const okJson = (await okRes.json()) as {
        accepted: boolean;
        replay_id: string;
        verified: { mode: number; sub_key: number; score: number };
      };
      expect(okJson.accepted).toBe(true);
      expect(okJson.verified.mode).toBe(4);
      expect(okJson.verified.sub_key).toBe(0);
      expect(okJson.verified.score).toBe(33475);

      const replayRow = await env.DB.prepare(
        `SELECT sub_key FROM replays WHERE id = ?`
      )
        .bind(okJson.replay_id)
        .first<{ sub_key: number }>();
      expect(replayRow?.sub_key).toBe(Number(todayKey.replaceAll("-", "")));
    });

    it("shares one body across sync and ranked copies, isolates players and survives pruning", async () => {
      const alice = await createGuestUser("AliceShare", "198.51.100.145");
      const bob = await createGuestUser("BobShare", "198.51.100.146");
      const base = decodeBase64(MARATHON_RICH_B64);
      const headers = { Authorization: `Bearer ${alice.access_token}` };
      const sync = async (revision: number, body: Uint8Array) => {
        const res = await SELF.fetch("https://example.com/sync/upload/replay-best-marathon", {
          method: "PUT", headers: { ...headers, "If-Match": String(revision) }, body,
        });
        expect(res.status).toBe(200);
      };
      const submit = async (token: string, body: Uint8Array) => {
        const res = await SELF.fetch("https://example.com/leaderboards/submit", {
          method: "POST", headers: { Authorization: `Bearer ${token}` }, body,
        });
        expect(res.status).toBe(201);
        return ((await res.json()) as { replay_id: string }).replay_id;
      };
      const sizes = async (user: string) => (await env.DB.prepare(
        "SELECT length(payload) AS bytes FROM object_chunks WHERE user_id = ? ORDER BY bytes"
      ).bind(user).all<{ bytes: number }>()).results.map(r => r.bytes);
      const check = async (url: string, expected: Uint8Array) => {
        const res = await SELF.fetch("https://example.com" + url, { headers });
        expect(res.status).toBe(200);
        expect(new Uint8Array(await res.arrayBuffer())).toEqual(expected);
      };
      await sync(0, base);
      const [size] = await sizes(alice.user.id);
      expect(size).toBeGreaterThan(256);
      const ranked = withSavedUnixMs(base, 1712345678901n);
      const replayId = await submit(alice.access_token, ranked);
      const otherId = await submit(bob.access_token, ranked);
      expect(await sizes(alice.user.id)).toEqual([6, size]);
      expect(await sizes(bob.user.id)).toEqual([size]);
      await check(`/replays/${replayId}`, ranked);
      await check("/sync/download/replay-best-marathon", base);

      // Evict the original revision, then delete another owner via the replay FK.
      const next = withSavedUnixMs(base, 1712345678902n);
      await sync(1, next);
      await sync(2, next);
      expect(await sizes(alice.user.id)).toEqual([6, 6, size]);
      await check(`/replays/${replayId}`, ranked);
      await check("/sync/download/replay-best-marathon", next);
      await env.DB.prepare("DELETE FROM replays WHERE id = ?").bind(replayId).run();
      expect(await sizes(alice.user.id)).toEqual([6, size]);
      await check("/sync/download/replay-best-marathon", next);
      await env.DB.prepare("DELETE FROM users WHERE id = ?").bind(alice.user.id).run();
      expect(await sizes(alice.user.id)).toEqual([]);
      await check(`/replays/${otherId}`, ranked);
    });

    it("upserts PB across 4 period buckets, deduplicates identical sha256, and keeps best score", async () => {
      const alice = await createGuestUser("AlicePB", "198.51.100.123");
      const lowRun = decodeBase64(MARATHON_20G_B64); // score = 41025
      const highRun = decodeBase64(MARATHON_RICH_B64); // score = 49435

      // 1. Submit 41025 -> PB in all 4 buckets (201)
      const r1 = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: lowRun,
      });
      expect(r1.status).toBe(201);
      const j1 = (await r1.json()) as {
        duplicate: boolean;
        replay_id: string;
        personal_best: Record<string, boolean>;
        ranks: { all_time: number; daily: number };
      };
      expect(j1.duplicate).toBe(false);
      const storedKey = await env.DB.prepare("SELECT r2_key FROM replays WHERE id = ?")
        .bind(j1.replay_id).first<string>("r2_key");
      expect(storedKey).toMatch(/^d1:r2:/);
      expect(j1.personal_best).toEqual({
        daily: true,
        weekly: true,
        seasonal: true,
        all_time: true,
      });
      expect(j1.ranks).toEqual({ all_time: 1, daily: 1 });

      // 2. Resubmit identical bytes -> 200 idempotent duplicate
      const dup = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: lowRun,
      });
      expect(dup.status).toBe(200);
      const dupJson = (await dup.json()) as typeof j1;
      expect(dupJson.duplicate).toBe(true);
      expect(dupJson.replay_id).toBe(j1.replay_id);

      // 3. Submit higher score 49435 -> updates all 4 buckets
      const r2 = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: highRun,
      });
      expect(r2.status).toBe(201);
      const j2 = (await r2.json()) as typeof j1;
      expect(j2.personal_best).toEqual({
        daily: true,
        weekly: true,
        seasonal: true,
        all_time: true,
      });

      // 4. Submit lower score 41025 with different timestamp -> NOT a PB; leaderboard keeps 49435
      const lowVariant = withSavedUnixMs(lowRun, BigInt(Date.now() + 9999));
      const r3 = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: lowVariant,
      });
      expect(r3.status).toBe(201);
      const j3 = (await r3.json()) as typeof j1;
      expect(j3.personal_best).toEqual({
        daily: false,
        weekly: false,
        seasonal: false,
        all_time: false,
      });

      const lbRes = await SELF.fetch(
        "https://example.com/leaderboards?mode=0&period=all_time",
        { headers: { Authorization: `Bearer ${alice.access_token}` } }
      );
      expect(lbRes.status).toBe(200);
      const lbJson = (await lbRes.json()) as {
        entries: Array<{ score: number; replay_id: string }>;
        my_best: { score: number; replay_id: string } | null;
      };
      expect(lbJson.entries).toHaveLength(1);
      expect(lbJson.entries[0]!.score).toBe(49435);
      expect(lbJson.entries[0]!.replay_id).toBe(j2.replay_id);
      expect(lbJson.my_best?.score).toBe(49435);
    });

    it("enforces 10/min/user submit rate limit (429) and 25 MB storage quota (413)", async () => {
      const alice = await createGuestUser("AliceRateQuota", "198.51.100.124");
      const base = decodeBase64(SPRINT_20L_B64);

      // Seed sync_manifests near 25 MB cap so a replay pushes over 26,214,400 bytes
      await env.DB.prepare(
        `INSERT INTO sync_manifests (user_id, slot_key, revision, sha256, size_bytes, r2_key, updated_at)
         VALUES (?, 'records', 1, 'deadbeef', ?, 'saves/mock', ?)`
      )
        .bind(alice.user.id, MAX_USER_STORAGE_BYTES - 100, Date.now())
        .run();

      const quotaRes = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: base,
      });
      expect(quotaRes.status).toBe(413);
      expect(((await quotaRes.json()) as { error: string }).error).toBe(
        "storage_quota_exceeded"
      );

      // Clear quota and rate limit window, then test 10/min/user rate limit
      await env.DB.prepare(`DELETE FROM sync_manifests WHERE user_id = ?`)
        .bind(alice.user.id)
        .run();
      resetIsolateRateLimitAndQuotaCache();

      for (let i = 0; i < 10; i++) {
        const res = await SELF.fetch("https://example.com/leaderboards/submit", {
          method: "POST",
          headers: { Authorization: `Bearer ${alice.access_token}` },
          body: withSavedUnixMs(base, BigInt(1_700_000_000_000 + i)),
        });
        expect(res.status).toBe(201);
      }

      const blocked = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: withSavedUnixMs(base, BigInt(1_700_000_000_999)),
      });
      expect(blocked.status).toBe(429);
      expect(blocked.headers.get("Retry-After")).toBeTruthy();
    });

    it("prunes excess unreferenced replays beyond 20 while preserving PB replays, and keeps blob writes atomic on D1 failure", async () => {
      const alice = await createGuestUser("AlicePrune", "198.51.100.125");
      const highRun = decodeBase64(MARATHON_RICH_B64); // PB = 49435 (submitted first!)
      const lowRun = decodeBase64(MARATHON_20G_B64); // 41025

      // Submit PB replay first
      const pbRes = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: highRun,
      });
      expect(pbRes.status).toBe(201);
      const pbJson = (await pbRes.json()) as { replay_id: string };

      // Submit 24 lower-score variants across 3 rate-limit-reset batches
      for (let i = 0; i < 24; i++) {
        if (i > 0 && i % 9 === 0) {
          resetIsolateRateLimitAndQuotaCache();
        }
        const res = await SELF.fetch("https://example.com/leaderboards/submit", {
          method: "POST",
          headers: { Authorization: `Bearer ${alice.access_token}` },
          body: withSavedUnixMs(lowRun, BigInt(1_700_001_000_000 + i)),
        });
        expect(res.status).toBe(201);
      }

      // PB replay + latest 20 = at most 21 rows (PB is preserved even though it's oldest!)
      const replayRows = await env.DB.prepare(
        `SELECT id, r2_key FROM replays WHERE user_id = ?`
      )
        .bind(alice.user.id)
        .all<{ id: string; r2_key: string }>();
      expect(replayRows.results.some((r) => r.id === pbJson.replay_id)).toBe(true);
      expect(replayRows.results.length).toBeLessThanOrEqual(21);
      expect(replayRows.results.length).toBeGreaterThanOrEqual(20);

      const storedKeys = async () => {
        const chunks = await env.DB.prepare(
          "SELECT DISTINCT object_key FROM object_chunks WHERE user_id = ?"
        ).bind(alice.user.id).all<{ object_key: string }>();
        return new Set(chunks.results.map(r => r.object_key));
      };
      const beforeKeys = await storedKeys();
      expect(beforeKeys).toEqual(new Set(replayRows.results.map(r => r.r2_key)));

      resetIsolateRateLimitAndQuotaCache();
      const failingDb = {
        prepare: env.DB.prepare.bind(env.DB),
        dump: env.DB.dump.bind(env.DB),
        exec: env.DB.exec.bind(env.DB),
        withSession: env.DB.withSession?.bind(env.DB),
        batch: async () => {
          throw new Error("simulated D1 batch failure");
        },
      } as unknown as D1Database;

      const failingEnv: Env = { ...env, DB: failingDb };
      const req = new Request("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${alice.access_token}`,
          "Content-Type": "application/octet-stream",
        },
        body: withSavedUnixMs(lowRun, BigInt(1_700_009_999_999)),
      });
      const externalReq = req.clone();
      await expect(
        handleLeaderboardRoute(req, failingEnv, new URL(req.url))
      ).rejects.toThrow("simulated D1 batch failure");
      expect(await storedKeys()).toEqual(beforeKeys);

      await expect(
        handleLeaderboardRoute(externalReq, { ...failingEnv, SAVE_STORAGE: "r2" }, new URL(req.url))
      ).rejects.toThrow("simulated D1 batch failure");
      const external = await env.SAVES_BUCKET!.list({ prefix: `replays/${alice.user.id}/` });
      expect(external.objects).toHaveLength(0);
    });
  });

  describe("GET /leaderboards, ETag/Cache isolation, Friends fallback, & GET /replays/:id", () => {
    it("ranks Sprint by duration_ms ASC, Marathon by score DESC, paginates, and isolates public cache from my_best/ETag", async () => {
      const alice = await createGuestUser("AliceRank", "198.51.100.126");
      const bob = await createGuestUser("BobRank", "198.51.100.127");

      // Marathon: Alice gets 49435, Bob gets 41025
      await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: decodeBase64(MARATHON_RICH_B64),
      });
      await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${bob.access_token}` },
        body: decodeBase64(MARATHON_20G_B64),
      });

      // Sprint 40L: Alice finishes in 12200 ms
      const sprintSubmit = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: decodeBase64(SPRINT_40L_B64),
      });
      const sprintJson = (await sprintSubmit.json()) as {
        replay_id: string;
        replay_sha256: string;
      };

      // Unauthenticated GET /leaderboards -> Cache-Control: public, max-age=15
      const anonRes = await SELF.fetch(
        "https://example.com/leaderboards?scope=global&mode=0&period=all_time&limit=1&offset=0"
      );
      expect(anonRes.status).toBe(200);
      expect(anonRes.headers.get("Cache-Control")).toBe("public, max-age=15");
      const anonJson = (await anonRes.json()) as {
        total_count: number;
        entries: Array<{ rank: number; user_id: string; player_name: string; score: number }>;
        my_best: { score: number } | null;
        my_rank: number | null;
      };
      expect(anonJson.total_count).toBe(2);
      expect(anonJson.entries).toHaveLength(1);
      expect(anonJson.entries[0]!.user_id).toBe(alice.user.id);
      expect(anonJson.entries[0]!.score).toBe(49435);
      expect(anonJson.my_best).toBeNull();
      expect(anonJson.my_rank).toBeNull();

      // Authenticated Alice & Bob hit same public cache page but get their OWN my_best/my_rank & ETag!
      const aliceRes = await SELF.fetch(
        "https://example.com/leaderboards?scope=global&mode=0&period=all_time&limit=1&offset=0",
        { headers: { Authorization: `Bearer ${alice.access_token}` } }
      );
      expect(aliceRes.status).toBe(200);
      expect(aliceRes.headers.get("Cache-Control")).toBe("private, no-store");
      expect(aliceRes.headers.get("Vary")).toBe("Authorization");
      const aliceEtag = aliceRes.headers.get("ETag")!;
      const aliceJson = (await aliceRes.json()) as typeof anonJson;
      expect(aliceJson.my_rank).toBe(1);
      expect(aliceJson.my_best?.score).toBe(49435);

      const bobRes = await SELF.fetch(
        "https://example.com/leaderboards?scope=global&mode=0&period=all_time&limit=1&offset=0",
        { headers: { Authorization: `Bearer ${bob.access_token}` } }
      );
      expect(bobRes.status).toBe(200);
      const bobEtag = bobRes.headers.get("ETag")!;
      const bobJson = (await bobRes.json()) as typeof anonJson;
      expect(bobJson.my_rank).toBe(2);
      expect(bobJson.my_best?.score).toBe(41025);
      expect(bobEtag).not.toBe(aliceEtag);

      // Cross-user ETag isolation: Alice's ETag must NOT yield 304 for Bob
      const bobWithAliceEtag = await SELF.fetch(
        "https://example.com/leaderboards?scope=global&mode=0&period=all_time&limit=1&offset=0",
        {
          headers: {
            Authorization: `Bearer ${bob.access_token}`,
            "If-None-Match": aliceEtag,
          },
        }
      );
      expect(bobWithAliceEtag.status).toBe(200);

      // Same-user ETag -> 304 Not Modified
      const aliceNotModified = await SELF.fetch(
        "https://example.com/leaderboards?scope=global&mode=0&period=all_time&limit=1&offset=0",
        {
          headers: {
            Authorization: `Bearer ${alice.access_token}`,
            "If-None-Match": aliceEtag,
          },
        }
      );
      expect(aliceNotModified.status).toBe(304);

      // Sprint 40L query
      const sprintLb = await SELF.fetch(
        "https://example.com/leaderboards?mode=1&sub_key=40&period=all_time"
      );
      expect(sprintLb.status).toBe(200);
      const sprintLbJson = (await sprintLb.json()) as {
        entries: Array<{ duration_ms: number; score: number }>;
      };
      expect(sprintLbJson.entries[0]!.duration_ms).toBe(12200);
      expect(sprintLbJson.entries[0]!.score).toBe(18744);

      // GET /replays/:id + 304 ETag
      const replayRes = await SELF.fetch(
        `https://example.com/replays/${sprintJson.replay_id}`
      );
      expect(replayRes.status).toBe(200);
      expect(replayRes.headers.get("X-Replay-Sha256")).toBe(sprintJson.replay_sha256);
      expect(replayRes.headers.get("X-Replay-Id")).toBe(sprintJson.replay_id);
      const downloaded = new Uint8Array(await replayRes.arrayBuffer());
      expect(downloaded).toEqual(decodeBase64(SPRINT_40L_B64));

      const replay304 = await SELF.fetch(
        `https://example.com/replays/${sprintJson.replay_id}`,
        { headers: { "If-None-Match": `"${sprintJson.replay_sha256}"` } }
      );
      expect(replay304.status).toBe(304);

      // Explicit deletion removes scores before the guest archive trigger runs.
      const delRes = await SELF.fetch("https://example.com/auth/account", {
        method: "DELETE",
        headers: { Authorization: `Bearer ${alice.access_token}` },
      });
      expect(delRes.status).toBe(200);

      // Old anon/Bob ETag is invalidated after DELETE /auth/account
      const afterDel = await SELF.fetch(
        "https://example.com/leaderboards?scope=global&mode=0&period=all_time&limit=1&offset=0",
        {
          headers: {
            Authorization: `Bearer ${bob.access_token}`,
            "If-None-Match": bobEtag,
          },
        }
      );
      expect(afterDel.status).toBe(200);
      const afterDelJson = (await afterDel.json()) as typeof anonJson;
      expect(afterDelJson.total_count).toBe(1);
      expect(afterDelJson.my_rank).toBe(1);
      expect(afterDelJson.entries[0]!.user_id).toBe(bob.user.id);
      expect(await env.DB.prepare("SELECT count(*) FROM retired_scores").first("count(*)")).toBe(0);

      // Inactivity archives only the remaining guest's verified ranking.
      await maintainAccounts({ DB: env.DB, ENVIRONMENT: "test", SAVE_STORAGE: "d1" }, Date.now() + GUEST_LIFETIME + 1000);
      const expired = await SELF.fetch("https://example.com/leaderboards?scope=global&mode=0&period=all_time&limit=1&offset=0");
      const archived = await expired.json<typeof anonJson>();
      expect(archived.total_count).toBe(1);
      expect(archived.entries[0]).toMatchObject({
        user_id: "", handle: "", replay_id: "", replay_sha256: "",
        player_name: afterDelJson.entries[0]!.player_name,
      });

      const deletedReplay = await SELF.fetch(
        `https://example.com/replays/${sprintJson.replay_id}`
      );
      expect(deletedReplay.status).toBe(404);
    });

    it("supports scope=friends (401 unauth, graceful fallback when friendships absent, and friend filtering when present)", async () => {
      const unauth = await SELF.fetch("https://example.com/leaderboards?scope=friends");
      expect(unauth.status).toBe(401);

      const alice = await createGuestUser("AliceFriends", "198.51.100.128");
      const bob = await createGuestUser("BobFriends", "198.51.100.129");
      const carol = await createGuestUser("CarolStranger", "198.51.100.130");

      await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: decodeBase64(MARATHON_20G_B64),
      });
      await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${bob.access_token}` },
        body: decodeBase64(MARATHON_RICH_B64),
      });
      await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${carol.access_token}` },
        body: decodeBase64(MARATHON_RICH_B64),
      });

      // Before Phase 5 friendships table exists: falls back to [auth.userId]
      const fallbackRes = await SELF.fetch(
        "https://example.com/leaderboards?scope=friends&mode=0",
        { headers: { Authorization: `Bearer ${alice.access_token}` } }
      );
      expect(fallbackRes.status).toBe(200);
      expect(fallbackRes.headers.get("Cache-Control")).toBe("private, no-store");
      expect(fallbackRes.headers.get("Vary")).toBe("Authorization");
      const fallbackJson = (await fallbackRes.json()) as {
        total_count: number;
        entries: Array<{ user_id: string }>;
        my_rank: number | null;
      };
      expect(fallbackJson.total_count).toBe(1);
      expect(fallbackJson.entries.map((e) => e.user_id)).toEqual([alice.user.id]);
      expect(fallbackJson.my_rank).toBe(1);

      // When friendships table exists: includes accepted friends only
      const [ab1, ab2] = alice.user.id < bob.user.id
        ? [alice.user.id, bob.user.id]
        : [bob.user.id, alice.user.id];
      const [ac1, ac2] = alice.user.id < carol.user.id
        ? [alice.user.id, carol.user.id]
        : [carol.user.id, alice.user.id];
      const nowTs = Date.now();
      await env.DB.prepare(
        `INSERT INTO friendships (user_id, friend_id, status, requester_id, created_at, updated_at)
         VALUES (?, ?, 'accepted', ?, ?, ?), (?, ?, 'pending', ?, ?, ?)`
      )
        .bind(ab1, ab2, alice.user.id, nowTs, nowTs, ac1, ac2, alice.user.id, nowTs, nowTs)
        .run();

      const friendsRes = await SELF.fetch(
        "https://example.com/leaderboards?scope=friends&mode=0",
        { headers: { Authorization: `Bearer ${alice.access_token}` } }
      );
      expect(friendsRes.status).toBe(200);
      const friendsJson = (await friendsRes.json()) as typeof fallbackJson;
      expect(friendsJson.total_count).toBe(2);
      expect(friendsJson.entries.map((e) => e.user_id)).toEqual([
        bob.user.id,
        alice.user.id,
      ]);
      expect(friendsJson.my_rank).toBe(2);
    });

    it("supports period_key filtering and sheds /leaderboards*, /replays*, /daily* on >= 80% quota (503 quota_shed)", async () => {
      const alice = await createGuestUser("AliceShed", "198.51.100.131");
      const activeWeek = getActivePeriodKey("weekly");

      const weekRes = await SELF.fetch(
        `https://example.com/leaderboards?mode=0&period=weekly&period_key=${activeWeek}`
      );
      expect(weekRes.status).toBe(200);

      const badPeriod = await SELF.fetch(
        "https://example.com/leaderboards?mode=0&period=weekly&period_key=bad-week"
      );
      expect(badPeriod.status).toBe(400);

      const dayKey = getUtcDayKey();
      await flushQuotaMetrics(env);
      await env.DB.prepare(
        `INSERT INTO quota_metrics (day_key, worker_requests) VALUES (?, 85000)
         ON CONFLICT(day_key) DO UPDATE SET worker_requests = 85000`
      )
        .bind(dayKey)
        .run();
      resetIsolateRateLimitAndQuotaCache();

      for (const path of [
        "/leaderboards?mode=0",
        "/daily/today",
        "/daily/seed/2026-01-15",
        "/replays/11111111-1111-4111-8111-111111111111",
      ]) {
        const res = await SELF.fetch(`https://example.com${path}`);
        expect(res.status).toBe(503);
        const body = (await res.json()) as { error: string; retryAfterSec: number };
        expect(body.error).toBe("quota_shed");
        expect(body.retryAfterSec).toBeGreaterThanOrEqual(60);
      }

      const submitShed = await SELF.fetch("https://example.com/leaderboards/submit", {
        method: "POST",
        headers: { Authorization: `Bearer ${alice.access_token}` },
        body: decodeBase64(SPRINT_20L_B64),
      });
      expect(submitShed.status).toBe(503);
    });
  });
});
