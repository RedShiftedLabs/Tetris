// Compact big-endian binary protocol shared byte-for-byte with src/online/MpProtocol.h.

export const MP_PROTOCOL_VERSION = 1;
export const MAX_BINARY_MESSAGE_BYTES = 512;
export const MAX_TEXT_MESSAGE_BYTES = 4096;
export const MAX_ACTION_MASK = (1 << 10) - 1; // ActionCount == 10
export const MAX_SDF_INDEX = 6; // SdfWireOrder has 7 entries (0..6)
export const MAX_DELAY_MS = 400;
export const MAX_RATE_MS = 150;
export const MAX_GRID_RLE_BYTES = 200;

export const enum MsgType {
  InputFrame = 0x01,  // C -> S (16 bytes)
  PeerInput = 0x02,   // S -> C (17 bytes)
  StateHash = 0x03,   // C -> S (14 bytes)
  Snapshot = 0x04,    // C <-> S (32 + rleLen bytes, <= 232 bytes)
  ResultClaim = 0x05, // C -> S (38 bytes)
  Ping = 0x06,        // C -> S (10 bytes)
  Pong = 0x07,        // S -> C (10 bytes)
}

export interface InputFrameMsg {
  type: MsgType.InputFrame;
  tick: number;
  pressed: number;
  held: number;
  delay: number;
  rate: number;
  sdfIdx: number;
  forcePause: boolean;
  rules: 0 | 1;
}

export interface PeerInputMsg {
  type: MsgType.PeerInput;
  seat: 0 | 1;
  tick: number;
  pressed: number;
  held: number;
  delay: number;
  rate: number;
  sdfIdx: number;
  forcePause: boolean;
  rules: 0 | 1;
}

export interface StateHashMsg {
  type: MsgType.StateHash;
  tick: number;
  hash: bigint;
}

export interface SnapshotMsg {
  type: MsgType.Snapshot;
  seat: 0 | 1;
  tick: number;
  score: number;
  lines: number;
  level: number;
  pendingGarbage: number;
  attacksSent: number;
  pieces: number;
  combo: number;
  flags: number; // bit 0: b2b, bit 1: finished, bit 2: gameOver
  hash: bigint;
  gridRle: Uint8Array;
}

export interface ResultClaimMsg {
  type: MsgType.ResultClaim;
  tick: number;
  winnerSeat: 0 | 1 | 2;
  score0: number;
  score1: number;
  lines0: number;
  lines1: number;
  attacks0: number;
  attacks1: number;
  durationMs: number;
  finalHash: bigint;
}

export interface PingPongMsg {
  type: MsgType.Ping | MsgType.Pong;
  clientTimeMs: bigint;
}

export type DecodedClientMsg =
  | InputFrameMsg
  | StateHashMsg
  | SnapshotMsg
  | ResultClaimMsg
  | PingPongMsg;

export const INPUT_FRAME_SIZE = 16;
export const PEER_INPUT_SIZE = 17;
export const STATE_HASH_SIZE = 14;
export const SNAPSHOT_HEADER_SIZE = 32;
export const RESULT_CLAIM_SIZE = 38;
export const PING_PONG_SIZE = 10;

export function decodeClientBinary(raw: ArrayBuffer | Uint8Array): DecodedClientMsg | null {
  const bytes = raw instanceof Uint8Array ? raw : new Uint8Array(raw);
  if (bytes.byteLength < 2 || bytes.byteLength > MAX_BINARY_MESSAGE_BYTES) {
    return null;
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const type = view.getUint8(0);
  const ver = view.getUint8(1);
  if (ver !== MP_PROTOCOL_VERSION) {
    return null;
  }

  switch (type) {
    case MsgType.InputFrame: {
      if (bytes.byteLength !== INPUT_FRAME_SIZE) {
        return null;
      }
      const tick = view.getUint32(2, false);
      const pressed = view.getUint16(6, false);
      const held = view.getUint16(8, false);
      const delay = view.getUint16(10, false);
      const rate = view.getUint16(12, false);
      const flags = view.getUint8(14);
      const reserved = view.getUint8(15);
      const sdfIdx = (flags >> 2) & 0x07;
      if (
        reserved !== 0 ||
        (flags & 0xe0) !== 0 ||
        sdfIdx > MAX_SDF_INDEX ||
        pressed > MAX_ACTION_MASK ||
        held > MAX_ACTION_MASK ||
        delay > MAX_DELAY_MS ||
        rate > MAX_RATE_MS
      ) {
        return null;
      }
      return {
        type: MsgType.InputFrame,
        tick,
        pressed,
        held,
        delay,
        rate,
        sdfIdx,
        forcePause: (flags & 0x01) !== 0,
        rules: ((flags >> 1) & 0x01) as 0 | 1,
      };
    }

    case MsgType.StateHash: {
      if (bytes.byteLength !== STATE_HASH_SIZE) {
        return null;
      }
      return {
        type: MsgType.StateHash,
        tick: view.getUint32(2, false),
        hash: view.getBigUint64(6, false),
      };
    }

    case MsgType.Snapshot: {
      if (bytes.byteLength < SNAPSHOT_HEADER_SIZE) {
        return null;
      }
      const seat = view.getUint8(2);
      const flags = view.getUint8(3);
      const tick = view.getUint32(4, false);
      const score = view.getUint32(8, false);
      const lines = view.getUint16(12, false);
      const level = view.getUint8(14);
      const pendingGarbage = view.getUint8(15);
      const attacksSent = view.getUint16(16, false);
      const pieces = view.getUint16(18, false);
      const combo = view.getUint8(20);
      const rleLen = view.getUint8(21);
      // bytes 22..23 reserved
      const hash = view.getBigUint64(24, false);
      if (
        (seat !== 0 && seat !== 1) ||
        rleLen > MAX_GRID_RLE_BYTES ||
        bytes.byteLength !== SNAPSHOT_HEADER_SIZE + rleLen ||
        view.getUint16(22, false) !== 0 ||
        (flags & 0xf8) !== 0 ||
        score > 100_000_000 ||
        lines > 10_000
      ) {
        return null;
      }
      return {
        type: MsgType.Snapshot,
        seat: seat as 0 | 1,
        tick,
        score,
        lines,
        level,
        pendingGarbage,
        attacksSent,
        pieces,
        combo,
        flags,
        hash,
        gridRle: bytes.slice(SNAPSHOT_HEADER_SIZE),
      };
    }

    case MsgType.ResultClaim: {
      if (bytes.byteLength !== RESULT_CLAIM_SIZE) {
        return null;
      }
      const winnerSeat = view.getUint8(2);
      const reserved = view.getUint8(3);
      const tick = view.getUint32(4, false);
      const score0 = view.getUint32(8, false);
      const score1 = view.getUint32(12, false);
      const lines0 = view.getUint16(16, false);
      const lines1 = view.getUint16(18, false);
      const attacks0 = view.getUint16(20, false);
      const attacks1 = view.getUint16(22, false);
      const durationMs = view.getUint32(24, false);
      const finalHash = view.getBigUint64(28, false);
      // 36..37 reserved
      if (
        winnerSeat > 2 ||
        reserved !== 0 ||
        view.getUint16(36, false) !== 0 ||
        score0 > 100_000_000 ||
        score1 > 100_000_000 ||
        lines0 > 10_000 ||
        lines1 > 10_000 ||
        durationMs > 3_600_000
      ) {
        return null;
      }
      return {
        type: MsgType.ResultClaim,
        tick,
        winnerSeat: winnerSeat as 0 | 1 | 2,
        score0,
        score1,
        lines0,
        lines1,
        attacks0,
        attacks1,
        durationMs,
        finalHash,
      };
    }

    case MsgType.Ping:
    case MsgType.Pong: {
      if (bytes.byteLength !== PING_PONG_SIZE) {
        return null;
      }
      return {
        type,
        clientTimeMs: view.getBigUint64(2, false),
      };
    }

    default:
      return null;
  }
}

export function encodePeerInput(seat: 0 | 1, msg: InputFrameMsg): Uint8Array {
  const buf = new ArrayBuffer(PEER_INPUT_SIZE);
  const view = new DataView(buf);
  view.setUint8(0, MsgType.PeerInput);
  view.setUint8(1, MP_PROTOCOL_VERSION);
  view.setUint8(2, seat);
  view.setUint32(3, msg.tick >>> 0, false);
  view.setUint16(7, msg.pressed & 0xffff, false);
  view.setUint16(9, msg.held & 0xffff, false);
  view.setUint16(11, msg.delay & 0xffff, false);
  view.setUint16(13, msg.rate & 0xffff, false);
  const flags =
    (msg.forcePause ? 0x01 : 0) |
    ((msg.rules & 0x01) << 1) |
    ((msg.sdfIdx & 0x07) << 2);
  view.setUint8(15, flags);
  view.setUint8(16, 0);
  return new Uint8Array(buf);
}

export function encodeSnapshot(seat: 0 | 1, msg: SnapshotMsg): Uint8Array {
  const rleLen = Math.min(msg.gridRle.byteLength, MAX_GRID_RLE_BYTES);
  const out = new Uint8Array(SNAPSHOT_HEADER_SIZE + rleLen);
  const view = new DataView(out.buffer);
  view.setUint8(0, MsgType.Snapshot);
  view.setUint8(1, MP_PROTOCOL_VERSION);
  view.setUint8(2, seat);
  view.setUint8(3, msg.flags & 0x07);
  view.setUint32(4, msg.tick >>> 0, false);
  view.setUint32(8, msg.score >>> 0, false);
  view.setUint16(12, Math.min(msg.lines, 10_000), false);
  view.setUint8(14, Math.min(msg.level, 255));
  view.setUint8(15, Math.min(msg.pendingGarbage, 255));
  view.setUint16(16, Math.min(msg.attacksSent, 65535), false);
  view.setUint16(18, Math.min(msg.pieces, 65535), false);
  view.setUint8(20, Math.min(msg.combo, 255));
  view.setUint8(21, rleLen);
  view.setUint16(22, 0, false);
  view.setBigUint64(24, msg.hash, false);
  if (rleLen > 0) {
    out.set(msg.gridRle.subarray(0, rleLen), SNAPSHOT_HEADER_SIZE);
  }
  return out;
}

export function encodePong(clientTimeMs: bigint): Uint8Array {
  const buf = new ArrayBuffer(PING_PONG_SIZE);
  const view = new DataView(buf);
  view.setUint8(0, MsgType.Pong);
  view.setUint8(1, MP_PROTOCOL_VERSION);
  view.setBigUint64(2, clientTimeMs, false);
  return new Uint8Array(buf);
}
