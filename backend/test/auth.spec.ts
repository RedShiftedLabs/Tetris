import { applyD1Migrations, env, SELF } from "cloudflare:test";
import { beforeEach, describe, expect, it } from "vitest";
import worker from "../src/index";
import { resetMockOAuthState } from "../src/auth/providers";
import {
  flushQuotaMetrics,
  getUtcDayKey,
  resetIsolateRateLimitAndQuotaCache,
} from "../src/rateLimit";
import { Env } from "../src/types";

declare module "cloudflare:test" {
  interface ProvidedEnv extends Env {
    TEST_MIGRATIONS: D1Migration[];
  }
}

function base64UrlEncode(bytes: Uint8Array): string {
  let binary = "";
  for (let i = 0; i < bytes.length; i++) {
    binary += String.fromCharCode(bytes[i]!);
  }
  return btoa(binary).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
}

async function generatePkcePair(): Promise<{ verifier: string; challenge: string }> {
  const bytes = new Uint8Array(32);
  crypto.getRandomValues(bytes);
  const verifier = base64UrlEncode(bytes);
  const digest = new Uint8Array(
    await crypto.subtle.digest("SHA-256", new TextEncoder().encode(verifier))
  );
  const challenge = base64UrlEncode(digest);
  return { verifier, challenge };
}

async function createGuestSession(
  displayName = "Guest",
  deviceName = "Test Mac",
  ip = "198.51.100.10"
): Promise<{
  access_token: string;
  refresh_token: string;
  expires_in: number;
  user: {
    id: string;
    handle: string;
    display_name: string;
    is_guest: boolean;
    linked_providers?: string[];
  };
  device: { id: string; device_name: string; platform: string };
}> {
  const res = await SELF.fetch("https://example.com/auth/guest", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      "CF-Connecting-IP": ip,
    },
    body: JSON.stringify({
      display_name: displayName,
      device_name: deviceName,
      platform: "macos",
    }),
  });
  expect(res.status).toBe(201);
  return res.json();
}

async function runMockOAuthFlow(options: {
  provider: "google" | "github" | "discord";
  sub: string;
  email?: string;
  name?: string;
  bearerToken?: string;
  callbackUri?: string;
  ip?: string;
}): Promise<{
  verifier: string;
  state: string;
  callbackLocation: URL;
  exchangeRes: Response;
}> {
  const { verifier, challenge } = await generatePkcePair();
  const callbackUri = options.callbackUri ?? "http://127.0.0.1:49152/callback";
  const ip = options.ip ?? "198.51.100.20";

  const startHeaders: Record<string, string> = {
    "Content-Type": "application/json",
    "CF-Connecting-IP": ip,
  };
  if (options.bearerToken) {
    startHeaders["Authorization"] = `Bearer ${options.bearerToken}`;
  }

  const startRes = await SELF.fetch("https://example.com/auth/oauth/start", {
    method: "POST",
    headers: startHeaders,
    body: JSON.stringify({
      provider: options.provider,
      code_challenge: challenge,
      code_challenge_method: "S256",
      callback_uri: callbackUri,
    }),
  });
  expect(startRes.status).toBe(200);
  const startJson = (await startRes.json()) as {
    authorize_url: string;
    state: string;
    expires_in: number;
  };
  expect(startJson.state.length).toBeGreaterThanOrEqual(16);

  // Hit mock /auth/mock/authorize with deterministic sub/email/name
  const authUrl = new URL(startJson.authorize_url);
  authUrl.searchParams.set("sub", options.sub);
  if (options.email) authUrl.searchParams.set("email", options.email);
  if (options.name) authUrl.searchParams.set("name", options.name);

  const mockAuthRes = await SELF.fetch(authUrl.toString(), {
    method: "GET",
    redirect: "manual",
    headers: { "CF-Connecting-IP": ip },
  });
  expect(mockAuthRes.status).toBe(302);
  const workerCallbackUrl = mockAuthRes.headers.get("location");
  expect(workerCallbackUrl).toBeTruthy();

  const callbackRes = await SELF.fetch(workerCallbackUrl!, {
    method: "GET",
    redirect: "manual",
    headers: { "CF-Connecting-IP": ip },
  });

  if (callbackRes.status !== 302) {
    return {
      verifier,
      state: startJson.state,
      callbackLocation: new URL(callbackUri),
      exchangeRes: callbackRes,
    };
  }

  const locationStr = callbackRes.headers.get("location");
  expect(locationStr).toBeTruthy();
  const callbackLocation = new URL(locationStr!);

  // CRITICAL: Zero access_token or refresh_token in callback URL!
  expect(callbackLocation.searchParams.has("access_token")).toBe(false);
  expect(callbackLocation.searchParams.has("refresh_token")).toBe(false);
  expect(callbackLocation.hash).toBe("");
  expect(Array.from(callbackLocation.searchParams.keys()).sort()).toEqual(["code", "state"]);
  expect(callbackLocation.searchParams.get("state")).toBe(startJson.state);

  const exchangeCode = callbackLocation.searchParams.get("code")!;
  expect(exchangeCode.length).toBeGreaterThanOrEqual(16);

  const exchangeRes = await SELF.fetch("https://example.com/auth/oauth/exchange", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      "CF-Connecting-IP": ip,
    },
    body: JSON.stringify({
      exchange_code: exchangeCode,
      code_verifier: verifier,
      device_name: "Test Client",
      platform: "macos",
    }),
  });

  return {
    verifier,
    state: startJson.state,
    callbackLocation,
    exchangeRes,
  };
}

describe("Phase 1 Backend Auth & Core Worker", () => {
  beforeEach(async () => {
    resetIsolateRateLimitAndQuotaCache();
    resetMockOAuthState();
    await applyD1Migrations(env.DB, env.TEST_MIGRATIONS);
  });

  describe("/health, CORS allowlist & security headers", () => {
    it("returns healthy status with strict security headers and no wildcard CORS", async () => {
      const res = await SELF.fetch("https://example.com/health", {
        method: "GET",
        headers: {
          Origin: "http://127.0.0.1:51234",
          "CF-Connecting-IP": "198.51.100.1",
        },
      });
      expect(res.status).toBe(200);
      const body = (await res.json()) as { ok: boolean; status: string; environment: string };
      expect(body.ok).toBe(true);
      expect(body.status).toBe("healthy");
      expect(body.environment).toBe("test");

      expect(res.headers.get("X-Content-Type-Options")).toBe("nosniff");
      expect(res.headers.get("X-Frame-Options")).toBe("DENY");
      expect(res.headers.get("Referrer-Policy")).toBe("no-referrer");
      expect(res.headers.get("Access-Control-Allow-Origin")).toBe("http://127.0.0.1:51234");
      expect(res.headers.get("Access-Control-Allow-Credentials")).toBe("true");
      expect(res.headers.get("Vary")).toBe("Origin");
    });

    it("supports IPv6 loopback origin and rejects disallowed origins on preflight and normal requests", async () => {
      const ipv6Preflight = await SELF.fetch("https://example.com/health", {
        method: "OPTIONS",
        headers: { Origin: "http://[::1]:43210" },
      });
      expect(ipv6Preflight.status).toBe(204);
      expect(ipv6Preflight.headers.get("Access-Control-Allow-Origin")).toBe("http://[::1]:43210");
      expect(ipv6Preflight.headers.get("Access-Control-Allow-Credentials")).toBe("true");

      const evilPreflight = await SELF.fetch("https://example.com/health", {
        method: "OPTIONS",
        headers: { Origin: "https://evil.example.com" },
      });
      expect(evilPreflight.status).toBe(403);
      expect(evilPreflight.headers.get("Access-Control-Allow-Origin")).toBeNull();

      const evilGet = await SELF.fetch("https://example.com/health", {
        method: "GET",
        headers: { Origin: "https://evil.example.com" },
      });
      expect(evilGet.status).toBe(200);
      expect(evilGet.headers.get("Access-Control-Allow-Origin")).toBeNull();
    });

    it("never reflects or allows wildcard '*' even if misconfigured in ALLOWED_ORIGINS", async () => {
      const req = new Request("https://example.com/health", {
        method: "OPTIONS",
        headers: { Origin: "https://anywhere.example" },
      });
      const fakeEnv: Env = { ...env, ALLOWED_ORIGINS: "*" };
      const ctx = {
        waitUntil: () => {},
        passThroughOnException: () => {},
      } as unknown as ExecutionContext;
      const res = await worker.fetch(req, fakeEnv, ctx);
      expect(res.status).toBe(403);
      expect(res.headers.get("Access-Control-Allow-Origin")).toBeNull();
    });
  });

  describe("Guest accounts, JWT validation & cross-account isolation", () => {
    it("creates guest sessions, validates JWTs, and enforces strict cross-account device isolation", async () => {
      const alice = await createGuestSession("Alice", "Alice Mac", "198.51.100.11");
      const bob = await createGuestSession("Bob", "Bob PC", "198.51.100.12");

      expect(alice.user.is_guest).toBe(true);
      expect(alice.user.id).not.toBe(bob.user.id);

      // Missing/invalid JWT rejected
      const noAuthRes = await SELF.fetch("https://example.com/auth/devices");
      expect(noAuthRes.status).toBe(401);

      const tamperedJwt = `${alice.access_token.slice(0, -4)}AAAA`;
      const badSigRes = await SELF.fetch("https://example.com/auth/devices", {
        headers: { Authorization: `Bearer ${tamperedJwt}` },
      });
      expect(badSigRes.status).toBe(401);

      // Alice lists only her own device
      const aliceDevicesRes = await SELF.fetch("https://example.com/auth/devices", {
        headers: { Authorization: `Bearer ${alice.access_token}` },
      });
      expect(aliceDevicesRes.status).toBe(200);
      const aliceDevices = (await aliceDevicesRes.json()) as {
        devices: Array<{ id: string; is_current: boolean }>;
      };
      expect(aliceDevices.devices).toHaveLength(1);
      expect(aliceDevices.devices[0]?.id).toBe(alice.device.id);
      expect(aliceDevices.devices[0]?.is_current).toBe(true);

      // Alice CANNOT revoke Bob's device
      const crossDeleteRes = await SELF.fetch(
        `https://example.com/auth/devices/${bob.device.id}`,
        {
          method: "DELETE",
          headers: { Authorization: `Bearer ${alice.access_token}` },
        }
      );
      expect(crossDeleteRes.status).toBe(404);

      // Bob's session remains active
      const bobDevicesRes = await SELF.fetch("https://example.com/auth/devices", {
        headers: { Authorization: `Bearer ${bob.access_token}` },
      });
      expect(bobDevicesRes.status).toBe(200);
    });
  });

  describe("PKCE OAuth flow (Google, GitHub, Discord) & linking", () => {
    it.each(["google", "github", "discord"] as const)(
      "completes full PKCE OAuth flow via mock %s provider with zero tokens in callback URL",
      async (provider) => {
        const result = await runMockOAuthFlow({
          provider,
          sub: `${provider}_sub_123`,
          email: `${provider}@example.test`,
          name: `${provider} User`,
          callbackUri: "http://[::1]:55123/callback",
        });

        expect(result.exchangeRes.status).toBe(200);
        const session = (await result.exchangeRes.json()) as {
          access_token: string;
          refresh_token: string;
          user: { id: string; is_guest: boolean; display_name: string };
        };
        expect(session.access_token.split(".")).toHaveLength(3);
        expect(session.refresh_token.length).toBeGreaterThan(20);
        expect(session.user.is_guest).toBe(false);
      }
    );

    it("rejects non-loopback callback_uri, PKCE verifier mismatch, state replay, reused exchange_code, and expired exchange_code", async () => {
      const { verifier, challenge } = await generatePkcePair();

      // Reject non-loopback callback_uri
      const badCbRes = await SELF.fetch("https://example.com/auth/oauth/start", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          provider: "google",
          code_challenge: challenge,
          code_challenge_method: "S256",
          callback_uri: "https://evil.example/callback",
        }),
      });
      expect(badCbRes.status).toBe(400);

      // Start valid OAuth flow
      const startRes = await SELF.fetch("https://example.com/auth/oauth/start", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          provider: "google",
          code_challenge: challenge,
          code_challenge_method: "S256",
          callback_uri: "http://127.0.0.1:49153/callback",
        }),
      });
      expect(startRes.status).toBe(200);
      const startJson = (await startRes.json()) as { authorize_url: string; state: string };

      const mockAuthRes = await SELF.fetch(startJson.authorize_url, { redirect: "manual" });
      expect(mockAuthRes.status).toBe(302);
      const workerCbUrl = mockAuthRes.headers.get("location")!;

      const cbRes = await SELF.fetch(workerCbUrl, { redirect: "manual" });
      expect(cbRes.status).toBe(302);
      const loopbackUrl = new URL(cbRes.headers.get("location")!);
      const exchangeCode = loopbackUrl.searchParams.get("code")!;

      // Replay state at /auth/oauth/callback -> rejected
      const replayStateRes = await SELF.fetch(workerCbUrl, { redirect: "manual" });
      expect(replayStateRes.status).toBe(400);

      // PKCE verifier mismatch -> rejected
      const badPkceRes = await SELF.fetch("https://example.com/auth/oauth/exchange", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          exchange_code: exchangeCode,
          code_verifier: "wrong_verifier_abcdefghijklmnopqrstuvwxyz0123456789",
        }),
      });
      expect(badPkceRes.status).toBe(401);

      // Valid exchange succeeds once
      const okRes = await SELF.fetch("https://example.com/auth/oauth/exchange", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          exchange_code: exchangeCode,
          code_verifier: verifier,
        }),
      });
      expect(okRes.status).toBe(200);

      // Reused exchange_code -> rejected
      const reuseCodeRes = await SELF.fetch("https://example.com/auth/oauth/exchange", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          exchange_code: exchangeCode,
          code_verifier: verifier,
        }),
      });
      expect(reuseCodeRes.status).toBe(401);

      // Expired exchange_code -> rejected
      const { verifier: expVerifier, challenge: expChallenge } = await generatePkcePair();
      const expStart = await SELF.fetch("https://example.com/auth/oauth/start", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.31" },
        body: JSON.stringify({
          provider: "github",
          code_challenge: expChallenge,
          callback_uri: "http://127.0.0.1:49154/callback",
        }),
      });
      const expStartJson = (await expStart.json()) as { authorize_url: string; state: string };
      const expAuthRes = await SELF.fetch(expStartJson.authorize_url, {
        redirect: "manual",
        headers: { "CF-Connecting-IP": "198.51.100.31" },
      });
      const expCbRes = await SELF.fetch(expAuthRes.headers.get("location")!, {
        redirect: "manual",
        headers: { "CF-Connecting-IP": "198.51.100.31" },
      });
      const expCode = new URL(expCbRes.headers.get("location")!).searchParams.get("code")!;

      await env.DB.prepare(`UPDATE oauth_states SET expires_at = ? WHERE state = ?`)
        .bind(Date.now() - 1000, expStartJson.state)
        .run();

      const expExchangeRes = await SELF.fetch("https://example.com/auth/oauth/exchange", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.31" },
        body: JSON.stringify({
          exchange_code: expCode,
          code_verifier: expVerifier,
        }),
      });
      expect(expExchangeRes.status).toBe(401);
    });

    it("links guest -> OAuth preserving userId and rejects linking an already-linked provider to another account with 409", async () => {
      const guest1 = await createGuestSession("Guest", "Guest Mac", "198.51.100.41");
      expect(guest1.user.handle.startsWith("guest_")).toBe(true);
      expect(guest1.user.linked_providers ?? []).toEqual([]);

      const linkFlow = await runMockOAuthFlow({
        provider: "discord",
        sub: "discord_unique_42",
        name: "LinkedPlayer",
        bearerToken: guest1.access_token,
        ip: "198.51.100.42",
      });
      expect(linkFlow.exchangeRes.status).toBe(200);
      const linkedSession = (await linkFlow.exchangeRes.json()) as {
        access_token: string;
        refresh_token: string;
        user: {
          id: string;
          handle: string;
          is_guest: boolean;
          display_name: string;
          linked_providers?: string[];
        };
      };
      expect(linkedSession.user.id).toBe(guest1.user.id);
      expect(linkedSession.user.is_guest).toBe(false);
      expect(linkedSession.user.handle.startsWith("player_")).toBe(true);
      expect(linkedSession.user.display_name).toBe("LinkedPlayer");
      expect(linkedSession.user.linked_providers).toEqual(["discord"]);

      // GET /auth/me requires auth and returns linked_providers + upgraded handle
      const unauthMe = await SELF.fetch("https://example.com/auth/me", {
        headers: { "CF-Connecting-IP": "198.51.100.42" },
      });
      expect(unauthMe.status).toBe(401);

      const meRes = await SELF.fetch("https://example.com/auth/me", {
        headers: {
          Authorization: `Bearer ${linkedSession.access_token}`,
          "CF-Connecting-IP": "198.51.100.42",
        },
      });
      expect(meRes.status).toBe(200);
      const meJson = (await meRes.json()) as {
        user: { id: string; handle: string; is_guest: boolean; linked_providers?: string[] };
      };
      expect(meJson.user.id).toBe(guest1.user.id);
      expect(meJson.user.handle).toBe(linkedSession.user.handle);
      expect(meJson.user.is_guest).toBe(false);
      expect(meJson.user.linked_providers).toEqual(["discord"]);

      // /auth/refresh preserves linked_providers
      const refreshRes = await SELF.fetch("https://example.com/auth/refresh", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.42" },
        body: JSON.stringify({ refresh_token: linkedSession.refresh_token }),
      });
      expect(refreshRes.status).toBe(200);
      const refreshed = (await refreshRes.json()) as {
        user: { handle: string; linked_providers?: string[] };
      };
      expect(refreshed.user.handle).toBe(linkedSession.user.handle);
      expect(refreshed.user.linked_providers).toEqual(["discord"]);

      // Second guest tries to link the SAME discord_unique_42 provider identity -> 409 account_already_linked
      const guest2 = await createGuestSession("Guest2", "Guest2 PC", "198.51.100.43");
      const conflictFlow = await runMockOAuthFlow({
        provider: "discord",
        sub: "discord_unique_42",
        bearerToken: guest2.access_token,
        ip: "198.51.100.44",
      });
      expect(conflictFlow.exchangeRes.status).toBe(409);
      const errBody = (await conflictFlow.exchangeRes.json()) as { error: string };
      expect(errBody.error).toBe("account_already_linked");
    });

    it("advertises only usable sign-ins without disclosing credentials", async () => {
      const ctx = { waitUntil: () => {} } as unknown as ExecutionContext;
      const url = "https://example.com/auth/providers";
      const result = await worker.fetch(new Request(url), {
        ...env, ENVIRONMENT: "staging", MOCK_OAUTH_ENABLED: "true",
        GOOGLE_CLIENT_ID: "incomplete",
        GITHUB_CLIENT_ID: "id", GITHUB_CLIENT_SECRET: "secret",
      }, ctx);
      expect(await result.json()).toEqual({ providers: ["github"] });
      expect(await (await SELF.fetch(url)).json()).toEqual({
        providers: ["google", "github", "discord"],
      });
    });

    it("keeps guest-only staging free of unusable OAuth and device state", async () => {
      const staging = { ...env, ENVIRONMENT: "staging", MOCK_OAUTH_ENABLED: "false" };
      const ctx = { waitUntil: () => {} } as unknown as ExecutionContext;
      for (const flow of ["oauth", "device"]) {
        const request = new Request(`https://example.com/auth/${flow}/start`, {
          method: "POST", headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            provider: "github", code_challenge: "a".repeat(43),
            callback_uri: "http://127.0.0.1:39801/callback",
          }),
        });
        const result = await worker.fetch(request, staging, ctx);
        expect(await result.json()).toMatchObject({ error: "provider_not_configured" });
        expect(result.status).toBe(503);
      }
      expect(await env.DB.prepare("SELECT count(*) AS n FROM oauth_states").first("n")).toBe(0);
    });

    it("disables mock OAuth endpoints when MOCK_OAUTH_ENABLED is not 'true'", async () => {
      const req = new Request(
        "https://example.com/auth/mock/authorize?provider=google&state=abc&redirect_uri=https://example.com/auth/oauth/callback"
      );
      const prodEnv: Env = { ...env, MOCK_OAUTH_ENABLED: "false" };
      const ctx = {
        waitUntil: () => {},
        passThroughOnException: () => {},
      } as unknown as ExecutionContext;
      const res = await worker.fetch(req, prodEnv, ctx);
      expect(res.status).toBe(404);
      for (const ENVIRONMENT of ["staging", "production"]) {
        const deployed = await worker.fetch(req, { ...env, ENVIRONMENT, MOCK_OAUTH_ENABLED: "true" }, ctx);
        expect(deployed.status).toBe(404);
      }
    });
  });

  describe("Device authorization flow", () => {
    it("binds device verification to the browser and issues a session only to the polling client", async () => {
      const start = await SELF.fetch("https://example.com/auth/device/start", {
        method: "POST", headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ provider: "github" }),
      });
      const { verification_uri, device_code, user_code } = await start.json<{
        verification_uri: string; device_code: string; user_code: string;
      }>();
      expect(verification_uri).toBe("https://example.com/auth/device/verify");
      const page = await SELF.fetch(verification_uri);
      const html = await page.text();
      expect(html).not.toContain(device_code);
      const nonce = html.match(/name="nonce" value="([^"]+)"/)![1]!;
      const cookie = page.headers.get("set-cookie")!.split(";")[0]!;
      const submit = (code: string, token = nonce) => SELF.fetch(verification_uri, {
        method: "POST", redirect: "manual",
        headers: { Cookie: cookie, "Content-Type": "application/x-www-form-urlencoded" },
        body: new URLSearchParams({ user_code: code, nonce: token }).toString(),
      });
      expect((await submit(user_code, "wrong")).status).toBe(403);
      expect((await submit("bad")).status).toBe(400);
      const redirect = await submit(user_code.toLowerCase().replace("-", ""));
      expect(redirect.status).toBe(303);
      expect((await submit(user_code)).status).toBe(400);
      const binding = redirect.headers.get("set-cookie")!.split(";")[0]!;
      const provider = await SELF.fetch(redirect.headers.get("location")!, { redirect: "manual" });
      expect(provider.status).toBe(302);
      const callback = provider.headers.get("location")!;
      expect(callback).not.toContain(device_code);
      expect((await SELF.fetch(callback)).status).toBe(403);
      const finish = () => SELF.fetch(callback, { headers: { Cookie: binding }, redirect: "manual" });
      const result = await finish();
      expect(result.status).toBe(200);
      expect(await result.text()).toContain("Device approved");
      expect((await finish()).status).toBe(400);
      const poll = () => SELF.fetch("https://example.com/auth/device/poll", {
        method: "POST", headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ device_code }),
      });
      expect(await (await poll()).json()).toMatchObject({ access_token: expect.any(String) });
      expect((await poll()).status).toBe(400);
    });

    it("supports /auth/device/start, pending poll, mock approval, token issuance, and guest linking", async () => {
      const guest = await createGuestSession("GuestDev", "Steam Deck", "198.51.100.50");

      const startRes = await SELF.fetch("https://example.com/auth/device/start", {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          Authorization: `Bearer ${guest.access_token}`,
          "CF-Connecting-IP": "198.51.100.50",
        },
        body: JSON.stringify({ provider: "github" }),
      });
      expect(startRes.status).toBe(200);
      const startJson = (await startRes.json()) as {
        device_code: string;
        user_code: string;
        verification_uri: string;
        expires_in: number;
        interval: number;
      };
      expect(startJson.user_code).toMatch(/^[0-9A-HJKMNP-TV-Z]{4}-[0-9A-HJKMNP-TV-Z]{4}$/);

      // Poll before approval -> authorization_pending
      const pendingRes = await SELF.fetch("https://example.com/auth/device/poll", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.50" },
        body: JSON.stringify({ device_code: startJson.device_code }),
      });
      expect(pendingRes.status).toBe(400);
      expect(((await pendingRes.json()) as { error: string }).error).toBe("authorization_pending");

      // Approve via mock device endpoint
      const approveRes = await SELF.fetch("https://example.com/auth/mock/device-approve", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.50" },
        body: JSON.stringify({
          user_code: startJson.user_code,
          provider_sub: "gh_device_99",
          display_name: "DeckPlayer",
        }),
      });
      expect(approveRes.status).toBe(200);

      // Second approval attempt rejected
      const doubleApproveRes = await SELF.fetch("https://example.com/auth/mock/device-approve", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.50" },
        body: JSON.stringify({ user_code: startJson.user_code }),
      });
      expect(doubleApproveRes.status).toBe(400);

      // Poll succeeds and preserves guest userId
      const okPollRes = await SELF.fetch("https://example.com/auth/device/poll", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.50" },
        body: JSON.stringify({
          device_code: startJson.device_code,
          device_name: "Steam Deck",
          platform: "linux",
        }),
      });
      expect(okPollRes.status).toBe(200);
      const session = (await okPollRes.json()) as {
        access_token: string;
        user: { id: string; is_guest: boolean };
      };
      expect(session.user.id).toBe(guest.user.id);
      expect(session.user.is_guest).toBe(false);

      // Replay poll with consumed device_code rejected
      const replayPollRes = await SELF.fetch("https://example.com/auth/device/poll", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.50" },
        body: JSON.stringify({ device_code: startJson.device_code }),
      });
      expect(replayPollRes.status).toBe(400);
    });
  });

  describe("Token refresh rotation, revocation, logout & hard account deletion", () => {
    it("rotates refresh tokens, rejects reused refresh tokens, and enforces device/logout revocation", async () => {
      const s1 = await createGuestSession("RotUser", "Device 1", "198.51.100.60");

      // Refresh rotates token
      const refresh1 = await SELF.fetch("https://example.com/auth/refresh", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.60" },
        body: JSON.stringify({ refresh_token: s1.refresh_token }),
      });
      expect(refresh1.status).toBe(200);
      const s2 = (await refresh1.json()) as { access_token: string; refresh_token: string };
      expect(s2.refresh_token).not.toBe(s1.refresh_token);

      // Old refresh token cannot be reused
      const reuseRes = await SELF.fetch("https://example.com/auth/refresh", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.60" },
        body: JSON.stringify({ refresh_token: s1.refresh_token }),
      });
      expect(reuseRes.status).toBe(401);

      // Device revocation invalidates both access_token and refresh_token
      const revokeDevRes = await SELF.fetch(
        `https://example.com/auth/devices/${s1.device.id}`,
        {
          method: "DELETE",
          headers: { Authorization: `Bearer ${s2.access_token}` },
        }
      );
      expect(revokeDevRes.status).toBe(200);

      const postRevokeDevices = await SELF.fetch("https://example.com/auth/devices", {
        headers: { Authorization: `Bearer ${s2.access_token}` },
      });
      expect(postRevokeDevices.status).toBe(401);

      const postRevokeRefresh = await SELF.fetch("https://example.com/auth/refresh", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.60" },
        body: JSON.stringify({ refresh_token: s2.refresh_token }),
      });
      expect(postRevokeRefresh.status).toBe(401);

      // Logout revokes current session
      const sLogout = await createGuestSession("LogoutUser", "Device 2", "198.51.100.61");
      const logoutRes = await SELF.fetch("https://example.com/auth/logout", {
        method: "POST",
        headers: { Authorization: `Bearer ${sLogout.access_token}` },
      });
      expect(logoutRes.status).toBe(200);

      const afterLogoutDevices = await SELF.fetch("https://example.com/auth/devices", {
        headers: { Authorization: `Bearer ${sLogout.access_token}` },
      });
      expect(afterLogoutDevices.status).toBe(401);

      const afterLogoutRefresh = await SELF.fetch("https://example.com/auth/refresh", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "198.51.100.61" },
        body: JSON.stringify({ refresh_token: sLogout.refresh_token }),
      });
      expect(afterLogoutRefresh.status).toBe(401);
    });

    it("hard-deletes user via ON DELETE CASCADE and purges R2 user prefixes without touching other users", async () => {
      const targetFlow = await runMockOAuthFlow({
        provider: "google",
        sub: "delete_me_sub",
        name: "DeleteMe",
        ip: "198.51.100.70",
      });
      expect(targetFlow.exchangeRes.status).toBe(200);
      const target = (await targetFlow.exchangeRes.json()) as {
        access_token: string;
        user: { id: string };
      };

      const other = await createGuestSession("KeepMe", "Other Mac", "198.51.100.71");

      // Seed R2 objects for both users
      await env.SAVES_BUCKET!.put(`saves/${target.user.id}/profile/r1-aaa.tsav`, new Uint8Array([1, 2, 3]));
      await env.SAVES_BUCKET!.put(`replays/${target.user.id}/rep1.tsav`, new Uint8Array([4, 5, 6]));
      await env.SAVES_BUCKET!.put(`saves/${other.user.id}/profile/r1-bbb.tsav`, new Uint8Array([7, 8, 9]));

      const delRes = await SELF.fetch("https://example.com/auth/account", {
        method: "DELETE",
        headers: { Authorization: `Bearer ${target.access_token}` },
      });
      expect(delRes.status).toBe(200);

      // Verify D1 cascade purge for target user
      const userCount = await env.DB.prepare(`SELECT COUNT(*) AS c FROM users WHERE id = ?`)
        .bind(target.user.id)
        .first<{ c: number }>();
      const linkCount = await env.DB.prepare(`SELECT COUNT(*) AS c FROM oauth_links WHERE user_id = ?`)
        .bind(target.user.id)
        .first<{ c: number }>();
      const devCount = await env.DB.prepare(`SELECT COUNT(*) AS c FROM devices WHERE user_id = ?`)
        .bind(target.user.id)
        .first<{ c: number }>();
      const sessCount = await env.DB.prepare(`SELECT COUNT(*) AS c FROM sessions WHERE user_id = ?`)
        .bind(target.user.id)
        .first<{ c: number }>();
      expect(userCount?.c).toBe(0);
      expect(linkCount?.c).toBe(0);
      expect(devCount?.c).toBe(0);
      expect(sessCount?.c).toBe(0);

      // Verify R2 purge for target user, and preservation for other user
      const targetSaves = await env.SAVES_BUCKET!.list({ prefix: `saves/${target.user.id}/` });
      const targetReplays = await env.SAVES_BUCKET!.list({ prefix: `replays/${target.user.id}/` });
      const otherSaves = await env.SAVES_BUCKET!.list({ prefix: `saves/${other.user.id}/` });
      expect(targetSaves.objects).toHaveLength(0);
      expect(targetReplays.objects).toHaveLength(0);
      expect(otherSaves.objects).toHaveLength(1);

      // Target access token is immediately rejected
      const postDelDevices = await SELF.fetch("https://example.com/auth/devices", {
        headers: { Authorization: `Bearer ${target.access_token}` },
      });
      expect(postDelDevices.status).toBe(401);
    });
  });

  describe("Rate limiting, payload caps, input validation & quota circuit breaker", () => {
    it("enforces sliding-window rate limit (429), payload caps (413), malformed JSON (400), and SQLi safety", async () => {
      // Rate limit: 15 requests/min/IP on /auth/guest -> 16th returns 429
      const rlIp = "203.0.113.55";
      for (let i = 0; i < 15; i++) {
        const ok = await SELF.fetch("https://example.com/auth/guest", {
          method: "POST",
          headers: { "Content-Type": "application/json", "CF-Connecting-IP": rlIp },
          body: JSON.stringify({ display_name: `RL${i}` }),
        });
        expect(ok.status).toBe(201);
      }
      const blocked = await SELF.fetch("https://example.com/auth/guest", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": rlIp },
        body: JSON.stringify({ display_name: "RL16" }),
      });
      expect(blocked.status).toBe(429);
      expect(blocked.headers.get("Retry-After")).toBeTruthy();

      // Oversized payload > 16 KB on auth route -> 413
      const hugeBody = JSON.stringify({ display_name: "A".repeat(20 * 1024) });
      const tooLargeAuth = await SELF.fetch("https://example.com/auth/guest", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "203.0.113.56" },
        body: hugeBody,
      });
      expect(tooLargeAuth.status).toBe(413);

      // Early Content-Length > 64 KB -> 413
      const tooLargeHeader = await SELF.fetch("https://example.com/health", {
        method: "GET",
        headers: { "Content-Length": String(100 * 1024), "CF-Connecting-IP": "203.0.113.57" },
      });
      expect(tooLargeHeader.status).toBe(413);

      // Malformed JSON -> 400
      const malformedRes = await SELF.fetch("https://example.com/auth/guest", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "203.0.113.58" },
        body: "{bad json",
      });
      expect(malformedRes.status).toBe(400);

      // Non-object JSON -> 400
      const arrayJsonRes = await SELF.fetch("https://example.com/auth/guest", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "203.0.113.59" },
        body: "[1,2,3]",
      });
      expect(arrayJsonRes.status).toBe(400);

      // SQL injection-like payloads safely parameterized/rejected
      const sqliGuest = await SELF.fetch("https://example.com/auth/guest", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "203.0.113.60" },
        body: JSON.stringify({
          display_name: "'; DROP TABLE users; --",
          device_name: "\" OR 1=1 --",
        }),
      });
      expect(sqliGuest.status).toBe(201);
      const sqliSession = (await sqliGuest.json()) as { access_token: string };

      const sqliDelete = await SELF.fetch(
        `https://example.com/auth/devices/${encodeURIComponent("' OR '1'='1")}`,
        {
          method: "DELETE",
          headers: { Authorization: `Bearer ${sqliSession.access_token}` },
        }
      );
      expect(sqliDelete.status).toBe(404);

      const badPercentDelete = await SELF.fetch("https://example.com/auth/devices/%ZZ", {
        method: "DELETE",
        headers: { Authorization: `Bearer ${sqliSession.access_token}` },
      });
      expect(badPercentDelete.status).toBe(400);

      const usersCount = await env.DB.prepare(`SELECT COUNT(*) AS c FROM users`).first<{ c: number }>();
      expect(usersCount?.c).toBeGreaterThanOrEqual(1);
    });

    it("buffers quota_metrics in-isolate without writing on every read and sheds load with 503 quota_shed at >= 80% threshold", async () => {
      const dayKey = getUtcDayKey();

      // Normal reads do not write quota_metrics on every request
      for (let i = 0; i < 5; i++) {
        const res = await SELF.fetch("https://example.com/health", {
          headers: { "CF-Connecting-IP": "203.0.113.70" },
        });
        expect(res.status).toBe(200);
      }
      const beforeFlush = await env.DB.prepare(
        `SELECT worker_requests FROM quota_metrics WHERE day_key = ?`
      )
        .bind(dayKey)
        .first<{ worker_requests: number }>();
      expect(beforeFlush).toBeNull();

      // Manual flush persists buffered metrics
      await flushQuotaMetrics(env);
      const afterFlush = await env.DB.prepare(
        `SELECT worker_requests FROM quota_metrics WHERE day_key = ?`
      )
        .bind(dayKey)
        .first<{ worker_requests: number }>();
      expect(afterFlush?.worker_requests).toBe(5);

      // Simulate reaching 80% daily free-tier worker request threshold (80,000 / 100,000)
      await env.DB.prepare(
        `UPDATE quota_metrics SET worker_requests = 80000 WHERE day_key = ?`
      )
        .bind(dayKey)
        .run();
      resetIsolateRateLimitAndQuotaCache();

      // Sheddable auth/new-session routes return 503 quota_shed
      const shedGuest = await SELF.fetch("https://example.com/auth/guest", {
        method: "POST",
        headers: { "Content-Type": "application/json", "CF-Connecting-IP": "203.0.113.71" },
        body: JSON.stringify({}),
      });
      expect(shedGuest.status).toBe(503);
      const shedJson = (await shedGuest.json()) as { error: string; retryAfterSec: number };
      expect(shedJson.error).toBe("quota_shed");
      expect(shedJson.retryAfterSec).toBeGreaterThanOrEqual(60);
      expect(shedGuest.headers.get("Retry-After")).toBe(String(shedJson.retryAfterSec));

      // Essential routes (/health, /auth/refresh, /auth/logout, /auth/account) remain available
      const healthRes = await SELF.fetch("https://example.com/health", {
        headers: { "CF-Connecting-IP": "203.0.113.71" },
      });
      expect(healthRes.status).toBe(200);
    });
  });
});
