import { Env } from "./types";

export interface QuotaCounters {
  worker_requests: number;
  d1_reads_est: number;
  d1_writes_est: number;
  r2_class_a: number;
  r2_class_b: number;
  do_requests_est: number;
}

export const FREE_TIER_CAPS: Readonly<QuotaCounters> = {
  worker_requests: 100_000,
  d1_reads_est: 5_000_000,
  d1_writes_est: 100_000,
  r2_class_a: 33_333, // ~1M / 30 days
  r2_class_b: 333_333, // ~10M / 30 days
  do_requests_est: 100_000,
};

export const QUOTA_SHED_RATIO = 0.8;

const MAX_RATE_KEYS = 8192;
const FLUSH_BATCH_REQUESTS = 50;
const FLUSH_INTERVAL_MS = 30_000;
const CACHE_TTL_MS = 10_000;

interface SlidingEntry {
  timestamps: number[];
  lastAccess: number;
}

const slidingWindows = new Map<string, SlidingEntry>();

let currentDayKey = "";
let pending: QuotaCounters = zeroCounters();
let cachedDbTotals: QuotaCounters = zeroCounters();
let lastFlushMs = 0;
let lastDbReadMs = 0;
let flushInFlight: Promise<void> | null = null;

function zeroCounters(): QuotaCounters {
  return {
    worker_requests: 0,
    d1_reads_est: 0,
    d1_writes_est: 0,
    r2_class_a: 0,
    r2_class_b: 0,
    do_requests_est: 0,
  };
}

export function getUtcDayKey(nowMs = Date.now()): string {
  return new Date(nowMs).toISOString().slice(0, 10);
}

export function secondsUntilUtcMidnight(nowMs = Date.now()): number {
  const d = new Date(nowMs);
  const nextMidnight = Date.UTC(
    d.getUTCFullYear(),
    d.getUTCMonth(),
    d.getUTCDate() + 1,
    0,
    0,
    0,
    0
  );
  return Math.max(60, Math.ceil((nextMidnight - nowMs) / 1000));
}

export function resetIsolateRateLimitAndQuotaCache(): void {
  slidingWindows.clear();
  currentDayKey = "";
  pending = zeroCounters();
  cachedDbTotals = zeroCounters();
  lastFlushMs = 0;
  lastDbReadMs = 0;
  flushInFlight = null;
}

export function getClientIp(request: Request): string {
  const cfIp = request.headers.get("cf-connecting-ip")?.trim();
  if (cfIp) {
    return cfIp;
  }
  const xff = request.headers.get("x-forwarded-for")?.split(",")[0]?.trim();
  if (xff) {
    return xff;
  }
  return "127.0.0.1";
}

export interface RateLimitResult {
  allowed: boolean;
  remaining: number;
  retryAfterSec: number;
}

/**
 * In-isolate sliding-window rate limiter (0 D1/DO operations).
 */
export function checkSlidingRateLimit(
  key: string,
  limit: number,
  windowMs: number,
  nowMs = Date.now()
): RateLimitResult {
  const cutoff = nowMs - windowMs;
  let entry = slidingWindows.get(key);
  if (entry) {
    // Prune expired timestamps
    let firstValid = 0;
    while (firstValid < entry.timestamps.length && entry.timestamps[firstValid]! <= cutoff) {
      firstValid++;
    }
    if (firstValid > 0) {
      entry.timestamps.splice(0, firstValid);
    }
    entry.lastAccess = nowMs;
  } else {
    if (slidingWindows.size >= MAX_RATE_KEYS) {
      // Evict oldest or expired entries to keep memory strictly bounded
      let evictKey: string | undefined;
      let oldestAccess = Infinity;
      for (const [k, v] of slidingWindows) {
        if (v.timestamps.length === 0 || v.timestamps[v.timestamps.length - 1]! <= cutoff) {
          slidingWindows.delete(k);
        } else if (v.lastAccess < oldestAccess) {
          oldestAccess = v.lastAccess;
          evictKey = k;
        }
      }
      if (slidingWindows.size >= MAX_RATE_KEYS && evictKey !== undefined) {
        slidingWindows.delete(evictKey);
      }
    }
    entry = { timestamps: [], lastAccess: nowMs };
    slidingWindows.set(key, entry);
  }

  if (entry.timestamps.length >= limit) {
    const oldest = entry.timestamps[0]!;
    const retryAfterSec = Math.max(1, Math.ceil((oldest + windowMs - nowMs) / 1000));
    return {
      allowed: false,
      remaining: 0,
      retryAfterSec,
    };
  }

  entry.timestamps.push(nowMs);
  return {
    allowed: true,
    remaining: Math.max(0, limit - entry.timestamps.length),
    retryAfterSec: 0,
  };
}

function ensureDayRollover(nowMs: number): void {
  const day = getUtcDayKey(nowMs);
  if (day !== currentDayKey) {
    currentDayKey = day;
    pending = zeroCounters();
    cachedDbTotals = zeroCounters();
    lastFlushMs = nowMs;
    lastDbReadMs = 0;
  }
}

export function recordQuotaUsage(
  delta: Partial<QuotaCounters>,
  nowMs = Date.now()
): void {
  ensureDayRollover(nowMs);
  pending.worker_requests += delta.worker_requests ?? 0;
  pending.d1_reads_est += delta.d1_reads_est ?? 0;
  pending.d1_writes_est += delta.d1_writes_est ?? 0;
  pending.r2_class_a += delta.r2_class_a ?? 0;
  pending.r2_class_b += delta.r2_class_b ?? 0;
  pending.do_requests_est += delta.do_requests_est ?? 0;
}

export async function flushQuotaMetrics(env: Env, nowMs = Date.now()): Promise<void> {
  ensureDayRollover(nowMs);
  const snapshot: QuotaCounters = { ...pending };
  const totalSum =
    snapshot.worker_requests +
    snapshot.d1_reads_est +
    snapshot.d1_writes_est +
    snapshot.r2_class_a +
    snapshot.r2_class_b +
    snapshot.do_requests_est;

  if (totalSum === 0) {
    return;
  }

  // Subtract snapshot before await so concurrent requests don't double-flush
  pending.worker_requests -= snapshot.worker_requests;
  pending.d1_reads_est -= snapshot.d1_reads_est;
  pending.d1_writes_est -= snapshot.d1_writes_est;
  pending.r2_class_a -= snapshot.r2_class_a;
  pending.r2_class_b -= snapshot.r2_class_b;
  pending.do_requests_est -= snapshot.do_requests_est;

  const dayKey = currentDayKey;
  lastFlushMs = nowMs;

  try {
    await env.DB.prepare(
      `INSERT INTO quota_metrics (
        day_key, worker_requests, d1_reads_est, d1_writes_est, r2_class_a, r2_class_b, do_requests_est
      ) VALUES (?, ?, ?, ?, ?, ?, ?)
      ON CONFLICT(day_key) DO UPDATE SET
        worker_requests = worker_requests + excluded.worker_requests,
        d1_reads_est = d1_reads_est + excluded.d1_reads_est,
        d1_writes_est = d1_writes_est + excluded.d1_writes_est,
        r2_class_a = r2_class_a + excluded.r2_class_a,
        r2_class_b = r2_class_b + excluded.r2_class_b,
        do_requests_est = do_requests_est + excluded.do_requests_est`
    )
      .bind(
        dayKey,
        snapshot.worker_requests,
        snapshot.d1_reads_est,
        snapshot.d1_writes_est + 1,
        snapshot.r2_class_a,
        snapshot.r2_class_b,
        snapshot.do_requests_est
      )
      .run();

    cachedDbTotals.worker_requests += snapshot.worker_requests;
    cachedDbTotals.d1_reads_est += snapshot.d1_reads_est;
    cachedDbTotals.d1_writes_est += snapshot.d1_writes_est + 1;
    cachedDbTotals.r2_class_a += snapshot.r2_class_a;
    cachedDbTotals.r2_class_b += snapshot.r2_class_b;
    cachedDbTotals.do_requests_est += snapshot.do_requests_est;
  } catch {
    // Re-add on transient failure so metrics aren't lost (bounded to same day)
    if (getUtcDayKey(Date.now()) === dayKey) {
      pending.worker_requests += snapshot.worker_requests;
      pending.d1_reads_est += snapshot.d1_reads_est;
      pending.d1_writes_est += snapshot.d1_writes_est;
      pending.r2_class_a += snapshot.r2_class_a;
      pending.r2_class_b += snapshot.r2_class_b;
      pending.do_requests_est += snapshot.do_requests_est;
    }
  }
}

export function scheduleQuotaFlush(
  env: Env,
  ctx: ExecutionContext,
  nowMs = Date.now()
): void {
  ensureDayRollover(nowMs);
  if (
    pending.worker_requests >= FLUSH_BATCH_REQUESTS ||
    (pending.worker_requests > 0 && nowMs - lastFlushMs >= FLUSH_INTERVAL_MS)
  ) {
    if (!flushInFlight) {
      flushInFlight = flushQuotaMetrics(env, nowMs).finally(() => {
        flushInFlight = null;
      });
      ctx.waitUntil(flushInFlight);
    }
  }
}

export async function getEstimatedDailyQuota(
  env: Env,
  nowMs = Date.now()
): Promise<QuotaCounters> {
  ensureDayRollover(nowMs);
  if (lastDbReadMs === 0 || nowMs - lastDbReadMs >= CACHE_TTL_MS) {
    lastDbReadMs = nowMs;
    const row = await env.DB.prepare(
      `SELECT worker_requests, d1_reads_est, d1_writes_est, r2_class_a, r2_class_b, do_requests_est
       FROM quota_metrics WHERE day_key = ?`
    )
      .bind(currentDayKey)
      .first<QuotaCounters>();

    if (row) {
      cachedDbTotals = {
        worker_requests: Number(row.worker_requests ?? 0),
        d1_reads_est: Number(row.d1_reads_est ?? 0),
        d1_writes_est: Number(row.d1_writes_est ?? 0),
        r2_class_a: Number(row.r2_class_a ?? 0),
        r2_class_b: Number(row.r2_class_b ?? 0),
        do_requests_est: Number(row.do_requests_est ?? 0),
      };
    } else {
      cachedDbTotals = zeroCounters();
    }
  }

  return {
    worker_requests: cachedDbTotals.worker_requests + pending.worker_requests,
    d1_reads_est: cachedDbTotals.d1_reads_est + pending.d1_reads_est,
    d1_writes_est: cachedDbTotals.d1_writes_est + pending.d1_writes_est,
    r2_class_a: cachedDbTotals.r2_class_a + pending.r2_class_a,
    r2_class_b: cachedDbTotals.r2_class_b + pending.r2_class_b,
    do_requests_est: cachedDbTotals.do_requests_est + pending.do_requests_est,
  };
}

export function isOverQuotaThreshold(
  totals: QuotaCounters,
  ratio = QUOTA_SHED_RATIO
): boolean {
  return (
    totals.worker_requests >= FREE_TIER_CAPS.worker_requests * ratio ||
    totals.d1_reads_est >= FREE_TIER_CAPS.d1_reads_est * ratio ||
    totals.d1_writes_est >= FREE_TIER_CAPS.d1_writes_est * ratio ||
    totals.r2_class_a >= FREE_TIER_CAPS.r2_class_a * ratio ||
    totals.r2_class_b >= FREE_TIER_CAPS.r2_class_b * ratio ||
    totals.do_requests_est >= FREE_TIER_CAPS.do_requests_est * ratio
  );
}
