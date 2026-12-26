import { applyD1Migrations, env, SELF } from "cloudflare:test";
import { beforeAll, beforeEach, describe, expect, it } from "vitest";
import {
  decodeClientBinary,
  encodePeerInput,
  INPUT_FRAME_SIZE,
  MP_PROTOCOL_VERSION,
  MsgType,
  PING_PONG_SIZE,
  RESULT_CLAIM_SIZE,
  SNAPSHOT_HEADER_SIZE,
  STATE_HASH_SIZE,
} from "../src/mp/protocol";
import { resetIsolateRateLimitAndQuotaCache } from "../src/rateLimit";

interface D1MigrationLike {
  name: string;
  queries: string[];
}

function makeInputFrame(tick: number, pressed = 0, held = 0, rules: 0 | 1 = 0): Uint8Array {
  const buf = new ArrayBuffer(INPUT_FRAME_SIZE);
  const v = new DataView(buf);
  v.setUint8(0, MsgType.InputFrame);
  v.setUint8(1, MP_PROTOCOL_VERSION);
  v.setUint32(2, tick, false);
  v.setUint16(6, pressed, false);
  v.setUint16(8, held, false);
  v.setUint16(10, 150, false);
  v.setUint16(12, 50, false);
  v.setUint8(14, (rules << 1) | (0 << 2));
  v.setUint8(15, 0);
  return new Uint8Array(buf);
}

function makeStateHash(tick: number, hash: bigint): Uint8Array {
  const buf = new ArrayBuffer(STATE_HASH_SIZE);
  const v = new DataView(buf);
  v.setUint8(0, MsgType.StateHash);
  v.setUint8(1, MP_PROTOCOL_VERSION);
  v.setUint32(2, tick, false);
  v.setBigUint64(6, hash, false);
  return new Uint8Array(buf);
}

function makeSnapshot(seat: 0 | 1, tick: number, score: number, lines: number, rleLen = 4): Uint8Array {
  const out = new Uint8Array(SNAPSHOT_HEADER_SIZE + rleLen);
  const v = new DataView(out.buffer);
  v.setUint8(0, MsgType.Snapshot);
  v.setUint8(1, MP_PROTOCOL_VERSION);
  v.setUint8(2, seat);
  v.setUint8(3, 0x01); // b2b
  v.setUint32(4, tick, false);
  v.setUint32(8, score, false);
  v.setUint16(12, lines, false);
  v.setUint8(14, 3);
  v.setUint8(15, 2);
  v.setUint16(16, 4, false);
  v.setUint16(18, 25, false);
  v.setUint8(20, 2);
  v.setUint8(21, rleLen);
  v.setUint16(22, 0, false);
  v.setBigUint64(24, 0x123456789abcdef0n, false);
  for (let i = 0; i < rleLen; i++) {
    out[SNAPSHOT_HEADER_SIZE + i] = i + 1;
  }
  return out;
}

function makeResultClaim(
  winnerSeat: 0 | 1 | 2,
  score0: number,
  score1: number,
  lines0: number,
  lines1: number,
  durationMs: number,
  attacks0 = 0,
  attacks1 = 0
): Uint8Array {
  const buf = new ArrayBuffer(RESULT_CLAIM_SIZE);
  const v = new DataView(buf);
  v.setUint8(0, MsgType.ResultClaim);
  v.setUint8(1, MP_PROTOCOL_VERSION);
  v.setUint8(2, winnerSeat);
  v.setUint8(3, 0);
  v.setUint32(4, 1800, false);
  v.setUint32(8, score0, false);
  v.setUint32(12, score1, false);
  v.setUint16(16, lines0, false);
  v.setUint16(18, lines1, false);
  v.setUint16(20, attacks0, false);
  v.setUint16(22, attacks1, false);
  v.setUint32(24, durationMs, false);
  v.setBigUint64(28, 0xcafebabe00000001n, false);
  v.setUint16(36, 0, false);
  return new Uint8Array(buf);
}

function makePing(ts: bigint): Uint8Array {
  const buf = new ArrayBuffer(PING_PONG_SIZE);
  const v = new DataView(buf);
  v.setUint8(0, MsgType.Ping);
  v.setUint8(1, MP_PROTOCOL_VERSION);
  v.setBigUint64(2, ts, false);
  return new Uint8Array(buf);
}

async function createGuest(name: string): Promise<{ token: string; userId: string; handle: string }> {
  const res = await SELF.fetch("https://tetris.test/auth/guest", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ device_name: name }),
  });
  expect(res.status).toBe(201);
  const json = (await res.json()) as {
    access_token: string;
    user: { id: string; handle: string };
  };
  return { token: json.access_token, userId: json.user.id, handle: json.user.handle };
}

async function openWs(wsPath: string): Promise<{
  ws: WebSocket;
  texts: Array<Record<string, unknown>>;
  bins: Uint8Array[];
  closed: Promise<CloseEvent>;
  waitForText: (pred: (m: Record<string, unknown>) => boolean, timeoutMs?: number) => Promise<Record<string, unknown>>;
  waitForBin: (pred: (b: Uint8Array) => boolean, timeoutMs?: number) => Promise<Uint8Array>;
}> {
  const res = await SELF.fetch(`https://tetris.test${wsPath}`, {
    headers: { Upgrade: "websocket" },
  });
  expect(res.status).toBe(101);
  const ws = res.webSocket!;
  expect(ws).toBeTruthy();
  const texts: Array<Record<string, unknown>> = [];
  const bins: Uint8Array[] = [];
  const listeners: Array<() => void> = [];
  const closed = new Promise<CloseEvent>((resolve) => {
    ws.addEventListener("close", (ev) => resolve(ev));
  });
  ws.addEventListener("message", (ev) => {
    if (typeof ev.data === "string") {
      texts.push(JSON.parse(ev.data) as Record<string, unknown>);
    } else if (ev.data instanceof ArrayBuffer) {
      bins.push(new Uint8Array(ev.data));
    } else if (ArrayBuffer.isView(ev.data)) {
      bins.push(new Uint8Array(ev.data.buffer, ev.data.byteOffset, ev.data.byteLength));
    }
    for (const fn of [...listeners]) {
      fn();
    }
  });
  ws.accept();

  const waitForText = (pred: (m: Record<string, unknown>) => boolean, timeoutMs = 2000) =>
    new Promise<Record<string, unknown>>((resolve, reject) => {
      const existing = texts.find(pred);
      if (existing) {
        return resolve(existing);
      }
      const timer = setTimeout(() => {
        reject(new Error(`Timed out waiting for WS text. Received: ${JSON.stringify(texts)}`));
      }, timeoutMs);
      const check = () => {
        const hit = texts.find(pred);
        if (hit) {
          clearTimeout(timer);
          const idx = listeners.indexOf(check);
          if (idx >= 0) listeners.splice(idx, 1);
          resolve(hit);
        }
      };
      listeners.push(check);
    });

  const waitForBin = (pred: (b: Uint8Array) => boolean, timeoutMs = 2000) =>
    new Promise<Uint8Array>((resolve, reject) => {
      const existing = bins.find(pred);
      if (existing) {
        return resolve(existing);
      }
      const timer = setTimeout(() => {
        reject(new Error(`Timed out waiting for WS binary frame (count=${bins.length})`));
      }, timeoutMs);
      const check = () => {
        const hit = bins.find(pred);
        if (hit) {
          clearTimeout(timer);
          const idx = listeners.indexOf(check);
          if (idx >= 0) listeners.splice(idx, 1);
          resolve(hit);
        }
      };
      listeners.push(check);
    });

  return { ws, texts, bins, closed, waitForText, waitForBin };
}

describe("Phase 4 Online Multiplayer (RoomDO, MatchmakerDO & Binary Protocol)", () => {
  beforeAll(async () => {
    const migrations = (env as unknown as { TEST_MIGRATIONS: D1MigrationLike[] }).TEST_MIGRATIONS;
    await applyD1Migrations(env.DB, migrations);
  });

  beforeEach(() => {
    resetIsolateRateLimitAndQuotaCache();
  });

  it("encodes/decodes binary protocol and rejects malformed or oversized frames", () => {
    const input = makeInputFrame(42, 0x0015, 0x0003, 1);
    const decoded = decodeClientBinary(input);
    expect(decoded).toMatchObject({
      type: MsgType.InputFrame,
      tick: 42,
      pressed: 0x0015,
      held: 0x0003,
      delay: 150,
      rate: 50,
      sdfIdx: 0,
      forcePause: false,
      rules: 1,
    });
    if (decoded?.type === MsgType.InputFrame) {
      const peer = encodePeerInput(1, decoded);
      expect(peer.byteLength).toBe(17);
      expect(peer[0]).toBe(MsgType.PeerInput);
      expect(peer[2]).toBe(1);
    }

    // Wrong version, bad mask, bad delay, oversized buffer
    const badVer = input.slice();
    badVer[1] = 99;
    expect(decodeClientBinary(badVer)).toBeNull();

    const badMask = input.slice();
    new DataView(badMask.buffer).setUint16(6, 1 << 11, false);
    expect(decodeClientBinary(badMask)).toBeNull();

    const badDelay = input.slice();
    new DataView(badDelay.buffer).setUint16(10, 999, false);
    expect(decodeClientBinary(badDelay)).toBeNull();

    expect(decodeClientBinary(new Uint8Array(600))).toBeNull();
    expect(decodeClientBinary(new Uint8Array([0x01]))).toBeNull();
  });

  it("handles private room lifecycle, ready, countdown, binary relay, desync, spectator, match validation & rematch", async () => {
    const p1 = await createGuest("mp-p1");
    const p2 = await createGuest("mp-p2");
    const p3 = await createGuest("mp-p3");
    const spec = await createGuest("mp-spec");

    // Unauth rejected
    const unauth = await SELF.fetch("https://tetris.test/mp/rooms", { method: "POST" });
    expect(unauth.status).toBe(401);

    // P1 creates room
    const createRes = await SELF.fetch("https://tetris.test/mp/rooms", {
      method: "POST",
      headers: {
        Authorization: `Bearer ${p1.token}`,
        "Content-Type": "application/json",
      },
      body: JSON.stringify({ rules: 0 }),
    });
    expect(createRes.status).toBe(201);
    const created = (await createRes.json()) as {
      room_code: string;
      ws_path: string;
      ws_ticket: string;
      seat: number;
    };
    expect(created.room_code).toMatch(/^[23456789ABCDEFGHJKMNPQRSTVWXYZ]{6}$/);
    expect(created.seat).toBe(0);

    // P2 joins as player
    const joinRes = await SELF.fetch(`https://tetris.test/mp/rooms/${created.room_code}/join`, {
      method: "POST",
      headers: { Authorization: `Bearer ${p2.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({}),
    });
    expect(joinRes.status).toBe(200);
    const joined = (await joinRes.json()) as { ws_path: string; seat: number };
    expect(joined.seat).toBe(1);

    // P3 rejected as room_full
    const fullRes = await SELF.fetch(`https://tetris.test/mp/rooms/${created.room_code}/join`, {
      method: "POST",
      headers: { Authorization: `Bearer ${p3.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({}),
    });
    expect(fullRes.status).toBe(409);

    // Spectator joins
    const specRes = await SELF.fetch(`https://tetris.test/mp/rooms/${created.room_code}/join`, {
      method: "POST",
      headers: { Authorization: `Bearer ${spec.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ spectator: true }),
    });
    expect(specRes.status).toBe(200);
    const specJoin = (await specRes.json()) as { ws_path: string; seat: number; role: string };
    expect(specJoin.role).toBe("spectator");
    expect(specJoin.seat).toBe(255);

    const c1 = await openWs(created.ws_path);
    const c2 = await openWs(joined.ws_path);
    const cs = await openWs(specJoin.ws_path);

    // Reusing single-use ticket fails with 401
    const reuseRes = await SELF.fetch(`https://tetris.test${created.ws_path}`, {
      headers: { Upgrade: "websocket" },
    });
    expect(reuseRes.status).toBe(401);

    await c1.waitForText((m) => m.type === "welcome" && m.seat === 0);
    await c2.waitForText((m) => m.type === "welcome" && m.seat === 1);
    await cs.waitForText((m) => m.type === "welcome" && m.is_spectator === true);

    // Spectator is read-only
    cs.ws.send(JSON.stringify({ type: "ready", ready: true }));
    const specErr = await cs.waitForText((m) => m.type === "error" && m.code === "spectator_readonly");
    expect(specErr.code).toBe("spectator_readonly");

    // Host toggles rules to Race (1), then both ready
    c1.ws.send(JSON.stringify({ type: "set_rules", rules: 1 }));
    await c2.waitForText((m) => m.type === "rules_updated" && m.rules === 1);
    c1.ws.send(JSON.stringify({ type: "ready", ready: true }));
    c2.ws.send(JSON.stringify({ type: "ready", ready: true }));

    const s1 = await c1.waitForText((m) => m.type === "start");
    const s2 = await c2.waitForText((m) => m.type === "start");
    const ss = await cs.waitForText((m) => m.type === "start");
    expect(s1.seed).toBe(s2.seed);
    expect(s1.seed).toBe(ss.seed);
    expect(s1.rules).toBe(1);

    // Wait for DO alarm to transition countdown -> playing
    await c1.waitForText((m) => m.type === "playing", 5000);
    await c2.waitForText((m) => m.type === "playing", 5000);

    // Binary Ping -> Pong
    c1.ws.send(makePing(1234567n));
    const pong = await c1.waitForBin((b) => b[0] === MsgType.Pong);
    expect(new DataView(pong.buffer, pong.byteOffset).getBigUint64(2, false)).toBe(1234567n);

    // Binary InputFrame relayed to opponent and spectator
    c1.ws.send(makeInputFrame(1, 0x0001, 0x0001, 1));
    const p2Recv = await c2.waitForBin((b) => b[0] === MsgType.PeerInput && b[2] === 0);
    const spRecv = await cs.waitForBin((b) => b[0] === MsgType.PeerInput && b[2] === 0);
    expect(new DataView(p2Recv.buffer, p2Recv.byteOffset).getUint32(3, false)).toBe(1);
    expect(new DataView(spRecv.buffer, spRecv.byteOffset).getUint32(3, false)).toBe(1);

    // Snapshot relayed to spectator
    c1.ws.send(makeSnapshot(0, 30, 1200, 4, 6));
    const snap = await cs.waitForBin((b) => b[0] === MsgType.Snapshot && b[2] === 0);
    expect(new DataView(snap.buffer, snap.byteOffset).getUint32(8, false)).toBe(1200);

    // StateHash mismatch triggers desync alert
    c1.ws.send(makeStateHash(60, 0xaaaabbbbccccddddn));
    c2.ws.send(makeStateHash(60, 0x1111222233334444n));
    const desync = await c1.waitForText((m) => m.type === "desync" && m.tick === 60);
    expect(desync.type).toBe("desync");

    // Both submit matching result claims -> validated & saved to D1
    c1.ws.send(makeResultClaim(0, 15000, 9200, 40, 28, 1200));
    c2.ws.send(makeResultClaim(0, 15000, 9200, 40, 28, 1200));
    const end1 = await c1.waitForText((m) => m.type === "match_end");
    const end2 = await c2.waitForText((m) => m.type === "match_end");
    expect(end1.winner_seat).toBe(0);
    expect(end1.validated).toBe(true);
    expect(end1.match_id).toBe(end2.match_id);

    // Match appears in /mp/matches/history
    const histRes = await SELF.fetch("https://tetris.test/mp/matches/history", {
      headers: { Authorization: `Bearer ${p1.token}` },
    });
    expect(histRes.status).toBe(200);
    const hist = (await histRes.json()) as {
      matches: Array<{ id: string; my_result: string; opponent_handle: string }>;
    };
    expect(hist.matches.length).toBe(1);
    expect(hist.matches[0]!.my_result).toBe("win");
    expect(hist.matches[0]!.opponent_handle).toBe(p2.handle);

    // Mutual rematch starts match_seq=2 with a fresh seed
    c1.ws.send(JSON.stringify({ type: "rematch" }));
    c2.ws.send(JSON.stringify({ type: "rematch" }));
    const rematchStart = await c1.waitForText((m) => m.type === "start" && m.match_seq === 2);
    expect(rematchStart.match_seq).toBe(2);

    // Delete P1 account -> cascades match_participants
    const delRes = await SELF.fetch("https://tetris.test/auth/account", {
      method: "DELETE",
      headers: { Authorization: `Bearer ${p1.token}` },
    });
    expect(delRes.status).toBe(200);
    const afterRows = await env.DB.prepare(
      `SELECT COUNT(*) AS c FROM match_participants WHERE user_id = ?`
    )
      .bind(p1.userId)
      .first<{ c: number }>();
    expect(Number(afterRows?.c)).toBe(0);

    c1.ws.close(1000, "done");
    c2.ws.close(1000, "done");
    cs.ws.close(1000, "done");
    await Promise.all([c1.closed, c2.closed, cs.closed]);
  });

  it("pairs two players via FIFO MatchmakerDO, enforces cross-user ticket isolation, and supports cancel", async () => {
    const a = await createGuest("mm-a");
    const b = await createGuest("mm-b");
    const c = await createGuest("mm-c");

    // A queues for Battle (rules=0)
    const q1 = await SELF.fetch("https://tetris.test/mp/matchmake/join", {
      method: "POST",
      headers: { Authorization: `Bearer ${a.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ rules: 0 }),
    });
    expect(q1.status).toBe(202);
    const j1 = (await q1.json()) as { status: string; ticket_id: string };
    expect(j1.status).toBe("queued");

    // Cross-user status & cancel forbidden (403)
    const hijackStatus = await SELF.fetch(`https://tetris.test/mp/matchmake/status/${j1.ticket_id}`, {
      headers: { Authorization: `Bearer ${c.token}` },
    });
    expect(hijackStatus.status).toBe(403);
    const hijackCancel = await SELF.fetch(`https://tetris.test/mp/matchmake/${j1.ticket_id}`, {
      method: "DELETE",
      headers: { Authorization: `Bearer ${c.token}` },
    });
    expect(hijackCancel.status).toBe(403);

    // B joins same queue -> instant match
    const q2 = await SELF.fetch("https://tetris.test/mp/matchmake/join", {
      method: "POST",
      headers: { Authorization: `Bearer ${b.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ rules: 0 }),
    });
    expect(q2.status).toBe(200);
    const j2 = (await q2.json()) as { status: string; room_code: string; seat: number; ws_path: string };
    expect(j2.status).toBe("matched");
    expect(j2.seat).toBe(1);

    // A polls status -> matched to same room_code
    const poll = await SELF.fetch(`https://tetris.test/mp/matchmake/status/${j1.ticket_id}`, {
      headers: { Authorization: `Bearer ${a.token}` },
    });
    expect(poll.status).toBe(200);
    const jp = (await poll.json()) as { status: string; room_code: string; seat: number };
    expect(jp.status).toBe("matched");
    expect(jp.room_code).toBe(j2.room_code);
    expect(jp.seat).toBe(0);

    // C queues then cancels
    const q3 = await SELF.fetch("https://tetris.test/mp/matchmake/join", {
      method: "POST",
      headers: { Authorization: `Bearer ${c.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ rules: 1 }),
    });
    const j3 = (await q3.json()) as { ticket_id: string };
    const cancelRes = await SELF.fetch(`https://tetris.test/mp/matchmake/${j3.ticket_id}`, {
      method: "DELETE",
      headers: { Authorization: `Bearer ${c.token}` },
    });
    expect(cancelRes.status).toBe(200);
    const pollCanceled = await SELF.fetch(`https://tetris.test/mp/matchmake/status/${j3.ticket_id}`, {
      headers: { Authorization: `Bearer ${c.token}` },
    });
    expect(pollCanceled.status).toBe(404);
  });

  it("handles disconnect/reconnect seat reclaim, conflicting result claims, oversized frames, and quota shedding", async () => {
    const p1 = await createGuest("rc-p1");
    const p2 = await createGuest("rc-p2");

    const createRes = await SELF.fetch("https://tetris.test/mp/rooms", {
      method: "POST",
      headers: { Authorization: `Bearer ${p1.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({ rules: 0 }),
    });
    const created = (await createRes.json()) as { room_code: string; ws_path: string };
    const joinRes = await SELF.fetch(`https://tetris.test/mp/rooms/${created.room_code}/join`, {
      method: "POST",
      headers: { Authorization: `Bearer ${p2.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({}),
    });
    const joined = (await joinRes.json()) as { ws_path: string };

    const c1 = await openWs(created.ws_path);
    const c2 = await openWs(joined.ws_path);
    await c1.waitForText((m) => m.type === "welcome");
    await c2.waitForText((m) => m.type === "welcome");

    c1.ws.send(JSON.stringify({ type: "ready", ready: true }));
    c2.ws.send(JSON.stringify({ type: "ready", ready: true }));
    await c1.waitForText((m) => m.type === "start");
    await c2.waitForText((m) => m.type === "start");
    await c1.waitForText((m) => m.type === "playing", 5000);
    await c2.waitForText((m) => m.type === "playing", 5000);

    // P2 disconnects, P1 sends input frame #5, P2 reconnects and gets catchup frame #5
    c2.ws.close(1000, "temp_drop");
    await c1.waitForText((m) => m.type === "peer_status" && m.status === "disconnected" && m.seat === 1);
    c1.ws.send(makeInputFrame(5, 0x0002, 0x0002, 0));

    const rejoinRes = await SELF.fetch(`https://tetris.test/mp/rooms/${created.room_code}/join`, {
      method: "POST",
      headers: { Authorization: `Bearer ${p2.token}`, "Content-Type": "application/json" },
      body: JSON.stringify({}),
    });
    expect(rejoinRes.status).toBe(200);
    const rejoined = (await rejoinRes.json()) as { ws_path: string; seat: number };
    expect(rejoined.seat).toBe(1);
    const c2b = await openWs(rejoined.ws_path);
    await c2b.waitForText((m) => m.type === "welcome");
    await c1.waitForText((m) => m.type === "peer_status" && m.status === "reconnected" && m.seat === 1);
    const catchup = await c2b.waitForBin((b) => b[0] === MsgType.PeerInput && b[2] === 0);
    expect(new DataView(catchup.buffer, catchup.byteOffset).getUint32(3, false)).toBe(5);

    // Conflicting result claims -> voided (validated=false)
    c1.ws.send(makeResultClaim(0, 5000, 1000, 10, 2, 100));
    c2b.ws.send(makeResultClaim(1, 5000, 9000, 10, 20, 100));
    const disputed = await c1.waitForText((m) => m.type === "match_end");
    expect(disputed.validated).toBe(false);
    expect(disputed.end_reason).toBe("disputed_void");

    // Oversized binary frame rejected (1009)
    c2b.ws.send(new Uint8Array(600));
    const ev = await c2b.closed;
    expect(ev.code).toBe(1009);
    c1.ws.close(1000, "done");
    await c1.closed;

    // Quota shedding at >= 80% blocks /mp/* with 503 quota_shed
    const today = new Date().toISOString().slice(0, 10);
    await env.DB.prepare(
      `INSERT OR REPLACE INTO quota_metrics (day_key, worker_requests, d1_reads_est, d1_writes_est, r2_class_a, r2_class_b, do_requests_est)
       VALUES (?, 90000, 0, 0, 0, 0, 0)`
    )
      .bind(today)
      .run();
    resetIsolateRateLimitAndQuotaCache();
    const shedRes = await SELF.fetch("https://tetris.test/mp/rooms", {
      method: "POST",
      headers: { Authorization: `Bearer ${p1.token}` },
    });
    expect(shedRes.status).toBe(503);
    await env.DB.prepare(`DELETE FROM quota_metrics WHERE day_key = ?`).bind(today).run();
  });
});
