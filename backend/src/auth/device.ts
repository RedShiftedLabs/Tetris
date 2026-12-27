import { randomBase64Url, sha256Hex } from "../crypto";
import { recordQuotaUsage } from "../rateLimit";
import { Env, HttpError } from "../types";
import { buildAuthorizeUrl, isValidProvider } from "./providers";

function cookieName(url: URL, state: string): string {
  const prefix = url.protocol === "https:" ? "__Host-device" : "local-device";
  return prefix + "-" + state;
}

function browserNonce(request: Request, url: URL, state = "form"): string | undefined {
  const prefix = cookieName(url, state) + "=";
  return request.headers.get("Cookie")?.split(";").map(c => c.trim())
    .find(c => c.startsWith(prefix))?.slice(prefix.length);
}

function cookie(url: URL, nonce: string, state: string): string {
  const secure = url.protocol === "https:" ? "; Secure" : "";
  return `${cookieName(url, state)}=${nonce}; Path=/; HttpOnly; SameSite=Lax; Max-Age=${nonce ? 600 : 0}${secure}`;
}

export function devicePage(url: URL, message?: string, state = "form"): Response {
  const nonce = message ? "" : randomBase64Url(24);
  // Only static messages and a base64url nonce are inserted into this page.
  const content = message ? `<p>${message}</p>` : `
    <p>Only enter a code shown on your own device. Never use a code someone sent you.</p>
    <p>Continuing signs in that device and links your provider to any account already signed in there.</p>
    <form method="post" action="/auth/device/verify">
      <input type="hidden" name="nonce" value="${nonce}">
      <label>Device code <input name="user_code" required maxlength="9" placeholder="ABCD-1234" autocomplete="off"></label>
      <button type="submit">Continue to sign in</button>
    </form>`;
  return new Response(`<!doctype html><html lang="en"><meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>Tetris device sign-in</title><main><h1>Tetris device sign-in</h1>${content}</main></html>`, {
    headers: {
      "Content-Type": "text/html; charset=utf-8",
      "Cache-Control": "no-store",
      "Set-Cookie": cookie(url, nonce, state),
    },
  });
}

export async function beginDeviceApproval(request: Request, env: Env, url: URL): Promise<Response> {
  if (request.headers.get("Content-Type")?.split(";")[0] !== "application/x-www-form-urlencoded") {
    throw new HttpError(415, "invalid_request", "Submit the device verification form");
  }
  const form = new URLSearchParams(await request.text());
  const nonce = browserNonce(request, url);
  if (!nonce || nonce !== form.get("nonce")) {
    throw new HttpError(403, "invalid_form", "Reload the verification page and try again");
  }
  const raw = (form.get("user_code") ?? "").trim().toUpperCase().replace("-", "");
  const userCode = raw.slice(0, 4) + "-" + raw.slice(4);
  const row = await env.DB.prepare(
    `SELECT state, provider FROM oauth_states WHERE user_code = ? AND device_code IS NOT NULL
     AND code_challenge = 'device_flow' AND consumed_at IS NULL AND authorized_user_id IS NULL
     AND expires_at > ?`
  ).bind(userCode, Date.now()).first<{ state: string; provider: string }>();
  recordQuotaUsage({ d1_reads_est: 1 });
  if (!row || !isValidProvider(row.provider)) {
    throw new HttpError(400, "invalid_grant", "Invalid, expired or already used device code");
  }
  const target = buildAuthorizeUrl(env, url.origin, row.provider, row.state,
    new URL("/auth/oauth/callback", url.origin).toString());
  // Bind the callback to this browser. Only the desktop holds the polling credential.
  const binding = randomBase64Url(32);
  const result = await env.DB.prepare(
    `UPDATE oauth_states SET code_challenge = ?, user_code = NULL
     WHERE state = ? AND user_code = ? AND consumed_at IS NULL AND authorized_user_id IS NULL AND expires_at > ?`
  ).bind(await sha256Hex(binding), row.state, userCode, Date.now()).run();
  recordQuotaUsage({ d1_writes_est: 1 });
  if (result.meta.changes !== 1) {
    throw new HttpError(409, "invalid_grant", "Device code is no longer available");
  }
  return new Response(null, {
    status: 303,
    headers: { Location: target, "Set-Cookie": cookie(url, binding, row.state), "Cache-Control": "no-store" },
  });
}

export async function claimDeviceCallback(request: Request, env: Env, url: URL, state: string) {
  const binding = browserNonce(request, url, state);
  if (!binding) throw new HttpError(403, "invalid_browser", "Return to the original browser");
  const result = await env.DB.prepare(
    `UPDATE oauth_states SET code_challenge = 'device_claimed'
     WHERE state = ? AND code_challenge = ? AND device_code IS NOT NULL
     AND consumed_at IS NULL AND authorized_user_id IS NULL AND expires_at > ?`
  ).bind(state, await sha256Hex(binding), Date.now()).run();
  recordQuotaUsage({ d1_writes_est: 1 });
  if (result.meta.changes !== 1) {
    throw new HttpError(400, "invalid_state", "Device verification expired or already completed");
  }
}
