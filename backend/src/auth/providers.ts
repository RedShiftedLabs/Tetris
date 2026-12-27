import { DRIVE_SCOPE } from "../drive";
import { base64UrlDecode, randomBase64Url } from "../crypto";
import { Env, HttpError, OAuthProvider } from "../types";

export interface VerifiedOAuthIdentity {
  provider: OAuthProvider;
  driveRefresh?: string;
  providerSub: string;
  email: string | null;
  emailVerified: boolean;
  displayName: string;
}

interface MockAuthCodeRecord {
  provider: OAuthProvider;
  sub: string;
  email: string;
  emailVerified: boolean;
  displayName: string;
  expiresAt: number;
}

const MAX_MOCK_CODES = 1024;
const mockAuthCodes = new Map<string, MockAuthCodeRecord>();
const mockAccessTokens = new Map<string, MockAuthCodeRecord>();

export function resetMockOAuthState(): void {
  mockAuthCodes.clear();
  mockAccessTokens.clear();
}

export function isValidProvider(value: unknown): value is OAuthProvider {
  return value === "google" || value === "github" || value === "discord";
}

export function isMockOAuthEnabled(env: Env): boolean {
  return (env.ENVIRONMENT === "development" || env.ENVIRONMENT === "test") &&
    env.MOCK_OAUTH_ENABLED === "true";
}

function getProviderCredentials(
  env: Env,
  provider: OAuthProvider
): { clientId?: string; clientSecret?: string } {
  switch (provider) {
    case "google":
      return { clientId: env.GOOGLE_CLIENT_ID, clientSecret: env.GOOGLE_CLIENT_SECRET };
    case "github":
      return { clientId: env.GITHUB_CLIENT_ID, clientSecret: env.GITHUB_CLIENT_SECRET };
    case "discord":
      return { clientId: env.DISCORD_CLIENT_ID, clientSecret: env.DISCORD_CLIENT_SECRET };
  }
}

export function hasRealProviderConfig(env: Env, provider: OAuthProvider): boolean {
  const { clientId, clientSecret } = getProviderCredentials(env, provider);
  return Boolean(clientId && clientSecret);
}

export function buildAuthorizeUrl(
  env: Env,
  workerOrigin: string,
  provider: OAuthProvider,
  state: string,
  redirectUri: string
): string {
  if (isMockOAuthEnabled(env) && !hasRealProviderConfig(env, provider)) {
    const url = new URL("/auth/mock/authorize", workerOrigin);
    url.searchParams.set("provider", provider);
    url.searchParams.set("state", state);
    url.searchParams.set("redirect_uri", redirectUri);
    return url.toString();
  }

  const { clientId, clientSecret } = getProviderCredentials(env, provider);
  if (!clientId || !clientSecret) {
    throw new HttpError(
      503,
      "provider_not_configured",
      `OAuth provider '${provider}' is not configured`
    );
  }

  switch (provider) {
    case "google": {
      const url = new URL("https://accounts.google.com/o/oauth2/v2/auth");
      url.searchParams.set("client_id", clientId);
      url.searchParams.set("redirect_uri", redirectUri);
      url.searchParams.set("response_type", "code");
      url.searchParams.set("scope", env.DRIVE_TOKEN_KEY ? "openid email profile " + DRIVE_SCOPE : "openid email profile");
      if (env.DRIVE_TOKEN_KEY) url.searchParams.set("access_type", "offline");
      url.searchParams.set("state", state);
      url.searchParams.set("prompt", env.DRIVE_TOKEN_KEY ? "consent select_account" : "select_account");
      return url.toString();
    }
    case "github": {
      const url = new URL("https://github.com/login/oauth/authorize");
      url.searchParams.set("client_id", clientId);
      url.searchParams.set("redirect_uri", redirectUri);
      url.searchParams.set("scope", "read:user user:email");
      url.searchParams.set("state", state);
      return url.toString();
    }
    case "discord": {
      const url = new URL("https://discord.com/api/oauth2/authorize");
      url.searchParams.set("client_id", clientId);
      url.searchParams.set("redirect_uri", redirectUri);
      url.searchParams.set("response_type", "code");
      url.searchParams.set("scope", "identify email");
      url.searchParams.set("state", state);
      return url.toString();
    }
  }
}

export function issueMockAuthorizationCode(record: Omit<MockAuthCodeRecord, "expiresAt">): string {
  const now = Date.now();
  if (mockAuthCodes.size >= MAX_MOCK_CODES) {
    for (const [k, v] of mockAuthCodes) {
      if (v.expiresAt <= now) {
        mockAuthCodes.delete(k);
      }
    }
    if (mockAuthCodes.size >= MAX_MOCK_CODES) {
      const firstKey = mockAuthCodes.keys().next().value;
      if (firstKey !== undefined) {
        mockAuthCodes.delete(firstKey);
      }
    }
  }

  const code = `mock_${randomBase64Url(18)}`;
  mockAuthCodes.set(code, {
    ...record,
    expiresAt: now + 5 * 60 * 1000,
  });
  return code;
}

export function exchangeMockToken(code: string): { access_token: string; record: MockAuthCodeRecord } | null {
  const record = mockAuthCodes.get(code);
  if (!record) {
    return null;
  }
  mockAuthCodes.delete(code);
  if (record.expiresAt <= Date.now()) {
    return null;
  }
  if (mockAccessTokens.size >= MAX_MOCK_CODES) {
    const firstKey = mockAccessTokens.keys().next().value;
    if (firstKey !== undefined) {
      mockAccessTokens.delete(firstKey);
    }
  }
  const accessToken = `mock_at_${randomBase64Url(18)}`;
  mockAccessTokens.set(accessToken, record);
  return { access_token: accessToken, record };
}

export function getMockUserInfo(accessToken: string): MockAuthCodeRecord | null {
  const record = mockAccessTokens.get(accessToken);
  if (!record || record.expiresAt <= Date.now()) {
    mockAccessTokens.delete(accessToken);
    return null;
  }
  return record;
}

function decodeJwtPayloadUnsafe(jwt: string): Record<string, unknown> | null {
  const parts = jwt.split(".");
  if (parts.length !== 3 || !parts[1]) {
    return null;
  }
  const bytes = base64UrlDecode(parts[1]);
  if (!bytes) {
    return null;
  }
  try {
    const parsed = JSON.parse(new TextDecoder().decode(bytes));
    if (typeof parsed === "object" && parsed !== null) {
      return parsed as Record<string, unknown>;
    }
    return null;
  } catch {
    return null;
  }
}

export async function exchangeProviderCode(
  env: Env,
  provider: OAuthProvider,
  code: string,
  redirectUri: string
): Promise<VerifiedOAuthIdentity> {
  if (isMockOAuthEnabled(env) && !hasRealProviderConfig(env, provider)) {
    const record = mockAuthCodes.get(code);
    if (!record) {
      throw new HttpError(401, "invalid_grant", "Invalid or expired mock authorization code");
    }
    mockAuthCodes.delete(code);
    if (record.expiresAt <= Date.now() || record.provider !== provider) {
      throw new HttpError(401, "invalid_grant", "Mock authorization code expired or provider mismatch");
    }
    if (!record.emailVerified) {
      throw new HttpError(403, "email_not_verified", "Provider account email is not verified");
    }
    return {
      provider,
      providerSub: record.sub,
      email: record.email,
      emailVerified: record.emailVerified,
      displayName: record.displayName,
    };
  }

  const { clientId, clientSecret } = getProviderCredentials(env, provider);
  if (!clientId || !clientSecret) {
    throw new HttpError(
      503,
      "provider_not_configured",
      `OAuth provider '${provider}' is not configured`
    );
  }

  switch (provider) {
    case "google": {
      const tokenRes = await fetch("https://oauth2.googleapis.com/token", {
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: new URLSearchParams({
          code,
          client_id: clientId,
          client_secret: clientSecret,
          redirect_uri: redirectUri,
          grant_type: "authorization_code",
        }),
      });
      if (!tokenRes.ok) {
        throw new HttpError(401, "oauth_exchange_failed", "Google token exchange failed");
      }
      const tokenJson = (await tokenRes.json()) as {
        access_token?: string;
        id_token?: string;
        scope?: string;
        refresh_token?: string;
      };
      if (!tokenJson.id_token || !tokenJson.access_token) {
        throw new HttpError(401, "oauth_exchange_failed", "Google token response incomplete");
      }

      const idClaims = decodeJwtPayloadUnsafe(tokenJson.id_token);
      const nowSec = Math.floor(Date.now() / 1000);
      if (
        !idClaims ||
        (idClaims.iss !== "https://accounts.google.com" && idClaims.iss !== "accounts.google.com") ||
        idClaims.aud !== clientId ||
        typeof idClaims.exp !== "number" ||
        idClaims.exp <= nowSec ||
        typeof idClaims.sub !== "string" ||
        idClaims.sub.length === 0
      ) {
        throw new HttpError(401, "invalid_id_token", "Google ID token claim validation failed");
      }

      const userRes = await fetch("https://openidconnect.googleapis.com/v1/userinfo", {
        headers: { Authorization: `Bearer ${tokenJson.access_token}` },
      });
      if (!userRes.ok) {
        throw new HttpError(401, "oauth_userinfo_failed", "Google userinfo lookup failed");
      }
      const userJson = (await userRes.json()) as {
        sub?: string;
        email?: string;
        email_verified?: boolean;
        name?: string;
      };
      if (userJson.sub !== idClaims.sub || userJson.email_verified !== true) {
        throw new HttpError(403, "email_not_verified", "Google email must be verified");
      }
      return {
        provider: "google",
        driveRefresh: env.DRIVE_TOKEN_KEY && tokenJson.scope?.split(" ").includes(DRIVE_SCOPE)
          ? tokenJson.refresh_token : undefined,
        providerSub: userJson.sub,
        email: userJson.email ?? null,
        emailVerified: true,
        displayName: userJson.name ?? "Player",
      };
    }

    case "github": {
      const tokenRes = await fetch("https://github.com/login/oauth/access_token", {
        method: "POST",
        headers: {
          Accept: "application/json",
          "Content-Type": "application/x-www-form-urlencoded",
        },
        body: new URLSearchParams({
          client_id: clientId,
          client_secret: clientSecret,
          code,
          redirect_uri: redirectUri,
        }),
      });
      if (!tokenRes.ok) {
        throw new HttpError(401, "oauth_exchange_failed", "GitHub token exchange failed");
      }
      const tokenJson = (await tokenRes.json()) as { access_token?: string };
      if (!tokenJson.access_token) {
        throw new HttpError(401, "oauth_exchange_failed", "GitHub access token missing");
      }

      const headers = {
        Authorization: `Bearer ${tokenJson.access_token}`,
        Accept: "application/vnd.github+json",
        "User-Agent": "TetrisOnlineBackend/1.0",
      };
      const userRes = await fetch("https://api.github.com/user", { headers });
      if (!userRes.ok) {
        throw new HttpError(401, "oauth_userinfo_failed", "GitHub user lookup failed");
      }
      const userJson = (await userRes.json()) as {
        id?: number;
        login?: string;
        name?: string;
        email?: string | null;
      };
      if (typeof userJson.id !== "number") {
        throw new HttpError(401, "oauth_userinfo_failed", "GitHub user ID missing");
      }

      const emailsRes = await fetch("https://api.github.com/user/emails", { headers });
      let verifiedEmail: string | null = null;
      if (emailsRes.ok) {
        const emails = (await emailsRes.json()) as Array<{
          email: string;
          primary: boolean;
          verified: boolean;
        }>;
        const primary = emails.find((e) => e.primary && e.verified) ?? emails.find((e) => e.verified);
        verifiedEmail = primary?.email ?? null;
      }
      if (!verifiedEmail) {
        throw new HttpError(403, "email_not_verified", "GitHub account must have a verified email");
      }

      return {
        provider: "github",
        providerSub: String(userJson.id),
        email: verifiedEmail,
        emailVerified: true,
        displayName: userJson.name || userJson.login || "Player",
      };
    }

    case "discord": {
      const tokenRes = await fetch("https://discord.com/api/oauth2/token", {
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: new URLSearchParams({
          client_id: clientId,
          client_secret: clientSecret,
          grant_type: "authorization_code",
          code,
          redirect_uri: redirectUri,
        }),
      });
      if (!tokenRes.ok) {
        throw new HttpError(401, "oauth_exchange_failed", "Discord token exchange failed");
      }
      const tokenJson = (await tokenRes.json()) as { access_token?: string };
      if (!tokenJson.access_token) {
        throw new HttpError(401, "oauth_exchange_failed", "Discord access token missing");
      }

      const userRes = await fetch("https://discord.com/api/users/@me", {
        headers: { Authorization: `Bearer ${tokenJson.access_token}` },
      });
      if (!userRes.ok) {
        throw new HttpError(401, "oauth_userinfo_failed", "Discord user lookup failed");
      }
      const userJson = (await userRes.json()) as {
        id?: string;
        username?: string;
        global_name?: string | null;
        email?: string | null;
        verified?: boolean;
      };
      if (!userJson.id || userJson.verified !== true) {
        throw new HttpError(403, "email_not_verified", "Discord account email must be verified");
      }
      return {
        provider: "discord",
        providerSub: userJson.id,
        email: userJson.email ?? null,
        emailVerified: true,
        displayName: userJson.global_name || userJson.username || "Player",
      };
    }
  }
}
