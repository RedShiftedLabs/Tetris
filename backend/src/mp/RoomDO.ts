import { DurableObject } from "cloudflare:workers";
import { Env } from "../types";
import {
  decodeClientBinary,
  encodePeerInput,
  encodePong,
  encodeSnapshot,
  MAX_BINARY_MESSAGE_BYTES,
  MAX_TEXT_MESSAGE_BYTES,
  MsgType,
  ResultClaimMsg,
  SnapshotMsg,
} from "./protocol";
import { verifyWsTicket } from "./tickets";

const MAX_PLAYERS = 2;
const MAX_SPECTATORS = 4;
const ROOM_MAX_LIFETIME_MS = 30 * 60 * 1000; // 30 min max
const ROOM_IDLE_TIMEOUT_MS = 5 * 60 * 1000; // 5 min when empty
const RECONNECT_GRACE_MS = 30 * 1000; // 30 s grace window
const COUNTDOWN_MS = 3000; // 3 s synchronized countdown
const INPUT_RING_LIMIT = 240; // bounded catchup ring buffer (4s @ 60Hz)
const BIN_RATE_LIMIT_PER_SEC = 120;
const BIN_RATE_BURST = 180;
const TEXT_RATE_LIMIT_PER_SEC = 20;
const TEXT_RATE_BURST = 30;
const MAX_DESYNC_DIFFS_TO_FLAG = 1;

type RoomPhase = "waiting" | "countdown" | "playing" | "finished" | "closed";

interface WsAttachment {
  userId: string;
  handle: string;
  role: "player" | "spectator";
  seat: 0 | 1 | 255;
  binTokens: number;
  binLastMs: number;
  textTokens: number;
  textLastMs: number;
}

interface SeatState {
  seat: 0 | 1;
  userId: string;
  handle: string;
  ready: boolean;
  rematchReady: boolean;
  connected: boolean;
  disconnectedAt: number | null;
  lastTick: number;
  claim: ResultClaimMsg | null;
  latestSnapshot: SnapshotMsg | null;
}

interface RoomMeta {
  roomCode: string;
  rules: 0 | 1;
  phase: RoomPhase;
  seed: number;
  matchSeq: number;
  createdAt: number;
  expiresAt: number;
  startedAt: number | null;
  countdownEndsAt: number | null;
  emptySince: number | null;
  lastMatchId: string | null;
  lastWinnerSeat: 0 | 1 | 2 | null;
  lastEndReason: string | null;
  desyncFlagged: number;
}

export class RoomDO extends DurableObject<Env> {
  private sql: SqlStorage;
  private initialized = false;

  constructor(ctx: DurableObjectState, env: Env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.ensureSchema();
  }

  private ensureSchema(): void {
    if (this.initialized) {
      return;
    }
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS room_meta (
        id INTEGER PRIMARY KEY CHECK (id = 1),
        room_code TEXT NOT NULL,
        rules INTEGER NOT NULL,
        phase TEXT NOT NULL,
        seed INTEGER NOT NULL,
        match_seq INTEGER NOT NULL,
        created_at INTEGER NOT NULL,
        expires_at INTEGER NOT NULL,
        started_at INTEGER,
        countdown_ends_at INTEGER,
        empty_since INTEGER,
        last_match_id TEXT,
        last_winner_seat INTEGER,
        last_end_reason TEXT,
        desync_flagged INTEGER NOT NULL DEFAULT 0
      );
      CREATE TABLE IF NOT EXISTS seats (
        seat INTEGER PRIMARY KEY CHECK (seat IN (0, 1)),
        user_id TEXT NOT NULL,
        handle TEXT NOT NULL,
        ready INTEGER NOT NULL DEFAULT 0,
        rematch_ready INTEGER NOT NULL DEFAULT 0,
        connected INTEGER NOT NULL DEFAULT 0,
        disconnected_at INTEGER,
        last_tick INTEGER NOT NULL DEFAULT 0,
        claim_json TEXT,
        snapshot_b64 TEXT
      );
      CREATE TABLE IF NOT EXISTS used_tickets (
        jti TEXT PRIMARY KEY,
        exp INTEGER NOT NULL
      );
      CREATE TABLE IF NOT EXISTS state_hashes (
        tick INTEGER NOT NULL,
        seat INTEGER NOT NULL,
        hash TEXT NOT NULL,
        PRIMARY KEY (tick, seat)
      );
      CREATE TABLE IF NOT EXISTS input_ring (
        seat INTEGER NOT NULL,
        tick INTEGER NOT NULL,
        frame_blob BLOB NOT NULL,
        PRIMARY KEY (seat, tick)
      );
    `);
    this.initialized = true;
  }

  private getMeta(): RoomMeta | null {
    const rows = this.sql
      .exec<Record<string, SqlStorageValue>>(`SELECT * FROM room_meta WHERE id = 1`)
      .toArray();
    if (rows.length === 0) {
      return null;
    }
    const r = rows[0]!;
    return {
      roomCode: String(r.room_code),
      rules: Number(r.rules) === 1 ? 1 : 0,
      phase: String(r.phase) as RoomPhase,
      seed: Number(r.seed) >>> 0,
      matchSeq: Number(r.match_seq),
      createdAt: Number(r.created_at),
      expiresAt: Number(r.expires_at),
      startedAt: r.started_at === null ? null : Number(r.started_at),
      countdownEndsAt: r.countdown_ends_at === null ? null : Number(r.countdown_ends_at),
      emptySince: r.empty_since === null ? null : Number(r.empty_since),
      lastMatchId: r.last_match_id === null ? null : String(r.last_match_id),
      lastWinnerSeat: r.last_winner_seat === null ? null : (Number(r.last_winner_seat) as 0 | 1 | 2),
      lastEndReason: r.last_end_reason === null ? null : String(r.last_end_reason),
      desyncFlagged: Number(r.desync_flagged),
    };
  }

  private saveMeta(m: RoomMeta): void {
    this.sql.exec(
      `INSERT OR REPLACE INTO room_meta (
        id, room_code, rules, phase, seed, match_seq, created_at, expires_at,
        started_at, countdown_ends_at, empty_since, last_match_id,
        last_winner_seat, last_end_reason, desync_flagged
      ) VALUES (1, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      m.roomCode,
      m.rules,
      m.phase,
      m.seed >>> 0,
      m.matchSeq,
      m.createdAt,
      m.expiresAt,
      m.startedAt,
      m.countdownEndsAt,
      m.emptySince,
      m.lastMatchId,
      m.lastWinnerSeat,
      m.lastEndReason,
      m.desyncFlagged
    );
  }

  private getSeats(): SeatState[] {
    const rows = this.sql
      .exec<Record<string, SqlStorageValue>>(`SELECT * FROM seats ORDER BY seat ASC`)
      .toArray();
    return rows.map((r) => {
      let claim: ResultClaimMsg | null = null;
      if (typeof r.claim_json === "string" && r.claim_json.length > 0) {
        const raw = JSON.parse(r.claim_json) as Record<string, unknown>;
        claim = {
          type: MsgType.ResultClaim,
          tick: Number(raw.tick),
          winnerSeat: Number(raw.winnerSeat) as 0 | 1 | 2,
          score0: Number(raw.score0),
          score1: Number(raw.score1),
          lines0: Number(raw.lines0),
          lines1: Number(raw.lines1),
          attacks0: Number(raw.attacks0),
          attacks1: Number(raw.attacks1),
          durationMs: Number(raw.durationMs),
          finalHash: BigInt(String(raw.finalHash)),
        };
      }
      return {
        seat: (Number(r.seat) === 1 ? 1 : 0) as 0 | 1,
        userId: String(r.user_id),
        handle: String(r.handle),
        ready: Number(r.ready) !== 0,
        rematchReady: Number(r.rematch_ready) !== 0,
        connected: Number(r.connected) !== 0,
        disconnectedAt: r.disconnected_at === null ? null : Number(r.disconnected_at),
        lastTick: Number(r.last_tick),
        claim,
        latestSnapshot: null,
      };
    });
  }

  private getSeat(seat: 0 | 1): SeatState | null {
    return this.getSeats().find((s) => s.seat === seat) ?? null;
  }

  private upsertSeat(s: SeatState): void {
    const claimJson = s.claim
      ? JSON.stringify({
          tick: s.claim.tick,
          winnerSeat: s.claim.winnerSeat,
          score0: s.claim.score0,
          score1: s.claim.score1,
          lines0: s.claim.lines0,
          lines1: s.claim.lines1,
          attacks0: s.claim.attacks0,
          attacks1: s.claim.attacks1,
          durationMs: s.claim.durationMs,
          finalHash: s.claim.finalHash.toString(),
        })
      : null;
    this.sql.exec(
      `INSERT OR REPLACE INTO seats (
        seat, user_id, handle, ready, rematch_ready, connected, disconnected_at,
        last_tick, claim_json, snapshot_b64
      ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, NULL)`,
      s.seat,
      s.userId,
      s.handle,
      s.ready ? 1 : 0,
      s.rematchReady ? 1 : 0,
      s.connected ? 1 : 0,
      s.disconnectedAt,
      s.lastTick,
      claimJson
    );
  }

  private randomSeed(): number {
    const buf = new Uint32Array(1);
    crypto.getRandomValues(buf);
    return buf[0]! === 0 ? 1 : buf[0]! >>> 0;
  }

  private json(data: unknown, status = 200): Response {
    return new Response(JSON.stringify(data), {
      status,
      headers: { "Content-Type": "application/json; charset=utf-8" },
    });
  }

  private countSpectators(): number {
    let count = 0;
    for (const ws of this.ctx.getWebSockets("spectator")) {
      if (ws.readyState === WebSocket.OPEN || ws.readyState === WebSocket.CONNECTING) {
        count++;
      }
    }
    return count;
  }

  private getSockets(): WebSocket[] {
    return this.ctx.getWebSockets();
  }

  private sendJson(ws: WebSocket, msg: Record<string, unknown>): void {
    try {
      ws.send(JSON.stringify(msg));
    } catch {
      // Closed socket ignored
    }
  }

  private broadcastJson(msg: Record<string, unknown>, exclude?: WebSocket): void {
    const text = JSON.stringify(msg);
    for (const ws of this.getSockets()) {
      if (ws === exclude) {
        continue;
      }
      try {
        ws.send(text);
      } catch {
        // Ignore broken sockets
      }
    }
  }

  private broadcastBinary(data: Uint8Array, exclude?: WebSocket, onlySpectators = false): void {
    const sockets = onlySpectators ? this.ctx.getWebSockets("spectator") : this.getSockets();
    for (const ws of sockets) {
      if (ws === exclude) {
        continue;
      }
      try {
        ws.send(data);
      } catch {
        // Ignore broken sockets
      }
    }
  }

  private async scheduleNextAlarm(nowMs = Date.now()): Promise<void> {
    const meta = this.getMeta();
    if (!meta || meta.phase === "closed") {
      await this.ctx.storage.deleteAlarm();
      return;
    }
    let nextAt = meta.expiresAt;
    if (meta.emptySince !== null) {
      nextAt = Math.min(nextAt, meta.emptySince + ROOM_IDLE_TIMEOUT_MS);
    }
    if (meta.phase === "countdown" && meta.countdownEndsAt !== null) {
      nextAt = Math.min(nextAt, meta.countdownEndsAt);
    }
    if (meta.phase === "playing" || meta.phase === "countdown") {
      for (const s of this.getSeats()) {
        if (!s.connected && s.disconnectedAt !== null) {
          nextAt = Math.min(nextAt, s.disconnectedAt + RECONNECT_GRACE_MS);
        }
      }
    }
    await this.ctx.storage.setAlarm(Math.max(nowMs + 50, nextAt));
  }

  private buildRoomSummary(meta: RoomMeta) {
    const seats = this.getSeats().map((s) => ({
      seat: s.seat,
      user_id: s.userId,
      handle: s.handle,
      ready: s.ready,
      rematch_ready: s.rematchReady,
      connected: s.connected,
    }));
    return {
      room_code: meta.roomCode,
      rules: meta.rules,
      phase: meta.phase,
      seed: meta.seed >>> 0,
      match_seq: meta.matchSeq,
      players: seats,
      player_count: seats.length,
      max_players: MAX_PLAYERS,
      spectator_count: this.countSpectators(),
      max_spectators: MAX_SPECTATORS,
      expires_at: meta.expiresAt,
      last_match_id: meta.lastMatchId,
      last_winner_seat: meta.lastWinnerSeat,
      last_end_reason: meta.lastEndReason,
    };
  }

  private consumeRateToken(ws: WebSocket, kind: "bin" | "text", nowMs: number): boolean {
    const att = ws.deserializeAttachment() as WsAttachment | null;
    if (!att) {
      return false;
    }
    if (kind === "bin") {
      const elapsedSec = Math.max(0, (nowMs - att.binLastMs) / 1000);
      const refilled = Math.min(BIN_RATE_BURST, att.binTokens + elapsedSec * BIN_RATE_LIMIT_PER_SEC);
      if (refilled < 1) {
        return false;
      }
      att.binTokens = refilled - 1;
      att.binLastMs = nowMs;
    } else {
      const elapsedSec = Math.max(0, (nowMs - att.textLastMs) / 1000);
      const refilled = Math.min(TEXT_RATE_BURST, att.textTokens + elapsedSec * TEXT_RATE_LIMIT_PER_SEC);
      if (refilled < 1) {
        return false;
      }
      att.textTokens = refilled - 1;
      att.textLastMs = nowMs;
    }
    ws.serializeAttachment(att);
    return true;
  }

  override async fetch(request: Request): Promise<Response> {
    this.ensureSchema();
    const url = new URL(request.url);
    const nowMs = Date.now();

    // Internal HTTP: POST /init (create room)
    if (url.pathname === "/init" && request.method === "POST") {
      const existing = this.getMeta();
      if (existing && existing.phase !== "closed" && existing.expiresAt > nowMs) {
        return this.json({ error: "room_exists" }, 409);
      }
      const body = (await request.json()) as {
        roomCode: string;
        rules: 0 | 1;
        players?: Array<{ seat: 0 | 1; userId: string; handle: string }>;
      };
      this.sql.exec(`DELETE FROM seats; DELETE FROM used_tickets; DELETE FROM state_hashes; DELETE FROM input_ring;`);
      const meta: RoomMeta = {
        roomCode: body.roomCode,
        rules: body.rules === 1 ? 1 : 0,
        phase: "waiting",
        seed: this.randomSeed(),
        matchSeq: 1,
        createdAt: nowMs,
        expiresAt: nowMs + ROOM_MAX_LIFETIME_MS,
        startedAt: null,
        countdownEndsAt: null,
        emptySince: nowMs,
        lastMatchId: null,
        lastWinnerSeat: null,
        lastEndReason: null,
        desyncFlagged: 0,
      };
      this.saveMeta(meta);
      if (Array.isArray(body.players)) {
        for (const p of body.players) {
          this.upsertSeat({
            seat: p.seat === 1 ? 1 : 0,
            userId: p.userId,
            handle: p.handle,
            ready: false,
            rematchReady: false,
            connected: false,
            disconnectedAt: null,
            lastTick: 0,
            claim: null,
            latestSnapshot: null,
          });
        }
      }
      await this.scheduleNextAlarm(nowMs);
      return this.json(this.buildRoomSummary(meta), 201);
    }

    // Internal HTTP: GET /info
    if (url.pathname === "/info" && request.method === "GET") {
      const meta = this.getMeta();
      if (!meta || meta.phase === "closed" || meta.expiresAt <= nowMs) {
        return this.json({ error: "room_not_found", message: "Room not found" }, 404);
      }
      return this.json(this.buildRoomSummary(meta), 200);
    }

    // Internal HTTP: POST /reserve-seat (assigns or reclaims a player seat before minting WS ticket)
    if (url.pathname === "/reserve-seat" && request.method === "POST") {
      const meta = this.getMeta();
      if (!meta || meta.phase === "closed" || meta.expiresAt <= nowMs) {
        return this.json({ error: "room_not_found", message: "Room not found" }, 404);
      }
      const body = (await request.json()) as {
        userId: string;
        handle: string;
        spectator?: boolean;
      };
      if (body.spectator) {
        if (this.countSpectators() >= MAX_SPECTATORS) {
          return this.json({ error: "spectators_full", message: "Spectator limit reached" }, 409);
        }
        return this.json({ role: "spectator", seat: 255, rules: meta.rules, room: this.buildRoomSummary(meta) });
      }
      const seats = this.getSeats();
      const mine = seats.find((s) => s.userId === body.userId);
      if (mine) {
        mine.handle = body.handle;
        this.upsertSeat(mine);
        return this.json({ role: "player", seat: mine.seat, rules: meta.rules, room: this.buildRoomSummary(meta) });
      }
      if (meta.phase !== "waiting") {
        return this.json({ error: "match_in_progress", message: "Match already started; join as spectator" }, 409);
      }
      const taken = new Set(seats.map((s) => s.seat));
      const freeSeat: 0 | 1 | null = !taken.has(0) ? 0 : !taken.has(1) ? 1 : null;
      if (freeSeat === null) {
        return this.json({ error: "room_full", message: "Room is full" }, 409);
      }
      this.upsertSeat({
        seat: freeSeat,
        userId: body.userId,
        handle: body.handle,
        ready: false,
        rematchReady: false,
        connected: false,
        disconnectedAt: null,
        lastTick: 0,
        claim: null,
        latestSnapshot: null,
      });
      await this.scheduleNextAlarm(nowMs);
      return this.json({ role: "player", seat: freeSeat, rules: meta.rules, room: this.buildRoomSummary(this.getMeta()!) });
    }

    // Public WebSocket upgrade: GET /ws?ticket=...
    if (url.pathname === "/ws" && request.method === "GET") {
      if (request.headers.get("upgrade")?.toLowerCase() !== "websocket") {
        return this.json({ error: "upgrade_required", message: "WebSocket upgrade required" }, 426);
      }
      const meta = this.getMeta();
      if (!meta || meta.phase === "closed" || meta.expiresAt <= nowMs) {
        return this.json({ error: "room_not_found", message: "Room not found or expired" }, 404);
      }
      const ticketStr = url.searchParams.get("ticket") ?? "";
      if (!ticketStr) {
        return this.json({ error: "missing_ticket", message: "WS ticket is required" }, 401);
      }
      const payload = await verifyWsTicket(this.env, ticketStr, meta.roomCode, nowMs);
      if (!payload) {
        return this.json({ error: "invalid_ticket", message: "WS ticket is invalid or expired" }, 401);
      }

      // Single-use ticket check (replay protection)
      this.sql.exec(`DELETE FROM used_tickets WHERE exp <= ?`, nowMs);
      const used = this.sql
        .exec(`SELECT jti FROM used_tickets WHERE jti = ?`, payload.jti)
        .toArray();
      if (used.length > 0) {
        return this.json({ error: "ticket_reused", message: "WS ticket already used" }, 401);
      }

      if (payload.role === "spectator") {
        if (this.countSpectators() >= MAX_SPECTATORS) {
          return this.json({ error: "spectators_full", message: "Spectator limit reached" }, 409);
        }
      } else {
        const seatRow = this.getSeat(payload.seat as 0 | 1);
        if (!seatRow || seatRow.userId !== payload.uid) {
          return this.json({ error: "seat_unavailable", message: "Seat is not reserved for this user" }, 403);
        }
        // Close any stale prior socket for the same seat
        for (const oldWs of this.ctx.getWebSockets(`seat:${payload.seat}`)) {
          try {
            oldWs.close(1000, "replaced_by_reconnect");
          } catch {
            // ignore
          }
        }
      }

      this.sql.exec(`INSERT INTO used_tickets (jti, exp) VALUES (?, ?)`, payload.jti, payload.exp);

      const pair = new WebSocketPair();
      const [client, server] = Object.values(pair) as [WebSocket, WebSocket];
      const tags =
        payload.role === "spectator"
          ? ["spectator", `user:${payload.uid}`]
          : ["player", `seat:${payload.seat}`, `user:${payload.uid}`];
      this.ctx.acceptWebSocket(server, tags);

      const attachment: WsAttachment = {
        userId: payload.uid,
        handle: payload.h,
        role: payload.role,
        seat: payload.seat,
        binTokens: BIN_RATE_BURST,
        binLastMs: nowMs,
        textTokens: TEXT_RATE_BURST,
        textLastMs: nowMs,
      };
      server.serializeAttachment(attachment);

      meta.emptySince = null;
      this.saveMeta(meta);

      let wasReconnect = false;
      if (payload.role === "player") {
        const seatRow = this.getSeat(payload.seat as 0 | 1)!;
        wasReconnect = seatRow.disconnectedAt !== null;
        seatRow.connected = true;
        seatRow.disconnectedAt = null;
        seatRow.handle = payload.h;
        this.upsertSeat(seatRow);
      }

      this.sendJson(server, {
        type: "welcome",
        seat: payload.seat,
        is_spectator: payload.role === "spectator",
        room_code: meta.roomCode,
        rules: meta.rules,
        seed: meta.seed >>> 0,
        phase: meta.phase,
        match_seq: meta.matchSeq,
        countdown_ends_at: meta.countdownEndsAt,
        server_unix_ms: nowMs,
        players: this.buildRoomSummary(meta).players,
        spectator_count: this.countSpectators(),
      });

      // Replay bounded input ring buffer to reconnecting player so deterministic race catches up
      if (
        payload.role === "player" &&
        wasReconnect &&
        (meta.phase === "playing" || meta.phase === "countdown")
      ) {
        const otherSeat = payload.seat === 0 ? 1 : 0;
        const missed = this.sql
          .exec<{ frame_blob: ArrayBuffer }>(
            `SELECT frame_blob FROM input_ring WHERE seat = ? AND tick > ? ORDER BY tick ASC LIMIT ?`,
            otherSeat,
            this.getSeat(payload.seat as 0 | 1)?.lastTick ?? 0,
            INPUT_RING_LIMIT
          )
          .toArray();
        for (const row of missed) {
          try {
            server.send(new Uint8Array(row.frame_blob));
          } catch {
            break;
          }
        }
      }

      this.broadcastJson(
        {
          type: "peer_status",
          seat: payload.seat,
          handle: payload.h,
          role: payload.role,
          status: wasReconnect ? "reconnected" : "connected",
          players: this.buildRoomSummary(meta).players,
          spectator_count: this.countSpectators(),
        },
        server
      );

      await this.scheduleNextAlarm(nowMs);
      return new Response(null, { status: 101, webSocket: client });
    }

    return this.json({ error: "not_found" }, 404);
  }

  override async webSocketMessage(ws: WebSocket, message: string | ArrayBuffer): Promise<void> {
    this.ensureSchema();
    const nowMs = Date.now();
    const meta = this.getMeta();
    if (!meta || meta.phase === "closed" || meta.expiresAt <= nowMs) {
      ws.close(1001, "room_closed");
      return;
    }
    const att = ws.deserializeAttachment() as WsAttachment | null;
    if (!att) {
      ws.close(1008, "unauthorized");
      return;
    }

    if (typeof message === "string") {
      if (message.length > MAX_TEXT_MESSAGE_BYTES) {
        ws.close(1009, "text_too_large");
        return;
      }
      if (!this.consumeRateToken(ws, "text", nowMs)) {
        ws.close(1008, "rate_limit_exceeded");
        return;
      }
      let parsed: Record<string, unknown>;
      try {
        const raw = JSON.parse(message);
        if (!raw || typeof raw !== "object") {
          this.sendJson(ws, { type: "error", code: "bad_json", message: "Expected JSON object" });
          return;
        }
        parsed = raw as Record<string, unknown>;
      } catch {
        this.sendJson(ws, { type: "error", code: "bad_json", message: "Malformed JSON" });
        return;
      }
      await this.handleControlMessage(ws, att, meta, parsed, nowMs);
      return;
    }

    // Binary frame path
    const bytes = new Uint8Array(message);
    if (bytes.byteLength > MAX_BINARY_MESSAGE_BYTES) {
      ws.close(1009, "binary_too_large");
      return;
    }
    if (!this.consumeRateToken(ws, "bin", nowMs)) {
      ws.close(1008, "rate_limit_exceeded");
      return;
    }
    const decoded = decodeClientBinary(bytes);
    if (!decoded) {
      this.sendJson(ws, { type: "error", code: "bad_binary", message: "Invalid binary frame" });
      return;
    }

    if (decoded.type === MsgType.Ping) {
      try {
        ws.send(encodePong(decoded.clientTimeMs));
      } catch {
        // ignore
      }
      return;
    }

    // Spectators are strictly read-only
    if (att.role === "spectator") {
      this.sendJson(ws, { type: "error", code: "spectator_readonly", message: "Spectators cannot send gameplay frames" });
      return;
    }

    const seat = att.seat as 0 | 1;
    if (decoded.type === MsgType.InputFrame) {
      if (meta.phase !== "playing" && meta.phase !== "countdown") {
        return;
      }
      const seatRow = this.getSeat(seat);
      if (seatRow && decoded.tick > seatRow.lastTick) {
        seatRow.lastTick = decoded.tick;
        this.upsertSeat(seatRow);
      }
      const out = encodePeerInput(seat, decoded);
      // Persist bounded ring buffer per seat for reconnect catchup
      this.sql.exec(
        `INSERT OR REPLACE INTO input_ring (seat, tick, frame_blob) VALUES (?, ?, ?)`,
        seat,
        decoded.tick,
        out
      );
      if (decoded.tick % 60 === 0 && decoded.tick > INPUT_RING_LIMIT) {
        this.sql.exec(`DELETE FROM input_ring WHERE tick <= ?`, decoded.tick - INPUT_RING_LIMIT);
      }
      // Relay to other player + spectators
      this.broadcastBinary(out, ws, false);
      return;
    }

    if (decoded.type === MsgType.StateHash) {
      const hashStr = decoded.hash.toString();
      this.sql.exec(
        `INSERT OR REPLACE INTO state_hashes (tick, seat, hash) VALUES (?, ?, ?)`,
        decoded.tick,
        seat,
        hashStr
      );
      const otherSeat = seat === 0 ? 1 : 0;
      const peerRow = this.sql
        .exec<{ hash: string }>(
          `SELECT hash FROM state_hashes WHERE tick = ? AND seat = ?`,
          decoded.tick,
          otherSeat
        )
        .toArray();
      if (peerRow.length > 0 && peerRow[0]!.hash !== hashStr) {
        meta.desyncFlagged += MAX_DESYNC_DIFFS_TO_FLAG;
        this.saveMeta(meta);
        this.broadcastJson({
          type: "desync",
          tick: decoded.tick,
          local_hash: hashStr,
          peer_hash: peerRow[0]!.hash,
        });
      }
      // Prune old hashes periodically
      if (decoded.tick > 600 && decoded.tick % 120 === 0) {
        this.sql.exec(`DELETE FROM state_hashes WHERE tick < ?`, decoded.tick - 600);
      }
      return;
    }

    if (decoded.type === MsgType.Snapshot) {
      const out = encodeSnapshot(seat, { ...decoded, seat });
      // Relay bounded snapshot to spectators (and opponent if desired for HUD progress)
      this.broadcastBinary(out, ws, true);
      return;
    }

    if (decoded.type === MsgType.ResultClaim) {
      if (
        meta.phase === "countdown" &&
        meta.countdownEndsAt !== null &&
        nowMs >= meta.countdownEndsAt
      ) {
        meta.phase = "playing";
        meta.startedAt = nowMs;
        this.saveMeta(meta);
      }
      if (meta.phase !== "playing" && meta.phase !== "finished") {
        return;
      }
      if (meta.phase === "finished" && meta.lastMatchId) {
        return;
      }
      const seatRow = this.getSeat(seat);
      if (!seatRow) {
        return;
      }
      seatRow.claim = decoded;
      this.upsertSeat(seatRow);

      const seats = this.getSeats();
      if (seats.length === 2 && seats[0]!.claim && seats[1]!.claim) {
        await this.finalizeAgreedMatch(meta, seats[0]!, seats[1]!, nowMs);
      }
      return;
    }
  }

  private async handleControlMessage(
    ws: WebSocket,
    att: WsAttachment,
    meta: RoomMeta,
    msg: Record<string, unknown>,
    nowMs: number
  ): Promise<void> {
    const type = typeof msg.type === "string" ? msg.type : "";
    if (type === "ping") {
      this.sendJson(ws, { type: "pong", client_time_ms: msg.client_time_ms ?? 0, server_unix_ms: nowMs });
      return;
    }
    if (type === "leave") {
      if (att.role === "player") {
        const seat = att.seat as 0 | 1;
        const seats = this.getSeats();
        if (meta.phase === "playing" || meta.phase === "countdown") {
          const other = seats.find((s) => s.seat !== seat);
          if (other) {
            await this.persistMatchAndFinish(meta, other.seat, "forfeit_leave", nowMs, seats);
          }
        } else {
          this.sql.exec(`DELETE FROM seats WHERE seat = ?`, seat);
          this.broadcastJson(
            {
              type: "peer_status",
              seat,
              handle: att.handle,
              role: "player",
              status: "left",
              players: this.buildRoomSummary(meta).players,
              spectator_count: this.countSpectators(),
            },
            ws
          );
        }
      }
      ws.close(1000, "left");
      await this.scheduleNextAlarm(nowMs);
      return;
    }

    if (att.role === "spectator") {
      this.sendJson(ws, { type: "error", code: "spectator_readonly", message: "Spectators cannot modify room state" });
      return;
    }

    const seat = att.seat as 0 | 1;
    const seatRow = this.getSeat(seat);
    if (!seatRow) {
      return;
    }

    if (type === "set_rules") {
      if (meta.phase !== "waiting" || seat !== 0) {
        this.sendJson(ws, { type: "error", code: "forbidden", message: "Only host can change rules before match starts" });
        return;
      }
      const rules = msg.rules === 1 ? 1 : 0;
      meta.rules = rules;
      this.saveMeta(meta);
      // Reset ready flags when rules change
      for (const s of this.getSeats()) {
        s.ready = false;
        this.upsertSeat(s);
      }
      this.broadcastJson({ type: "rules_updated", rules, players: this.buildRoomSummary(meta).players });
      return;
    }

    if (type === "ready") {
      if (meta.phase !== "waiting") {
        return;
      }
      seatRow.ready = msg.ready !== false;
      this.upsertSeat(seatRow);
      const seats = this.getSeats();
      this.broadcastJson({
        type: "ready_state",
        seat,
        ready: seatRow.ready,
        players: this.buildRoomSummary(meta).players,
      });
      if (seats.length === 2 && seats[0]!.ready && seats[1]!.ready && seats[0]!.connected && seats[1]!.connected) {
        meta.phase = "countdown";
        meta.seed = this.randomSeed();
        meta.countdownEndsAt = nowMs + COUNTDOWN_MS;
        meta.startedAt = meta.countdownEndsAt;
        meta.lastMatchId = null;
        meta.lastWinnerSeat = null;
        meta.lastEndReason = null;
        meta.desyncFlagged = 0;
        this.sql.exec(`DELETE FROM state_hashes; DELETE FROM input_ring;`);
        for (const s of seats) {
          s.claim = null;
          s.rematchReady = false;
          s.lastTick = 0;
          this.upsertSeat(s);
        }
        this.saveMeta(meta);
        this.broadcastJson({
          type: "start",
          seed: meta.seed >>> 0,
          rules: meta.rules,
          match_seq: meta.matchSeq,
          countdown_ms: COUNTDOWN_MS,
          countdown_ends_at: meta.countdownEndsAt,
          server_unix_ms: nowMs,
        });
        await this.scheduleNextAlarm(nowMs);
      }
      return;
    }

    if (type === "rematch") {
      if (meta.phase !== "finished") {
        return;
      }
      seatRow.rematchReady = true;
      this.upsertSeat(seatRow);
      const seats = this.getSeats();
      this.broadcastJson({
        type: "rematch_state",
        seat,
        players: this.buildRoomSummary(meta).players,
      });
      if (seats.length === 2 && seats[0]!.rematchReady && seats[1]!.rematchReady && seats[0]!.connected && seats[1]!.connected) {
        meta.matchSeq += 1;
        meta.phase = "countdown";
        meta.seed = this.randomSeed();
        meta.countdownEndsAt = nowMs + COUNTDOWN_MS;
        meta.startedAt = meta.countdownEndsAt;
        meta.lastMatchId = null;
        meta.lastWinnerSeat = null;
        meta.lastEndReason = null;
        meta.desyncFlagged = 0;
        this.sql.exec(`DELETE FROM state_hashes; DELETE FROM input_ring;`);
        for (const s of seats) {
          s.ready = true;
          s.rematchReady = false;
          s.claim = null;
          s.lastTick = 0;
          this.upsertSeat(s);
        }
        this.saveMeta(meta);
        this.broadcastJson({
          type: "start",
          seed: meta.seed >>> 0,
          rules: meta.rules,
          match_seq: meta.matchSeq,
          countdown_ms: COUNTDOWN_MS,
          countdown_ends_at: meta.countdownEndsAt,
          server_unix_ms: nowMs,
        });
        await this.scheduleNextAlarm(nowMs);
      }
    }
  }

  private async finalizeAgreedMatch(
    meta: RoomMeta,
    s0: SeatState,
    s1: SeatState,
    nowMs: number
  ): Promise<void> {
    const c0 = s0.claim!;
    const c1 = s1.claim!;
    // Reject impossible claims (negative/zero duration? allow 0 only if draw? require realistic minimum)
    const elapsedSinceStart = meta.startedAt ? Math.max(0, nowMs - meta.startedAt) : 0;
    const plausible = (c: ResultClaimMsg) =>
      c.durationMs <= elapsedSinceStart + 15_000 && c.lines0 <= 5000 && c.lines1 <= 5000;

    if (!plausible(c0) || !plausible(c1)) {
      this.broadcastJson({
        type: "error",
        code: "invalid_result_claim",
        message: "Match result claim rejected by server bounds",
      });
      await this.persistMatchAndFinish(meta, 2, "invalid_claim_void", nowMs, [s0, s1], false);
      return;
    }

    if (
      c0.winnerSeat !== c1.winnerSeat ||
      c0.lines0 !== c1.lines0 ||
      c0.lines1 !== c1.lines1 ||
      c0.score0 !== c1.score0 ||
      c0.score1 !== c1.score1
    ) {
      this.broadcastJson({
        type: "error",
        code: "result_disagreement",
        message: "Players reported conflicting match results; match marked unvalidated",
      });
      await this.persistMatchAndFinish(meta, 2, "disputed_void", nowMs, [s0, s1], false);
      return;
    }

    const endReason = c0.winnerSeat === 2 ? "draw" : "completed";
    await this.persistMatchAndFinish(meta, c0.winnerSeat, endReason, nowMs, [s0, s1], true);
  }

  private async persistMatchAndFinish(
    meta: RoomMeta,
    winnerSeat: 0 | 1 | 2,
    endReason: string,
    nowMs: number,
    seats: SeatState[],
    validated = true
  ): Promise<void> {
    if (meta.phase === "finished" && meta.lastMatchId) {
      return;
    }
    const matchId = crypto.randomUUID();
    const startedAt = meta.startedAt ?? nowMs;
    const durationMs = Math.max(0, nowMs - startedAt);
    const s0 = seats.find((s) => s.seat === 0) ?? null;
    const s1 = seats.find((s) => s.seat === 1) ?? null;
    const claim = s0?.claim ?? s1?.claim ?? null;
    const score0 = claim?.score0 ?? 0;
    const score1 = claim?.score1 ?? 0;
    const lines0 = claim?.lines0 ?? 0;
    const lines1 = claim?.lines1 ?? 0;
    const attacks0 = claim?.attacks0 ?? 0;
    const attacks1 = claim?.attacks1 ?? 0;

    meta.phase = "finished";
    meta.countdownEndsAt = null;
    meta.lastMatchId = matchId;
    meta.lastWinnerSeat = winnerSeat;
    meta.lastEndReason = endReason;
    this.saveMeta(meta);

    if (this.env.DB && s0 && s1 && validated) {
      try {
        const res0 = winnerSeat === 2 ? "draw" : winnerSeat === 0 ? "win" : "loss";
        const res1 = winnerSeat === 2 ? "draw" : winnerSeat === 1 ? "win" : "loss";
        await this.env.DB.batch([
          this.env.DB.prepare(
            `INSERT INTO matches (
              id, room_code, rules, seed, winner_seat, end_reason,
              duration_ms, validated, started_at, ended_at
            ) VALUES (?, ?, ?, ?, ?, ?, ?, 1, ?, ?)`
          ).bind(matchId, meta.roomCode, meta.rules, meta.seed >>> 0, winnerSeat, endReason, durationMs, startedAt, nowMs),
          this.env.DB.prepare(
            `INSERT INTO match_participants (
              match_id, user_id, seat, handle, score, lines, attacks_sent, result
            ) VALUES (?, ?, 0, ?, ?, ?, ?, ?)`
          ).bind(matchId, s0.userId, s0.handle, score0, lines0, attacks0, res0),
          this.env.DB.prepare(
            `INSERT INTO match_participants (
              match_id, user_id, seat, handle, score, lines, attacks_sent, result
            ) VALUES (?, ?, 1, ?, ?, ?, ?, ?)`
          ).bind(matchId, s1.userId, s1.handle, score1, lines1, attacks1, res1),
        ]);
      } catch {
        // Keep room functional even if transient D1 error occurs
      }
    }

    this.broadcastJson({
      type: "match_end",
      match_id: matchId,
      winner_seat: winnerSeat,
      end_reason: endReason,
      validated,
      duration_ms: durationMs,
      score0,
      score1,
      lines0,
      lines1,
      attacks0,
      attacks1,
      players: this.buildRoomSummary(meta).players,
    });
    await this.scheduleNextAlarm(nowMs);
  }

  override async webSocketClose(ws: WebSocket, code: number, reason: string): Promise<void> {
    this.ensureSchema();
    const nowMs = Date.now();
    const meta = this.getMeta();
    const att = ws.deserializeAttachment() as WsAttachment | null;
    if (
      code >= 1000 &&
      code <= 4999 &&
      code !== 1004 &&
      code !== 1005 &&
      code !== 1006 &&
      code !== 1015
    ) {
      try {
        ws.close(code, reason || "closed");
      } catch {
        // Already closed
      }
    }
    if (!meta || !att) {
      return;
    }

    if (att.role === "player") {
      // Only mark disconnected if no replacement socket is active for this seat
      const activeForSeat = this.ctx
        .getWebSockets(`seat:${att.seat}`)
        .filter((s) => s !== ws && (s.readyState === WebSocket.OPEN || s.readyState === WebSocket.CONNECTING));
      if (activeForSeat.length === 0) {
        const seatRow = this.getSeat(att.seat as 0 | 1);
        if (seatRow) {
          seatRow.connected = false;
          seatRow.disconnectedAt = nowMs;
          this.upsertSeat(seatRow);
          this.broadcastJson(
            {
              type: "peer_status",
              seat: att.seat,
              handle: att.handle,
              role: "player",
              status: "disconnected",
              grace_ms: RECONNECT_GRACE_MS,
              players: this.buildRoomSummary(meta).players,
              spectator_count: this.countSpectators(),
            },
            ws
          );
        }
      }
    } else {
      this.broadcastJson(
        {
          type: "peer_status",
          seat: 255,
          handle: att.handle,
          role: "spectator",
          status: "disconnected",
          spectator_count: Math.max(0, this.countSpectators() - 1),
        },
        ws
      );
    }

    const remaining = this.getSockets().filter(
      (s) => s !== ws && (s.readyState === WebSocket.OPEN || s.readyState === WebSocket.CONNECTING)
    );
    if (remaining.length === 0) {
      meta.emptySince = nowMs;
      this.saveMeta(meta);
    }
    await this.scheduleNextAlarm(nowMs);
  }

  override async webSocketError(ws: WebSocket): Promise<void> {
    await this.webSocketClose(ws, 1011, "error");
  }

  override async alarm(): Promise<void> {
    this.ensureSchema();
    const nowMs = Date.now();
    const meta = this.getMeta();
    if (!meta || meta.phase === "closed") {
      return;
    }

    if (nowMs >= meta.expiresAt || (meta.emptySince !== null && nowMs >= meta.emptySince + ROOM_IDLE_TIMEOUT_MS)) {
      meta.phase = "closed";
      this.saveMeta(meta);
      for (const ws of this.getSockets()) {
        try {
          ws.close(1001, "room_expired");
        } catch {
          // ignore
        }
      }
      this.sql.exec(`DELETE FROM seats; DELETE FROM used_tickets; DELETE FROM state_hashes; DELETE FROM input_ring;`);
      await this.ctx.storage.deleteAlarm();
      return;
    }

    if (meta.phase === "countdown" && meta.countdownEndsAt !== null && nowMs >= meta.countdownEndsAt) {
      meta.phase = "playing";
      meta.startedAt = nowMs;
      this.saveMeta(meta);
      this.broadcastJson({ type: "playing", server_unix_ms: nowMs, seed: meta.seed >>> 0, rules: meta.rules });
    }

    if (meta.phase === "playing" || meta.phase === "countdown") {
      const seats = this.getSeats();
      for (const s of seats) {
        if (!s.connected && s.disconnectedAt !== null && nowMs >= s.disconnectedAt + RECONNECT_GRACE_MS) {
          const other = seats.find((o) => o.seat !== s.seat);
          if (other) {
            await this.persistMatchAndFinish(meta, other.seat, "forfeit_disconnect", nowMs, seats, true);
          }
          return;
        }
      }
    }

    await this.scheduleNextAlarm(nowMs);
  }
}
