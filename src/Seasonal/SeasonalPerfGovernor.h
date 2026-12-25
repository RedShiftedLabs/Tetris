#pragma once

#include <cstdint>

namespace Seasonal {

enum class QualityTier : uint8_t {
  Ultra = 0,
  High = 1,
  Medium = 2,
  Low = 3,
};

struct PerfSnapshot {
  QualityTier tier = QualityTier::Ultra;
  float densityScale = 1.0f;
  float emaFrameMs = 16.67f;
  float targetHz = 60.0f;
  bool crystalShader = true;
  bool softShadows = true;
  bool decorMotion = true;
};

class SeasonalPerfGovernor {
public:
  void Reset(float targetHz = 60.0f);
  void Update(float dtSec, float targetHz, bool adaptiveEnabled);

  [[nodiscard]] const PerfSnapshot &Current() const { return m_snapshot; }
  void ForceTierForTest(QualityTier tier);

private:
  void ApplyTier(QualityTier tier);

  PerfSnapshot m_snapshot;
  float m_downgradeHoldSec = 0.0f;
  float m_upgradeHoldSec = 0.0f;
};

} // namespace Seasonal
