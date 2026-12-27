import { base64UrlDecode, base64UrlEncode, randomBytes, sha256Hex } from "./crypto";
import { readObject } from "./storage";
import { Env, HttpError } from "./types";

export const DRIVE_SCOPE = "https://www.googleapis.com/auth/drive.appdata";
const files = "https://www.googleapis.com/drive/v3/files/";
const encoder = new TextEncoder();
type Manifest = { r2_key: string; size_bytes: number; sha256: string };
type Grant = { subject: string; sealed_token: string };

async function driveFailure(stage: string, response: Response) {
  const body = await response.json<{ error?: { errors?: { reason?: string }[] } }>().catch(() => null);
  const reason = body?.error?.errors?.[0]?.reason ?? "";
  console.warn("Drive request failed", stage, response.status, /^[a-zA-Z]{1,48}$/.test(reason) ? reason : "");
  return unavailable();
}

function unavailable() {
  return new HttpError(503, "drive_unavailable", "Check Google Drive or reconnect Google in Account settings.");
}

async function encryptionKey(env: Env) {
  const bytes = base64UrlDecode(env.DRIVE_TOKEN_KEY ?? "");
  if (bytes?.length !== 32) throw unavailable();
  return crypto.subtle.importKey("raw", bytes, "AES-GCM", false, ["encrypt", "decrypt"]);
}

function params(user: string, subject: string, iv: Uint8Array) {
  return { name: "AES-GCM", iv, additionalData: encoder.encode(JSON.stringify([user, subject])) };
}

export async function saveGrant(env: Env, user: string, subject: string, token: string) {
  const iv = randomBytes(12);
  const sealed = await crypto.subtle.encrypt(params(user, subject, iv), await encryptionKey(env), encoder.encode(token));
  const result = await env.DB.prepare(
    `INSERT INTO drive_grants(user_id,subject,sealed_token)
     SELECT user_id,provider_sub,? FROM oauth_links WHERE user_id=? AND provider='google' AND provider_sub=?
     ON CONFLICT(user_id) DO UPDATE SET sealed_token=excluded.sealed_token
     WHERE drive_grants.subject=excluded.subject`
  ).bind(base64UrlEncode(iv) + "." + base64UrlEncode(new Uint8Array(sealed)), user, subject).run();
  if (!result.meta.changes) throw new HttpError(409, "drive_identity_mismatch", "Reconnect the original Google account.");
}

async function accessToken(env: Env, user: string) {
  const grant = await env.DB.prepare("SELECT subject,sealed_token FROM drive_grants WHERE user_id=?")
    .bind(user).first<Grant>();
  if (!grant || !env.GOOGLE_CLIENT_ID || !env.GOOGLE_CLIENT_SECRET) throw unavailable();
  const [iv, data] = grant.sealed_token.split(".").map(base64UrlDecode);
  if (!iv || !data) throw unavailable();
  const plaintext = await crypto.subtle.decrypt(params(user, grant.subject, iv), await encryptionKey(env), data);
  const res = await fetch("https://oauth2.googleapis.com/token", {
    method: "POST", redirect: "manual",
    body: new URLSearchParams({
      client_id: env.GOOGLE_CLIENT_ID, client_secret: env.GOOGLE_CLIENT_SECRET,
      grant_type: "refresh_token", refresh_token: new TextDecoder().decode(plaintext),
    }),
  });
  if (!res.ok) throw await driveFailure("refresh", res);
  const reply = await res.json<{ access_token?: string }>();
  if (!reply.access_token) throw unavailable();
  return reply.access_token;
}

function fileUrl(id: string) {
  if (!/^[a-zA-Z0-9_-]{1,256}$/.test(id)) throw unavailable();
  return files + id;
}

async function remove(token: string, id: string) {
  const r = await fetch(fileUrl(id), {
    method: "DELETE", redirect: "manual", headers: { Authorization: "Bearer " + token },
  });
  if (!r.ok && r.status !== 404) throw unavailable();
}

async function download(token: string, id: string, row: Manifest) {
  if (row.size_bytes <= 0 || row.size_bytes > 2 * 1024 * 1024 + 24) throw unavailable();
  const r = await fetch(fileUrl(id) + "?alt=media", {
    redirect: "manual", headers: { Authorization: "Bearer " + token },
  });
  if (!r.ok) throw await driveFailure("download", r);
  if (!r.body) throw unavailable();
  const bytes = new Uint8Array(row.size_bytes);
  const reader = r.body.getReader();
  let offset = 0;
  for (;;) {
    const { value, done } = await reader.read();
    if (done) break;
    if (offset + value.length > bytes.length) {
      await reader.cancel();
      throw unavailable();
    }
    bytes.set(value, offset);
    offset += value.length;
  }
  if (offset !== bytes.length || await sha256Hex(bytes) !== row.sha256) throw unavailable();
  return { body: bytes, size: offset };
}

export async function readDrive(env: Env, user: string, row: Manifest) {
  return download(await accessToken(env, user), row.r2_key.slice(6), row);
}

async function upload(token: string, bytes: BodyInit) {
  const boundary = crypto.randomUUID();
  const meta = { name: crypto.randomUUID() + ".tsav", parents: ["appDataFolder"] };
  const body = new Blob([
    "--" + boundary + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n" + JSON.stringify(meta),
    "\r\n--" + boundary + "\r\nContent-Type: application/octet-stream\r\n\r\n",
    await new Response(bytes).arrayBuffer(), "\r\n--" + boundary + "--\r\n",
  ]);
  const res = await fetch("https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart&fields=id", {
    method: "POST", redirect: "manual", body,
    headers: { Authorization: "Bearer " + token, "Content-Type": "multipart/related; boundary=" + boundary },
  });
  if (!res.ok) throw await driveFailure("upload", res);
  const { id } = await res.json<{ id: string }>();
  if (!id) throw unavailable();
  fileUrl(id);
  return id;
}

// D1 is a durable upload queue. Publish the immutable Drive key only if the
// same revision still owns the slot after byte-for-byte verification.
export async function moveSlot(env: Env, user: string, slot: string) {
  const row = await env.DB.prepare(
    "SELECT r2_key,size_bytes,sha256 FROM sync_manifests WHERE user_id=? AND slot_key=? AND r2_key GLOB 'd1:*'"
  ).bind(user, slot).first<Manifest>();
  if (!row) return;
  const token = await accessToken(env, user);
  const obj = await readObject(env, row);
  if (!obj) throw unavailable();
  const id = await upload(token, obj.body);
  const key = "drive:" + id;
  try {
    await download(token, id, row);
  } catch (err) {
    await remove(token, id);
    throw err;
  }
  const owns = "EXISTS (SELECT 1 FROM sync_manifests WHERE user_id=? AND slot_key=? AND r2_key=?)";
  // Never delete the new Drive file on an ambiguous D1 transport error.
  const [published] = await env.DB.batch([
    env.DB.prepare("UPDATE sync_manifests SET r2_key=? WHERE user_id=? AND slot_key=? AND r2_key=?")
      .bind(key, user, slot, row.r2_key),
    env.DB.prepare("DELETE FROM object_chunks WHERE user_id=? AND slot_key=? AND " + owns)
      .bind(user, slot, user, slot, key),
    env.DB.prepare("DELETE FROM drive_pending WHERE user_id=? AND slot_key=? AND " + owns)
      .bind(user, slot, user, slot, key),
  ]);
  if (!published!.meta.changes) await remove(token, id);
}

export async function drainDrive(env: Env, now: number) {
  if (!env.DRIVE_TOKEN_KEY) return;
  // Bound each invocation and move failures behind healthy accounts.
  const pending = await env.DB.prepare(
    "UPDATE drive_pending SET retry_at=? WHERE rowid IN (SELECT rowid FROM drive_pending WHERE retry_at<=? ORDER BY retry_at LIMIT 5) RETURNING user_id,slot_key"
  ).bind(now + 3600000, now).all<{ user_id: string; slot_key: string }>();
  for (const item of pending.results) {
    try { await moveSlot(env, item.user_id, item.slot_key); }
    catch (err) { console.warn("Drive upload deferred. D1 copy retained.", err instanceof Error ? err.name : "unknown"); }
  }
  const stale = await env.DB.prepare(
    "UPDATE drive_cleanup SET retry_at=? WHERE rowid IN (SELECT rowid FROM drive_cleanup WHERE retry_at<=? ORDER BY retry_at LIMIT 5) RETURNING user_id,file_id"
  ).bind(now + 3600000, now).all<{ user_id: string; file_id: string }>();
  for (const item of stale.results) {
    try {
      await remove(await accessToken(env, item.user_id), item.file_id);
      await env.DB.prepare("DELETE FROM drive_cleanup WHERE file_id=?").bind(item.file_id).run();
    } catch { console.warn("Drive cleanup deferred."); }
  }
}

export async function purgeDrive(env: Env, user: string) {
  const ids = await env.DB.prepare(
    `SELECT substr(r2_key,7) AS id FROM sync_manifests WHERE user_id=? AND r2_key GLOB 'drive:*'
     UNION SELECT file_id FROM drive_cleanup WHERE user_id=?`
  ).bind(user, user).all<{id: string}>();
  if (!ids.results.length) return;
  const token = await accessToken(env, user);
  for (const row of ids.results) await remove(token, row.id);
}
