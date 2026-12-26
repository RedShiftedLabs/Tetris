import { applyD1Migrations, env, SELF } from "cloudflare:test";
import { beforeAll, beforeEach, describe, expect, it } from "vitest";
import { resetIsolateRateLimitAndQuotaCache } from "../src/rateLimit";

interface D1MigrationLike {
  name: string;
  queries: string[];
}

async function createGuest(name: string): Promise<{ token: string; userId: string; handle: string }> {
  const res = await SELF.fetch("https://tetris.test/auth/guest", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ device_name: name }),
  });
  expect(res.status).toBe(201);
  const json = (await res.json()) as {
    access_token: string;
    user: { id: string; handle: string };
  };
  return { token: json.access_token, userId: json.user.id, handle: json.user.handle };
}

describe("Phase 5 Social / Friends, Security Headers & Quota Monitoring", () => {
  beforeAll(async () => {
    const migrations = (env as unknown as { TEST_MIGRATIONS: D1MigrationLike[] }).TEST_MIGRATIONS;
    await applyD1Migrations(env.DB, migrations);
  });

  beforeEach(() => {
    resetIsolateRateLimitAndQuotaCache();
  });

  it("handles full friend lifecycle, reciprocal auto-accept, search privacy, and account-delete cascade", async () => {
    const a = await createGuest("soc-a");
    const b = await createGuest("soc-b");
    const c = await createGuest("soc-c");

    // Unauth rejected
    const unauth = await SELF.fetch("https://tetris.test/friends");
    expect(unauth.status).toBe(401);
    expect(unauth.headers.get("content-security-policy")).toBe("default-src 'none'; frame-ancestors 'none'");
    expect(unauth.headers.get("x-content-type-options")).toBe("nosniff");
    expect(unauth.headers.get("x-frame-options")).toBe("DENY");

    // Self-friend & bad handles / SQLi rejected
    const selfReq = await SELF.fetch("https://tetris.test/friends/request", {
      method: "POST",
      headers: { Authorization: `Bearer ${a.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ handle: a.handle }),
    });
    expect(selfReq.status).toBe(400);

    const sqliReq = await SELF.fetch("https://tetris.test/friends/search?q=' OR 1=1--", {
      headers: { Authorization: `Bearer ${a.token}` },
    });
    expect(sqliReq.status).toBe(400);

    // Hide C via privacy_flags bit 0 -> excluded from search
    await env.DB.prepare(`UPDATE users SET privacy_flags = 1 WHERE id = ?`).bind(c.userId).run();
    const searchRes = await SELF.fetch(
      `https://tetris.test/friends/search?q=${encodeURIComponent(b.handle.slice(0, 8))}`,
      { headers: { Authorization: `Bearer ${a.token}` } }
    );
    expect(searchRes.status).toBe(200);
    const searchJson = (await searchRes.json()) as { results: Array<{ user_id: string }> };
    expect(searchJson.results.some((u) => u.user_id === b.userId)).toBe(true);
    const searchHidden = await SELF.fetch(
      `https://tetris.test/friends/search?q=${encodeURIComponent(c.handle)}`,
      { headers: { Authorization: `Bearer ${a.token}` } }
    );
    const hiddenJson = (await searchHidden.json()) as { results: Array<{ user_id: string }> };
    expect(hiddenJson.results.length).toBe(0);

    // A requests B
    const reqRes = await SELF.fetch("https://tetris.test/friends/request", {
      method: "POST",
      headers: { Authorization: `Bearer ${a.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ handle: `@${b.handle}` }),
    });
    expect(reqRes.status).toBe(201);

    // B sees incoming request; A sees outgoing
    const listB = (await (
      await SELF.fetch("https://tetris.test/friends", { headers: { Authorization: `Bearer ${b.token}` } })
    ).json()) as { incoming_requests: Array<{ user_id: string }>; friends: Array<{ user_id: string }> };
    expect(listB.incoming_requests.some((r) => r.user_id === a.userId)).toBe(true);

    // A cannot self-accept its own outgoing request
    const badAccept = await SELF.fetch("https://tetris.test/friends/accept", {
      method: "POST",
      headers: { Authorization: `Bearer ${a.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ user_id: b.userId }),
    });
    expect(badAccept.status).toBe(404);

    // B accepts A
    const accRes = await SELF.fetch("https://tetris.test/friends/accept", {
      method: "POST",
      headers: { Authorization: `Bearer ${b.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ user_id: a.userId }),
    });
    expect(accRes.status).toBe(200);

    // Verify accepted friends on both sides
    const listA = (await (
      await SELF.fetch("https://tetris.test/friends", { headers: { Authorization: `Bearer ${a.token}` } })
    ).json()) as { friends: Array<{ user_id: string }> };
    expect(listA.friends.some((f) => f.user_id === b.userId)).toBe(true);

    // C sends request to A, A sends request to C -> reciprocal auto-accept!
    await SELF.fetch("https://tetris.test/friends/request", {
      method: "POST",
      headers: { Authorization: `Bearer ${c.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ handle: a.handle }),
    });
    const recipRes = await SELF.fetch("https://tetris.test/friends/request", {
      method: "POST",
      headers: { Authorization: `Bearer ${a.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ handle: c.handle }),
    });
    expect(recipRes.status).toBe(200);
    expect(((await recipRes.json()) as { status: string }).status).toBe("accepted");

    // A blocks C -> removes friendship, prevents C from unblocking, prevents C requesting A
    const blockRes = await SELF.fetch("https://tetris.test/friends/block", {
      method: "POST",
      headers: { Authorization: `Bearer ${a.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ user_id: c.userId }),
    });
    expect(blockRes.status).toBe(200);

    // C tries to unblock A's block -> no-op, still blocked!
    await SELF.fetch(`https://tetris.test/friends/block/${a.userId}`, {
      method: "DELETE",
      headers: { Authorization: `Bearer ${c.token}` },
    });
    const blockedReq = await SELF.fetch("https://tetris.test/friends/request", {
      method: "POST",
      headers: { Authorization: `Bearer ${c.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ handle: a.handle }),
    });
    expect(blockedReq.status).toBe(403);

    // A removes friend B
    const rmRes = await SELF.fetch(`https://tetris.test/friends/${b.userId}`, {
      method: "DELETE",
      headers: { Authorization: `Bearer ${a.token}` },
    });
    expect(rmRes.status).toBe(200);
    const listAAfter = (await (
      await SELF.fetch("https://tetris.test/friends", { headers: { Authorization: `Bearer ${a.token}` } })
    ).json()) as { friends: Array<{ user_id: string }> };
    expect(listAAfter.friends.length).toBe(0);

    // Account deletion cascades friendships
    const delA = await SELF.fetch("https://tetris.test/auth/account", {
      method: "DELETE",
      headers: { Authorization: `Bearer ${a.token}` },
    });
    expect(delA.status).toBe(200);
    const leftRows = await env.DB.prepare(
      `SELECT COUNT(*) AS cnt FROM friendships WHERE user_id = ? OR friend_id = ?`
    )
      .bind(a.userId, a.userId)
      .first<{ cnt: number }>();
    expect(Number(leftRows?.cnt)).toBe(0);
  });

  it("integrates accepted friends into GET /leaderboards?scope=friends", async () => {
    const a = await createGuest("flb-a");
    const b = await createGuest("flb-b");

    // Seed verified replay + leaderboard entry directly for B in all_time Sprint 40L
    const now = Date.now();
    await env.DB.batch([
      env.DB.prepare(
        `INSERT INTO replays (id, user_id, mode, sub_key, seed, score, lines, duration_ms, sha256, size_bytes, r2_key, game_version, verified, created_at)
         VALUES ('rep-flb-b-1', ?, 1, 40, 12345, 18000, 40, 45000, 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa', 512, 'replays/b/1.tsav', 1, 1, ?)`
      ).bind(b.userId, now),
      env.DB.prepare(
        `INSERT INTO leaderboard_entries (id, user_id, player_name, mode, sub_key, start_level, difficulty, ruleset, game_version, period_type, period_key, score, lines, level, duration_ms, replay_id, replay_sha256, verified, created_at)
         VALUES ('le-flb-b-1', ?, 'FRIEND', 1, 40, 1, 0, 0, 1, 'all_time', 'all', 18000, 40, 5, 45000, 'rep-flb-b-1', 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa', 1, ?)`
      ).bind(b.userId, now),
    ]);

    // Before friending, A does NOT see B
    const before = (await (
      await SELF.fetch("https://tetris.test/leaderboards?scope=friends&period=all_time&mode=1&sub_key=40", {
        headers: { Authorization: `Bearer ${a.token}` },
      })
    ).json()) as { total_count: number };
    expect(before.total_count).toBe(0);

    // Friend A <-> B
    await SELF.fetch("https://tetris.test/friends/request", {
      method: "POST",
      headers: { Authorization: `Bearer ${a.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ handle: b.handle }),
    });
    await SELF.fetch("https://tetris.test/friends/accept", {
      method: "POST",
      headers: { Authorization: `Bearer ${b.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ user_id: a.userId }),
    });

    const after = (await (
      await SELF.fetch("https://tetris.test/leaderboards?scope=friends&period=all_time&mode=1&sub_key=40", {
        headers: { Authorization: `Bearer ${a.token}` },
      })
    ).json()) as { total_count: number; entries: Array<{ user_id: string }> };
    expect(after.total_count).toBe(1);
    expect(after.entries[0]!.user_id).toBe(b.userId);
  });

  it("exposes /ops/quota snapshot and sheds /friends at >= 80% daily quota", async () => {
    const quotaRes = await SELF.fetch("https://tetris.test/ops/quota");
    expect(quotaRes.status).toBe(200);
    const q = (await quotaRes.json()) as {
      day_key: string;
      caps: { worker_requests: number };
      shedding_active: boolean;
    };
    expect(q.caps.worker_requests).toBe(100_000);
    expect(q.shedding_active).toBe(false);

    const a = await createGuest("q-social");
    const today = new Date().toISOString().slice(0, 10);
    await env.DB.prepare(
      `INSERT OR REPLACE INTO quota_metrics (day_key, worker_requests, d1_reads_est, d1_writes_est, r2_class_a, r2_class_b, do_requests_est)
       VALUES (?, 90000, 0, 0, 0, 0, 0)`
    )
      .bind(today)
      .run();
    resetIsolateRateLimitAndQuotaCache();

    const shed = await SELF.fetch("https://tetris.test/friends", {
      headers: { Authorization: `Bearer ${a.token}` },
    });
    expect(shed.status).toBe(503);
    expect(shed.headers.get("retry-after")).toBeTruthy();
  });
});
