import { computeFrameCrc32, crc32, SaveKind } from "../sync/routes";
import { HttpError } from "../types";

export const TSAV_HEADER_SIZE = 24;
export const TSAV_VERSION = 1;
export const MAX_RANKED_REPLAY_BYTES = 256 * 1024; // 262,144 bytes
export const MAX_REPLAY_SPANS = 60_000;
export const MAX_REPLAY_TICKS = 72_000; // 20 min @ 60 Hz
export const ACTION_COUNT = 10; // Action::Left(0)..Action::Flip180(9)
export const ACTION_MASK_LIMIT = 1 << ACTION_COUNT; // 1024

export const GRID_WIDTH = 10;
export const GRID_VISIBLE_HEIGHT = 20;
export const GRID_BUFFER_ZONE = 2;
export const GRID_ACTUAL_HEIGHT = GRID_VISIBLE_HEIGHT + GRID_BUFFER_ZONE; // 22
export const GRID_CELL_COUNT = GRID_WIDTH * GRID_ACTUAL_HEIGHT; // 220

export const enum RankedGameMode {
  Marathon = 0,
  Sprint = 1,
  Ultra = 2,
  Daily = 4,
}

const enum ActionBit {
  Left = 1 << 0,
  Right = 1 << 1,
  Soft = 1 << 2,
  Clockwise = 1 << 3,
  Counter = 1 << 4,
  Drop = 1 << 5,
  Hold = 1 << 6,
  // Pause = 1 << 7,
  // Restart = 1 << 8,
  Flip180 = 1 << 9,
}

const FIXED_STEP = Math.fround(1 / 60);
const MS_PER_SEC_F32 = Math.fround(1000);
const CLEAR_ANIMATION_DURATION = Math.fround(0.3);
const LOCK_DELAY = Math.fround(0.5);
const MIN_LOCK_DELAY = Math.fround(0.3);
const LOCK_STEP_PER_LEVEL = Math.fround(0.02);
const FALL_BASE_MAX = Math.fround(0.9);
const MAX_LOCK_RESETS = 15;

// Shape offsets: [type 0..6][rot 0..3][block 0..3] -> (dx, dy) pairs flattened (length 448)
// prettier-ignore
const SHAPE_DATA = new Int8Array([
  // I (0)
  -1, 0,  0, 0,  1, 0,  2, 0,
   1,-1,  1, 0,  1, 1,  1, 2,
  -1, 1,  0, 1,  1, 1,  2, 1,
   0,-1,  0, 0,  0, 1,  0, 2,
  // O (1)
   0, 0,  1, 0,  0, 1,  1, 1,
   0, 0,  1, 0,  0, 1,  1, 1,
   0, 0,  1, 0,  0, 1,  1, 1,
   0, 0,  1, 0,  0, 1,  1, 1,
  // T (2)
  -1, 0,  0, 0,  1, 0,  0, 1,
   0,-1,  0, 0,  0, 1, -1, 0,
  -1, 0,  0, 0,  1, 0,  0,-1,
   0,-1,  0, 0,  0, 1,  1, 0,
  // S (3)
  -1, 0,  0, 0,  0,-1,  1,-1,
   0,-1,  0, 0,  1, 0,  1, 1,
  -1, 1,  0, 1,  0, 0,  1, 0,
  -1,-1, -1, 0,  0, 0,  0, 1,
  // Z (4)
  -1,-1,  0,-1,  0, 0,  1, 0,
   1,-1,  1, 0,  0, 0,  0, 1,
  -1, 0,  0, 0,  0, 1,  1, 1,
   0,-1,  0, 0, -1, 0, -1, 1,
  // J (5)
  -1,-1, -1, 0,  0, 0,  1, 0,
   0,-1,  1,-1,  0, 0,  0, 1,
  -1, 0,  0, 0,  1, 0,  1, 1,
   0,-1,  0, 0,  0, 1, -1, 1,
  // L (6)
  -1, 0,  0, 0,  1, 0,  1,-1,
   0,-1,  0, 0,  0, 1,  1, 1,
  -1, 1, -1, 0,  0, 0,  1, 0,
  -1,-1,  0,-1,  0, 0,  0, 1,
]);

// Topmost local y for rotation 0 of each tetromino type
const SHAPE_TOP_Y = new Int8Array([0, 0, 0, -1, -1, -1, -1]);

// Transition index lookup: [fromRot * 4 + toRot] -> 0..7 (R01..R03)
const TRANSITION_INDEX = new Int8Array([
  0, 0, 0, 7, // from 0 -> 0,1,2,3
  1, 0, 2, 0, // from 1 -> 0,1,2,3
  0, 3, 0, 4, // from 2 -> 0,1,2,3
  6, 0, 5, 0, // from 3 -> 0,1,2,3
]);

// JLSTZ SRS kicks: 8 transitions * 5 tests * 2 coords = 80
// prettier-ignore
const JLSTZ_KICKS = new Int8Array([
  0, 0, -1, 0, -1,-1,  0, 2, -1, 2, // R01
  0, 0,  1, 0,  1, 1,  0,-2,  1,-2, // R10
  0, 0,  1, 0,  1, 1,  0,-2,  1,-2, // R12
  0, 0, -1, 0, -1,-1,  0, 2, -1, 2, // R21
  0, 0,  1, 0,  1,-1,  0, 2,  1, 2, // R23
  0, 0, -1, 0, -1, 1,  0,-2, -1,-2, // R32
  0, 0, -1, 0, -1, 1,  0,-2, -1,-2, // R30
  0, 0,  1, 0,  1,-1,  0, 2,  1, 2, // R03
]);

// I SRS kicks: 8 transitions * 5 tests * 2 coords = 80
// prettier-ignore
const I_KICKS = new Int8Array([
  0, 0, -2, 0,  1, 0, -2, 1,  1,-2, // R01
  0, 0,  2, 0, -1, 0,  2,-1, -1, 2, // R10
  0, 0, -1, 0,  2, 0, -1,-2,  2, 1, // R12
  0, 0,  1, 0, -2, 0,  1, 2, -2,-1, // R21
  0, 0,  2, 0, -1, 0,  2,-1, -1, 2, // R23
  0, 0, -2, 0,  1, 0, -2, 1,  1,-2, // R32
  0, 0,  1, 0, -2, 0,  1, 2, -2,-1, // R30
  0, 0, -1, 0,  2, 0, -1,-2,  2, 1, // R03
]);

const O_KICKS = new Int8Array(10); // 5 * (0, 0)

// SRS+ / TETR.IO 180-degree wall kicks: 4 fromRot * 6 tests * 2 coords = 48
// prettier-ignore
const JLSTZ_180_KICKS = new Int8Array([
  0, 0,  0,-1,  1,-1, -1,-1,  1, 0, -1, 0, // 0 -> 2
  0, 0,  1, 0,  1,-2,  1,-1,  0,-2,  0,-1, // 1 -> 3
  0, 0,  0, 1, -1, 1,  1, 1, -1, 0,  1, 0, // 2 -> 0
  0, 0, -1, 0, -1,-2, -1,-1,  0,-2,  0,-1, // 3 -> 1
]);

// prettier-ignore
const I_180_KICKS = new Int8Array([
  0, 0,  0,-1, -1, 0,  1, 0, -2, 0,  2, 0, // 0 -> 2
  0, 0,  1, 0,  0,-1,  0, 1,  0,-2,  0, 2, // 1 -> 3
  0, 0,  0, 1,  1, 0, -1, 0,  2, 0, -2, 0, // 2 -> 0
  0, 0, -1, 0,  0, 1,  0,-1,  0, 2,  0,-2, // 3 -> 1
]);

const O_180_KICKS = new Int8Array(12); // 6 * (0, 0)

const NORMAL_LINE_POINTS = new Int32Array([0, 100, 300, 500, 800]);
const SPIN_LINE_POINTS = new Int32Array([400, 800, 1200, 1600]);
const MINI_LINE_POINTS = new Int32Array([100, 200, 400]);

const utf8FatalDecoder = new TextDecoder("utf-8", { fatal: true, ignoreBOM: false });

export function sanitizePlayerTag(raw: string): string {
  let clean = "";
  for (let i = 0; i < raw.length && clean.length < 20; i++) {
    const code = raw.charCodeAt(i);
    const isUpper = code >= 65 && code <= 90;
    const isLower = code >= 97 && code <= 122;
    const isDigit = code >= 48 && code <= 57;
    if (isUpper || isDigit || code === 95 || code === 45 || code === 46) {
      clean += raw[i]!;
    } else if (isLower) {
      clean += String.fromCharCode(code - 32);
    } else if (code === 32 && clean.length > 0 && clean[clean.length - 1] !== " ") {
      clean += " ";
    }
  }
  while (clean.endsWith(" ")) {
    clean = clean.slice(0, -1);
  }
  return clean.length === 0 ? "YOU" : clean;
}

/**
 * Bit-exact C++ std::mt19937 implementation.
 */
export class MT19937 {
  private readonly mt = new Uint32Array(624);
  private index = 624;

  constructor(seed: number) {
    this.seed(seed);
  }

  seed(seed: number): void {
    const mt = this.mt;
    mt[0] = seed >>> 0;
    for (let i = 1; i < 624; i++) {
      const prev = mt[i - 1]!;
      mt[i] = (Math.imul(1812433253, prev ^ (prev >>> 30)) + i) >>> 0;
    }
    this.index = 624;
  }

  private twist(): void {
    const mt = this.mt;
    for (let i = 0; i < 624; i++) {
      const y = ((mt[i]! & 0x80000000) | (mt[(i + 1) % 624]! & 0x7fffffff)) >>> 0;
      mt[i] = (mt[(i + 397) % 624]! ^ (y >>> 1) ^ ((y & 1) !== 0 ? 0x9908b0df : 0)) >>> 0;
    }
    this.index = 0;
  }

  nextU32(): number {
    if (this.index >= 624) {
      this.twist();
    }
    let y = this.mt[this.index++]!;
    y ^= y >>> 11;
    y ^= (y << 7) & 0x9d2c5680;
    y ^= (y << 15) & 0xefc60000;
    y ^= y >>> 18;
    return y >>> 0;
  }
}

/**
 * Bit-exact C++ PieceGenerator (7-bag with unbiased rejection-sampled Fisher-Yates).
 */
export class PieceGenerator {
  private readonly rng: MT19937;
  private readonly bag = new Uint8Array(16);
  private readonly scratch = new Uint8Array(7);
  private head = 0;
  private len = 0;

  constructor(seed: number) {
    this.rng = new MT19937(seed);
    this.fillBag();
  }

  getNext(): number {
    const next = this.bag[this.head]!;
    this.head = (this.head + 1) & 15;
    this.len--;
    if (this.len < 5) {
      this.fillBag();
    }
    return next;
  }

  private fillBag(): void {
    const p = this.scratch;
    p[0] = 0;
    p[1] = 1;
    p[2] = 2;
    p[3] = 3;
    p[4] = 4;
    p[5] = 5;
    p[6] = 6;

    for (let n = 7; n > 1; n--) {
      const threshold = ((0x100000000 - n) >>> 0) % n;
      let draw: number;
      do {
        draw = this.rng.nextU32();
      } while (draw < threshold);
      const idx = draw % n;
      const tmp = p[n - 1]!;
      p[n - 1] = p[idx]!;
      p[idx] = tmp;
    }

    for (let i = 0; i < 7; i++) {
      this.bag[(this.head + this.len + i) & 15] = p[i]!;
    }
    this.len += 7;
  }
}

class ReplaySimulator {
  readonly mode: number;
  readonly seed: number;
  readonly startLevel: number;
  readonly targetLines: number;
  readonly hasLineGoal: boolean;

  private readonly gen: PieceGenerator;
  private readonly grid = new Uint8Array(GRID_CELL_COUNT);

  // Active piece
  private pieceType = 0;
  private pieceRot = 0;
  private pieceX = 0;
  private pieceY = 0;
  private heldPiece = -1; // -1 = none

  // Game state
  gameOver = false;
  completed = false;
  private canSwap = true;
  private rotated = false;
  private difficult = false;
  score = 0;
  level: number;
  totalLinesCleared = 0;
  private comboCount = 0;
  pieces = 0;
  bestCombo = 0;
  spins = 0;
  perfects = 0;
  quads = 0;
  doubles = 0;
  triples = 0;
  tSpinMinis = 0;
  tSpinSingles = 0;
  tSpinDoubles = 0;
  tSpinTriples = 0;
  b2bs = 0;
  holds = 0;
  hardDrops = 0;
  flips180 = 0;

  private elapsed = 0; // double precision (C++ double m_elapsed)
  private fallTimer = 0;
  private lockTimer = 0;
  private lockResets = 0;
  private lastKickIndex = 0;
  private clearingLines = false;
  private queuedHold = false;
  private queuedRot = 0;
  private clearAnimationTimer = 0;

  // PlayerInput state
  private horizDir = 0;
  private horizRemaining = 0;
  private vertDir = 0;
  private vertRemaining = 0;
  private bufferedHold = false;
  private bufferedRot = 0;

  constructor(mode: number, seed: number, startLevel: number, targetLines: number) {
    this.mode = mode;
    this.seed = seed >>> 0;
    this.startLevel = startLevel;
    this.level = startLevel;
    this.targetLines = targetLines;
    this.hasLineGoal = mode === RankedGameMode.Sprint;
    this.gen = new PieceGenerator(this.seed);
    this.spawn(this.gen.getNext());
  }

  elapsedMs(): number {
    return Math.round(this.elapsed * 1000);
  }

  private fallInterval(): number {
    if (this.level <= 1) {
      return FALL_BASE_MAX;
    }
    if (this.level >= 20) {
      return 0;
    }
    const base = 0.8 - (this.level - 1) * 0.007;
    return Math.fround(Math.min(0.9, Math.pow(base, this.level - 1)));
  }

  private effectiveLockDelay(): number {
    if (this.level < 20) {
      return LOCK_DELAY;
    }
    return Math.max(
      MIN_LOCK_DELAY,
      Math.fround(LOCK_DELAY - Math.fround(Math.fround(this.level - 19) * LOCK_STEP_PER_LEVEL))
    );
  }

  private isCellEmpty(x: number, y: number): boolean {
    if (x < 0 || x >= GRID_WIDTH || y < 0 || y >= GRID_ACTUAL_HEIGHT) {
      return false;
    }
    return this.grid[y * GRID_WIDTH + x] === 0;
  }

  private fits(type: number, rot: number, px: number, py: number): boolean {
    const base = (type * 4 + (rot & 3)) * 8;
    return (
      this.isCellEmpty(px + SHAPE_DATA[base]!, py + SHAPE_DATA[base + 1]!) &&
      this.isCellEmpty(px + SHAPE_DATA[base + 2]!, py + SHAPE_DATA[base + 3]!) &&
      this.isCellEmpty(px + SHAPE_DATA[base + 4]!, py + SHAPE_DATA[base + 5]!) &&
      this.isCellEmpty(px + SHAPE_DATA[base + 6]!, py + SHAPE_DATA[base + 7]!)
    );
  }

  private grounded(): boolean {
    return !this.fits(this.pieceType, this.pieceRot, this.pieceX, this.pieceY + 1);
  }

  private fall(): boolean {
    if (this.grounded()) {
      return false;
    }
    this.pieceY++;
    this.rotated = false;
    return true;
  }

  private reposition(nx: number, ny: number, nrot: number, rotated: boolean, kickIndex: number): void {
    if (this.grounded() && this.lockResets < MAX_LOCK_RESETS) {
      this.lockTimer = 0;
      this.lockResets++;
    }
    this.pieceX = nx;
    this.pieceY = ny;
    this.pieceRot = nrot & 3;
    this.rotated = rotated;
    this.lastKickIndex = rotated ? kickIndex : 0;
    if (this.fallInterval() <= 0) {
      while (this.fall()) {
        // 20G instant drop
      }
    }
  }

  private spawn(type: number): void {
    const doHold = this.queuedHold;
    const initRot = this.queuedRot;
    this.queuedHold = false;
    this.queuedRot = 0;

    if (doHold && this.canSwap) {
      this.holds++;
      const outgoing = type;
      if (this.heldPiece >= 0) {
        type = this.heldPiece;
      } else {
        type = this.gen.getNext();
      }
      this.heldPiece = outgoing;
      this.canSwap = false;
    }

    const top = SHAPE_TOP_Y[type]!;
    this.pieceType = type;
    this.pieceRot = 0;
    this.pieceX = (GRID_WIDTH >> 1) - 1; // 4
    this.pieceY = GRID_BUFFER_ZONE - top;
    this.rotated = false;
    this.lastKickIndex = 0;
    this.lockTimer = 0;
    this.fallTimer = 0;
    this.lockResets = 0;

    if (initRot === 1 || initRot === 3) {
      const toRot = initRot === 1 ? 1 : 3;
      const kicks = type === 0 ? I_KICKS : type === 1 ? O_KICKS : JLSTZ_KICKS;
      const kBase = type === 1 ? 0 : TRANSITION_INDEX[toRot]! * 10;
      for (let k = 0; k < 5; k++) {
        const cx = this.pieceX + kicks[kBase + k * 2]!;
        const cy = this.pieceY + kicks[kBase + k * 2 + 1]!;
        if (this.fits(type, toRot, cx, cy)) {
          this.pieceX = cx;
          this.pieceY = cy;
          this.pieceRot = toRot;
          this.rotated = true;
          this.lastKickIndex = k;
          break;
        }
      }
    } else if (initRot === 2) {
      const kicks = type === 0 ? I_180_KICKS : type === 1 ? O_180_KICKS : JLSTZ_180_KICKS;
      for (let k = 0; k < 6; k++) {
        const cx = this.pieceX + kicks[k * 2]!;
        const cy = this.pieceY + kicks[k * 2 + 1]!;
        if (this.fits(type, 2, cx, cy)) {
          this.pieceX = cx;
          this.pieceY = cy;
          this.pieceRot = 2;
          this.rotated = true;
          this.lastKickIndex = k;
          break;
        }
      }
    }

    if (!this.fits(this.pieceType, this.pieceRot, this.pieceX, this.pieceY)) {
      this.gameOver = true;
      return;
    }

    if (this.fallInterval() <= 0) {
      while (this.fall()) {
        // 20G instant drop
      }
    }
  }

  private shift(dx: number): void {
    if (this.gameOver || this.clearingLines) {
      return;
    }
    const nx = this.pieceX + dx;
    if (this.fits(this.pieceType, this.pieceRot, nx, this.pieceY)) {
      this.reposition(nx, this.pieceY, this.pieceRot, false, 0);
    }
  }

  private rotate(clockwise: boolean): void {
    if (this.gameOver || this.clearingLines) {
      return;
    }
    const fromRot = this.pieceRot;
    const toRot = clockwise ? (fromRot + 1) & 3 : (fromRot + 3) & 3;
    const type = this.pieceType;
    const kicks = type === 0 ? I_KICKS : type === 1 ? O_KICKS : JLSTZ_KICKS;
    const kBase = type === 1 ? 0 : TRANSITION_INDEX[fromRot * 4 + toRot]! * 10;
    for (let k = 0; k < 5; k++) {
      const cx = this.pieceX + kicks[kBase + k * 2]!;
      const cy = this.pieceY + kicks[kBase + k * 2 + 1]!;
      if (this.fits(type, toRot, cx, cy)) {
        this.reposition(cx, cy, toRot, true, k);
        return;
      }
    }
  }

  private rotate180(): void {
    if (this.gameOver || this.clearingLines) {
      return;
    }
    const fromRot = this.pieceRot;
    const toRot = (fromRot + 2) & 3;
    const type = this.pieceType;
    const kicks = type === 0 ? I_180_KICKS : type === 1 ? O_180_KICKS : JLSTZ_180_KICKS;
    const kBase = type === 1 ? 0 : fromRot * 12;
    for (let k = 0; k < 6; k++) {
      const cx = this.pieceX + kicks[kBase + k * 2]!;
      const cy = this.pieceY + kicks[kBase + k * 2 + 1]!;
      if (this.fits(type, toRot, cx, cy)) {
        this.flips180++;
        this.reposition(cx, cy, toRot, true, k);
        return;
      }
    }
  }

  private holdPiece(): void {
    if (this.gameOver || this.clearingLines || !this.canSwap) {
      return;
    }
    this.holds++;
    const oldType = this.pieceType;
    this.spawn(this.heldPiece >= 0 ? this.heldPiece : this.gen.getNext());
    this.heldPiece = oldType;
    this.canSwap = false;
  }

  private moveDown(): void {
    if (!this.gameOver && !this.clearingLines && this.fall()) {
      this.score++;
    }
  }

  private sonicDrop(): void {
    if (this.gameOver || this.clearingLines) {
      return;
    }
    while (this.fall()) {
      this.score++;
    }
  }

  private drop(): void {
    if (this.gameOver || this.clearingLines) {
      return;
    }
    let gy = this.pieceY;
    while (this.fits(this.pieceType, this.pieceRot, this.pieceX, gy + 1)) {
      gy++;
    }
    const distance = gy - this.pieceY;
    if (distance > 0) {
      this.score += 2 * distance;
      this.rotated = false;
      this.pieceY = gy;
    }
    this.hardDrops++;
    this.lock();
  }

  private clearCompleteLines(): void {
    const grid = this.grid;
    let writeRow = GRID_ACTUAL_HEIGHT - 1;
    for (let readRow = GRID_ACTUAL_HEIGHT - 1; readRow >= 0; readRow--) {
      const rowStart = readRow * GRID_WIDTH;
      let complete = true;
      for (let x = 0; x < GRID_WIDTH; x++) {
        if (grid[rowStart + x] === 0) {
          complete = false;
          break;
        }
      }
      if (!complete) {
        if (writeRow !== readRow) {
          const dstStart = writeRow * GRID_WIDTH;
          for (let x = 0; x < GRID_WIDTH; x++) {
            grid[dstStart + x] = grid[rowStart + x]!;
          }
        }
        writeRow--;
      }
    }
    while (writeRow >= 0) {
      const dstStart = writeRow * GRID_WIDTH;
      for (let x = 0; x < GRID_WIDTH; x++) {
        grid[dstStart + x] = 0;
      }
      writeRow--;
    }
  }

  private lock(): void {
    this.pieces++;
    let tSpin = false;
    let tSpinMini = false;

    if (this.rotated && this.pieceType === 2) {
      const base = (2 * 4 + (this.pieceRot & 3)) * 8;
      const tipX = SHAPE_DATA[base + 6]!;
      const tipY = SHAPE_DATA[base + 7]!;
      const backX = -tipX;
      const backY = -tipY;
      let front = 0;
      let back = 0;
      if (tipY !== 0) {
        if (!this.isCellEmpty(this.pieceX - 1, this.pieceY + tipY)) front++;
        if (!this.isCellEmpty(this.pieceX + 1, this.pieceY + tipY)) front++;
        if (!this.isCellEmpty(this.pieceX - 1, this.pieceY + backY)) back++;
        if (!this.isCellEmpty(this.pieceX + 1, this.pieceY + backY)) back++;
      } else {
        if (!this.isCellEmpty(this.pieceX + tipX, this.pieceY - 1)) front++;
        if (!this.isCellEmpty(this.pieceX + tipX, this.pieceY + 1)) front++;
        if (!this.isCellEmpty(this.pieceX + backX, this.pieceY - 1)) back++;
        if (!this.isCellEmpty(this.pieceX + backX, this.pieceY + 1)) back++;
      }
      if (front + back >= 3) {
        if (front === 2 || this.lastKickIndex === 4) {
          tSpin = true;
        } else {
          tSpinMini = true;
        }
      }
    }

    let allInBuffer = true;
    const base = (this.pieceType * 4 + (this.pieceRot & 3)) * 8;
    const cellVal = 1 + this.pieceType;
    for (let i = 0; i < 4; i++) {
      const gx = this.pieceX + SHAPE_DATA[base + i * 2]!;
      const gy = this.pieceY + SHAPE_DATA[base + i * 2 + 1]!;
      if (gx >= 0 && gx < GRID_WIDTH && gy >= 0 && gy < GRID_ACTUAL_HEIGHT) {
        this.grid[gy * GRID_WIDTH + gx] = cellVal;
      }
      if (gy >= GRID_BUFFER_ZONE) {
        allInBuffer = false;
      }
    }

    if (allInBuffer) {
      this.gameOver = true;
      return;
    }

    let linesCleared = 0;
    let emptyAfterClear = true;
    for (let y = 0; y < GRID_ACTUAL_HEIGHT; y++) {
      const rowStart = y * GRID_WIDTH;
      let filled = 0;
      for (let x = 0; x < GRID_WIDTH; x++) {
        if (this.grid[rowStart + x] !== 0) {
          filled++;
        }
      }
      if (filled === GRID_WIDTH) {
        linesCleared++;
      } else if (filled > 0) {
        emptyAfterClear = false;
      }
    }

    const perfect = emptyAfterClear && linesCleared > 0;
    const n = linesCleared;
    let points = tSpin
      ? SPIN_LINE_POINTS[n < 3 ? n : 3]!
      : tSpinMini
      ? MINI_LINE_POINTS[n < 2 ? n : 2]!
      : NORMAL_LINE_POINTS[n < 4 ? n : 4]!;

    if (n > 0) {
      const difficult = n === 4 || tSpin || tSpinMini;
      const backToBack = difficult && this.difficult;
      this.difficult = difficult;
      if (backToBack) {
        points = (points * 3) >> 1;
        this.b2bs++;
      }
      this.comboCount++;
      if (this.comboCount > this.bestCombo) {
        this.bestCombo = this.comboCount;
      }
      const clampedCombo = Math.min(8, Math.max(0, this.comboCount - 1));
      const comboPercent = 100 + 25 * clampedCombo;
      points = Math.trunc((points * comboPercent) / 100);
      if (perfect) {
        points += 2000;
      }
    } else {
      this.comboCount = 0;
    }

    if (tSpin || tSpinMini) {
      this.spins++;
    }
    if (tSpinMini) {
      this.tSpinMinis++;
    }
    if (tSpin) {
      if (n === 1) this.tSpinSingles++;
      else if (n === 2) this.tSpinDoubles++;
      else if (n === 3) this.tSpinTriples++;
    }
    if (n === 2 && !tSpin && !tSpinMini) this.doubles++;
    if (n === 3 && !tSpin && !tSpinMini) this.triples++;
    if (perfect) this.perfects++;
    if (n === 4) this.quads++;

    this.score += points * this.level;
    this.totalLinesCleared += n;
    this.level = this.startLevel + Math.trunc(this.totalLinesCleared / 10);

    this.canSwap = true;
    if (this.hasLineGoal && this.totalLinesCleared >= this.targetLines) {
      this.clearCompleteLines();
      this.gameOver = true;
      this.completed = true;
    } else if (linesCleared > 0) {
      this.clearingLines = true;
      this.clearAnimationTimer = 0;
    } else {
      this.spawn(this.gen.getNext());
    }
  }

  private chargeHorizontalOnly(dir: number, lrPressed: boolean, delayMs: number): void {
    if (dir === 0) {
      this.horizDir = 0;
      return;
    }
    if (dir !== this.horizDir || lrPressed) {
      this.horizDir = dir;
      this.horizRemaining = Math.fround(delayMs);
      return;
    }
    this.horizRemaining = Math.max(
      0,
      Math.fround(this.horizRemaining - Math.fround(FIXED_STEP * MS_PER_SEC_F32))
    );
  }

  private horizontalSteps(dir: number, lrPressed: boolean, delayMs: number, rateMs: number): number {
    if (dir === 0) {
      this.horizDir = 0;
      return 0;
    }
    if (dir !== this.horizDir || lrPressed) {
      this.horizDir = dir;
      this.horizRemaining = Math.fround(delayMs);
      return delayMs <= 0 && rateMs <= 0 ? GRID_WIDTH : 1;
    }
    this.horizRemaining = Math.fround(
      this.horizRemaining - Math.fround(FIXED_STEP * MS_PER_SEC_F32)
    );
    if (this.horizRemaining > 0) {
      return 0;
    }
    if (rateMs <= 0) {
      this.horizRemaining = 0;
      return GRID_WIDTH;
    }
    let count = 0;
    const rateF = Math.fround(rateMs);
    while (this.horizRemaining <= 0 && count < GRID_ACTUAL_HEIGHT) {
      this.horizRemaining = Math.fround(this.horizRemaining + rateF);
      count++;
    }
    return count;
  }

  private verticalSteps(dir: number, pressed: boolean, rateMs: number): number {
    if (dir === 0) {
      this.vertDir = 0;
      return 0;
    }
    if (dir !== this.vertDir || pressed) {
      this.vertDir = dir;
      this.vertRemaining = 0;
      return 1;
    }
    this.vertRemaining = Math.fround(
      this.vertRemaining - Math.fround(FIXED_STEP * MS_PER_SEC_F32)
    );
    if (this.vertRemaining > 0) {
      return 0;
    }
    let count = 0;
    const rateF = Math.fround(rateMs);
    while (this.vertRemaining <= 0 && count < GRID_ACTUAL_HEIGHT) {
      this.vertRemaining = Math.fround(this.vertRemaining + rateF);
      count++;
    }
    return count;
  }

  private resetPlayerInput(): void {
    this.horizDir = 0;
    this.horizRemaining = 0;
    this.vertDir = 0;
    this.vertRemaining = 0;
    this.bufferedHold = false;
    this.bufferedRot = 0;
  }

  applyInput(pressed: number, held: number, delay: number, rate: number, sdf: number): void {
    const active = pressed | held;
    const dir = ((active & ActionBit.Right) !== 0 ? 1 : 0) - ((active & ActionBit.Left) !== 0 ? 1 : 0);
    const lrPressed = ((pressed & (ActionBit.Left | ActionBit.Right)) !== 0);

    if (this.gameOver) {
      this.resetPlayerInput();
      return;
    }

    if (this.clearingLines) {
      this.chargeHorizontalOnly(dir, lrPressed, delay);
      this.vertDir = 0;
      this.vertRemaining = 0;
      if ((pressed & ActionBit.Hold) !== 0) {
        this.bufferedHold = true;
      }
      if ((pressed & ActionBit.Flip180) !== 0) {
        this.bufferedRot = 2;
      } else if ((pressed & ActionBit.Clockwise) !== 0) {
        this.bufferedRot = 1;
      } else if ((pressed & ActionBit.Counter) !== 0) {
        this.bufferedRot = 3;
      }
      this.queuedHold = this.bufferedHold;
      this.queuedRot = this.bufferedRot & 3;
      return;
    }

    this.bufferedHold = false;
    this.bufferedRot = 0;

    if ((pressed & ActionBit.Hold) !== 0) {
      this.holdPiece();
      return;
    }

    if ((pressed & ActionBit.Flip180) !== 0) {
      this.rotate180();
    } else {
      if ((pressed & ActionBit.Clockwise) !== 0) {
        this.rotate(true);
      }
      if ((pressed & ActionBit.Counter) !== 0) {
        this.rotate(false);
      }
    }

    const moves = this.horizontalSteps(dir, lrPressed, delay, rate);
    if (moves > 0) {
      const dx = dir > 0 ? 1 : -1;
      for (let i = 0; i < moves; i++) {
        this.shift(dx);
      }
    }

    if ((pressed & ActionBit.Drop) !== 0) {
      this.drop();
      return;
    }

    const fallSec = this.fallInterval();
    if (sdf <= 0 || fallSec <= 0) {
      if ((active & ActionBit.Soft) !== 0) {
        this.sonicDrop();
      }
      this.vertDir = 0;
      this.vertRemaining = 0;
    } else {
      const baseSec = fallSec > 0 ? fallSec : Math.fround(1.0);
      const rawSoftRate = Math.fround(Math.fround(baseSec * MS_PER_SEC_F32) / Math.fround(sdf));
      const softRateMs = Math.min(200, Math.max(1, Math.round(rawSoftRate)));
      const softActive = (active & ActionBit.Soft) !== 0 ? 1 : 0;
      const softPressed = (pressed & ActionBit.Soft) !== 0;
      const down = this.verticalSteps(softActive, softPressed, softRateMs);
      for (let i = 0; i < down; i++) {
        this.moveDown();
      }
    }
  }

  updateTick(): void {
    if (this.gameOver) {
      return;
    }
    this.elapsed += FIXED_STEP;
    if (this.mode === RankedGameMode.Ultra && this.elapsed >= 120) {
      this.elapsed = 120;
      this.gameOver = true;
      this.completed = true;
      return;
    }
    if (this.clearingLines) {
      this.clearAnimationTimer = Math.fround(this.clearAnimationTimer + FIXED_STEP);
      if (this.clearAnimationTimer >= CLEAR_ANIMATION_DURATION) {
        this.clearCompleteLines();
        this.clearingLines = false;
        this.clearAnimationTimer = 0;
        this.spawn(this.gen.getNext());
      }
      return;
    }

    const lockLimit = this.effectiveLockDelay();
    const interval = this.fallInterval();
    if (interval <= 0) {
      while (this.fall()) {
        // 20G instant fall
      }
      if (this.grounded()) {
        this.lockTimer = Math.fround(this.lockTimer + FIXED_STEP);
        if (this.lockTimer >= lockLimit) {
          this.lock();
        }
      }
      return;
    }

    let dt = FIXED_STEP;
    while (dt > 0) {
      if (this.grounded()) {
        this.lockTimer = Math.fround(this.lockTimer + dt);
        if (this.lockTimer >= lockLimit) {
          this.lock();
        }
        break;
      }
      const remaining = Math.fround(interval - this.fallTimer);
      if (dt < remaining) {
        this.fallTimer = Math.fround(this.fallTimer + dt);
        break;
      }
      dt = Math.fround(dt - remaining);
      this.fallTimer = 0;
      this.fall();
    }
  }
}

export interface VerifiedReplayResult {
  mode: RankedGameMode;
  subKey: number;
  seed: number;
  startLevel: number;
  targetLines: number;
  score: number;
  lines: number;
  level: number;
  durationMs: number;
  playerName: string;
  totalTicks: number;
  spanCount: number;
  sizeBytes: number;
  pieces: number;
  quads: number;
  spins: number;
  perfects: number;
  flips180: number;
}

export function verifyReplay(input: ArrayBuffer | Uint8Array): VerifiedReplayResult {
  const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
  const totalBytes = bytes.byteLength;

  if (totalBytes > MAX_RANKED_REPLAY_BYTES) {
    throw new HttpError(
      413,
      "payload_too_large",
      `Replay exceeds maximum ranked size (${MAX_RANKED_REPLAY_BYTES} bytes)`
    );
  }
  if (totalBytes < TSAV_HEADER_SIZE) {
    throw new HttpError(400, "invalid_tsav", "Replay TSAV file is truncated (< 24 bytes)");
  }
  if (
    bytes[0] !== 0x54 ||
    bytes[1] !== 0x53 ||
    bytes[2] !== 0x41 ||
    bytes[3] !== 0x56
  ) {
    throw new HttpError(400, "invalid_tsav", "Invalid TSAV magic header");
  }

  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const kind = view.getUint16(4, true);
  const version = view.getUint16(6, true);
  const payloadSize = view.getUint32(8, true);
  const expectedCrc = view.getUint32(12, true);

  if (kind !== SaveKind.Replay) {
    throw new HttpError(400, "invalid_tsav", `Expected TSAV SaveKind.Replay (4), got ${kind}`);
  }
  if (version !== TSAV_VERSION) {
    throw new HttpError(400, "invalid_tsav", `Unsupported TSAV version ${version}`);
  }
  if (payloadSize !== totalBytes - TSAV_HEADER_SIZE) {
    throw new HttpError(400, "invalid_tsav", "TSAV payloadSize does not match byte length");
  }

  const frameCrc = computeFrameCrc32(bytes);
  const payloadCrc = crc32(bytes.subarray(TSAV_HEADER_SIZE));
  if (expectedCrc !== frameCrc && expectedCrc !== payloadCrc) {
    throw new HttpError(400, "invalid_tsav", "TSAV CRC32 checksum mismatch");
  }

  // Parse ReplayData header from payload (starts at offset 24)
  // Minimum fixed fields before name bytes:
  // mode(1) + seed(4) + startLevel(1) + targetLines(2) + delay(2) + rate(2) + sdf(2)
  // + finalScore(4) + finalLines(4) + elapsedMs(4) + nameLen(2) + spanCount(4) = 32 bytes
  let off = TSAV_HEADER_SIZE;
  if (off + 28 > totalBytes) {
    throw new HttpError(400, "invalid_replay", "Truncated replay payload header");
  }

  const mode = bytes[off]!;
  off += 1;
  const seed = view.getUint32(off, true);
  off += 4;
  const startLevel = bytes[off]!;
  off += 1;
  const targetLines = view.getUint16(off, true);
  off += 2;
  const delay = view.getUint16(off, true);
  off += 2;
  const rate = view.getUint16(off, true);
  off += 2;
  const sdf = view.getUint16(off, true);
  off += 2;
  const finalScore = view.getInt32(off, true);
  off += 4;
  const finalLines = view.getInt32(off, true);
  off += 4;
  const elapsedMs = view.getInt32(off, true);
  off += 4;

  const nameLen = view.getUint16(off, true);
  off += 2;
  if (nameLen > 32 || off + nameLen + 4 > totalBytes) {
    throw new HttpError(400, "invalid_replay", "Invalid or truncated replay playerName");
  }

  let rawName: string;
  try {
    rawName = utf8FatalDecoder.decode(bytes.subarray(off, off + nameLen));
  } catch {
    throw new HttpError(400, "invalid_replay", "Replay playerName is not valid UTF-8");
  }
  off += nameLen;
  const playerName = sanitizePlayerTag(rawName);

  const spanCount = view.getUint32(off, true);
  off += 4;

  // Mode & parameter bounds
  if (
    mode !== RankedGameMode.Marathon &&
    mode !== RankedGameMode.Sprint &&
    mode !== RankedGameMode.Ultra &&
    mode !== RankedGameMode.Daily
  ) {
    throw new HttpError(400, "unranked_mode", `Mode ${mode} is not eligible for ranked leaderboards`);
  }

  if (startLevel < 1 || startLevel > 20) {
    throw new HttpError(400, "invalid_replay", `startLevel ${startLevel} out of bounds [1..20]`);
  }
  if ((mode === RankedGameMode.Sprint || mode === RankedGameMode.Daily) && startLevel !== 1) {
    throw new HttpError(400, "invalid_replay", "Sprint and Daily replays must use startLevel=1");
  }

  if (mode === RankedGameMode.Sprint) {
    if (targetLines !== 20 && targetLines !== 40 && targetLines !== 100) {
      throw new HttpError(400, "invalid_replay", `Sprint targetLines must be 20, 40, or 100 (got ${targetLines})`);
    }
  } else if (targetLines < 1 || targetLines > 1000) {
    throw new HttpError(400, "invalid_replay", `targetLines ${targetLines} out of bounds [1..1000]`);
  }

  if (delay > 400 || rate > 150 || sdf > 40) {
    throw new HttpError(400, "invalid_replay", "Replay DAS/ARR/SDF settings out of bounds");
  }
  if (finalScore < 0 || finalLines < 0 || elapsedMs < 0) {
    throw new HttpError(400, "invalid_replay", "Negative claimed replay summary values");
  }
  if (spanCount === 0 || spanCount > MAX_REPLAY_SPANS) {
    throw new HttpError(400, "invalid_replay", `spanCount ${spanCount} out of bounds [1..${MAX_REPLAY_SPANS}]`);
  }

  // Pass 1: Zero-allocation span structural validation & total tick count
  const spansStartOffset = off;
  let totalTicks = 0;
  for (let i = 0; i < spanCount; i++) {
    let spanTicks = 0;
    let shift = 0;
    let done = false;
    while (shift < 35) {
      if (off >= totalBytes) {
        throw new HttpError(400, "invalid_replay", "Truncated replay span varu32");
      }
      const b = bytes[off++]!;
      if (shift === 28 && b > 0x0f) {
        throw new HttpError(400, "invalid_replay", "Invalid replay span varu32 overflow");
      }
      spanTicks = (spanTicks | ((b & 0x7f) << shift)) >>> 0;
      if ((b & 0x80) === 0) {
        done = true;
        break;
      }
      shift += 7;
    }
    if (!done || off + 4 > totalBytes) {
      throw new HttpError(400, "invalid_replay", "Truncated replay span input masks");
    }
    if (spanTicks === 0 || spanTicks > 3_600_000) {
      throw new HttpError(400, "invalid_replay", `Invalid span tick count ${spanTicks}`);
    }
    totalTicks += spanTicks;
    if (totalTicks > MAX_REPLAY_TICKS) {
      throw new HttpError(
        400,
        "invalid_replay",
        `Total replay ticks exceed ranked limit (${MAX_REPLAY_TICKS})`
      );
    }

    const pressed = bytes[off]! | (bytes[off + 1]! << 8);
    const held = bytes[off + 2]! | (bytes[off + 3]! << 8);
    off += 4;

    if (pressed >= ACTION_MASK_LIMIT || held >= ACTION_MASK_LIMIT) {
      throw new HttpError(400, "invalid_replay", "Invalid action bitmask (>= 1024)");
    }
  }

  if (off !== totalBytes) {
    throw new HttpError(400, "invalid_replay", "Trailing bytes after replay spans");
  }

  // Pass 2: Deterministic simulation (zero per-tick allocations)
  const sim = new ReplaySimulator(mode, seed, startLevel, targetLines);
  let simOff = spansStartOffset;
  let ticksExecuted = 0;

  for (let i = 0; i < spanCount; i++) {
    let spanTicks = 0;
    let shift = 0;
    while (true) {
      const b = bytes[simOff++]!;
      spanTicks = (spanTicks | ((b & 0x7f) << shift)) >>> 0;
      if ((b & 0x80) === 0) {
        break;
      }
      shift += 7;
    }
    const pressed = bytes[simOff]! | (bytes[simOff + 1]! << 8);
    const held = bytes[simOff + 2]! | (bytes[simOff + 3]! << 8);
    simOff += 4;

    for (let t = 0; t < spanTicks; t++) {
      sim.applyInput(pressed, held, delay, rate, sdf);
      sim.updateTick();
      ticksExecuted++;
      if (sim.gameOver) {
        break;
      }
    }
    if (sim.gameOver) {
      break;
    }
  }

  if (ticksExecuted !== totalTicks) {
    throw new HttpError(
      400,
      "replay_verification_failed",
      `Unconsumed ticks remain after game over (${ticksExecuted} !== ${totalTicks})`
    );
  }
  if (!sim.gameOver) {
    throw new HttpError(
      400,
      "replay_verification_failed",
      "Replay did not reach game over"
    );
  }
  if (mode === RankedGameMode.Sprint) {
    if (!sim.completed || sim.totalLinesCleared < targetLines) {
      throw new HttpError(
        400,
        "replay_verification_failed",
        "Sprint replay did not complete line goal"
      );
    }
  } else if (sim.score <= 0) {
    throw new HttpError(
      400,
      "replay_verification_failed",
      "Score mode replay must achieve score > 0"
    );
  }

  const verifiedDurationMs = sim.elapsedMs();
  if (
    sim.score !== finalScore ||
    sim.totalLinesCleared !== finalLines ||
    verifiedDurationMs !== elapsedMs
  ) {
    throw new HttpError(
      400,
      "replay_verification_failed",
      `Replay summary mismatch: verified(score=${sim.score}, lines=${sim.totalLinesCleared}, ms=${verifiedDurationMs}) !== claimed(score=${finalScore}, lines=${finalLines}, ms=${elapsedMs})`
    );
  }

  return {
    mode,
    subKey: mode === RankedGameMode.Sprint ? targetLines : 0,
    seed: sim.seed,
    startLevel: sim.startLevel,
    targetLines: sim.targetLines,
    score: sim.score,
    lines: sim.totalLinesCleared,
    level: sim.level,
    durationMs: verifiedDurationMs,
    playerName,
    totalTicks,
    spanCount,
    sizeBytes: totalBytes,
    pieces: sim.pieces,
    quads: sim.quads,
    spins: sim.spins,
    perfects: sim.perfects,
    flips180: sim.flips180,
  };
}
