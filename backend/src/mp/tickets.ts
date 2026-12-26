import { base64UrlDecode, base64UrlEncode, timingSafeEqual } from "../crypto";
import { Env, HttpError } from "../types";

export const ROOM_CODE_ALPHABET = "23456789ABCDEFGHJKMNPQRSTVWXYZ";
export const ROOM_CODE_RE = /^[23456789ABCDEFGHJKMNPQRSTVWXYZ]{6}$/;
export const WS_TICKET_TTL_MS = 60_000;

export interface WsTicketPayload {
  jti: string;
  rc: string;
  uid: string;
  h: string;
  role: "player" | "spectator";
  seat: 0 | 1 | 255; // 255 = spectator
  rules: 0 | 1;
  exp: number;
}

const enc = new TextEncoder();
const dec = new TextDecoder();

let devEphemeralMpKey: string | null = null;

function getTicketSecret(env: Env): string {
  if (env.JWT_SIGNING_KEY && env.JWT_SIGNING_KEY.length >= 32) {
    return `mp-ws-ticket-v1:${env.JWT_SIGNING_KEY}`;
  }
  if (env.ENVIRONMENT === "development") {
    if (!devEphemeralMpKey) {
      const buf = new Uint8Array(32);
      crypto.getRandomValues(buf);
      devEphemeralMpKey = base64UrlEncode(buf);
    }
    return `mp-ws-ticket-v1:${devEphemeralMpKey}`;
  }
  throw new HttpError(500, "server_misconfigured", "JWT_SIGNING_KEY is not configured");
}

async function hmacSign(secret: string, data: string): Promise<Uint8Array> {
  const key = await crypto.subtle.importKey(
    "raw",
    enc.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign"]
  );
  const sig = await crypto.subtle.sign("HMAC", key, enc.encode(data));
  return new Uint8Array(sig);
}

export function generateRoomCode(): string {
  const bytes = new Uint8Array(6);
  crypto.getRandomValues(bytes);
  let out = "";
  for (let i = 0; i < 6; i++) {
    out += ROOM_CODE_ALPHABET[bytes[i]! % ROOM_CODE_ALPHABET.length];
  }
  return out;
}

export async function signWsTicket(env: Env, payload: WsTicketPayload): Promise<string> {
  const secret = getTicketSecret(env);
  const body = base64UrlEncode(enc.encode(JSON.stringify(payload)));
  const sig = base64UrlEncode(await hmacSign(secret, body));
  return `${body}.${sig}`;
}

export async function verifyWsTicket(
  env: Env,
  ticket: string,
  expectedRoomCode: string,
  nowMs = Date.now()
): Promise<WsTicketPayload | null> {
  const dot = ticket.indexOf(".");
  if (dot <= 0 || dot >= ticket.length - 1 || ticket.indexOf(".", dot + 1) !== -1) {
    return null;
  }
  const body = ticket.slice(0, dot);
  const sigBytes = base64UrlDecode(ticket.slice(dot + 1));
  if (!sigBytes || sigBytes.byteLength !== 32) {
    return null;
  }
  const expectedSig = await hmacSign(getTicketSecret(env), body);
  if (!timingSafeEqual(sigBytes, expectedSig)) {
    return null;
  }
  const raw = base64UrlDecode(body);
  if (!raw) {
    return null;
  }
  let parsed: unknown;
  try {
    parsed = JSON.parse(dec.decode(raw));
  } catch {
    return null;
  }
  if (!parsed || typeof parsed !== "object") {
    return null;
  }
  const p = parsed as Record<string, unknown>;
  if (
    typeof p.jti !== "string" ||
    p.jti.length < 8 ||
    p.jti.length > 64 ||
    typeof p.rc !== "string" ||
    p.rc !== expectedRoomCode ||
    typeof p.uid !== "string" ||
    p.uid.length === 0 ||
    typeof p.h !== "string" ||
    (p.role !== "player" && p.role !== "spectator") ||
    (p.seat !== 0 && p.seat !== 1 && p.seat !== 255) ||
    (p.rules !== 0 && p.rules !== 1) ||
    typeof p.exp !== "number" ||
    !Number.isFinite(p.exp) ||
    p.exp <= nowMs
  ) {
    return null;
  }
  return p as unknown as WsTicketPayload;
}
