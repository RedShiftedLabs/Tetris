import { publicPage } from "./publicPage";
import { maintainAccounts } from "./maintenance";
import { handleAuthRoute } from "./auth/routes";
import { timingSafeEqual } from "./crypto";
import {
  handleLeaderboardRoute,
  invalidateLeaderboardCache,
} from "./leaderboards/routes";
import { MatchmakerDO } from "./mp/MatchmakerDO";
import { RoomDO } from "./mp/RoomDO";
import { handleMultiplayerRoute } from "./mp/routes";
import {
  checkSlidingRateLimit,
  FREE_TIER_CAPS,
  getClientIp,
  getEstimatedDailyQuota,
  getUtcDayKey,
  isOverQuotaThreshold,
  QUOTA_SHED_RATIO,
  recordQuotaUsage,
  scheduleQuotaFlush,
  secondsUntilUtcMidnight,
} from "./rateLimit";
import { handleSocialRoute } from "./social/routes";
import { handleSyncRoute } from "./sync/routes";
import { Env, HttpError } from "./types";

const MAX_DEFAULT_CONTENT_LENGTH = 64 * 1024; // 64 KB for standard JSON routes
const MAX_SUBMIT_REPLAY_CONTENT_LENGTH = 256 * 1024; // 256 KB for /leaderboards/submit

export { MatchmakerDO, RoomDO };

function isOriginAllowed(origin: string, env: Env): boolean {
  let parsed: URL;
  try {
    parsed = new URL(origin);
  } catch {
    return false;
  }

  const configured = (env.ALLOWED_ORIGINS ?? "")
    .split(",")
    .map((s) => s.trim())
    .filter((s) => s.length > 0);

  for (const allowed of configured) {
    if (allowed === "*") {
      // Never allow wildcard origin
      continue;
    }
    // Allow loopback entries with any ephemeral port when explicitly configured as http://127.0.0.1 or http://[::1]
    if (
      (allowed === "http://127.0.0.1" && parsed.protocol === "http:" && parsed.hostname === "127.0.0.1") ||
      (allowed === "http://[::1]" && parsed.protocol === "http:" && parsed.hostname === "[::1]")
    ) {
      return true;
    }
    if (parsed.origin === allowed) {
      return true;
    }
  }
  return false;
}

function applySecurityAndCorsHeaders(
  response: Response,
  request: Request,
  env: Env
): Response {
  const headers = new Headers(response.headers);
  headers.set("X-Content-Type-Options", "nosniff");
  headers.set("X-Frame-Options", "DENY");
  headers.set("Referrer-Policy", "no-referrer");
  headers.set("Content-Security-Policy", "default-src 'none'; frame-ancestors 'none'");
  if (env.ENVIRONMENT === "production" || env.ENVIRONMENT === "staging") {
    headers.set("Strict-Transport-Security", "max-age=31536000; includeSubDomains");
  }

  const origin = request.headers.get("origin");
  if (origin && isOriginAllowed(origin, env)) {
    headers.set("Access-Control-Allow-Origin", origin);
    headers.set("Access-Control-Allow-Credentials", "true");
    headers.set("Vary", "Origin");
  }

  return new Response(response.body, {
    status: response.status,
    statusText: response.statusText,
    headers,
  });
}

function isQuotaSheddableRoute(pathname: string): boolean {
  if (
    pathname === "/health" ||
    pathname === "/auth/logout" ||
    pathname === "/auth/account" ||
    pathname === "/auth/refresh"
  ) {
    return false;
  }
  return (
    pathname === "/auth/guest" ||
    pathname === "/auth/oauth/start" ||
    pathname === "/auth/device/start" ||
    pathname.startsWith("/leaderboards") ||
    pathname.startsWith("/replays") ||
    pathname.startsWith("/daily") ||
    pathname.startsWith("/mp") ||
    pathname.startsWith("/friends")
  );
}

function jsonResponse(data: unknown, status = 200, extraHeaders?: Record<string, string>): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      ...extraHeaders,
    },
  });
}

export default {
  async scheduled(event: ScheduledController, env: Env) {
    await maintainAccounts(env, event.scheduledTime);
  },
  async fetch(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> {
    const url = new URL(request.url);
    const method = request.method.toUpperCase();
    if ((method === "GET" || method === "HEAD") && (url.pathname === "/" || url.pathname === "/privacy")) {
      return publicPage(url.pathname, method, env.PUBLIC_CONTACT);
    }

    // Handle CORS preflight strictly
    if (method === "OPTIONS") {
      const origin = request.headers.get("origin");
      if (!origin || !isOriginAllowed(origin, env)) {
        return applySecurityAndCorsHeaders(
          jsonResponse({ error: "cors_forbidden", message: "Origin not allowed" }, 403),
          request,
          env
        );
      }
      return new Response(null, {
        status: 204,
        headers: {
          "Access-Control-Allow-Origin": origin,
          "Access-Control-Allow-Credentials": "true",
          "Access-Control-Allow-Methods": "GET, POST, PUT, DELETE, OPTIONS",
          "Access-Control-Allow-Headers": "Authorization, Content-Type, If-Match, If-None-Match",
          "Access-Control-Max-Age": "600",
          Vary: "Origin",
          "X-Content-Type-Options": "nosniff",
          "X-Frame-Options": "DENY",
          "Referrer-Policy": "no-referrer",
        },
      });
    }

    recordQuotaUsage({ worker_requests: 1 });

    try {
      // Early Content-Length guard before reading body
      const contentLengthHeader = request.headers.get("content-length");
      if (contentLengthHeader !== null) {
        const len = Number(contentLengthHeader);
        if (!Number.isFinite(len) || len < 0) {
          throw new HttpError(400, "invalid_content_length", "Invalid Content-Length header");
        }
        const limit = url.pathname.startsWith("/sync/upload/")
          ? 2 * 1024 * 1024 + 24
          : url.pathname === "/leaderboards/submit"
          ? MAX_SUBMIT_REPLAY_CONTENT_LENGTH
          : MAX_DEFAULT_CONTENT_LENGTH;
        if (len > limit) {
          throw new HttpError(413, "payload_too_large", `Payload exceeds maximum allowed size (${limit} bytes)`);
        }
      }

      // Free-tier quota circuit breaker (80% threshold sheds non-essential routes)
      if (isQuotaSheddableRoute(url.pathname)) {
        const totals = await getEstimatedDailyQuota(env);
        if (isOverQuotaThreshold(totals)) {
          const retryAfterSec = secondsUntilUtcMidnight();
          return applySecurityAndCorsHeaders(
            jsonResponse(
              { error: "quota_shed", retryAfterSec },
              503,
              { "Retry-After": String(retryAfterSec) }
            ),
            request,
            env
          );
        }
      }

      // GET /health (read route: in-isolate rate limiting only, 0 D1 ops)
      if (url.pathname === "/health" && method === "GET") {
        const ip = getClientIp(request);
        const rl = checkSlidingRateLimit(`health:ip:${ip}`, 120, 60_000);
        if (!rl.allowed) {
          throw new HttpError(429, "rate_limited", "Too many requests", {
            "Retry-After": String(rl.retryAfterSec),
          });
        }
        return applySecurityAndCorsHeaders(
          jsonResponse({
            ok: true,
            status: "healthy",
            environment: env.ENVIRONMENT,
            timestamp: Date.now(),
          }),
          request,
          env
        );
      }

      // GET /ops/quota — Free-tier quota monitoring snapshot
      if (url.pathname === "/ops/quota" && method === "GET") {
        const isLocalDev =
          env.ENVIRONMENT === "development" || env.ENVIRONMENT === "test";
        if (!isLocalDev) {
          const authHeader = request.headers.get("authorization") ?? "";
          const expected = env.OPS_ADMIN_TOKEN ? `Bearer ${env.OPS_ADMIN_TOKEN}` : "";
          const enc = new TextEncoder();
          if (
            !expected ||
            !timingSafeEqual(enc.encode(authHeader), enc.encode(expected))
          ) {
            throw new HttpError(401, "unauthorized", "Ops token required");
          }
        }
        const totals = await getEstimatedDailyQuota(env);
        const ratios: Record<string, number> = {
          worker_requests: totals.worker_requests / FREE_TIER_CAPS.worker_requests,
          d1_reads_est: totals.d1_reads_est / FREE_TIER_CAPS.d1_reads_est,
          d1_writes_est: totals.d1_writes_est / FREE_TIER_CAPS.d1_writes_est,
          r2_class_a: totals.r2_class_a / FREE_TIER_CAPS.r2_class_a,
          r2_class_b: totals.r2_class_b / FREE_TIER_CAPS.r2_class_b,
          do_requests_est: totals.do_requests_est / FREE_TIER_CAPS.do_requests_est,
        };
        const maxRatio = Math.max(...Object.values(ratios));
        return applySecurityAndCorsHeaders(
          jsonResponse({
            day_key: getUtcDayKey(),
            counters: totals,
            caps: FREE_TIER_CAPS,
            ratios,
            max_ratio: maxRatio,
            shed_threshold: QUOTA_SHED_RATIO,
            shedding_active: isOverQuotaThreshold(totals),
            seconds_until_reset: secondsUntilUtcMidnight(),
          }),
          request,
          env
        );
      }

      if (url.pathname.startsWith("/auth/")) {
        const authRes = await handleAuthRoute(request, env, url);
        if (authRes) {
          if (
            url.pathname === "/auth/account" &&
            method === "DELETE" &&
            authRes.status >= 200 &&
            authRes.status < 300
          ) {
            invalidateLeaderboardCache();
          }
          return applySecurityAndCorsHeaders(authRes, request, env);
        }
      }

      if (url.pathname.startsWith("/sync/")) {
        const syncRes = await handleSyncRoute(request, env, url);
        if (syncRes) {
          return applySecurityAndCorsHeaders(syncRes, request, env);
        }
      }

      if (
        url.pathname.startsWith("/leaderboards") ||
        url.pathname.startsWith("/daily") ||
        url.pathname.startsWith("/replays")
      ) {
        const lbRes = await handleLeaderboardRoute(request, env, url);
        if (lbRes) {
          return applySecurityAndCorsHeaders(lbRes, request, env);
        }
      }

      if (url.pathname === "/friends" || url.pathname.startsWith("/friends/")) {
        const socialRes = await handleSocialRoute(request, env, url);
        if (socialRes) {
          return applySecurityAndCorsHeaders(socialRes, request, env);
        }
      }

      if (url.pathname.startsWith("/mp/")) {
        const mpRes = await handleMultiplayerRoute(request, env, url);
        if (mpRes) {
          // Do not wrap WebSocket 101 responses (Response constructor rejects status 101)
          if (mpRes.status === 101) {
            return mpRes;
          }
          return applySecurityAndCorsHeaders(mpRes, request, env);
        }
      }

      return applySecurityAndCorsHeaders(
        jsonResponse({ error: "not_found", message: "Route not found" }, 404),
        request,
        env
      );
    } catch (err) {
      if (err instanceof HttpError) {
        return applySecurityAndCorsHeaders(
          jsonResponse({ error: err.code, message: err.message }, err.status, err.headers),
          request,
          env
        );
      }
      return applySecurityAndCorsHeaders(
        jsonResponse({ error: "internal_error", message: "Internal server error" }, 500),
        request,
        env
      );
    } finally {
      scheduleQuotaFlush(env, ctx);
    }
  },
};
