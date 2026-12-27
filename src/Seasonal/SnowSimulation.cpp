#include "SnowSimulation.h"
#include "Core/Random.h"
#include "Seasonal/WinterPixelArt.h"
#include "UI/Theme.h"
#include <algorithm>
#include <cmath>

namespace Seasonal {
  namespace {
    constexpr float kMaxFloorDepthPx = 88.0f;
    constexpr float kMaxLedgeDepthPx = 14.0f;
    // Scale fresh snowfall only. Moving existing snow must preserve its mass.
    constexpr float kAccumulationMultiplier = 2.5f;

    size_t BaseFlakeCountFor(SnowIntensity intensity) {
      switch (intensity) {
        case SnowIntensity::Low:
          return 360;
        case SnowIntensity::Medium:
          return 920;
        case SnowIntensity::High:
          return 1920;
        case SnowIntensity::Blizzard:
          return 3360;
      }
      return 1600;
    }
  } // namespace

  SnowSimulation::SnowSimulation() {
    m_flakes.resize(kMaxFlakes);
    m_splashes.reserve(kMaxSplashes);
    m_gpuScratch.reserve(kMaxFlakes);
    m_obstacles.reserve(32);
    BeginFreshSession();
  }

  void SnowSimulation::BeginFreshSession() {
    ClearSnow();
    ClearLedges();
    m_time = 0.0f;
    m_rampElapsed = 0.0f;
    m_activeTargetFlakes = kInitialVisibleFlakes;
    m_smoothDesiredFlakes = static_cast<float>(kInitialVisibleFlakes);
    m_snapRequested = false;
    m_smoothedInited = false;
    for (size_t i = 0; i < kMaxFlakes; ++i) {
      // Keep only 2-5 snowflakes visible on screen at startup; queue the rest
      // cleanly above the top edge so they trickle in smoothly over time.
      const bool visibleNow = (i < kInitialVisibleFlakes);
      const int layerBias = visibleNow ? ((i == 0) ? 0 : 1) : static_cast<int>(i % 10);
      InitFlake(m_flakes[i], visibleNow, layerBias);
      m_flakes[i].presence = visibleNow ? 1.0f : 0.0f;
    }
  }

  void SnowSimulation::SnapRampToTarget() {
    m_rampElapsed = kStartupRampDurationSec;
    m_snapRequested = true;
  }

  void SnowSimulation::Resize(glm::vec2 fbSize) {
    if (fbSize.x <= 1.0f || fbSize.y <= 1.0f) {
      return;
    }
    const glm::vec2 prev = m_screen;
    if (std::abs(prev.x - fbSize.x) <= 1.0f &&
        std::abs(prev.y - fbSize.y) <= 1.0f) {
      m_screen = fbSize;
      return;
    }
    m_screen = fbSize;
    ClearLedges();

    // Remap all active flakes & splashes across full framebuffer dimensions so
    // switching from 1x window defaults to HiDPI Retina / fullscreen never clusters
    // particles in the bottom-left corner.
    if (prev.x > 1.0f && prev.y > 1.0f) {
      const float sx = fbSize.x / prev.x;
      const float sy = fbSize.y / prev.y;
      for (auto &f : m_flakes) {
        f.pos.x *= sx;
        f.pos.y *= sy;
      }
      for (auto &sp : m_splashes) {
        sp.pos.x *= sx;
        sp.pos.y *= sy;
      }
    }
  }

  void SnowSimulation::ClearSnow() {
    m_floorHeightPx.fill(0.0f);
    for (auto &ledge : m_ledges) {
      ledge.heights.fill(0.0f);
    }
    m_splashes.clear();
  }

  void SnowSimulation::ClearLedges() {
    m_activeLedgeCount = 0;
    for (auto &ledge : m_ledges) {
      ledge.id = 0;
      ledge.touched = false;
      ledge.heights.fill(0.0f);
    }
  }

  float SnowSimulation::PeakLedgeHeight() const {
    float peak = 0.0f;
    for (size_t i = 0; i < m_activeLedgeCount; ++i) {
      for (float h : m_ledges[i].heights) {
        peak = std::max(peak, h);
      }
    }
    return peak;
  }

  void SnowSimulation::ShedLedgeSnow(const LedgeSurface &ledge,
                                     bool reducedMotion) {
    const float left = ledge.center.x - ledge.size.x * 0.5f;
    const float lBinW = ledge.size.x / static_cast<float>(kLedgeBins);
    const float topY = ledge.center.y + ledge.size.y * 0.5f;
    const float dpiScale = std::clamp(m_screen.y / 800.0f, 0.90f, 2.25f);
    for (size_t b = 0; b < kLedgeBins; ++b) {
      const float h = ledge.heights[b];
      if (h < 0.35f) {
        continue;
      }
      const float binX = left + (static_cast<float>(b) + 0.5f) * lBinW;
      if (reducedMotion) {
        DepositFloorSnow(binX, std::max(8.0f, lBinW * 0.6f), h * 0.55f);
        continue;
      }
      const int pieces = (h >= 5.0f) ? 2 : 1;
      const float eachMass = (h * 0.65f) / static_cast<float>(pieces);
      for (int k = 0; k < pieces; ++k) {
        if (m_splashes.size() >= kMaxSplashes) {
          DepositFloorSnow(binX, std::max(8.0f, lBinW * 0.6f), eachMass);
          continue;
        }
        const float jitterX =
          (pieces > 1) ? ((k == 0 ? -0.25f : 0.25f) * lBinW) : 0.0f;
        SnowSplash sp;
        sp.pos = {binX + jitterX + Random::Float(-2.5f, 2.5f),
                  topY + Random::Float(0.5f, std::max(1.5f, h * 0.6f))
                 };
        sp.vel = {m_windX * 0.18f + Random::Float(-26.0f, 26.0f) *dpiScale,
                  Random::Float(-22.0f, 18.0f) *dpiScale
                 };
        sp.radius = std::clamp(1.8f + h * 0.35f, 2.0f, 4.8f);
        sp.maxLife = 6.0f;
        sp.life = sp.maxLife;
        sp.alpha = 0.92f;
        sp.massPx = eachMass;
        sp.spawnY = topY;
        sp.gold = false;
        sp.pixelShard = ((b + static_cast<size_t>(k)) % 2 == 0);
        sp.fromLedge = true;
        m_splashes.push_back(sp);
      }
    }
  }

  void SnowSimulation::BeginFrameObstacles() {
    m_obstacles.clear();
    for (size_t i = 0; i < m_activeLedgeCount; ++i) {
      m_ledges[i].touched = false;
    }
  }

  void SnowSimulation::RegisterObstacle(const UiObstacleRect &rect) {
    m_obstacles.push_back(rect);
    if (!rect.accumulateTop || rect.ledgeId == 0 || rect.size.x < 24.0f) {
      return;
    }
    // Match existing ledge slot by stable id; shed snow if UI jumped or vanished.
    for (size_t i = 0; i < m_activeLedgeCount; ++i) {
      auto &ledge = m_ledges[i];
      if (ledge.id == rect.ledgeId) {
        const float dx = std::abs(rect.center.x - ledge.center.x);
        const float dy = std::abs(rect.center.y - ledge.center.y);
        const float dw = std::abs(rect.size.x - ledge.size.x);
        const float dh = std::abs(rect.size.y - ledge.size.y);
        if (dx > 14.0f || dy > 14.0f || dw > 20.0f || dh > 20.0f) {
          ShedLedgeSnow(ledge, m_lastReducedMotion);
          ledge.heights.fill(0.0f);
        } else if (dy > 2.0f || dx > 2.0f) {
          // Gentle scroll/shift shakes off a light trickle from the old edge.
          LedgeSurface trickle = ledge;
          for (size_t b = 0; b < kLedgeBins; ++b) {
            const float drop = ledge.heights[b] * 0.25f;
            trickle.heights[b] = drop;
            ledge.heights[b] -= drop;
          }
          ShedLedgeSnow(trickle, m_lastReducedMotion);
        }
        ledge.center = rect.center;
        ledge.size = rect.size;
        ledge.touched = true;
        return;
      }
    }
    if (m_activeLedgeCount < kMaxLedges) {
      auto &slot = m_ledges[m_activeLedgeCount++];
      slot.id = rect.ledgeId;
      slot.center = rect.center;
      slot.size = rect.size;
      slot.touched = true;
      slot.heights.fill(0.0f);
      return;
    }
    // Reclaim any untouched ledge slot first if capacity is tight during screen swap.
    for (size_t i = 0; i < m_activeLedgeCount; ++i) {
      if (!m_ledges[i].touched) {
        ShedLedgeSnow(m_ledges[i], m_lastReducedMotion);
        m_ledges[i].id = rect.ledgeId;
        m_ledges[i].center = rect.center;
        m_ledges[i].size = rect.size;
        m_ledges[i].touched = true;
        m_ledges[i].heights.fill(0.0f);
        return;
      }
    }
  }

  void SnowSimulation::ReconcileLedges(bool reducedMotion) {
    m_lastReducedMotion = reducedMotion;
    for (size_t i = 0; i < m_activeLedgeCount;) {
      if (!m_ledges[i].touched) {
        ShedLedgeSnow(m_ledges[i], reducedMotion);
        m_ledges[i] = m_ledges[--m_activeLedgeCount];
        m_ledges[m_activeLedgeCount] = LedgeSurface{};
        continue;
      }
      ++i;
    }
  }

  void SnowSimulation::InitFlake(Flake &f, bool randomY, int layerBias) const {
    const int roll = (layerBias >= 0) ? (layerBias % 10) : Random::Int(0, 9);
    if (roll <= 3) {
      f.layer = 0; // Far background depth
      f.radius = Random::Float(2.2f, 4.0f);
      f.vel = {Random::Float(-6.f, 6.f), -Random::Float(26.f, 42.f)};
      f.opacity = Random::Float(0.28f, 0.52f);
      f.crystalType = 1;
      f.branches = 1.0f;
    } else if (roll <= 7) {
      f.layer = 1; // Mid hero 6-fold crystal dendrites
      f.radius = Random::Float(4.2f, 7.6f);
      f.vel = {Random::Float(-10.f, 10.f), -Random::Float(46.f, 78.f)};
      f.opacity = Random::Float(0.55f, 0.88f);
      f.crystalType = 0;
      f.branches = static_cast<float>(Random::Int(2, 4));
    } else {
      f.layer = 2; // Foreground large parallax crystal & bokeh
      f.radius = Random::Float(8.0f, 13.5f);
      f.vel = {Random::Float(-14.f, 14.f), -Random::Float(80.f, 128.f)};
      f.opacity = Random::Float(0.32f, 0.62f);
      f.crystalType = Random::Int(0, 4) == 0 ? 2 : 0;
      f.branches = static_cast<float>(Random::Int(3, 4));
    }
    f.pos.x = Random::Float(-30.0f, m_screen.x + 30.0f);
    f.pos.y = randomY ? Random::Float(0.0f, m_screen.y)
              : (m_screen.y + Random::Float(8.0f, 60.0f));
    f.rotation = Random::Float(0.0f, 6.28318f);
    f.spin = Random::Float(-1.4f, 1.4f);
    f.phase = Random::Float(0.0f, 6.28318f);
    f.baseVelY = f.vel.y;
    f.presence = 1.0f;
    f.golden = false;
  }

  void SnowSimulation::SpawnGoldenFlake() {
    for (size_t i = 0; i < m_activeTargetFlakes && i < m_flakes.size(); ++i) {
      if (m_flakes[i].layer == 1 && !m_flakes[i].golden &&
          m_flakes[i].presence > 0.5f) {
        m_flakes[i].golden = true;
        m_flakes[i].radius = 12.5f;
        m_flakes[i].opacity = 0.98f;
        m_flakes[i].branches = 4.0f;
        m_flakes[i].crystalType = 0;
        m_flakes[i].pos = {Random::Float(m_screen.x * 0.14f, m_screen.x * 0.86f),
                           m_screen.y + 18.0f
                          };
        m_flakes[i].vel = {0.0f, -42.0f};
        m_flakes[i].baseVelY = m_flakes[i].vel.y;
        return;
      }
    }
  }

  bool SnowSimulation::TryClickGoldenFlake(glm::vec2 pos, float hitRadius,
      glm::vec2 &outFlakePos) {
    const float r2 = hitRadius * hitRadius;
    for (size_t i = 0; i < m_activeTargetFlakes && i < m_flakes.size(); ++i) {
      auto &f = m_flakes[i];
      if (!f.golden) {
        continue;
      }
      const glm::vec2 d = f.pos - pos;
      if (glm::dot(d, d) <= r2) {
        outFlakePos = f.pos;
        EmitGoldenClickBurst(f.pos);
        InitFlake(f, false);
        return true;
      }
    }
    return false;
  }

  bool SnowSimulation::IsOverPlayfield(glm::vec2 pos) const {
    return std::ranges::any_of(m_obstacles, [&](const UiObstacleRect & obs) {
      return obs.protectPlayfield &&
             std::abs(pos.x - obs.center.x) <= obs.size.x * 0.5f &&
             std::abs(pos.y - obs.center.y) <= obs.size.y * 0.5f;
    });
  }

  void SnowSimulation::DepositLedgeSnow(size_t ledgeIdx, float px, float amount) {
    if (ledgeIdx >= m_activeLedgeCount) {
      return;
    }
    auto &ledge = m_ledges[ledgeIdx];
    const float left = ledge.center.x - ledge.size.x * 0.5f;
    const float u = (px - left) / std::max(1.0f, ledge.size.x);
    if (u < 0.0f || u >= 1.0f) {
      return;
    }
    const size_t bin = std::min(
                         kLedgeBins - 1, static_cast<size_t>(u * static_cast<float>(kLedgeBins)));
    auto addBin = [&](size_t idx, float share) {
      ledge.heights[idx] =
        std::min(kMaxLedgeDepthPx, ledge.heights[idx] + amount * share);
    };
    addBin(bin, 0.56f);
    if (bin > 0) {
      addBin(bin - 1, 0.22f);
    }
    if (bin + 1 < kLedgeBins) {
      addBin(bin + 1, 0.22f);
    }
  }

  void SnowSimulation::Update(float dt, glm::vec2 mousePos, glm::vec2 mouseVel,
                              bool mouseValid, SnowIntensity intensity,
                              bool accumulationEnabled, bool interactiveEnabled,
                              bool reducedMotion, const PerfSnapshot &perf) {
    ReconcileLedges(reducedMotion);
    if (dt <= 0.0f || m_screen.x <= 1.0f || m_screen.y <= 1.0f) {
      return;
    }
    const float cdt = std::min(dt, 0.05f);
    m_time += cdt;

    // Scale flake count cleanly with Retina/high-res framebuffer pixel area & DPI,
    // ramping up smoothly from 2-5 initial snowflakes AND gliding seamlessly
    // whenever snowfall intensity settings change (up or down).
    const float dpiScale = std::clamp(m_screen.y / 800.0f, 0.90f, 2.25f);
    const float areaScale =
      std::clamp((m_screen.x * m_screen.y) / (960.0f * 800.0f), 1.0f, 3.2f);
    const float baseCount = std::max(
        112.0f, static_cast<float>(BaseFlakeCountFor(intensity)) * areaScale *
                    perf.densityScale);
    const size_t desired = static_cast<size_t>(std::lround(baseCount / kFlakeCountDivisor));
    const size_t fullTarget = std::min(kMaxFlakes, desired);
    m_rampElapsed = std::min(kStartupRampDurationSec, m_rampElapsed + cdt);
    const float u = std::clamp(m_rampElapsed / kStartupRampDurationSec, 0.0f, 1.0f);
    const float ease = u * u * (0.25f + 0.75f * u);
    const float targetFlakesF = std::clamp(
                                  static_cast<float>(kInitialVisibleFlakes) +
                                  static_cast<float>(fullTarget - kInitialVisibleFlakes) * ease,
                                  static_cast<float>(kInitialVisibleFlakes),
                                  static_cast<float>(fullTarget));

    const float targetWindBase =
      ((intensity == SnowIntensity::Blizzard) ? 68.0f
       : (intensity == SnowIntensity::High)   ? 42.0f
       : (intensity == SnowIntensity::Medium) ? 28.0f
       : 16.0f) *
      dpiScale;
    const float targetAccGain =
      ((intensity == SnowIntensity::Blizzard) ? 0.58f
       : (intensity == SnowIntensity::High)   ? 0.42f
       : (intensity == SnowIntensity::Medium) ? 0.30f
       : 0.20f) *
      dpiScale;
    const float targetIntensityNorm =
      (intensity == SnowIntensity::Blizzard) ? 1.0f
      : (intensity == SnowIntensity::High)   ? 0.72f
      : (intensity == SnowIntensity::Medium) ? 0.45f
      : 0.25f;

    const bool instantSnap = m_snapRequested;
    if (instantSnap) {
      m_snapRequested = false;
      m_smoothedInited = true;
      m_smoothDesiredFlakes = targetFlakesF;
      m_smoothWindBase = targetWindBase;
      m_smoothAccGain = targetAccGain;
      m_smoothIntensityNorm = targetIntensityNorm;
    } else {
      if (!m_smoothedInited) {
        m_smoothWindBase = targetWindBase;
        m_smoothAccGain = targetAccGain;
        m_smoothIntensityNorm = targetIntensityNorm;
        m_smoothedInited = true;
      }
      const float tauFlakes =
        (targetFlakesF >= m_smoothDesiredFlakes) ? 1.45f : 2.10f;
      m_smoothDesiredFlakes +=
        (targetFlakesF - m_smoothDesiredFlakes) * (1.0f - std::exp(-cdt / tauFlakes));
      const float envAlpha = 1.0f - std::exp(-cdt * 1.4f);
      m_smoothWindBase += (targetWindBase - m_smoothWindBase) * envAlpha;
      m_smoothAccGain += (targetAccGain - m_smoothAccGain) * envAlpha;
      m_smoothIntensityNorm +=
        (targetIntensityNorm - m_smoothIntensityNorm) * envAlpha;
    }

    const auto desiredFlakes = std::clamp(
                                 static_cast<size_t>(std::lround(m_smoothDesiredFlakes)),
                                 kInitialVisibleFlakes, fullTarget);

    if (desiredFlakes > m_activeTargetFlakes) {
      for (size_t i = m_activeTargetFlakes; i < desiredFlakes; ++i) {
        InitFlake(m_flakes[i], instantSnap, static_cast<int>(i % 10));
        if (!instantSnap) {
          // Stagger incoming top edge smoothly so intensity jumps thicken gradually
          m_flakes[i].pos.y = m_screen.y + Random::Float(6.0f, 180.0f);
          m_flakes[i].presence = 0.02f;
        }
      }
      m_activeTargetFlakes = desiredFlakes;
    }

    // Wind gust scheduler (glides seamlessly across intensity changes & HiDPI)
    if (reducedMotion) {
      m_windX = 6.0f * dpiScale;
      m_targetWindX = 6.0f * dpiScale;
    } else {
      m_gustTimer -= cdt;
      if (m_gustTimer <= 0.0f) {
        m_targetWindX = Random::Float(-m_smoothWindBase, m_smoothWindBase);
        m_gustTimer = Random::Float(4.0f, 10.0f);
      } else {
        m_targetWindX =
          std::clamp(m_targetWindX, -m_smoothWindBase, m_smoothWindBase);
      }
      const float sway = 10.0f * dpiScale * std::sin(m_time * 0.45f);
      m_windX += ((m_targetWindX + sway) - m_windX) * std::min(1.0f, cdt * 0.9f);
    }

    const float cursorRadius = 84.0f * dpiScale;
    const float cursorR2 = cursorRadius * cursorRadius;
    const float speedScale = reducedMotion ? 0.45f : 1.0f;
    const float dragAlphaX = 1.0f - std::exp(-3.1f * cdt);
    const float dragAlphaY = 1.0f - std::exp(-3.4f * cdt);
    const float maxFlakeVx = 280.0f * dpiScale;

    // Compress extreme trackpad flicks while keeping lively fluid swirl response.
    glm::vec2 clampedMouseVel = mouseVel;
    const float maxWakeSpeed = 680.0f * dpiScale;
    const float mouseSpeedSq = glm::dot(clampedMouseVel, clampedMouseVel);
    if (mouseSpeedSq > maxWakeSpeed * maxWakeSpeed && mouseSpeedSq > 1e-4f) {
      const float speed = std::sqrt(mouseSpeedSq);
      const float cushionedSpeed =
        maxWakeSpeed + std::min(140.0f * dpiScale, (speed - maxWakeSpeed) * 0.22f);
      clampedMouseVel *= (cushionedSpeed / speed);
    }

    // Fewer flakes land per second. Compensate only for live snowfall,
    // since offline accumulation already uses elapsed time directly.
    const float accGain = m_smoothAccGain * kAccumulationMultiplier * kFlakeCountDivisor;
    size_t highestAlive = desiredFlakes;

    for (size_t i = 0; i < m_activeTargetFlakes; ++i) {
      auto &f = m_flakes[i];
      const bool keepAlive = (i < desiredFlakes);
      if (keepAlive) {
        if (f.presence <= 0.0f) {
          InitFlake(f, instantSnap, static_cast<int>(i % 10));
          if (!instantSnap) {
            f.pos.y = m_screen.y + Random::Float(6.0f, 180.0f);
            f.presence = 0.02f;
          }
        } else if (f.presence < 1.0f) {
          f.presence = std::min(1.0f, f.presence + cdt * 1.6f);
        }
      } else {
        // Smoothly dissolve surplus snowflakes over ~2.4s instead of erasing mid-air.
        f.presence = std::max(0.0f, f.presence - cdt * 0.42f);
        if (f.presence <= 0.002f) {
          f.presence = 0.0f;
          continue;
        }
      }

      const float parallax = (f.layer == 0) ? 0.38f : (f.layer == 1 ? 0.78f : 1.28f);
      const float turb =
        reducedMotion
        ? 0.0f
        : std::sin(m_time * 2.1f + f.phase + f.pos.y * (0.014f / dpiScale)) *
        18.0f * parallax * dpiScale;
      const float targetVx = m_windX * parallax + turb;

      // Aerodynamic air viscosity settles perturbed velocity back to breeze & terminal fall.
      f.vel.x += (targetVx - f.vel.x) * dragAlphaX;
      f.vel.y += (f.baseVelY - f.vel.y) * dragAlphaY;

      if (interactiveEnabled && mouseValid && !reducedMotion) {
        const glm::vec2 delta = f.pos - mousePos;
        const float d2 = glm::dot(delta, delta);
        if (d2 > 1.0f && d2 < cursorR2) {
          const float dist = std::sqrt(d2);
          const float falloff = 1.0f - (dist / cursorRadius);
          const float weight = falloff * (0.45f + 0.55f * falloff);
          const float layerYield =
            (f.layer == 0) ? 0.32f : (f.layer == 1 ? 0.88f : 1.18f);
          const glm::vec2 dir = delta / dist;
          const glm::vec2 impulse =
            (dir * (340.0f * dpiScale) + clampedMouseVel * 2.4f) *
            (weight * layerYield * cdt);
          f.vel.x += impulse.x;
          // f.vel.y is in logical units (multiplied by dpiScale on integration).
          f.vel.y += impulse.y / dpiScale;
          f.rotation += (impulse.x - impulse.y) * (0.008f / dpiScale);
        }
      }

      f.vel.x = std::clamp(f.vel.x, -maxFlakeVx, maxFlakeVx);
      f.vel.y = std::clamp(f.vel.y, f.baseVelY - 190.0f, 165.0f);

      f.pos += glm::vec2(f.vel.x, f.vel.y * dpiScale) * (cdt * speedScale);
      if (!reducedMotion) {
        f.rotation += f.spin * cdt;
      }

      // Wrap horizontally cleanly
      const float wrapPad = 36.0f * dpiScale;
      if (f.pos.x < -wrapPad) {
        f.pos.x += m_screen.x + wrapPad * 2.0f;
      } else if (f.pos.x > m_screen.x + wrapPad) {
        f.pos.x -= m_screen.x + wrapPad * 2.0f;
      }

      // Settle on panel ledges (mid layer)
      bool settledOnLedge = false;
      if (accumulationEnabled && f.layer == 1 && !f.golden) {
        for (size_t li = 0; li < m_activeLedgeCount; ++li) {
          const auto &ledge = m_ledges[li];
          const float topY = ledge.center.y + ledge.size.y * 0.5f;
          if (std::abs(f.pos.x - ledge.center.x) <= ledge.size.x * 0.49f &&
              f.pos.y <= topY + 2.0f && f.pos.y >= topY - 10.0f) {
            DepositLedgeSnow(li, f.pos.x, accGain * 0.55f * f.presence);
            if (keepAlive) {
              InitFlake(f, false, static_cast<int>(i % 10));
            } else {
              f.presence = 0.0f;
            }
            settledOnLedge = true;
            break;
          }
        }
      }
      if (settledOnLedge) {
        if (f.presence > 0.002f) {
          highestAlive = std::max(highestAlive, i + 1);
        }
        continue;
      }

      const float floorY = accumulationEnabled ? FloorHeightAtX(f.pos.x) : 0.0f;
      if (f.pos.y <= floorY) {
        if (accumulationEnabled && f.layer >= 1 && !f.golden) {
          DepositFloorSnow(f.pos.x, std::max(14.0f * dpiScale, f.radius * 3.4f),
                           accGain * f.presence);
        }
        if (keepAlive) {
          InitFlake(f, false, static_cast<int>(i % 10));
        } else {
          f.presence = 0.0f;
        }
      }
      if (f.presence > 0.002f) {
        highestAlive = std::max(highestAlive, i + 1);
      }
    }
    m_activeTargetFlakes = highestAlive;

    // Wind redistribution & powdery slope relaxation on heightfield
    if (accumulationEnabled) {
      RelaxHeightfield(cdt);
    }

    // Update snow splash / falling ledge chunks / golden burst particles
    for (size_t i = 0; i < m_splashes.size();) {
      auto &sp = m_splashes[i];
      sp.life -= cdt;
      if (sp.life <= 0.0f) {
        if (sp.fromLedge && accumulationEnabled) {
          DepositFloorSnow(sp.pos.x, std::max(12.0f * dpiScale, sp.radius * 2.8f),
                           sp.massPx);
        }
        m_splashes[i] = m_splashes.back();
        m_splashes.pop_back();
        continue;
      }
      if (sp.fromLedge) {
        sp.vel.x += (m_windX * 0.25f +
                     std::sin(m_time * 4.8f + sp.pos.x * 0.04f) * 24.0f * dpiScale -
                     sp.vel.x) *
                    std::min(1.0f, cdt * 2.4f);
        sp.vel.y = std::max(-310.0f * dpiScale, sp.vel.y - 380.0f * dpiScale * cdt);
      } else {
        sp.vel.x *= std::exp(-1.8f * cdt);
        sp.vel.y -= 540.0f * cdt;
      }
      sp.pos += sp.vel * cdt;
      if (sp.pos.y <= (accumulationEnabled ? FloorHeightAtX(sp.pos.x) : 0.0f) &&
          sp.vel.y < 0.0f) {
        if (accumulationEnabled) {
          DepositFloorSnow(
            sp.pos.x,
            std::max(10.0f * dpiScale, sp.radius * (sp.fromLedge ? 2.8f : 2.2f)),
            sp.massPx);
        }
        m_splashes[i] = m_splashes.back();
        m_splashes.pop_back();
        continue;
      }
      ++i;
    }
  }

  void SnowSimulation::RelaxHeightfield(float dt) {
    // Smooth neighbor heights by a shallow powdery angle of repose + diffusive settling
    // so drifts stay soft, pillowy, and free of jagged vertical spikes.
    constexpr float kMaxSlopePerBin = 0.95f;
    const float transferRate = std::clamp(dt * 7.5f, 0.0f, 0.42f);
    for (int pass = 0; pass < 2; ++pass) {
      for (size_t i = 0; i + 1 < kFloorBins; ++i) {
        const float diff = m_floorHeightPx[i] - m_floorHeightPx[i + 1];
        if (std::abs(diff) > kMaxSlopePerBin) {
          const float move =
            (diff > 0.0f ? diff - kMaxSlopePerBin : diff + kMaxSlopePerBin) *
            transferRate;
          m_floorHeightPx[i] -= move;
          m_floorHeightPx[i + 1] += move;
        }
      }
    }

    // Diffusive powder settling melts micro-serrations into continuous rounded drifts.
    const std::array<float, kFloorBins> snap = m_floorHeightPx;
    const float diffRate = std::clamp(dt * 2.2f, 0.0f, 0.16f);
    for (size_t i = 1; i + 1 < kFloorBins; ++i) {
      const float avg =
        0.25f * snap[i - 1] + 0.50f * snap[i] + 0.25f * snap[i + 1];
      m_floorHeightPx[i] = std::clamp(snap[i] + (avg - snap[i]) * diffRate, 0.0f,
                                      kMaxFloorDepthPx);
    }

    // Snapshot-based downwind powder drift transfer (no forward-loop ripple spikes)
    if (std::abs(m_windX) > 22.0f) {
      const int dir = (m_windX > 0.0f) ? 1 : -1;
      const float drift =
        std::min(0.16f, std::abs(m_windX) * 0.0018f) * dt * 10.0f;
      const std::array<float, kFloorBins> windSnap = m_floorHeightPx;
      for (size_t i = 1; i + 1 < kFloorBins; ++i) {
        const float take = std::min(windSnap[i], drift);
        if (take > 0.0f) {
          const size_t dst = (dir > 0) ? (i + 1) : (i - 1);
          m_floorHeightPx[i] = std::max(0.0f, m_floorHeightPx[i] - take);
          m_floorHeightPx[dst] =
            std::min(kMaxFloorDepthPx, m_floorHeightPx[dst] + take);
        }
      }
    }

    // Softly relax ledges
    for (size_t li = 0; li < m_activeLedgeCount; ++li) {
      auto &h = m_ledges[li].heights;
      for (size_t b = 0; b + 1 < kLedgeBins; ++b) {
        const float d = h[b] - h[b + 1];
        if (std::abs(d) > 0.55f) {
          const float mv = (d > 0.0f ? d - 0.55f : d + 0.55f) * transferRate;
          h[b] -= mv;
          h[b + 1] += mv;
        }
      }
      const std::array<float, kLedgeBins> lSnap = h;
      for (size_t b = 1; b + 1 < kLedgeBins; ++b) {
        const float avg =
          0.25f * lSnap[b - 1] + 0.50f * lSnap[b] + 0.25f * lSnap[b + 1];
        h[b] = std::clamp(lSnap[b] + (avg - lSnap[b]) * diffRate, 0.0f,
                          kMaxLedgeDepthPx);
      }
      h[0] *= std::exp(-0.2f * dt);
      h[kLedgeBins - 1] *= std::exp(-0.2f * dt);
    }
  }

  float SnowSimulation::FloorHeightAtX(float px) const {
    if (m_screen.x <= 1.0f) {
      return 0.0f;
    }
    const float u = std::clamp(px / m_screen.x, 0.0f, 0.9999f) *
                    static_cast<float>(kFloorBins - 1);
    const auto i0 = static_cast<size_t>(u);
    const size_t i1 = std::min(kFloorBins - 1, i0 + 1);
    const float frac = u - static_cast<float>(i0);
    return m_floorHeightPx[i0] * (1.0f - frac) + m_floorHeightPx[i1] * frac;
  }

  float SnowSimulation::AverageFloorHeight() const {
    float sum = 0.0f;
    for (float h : m_floorHeightPx) {
      sum += h;
    }
    return sum / static_cast<float>(kFloorBins);
  }

  float SnowSimulation::PeakFloorHeight() const {
    float peak = 0.0f;
    for (float h : m_floorHeightPx) {
      peak = std::max(peak, h);
    }
    return peak;
  }

  void SnowSimulation::DepositFloorSnow(float px, float radiusPx, float amountPx) {
    if (m_screen.x <= 1.0f || amountPx <= 0.0f) {
      return;
    }
    const float binW = m_screen.x / static_cast<float>(kFloorBins);
    const int span = std::max(2, static_cast<int>(std::ceil(radiusPx / binW)));
    const int center = std::clamp(static_cast<int>(px / binW), 0,
                                  static_cast<int>(kFloorBins) - 1);
    constexpr float kPi = 3.14159265f;
    for (int b = center - span; b <= center + span; ++b) {
      if (b < 0 || b >= static_cast<int>(kFloorBins)) {
        continue;
      }
      const float dist = std::abs(static_cast<float>(b - center)) /
                         static_cast<float>(span + 1);
      const float w = 0.5f * (1.0f + std::cos(kPi * dist));
      m_floorHeightPx[static_cast<size_t>(b)] = std::min(
          kMaxFloorDepthPx, m_floorHeightPx[static_cast<size_t>(b)] + amountPx * w);
    }
  }

  float SnowSimulation::ScoopAt(glm::vec2 pos, float radiusPx,
                                float maxDepthTake) {
    if (m_screen.x <= 1.0f || radiusPx <= 0.1f || maxDepthTake <= 0.0f) {
      return 0.0f;
    }
    float scoopedMass = 0.0f;
    const float binW = m_screen.x / static_cast<float>(kFloorBins);
    constexpr float kPi = 3.14159265f;

    // Check bottom floor heightfield first using a smooth cosine kernel
    if (pos.y <= FloorHeightAtX(pos.x) + radiusPx) {
      const int span = std::max(1, static_cast<int>(std::ceil(radiusPx / binW)));
      const int center = std::clamp(static_cast<int>(pos.x / binW), 0,
                                    static_cast<int>(kFloorBins) - 1);
      for (int b = center - span; b <= center + span; ++b) {
        if (b < 0 || b >= static_cast<int>(kFloorBins)) {
          continue;
        }
        const float dx = (static_cast<float>(b) + 0.5f) * binW - pos.x;
        if (std::abs(dx) > radiusPx) {
          continue;
        }
        const float t = std::abs(dx) / radiusPx;
        const float weight = 0.5f * (1.0f + std::cos(kPi * t));
        float &cell = m_floorHeightPx[static_cast<size_t>(b)];
        const float take = std::min(cell, maxDepthTake * weight);
        cell -= take;
        scoopedMass += take * binW;
      }
    }

    // Also check panel/board ledges
    for (size_t li = 0; li < m_activeLedgeCount; ++li) {
      auto &ledge = m_ledges[li];
      const float topY = ledge.center.y + ledge.size.y * 0.5f;
      if (std::abs(pos.y - topY) > radiusPx + 10.0f) {
        continue;
      }
      const float lBinW = ledge.size.x / static_cast<float>(kLedgeBins);
      const float left = ledge.center.x - ledge.size.x * 0.5f;
      for (size_t b = 0; b < kLedgeBins; ++b) {
        const float bx = left + (static_cast<float>(b) + 0.5f) * lBinW;
        if (std::abs(bx - pos.x) > radiusPx) {
          continue;
        }
        const float t = std::abs(bx - pos.x) / radiusPx;
        const float weight = 0.5f * (1.0f + std::cos(kPi * t));
        const float take = std::min(ledge.heights[b], maxDepthTake * 0.8f * weight);
        ledge.heights[b] -= take;
        scoopedMass += take * lBinW;
      }
    }
    return scoopedMass;
  }

  float SnowSimulation::PushFloorSnowWave(float frontX, int dir,
                                          float bladeHeightPx,
                                          float plowWidthPx) {
    if (m_screen.x <= 1.0f) {
      return 0.0f;
    }
    const float binW = m_screen.x / static_cast<float>(kFloorBins);
    const int bCenter = std::clamp(static_cast<int>(frontX / binW), 0,
                                   static_cast<int>(kFloorBins) - 1);
    float pushed = 0.0f;
    const int backSpan = std::max(1, static_cast<int>(plowWidthPx * 0.45f / binW));
    for (int o = -backSpan; o <= 1; ++o) {
      const int idx = std::clamp(bCenter - dir * o, 0, static_cast<int>(kFloorBins) - 1);
      float &cell = m_floorHeightPx[static_cast<size_t>(idx)];
      const float cleared = std::min(cell, std::max(0.0f, cell - 1.5f));
      cell -= cleared * 0.92f;
      pushed += cleared * 0.92f * binW;
    }
    // Push displaced snow wave strictly ahead of the blade edge (never backward behind blade)
    if (pushed > 0.5f) {
      const float aheadX = frontX + static_cast<float>(dir) * 20.0f;
      const float addDepth = std::min(bladeHeightPx * 0.42f, pushed / (3.2f * binW));
      DepositFloorSnow(aheadX, 24.0f, addDepth);
    }
    return pushed;
  }

  void SnowSimulation::CarveTrackIndent(float px, float halfWidthPx,
                                        float depthPx) {
    if (m_screen.x <= 1.0f) {
      return;
    }
    const float binW = m_screen.x / static_cast<float>(kFloorBins);
    const int center = std::clamp(static_cast<int>(px / binW), 0,
                                  static_cast<int>(kFloorBins) - 1);
    const int span = std::max(1, static_cast<int>(std::ceil(halfWidthPx / binW)));
    for (int b = center - span; b <= center + span; ++b) {
      if (b >= 0 && b < static_cast<int>(kFloorBins)) {
        m_floorHeightPx[static_cast<size_t>(b)] =
          std::max(0.0f, m_floorHeightPx[static_cast<size_t>(b)] - depthPx);
      }
    }
  }

  void SnowSimulation::EmitSplash(glm::vec2 pos, int count, float speedScale,
                                  bool gold, bool pixelShard) {
    for (int i = 0; i < count && m_splashes.size() < kMaxSplashes; ++i) {
      const float ang = Random::Float(0.15f, 3.00f);
      const float spd = Random::Float(85.0f, 275.0f) * speedScale;
      SnowSplash sp;
      sp.pos = pos + glm::vec2(Random::Float(-6.f, 6.f), Random::Float(0.f, 6.f));
      sp.vel = {std::cos(ang) *spd *(Random::Int(0, 1) ? 1.0f : -1.0f),
                std::sin(ang) *spd
               };
      sp.radius = pixelShard ? Random::Float(2.0f, 3.8f) : Random::Float(2.4f, 4.8f);
      sp.maxLife = Random::Float(0.35f, 0.78f);
      sp.life = sp.maxLife;
      sp.alpha = Random::Float(0.75f, 1.0f);
      sp.gold = gold;
      sp.pixelShard = pixelShard;
      m_splashes.push_back(sp);
    }
  }

  void SnowSimulation::EmitPixelBurst(glm::vec2 pos, int count, float speedScale,
                                      bool gold) {
    EmitSplash(pos, count, speedScale, gold, true);
  }

  void SnowSimulation::EmitPowderDissolve(glm::vec2 pos, float radius, int count,
                                          float speedScale) {
    const float dpiScale = std::clamp(m_screen.y / 800.0f, 0.90f, 2.25f);
    const float rMax = std::max(4.0f, radius);
    for (int i = 0; i < count && m_splashes.size() < kMaxSplashes; ++i) {
      const float ang = Random::Float(0.0f, 6.28318f);
      const float dist = std::sqrt(Random::Float(0.08f, 1.0f)) * rMax;
      const glm::vec2 radial{std::cos(ang), std::sin(ang)};
      SnowSplash sp;
      sp.pos = pos + radial * dist;
      sp.vel = {radial.x *Random::Float(14.0f, 44.0f) *speedScale + m_windX * 0.22f,
                radial.y *Random::Float(8.0f, 26.0f) *speedScale -
                Random::Float(8.0f, 34.0f) *dpiScale *speedScale
               };
      sp.pixelShard = (Random::Int(0, 2) != 0);
      sp.radius =
        sp.pixelShard ? Random::Float(1.3f, 2.5f) : Random::Float(1.8f, 3.2f);
      sp.maxLife = Random::Float(0.45f, 1.05f);
      sp.life = sp.maxLife;
      sp.alpha = Random::Float(0.60f, 0.92f);
      sp.massPx = 0.0f;
      sp.spawnY = pos.y;
      sp.gold = false;
      sp.fromLedge = true;
      m_splashes.push_back(sp);
    }
  }

  void SnowSimulation::EmitGoldenClickBurst(glm::vec2 pos) {
    EmitSplash(pos, 18, 1.25f, true, false);
    EmitSplash(pos, 14, 1.15f, true, true);
  }

  void SnowSimulation::RenderBackgroundSnow(Renderer &renderer,
      const glm::mat4 &proj) const {
    m_gpuScratch.clear();
    const float dpiScale = std::clamp(m_screen.y / 800.0f, 0.90f, 1.85f);
    for (size_t i = 0; i < m_activeTargetFlakes; ++i) {
      const auto &f = m_flakes[i];
      if (f.layer != 0 || f.presence <= 0.002f) {
        continue;
      }
      const float wellFade = IsOverPlayfield(f.pos) ? 0.35f : 1.0f;
      const glm::vec4 col =
        Theme::Alpha(Theme::SnowLit, f.opacity * wellFade * f.presence);
      m_gpuScratch.push_back({{f.pos.x, f.pos.y, f.radius * dpiScale, f.rotation},
        col,
        {
          6.0f, f.branches, static_cast<float>(f.crystalType),
          f.golden ? 1.0f : 0.0f
        }});
    }
    if (!m_gpuScratch.empty()) {
      renderer.DrawSnowCrystals(m_gpuScratch.data(), m_gpuScratch.size(), proj);
    }
  }

  void SnowSimulation::RenderAccumulation(Renderer &renderer,
                                          const glm::mat4 &proj,
                                          bool softShadows) const {
    auto sampleCubic = [](const float *bins, size_t count, float normU,
    float maxH) -> float {
      if (count == 0) {
        return 0.0f;
      }
      const float idxF =
      std::clamp(normU, 0.0f, 1.0f) * static_cast<float>(count - 1);
      const auto i1 = std::min(count - 1, static_cast<size_t>(idxF));
      const float t = idxF - static_cast<float>(i1);
      const size_t i0 = (i1 > 0) ? (i1 - 1) : i1;
      const size_t i2 = std::min(count - 1, i1 + 1);
      const size_t i3 = std::min(count - 1, i2 + 1);
      const float p0 = bins[i0];
      const float p1 = bins[i1];
      const float p2 = bins[i2];
      const float p3 = bins[i3];
      const float t2 = t * t;
      const float t3 = t2 * t;
      const float v =
      0.5f * ((2.0f * p1) + (-p0 + p2) * t +
              (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
              (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
      const float lo = std::min(p1, p2);
      const float hi = std::max(p1, p2);
      // Bound slight overshoot gently while keeping smooth C1 curvature
      return std::clamp(v, std::max(0.0f, lo - 0.35f), std::min(maxH, hi + 0.35f));
    };

    const float dpiScale = std::clamp(m_screen.y / 800.0f, 0.90f, 1.85f);
    const glm::vec4 crestCol = Theme::Alpha(Theme::SnowLit, 1.0f);
    const glm::vec4 powderMist = Theme::Alpha(Theme::SnowLit, 0.32f);
    const glm::vec4 upperFrost =
      Theme::Alpha(glm::mix(Theme::SnowShadow, Theme::SnowLit, 0.56f), 1.0f);
    const glm::vec4 midBank =
      Theme::Alpha(glm::mix(Theme::SnowShadow, Theme::SnowLit, 0.14f), 1.0f);
    const glm::vec4 deepBase = Theme::Alpha(
                                 glm::mix(Theme::SnowShadow, Theme::Ink, softShadows ? 0.14f : 0.07f),
                                 1.0f);

    m_gpuScratch.clear();
    renderer.BeginBatchQuads();

    // Fine sub-2px Catmull-Rom spline sampling eliminates all discrete bin stair-steps.
    const size_t subSegs = std::clamp(
                             static_cast<size_t>(std::ceil(m_screen.x / 2.0f)),
                             size_t{480}, size_t{1600});
    const float colW = m_screen.x / static_cast<float>(subSegs);
    const float featherH = 2.1f * dpiScale;
    const float puffSpacing = 8.5f * dpiScale;
    float nextPuffX = 4.0f * dpiScale;

    for (size_t seg = 0; seg < subSegs; ++seg) {
      const float normU =
        (static_cast<float>(seg) + 0.5f) / static_cast<float>(subSegs);
      const float h =
        sampleCubic(m_floorHeightPx.data(), kFloorBins, normU, kMaxFloorDepthPx);
      if (h < 0.45f) {
        continue;
      }

      const float xCenter = (static_cast<float>(seg) + 0.5f) * colW;
      const float segW = colW + 0.65f;

      const float crestH = std::min(h, 4.0f * dpiScale);
      const float remAfterCrest = std::max(0.0f, h - crestH);
      const float upperH = std::min(remAfterCrest, 4.2f * dpiScale);
      const float bodyH = std::max(0.0f, remAfterCrest - upperH);
      const float deepH = (bodyH > 7.0f * dpiScale) ? (bodyH * 0.45f) : 0.0f;
      const float midH = std::max(0.0f, bodyH - deepH);

      if (deepH > 0.0f) {
        glm::mat4 m =
          glm::translate(glm::mat4(1.0f), {xCenter, deepH * 0.5f, 0.0f});
        m = glm::scale(m, {segW, deepH, 1.0f});
        renderer.AddQuadToBatch(m, deepBase);
      }
      if (midH > 0.0f) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f),
        {xCenter, deepH + midH * 0.5f, 0.0f});
        m = glm::scale(m, {segW, midH, 1.0f});
        renderer.AddQuadToBatch(m, midBank);
      }
      if (upperH > 0.0f) {
        glm::mat4 m = glm::translate(
                        glm::mat4(1.0f), {xCenter, deepH + midH + upperH * 0.5f, 0.0f});
        m = glm::scale(m, {segW, upperH, 1.0f});
        renderer.AddQuadToBatch(m, upperFrost);
      }
      glm::mat4 topM =
        glm::translate(glm::mat4(1.0f), {xCenter, h - crestH * 0.5f, 0.0f});
      topM = glm::scale(topM, {segW, crestH, 1.0f});
      renderer.AddQuadToBatch(topM, crestCol);

      // Whisper-soft feathered top edge blends drift silhouettes softly into background.
      glm::mat4 mistM = glm::translate(
                          glm::mat4(1.0f), {xCenter, h + featherH * 0.42f, 0.0f});
      mistM = glm::scale(mistM, {segW, featherH, 1.0f});
      renderer.AddQuadToBatch(mistM, powderMist);

      if (h >= 1.6f && xCenter >= nextPuffX) {
        const float hashA = std::sin(xCenter * 0.137f) * 0.5f + 0.5f;
        const float hashB = std::cos(xCenter * 0.271f) * 0.5f + 0.5f;
        const float puffR = (2.6f + 2.2f * hashA) * dpiScale;
        const float yOff = (hashB - 0.35f) * 1.6f * dpiScale;
        const float grainAlpha = 0.24f + 0.18f * hashA;
        m_gpuScratch.push_back({{xCenter, h + yOff, puffR, 0.0f},
          Theme::Alpha(Theme::SnowLit, grainAlpha),
          {6.0f, 1.0f, 2.0f, 0.0f}});
        // Subtle surface powder crystal glint on scattered grains
        if (hashB > 0.86f) {
          const float glintWave =
            0.5f + 0.5f * std::sin(m_time * 2.4f + xCenter * 0.09f);
          m_gpuScratch.push_back({
            {
              xCenter + (hashA - 0.5f) * 4.0f * dpiScale,
              std::max(1.5f, h - 1.2f * dpiScale), 1.9f * dpiScale,
              m_time * 0.6f + xCenter * 0.03f
            },
            Theme::Alpha(Theme::SnowLit, 0.38f * glintWave),
            {6.0f, 2.0f, 0.0f, 0.0f}});
        }
        nextPuffX = xCenter + puffSpacing * (0.78f + 0.44f * hashB);
      }
    }

    for (size_t li = 0; li < m_activeLedgeCount; ++li) {
      const auto &ledge = m_ledges[li];
      const float left = ledge.center.x - ledge.size.x * 0.5f;
      const float baseY = ledge.center.y + ledge.size.y * 0.5f;
      constexpr size_t kLedgeSub = kLedgeBins * 3;
      const float lColW = ledge.size.x / static_cast<float>(kLedgeSub);
      float nextLedgePuffX = left + 5.0f * dpiScale;

      for (size_t seg = 0; seg < kLedgeSub; ++seg) {
        const float normU =
          (static_cast<float>(seg) + 0.5f) / static_cast<float>(kLedgeSub);
        const float rawH =
          sampleCubic(ledge.heights.data(), kLedgeBins, normU, kMaxLedgeDepthPx);
        // Taper cleanly to 0 at left and right panel corners so caps never block-step off edges
        const float edgeTaper =
          std::min(1.0f, std::min(normU, 1.0f - normU) * 18.0f);
        const float h = rawH * edgeTaper;
        if (h < 0.50f) {
          continue;
        }
        const float xCenter = left + (static_cast<float>(seg) + 0.5f) * lColW;
        const float segW = lColW + 0.65f;
        const float rimH =
          (softShadows && h >= 1.6f) ? std::min(h * 0.34f, 2.8f) : 0.0f;
        if (rimH > 0.0f) {
          glm::mat4 sm = glm::translate(glm::mat4(1.0f),
          {xCenter, baseY + rimH * 0.5f, 0.0f});
          sm = glm::scale(sm, {segW, rimH, 1.0f});
          renderer.AddQuadToBatch(sm, midBank);
        }
        const float capH = std::max(0.75f, h - rimH);
        glm::mat4 m = glm::translate(
                        glm::mat4(1.0f), {xCenter, baseY + rimH + capH * 0.5f, 0.0f});
        m = glm::scale(m, {segW, capH, 1.0f});
        renderer.AddQuadToBatch(m, crestCol);

        glm::mat4 mistM = glm::translate(
                            glm::mat4(1.0f), {xCenter, baseY + h + featherH * 0.35f, 0.0f});
        mistM = glm::scale(mistM, {segW, featherH * 0.8f, 1.0f});
        renderer.AddQuadToBatch(mistM, powderMist);

        if (h >= 1.4f && xCenter >= nextLedgePuffX) {
          const float hashA = std::sin(xCenter * 0.173f) * 0.5f + 0.5f;
          const float puffR = (2.1f + 1.5f * hashA) * dpiScale;
          m_gpuScratch.push_back({{xCenter, baseY + h, puffR, 0.0f},
            Theme::Alpha(Theme::SnowLit, 0.28f),
            {6.0f, 1.0f, 2.0f, 0.0f}});
          nextLedgePuffX = xCenter + 11.0f * dpiScale;
        }
      }
    }
    renderer.EndBatchQuads();

    if (!m_gpuScratch.empty()) {
      renderer.DrawSnowCrystals(m_gpuScratch.data(), m_gpuScratch.size(), proj);
    }
  }

  void SnowSimulation::RenderForegroundSnow(Renderer &renderer,
      const glm::mat4 &proj) const {
    m_gpuScratch.clear();
    const float dpiScale = std::clamp(m_screen.y / 800.0f, 0.90f, 1.85f);
    const auto pxStep = static_cast<float>(IntegerPixelScale(m_screen));
    bool hasPixelShards = false;
    for (size_t i = 0; i < m_activeTargetFlakes; ++i) {
      const auto &f = m_flakes[i];
      if (f.layer == 0 || f.presence <= 0.002f) {
        continue;
      }
      const float wellFade = IsOverPlayfield(f.pos) ? 0.28f : 1.0f;
      const glm::vec4 baseCol =
        f.golden ? Theme::HolidayGold : Theme::SnowLit;
      const glm::vec4 col =
        Theme::Alpha(baseCol, f.opacity * wellFade * f.presence);
      m_gpuScratch.push_back({{f.pos.x, f.pos.y, f.radius * dpiScale, f.rotation},
        col,
        {
          6.0f, f.branches, static_cast<float>(f.crystalType),
          f.golden ? 1.0f : 0.0f
        }});
    }
    for (const auto &sp : m_splashes) {
      if (sp.pixelShard) {
        hasPixelShards = true;
        continue;
      }
      const float lifeFrac = std::clamp(sp.life / sp.maxLife, 0.0f, 1.0f);
      const glm::vec4 col = Theme::Alpha(
                              sp.gold ? Theme::HolidayGold : Theme::SnowLit, sp.alpha * lifeFrac);
      m_gpuScratch.push_back({{
          sp.pos.x, sp.pos.y,
          sp.radius * dpiScale * (0.5f + 0.5f * lifeFrac), 0.0f
        },
        col,
        {6.0f, 1.0f, 2.0f, sp.gold ? 1.0f : 0.0f}});
    }
    if (!m_gpuScratch.empty()) {
      renderer.DrawSnowCrystals(m_gpuScratch.data(), m_gpuScratch.size(), proj);
    }
    if (hasPixelShards) {
      renderer.BeginBatchQuads();
      for (const auto &sp : m_splashes) {
        if (!sp.pixelShard) {
          continue;
        }
        const float lifeFrac = std::clamp(sp.life / sp.maxLife, 0.0f, 1.0f);
        const float sz =
          std::max(pxStep, std::round(sp.radius * dpiScale * (0.65f + 0.55f * lifeFrac)));
        const glm::vec2 snapped = glm::round(sp.pos);
        const glm::vec4 col = Theme::Alpha(
                                sp.gold ? Theme::HolidayGold : Theme::SnowLit, sp.alpha * lifeFrac);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), {snapped.x, snapped.y, 0.0f});
        m = glm::scale(m, {sz, sz, 1.0f});
        renderer.AddQuadToBatch(m, col);
      }
      renderer.EndBatchQuads();
    }
  }

  void SnowSimulation::SetFloorHeights(
    const std::array<float, kFloorBins> &heights) {
    for (size_t i = 0; i < kFloorBins; ++i) {
      m_floorHeightPx[i] = std::clamp(heights[i], 0.0f, kMaxFloorDepthPx);
    }
  }

  void SnowSimulation::ApplyOfflineAccumulation(double elapsedSeconds,
      SnowIntensity intensity) {
    if (elapsedSeconds <= 5.0) {
      return;
    }
    // Cap offline accumulation curve at 24 hours with soft diminishing drift.
    const double cappedHours = std::min(24.0, elapsedSeconds / 3600.0);
    const float rateScale = (intensity == SnowIntensity::Blizzard) ? 1.4f
                            : (intensity == SnowIntensity::High)   ? 1.0f
                            : (intensity == SnowIntensity::Medium) ? 0.65f
                            : 0.35f;
    const float baseAdd =
      static_cast<float>((1.0 - std::exp(-cappedHours * 0.45)) * 18.0) *
      rateScale * kAccumulationMultiplier;
    for (size_t i = 0; i < kFloorBins; ++i) {
      const float wave =
        0.75f + 0.35f * std::sin(static_cast<float>(i) * 0.14f + 0.9f);
      m_floorHeightPx[i] =
        std::min(kMaxFloorDepthPx, m_floorHeightPx[i] + baseAdd * wave);
    }
  }

} // namespace Seasonal
