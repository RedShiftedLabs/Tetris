import { authenticateRequest, readJsonBody } from "../auth/routes";
import { checkSlidingRateLimit, recordQuotaUsage } from "../rateLimit";
import { Env, HttpError } from "../types";
import { generateRoomCode, ROOM_CODE_RE, signWsTicket, WS_TICKET_TTL_MS } from "./tickets";

const TICKET_ID_RE = /^[A-Za-z0-9-]{8,64}$/;

function mpJson(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Cache-Control": "no-store",
      "X-Content-Type-Options": "nosniff",
    },
  });
}

function enforceRateLimit(key: string, limit: number, windowMs: number): void {
  const res = checkSlidingRateLimit(key, limit, windowMs);
  if (!res.allowed) {
    throw new HttpError(
      429,
      "rate_limited",
      "Too many multiplayer requests; please try again later",
      { "Retry-After": String(res.retryAfterSec) }
    );
  }
}

function requireRoomDo(env: Env): DurableObjectNamespace {
  if (!env.ROOM_DO) {
    throw new HttpError(500, "server_misconfigured", "ROOM_DO binding is not configured");
  }
  return env.ROOM_DO;
}

function requireMatchmakerDo(env: Env): DurableObjectNamespace {
  if (!env.MATCHMAKER_DO) {
    throw new HttpError(500, "server_misconfigured", "MATCHMAKER_DO binding is not configured");
  }
  return env.MATCHMAKER_DO;
}

async function getUserHandle(env: Env, userId: string): Promise<string> {
  const row = await env.DB.prepare(`SELECT handle FROM users WHERE id = ?`)
    .bind(userId)
    .first<{ handle: string }>();
  recordQuotaUsage({ d1_reads_est: 1 });
  return row?.handle ?? "player";
}

function buildWsPath(roomCode: string, wsTicket: string): string {
  return `/mp/rooms/${roomCode}/ws?ticket=${encodeURIComponent(wsTicket)}`;
}

export async function handleMultiplayerRoute(
  request: Request,
  env: Env,
  url: URL
): Promise<Response | null> {
  const path = url.pathname;
  const method = request.method.toUpperCase();

  // Direct WebSocket upgrade: GET /mp/rooms/:code/ws?ticket=...
  const wsMatch = path.match(/^\/mp\/rooms\/([A-Za-z0-9]{6})\/ws$/);
  if (wsMatch && method === "GET") {
    const roomCode = wsMatch[1]!.toUpperCase();
    if (!ROOM_CODE_RE.test(roomCode)) {
      throw new HttpError(400, "invalid_room_code", "Invalid room code");
    }
    const ticket = url.searchParams.get("ticket");
    if (!ticket) {
      throw new HttpError(401, "missing_ticket", "WebSocket ticket is required");
    }
    const roomNs = requireRoomDo(env);
    const stub = roomNs.get(roomNs.idFromName(roomCode));
    return stub.fetch(
      new Request(`https://room.internal/ws?ticket=${encodeURIComponent(ticket)}`, {
        method: "GET",
        headers: request.headers,
      })
    );
  }

  // POST /mp/rooms — Create private room (authenticated)
  if (path === "/mp/rooms" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`mp:create:${auth.userId}`, 20, 60_000);
    const body = await readJsonBody(request, 4096, true);
    const rules: 0 | 1 = body.rules === 1 || body.rules === "race" ? 1 : 0;
    const handle = await getUserHandle(env, auth.userId);
    const roomNs = requireRoomDo(env);

    // Retry once on rare room code collision
    let roomCode = generateRoomCode();
    let initRes: Response | null = null;
    for (let attempt = 0; attempt < 3; attempt++) {
      const stub = roomNs.get(roomNs.idFromName(roomCode));
      initRes = await stub.fetch("https://room.internal/init", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          roomCode,
          rules,
          players: [{ seat: 0, userId: auth.userId, handle }],
        }),
      });
      if (initRes.status !== 409) {
        break;
      }
      roomCode = generateRoomCode();
    }
    if (!initRes || !initRes.ok) {
      throw new HttpError(502, "room_init_failed", "Unable to create multiplayer room");
    }

    const exp = Date.now() + WS_TICKET_TTL_MS;
    const wsTicket = await signWsTicket(env, {
      jti: crypto.randomUUID(),
      rc: roomCode,
      uid: auth.userId,
      h: handle,
      role: "player",
      seat: 0,
      rules,
      exp,
    });
    const room = await initRes.json();
    return mpJson(
      {
        room_code: roomCode,
        seat: 0,
        role: "player",
        rules,
        ws_ticket: wsTicket,
        ws_path: buildWsPath(roomCode, wsTicket),
        expires_at: exp,
        room,
      },
      201
    );
  }

  // GET /mp/rooms/:code — Preview room state without exposing tickets
  const infoMatch = path.match(/^\/mp\/rooms\/([A-Za-z0-9]{6})$/);
  if (infoMatch && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`mp:info:${auth.userId}`, 60, 60_000);
    const roomCode = infoMatch[1]!.toUpperCase();
    if (!ROOM_CODE_RE.test(roomCode)) {
      throw new HttpError(400, "invalid_room_code", "Invalid room code");
    }
    const roomNs = requireRoomDo(env);
    const stub = roomNs.get(roomNs.idFromName(roomCode));
    const res = await stub.fetch("https://room.internal/info", { method: "GET" });
    return new Response(res.body, {
      status: res.status,
      headers: {
        "Content-Type": "application/json; charset=utf-8",
        "Cache-Control": "no-store",
        "X-Content-Type-Options": "nosniff",
      },
    });
  }

  // POST /mp/rooms/:code/join — Join as player or spectator
  const joinMatch = path.match(/^\/mp\/rooms\/([A-Za-z0-9]{6})\/join$/);
  if (joinMatch && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`mp:join:${auth.userId}`, 30, 60_000);
    const roomCode = joinMatch[1]!.toUpperCase();
    if (!ROOM_CODE_RE.test(roomCode)) {
      throw new HttpError(400, "invalid_room_code", "Invalid room code");
    }
    const body = await readJsonBody(request, 4096, true);
    const spectator = body.spectator === true;
    const handle = await getUserHandle(env, auth.userId);
    const roomNs = requireRoomDo(env);
    const stub = roomNs.get(roomNs.idFromName(roomCode));
    const reserveRes = await stub.fetch("https://room.internal/reserve-seat", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ userId: auth.userId, handle, spectator }),
    });
    const reserveJson = (await reserveRes.json()) as Record<string, unknown>;
    if (!reserveRes.ok) {
      return mpJson(reserveJson, reserveRes.status);
    }

    const role = reserveJson.role === "spectator" ? "spectator" : "player";
    const seat = (reserveJson.seat === 0 ? 0 : reserveJson.seat === 1 ? 1 : 255) as 0 | 1 | 255;
    const rules = (reserveJson.rules === 1 ? 1 : 0) as 0 | 1;
    const exp = Date.now() + WS_TICKET_TTL_MS;
    const wsTicket = await signWsTicket(env, {
      jti: crypto.randomUUID(),
      rc: roomCode,
      uid: auth.userId,
      h: handle,
      role,
      seat,
      rules,
      exp,
    });
    return mpJson(
      {
        room_code: roomCode,
        seat,
        role,
        rules,
        ws_ticket: wsTicket,
        ws_path: buildWsPath(roomCode, wsTicket),
        expires_at: exp,
        room: reserveJson.room,
      },
      200
    );
  }

  // POST /mp/matchmake/join — Queue or instant match
  if (path === "/mp/matchmake/join" && method === "POST") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`mp:mm:${auth.userId}`, 30, 60_000);
    const body = await readJsonBody(request, 4096, true);
    const rules: 0 | 1 = body.rules === 1 || body.rules === "race" ? 1 : 0;
    const handle = await getUserHandle(env, auth.userId);
    const mmNs = requireMatchmakerDo(env);
    const stub = mmNs.get(mmNs.idFromName("global"));
    const res = await stub.fetch("https://mm.internal/join", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ userId: auth.userId, handle, rules }),
    });
    const data = (await res.json()) as Record<string, unknown>;
    if (res.ok && data.status === "matched" && typeof data.room_code === "string" && typeof data.ws_ticket === "string") {
      data.ws_path = buildWsPath(data.room_code, data.ws_ticket);
    }
    return mpJson(data, res.status);
  }

  // GET /mp/matchmake/status/:ticketId
  const mmStatusMatch = path.match(/^\/mp\/matchmake\/status\/([A-Za-z0-9-]+)$/);
  if (mmStatusMatch && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`mp:mm-poll:${auth.userId}`, 120, 60_000);
    const ticketId = mmStatusMatch[1]!;
    if (!TICKET_ID_RE.test(ticketId)) {
      throw new HttpError(400, "invalid_ticket_id", "Invalid matchmaking ticket ID");
    }
    const mmNs = requireMatchmakerDo(env);
    const stub = mmNs.get(mmNs.idFromName("global"));
    const res = await stub.fetch(
      `https://mm.internal/status/${encodeURIComponent(ticketId)}?userId=${encodeURIComponent(auth.userId)}`,
      { method: "GET" }
    );
    const data = (await res.json()) as Record<string, unknown>;
    if (res.ok && data.status === "matched" && typeof data.room_code === "string" && typeof data.ws_ticket === "string") {
      data.ws_path = buildWsPath(data.room_code, data.ws_ticket);
    }
    return mpJson(data, res.status);
  }

  // DELETE /mp/matchmake/:ticketId
  const mmCancelMatch = path.match(/^\/mp\/matchmake\/([A-Za-z0-9-]+)$/);
  if (mmCancelMatch && method === "DELETE") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`mp:mm:${auth.userId}`, 30, 60_000);
    const ticketId = mmCancelMatch[1]!;
    if (!TICKET_ID_RE.test(ticketId)) {
      throw new HttpError(400, "invalid_ticket_id", "Invalid matchmaking ticket ID");
    }
    const mmNs = requireMatchmakerDo(env);
    const stub = mmNs.get(mmNs.idFromName("global"));
    const res = await stub.fetch(
      `https://mm.internal/cancel/${encodeURIComponent(ticketId)}?userId=${encodeURIComponent(auth.userId)}`,
      { method: "DELETE" }
    );
    const data = await res.json();
    return mpJson(data, res.status);
  }

  // GET /mp/matches/history — Caller's recent validated matches
  if (path === "/mp/matches/history" && method === "GET") {
    const auth = await authenticateRequest(request, env);
    enforceRateLimit(`mp:hist:${auth.userId}`, 60, 60_000);
    const rawLimit = Number(url.searchParams.get("limit") ?? "20");
    const limit = Number.isFinite(rawLimit) ? Math.min(Math.max(Math.floor(rawLimit), 1), 50) : 20;

    const rows = await env.DB.prepare(
      `SELECT m.id, m.room_code, m.rules, m.winner_seat, m.end_reason,
              m.duration_ms, m.ended_at,
              me.seat AS my_seat, me.score AS my_score, me.lines AS my_lines,
              me.attacks_sent AS my_attacks, me.result AS my_result,
              opp.handle AS opponent_handle, opp.score AS opponent_score,
              opp.lines AS opponent_lines, opp.attacks_sent AS opponent_attacks
       FROM match_participants me
       JOIN matches m ON m.id = me.match_id
       LEFT JOIN match_participants opp
         ON opp.match_id = m.id AND opp.user_id != me.user_id
       WHERE me.user_id = ?
       ORDER BY m.ended_at DESC
       LIMIT ?`
    )
      .bind(auth.userId, limit)
      .all();
    recordQuotaUsage({ d1_reads_est: Math.max(1, rows.results.length) });
    return mpJson({ matches: rows.results });
  }

  return null;
}
