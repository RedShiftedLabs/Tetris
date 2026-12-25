#include "EasterEggs.h"
#include "Audio/AudioID.h"
#include "Core/Keys.h"
#include "Core/Random.h"
#include "Seasonal/SnowmanSystem.h"
#include "Seasonal/WinterPixelArt.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace Seasonal {
namespace {
void DrawEggSprite(Renderer &r, WinterSprite sprite, glm::vec2 pos,
                   glm::vec2 size, float angleRad, bool flipX = false,
                   const glm::vec4 &tint = glm::vec4(1.0f)) {
  DrawPixelSpriteSized(r, sprite, pos, size, angleRad, flipX, tint);
}
} // namespace

void EasterEggs::ResetSession() {
  m_goldenCooldown = 22.0f;
  m_gift = HiddenGiftBox{};
  m_giftCooldown = 10.0f;
  m_bannerText = nullptr;
  m_bannerTimer = 0.0f;
  for (auto &rk : m_rockets) {
    rk.active = false;
  }
}

void EasterEggs::EvaluateCalendarEvents(SeasonalDate date,
                                        WinterSaveData &save,
                                        SnowSimulation &snow,
                                        bool reducedMotion,
                                        std::vector<WinterAudioCue> &outCues) {
  const glm::vec2 screen = snow.ScreenSize();
  if (SeasonalClock::IsChristmasDay(date) &&
      save.lastChristmasCelebratedYear != date.year) {
    save.lastChristmasCelebratedYear = date.year;
    save.easterEggMask |= kBitChristmasDay;
    m_bannerText = "Merry Christmas!";
    m_bannerTimer = 6.5f;
    if (!reducedMotion && screen.x > 100.0f) {
      snow.EmitGoldenClickBurst({screen.x * 0.28f, screen.y * 0.72f});
      snow.EmitGoldenClickBurst({screen.x * 0.72f, screen.y * 0.72f});
    }
    outCues.push_back(
        {static_cast<int>(SFX_ID::WinterFanfare), 0.5f, 1.0f, 0.95f, 0.45f});
  }
  if (SeasonalClock::IsNewYearDay(date) &&
      save.lastNewYearCelebratedYear != date.year) {
    save.lastNewYearCelebratedYear = date.year;
    save.easterEggMask |= kBitNewYearFireworks;
    m_bannerText = "Happy New Year!";
    m_bannerTimer = 7.0f;
    TriggerNewYearFireworks(screen, &outCues);
  }
}

void EasterEggs::SpawnHiddenGift(glm::vec2 screen, bool allowActive) {
  if (!allowActive || m_gift.active || screen.x < 400.0f) {
    return;
  }
  m_gift = HiddenGiftBox{};
  m_gift.active = true;
  const bool leftSide = (Random::Int(0, 1) == 0);
  m_gift.pos = {leftSide ? Random::Float(52.0f, screen.x * 0.16f)
                         : Random::Float(screen.x * 0.84f, screen.x - 52.0f),
                12.0f};
}

void EasterEggs::SpawnHiddenGiftNear(float px, glm::vec2 screen) {
  if (m_gift.active || screen.x < 300.0f) {
    return;
  }
  m_gift = HiddenGiftBox{};
  m_gift.active = true;
  m_gift.pos = {std::clamp(px, 44.0f, screen.x - 44.0f), 12.0f};
}

void EasterEggs::TriggerNewYearFireworks(
    glm::vec2 screen, std::vector<WinterAudioCue> *cues) {
  const glm::vec4 cols[]{Theme::HolidayGold, Theme::Pink, Theme::Lime,
                         Theme::FrostRim};
  int spawned = 0;
  for (auto &rk : m_rockets) {
    if (!rk.active && spawned < 6) {
      rk.active = true;
      const float xFrac = 0.14f + 0.14f * static_cast<float>(spawned);
      rk.pos = {screen.x * xFrac, 20.0f};
      rk.vel = {Random::Float(-24.0f, 24.0f), Random::Float(420.0f, 560.0f)};
      rk.explodeY = screen.y * Random::Float(0.60f, 0.84f);
      rk.color = cols[spawned % 4];
      ++spawned;
    }
  }
  if (cues) {
    cues->push_back(
        {static_cast<int>(SFX_ID::WinterFanfare), 0.5f, 1.0f, 1.0f, 0.45f});
  }
}

bool EasterEggs::HandleInput(const InputManager &input, glm::vec2 mouseFb,
                             bool allowInteraction, WinterSaveData &save,
                             SnowSimulation &snow,
                             std::vector<WinterAudioCue> &outCues) {
  if (!allowInteraction || !input.IsMouseButtonJustPressed(MouseButtons::LEFT)) {
    return false;
  }
  const float screenW = std::max(1.0f, snow.ScreenSize().x);

  // Check hidden gift box click
  if (m_gift.active && !m_gift.opened) {
    const float baseFloor = snow.FloorHeightAtX(m_gift.pos.x);
    const glm::vec2 gp{m_gift.pos.x, baseFloor + 20.0f};
    if (std::abs(mouseFb.x - gp.x) <= 28.0f &&
        std::abs(mouseFb.y - gp.y) <= 28.0f) {
      m_gift.opened = true;
      m_gift.openTimer = 0.0f;
      save.easterEggMask |= kBitHiddenGift;
      save.unlockedAccessoriesMask |=
          SnowmanSystem::kAccBasicMask | SnowmanSystem::kAccGoldCrownBit;
      snow.EmitGoldenClickBurst(gp + glm::vec2(0.0f, 10.0f));
      outCues.push_back({static_cast<int>(SFX_ID::GiftPop),
                         std::clamp(gp.x / screenW, 0.0f, 1.0f), 1.0f, 1.0f,
                         0.2f});
      return true;
    }
  }
  return false;
}

void EasterEggs::Update(float dt, glm::vec2 screen, const Settings &cfg,
                        bool allowAmbientEvents, bool isGameplayScreen,
                        SnowSimulation &snow, SnowballSystem &snowballs,
                        WinterSaveData &save,
                        std::vector<WinterAudioCue> &outCues) {
  (void)snowballs;
  (void)save;
  if (dt <= 0.0f || screen.x < 200.0f) {
    return;
  }
  const float cdt = std::min(dt, 0.05f);

  if (m_bannerTimer > 0.0f) {
    m_bannerTimer -= cdt;
    if (m_bannerTimer <= 0.0f) {
      m_bannerText = nullptr;
    }
  }

  // Firework rockets (Jan 1)
  for (auto &rk : m_rockets) {
    if (!rk.active) {
      continue;
    }
    rk.vel.y -= 95.0f * cdt;
    rk.pos += rk.vel * cdt;
    if (rk.pos.y >= rk.explodeY || rk.vel.y <= 30.0f) {
      snow.EmitGoldenClickBurst(rk.pos);
      outCues.push_back({static_cast<int>(SFX_ID::FestiveChime),
                         std::clamp(rk.pos.x / screen.x, 0.0f, 1.0f),
                         Random::Float(0.90f, 1.20f), 0.78f, 0.15f});
      rk.active = false;
    }
  }

  // Periodic rare golden crystal snowflake
  m_goldenCooldown -= cdt;
  if (m_goldenCooldown <= 0.0f) {
    m_goldenCooldown = Random::Float(28.0f, 55.0f);
    snow.SpawnGoldenFlake();
  }

  if (cfg.reducedMotion || !allowAmbientEvents) {
    return;
  }

  // Hidden present spawn on calm screens
  if (!isGameplayScreen) {
    if (!m_gift.active) {
      m_giftCooldown -= cdt;
      if (m_giftCooldown <= 0.0f) {
        m_giftCooldown = Random::Float(45.0f, 95.0f);
        SpawnHiddenGift(screen, true);
      }
    } else if (m_gift.opened) {
      m_gift.openTimer += cdt;
      m_gift.popHeight = std::min(34.0f, m_gift.openTimer * 120.0f);
      if (m_gift.openTimer >= 1.6f) {
        m_gift.active = false;
      }
    } else {
      m_gift.shakeTimer += cdt;
    }
  }
}

void EasterEggs::RenderBackdropExtras(Renderer &r, glm::vec2 screen,
                                      bool reducedMotion) const {
  (void)reducedMotion;
  const float s = std::clamp(screen.y / 800.0f, 0.85f, 2.15f);
  for (const auto &rk : m_rockets) {
    if (rk.active) {
      r.DrawQuad({rk.pos.x - 2.0f * s, rk.pos.y - 6.0f * s, 0.0f},
                 {4.0f * s, 12.0f * s}, rk.color);
    }
  }
}

void EasterEggs::RenderForegroundExtras(const Theme::Canvas &ui, glm::vec2 screen,
                                        const SnowSimulation &snow,
                                        bool softShadows) const {
  const float s = std::clamp(screen.y / 800.0f, 0.85f, 2.15f);
  if (ui.renderer.HasWinterAtlas() && m_gift.active) {
    const float py =
        std::max(4.0f * s, snow.FloorHeightAtX(m_gift.pos.x) - 1.5f * s);
    const float shake =
        m_gift.opened ? 0.0f
                      : std::sin(m_gift.shakeTimer * 4.5f) * 0.04f *
                            std::max(0.0f, std::sin(m_gift.shakeTimer * 1.1f));
    if (softShadows) {
      DrawPixelSpriteSized(ui.renderer, WinterSprite::SnowballLarge,
                           {m_gift.pos.x + 1.0f, py - 1.0f},
                           {30.0f * s, 5.5f * s}, 0.0f, false,
                           Theme::Alpha(Theme::SnowShadow, 0.45f), 0.0f, true);
    }
    DrawEggSprite(ui.renderer, WinterSprite::GiftGold, {m_gift.pos.x, py},
                  {42.0f * s, 42.0f * s}, shake);
    if (m_gift.opened) {
      DrawEggSprite(
          ui.renderer, WinterSprite::GiftLid,
          {m_gift.pos.x + m_gift.popHeight * 0.45f * s,
           py + (24.0f + m_gift.popHeight) * s},
          {42.0f * s, 28.0f * s}, m_gift.popHeight * 0.02f);
    }
  }

  if (m_bannerText && m_bannerTimer > 0.0f) {
    const float alpha =
        std::min(1.0f, std::min(m_bannerTimer, 6.5f - m_bannerTimer + 0.5f));
    ui.Pill({screen.x * 0.5f, screen.y - 34.0f * s}, {260.0f * s, 34.0f * s},
            m_bannerText, s, Theme::HolidayGold, Theme::Alpha(Theme::Paper, alpha));
  }
}

} // namespace Seasonal
