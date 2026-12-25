#include "SnowplowAgent.h"
#include "Core/Keys.h"
#include "Core/Random.h"
#include "Seasonal/WinterPixelArt.h"
#include <SDL3/SDL_keyboard.h>
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace Seasonal {
namespace {
constexpr float kCruiseSpeed = 108.0f;
constexpr float kStruggleSpeed = 44.0f;
constexpr float kDetourSpeed = 72.0f;
constexpr float kOffscreenPad = 145.0f;

void DrawSpriteWithPivot(Renderer &renderer, WinterSprite sprite, glm::vec2 pos,
                          glm::vec2 size, float angleRad, float dirSign,
                          const glm::vec4 &tint = glm::vec4(1.0f),
                          float emissiveBoost = 0.0f) {
  DrawPixelSpriteSized(renderer, sprite, pos, size, angleRad, dirSign < 0.0f,
                       tint, emissiveBoost, false);
}
} // namespace

SnowplowAgent::SnowplowAgent() { Reset(); }

void SnowplowAgent::Reset() {
  m_state = PlowState::ParkedOffscreen;
  m_resumeState = PlowState::Plowing;
  m_posX = -kOffscreenPad;
  m_dir = 1;
  m_speed = 0.0f;
  m_wheelAngle = 0.0f;
  m_bladeLift = 0.0f;
  m_suspPhase = 0.0f;
  m_pitchRad = 0.0f;
  m_detourScale = 1.0f;
  m_detourY = 0.0f;
  m_cooldownTimer = 14.0f;
  m_stateTimer = 0.0f;
  m_blinkPhase = 0.0f;
  m_honkTimer = 0.0f;
  m_headlightFlash = 0.0f;
  m_cabSnowDepth = 0.0f;
  m_pileAhead = 0.0f;
  m_avoidTargetId = 0;
  m_pendingHonk = false;
  for (auto &e : m_exhaust) {
    e.active = false;
  }
  for (auto &t : m_tracks) {
    t.active = false;
  }
}

float SnowplowAgent::ScaleForScreen(glm::vec2 screen) {
  // Compact miniature pixel scale (~2x on 1080p/800p, 3x on MBP Retina)
  const float basePx =
      static_cast<float>(std::max(2, (IntegerPixelScale(screen) * 2) / 3));
  return basePx * 0.5f;
}

glm::vec2 SnowplowAgent::TruckCenter(glm::vec2 screen) const {
  const float px = ScaleForScreen(screen) * 2.0f * m_detourScale;
  return {m_posX, 5.5f * px + m_detourY};
}

void SnowplowAgent::Summon(glm::vec2 screen, int dir) {
  m_dir = (dir >= 0) ? 1 : -1;
  m_posX = (m_dir > 0) ? -kOffscreenPad : (screen.x + kOffscreenPad);
  m_trackAccumX = m_posX;
  m_speed = kCruiseSpeed;
  m_bladeLift = 0.0f;
  m_detourScale = 1.0f;
  m_detourY = 0.0f;
  m_stateTimer = 0.0f;
  m_avoidTargetId = 0;
  m_state = PlowState::Entering;
}

void SnowplowAgent::ToggleUserPause() {
  if (m_state == PlowState::ParkedOffscreen) {
    return;
  }
  if (m_state == PlowState::PausedByUser) {
    m_state = m_resumeState;
  } else {
    m_resumeState = m_state;
    m_state = PlowState::PausedByUser;
    m_speed = 0.0f;
  }
}

void SnowplowAgent::FlipDirection() {
  if (m_state == PlowState::ParkedOffscreen) {
    return;
  }
  m_dir = -m_dir;
  m_state = PlowState::Plowing;
  m_avoidTargetId = 0;
}

bool SnowplowAgent::ConsumeHonkEvent() {
  const bool was = m_pendingHonk;
  m_pendingHonk = false;
  return was;
}

bool SnowplowAgent::HandleInput(const InputManager &input, glm::vec2 mouseFb) {
  if (m_state == PlowState::ParkedOffscreen ||
      !input.IsMouseButtonJustPressed(MouseButtons::LEFT)) {
    return false;
  }
  const float halfW = std::max(54.0f, 32.0f * m_pxScale);
  const float hitCenterY = std::max(26.0f, 14.0f * m_pxScale);
  const float halfH = std::max(28.0f, 16.0f * m_pxScale);
  if (std::abs(mouseFb.x - m_posX) <= halfW &&
      std::abs(mouseFb.y - hitCenterY) <= halfH) {
    const bool shiftHeld =
        (SDL_GetModState() & (SDL_KMOD_SHIFT | SDL_KMOD_ALT)) != 0;
    if (shiftHeld) {
      ToggleUserPause();
    } else {
      m_honkTimer = 0.65f;
      m_headlightFlash = 1.0f;
      m_pendingHonk = true;
      m_suspPhase += 1.6f;
    }
    return true;
  }
  return false;
}

bool SnowplowAgent::CheckSnowballHit(glm::vec2 pos, float radius,
                                     SnowSimulation &snow) {
  if (m_state == PlowState::ParkedOffscreen) {
    return false;
  }
  const glm::vec2 cab{m_posX, std::max(26.0f, 14.0f * m_pxScale)};
  if (std::abs(pos.x - cab.x) <= std::max(48.0f, 28.0f * m_pxScale) + radius &&
      std::abs(pos.y - cab.y) <= std::max(26.0f, 15.0f * m_pxScale) + radius) {
    m_cabSnowDepth = std::min(1.0f, m_cabSnowDepth + 0.35f);
    m_suspPhase += 2.1f;
    snow.EmitSplash(pos, 14, 0.9f);
    return true;
  }
  return false;
}

void SnowplowAgent::SpawnExhaust(glm::vec2 origin, float intensity) {
  for (auto &e : m_exhaust) {
    if (!e.active) {
      e.active = true;
      e.pos = origin;
      e.vel = {-static_cast<float>(m_dir) * Random::Float(14.0f, 34.0f),
               Random::Float(28.0f, 52.0f) * intensity};
      e.radius = Random::Float(3.5f, 6.2f) * intensity;
      e.maxLife = Random::Float(0.65f, 1.15f);
      e.life = e.maxLife;
      return;
    }
  }
}

void SnowplowAgent::AddTrack(float x, float width) {
  auto &t = m_tracks[m_trackCursor];
  t = {x, 0.0f, width, true};
  m_trackCursor = (m_trackCursor + 1) % kMaxTracks;
}

bool SnowplowAgent::SpanContainsX(const ProtectedSnowmanSpan &span, float x,
                                  float pad) {
  return std::abs(x - span.centerX) <= (span.halfWidth + pad);
}

void SnowplowAgent::Update(float dt, SnowSimulation &snow,
                           SnowmanSystem &snowmen, const Settings &cfg,
                           const PerfSnapshot &perf, glm::vec2 screen,
                           const std::vector<ProtectedSnowmanSpan> *extraProtected) {
  (void)perf;
  if (dt <= 0.0f || screen.x <= 1.0f) {
    return;
  }
  const float cdt = std::min(dt, 0.05f);

  // Update lingering tire tracks & exhaust particles even when offscreen
  for (auto &t : m_tracks) {
    if (t.active) {
      t.age += cdt;
      if (t.age >= 5.5f) {
        t.active = false;
      }
    }
  }
  for (auto &e : m_exhaust) {
    if (!e.active) {
      continue;
    }
    e.life -= cdt;
    if (e.life <= 0.0f) {
      e.active = false;
      continue;
    }
    e.vel.x += snow.WindVelocityX() * 0.35f * cdt;
    e.pos += e.vel * cdt;
  }

  m_honkTimer = std::max(0.0f, m_honkTimer - cdt);
  m_headlightFlash = std::max(0.0f, m_headlightFlash - cdt * 1.4f);
  m_cabSnowDepth = std::max(0.0f, m_cabSnowDepth - cdt * 0.08f);
  m_blinkPhase += cdt * 6.5f;

  if (!cfg.snowplowEnabled) {
    if (IsActiveOnScreen() && m_state != PlowState::Exiting) {
      m_state = PlowState::Exiting;
    }
  }

  if (m_state == PlowState::ParkedOffscreen) {
    if (!cfg.snowplowEnabled || !cfg.snowAccumulation) {
      return;
    }
    m_cooldownTimer -= cdt;
    if (m_cooldownTimer <= 0.0f &&
        (snow.PeakFloorHeight() >= 11.5f || snow.AverageFloorHeight() >= 6.0f)) {
      const int spawnDir = (Random::Int(0, 1) == 0) ? 1 : -1;
      Summon(screen, spawnDir);
    }
    return;
  }

  const float s = ScaleForScreen(screen);
  const float px = s * 2.0f;
  m_pxScale = px * m_detourScale;
  const float bladeFrontX = m_posX + static_cast<float>(m_dir) * (29.0f * px);
  auto spans = snowmen.ProtectedSpans(screen, snow);
  if (extraProtected && !extraProtected->empty()) {
    spans.insert(spans.end(), extraProtected->begin(), extraProtected->end());
  }

  auto findBlockingSpan = [&](float lookDist) -> const ProtectedSnowmanSpan * {
    for (const auto &sp : spans) {
      const float dx = (sp.centerX - bladeFrontX) * static_cast<float>(m_dir);
      if (dx >= -sp.halfWidth - 18.0f && dx <= sp.halfWidth + lookDist) {
        return &sp;
      }
    }
    return nullptr;
  };

  auto touchesProtectedSpan = [&](float px, float pad) -> bool {
    return std::ranges::any_of(spans, [&](const ProtectedSnowmanSpan &sp) {
      return SpanContainsX(sp, px, pad);
    });
  };

  m_stateTimer += cdt;

  switch (m_state) {
  case PlowState::ParkedOffscreen:
    break;

  case PlowState::PausedByUser:
    m_speed += (0.0f - m_speed) * std::min(1.0f, cdt * 8.0f);
    break;

  case PlowState::Entering: {
    const bool insideScreen =
        (m_dir > 0) ? (m_posX >= 60.0f) : (m_posX <= screen.x - 60.0f);
    m_speed += (kCruiseSpeed - m_speed) * std::min(1.0f, cdt * 5.0f);
    if (insideScreen) {
      m_state = PlowState::Plowing;
      m_stateTimer = 0.0f;
    }
    break;
  }

  case PlowState::Plowing: {
    if (const auto *sp = findBlockingSpan(108.0f * s)) {
      m_avoidTargetId = sp->id;
      m_state = PlowState::AvoidingSnowmanSlow;
      m_stateTimer = 0.0f;
      snowmen.TriggerWave(sp->id);
      break;
    }
    const float aheadSampleX =
        bladeFrontX + static_cast<float>(m_dir) * (18.0f * s);
    const float depthAhead = snow.FloorHeightAtX(aheadSampleX);
    if (depthAhead > 34.0f && m_stateTimer > 1.2f) {
      m_state = PlowState::Struggling;
      m_stateTimer = 0.0f;
      break;
    }
    m_speed += (kCruiseSpeed - m_speed) * std::min(1.0f, cdt * 4.0f);
    m_bladeLift += (0.0f - m_bladeLift) * std::min(1.0f, cdt * 6.0f);
    m_detourScale += (1.0f - m_detourScale) * std::min(1.0f, cdt * 5.0f);
    m_detourY += (0.0f - m_detourY) * std::min(1.0f, cdt * 5.0f);
    break;
  }

  case PlowState::Struggling: {
    if (const auto *sp = findBlockingSpan(96.0f * s)) {
      m_avoidTargetId = sp->id;
      m_state = PlowState::AvoidingSnowmanSlow;
      m_stateTimer = 0.0f;
      snowmen.TriggerWave(sp->id);
      break;
    }
    m_speed += (kStruggleSpeed - m_speed) * std::min(1.0f, cdt * 6.0f);
    m_bladeLift += (0.12f - m_bladeLift) * std::min(1.0f, cdt * 6.0f);
    if (m_stateTimer >= 0.95f) {
      m_state = PlowState::Plowing;
      m_stateTimer = 0.0f;
    }
    break;
  }

  case PlowState::AvoidingSnowmanSlow: {
    m_speed += (0.0f - m_speed) * std::min(1.0f, cdt * 7.5f);
    m_bladeLift += (1.0f - m_bladeLift) * std::min(1.0f, cdt * 6.5f);
    m_detourScale += (0.88f - m_detourScale) * std::min(1.0f, cdt * 4.0f);
    m_detourY += (-5.0f * s - m_detourY) * std::min(1.0f, cdt * 4.0f);
    if (m_bladeLift >= 0.80f && m_stateTimer >= 0.25f) {
      // Check if reversing or tightly boxed near edge with snowman sitting on rim
      bool completelyBlocked = false;
      for (const auto &sp : spans) {
        if (sp.id == m_avoidTargetId && sp.halfWidth > 160.0f) {
          completelyBlocked = true;
        }
      }
      if (completelyBlocked) {
        m_state = PlowState::WaitingBlocked;
        m_stateTimer = 0.0f;
      } else {
        m_state = PlowState::AvoidingSnowmanPass;
        m_stateTimer = 0.0f;
      }
    }
    break;
  }

  case PlowState::AvoidingSnowmanPass: {
    m_bladeLift += (1.0f - m_bladeLift) * std::min(1.0f, cdt * 8.0f);
    m_detourScale += (0.88f - m_detourScale) * std::min(1.0f, cdt * 6.0f);
    m_detourY += (-5.0f * s - m_detourY) * std::min(1.0f, cdt * 6.0f);
    m_speed += (kDetourSpeed - m_speed) * std::min(1.0f, cdt * 5.0f);
    if (!findBlockingSpan(82.0f * s) && !touchesProtectedSpan(m_posX, 42.0f * s)) {
      m_avoidTargetId = 0;
      m_state = PlowState::Plowing;
      m_stateTimer = 0.0f;
    } else if (m_stateTimer > 6.5f) {
      // Fallback reversal if boxed in on narrow viewport
      m_dir = -m_dir;
      m_avoidTargetId = 0;
      m_state = PlowState::Exiting;
      m_stateTimer = 0.0f;
    }
    break;
  }

  case PlowState::WaitingBlocked: {
    m_speed += (0.0f - m_speed) * std::min(1.0f, cdt * 8.0f);
    m_bladeLift += (1.0f - m_bladeLift) * std::min(1.0f, cdt * 6.0f);
    if (m_stateTimer >= 1.6f) {
      m_dir = -m_dir;
      m_avoidTargetId = 0;
      m_state = PlowState::Exiting;
      m_stateTimer = 0.0f;
    }
    break;
  }

  case PlowState::Exiting: {
    m_bladeLift += (1.0f - m_bladeLift) * std::min(1.0f, cdt * 5.0f);
    m_speed += (kCruiseSpeed * 1.15f - m_speed) * std::min(1.0f, cdt * 5.0f);
    m_detourScale += (1.0f - m_detourScale) * std::min(1.0f, cdt * 4.0f);
    m_detourY += (0.0f - m_detourY) * std::min(1.0f, cdt * 4.0f);
    const bool leftOff = (m_dir < 0 && m_posX < -kOffscreenPad);
    const bool rightOff = (m_dir > 0 && m_posX > screen.x + kOffscreenPad);
    if (leftOff || rightOff) {
      m_state = PlowState::ParkedOffscreen;
      m_cooldownTimer = Random::Float(24.0f, 40.0f);
      return;
    }
    break;
  }
  }

  // Begin exit once plow crosses far side
  if (m_state != PlowState::Exiting && m_state != PlowState::Entering) {
    if ((m_dir > 0 && m_posX > screen.x + 24.0f) ||
        (m_dir < 0 && m_posX < -24.0f)) {
      m_state = PlowState::Exiting;
      m_stateTimer = 0.0f;
    }
  }

  const float dx = static_cast<float>(m_dir) * m_speed * cdt * s;
  m_posX += dx;
  const float wheelRadiusPx = 15.0f * s;
  m_wheelAngle -= dx / std::max(4.0f, wheelRadiusPx);

  if (std::abs(m_speed) > 8.0f) {
    m_suspPhase += cdt * (m_state == PlowState::Struggling ? 18.0f : 9.0f);
    const float pitchTarget =
        (m_state == PlowState::Struggling)
            ? std::sin(m_suspPhase * 1.2f) * 0.055f
            : std::sin(m_suspPhase) * 0.015f;
    m_pitchRad += (pitchTarget - m_pitchRad) * std::min(1.0f, cdt * 12.0f);
  } else {
    m_pitchRad *= std::exp(-8.0f * cdt);
  }

  // Engage blade snow pushing ONLY outside protected snowman islands
  const float activeBladeX = m_posX + static_cast<float>(m_dir) * (28.0f * px);
  const float spillFrontX = activeBladeX + static_cast<float>(m_dir) * (14.0f * px);
  if ((m_state == PlowState::Plowing || m_state == PlowState::Struggling) &&
      m_bladeLift < 0.35f && !touchesProtectedSpan(activeBladeX, 18.0f * s) &&
      !touchesProtectedSpan(spillFrontX, 16.0f * s)) {
    const float pushed =
        snow.PushFloorSnowWave(activeBladeX, m_dir, 24.0f * px, 22.0f * px);
    m_pileAhead += (std::min(16.0f, pushed * 0.032f) - m_pileAhead) *
                   std::min(1.0f, cdt * 7.0f);
    if (pushed > 10.0f && Random::Float(0.0f, 1.0f) < cdt * 12.0f) {
      snow.EmitSplash({activeBladeX, 8.0f * px + m_pileAhead * 0.45f}, 1, 0.42f);
    }
  } else {
    m_pileAhead *= std::exp(-5.0f * cdt);
  }

  // Tire tracks behind rear wheel (only outside protected spans)
  if (std::abs(m_posX - m_trackAccumX) >= 11.0f * px) {
    m_trackAccumX = m_posX;
    if (!touchesProtectedSpan(m_posX, 16.0f * px)) {
      AddTrack(m_posX, 12.0f * px);
      if (m_bladeLift < 0.4f) {
        snow.CarveTrackIndent(m_posX, 8.0f * px, 0.18f);
      }
    }
  }

  // Exhaust puffs emerge from the top of the silver vertical stack behind cab
  if (WantsEngineAudio()) {
    const float rate = (m_state == PlowState::Struggling) ? 14.0f : 5.5f;
    m_exhaustAccum += cdt * rate;
    if (m_exhaustAccum >= 1.0f) {
      m_exhaustAccum -= 1.0f;
      const glm::vec2 stackOrigin{
          m_posX - static_cast<float>(m_dir) * (10.0f * m_pxScale),
          24.0f * m_pxScale + m_detourY};
      SpawnExhaust(stackOrigin,
                   m_state == PlowState::Struggling ? 1.25f : 0.85f);
    }
  }
}

void SnowplowAgent::RenderTracks(const Theme::Canvas &ui) const {
  const glm::vec4 trackCol = Theme::Alpha(Theme::SnowShadow, 0.48f);
  ui.renderer.BeginBatchQuads();
  for (const auto &t : m_tracks) {
    if (!t.active) {
      continue;
    }
    const float a = std::max(0.0f, 1.0f - t.age / 5.5f);
    glm::mat4 m = glm::translate(glm::mat4(1.0f), {t.x, 3.0f, 0.0f});
    m = glm::scale(m, {t.width, 3.5f, 1.0f});
    ui.renderer.AddQuadToBatch(m, Theme::Alpha(trackCol, 0.35f * a));
  }
  ui.renderer.EndBatchQuads();
}

void SnowplowAgent::Render(const Theme::Canvas &ui, const SnowSimulation &snow,
                           bool softShadows) const {
  (void)snow;
  if (m_state == PlowState::ParkedOffscreen) {
    return;
  }
  const glm::vec2 screen = snow.ScreenSize();
  const auto basePx = ScaleForScreen(screen) * 2.0f;
  const float pxScale = basePx * m_detourScale;
  const float s = ScaleForScreen(screen) * m_detourScale;
  const auto d = static_cast<float>(m_dir);
  const float suspBounce =
      (std::abs(m_speed) > 8.0f ? std::sin(m_suspPhase * 2.0f) * 0.55f * pxScale
                                : 0.0f);
  const glm::vec2 origin = TruckCenter(screen) + glm::vec2(0.0f, suspBounce);

  // 1) C++ pixel-art exhaust smoke puffs rendered via atlas pipeline
  if (!m_exhaust.empty() && ui.renderer.HasWinterAtlas()) {
    for (const auto &e : m_exhaust) {
      if (!e.active) {
        continue;
      }
      const float frac = std::clamp(e.life / e.maxLife, 0.0f, 1.0f);
      const float sz =
          std::max(pxScale * 3.0f, e.radius * (1.25f * pxScale) * (1.45f - 0.45f * frac));
      DrawPixelSpriteSized(ui.renderer, WinterSprite::PlowSmokePuff, e.pos,
                           {sz, sz}, (1.0f - frac) * 0.6f * d, d < 0.0f,
                           Theme::Alpha(glm::vec4(1.0f), frac * 0.72f));
    }
  }

  // 2) Rounded ground contact shadow & warm headlight beam from front lamp
  if (softShadows) {
    const float shW = 54.0f * pxScale;
    const float shH = std::max(4.0f, 5.0f * pxScale);
    ui.renderer.DrawRoundedPanel(
        {origin.x + d * 2.0f * pxScale - shW * 0.5f, 1.0f + m_detourY},
        {shW, shH}, Theme::Alpha(Theme::ShadowColor, 0.44f), shH * 0.5f, 0.0f,
        Theme::ShadowColor, ui.projection);
  }

  const float beamPulse = 0.85f + 0.15f * std::sin(m_blinkPhase * 0.5f) +
                          0.65f * m_headlightFlash;
  const float beamLen = 58.0f * pxScale;
  const glm::vec2 beamStart{origin.x + d * 22.0f * pxScale,
                            origin.y + 10.5f * pxScale};
  ui.renderer.BeginBatchQuads();
  for (int seg = 0; seg < 6; ++seg) {
    const float f = static_cast<float>(seg) / 6.0f;
    const float segW = std::round(beamLen * 0.22f);
    const float segH = std::round((5.0f + f * 13.0f) * pxScale);
    const glm::vec2 p = glm::round(
        beamStart +
        glm::vec2(d * (f * beamLen + segW * 0.35f), -f * 3.5f * pxScale));
    glm::mat4 m = glm::translate(glm::mat4(1.0f), {p, 0.0f});
    m = glm::scale(m, {segW, segH, 1.0f});
    ui.renderer.AddQuadToBatch(
        m, Theme::Alpha(Theme::HolidayGold, (0.17f - f * 0.025f) * beamPulse));
  }
  ui.renderer.EndBatchQuads();

  // 3) Articulated pixel-art chassis, wheel-well tires & hydraulic front blade
  if (ui.renderer.HasWinterAtlas()) {
    const glm::vec2 chassisSize =
        GetWinterSpriteRect(WinterSprite::PlowChassis).pixelSize * pxScale;
    DrawSpriteWithPivot(ui.renderer, WinterSprite::PlowChassis, origin,
                        chassisSize, m_pitchRad * d, d, glm::vec4(1.0f),
                        m_headlightFlash * 1.4f);

    const glm::vec2 wheelSize =
        GetWinterSpriteRect(WinterSprite::PlowWheel).pixelSize * pxScale;
    for (float wx : {-13.5f, 13.5f}) {
      const glm::vec2 wp =
          origin +
          glm::vec2(d * wx * pxScale, 1.8f * pxScale - suspBounce * 0.55f);
      DrawSpriteWithPivot(ui.renderer, WinterSprite::PlowWheel, wp, wheelSize,
                          m_wheelAngle, d);
    }

    const glm::vec2 bladeSize =
        GetWinterSpriteRect(WinterSprite::PlowBlade).pixelSize * pxScale;
    const glm::vec2 bladePivot =
        origin + glm::vec2(d * 24.5f * pxScale,
                           (2.5f + m_bladeLift * 5.8f) * pxScale);
    const float bladeTilt = d * (m_bladeLift * 0.34f + m_pitchRad * 0.7f);
    DrawSpriteWithPivot(ui.renderer, WinterSprite::PlowBlade, bladePivot,
                        bladeSize, bladeTilt, d);
  }

  // 4) C++ pixel-art curling snow wave ahead of blade & cozy snow cap on cab roof
  if (m_pileAhead > 0.6f && m_bladeLift < 0.5f && ui.renderer.HasWinterAtlas()) {
    const float waveScale = std::clamp(0.65f + m_pileAhead * 0.055f, 0.65f, 1.35f);
    const glm::vec2 waveSz =
        GetWinterSpriteRect(WinterSprite::PlowSnowWave).pixelSize *
        (pxScale * 0.62f * waveScale);
    DrawSpriteWithPivot(ui.renderer, WinterSprite::PlowSnowWave,
                        {origin.x + d * 32.0f * pxScale, 1.0f + m_detourY},
                        waveSz, 0.0f, d);
  }
  if (m_cabSnowDepth > 0.05f) {
    const float capW = 15.0f * pxScale;
    const float capH = (1.6f + m_cabSnowDepth * 2.8f) * pxScale;
    ui.renderer.DrawRoundedPanel(
        {origin.x - d * 0.5f * pxScale - capW * 0.5f,
         origin.y + 17.5f * pxScale},
        {capW, capH}, Theme::SnowLit, capH * 0.45f, 0.0f, Theme::SnowLit,
        ui.projection);
  }

  // 5) Soft circular amber roof lightbar glow anchored atop the cab roof
  const bool hazardOn = (m_state == PlowState::AvoidingSnowmanSlow ||
                         m_state == PlowState::AvoidingSnowmanPass ||
                         m_state == PlowState::WaitingBlocked ||
                         m_state == PlowState::Struggling);
  const float strobe =
      hazardOn ? (0.45f + 0.55f * std::max(0.0f, std::sin(m_blinkPhase * 1.9f)))
               : (0.25f + 0.35f * std::max(0.0f, std::sin(m_blinkPhase * 0.8f)));
  const glm::vec2 beaconPos =
      origin + glm::vec2(d * 0.5f * pxScale, 19.2f * pxScale);
  const float glowR = (3.4f + strobe * 2.2f) * pxScale;
  ui.renderer.DrawRoundedPanel(
      beaconPos - glm::vec2(glowR), glm::vec2(glowR * 2.0f),
      Theme::Alpha(Theme::HolidayGold, strobe * 0.34f), glowR, 0.0f,
      Theme::HolidayGold, ui.projection);
  const float coreR = 1.6f * pxScale;
  ui.renderer.DrawRoundedPanel(
      beaconPos - glm::vec2(coreR), glm::vec2(coreR * 2.0f),
      Theme::HolidayGold, coreR, 0.0f, Theme::HolidayGold, ui.projection);

  if (m_honkTimer > 0.0f) {
    const float fade = std::clamp(m_honkTimer / 0.65f, 0.0f, 1.0f);
    ui.Label("BEEP!", origin + glm::vec2(d * 18.0f * pxScale, 28.0f * pxScale),
             11.0f * s, Theme::Alpha(Theme::HolidayGold, fade), "Title");
  } else if (hazardOn && ui.renderer.HasWinterAtlas()) {
    const float bounce = std::abs(std::sin(m_blinkPhase)) * 2.2f * pxScale;
    DrawPixelSprite(ui.renderer, WinterSprite::EmoteSpark,
                    origin + glm::vec2(d * 6.0f * pxScale,
                                       27.0f * pxScale + bounce),
                    std::max(1.5f, pxScale * 0.6f), 0.0f, false,
                    glm::vec4(1.0f), 0.7f);
  }
}

} // namespace Seasonal
