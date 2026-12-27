#include "SaveMerge.h"
#include "PlatformCrypto.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <set>
#include <unordered_set>

namespace Online {

namespace {

constexpr std::array<uint8_t, 4> kTsavMagic{'T', 'S', 'A', 'V'};
constexpr uint16_t kTsavVersion = 1;
constexpr size_t kTsavHeaderSize = 24;

constexpr uint32_t kMaxProfileBytes = 16u * 1024u;
constexpr uint32_t kProfileExtMagic = 0x574E5431u; // "WNT1"
constexpr uint16_t kProfileExtVersion = 2u;

constexpr uint32_t kMaxRecordsBytes = 512u * 1024u;
constexpr uint16_t kRecordsV2Marker = 0xFF02u;

constexpr uint32_t kMaxWinterBytes = 256u * 1024u;
constexpr uint32_t kMaxCheckpointBytes = 4096u;
constexpr uint32_t kMaxReplayBytes = 2u * 1024u * 1024u;

constexpr uint32_t kSyncStateMagic = 0x53593031u; // "SY01"
constexpr uint32_t kMaxSyncStateBytes = 512u * 1024u;
constexpr size_t kMaxAckEventIds = 2048u;

void PutU16(uint8_t *dst, uint16_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void PutU32(uint8_t *dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void PutU64(uint8_t *dst, uint64_t v) {
  for (int i = 0; i < 8; ++i) {
    dst[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFFu);
  }
}

uint16_t GetU16(const uint8_t *src) {
  return static_cast<uint16_t>(src[0]) |
         (static_cast<uint16_t>(src[1]) << 8);
}

uint32_t GetU32(const uint8_t *src) {
  return static_cast<uint32_t>(src[0]) |
         (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) |
         (static_cast<uint32_t>(src[3]) << 24);
}

uint64_t GetU64(const uint8_t *src) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) {
    v |= static_cast<uint64_t>(src[i]) << (i * 8);
  }
  return v;
}

uint32_t ComputeFrameCrc(std::span<const uint8_t> header24,
                         std::span<const uint8_t> payload) {
  std::vector<uint8_t> buf;
  buf.reserve(16 + payload.size());
  buf.insert(buf.end(), header24.begin() + 4, header24.begin() + 12);
  buf.insert(buf.end(), header24.begin() + 16, header24.begin() + 24);
  buf.insert(buf.end(), payload.begin(), payload.end());
  return BinarySave::Crc32(buf);
}

bool ValidBinding(int n, bool controller) {
  if (controller) {
    return n >= 0 && n < SDL_GAMEPAD_BUTTON_COUNT;
  }
  return n > 0 && n < SDL_SCANCODE_COUNT && n != SDL_SCANCODE_ESCAPE &&
         n != SDL_SCANCODE_F11;
}

void WriteProfileSettings(BinarySave::Writer &w, const Settings &s) {
  const uint8_t flags =
      (s.vsync ? 0x01u : 0u) | (s.fullscreen ? 0x02u : 0u) |
      (s.reducedMotion ? 0x04u : 0u) | (s.showGhost ? 0x08u : 0u) |
      (s.showGrid ? 0x10u : 0u) | (s.showDropTrail ? 0x20u : 0u);
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.master, 0, 10)));
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.music, 0, 10)));
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.effects, 0, 10)));
  w.WriteU8(flags);
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.palette, 0, 2)));
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.bloom, 0, 2)));
  w.WriteU16(static_cast<uint16_t>(std::clamp(s.delay, 0, 400)));
  w.WriteU16(static_cast<uint16_t>(std::clamp(s.rate, 0, 150)));
  w.WriteU16(static_cast<uint16_t>(std::clamp(s.sdf, 0, 40)));
  w.WriteString(HighScoreManager::SanitizeTag(s.playerName));

  for (const auto &p : s.players) {
    for (int n : p.keys) {
      w.WriteI32(n);
    }
    for (int n : p.pad) {
      w.WriteI32(n);
    }
  }
}

void WriteProfileExt(BinarySave::Writer &w, const Settings &s) {
  const uint8_t winterFlags =
      (s.interactiveSnow ? 0x01u : 0u) | (s.snowAccumulation ? 0x02u : 0u) |
      (s.snowplowEnabled ? 0x04u : 0u) | (s.decorationsEnabled ? 0x08u : 0u) |
      (s.crystalPieces ? 0x10u : 0u) | (s.spatialAudio ? 0x20u : 0u) |
      (s.adaptiveQuality ? 0x40u : 0u);
  w.WriteU32(kProfileExtMagic);
  w.WriteU16(kProfileExtVersion);
  w.WriteU8(static_cast<uint8_t>(s.appearance));
  w.WriteU8(static_cast<uint8_t>(s.boardStyle));
  w.WriteU8(static_cast<uint8_t>(s.seasonalMode));
  w.WriteU8(static_cast<uint8_t>(s.snowIntensity));
  w.WriteU8(static_cast<uint8_t>(s.musicMode));
  w.WriteU8(static_cast<uint8_t>(s.fpsCap));
  w.WriteU8(winterFlags);
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.ambienceVol, 0, 10)));
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.envSfxVol, 0, 10)));
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.uiScalePct, 85, 125)));
  w.WriteU8(s.avatar);
  w.WriteU8(s.avatarFrame);
}

bool ReadProfileCoreSettings(BinarySave::Reader &r, Settings &s) {
  uint8_t master = 0, music = 0, effects = 0, flags = 0, palette = 0, bloom = 0;
  uint16_t delay = 0, rate = 0, sdf = 0;
  std::string playerName;
  if (!r.ReadU8(master) || !r.ReadU8(music) || !r.ReadU8(effects) ||
      !r.ReadU8(flags) || !r.ReadU8(palette) || !r.ReadU8(bloom) ||
      !r.ReadU16(delay) || !r.ReadU16(rate) || !r.ReadU16(sdf) ||
      !r.ReadString(playerName, 32)) {
    return false;
  }
  if ((flags & ~0x3Fu) != 0) {
    return false;
  }

  s.master = master;
  s.music = music;
  s.effects = effects;
  s.vsync = (flags & 0x01u) != 0;
  s.fullscreen = (flags & 0x02u) != 0;
  s.reducedMotion = (flags & 0x04u) != 0;
  s.showGhost = (flags & 0x08u) != 0;
  s.showGrid = (flags & 0x10u) != 0;
  s.showDropTrail = (flags & 0x20u) != 0;
  s.palette = palette;
  s.bloom = bloom;
  s.delay = delay;
  s.rate = rate;
  s.sdf = sdf;
  s.playerName = HighScoreManager::SanitizeTag(playerName);

  auto inRange = [](int value, int minimum, int maximum) {
    return value >= minimum && value <= maximum;
  };
  if (!inRange(s.master, 0, 10) || !inRange(s.music, 0, 10) ||
      !inRange(s.effects, 0, 10) || !inRange(s.palette, 0, 2) ||
      !inRange(s.delay, 0, 400) || !inRange(s.rate, 0, 150) ||
      !inRange(s.sdf, 0, 40) || !inRange(s.bloom, 0, 2)) {
    return false;
  }

  for (auto &p : s.players) {
    for (size_t i = 0; i < ActionCount; ++i) {
      int32_t v = 0;
      if (!r.ReadI32(v)) {
        return false;
      }
      p.keys[i] = v;
    }
    for (size_t i = 0; i < ActionCount; ++i) {
      int32_t v = 0;
      if (!r.ReadI32(v)) {
        return false;
      }
      p.pad[i] = v;
    }
  }
  return SaveMerge::ValidatePlayerBindings(s.players);
}

bool ReadProfileExt(BinarySave::Reader &r, Settings &s) {
  uint32_t extMagic = 0;
  uint16_t extVer = 0;
  uint8_t appearance = 0, boardStyle = 0, seasonalMode = 0, snowIntensity = 0;
  uint8_t musicMode = 0, fpsCap = 0, winterFlags = 0, ambienceVol = 0;
  uint8_t envSfxVol = 0, uiScalePct = 100;
  if (!r.ReadU32(extMagic) || extMagic != kProfileExtMagic ||
      !r.ReadU16(extVer) || (extVer != 1 && extVer != kProfileExtVersion) ||
      !r.ReadU8(appearance) || !r.ReadU8(boardStyle) ||
      !r.ReadU8(seasonalMode) || !r.ReadU8(snowIntensity) ||
      !r.ReadU8(musicMode) || !r.ReadU8(fpsCap) ||
      !r.ReadU8(winterFlags) || !r.ReadU8(ambienceVol) ||
      !r.ReadU8(envSfxVol) || !r.ReadU8(uiScalePct) ||
      (extVer >= 2 && (!r.ReadU8(s.avatar) || !r.ReadU8(s.avatarFrame) ||
                       s.avatar >= Settings::kAvatarCount ||
                       s.avatarFrame >= Settings::kFrameCount))) {
    return false;
  }
  if (appearance > 2 || boardStyle > 2 || seasonalMode > 2 ||
      snowIntensity > 3 || musicMode > 2 || fpsCap > 8 ||
      (winterFlags & ~0x7Fu) != 0 || ambienceVol > 10 ||
      envSfxVol > 10 || uiScalePct < 85 || uiScalePct > 125) {
    return false;
  }
  s.appearance = static_cast<AppearanceMode>(appearance);
  s.boardStyle = static_cast<BoardStyle>(boardStyle);
  s.seasonalMode = static_cast<SeasonalMode>(seasonalMode);
  s.snowIntensity = static_cast<SnowIntensity>(snowIntensity);
  s.musicMode = static_cast<MusicMode>(musicMode);
  s.fpsCap = static_cast<FpsCapMode>(fpsCap);
  s.interactiveSnow = (winterFlags & 0x01u) != 0;
  s.snowAccumulation = (winterFlags & 0x02u) != 0;
  s.snowplowEnabled = (winterFlags & 0x04u) != 0;
  s.decorationsEnabled = (winterFlags & 0x08u) != 0;
  s.crystalPieces = (winterFlags & 0x10u) != 0;
  s.spatialAudio = (winterFlags & 0x20u) != 0;
  s.adaptiveQuality = (winterFlags & 0x40u) != 0;
  s.ambienceVol = ambienceVol;
  s.envSfxVol = envSfxVol;
  s.uiScalePct = uiScalePct;
  return true;
}

void WriteStatistics(BinarySave::Writer &w, const Statistics &t) {
  w.WriteI32(t.runs);
  w.WriteI32(t.lines);
  w.WriteI32(t.pieces);
  w.WriteI32(t.quads);
  w.WriteI32(t.spins);
  w.WriteI32(t.perfects);
  w.WriteI32(t.combo);
  w.WriteI32(t.sprints);
  w.WriteI32(t.wins);
  w.WriteI32(t.doubles);
  w.WriteI32(t.triples);
  w.WriteI32(t.tSpinDoubles);
  w.WriteI32(t.holds);
  w.WriteI32(t.drops);
  w.WriteI32(t.flips180);
  w.WriteI32(t.garbageCanceled);
  w.WriteI64(t.timeMs);
  w.WriteU64(t.unlockedBits[0]);
  w.WriteU64(t.unlockedBits[1]);
}

bool ReadStatistics(BinarySave::Reader &r, Statistics &t) {
  int32_t runs = 0, lines = 0, pieces = 0, quads = 0, spins = 0, perfects = 0,
          combo = 0, sprints = 0, wins = 0;
  int32_t doubles = 0, triples = 0, tSpinDoubles = 0, holds = 0, drops = 0,
          flips180 = 0, garbageCanceled = 0;
  int64_t timeMs = 0;
  uint64_t bitsLo = 0, bitsHi = 0;
  if (!r.ReadI32(runs) || !r.ReadI32(lines) || !r.ReadI32(pieces) ||
      !r.ReadI32(quads) || !r.ReadI32(spins) || !r.ReadI32(perfects) ||
      !r.ReadI32(combo) || !r.ReadI32(sprints) || !r.ReadI32(wins) ||
      !r.ReadI32(doubles) || !r.ReadI32(triples) || !r.ReadI32(tSpinDoubles) ||
      !r.ReadI32(holds) || !r.ReadI32(drops) || !r.ReadI32(flips180) ||
      !r.ReadI32(garbageCanceled) || !r.ReadI64(timeMs) ||
      !r.ReadU64(bitsLo) || !r.ReadU64(bitsHi)) {
    return false;
  }
  for (int count : {runs, lines, pieces, quads, spins, perfects, combo, sprints,
                    wins, doubles, triples, tSpinDoubles, holds, drops,
                    flips180, garbageCanceled}) {
    if (count < 0 || count > 1000000000) {
      return false;
    }
  }
  if (timeMs < 0 || timeMs > 1000000000000000LL) {
    return false;
  }
  t.runs = runs;
  t.lines = lines;
  t.pieces = pieces;
  t.quads = quads;
  t.spins = spins;
  t.perfects = perfects;
  t.combo = combo;
  t.sprints = sprints;
  t.wins = wins;
  t.doubles = doubles;
  t.triples = triples;
  t.tSpinDoubles = tSpinDoubles;
  t.holds = holds;
  t.drops = drops;
  t.flips180 = flips180;
  t.garbageCanceled = garbageCanceled;
  t.timeMs = timeMs;
  t.unlockedBits = {bitsLo, bitsHi};
  return true;
}

std::string U64ToHex(uint64_t v) {
  static constexpr char kHex[] = "0123456789abcdef";
  if (v == 0) {
    return "0x0";
  }
  std::string digits;
  while (v > 0) {
    digits.push_back(kHex[v & 0x0Fu]);
    v >>= 4;
  }
  std::reverse(digits.begin(), digits.end());
  return "0x" + digits;
}

std::optional<uint64_t> ParseU64Json(const nlohmann::json &v) {
  if (v.is_number_unsigned()) {
    return v.get<uint64_t>();
  }
  if (v.is_number_integer()) {
    const int64_t s = v.get<int64_t>();
    return s >= 0 ? std::optional<uint64_t>(static_cast<uint64_t>(s))
                  : std::nullopt;
  }
  if (v.is_string()) {
    const std::string str = v.get<std::string>();
    if (str.empty()) {
      return std::nullopt;
    }
    try {
      size_t idx = 0;
      const int base = (str.rfind("0x", 0) == 0 || str.rfind("0X", 0) == 0)
                           ? 16
                           : 10;
      const uint64_t parsed = std::stoull(str, &idx, base);
      if (idx == str.size()) {
        return parsed;
      }
    } catch (...) {
      return std::nullopt;
    }
  }
  return std::nullopt;
}

void ApplyStatsDeltaJson(const nlohmann::json &j, Statistics &accStats,
                         int &maxCombo) {
  auto addInt = [&](const char *key, int &field) {
    if (j.contains(key) && j[key].is_number_integer()) {
      const int64_t v = j[key].get<int64_t>();
      if (v > 0) {
        const int64_t sum = static_cast<int64_t>(field) + v;
        field = static_cast<int>(std::min<int64_t>(sum, 1000000000LL));
      }
    }
  };
  addInt("runs", accStats.runs);
  addInt("lines", accStats.lines);
  addInt("pieces", accStats.pieces);
  addInt("quads", accStats.quads);
  addInt("spins", accStats.spins);
  addInt("perfects", accStats.perfects);
  addInt("sprints", accStats.sprints);
  addInt("wins", accStats.wins);
  addInt("doubles", accStats.doubles);
  addInt("triples", accStats.triples);
  addInt("tSpinDoubles", accStats.tSpinDoubles);
  addInt("holds", accStats.holds);
  addInt("drops", accStats.drops);
  addInt("flips180", accStats.flips180);
  addInt("garbageCanceled", accStats.garbageCanceled);

  if (j.contains("timeMs") && j["timeMs"].is_number_integer()) {
    const int64_t v = j["timeMs"].get<int64_t>();
    if (v > 0) {
      accStats.timeMs =
          std::min<int64_t>(accStats.timeMs + v, 1000000000000000LL);
    }
  }

  for (const char *comboKey : {"combo", "bestCombo"}) {
    if (j.contains(comboKey) && j[comboKey].is_number_integer()) {
      const int64_t v = j[comboKey].get<int64_t>();
      if (v > maxCombo) {
        maxCombo = static_cast<int>(std::min<int64_t>(v, 1000000000LL));
      }
    }
  }

  if (j.contains("unlockedBits") && j["unlockedBits"].is_array() &&
      j["unlockedBits"].size() == 2) {
    if (const auto b0 = ParseU64Json(j["unlockedBits"][0])) {
      accStats.unlockedBits[0] |= *b0;
    }
    if (const auto b1 = ParseU64Json(j["unlockedBits"][1])) {
      accStats.unlockedBits[1] |= *b1;
    }
  }
}

bool SamePlayers(const std::array<Bindings, 2> &a,
                 const std::array<Bindings, 2> &b) noexcept {
  for (size_t p = 0; p < 2; ++p) {
    if (a[p].keys != b[p].keys || a[p].pad != b[p].pad) {
      return false;
    }
  }
  return true;
}

Seasonal::WinterUuid DeterministicLegacyUuid(const Seasonal::SnowmanEntity &sm,
                                             size_t idx, bool archived) {
  std::string seed = std::string("winter-legacy:") + (archived ? "A:" : "L:") +
                     std::to_string(sm.id) + ":" + std::to_string(idx) + ":" +
                     sm.name;
  const auto digest = Platform::Sha256(seed);
  Seasonal::WinterUuid u{};
  std::memcpy(u.data(), digest.data(), 16);
  u[6] = static_cast<uint8_t>((u[6] & 0x0Fu) | 0x40u);
  u[8] = static_cast<uint8_t>((u[8] & 0x3Fu) | 0x80u);
  return u;
}

Seasonal::WinterUuid DeterministicLegacyAccUuid(
    const Seasonal::WinterUuid &smUuid, const Seasonal::AccessoryAttachment &a,
    size_t idx) {
  std::string seed = Seasonal::UuidToHex(smUuid) + ":acc:" +
                     std::to_string(static_cast<uint16_t>(a.sprite)) + ":" +
                     std::to_string(idx) + ":" +
                     std::to_string(std::llround(a.relX * 100.0f)) + ":" +
                     std::to_string(std::llround(a.relY * 100.0f));
  const auto digest = Platform::Sha256(seed);
  Seasonal::WinterUuid u{};
  std::memcpy(u.data(), digest.data(), 16);
  u[6] = static_cast<uint8_t>((u[6] & 0x0Fu) | 0x40u);
  u[8] = static_cast<uint8_t>((u[8] & 0x3Fu) | 0x80u);
  return u;
}

} // namespace

std::string SaveMerge::GenerateUuidV4String() {
  std::array<uint8_t, 16> b{};
  if (!Platform::RandomBytes(b)) {
    std::random_device rd;
    for (uint8_t &byte : b) {
      byte = static_cast<uint8_t>(rd() & 0xFFu);
    }
  }
  b[6] = static_cast<uint8_t>((b[6] & 0x0Fu) | 0x40u);
  b[8] = static_cast<uint8_t>((b[8] & 0x3Fu) | 0x80u);

  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(36);
  for (size_t i = 0; i < 16; ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) {
      out.push_back('-');
    }
    out.push_back(kHex[(b[i] >> 4) & 0x0Fu]);
    out.push_back(kHex[b[i] & 0x0Fu]);
  }
  return out;
}

LocalSyncState
SaveMerge::LoadLocalSyncState(const std::filesystem::path &saveDir) {
  LocalSyncState state;
  if (saveDir.empty()) {
    state.deviceId = GenerateUuidV4String();
    return state;
  }

  const auto file = saveDir / "sync-state.tsav";
  const auto packet = BinarySave::ReadFile(
      file, BinarySave::SaveKind::Profile, kMaxSyncStateBytes, true);
  if (!packet) {
    state.deviceId = GenerateUuidV4String();
    return state;
  }

  BinarySave::Reader r(packet->payload);
  uint32_t magic = 0;
  uint16_t ver = 0;
  if (!r.ReadU32(magic) || magic != kSyncStateMagic || !r.ReadU16(ver) ||
      ver != LocalSyncState::kSchemaVersion) {
    state.deviceId = GenerateUuidV4String();
    return state;
  }

  if (!r.ReadString(state.userId, 128) || !r.ReadString(state.deviceId, 64) ||
      !r.ReadI64(state.lastSyncUnixMs) ||
      !r.ReadU64(state.recordsClearGen) ||
      !r.ReadI64(state.recordsClearUpdatedMs) ||
      !r.ReadBool(state.initialStatsSeeded) ||
      !ReadStatistics(r, state.lastSyncedStats) ||
      !r.ReadBool(state.hasLastObservedSettings)) {
    LocalSyncState fallback;
    fallback.deviceId = GenerateUuidV4String();
    return fallback;
  }

  if (state.hasLastObservedSettings) {
    if (!ReadProfileCoreSettings(r, state.lastObservedSettings) ||
        !ReadProfileExt(r, state.lastObservedSettings)) {
      LocalSyncState fallback;
      fallback.deviceId = GenerateUuidV4String();
      return fallback;
    }
  }

  uint32_t tsCount = 0;
  if (!r.ReadU32(tsCount) || tsCount > 256u ||
      !r.ReadI64(state.playerBindingsTimestamp)) {
    LocalSyncState fallback;
    fallback.deviceId = GenerateUuidV4String();
    return fallback;
  }
  for (uint32_t i = 0; i < tsCount; ++i) {
    std::string key;
    int64_t ts = 0;
    if (!r.ReadString(key, 64) || !r.ReadI64(ts)) {
      LocalSyncState fallback;
      fallback.deviceId = GenerateUuidV4String();
      return fallback;
    }
    state.settingsFieldTimestamps[std::move(key)] = ts;
  }

  uint32_t slotCount = 0;
  if (!r.ReadU32(slotCount) || slotCount > 256u) {
    LocalSyncState fallback;
    fallback.deviceId = GenerateUuidV4String();
    return fallback;
  }
  for (uint32_t i = 0; i < slotCount; ++i) {
    SyncSlotMeta meta;
    if (!r.ReadString(meta.slotKey, 64) || !r.ReadU64(meta.revision) ||
        !r.ReadString(meta.sha256, 128) || !r.ReadU64(meta.sizeBytes) ||
        !r.ReadI64(meta.updatedAtMs) || !r.ReadString(meta.updatedDeviceId, 64)) {
      LocalSyncState fallback;
      fallback.deviceId = GenerateUuidV4String();
      return fallback;
    }
    state.slots[meta.slotKey] = std::move(meta);
  }

  uint32_t dirtyCount = 0;
  if (!r.ReadU32(dirtyCount) || dirtyCount > 256u) {
    LocalSyncState fallback;
    fallback.deviceId = GenerateUuidV4String();
    return fallback;
  }
  state.dirtySlots.resize(dirtyCount);
  for (uint32_t i = 0; i < dirtyCount; ++i) {
    if (!r.ReadString(state.dirtySlots[i], 64)) {
      LocalSyncState fallback;
      fallback.deviceId = GenerateUuidV4String();
      return fallback;
    }
  }

  uint32_t outboxCount = 0;
  if (!r.ReadU32(outboxCount) || outboxCount > 2048u) {
    LocalSyncState fallback;
    fallback.deviceId = GenerateUuidV4String();
    return fallback;
  }
  state.outboxEvents.resize(outboxCount);
  for (uint32_t i = 0; i < outboxCount; ++i) {
    auto &ev = state.outboxEvents[i];
    if (!r.ReadString(ev.eventId, 128) || !r.ReadString(ev.kind, 64) ||
        !r.ReadString(ev.payloadJson, 8192) || !r.ReadI64(ev.createdAtMs)) {
      LocalSyncState fallback;
      fallback.deviceId = GenerateUuidV4String();
      return fallback;
    }
  }

  uint32_t ackCount = 0;
  if (!r.ReadU32(ackCount) || ackCount > kMaxAckEventIds) {
    LocalSyncState fallback;
    fallback.deviceId = GenerateUuidV4String();
    return fallback;
  }
  state.acknowledgedEventIds.resize(ackCount);
  for (uint32_t i = 0; i < ackCount; ++i) {
    if (!r.ReadString(state.acknowledgedEventIds[i], 128)) {
      LocalSyncState fallback;
      fallback.deviceId = GenerateUuidV4String();
      return fallback;
    }
  }

  if (!r.ReadI64(state.lastEventsCursorMs) || !r.AtEnd()) {
    LocalSyncState fallback;
    fallback.deviceId = GenerateUuidV4String();
    return fallback;
  }

  if (state.deviceId.empty()) {
    state.deviceId = GenerateUuidV4String();
  }
  return state;
}

bool SaveMerge::SaveLocalSyncState(const std::filesystem::path &saveDir,
                                   const LocalSyncState &state) {
  if (saveDir.empty()) {
    return false;
  }
  BinarySave::Writer w;
  w.Reserve(2048);
  w.WriteU32(kSyncStateMagic);
  w.WriteU16(LocalSyncState::kSchemaVersion);
  w.WriteString(state.userId);
  w.WriteString(state.deviceId.empty() ? GenerateUuidV4String()
                                       : state.deviceId);
  w.WriteI64(state.lastSyncUnixMs);
  w.WriteU64(state.recordsClearGen);
  w.WriteI64(state.recordsClearUpdatedMs);
  w.WriteBool(state.initialStatsSeeded);
  WriteStatistics(w, state.lastSyncedStats);
  w.WriteBool(state.hasLastObservedSettings);
  if (state.hasLastObservedSettings) {
    WriteProfileSettings(w, state.lastObservedSettings);
    WriteProfileExt(w, state.lastObservedSettings);
  }

  const uint32_t tsCount = static_cast<uint32_t>(
      std::min<size_t>(state.settingsFieldTimestamps.size(), 256u));
  w.WriteU32(tsCount);
  w.WriteI64(state.playerBindingsTimestamp);
  uint32_t tsWritten = 0;
  for (const auto &[k, v] : state.settingsFieldTimestamps) {
    if (tsWritten++ >= tsCount) {
      break;
    }
    w.WriteString(k);
    w.WriteI64(v);
  }

  const uint32_t slotCount =
      static_cast<uint32_t>(std::min<size_t>(state.slots.size(), 256u));
  w.WriteU32(slotCount);
  uint32_t slotsWritten = 0;
  for (const auto &[k, meta] : state.slots) {
    (void)k;
    if (slotsWritten++ >= slotCount) {
      break;
    }
    w.WriteString(meta.slotKey);
    w.WriteU64(meta.revision);
    w.WriteString(meta.sha256);
    w.WriteU64(meta.sizeBytes);
    w.WriteI64(meta.updatedAtMs);
    w.WriteString(meta.updatedDeviceId);
  }

  const uint32_t dirtyCount =
      static_cast<uint32_t>(std::min<size_t>(state.dirtySlots.size(), 256u));
  w.WriteU32(dirtyCount);
  for (uint32_t i = 0; i < dirtyCount; ++i) {
    w.WriteString(state.dirtySlots[i]);
  }

  const uint32_t outboxCount = static_cast<uint32_t>(
      std::min<size_t>(state.outboxEvents.size(), 2048u));
  w.WriteU32(outboxCount);
  for (uint32_t i = 0; i < outboxCount; ++i) {
    const auto &ev = state.outboxEvents[i];
    w.WriteString(ev.eventId);
    w.WriteString(ev.kind);
    w.WriteString(ev.payloadJson);
    w.WriteI64(ev.createdAtMs);
  }

  const size_t ackStart = state.acknowledgedEventIds.size() > kMaxAckEventIds
                              ? state.acknowledgedEventIds.size() -
                                    kMaxAckEventIds
                              : 0;
  const uint32_t ackCount =
      static_cast<uint32_t>(state.acknowledgedEventIds.size() - ackStart);
  w.WriteU32(ackCount);
  for (size_t i = ackStart; i < state.acknowledgedEventIds.size(); ++i) {
    w.WriteString(state.acknowledgedEventIds[i]);
  }

  w.WriteI64(state.lastEventsCursorMs);

  return BinarySave::WriteFile(saveDir / "sync-state.tsav",
                               BinarySave::SaveKind::Profile, w.Data(), true);
}

std::vector<uint8_t> SaveMerge::BuildTsavPacket(BinarySave::SaveKind kind,
                                                std::span<const uint8_t> payload,
                                                uint64_t savedUnixMs) {
  if (savedUnixMs == 0) {
    savedUnixMs = static_cast<uint64_t>(CurrentUnixMs());
  }
  std::vector<uint8_t> out(kTsavHeaderSize + payload.size());
  std::memcpy(out.data(), kTsavMagic.data(), kTsavMagic.size());
  PutU16(out.data() + 4, static_cast<uint16_t>(kind));
  PutU16(out.data() + 6, kTsavVersion);
  PutU32(out.data() + 8, static_cast<uint32_t>(payload.size()));
  PutU64(out.data() + 16, savedUnixMs);
  if (!payload.empty()) {
    std::memcpy(out.data() + kTsavHeaderSize, payload.data(), payload.size());
  }
  const uint32_t crc =
      ComputeFrameCrc(std::span<const uint8_t>(out.data(), kTsavHeaderSize),
                      payload);
  PutU32(out.data() + 12, crc);
  return out;
}

std::optional<BinarySave::SavePacket>
SaveMerge::ParseTsavPacket(std::span<const uint8_t> bytes,
                           BinarySave::SaveKind expectedKind,
                           uint32_t maxPayloadBytes) {
  if (bytes.size() < kTsavHeaderSize ||
      bytes.size() > kTsavHeaderSize + static_cast<size_t>(maxPayloadBytes)) {
    return std::nullopt;
  }
  if (!std::equal(kTsavMagic.begin(), kTsavMagic.end(), bytes.begin())) {
    return std::nullopt;
  }
  const uint16_t rawKind = GetU16(bytes.data() + 4);
  const uint16_t version = GetU16(bytes.data() + 6);
  const uint32_t payloadSize = GetU32(bytes.data() + 8);
  const uint32_t expectedCrc = GetU32(bytes.data() + 12);
  const uint64_t savedUnixMs = GetU64(bytes.data() + 16);

  if (rawKind != static_cast<uint16_t>(expectedKind) ||
      version != kTsavVersion || payloadSize > maxPayloadBytes ||
      static_cast<size_t>(payloadSize) + kTsavHeaderSize != bytes.size()) {
    return std::nullopt;
  }

  const std::span<const uint8_t> payload = bytes.subspan(kTsavHeaderSize);
  const uint32_t frameCrc = ComputeFrameCrc(bytes.subspan(0, kTsavHeaderSize),
                                            payload);
  const uint32_t payloadCrc = BinarySave::Crc32(payload);
  if (expectedCrc != frameCrc && expectedCrc != payloadCrc) {
    return std::nullopt;
  }

  BinarySave::SavePacket pkt;
  pkt.kind = expectedKind;
  pkt.savedUnixMs = savedUnixMs;
  pkt.payload.assign(payload.begin(), payload.end());
  return pkt;
}

bool SaveMerge::ValidatePlayerBindings(const std::array<Bindings, 2> &players) {
  std::set<int> keys;
  for (const auto &p : players) {
    std::set<int> buttons;
    for (size_t i = 0; i < ActionCount; ++i) {
      if (!ValidBinding(p.keys[i], false) || !keys.insert(p.keys[i]).second) {
        return false;
      }
    }
    for (size_t i = 0; i < ActionCount; ++i) {
      if (!ValidBinding(p.pad[i], true) || !buttons.insert(p.pad[i]).second) {
        return false;
      }
    }
  }
  return true;
}

std::vector<uint8_t> SaveMerge::SerializeProfileBytes(const Profile &profile,
                                                      uint64_t savedUnixMs) {
  BinarySave::Writer w;
  w.Reserve(320);
  WriteProfileSettings(w, profile.settings);
  WriteStatistics(w, profile.stats);
  WriteProfileExt(w, profile.settings);
  return BuildTsavPacket(BinarySave::SaveKind::Profile, w.Data(), savedUnixMs);
}

bool SaveMerge::ParseProfileBytes(std::span<const uint8_t> bytes,
                                  Profile &outProfile,
                                  uint64_t *outSavedUnixMs) {
  const auto pkt = ParseTsavPacket(bytes, BinarySave::SaveKind::Profile,
                                   kMaxProfileBytes);
  if (!pkt) {
    return false;
  }
  BinarySave::Reader r(pkt->payload);
  Settings s;
  Statistics t;
  if (!ReadProfileCoreSettings(r, s) || !ReadStatistics(r, t)) {
    return false;
  }
  if (!r.AtEnd()) {
    if (!ReadProfileExt(r, s) || !r.AtEnd()) {
      return false;
    }
  }
  t.SyncFromCounters();
  outProfile = Profile{};
  outProfile.settings = std::move(s);
  outProfile.stats = std::move(t);
  if (outSavedUnixMs) {
    *outSavedUnixMs = pkt->savedUnixMs;
  }
  return true;
}

void SaveMerge::ObserveSettingsChanges(const Settings &current,
                                       LocalSyncState &state,
                                       int64_t nowUnixMs) {
  if (nowUnixMs <= 0) {
    nowUnixMs = CurrentUnixMs();
  }
  if (!state.hasLastObservedSettings) {
    state.lastObservedSettings = Settings{};
    state.hasLastObservedSettings = true;
  }

  const Settings &prev = state.lastObservedSettings;
  auto touch = [&](const char *name, auto a, auto b) {
    if (a != b) {
      state.settingsFieldTimestamps[name] = nowUnixMs;
    }
  };
  touch("master", prev.master, current.master);
  touch("music", prev.music, current.music);
  touch("effects", prev.effects, current.effects);
  touch("ambienceVol", prev.ambienceVol, current.ambienceVol);
  touch("envSfxVol", prev.envSfxVol, current.envSfxVol);
  touch("vsync", prev.vsync, current.vsync);
  touch("fullscreen", prev.fullscreen, current.fullscreen);
  touch("reducedMotion", prev.reducedMotion, current.reducedMotion);
  touch("palette", prev.palette, current.palette);
  touch("delay", prev.delay, current.delay);
  touch("rate", prev.rate, current.rate);
  touch("sdf", prev.sdf, current.sdf);
  touch("bloom", prev.bloom, current.bloom);
  touch("showGhost", prev.showGhost, current.showGhost);
  touch("showDropTrail", prev.showDropTrail, current.showDropTrail);
  touch("showGrid", prev.showGrid, current.showGrid);
  touch("appearance", prev.appearance, current.appearance);
  touch("boardStyle", prev.boardStyle, current.boardStyle);
  touch("seasonalMode", prev.seasonalMode, current.seasonalMode);
  touch("snowIntensity", prev.snowIntensity, current.snowIntensity);
  touch("musicMode", prev.musicMode, current.musicMode);
  touch("fpsCap", prev.fpsCap, current.fpsCap);
  touch("interactiveSnow", prev.interactiveSnow, current.interactiveSnow);
  touch("snowAccumulation", prev.snowAccumulation, current.snowAccumulation);
  touch("snowplowEnabled", prev.snowplowEnabled, current.snowplowEnabled);
  touch("decorationsEnabled", prev.decorationsEnabled,
        current.decorationsEnabled);
  touch("crystalPieces", prev.crystalPieces, current.crystalPieces);
  touch("spatialAudio", prev.spatialAudio, current.spatialAudio);
  touch("adaptiveQuality", prev.adaptiveQuality, current.adaptiveQuality);
  touch("uiScalePct", prev.uiScalePct, current.uiScalePct);
  touch("avatar", prev.avatar, current.avatar);
  touch("avatarFrame", prev.avatarFrame, current.avatarFrame);
  touch("playerName", HighScoreManager::SanitizeTag(prev.playerName),
        HighScoreManager::SanitizeTag(current.playerName));

  if (!SamePlayers(prev.players, current.players)) {
    state.playerBindingsTimestamp = nowUnixMs;
  }
  state.lastObservedSettings = current;
}

SyncEventRecord SaveMerge::BuildSettingsLwwEvent(const LocalSyncState &state,
                                                 std::string_view eventId,
                                                 int64_t nowUnixMs) {
  nlohmann::json tsObj = nlohmann::json::object();
  for (const auto &[k, v] : state.settingsFieldTimestamps) {
    tsObj[k] = v;
  }
  nlohmann::json payload = {
      {"ts", std::move(tsObj)},
      {"bindings_ts", state.playerBindingsTimestamp},
      {"device_id", state.deviceId},
  };
  return SyncEventRecord{std::string(eventId), "settings_lww", payload.dump(),
                         nowUnixMs};
}

SyncEventRecord SaveMerge::MakeStatsDeltaEvent(const Statistics &delta,
                                               std::string_view eventId,
                                               int64_t nowUnixMs) {
  nlohmann::json payload = {
      {"runs", std::max(0, delta.runs)},
      {"lines", std::max(0, delta.lines)},
      {"pieces", std::max(0, delta.pieces)},
      {"quads", std::max(0, delta.quads)},
      {"spins", std::max(0, delta.spins)},
      {"perfects", std::max(0, delta.perfects)},
      {"combo", std::max(0, delta.combo)},
      {"sprints", std::max(0, delta.sprints)},
      {"wins", std::max(0, delta.wins)},
      {"doubles", std::max(0, delta.doubles)},
      {"triples", std::max(0, delta.triples)},
      {"tSpinDoubles", std::max(0, delta.tSpinDoubles)},
      {"holds", std::max(0, delta.holds)},
      {"drops", std::max(0, delta.drops)},
      {"flips180", std::max(0, delta.flips180)},
      {"garbageCanceled", std::max(0, delta.garbageCanceled)},
      {"timeMs", std::max<int64_t>(0, delta.timeMs)},
      {"unlockedBits",
       {U64ToHex(delta.unlockedBits[0]), U64ToHex(delta.unlockedBits[1])}},
  };
  return SyncEventRecord{std::string(eventId), "stats_delta", payload.dump(),
                         nowUnixMs};
}

std::optional<MergedProfileResult> SaveMerge::MergeProfile(
    const Profile &localProfile, const LocalSyncState &localState,
    std::span<const uint8_t> remoteProfileBytes,
    const std::vector<SyncEventRecord> &remoteEvents,
    const RemoteStatsSummary *remoteSummary) {
  Profile remoteProfile;
  uint64_t remoteSavedUnixMs = 0;
  if (!ParseProfileBytes(remoteProfileBytes, remoteProfile,
                         &remoteSavedUnixMs)) {
    return std::nullopt;
  }

  MergedProfileResult result;
  result.profile = localProfile;
  result.fieldTimestamps = localState.settingsFieldTimestamps;
  result.bindingsTimestamp = localState.playerBindingsTimestamp;

  // Extract per-field LWW timestamps from remote "settings_lww" events.
  std::unordered_map<std::string, int64_t> remoteFieldTs;
  int64_t remoteBindingsTs = 0;
  for (const auto &ev : remoteEvents) {
    if (ev.kind != "settings_lww") {
      continue;
    }
    const auto j = nlohmann::json::parse(ev.payloadJson, nullptr, false);
    if (!j.is_object()) {
      continue;
    }
    if (!localState.deviceId.empty() && j.contains("device_id") &&
        j["device_id"].is_string() &&
        j["device_id"].get<std::string>() == localState.deviceId) {
      continue;
    }
    if (j.contains("ts") && j["ts"].is_object()) {
      for (auto it = j["ts"].begin(); it != j["ts"].end(); ++it) {
        if (it.value().is_number_integer()) {
          const int64_t ts = it.value().get<int64_t>();
          auto &cur = remoteFieldTs[it.key()];
          if (ts > cur) {
            cur = ts;
          }
        }
      }
    }
    if (j.contains("bindings_ts") && j["bindings_ts"].is_number_integer()) {
      remoteBindingsTs =
          std::max(remoteBindingsTs, j["bindings_ts"].get<int64_t>());
    }
  }
  const int64_t fallbackRemoteTs =
      static_cast<int64_t>(remoteSavedUnixMs);
  int64_t localSavedUnixMs = localState.lastSyncUnixMs;
  if (const auto profIt = localState.slots.find("profile");
      profIt != localState.slots.end()) {
    localSavedUnixMs = std::max(localSavedUnixMs, profIt->second.updatedAtMs);
  }

  auto mergeField = [&](const char *name, auto &dstVal, const auto &remVal) {
    const int64_t locTs = result.fieldTimestamps.contains(name)
                              ? result.fieldTimestamps[name]
                              : 0;
    const int64_t remTs = remoteFieldTs.contains(name)
                              ? remoteFieldTs[name]
                              : 0;
    if (locTs > 0 || remTs > 0) {
      if (remTs > locTs) {
        dstVal = remVal;
        result.fieldTimestamps[name] = remTs;
      }
    } else if (fallbackRemoteTs > localSavedUnixMs) {
      dstVal = remVal;
      result.fieldTimestamps[name] = fallbackRemoteTs;
    }
  };

  const Settings &rs = remoteProfile.settings;
  Settings &ms = result.profile.settings;
  mergeField("master", ms.master, rs.master);
  mergeField("music", ms.music, rs.music);
  mergeField("effects", ms.effects, rs.effects);
  mergeField("ambienceVol", ms.ambienceVol, rs.ambienceVol);
  mergeField("envSfxVol", ms.envSfxVol, rs.envSfxVol);
  mergeField("vsync", ms.vsync, rs.vsync);
  mergeField("fullscreen", ms.fullscreen, rs.fullscreen);
  mergeField("reducedMotion", ms.reducedMotion, rs.reducedMotion);
  mergeField("palette", ms.palette, rs.palette);
  mergeField("delay", ms.delay, rs.delay);
  mergeField("rate", ms.rate, rs.rate);
  mergeField("sdf", ms.sdf, rs.sdf);
  mergeField("bloom", ms.bloom, rs.bloom);
  mergeField("showGhost", ms.showGhost, rs.showGhost);
  mergeField("showDropTrail", ms.showDropTrail, rs.showDropTrail);
  mergeField("showGrid", ms.showGrid, rs.showGrid);
  mergeField("appearance", ms.appearance, rs.appearance);
  mergeField("boardStyle", ms.boardStyle, rs.boardStyle);
  mergeField("seasonalMode", ms.seasonalMode, rs.seasonalMode);
  mergeField("snowIntensity", ms.snowIntensity, rs.snowIntensity);
  mergeField("musicMode", ms.musicMode, rs.musicMode);
  mergeField("fpsCap", ms.fpsCap, rs.fpsCap);
  mergeField("interactiveSnow", ms.interactiveSnow, rs.interactiveSnow);
  mergeField("snowAccumulation", ms.snowAccumulation, rs.snowAccumulation);
  mergeField("snowplowEnabled", ms.snowplowEnabled, rs.snowplowEnabled);
  mergeField("decorationsEnabled", ms.decorationsEnabled,
             rs.decorationsEnabled);
  mergeField("crystalPieces", ms.crystalPieces, rs.crystalPieces);
  mergeField("spatialAudio", ms.spatialAudio, rs.spatialAudio);
  mergeField("adaptiveQuality", ms.adaptiveQuality, rs.adaptiveQuality);
  mergeField("uiScalePct", ms.uiScalePct, rs.uiScalePct);
  mergeField("avatar", ms.avatar, rs.avatar);
  mergeField("avatarFrame", ms.avatarFrame, rs.avatarFrame);
  mergeField("playerName", ms.playerName, rs.playerName);
  ms.playerName = HighScoreManager::SanitizeTag(ms.playerName);

  // Merge Settings::players atomically as a validated unit.
  const int64_t locBindingsTs = result.bindingsTimestamp;
  if (ValidatePlayerBindings(rs.players)) {
    if (locBindingsTs > 0 || remoteBindingsTs > 0) {
      if (remoteBindingsTs > locBindingsTs) {
        ms.players = rs.players;
        result.bindingsTimestamp = remoteBindingsTs;
      }
    } else if (fallbackRemoteTs > localSavedUnixMs) {
      ms.players = rs.players;
      result.bindingsTimestamp = fallbackRemoteTs;
    }
  }
  if (!ValidatePlayerBindings(ms.players)) {
    ms.players =
        ValidatePlayerBindings(rs.players) ? rs.players : Settings{}.players;
  }

  // Merge Statistics & Achievements.
  Statistics &mt = result.profile.stats;
  const Statistics &lt = localProfile.stats;
  const Statistics &rt = remoteProfile.stats;
  mt.unlockedBits[0] = lt.unlockedBits[0] | rt.unlockedBits[0];
  mt.unlockedBits[1] = lt.unlockedBits[1] | rt.unlockedBits[1];

  std::unordered_set<std::string> seenEventIds;
  Statistics eventTotals{};
  int eventMaxCombo = 0;
  bool anyStatsEvents = false;

  if (remoteSummary && remoteSummary->eventCount > 0) {
    anyStatsEvents = true;
    eventTotals.runs = remoteSummary->runs;
    eventTotals.lines = remoteSummary->lines;
    eventTotals.pieces = remoteSummary->pieces;
    eventTotals.quads = remoteSummary->quads;
    eventTotals.spins = remoteSummary->spins;
    eventTotals.perfects = remoteSummary->perfects;
    eventMaxCombo = remoteSummary->combo;
    eventTotals.sprints = remoteSummary->sprints;
    eventTotals.wins = remoteSummary->wins;
    eventTotals.doubles = remoteSummary->doubles;
    eventTotals.triples = remoteSummary->triples;
    eventTotals.tSpinDoubles = remoteSummary->tSpinDoubles;
    eventTotals.holds = remoteSummary->holds;
    eventTotals.drops = remoteSummary->drops;
    eventTotals.flips180 = remoteSummary->flips180;
    eventTotals.garbageCanceled = remoteSummary->garbageCanceled;
    eventTotals.timeMs = remoteSummary->timeMs;
    mt.unlockedBits[0] |= remoteSummary->unlockedBits[0];
    mt.unlockedBits[1] |= remoteSummary->unlockedBits[1];

    for (const auto &ev : remoteEvents) {
      seenEventIds.insert(ev.eventId);
    }
  } else {
    for (const auto &ev : remoteEvents) {
      if (!seenEventIds.insert(ev.eventId).second) {
        continue;
      }
      const auto j = nlohmann::json::parse(ev.payloadJson, nullptr, false);
      if (!j.is_object()) {
        continue;
      }
      if (ev.kind == "stats_delta") {
        anyStatsEvents = true;
        ApplyStatsDeltaJson(j, eventTotals, eventMaxCombo);
      } else if (ev.kind == "achievement_unlock") {
        if (j.contains("unlockedBits") && j["unlockedBits"].is_array() &&
            j["unlockedBits"].size() == 2) {
          if (const auto b0 = ParseU64Json(j["unlockedBits"][0])) {
            mt.unlockedBits[0] |= *b0;
          }
          if (const auto b1 = ParseU64Json(j["unlockedBits"][1])) {
            mt.unlockedBits[1] |= *b1;
          }
        }
        if (j.contains("achievement_index") &&
            j["achievement_index"].is_number_integer()) {
          const int64_t idx = j["achievement_index"].get<int64_t>();
          if (idx >= 0 && idx < static_cast<int64_t>(kAchievementCount)) {
            mt.SetAchievement(static_cast<size_t>(idx));
          }
        }
      }
    }
  }

  // Also include unsent local outbox events not yet in remoteEvents.
  for (const auto &ev : localState.outboxEvents) {
    if (!seenEventIds.insert(ev.eventId).second) {
      continue;
    }
    if (ev.kind == "stats_delta") {
      anyStatsEvents = true;
      const auto j = nlohmann::json::parse(ev.payloadJson, nullptr, false);
      if (j.is_object()) {
        ApplyStatsDeltaJson(j, eventTotals, eventMaxCombo);
      }
    }
  }

  if (anyStatsEvents) {
    mt.runs = std::max({eventTotals.runs, lt.runs, rt.runs});
    mt.lines = std::max({eventTotals.lines, lt.lines, rt.lines});
    mt.pieces = std::max({eventTotals.pieces, lt.pieces, rt.pieces});
    mt.quads = std::max({eventTotals.quads, lt.quads, rt.quads});
    mt.spins = std::max({eventTotals.spins, lt.spins, rt.spins});
    mt.perfects = std::max({eventTotals.perfects, lt.perfects, rt.perfects});
    mt.sprints = std::max({eventTotals.sprints, lt.sprints, rt.sprints});
    mt.wins = std::max({eventTotals.wins, lt.wins, rt.wins});
    mt.doubles = std::max({eventTotals.doubles, lt.doubles, rt.doubles});
    mt.triples = std::max({eventTotals.triples, lt.triples, rt.triples});
    mt.tSpinDoubles =
        std::max({eventTotals.tSpinDoubles, lt.tSpinDoubles, rt.tSpinDoubles});
    mt.holds = std::max({eventTotals.holds, lt.holds, rt.holds});
    mt.drops = std::max({eventTotals.drops, lt.drops, rt.drops});
    mt.flips180 = std::max({eventTotals.flips180, lt.flips180, rt.flips180});
    mt.garbageCanceled = std::max(
        {eventTotals.garbageCanceled, lt.garbageCanceled, rt.garbageCanceled});
    mt.timeMs = std::max({eventTotals.timeMs, lt.timeMs, rt.timeMs});
    // High-water combo uses MAX across events, local, and remote.
    mt.combo = std::max({eventMaxCombo, lt.combo, rt.combo});
  } else {
    mt.runs = std::max(lt.runs, rt.runs);
    mt.lines = std::max(lt.lines, rt.lines);
    mt.pieces = std::max(lt.pieces, rt.pieces);
    mt.quads = std::max(lt.quads, rt.quads);
    mt.spins = std::max(lt.spins, rt.spins);
    mt.perfects = std::max(lt.perfects, rt.perfects);
    mt.combo = std::max(lt.combo, rt.combo);
    mt.sprints = std::max(lt.sprints, rt.sprints);
    mt.wins = std::max(lt.wins, rt.wins);
    mt.doubles = std::max(lt.doubles, rt.doubles);
    mt.triples = std::max(lt.triples, rt.triples);
    mt.tSpinDoubles = std::max(lt.tSpinDoubles, rt.tSpinDoubles);
    mt.holds = std::max(lt.holds, rt.holds);
    mt.drops = std::max(lt.drops, rt.drops);
    mt.flips180 = std::max(lt.flips180, rt.flips180);
    mt.garbageCanceled = std::max(lt.garbageCanceled, rt.garbageCanceled);
    mt.timeMs = std::max(lt.timeMs, rt.timeMs);
  }
  mt.unlockedBits[0] |= eventTotals.unlockedBits[0];
  mt.unlockedBits[1] |= eventTotals.unlockedBits[1];
  mt.SyncFromCounters();

  result.bytes = SerializeProfileBytes(result.profile);
  return result;
}

bool SaveMerge::ParseRecordsBytes(std::span<const uint8_t> bytes,
                                  RecordsBucketMap &outBuckets,
                                  uint64_t *outSavedUnixMs) {
  outBuckets.clear();
  const auto pkt = ParseTsavPacket(bytes, BinarySave::SaveKind::Records,
                                   kMaxRecordsBytes);
  if (!pkt) {
    return false;
  }
  BinarySave::Reader r(pkt->payload);
  uint16_t headerOrCount = 0;
  if (!r.ReadU16(headerOrCount)) {
    return false;
  }
  const bool hasRunMeta = (headerOrCount == kRecordsV2Marker);
  uint16_t bucketCount = headerOrCount;
  if (hasRunMeta && !r.ReadU16(bucketCount)) {
    return false;
  }
  if (bucketCount > 4096) {
    return false;
  }
  for (uint16_t b = 0; b < bucketCount; ++b) {
    uint8_t modeKey = 0;
    uint32_t subKey = 0;
    uint8_t count = 0;
    if (!r.ReadU8(modeKey) || !r.ReadU32(subKey) || !r.ReadU8(count) ||
        count > 10) {
      outBuckets.clear();
      return false;
    }
    std::vector<ScoreEntry> list;
    list.reserve(count);
    for (uint8_t i = 0; i < count; ++i) {
      int32_t score = 0;
      std::string date;
      std::string name;
      int32_t lines = 0;
      int32_t level = 0;
      int32_t durationMs = 0;
      if (!r.ReadI32(score) || !r.ReadString(date, 10) ||
          !r.ReadString(name, 32) || score < 0) {
        outBuckets.clear();
        return false;
      }
      if (hasRunMeta) {
        if (!r.ReadI32(lines) || !r.ReadI32(level) || !r.ReadI32(durationMs) ||
            lines < 0 || level < 0 || durationMs < 0) {
          outBuckets.clear();
          return false;
        }
      }
      list.emplace_back(score, std::move(date),
                        HighScoreManager::SanitizeTag(name), lines, level,
                        durationMs);
    }
    outBuckets[{modeKey, subKey}] = std::move(list);
  }
  if (!r.AtEnd()) {
    outBuckets.clear();
    return false;
  }
  if (outSavedUnixMs) {
    *outSavedUnixMs = pkt->savedUnixMs;
  }
  return true;
}

std::vector<uint8_t>
SaveMerge::SerializeRecordsBytes(const RecordsBucketMap &buckets,
                                 uint64_t savedUnixMs) {
  BinarySave::Writer w;
  w.WriteU16(kRecordsV2Marker);
  w.WriteU16(static_cast<uint16_t>(buckets.size()));
  for (const auto &[key, entries] : buckets) {
    w.WriteU8(key.first);
    w.WriteU32(key.second);
    const size_t count = std::min<size_t>(entries.size(), 10);
    w.WriteU8(static_cast<uint8_t>(count));
    for (size_t i = 0; i < count; ++i) {
      w.WriteI32(std::max(0, entries[i].score));
      w.WriteString(entries[i].date.size() > 10
                        ? entries[i].date.substr(0, 10)
                        : entries[i].date);
      w.WriteString(HighScoreManager::SanitizeTag(entries[i].name));
      w.WriteI32(std::max(0, entries[i].lines));
      w.WriteI32(std::max(0, entries[i].level));
      w.WriteI32(std::max(0, entries[i].durationMs));
    }
  }
  return BuildTsavPacket(BinarySave::SaveKind::Records, w.Data(), savedUnixMs);
}

std::optional<MergedRecordsResult> SaveMerge::MergeRecords(
    std::span<const uint8_t> localRecordsBytes, uint64_t localClearGen,
    int64_t localClearTs, std::span<const uint8_t> remoteRecordsBytes,
    uint64_t remoteClearGen, int64_t remoteClearTs) {
  RecordsBucketMap localBuckets;
  RecordsBucketMap remoteBuckets;
  const bool hasLocal = !localRecordsBytes.empty();
  const bool hasRemote = !remoteRecordsBytes.empty();
  if (hasLocal && !ParseRecordsBytes(localRecordsBytes, localBuckets)) {
    return std::nullopt;
  }
  if (hasRemote && !ParseRecordsBytes(remoteRecordsBytes, remoteBuckets)) {
    return std::nullopt;
  }
  if (!hasLocal && !hasRemote) {
    return std::nullopt;
  }

  MergedRecordsResult res;
  if (localClearGen > remoteClearGen) {
    res.buckets = std::move(localBuckets);
    res.clearGen = localClearGen;
    res.clearUpdatedMs = localClearTs;
  } else if (remoteClearGen > localClearGen) {
    res.buckets = std::move(remoteBuckets);
    res.clearGen = remoteClearGen;
    res.clearUpdatedMs = remoteClearTs;
  } else {
    res.clearGen = localClearGen;
    res.clearUpdatedMs = std::max(localClearTs, remoteClearTs);

    auto appendDedup = [](std::vector<ScoreEntry> &dst,
                          const std::vector<ScoreEntry> &src) {
      for (const auto &e : src) {
        const std::string cleanName = HighScoreManager::SanitizeTag(e.name);
        const bool dup = std::any_of(
            dst.begin(), dst.end(), [&](const ScoreEntry &existing) {
              return existing.score == e.score && existing.date == e.date &&
                     HighScoreManager::SanitizeTag(existing.name) ==
                         cleanName &&
                     existing.lines == e.lines && existing.level == e.level &&
                     existing.durationMs == e.durationMs;
            });
        if (!dup) {
          ScoreEntry copy = e;
          copy.name = cleanName;
          dst.push_back(std::move(copy));
        }
      }
    };

    for (const auto &[k, list] : localBuckets) {
      appendDedup(res.buckets[k], list);
    }
    for (const auto &[k, list] : remoteBuckets) {
      appendDedup(res.buckets[k], list);
    }
  }

  // Sort & clamp every bucket cleanly (Sprint ascending, all others descending).
  for (auto it = res.buckets.begin(); it != res.buckets.end();) {
    if (it->second.empty()) {
      it = res.buckets.erase(it);
      continue;
    }
    const bool ascending =
        (it->first.first == static_cast<uint8_t>(GameMode::Sprint));
    std::stable_sort(it->second.begin(), it->second.end(),
                     [ascending](const ScoreEntry &a, const ScoreEntry &b) {
                       return ascending ? a.score < b.score
                                        : a.score > b.score;
                     });
    if (it->second.size() > 10) {
      it->second.resize(10);
    }
    ++it;
  }

  res.bytes = SerializeRecordsBytes(res.buckets);
  return res;
}

std::vector<uint8_t>
SaveMerge::SerializeWinterBytes(const Seasonal::WinterSaveData &data,
                                uint64_t savedUnixMs) {
  BinarySave::Writer w;
  Seasonal::WinterSave::WritePayload(w, data);
  return BuildTsavPacket(BinarySave::SaveKind::Seasonal, w.Data(), savedUnixMs);
}

bool SaveMerge::ParseWinterBytes(std::span<const uint8_t> bytes,
                                 Seasonal::WinterSaveData &outData,
                                 uint64_t *outSavedUnixMs) {
  const auto pkt = ParseTsavPacket(bytes, BinarySave::SaveKind::Seasonal,
                                   kMaxWinterBytes);
  if (!pkt) {
    return false;
  }
  BinarySave::Reader r(pkt->payload);
  if (!Seasonal::WinterSave::ReadPayload(r, outData)) {
    return false;
  }
  if (outSavedUnixMs) {
    *outSavedUnixMs = pkt->savedUnixMs;
  }
  return true;
}

std::vector<SyncEventRecord>
SaveMerge::BuildWinterEvents(const Seasonal::WinterSaveData &data,
                             const Seasonal::WinterSyncState &sync,
                             int64_t nowUnixMs) {
  if (nowUnixMs <= 0) {
    nowUnixMs = CurrentUnixMs();
  }
  std::vector<SyncEventRecord> out;

  auto findEntityForUuid =
      [&](const Seasonal::WinterUuid &uuid) -> const Seasonal::SnowmanEntity * {
    for (const auto &sm : data.snowmen) {
      if (sm.syncUuid == uuid) {
        return &sm;
      }
    }
    for (const auto &sm : data.archivedSnowmen) {
      if (sm.syncUuid == uuid) {
        return &sm;
      }
    }
    return nullptr;
  };

  auto isActiveUuid = [&](const Seasonal::WinterUuid &uuid) -> bool {
    return std::any_of(data.snowmen.begin(), data.snowmen.end(),
                       [&](const Seasonal::SnowmanEntity &sm) {
                         return sm.syncUuid == uuid;
                       });
  };

  for (const auto &rec : sync.records) {
    if (Seasonal::IsZeroUuid(rec.uuid)) {
      continue;
    }
    const std::string uuidHex = Seasonal::UuidToHex(rec.uuid);

    if (rec.deletedTombstone) {
      nlohmann::json payload = {
          {"uuid", uuidHex},
          {"revision", rec.revision},
          {"updatedUnixMs", rec.updatedUnixMs},
          {"seasonYear", rec.seasonYear},
      };
      if (rec.geometryHash != 0) {
        payload["geometryHash"] = rec.geometryHash;
      }
      out.push_back(SyncEventRecord{
          "wt_" + uuidHex + "_r" + std::to_string(rec.revision),
          "winter_tombstone", payload.dump(), nowUnixMs});
      continue;
    }

    const auto *sm = findEntityForUuid(rec.uuid);
    if (!sm) {
      continue;
    }

    nlohmann::json partsArr = nlohmann::json::array();
    for (const auto &p : sm->parts) {
      partsArr.push_back({
          {"relX", p.relX},
          {"relY", p.relY},
          {"radius", p.radius},
      });
    }

    nlohmann::json accArr = nlohmann::json::array();
    std::vector<SyncEventRecord> overflowAccEvents;
    for (const auto &accRec : rec.accessories) {
      if (Seasonal::IsZeroUuid(accRec.uuid)) {
        continue;
      }
      const std::string accHex = Seasonal::UuidToHex(accRec.uuid);
      if (accRec.deletedTombstone) {
        nlohmann::json tPayload = {
            {"uuid", uuidHex},
            {"accUuid", accHex},
            {"revision", accRec.revision},
            {"updatedUnixMs", accRec.updatedUnixMs},
            {"seasonYear", rec.seasonYear},
        };
        out.push_back(SyncEventRecord{
            "wat_" + uuidHex + "_" + accHex + "_r" +
                std::to_string(accRec.revision),
            "winter_tombstone", tPayload.dump(), nowUnixMs});
      } else {
        nlohmann::json accJson = {
            {"uuid", accHex},
            {"sprite", accRec.sprite},
            {"relX", accRec.relX},
            {"relY", accRec.relY},
            {"scale", accRec.scale},
            {"rotation", accRec.rotation},
            {"flipX", accRec.flipX},
            {"revision", accRec.revision},
            {"updatedUnixMs", accRec.updatedUnixMs},
            {"deletedTombstone", false},
        };
        if (accArr.size() < 8) {
          accArr.push_back(std::move(accJson));
        } else {
          nlohmann::json singleAccPayload = {
              {"snowmanUuid", uuidHex},
              {"accessory", std::move(accJson)},
          };
          overflowAccEvents.push_back(SyncEventRecord{
              "wa_" + uuidHex + "_" + accHex + "_r" +
                  std::to_string(accRec.revision),
              "winter_acc", singleAccPayload.dump(), nowUnixMs});
        }
      }
    }

    nlohmann::json entityPayload = {
        {"uuid", uuidHex},
        {"name", sm->name},
        {"anchorXNorm", sm->anchorXNorm},
        {"parts", std::move(partsArr)},
        {"accessories", std::move(accArr)},
        {"revision", rec.revision},
        {"updatedUnixMs", rec.updatedUnixMs},
        {"deletedTombstone", false},
        {"active", isActiveUuid(rec.uuid)},
        {"archived", rec.archived},
        {"seasonYear", rec.seasonYear},
        {"archivedSeasonYear", rec.archivedSeasonYear},
    };
    out.push_back(SyncEventRecord{
        "we_" + uuidHex + "_r" + std::to_string(rec.revision),
        "winter_entity", entityPayload.dump(), nowUnixMs});
    for (auto &ov : overflowAccEvents) {
      out.push_back(std::move(ov));
    }
  }
  return out;
}

std::optional<MergedWinterResult> SaveMerge::MergeWinter(
    const Seasonal::WinterSaveData &localData,
    const Seasonal::WinterSyncState &localSync,
    std::span<const uint8_t> remoteWinterBytes,
    const std::vector<SyncEventRecord> &remoteEvents,
    const Seasonal::WinterSyncState *remoteSyncOverride, int64_t nowUnixMs) {
  if (nowUnixMs <= 0) {
    nowUnixMs = CurrentUnixMs();
  }

  Seasonal::WinterSaveData remoteData{};
  uint64_t remoteSavedMs = 0;
  if (!remoteWinterBytes.empty()) {
    if (!ParseWinterBytes(remoteWinterBytes, remoteData, &remoteSavedMs)) {
      return std::nullopt;
    }
  }

  Seasonal::WinterSyncState remoteSync{};
  if (remoteSyncOverride) {
    remoteSync = *remoteSyncOverride;
    // Also attach UUIDs onto remoteData snowmen if they are zero.
    for (size_t i = 0; i < remoteData.snowmen.size(); ++i) {
      auto &sm = remoteData.snowmen[i];
      if (Seasonal::IsZeroUuid(sm.syncUuid) && sm.id != 0) {
        for (const auto &rec : remoteSync.records) {
          if (!rec.deletedTombstone && rec.localId == sm.id) {
            sm.syncUuid = rec.uuid;
            break;
          }
        }
      }
    }
  } else {
    // Reconstruct remoteSync + missing entities from remoteEvents.
    remoteSync.seasonYear = remoteData.seasonYear;
    remoteSync.archivedSeasonYear = remoteData.archivedSeasonYear;

    struct EventEntityAccum {
      Seasonal::WinterSyncRecord rec;
      Seasonal::SnowmanEntity entity;
      bool hasEntityPayload = false;
      bool isActive = false;
    };
    std::map<std::string, EventEntityAccum> fromEvents;

    auto ensureEntry = [&](const Seasonal::WinterUuid &uuid) -> EventEntityAccum & {
      const std::string hex = Seasonal::UuidToHex(uuid);
      auto &entry = fromEvents[hex];
      if (Seasonal::IsZeroUuid(entry.rec.uuid)) {
        entry.rec.uuid = uuid;
        entry.rec.revision = 0;
        entry.entity.syncUuid = uuid;
      }
      return entry;
    };

    for (const auto &ev : remoteEvents) {
      const auto j = nlohmann::json::parse(ev.payloadJson, nullptr, false);
      if (!j.is_object()) {
        continue;
      }

      if (ev.kind == "winter_entity") {
        const auto uuidOpt =
            Seasonal::HexToUuid(j.value("uuid", std::string{}));
        if (!uuidOpt) {
          continue;
        }
        auto &entry = ensureEntry(*uuidOpt);
        const uint64_t rev = j.value("revision", uint64_t{1});
        const int64_t upd = j.value("updatedUnixMs", int64_t{0});
        const bool tomb = j.value("deletedTombstone", false);

        const bool newer =
            (rev > entry.rec.revision) ||
            (rev == entry.rec.revision && upd > entry.rec.updatedUnixMs) ||
            (rev == entry.rec.revision && upd == entry.rec.updatedUnixMs &&
             tomb && !entry.rec.deletedTombstone);
        if (newer) {
          entry.rec.revision = rev;
          entry.rec.updatedUnixMs = upd;
          entry.rec.deletedTombstone = tomb;
          entry.rec.archived = j.value("archived", false);
          entry.rec.seasonYear = j.value("seasonYear", remoteData.seasonYear);
          entry.rec.archivedSeasonYear =
              j.value("archivedSeasonYear", remoteData.archivedSeasonYear);
          entry.isActive = j.value("active", !entry.rec.deletedTombstone);

          entry.entity.name = j.value("name", std::string("Frosty"));
          entry.entity.anchorXNorm =
              std::clamp(j.value("anchorXNorm", 0.5f), 0.02f, 0.98f);
          entry.entity.parts.clear();
          if (j.contains("parts") && j["parts"].is_array()) {
            for (const auto &pj : j["parts"]) {
              if (pj.is_object() &&
                  entry.entity.parts.size() <
                      Seasonal::WinterSave::kMaxPartsPerSnowman) {
                Seasonal::SnowballPart part;
                part.relX = pj.value("relX", 0.0f);
                part.relY = pj.value("relY", 0.0f);
                part.radius = std::clamp(pj.value("radius", 20.0f), 4.0f, 96.0f);
                entry.entity.parts.push_back(part);
              }
            }
          }
          if (j.contains("geometryHash") &&
              j["geometryHash"].is_number_unsigned()) {
            entry.rec.geometryHash = j["geometryHash"].get<uint64_t>();
          } else {
            entry.rec.geometryHash =
                Seasonal::WinterSave::HashSnowmanGeometry(entry.entity);
          }
          entry.hasEntityPayload = true;
        }

        if (j.contains("accessories") && j["accessories"].is_array()) {
          for (const auto &aj : j["accessories"]) {
            if (!aj.is_object()) {
              continue;
            }
            const auto accUuidOpt =
                Seasonal::HexToUuid(aj.value("uuid", std::string{}));
            if (!accUuidOpt) {
              continue;
            }
            Seasonal::AccessorySyncRecord accRec;
            accRec.uuid = *accUuidOpt;
            accRec.sprite = aj.value("sprite", uint16_t{0});
            accRec.relX = aj.value("relX", 0.0f);
            accRec.relY = aj.value("relY", 0.0f);
            accRec.scale = aj.value("scale", 1.0f);
            accRec.rotation = aj.value("rotation", 0.0f);
            accRec.flipX = aj.value("flipX", false);
            accRec.revision = aj.value("revision", uint64_t{1});
            accRec.updatedUnixMs = aj.value("updatedUnixMs", int64_t{0});
            accRec.deletedTombstone = aj.value("deletedTombstone", false);

            bool foundAcc = false;
            for (auto &existingAcc : entry.rec.accessories) {
              if (existingAcc.uuid == accRec.uuid) {
                foundAcc = true;
                const bool accNewer =
                    (accRec.revision > existingAcc.revision) ||
                    (accRec.revision == existingAcc.revision &&
                     accRec.updatedUnixMs > existingAcc.updatedUnixMs) ||
                    (accRec.revision == existingAcc.revision &&
                     accRec.updatedUnixMs == existingAcc.updatedUnixMs &&
                     accRec.deletedTombstone && !existingAcc.deletedTombstone);
                if (accNewer) {
                  existingAcc = accRec;
                }
                break;
              }
            }
            if (!foundAcc) {
              entry.rec.accessories.push_back(accRec);
            }
          }
        }
      } else if (ev.kind == "winter_acc") {
        const auto uuidOpt =
            Seasonal::HexToUuid(j.value("snowmanUuid", std::string{}));
        if (!uuidOpt || !j.contains("accessory") || !j["accessory"].is_object()) {
          continue;
        }
        const auto &aj = j["accessory"];
        const auto accUuidOpt =
            Seasonal::HexToUuid(aj.value("uuid", std::string{}));
        if (!accUuidOpt) {
          continue;
        }
        auto &entry = ensureEntry(*uuidOpt);
        Seasonal::AccessorySyncRecord accRec;
        accRec.uuid = *accUuidOpt;
        accRec.sprite = aj.value("sprite", uint16_t{0});
        accRec.relX = aj.value("relX", 0.0f);
        accRec.relY = aj.value("relY", 0.0f);
        accRec.scale = aj.value("scale", 1.0f);
        accRec.rotation = aj.value("rotation", 0.0f);
        accRec.flipX = aj.value("flipX", false);
        accRec.revision = aj.value("revision", uint64_t{1});
        accRec.updatedUnixMs = aj.value("updatedUnixMs", int64_t{0});
        accRec.deletedTombstone = aj.value("deletedTombstone", false);

        bool foundAcc = false;
        for (auto &existingAcc : entry.rec.accessories) {
          if (existingAcc.uuid == accRec.uuid) {
            foundAcc = true;
            const bool accNewer =
                (accRec.revision > existingAcc.revision) ||
                (accRec.revision == existingAcc.revision &&
                 accRec.updatedUnixMs > existingAcc.updatedUnixMs) ||
                (accRec.revision == existingAcc.revision &&
                 accRec.updatedUnixMs == existingAcc.updatedUnixMs &&
                 accRec.deletedTombstone && !existingAcc.deletedTombstone);
            if (accNewer) {
              existingAcc = accRec;
            }
            break;
          }
        }
        if (!foundAcc) {
          entry.rec.accessories.push_back(accRec);
        }
      } else if (ev.kind == "winter_tombstone") {
        const auto uuidOpt =
            Seasonal::HexToUuid(j.value("uuid", std::string{}));
        if (!uuidOpt) {
          continue;
        }
        auto &entry = ensureEntry(*uuidOpt);
        const uint64_t rev = j.value("revision", uint64_t{1});
        const int64_t upd = j.value("updatedUnixMs", int64_t{0});

        if (j.contains("accUuid") && j["accUuid"].is_string()) {
          const auto accUuidOpt =
              Seasonal::HexToUuid(j["accUuid"].get<std::string>());
          if (!accUuidOpt) {
            continue;
          }
          bool foundAcc = false;
          for (auto &existingAcc : entry.rec.accessories) {
            if (existingAcc.uuid == *accUuidOpt) {
              foundAcc = true;
              if (rev > existingAcc.revision ||
                  (rev == existingAcc.revision &&
                   upd >= existingAcc.updatedUnixMs)) {
                existingAcc.revision = rev;
                existingAcc.updatedUnixMs = upd;
                existingAcc.deletedTombstone = true;
              }
              break;
            }
          }
          if (!foundAcc) {
            Seasonal::AccessorySyncRecord tomb;
            tomb.uuid = *accUuidOpt;
            tomb.revision = rev;
            tomb.updatedUnixMs = upd;
            tomb.deletedTombstone = true;
            entry.rec.accessories.push_back(tomb);
          }
        } else {
          if (rev > entry.rec.revision ||
              (rev == entry.rec.revision && upd >= entry.rec.updatedUnixMs)) {
            entry.rec.revision = rev;
            entry.rec.updatedUnixMs = upd;
            entry.rec.deletedTombstone = true;
            entry.isActive = false;
            entry.rec.archived = false;
            if (j.contains("geometryHash") &&
                j["geometryHash"].is_number_unsigned()) {
              entry.rec.geometryHash = j["geometryHash"].get<uint64_t>();
            }
          }
        }
      }
    }

    // Build synthetic remoteData & remoteSync combining remoteWinterBytes and event state.
    if (!fromEvents.empty()) {
      Seasonal::WinterSaveData eventAugmentedData = remoteData;
      eventAugmentedData.snowmen.clear();
      eventAugmentedData.archivedSnowmen.clear();

      // Keep track of remote snowmen already matched to events (including
      // tombstoned ones) so stale copies in remoteData.snowmen are not
      // resurrected under a synthetic DeterministicLegacyUuid.
      std::unordered_set<std::string> matchedLegacyKeys;
      std::unordered_set<uint64_t> tombstonedGeometryHashes;
      for (const auto &[hex, entry] : fromEvents) {
        (void)hex;
        Seasonal::WinterSyncRecord rec = entry.rec;
        if (entry.hasEntityPayload) {
          matchedLegacyKeys.insert(
              entry.entity.name + ":" +
              std::to_string(std::llround(entry.entity.anchorXNorm * 1000.0f)));
        }
        if (rec.deletedTombstone && rec.geometryHash != 0) {
          tombstonedGeometryHashes.insert(rec.geometryHash);
        }
        if (!rec.deletedTombstone && entry.hasEntityPayload) {
          Seasonal::SnowmanEntity sm = entry.entity;
          // Preserve original localId from remoteData if geometry matches so IDs stay aligned.
          for (const auto &rs : remoteData.snowmen) {
            if (rs.name == sm.name &&
                std::abs(rs.anchorXNorm - sm.anchorXNorm) < 0.002f &&
                rs.parts.size() == sm.parts.size()) {
              sm.id = rs.id;
              rec.localId = rs.id;
              break;
            }
          }
          for (const auto &accRec : rec.accessories) {
            if (!accRec.deletedTombstone &&
                accRec.sprite <
                    static_cast<uint16_t>(WinterSprite::Count) &&
                sm.accessories.size() <
                    Seasonal::WinterSave::kMaxAccessoriesPerSnowman) {
              sm.accessories.push_back(Seasonal::AccessoryAttachment{
                  static_cast<WinterSprite>(accRec.sprite),
                  accRec.relX,
                  accRec.relY,
                  accRec.scale,
                  accRec.rotation,
                  accRec.flipX,
                  accRec.uuid,
              });
            }
          }
          if (entry.isActive) {
            eventAugmentedData.snowmen.push_back(sm);
          }
          if (rec.archived) {
            eventAugmentedData.archivedSnowmen.push_back(sm);
          }
        }
        remoteSync.records.push_back(std::move(rec));
      }

      // Preserve any snowmen present in raw remoteData without matching events.
      for (size_t i = 0; i < remoteData.snowmen.size(); ++i) {
        auto sm = remoteData.snowmen[i];
        const std::string legacyKey =
            sm.name + ":" +
            std::to_string(std::llround(sm.anchorXNorm * 1000.0f));
        const uint64_t geomHash =
            Seasonal::WinterSave::HashSnowmanGeometry(sm);
        if (matchedLegacyKeys.contains(legacyKey) ||
            (geomHash != 0 && tombstonedGeometryHashes.contains(geomHash))) {
          continue;
        }
        sm.syncUuid = DeterministicLegacyUuid(sm, i, false);
        if (fromEvents.contains(Seasonal::UuidToHex(sm.syncUuid))) {
          continue;
        }
        for (size_t j = 0; j < sm.accessories.size(); ++j) {
          if (Seasonal::IsZeroUuid(sm.accessories[j].syncUuid)) {
            sm.accessories[j].syncUuid =
                DeterministicLegacyAccUuid(sm.syncUuid, sm.accessories[j], j);
          }
        }
        eventAugmentedData.snowmen.push_back(std::move(sm));
      }
      remoteData = std::move(eventAugmentedData);
    } else {
      // No events at all: assign deterministic legacy UUIDs to remoteData snowmen.
      for (size_t i = 0; i < remoteData.snowmen.size(); ++i) {
        auto &sm = remoteData.snowmen[i];
        if (Seasonal::IsZeroUuid(sm.syncUuid)) {
          sm.syncUuid = DeterministicLegacyUuid(sm, i, false);
        }
        for (size_t j = 0; j < sm.accessories.size(); ++j) {
          if (Seasonal::IsZeroUuid(sm.accessories[j].syncUuid)) {
            sm.accessories[j].syncUuid =
                DeterministicLegacyAccUuid(sm.syncUuid, sm.accessories[j], j);
          }
        }
      }
      for (size_t i = 0; i < remoteData.archivedSnowmen.size(); ++i) {
        auto &sm = remoteData.archivedSnowmen[i];
        if (Seasonal::IsZeroUuid(sm.syncUuid)) {
          sm.syncUuid = DeterministicLegacyUuid(sm, i, true);
        }
        for (size_t j = 0; j < sm.accessories.size(); ++j) {
          if (Seasonal::IsZeroUuid(sm.accessories[j].syncUuid)) {
            sm.accessories[j].syncUuid =
                DeterministicLegacyAccUuid(sm.syncUuid, sm.accessories[j], j);
          }
        }
      }
    }
  }

  MergedWinterResult merged;
  merged.data = Seasonal::WinterSave::Merge(
      localData, localSync, remoteData, remoteSync, merged.sync, nowUnixMs);
  merged.bytes = SerializeWinterBytes(merged.data);
  return merged;
}

bool SaveMerge::ParseCheckpointSummary(std::span<const uint8_t> bytes,
                                       SyncCheckpointSummary &outSummary) {
  const auto pkt = ParseTsavPacket(bytes, BinarySave::SaveKind::RunCheckpoint,
                                   kMaxCheckpointBytes);
  if (!pkt) {
    return false;
  }
  BinarySave::Reader r(pkt->payload);
  uint8_t savedMode = 0, startLevel = 0;
  uint16_t targetLines = 0;
  uint32_t seed = 0;
  int32_t score = 0, lines = 0, pieces = 0, comboCount = 0, bestCombo = 0,
          spins = 0, perfects = 0, quads = 0, totalAttack = 0,
          finesseFaults = 0;
  bool difficult = false, canSwap = false, rotated = false;
  uint8_t type = 0, rotation = 0, rawX = 0, rawY = 0, rawHeld = 0;
  double elapsed = 0.0;

  if (!r.ReadU8(savedMode) || !r.ReadU32(seed) || !r.ReadU8(startLevel) ||
      !r.ReadU16(targetLines) || savedMode > static_cast<uint8_t>(GameMode::Daily) ||
      !r.ReadI32(score) || !r.ReadI32(lines) || !r.ReadI32(pieces) ||
      !r.ReadI32(comboCount) || !r.ReadI32(bestCombo) || !r.ReadI32(spins) ||
      !r.ReadI32(perfects) || !r.ReadI32(quads) || !r.ReadI32(totalAttack) ||
      !r.ReadI32(finesseFaults) || !r.ReadBool(difficult) ||
      !r.ReadU8(type) || !r.ReadU8(rotation) || !r.ReadU8(rawX) ||
      !r.ReadU8(rawY) || !r.ReadU8(rawHeld) || !r.ReadBool(canSwap) ||
      !r.ReadBool(rotated) || !r.ReadF64(elapsed)) {
    return false;
  }
  if (!std::isfinite(elapsed) || elapsed < 0.0) {
    return false;
  }

  outSummary.mode = static_cast<GameMode>(savedMode);
  outSummary.score = std::max(0, score);
  outSummary.lines = std::max(0, lines);
  outSummary.level = static_cast<int>(startLevel) + std::max(0, lines) / 10;
  outSummary.elapsedMs = static_cast<int>(std::llround(elapsed * 1000.0));
  outSummary.savedUnixMs = static_cast<int64_t>(pkt->savedUnixMs);
  outSummary.sha256 = Platform::Sha256Hex(bytes);
  return true;
}

std::optional<SyncConflict> SaveMerge::DetectCheckpointConflict(
    std::string_view slotKey, std::span<const uint8_t> localBytes,
    uint64_t lastSyncedRevision, uint64_t remoteRevision,
    std::string_view remoteSha256, std::span<const uint8_t> remoteBytes) {
  if (localBytes.empty() || remoteBytes.empty()) {
    return std::nullopt;
  }
  const std::string localSha = Platform::Sha256Hex(localBytes);
  const std::string actualRemoteSha = Platform::Sha256Hex(remoteBytes);
  if (!remoteSha256.empty() && remoteSha256 != actualRemoteSha) {
    return std::nullopt;
  }
  if (localSha == actualRemoteSha) {
    return std::nullopt;
  }
  if (remoteRevision <= lastSyncedRevision) {
    return std::nullopt;
  }

  SyncCheckpointSummary localSum;
  SyncCheckpointSummary remoteSum;
  if (!ParseCheckpointSummary(localBytes, localSum) ||
      !ParseCheckpointSummary(remoteBytes, remoteSum)) {
    return std::nullopt;
  }

  SyncConflict conflict;
  conflict.slotKey = std::string(slotKey);
  conflict.local = std::move(localSum);
  conflict.remote = std::move(remoteSum);
  conflict.remoteRevision = remoteRevision;
  conflict.remoteSha256 = actualRemoteSha;
  conflict.localBytes.assign(localBytes.begin(), localBytes.end());
  conflict.remoteBytes.assign(remoteBytes.begin(), remoteBytes.end());
  return conflict;
}

bool SaveMerge::ParseReplaySummary(std::span<const uint8_t> bytes,
                                   ReplaySummaryInfo &outSummary) {
  const auto pkt =
      ParseTsavPacket(bytes, BinarySave::SaveKind::Replay, kMaxReplayBytes);
  if (!pkt) {
    return false;
  }
  BinarySave::Reader r(pkt->payload);
  uint8_t modeInt = 0, startLevel = 0;
  uint16_t targetLines = 0, delay = 0, rate = 0, sdf = 0;
  int32_t finalScore = 0, finalLines = 0, elapsedMs = 0;
  uint32_t seed = 0, spanCount = 0;
  std::string playerName;
  if (!r.ReadU8(modeInt) || !r.ReadU32(seed) || !r.ReadU8(startLevel) ||
      !r.ReadU16(targetLines) || !r.ReadU16(delay) || !r.ReadU16(rate) ||
      !r.ReadU16(sdf) || !r.ReadI32(finalScore) || !r.ReadI32(finalLines) ||
      !r.ReadI32(elapsedMs) || !r.ReadString(playerName, 32) ||
      !r.ReadU32(spanCount)) {
    return false;
  }
  if (modeInt > static_cast<uint8_t>(GameMode::Daily) || spanCount == 0 ||
      spanCount > 500000u) {
    return false;
  }

  uint32_t totalTicks = 0;
  for (uint32_t i = 0; i < spanCount; ++i) {
    uint32_t ticks = 0;
    uint16_t pressed = 0, held = 0;
    if (!r.ReadVarU32(ticks) || !r.ReadU16(pressed) || !r.ReadU16(held) ||
        ticks == 0 || ticks > 3600000u || pressed >= (1u << ActionCount) ||
        held >= (1u << ActionCount)) {
      return false;
    }
    totalTicks += ticks;
  }
  if (!r.AtEnd()) {
    return false;
  }

  outSummary.mode = static_cast<GameMode>(modeInt);
  outSummary.targetLines = targetLines;
  outSummary.finalScore = finalScore;
  outSummary.finalLines = finalLines;
  outSummary.elapsedMs = elapsedMs;
  outSummary.totalTicks = totalTicks;
  return true;
}

std::optional<std::vector<uint8_t>>
SaveMerge::MergeBestReplay(std::span<const uint8_t> localReplayBytes,
                           std::span<const uint8_t> remoteReplayBytes,
                           bool isSprint) {
  ReplaySummaryInfo localInfo{};
  ReplaySummaryInfo remoteInfo{};
  const bool localOk =
      !localReplayBytes.empty() && ParseReplaySummary(localReplayBytes, localInfo);
  const bool remoteOk = !remoteReplayBytes.empty() &&
                        ParseReplaySummary(remoteReplayBytes, remoteInfo);

  if (!localOk && !remoteOk) {
    return std::nullopt;
  }
  if (localOk && !remoteOk) {
    return std::vector<uint8_t>(localReplayBytes.begin(), localReplayBytes.end());
  }
  if (!localOk && remoteOk) {
    return std::vector<uint8_t>(remoteReplayBytes.begin(),
                                remoteReplayBytes.end());
  }

  bool remoteBetter = false;
  if (isSprint) {
    const int localMs = localInfo.elapsedMs > 0
                            ? localInfo.elapsedMs
                            : std::numeric_limits<int>::max();
    const int remoteMs = remoteInfo.elapsedMs > 0
                             ? remoteInfo.elapsedMs
                             : std::numeric_limits<int>::max();
    remoteBetter = (remoteMs < localMs);
  } else {
    if (remoteInfo.finalScore != localInfo.finalScore) {
      remoteBetter = (remoteInfo.finalScore > localInfo.finalScore);
    } else {
      remoteBetter = (remoteInfo.finalLines > localInfo.finalLines);
    }
  }

  const auto &winner = remoteBetter ? remoteReplayBytes : localReplayBytes;
  return std::vector<uint8_t>(winner.begin(), winner.end());
}

} // namespace Online
