import { JwtClaims } from "./types";

const encoder = new TextEncoder();
const decoder = new TextDecoder();

export function base64UrlEncode(bytes: Uint8Array): string {
  let binary = "";
  for (let i = 0; i < bytes.length; i++) {
    binary += String.fromCharCode(bytes[i]!);
  }
  return btoa(binary).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
}

export function base64UrlDecode(input: string): Uint8Array | null {
  if (!/^[A-Za-z0-9\-_]+$/.test(input)) {
    return null;
  }
  const padLen = (4 - (input.length % 4)) % 4;
  const base64 = input.replace(/-/g, "+").replace(/_/g, "/") + "=".repeat(padLen);
  try {
    const binary = atob(base64);
    const bytes = new Uint8Array(binary.length);
    for (let i = 0; i < binary.length; i++) {
      bytes[i] = binary.charCodeAt(i);
    }
    return bytes;
  } catch {
    return null;
  }
}

export function randomBytes(length: number): Uint8Array {
  const bytes = new Uint8Array(length);
  crypto.getRandomValues(bytes);
  return bytes;
}

export function randomBase64Url(byteLength: number): string {
  return base64UrlEncode(randomBytes(byteLength));
}

export function randomUuid(): string {
  return crypto.randomUUID();
}

export function randomHex(byteLength: number): string {
  const bytes = randomBytes(byteLength);
  let out = "";
  for (let i = 0; i < bytes.length; i++) {
    out += bytes[i]!.toString(16).padStart(2, "0");
  }
  return out;
}

export async function sha256Bytes(input: string | Uint8Array): Promise<Uint8Array> {
  const data = typeof input === "string" ? encoder.encode(input) : input;
  const digest = await crypto.subtle.digest("SHA-256", data);
  return new Uint8Array(digest);
}

export async function sha256Hex(input: string | Uint8Array): Promise<string> {
  const bytes = await sha256Bytes(input);
  let out = "";
  for (let i = 0; i < bytes.length; i++) {
    out += bytes[i]!.toString(16).padStart(2, "0");
  }
  return out;
}

export async function sha256Base64Url(input: string | Uint8Array): Promise<string> {
  const bytes = await sha256Bytes(input);
  return base64UrlEncode(bytes);
}

export function timingSafeEqual(a: Uint8Array, b: Uint8Array): boolean {
  if (a.length !== b.length) {
    return false;
  }
  let diff = 0;
  for (let i = 0; i < a.length; i++) {
    diff |= a[i]! ^ b[i]!;
  }
  return diff === 0;
}

// RFC 7636 code_verifier: 43..128 chars from [A-Za-z0-9\-._~]
const PKCE_VERIFIER_RE = /^[A-Za-z0-9\-._~]{43,128}$/;
// S256 challenge is base64url(32 bytes) = 43 chars
const PKCE_CHALLENGE_RE = /^[A-Za-z0-9\-_]{43}$/;

export function isValidPkceChallenge(challenge: string): boolean {
  return PKCE_CHALLENGE_RE.test(challenge);
}

export async function verifyPkceS256(
  codeVerifier: string,
  expectedChallenge: string
): Promise<boolean> {
  if (!PKCE_VERIFIER_RE.test(codeVerifier) || !PKCE_CHALLENGE_RE.test(expectedChallenge)) {
    return false;
  }
  const computed = await sha256Base64Url(codeVerifier);
  const a = encoder.encode(computed);
  const b = encoder.encode(expectedChallenge);
  return timingSafeEqual(a, b);
}

async function importHmacKey(
  secret: string,
  usages: Array<"sign" | "verify">
): Promise<CryptoKey> {
  return crypto.subtle.importKey(
    "raw",
    encoder.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    usages
  );
}

export async function signJwt(
  claims: Omit<JwtClaims, "iat" | "exp">,
  secret: string,
  ttlSeconds = 900,
  nowSec = Math.floor(Date.now() / 1000)
): Promise<{ token: string; iat: number; exp: number }> {
  const header = { alg: "HS256", typ: "JWT" };
  const payload: JwtClaims = {
    sub: claims.sub,
    sid: claims.sid,
    did: claims.did,
    iat: nowSec,
    exp: nowSec + ttlSeconds,
  };

  const encodedHeader = base64UrlEncode(encoder.encode(JSON.stringify(header)));
  const encodedPayload = base64UrlEncode(encoder.encode(JSON.stringify(payload)));
  const signingInput = `${encodedHeader}.${encodedPayload}`;

  const key = await importHmacKey(secret, ["sign"]);
  const signature = new Uint8Array(
    await crypto.subtle.sign("HMAC", key, encoder.encode(signingInput))
  );
  const encodedSig = base64UrlEncode(signature);
  return {
    token: `${signingInput}.${encodedSig}`,
    iat: payload.iat,
    exp: payload.exp,
  };
}

export async function verifyJwt(
  token: string,
  secret: string,
  nowSec = Math.floor(Date.now() / 1000)
): Promise<JwtClaims | null> {
  const parts = token.split(".");
  if (parts.length !== 3) {
    return null;
  }
  const [encodedHeader, encodedPayload, encodedSig] = parts;
  if (!encodedHeader || !encodedPayload || !encodedSig) {
    return null;
  }

  const headerBytes = base64UrlDecode(encodedHeader);
  const payloadBytes = base64UrlDecode(encodedPayload);
  const sigBytes = base64UrlDecode(encodedSig);
  if (!headerBytes || !payloadBytes || !sigBytes) {
    return null;
  }

  let header: unknown;
  let payload: unknown;
  try {
    header = JSON.parse(decoder.decode(headerBytes));
    payload = JSON.parse(decoder.decode(payloadBytes));
  } catch {
    return null;
  }

  if (
    typeof header !== "object" ||
    header === null ||
    (header as Record<string, unknown>).alg !== "HS256" ||
    (header as Record<string, unknown>).typ !== "JWT"
  ) {
    return null;
  }

  const key = await importHmacKey(secret, ["verify"]);
  const signingInput = encoder.encode(`${encodedHeader}.${encodedPayload}`);
  const valid = await crypto.subtle.verify("HMAC", key, sigBytes, signingInput);
  if (!valid) {
    return null;
  }

  if (typeof payload !== "object" || payload === null) {
    return null;
  }

  const p = payload as Record<string, unknown>;
  if (
    typeof p.sub !== "string" ||
    p.sub.length === 0 ||
    typeof p.sid !== "string" ||
    p.sid.length === 0 ||
    typeof p.did !== "string" ||
    p.did.length === 0 ||
    typeof p.iat !== "number" ||
    typeof p.exp !== "number" ||
    !Number.isFinite(p.iat) ||
    !Number.isFinite(p.exp)
  ) {
    return null;
  }

  if (p.exp <= nowSec) {
    return null;
  }

  return {
    sub: p.sub,
    sid: p.sid,
    did: p.did,
    iat: p.iat,
    exp: p.exp,
  };
}
