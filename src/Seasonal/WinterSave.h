#pragma once

#include "Seasonal/SnowSimulation.h"
#include "Seasonal/SnowmanSystem.h"
#include <array>
#include <cstdint>
#include <filesystem>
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

class WinterSave {
public:
  [[nodiscard]] static bool Load(const std::filesystem::path &directory,
                                 WinterSaveData &outData);
  [[nodiscard]] static bool Save(const std::filesystem::path &directory,
                                 const WinterSaveData &data);
  static bool Remove(const std::filesystem::path &directory);

  // Handles cross-year archival/restore seamlessly around Dec 5 -> Jan 10 boundaries.
  static void SyncSeasonArchive(WinterSaveData &data, int activeSeasonYear);
};

} // namespace Seasonal
