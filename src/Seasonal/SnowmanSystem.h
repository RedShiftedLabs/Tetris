#pragma once

#include "Core/InputManager.h"
#include "Seasonal/SnowSimulation.h"
#include "Seasonal/WinterAtlasData.h"
#include "UI/Theme.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <string>
#include <utility>
#include <vector>

namespace Seasonal {

using WinterUuid = std::array<uint8_t, 16>;

struct SnowballPart {
  float relX = 0.0f;
  float relY = 0.0f; // upward relative to snowman base ground anchor
  float radius = 22.0f;
  float wobble = 0.0f;
};

struct AccessoryAttachment {
  WinterSprite sprite = WinterSprite::AccTopHat;
  float relX = 0.0f;
  float relY = 48.0f;
  float scale = 1.0f;
  float rotation = 0.0f;
  bool flipX = false;
  WinterUuid syncUuid{};
};

struct SnowmanEntity {
  uint32_t id = 1;
  std::string name = "Frosty";
  float anchorXNorm = 0.5f;
  std::vector<SnowballPart> parts;
  std::vector<AccessoryAttachment> accessories;

  // Ephemeral animation & sync sidecar state (not serialized in winter.tsav)
  WinterUuid syncUuid{};
  float blinkTimer = 2.4f;
  float waveTimer = 0.0f;
  float bouncePhase = 0.0f;
  glm::vec2 lookOffset{};
};

struct ProtectedSnowmanSpan {
  uint32_t id = 0;
  float centerX = 0.0f;
  float halfWidth = 36.0f;
  float topY = 80.0f;
};

class SnowmanSystem {
public:
  static constexpr uint32_t kAccBasicMask = 0x01FFu;
  static constexpr uint32_t kAccGoldCrownBit = 1u << 9;

  void ClearAll();
  [[nodiscard]] static bool IsSnowman(const SnowmanEntity &sm) {
    return sm.parts.size() >= 2;
  }
  [[nodiscard]] const std::vector<SnowmanEntity> &Snowmen() const {
    return m_snowmen;
  }
  [[nodiscard]] size_t SnowmanCount() const;
  [[nodiscard]] bool IsSnowmanId(uint32_t id) const;
  void SetSnowmen(std::vector<SnowmanEntity> entities, uint32_t nextId = 0);

  bool RemoveSnowman(uint32_t snowmanId);
  bool AddAccessory(uint32_t snowmanId, AccessoryAttachment acc);
  bool RemoveAccessory(uint32_t snowmanId, size_t accessoryIndex);
  bool RemoveAccessoryByUuid(uint32_t snowmanId, const WinterUuid &accUuid);
  [[nodiscard]] std::vector<WinterUuid> TakeDeletedSnowmanUuids();
  [[nodiscard]] std::vector<std::pair<WinterUuid, WinterUuid>>
  TakeDeletedAccessoryUuids();
  void ClearPendingTombstones();

  // Stacks vertically onto a nearby snowball (forming a snowman at 2+ parts),
  // or rests on the floor as a plain single snowball until topped by another ball.
  uint32_t PlaceSnowball(glm::vec2 pos, float radius, glm::vec2 screen,
                         const SnowSimulation &snow, bool autoAccessorize,
                         uint32_t unlockedMask = kAccBasicMask);
  // Creates a complete snowman directly from a base ball + top ball pair.
  uint32_t CreateSnowmanFromPair(glm::vec2 basePos, float baseRadius,
                                 glm::vec2 topPos, float topRadius,
                                 glm::vec2 screen, const SnowSimulation &snow,
                                 bool autoAccessorize,
                                 uint32_t unlockedMask = kAccBasicMask);
  bool TryPickUpLooseSnowball(glm::vec2 pos, glm::vec2 screen,
                              const SnowSimulation &snow, float &outRadius,
                              glm::vec2 &outCenter);
  [[nodiscard]] bool PreviewPlacement(glm::vec2 pos, float radius,
                                      glm::vec2 screen,
                                      const SnowSimulation &snow,
                                      glm::vec2 &outWorldCenter,
                                      bool &outIsStack) const;

  void TriggerWave(uint32_t snowmanId);
  void TriggerWaveNearX(float px, float rangePx);

  [[nodiscard]] std::vector<ProtectedSnowmanSpan>
  ProtectedSpans(glm::vec2 screen, const SnowSimulation &snow,
                 bool includeLooseSnowballs = true) const;

  struct InteractionResult {
    bool consumed = false;
    bool mutated = false;
    bool waved = false;
    glm::vec2 hitPos{};
  };
  InteractionResult HandleInput(const InputManager &input, glm::vec2 mouseFb,
                                glm::vec2 screen, const SnowSimulation &snow,
                                bool allowBuilder);

  void Update(float dt, glm::vec2 mouseFb, glm::vec2 screen,
              bool reducedMotion);
  void RenderSnowmen(const Theme::Canvas &ui, const SnowSimulation &snow,
                     glm::vec2 screen, bool softShadows,
                     float animScale = 1.0f) const;

private:
  std::vector<SnowmanEntity> m_snowmen;
  uint32_t m_nextId = 1;
  std::vector<WinterUuid> m_deletedSnowmanUuids;
  std::vector<std::pair<WinterUuid, WinterUuid>> m_deletedAccessoryUuids;

  [[nodiscard]] SnowmanEntity *FindById(uint32_t id);
  [[nodiscard]] const SnowmanEntity *FindById(uint32_t id) const;
  [[nodiscard]] static glm::vec2 BaseOrigin(const SnowmanEntity &sm,
                                            glm::vec2 screen,
                                            const SnowSimulation &snow);
  [[nodiscard]] bool FindPlacementTarget(glm::vec2 pos, float radius,
                                         glm::vec2 screen,
                                         const SnowSimulation &snow,
                                         size_t *outSnowmanIdx,
                                         glm::vec2 *outRelPos,
                                         glm::vec2 *outWorldCenter) const;
  [[nodiscard]] static bool HitSnowman(const SnowmanEntity &sm, glm::vec2 mouseFb,
                                       glm::vec2 screen,
                                       const SnowSimulation &snow);
};

} // namespace Seasonal
