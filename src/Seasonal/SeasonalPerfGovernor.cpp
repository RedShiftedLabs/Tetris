#include "SeasonalPerfGovernor.h"
#include <algorithm>

namespace Seasonal {

void SeasonalPerfGovernor::Reset(float targetHz) {
  const float hz = std::clamp(targetHz, 24.0f, 480.0f);
  m_snapshot = PerfSnapshot{};
  m_snapshot.targetHz = hz;
  m_snapshot.emaFrameMs = 1000.0f / hz;
  m_downgradeHoldSec = 0.0f;
  m_upgradeHoldSec = 0.0f;
  ApplyTier(QualityTier::Ultra);
}

void SeasonalPerfGovernor::ApplyTier(QualityTier tier) {
  m_snapshot.tier = tier;
  switch (tier) {
  case QualityTier::Ultra:
    m_snapshot.densityScale = 1.00f;
    m_snapshot.crystalShader = true;
    m_snapshot.softShadows = true;
    m_snapshot.decorMotion = true;
    break;
  case QualityTier::High:
    m_snapshot.densityScale = 0.72f;
    m_snapshot.crystalShader = true;
    m_snapshot.softShadows = true;
    m_snapshot.decorMotion = true;
    break;
  case QualityTier::Medium:
    m_snapshot.densityScale = 0.48f;
    m_snapshot.crystalShader = true;
    m_snapshot.softShadows = false;
    m_snapshot.decorMotion = true;
    break;
  case QualityTier::Low:
    m_snapshot.densityScale = 0.25f;
    m_snapshot.crystalShader = false;
    m_snapshot.softShadows = false;
    m_snapshot.decorMotion = false;
    break;
  }
}

void SeasonalPerfGovernor::ForceTierForTest(QualityTier tier) {
  ApplyTier(tier);
}

void SeasonalPerfGovernor::Update(float dtSec, float targetHz,
                                  bool adaptiveEnabled) {
  const float hz = std::clamp(targetHz, 24.0f, 480.0f);
  if (hz != m_snapshot.targetHz) {
    Reset(hz);
  }

  // Limit the influence of a single slow frame after a resize or pause.
  const float clampedDt = std::clamp(dtSec, 0.0005f, 0.12f);
  const float frameMs = clampedDt * 1000.0f;
  constexpr float kEmaAlpha = 0.08f;
  m_snapshot.emaFrameMs += kEmaAlpha * (frameMs - m_snapshot.emaFrameMs);

  if (!adaptiveEnabled) {
    m_downgradeHoldSec = 0.0f;
    m_upgradeHoldSec = 0.0f;
    if (m_snapshot.tier != QualityTier::Ultra) {
      ApplyTier(QualityTier::Ultra);
    }
    return;
  }

  const float budgetMs = 1000.0f / hz;
  const float overBudget = budgetMs * 1.08f;
  const float underBudget = budgetMs * 0.78f;

  if (m_snapshot.emaFrameMs > overBudget) {
    m_upgradeHoldSec = 0.0f;
    m_downgradeHoldSec += clampedDt;
    if (m_downgradeHoldSec >= 0.40f && m_snapshot.tier != QualityTier::Low) {
      const auto next = static_cast<QualityTier>(
          static_cast<int>(m_snapshot.tier) + 1);
      ApplyTier(next);
      m_downgradeHoldSec = 0.0f;
    }
  } else if (m_snapshot.emaFrameMs < underBudget) {
    m_downgradeHoldSec = 0.0f;
    m_upgradeHoldSec += clampedDt;
    if (m_upgradeHoldSec >= 1.50f && m_snapshot.tier != QualityTier::Ultra) {
      const auto prev = static_cast<QualityTier>(
          static_cast<int>(m_snapshot.tier) - 1);
      ApplyTier(prev);
      m_upgradeHoldSec = 0.0f;
    }
  } else {
    // Hysteresis neutral band: decay hold counters gradually.
    m_downgradeHoldSec = std::max(0.0f, m_downgradeHoldSec - clampedDt * 0.5f);
    m_upgradeHoldSec = std::max(0.0f, m_upgradeHoldSec - clampedDt * 0.5f);
  }
}

} // namespace Seasonal
