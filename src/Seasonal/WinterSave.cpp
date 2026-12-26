#include "WinterSave.h"
#include "Core/BinarySave.h"
#include "PlatformCrypto.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <random>
#include <system_error>
#include <unordered_set>

namespace Seasonal {
  namespace {
    constexpr uint32_t kMaxWinterSaveBytes = 256u * 1024u;
    constexpr uint32_t kMaxWinterSyncBytes = 512u * 1024u;
    constexpr uint32_t kWinterSyncMagic = 0x5753594Eu; // "WSYN"
    constexpr size_t kMaxTrackedSyncRecords = 512u;

    int64_t NowUnixMs() {
      return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
             .count();
    }

    uint64_t Fnv1a64Step(uint64_t h, uint64_t v) noexcept {
      for (int i = 0; i < 8; ++i) {
        h ^= static_cast<uint8_t>((v >> (i * 8)) & 0xFFu);
        h *= 1099511628211ULL;
      }
      return h;
    }

    uint64_t HashSnowmanGeometry(const SnowmanEntity &sm) noexcept {
      uint64_t h = 14695981039346656037ULL;
      h = Fnv1a64Step(h, static_cast<uint64_t>(sm.name.size()));
      for (unsigned char c : sm.name) {
        h ^= c;
        h *= 1099511628211ULL;
      }
      const auto qAnchor = static_cast<int64_t>(std::llround(sm.anchorXNorm * 1000.0f));
      h = Fnv1a64Step(h, static_cast<uint64_t>(qAnchor));
      h = Fnv1a64Step(h, static_cast<uint64_t>(sm.parts.size()));
      for (const auto &p : sm.parts) {
        h = Fnv1a64Step(h, static_cast<uint64_t>(std::llround(p.relX * 100.0f)));
        h = Fnv1a64Step(h, static_cast<uint64_t>(std::llround(p.relY * 100.0f)));
        h = Fnv1a64Step(h, static_cast<uint64_t>(std::llround(p.radius * 100.0f)));
      }
      return h;
    }

    bool ApproxEqual(float a, float b, float eps = 1e-3f) noexcept {
      return std::abs(a - b) <= eps;
    }

    bool AccessoryMatchesContent(const AccessorySyncRecord &rec,
                                 const AccessoryAttachment &acc) noexcept {
      return rec.sprite == static_cast<uint16_t>(acc.sprite) &&
             ApproxEqual(rec.relX, acc.relX) && ApproxEqual(rec.relY, acc.relY) &&
             ApproxEqual(rec.scale, acc.scale) &&
             ApproxEqual(rec.rotation, acc.rotation) && rec.flipX == acc.flipX;
    }

    bool AccessoryMatchesApproxPos(const AccessorySyncRecord &rec,
                                   const AccessoryAttachment &acc) noexcept {
      return rec.sprite == static_cast<uint16_t>(acc.sprite) &&
             ApproxEqual(rec.relX, acc.relX, 2.0f) &&
             ApproxEqual(rec.relY, acc.relY, 2.0f);
    }

    void WriteSnowman(BinarySave::Writer &w, const SnowmanEntity &sm) {
      w.WriteU32(sm.id);
      w.WriteString(sm.name);
      w.WriteF64(static_cast<double>(sm.anchorXNorm));
      const uint16_t partCount = static_cast<uint16_t>(
                                   std::min<size_t>(sm.parts.size(), WinterSave::kMaxPartsPerSnowman));
      w.WriteU16(partCount);
      for (uint16_t i = 0; i < partCount; ++i) {
        const auto &p = sm.parts[i];
        w.WriteF64(static_cast<double>(p.relX));
        w.WriteF64(static_cast<double>(p.relY));
        w.WriteF64(static_cast<double>(p.radius));
      }
      const uint16_t accCount = static_cast<uint16_t>(std::min<size_t>(
          sm.accessories.size(), WinterSave::kMaxAccessoriesPerSnowman));
      w.WriteU16(accCount);
      for (uint16_t i = 0; i < accCount; ++i) {
        const auto &a = sm.accessories[i];
        w.WriteU16(static_cast<uint16_t>(a.sprite));
        w.WriteF64(static_cast<double>(a.relX));
        w.WriteF64(static_cast<double>(a.relY));
        w.WriteF64(static_cast<double>(a.scale));
        w.WriteF64(static_cast<double>(a.rotation));
        w.WriteBool(a.flipX);
      }
    }

    bool ReadSnowman(BinarySave::Reader &r, SnowmanEntity &out) {
      double ax = 0.5;
      uint16_t partCount = 0;
      if (!r.ReadU32(out.id) || !r.ReadString(out.name, 64) ||
          !r.ReadF64(ax) || !r.ReadU16(partCount) ||
          partCount > WinterSave::kMaxPartsPerSnowman) {
        return false;
      }
      if (!std::isfinite(ax)) {
        return false;
      }
      out.anchorXNorm = static_cast<float>(std::clamp(ax, 0.02, 0.98));
      out.parts.resize(partCount);
      for (uint16_t i = 0; i < partCount; ++i) {
        double rx = 0.0, ry = 0.0, rad = 16.0;
        if (!r.ReadF64(rx) || !r.ReadF64(ry) || !r.ReadF64(rad) ||
            !std::isfinite(rx) || !std::isfinite(ry) || !std::isfinite(rad) ||
            rad < 4.0 || rad > 96.0) {
          return false;
        }
        out.parts[i].relX = static_cast<float>(std::clamp(rx, -200.0, 200.0));
        out.parts[i].relY = static_cast<float>(std::clamp(ry, -20.0, 320.0));
        out.parts[i].radius = static_cast<float>(rad);
      }
      uint16_t accCount = 0;
      if (!r.ReadU16(accCount) || accCount > WinterSave::kMaxAccessoriesPerSnowman) {
        return false;
      }
      out.accessories.resize(accCount);
      for (uint16_t i = 0; i < accCount; ++i) {
        uint16_t sp = 0;
        double rx = 0.0, ry = 0.0, sc = 1.0, rot = 0.0;
        bool flip = false;
        if (!r.ReadU16(sp) || sp >= static_cast<uint16_t>(WinterSprite::Count) ||
            !r.ReadF64(rx) || !r.ReadF64(ry) || !r.ReadF64(sc) ||
            !r.ReadF64(rot) || !r.ReadBool(flip) || !std::isfinite(rx) ||
            !std::isfinite(ry) || !std::isfinite(sc) || !std::isfinite(rot)) {
          return false;
        }
        out.accessories[i] = {static_cast<WinterSprite>(sp),
                              static_cast<float>(std::clamp(rx, -200.0, 200.0)),
                              static_cast<float>(std::clamp(ry, -40.0, 360.0)),
                              static_cast<float>(std::clamp(sc, 0.25, 3.0)),
                              static_cast<float>(rot), flip
                             };
      }
      return true;
    }

    WinterSyncRecord *FindRecordByUuid(WinterSyncState &sync,
                                       const WinterUuid &uuid) {
      if (IsZeroUuid(uuid)) {
        return nullptr;
      }
      for (auto &rec : sync.records) {
        if (rec.uuid == uuid) {
          return &rec;
        }
      }
      return nullptr;
    }

    const WinterSyncRecord *FindRecordByUuid(const WinterSyncState &sync,
        const WinterUuid &uuid) {
      if (IsZeroUuid(uuid)) {
        return nullptr;
      }
      for (const auto &rec : sync.records) {
        if (rec.uuid == uuid) {
          return &rec;
        }
      }
      return nullptr;
    }

    void ApplySyncMetadataToSnowmen(std::vector<SnowmanEntity> &list,
                                    const WinterSyncState &sync,
                                    bool isArchivedList) {
      std::vector<SnowmanEntity> filtered;
      filtered.reserve(list.size());
      for (auto &sm : list) {
        const WinterSyncRecord *matched = nullptr;
        if (!IsZeroUuid(sm.syncUuid)) {
          matched = FindRecordByUuid(sync, sm.syncUuid);
        } else {
          const uint64_t gh = HashSnowmanGeometry(sm);
          if (!isArchivedList && sm.id != 0) {
            for (const auto &rec : sync.records) {
              if (!rec.deletedTombstone && rec.localId == sm.id &&
                  (rec.geometryHash == 0 || rec.geometryHash == gh)) {
                matched = &rec;
                break;
              }
            }
          }
          if (!matched) {
            for (const auto &rec : sync.records) {
              if (!rec.deletedTombstone && rec.geometryHash == gh) {
                matched = &rec;
                break;
              }
            }
          }
          if (!matched && isArchivedList) {
            for (const auto &rec : sync.records) {
              if (rec.archived && rec.geometryHash == gh) {
                matched = &rec;
                break;
              }
            }
          }
          if (!matched && sm.id != 0) {
            for (const auto &rec : sync.records) {
              if (!rec.deletedTombstone && rec.localId == sm.id) {
                matched = &rec;
                break;
              }
            }
          }
        }

        if (matched && matched->deletedTombstone) {
          continue;
        }

        if (matched) {
          sm.syncUuid = matched->uuid;
          std::vector<AccessoryAttachment> filteredAcc;
          filteredAcc.reserve(sm.accessories.size());
          std::vector<bool> usedRecAcc(matched->accessories.size(), false);
          for (auto &acc : sm.accessories) {
            const AccessorySyncRecord *matchedAcc = nullptr;
            if (!IsZeroUuid(acc.syncUuid)) {
              for (size_t i = 0; i < matched->accessories.size(); ++i) {
                if (!usedRecAcc[i] && matched->accessories[i].uuid == acc.syncUuid) {
                  matchedAcc = &matched->accessories[i];
                  usedRecAcc[i] = true;
                  break;
                }
              }
            } else {
              for (size_t i = 0; i < matched->accessories.size(); ++i) {
                if (!usedRecAcc[i] && !matched->accessories[i].deletedTombstone &&
                    AccessoryMatchesContent(matched->accessories[i], acc)) {
                  matchedAcc = &matched->accessories[i];
                  usedRecAcc[i] = true;
                  break;
                }
              }
              if (!matchedAcc) {
                for (size_t i = 0; i < matched->accessories.size(); ++i) {
                  if (!usedRecAcc[i] && !matched->accessories[i].deletedTombstone &&
                      AccessoryMatchesApproxPos(matched->accessories[i], acc)) {
                    matchedAcc = &matched->accessories[i];
                    usedRecAcc[i] = true;
                    break;
                  }
                }
              }
            }
            if (matchedAcc && matchedAcc->deletedTombstone) {
              continue;
            }
            if (matchedAcc) {
              acc.syncUuid = matchedAcc->uuid;
            }
            filteredAcc.push_back(std::move(acc));
          }
          sm.accessories = std::move(filteredAcc);
        }
        filtered.push_back(std::move(sm));
      }
      list = std::move(filtered);
    }

    struct SyncPrecedence {
      uint64_t revision = 0;
      int64_t updatedUnixMs = 0;
      bool deletedTombstone = false;
    };

    bool PrecedenceWins(const SyncPrecedence &candidate,
                        const SyncPrecedence &incumbent) noexcept {
      if (candidate.revision != incumbent.revision) {
        return candidate.revision > incumbent.revision;
      }
      if (candidate.updatedUnixMs != incumbent.updatedUnixMs) {
        return candidate.updatedUnixMs > incumbent.updatedUnixMs;
      }
      return candidate.deletedTombstone && !incumbent.deletedTombstone;
    }

    void PruneOldestTombstones(WinterSyncState &sync) {
      if (sync.records.size() <= kMaxTrackedSyncRecords) {
        return;
      }
      std::sort(sync.records.begin(), sync.records.end(),
      [](const WinterSyncRecord & a, const WinterSyncRecord & b) {
        if (a.deletedTombstone != b.deletedTombstone) {
          return !a.deletedTombstone; // keep active records first
        }
        if (a.updatedUnixMs != b.updatedUnixMs) {
          return a.updatedUnixMs > b.updatedUnixMs;
        }
        return a.revision > b.revision;
      });
      sync.records.resize(kMaxTrackedSyncRecords);
    }

  } // namespace

  WinterUuid GenerateWinterUuid() {
    WinterUuid u{};
    if (!Platform::RandomBytes(u)) {
      std::random_device rd;
      for (uint8_t &b : u) {
        b = static_cast<uint8_t>(rd() & 0xFFu);
      }
    }
    u[6] = static_cast<uint8_t>((u[6] & 0x0Fu) | 0x40u);
    u[8] = static_cast<uint8_t>((u[8] & 0x3Fu) | 0x80u);
    if (IsZeroUuid(u)) {
      u[0] = 1;
    }
    return u;
  }

  bool IsZeroUuid(const WinterUuid &u) noexcept {
    return std::all_of(u.begin(), u.end(), [](uint8_t b) {
      return b == 0;
    });
  }

  std::string UuidToHex(const WinterUuid &u) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(32);
    for (size_t i = 0; i < 16; ++i) {
      out[i * 2] = kHex[(u[i] >> 4) & 0x0Fu];
      out[i * 2 + 1] = kHex[u[i] & 0x0Fu];
    }
    return out;
  }

  std::optional<WinterUuid> HexToUuid(std::string_view hex) {
    if (hex.size() != 32) {
      return std::nullopt;
    }
    auto nibble = [](char c) -> int {
      if (c >= '0' && c <= '9') {
        return c - '0';
      }
      if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
      }
      if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
      }
      return -1;
    };
    WinterUuid out{};
    for (size_t i = 0; i < 16; ++i) {
      const int hi = nibble(hex[i * 2]);
      const int lo = nibble(hex[i * 2 + 1]);
      if (hi < 0 || lo < 0) {
        return std::nullopt;
      }
      out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return out;
  }

  uint64_t WinterSave::HashSnowmanGeometry(const SnowmanEntity &sm) noexcept {
  return ::Seasonal::HashSnowmanGeometry(sm);
}

void WinterSave::WritePayload(BinarySave::Writer &w, const WinterSaveData &data) {
    w.Reserve(2048);
    w.WriteU16(WinterSaveData::kSchemaVersion);
    w.WriteI32(data.seasonYear);
    w.WriteI64(data.lastSimUnixMs);
    w.WriteU32(data.unlockedAccessoriesMask | SnowmanSystem::kAccBasicMask);
    w.WriteU32(data.easterEggMask);
    w.WriteI32(data.lastChristmasCelebratedYear);
    w.WriteI32(data.lastNewYearCelebratedYear);
    w.WriteI32(data.archivedSeasonYear);
    w.WriteU16(static_cast<uint16_t>(SnowSimulation::kFloorBins));
    for (float h : data.floorHeightPx) {
      const uint16_t q = static_cast<uint16_t>(
                           std::clamp(std::lround(h * 100.0f), 0L, 9600L));
      w.WriteU16(q);
    }
    const uint16_t smCount = static_cast<uint16_t>(
                               std::min<size_t>(data.snowmen.size(), kMaxSavedSnowmen));
    w.WriteU16(smCount);
    for (uint16_t i = 0; i < smCount; ++i) {
      WriteSnowman(w, data.snowmen[i]);
    }
    const uint16_t archCount = static_cast<uint16_t>(
                                 std::min<size_t>(data.archivedSnowmen.size(), kMaxSavedSnowmen));
    w.WriteU16(archCount);
    for (uint16_t i = 0; i < archCount; ++i) {
      WriteSnowman(w, data.archivedSnowmen[i]);
    }
  }

  bool WinterSave::ReadPayload(BinarySave::Reader &r, WinterSaveData &outData) {
    WinterSaveData data;
    uint16_t ver = 0;
    uint16_t binCount = 0;
    uint16_t smCount = 0;
    uint16_t archCount = 0;
    if (!r.ReadU16(ver) || ver != WinterSaveData::kSchemaVersion ||
        !r.ReadI32(data.seasonYear) || !r.ReadI64(data.lastSimUnixMs) ||
        !r.ReadU32(data.unlockedAccessoriesMask) ||
        !r.ReadU32(data.easterEggMask) ||
        !r.ReadI32(data.lastChristmasCelebratedYear) ||
        !r.ReadI32(data.lastNewYearCelebratedYear) ||
        !r.ReadI32(data.archivedSeasonYear) || !r.ReadU16(binCount) ||
        binCount != SnowSimulation::kFloorBins) {
      return false;
    }
    data.unlockedAccessoriesMask |= SnowmanSystem::kAccBasicMask;

    for (size_t i = 0; i < SnowSimulation::kFloorBins; ++i) {
      uint16_t q = 0;
      if (!r.ReadU16(q)) {
        return false;
      }
      data.floorHeightPx[i] =
        std::min(96.0f, static_cast<float>(q) * 0.01f);
    }
    if (!r.ReadU16(smCount) || smCount > kMaxSavedSnowmen) {
      return false;
    }
    data.snowmen.resize(smCount);
    for (uint16_t i = 0; i < smCount; ++i) {
      if (!ReadSnowman(r, data.snowmen[i])) {
        return false;
      }
    }
    if (!r.ReadU16(archCount) || archCount > kMaxSavedSnowmen) {
      return false;
    }
    data.archivedSnowmen.resize(archCount);
    for (uint16_t i = 0; i < archCount; ++i) {
      if (!ReadSnowman(r, data.archivedSnowmen[i])) {
        return false;
      }
    }
    if (!r.AtEnd()) {
      return false;
    }
    outData = std::move(data);
    return true;
  }

  bool WinterSave::LoadSyncState(const std::filesystem::path &directory,
                                 WinterSyncState &outSync) {
    outSync = WinterSyncState{};
    if (directory.empty()) {
      return false;
    }
    const auto file = directory / "winter-sync.tsav";
    const auto packet = BinarySave::ReadFile(
                          file, BinarySave::SaveKind::Seasonal, kMaxWinterSyncBytes, true);
    if (!packet) {
      return false;
    }
    BinarySave::Reader r(packet->payload);
    uint32_t magic = 0;
    uint16_t ver = 0;
    uint32_t recCount = 0;
    WinterSyncState state;
    if (!r.ReadU32(magic) || magic != kWinterSyncMagic || !r.ReadU16(ver) ||
        ver != WinterSyncState::kSchemaVersion || !r.ReadI32(state.seasonYear) ||
        !r.ReadI32(state.archivedSeasonYear) || !r.ReadU32(recCount) ||
        recCount > kMaxTrackedSyncRecords) {
      return false;
    }
    state.records.resize(recCount);
    for (uint32_t i = 0; i < recCount; ++i) {
      auto &rec = state.records[i];
      uint16_t accCount = 0;
      if (!r.ReadU32(rec.localId) || !r.ReadBytes(rec.uuid) ||
          !r.ReadU64(rec.revision) || !r.ReadI64(rec.updatedUnixMs) ||
          !r.ReadBool(rec.deletedTombstone) || !r.ReadBool(rec.archived) ||
          !r.ReadI32(rec.seasonYear) || !r.ReadI32(rec.archivedSeasonYear) ||
          !r.ReadU64(rec.geometryHash) || !r.ReadU16(accCount) ||
          accCount > 128u) {
        return false;
      }
      rec.accessories.resize(accCount);
      for (uint16_t j = 0; j < accCount; ++j) {
        auto &acc = rec.accessories[j];
        double rx = 0.0, ry = 0.0, sc = 1.0, rot = 0.0;
        if (!r.ReadBytes(acc.uuid) || !r.ReadU16(acc.sprite) ||
            !r.ReadF64(rx) || !r.ReadF64(ry) || !r.ReadF64(sc) ||
            !r.ReadF64(rot) || !r.ReadBool(acc.flipX) ||
            !r.ReadU64(acc.revision) || !r.ReadI64(acc.updatedUnixMs) ||
            !r.ReadBool(acc.deletedTombstone) || !std::isfinite(rx) ||
            !std::isfinite(ry) || !std::isfinite(sc) || !std::isfinite(rot)) {
          return false;
        }
        acc.relX = static_cast<float>(rx);
        acc.relY = static_cast<float>(ry);
        acc.scale = static_cast<float>(sc);
        acc.rotation = static_cast<float>(rot);
      }
    }
    if (!r.AtEnd()) {
      return false;
    }
    outSync = std::move(state);
    return true;
  }

  bool WinterSave::SaveSyncState(const std::filesystem::path &directory,
                                 const WinterSyncState &sync) {
    if (directory.empty()) {
      return false;
    }
    WinterSyncState bounded = sync;
    PruneOldestTombstones(bounded);

    BinarySave::Writer w;
    w.Reserve(1024);
    w.WriteU32(kWinterSyncMagic);
    w.WriteU16(WinterSyncState::kSchemaVersion);
    w.WriteI32(bounded.seasonYear);
    w.WriteI32(bounded.archivedSeasonYear);
    w.WriteU32(static_cast<uint32_t>(bounded.records.size()));
    for (const auto &rec : bounded.records) {
      w.WriteU32(rec.localId);
      w.WriteBytes(rec.uuid);
      w.WriteU64(rec.revision);
      w.WriteI64(rec.updatedUnixMs);
      w.WriteBool(rec.deletedTombstone);
      w.WriteBool(rec.archived);
      w.WriteI32(rec.seasonYear);
      w.WriteI32(rec.archivedSeasonYear);
      w.WriteU64(rec.geometryHash);
      const uint16_t accCount = static_cast<uint16_t>(
                                  std::min<size_t>(rec.accessories.size(), 128u));
      w.WriteU16(accCount);
      for (uint16_t j = 0; j < accCount; ++j) {
        const auto &acc = rec.accessories[j];
        w.WriteBytes(acc.uuid);
        w.WriteU16(acc.sprite);
        w.WriteF64(static_cast<double>(acc.relX));
        w.WriteF64(static_cast<double>(acc.relY));
        w.WriteF64(static_cast<double>(acc.scale));
        w.WriteF64(static_cast<double>(acc.rotation));
        w.WriteBool(acc.flipX);
        w.WriteU64(acc.revision);
        w.WriteI64(acc.updatedUnixMs);
        w.WriteBool(acc.deletedTombstone);
      }
    }
    return BinarySave::WriteFile(directory / "winter-sync.tsav",
                                 BinarySave::SaveKind::Seasonal, w.Data(), true);
  }

  bool WinterSave::Load(const std::filesystem::path &directory,
                        WinterSaveData &outData) {
    WinterSyncState unusedSync;
    return LoadWithSync(directory, outData, unusedSync);
  }

  bool WinterSave::LoadWithSync(const std::filesystem::path &directory,
                                WinterSaveData &outData,
                                WinterSyncState &outSync) {
    outData = WinterSaveData{};
    outSync = WinterSyncState{};
    if (directory.empty()) {
      return false;
    }
    (void)LoadSyncState(directory, outSync);
    const auto file = directory / "winter.tsav";
    const auto packet = BinarySave::ReadFile(
                          file, BinarySave::SaveKind::Seasonal, kMaxWinterSaveBytes, true);
    if (!packet) {
      return false;
    }
    BinarySave::Reader r(packet->payload);
    if (!ReadPayload(r, outData)) {
      return false;
    }
    ApplySyncMetadataToSnowmen(outData.snowmen, outSync, false);
    ApplySyncMetadataToSnowmen(outData.archivedSnowmen, outSync, true);
    ReconcileSyncState(outData, outSync,
                       outData.lastSimUnixMs > 0 ? outData.lastSimUnixMs
                       : NowUnixMs());
    return true;
  }

  bool WinterSave::Save(const std::filesystem::path &directory,
                        const WinterSaveData &data) {
    if (directory.empty()) {
      return false;
    }
    WinterSyncState sync;
    (void)LoadSyncState(directory, sync);
    WinterSaveData mutableCopy = data;
    return SaveWithSync(directory, mutableCopy, sync);
  }

  bool WinterSave::SaveWithSync(
    const std::filesystem::path &directory, WinterSaveData &data,
    WinterSyncState &sync, std::span<const WinterUuid> explicitDeletedSnowmen,
    std::span<const std::pair<WinterUuid, WinterUuid>>
    explicitDeletedAccessories) {
    if (directory.empty()) {
      return false;
    }
    const int64_t nowMs = NowUnixMs();
    ReconcileSyncState(data, sync, nowMs, explicitDeletedSnowmen,
                       explicitDeletedAccessories);

    BinarySave::Writer w;
    WritePayload(w, data);
    const bool wroteMain = BinarySave::WriteFile(
                             directory / "winter.tsav", BinarySave::SaveKind::Seasonal, w.Data(),
                             true);
    if (!wroteMain) {
      return false;
    }
    (void)SaveSyncState(directory, sync);
    return true;
  }

  bool WinterSave::Remove(const std::filesystem::path &directory) {
    if (directory.empty()) {
      return false;
    }
    const int64_t nowMs = NowUnixMs();
    WinterSyncState sync;
    const bool hadSync = LoadSyncState(directory, sync);

    // If winter.tsav existed without winter-sync.tsav, capture its snowmen as
    // UUIDs first so tombstones propagate if another device still has them.
    if (!hadSync) {
      WinterSaveData existingData;
      const auto packet = BinarySave::ReadFile(
                            directory / "winter.tsav", BinarySave::SaveKind::Seasonal,
                            kMaxWinterSaveBytes, true);
      if (packet) {
        BinarySave::Reader r(packet->payload);
        if (ReadPayload(r, existingData)) {
          ReconcileSyncState(existingData, sync, nowMs);
        }
      }
    }

    bool anyRecords = !sync.records.empty();
    for (auto &rec : sync.records) {
      if (!rec.deletedTombstone) {
        rec.deletedTombstone = true;
        rec.localId = 0;
        rec.archived = false;
        rec.revision += 1;
        rec.updatedUnixMs = nowMs;
      }
      for (auto &acc : rec.accessories) {
        if (!acc.deletedTombstone) {
          acc.deletedTombstone = true;
          acc.revision += 1;
          acc.updatedUnixMs = nowMs;
        }
      }
    }
    if (anyRecords) {
      (void)SaveSyncState(directory, sync);
    }

    std::error_code ec;
    const auto file = directory / "winter.tsav";
    std::filesystem::remove(file, ec);
    std::filesystem::remove(BinarySave::BackupPath(file), ec);
    return true;
  }

  void WinterSave::ReconcileSyncState(
    WinterSaveData &data, WinterSyncState &sync, int64_t nowUnixMs,
    std::span<const WinterUuid> explicitDeletedSnowmen,
    std::span<const std::pair<WinterUuid, WinterUuid>>
    explicitDeletedAccessories) {
    if (nowUnixMs <= 0) {
      nowUnixMs = NowUnixMs();
    }

    // 1. Apply explicit snowman tombstones first.
    for (const auto &delUuid : explicitDeletedSnowmen) {
      if (IsZeroUuid(delUuid)) {
        continue;
      }
      std::erase_if(data.snowmen, [&](const SnowmanEntity & sm) {
        return sm.syncUuid == delUuid;
      });
      std::erase_if(data.archivedSnowmen, [&](const SnowmanEntity & sm) {
        return sm.syncUuid == delUuid;
      });
      if (auto *rec = FindRecordByUuid(sync, delUuid)) {
        if (!rec->deletedTombstone) {
          rec->deletedTombstone = true;
          rec->localId = 0;
          rec->archived = false;
          rec->revision += 1;
          rec->updatedUnixMs = nowUnixMs;
        }
        for (auto &acc : rec->accessories) {
          if (!acc.deletedTombstone) {
            acc.deletedTombstone = true;
            acc.revision += 1;
            acc.updatedUnixMs = nowUnixMs;
          }
        }
      } else {
        WinterSyncRecord tomb;
        tomb.uuid = delUuid;
        tomb.revision = 2;
        tomb.updatedUnixMs = nowUnixMs;
        tomb.deletedTombstone = true;
        tomb.seasonYear = data.seasonYear;
        sync.records.push_back(std::move(tomb));
      }
    }

    // 2. Apply explicit accessory tombstones.
    for (const auto &[smUuid, accUuid] : explicitDeletedAccessories) {
      if (IsZeroUuid(smUuid) || IsZeroUuid(accUuid)) {
        continue;
      }
      for (auto &sm : data.snowmen) {
        if (sm.syncUuid == smUuid) {
          std::erase_if(sm.accessories, [&](const AccessoryAttachment & a) {
            return a.syncUuid == accUuid;
          });
        }
      }
      for (auto &sm : data.archivedSnowmen) {
        if (sm.syncUuid == smUuid) {
          std::erase_if(sm.accessories, [&](const AccessoryAttachment & a) {
            return a.syncUuid == accUuid;
          });
        }
      }
      if (auto *rec = FindRecordByUuid(sync, smUuid)) {
        bool foundAcc = false;
        for (auto &accRec : rec->accessories) {
          if (accRec.uuid == accUuid) {
            foundAcc = true;
            if (!accRec.deletedTombstone) {
              accRec.deletedTombstone = true;
              accRec.revision += 1;
              accRec.updatedUnixMs = nowUnixMs;
              rec->revision += 1;
              rec->updatedUnixMs = nowUnixMs;
            }
            break;
          }
        }
        if (!foundAcc) {
          AccessorySyncRecord tomb;
          tomb.uuid = accUuid;
          tomb.revision = 2;
          tomb.updatedUnixMs = nowUnixMs;
          tomb.deletedTombstone = true;
          rec->accessories.push_back(tomb);
          rec->revision += 1;
          rec->updatedUnixMs = nowUnixMs;
        }
      }
    }

    // 3. Filter any entities/accessories already tombstoned in sync state.
    ApplySyncMetadataToSnowmen(data.snowmen, sync, false);
    ApplySyncMetadataToSnowmen(data.archivedSnowmen, sync, true);

    std::unordered_set<std::string> seenRecordHexes;
    std::unordered_set<std::string> seenArchivedHexes;

    auto reconcileAccessories = [&](WinterSyncRecord & rec, SnowmanEntity & sm,
    bool isNewRecord, bool canDeleteMissing) {
      bool recMutated = false;
      std::vector<bool> matchedAccIndices(rec.accessories.size(), false);
      for (auto &acc : sm.accessories) {
        AccessorySyncRecord *accRec = nullptr;
        if (!IsZeroUuid(acc.syncUuid)) {
          for (size_t i = 0; i < rec.accessories.size(); ++i) {
            if (!matchedAccIndices[i] && rec.accessories[i].uuid == acc.syncUuid) {
              accRec = &rec.accessories[i];
              matchedAccIndices[i] = true;
              break;
            }
          }
        }
        if (!accRec) {
          for (size_t i = 0; i < rec.accessories.size(); ++i) {
            if (!matchedAccIndices[i] && !rec.accessories[i].deletedTombstone &&
                AccessoryMatchesContent(rec.accessories[i], acc)) {
              accRec = &rec.accessories[i];
              matchedAccIndices[i] = true;
              break;
            }
          }
        }
        if (!accRec) {
          for (size_t i = 0; i < rec.accessories.size(); ++i) {
            if (!matchedAccIndices[i] && !rec.accessories[i].deletedTombstone &&
                AccessoryMatchesApproxPos(rec.accessories[i], acc)) {
              accRec = &rec.accessories[i];
              matchedAccIndices[i] = true;
              break;
            }
          }
        }

        if (!accRec) {
          if (IsZeroUuid(acc.syncUuid)) {
            acc.syncUuid = GenerateWinterUuid();
          }
          AccessorySyncRecord fresh;
          fresh.uuid = acc.syncUuid;
          fresh.sprite = static_cast<uint16_t>(acc.sprite);
          fresh.relX = acc.relX;
          fresh.relY = acc.relY;
          fresh.scale = acc.scale;
          fresh.rotation = acc.rotation;
          fresh.flipX = acc.flipX;
          fresh.revision = 1;
          fresh.updatedUnixMs = nowUnixMs;
          fresh.deletedTombstone = false;
          rec.accessories.push_back(fresh);
          matchedAccIndices.push_back(true);
          if (!isNewRecord) {
            recMutated = true;
          }
        } else {
          acc.syncUuid = accRec->uuid;
          if (accRec->deletedTombstone) {
            // Should have been filtered already; keep tombstone intact.
            continue;
          }
          if (!AccessoryMatchesContent(*accRec, acc)) {
            accRec->sprite = static_cast<uint16_t>(acc.sprite);
            accRec->relX = acc.relX;
            accRec->relY = acc.relY;
            accRec->scale = acc.scale;
            accRec->rotation = acc.rotation;
            accRec->flipX = acc.flipX;
            accRec->revision += 1;
            accRec->updatedUnixMs = nowUnixMs;
            recMutated = true;
          }
        }
      }

      if (canDeleteMissing) {
        for (size_t i = 0; i < rec.accessories.size(); ++i) {
          if (i < matchedAccIndices.size() && !matchedAccIndices[i] &&
              !rec.accessories[i].deletedTombstone) {
            rec.accessories[i].deletedTombstone = true;
            rec.accessories[i].revision += 1;
            rec.accessories[i].updatedUnixMs = nowUnixMs;
            recMutated = true;
          }
        }
      }

      if (recMutated) {
        rec.revision += 1;
        rec.updatedUnixMs = nowUnixMs;
      }
    };

    // 4. Reconcile active snowmen.
    for (auto &sm : data.snowmen) {
      WinterSyncRecord *rec = nullptr;
      if (!IsZeroUuid(sm.syncUuid)) {
        rec = FindRecordByUuid(sync, sm.syncUuid);
      } else if (sm.id != 0) {
        for (auto &cand : sync.records) {
          if (!cand.deletedTombstone && cand.localId == sm.id &&
              !seenRecordHexes.contains(UuidToHex(cand.uuid))) {
            rec = &cand;
            break;
          }
        }
      }

      const uint64_t gHash = HashSnowmanGeometry(sm);
      if (!rec) {
        if (IsZeroUuid(sm.syncUuid)) {
          sm.syncUuid = GenerateWinterUuid();
        }
        WinterSyncRecord fresh;
        fresh.localId = sm.id;
        fresh.uuid = sm.syncUuid;
        fresh.revision = 1;
        fresh.updatedUnixMs = nowUnixMs;
        fresh.deletedTombstone = false;
        fresh.archived = false;
        fresh.seasonYear = data.seasonYear;
        fresh.geometryHash = gHash;
        sync.records.push_back(std::move(fresh));
        rec = &sync.records.back();
        reconcileAccessories(*rec, sm, true, true);
      } else {
        sm.syncUuid = rec->uuid;
        if (rec->geometryHash != gHash) {
          rec->geometryHash = gHash;
          rec->revision += 1;
          rec->updatedUnixMs = nowUnixMs;
        }
        rec->localId = sm.id;
        rec->seasonYear = data.seasonYear;
        reconcileAccessories(*rec, sm, false, true);
      }
      seenRecordHexes.insert(UuidToHex(rec->uuid));
    }

    // 5. Reconcile archived snowmen.
    for (auto &sm : data.archivedSnowmen) {
      WinterSyncRecord *rec = nullptr;
      if (!IsZeroUuid(sm.syncUuid)) {
        rec = FindRecordByUuid(sync, sm.syncUuid);
      } else {
        const uint64_t gHash = HashSnowmanGeometry(sm);
        for (auto &cand : sync.records) {
          if (!cand.deletedTombstone && cand.geometryHash == gHash &&
              !seenArchivedHexes.contains(UuidToHex(cand.uuid))) {
            rec = &cand;
            break;
          }
        }
      }

      const uint64_t gHash = HashSnowmanGeometry(sm);
      if (!rec) {
        if (IsZeroUuid(sm.syncUuid)) {
          sm.syncUuid = GenerateWinterUuid();
        }
        WinterSyncRecord fresh;
        fresh.localId = 0;
        fresh.uuid = sm.syncUuid;
        fresh.revision = 1;
        fresh.updatedUnixMs = nowUnixMs;
        fresh.deletedTombstone = false;
        fresh.archived = true;
        fresh.seasonYear = data.seasonYear;
        fresh.archivedSeasonYear = data.archivedSeasonYear;
        fresh.geometryHash = gHash;
        sync.records.push_back(std::move(fresh));
        rec = &sync.records.back();
        reconcileAccessories(*rec, sm, true, true);
      } else {
        sm.syncUuid = rec->uuid;
        rec->archived = true;
        rec->archivedSeasonYear = data.archivedSeasonYear;
        const std::string hex = UuidToHex(rec->uuid);
        const bool alsoActive = seenRecordHexes.contains(hex);
        if (!alsoActive) {
          rec->localId = 0;
          if (rec->geometryHash != gHash) {
            rec->geometryHash = gHash;
            rec->revision += 1;
            rec->updatedUnixMs = nowUnixMs;
          }
          reconcileAccessories(*rec, sm, false, true);
        } else {
          reconcileAccessories(*rec, sm, false, false);
        }
      }
      const std::string hex = UuidToHex(rec->uuid);
      seenRecordHexes.insert(hex);
      seenArchivedHexes.insert(hex);
    }

    // 6. Any previously active record no longer in active OR archived becomes a tombstone.
    for (auto &rec : sync.records) {
      const std::string hex = UuidToHex(rec.uuid);
      if (!seenArchivedHexes.contains(hex)) {
        rec.archived = false;
      }
      if (!rec.deletedTombstone && !seenRecordHexes.contains(hex)) {
        rec.deletedTombstone = true;
        rec.localId = 0;
        rec.archived = false;
        rec.revision += 1;
        rec.updatedUnixMs = nowUnixMs;
        for (auto &acc : rec.accessories) {
          if (!acc.deletedTombstone) {
            acc.deletedTombstone = true;
            acc.revision += 1;
            acc.updatedUnixMs = nowUnixMs;
          }
        }
      }
    }

    sync.seasonYear = data.seasonYear;
    sync.archivedSeasonYear = data.archivedSeasonYear;
    PruneOldestTombstones(sync);
  }

  void WinterSave::SyncSeasonArchive(WinterSaveData &data, int activeSeasonYear) {
    WinterSyncState transientSync;
    SyncSeasonArchive(data, transientSync, activeSeasonYear, NowUnixMs());
  }

  void WinterSave::SyncSeasonArchive(WinterSaveData &data, WinterSyncState &sync,
                                     int activeSeasonYear, int64_t nowUnixMs) {
    if (nowUnixMs <= 0) {
      nowUnixMs = NowUnixMs();
    }
    // Ensure tombstoned snowmen never get restored across seasonal transitions.
    ApplySyncMetadataToSnowmen(data.snowmen, sync, false);
    ApplySyncMetadataToSnowmen(data.archivedSnowmen, sync, true);

    if (data.seasonYear == activeSeasonYear) {
      return;
    }

    if (!data.snowmen.empty()) {
      ReconcileSyncState(data, sync, nowUnixMs);
      data.archivedSnowmen = data.snowmen;
      data.archivedSeasonYear = data.seasonYear;
    } else if (!data.archivedSnowmen.empty()) {
      data.snowmen = data.archivedSnowmen;
    }
    data.seasonYear = activeSeasonYear;
    ReconcileSyncState(data, sync, nowUnixMs);
  }

  WinterSaveData WinterSave::Merge(const WinterSaveData &localData,
                                   const WinterSyncState &localSync,
                                   const WinterSaveData &remoteData,
                                   const WinterSyncState &remoteSync,
                                   WinterSyncState &outMergedSync,
                                   int64_t nowUnixMs) {
    if (nowUnixMs <= 0) {
      nowUnixMs = NowUnixMs();
    }

    WinterSaveData localCopy = localData;
    WinterSyncState localSyncCopy = localSync;
    ReconcileSyncState(localCopy, localSyncCopy,
                       localCopy.lastSimUnixMs > 0 ? localCopy.lastSimUnixMs
                       : nowUnixMs);

    WinterSaveData remoteCopy = remoteData;
    WinterSyncState remoteSyncCopy = remoteSync;
    ReconcileSyncState(remoteCopy, remoteSyncCopy,
                       remoteCopy.lastSimUnixMs > 0 ? remoteCopy.lastSimUnixMs
                       : nowUnixMs);

    WinterSaveData merged{};
    merged.seasonYear = std::max(localCopy.seasonYear, remoteCopy.seasonYear);
    merged.archivedSeasonYear =
      std::max(localCopy.archivedSeasonYear, remoteCopy.archivedSeasonYear);
    merged.lastSimUnixMs =
      std::max(localCopy.lastSimUnixMs, remoteCopy.lastSimUnixMs);
    merged.unlockedAccessoriesMask =
      localCopy.unlockedAccessoriesMask | remoteCopy.unlockedAccessoriesMask |
      SnowmanSystem::kAccBasicMask;
    merged.easterEggMask = localCopy.easterEggMask | remoteCopy.easterEggMask;
    merged.lastChristmasCelebratedYear =
      std::max(localCopy.lastChristmasCelebratedYear,
               remoteCopy.lastChristmasCelebratedYear);
    merged.lastNewYearCelebratedYear =
      std::max(localCopy.lastNewYearCelebratedYear,
               remoteCopy.lastNewYearCelebratedYear);
    merged.floorHeightPx =
      (remoteCopy.lastSimUnixMs > localCopy.lastSimUnixMs)
      ? remoteCopy.floorHeightPx
      : localCopy.floorHeightPx;

    struct SideEntityInfo {
      const WinterSyncRecord *rec = nullptr;
      const SnowmanEntity *activeSm = nullptr;
      const SnowmanEntity *archivedSm = nullptr;
    };
    std::map<std::string, std::pair<SideEntityInfo, SideEntityInfo>> byUuid;

    auto populateSide = [&](const WinterSaveData & d, const WinterSyncState & s,
    bool isRemote) {
      for (const auto &rec : s.records) {
        if (IsZeroUuid(rec.uuid)) {
          continue;
        }
        auto &entry = byUuid[UuidToHex(rec.uuid)];
        SideEntityInfo &side = isRemote ? entry.second : entry.first;
        side.rec = &rec;
      }
      for (const auto &sm : d.snowmen) {
        if (IsZeroUuid(sm.syncUuid)) {
          continue;
        }
        auto &entry = byUuid[UuidToHex(sm.syncUuid)];
        SideEntityInfo &side = isRemote ? entry.second : entry.first;
        side.activeSm = &sm;
      }
      for (const auto &sm : d.archivedSnowmen) {
        if (IsZeroUuid(sm.syncUuid)) {
          continue;
        }
        auto &entry = byUuid[UuidToHex(sm.syncUuid)];
        SideEntityInfo &side = isRemote ? entry.second : entry.first;
        side.archivedSm = &sm;
      }
    };
    populateSide(localCopy, localSyncCopy, false);
    populateSide(remoteCopy, remoteSyncCopy, true);

    outMergedSync = WinterSyncState{};
    outMergedSync.seasonYear = merged.seasonYear;
    outMergedSync.archivedSeasonYear = merged.archivedSeasonYear;

    struct ActiveCandidate {
      SnowmanEntity entity;
      uint64_t revision = 0;
      int64_t updatedUnixMs = 0;
      size_t syncRecordIndex = 0;
    };
    std::vector<ActiveCandidate> activeCandidates;
    std::vector<SnowmanEntity> archivedCandidates;

    for (const auto &[hex, sides] : byUuid) {
      (void)hex;
      const SideEntityInfo &loc = sides.first;
      const SideEntityInfo &rem = sides.second;

      const bool hasLoc = (loc.rec != nullptr);
      const bool hasRem = (rem.rec != nullptr);
      if (!hasLoc && !hasRem) {
        continue;
      }

      bool remoteWins = false;
      if (hasLoc && hasRem) {
        const SyncPrecedence lp{loc.rec->revision, loc.rec->updatedUnixMs,
                                loc.rec->deletedTombstone};
        const SyncPrecedence rp{rem.rec->revision, rem.rec->updatedUnixMs,
                                rem.rec->deletedTombstone};
        remoteWins = PrecedenceWins(rp, lp);
      } else if (hasRem) {
        remoteWins = true;
      }

      const WinterSyncRecord *winRec = remoteWins ? rem.rec : loc.rec;
      const WinterSyncRecord *loseRec = remoteWins ? loc.rec : rem.rec;

      // Merge accessory records per accessory uuid.
      std::map<std::string, std::pair<const AccessorySyncRecord *,
          const AccessorySyncRecord *>>
          accByUuid;
      if (winRec) {
        for (const auto &a : winRec->accessories) {
          if (!IsZeroUuid(a.uuid)) {
            accByUuid[UuidToHex(a.uuid)].first = &a;
          }
        }
      }
      if (loseRec) {
        for (const auto &a : loseRec->accessories) {
          if (!IsZeroUuid(a.uuid)) {
            accByUuid[UuidToHex(a.uuid)].second = &a;
          }
        }
      }

      WinterSyncRecord mergedRec = *winRec;
      mergedRec.accessories.clear();
      std::vector<AccessoryAttachment> mergedAccessories;

      for (const auto &[accHex, accPair] : accByUuid) {
        (void)accHex;
        const AccessorySyncRecord *aWin = accPair.first;
        const AccessorySyncRecord *aLose = accPair.second;
        const AccessorySyncRecord *chosenAcc = nullptr;
        if (aWin && aLose) {
          const SyncPrecedence p1{aWin->revision, aWin->updatedUnixMs,
                                  aWin->deletedTombstone};
          const SyncPrecedence p2{aLose->revision, aLose->updatedUnixMs,
                                  aLose->deletedTombstone};
          chosenAcc = PrecedenceWins(p2, p1) ? aLose : aWin;
        } else {
          chosenAcc = aWin ? aWin : aLose;
        }
        if (!chosenAcc) {
          continue;
        }
        AccessorySyncRecord finalAcc = *chosenAcc;
        if (winRec->deletedTombstone && !finalAcc.deletedTombstone) {
          finalAcc.deletedTombstone = true;
          finalAcc.revision = std::max(finalAcc.revision + 1, winRec->revision);
          finalAcc.updatedUnixMs = std::max(finalAcc.updatedUnixMs, winRec->updatedUnixMs);
        }
        mergedRec.accessories.push_back(finalAcc);
        if (!winRec->deletedTombstone && !finalAcc.deletedTombstone &&
            mergedAccessories.size() < kMaxAccessoriesPerSnowman) {
          AccessoryAttachment att{
            static_cast<WinterSprite>(finalAcc.sprite),
            finalAcc.relX,
            finalAcc.relY,
            finalAcc.scale,
            finalAcc.rotation,
            finalAcc.flipX,
            finalAcc.uuid,
          };
          mergedAccessories.push_back(std::move(att));
        }
      }

      if (winRec->deletedTombstone) {
        mergedRec.localId = 0;
        mergedRec.archived = false;
        outMergedSync.records.push_back(std::move(mergedRec));
        continue;
      }

      const SideEntityInfo &winSide = remoteWins ? rem : loc;
      const SideEntityInfo &loseSide = remoteWins ? loc : rem;
      const SnowmanEntity *baseEntity = winSide.activeSm
                                        ? winSide.activeSm
                                        : (winSide.archivedSm
                                           ? winSide.archivedSm
                                           : (loseSide.activeSm
                                              ? loseSide.activeSm
                                              : loseSide.archivedSm));
      if (!baseEntity) {
        continue;
      }

      SnowmanEntity mergedSm = *baseEntity;
      mergedSm.syncUuid = mergedRec.uuid;
      mergedSm.accessories = std::move(mergedAccessories);

      const bool isActive =
        (winSide.activeSm != nullptr) ||
        (!winSide.archivedSm && loseSide.activeSm != nullptr);
      const bool isArchived =
        (winSide.archivedSm != nullptr) || (loseSide.archivedSm != nullptr);

      mergedRec.archived = isArchived;
      mergedRec.geometryHash = HashSnowmanGeometry(mergedSm);
      const size_t recIdx = outMergedSync.records.size();
      outMergedSync.records.push_back(std::move(mergedRec));

      if (isActive) {
        activeCandidates.push_back(ActiveCandidate{
          mergedSm, outMergedSync.records[recIdx].revision,
          outMergedSync.records[recIdx].updatedUnixMs, recIdx});
      }
      if (isArchived) {
        SnowmanEntity archSm = mergedSm;
        archSm.id = 0;
        archivedCandidates.push_back(std::move(archSm));
      }
    }

    std::stable_sort(
      activeCandidates.begin(), activeCandidates.end(),
    [](const ActiveCandidate & a, const ActiveCandidate & b) {
      if (a.entity.id != b.entity.id) {
        return a.entity.id < b.entity.id;
      }
      return a.revision > b.revision;
    });
    if (activeCandidates.size() > kMaxSavedSnowmen) {
      std::stable_sort(
        activeCandidates.begin(), activeCandidates.end(),
      [](const ActiveCandidate & a, const ActiveCandidate & b) {
        if (a.revision != b.revision) {
          return a.revision > b.revision;
        }
        return a.updatedUnixMs > b.updatedUnixMs;
      });
      activeCandidates.resize(kMaxSavedSnowmen);
    }

    uint32_t nextLocalId = 1;
    for (auto &cand : activeCandidates) {
      cand.entity.id = nextLocalId;
      outMergedSync.records[cand.syncRecordIndex].localId = nextLocalId;
      ++nextLocalId;
      merged.snowmen.push_back(std::move(cand.entity));
    }

    if (archivedCandidates.size() > kMaxSavedSnowmen) {
      archivedCandidates.resize(kMaxSavedSnowmen);
    }
    uint32_t nextArchId = 1;
    for (auto &arch : archivedCandidates) {
      arch.id = nextArchId++;
      merged.archivedSnowmen.push_back(std::move(arch));
    }

    PruneOldestTombstones(outMergedSync);
    return merged;
  }

} // namespace Seasonal
