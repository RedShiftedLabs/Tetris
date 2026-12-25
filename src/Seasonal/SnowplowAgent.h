#pragma once

#include "Core/InputManager.h"
#include "Profile.h"
#include "Seasonal/SeasonalPerfGovernor.h"
#include "Seasonal/SnowSimulation.h"
#include "Seasonal/SnowmanSystem.h"
#include "UI/Theme.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

namespace Seasonal {

enum class PlowState {
  ParkedOffscreen,
  Entering,
  Plowing,
  Struggling,
  AvoidingSnowmanSlow,
  AvoidingSnowmanPass,
  WaitingBlocked,
  PausedByUser,
  Exiting
};

struct PlowExhaustPuff {
  glm::vec2 pos{};
  glm::vec2 vel{};
  float radius = 4.0f;
  float life = 0.0f;
  float maxLife = 1.0f;
  bool active = false;
};

struct PlowTireTrack {
  float x = 0.0f;
  float age = 0.0f;
  float width = 18.0f;
  bool active = false;
};

class SnowplowAgent {
public:
  static constexpr size_t kMaxExhaust = 48;
  static constexpr size_t kMaxTracks = 96;

  SnowplowAgent();

  void Reset();
  void Summon(glm::vec2 screen, int dir = 1);
  void ToggleUserPause();
  void FlipDirection();

  [[nodiscard]] PlowState State() const { return m_state; }
  [[nodiscard]] bool IsActiveOnScreen() const {
    return m_state != PlowState::ParkedOffscreen;
  }
  [[nodiscard]] bool IsForegroundDetour() const {
    return m_state == PlowState::AvoidingSnowmanPass || m_bladeLift > 0.45f;
  }
  [[nodiscard]] float PositionX() const { return m_posX; }
  [[nodiscard]] int Direction() const { return m_dir; }
  [[nodiscard]] float BladeLift() const { return m_bladeLift; }

  // Returns true if pointer click hit the snowplow cab/chassis.
  bool HandleInput(const InputManager &input, glm::vec2 mouseFb);

  // Tests if a thrown snowball strikes the snowplow cab/chassis.
  bool CheckSnowballHit(glm::vec2 pos, float radius, SnowSimulation &snow);

  // Audio feedback flags consumed and cleared by WinterWorld/SeasonalAudio.
  bool ConsumeHonkEvent();
  [[nodiscard]] bool WantsEngineAudio() const {
    return m_state != PlowState::ParkedOffscreen &&
           m_state != PlowState::PausedByUser;
  }

  void Update(float dt, SnowSimulation &snow, SnowmanSystem &snowmen,
              const Settings &cfg, const PerfSnapshot &perf, glm::vec2 screen,
              const std::vector<ProtectedSnowmanSpan> *extraProtected = nullptr);

  void RenderTracks(const Theme::Canvas &ui) const;
  void Render(const Theme::Canvas &ui, const SnowSimulation &snow,
              bool softShadows) const;

private:
  PlowState m_state = PlowState::ParkedOffscreen;
  PlowState m_resumeState = PlowState::Plowing;

  float m_posX = -160.0f;
  int m_dir = 1; // +1 right, -1 left
  float m_speed = 0.0f;
  float m_wheelAngle = 0.0f;
  float m_bladeLift = 0.0f; // 0 = plowing, 1 = lifted safely over obstacles
  float m_suspPhase = 0.0f;
  float m_pitchRad = 0.0f;
  float m_detourScale = 1.0f;
  float m_detourY = 0.0f;

  float m_cooldownTimer = 14.0f;
  float m_stateTimer = 0.0f;
  float m_blinkPhase = 0.0f;
  float m_honkTimer = 0.0f;
  float m_headlightFlash = 0.0f;
  float m_cabSnowDepth = 0.0f;
  float m_pileAhead = 0.0f;
  float m_exhaustAccum = 0.0f;
  float m_trackAccumX = 0.0f;
  float m_pxScale = 2.0f;
  uint32_t m_avoidTargetId = 0;
  bool m_pendingHonk = false;

  std::array<PlowExhaustPuff, kMaxExhaust> m_exhaust{};
  std::array<PlowTireTrack, kMaxTracks> m_tracks{};
  size_t m_trackCursor = 0;

  void SpawnExhaust(glm::vec2 origin, float intensity);
  void AddTrack(float x, float width);
  [[nodiscard]] glm::vec2 TruckCenter(glm::vec2 screen) const;
  [[nodiscard]] static float ScaleForScreen(glm::vec2 screen);
  [[nodiscard]] static bool SpanContainsX(const ProtectedSnowmanSpan &span,
                                          float x, float pad);
};

} // namespace Seasonal
