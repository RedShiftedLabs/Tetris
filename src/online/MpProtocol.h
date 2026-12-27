#pragma once

#include "Race.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

namespace Online::Mp {

constexpr uint8_t kProtocolVersion = 1;
constexpr size_t kMaxBinaryBytes = 512;
constexpr size_t kMaxTextBytes = 4096;
constexpr uint16_t kMaxActionMask = static_cast<uint16_t>((1u << ActionCount) - 1u);
constexpr uint8_t kMaxSdfIndex = static_cast<uint8_t>(SdfWireOrder.size() - 1u);
constexpr uint16_t kMaxDelayMs = 400;
constexpr uint16_t kMaxRateMs = 150;
constexpr size_t kMaxGridRleBytes = 200;

enum class MsgType : uint8_t {
  InputFrame = 0x01,  // C -> S (16 bytes)
  PeerInput = 0x02,   // S -> C (17 bytes)
  StateHash = 0x03,   // C -> S (14 bytes)
  Snapshot = 0x04,    // C <-> S (32 + rleLen bytes)
  ResultClaim = 0x05, // C -> S (38 bytes)
  Ping = 0x06,        // C -> S (10 bytes)
  Pong = 0x07,        // S -> C (10 bytes)
};

constexpr size_t kInputFrameSize = 16;
constexpr size_t kPeerInputSize = 17;
constexpr size_t kStateHashSize = 14;
constexpr size_t kSnapshotHeaderSize = 32;
constexpr size_t kResultClaimSize = 38;
constexpr size_t kPingPongSize = 10;

struct InputFrameMsg {
  uint32_t tick = 0;
  RaceFrame frame{};
};

struct PeerInputMsg {
  uint8_t seat = 0;
  uint32_t tick = 0;
  RaceFrame frame{};
};

struct StateHashMsg {
  uint32_t tick = 0;
  uint64_t hash = 0;
};

struct SnapshotMsg {
  uint8_t seat = 0;
  uint8_t flags = 0; // bit0: b2b, bit1: finished, bit2: gameOver
  uint32_t tick = 0;
  uint32_t score = 0;
  uint16_t lines = 0;
  uint8_t level = 1;
  uint8_t pendingGarbage = 0;
  uint16_t attacksSent = 0;
  uint16_t pieces = 0;
  uint8_t combo = 0;
  uint64_t hash = 0;
  std::vector<uint8_t> gridRle;
};

struct ResultClaimMsg {
  uint8_t winnerSeat = 2; // 0/1 seat, 2 draw
  uint32_t tick = 0;
  uint32_t score0 = 0;
  uint32_t score1 = 0;
  uint16_t lines0 = 0;
  uint16_t lines1 = 0;
  uint16_t attacks0 = 0;
  uint16_t attacks1 = 0;
  uint32_t durationMs = 0;
  uint64_t finalHash = 0;
};

struct PingPongMsg {
  MsgType type = MsgType::Ping;
  uint64_t clientTimeMs = 0;
};

inline void PutBE16(uint8_t *p, uint16_t v) noexcept {
  p[0] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  p[1] = static_cast<uint8_t>(v & 0xFFu);
}
inline void PutBE32(uint8_t *p, uint32_t v) noexcept {
  p[0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  p[2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  p[3] = static_cast<uint8_t>(v & 0xFFu);
}
inline void PutBE64(uint8_t *p, uint64_t v) noexcept {
  PutBE32(p, static_cast<uint32_t>((v >> 32) & 0xFFFFFFFFu));
  PutBE32(p + 4, static_cast<uint32_t>(v & 0xFFFFFFFFu));
}

inline uint16_t GetBE16(const uint8_t *p) noexcept {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) |
                               static_cast<uint16_t>(p[1]));
}
inline uint32_t GetBE32(const uint8_t *p) noexcept {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) |
         static_cast<uint32_t>(p[3]);
}
inline uint64_t GetBE64(const uint8_t *p) noexcept {
  return (static_cast<uint64_t>(GetBE32(p)) << 32) |
         static_cast<uint64_t>(GetBE32(p + 4));
}

inline uint8_t SdfToWireIndex(int sdf) noexcept {
  for (size_t i = 0; i < SdfWireOrder.size(); ++i) {
    if (SdfWireOrder[i] == sdf) {
      return static_cast<uint8_t>(i);
    }
  }
  return 0;
}

inline std::vector<uint8_t> EncodeInputFrame(uint32_t tick,
                                             const RaceFrame &frame) {
  std::vector<uint8_t> out(kInputFrameSize, 0);
  out[0] = static_cast<uint8_t>(MsgType::InputFrame);
  out[1] = kProtocolVersion;
  PutBE32(&out[2], tick);
  PutBE16(&out[6], frame.controls.pressed & kMaxActionMask);
  PutBE16(&out[8], frame.controls.held & kMaxActionMask);
  PutBE16(&out[10], static_cast<uint16_t>(std::clamp(frame.delay, 0, int(kMaxDelayMs))));
  PutBE16(&out[12], static_cast<uint16_t>(std::clamp(frame.rate, 0, int(kMaxRateMs))));
  const uint8_t sdfIdx = SdfToWireIndex(frame.sdf);
  out[14] = static_cast<uint8_t>(
      (frame.forcePause ? 0x01u : 0x00u) |
      ((static_cast<uint8_t>(frame.rules) & 0x01u) << 1) |
      ((sdfIdx & 0x07u) << 2));
  out[15] = 0;
  return out;
}

inline std::optional<PeerInputMsg>
DecodePeerInput(std::span<const uint8_t> bytes) noexcept {
  if (bytes.size() != kPeerInputSize ||
      bytes[0] != static_cast<uint8_t>(MsgType::PeerInput) ||
      bytes[1] != kProtocolVersion) {
    return std::nullopt;
  }
  const uint8_t seat = bytes[2];
  const uint32_t tick = GetBE32(&bytes[3]);
  const uint16_t pressed = GetBE16(&bytes[7]);
  const uint16_t held = GetBE16(&bytes[9]);
  const uint16_t delay = GetBE16(&bytes[11]);
  const uint16_t rate = GetBE16(&bytes[13]);
  const uint8_t flags = bytes[15];
  const uint8_t reserved = bytes[16];
  const uint8_t sdfIdx = static_cast<uint8_t>((flags >> 2) & 0x07u);
  if (seat > 1 || reserved != 0 || (flags & 0xE0u) != 0 ||
      sdfIdx > kMaxSdfIndex || pressed > kMaxActionMask ||
      held > kMaxActionMask || delay > kMaxDelayMs || rate > kMaxRateMs) {
    return std::nullopt;
  }
  PeerInputMsg msg;
  msg.seat = seat;
  msg.tick = tick;
  msg.frame.controls.pressed = pressed;
  msg.frame.controls.held = held;
  msg.frame.delay = delay;
  msg.frame.rate = rate;
  msg.frame.sdf = SdfWireOrder[sdfIdx];
  msg.frame.forcePause = (flags & 0x01u) != 0;
  msg.frame.rules = static_cast<VersusRules>((flags >> 1) & 0x01u);
  return msg;
}

inline std::vector<uint8_t> EncodeStateHash(uint32_t tick, uint64_t hash) {
  std::vector<uint8_t> out(kStateHashSize, 0);
  out[0] = static_cast<uint8_t>(MsgType::StateHash);
  out[1] = kProtocolVersion;
  PutBE32(&out[2], tick);
  PutBE64(&out[6], hash);
  return out;
}

inline std::vector<uint8_t> EncodeSnapshot(const SnapshotMsg &snap) {
  const size_t rleLen = std::min(snap.gridRle.size(), kMaxGridRleBytes);
  std::vector<uint8_t> out(kSnapshotHeaderSize + rleLen, 0);
  out[0] = static_cast<uint8_t>(MsgType::Snapshot);
  out[1] = kProtocolVersion;
  out[2] = snap.seat & 0x01u;
  out[3] = snap.flags & 0x07u;
  PutBE32(&out[4], snap.tick);
  PutBE32(&out[8], snap.score);
  PutBE16(&out[12], std::min<uint16_t>(snap.lines, 10000));
  out[14] = snap.level;
  out[15] = snap.pendingGarbage;
  PutBE16(&out[16], snap.attacksSent);
  PutBE16(&out[18], snap.pieces);
  out[20] = snap.combo;
  out[21] = static_cast<uint8_t>(rleLen);
  PutBE16(&out[22], 0);
  PutBE64(&out[24], snap.hash);
  if (rleLen > 0) {
    std::memcpy(&out[kSnapshotHeaderSize], snap.gridRle.data(), rleLen);
  }
  return out;
}

inline std::optional<SnapshotMsg>
DecodeSnapshot(std::span<const uint8_t> bytes) {
  if (bytes.size() < kSnapshotHeaderSize || bytes.size() > kMaxBinaryBytes ||
      bytes[0] != static_cast<uint8_t>(MsgType::Snapshot) ||
      bytes[1] != kProtocolVersion) {
    return std::nullopt;
  }
  const uint8_t seat = bytes[2];
  const uint8_t flags = bytes[3];
  const uint8_t rleLen = bytes[21];
  if (seat > 1 || (flags & 0xF8u) != 0 || GetBE16(&bytes[22]) != 0 ||
      rleLen > kMaxGridRleBytes ||
      bytes.size() != kSnapshotHeaderSize + rleLen) {
    return std::nullopt;
  }
  SnapshotMsg msg;
  msg.seat = seat;
  msg.flags = flags;
  msg.tick = GetBE32(&bytes[4]);
  msg.score = GetBE32(&bytes[8]);
  msg.lines = GetBE16(&bytes[12]);
  msg.level = bytes[14];
  msg.pendingGarbage = bytes[15];
  msg.attacksSent = GetBE16(&bytes[16]);
  msg.pieces = GetBE16(&bytes[18]);
  msg.combo = bytes[20];
  msg.hash = GetBE64(&bytes[24]);
  if (msg.score > 100000000u || msg.lines > 10000u) {
    return std::nullopt;
  }
  if (rleLen > 0) {
    msg.gridRle.assign(bytes.begin() + kSnapshotHeaderSize, bytes.end());
  }
  return msg;
}

inline std::vector<uint8_t> EncodeResultClaim(const ResultClaimMsg &claim) {
  std::vector<uint8_t> out(kResultClaimSize, 0);
  out[0] = static_cast<uint8_t>(MsgType::ResultClaim);
  out[1] = kProtocolVersion;
  out[2] = std::min<uint8_t>(claim.winnerSeat, 2);
  out[3] = 0;
  PutBE32(&out[4], claim.tick);
  PutBE32(&out[8], claim.score0);
  PutBE32(&out[12], claim.score1);
  PutBE16(&out[16], claim.lines0);
  PutBE16(&out[18], claim.lines1);
  PutBE16(&out[20], claim.attacks0);
  PutBE16(&out[22], claim.attacks1);
  PutBE32(&out[24], claim.durationMs);
  PutBE64(&out[28], claim.finalHash);
  PutBE16(&out[36], 0);
  return out;
}

inline std::vector<uint8_t> EncodePing(uint64_t clientTimeMs) {
  std::vector<uint8_t> out(kPingPongSize, 0);
  out[0] = static_cast<uint8_t>(MsgType::Ping);
  out[1] = kProtocolVersion;
  PutBE64(&out[2], clientTimeMs);
  return out;
}

inline std::optional<PingPongMsg>
DecodePingPong(std::span<const uint8_t> bytes) noexcept {
  if (bytes.size() != kPingPongSize || bytes[1] != kProtocolVersion ||
      (bytes[0] != static_cast<uint8_t>(MsgType::Ping) &&
       bytes[0] != static_cast<uint8_t>(MsgType::Pong))) {
    return std::nullopt;
  }
  return PingPongMsg{static_cast<MsgType>(bytes[0]), GetBE64(&bytes[2])};
}

// Fast deterministic 64-bit FNV-1a board/state hash for desync checks.
inline uint64_t HashRaceState(const Race &race, uint32_t tick) noexcept {
  uint64_t h = 14695981039346656037ULL;
  auto mix = [&](uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
      h ^= (v >> (i * 8)) & 0xFFu;
      h *= 1099511628211ULL;
    }
  };
  mix(tick);
  mix(static_cast<uint64_t>(race.Winner() + 1));
  for (int p = 0; p < 2; ++p) {
    const auto &b = race.Board(p);
    mix(static_cast<uint64_t>(b.GetScore()));
    mix(static_cast<uint64_t>(b.GetLinesCleared()));
    mix(static_cast<uint64_t>(b.Pieces()));
    mix(static_cast<uint64_t>(b.GetComboCount()));
    mix(static_cast<uint64_t>(race.PendingGarbage(p)));
    const auto &grid = b.GetGrid();
    for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
      uint64_t rowMask = 0;
      for (int x = 0; x < Grid::WIDTH; ++x) {
        rowMask = (rowMask << 4) | static_cast<uint64_t>(grid.getCell(x, y) & 0x0Fu);
      }
      mix(rowMask);
    }
  }
  return h;
}

} // namespace Online::Mp
