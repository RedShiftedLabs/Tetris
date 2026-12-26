#include "WinterWorld.h"
#include "Audio/AudioID.h"
#include "Audio/AudioManager.h"
#include "Core/Keys.h"
#include "Core/Random.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace Seasonal {
namespace {
int64_t NowUnixMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}
} // namespace

void WinterWorld::EnsureLoaded(const std::filesystem::path &saveDir,
                               SeasonalDate date, SnowIntensity intensity) {
  if (m_loaded) {
    return;
  }
  m_saveDir = saveDir;
  m_saveData = WinterSaveData{};
  m_syncState = WinterSyncState{};
  m_pendingDeletedSnowmen.clear();
  m_pendingDeletedAccessories.clear();
  m_snowmen.ClearPendingTombstones();
  (void)intensity;
  const int seasonYr = SeasonalClock::WinterSeasonYear(date);
  if (WinterSave::LoadWithSync(saveDir, m_saveData, m_syncState)) {
    WinterSave::SyncSeasonArchive(m_saveData, m_syncState, seasonYr, NowUnixMs());
    m_snowmen.SetSnowmen(m_saveData.snowmen);
  } else {
    (void)WinterSave::LoadSyncState(saveDir, m_syncState);
    m_saveData.seasonYear = seasonYr;
    m_syncState.seasonYear = seasonYr;
    m_dirty = true;
  }
  m_saveData.lastSimUnixMs = NowUnixMs();
  m_saveData.floorHeightPx.fill(0.0f);
  m_snow.BeginFreshSession();
  m_plow.Reset();
  m_decor.Clear();
  m_easterEggs.ResetSession();
  m_audioCues.clear();
  m_easterEggs.EvaluateCalendarEvents(date, m_saveData, m_snow, false,
                                      m_audioCues);
  m_loaded = true;
  m_autosaveTimer = 0.0f;
}

void WinterWorld::SyncSaveFromRuntime() {
  m_saveData.lastSimUnixMs = NowUnixMs();
  m_saveData.floorHeightPx = m_snow.FloorHeights();
  m_saveData.snowmen = m_snowmen.Snowmen();
  auto delSm = m_snowmen.TakeDeletedSnowmanUuids();
  m_pendingDeletedSnowmen.insert(m_pendingDeletedSnowmen.end(), delSm.begin(),
                                 delSm.end());
  auto delAcc = m_snowmen.TakeDeletedAccessoryUuids();
  m_pendingDeletedAccessories.insert(m_pendingDeletedAccessories.end(),
                                     delAcc.begin(), delAcc.end());
}

void WinterWorld::FlushSave() {
  if (!m_loaded || m_saveDir.empty()) {
    return;
  }
  SyncSaveFromRuntime();
  if (WinterSave::SaveWithSync(m_saveDir, m_saveData, m_syncState,
                               m_pendingDeletedSnowmen,
                               m_pendingDeletedAccessories)) {
    m_pendingDeletedSnowmen.clear();
    m_pendingDeletedAccessories.clear();
    m_dirty = false;
    m_autosaveTimer = 0.0f;
  }
}

void WinterWorld::ApplyMergedWinter(WinterSaveData data, WinterSyncState sync,
                                    bool persistToDisk) {
  m_saveData = std::move(data);
  m_syncState = std::move(sync);
  m_pendingDeletedSnowmen.clear();
  m_pendingDeletedAccessories.clear();
  m_snowmen.ClearPendingTombstones();
  m_snowmen.SetSnowmen(m_saveData.snowmen);
  if (persistToDisk && !m_saveDir.empty()) {
    (void)WinterSave::SaveWithSync(m_saveDir, m_saveData, m_syncState);
  }
  m_dirty = false;
  m_autosaveTimer = 0.0f;
}

void WinterWorld::ReleaseResources() {
  if (m_loaded && m_dirty) {
    FlushSave();
  }
  m_snowballs.Clear();
  m_snow.ClearLedges();
  m_plow.Reset();
  m_decor.Clear();
  m_easterEggs.ResetSession();
  m_audioCues.clear();
  m_loaded = false;
  m_hasMouseSample = false;
}

void WinterWorld::OnResize(glm::vec2 fbSize) {
  m_snow.Resize(fbSize);
}

void WinterWorld::BeginFrameLayout() {
  m_snow.BeginFrameObstacles();
  m_decor.ClearFrameLayout();
}

void WinterWorld::ReconcileLayout(bool reducedMotion) {
  m_snow.ReconcileLedges(reducedMotion);
}

void WinterWorld::RegisterObstacle(const UiObstacleRect &rect) {
  m_snow.RegisterObstacle(rect);
  if (rect.protectPlayfield) {
    const float s = std::clamp(rect.size.x / 368.0f, 0.55f, 1.35f);
    m_decor.AddBoardGarland(rect.center, rect.size, s);
  }
}

void WinterWorld::ConfigureSceneDecor(DecorSceneKind kind, glm::vec2 screen,
                                      float contentHalfWidthPx) {
  if (kind == DecorSceneKind::None || screen.x < 100.0f || screen.y < 100.0f) {
    return;
  }
  const float s = std::clamp(Theme::Fit(screen, 1060.0f, 820.0f), 0.72f, 1.55f);
  const float wingWidth = (screen.x * 0.5f) - contentHalfWidthPx;
  auto groundY = [&](float px) -> float {
    // Settle props just slightly into the snow crest so trunks and gift boxes
    // stand naturally on top of accumulated snow rather than sinking beneath it.
    return std::max(4.0f * s, m_snow.FloorHeightAtX(px) - 2.0f * s);
  };

  // Pendulum ornaments in open upper corners (always clear of centered headers/rails)
  const bool roomForCorners = (screen.x >= 720.0f && screen.y >= 560.0f);

  if (roomForCorners) {
    const float edgeX = (kind == DecorSceneKind::Gameplay || kind == DecorSceneKind::Versus)
                            ? 44.0f * s
                            : 74.0f * s;
    const float topHook = screen.y;
    if (kind == DecorSceneKind::MenuHome || kind == DecorSceneKind::MenuSub) {
      m_decor.AddOrnament(WinterSprite::OrnamentRed, {edgeX, topHook},
                          36.0f * s, 58.0f * s);
      m_decor.AddOrnament(WinterSprite::OrnamentGold,
                          {screen.x - edgeX, topHook}, 36.0f * s, 58.0f * s);
      if (wingWidth >= 180.0f * s) {
        m_decor.AddOrnament(WinterSprite::OrnamentIce, {edgeX + 54.0f * s, topHook},
                            32.0f * s, 86.0f * s);
        m_decor.AddOrnament(WinterSprite::OrnamentIce,
                            {screen.x - edgeX - 54.0f * s, topHook}, 32.0f * s,
                            86.0f * s);
      }
      m_decor.AddProp(WinterSprite::Mistletoe, {edgeX + 26.0f * s, topHook - 18.0f * s},
                      {34.0f * s, 34.0f * s}, 0.3f);
      m_decor.AddProp(WinterSprite::Mistletoe,
                      {screen.x - edgeX - 26.0f * s, topHook - 18.0f * s},
                      {34.0f * s, 34.0f * s}, 1.8f, false, true);
    }
  }

  // Side-wing evergreen grove when layout leaves generous horizontal breathing room
  const float minWingNeeded =
      (kind == DecorSceneKind::Gameplay) ? 145.0f * s : 132.0f * s;
  if (wingWidth >= minWingNeeded) {
    const float treeXLeft =
        std::clamp(wingWidth * 0.44f, 56.0f * s, 145.0f * s);
    const float treeXRight = screen.x - treeXLeft;
    const float tScale = (kind == DecorSceneKind::Gameplay) ? 0.80f : 1.0f;
    const float leftBase = groundY(treeXLeft);
    const float giftRedX = treeXLeft + 34.0f * s * tScale;
    const float caneX = std::max(22.0f * s, treeXLeft - 34.0f * s);
    const float giftGoldX = treeXRight - 36.0f * s * tScale;
    const float giftBlueX = treeXRight - 66.0f * s;

    m_decor.AddProp(WinterSprite::PineTreeB, {treeXLeft, leftBase},
                    glm::vec2(106.0f, 142.0f) * (s * tScale), 0.4f, true, false);
    m_decor.AddProp(WinterSprite::GiftRed,
                    {giftRedX, groundY(giftRedX)},
                    glm::vec2(34.0f, 34.0f) * (s * tScale));
    if (kind == DecorSceneKind::MenuHome) {
      m_decor.AddProp(WinterSprite::CandyCane,
                      {caneX, groundY(caneX)},
                      glm::vec2(28.0f, 38.0f) * s, 0.2f);
    }

    m_decor.AddProp(WinterSprite::PineTreeA, {treeXRight, groundY(treeXRight)},
                    glm::vec2(106.0f, 142.0f) * (s * tScale), 1.5f, false, true);
    m_decor.AddProp(WinterSprite::GiftGold,
                    {giftGoldX, groundY(giftGoldX)},
                    glm::vec2(34.0f, 34.0f) * (s * tScale));
    if (wingWidth >= 195.0f * s && kind == DecorSceneKind::MenuHome) {
      m_decor.AddProp(WinterSprite::GiftBlue, {giftBlueX, groundY(giftBlueX)},
                      glm::vec2(30.0f, 30.0f) * s);
      m_decor.AddProp(
          WinterSprite::Wreath,
          {treeXLeft + 34.0f * s,
           std::min(screen.y * 0.45f, leftBase + 158.0f * s)},
          glm::vec2(44.0f, 44.0f) * s, 0.6f);
    }
  }
}

bool WinterWorld::HandleInput(const InputManager &input, glm::vec2 mouseFb,
                              const Settings &cfg, bool allowSnowInteraction,
                              bool allowSnowmanBuilder, bool isGameplayScreen) {
  if (!m_loaded) {
    return false;
  }
  m_allowAmbientEggs = allowSnowInteraction;
  m_isGameplayScreen = isGameplayScreen;
  m_allowSnowmanBuilder = allowSnowmanBuilder;
  const glm::vec2 screen = m_snow.ScreenSize();
  const float dpiScale = std::clamp(screen.y / 800.0f, 0.90f, 2.25f);
  const float normX = std::clamp(mouseFb.x / std::max(1.0f, screen.x), 0.0f, 1.0f);

  if (allowSnowInteraction && input.IsMouseButtonJustPressed(MouseButtons::LEFT)) {
    glm::vec2 hitFlake{};
    if (m_snow.TryClickGoldenFlake(mouseFb, 28.0f * dpiScale, hitFlake)) {
      m_saveData.easterEggMask |= EasterEggs::kBitGoldenFlake;
      m_saveData.unlockedAccessoriesMask |= SnowmanSystem::kAccGoldCrownBit;
      m_audioCues.push_back(
          {static_cast<int>(SFX_ID::FestiveChime), normX, 1.0f, 1.0f, 0.25f});
      m_dirty = true;
      return true;
    }
    if (m_easterEggs.HandleInput(input, mouseFb, true, m_saveData, m_snow,
                                 m_audioCues)) {
      m_dirty = true;
      return true;
    }
    if (cfg.snowplowEnabled && m_plow.HandleInput(input, mouseFb)) {
      m_honkedPlow = true;
      return true;
    }
  }

  if (allowSnowmanBuilder) {
    const auto smRes = m_snowmen.HandleInput(input, mouseFb, screen, m_snow, true);
    if (smRes.mutated) {
      m_snow.EmitPixelBurst(smRes.hitPos, 16, 1.0f);
      m_audioCues.push_back(
          {static_cast<int>(SFX_ID::SnowScatter), normX, 1.0f, 0.8f, 0.0f});
      m_dirty = true;
    } else if (smRes.waved) {
      m_audioCues.push_back(
          {static_cast<int>(SFX_ID::FestiveChime), normX, 1.12f, 0.72f, 0.0f});
    }
    if (smRes.consumed) {
      return true;
    }
  }

  if (!cfg.interactiveSnow || !allowSnowInteraction) {
    return false;
  }

  auto isBlockedMousePos = [&](glm::vec2 pt) -> bool {
    return std::ranges::any_of(m_snow.Obstacles(), [&](const UiObstacleRect &obs) {
      if (isGameplayScreen && obs.protectPlayfield &&
          std::abs(pt.x - obs.center.x) <= obs.size.x * 0.5f + 12.f &&
          std::abs(pt.y - obs.center.y) <= obs.size.y * 0.5f + 12.f) {
        return true;
      }
      return obs.blockFlakes &&
             std::abs(pt.x - obs.center.x) <= obs.size.x * 0.5f &&
             std::abs(pt.y - obs.center.y) <= obs.size.y * 0.5f;
    });
  };

  if (m_snowballs.IsHoldingSnowball()) {
    if (input.IsMouseButtonJustReleased(MouseButtons::LEFT) ||
        !input.IsMouseButtonPressed(MouseButtons::LEFT)) {
      glm::vec2 heldPos{};
      float heldRadius = 0.0f;
      bool canStackSnowman = false;
      bool canStackLooseBall = false;
      if (allowSnowmanBuilder &&
          m_snowballs.HeldSnowballInfo(heldPos, heldRadius)) {
        glm::vec2 targetCenter{};
        bool isStack = false;
        canStackSnowman = m_snowmen.PreviewPlacement(
            heldPos, heldRadius, screen, m_snow, targetCenter, isStack);
        if (!canStackSnowman) {
          canStackLooseBall = m_snowballs.PreviewStackTarget(
              heldPos, heldRadius, dpiScale, targetCenter);
        }
      }
      const bool allowStackSnap = canStackSnowman || canStackLooseBall;
      const auto outcome = m_snowballs.EndDrag(
          m_mouseVel, dpiScale, allowStackSnap, !allowSnowmanBuilder, &m_snow);
      if (outcome.wasHeld) {
        const float pxNorm =
            std::clamp(outcome.pos.x / std::max(1.0f, screen.x), 0.0f, 1.0f);
        if (outcome.snappedToStack && allowSnowmanBuilder) {
          uint32_t placedId = 0;
          if (canStackSnowman) {
            placedId = m_snowmen.PlaceSnowball(
                outcome.pos, outcome.radius, screen, m_snow, true,
                m_saveData.unlockedAccessoriesMask);
          } else {
            glm::vec2 basePos{};
            float baseRadius = 0.0f;
            if (m_snowballs.ConsumeStackTarget(outcome.pos, outcome.radius,
                                               dpiScale, basePos, baseRadius)) {
              placedId = m_snowmen.CreateSnowmanFromPair(
                  basePos, baseRadius, outcome.pos, outcome.radius, screen,
                  m_snow, true, m_saveData.unlockedAccessoriesMask);
            }
          }
          if (placedId != 0 && m_snowmen.IsSnowmanId(placedId)) {
            m_saveData.easterEggMask |= EasterEggs::kBitSnowmanSurprise;
          }
          m_audioCues.push_back(
              {static_cast<int>(SFX_ID::SnowCrunch), pxNorm, 1.05f, 0.85f, 0.0f});
          m_dirty = true;
        } else if (glm::length(m_mouseVel) >
                   SnowballSystem::PlaceSpeedThreshold(dpiScale) * 1.15f) {
          m_audioCues.push_back(
              {static_cast<int>(SFX_ID::SnowballThrow), pxNorm, 1.0f, 0.9f, 0.0f});
        } else {
          m_audioCues.push_back(
              {static_cast<int>(SFX_ID::SnowCrunch), pxNorm, 0.95f, 0.55f, 0.0f});
          m_dirty = true;
        }
      }
      return true;
    }
    return true;
  } else if (input.IsMouseButtonJustPressed(MouseButtons::LEFT) &&
             !isBlockedMousePos(mouseFb)) {
    if (m_snowballs.TryPickUp(mouseFb, dpiScale)) {
      m_audioCues.push_back(
          {static_cast<int>(SFX_ID::SnowCrunch), normX, 1.06f, 0.72f, 0.0f});
      m_dirty = true;
      return true;
    }
    float looseRadius = 0.0f;
    glm::vec2 looseCenter{};
    if (allowSnowmanBuilder &&
        m_snowmen.TryPickUpLooseSnowball(mouseFb, screen, m_snow, looseRadius,
                                         looseCenter) &&
        m_snowballs.BeginDragWithRadius(mouseFb, looseRadius)) {
      m_audioCues.push_back(
          {static_cast<int>(SFX_ID::SnowCrunch), normX, 1.08f, 0.72f, 0.0f});
      m_dirty = true;
      return true;
    }
    if (m_snowballs.BeginDrag(mouseFb, m_snow)) {
      m_audioCues.push_back(
          {static_cast<int>(SFX_ID::SnowCrunch), normX, 1.0f, 0.72f, 0.0f});
      m_dirty = true;
      return true;
    }
  }
  return false;
}

void WinterWorld::Update(float dt, const Settings &cfg,
                         const PerfSnapshot &perf, glm::vec2 mouseFb,
                         bool mouseInsideWindow) {
  if (!m_loaded || dt <= 0.0f) {
    return;
  }
  const float cdt = std::min(dt, 0.05f);
  m_frostTime += cdt;

  if (mouseInsideWindow && m_hasMouseSample) {
    const glm::vec2 instVel = (mouseFb - m_lastMouseFb) / std::max(0.001f, cdt);
    m_mouseVel += (instVel - m_mouseVel) * std::min(1.0f, cdt * 18.0f);
  } else if (!mouseInsideWindow) {
    m_mouseVel *= std::exp(-8.0f * cdt);
  }
  m_lastMouseFb = mouseFb;
  m_hasMouseSample = mouseInsideWindow;

  if (m_snowballs.IsHoldingSnowball()) {
    m_snowballs.UpdateDrag(mouseFb, m_mouseVel, cdt, m_snow);
  }

  m_snow.Update(cdt, mouseFb, m_mouseVel, mouseInsideWindow, cfg.snowIntensity,
                cfg.snowAccumulation, cfg.interactiveSnow, cfg.reducedMotion,
                perf);

  const float dpiScale =
      std::clamp(m_snow.ScreenSize().y / 800.0f, 0.90f, 2.25f);
  const auto extraSpans = m_snowballs.ActiveGroundSpans(dpiScale);
  m_plow.Update(cdt, m_snow, m_snowmen, cfg, perf, m_snow.ScreenSize(),
                &extraSpans);

  m_snowballs.Update(
      cdt, m_snow,
      [this](glm::vec2 pos, float rad) {
        m_dirty = true;
        if (rad >= 9.0f) {
          const float normX = std::clamp(
              pos.x / std::max(1.0f, m_snow.ScreenSize().x), 0.0f, 1.0f);
          m_audioCues.push_back(
              {static_cast<int>(SFX_ID::SnowballShatter), normX,
               Random::Float(0.92f, 1.12f), 0.78f, 0.0f});
        }
      },
      [this, dpiScale](glm::vec2 pos, float rad, glm::vec2 vel) {
        const float speed = glm::length(vel);
        const float hitCutoff = SnowballSystem::ShatterNormalSpeed(dpiScale) * 0.55f;
        if (speed >= hitCutoff && m_plow.CheckSnowballHit(pos, rad, m_snow)) {
          return true;
        }
        bool hitOrn = false;
        const bool isFastOrHigh =
            (speed >= hitCutoff) || (pos.y > m_snow.ScreenSize().y * 0.35f);
        if (isFastOrHigh && m_decor.CheckSnowballHit(pos, rad, m_snow, hitOrn)) {
          const float normX = std::clamp(
              pos.x / std::max(1.0f, m_snow.ScreenSize().x), 0.0f, 1.0f);
          m_audioCues.push_back(
              {static_cast<int>(hitOrn ? SFX_ID::OrnamentClink
                                       : SFX_ID::SnowballShatter),
               normX, hitOrn ? Random::Float(0.95f, 1.15f) : 1.0f, 0.75f,
               0.0f});
          return true;
        }
        return false;
      },
      [this](glm::vec2 basePos, float baseRadius, glm::vec2 topPos,
             float topRadius) {
        if (!m_allowSnowmanBuilder) {
          return false;
        }
        const uint32_t id = m_snowmen.CreateSnowmanFromPair(
            basePos, baseRadius, topPos, topRadius, m_snow.ScreenSize(), m_snow,
            true, m_saveData.unlockedAccessoriesMask);
        if (id != 0 && m_snowmen.IsSnowmanId(id)) {
          m_saveData.easterEggMask |= EasterEggs::kBitSnowmanSurprise;
        }
        const float normX = std::clamp(
            basePos.x / std::max(1.0f, m_snow.ScreenSize().x), 0.0f, 1.0f);
        m_audioCues.push_back(
            {static_cast<int>(SFX_ID::SnowCrunch), normX, 1.05f, 0.85f, 0.0f});
        m_dirty = true;
        return true;
      },
      [this, dpiScale](glm::vec2 pos, float rad, glm::vec2 vel) {
        if (!m_allowSnowmanBuilder) {
          return false;
        }
        const float speed = glm::length(vel);
        if (speed >= SnowballSystem::ShatterNormalSpeed(dpiScale)) {
          return false;
        }
        glm::vec2 crown{};
        bool isStack = false;
        if (m_snowmen.PreviewPlacement(pos, rad, m_snow.ScreenSize(), m_snow,
                                       crown, isStack) &&
            isStack) {
          const uint32_t id = m_snowmen.PlaceSnowball(
              pos, rad, m_snow.ScreenSize(), m_snow, true,
              m_saveData.unlockedAccessoriesMask);
          if (id != 0 && m_snowmen.IsSnowmanId(id)) {
            m_saveData.easterEggMask |= EasterEggs::kBitSnowmanSurprise;
          }
          const float normX = std::clamp(
              pos.x / std::max(1.0f, m_snow.ScreenSize().x), 0.0f, 1.0f);
          m_audioCues.push_back(
              {static_cast<int>(SFX_ID::SnowCrunch), normX, 1.05f, 0.85f, 0.0f});
          m_dirty = true;
          return true;
        }
        return false;
      },
      m_allowSnowmanBuilder);

  m_snowmen.Update(cdt, mouseFb, m_snow.ScreenSize(), cfg.reducedMotion);
  m_decor.Update(cdt, mouseFb, m_mouseVel, mouseInsideWindow, cfg.reducedMotion,
                 m_snow.WindVelocityX());
  m_easterEggs.Update(cdt, m_snow.ScreenSize(), cfg,
                      cfg.decorationsEnabled && m_allowAmbientEggs,
                      m_isGameplayScreen, m_snow, m_snowballs, m_saveData,
                      m_audioCues);

  if (m_dirty) {
    m_autosaveTimer += cdt;
    if (m_autosaveTimer >= 3.0f) {
      FlushSave();
    }
  }
}

void WinterWorld::RenderBackdropSnow(Renderer &renderer,
                                     const glm::mat4 &proj,
                                     const Settings &cfg) const {
  if (!m_loaded) {
    return;
  }
  renderer.SetWinterAtlasEnv(m_frostTime, Theme::LightBlend());
  if (cfg.decorationsEnabled) {
    const float frostInt = cfg.reducedMotion ? 0.55f : 0.85f;
    renderer.DrawFrostCorners(m_snow.ScreenSize(), m_frostTime, frostInt,
                              Theme::LightBlend(), 0.65f);
    m_easterEggs.RenderBackdropExtras(renderer, m_snow.ScreenSize(),
                                      cfg.reducedMotion);
  }
  m_snow.RenderBackgroundSnow(renderer, proj);
}

void WinterWorld::RenderForeground(const Theme::Canvas &ui, const Settings &cfg,
                                   const PerfSnapshot &perf) const {
  if (!m_loaded) {
    return;
  }
  ui.renderer.SetWinterAtlasEnv(m_frostTime, Theme::LightBlend());
  const glm::vec2 screen = m_snow.ScreenSize();
  if (cfg.snowAccumulation) {
    m_snow.RenderAccumulation(ui.renderer, ui.projection, perf.softShadows);
  }
  m_plow.RenderTracks(ui);
  if (cfg.decorationsEnabled) {
    m_decor.RenderPropsAndGarlands(ui, perf.softShadows, cfg.reducedMotion);
  }

  // Depth sort snowplow smoothly behind vs ahead of snowmen when detouring around them
  if (m_plow.IsForegroundDetour()) {
    m_snowmen.RenderSnowmen(ui, m_snow, screen, perf.softShadows);
    m_plow.Render(ui, m_snow, perf.softShadows);
  } else {
    m_plow.Render(ui, m_snow, perf.softShadows);
    m_snowmen.RenderSnowmen(ui, m_snow, screen, perf.softShadows);
  }

  if (cfg.decorationsEnabled) {
    m_easterEggs.RenderForegroundExtras(ui, screen, m_snow, perf.softShadows);
  }
  m_snowballs.Render(ui, perf.softShadows);

  // Show a crisp gold ring ONLY when holding directly in contact over a snowman/ball crown to stack!
  glm::vec2 heldPos{};
  float heldRadius = 0.0f;
  if (m_allowSnowmanBuilder && m_snowballs.HeldSnowballInfo(heldPos, heldRadius)) {
    const float dpiScale = std::clamp(screen.y / 800.0f, 0.90f, 2.25f);
    const bool slowEnough =
        glm::length(m_mouseVel) <=
        SnowballSystem::PlaceSpeedThreshold(dpiScale);
    glm::vec2 targetCenter{};
    bool isStack = false;
    const bool hasStack =
        m_snowmen.PreviewPlacement(heldPos, heldRadius, screen, m_snow,
                                   targetCenter, isStack) ||
        m_snowballs.PreviewStackTarget(heldPos, heldRadius, dpiScale,
                                       targetCenter);
    if (slowEnough && hasStack) {
      const float r = std::clamp(heldRadius, 9.0f, 44.0f);
      ui.renderer.DrawRoundedPanel(
          targetCenter - glm::vec2(r), glm::vec2(r * 2.0f),
          Theme::Alpha(Theme::HolidayGold, 0.16f), r,
          std::max(1.5f, 1.8f * dpiScale),
          Theme::Alpha(Theme::HolidayGold, 0.85f), ui.projection);
    }
  }

  if (cfg.decorationsEnabled) {
    m_decor.RenderOrnaments(ui, perf.softShadows);
  }
  m_snow.RenderForegroundSnow(ui.renderer, ui.projection);
}

void WinterWorld::DrainAudioEvents(AudioManager &audio, float screenW) {
  (void)screenW;
  for (const auto &cue : m_audioCues) {
    if (cue.sfxId >= 0 && cue.sfxId < static_cast<int>(SFX_ID::Count)) {
      audio.PlaySpatial(static_cast<SFX_ID>(cue.sfxId), cue.normX, cue.pitch,
                        cue.gain);
      if (cue.duck > 0.01f) {
        audio.TriggerDuck(cue.duck, 0.35f);
      }
    }
  }
  m_audioCues.clear();
}

void WinterWorld::ClearSnow() {
  m_snow.ClearSnow();
  m_snowballs.Clear();
  m_plow.Reset();
  m_dirty = true;
  FlushSave();
}

void WinterWorld::ClearSnowmen() {
  m_snowmen.ClearAll();
  m_dirty = true;
  FlushSave();
}

void WinterWorld::ClearAll() {
  m_snow.ClearSnow();
  m_snowballs.Clear();
  m_snowmen.ClearAll();
  m_snowmen.ClearPendingTombstones();
  m_pendingDeletedSnowmen.clear();
  m_pendingDeletedAccessories.clear();
  m_plow.Reset();
  m_decor.Clear();
  m_saveData = WinterSaveData{};
  m_saveData.seasonYear = 2026;
  WinterSave::Remove(m_saveDir);
  (void)WinterSave::LoadSyncState(m_saveDir, m_syncState);
  m_dirty = false;
}

} // namespace Seasonal
