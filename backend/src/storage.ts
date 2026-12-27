import { packReplay, unpackReplay } from "./replayPacking";
import { checksumMode, restoreChecksum } from "./tsavCrc";
import { randomBase64Url, sha256Hex } from "./crypto";
import { recordQuotaUsage } from "./rateLimit";
import { Env, HttpError } from "./types";

const CHUNK_BYTES = 128 * 1024;
const MAX_BYTES = 2 * 1024 * 1024 + 24;
const KEEP_REVISIONS = 2;

type ObjectRef = { userId: string } & (
  | { slot: string; revision: number }
  | { replayId: string }
);

function bucket(env: Env): R2Bucket {
  if (!env.SAVES_BUCKET) {
    throw new HttpError(503, "storage_unavailable", "This object requires the SAVES_BUCKET binding");
  }
  return env.SAVES_BUCKET;
}

// Version the representation independently of the raw/DEFLATE envelope.
// Legacy d1:<uuid> rows keep their original interpretation without a migration.
const REPLAY_V1 = "d1:r1:";
const REPLAY_V2 = "d1:r2:";
const SAVE_V1 = "d1:t1:";
const SAVE_V2 = "d1:t2:";
const MAGIC = [0x54, 0x53, 0x41, 0x56];
const REPLAY_KIND = 4;
const PROFILE_KIND = 1;

interface PreparedObject {
  key: string;
  codec: "raw" | "deflate";
  data: Uint8Array;
}

async function deflate(bytes: Uint8Array, format: "deflate" | "deflate-raw" = "deflate") {
  const input = new Response(bytes).body!;
  const stream = input.pipeThrough(new CompressionStream(format));
  return new Uint8Array(await new Response(stream).arrayBuffer());
}

function isV1(bytes: Uint8Array): boolean {
  if (bytes.length < 24 || !MAGIC.every((v, i) => bytes[i] === v)) return false;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
  return bytes[4]! >= 1 && bytes[4]! <= 5 && bytes[5] === 0 &&
    view.getUint16(6, true) === 1 && view.getUint32(8, true) === bytes.length - 24;
}

// t1 retains the CRC and full timestamp. t2 uses a one-byte kind/CRC mode
// and a six-byte timestamp. The whole representation is raw DEFLATE for t2.
// Both group the byte positions of profile counters and bindings together.
function packSave(bytes: Uint8Array, v2: boolean): Uint8Array {
  const result = new Uint8Array(bytes.length - (v2 ? 17 : 11));
  const stride = bytes[4] === PROFILE_KIND ? 4 : 1;
  result[0] = bytes[4]!;
  if (v2) {
    result[0] |= checksumMode(bytes) << 7;
    result.set(bytes.subarray(16, 22), 1);
  }
  let pos = v2 ? 7 : 1;
  for (let lane = 0; lane < stride; lane++) {
    for (let i = (v2 ? 24 : 12) + lane; i < bytes.length; i += stride) result[pos++] = bytes[i]!;
  }
  return result;
}

function restoreSave(data: Uint8Array, size: number, format: string): Uint8Array {
  const replay = format === REPLAY_V1 || format === REPLAY_V2;
  const v2 = format === SAVE_V2;
  const kind = replay ? REPLAY_KIND : v2 ? data[0]! & 127 : data[0]!;
  if (size < 24 || kind < 1 || kind > 5) throw corrupt();
  const bytes = new Uint8Array(size);
  bytes.set(MAGIC);
  bytes[4] = kind;
  bytes[6] = 1;
  new DataView(bytes.buffer).setUint32(8, size - 24, true);
  if (replay) {
    try {
      unpackReplay(data, bytes, format === REPLAY_V2 ? 2 : 1);
    } catch {
      throw corrupt();
    }
  } else {
    const stride = kind === PROFILE_KIND ? 4 : 1;
    let pos = v2 ? 7 : 1;
    for (let lane = 0; lane < stride; lane++) {
      for (let i = (v2 ? 24 : 12) + lane; i < size; i += stride) bytes[i] = data[pos++]!;
    }
    if (v2) {
      bytes.set(data.subarray(1, 7), 16);
      restoreChecksum(bytes, !!(data[0]! & 128));
    }
  }
  return bytes;
}

// Unique keys prevent a losing concurrent upload from deleting the winner.
// Never store more bytes than the previous raw/DEFLATE policy.
export async function prepareObject(env: Env, ref: ObjectRef, bytes: Uint8Array): Promise<PreparedObject> {
  if (env.SAVE_STORAGE === "r2") {
    const key = "slot" in ref
      ? `saves/${ref.userId}/${ref.slot}/r${ref.revision}-${crypto.randomUUID()}.tsav`
      : `replays/${ref.userId}/${ref.replayId}.tsav`;
    return { key, codec: "raw", data: bytes };
  }
  const id = randomBase64Url(16);
  const compressed = await deflate(bytes);
  const limit = Math.min(compressed.length, bytes.length);
  if (isV1(bytes)) {
    if (bytes[4] === REPLAY_KIND) {
      const old = packReplay(bytes, limit);
      const compact = packReplay(bytes, old?.length ?? limit, 2);
      if (compact) return { key: REPLAY_V2 + id, codec: "raw", data: compact };
      if (old) return { key: REPLAY_V1 + id, codec: "raw", data: old };
    } else if (bytes.length <= 32 * 1024 + 24) {
      const old = await deflate(packSave(bytes, false));
      if (!bytes[22] && !bytes[23]) {
        const compact = await deflate(packSave(bytes, true), "deflate-raw");
        if (compact.length < Math.min(limit, old.length)) {
          return { key: SAVE_V2 + id, codec: "deflate", data: compact };
        }
      }
      if (old.length < limit) return { key: SAVE_V1 + id, codec: "deflate", data: old };
    }
  }
  const key = "d1:" + id;
  return compressed.length < bytes.length
    ? { key, codec: "deflate", data: compressed }
    : { key, codec: "raw", data: bytes };
}

// The first statement publishes the manifest (conditional on If-Match) or replay.
// Insert save chunks only if that exact key won the manifest update. D1 batch
// commits metadata, all chunks and retention together, or rolls them all back.
export async function commitObject(
  env: Env, ref: ObjectRef, object: PreparedObject, metadata: D1PreparedStatement[]
): Promise<boolean> {
  const { key, codec, data } = object;
  const statements = [...metadata];
  const isD1 = key.startsWith("d1:");
  if (isD1) {
    for (let offset = 0; offset < data.length; offset += CHUNK_BYTES) {
      const chunk = data.slice(offset, offset + CHUNK_BYTES);
      const insert = `INSERT INTO object_chunks
        (object_key, part, user_id, codec, payload, slot_key, revision, replay_id)`;
      const fields = [key, offset / CHUNK_BYTES, ref.userId, codec, chunk];
      if ("slot" in ref) {
        statements.push(env.DB.prepare(`${insert}
          SELECT ?, ?, ?, ?, ?, slot_key, revision, NULL FROM sync_manifests
          WHERE user_id = ? AND slot_key = ? AND r2_key = ?`
        ).bind(...fields, ref.userId, ref.slot, key));
      } else {
        statements.push(env.DB.prepare(`${insert} VALUES (?, ?, ?, ?, ?, NULL, NULL, ?)`)
          .bind(...fields, ref.replayId));
      }
    }
  }
  if ("slot" in ref && ref.revision > KEEP_REVISIONS) {
    statements.push(env.DB.prepare(
      `DELETE FROM object_chunks WHERE user_id = ? AND slot_key = ? AND revision <= ?
       AND EXISTS (SELECT 1 FROM sync_manifests WHERE user_id = ? AND slot_key = ? AND r2_key = ?)`
    ).bind(ref.userId, ref.slot, ref.revision - KEEP_REVISIONS, ref.userId, ref.slot, key));
  }

  if (!isD1) {
    await bucket(env).put(key, data, { httpMetadata: { contentType: "application/octet-stream" } });
    recordQuotaUsage({ r2_class_a: 1 });
  }
  let published: boolean;
  try {
    const results = await env.DB.batch(statements);
    recordQuotaUsage({
      d1_reads_est: results.reduce((n, r) => n + r.meta.rows_read, 0),
      d1_writes_est: results.reduce((n, r) => n + r.meta.rows_written, 0),
    });
    published = results[0]!.meta.changes === 1;
  } catch (err) {
    if (!isD1) await deleteExternalObjects(env, [key]).catch(() => undefined);
    if (err instanceof Error && err.message.includes("storage_quota_exceeded")) {
      throw new HttpError(413, "storage_quota_exceeded", "Account storage quota exceeded");
    }
    throw err;
  }
  if (!published && !isD1) await deleteExternalObjects(env, [key]);
  if (published && "slot" in ref && env.SAVES_BUCKET && ref.revision > KEEP_REVISIONS) {
    await purgePrefix(env, `saves/${ref.userId}/${ref.slot}/`, ref.revision - KEEP_REVISIONS);
  }
  return published;
}

function corrupt(): HttpError {
  return new HttpError(500, "storage_corrupt", "Stored object failed integrity checks");
}

// Stop before allocating more than the validated size recorded by the upload.
async function inflate(data: Uint8Array, size: number, format: "deflate" | "deflate-raw" = "deflate"): Promise<Uint8Array> {
  const reader = new Response(data).body!.pipeThrough(new DecompressionStream(format)).getReader();
  const bytes = new Uint8Array(size);
  let offset = 0;
  try {
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      if (offset + value.length > size) throw corrupt();
      bytes.set(value, offset);
      offset += value.length;
    }
  } catch {
    await reader.cancel().catch(() => undefined);
    throw corrupt();
  }
  if (offset !== size) throw corrupt();
  return bytes;
}

export async function readObject(
  env: Env, row: { r2_key: string; size_bytes: number; sha256: string }
): Promise<{ body: BodyInit; size: number } | null> {
  if (!row.r2_key.startsWith("d1:")) {
    const obj = await bucket(env).get(row.r2_key);
    recordQuotaUsage({ r2_class_b: 1 });
    return obj;
  }
  const size = row.size_bytes;
  if (size <= 0 || size > MAX_BYTES) throw corrupt();
  // A shared r2 row keeps only its own timestamp. Resolve the owner in
  // this same query so pruning cannot race a second lookup. Never cross users.
  const query = row.r2_key.startsWith(REPLAY_V2)
    ? `SELECT c.part, c.codec,
         CASE WHEN c.replay_group IS NOT NULL AND length(c.payload) = 6
           THEN CAST(c.payload || (SELECT substr(owner.payload, 7) FROM object_chunks AS owner
             WHERE owner.replay_group = c.replay_group AND owner.user_id = c.user_id
               AND length(owner.payload) > 6) AS BLOB)
           ELSE c.payload END AS payload
       FROM object_chunks AS c WHERE c.object_key = ? ORDER BY c.part`
    : "SELECT part, codec, payload FROM object_chunks WHERE object_key = ? ORDER BY part";
  const { results, meta } = await env.DB.prepare(query)
    .bind(row.r2_key).all<{ part: number; codec: string; payload: number[] }>();
  recordQuotaUsage({ d1_reads_est: meta.rows_read });
  if (!results.length) return null;
  if (results.some(chunk => !chunk.payload)) throw corrupt();
  const codec = results[0]!.codec;
  const length = results.reduce((n, chunk) => n + chunk.payload.length, 0);
  if (length > size || (codec !== "raw" && codec !== "deflate")) throw corrupt();
  const data = new Uint8Array(length);
  let offset = 0;
  for (const [index, chunk] of results.entries()) {
    if (chunk.part !== index || chunk.codec !== codec) throw corrupt();
    data.set(chunk.payload, offset);
    offset += chunk.payload.length;
  }
  let body: Uint8Array;
  const format = row.r2_key.slice(0, 6);
  if (format === REPLAY_V1 || format === REPLAY_V2) {
    if (codec !== "raw") throw corrupt();
    body = restoreSave(data, size, format);
  } else if (format === SAVE_V1 || format === SAVE_V2) {
    if (codec !== "deflate" || size < 24) throw corrupt();
    const fields = format === SAVE_V2
      ? await inflate(data, size - 17, "deflate-raw")
      : await inflate(data, size - 11);
    body = restoreSave(fields, size, format);
  } else {
    body = codec === "raw" ? data : await inflate(data, size);
  }
  if (body.length !== size || await sha256Hex(body) !== row.sha256) throw corrupt();
  return { body, size };
}

// D1 deletes replay chunks and account data via foreign key cascades.
export async function deleteExternalObjects(env: Env, keys: string[]) {
  const external = keys.filter(key => !key.startsWith("d1:"));
  if (external.length) {
    await bucket(env).delete(external);
    recordQuotaUsage({ r2_class_a: external.length });
  }
}

async function purgePrefix(env: Env, prefix: string, throughRevision?: number) {
  let cursor: string | undefined;
  do {
    const page = await bucket(env).list({ prefix, cursor });
    recordQuotaUsage({ r2_class_b: 1 });
    const keys = page.objects.map(o => o.key).filter(key => {
      if (throughRevision === undefined) return true;
      const match = /^r(\d+)-/.exec(key.slice(prefix.length));
      return match && Number(match[1]) <= throughRevision;
    });
    await deleteExternalObjects(env, keys);
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
}

export async function purgeExternalUserData(env: Env, userId: string) {
  if (!env.SAVES_BUCKET) return;
  await purgePrefix(env, `saves/${userId}/`);
  await purgePrefix(env, `replays/${userId}/`);
}
