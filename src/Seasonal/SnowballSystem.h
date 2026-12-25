#pragma once

#include "Seasonal/SnowSimulation.h"
#include "UI/Theme.h"
#include <algorithm>
#include <cstddef>
#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

namespace Seasonal {

struct ProtectedSnowmanSpan;

struct Snowball {
  glm::vec2 pos{};
  glm::vec2 vel{};
  float radius = 12.0f;
  float angle = 0.0f;
  float squash = 0.0f;
  float restAge = 0.0f;
  float dissipateTime = 0.0f;
  float dissipateDuration = 2.6f;
  float initialRadius = 12.0f;
  float depositedMass = 0.0f;
  float targetDepositMass = 0.0f;
  bool grounded = false;
  bool dissipating = false;
  bool held = false;
  bool active = false;
};

class SnowballSystem {
public:
  static constexpr size_t kMaxSnowballs = 32;
  static constexpr float kMinRadius = 8.0f;
  static constexpr float kMaxRadius = 44.0f;

  SnowballSystem();

  void Clear();
  void SpawnThrow(glm::vec2 pos, glm::vec2 vel, float radius = 12.0f);

  // Returns true if pointer interaction started/owns an active snowball drag.
  bool BeginDrag(glm::vec2 pos, SnowSimulation &snow);
  bool BeginDragWithRadius(glm::vec2 pos, float radius);
  bool TryPickUp(glm::vec2 pos, float dpiScale);
  void UpdateDrag(glm::vec2 pos, glm::vec2 vel, float dt, SnowSimulation &snow);

  // Tests if a held snowball is directly touching the top of a resting snowball.
  [[nodiscard]] bool PreviewStackTarget(glm::vec2 heldPos, float heldRadius,
                                        float dpiScale,
                                        glm::vec2 &outCrownCenter) const;
  bool ConsumeStackTarget(glm::vec2 heldPos, float heldRadius, float dpiScale,
                          glm::vec2 &outBasePos, float &outBaseRadius);

  struct ReleaseOutcome {
    bool wasHeld = false;
    bool gentlePlace = false;
    bool snappedToStack = false;
    glm::vec2 pos{};
    float radius = 0.0f;
  };
  [[nodiscard]] static float PlaceSpeedThreshold(float dpiScale) {
    return 240.0f * std::max(0.9f, dpiScale);
  }
  [[nodiscard]] static float ShatterNormalSpeed(float dpiScale) {
    return 540.0f * std::max(0.9f, dpiScale);
  }
  ReleaseOutcome EndDrag(glm::vec2 releaseVel, float dpiScale = 1.0f,
                         bool allowStackSnap = true,
                         bool startQuickDissolve = false,
                         const SnowSimulation *snow = nullptr);
  void ForceDropDrag();

  void Update(
      float dt, SnowSimulation &snow,
      const std::function<void(glm::vec2 pos, float radius)> &onGroundImpact =
          nullptr,
      const std::function<bool(glm::vec2 pos, float radius, glm::vec2 vel)>
          &onCustomHit = nullptr,
      const std::function<bool(glm::vec2 basePos, float baseRadius,
                               glm::vec2 topPos, float topRadius)> &onPairStack =
          nullptr,
      const std::function<bool(glm::vec2 pos, float radius, glm::vec2 vel)>
          &onStackIntoSnowman = nullptr,
      bool allowBuilder = true);
  void Render(const Theme::Canvas &ui, bool softShadows) const;

  [[nodiscard]] bool IsHoldingSnowball() const { return m_heldIndex.has_value(); }
  [[nodiscard]] bool HeldSnowballInfo(glm::vec2 &outPos, float &outRadius) const;
  [[nodiscard]] size_t ActiveBallCount() const;
  [[nodiscard]] std::optional<Snowball> FirstActiveNonHeldBall() const;
  [[nodiscard]] std::vector<ProtectedSnowmanSpan>
  ActiveGroundSpans(float dpiScale) const;

private:
  std::vector<Snowball> m_balls;
  std::optional<size_t> m_heldIndex;
  glm::vec2 m_lastDragPos{};
  float m_dragDustAccum = 0.0f;
};

} // namespace Seasonal
