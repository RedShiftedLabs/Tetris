#include "WinterSave.h"
#include "Core/BinarySave.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <system_error>

namespace Seasonal {
namespace {
constexpr uint32_t kMaxWinterSaveBytes = 256u * 1024u;
constexpr uint32_t kMaxSavedSnowmen = 48u;
constexpr uint32_t kMaxPartsPerSnowman = 16u;
constexpr uint32_t kMaxAccessoriesPerSnowman = 24u;

void WriteSnowman(BinarySave::Writer &w, const SnowmanEntity &sm) {
  w.WriteU32(sm.id);
  w.WriteString(sm.name);
  w.WriteF64(static_cast<double>(sm.anchorXNorm));
  const uint16_t partCount = static_cast<uint16_t>(
      std::min<size_t>(sm.parts.size(), kMaxPartsPerSnowman));
  w.WriteU16(partCount);
  for (uint16_t i = 0; i < partCount; ++i) {
    const auto &p = sm.parts[i];
    w.WriteF64(static_cast<double>(p.relX));
    w.WriteF64(static_cast<double>(p.relY));
    w.WriteF64(static_cast<double>(p.radius));
  }
  const uint16_t accCount = static_cast<uint16_t>(
      std::min<size_t>(sm.accessories.size(), kMaxAccessoriesPerSnowman));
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
      partCount > kMaxPartsPerSnowman) {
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
  if (!r.ReadU16(accCount) || accCount > kMaxAccessoriesPerSnowman) {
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
                          static_cast<float>(rot), flip};
  }
  return true;
}
} // namespace

bool WinterSave::Load(const std::filesystem::path &directory,
                      WinterSaveData &outData) {
  outData = WinterSaveData{};
  if (directory.empty()) {
    return false;
  }
  const auto file = directory / "winter.tsav";
  const auto packet = BinarySave::ReadFile(
      file, BinarySave::SaveKind::Seasonal, kMaxWinterSaveBytes, true);
  if (!packet) {
    return false;
  }

  BinarySave::Reader r(packet->payload);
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

bool WinterSave::Save(const std::filesystem::path &directory,
                      const WinterSaveData &data) {
  if (directory.empty()) {
    return false;
  }
  BinarySave::Writer w;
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

  return BinarySave::WriteFile(directory / "winter.tsav",
                               BinarySave::SaveKind::Seasonal, w.Data(), true);
}

bool WinterSave::Remove(const std::filesystem::path &directory) {
  if (directory.empty()) {
    return false;
  }
  std::error_code ec;
  const auto file = directory / "winter.tsav";
  std::filesystem::remove(file, ec);
  std::filesystem::remove(BinarySave::BackupPath(file), ec);
  return true;
}

void WinterSave::SyncSeasonArchive(WinterSaveData &data, int activeSeasonYear) {
  if (data.seasonYear == activeSeasonYear) {
    return;
  }
  if (!data.snowmen.empty()) {
    // Archive previous year's snowmen while carrying them cleanly forward if returning.
    data.archivedSnowmen = data.snowmen;
    data.archivedSeasonYear = data.seasonYear;
  } else if (!data.archivedSnowmen.empty()) {
    data.snowmen = data.archivedSnowmen;
  }
  data.seasonYear = activeSeasonYear;
}

} // namespace Seasonal
