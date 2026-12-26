import { authenticateRequest, readJsonBody } from "../auth/routes";
import { sha256Hex } from "../crypto";
import { checkSlidingRateLimit, recordQuotaUsage } from "../rateLimit";
import { Env, HttpError } from "../types";

export const MAX_USER_STORAGE_BYTES = 26_214_400; // 25 MB
const TSAV_HEADER_SIZE = 24;
const TSAV_VERSION = 1;
const MAX_EVENTS_BATCH = 50;
const MAX_EVENT_PAYLOAD_BYTES = 4096;
const RETENTION_REVISIONS_PER_SLOT = 2;

export const enum SaveKind {
  Profile = 1,
  Records = 2,
  RunCheckpoint = 3,
  Replay = 4,
  Seasonal = 5,
}

interface SlotSpec {
  slotKey: string;
  maxPayloadBytes: number;
  expectedKind: SaveKind;
}

const FIXED_SLOTS: ReadonlyMap<string, SlotSpec> = new Map([
  ["profile", { slotKey: "profile", maxPayloadBytes: 32 * 1024, expectedKind: SaveKind.Profile }],
  ["records", { slotKey: "records", maxPayloadBytes: 512 * 1024, expectedKind: SaveKind.Records }],
  ["winter", { slotKey: "winter", maxPayloadBytes: 256 * 1024, expectedKind: SaveKind.Seasonal }],
  [
    "run-marathon",
    { slotKey: "run-marathon", maxPayloadBytes: 8 * 1024, expectedKind: SaveKind.RunCheckpoint },
  ],
  [
    "run-sprint",
    { slotKey: "run-sprint", maxPayloadBytes: 8 * 1024, expectedKind: SaveKind.RunCheckpoint },
  ],
  [
    "run-ultra",
    { slotKey: "run-ultra", maxPayloadBytes: 8 * 1024, expectedKind: SaveKind.RunCheckpoint },
  ],
  [
    "run-zen",
    { slotKey: "run-zen", maxPayloadBytes: 8 * 1024, expectedKind: SaveKind.RunCheckpoint },
  ],
  [
    "run-daily",
    { slotKey: "run-daily", maxPayloadBytes: 8 * 1024, expectedKind: SaveKind.RunCheckpoint },
  ],
]);

const REPLAY_SLOT_RE = /^replay-best-([a-z0-9-]{1,32})$/;
const EVENT_ID_RE = /^[A-Za-z0-9._:-]{1,128}$/;
const EVENT_KIND_RE = /^[A-Za-z0-9._:-]{1,64}$/;

const CUMULATIVE_STAT_KEYS = [
  "runs",
  "lines",
  "pieces",
  "quads",
  "spins",
  "perfects",
  "sprints",
  "wins",
  "doubles",
  "triples",
  "tSpinDoubles",
  "holds",
  "drops",
  "flips180",
  "garbageCanceled",
  "timeMs",
] as const;

type CumulativeStatKey = (typeof CUMULATIVE_STAT_KEYS)[number];

export interface StatsEventsSummary {
  event_count: number;
  runs: number;
  lines: number;
  pieces: number;
  quads: number;
  spins: number;
  perfects: number;
  combo: number;
  sprints: number;
  wins: number;
  doubles: number;
  triples: number;
  tSpinDoubles: number;
  holds: number;
  drops: number;
  flips180: number;
  garbageCanceled: number;
  timeMs: number;
  unlockedBits: [string, string];
  records_clear_gen: number;
}

interface ManifestRow {
  slot_key: string;
  revision: number;
  sha256: string;
  size_bytes: number;
  r2_key: string;
  updated_at: number;
  updated_device_id: string | null;
}

interface ManifestDto {
  slot_key: string;
  revision: number;
  sha256: string;
  size_bytes: number;
  updated_at: number;
  updated_device_id: string | null;
}

// IEEE-802.3 CRC32 lookup table (polynomial 0xEDB88320)
const CRC32_TABLE = (() => {
  const table = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let bit = 0; bit < 8; bit++) {
      c = (c & 1) !== 0 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    }
    table[i] = c >>> 0;
  }
  return table;
})();

function updateCrc32(crc: number, bytes: Uint8Array): number {
  let c = crc >>> 0;
  for (let i = 0; i < bytes.length; i++) {
    c = (CRC32_TABLE[(c ^ bytes[i]!) & 0xff]! ^ (c >>> 8)) >>> 0;
  }
  return c;
}

export function crc32(bytes: Uint8Array): number {
  return (updateCrc32(0xffffffff, bytes) ^ 0xffffffff) >>> 0;
}

/**
 * Matches C++ BinarySave::ComputeFrameCrc:
 * covers kind (4..5), version (6..7), payloadSize (8..11), savedUnixMs (16..23), and payload (24..).
 */
export function computeFrameCrc32(bytes: Uint8Array): number {
  let c = 0xffffffff;
  c = updateCrc32(c, bytes.subarray(4, 12));
  c = updateCrc32(c, bytes.subarray(16, 24));
  c = updateCrc32(c, bytes.subarray(24));
  return (c ^ 0xffffffff) >>> 0;
}

function syncJson(
  data: unknown,
  status = 200,
  extraHeaders?: Record<string, string>
): Response {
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
      "Too many sync requests; please try again later",
      { "Retry-After": String(res.retryAfterSec) }
    );
  }
}

function requireSavesBucket(env: Env): R2Bucket {
  if (!env.SAVES_BUCKET) {
    throw new HttpError(500, "server_misconfigured", "SAVES_BUCKET is not configured");
  }
  return env.SAVES_BUCKET;
}

function resolveSlotSpec(rawSlotSegment: string): SlotSpec {
  if (!rawSlotSegment || rawSlotSegment.includes("/")) {
    throw new HttpError(400, "invalid_slot", "Invalid sync slot");
  }
  let slotKey: string;
  try {
    slotKey = decodeURIComponent(rawSlotSegment);
  } catch {
    throw new HttpError(400, "invalid_slot", "Invalid sync slot encoding");
  }
  if (slotKey !== rawSlotSegment) {
    // Valid slot keys are strictly lowercase ASCII [a-z0-9-] and never need percent-encoding
    throw new HttpError(400, "invalid_slot", "Invalid sync slot");
  }

  const fixed = FIXED_SLOTS.get(slotKey);
  if (fixed) {
    return fixed;
  }

  if (REPLAY_SLOT_RE.test(slotKey)) {
    return {
      slotKey,
      maxPayloadBytes: 2 * 1024 * 1024,
      expectedKind: SaveKind.Replay,
    };
  }

  throw new HttpError(400, "invalid_slot", `Unsupported sync slot: ${slotKey}`);
}

function validateTsav(buf: ArrayBuffer, spec: SlotSpec): void {
  if (buf.byteLength > spec.maxPayloadBytes + TSAV_HEADER_SIZE) {
    throw new HttpError(
      413,
      "payload_too_large",
      `Slot ${spec.slotKey} exceeds max payload size (${spec.maxPayloadBytes} bytes)`
    );
  }
  if (buf.byteLength < TSAV_HEADER_SIZE) {
    throw new HttpError(400, "invalid_tsav", "TSAV file is truncated (< 24 bytes)");
  }

  const bytes = new Uint8Array(buf);
  if (
    bytes[0] !== 0x54 || // 'T'
    bytes[1] !== 0x53 || // 'S'
    bytes[2] !== 0x41 || // 'A'
    bytes[3] !== 0x56    // 'V'
  ) {
    throw new HttpError(400, "invalid_tsav", "Invalid TSAV magic header");
  }

  const view = new DataView(buf);
  const kind = view.getUint16(4, true);
  const version = view.getUint16(6, true);
  const payloadSize = view.getUint32(8, true);
  const expectedCrc = view.getUint32(12, true);

  if (kind !== spec.expectedKind) {
    throw new HttpError(
      400,
      "invalid_tsav",
      `TSAV SaveKind ${kind} does not match slot ${spec.slotKey} (expected ${spec.expectedKind})`
    );
  }
  if (version !== TSAV_VERSION) {
    throw new HttpError(400, "invalid_tsav", `Unsupported TSAV version ${version}`);
  }
  if (payloadSize !== buf.byteLength - TSAV_HEADER_SIZE) {
    throw new HttpError(400, "invalid_tsav", "TSAV payloadSize does not match byte length");
  }
  if (payloadSize > spec.maxPayloadBytes) {
    throw new HttpError(
      413,
      "payload_too_large",
      `Slot ${spec.slotKey} exceeds max payload size (${spec.maxPayloadBytes} bytes)`
    );
  }

  const frameCrc = computeFrameCrc32(bytes);
  const payloadCrc = crc32(bytes.subarray(TSAV_HEADER_SIZE));
  if (expectedCrc !== frameCrc && expectedCrc !== payloadCrc) {
    throw new HttpError(400, "invalid_tsav", "TSAV CRC32 checksum mismatch");
  }
}

type IfMatchParse =
  | { kind: "missing" }
  | { kind: "invalid" }
  | { kind: "valid"; revision: number };

function parseIfMatchHeader(header: string | null): IfMatchParse {
  if (header === null) {
    return { kind: "missing" };
  }
  let trimmed = header.trim();
  if (trimmed.length === 0) {
    return { kind: "missing" };
  }
  if (trimmed.startsWith('"') && trimmed.endsWith('"') && trimmed.length >= 2) {
    trimmed = trimmed.slice(1, -1).trim();
  }
  if (!/^(0|[1-9][0-9]*)$/.test(trimmed)) {
    return { kind: "invalid" };
  }
  const num = Number(trimmed);
  if (!Number.isSafeInteger(num) || num < 0) {
    return { kind: "invalid" };
  }
  return { kind: "valid", revision: num };
}

function toManifestDto(row: ManifestRow): ManifestDto {
  return {
    slot_key: row.slot_key,
    revision: row.revision,
    sha256: row.sha256,
    size_bytes: row.size_bytes,
    updated_at: row.updated_at,
    updated_device_id: row.updated_device_id,
  };
}

function isNoSuchTableError(err: unknown): boolean {
  return err instanceof Error && /no such table:\s*replays/i.test(err.message);
}

async function getReplaysUsedBytes(env: Env, userId: string): Promise<number> {
  try {
    const row = await env.DB.prepare(
      `SELECT COALESCE(SUM(size_bytes), 0) AS total FROM replays WHERE user_id = ?`
    )
      .bind(userId)
      .first<{ total: number }>();
    recordQuotaUsage({ d1_reads_est: 1 });
    return Number(row?.total ?? 0);
  } catch (err) {
    if (isNoSuchTableError(err)) {
      return 0;
    }
    throw err;
  }
}

async function getTotalStorageBytes(env: Env, userId: string): Promise<number> {
  const manifestRow = await env.DB.prepare(
    `SELECT COALESCE(SUM(size_bytes), 0) AS total FROM sync_manifests WHERE user_id = ?`
  )
    .bind(userId)
    .first<{ total: number }>();
  recordQuotaUsage({ d1_reads_est: 1 });
  const manifestsBytes = Number(manifestRow?.total ?? 0);
  const replaysBytes = await getReplaysUsedBytes(env, userId);
  return manifestsBytes + replaysBytes;
}

async function pruneOldSlotRevisions(
  bucket: R2Bucket,
  prefix: string,
  keepLatestKey: string,
  keepCount = RETENTION_REVISIONS_PER_SLOT
): Promise<void> {
  const allObjects: Array<{ key: string; rev: number; uploadedMs: number }> = [];
  let cursor: string | undefined;
  do {
    const listed = await bucket.list({ prefix, cursor });
    recordQuotaUsage({ r2_class_b: 1 });
    for (const obj of listed.objects) {
      const name = obj.key.slice(prefix.length);
      const m = /^r(\d+)-/.exec(name);
      const rev = m ? Number(m[1]) : -1;
      allObjects.push({
        key: obj.key,
        rev,
        uploadedMs: obj.uploaded ? obj.uploaded.getTime() : 0,
      });
    }
    cursor = listed.truncated ? listed.cursor : undefined;
  } while (cursor);

  if (allObjects.length <= keepCount) {
    return;
  }

  allObjects.sort((a, b) => {
    if (b.rev !== a.rev) {
      return b.rev - a.rev;
    }
    return b.uploadedMs - a.uploadedMs;
  });

  const keepSet = new Set<string>([keepLatestKey]);
  for (const item of allObjects) {
    if (keepSet.size >= keepCount) {
      break;
    }
    keepSet.add(item.key);
  }

  const toDelete = allObjects
    .filter((item) => !keepSet.has(item.key))
    .map((item) => item.key);

  if (toDelete.length > 0) {
    await bucket.delete(toDelete);
    recordQuotaUsage({ r2_class_a: toDelete.length });
  }
}

function matchesIfNoneMatch(
  header: string | null,
  revision: number,
  sha256: string
): boolean {
  if (!header) {
    return false;
  }
  const exactEtag = `"${revision}-${sha256}"`;
  const revOnlyEtag = `"${revision}"`;
  const candidates = header.split(",").map((s) => s.trim());
  for (const raw of candidates) {
    if (raw === "*") {
      return true;
    }
    const normalized = raw.startsWith("W/") ? raw.slice(2).trim() : raw;
    if (
      normalized === exactEtag ||
      normalized === `${revision}-${sha256}` ||
      normalized === revOnlyEtag ||
      normalized === String(revision)
    ) {
      return true;
    }
  }
  return false;
}

function parseNonNegInt(value: unknown, fieldName: string): number {
  if (
    typeof value !== "number" ||
    !Number.isInteger(value) ||
    value < 0 ||
    value > Number.MAX_SAFE_INTEGER
  ) {
    throw new HttpError(
      400,
      "invalid_event_payload",
      `Field ${fieldName} must be a non-negative safe integer`
    );
  }
  return value;
}

function parseU64BitMaskElement(value: unknown, index: number): bigint {
  let parsed: bigint;
  if (typeof value === "number") {
    if (!Number.isInteger(value) || value < 0 || value > Number.MAX_SAFE_INTEGER) {
      throw new HttpError(
        400,
        "invalid_event_payload",
        `unlockedBits[${index}] number must be a non-negative safe integer`
      );
    }
    parsed = BigInt(value);
  } else if (typeof value === "string") {
    const trimmed = value.trim();
    if (/^0x[0-9a-fA-F]{1,16}$/.test(trimmed) || /^[0-9]{1,20}$/.test(trimmed)) {
      parsed = BigInt(trimmed);
    } else {
      throw new HttpError(
        400,
        "invalid_event_payload",
        `unlockedBits[${index}] string must be decimal or 0x-hex u64`
      );
    }
  } else {
    throw new HttpError(
      400,
      "invalid_event_payload",
      `unlockedBits[${index}] must be a number or u64 string`
    );
  }
  if (parsed < 0n || parsed > 0xffffffffffffffffn) {
    throw new HttpError(
      400,
      "invalid_event_payload",
      `unlockedBits[${index}] out of uint64 range`
    );
  }
  return parsed;
}

function parseUnlockedBitsPair(value: unknown): [bigint, bigint] {
  if (!Array.isArray(value) || value.length !== 2) {
    throw new HttpError(
      400,
      "invalid_event_payload",
      "unlockedBits must be a 2-element array"
    );
  }
  return [
    parseU64BitMaskElement(value[0], 0),
    parseU64BitMaskElement(value[1], 1),
  ];
}

function validateEventPayload(kind: string, payload: Record<string, unknown>): void {
  if (kind === "stats_delta") {
    for (const key of CUMULATIVE_STAT_KEYS) {
      if (payload[key] !== undefined) {
        parseNonNegInt(payload[key], key);
      }
    }
    if (payload.combo !== undefined) {
      parseNonNegInt(payload.combo, "combo");
    }
    if (payload.bestCombo !== undefined) {
      parseNonNegInt(payload.bestCombo, "bestCombo");
    }
    if (payload.unlockedBits !== undefined) {
      parseUnlockedBitsPair(payload.unlockedBits);
    }
  } else if (kind === "achievement_unlock") {
    if (payload.unlockedBits !== undefined) {
      parseUnlockedBitsPair(payload.unlockedBits);
    }
    if (payload.achievement_index !== undefined) {
      const idx = parseNonNegInt(payload.achievement_index, "achievement_index");
      if (idx >= 120) {
        throw new HttpError(
          400,
          "invalid_event_payload",
          "achievement_index must be < 120"
        );
      }
    }
  } else if (kind === "records_clear") {
    if (payload.generation !== undefined) {
      parseNonNegInt(payload.generation, "generation");
    }
  }
}

async function computeUserEventsSummary(
  env: Env,
  userId: string
): Promise<StatsEventsSummary> {
  const rows = await env.DB.prepare(
    `SELECT kind, payload_json
     FROM sync_events
     WHERE user_id = ?`
  )
    .bind(userId)
    .all<{ kind: string; payload_json: string }>();
  recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });

  const totals: Record<CumulativeStatKey, number> = {
    runs: 0,
    lines: 0,
    pieces: 0,
    quads: 0,
    spins: 0,
    perfects: 0,
    sprints: 0,
    wins: 0,
    doubles: 0,
    triples: 0,
    tSpinDoubles: 0,
    holds: 0,
    drops: 0,
    flips180: 0,
    garbageCanceled: 0,
    timeMs: 0,
  };
  let bestCombo = 0;
  let bit0 = 0n;
  let bit1 = 0n;
  let recordsClearGen = 0;

  for (const row of rows.results) {
    let payload: Record<string, unknown>;
    try {
      const parsed: unknown = JSON.parse(row.payload_json);
      if (typeof parsed !== "object" || parsed === null || Array.isArray(parsed)) {
        continue;
      }
      payload = parsed as Record<string, unknown>;
    } catch {
      continue;
    }

    if (row.kind === "stats_delta") {
      for (const key of CUMULATIVE_STAT_KEYS) {
        const val = payload[key];
        if (typeof val === "number" && Number.isInteger(val) && val >= 0) {
          totals[key] += val;
        }
      }
      const comboVal = payload.combo;
      if (typeof comboVal === "number" && Number.isInteger(comboVal) && comboVal >= 0) {
        bestCombo = Math.max(bestCombo, comboVal);
      }
      const bestComboAlias = payload.bestCombo;
      if (
        typeof bestComboAlias === "number" &&
        Number.isInteger(bestComboAlias) &&
        bestComboAlias >= 0
      ) {
        bestCombo = Math.max(bestCombo, bestComboAlias);
      }
      if (Array.isArray(payload.unlockedBits) && payload.unlockedBits.length === 2) {
        try {
          const [b0, b1] = parseUnlockedBitsPair(payload.unlockedBits);
          bit0 = (bit0 | b0) & 0xffffffffffffffffn;
          bit1 = (bit1 | b1) & 0xffffffffffffffffn;
        } catch {
          // Ignore malformed stored bits
        }
      }
    } else if (row.kind === "achievement_unlock") {
      if (Array.isArray(payload.unlockedBits) && payload.unlockedBits.length === 2) {
        try {
          const [b0, b1] = parseUnlockedBitsPair(payload.unlockedBits);
          bit0 = (bit0 | b0) & 0xffffffffffffffffn;
          bit1 = (bit1 | b1) & 0xffffffffffffffffn;
        } catch {
          // Ignore malformed stored bits
        }
      }
      const idx = payload.achievement_index;
      if (typeof idx === "number" && Number.isInteger(idx) && idx >= 0 && idx < 120) {
        if (idx < 64) {
          bit0 = (bit0 | (1n << BigInt(idx))) & 0xffffffffffffffffn;
        } else {
          bit1 = (bit1 | (1n << BigInt(idx - 64))) & 0xffffffffffffffffn;
        }
      }
    } else if (row.kind === "records_clear") {
      const gen = payload.generation;
      if (typeof gen === "number" && Number.isInteger(gen) && gen >= 0) {
        recordsClearGen = Math.max(recordsClearGen, gen);
      }
    }
  }

  return {
    event_count: rows.results.length,
    ...totals,
    combo: bestCombo,
    unlockedBits: [`0x${bit0.toString(16)}`, `0x${bit1.toString(16)}`],
    records_clear_gen: recordsClearGen,
  };
}

export async function handleSyncRoute(
  request: Request,
  env: Env,
  url: URL
): Promise<Response | null> {
  const path = url.pathname;
  const method = request.method.toUpperCase();

  // GET /sync/manifest
  if (path === "/sync/manifest" && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`sync:read:user:${auth.userId}`, 60, 60_000);

    const rows = await env.DB.prepare(
      `SELECT slot_key, revision, sha256, size_bytes, r2_key, updated_at, updated_device_id
       FROM sync_manifests
       WHERE user_id = ?
       ORDER BY slot_key ASC`
    )
      .bind(auth.userId)
      .all<ManifestRow>();
    recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });

    let manifestBytes = 0;
    const slots: ManifestDto[] = rows.results.map((r) => {
      manifestBytes += Number(r.size_bytes ?? 0);
      return toManifestDto(r);
    });

    const replaysBytes = await getReplaysUsedBytes(env, auth.userId);
    const cursorRow = await env.DB.prepare(
      `SELECT COALESCE(MAX(created_at), 0) AS cursor_ms
       FROM sync_events
       WHERE user_id = ?`
    )
      .bind(auth.userId)
      .first<{ cursor_ms: number }>();
    recordQuotaUsage({ d1_reads_est: 1 });

    return syncJson({
      slots,
      used_bytes: manifestBytes + replaysBytes,
      max_bytes: MAX_USER_STORAGE_BYTES,
      events_cursor: Number(cursorRow?.cursor_ms ?? 0),
      server_time_ms: Date.now(),
    });
  }

  // PUT /sync/upload/:slot
  if (path.startsWith("/sync/upload/") && method === "PUT") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`sync:upload:user:${auth.userId}`, 30, 60_000);

    const bucket = requireSavesBucket(env);
    const rawSlot = path.slice("/sync/upload/".length);
    const slotSpec = resolveSlotSpec(rawSlot);

    // Early Content-Length guard per slot
    const maxTotalBytes = slotSpec.maxPayloadBytes + TSAV_HEADER_SIZE;
    const contentLengthHeader = request.headers.get("content-length");
    if (contentLengthHeader !== null) {
      const len = Number(contentLengthHeader);
      if (!Number.isFinite(len) || len < 0) {
        throw new HttpError(400, "invalid_content_length", "Invalid Content-Length header");
      }
      if (len > maxTotalBytes) {
        throw new HttpError(
          413,
          "payload_too_large",
          `Slot ${slotSpec.slotKey} exceeds max upload size (${maxTotalBytes} bytes)`
        );
      }
    }

    const ifMatch = parseIfMatchHeader(request.headers.get("if-match"));
    if (ifMatch.kind === "invalid") {
      throw new HttpError(400, "invalid_if_match", "If-Match must be a non-negative integer revision");
    }

    if (ifMatch.kind === "missing") {
      const current = await env.DB.prepare(
        `SELECT slot_key, revision, sha256, size_bytes, r2_key, updated_at, updated_device_id
         FROM sync_manifests
         WHERE user_id = ? AND slot_key = ?`
      )
        .bind(auth.userId, slotSpec.slotKey)
        .first<ManifestRow>();
      recordQuotaUsage({ d1_reads_est: 1 });

      return syncJson(
        {
          error: "revision_conflict",
          message: "If-Match revision header is required",
          current: current ? toManifestDto(current) : null,
        },
        409
      );
    }

    const buf = await request.arrayBuffer();
    if (buf.byteLength > maxTotalBytes) {
      throw new HttpError(
        413,
        "payload_too_large",
        `Slot ${slotSpec.slotKey} exceeds max upload size (${maxTotalBytes} bytes)`
      );
    }
    validateTsav(buf, slotSpec);

    const current = await env.DB.prepare(
      `SELECT slot_key, revision, sha256, size_bytes, r2_key, updated_at, updated_device_id
       FROM sync_manifests
       WHERE user_id = ? AND slot_key = ?`
    )
      .bind(auth.userId, slotSpec.slotKey)
      .first<ManifestRow>();
    recordQuotaUsage({ d1_reads_est: 1 });

    const expectedRevision = ifMatch.revision;
    if (!current && expectedRevision !== 0) {
      return syncJson(
        {
          error: "revision_conflict",
          message: "Slot does not exist yet; expected If-Match: 0",
          current: null,
        },
        409
      );
    }
    if (current && expectedRevision !== current.revision) {
      return syncJson(
        {
          error: "revision_conflict",
          message: "Revision mismatch",
          current: toManifestDto(current),
        },
        409
      );
    }

    // Check 25 MB/user total storage quota across sync_manifests + replays
    const existingTotalBytes = await getTotalStorageBytes(env, auth.userId);
    const oldSlotBytes = current ? Number(current.size_bytes) : 0;
    const projectedBytes = existingTotalBytes - oldSlotBytes + buf.byteLength;
    if (projectedBytes > MAX_USER_STORAGE_BYTES) {
      throw new HttpError(
        413,
        "storage_quota_exceeded",
        `Storage quota exceeded (${projectedBytes} > ${MAX_USER_STORAGE_BYTES} bytes)`
      );
    }

    const sha256 = await sha256Hex(new Uint8Array(buf));
    const nextRevision = expectedRevision + 1;
    const nowMs = Date.now();
    const slotPrefix = `saves/${auth.userId}/${slotSpec.slotKey}/`;
    const r2Key = `${slotPrefix}r${nextRevision}-${sha256.slice(0, 12)}.tsav`;

    await bucket.put(r2Key, buf, {
      httpMetadata: {
        contentType: "application/octet-stream",
      },
      customMetadata: {
        userId: auth.userId,
        slotKey: slotSpec.slotKey,
        revision: String(nextRevision),
        sha256,
      },
    });
    recordQuotaUsage({ r2_class_a: 1 });

    let writeChanges = 0;
    if (expectedRevision === 0) {
      const insertRes = await env.DB.prepare(
        `INSERT INTO sync_manifests (
          user_id, slot_key, revision, sha256, size_bytes, r2_key, updated_at, updated_device_id
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(user_id, slot_key) DO NOTHING`
      )
        .bind(
          auth.userId,
          slotSpec.slotKey,
          nextRevision,
          sha256,
          buf.byteLength,
          r2Key,
          nowMs,
          auth.deviceId
        )
        .run();
      recordQuotaUsage({ d1_writes_est: 1 });
      writeChanges = insertRes.meta.changes ?? 0;
    } else {
      const updateRes = await env.DB.prepare(
        `UPDATE sync_manifests
         SET revision = ?, sha256 = ?, size_bytes = ?, r2_key = ?, updated_at = ?, updated_device_id = ?
         WHERE user_id = ? AND slot_key = ? AND revision = ?`
      )
        .bind(
          nextRevision,
          sha256,
          buf.byteLength,
          r2Key,
          nowMs,
          auth.deviceId,
          auth.userId,
          slotSpec.slotKey,
          expectedRevision
        )
        .run();
      recordQuotaUsage({ d1_writes_est: 1 });
      writeChanges = updateRes.meta.changes ?? 0;
    }

    if (writeChanges !== 1) {
      // Clean up orphaned object from lost concurrent write race
      await bucket.delete(r2Key);
      recordQuotaUsage({ r2_class_a: 1 });

      const latest = await env.DB.prepare(
        `SELECT slot_key, revision, sha256, size_bytes, r2_key, updated_at, updated_device_id
         FROM sync_manifests
         WHERE user_id = ? AND slot_key = ?`
      )
        .bind(auth.userId, slotSpec.slotKey)
        .first<ManifestRow>();
      recordQuotaUsage({ d1_reads_est: 1 });

      return syncJson(
        {
          error: "revision_conflict",
          message: "Concurrent revision conflict",
          current: latest ? toManifestDto(latest) : null,
        },
        409
      );
    }

    await pruneOldSlotRevisions(bucket, slotPrefix, r2Key, RETENTION_REVISIONS_PER_SLOT);

    const etag = `"${nextRevision}-${sha256}"`;
    return syncJson(
      {
        slot_key: slotSpec.slotKey,
        revision: nextRevision,
        sha256,
        size_bytes: buf.byteLength,
        updated_at: nowMs,
        updated_device_id: auth.deviceId,
      },
      200,
      {
        ETag: etag,
        "X-Sync-Revision": String(nextRevision),
        "X-Sync-Sha256": sha256,
      }
    );
  }

  // GET /sync/download/:slot
  if (path.startsWith("/sync/download/") && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`sync:read:user:${auth.userId}`, 60, 60_000);

    const bucket = requireSavesBucket(env);
    const rawSlot = path.slice("/sync/download/".length);
    const slotSpec = resolveSlotSpec(rawSlot);

    const row = await env.DB.prepare(
      `SELECT slot_key, revision, sha256, size_bytes, r2_key, updated_at, updated_device_id
       FROM sync_manifests
       WHERE user_id = ? AND slot_key = ?`
    )
      .bind(auth.userId, slotSpec.slotKey)
      .first<ManifestRow>();
    recordQuotaUsage({ d1_reads_est: 1 });

    if (!row) {
      throw new HttpError(404, "slot_not_found", `No cloud save found for slot ${slotSpec.slotKey}`);
    }

    const etag = `"${row.revision}-${row.sha256}"`;
    if (matchesIfNoneMatch(request.headers.get("if-none-match"), row.revision, row.sha256)) {
      return new Response(null, {
        status: 304,
        headers: {
          ETag: etag,
          "X-Sync-Revision": String(row.revision),
          "X-Sync-Sha256": row.sha256,
          "Cache-Control": "no-store",
          "X-Content-Type-Options": "nosniff",
        },
      });
    }

    const obj = await bucket.get(row.r2_key);
    recordQuotaUsage({ r2_class_b: 1 });
    if (!obj) {
      throw new HttpError(404, "slot_object_missing", "Cloud save object missing from storage");
    }

    return new Response(obj.body, {
      status: 200,
      headers: {
        "Content-Type": "application/octet-stream",
        ETag: etag,
        "X-Sync-Revision": String(row.revision),
        "X-Sync-Sha256": row.sha256,
        "Cache-Control": "no-store",
        "X-Content-Type-Options": "nosniff",
      },
    });
  }

  // POST /sync/events
  if (path === "/sync/events" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`sync:events:user:${auth.userId}`, 30, 60_000);

    const body = await readJsonBody(request, 64 * 1024);
    if (!Array.isArray(body.events)) {
      throw new HttpError(400, "invalid_request", "events must be an array");
    }
    if (body.events.length > MAX_EVENTS_BATCH) {
      throw new HttpError(
        400,
        "too_many_events",
        `Maximum ${MAX_EVENTS_BATCH} events per batch`
      );
    }

    const validatedEvents: Array<{
      event_id: string;
      kind: string;
      payloadJson: string;
    }> = [];

    for (let i = 0; i < body.events.length; i++) {
      const item: unknown = body.events[i];
      if (typeof item !== "object" || item === null || Array.isArray(item)) {
        throw new HttpError(400, "invalid_event", `events[${i}] must be an object`);
      }
      const ev = item as Record<string, unknown>;
      if (typeof ev.event_id !== "string" || !EVENT_ID_RE.test(ev.event_id)) {
        throw new HttpError(400, "invalid_event_id", `events[${i}].event_id is invalid`);
      }
      if (typeof ev.kind !== "string" || !EVENT_KIND_RE.test(ev.kind)) {
        throw new HttpError(400, "invalid_event_kind", `events[${i}].kind is invalid`);
      }
      if (
        typeof ev.payload !== "object" ||
        ev.payload === null ||
        Array.isArray(ev.payload)
      ) {
        throw new HttpError(
          400,
          "invalid_event_payload",
          `events[${i}].payload must be a JSON object`
        );
      }

      const payloadObj = ev.payload as Record<string, unknown>;
      validateEventPayload(ev.kind, payloadObj);

      const payloadJson = JSON.stringify(payloadObj);
      if (payloadJson.length > MAX_EVENT_PAYLOAD_BYTES) {
        throw new HttpError(
          413,
          "payload_too_large",
          `events[${i}].payload exceeds ${MAX_EVENT_PAYLOAD_BYTES} bytes`
        );
      }

      validatedEvents.push({
        event_id: ev.event_id,
        kind: ev.kind,
        payloadJson,
      });
    }

    const acceptedIds: string[] = [];
    const duplicateIds: string[] = [];
    const nowMs = Date.now();

    if (validatedEvents.length > 0) {
      const stmts = validatedEvents.map((ev, idx) =>
        env.DB.prepare(
          `INSERT OR IGNORE INTO sync_events (user_id, event_id, kind, payload_json, created_at)
           VALUES (?, ?, ?, ?, ?)`
        ).bind(auth.userId, ev.event_id, ev.kind, ev.payloadJson, nowMs + idx)
      );

      const results = await env.DB.batch(stmts);
      recordQuotaUsage({ d1_writes_est: validatedEvents.length });

      for (let i = 0; i < validatedEvents.length; i++) {
        const res = results[i];
        const evId = validatedEvents[i]!.event_id;
        if (res && (res.meta.changes ?? 0) === 1) {
          acceptedIds.push(evId);
        } else {
          duplicateIds.push(evId);
        }
      }
    }

    const summary = await computeUserEventsSummary(env, auth.userId);
    return syncJson({
      accepted_ids: acceptedIds,
      duplicate_ids: duplicateIds,
      summary,
    });
  }

  // GET /sync/events
  if (path === "/sync/events" && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`sync:events:user:${auth.userId}`, 30, 60_000);

    const sinceRaw = url.searchParams.get("since");
    let sinceMs = 0;
    if (sinceRaw !== null) {
      const parsed = Number(sinceRaw);
      if (!Number.isInteger(parsed) || parsed < 0) {
        throw new HttpError(400, "invalid_query", "since must be a non-negative integer");
      }
      sinceMs = parsed;
    }

    const limitRaw = url.searchParams.get("limit");
    let limit = 100;
    if (limitRaw !== null) {
      const parsed = Number(limitRaw);
      if (!Number.isInteger(parsed) || parsed < 1 || parsed > 200) {
        throw new HttpError(400, "invalid_query", "limit must be an integer between 1 and 200");
      }
      limit = parsed;
    }

    const kindFilter = url.searchParams.get("kind");
    if (kindFilter !== null && !EVENT_KIND_RE.test(kindFilter)) {
      throw new HttpError(400, "invalid_query", "Invalid kind filter");
    }

    const rows = kindFilter
      ? await env.DB.prepare(
          `SELECT event_id, kind, payload_json, created_at
           FROM sync_events
           WHERE user_id = ? AND created_at >= ? AND kind = ?
           ORDER BY created_at ASC
           LIMIT ?`
        )
          .bind(auth.userId, sinceMs, kindFilter, limit)
          .all<{ event_id: string; kind: string; payload_json: string; created_at: number }>()
      : await env.DB.prepare(
          `SELECT event_id, kind, payload_json, created_at
           FROM sync_events
           WHERE user_id = ? AND created_at >= ?
           ORDER BY created_at ASC
           LIMIT ?`
        )
          .bind(auth.userId, sinceMs, limit)
          .all<{ event_id: string; kind: string; payload_json: string; created_at: number }>();
    recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });

    const events = rows.results.map((r) => {
      let payload: unknown = {};
      try {
        payload = JSON.parse(r.payload_json);
      } catch {
        payload = {};
      }
      return {
        event_id: r.event_id,
        kind: r.kind,
        payload,
        created_at: r.created_at,
      };
    });

    const summary = await computeUserEventsSummary(env, auth.userId);
    return syncJson({
      events,
      summary,
      server_time_ms: Date.now(),
    });
  }

  return null;
}
