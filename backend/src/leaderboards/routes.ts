import { authenticateRequest } from "../auth/routes";
import { sha256Hex } from "../crypto";
import { checkSlidingRateLimit, getClientIp, recordQuotaUsage } from "../rateLimit";
import { MAX_USER_STORAGE_BYTES } from "../sync/routes";
import { AuthContext, Env, HttpError } from "../types";
import {
  MAX_RANKED_REPLAY_BYTES,
  RankedGameMode,
  verifyReplay,
} from "./replayVerifier";

export type LeaderboardScope = "global" | "friends";
export type LeaderboardPeriod = "daily" | "weekly" | "seasonal" | "all_time";

const PUBLIC_CACHE_TTL_MS = 15_000;
const MAX_PUBLIC_CACHE_ENTRIES = 256;
const REPLAY_ID_RE = /^[A-Za-z0-9-]{8,64}$/;
const DAY_KEY_RE = /^(\d{4})-(\d{2})-(\d{2})$/;
const WEEK_KEY_RE = /^(\d{4})-W(0[1-9]|[1-4]\d|5[0-3])$/;
const SEASON_KEY_RE = /^(\d{4})-Q[1-4]$/;

export interface LeaderboardEntryDto {
  rank: number;
  entry_id: string;
  user_id: string;
  handle: string;
  display_name: string;
  player_name: string;
  score: number;
  lines: number;
  level: number;
  start_level: number;
  duration_ms: number;
  replay_id: string;
  replay_sha256: string;
  created_at: number;
}

interface PublicCacheValue {
  entries: LeaderboardEntryDto[];
  total_count: number;
  payloadHash: string;
  expiresAtMs: number;
}

let publicCacheGen = 1;
const publicLeaderboardCache = new Map<string, PublicCacheValue>();

export function invalidateLeaderboardCache(): void {
  publicLeaderboardCache.clear();
  publicCacheGen++;
}

export function resetLeaderboardCacheForTests(): void {
  publicLeaderboardCache.clear();
  publicCacheGen = 1;
}

function lbJson(
  data: unknown,
  status = 200,
  extraHeaders?: Record<string, string>
): Response {
  const headers = new Headers({
    "Content-Type": "application/json; charset=utf-8",
    "X-Content-Type-Options": "nosniff",
    ...extraHeaders,
  });
  return new Response(JSON.stringify(data), { status, headers });
}

function enforceRateLimit(key: string, limit: number, windowMs: number): void {
  const res = checkSlidingRateLimit(key, limit, windowMs);
  if (!res.allowed) {
    throw new HttpError(
      429,
      "rate_limited",
      "Too many leaderboard requests; please try again later",
      { "Retry-After": String(res.retryAfterSec) }
    );
  }
}

function requireSavesBucket(env: Env): R2Bucket {
  if (!env.SAVES_BUCKET) {
    throw new HttpError(500, "server_misconfigured", "SAVES_BUCKET is not configured");
  }
  return env.SAVES_BUCKET;
}

function getDailySeedSecret(env: Env): string {
  if (env.JWT_SIGNING_KEY && env.JWT_SIGNING_KEY.length > 0) {
    return env.JWT_SIGNING_KEY;
  }
  if (env.ENVIRONMENT === "development") {
    return "tetris-dev-daily-seed-v1";
  }
  throw new HttpError(500, "server_misconfigured", "JWT_SIGNING_KEY is not configured");
}

export function getUtcDayKey(nowMs = Date.now()): string {
  return new Date(nowMs).toISOString().slice(0, 10);
}

export function dayKeyToYyyymmdd(dayKey: string): number {
  return Number(dayKey.replaceAll("-", ""));
}

export function getIsoWeekKey(nowMs = Date.now()): string {
  const d = new Date(nowMs);
  const utc = new Date(Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate()));
  const dayNum = utc.getUTCDay() || 7;
  utc.setUTCDate(utc.getUTCDate() + 4 - dayNum);
  const isoYear = utc.getUTCFullYear();
  const yearStart = new Date(Date.UTC(isoYear, 0, 1));
  const weekNo = Math.ceil(((utc.getTime() - yearStart.getTime()) / 86_400_000 + 1) / 7);
  return `${isoYear}-W${String(weekNo).padStart(2, "0")}`;
}

export function getSeasonalKey(nowMs = Date.now()): string {
  const d = new Date(nowMs);
  const quarter = Math.floor(d.getUTCMonth() / 3) + 1;
  return `${d.getUTCFullYear()}-Q${quarter}`;
}

export function getActivePeriodKey(period: LeaderboardPeriod, nowMs = Date.now()): string {
  switch (period) {
    case "daily":
      return getUtcDayKey(nowMs);
    case "weekly":
      return getIsoWeekKey(nowMs);
    case "seasonal":
      return getSeasonalKey(nowMs);
    case "all_time":
      return "all";
  }
}

function parseValidatedDayKey(raw: string): {
  dayKey: string;
  startsAt: number;
  endsAt: number;
} {
  const match = DAY_KEY_RE.exec(raw);
  if (!match) {
    throw new HttpError(400, "invalid_date", "Date must match YYYY-MM-DD");
  }
  const year = Number(match[1]);
  const month = Number(match[2]);
  const day = Number(match[3]);
  const startsAt = Date.UTC(year, month - 1, day, 0, 0, 0, 0);
  const check = new Date(startsAt);
  if (
    !Number.isFinite(startsAt) ||
    check.getUTCFullYear() !== year ||
    check.getUTCMonth() !== month - 1 ||
    check.getUTCDate() !== day
  ) {
    throw new HttpError(400, "invalid_date", "Invalid calendar date");
  }
  const endsAt = Date.UTC(year, month - 1, day, 23, 59, 59, 999);
  return { dayKey: raw, startsAt, endsAt };
}

async function deriveDailySeed(secret: string, dayKey: string): Promise<number> {
  const enc = new TextEncoder();
  const key = await crypto.subtle.importKey(
    "raw",
    enc.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign"]
  );
  const sig = new Uint8Array(
    await crypto.subtle.sign("HMAC", key, enc.encode(`daily:${dayKey}`))
  );
  const view = new DataView(sig.buffer, sig.byteOffset, sig.byteLength);
  const raw = view.getUint32(0, false);
  return raw === 0 ? 1 : raw;
}

interface DailyChallengeRow {
  day_key: string;
  seed: number;
  ruleset: number;
  starts_at: number;
  ends_at: number;
}

async function getOrCreateDailyChallenge(
  env: Env,
  dayKey: string,
  startsAt: number,
  endsAt: number
): Promise<DailyChallengeRow> {
  const existing = await env.DB.prepare(
    `SELECT day_key, seed, ruleset, starts_at, ends_at
     FROM daily_challenges
     WHERE day_key = ?`
  )
    .bind(dayKey)
    .first<DailyChallengeRow>();
  recordQuotaUsage({ d1_reads_est: 1 });
  if (existing) {
    return existing;
  }

  const secret = getDailySeedSecret(env);
  const seed = await deriveDailySeed(secret, dayKey);
  await env.DB.prepare(
    `INSERT OR IGNORE INTO daily_challenges (day_key, seed, ruleset, starts_at, ends_at)
     VALUES (?, ?, 0, ?, ?)`
  )
    .bind(dayKey, seed, startsAt, endsAt)
    .run();
  recordQuotaUsage({ d1_writes_est: 1 });

  const row = await env.DB.prepare(
    `SELECT day_key, seed, ruleset, starts_at, ends_at
     FROM daily_challenges
     WHERE day_key = ?`
  )
    .bind(dayKey)
    .first<DailyChallengeRow>();
  recordQuotaUsage({ d1_reads_est: 1 });

  if (!row) {
    return {
      day_key: dayKey,
      seed,
      ruleset: 0,
      starts_at: startsAt,
      ends_at: endsAt,
    };
  }
  return row;
}

async function getUserTotalStorageBytes(env: Env, userId: string): Promise<number> {
  const manifestRow = await env.DB.prepare(
    `SELECT COALESCE(SUM(size_bytes), 0) AS total FROM sync_manifests WHERE user_id = ?`
  )
    .bind(userId)
    .first<{ total: number }>();
  const replayRow = await env.DB.prepare(
    `SELECT COALESCE(SUM(size_bytes), 0) AS total FROM replays WHERE user_id = ?`
  )
    .bind(userId)
    .first<{ total: number }>();
  recordQuotaUsage({ d1_reads_est: 2 });
  return Number(manifestRow?.total ?? 0) + Number(replayRow?.total ?? 0);
}

interface RawEntryRow {
  entry_id: string;
  user_id: string;
  handle: string;
  display_name: string;
  player_name: string;
  score: number;
  lines: number;
  level: number;
  start_level: number;
  duration_ms: number;
  replay_id: string;
  replay_sha256: string;
  created_at: number;
}

function mapEntryRow(row: RawEntryRow, rank: number): LeaderboardEntryDto {
  return {
    rank,
    entry_id: row.entry_id,
    user_id: row.user_id,
    handle: row.handle,
    display_name: row.display_name,
    player_name: row.player_name,
    score: Number(row.score),
    lines: Number(row.lines),
    level: Number(row.level),
    start_level: Number(row.start_level),
    duration_ms: Number(row.duration_ms),
    replay_id: row.replay_id,
    replay_sha256: row.replay_sha256,
    created_at: Number(row.created_at),
  };
}

function isBetterRun(
  mode: number,
  newScore: number,
  newDurationMs: number,
  oldScore: number,
  oldDurationMs: number
): boolean {
  if (mode === RankedGameMode.Sprint) {
    return (
      newDurationMs < oldDurationMs ||
      (newDurationMs === oldDurationMs && newScore > oldScore)
    );
  }
  return (
    newScore > oldScore ||
    (newScore === oldScore && newDurationMs < oldDurationMs)
  );
}

async function computeGlobalUserRank(
  env: Env,
  params: {
    userId: string;
    mode: number;
    subKey: number;
    difficulty: number;
    ruleset: number;
    gameVersion: number;
    periodType: LeaderboardPeriod;
    periodKey: string;
  }
): Promise<{ entry: LeaderboardEntryDto | null; rank: number | null }> {
  const row = await env.DB.prepare(
    `SELECT le.id AS entry_id, le.user_id, u.handle, u.display_name, le.player_name,
            le.score, le.lines, le.level, le.start_level, le.duration_ms,
            le.replay_id, le.replay_sha256, le.created_at
     FROM leaderboard_entries le
     JOIN users u ON u.id = le.user_id
     WHERE le.user_id = ?
       AND le.mode = ?
       AND le.sub_key = ?
       AND le.difficulty = ?
       AND le.ruleset = ?
       AND le.game_version = ?
       AND le.period_type = ?
       AND le.period_key = ?`
  )
    .bind(
      params.userId,
      params.mode,
      params.subKey,
      params.difficulty,
      params.ruleset,
      params.gameVersion,
      params.periodType,
      params.periodKey
    )
    .first<RawEntryRow>();
  recordQuotaUsage({ d1_reads_est: 1 });

  if (!row) {
    return { entry: null, rank: null };
  }

  const countSql =
    params.mode === RankedGameMode.Sprint
      ? `SELECT COUNT(*) AS ahead
         FROM leaderboard_entries
         WHERE mode = ? AND sub_key = ? AND difficulty = ? AND ruleset = ?
           AND game_version = ? AND period_type = ? AND period_key = ?
           AND (
             duration_ms < ?
             OR (duration_ms = ? AND score > ?)
             OR (duration_ms = ? AND score = ? AND created_at < ?)
           )`
      : `SELECT COUNT(*) AS ahead
         FROM leaderboard_entries
         WHERE mode = ? AND sub_key = ? AND difficulty = ? AND ruleset = ?
           AND game_version = ? AND period_type = ? AND period_key = ?
           AND (
             score > ?
             OR (score = ? AND duration_ms < ?)
             OR (score = ? AND duration_ms = ? AND created_at < ?)
           )`;

  const bindings =
    params.mode === RankedGameMode.Sprint
      ? [
          params.mode,
          params.subKey,
          params.difficulty,
          params.ruleset,
          params.gameVersion,
          params.periodType,
          params.periodKey,
          row.duration_ms,
          row.duration_ms,
          row.score,
          row.duration_ms,
          row.score,
          row.created_at,
        ]
      : [
          params.mode,
          params.subKey,
          params.difficulty,
          params.ruleset,
          params.gameVersion,
          params.periodType,
          params.periodKey,
          row.score,
          row.score,
          row.duration_ms,
          row.score,
          row.duration_ms,
          row.created_at,
        ];

  const aheadRow = await env.DB.prepare(countSql)
    .bind(...bindings)
    .first<{ ahead: number }>();
  recordQuotaUsage({ d1_reads_est: 1 });

  const rank = Number(aheadRow?.ahead ?? 0) + 1;
  return { entry: mapEntryRow(row, rank), rank };
}

function parseQueryInt(
  raw: string | null,
  defaultVal: number,
  min: number,
  max: number,
  errorCode: string
): number {
  if (raw === null || raw === "") {
    return defaultVal;
  }
  if (!/^-?\d+$/.test(raw)) {
    throw new HttpError(400, errorCode, `Invalid integer parameter: ${raw}`);
  }
  const n = Number(raw);
  if (!Number.isSafeInteger(n) || n < min || n > max) {
    throw new HttpError(400, errorCode, `Parameter out of range [${min}..${max}]`);
  }
  return n;
}

function matchesIfNoneMatch(header: string | null, expectedEtag: string): boolean {
  if (!header) {
    return false;
  }
  const candidates = header.split(",").map((s) => s.trim());
  for (const raw of candidates) {
    if (raw === "*") {
      return true;
    }
    const normalized = raw.startsWith("W/") ? raw.slice(2).trim() : raw;
    if (normalized === expectedEtag) {
      return true;
    }
  }
  return false;
}

function isNoSuchFriendshipsTableError(err: unknown): boolean {
  return err instanceof Error && /no such table:\s*friendships/i.test(err.message);
}

async function getFriendUserIds(env: Env, userId: string): Promise<string[]> {
  try {
    const rows = await env.DB.prepare(
      `SELECT CASE WHEN user_id = ? THEN friend_id ELSE user_id END AS fid
       FROM friendships
       WHERE (user_id = ? OR friend_id = ?) AND status = 'accepted'`
    )
      .bind(userId, userId, userId)
      .all<{ fid: string }>();
    recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });
    const set = new Set<string>([userId]);
    for (const r of rows.results) {
      if (r.fid) {
        set.add(r.fid);
      }
    }
    return Array.from(set);
  } catch (err) {
    if (isNoSuchFriendshipsTableError(err)) {
      return [userId];
    }
    throw err;
  }
}

export async function handleLeaderboardRoute(
  request: Request,
  env: Env,
  url: URL
): Promise<Response | null> {
  const path = url.pathname;
  const method = request.method.toUpperCase();

  // GET /daily/today
  if (path === "/daily/today" && method === "GET") {
    const ip = getClientIp(request);
    enforceRateLimit(`lb:daily:ip:${ip}`, 60, 60_000);

    const todayKey = getUtcDayKey();
    const { startsAt, endsAt } = parseValidatedDayKey(todayKey);
    const daily = await getOrCreateDailyChallenge(env, todayKey, startsAt, endsAt);
    return lbJson(daily, 200, { "Cache-Control": "public, max-age=60" });
  }

  // GET /daily/seed/:date
  if (path.startsWith("/daily/seed/") && method === "GET") {
    const ip = getClientIp(request);
    enforceRateLimit(`lb:daily:ip:${ip}`, 60, 60_000);

    const rawDate = path.slice("/daily/seed/".length);
    const { dayKey, startsAt, endsAt } = parseValidatedDayKey(rawDate);
    const todayKey = getUtcDayKey();
    if (dayKey > todayKey) {
      throw new HttpError(400, "invalid_date", "Future daily challenge dates are not allowed");
    }

    const daily = await getOrCreateDailyChallenge(env, dayKey, startsAt, endsAt);
    return lbJson(daily, 200, { "Cache-Control": "public, max-age=300" });
  }

  // POST /leaderboards/submit
  if (path === "/leaderboards/submit" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`lb:submit:user:${auth.userId}`, 10, 60_000);

    const bucket = requireSavesBucket(env);
    const contentLengthHeader = request.headers.get("content-length");
    if (contentLengthHeader !== null) {
      const len = Number(contentLengthHeader);
      if (!Number.isFinite(len) || len < 0) {
        throw new HttpError(400, "invalid_content_length", "Invalid Content-Length header");
      }
      if (len > MAX_RANKED_REPLAY_BYTES) {
        throw new HttpError(
          413,
          "payload_too_large",
          `Replay exceeds maximum ranked size (${MAX_RANKED_REPLAY_BYTES} bytes)`
        );
      }
    }

    const buf = await request.arrayBuffer();
    if (buf.byteLength > MAX_RANKED_REPLAY_BYTES) {
      throw new HttpError(
        413,
        "payload_too_large",
        `Replay exceeds maximum ranked size (${MAX_RANKED_REPLAY_BYTES} bytes)`
      );
    }

    const bytes = new Uint8Array(buf);
    const verified = verifyReplay(bytes);
    const nowMs = Date.now();
    const todayKey = getUtcDayKey(nowMs);

    if (verified.mode === RankedGameMode.Daily) {
      const { startsAt, endsAt } = parseValidatedDayKey(todayKey);
      const daily = await getOrCreateDailyChallenge(env, todayKey, startsAt, endsAt);
      if (nowMs < daily.starts_at || nowMs > daily.ends_at) {
        throw new HttpError(400, "daily_expired", "Daily challenge submission window has closed");
      }
      if (verified.seed !== Number(daily.seed)) {
        throw new HttpError(400, "daily_seed_mismatch", "Replay seed does not match server daily seed");
      }
    }

    const replaySha256 = await sha256Hex(bytes);

    // Idempotent deduplication per user
    const existingReplay = await env.DB.prepare(
      `SELECT id, score, lines, duration_ms, created_at
       FROM replays
       WHERE user_id = ? AND sha256 = ?`
    )
      .bind(auth.userId, replaySha256)
      .first<{
        id: string;
        score: number;
        lines: number;
        duration_ms: number;
        created_at: number;
      }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    const periodKeys: Record<LeaderboardPeriod, string> = {
      daily: todayKey,
      weekly: getIsoWeekKey(nowMs),
      seasonal: getSeasonalKey(nowMs),
      all_time: "all",
    };

    if (existingReplay) {
      const [allTimeRank, dailyRank] = await Promise.all([
        computeGlobalUserRank(env, {
          userId: auth.userId,
          mode: verified.mode,
          subKey: verified.subKey,
          difficulty: 0,
          ruleset: 0,
          gameVersion: 1,
          periodType: "all_time",
          periodKey: periodKeys.all_time,
        }),
        computeGlobalUserRank(env, {
          userId: auth.userId,
          mode: verified.mode,
          subKey: verified.subKey,
          difficulty: 0,
          ruleset: 0,
          gameVersion: 1,
          periodType: "daily",
          periodKey: periodKeys.daily,
        }),
      ]);

      return lbJson(
        {
          accepted: true,
          duplicate: true,
          replay_id: existingReplay.id,
          replay_sha256: replaySha256,
          verified: {
            mode: verified.mode,
            sub_key: verified.subKey,
            score: verified.score,
            lines: verified.lines,
            level: verified.level,
            duration_ms: verified.durationMs,
            player_name: verified.playerName,
          },
          personal_best: {
            daily: false,
            weekly: false,
            seasonal: false,
            all_time: false,
          },
          ranks: {
            all_time: allTimeRank.rank,
            daily: dailyRank.rank,
          },
        },
        200,
        { "Cache-Control": "no-store" }
      );
    }

    // Check 25 MB/user storage quota across sync_manifests + replays
    const usedBytes = await getUserTotalStorageBytes(env, auth.userId);
    const projectedBytes = usedBytes + bytes.byteLength;
    if (projectedBytes > MAX_USER_STORAGE_BYTES) {
      throw new HttpError(
        413,
        "storage_quota_exceeded",
        `Storage quota exceeded (${projectedBytes} > ${MAX_USER_STORAGE_BYTES} bytes)`
      );
    }

    const replayId = crypto.randomUUID();
    const r2Key = `replays/${auth.userId}/${replayId}.tsav`;
    const replaySubKey =
      verified.mode === RankedGameMode.Daily
        ? dayKeyToYyyymmdd(todayKey)
        : verified.subKey;

    // Fetch existing leaderboard buckets for this user
    const existingBuckets = await env.DB.prepare(
      `SELECT id, period_type, score, duration_ms
       FROM leaderboard_entries
       WHERE user_id = ?
         AND mode = ?
         AND sub_key = ?
         AND difficulty = 0
         AND ruleset = 0
         AND game_version = 1
         AND (
           (period_type = 'daily' AND period_key = ?)
           OR (period_type = 'weekly' AND period_key = ?)
           OR (period_type = 'seasonal' AND period_key = ?)
           OR (period_type = 'all_time' AND period_key = 'all')
         )`
    )
      .bind(
        auth.userId,
        verified.mode,
        verified.subKey,
        periodKeys.daily,
        periodKeys.weekly,
        periodKeys.seasonal
      )
      .all<{
        id: string;
        period_type: LeaderboardPeriod;
        score: number;
        duration_ms: number;
      }>();
    recordQuotaUsage({ d1_reads_est: Math.max(1, existingBuckets.results.length) });

    const existingMap = new Map<
      LeaderboardPeriod,
      { id: string; score: number; duration_ms: number }
    >();
    for (const row of existingBuckets.results) {
      existingMap.set(row.period_type, {
        id: row.id,
        score: Number(row.score),
        duration_ms: Number(row.duration_ms),
      });
    }

    const personalBest: Record<LeaderboardPeriod, boolean> = {
      daily: false,
      weekly: false,
      seasonal: false,
      all_time: false,
    };

    const stmts: D1PreparedStatement[] = [
      env.DB.prepare(
        `INSERT INTO replays (
          id, user_id, mode, sub_key, seed, score, lines, duration_ms,
          sha256, size_bytes, r2_key, game_version, verified, created_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1, 1, ?)`
      ).bind(
        replayId,
        auth.userId,
        verified.mode,
        replaySubKey,
        verified.seed,
        verified.score,
        verified.lines,
        verified.durationMs,
        replaySha256,
        bytes.byteLength,
        r2Key,
        nowMs
      ),
    ];

    const periods: LeaderboardPeriod[] = ["daily", "weekly", "seasonal", "all_time"];
    for (const periodType of periods) {
      const existing = existingMap.get(periodType);
      const periodKey = periodKeys[periodType];
      if (!existing) {
        personalBest[periodType] = true;
        stmts.push(
          env.DB.prepare(
            `INSERT INTO leaderboard_entries (
              id, user_id, player_name, mode, sub_key, start_level, difficulty,
              ruleset, game_version, period_type, period_key, score, lines,
              level, duration_ms, replay_id, replay_sha256, verified, created_at
            ) VALUES (?, ?, ?, ?, ?, ?, 0, 0, 1, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?)`
          ).bind(
            crypto.randomUUID(),
            auth.userId,
            verified.playerName,
            verified.mode,
            verified.subKey,
            verified.startLevel,
            periodType,
            periodKey,
            verified.score,
            verified.lines,
            verified.level,
            verified.durationMs,
            replayId,
            replaySha256,
            nowMs
          )
        );
      } else if (
        isBetterRun(
          verified.mode,
          verified.score,
          verified.durationMs,
          existing.score,
          existing.duration_ms
        )
      ) {
        personalBest[periodType] = true;
        stmts.push(
          env.DB.prepare(
            `UPDATE leaderboard_entries
             SET player_name = ?, start_level = ?, score = ?, lines = ?, level = ?,
                 duration_ms = ?, replay_id = ?, replay_sha256 = ?, verified = 1,
                 created_at = ?
             WHERE id = ?`
          ).bind(
            verified.playerName,
            verified.startLevel,
            verified.score,
            verified.lines,
            verified.level,
            verified.durationMs,
            replayId,
            replaySha256,
            nowMs,
            existing.id
          )
        );
      }
    }

    // Write R2 object first, then commit D1 atomically; clean up R2 object if D1 fails
    await bucket.put(r2Key, bytes, {
      httpMetadata: { contentType: "application/octet-stream" },
      customMetadata: {
        userId: auth.userId,
        replayId,
        sha256: replaySha256,
      },
    });
    recordQuotaUsage({ r2_class_a: 1 });

    try {
      await env.DB.batch(stmts);
      recordQuotaUsage({ d1_writes_est: stmts.length });
    } catch (err) {
      await bucket.delete(r2Key).catch(() => undefined);
      recordQuotaUsage({ r2_class_a: 1 });
      throw err;
    }

    // Atomically prune excess unreferenced replays beyond latest 20
    const pruned = await env.DB.prepare(
      `DELETE FROM replays
       WHERE user_id = ?
         AND id NOT IN (SELECT replay_id FROM leaderboard_entries WHERE user_id = ?)
         AND id NOT IN (SELECT id FROM replays WHERE user_id = ? ORDER BY created_at DESC LIMIT 20)
       RETURNING r2_key`
    )
      .bind(auth.userId, auth.userId, auth.userId)
      .all<{ r2_key: string }>();
    recordQuotaUsage({ d1_writes_est: 1 });

    if (pruned.results.length > 0) {
      const keysToDelete = pruned.results.map((r) => r.r2_key);
      await bucket.delete(keysToDelete);
      recordQuotaUsage({ r2_class_a: keysToDelete.length });
    }

    invalidateLeaderboardCache();

    const [allTimeRank, dailyRank] = await Promise.all([
      computeGlobalUserRank(env, {
        userId: auth.userId,
        mode: verified.mode,
        subKey: verified.subKey,
        difficulty: 0,
        ruleset: 0,
        gameVersion: 1,
        periodType: "all_time",
        periodKey: periodKeys.all_time,
      }),
      computeGlobalUserRank(env, {
        userId: auth.userId,
        mode: verified.mode,
        subKey: verified.subKey,
        difficulty: 0,
        ruleset: 0,
        gameVersion: 1,
        periodType: "daily",
        periodKey: periodKeys.daily,
      }),
    ]);

    return lbJson(
      {
        accepted: true,
        duplicate: false,
        replay_id: replayId,
        replay_sha256: replaySha256,
        verified: {
          mode: verified.mode,
          sub_key: verified.subKey,
          score: verified.score,
          lines: verified.lines,
          level: verified.level,
          duration_ms: verified.durationMs,
          player_name: verified.playerName,
        },
        personal_best: personalBest,
        ranks: {
          all_time: allTimeRank.rank,
          daily: dailyRank.rank,
        },
      },
      201,
      { "Cache-Control": "no-store" }
    );
  }

  // GET /leaderboards
  if (path === "/leaderboards" && method === "GET") {
    const ip = getClientIp(request);
    enforceRateLimit(`lb:read:ip:${ip}`, 60, 60_000);

    const scopeParam = url.searchParams.get("scope") ?? "global";
    if (scopeParam !== "global" && scopeParam !== "friends") {
      throw new HttpError(400, "invalid_scope", "scope must be 'global' or 'friends'");
    }
    const scope: LeaderboardScope = scopeParam;

    let auth: AuthContext | null = null;
    if (scope === "friends" || request.headers.get("authorization") !== null) {
      auth = await authenticateRequest(request, env);
    }

    const periodParam = url.searchParams.get("period") ?? "all_time";
    if (
      periodParam !== "daily" &&
      periodParam !== "weekly" &&
      periodParam !== "seasonal" &&
      periodParam !== "all_time"
    ) {
      throw new HttpError(
        400,
        "invalid_period",
        "period must be 'daily', 'weekly', 'seasonal', or 'all_time'"
      );
    }
    const period: LeaderboardPeriod = periodParam;

    const rawPeriodKey = url.searchParams.get("period_key");
    let periodKey: string;
    if (rawPeriodKey && rawPeriodKey.length > 0) {
      if (period === "daily") {
        parseValidatedDayKey(rawPeriodKey);
      } else if (period === "weekly" && !WEEK_KEY_RE.test(rawPeriodKey)) {
        throw new HttpError(400, "invalid_period_key", "weekly period_key must match YYYY-Www");
      } else if (period === "seasonal" && !SEASON_KEY_RE.test(rawPeriodKey)) {
        throw new HttpError(400, "invalid_period_key", "seasonal period_key must match YYYY-Qn");
      } else if (period === "all_time" && rawPeriodKey !== "all") {
        throw new HttpError(400, "invalid_period_key", "all_time period_key must be 'all'");
      }
      periodKey = rawPeriodKey;
    } else {
      periodKey = getActivePeriodKey(period);
    }

    const mode = parseQueryInt(
      url.searchParams.get("mode"),
      RankedGameMode.Marathon,
      0,
      4,
      "invalid_mode"
    );
    if (
      mode !== RankedGameMode.Marathon &&
      mode !== RankedGameMode.Sprint &&
      mode !== RankedGameMode.Ultra &&
      mode !== RankedGameMode.Daily
    ) {
      throw new HttpError(400, "invalid_mode", "mode must be 0, 1, 2, or 4");
    }

    const defaultSubKey = mode === RankedGameMode.Sprint ? 40 : 0;
    const subKey = parseQueryInt(
      url.searchParams.get("sub_key"),
      defaultSubKey,
      0,
      1000,
      "invalid_sub_key"
    );
    if (mode === RankedGameMode.Sprint) {
      if (subKey !== 20 && subKey !== 40 && subKey !== 100) {
        throw new HttpError(400, "invalid_sub_key", "Sprint sub_key must be 20, 40, or 100");
      }
    } else if (subKey !== 0) {
      throw new HttpError(400, "invalid_sub_key", "Non-Sprint sub_key must be 0");
    }

    const difficulty = parseQueryInt(
      url.searchParams.get("difficulty"),
      0,
      0,
      10,
      "invalid_difficulty"
    );
    const ruleset = parseQueryInt(
      url.searchParams.get("ruleset"),
      0,
      0,
      10,
      "invalid_ruleset"
    );
    const gameVersion = parseQueryInt(
      url.searchParams.get("game_version"),
      1,
      1,
      100,
      "invalid_game_version"
    );
    const limit = parseQueryInt(url.searchParams.get("limit"), 25, 1, 100, "invalid_limit");
    const offset = parseQueryInt(url.searchParams.get("offset"), 0, 0, 10_000, "invalid_offset");

    let entries: LeaderboardEntryDto[];
    let totalCount: number;
    let payloadHash: string;
    let myBest: LeaderboardEntryDto | null = null;
    let myRank: number | null = null;

    if (scope === "global") {
      const cacheKey = `${period}|${periodKey}|${mode}|${subKey}|${difficulty}|${ruleset}|${gameVersion}|${limit}|${offset}`;
      const nowMs = Date.now();
      const cached = publicLeaderboardCache.get(cacheKey);
      if (cached && cached.expiresAtMs > nowMs) {
        entries = cached.entries;
        totalCount = cached.total_count;
        payloadHash = cached.payloadHash;
      } else {
        const orderSql =
          mode === RankedGameMode.Sprint
            ? "le.duration_ms ASC, le.score DESC, le.created_at ASC"
            : "le.score DESC, le.duration_ms ASC, le.created_at ASC";

        const [countRow, rows] = await Promise.all([
          env.DB.prepare(
            `SELECT COUNT(*) AS total
             FROM leaderboard_entries
             WHERE mode = ? AND sub_key = ? AND difficulty = ? AND ruleset = ?
               AND game_version = ? AND period_type = ? AND period_key = ?`
          )
            .bind(mode, subKey, difficulty, ruleset, gameVersion, period, periodKey)
            .first<{ total: number }>(),
          env.DB.prepare(
            `SELECT le.id AS entry_id, le.user_id, u.handle, u.display_name, le.player_name,
                    le.score, le.lines, le.level, le.start_level, le.duration_ms,
                    le.replay_id, le.replay_sha256, le.created_at
             FROM leaderboard_entries le
             JOIN users u ON u.id = le.user_id
             WHERE le.mode = ? AND le.sub_key = ? AND le.difficulty = ? AND le.ruleset = ?
               AND le.game_version = ? AND le.period_type = ? AND le.period_key = ?
             ORDER BY ${orderSql}
             LIMIT ? OFFSET ?`
          )
            .bind(mode, subKey, difficulty, ruleset, gameVersion, period, periodKey, limit, offset)
            .all<RawEntryRow>(),
        ]);
        recordQuotaUsage({ d1_reads_est: 1 + Math.max(1, rows.results.length) });

        totalCount = Number(countRow?.total ?? 0);
        entries = rows.results.map((r, i) => mapEntryRow(r, offset + i + 1));
        payloadHash = (await sha256Hex(JSON.stringify({ totalCount, entries }))).slice(0, 16);

        if (publicLeaderboardCache.size >= MAX_PUBLIC_CACHE_ENTRIES) {
          const oldestKey = publicLeaderboardCache.keys().next().value;
          if (oldestKey !== undefined) {
            publicLeaderboardCache.delete(oldestKey);
          }
        }
        publicLeaderboardCache.set(cacheKey, {
          entries,
          total_count: totalCount,
          payloadHash,
          expiresAtMs: nowMs + PUBLIC_CACHE_TTL_MS,
        });
      }

      if (auth) {
        const mine = await computeGlobalUserRank(env, {
          userId: auth.userId,
          mode,
          subKey,
          difficulty,
          ruleset,
          gameVersion,
          periodType: period,
          periodKey,
        });
        myBest = mine.entry;
        myRank = mine.rank;
      }
    } else {
      // scope === "friends" (authenticated, never uses public cache)
      const friendIds = await getFriendUserIds(env, auth!.userId);
      const placeholders = friendIds.map(() => "?").join(", ");
      const orderSql =
        mode === RankedGameMode.Sprint
          ? "le.duration_ms ASC, le.score DESC, le.created_at ASC"
          : "le.score DESC, le.duration_ms ASC, le.created_at ASC";

      const allFriendRows = await env.DB.prepare(
        `SELECT le.id AS entry_id, le.user_id, u.handle, u.display_name, le.player_name,
                le.score, le.lines, le.level, le.start_level, le.duration_ms,
                le.replay_id, le.replay_sha256, le.created_at
         FROM leaderboard_entries le
         JOIN users u ON u.id = le.user_id
         WHERE le.user_id IN (${placeholders})
           AND le.mode = ? AND le.sub_key = ? AND le.difficulty = ? AND le.ruleset = ?
           AND le.game_version = ? AND le.period_type = ? AND le.period_key = ?
         ORDER BY ${orderSql}`
      )
        .bind(...friendIds, mode, subKey, difficulty, ruleset, gameVersion, period, periodKey)
        .all<RawEntryRow>();
      recordQuotaUsage({ d1_reads_est: Math.max(1, allFriendRows.results.length) });

      totalCount = allFriendRows.results.length;
      const allRanked = allFriendRows.results.map((r, idx) => mapEntryRow(r, idx + 1));
      entries = allRanked.slice(offset, offset + limit);
      const mine = allRanked.find((e) => e.user_id === auth!.userId) ?? null;
      myBest = mine;
      myRank = mine ? mine.rank : null;
      payloadHash = (await sha256Hex(JSON.stringify({ totalCount, entries }))).slice(0, 16);
    }

    const viewerKey = auth?.userId ?? "anon";
    const etag = `"lb-${publicCacheGen}-${viewerKey}-${payloadHash}"`;
    const isPrivate = auth !== null || scope === "friends";
    const cacheHeaders: Record<string, string> = isPrivate
      ? {
          ETag: etag,
          "Cache-Control": "private, no-store",
          Vary: "Authorization",
        }
      : {
          ETag: etag,
          "Cache-Control": "public, max-age=15",
        };

    if (matchesIfNoneMatch(request.headers.get("if-none-match"), etag)) {
      return new Response(null, {
        status: 304,
        headers: {
          "X-Content-Type-Options": "nosniff",
          ...cacheHeaders,
        },
      });
    }

    return lbJson(
      {
        scope,
        period,
        period_key: periodKey,
        mode,
        sub_key: subKey,
        difficulty,
        ruleset,
        game_version: gameVersion,
        total_count: totalCount,
        limit,
        offset,
        entries,
        my_best: myBest,
        my_rank: myRank,
      },
      200,
      cacheHeaders
    );
  }

  // GET /replays/:id
  if (path.startsWith("/replays/") && method === "GET") {
    const ip = getClientIp(request);
    enforceRateLimit(`lb:replay:ip:${ip}`, 60, 60_000);

    const replayId = path.slice("/replays/".length);
    if (!REPLAY_ID_RE.test(replayId)) {
      throw new HttpError(400, "invalid_replay_id", "Invalid replay ID");
    }

    const row = await env.DB.prepare(
      `SELECT id, sha256, r2_key, size_bytes
       FROM replays
       WHERE id = ? AND verified = 1`
    )
      .bind(replayId)
      .first<{ id: string; sha256: string; r2_key: string; size_bytes: number }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (!row) {
      throw new HttpError(404, "replay_not_found", "Replay not found");
    }

    const etag = `"${row.sha256}"`;
    if (matchesIfNoneMatch(request.headers.get("if-none-match"), etag)) {
      return new Response(null, {
        status: 304,
        headers: {
          ETag: etag,
          "X-Replay-Sha256": row.sha256,
          "X-Replay-Id": row.id,
          "Cache-Control": "public, max-age=3600",
          "X-Content-Type-Options": "nosniff",
        },
      });
    }

    const bucket = requireSavesBucket(env);
    const obj = await bucket.get(row.r2_key);
    recordQuotaUsage({ r2_class_b: 1 });
    if (!obj) {
      throw new HttpError(404, "replay_not_found", "Replay data missing from storage");
    }

    return new Response(obj.body, {
      status: 200,
      headers: {
        "Content-Type": "application/octet-stream",
        "Content-Length": String(obj.size),
        ETag: etag,
        "X-Replay-Sha256": row.sha256,
        "X-Replay-Id": row.id,
        "Cache-Control": "public, max-age=3600",
        "X-Content-Type-Options": "nosniff",
      },
    });
  }

  return null;
}
