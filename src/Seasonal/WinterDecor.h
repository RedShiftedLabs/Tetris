#pragma once

#include "Seasonal/SnowSimulation.h"
#include "Seasonal/WinterAtlasData.h"
#include "UI/Theme.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace Seasonal {

struct OrnamentBody {
  static constexpr size_t kRopeNodes = 9;

  WinterSprite sprite = WinterSprite::OrnamentRed;
  glm::vec2 anchor{}; // top ceiling hook in Y-up framebuffer pixels
  float length = 46.0f;
  float radius = 16.0f;
  float angle = 0.0f;    // net deflection angle from anchor (rad)
  float angVel = 0.0f;   // angular velocity (rad/s)
  float bobAngle = 0.0f; // independent pivot angle at brass eyelet loop
  float bobVel = 0.0f;
  float sizePx = 38.0f;
  float lastSubDt = 1.0f / 240.0f;
  float lastBobVx = 0.0f;
  glm::vec2 lastAnchor{};
  float lastLength = 0.0f;
  bool initialized = false;
  bool active = false;
  std::array<glm::vec2, kRopeNodes> nodes{};
  std::array<glm::vec2, kRopeNodes> prevNodes{};
};

struct ScenicProp {
  WinterSprite sprite = WinterSprite::PineTreeA;
  glm::vec2 pos{};
  glm::vec2 size{};
  float phase = 0.0f;
  bool hasTwinkleStar = false;
  bool flipX = false;
};

struct FairyBoardGarland {
  glm::vec2 boardCenter{}; // Y-up framebuffer center
  glm::vec2 boardSize{};
  float scale = 1.0f;
  bool active = false;
};

class WinterDecor {
public:
  static constexpr size_t kMaxOrnaments = 16;
  static constexpr size_t kMaxPropWobbles = 24;

  void Clear();
  void ClearFrameLayout();
  void AddOrnament(WinterSprite sprite, glm::vec2 anchor, float sizePx,
                   float pendulumLen);
  void AddProp(WinterSprite sprite, glm::vec2 pos, glm::vec2 size,
               float phase = 0.0f, bool twinkleStar = false, bool flipX = false);
  void AddBoardGarland(glm::vec2 boardCenter, glm::vec2 boardSize, float scale);

  void Update(float dt, glm::vec2 mouseFb, glm::vec2 mouseVel,
              bool mouseValid, bool reducedMotion, float windX = 0.0f);
  bool CheckSnowballHit(glm::vec2 pos, float radius, SnowSimulation &snow,
                        bool &outHitOrnament);
  bool ConsumeClinkEvent();

  void RenderPropsAndGarlands(const Theme::Canvas &ui, bool softShadows,
                              bool reducedMotion) const;
  void RenderOrnaments(const Theme::Canvas &ui, bool softShadows) const;

  [[nodiscard]] const std::array<OrnamentBody, kMaxOrnaments> &
  Ornaments() const {
    return m_ornaments;
  }
  [[nodiscard]] const std::vector<ScenicProp> &Props() const { return m_props; }

private:
  std::array<OrnamentBody, kMaxOrnaments> m_ornaments{};
  std::array<float, kMaxPropWobbles> m_propWobbles{};
  size_t m_activeOrnaments = 0;
  std::vector<ScenicProp> m_props;
  std::vector<FairyBoardGarland> m_garlands;
  float m_time = 0.0f;
  float m_windSway = 0.0f;
  bool m_pendingClink = false;
};

} // namespace Seasonal
