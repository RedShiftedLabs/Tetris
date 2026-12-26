import { DurableObject } from "cloudflare:workers";
import { Env } from "../types";
import { generateRoomCode, signWsTicket, WS_TICKET_TTL_MS } from "./tickets";

const QUEUE_TTL_MS = 60_000; // 60 s stale queue expiry

interface QueueEntry {
  ticketId: string;
  userId: string;
  handle: string;
  rules: 0 | 1;
  createdAt: number;
  expiresAt: number;
  status: "queued" | "matched";
  roomCode: string | null;
  wsTicket: string | null;
  seat: 0 | 1 | null;
}

export class MatchmakerDO extends DurableObject<Env> {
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
      CREATE TABLE IF NOT EXISTS queue (
        ticket_id TEXT PRIMARY KEY,
        user_id TEXT NOT NULL,
        handle TEXT NOT NULL,
        rules INTEGER NOT NULL CHECK(rules IN (0, 1)),
        created_at INTEGER NOT NULL,
        expires_at INTEGER NOT NULL,
        status TEXT NOT NULL CHECK(status IN ('queued', 'matched')),
        room_code TEXT,
        ws_ticket TEXT,
        seat INTEGER
      );
      CREATE INDEX IF NOT EXISTS idx_queue_rules_status_created
        ON queue (rules, status, created_at ASC);
      CREATE INDEX IF NOT EXISTS idx_queue_user
        ON queue (user_id);
    `);
    this.initialized = true;
  }

  private json(data: unknown, status = 200): Response {
    return new Response(JSON.stringify(data), {
      status,
      headers: { "Content-Type": "application/json; charset=utf-8" },
    });
  }

  private pruneExpired(nowMs: number): void {
    this.sql.exec(`DELETE FROM queue WHERE expires_at <= ?`, nowMs);
  }

  private async scheduleCleanup(nowMs: number): Promise<void> {
    const rows = this.sql
      .exec<{ next_exp: number | null }>(`SELECT MIN(expires_at) AS next_exp FROM queue`)
      .toArray();
    const nextExp = rows[0]?.next_exp;
    if (nextExp !== null && nextExp !== undefined) {
      await this.ctx.storage.setAlarm(Math.max(nowMs + 50, Number(nextExp)));
    } else {
      await this.ctx.storage.deleteAlarm();
    }
  }

  private rowToEntry(r: Record<string, unknown>): QueueEntry {
    return {
      ticketId: String(r.ticket_id),
      userId: String(r.user_id),
      handle: String(r.handle),
      rules: Number(r.rules) === 1 ? 1 : 0,
      createdAt: Number(r.created_at),
      expiresAt: Number(r.expires_at),
      status: String(r.status) === "matched" ? "matched" : "queued",
      roomCode: r.room_code === null ? null : String(r.room_code),
      wsTicket: r.ws_ticket === null ? null : String(r.ws_ticket),
      seat: r.seat === null ? null : (Number(r.seat) as 0 | 1),
    };
  }

  override async fetch(request: Request): Promise<Response> {
    this.ensureSchema();
    const url = new URL(request.url);
    const nowMs = Date.now();
    this.pruneExpired(nowMs);

    if (url.pathname === "/join" && request.method === "POST") {
      const body = (await request.json()) as {
        userId: string;
        handle: string;
        rules: 0 | 1;
      };
      const rules: 0 | 1 = body.rules === 1 ? 1 : 0;

      // Remove any stale queued entry for this same user first
      this.sql.exec(`DELETE FROM queue WHERE user_id = ?`, body.userId);

      // Look for oldest waiting opponent with matching rules (FIFO)
      const oppRows = this.sql
        .exec<Record<string, SqlStorageValue>>(
          `SELECT * FROM queue
           WHERE rules = ? AND status = 'queued' AND user_id != ?
           ORDER BY created_at ASC
           LIMIT 1`,
          rules,
          body.userId
        )
        .toArray();

      if (oppRows.length > 0 && this.env.ROOM_DO) {
        const opp = this.rowToEntry(oppRows[0]!);
        const roomCode = generateRoomCode();
        const stub = this.env.ROOM_DO.get(this.env.ROOM_DO.idFromName(roomCode));
        const initRes = await stub.fetch("https://room.internal/init", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            roomCode,
            rules,
            players: [
              { seat: 0, userId: opp.userId, handle: opp.handle },
              { seat: 1, userId: body.userId, handle: body.handle },
            ],
          }),
        });
        if (!initRes.ok) {
          return this.json({ error: "room_init_failed", message: "Could not initialize matched room" }, 502);
        }

        const exp = nowMs + WS_TICKET_TTL_MS;
        const [ticket0, ticket1] = await Promise.all([
          signWsTicket(this.env, {
            jti: crypto.randomUUID(),
            rc: roomCode,
            uid: opp.userId,
            h: opp.handle,
            role: "player",
            seat: 0,
            rules,
            exp,
          }),
          signWsTicket(this.env, {
            jti: crypto.randomUUID(),
            rc: roomCode,
            uid: body.userId,
            h: body.handle,
            role: "player",
            seat: 1,
            rules,
            exp,
          }),
        ]);

        this.sql.exec(
          `UPDATE queue
           SET status = 'matched', room_code = ?, ws_ticket = ?, seat = 0, expires_at = ?
           WHERE ticket_id = ?`,
          roomCode,
          ticket0,
          exp,
          opp.ticketId
        );
        await this.scheduleCleanup(nowMs);
        return this.json({
          status: "matched",
          room_code: roomCode,
          ws_ticket: ticket1,
          seat: 1,
          rules,
          expires_at: exp,
        });
      }

      const ticketId = crypto.randomUUID();
      const expiresAt = nowMs + QUEUE_TTL_MS;
      this.sql.exec(
        `INSERT INTO queue (ticket_id, user_id, handle, rules, created_at, expires_at, status, room_code, ws_ticket, seat)
         VALUES (?, ?, ?, ?, ?, ?, 'queued', NULL, NULL, NULL)`,
        ticketId,
        body.userId,
        body.handle,
        rules,
        nowMs,
        expiresAt
      );
      await this.scheduleCleanup(nowMs);
      return this.json(
        {
          status: "queued",
          ticket_id: ticketId,
          rules,
          poll_after_ms: 1000,
          expires_at: expiresAt,
        },
        202
      );
    }

    if (url.pathname.startsWith("/status/") && request.method === "GET") {
      const ticketId = url.pathname.slice("/status/".length);
      const userId = url.searchParams.get("userId") ?? "";
      const rows = this.sql
        .exec<Record<string, SqlStorageValue>>(`SELECT * FROM queue WHERE ticket_id = ?`, ticketId)
        .toArray();
      if (rows.length === 0) {
        return this.json({ error: "ticket_not_found", message: "Queue ticket not found or expired" }, 404);
      }
      const entry = this.rowToEntry(rows[0]!);
      if (entry.userId !== userId) {
        return this.json({ error: "forbidden", message: "Queue ticket belongs to another user" }, 403);
      }
      if (entry.status === "matched") {
        // Consume once fetched so tickets don't linger
        this.sql.exec(`DELETE FROM queue WHERE ticket_id = ?`, ticketId);
        await this.scheduleCleanup(nowMs);
        return this.json({
          status: "matched",
          room_code: entry.roomCode,
          ws_ticket: entry.wsTicket,
          seat: entry.seat,
          rules: entry.rules,
          expires_at: entry.expiresAt,
        });
      }
      return this.json({
        status: "queued",
        ticket_id: entry.ticketId,
        rules: entry.rules,
        poll_after_ms: 1000,
        expires_at: entry.expiresAt,
      });
    }

    if (url.pathname.startsWith("/cancel/") && request.method === "DELETE") {
      const ticketId = url.pathname.slice("/cancel/".length);
      const userId = url.searchParams.get("userId") ?? "";
      const rows = this.sql
        .exec<Record<string, SqlStorageValue>>(`SELECT user_id FROM queue WHERE ticket_id = ?`, ticketId)
        .toArray();
      if (rows.length === 0) {
        return this.json({ ok: true, canceled: false });
      }
      if (String(rows[0]!.user_id) !== userId) {
        return this.json({ error: "forbidden", message: "Queue ticket belongs to another user" }, 403);
      }
      this.sql.exec(`DELETE FROM queue WHERE ticket_id = ?`, ticketId);
      await this.scheduleCleanup(nowMs);
      return this.json({ ok: true, canceled: true });
    }

    return this.json({ error: "not_found" }, 404);
  }

  override async alarm(): Promise<void> {
    this.ensureSchema();
    const nowMs = Date.now();
    this.pruneExpired(nowMs);
    await this.scheduleCleanup(nowMs);
  }
}
