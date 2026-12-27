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

// Only omit a CRC if we can reconstruct the exact four bytes on download.
export function checksumMode(bytes: Uint8Array): number {
  const expected = new DataView(bytes.buffer, bytes.byteOffset, bytes.length).getUint32(12, true);
  if (expected === computeFrameCrc32(bytes)) return 0;
  if (expected === crc32(bytes.subarray(24))) return 1;
  throw new RangeError("Unknown TSAV checksum");
}

export function restoreChecksum(bytes: Uint8Array, payloadOnly: boolean) {
  const crc = payloadOnly ? crc32(bytes.subarray(24)) : computeFrameCrc32(bytes);
  new DataView(bytes.buffer, bytes.byteOffset, bytes.length).setUint32(12, crc, true);
}
