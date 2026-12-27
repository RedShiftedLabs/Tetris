#pragma once

#include "Graphics/Renderer.h"
#include "Profile.h"
#include "Seasonal/SeasonalPerfGovernor.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace Seasonal {

struct UiObstacleRect {
  glm::vec2 center{}; // Y-up framebuffer px
  glm::vec2 size{};
  bool accumulateTop = true;
  bool blockFlakes = false;
  bool protectPlayfield = false;
  uint32_t ledgeId = 0;
};

struct SnowSplash {
  glm::vec2 pos{};
  glm::vec2 vel{};
  float radius = 3.0f;
  float life = 0.0f;
  float maxLife = 0.5f;
  float alpha = 1.0f;
  float massPx = 0.22f;
  float spawnY = 0.0f;
  bool gold = false;
  bool pixelShard = false;
  bool fromLedge = false;
};

class SnowSimulation {
  static constexpr float kFlakeCountDivisor = 1.75f;

public:
  static constexpr size_t kMaxFlakes =
      static_cast<size_t>(7200.0f / kFlakeCountDivisor + 0.5f);
  static constexpr size_t kInitialVisibleFlakes = 2;
  static constexpr float kStartupRampDurationSec = 32.0f;
  static constexpr size_t kMaxSplashes = 2400;
  static constexpr size_t kFloorBins = 256;
  static constexpr size_t kLedgeBins = 32;
  static constexpr size_t kMaxLedges = 24;

  SnowSimulation();

  void Resize(glm::vec2 fbSize);
  void BeginFreshSession();
  void SnapRampToTarget();
  void ClearSnow();
  void ClearLedges();

  void RegisterObstacle(const UiObstacleRect &rect);
  void BeginFrameObstacles();
  void ReconcileLedges(bool reducedMotion);

  [[nodiscard]] size_t ActiveFlakeCount() const { return m_activeTargetFlakes; }
  [[nodiscard]] size_t ActiveLedgeCount() const { return m_activeLedgeCount; }
  [[nodiscard]] size_t ActiveSplashCount() const { return m_splashes.size(); }
  [[nodiscard]] float PeakLedgeHeight() const;

  void Update(float dt, glm::vec2 mousePos, glm::vec2 mouseVel, bool mouseValid,
              SnowIntensity intensity, bool accumulationEnabled,
              bool interactiveEnabled, bool reducedMotion,
              const PerfSnapshot &perf);

  // Depth layers: layer 0 = background far behind panels; 1/2 = foreground
  void RenderBackgroundSnow(Renderer &renderer, const glm::mat4 &proj) const;
  void RenderAccumulation(Renderer &renderer, const glm::mat4 &proj,
                          bool softShadows) const;
  void RenderForegroundSnow(Renderer &renderer, const glm::mat4 &proj) const;

  // Heightfield queries & snow physics coupling
  [[nodiscard]] float FloorHeightAtX(float px) const;
  [[nodiscard]] float AverageFloorHeight() const;
  [[nodiscard]] float PeakFloorHeight() const;
  // Returns volume (px * px) scooped cleanly from floor/ledge inside radius.
  float ScoopAt(glm::vec2 pos, float radiusPx, float maxDepthTake);
  void DepositFloorSnow(float px, float radiusPx, float amountPx);
  // Returns snow mass spilled around blade when plowing.
  float PushFloorSnowWave(float frontX, int dir, float bladeHeightPx,
                          float plowWidthPx);
  void CarveTrackIndent(float px, float halfWidthPx, float depthPx);

  void EmitSplash(glm::vec2 pos, int count, float speedScale = 1.0f,
                  bool gold = false, bool pixelShard = false);
  void EmitPowderDissolve(glm::vec2 pos, float radius, int count,
                          float speedScale = 1.0f);
  void EmitPixelBurst(glm::vec2 pos, int count, float speedScale = 1.0f,
                      bool gold = false);
  void EmitGoldenClickBurst(glm::vec2 pos);

  // Golden crystal snowflake easter-egg click helper
  bool TryClickGoldenFlake(glm::vec2 pos, float hitRadius,
                           glm::vec2 &outFlakePos);
  void SpawnGoldenFlake();

  // Persistence helpers (quantized normalized floor depths)
  [[nodiscard]] const std::array<float, kFloorBins> &FloorHeights() const {
    return m_floorHeightPx;
  }
  void SetFloorHeights(const std::array<float, kFloorBins> &heights);
  void ApplyOfflineAccumulation(double elapsedSeconds, SnowIntensity intensity);

  [[nodiscard]] float WindVelocityX() const { return m_windX; }
  [[nodiscard]] float SmoothedIntensityNorm() const {
    return m_smoothIntensityNorm;
  }
  [[nodiscard]] glm::vec2 ScreenSize() const { return m_screen; }
  [[nodiscard]] const std::vector<UiObstacleRect> &Obstacles() const {
    return m_obstacles;
  }

private:
  struct Flake {
    glm::vec2 pos{};
    glm::vec2 vel{};
    float baseVelY = -45.0f;
    float radius = 4.0f;
    float rotation = 0.0f;
    float spin = 0.0f;
    float phase = 0.0f;
    float opacity = 0.8f;
    float presence = 1.0f;
    float branches = 2.0f;
    uint8_t layer = 1; // 0=far, 1=mid, 2=near bokeh
    uint8_t crystalType = 0; // 0=dendrite, 1=plate, 2=softBokeh
    bool golden = false;
  };

  struct LedgeSurface {
    uint32_t id = 0;
    glm::vec2 center{};
    glm::vec2 size{};
    bool touched = false;
    std::array<float, kLedgeBins> heights{};
  };

  glm::vec2 m_screen{960.f, 800.f};
  std::vector<Flake> m_flakes;
  std::vector<SnowSplash> m_splashes;
  mutable std::vector<Renderer::SnowInstance> m_gpuScratch;

  std::array<float, kFloorBins> m_floorHeightPx{};
  std::array<LedgeSurface, kMaxLedges> m_ledges{};
  size_t m_activeLedgeCount = 0;
  std::vector<UiObstacleRect> m_obstacles;

  float m_time = 0.0f;
  float m_rampElapsed = 0.0f;
  float m_windX = 12.0f;
  float m_targetWindX = 12.0f;
  float m_gustTimer = 4.0f;
  float m_smoothDesiredFlakes = static_cast<float>(kInitialVisibleFlakes);
  float m_smoothWindBase = 34.0f;
  float m_smoothAccGain = 0.30f;
  float m_smoothIntensityNorm = 0.55f;
  size_t m_activeTargetFlakes = kInitialVisibleFlakes;
  bool m_lastReducedMotion = false;
  bool m_snapRequested = false;
  bool m_smoothedInited = false;

  void InitFlake(Flake &f, bool randomY, int layerBias = -1) const;
  void RelaxHeightfield(float dt);
  bool IsOverPlayfield(glm::vec2 pos) const;
  void DepositLedgeSnow(size_t ledgeIdx, float px, float amount);
  void ShedLedgeSnow(const LedgeSurface &ledge, bool reducedMotion);
};

} // namespace Seasonal
