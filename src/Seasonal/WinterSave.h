#pragma once

#include "Core/BinarySave.h"
#include "Seasonal/SnowSimulation.h"
#include "Seasonal/SnowmanSystem.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Seasonal {

struct WinterSaveData {
  static constexpr uint16_t kSchemaVersion = 1;

  int32_t seasonYear = 2026;
  int64_t lastSimUnixMs = 0;
  uint32_t unlockedAccessoriesMask = SnowmanSystem::kAccBasicMask;
  uint32_t easterEggMask = 0;
  int32_t lastChristmasCelebratedYear = 0;
  int32_t lastNewYearCelebratedYear = 0;

  std::array<float, SnowSimulation::kFloorBins> floorHeightPx{};
  std::vector<SnowmanEntity> snowmen;
  std::vector<SnowmanEntity> archivedSnowmen;
  int32_t archivedSeasonYear = 0;
};

struct AccessorySyncRecord {
  WinterUuid uuid{};
  uint16_t sprite = 0;
  float relX = 0.0f;
  float relY = 0.0f;
  float scale = 1.0f;
  float rotation = 0.0f;
  bool flipX = false;
  uint64_t revision = 1;
  int64_t updatedUnixMs = 0;
  bool deletedTombstone = false;
};

struct WinterSyncRecord {
  uint32_t localId = 0;
  WinterUuid uuid{};
  uint64_t revision = 1;
  int64_t updatedUnixMs = 0;
  bool deletedTombstone = false;
  bool archived = false;
  int32_t seasonYear = 0;
  int32_t archivedSeasonYear = 0;
  uint64_t geometryHash = 0;
  std::vector<AccessorySyncRecord> accessories;
};

struct WinterSyncState {
  static constexpr uint16_t kSchemaVersion = 1;

  int32_t seasonYear = 0;
  int32_t archivedSeasonYear = 0;
  std::vector<WinterSyncRecord> records;
};

[[nodiscard]] WinterUuid GenerateWinterUuid();
[[nodiscard]] bool IsZeroUuid(const WinterUuid &u) noexcept;
[[nodiscard]] std::string UuidToHex(const WinterUuid &u);
[[nodiscard]] std::optional<WinterUuid> HexToUuid(std::string_view hex);

class WinterSave {
public:
  static constexpr uint32_t kMaxSavedSnowmen = 48u;
  static constexpr uint32_t kMaxPartsPerSnowman = 16u;
  static constexpr uint32_t kMaxAccessoriesPerSnowman = 24u;

  [[nodiscard]] static bool Load(const std::filesystem::path &directory,
                                 WinterSaveData &outData);
  [[nodiscard]] static bool Save(const std::filesystem::path &directory,
                                 const WinterSaveData &data);
  static bool Remove(const std::filesystem::path &directory);

  // Handles cross-year archival/restore seamlessly around Dec 5 -> Jan 10 boundaries.
  static void SyncSeasonArchive(WinterSaveData &data, int activeSeasonYear);

  // In-memory winter.tsav payload serialization (preserving exact v1 format).
  static void WritePayload(BinarySave::Writer &w, const WinterSaveData &data);
  [[nodiscard]] static bool ReadPayload(BinarySave::Reader &r,
                                        WinterSaveData &outData);
  [[nodiscard]] static uint64_t
  HashSnowmanGeometry(const SnowmanEntity &sm) noexcept;

  // Sync sidecar persistence (winter-sync.tsav) & tombstone reconciliation.
  [[nodiscard]] static bool LoadSyncState(const std::filesystem::path &directory,
                                          WinterSyncState &outSync);
  [[nodiscard]] static bool SaveSyncState(const std::filesystem::path &directory,
                                          const WinterSyncState &sync);
  [[nodiscard]] static bool LoadWithSync(const std::filesystem::path &directory,
                                         WinterSaveData &outData,
                                         WinterSyncState &outSync);
  [[nodiscard]] static bool SaveWithSync(
      const std::filesystem::path &directory, WinterSaveData &data,
      WinterSyncState &sync,
      std::span<const WinterUuid> explicitDeletedSnowmen = {},
      std::span<const std::pair<WinterUuid, WinterUuid>>
          explicitDeletedAccessories = {});

  static void ReconcileSyncState(
      WinterSaveData &data, WinterSyncState &sync, int64_t nowUnixMs,
      std::span<const WinterUuid> explicitDeletedSnowmen = {},
      std::span<const std::pair<WinterUuid, WinterUuid>>
          explicitDeletedAccessories = {});

  static void SyncSeasonArchive(WinterSaveData &data, WinterSyncState &sync,
                                int activeSeasonYear, int64_t nowUnixMs = 0);

  [[nodiscard]] static WinterSaveData Merge(
      const WinterSaveData &localData, const WinterSyncState &localSync,
      const WinterSaveData &remoteData, const WinterSyncState &remoteSync,
      WinterSyncState &outMergedSync, int64_t nowUnixMs = 0);
};

} // namespace Seasonal
