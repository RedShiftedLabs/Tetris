import { checksumMode, restoreChecksum } from "./tsavCrc";

// Both formats preserve the exact TSAV v1 byte stream (see Replay.cpp).
// The storage layer restores the first 12 bytes from kind and manifest size.
const PREFIX = 12;
const NAME_LENGTH = 50;
const FIXED_HEADER = 56; // Includes the name length and span count, excludes name bytes.
// Bound extra upload work. Large or high-entropy inputs keep the generic codec.
const MAX_SPANS = 16_384;
const MAX_PACKED_BYTES = 24 * 1024;
const BYTE = 0x1000000;
const FULL = 0x100000000;

// Small adaptive frequency tables. Encoder and decoder start with the same
// prior, learn from this file only, and rescale before any interval can be empty.
class Model {
  readonly counts: Uint16Array;
  // A second level limits lookup to at most 15 groups and 15 symbols, even
  // when the input has mostly large mask values or multi-byte durations.
  readonly groups: Uint16Array;
  total: number;

  constructor(symbols: number, private readonly step = 32) {
    this.counts = new Uint16Array(symbols).fill(1);
    this.groups = new Uint16Array(Math.ceil(symbols / 16)).fill(16);
    if (symbols % 16) this.groups[this.groups.length - 1] = symbols % 16;
    this.total = symbols;
  }

  add(symbol: number, amount: number) {
    this.counts[symbol] = this.counts[symbol]! + amount;
    const group = symbol >>> 4;
    this.groups[group] = this.groups[group]! + amount;
    this.total += amount;
  }

  observe(symbol: number) {
    this.add(symbol, this.step);
    if (this.total < 32768) return;
    this.total = 0;
    this.groups.fill(0);
    for (let i = 0; i < this.counts.length; i++) {
      const count = (this.counts[i]! + 1) >>> 1;
      this.counts[i] = count;
      this.groups[i >>> 4] = this.groups[i >>> 4]! + count;
      this.total += count;
    }
  }
}

// Bytewise arithmetic coding over [low, high). Keep the interval at least
// 2^16 wide and products below 2^48 so all operations are exact JS integers.
class RangeCoder {
  private low = 0;
  private high = FULL;
  private code = 0;

  constructor(private bytes: Uint8Array, private pos: number, private decoding: boolean) {
    if (decoding) for (let i = 0; i < 4; i++) this.transfer();
  }

  private transfer() {
    if (this.pos >= this.bytes.length) throw new RangeError("Replay stream exhausted");
    if (this.decoding) {
      this.code = (this.code % BYTE) * 256 + this.bytes[this.pos]!;
    } else {
      this.bytes[this.pos] = this.low >>> 24;
    }
    this.pos++;
  }

  symbol(model: Model, value: number): number {
    const width = this.high - this.low;
    const { counts, groups, total } = model;
    let before = 0;
    if (this.decoding) {
      const target = Math.floor(((this.code - this.low + 1) * total - 1) / width);
      if (target < 0 || target >= total) throw new RangeError("Invalid replay interval");
      let group = 0;
      while (before + groups[group]! <= target) before += groups[group++]!;
      value = group * 16;
      while (before + counts[value]! <= target) before += counts[value++]!;
    } else {
      for (let i = 0; i < (value >>> 4); i++) before += groups[i]!;
      for (let i = value & ~15; i < value; i++) before += counts[i]!;
    }
    this.high = this.low + Math.floor(width * (before + counts[value]!) / total);
    this.low += Math.floor(width * before / total);
    model.observe(value);

    for (;;) {
      const leading = this.low >>> 24;
      if (leading !== ((this.high - 1) >>> 24)) {
        if (this.high - this.low >= 65536) break;
        // A narrow interval straddles one byte boundary. Both sides can
        // deterministically keep the larger half and emit its leading byte.
        const boundary = (leading + 1) * BYTE;
        if (boundary - this.low >= this.high - boundary) this.high = boundary;
        else this.low = boundary;
      }
      this.transfer();
      this.low = (this.low % BYTE) * 256;
      this.high = ((this.high - 1) % BYTE + 1) * 256;
    }
    return value;
  }

  finish(): number {
    if (this.decoding) {
      if (this.pos !== this.bytes.length || this.code !== this.low) {
        throw new RangeError("Invalid replay terminator");
      }
    } else {
      for (let i = 0; i < 4; i++) {
        this.transfer();
        this.low = (this.low % BYTE) * 256;
      }
    }
    return this.pos;
  }
}

function tables(count: number, symbols: number, step = 32) {
  return Array.from({ length: count }, () => new Model(symbols, step));
}

// r2 starts with six independent timestamp bytes. The rest of a replay is
// identical across a local best and a ranked submission saved milliseconds apart.
// Flags: 6 bits of name length, payload-only CRC, and explicit game settings.
const DEFAULT_SETTINGS = [1, 40, 0, 150, 0, 50, 0, 20, 0];
const R2_HEADER = 22;

function compactHeader(tsav: Uint8Array, packed: Uint8Array, decode: boolean): number {
  const view = new DataView(tsav.buffer, tsav.byteOffset, tsav.byteLength);
  const name = decode ? packed[6]! & 63 : view.getUint16(NAME_LENGTH, true);
  const explicit = decode ? !!(packed[6]! & 128) :
    DEFAULT_SETTINGS.some((v, i) => tsav[29 + i] !== v);
  const header = R2_HEADER + (explicit ? DEFAULT_SETTINGS.length : 0) + name;
  if (name > 32 || tsav.length < FIXED_HEADER + name || packed.length < header + 4) {
    throw new RangeError("Invalid compact replay header");
  }
  if (!decode) {
    // Wider values are valid for the older representation. Never truncate.
    if (tsav[22] || tsav[23] || tsav[41] || tsav[44] || tsav[45] || tsav[49] ||
        tsav[54 + name] || tsav[55 + name]) throw new RangeError("Wide replay field");
    packed[6] = name | (checksumMode(tsav) << 6) | (explicit ? 128 : 0);
  } else {
    tsav.fill(0, PREFIX, FIXED_HEADER + name);
    view.setUint16(NAME_LENGTH, name, true);
    if (!explicit) tsav.set(DEFAULT_SETTINGS, 29);
  }
  let pos = 0;
  function transfer(offset: number, size: number) {
    if (decode) tsav.set(packed.subarray(pos, pos + size), offset);
    else packed.set(tsav.subarray(offset, offset + size), pos);
    pos += size;
  }
  transfer(16, 6); // savedUnixMs
  pos++; // flags
  transfer(24, 5); // mode, seed
  if (explicit) transfer(29, DEFAULT_SETTINGS.length);
  transfer(38, 3); // score
  transfer(42, 2); // lines
  transfer(46, 3); // elapsedMs
  transfer(52, name + 2); // name + low two bytes of span count
  return pos;
}

// At 60 Hz a press is usually one tick. Other holds tend to last around
// five ticks, with a longer tail for sideways movement. Pauses vary more.
// These integer starting weights belong to the r2 format. Every byte remains
// possible, and actual observations quickly outweigh the starting counts.
function timingModels() {
  const models = tables(4, 256, 64);
  models[0]!.add(1, 1024);
  for (let ticks = 1; ticks <= 48; ticks++) {
    const tap = 20 * Math.max(0, 7 - Math.abs(ticks - 5)) ** 2;
    models[1]!.add(ticks, tap + (ticks > 6 && ticks < 23 ? 30 : 0));
    models[2]!.add(ticks, tap);
    models[3]!.add(ticks, 10 * Math.max(0, 16 - Math.abs(ticks - 10)) + 2 * (48 - ticks));
  }
  return models;
}

function pressModels() {
  const models = tables(5, 256, 128);
  for (const model of models) {
    for (let action = 1; action <= 128; action *= 2) model.add(action, 32);
  }
  return models;
}

// One shared traversal keeps the adaptive models in lockstep. The encoder
// reads the controls after the tick varint first so they predict its duration.
function transcode(tsav: Uint8Array, packed: Uint8Array, decode: boolean, v2: boolean): number {
  let header: number;
  if (v2) {
    header = compactHeader(tsav, packed, decode);
  } else {
    const source = decode ? packed : tsav;
    const headerView = new DataView(source.buffer, source.byteOffset, source.byteLength);
    const nameBytes = headerView.getUint16(NAME_LENGTH - (decode ? PREFIX : 0), true);
    header = FIXED_HEADER + nameBytes - PREFIX;
    if (nameBytes > 32 || header + PREFIX > tsav.length || header + 4 > packed.length) {
      throw new RangeError("Invalid replay header");
    }
    if (decode) tsav.set(packed.subarray(0, header), PREFIX);
    else packed.set(tsav.subarray(PREFIX, PREFIX + header));
  }
  const view = new DataView(tsav.buffer, tsav.byteOffset, tsav.byteLength);
  let pos = FIXED_HEADER + view.getUint16(NAME_LENGTH, true);
  const count = view.getUint32(pos - 4, true);
  if (!count || count > MAX_SPANS || count * 5 > tsav.length - pos) {
    throw new RangeError("Invalid replay span count");
  }

  const coder = new RangeCoder(packed, header, decode);
  const presses = v2 ? pressModels() : tables(4, 256);
  const highPress = new Model(4);
  const holds = tables(5, 3);
  const otherHold = new Model(256);
  const highHold = new Model(4);
  const durations = v2 ? timingModels() : tables(4, 256);
  const continuation = new Model(256);
  let context = 0;
  let lastPress = 0;
  let previousHeld = 0;
  for (let i = 0; i < count; i++) {
    let pressed = 0;
    let held = 0;
    if (!decode) {
      let end = pos;
      while (end < tsav.length && (tsav[end]! & 128)) {
        if (++end - pos >= 5) throw new RangeError("Invalid duration");
      }
      if (end + 5 > tsav.length) throw new RangeError("Truncated replay span");
      pressed = view.getUint16(end + 1, true);
      held = view.getUint16(end + 3, true);
      if (pressed >= 1024 || held >= 1024) throw new RangeError("Unknown replay action");
    }

    // r2 distinguishes pauses following sideways movement from pauses
    // after rotation or a hard drop. Held-button prediction stays unchanged.
    const pressContext = v2 && !context && (lastPress === 1 || lastPress === 2) ? 4 : context;
    pressed = coder.symbol(presses[pressContext]!, pressed & 255)
      | (coder.symbol(highPress, pressed >>> 8) << 8);
    // Most spans either release all controls or keep the just-pressed buttons.
    // Preserve simultaneous, overlapping and nonstandard holds explicitly.
    const prediction = pressed || previousHeld;
    const tag = coder.symbol(holds[pressed ? 0 : 1 + context]!,
      held === 0 ? 0 : held === prediction ? 1 : 2);
    held = tag === 0 ? 0 : tag === 1 ? prediction :
      coder.symbol(otherHold, held & 255) | (coder.symbol(highHold, held >>> 8) << 8);

    // Learn separate timing distributions for taps, lateral holds, other
    // holds and pauses. Preserve each original varint byte, even long waits.
    const timing = pressed ? 0 : held === 1 || held === 2 ? 1 : held ? 2 : 3;
    for (let n = 0; ; n++) {
      if (n >= 5 || pos + 4 >= tsav.length) throw new RangeError("Invalid duration");
      const b = coder.symbol(n === 0 ? durations[timing]! : continuation, tsav[pos]!);
      if (decode) tsav[pos] = b;
      pos++;
      if (!(b & 128)) break;
    }
    if (decode) {
      view.setUint16(pos, pressed, true);
      view.setUint16(pos + 2, held, true);
    }
    pos += 4;
    previousHeld = held;
    if (pressed) lastPress = pressed;
    // Split idle periods after a hard drop (bit 5) from ordinary pauses.
    context = pressed ? 2 : held ? 3 : lastPress === 32 ? 1 : 0;
  }
  if (pos !== tsav.length) throw new RangeError("Unexpected replay length");
  const length = coder.finish();
  if (v2 && decode) restoreChecksum(tsav, !!(packed[6]! & 64));
  return length;
}

export function packReplay(tsav: Uint8Array, limit: number, version: 1 | 2 = 1): Uint8Array | null {
  if (tsav.length < FIXED_HEADER || tsav.length > FIXED_HEADER + 32 + MAX_SPANS * 9) return null;
  if (limit <= (version === 2 ? R2_HEADER : FIXED_HEADER - PREFIX) + 4) return null;
  const packed = new Uint8Array(Math.min(limit - 1, MAX_PACKED_BYTES));
  try {
    return packed.subarray(0, transcode(tsav, packed, false, version === 2));
  } catch (error) {
    // The generic sync endpoint accepts opaque payloads. Unknown layouts or
    // encoded streams that exceed the current best size keep the old codec.
    if (error instanceof RangeError) return null;
    throw error;
  }
}

export function unpackReplay(packed: Uint8Array, tsav: Uint8Array, version: 1 | 2 = 1): void {
  if (packed.length > MAX_PACKED_BYTES) throw new RangeError("Oversized replay stream");
  transcode(tsav, packed, true, version === 2);
}
