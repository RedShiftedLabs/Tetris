import { purgeDrive, saveGrant } from "../drive";
import { purgeExternalUserData } from "../storage";
import { beginDeviceApproval, claimDeviceCallback, devicePage } from "./device";
import {
  isValidPkceChallenge,
  randomBase64Url,
  randomHex,
  randomUuid,
  sha256Hex,
  signJwt,
  verifyJwt,
  verifyPkceS256,
} from "../crypto";
import {
  checkSlidingRateLimit,
  getClientIp,
  recordQuotaUsage,
} from "../rateLimit";
import {
  AuthContext,
  DeviceDto,
  Env,
  HttpError,
  OAuthProvider,
  UserDto,
} from "../types";
import {
  buildAuthorizeUrl,
  exchangeMockToken,
  exchangeProviderCode,
  getMockUserInfo,
  hasRealProviderConfig,
  isMockOAuthEnabled,
  isValidProvider,
  issueMockAuthorizationCode,
  VerifiedOAuthIdentity,
} from "./providers";

const ACCESS_TOKEN_TTL_SEC = 15 * 60; // 15 minutes
const REFRESH_TOKEN_TTL_MS = 30 * 24 * 60 * 60 * 1000; // 30 days
const OAUTH_STATE_TTL_MS = 5 * 60 * 1000; // 5 minutes
const EXCHANGE_CODE_TTL_MS = 60 * 1000; // 60 seconds
const DEVICE_CODE_TTL_MS = 10 * 60 * 1000; // 10 minutes
const MAX_AUTH_BODY_BYTES = 16 * 1024; // 16 KB

const LOOPBACK_CALLBACK_RE = /^http:\/\/(127\.0\.0\.1|\[::1\]):([1-9][0-9]{0,4})\/callback$/;
const CROCKFORD_USER_CODE_ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

let devEphemeralJwtSecret: string | null = null;

export function getJwtSigningKey(env: Env): string {
  if (env.JWT_SIGNING_KEY && env.JWT_SIGNING_KEY.length >= 32) {
    return env.JWT_SIGNING_KEY;
  }
  if (env.ENVIRONMENT === "development") {
    if (!devEphemeralJwtSecret) {
      devEphemeralJwtSecret = randomBase64Url(32);
    }
    return devEphemeralJwtSecret;
  }
  throw new HttpError(500, "server_misconfigured", "JWT_SIGNING_KEY is not configured");
}

function authJson(data: unknown, status = 200, extraHeaders?: Record<string, string>): Response {
  const headers = new Headers({
    "Content-Type": "application/json; charset=utf-8",
    "Cache-Control": "no-store",
    Pragma: "no-cache",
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
      "Too many requests; please try again later",
      { "Retry-After": String(res.retryAfterSec) }
    );
  }
}

export async function readJsonBody(
  request: Request,
  maxBytes = MAX_AUTH_BODY_BYTES,
  allowEmpty = false
): Promise<Record<string, unknown>> {
  const contentLengthHeader = request.headers.get("content-length");
  if (contentLengthHeader !== null) {
    const contentLength = Number(contentLengthHeader);
    if (!Number.isFinite(contentLength) || contentLength < 0) {
      throw new HttpError(400, "invalid_content_length", "Invalid Content-Length header");
    }
    if (contentLength > maxBytes) {
      throw new HttpError(413, "payload_too_large", `Request body exceeds ${maxBytes} bytes`);
    }
  }

  const buf = await request.arrayBuffer();
  if (buf.byteLength > maxBytes) {
    throw new HttpError(413, "payload_too_large", `Request body exceeds ${maxBytes} bytes`);
  }
  if (buf.byteLength === 0) {
    if (allowEmpty) {
      return {};
    }
    throw new HttpError(400, "invalid_json", "Request body is required");
  }

  const text = new TextDecoder().decode(buf);
  let parsed: unknown;
  try {
    parsed = JSON.parse(text);
  } catch {
    throw new HttpError(400, "invalid_json", "Malformed JSON body");
  }

  if (typeof parsed !== "object" || parsed === null || Array.isArray(parsed)) {
    throw new HttpError(400, "invalid_json", "JSON body must be an object");
  }
  return parsed as Record<string, unknown>;
}

function sanitizeText(raw: unknown, fallback: string, maxLen: number): string {
  if (typeof raw !== "string") {
    return fallback;
  }
  const cleaned = raw.replace(/[\u0000-\u001F\u007F]/g, "").trim().slice(0, maxLen);
  return cleaned.length > 0 ? cleaned : fallback;
}

function validateLoopbackCallbackUri(uri: unknown): string {
  if (typeof uri !== "string" || uri.length > 128) {
    throw new HttpError(400, "invalid_callback_uri", "callback_uri must be a loopback HTTP /callback URI");
  }
  const match = LOOPBACK_CALLBACK_RE.exec(uri);
  if (!match) {
    throw new HttpError(
      400,
      "invalid_callback_uri",
      "callback_uri must match http://127.0.0.1:<port>/callback or http://[::1]:<port>/callback"
    );
  }
  const port = Number(match[2]);
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    throw new HttpError(400, "invalid_callback_uri", "callback_uri port out of range");
  }
  const parsed = new URL(uri);
  if (parsed.pathname !== "/callback" || parsed.search !== "" || parsed.hash !== "") {
    throw new HttpError(400, "invalid_callback_uri", "callback_uri must not contain query or fragment");
  }
  return uri;
}

function generateUserCode(): string {
  const bytes = new Uint8Array(8);
  crypto.getRandomValues(bytes);
  let raw = "";
  for (let i = 0; i < 8; i++) {
    raw += CROCKFORD_USER_CODE_ALPHABET[bytes[i]! % CROCKFORD_USER_CODE_ALPHABET.length]!;
  }
  return `${raw.slice(0, 4)}-${raw.slice(4, 8)}`;
}

export async function authenticateRequest(request: Request, env: Env): Promise<AuthContext> {
  const authHeader = request.headers.get("authorization");
  if (!authHeader || !authHeader.startsWith("Bearer ")) {
    throw new HttpError(401, "unauthorized", "Missing Bearer token");
  }
  const token = authHeader.slice(7).trim();
  if (!token) {
    throw new HttpError(401, "unauthorized", "Missing Bearer token");
  }

  const secret = getJwtSigningKey(env);
  const claims = await verifyJwt(token, secret);
  if (!claims) {
    throw new HttpError(401, "invalid_token", "Invalid or expired access token");
  }

  const nowMs = Date.now();
  const row = await env.DB.prepare(
    `SELECT s.id AS session_id, s.revoked_at AS session_revoked_at, s.expires_at,
            d.revoked_at AS device_revoked_at
     FROM sessions s
     JOIN devices d ON d.id = s.device_id
     WHERE s.id = ? AND s.user_id = ? AND s.device_id = ?`
  )
    .bind(claims.sid, claims.sub, claims.did)
    .first<{
      session_id: string;
      session_revoked_at: number | null;
      expires_at: number;
      device_revoked_at: number | null;
    }>();

  recordQuotaUsage({ d1_reads_est: 1 });

  if (!row || row.session_revoked_at !== null || row.device_revoked_at !== null || row.expires_at <= nowMs) {
    throw new HttpError(401, "session_revoked", "Session has been revoked or expired");
  }

  return {
    userId: claims.sub,
    sessionId: claims.sid,
    deviceId: claims.did,
    claims,
  };
}

async function createSessionForUser(
  env: Env,
  user: UserDto,
  deviceName: string,
  platform: string
): Promise<{
  access_token: string;
  token_type: "Bearer";
  expires_in: number;
  refresh_token: string;
  user: UserDto;
  device: DeviceDto;
}> {
  const nowMs = Date.now();
  const deviceId = randomUuid();
  const sessionId = randomUuid();
  const refreshToken = randomBase64Url(32);
  const refreshHash = await sha256Hex(refreshToken);

  await env.DB.batch([
    env.DB.prepare(
      `INSERT INTO devices (id, user_id, device_name, platform, last_seen_at, revoked_at)
       VALUES (?, ?, ?, ?, ?, NULL)`
    ).bind(deviceId, user.id, deviceName, platform, nowMs),
    env.DB.prepare(
      `INSERT INTO sessions (id, user_id, device_id, refresh_hash, expires_at, revoked_at, created_at)
       VALUES (?, ?, ?, ?, ?, NULL, ?)`
    ).bind(sessionId, user.id, deviceId, refreshHash, nowMs + REFRESH_TOKEN_TTL_MS, nowMs),
  ]);
  recordQuotaUsage({ d1_writes_est: 2 });

  const secret = getJwtSigningKey(env);
  const jwt = await signJwt(
    { sub: user.id, sid: sessionId, did: deviceId },
    secret,
    ACCESS_TOKEN_TTL_SEC
  );

  return {
    access_token: jwt.token,
    token_type: "Bearer",
    expires_in: ACCESS_TOKEN_TTL_SEC,
    refresh_token: refreshToken,
    user,
    device: {
      id: deviceId,
      device_name: deviceName,
      platform,
    },
  };
}

async function resolveOrLinkOAuthIdentity(
  env: Env,
  identity: VerifiedOAuthIdentity,
  linkUserId: string | null,
  switchAccount: boolean
): Promise<string> {
  const nowMs = Date.now();
  const emailHash = identity.email ? await sha256Hex(identity.email.toLowerCase()) : null;

  const existingLink = await env.DB.prepare(
    `SELECT user_id FROM oauth_links WHERE provider = ? AND provider_sub = ?`
  )
    .bind(identity.provider, identity.providerSub)
    .first<{ user_id: string }>();
  recordQuotaUsage({ d1_reads_est: 1 });

  if (linkUserId) {
    // Verify linkUserId still exists
    const linkUser = await env.DB.prepare(
      `SELECT id, handle, display_name, is_guest FROM users WHERE id = ?`
    )
      .bind(linkUserId)
      .first<{ id: string; handle: string; display_name: string; is_guest: number }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (!linkUser) {
      throw new HttpError(401, "unauthorized", "Linking user account no longer exists");
    }

    if (existingLink && existingLink.user_id !== linkUserId) {
      if (!switchAccount) {
        throw new HttpError(
          409,
          "account_already_linked",
          "This provider account is already linked to a different Tetris account."
        );
      }
      return existingLink.user_id;
    }

    if (!existingLink && identity.provider === "google" && await env.DB.prepare(
      "SELECT 1 FROM oauth_links WHERE user_id=? AND provider='google'"
    ).bind(linkUserId).first()) {
      throw new HttpError(409, "drive_identity_mismatch", "Reconnect the original Google account.");
    }

    if (!existingLink) {
      const nextDisplayName =
        linkUser.display_name === "Guest"
          ? sanitizeText(identity.displayName, "Player", 32)
          : linkUser.display_name;
      const nextHandle = linkUser.handle.startsWith("guest_")
        ? `player_${randomHex(5)}`
        : linkUser.handle;

      await env.DB.batch([
        env.DB.prepare(
          `INSERT INTO oauth_links (provider, provider_sub, user_id, email_hash, linked_at)
           VALUES (?, ?, ?, ?, ?)`
        ).bind(identity.provider, identity.providerSub, linkUserId, emailHash, nowMs),
        env.DB.prepare(
          `UPDATE users SET is_guest = 0, handle = ?, display_name = ? WHERE id = ?`
        ).bind(nextHandle, nextDisplayName, linkUserId),
      ]);
      recordQuotaUsage({ d1_writes_est: 2 });
    }
    return linkUserId;
  }

  if (existingLink) {
    return existingLink.user_id;
  }

  // Create new non-guest user + oauth_link
  const newUserId = randomUuid();
  const displayName = sanitizeText(identity.displayName, "Player", 32);
  const handle = `player_${randomHex(5)}`;

  await env.DB.batch([
    env.DB.prepare(
      `INSERT INTO users (id, handle, display_name, is_guest, privacy_flags, created_at)
       VALUES (?, ?, ?, 0, 0, ?)`
    ).bind(newUserId, handle, displayName, nowMs),
    env.DB.prepare(
      `INSERT INTO oauth_links (provider, provider_sub, user_id, email_hash, linked_at)
       VALUES (?, ?, ?, ?, ?)`
    ).bind(identity.provider, identity.providerSub, newUserId, emailHash, nowMs),
  ]);
  recordQuotaUsage({ d1_writes_est: 2 });

  return newUserId;
}

async function getLinkedProviders(
  env: Env,
  userId: string
): Promise<OAuthProvider[]> {
  const rows = await env.DB.prepare(
    `SELECT provider FROM oauth_links WHERE user_id = ? ORDER BY linked_at ASC`
  )
    .bind(userId)
    .all<{ provider: string }>();
  recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });

  const out: OAuthProvider[] = [];
  for (const r of rows.results) {
    if (r.provider === "google" || r.provider === "github" || r.provider === "discord") {
      if (!out.includes(r.provider)) {
        out.push(r.provider);
      }
    }
  }
  return out;
}

async function getUserDto(env: Env, userId: string): Promise<UserDto> {
  const row = await env.DB.prepare(
    `SELECT id, handle, display_name, is_guest FROM users WHERE id = ?`
  )
    .bind(userId)
    .first<{ id: string; handle: string; display_name: string; is_guest: number }>();
  recordQuotaUsage({ d1_reads_est: 1 });

  if (!row) {
    throw new HttpError(404, "user_not_found", "User account not found");
  }
  const linked_providers = await getLinkedProviders(env, row.id);
  return {
    id: row.id,
    handle: row.handle,
    display_name: row.display_name,
    is_guest: row.is_guest !== 0,
    linked_providers,
  };
}

export async function handleAuthRoute(
  request: Request,
  env: Env,
  url: URL
): Promise<Response | null> {
  const path = url.pathname;
  const method = request.method.toUpperCase();
  const ip = getClientIp(request);

  if (path === "/auth/providers" && method === "GET") {
    const providers: OAuthProvider[] = ["google", "github", "discord"];
    return authJson({
      providers: providers.filter(p => hasRealProviderConfig(env, p) || isMockOAuthEnabled(env)),
    });
  }

  // POST /auth/guest
  if (path === "/auth/guest" && method === "POST") {
    enforceRateLimit(`auth:ip:${ip}`, 15, 60_000);
    const body = await readJsonBody(request, MAX_AUTH_BODY_BYTES, true);
    const deviceName = sanitizeText(body.device_name, "Desktop Client", 64);
    const platform = sanitizeText(body.platform, "unknown", 32);
    const displayName = sanitizeText(body.display_name, "Guest", 32);

    const userId = randomUuid();
    const handle = `guest_${randomHex(5)}`;
    const nowMs = Date.now();

    await env.DB.prepare(
      `INSERT INTO users (id, handle, display_name, is_guest, privacy_flags, created_at)
       VALUES (?, ?, ?, 1, 0, ?)`
    )
      .bind(userId, handle, displayName, nowMs)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });

    const session = await createSessionForUser(
      env,
      {
        id: userId,
        handle,
        display_name: displayName,
        is_guest: true,
        linked_providers: [],
      },
      deviceName,
      platform
    );
    return authJson(session, 201);
  }

  // POST /auth/oauth/start
  if (path === "/auth/oauth/start" && method === "POST") {
    enforceRateLimit(`auth:ip:${ip}`, 15, 60_000);

    let linkUserId: string | null = null;
    if (request.headers.has("authorization")) {
      const auth = await authenticateRequest(request, env);
      linkUserId = auth.userId;
    }

    const body = await readJsonBody(request);
    if (!isValidProvider(body.provider)) {
      throw new HttpError(400, "invalid_provider", "provider must be google, github, or discord");
    }
    const provider: OAuthProvider = body.provider;

    if (
      body.code_challenge_method !== undefined &&
      body.code_challenge_method !== "S256"
    ) {
      throw new HttpError(400, "invalid_request", "Only S256 code_challenge_method is supported");
    }
    if (typeof body.code_challenge !== "string" || !isValidPkceChallenge(body.code_challenge)) {
      throw new HttpError(400, "invalid_code_challenge", "Invalid PKCE S256 code_challenge");
    }
    const callbackUri = validateLoopbackCallbackUri(body.callback_uri);

    const state = randomBase64Url(24);
    const expiresAt = Date.now() + OAUTH_STATE_TTL_MS;
    // Validate provider configuration before allocating any D1 state.
    const workerOrigin = url.origin;
    const redirectUri = new URL("/auth/oauth/callback", workerOrigin).toString();
    const authorizeUrl = buildAuthorizeUrl(env, workerOrigin, provider, state, redirectUri);

    await env.DB.prepare(
      `INSERT INTO oauth_states (
        state, provider, code_challenge, callback_uri, link_user_id, expires_at, consumed_at
      ) VALUES (?, ?, ?, ?, ?, ?, NULL)`
    )
      .bind(state, provider, body.code_challenge, callbackUri, linkUserId, expiresAt)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });

    return authJson({
      authorize_url: authorizeUrl,
      state,
      expires_in: Math.floor(OAUTH_STATE_TTL_MS / 1000),
    });
  }

  // GET /auth/oauth/callback
  if (path === "/auth/oauth/callback" && method === "GET") {
    enforceRateLimit(`auth:ip:${ip}`, 30, 60_000);
    const state = url.searchParams.get("state");
    const code = url.searchParams.get("code");
    const oauthError = url.searchParams.get("error");
    const switchAccount = url.searchParams.get("switch_account") === "true";

    if (!state || state.length < 16 || state.length > 128) {
      throw new HttpError(400, "invalid_state", "Missing or malformed OAuth state");
    }

    const nowMs = Date.now();
    const stateRow = await env.DB.prepare(
      `SELECT state, provider, code_challenge, callback_uri, link_user_id,
              exchange_code_hash, expires_at, consumed_at
       FROM oauth_states
       WHERE state = ?`
    )
      .bind(state)
      .first<{
        state: string;
        provider: string;
        code_challenge: string;
        callback_uri: string;
        link_user_id: string | null;
        exchange_code_hash: string | null;
        expires_at: number;
        consumed_at: number | null;
      }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (
      !stateRow ||
      stateRow.consumed_at !== null ||
      stateRow.exchange_code_hash !== null ||
      stateRow.expires_at <= nowMs
    ) {
      throw new HttpError(400, "invalid_state", "OAuth state is invalid, expired, or already used");
    }

    if (!isValidProvider(stateRow.provider)) {
      throw new HttpError(400, "invalid_provider", "Invalid provider in OAuth state");
    }

    const deviceFlow = stateRow.callback_uri === "urn:ietf:wg:oauth:2.0:oob";
    const callbackTarget = deviceFlow ? null : new URL(validateLoopbackCallbackUri(stateRow.callback_uri));

    if (oauthError) {
      if (deviceFlow) await claimDeviceCallback(request, env, url, state);
      await env.DB.prepare(
        `UPDATE oauth_states SET consumed_at = ? WHERE state = ? AND consumed_at IS NULL`
      )
        .bind(nowMs, state)
        .run();
      recordQuotaUsage({ d1_writes_est: 1 });

      if (!callbackTarget) return devicePage(url, "Sign-in cancelled. Return to your device.", state);
      callbackTarget.searchParams.set("error", oauthError.slice(0, 64));
      callbackTarget.searchParams.set("state", state);
      return new Response(null, {
        status: 302,
        headers: {
          Location: callbackTarget.toString(),
          "Cache-Control": "no-store",
          "X-Content-Type-Options": "nosniff",
        },
      });
    }

    if (!code || code.length === 0 || code.length > 2048) {
      throw new HttpError(400, "missing_code", "Authorization code is required");
    }

    if (deviceFlow) await claimDeviceCallback(request, env, url, state);
    const workerRedirectUri = new URL("/auth/oauth/callback", url.origin).toString();
    let authorizedUserId: string;
    try {
      const identity = await exchangeProviderCode(
        env,
        stateRow.provider,
        code,
        workerRedirectUri
      );
      authorizedUserId = await resolveOrLinkOAuthIdentity(
        env,
        identity,
        stateRow.link_user_id,
        deviceFlow ? false : switchAccount
      );
      if (identity.provider === "google" && identity.driveRefresh) {
        await saveGrant(env, authorizedUserId, identity.providerSub, identity.driveRefresh);
      }
    } catch (err) {
      await env.DB.prepare(
        `UPDATE oauth_states SET consumed_at = ? WHERE state = ? AND consumed_at IS NULL`
      )
        .bind(nowMs, state)
        .run();
      recordQuotaUsage({ d1_writes_est: 1 });
      throw err;
    }

    if (!callbackTarget) {
      const approval = await env.DB.prepare(
        `UPDATE oauth_states SET authorized_user_id = ? WHERE state = ?
         AND consumed_at IS NULL AND authorized_user_id IS NULL AND expires_at > ?`
      ).bind(authorizedUserId, state, Date.now()).run();
      recordQuotaUsage({ d1_writes_est: 1 });
      if (approval.meta.changes !== 1) {
        throw new HttpError(400, "invalid_state", "Device authorization expired");
      }
      return devicePage(url, "Device approved. Return to the game to finish signing in.", state);
    }

    const exchangeCode = randomBase64Url(32);
    const exchangeCodeHash = await sha256Hex(exchangeCode);
    const exchangeExpiresAt = nowMs + EXCHANGE_CODE_TTL_MS;

    const updateRes = await env.DB.prepare(
      `UPDATE oauth_states
       SET exchange_code_hash = ?, authorized_user_id = ?, expires_at = ?
       WHERE state = ? AND consumed_at IS NULL AND exchange_code_hash IS NULL AND expires_at > ?`
    )
      .bind(exchangeCodeHash, authorizedUserId, exchangeExpiresAt, state, nowMs)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });

    if ((updateRes.meta.changes ?? 0) !== 1) {
      throw new HttpError(409, "state_replay", "OAuth state was already consumed");
    }

    // Redirect back to loopback with ONLY single-use opaque exchange_code + state (NO tokens!)
    callbackTarget.searchParams.set("code", exchangeCode);
    callbackTarget.searchParams.set("state", state);

    return new Response(null, {
      status: 302,
      headers: {
        Location: callbackTarget.toString(),
        "Cache-Control": "no-store",
        Pragma: "no-cache",
        "X-Content-Type-Options": "nosniff",
      },
    });
  }

  // POST /auth/oauth/exchange
  if (path === "/auth/oauth/exchange" && method === "POST") {
    enforceRateLimit(`auth:ip:${ip}`, 15, 60_000);
    const body = await readJsonBody(request);
    if (typeof body.exchange_code !== "string" || body.exchange_code.length < 16) {
      throw new HttpError(400, "invalid_grant", "exchange_code is required");
    }
    if (typeof body.code_verifier !== "string" || body.code_verifier.length < 43) {
      throw new HttpError(400, "invalid_grant", "code_verifier is required");
    }

    const deviceName = sanitizeText(body.device_name, "Desktop Client", 64);
    const platform = sanitizeText(body.platform, "unknown", 32);

    const exchangeCodeHash = await sha256Hex(body.exchange_code);
    const nowMs = Date.now();

    const stateRow = await env.DB.prepare(
      `SELECT state, code_challenge, authorized_user_id, expires_at, consumed_at
       FROM oauth_states
       WHERE exchange_code_hash = ?`
    )
      .bind(exchangeCodeHash)
      .first<{
        state: string;
        code_challenge: string;
        authorized_user_id: string | null;
        expires_at: number;
        consumed_at: number | null;
      }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (
      !stateRow ||
      stateRow.consumed_at !== null ||
      stateRow.expires_at <= nowMs ||
      !stateRow.authorized_user_id
    ) {
      throw new HttpError(401, "invalid_grant", "Invalid, expired, or already used exchange_code");
    }

    const pkceValid = await verifyPkceS256(body.code_verifier, stateRow.code_challenge);
    if (!pkceValid) {
      throw new HttpError(401, "invalid_grant", "PKCE verification failed");
    }

    const consumeRes = await env.DB.prepare(
      `UPDATE oauth_states
       SET consumed_at = ?
       WHERE state = ? AND consumed_at IS NULL AND expires_at > ?`
    )
      .bind(nowMs, stateRow.state, nowMs)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });

    if ((consumeRes.meta.changes ?? 0) !== 1) {
      throw new HttpError(401, "invalid_grant", "exchange_code has already been consumed");
    }

    const user = await getUserDto(env, stateRow.authorized_user_id);
    const session = await createSessionForUser(env, user, deviceName, platform);
    return authJson(session, 200);
  }

  if (path === "/auth/device/verify" && (method === "GET" || method === "POST")) {
    enforceRateLimit(`auth:verify:${ip}`, 15, 60_000);
    return method === "GET" ? devicePage(url) : beginDeviceApproval(request, env, url);
  }

  // POST /auth/device/start
  if (path === "/auth/device/start" && method === "POST") {
    enforceRateLimit(`auth:ip:${ip}`, 15, 60_000);

    let linkUserId: string | null = null;
    if (request.headers.has("authorization")) {
      const auth = await authenticateRequest(request, env);
      linkUserId = auth.userId;
    }

    const body = await readJsonBody(request);
    if (!isValidProvider(body.provider)) {
      throw new HttpError(400, "invalid_provider", "provider must be google, github, or discord");
    }

    if (!isMockOAuthEnabled(env) && !hasRealProviderConfig(env, body.provider)) {
      throw new HttpError(503, "provider_not_configured", `OAuth provider '${body.provider}' is not configured`);
    }
    const state = randomBase64Url(24);
    const deviceCode = randomBase64Url(32);
    const deviceCodeHash = await sha256Hex(deviceCode);
    const userCode = generateUserCode();
    const expiresAt = Date.now() + DEVICE_CODE_TTL_MS;

    await env.DB.prepare(
      `INSERT INTO oauth_states (
        state, provider, code_challenge, callback_uri, link_user_id,
        device_code, user_code, expires_at, consumed_at
      ) VALUES (?, ?, 'device_flow', 'urn:ietf:wg:oauth:2.0:oob', ?, ?, ?, ?, NULL)`
    )
      .bind(state, body.provider, linkUserId, deviceCodeHash, userCode, expiresAt)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });

    const verificationUri = new URL("/auth/device/verify", url.origin).toString();

    return authJson({
      device_code: deviceCode,
      user_code: userCode,
      verification_uri: verificationUri,
      expires_in: Math.floor(DEVICE_CODE_TTL_MS / 1000),
      interval: 5,
    });
  }

  // POST /auth/device/poll
  if (path === "/auth/device/poll" && method === "POST") {
    enforceRateLimit(`auth:poll:ip:${ip}`, 30, 60_000);
    const body = await readJsonBody(request);
    if (typeof body.device_code !== "string" || body.device_code.length < 16) {
      throw new HttpError(400, "invalid_request", "device_code is required");
    }

    const deviceName = sanitizeText(body.device_name, "Desktop Client", 64);
    const platform = sanitizeText(body.platform, "unknown", 32);

    const deviceCodeHash = await sha256Hex(body.device_code);
    const nowMs = Date.now();

    const row = await env.DB.prepare(
      `SELECT state, authorized_user_id, expires_at, consumed_at
       FROM oauth_states
       WHERE device_code = ?`
    )
      .bind(deviceCodeHash)
      .first<{
        state: string;
        authorized_user_id: string | null;
        expires_at: number;
        consumed_at: number | null;
      }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (!row || row.consumed_at !== null) {
      throw new HttpError(400, "invalid_grant", "Invalid or already consumed device_code");
    }
    if (row.expires_at <= nowMs) {
      throw new HttpError(400, "expired_token", "Device authorization code has expired");
    }
    if (!row.authorized_user_id) {
      return authJson({ error: "authorization_pending", interval: 5 }, 400);
    }

    const consumeRes = await env.DB.prepare(
      `UPDATE oauth_states
       SET consumed_at = ?
       WHERE state = ? AND consumed_at IS NULL AND expires_at > ?`
    )
      .bind(nowMs, row.state, nowMs)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });

    if ((consumeRes.meta.changes ?? 0) !== 1) {
      throw new HttpError(400, "invalid_grant", "Device authorization code already consumed");
    }

    const user = await getUserDto(env, row.authorized_user_id);
    const session = await createSessionForUser(env, user, deviceName, platform);
    return authJson(session, 200);
  }

  // POST /auth/refresh
  if (path === "/auth/refresh" && method === "POST") {
    enforceRateLimit(`auth:ip:${ip}`, 15, 60_000);
    const body = await readJsonBody(request);
    if (typeof body.refresh_token !== "string" || body.refresh_token.length < 16) {
      throw new HttpError(400, "invalid_request", "refresh_token is required");
    }

    const oldHash = await sha256Hex(body.refresh_token);
    const nowMs = Date.now();

    const row = await env.DB.prepare(
      `SELECT s.id AS session_id, s.user_id, s.device_id, s.expires_at, s.revoked_at AS session_revoked_at,
              d.device_name, d.platform, d.revoked_at AS device_revoked_at,
              u.handle, u.display_name, u.is_guest
       FROM sessions s
       JOIN devices d ON d.id = s.device_id
       JOIN users u ON u.id = s.user_id
       WHERE s.refresh_hash = ?`
    )
      .bind(oldHash)
      .first<{
        session_id: string;
        user_id: string;
        device_id: string;
        expires_at: number;
        session_revoked_at: number | null;
        device_name: string;
        platform: string;
        device_revoked_at: number | null;
        handle: string;
        display_name: string;
        is_guest: number;
      }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (
      !row ||
      row.session_revoked_at !== null ||
      row.device_revoked_at !== null ||
      row.expires_at <= nowMs
    ) {
      throw new HttpError(401, "invalid_grant", "Refresh token is invalid, revoked, or expired");
    }

    const newRefreshToken = randomBase64Url(32);
    const newRefreshHash = await sha256Hex(newRefreshToken);
    const newExpiresAt = nowMs + REFRESH_TOKEN_TTL_MS;

    const rotateRes = await env.DB.prepare(
      `UPDATE sessions
       SET refresh_hash = ?, expires_at = ?
       WHERE id = ? AND refresh_hash = ? AND revoked_at IS NULL`
    )
      .bind(newRefreshHash, newExpiresAt, row.session_id, oldHash)
      .run();

    if ((rotateRes.meta.changes ?? 0) !== 1) {
      throw new HttpError(401, "invalid_grant", "Refresh token was already rotated");
    }

    await env.DB.prepare(`UPDATE devices SET last_seen_at = ? WHERE id = ?`)
      .bind(nowMs, row.device_id)
      .run();
    recordQuotaUsage({ d1_writes_est: 2 });

    const secret = getJwtSigningKey(env);
    const jwt = await signJwt(
      { sub: row.user_id, sid: row.session_id, did: row.device_id },
      secret,
      ACCESS_TOKEN_TTL_SEC
    );

    const linkedProviders = await getLinkedProviders(env, row.user_id);
    return authJson({
      access_token: jwt.token,
      token_type: "Bearer",
      expires_in: ACCESS_TOKEN_TTL_SEC,
      refresh_token: newRefreshToken,
      user: {
        id: row.user_id,
        handle: row.handle,
        display_name: row.display_name,
        is_guest: row.is_guest !== 0,
        linked_providers: linkedProviders,
      },
      device: {
        id: row.device_id,
        device_name: row.device_name,
        platform: row.platform,
      },
    });
  }

  // GET /auth/me (read route -> in-isolate rate limiting only)
  if (path === "/auth/me" && method === "GET") {
    enforceRateLimit(`read:ip:${ip}`, 60, 60_000);
    const auth = await authenticateRequest(request, env);
    const user = await getUserDto(env, auth.userId);
    return authJson({ user });
  }

  // POST /auth/logout
  if (path === "/auth/logout" && method === "POST") {
    enforceRateLimit(`auth:ip:${ip}`, 30, 60_000);
    const auth = await authenticateRequest(request, env);
    const nowMs = Date.now();
    await env.DB.prepare(
      `UPDATE sessions SET revoked_at = ? WHERE id = ? AND user_id = ? AND revoked_at IS NULL`
    )
      .bind(nowMs, auth.sessionId, auth.userId)
      .run();
    recordQuotaUsage({ d1_writes_est: 1 });
    return authJson({ ok: true });
  }

  // GET /auth/devices (read route -> in-isolate rate limiting only, 0 D1 rate ops)
  if (path === "/auth/devices" && method === "GET") {
    enforceRateLimit(`read:ip:${ip}`, 60, 60_000);
    const auth = await authenticateRequest(request, env);

    const rows = await env.DB.prepare(
      `SELECT id, device_name, platform, last_seen_at, revoked_at
       FROM devices
       WHERE user_id = ?
       ORDER BY last_seen_at DESC`
    )
      .bind(auth.userId)
      .all<{
        id: string;
        device_name: string;
        platform: string;
        last_seen_at: number;
        revoked_at: number | null;
      }>();
    recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });

    const devices: DeviceDto[] = rows.results.map((r) => ({
      id: r.id,
      device_name: r.device_name,
      platform: r.platform,
      last_seen_at: r.last_seen_at,
      revoked_at: r.revoked_at,
      is_current: r.id === auth.deviceId,
    }));

    return authJson({ devices });
  }

  // DELETE /auth/devices/:deviceId
  if (path.startsWith("/auth/devices/") && method === "DELETE") {
    enforceRateLimit(`auth:ip:${ip}`, 30, 60_000);
    const auth = await authenticateRequest(request, env);
    let targetDeviceId: string;
    try {
      targetDeviceId = decodeURIComponent(path.slice("/auth/devices/".length));
    } catch {
      throw new HttpError(400, "invalid_device_id", "Invalid device ID");
    }
    if (!targetDeviceId || targetDeviceId.includes("/")) {
      throw new HttpError(400, "invalid_device_id", "Invalid device ID");
    }

    const existing = await env.DB.prepare(
      `SELECT id FROM devices WHERE id = ? AND user_id = ?`
    )
      .bind(targetDeviceId, auth.userId)
      .first<{ id: string }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (!existing) {
      throw new HttpError(404, "device_not_found", "Device not found");
    }

    const nowMs = Date.now();
    await env.DB.batch([
      env.DB.prepare(
        `UPDATE devices SET revoked_at = COALESCE(revoked_at, ?) WHERE id = ? AND user_id = ?`
      ).bind(nowMs, targetDeviceId, auth.userId),
      env.DB.prepare(
        `UPDATE sessions SET revoked_at = COALESCE(revoked_at, ?) WHERE device_id = ? AND user_id = ?`
      ).bind(nowMs, targetDeviceId, auth.userId),
    ]);
    recordQuotaUsage({ d1_writes_est: 2 });

    return authJson({ ok: true, revoked_device_id: targetDeviceId });
  }

  // DELETE /auth/account
  if (path === "/auth/account" && method === "DELETE") {
    enforceRateLimit(`auth:ip:${ip}`, 15, 60_000);
    const auth = await authenticateRequest(request, env);

    await purgeDrive(env, auth.userId);
    await purgeExternalUserData(env, auth.userId);

    await env.DB.batch([
      env.DB.prepare(`DELETE FROM oauth_states WHERE authorized_user_id = ?`).bind(auth.userId),
      // Explicit deletion must leave nothing for the inactivity archive trigger.
      env.DB.prepare(`DELETE FROM leaderboard_entries WHERE user_id = ?`).bind(auth.userId),
      env.DB.prepare(`DELETE FROM users WHERE id = ?`).bind(auth.userId),
    ]);
    recordQuotaUsage({ d1_writes_est: 3 });

    return authJson({ ok: true, deleted_user_id: auth.userId });
  }

  // Mock OAuth endpoints — STRICTLY gated by MOCK_OAUTH_ENABLED === "true"
  if (path.startsWith("/auth/mock/")) {
    if (!isMockOAuthEnabled(env)) {
      throw new HttpError(404, "not_found", "Not found");
    }

    if (path === "/auth/mock/authorize" && method === "GET") {
      const providerParam = url.searchParams.get("provider");
      const state = url.searchParams.get("state") ?? "";
      const redirectUri = url.searchParams.get("redirect_uri") ?? "";
      if (!isValidProvider(providerParam)) {
        throw new HttpError(400, "invalid_provider", "Invalid mock provider");
      }
      if (!redirectUri) {
        throw new HttpError(400, "invalid_request", "redirect_uri is required");
      }
      const parsedRedirect = new URL(redirectUri);
      if (parsedRedirect.origin !== url.origin || parsedRedirect.pathname !== "/auth/oauth/callback") {
        throw new HttpError(400, "invalid_redirect_uri", "Mock redirect_uri must target /auth/oauth/callback");
      }

      const sub = url.searchParams.get("sub") || `mock_${providerParam}_user_1`;
      const email = url.searchParams.get("email") || `${sub}@mock.local`;
      const displayName = url.searchParams.get("name") || `Mock ${providerParam} Player`;
      const emailVerified = url.searchParams.get("email_verified") !== "false";
      const switchAccount = url.searchParams.get("switch_account") === "true";

      const code = issueMockAuthorizationCode({
        provider: providerParam,
        sub,
        email,
        emailVerified,
        displayName,
      });

      parsedRedirect.searchParams.set("code", code);
      parsedRedirect.searchParams.set("state", state);
      if (switchAccount) {
        parsedRedirect.searchParams.set("switch_account", "true");
      }

      return new Response(null, {
        status: 302,
        headers: {
          Location: parsedRedirect.toString(),
          "Cache-Control": "no-store",
        },
      });
    }

    if (path === "/auth/mock/token" && method === "POST") {
      const body = await readJsonBody(request);
      if (typeof body.code !== "string") {
        throw new HttpError(400, "invalid_request", "code is required");
      }
      const exchanged = exchangeMockToken(body.code);
      if (!exchanged) {
        throw new HttpError(401, "invalid_grant", "Invalid or expired mock code");
      }
      return authJson({
        access_token: exchanged.access_token,
        token_type: "Bearer",
        expires_in: 300,
      });
    }

    if (path === "/auth/mock/userinfo" && method === "GET") {
      const authHeader = request.headers.get("authorization") ?? "";
      if (!authHeader.startsWith("Bearer ")) {
        throw new HttpError(401, "unauthorized", "Missing Bearer token");
      }
      const info = getMockUserInfo(authHeader.slice(7).trim());
      if (!info) {
        throw new HttpError(401, "invalid_token", "Invalid mock access token");
      }
      return authJson({
        sub: info.sub,
        email: info.email,
        email_verified: info.emailVerified,
        name: info.displayName,
      });
    }

    if (path === "/auth/mock/device-approve" && method === "POST") {
      const body = await readJsonBody(request);
      if (typeof body.user_code !== "string" || body.user_code.length < 4) {
        throw new HttpError(400, "invalid_request", "user_code is required");
      }
      const userCode = body.user_code.trim().toUpperCase();
      const switchAccount = body.switch_account === true;
      const nowMs = Date.now();

      const stateRow = await env.DB.prepare(
        `SELECT state, provider, link_user_id, authorized_user_id, expires_at, consumed_at
         FROM oauth_states
         WHERE user_code = ?`
      )
        .bind(userCode)
        .first<{
          state: string;
          provider: string;
          link_user_id: string | null;
          authorized_user_id: string | null;
          expires_at: number;
          consumed_at: number | null;
        }>();
      recordQuotaUsage({ d1_reads_est: 1 });

      if (
        !stateRow ||
        stateRow.consumed_at !== null ||
        stateRow.authorized_user_id !== null ||
        stateRow.expires_at <= nowMs
      ) {
        throw new HttpError(400, "invalid_grant", "user_code is invalid, already approved, or expired");
      }
      if (!isValidProvider(stateRow.provider)) {
        throw new HttpError(400, "invalid_provider", "Invalid provider");
      }

      const sub =
        typeof body.provider_sub === "string" && body.provider_sub.length > 0
          ? body.provider_sub
          : `mock_${stateRow.provider}_device_user_1`;
      const email =
        typeof body.email === "string" && body.email.length > 0
          ? body.email
          : `${sub}@mock.local`;
      const displayName =
        typeof body.display_name === "string" && body.display_name.length > 0
          ? body.display_name
          : `Mock ${stateRow.provider} Player`;

      const authorizedUserId = await resolveOrLinkOAuthIdentity(
        env,
        {
          provider: stateRow.provider,
          providerSub: sub,
          email,
          emailVerified: true,
          displayName,
        },
        stateRow.link_user_id,
        switchAccount
      );

      const approveRes = await env.DB.prepare(
        `UPDATE oauth_states
         SET authorized_user_id = ?
         WHERE state = ? AND consumed_at IS NULL AND authorized_user_id IS NULL`
      )
        .bind(authorizedUserId, stateRow.state)
        .run();
      recordQuotaUsage({ d1_writes_est: 1 });

      if ((approveRes.meta.changes ?? 0) !== 1) {
        throw new HttpError(409, "already_approved", "Device authorization code was already approved");
      }

      return authJson({ approved: true, user_code: userCode });
    }
  }

  return null;
}
