import { authenticateRequest, readJsonBody } from "../auth/routes";
import { invalidateLeaderboardCache } from "../leaderboards/routes";
import { checkSlidingRateLimit, recordQuotaUsage } from "../rateLimit";
import { Env, HttpError } from "../types";

const MAX_ACCEPTED_FRIENDS = 200;
const MAX_PENDING_OUTGOING = 50;
const HANDLE_RE = /^[A-Za-z0-9_-]{2,32}$/;
const USER_ID_RE = /^[A-Za-z0-9-]{8,64}$/;

function socialJson(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Cache-Control": "no-store",
      "X-Content-Type-Options": "nosniff",
    },
  });
}

function enforceRateLimit(key: string, limit: number, windowMs: number): void {
  const res = checkSlidingRateLimit(key, limit, windowMs);
  if (!res.allowed) {
    throw new HttpError(
      429,
      "rate_limited",
      "Too many social requests; please try again later",
      { "Retry-After": String(res.retryAfterSec) }
    );
  }
}

function canonicalPair(a: string, b: string): [string, string] {
  return a < b ? [a, b] : [b, a];
}

function normalizeHandle(raw: unknown): string {
  if (typeof raw !== "string") {
    throw new HttpError(400, "invalid_handle", "Handle is required");
  }
  const trimmed = raw.trim().replace(/^@+/, "");
  if (!HANDLE_RE.test(trimmed)) {
    throw new HttpError(400, "invalid_handle", "Invalid handle format");
  }
  return trimmed.toLowerCase();
}

function requireUserId(raw: unknown): string {
  if (typeof raw !== "string" || !USER_ID_RE.test(raw)) {
    throw new HttpError(400, "invalid_user_id", "Invalid user ID");
  }
  return raw;
}

export async function handleSocialRoute(
  request: Request,
  env: Env,
  url: URL
): Promise<Response | null> {
  const path = url.pathname;
  const method = request.method.toUpperCase();

  // GET /friends — Full list of accepted friends, pending requests, and blocks
  if (path === "/friends" && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:list:${auth.userId}`, 60, 60_000);

    const rows = await env.DB.prepare(
      `SELECT f.user_id, f.friend_id, f.status, f.requester_id, f.updated_at,
              u.id AS peer_id, u.handle AS peer_handle, u.display_name AS peer_display_name
       FROM friendships f
       JOIN users u
         ON u.id = CASE WHEN f.user_id = ? THEN f.friend_id ELSE f.user_id END
       WHERE f.user_id = ? OR f.friend_id = ?
       ORDER BY f.updated_at DESC
       LIMIT 300`
    )
      .bind(auth.userId, auth.userId, auth.userId)
      .all<{
        status: string;
        requester_id: string;
        updated_at: number;
        peer_id: string;
        peer_handle: string;
        peer_display_name: string;
      }>();
    recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });

    const friends = [];
    const incoming = [];
    const outgoing = [];
    const blocked = [];

    for (const r of rows.results) {
      const dto = {
        user_id: r.peer_id,
        handle: r.peer_handle,
        display_name: r.peer_display_name,
        updated_at: Number(r.updated_at),
      };
      if (r.status === "accepted") {
        friends.push(dto);
      } else if (r.status === "pending") {
        if (r.requester_id === auth.userId) {
          outgoing.push(dto);
        } else {
          incoming.push(dto);
        }
      } else if (r.status === "blocked" && r.requester_id === auth.userId) {
        blocked.push(dto);
      }
    }

    return socialJson({
      friends,
      incoming_requests: incoming,
      outgoing_requests: outgoing,
      blocked,
    });
  }

  // GET /friends/search?q=<prefix>
  if (path === "/friends/search" && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:search:${auth.userId}`, 30, 60_000);

    const rawQ = (url.searchParams.get("q") ?? "").trim().replace(/^@+/, "").toLowerCase();
    if (rawQ.length < 2 || rawQ.length > 32 || !/^[a-z0-9_-]+$/.test(rawQ)) {
      throw new HttpError(400, "invalid_query", "Search query must be 2–32 handle characters");
    }
    const likePattern = `${rawQ}%`;
    const rows = await env.DB.prepare(
      `SELECT u.id AS user_id, u.handle, u.display_name
       FROM users u
       WHERE lower(u.handle) LIKE ?
         AND u.id != ?
         AND (u.privacy_flags & 1) = 0
         AND NOT EXISTS (
           SELECT 1 FROM friendships f
           WHERE f.status = 'blocked'
             AND ((f.user_id = ? AND f.friend_id = u.id) OR (f.user_id = u.id AND f.friend_id = ?))
         )
       ORDER BY lower(u.handle) ASC
       LIMIT 10`
    )
      .bind(likePattern, auth.userId, auth.userId, auth.userId)
      .all<{ user_id: string; handle: string; display_name: string }>();
    recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });
    return socialJson({ results: rows.results });
  }

  // POST /friends/request — Send friend request by handle (auto-accepts reciprocal pending)
  if (path === "/friends/request" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:req:${auth.userId}`, 20, 60_000);
    const body = await readJsonBody(request, 2048);
    const targetHandle = normalizeHandle(body.handle);

    const target = await env.DB.prepare(
      `SELECT id, handle, display_name, privacy_flags
       FROM users WHERE lower(handle) = ?`
    )
      .bind(targetHandle)
      .first<{ id: string; handle: string; display_name: string; privacy_flags: number }>();
    recordQuotaUsage({ d1_reads_est: 1 });
    if (!target) {
      throw new HttpError(404, "user_not_found", "No player found with that handle");
    }
    if (target.id === auth.userId) {
      throw new HttpError(400, "cannot_friend_self", "You cannot add yourself");
    }

    const [uA, uB] = canonicalPair(auth.userId, target.id);
    const existing = await env.DB.prepare(
      `SELECT status, requester_id FROM friendships WHERE user_id = ? AND friend_id = ?`
    )
      .bind(uA, uB)
      .first<{ status: string; requester_id: string }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    const nowMs = Date.now();
    if (existing) {
      if (existing.status === "blocked") {
        throw new HttpError(403, "blocked", "Cannot send a friend request to this user");
      }
      if (existing.status === "accepted") {
        return socialJson({ status: "accepted", user_id: target.id, handle: target.handle });
      }
      if (existing.requester_id === auth.userId) {
        return socialJson({ status: "pending", user_id: target.id, handle: target.handle });
      }
      // Reciprocal request -> auto-accept!
      await env.DB.prepare(
        `UPDATE friendships SET status = 'accepted', updated_at = ? WHERE user_id = ? AND friend_id = ?`
      )
        .bind(nowMs, uA, uB)
        .run();
      recordQuotaUsage({ d1_writes_est: 1 });
      invalidateLeaderboardCache();
      return socialJson({ status: "accepted", user_id: target.id, handle: target.handle });
    }

    // Free-tier row caps per user
    const counts = await env.DB.prepare(
      `SELECT
         SUM(CASE WHEN status = 'accepted' THEN 1 ELSE 0 END) AS accepted_cnt,
         SUM(CASE WHEN status = 'pending' AND requester_id = ? THEN 1 ELSE 0 END) AS pending_out
       FROM friendships
       WHERE user_id = ? OR friend_id = ?`
    )
      .bind(auth.userId, auth.userId, auth.userId)
      .first<{ accepted_cnt: number | null; pending_out: number | null }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (Number(counts?.accepted_cnt ?? 0) >= MAX_ACCEPTED_FRIENDS) {
      throw new HttpError(409, "friends_limit_reached", "Maximum friend limit reached (200)");
    }
    if (Number(counts?.pending_out ?? 0) >= MAX_PENDING_OUTGOING) {
      throw new HttpError(409, "pending_limit_reached", "Too many pending outgoing requests (50)");
    }

    await env.DB.prepare(
      `INSERT INTO friendships (user_id, friend_id, status, requester_id, created_at, updated_at)
       VALUES (?, ?, 'pending', ?, ?, ?)`
    )
      .bind(uA, uB, auth.userId, nowMs, nowMs)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });
    return socialJson({ status: "pending", user_id: target.id, handle: target.handle }, 201);
  }

  // POST /friends/accept
  if (path === "/friends/accept" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:mut:${auth.userId}`, 30, 60_000);
    const body = await readJsonBody(request, 2048);
    const otherId = requireUserId(body.user_id);
    if (otherId === auth.userId) {
      throw new HttpError(400, "invalid_user_id", "Invalid user ID");
    }
    const [uA, uB] = canonicalPair(auth.userId, otherId);
    const res = await env.DB.prepare(
      `UPDATE friendships
       SET status = 'accepted', updated_at = ?
       WHERE user_id = ? AND friend_id = ? AND status = 'pending' AND requester_id != ?`
    )
      .bind(Date.now(), uA, uB, auth.userId)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });
    if ((res.meta?.changes ?? 0) === 0) {
      throw new HttpError(404, "request_not_found", "No incoming friend request found");
    }
    invalidateLeaderboardCache();
    return socialJson({ ok: true, status: "accepted", user_id: otherId });
  }

  // POST /friends/reject
  if (path === "/friends/reject" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:mut:${auth.userId}`, 30, 60_000);
    const body = await readJsonBody(request, 2048);
    const otherId = requireUserId(body.user_id);
    const [uA, uB] = canonicalPair(auth.userId, otherId);
    await env.DB.prepare(
      `DELETE FROM friendships WHERE user_id = ? AND friend_id = ? AND status = 'pending'`
    )
      .bind(uA, uB)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });
    return socialJson({ ok: true });
  }

  // POST /friends/block
  if (path === "/friends/block" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:mut:${auth.userId}`, 30, 60_000);
    const body = await readJsonBody(request, 2048);
    const otherId = requireUserId(body.user_id);
    if (otherId === auth.userId) {
      throw new HttpError(400, "cannot_block_self", "You cannot block yourself");
    }
    const targetExists = await env.DB.prepare(`SELECT id FROM users WHERE id = ?`)
      .bind(otherId)
      .first<{ id: string }>();
    recordQuotaUsage({ d1_reads_est: 1 });
    if (!targetExists) {
      throw new HttpError(404, "user_not_found", "User not found");
    }
    const [uA, uB] = canonicalPair(auth.userId, otherId);
    const nowMs = Date.now();
    await env.DB.prepare(
      `INSERT INTO friendships (user_id, friend_id, status, requester_id, created_at, updated_at)
       VALUES (?, ?, 'blocked', ?, ?, ?)
       ON CONFLICT(user_id, friend_id)
       DO UPDATE SET status = 'blocked', requester_id = excluded.requester_id, updated_at = excluded.updated_at`
    )
      .bind(uA, uB, auth.userId, nowMs, nowMs)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });
    invalidateLeaderboardCache();
    return socialJson({ ok: true, status: "blocked", user_id: otherId });
  }

  // DELETE /friends/block/:userId
  const unblockMatch = path.match(/^\/friends\/block\/([A-Za-z0-9-]{8,64})$/);
  if (unblockMatch && method === "DELETE") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:mut:${auth.userId}`, 30, 60_000);
    const otherId = unblockMatch[1]!;
    const [uA, uB] = canonicalPair(auth.userId, otherId);
    await env.DB.prepare(
      `DELETE FROM friendships
       WHERE user_id = ? AND friend_id = ? AND status = 'blocked' AND requester_id = ?`
    )
      .bind(uA, uB, auth.userId)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });
    return socialJson({ ok: true });
  }

  // DELETE /friends/:userId — Remove accepted friend
  const removeMatch = path.match(/^\/friends\/([A-Za-z0-9-]{8,64})$/);
  if (removeMatch && method === "DELETE") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`social:mut:${auth.userId}`, 30, 60_000);
    const otherId = removeMatch[1]!;
    const [uA, uB] = canonicalPair(auth.userId, otherId);
    await env.DB.prepare(
      `DELETE FROM friendships WHERE user_id = ? AND friend_id = ? AND status = 'accepted'`
    )
      .bind(uA, uB)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });
    invalidateLeaderboardCache();
    return socialJson({ ok: true });
  }

  return null;
}
