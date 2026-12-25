#pragma once

#include "Core/InputManager.h"
#include "Profile.h"
#include "Seasonal/SeasonalClock.h"
#include "Seasonal/SnowSimulation.h"
#include "Seasonal/SnowballSystem.h"
#include "Seasonal/WinterSave.h"
#include "UI/Theme.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace Seasonal {

struct WinterAudioCue {
  int sfxId = -1; // casts cleanly to SFX_ID without pulling AudioID into header
  float normX = 0.5f;
  float pitch = 1.0f;
  float gain = 1.0f;
  float duck = 0.0f;
};

struct HiddenGiftBox {
  bool active = false;
  bool opened = false;
  glm::vec2 pos{};
  float shakeTimer = 0.0f;
  float openTimer = 0.0f;
  float popHeight = 0.0f;
};

struct FireworkRocket {
  bool active = false;
  glm::vec2 pos{};
  glm::vec2 vel{};
  float explodeY = 500.0f;
  glm::vec4 color{1.0f};
};

class EasterEggs {
public:
  // Mask bit assignments persisted in winter.tsav
  static constexpr uint32_t kBitSnowmanSurprise = 1u << 2;
  static constexpr uint32_t kBitGoldenFlake = 1u << 3;
  static constexpr uint32_t kBitHiddenGift = 1u << 4;
  static constexpr uint32_t kBitChristmasDay = 1u << 5;
  static constexpr uint32_t kBitNewYearFireworks = 1u << 6;

  void ResetSession();
  void EvaluateCalendarEvents(SeasonalDate date, WinterSaveData &save,
                              SnowSimulation &snow, bool reducedMotion,
                              std::vector<WinterAudioCue> &outCues);

  void SpawnHiddenGift(glm::vec2 screen, bool allowActive);
  void SpawnHiddenGiftNear(float px, glm::vec2 screen);
  void TriggerNewYearFireworks(glm::vec2 screen,
                               std::vector<WinterAudioCue> *cues = nullptr);

  bool HandleInput(const InputManager &input, glm::vec2 mouseFb,
                   bool allowInteraction, WinterSaveData &save,
                   SnowSimulation &snow, std::vector<WinterAudioCue> &outCues);

  void Update(float dt, glm::vec2 screen, const Settings &cfg,
              bool allowAmbientEvents, bool isGameplayScreen,
              SnowSimulation &snow, SnowballSystem &snowballs,
              WinterSaveData &save, std::vector<WinterAudioCue> &outCues);

  void RenderBackdropExtras(Renderer &r, glm::vec2 screen,
                            bool reducedMotion) const;
  void RenderForegroundExtras(const Theme::Canvas &ui, glm::vec2 screen,
                              const SnowSimulation &snow,
                              bool softShadows) const;

  [[nodiscard]] bool IsGiftVisible() const { return m_gift.active; }
  [[nodiscard]] const char *ActiveBanner() const { return m_bannerText; }

private:
  // Golden crystal scheduler
  float m_goldenCooldown = 28.0f;

  // Hidden present
  HiddenGiftBox m_gift{};
  float m_giftCooldown = 14.0f;

  // Dec 25 banner + Jan 1 fireworks
  const char *m_bannerText = nullptr;
  float m_bannerTimer = 0.0f;
  std::array<FireworkRocket, 12> m_rockets{};
};

} // namespace Seasonal
