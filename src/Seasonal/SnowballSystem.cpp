#include "SnowballSystem.h"
#include "Core/Random.h"
#include "Seasonal/SnowmanSystem.h"
#include "Seasonal/WinterPixelArt.h"
#include "UI/Theme.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Seasonal {
namespace {
constexpr float kPi = 3.14159265f;

void StartDissipation(Snowball &b, float duration) {
  if (b.dissipating) {
    return;
  }
  b.dissipating = true;
  b.grounded = true;
  b.vel.y = 0.0f;
  b.dissipateTime = 0.0f;
  b.dissipateDuration = std::max(0.45f, duration);
  b.initialRadius = b.radius;
  b.depositedMass = 0.0f;
  b.targetDepositMass = std::max(1.8f, b.radius * 0.55f);
}

float Hermite(float t) {
  const float c = std::clamp(t, 0.0f, 1.0f);
  return c * c * (3.0f - 2.0f * c);
}
} // namespace

SnowballSystem::SnowballSystem() { m_balls.resize(kMaxSnowballs); }

void SnowballSystem::Clear() {
  for (auto &b : m_balls) {
    b = Snowball{};
  }
  m_heldIndex.reset();
  m_dragDustAccum = 0.0f;
}

void SnowballSystem::SpawnThrow(glm::vec2 pos, glm::vec2 vel, float radius) {
  for (auto &b : m_balls) {
    if (!b.active) {
      b = Snowball{};
      b.active = true;
      b.pos = pos;
      b.vel = vel;
      b.radius = std::clamp(radius, kMinRadius, kMaxRadius);
      b.initialRadius = b.radius;
      return;
    }
  }
}

bool SnowballSystem::BeginDrag(glm::vec2 pos, SnowSimulation &snow) {
  if (m_heldIndex) {
    return false;
  }
  const glm::vec2 screen = snow.ScreenSize();
  const float dpiScale = std::clamp(screen.y / 800.0f, 0.90f, 2.25f);
  // Scoop gently near pointer over accumulated snow (floor or panel ledge).
  const float scooped = snow.ScoopAt(pos, 34.0f * dpiScale, 5.0f * dpiScale);
  const bool nearBottom =
      (pos.y <= 54.0f * dpiScale && snow.PeakFloorHeight() >= 1.5f);
  if (scooped < 4.5f && !nearBottom) {
    return false;
  }
  for (size_t i = 0; i < m_balls.size(); ++i) {
    if (!m_balls[i].active) {
      auto &b = m_balls[i];
      b = Snowball{};
      b.active = true;
      b.held = true;
      b.pos = pos;
      const float baseR =
          8.5f * std::min(1.5f, dpiScale) +
          std::sqrt(std::max(10.0f, scooped)) * 0.25f;
      b.radius = std::clamp(baseR, kMinRadius, 24.0f * std::min(1.5f, dpiScale));
      b.initialRadius = b.radius;
      m_heldIndex = i;
      m_lastDragPos = pos;
      m_dragDustAccum = 0.0f;
      snow.EmitSplash(pos, 5, 0.48f);
      return true;
    }
  }
  return false;
}

bool SnowballSystem::BeginDragWithRadius(glm::vec2 pos, float radius) {
  if (m_heldIndex) {
    return false;
  }
  for (size_t i = 0; i < m_balls.size(); ++i) {
    if (!m_balls[i].active) {
      auto &b = m_balls[i];
      b = Snowball{};
      b.active = true;
      b.held = true;
      b.pos = pos;
      b.radius = std::clamp(radius, kMinRadius, kMaxRadius);
      b.initialRadius = b.radius;
      m_heldIndex = i;
      m_lastDragPos = pos;
      m_dragDustAccum = 0.0f;
      return true;
    }
  }
  return false;
}

bool SnowballSystem::TryPickUp(glm::vec2 pos, float dpiScale) {
  if (m_heldIndex) {
    return false;
  }
  size_t bestIdx = std::numeric_limits<size_t>::max();
  float bestD2 = std::numeric_limits<float>::max();
  for (size_t i = 0; i < m_balls.size(); ++i) {
    const auto &b = m_balls[i];
    if (!b.active || b.held) {
      continue;
    }
    const float u =
        b.dissipating ? Hermite(b.dissipateTime / b.dissipateDuration) : 0.0f;
    const glm::vec2 visualCenter{
        b.pos.x, b.pos.y - (b.dissipating ? b.initialRadius * 0.55f * u : 0.0f)};
    const float hitR = b.radius + 14.0f * std::max(0.9f, dpiScale);
    const glm::vec2 d = pos - visualCenter;
    const float d2 = glm::dot(d, d);
    if (d2 <= hitR * hitR && d2 < bestD2) {
      bestD2 = d2;
      bestIdx = i;
    }
  }
  if (bestIdx >= m_balls.size()) {
    return false;
  }
  auto &picked = m_balls[bestIdx];
  if (picked.dissipating) {
    const float u = Hermite(picked.dissipateTime / picked.dissipateDuration);
    picked.radius = std::clamp(
        picked.initialRadius * (1.0f - 0.35f * u), kMinRadius, kMaxRadius);
  }
  picked.held = true;
  picked.grounded = false;
  picked.dissipating = false;
  picked.dissipateTime = 0.0f;
  picked.restAge = 0.0f;
  picked.squash = 0.14f;
  picked.vel = {};
  m_heldIndex = bestIdx;
  m_lastDragPos = pos;
  m_dragDustAccum = 0.0f;
  return true;
}

void SnowballSystem::UpdateDrag(glm::vec2 pos, glm::vec2 vel, float dt,
                                SnowSimulation &snow) {
  if (!m_heldIndex) {
    return;
  }
  auto &b = m_balls[*m_heldIndex];
  const float dpiScale =
      std::clamp(snow.ScreenSize().y / 800.0f, 0.90f, 2.25f);
  const glm::vec2 delta = pos - m_lastDragPos;
  const float distMoved = glm::length(delta);
  b.pos = pos;
  b.vel = vel;
  b.grounded = false;
  b.dissipating = false;
  b.restAge = 0.0f;
  b.dissipateTime = 0.0f;
  m_lastDragPos = pos;

  if (distMoved <= 0.8f || dt <= 0.0f) {
    return;
  }

  // Check contact with floor snow or any snowy UI ledge top
  const float floorY = snow.FloorHeightAtX(pos.x);
  bool contactingSnow = (pos.y - b.radius) <= (floorY + 18.0f * dpiScale);
  float contactY = floorY;

  if (!contactingSnow) {
    for (const auto &obs : snow.Obstacles()) {
      if (!obs.accumulateTop) {
        continue;
      }
      const float topY = obs.center.y + obs.size.y * 0.5f;
      if (std::abs(pos.x - obs.center.x) <= obs.size.x * 0.52f &&
          std::abs((pos.y - b.radius) - topY) <= 16.0f * dpiScale) {
        contactingSnow = true;
        contactY = topY;
        break;
      }
    }
  }

  if (contactingSnow) {
    // Rotate visibly as the user slides the snowball across snow
    b.angle -= delta.x / std::max(8.0f, b.radius);
    if (b.radius < kMaxRadius - 0.1f) {
      const float reach = std::max(b.radius * 1.25f, 18.0f * dpiScale);
      const float depthTake =
          std::clamp(distMoved * 0.30f, 1.5f * dpiScale, 7.0f * dpiScale);
      const float scoopedArea =
          snow.ScoopAt({pos.x, contactY}, reach, depthTake);
      if (scoopedArea > 0.05f) {
        const float newArea =
            kPi * b.radius * b.radius + scoopedArea * 0.72f;
        b.radius =
            std::clamp(std::sqrt(newArea / kPi), kMinRadius, kMaxRadius);
        b.initialRadius = b.radius;
        m_dragDustAccum += distMoved;
        if (m_dragDustAccum >= 22.0f * dpiScale) {
          m_dragDustAccum = 0.0f;
          snow.EmitSplash({pos.x, contactY + 2.0f * dpiScale}, 2, 0.36f);
        }
      }
    }
  } else {
    b.angle -= delta.x / std::max(10.0f, b.radius) * 0.25f;
  }
}

bool SnowballSystem::PreviewStackTarget(glm::vec2 heldPos, float heldRadius,
                                        float dpiScale,
                                        glm::vec2 &outCrownCenter) const {
  const float r = std::clamp(heldRadius, kMinRadius, kMaxRadius);
  const float scale = std::max(0.9f, dpiScale);
  float bestD2 = std::numeric_limits<float>::max();
  bool found = false;

  for (const auto &b : m_balls) {
    if (!b.active || b.held || b.dissipating || !b.grounded) {
      continue;
    }
    const float dx = heldPos.x - b.pos.x;
    const float maxHoriz = b.radius * 0.80f + r * 0.32f;
    const float heldBottom = heldPos.y - r;
    const float baseTop = b.pos.y + b.radius;
    if (std::abs(dx) <= maxHoriz &&
        heldPos.y >= b.pos.y + b.radius * 0.22f &&
        heldBottom <= baseTop + 14.0f * scale) {
      const float stackX =
          b.pos.x + std::clamp(dx, -b.radius * 0.35f, b.radius * 0.35f) * 0.45f;
      const float stackY = b.pos.y + b.radius + r * 0.78f;
      const float d2 =
          glm::dot(heldPos - glm::vec2(stackX, stackY),
                   heldPos - glm::vec2(stackX, stackY));
      if (d2 < bestD2) {
        bestD2 = d2;
        outCrownCenter = {stackX, stackY};
        found = true;
      }
    }
  }
  return found;
}

bool SnowballSystem::ConsumeStackTarget(glm::vec2 heldPos, float heldRadius,
                                          float dpiScale, glm::vec2 &outBasePos,
                                          float &outBaseRadius) {
  const float r = std::clamp(heldRadius, kMinRadius, kMaxRadius);
  const float scale = std::max(0.9f, dpiScale);
  size_t bestIdx = std::numeric_limits<size_t>::max();
  float bestD2 = std::numeric_limits<float>::max();

  for (size_t i = 0; i < m_balls.size(); ++i) {
    const auto &b = m_balls[i];
    if (!b.active || b.held || b.dissipating || !b.grounded) {
      continue;
    }
    const float dx = heldPos.x - b.pos.x;
    const float maxHoriz = b.radius * 0.85f + r * 0.36f;
    const float heldBottom = heldPos.y - r;
    const float baseTop = b.pos.y + b.radius;
    if (std::abs(dx) <= maxHoriz &&
        heldPos.y >= b.pos.y + b.radius * 0.22f &&
        heldBottom <= baseTop + 16.0f * scale) {
      const float d2 = glm::dot(heldPos - b.pos, heldPos - b.pos);
      if (d2 < bestD2) {
        bestD2 = d2;
        bestIdx = i;
      }
    }
  }
  if (bestIdx >= m_balls.size()) {
    return false;
  }
  outBasePos = m_balls[bestIdx].pos;
  outBaseRadius = m_balls[bestIdx].radius;
  m_balls[bestIdx].active = false;
  return true;
}

SnowballSystem::ReleaseOutcome
SnowballSystem::EndDrag(glm::vec2 releaseVel, float dpiScale, bool allowStackSnap,
                        bool startQuickDissolve, const SnowSimulation *snow) {
  ReleaseOutcome out{};
  if (!m_heldIndex) {
    return out;
  }
  out.wasHeld = true;
  auto &b = m_balls[*m_heldIndex];
  out.pos = b.pos;
  out.radius = b.radius;
  const float speed = glm::length(releaseVel);
  const float placeCutoff = PlaceSpeedThreshold(dpiScale);
  out.gentlePlace = (speed <= placeCutoff);

  if (allowStackSnap && out.gentlePlace) {
    // Directly placed in contact onto a snowman/snowball stack.
    out.snappedToStack = true;
    b.active = false;
    b.held = false;
    m_heldIndex.reset();
    return out;
  }

  // Zero ground magnet! Release right at cursor position with genuine velocity.
  out.snappedToStack = false;
  b.held = false;
  b.grounded = false;
  b.dissipating = false;
  b.dissipateTime = 0.0f;
  b.restAge = 0.0f;
  b.initialRadius = b.radius;

  if (speed > 1.0f) {
    const float maxThrowSpeed = 1400.0f * std::max(1.0f, dpiScale);
    const float scale = (speed > maxThrowSpeed) ? (maxThrowSpeed / speed) : 1.0f;
    b.vel = releaseVel * scale;
  } else {
    b.vel = {};
  }

  if (snow != nullptr) {
    const float scale = std::max(0.9f, dpiScale);
    const float floorY = snow->FloorHeightAtX(b.pos.x);
    const float localSnowY = std::max(
        {snow->FloorHeightAtX(b.pos.x - b.radius), floorY,
         snow->FloorHeightAtX(b.pos.x + b.radius)});
    if (startQuickDissolve && out.gentlePlace &&
        b.pos.y - b.radius * 0.86f <= floorY + 6.0f * scale) {
      b.pos.y = floorY + b.radius * 0.86f;
      b.vel.y = 0.0f;
      b.squash = 0.14f;
      StartDissipation(b, 1.55f);
    } else if (localSnowY >= 2.8f * scale &&
               b.pos.y <= localSnowY + b.radius * 0.45f &&
               speed <= 140.0f * scale) {
      // Intentionally placed down into ground snow: blend smoothly into drift
      b.pos.y = std::max(floorY, localSnowY * 0.65f) + b.radius * 0.45f;
      b.vel = {b.vel.x * 0.25f, 0.0f};
      b.squash = 0.18f;
      StartDissipation(b, 1.55f);
    }
  }

  m_heldIndex.reset();
  return out;
}

void SnowballSystem::ForceDropDrag() {
  if (!m_heldIndex) {
    return;
  }
  auto &b = m_balls[*m_heldIndex];
  b.held = false;
  b.active = false;
  m_heldIndex.reset();
}

bool SnowballSystem::HeldSnowballInfo(glm::vec2 &outPos,
                                      float &outRadius) const {
  if (!m_heldIndex) {
    return false;
  }
  const auto &b = m_balls[*m_heldIndex];
  if (!b.active || !b.held) {
    return false;
  }
  outPos = b.pos;
  outRadius = b.radius;
  return true;
}

size_t SnowballSystem::ActiveBallCount() const {
  size_t count = 0;
  for (const auto &b : m_balls) {
    if (b.active) {
      ++count;
    }
  }
  return count;
}

std::optional<Snowball> SnowballSystem::FirstActiveNonHeldBall() const {
  for (const auto &b : m_balls) {
    if (b.active && !b.held) {
      return b;
    }
  }
  return std::nullopt;
}

std::vector<ProtectedSnowmanSpan>
SnowballSystem::ActiveGroundSpans(float dpiScale) const {
  std::vector<ProtectedSnowmanSpan> spans;
  const float scale = std::max(0.9f, dpiScale);
  for (size_t i = 0; i < m_balls.size(); ++i) {
    const auto &b = m_balls[i];
    if (!b.active || b.held || !b.grounded || b.dissipating) {
      continue;
    }
    spans.push_back({10000u + static_cast<uint32_t>(i), b.pos.x,
                     std::max(24.0f * scale, b.radius + 10.0f * scale),
                     b.pos.y + b.radius});
  }
  return spans;
}

void SnowballSystem::Update(
    float dt, SnowSimulation &snow,
    const std::function<void(glm::vec2 pos, float radius)> &onGroundImpact,
    const std::function<bool(glm::vec2 pos, float radius, glm::vec2 vel)>
        &onCustomHit,
    const std::function<bool(glm::vec2 basePos, float baseRadius,
                             glm::vec2 topPos, float topRadius)> &onPairStack,
    const std::function<bool(glm::vec2 pos, float radius, glm::vec2 vel)>
        &onStackIntoSnowman,
    bool allowBuilder) {
  if (dt <= 0.0f) {
    return;
  }
  const float cdt = std::min(dt, 0.04f);
  const glm::vec2 screen = snow.ScreenSize();
  const float dpiScale = std::clamp(screen.y / 800.0f, 0.90f, 2.25f);
  const float gravity = 980.0f * dpiScale;
  const float shatterFloorSpeed = ShatterNormalSpeed(dpiScale);
  const float shatterWallSpeed = shatterFloorSpeed * 0.88f;

  for (auto &b : m_balls) {
    if (!b.active || b.held) {
      continue;
    }
    b.squash = std::max(0.0f, b.squash * std::exp(-9.0f * cdt));

    if (b.dissipating) {
      b.vel.x *= std::exp(-6.0f * cdt);
      b.pos.x = std::clamp(b.pos.x + b.vel.x * cdt, b.radius,
                           std::max(b.radius, screen.x - b.radius));
      const float prevTime = b.dissipateTime;
      b.dissipateTime += cdt;
      const float t = std::clamp(
          b.dissipateTime / std::max(0.25f, b.dissipateDuration), 0.0f, 1.0f);
      const float u = Hermite(t);

      const float curFloorY = snow.FloorHeightAtX(b.pos.x);
      const float coreR = std::max(3.0f, b.initialRadius * (1.0f - 0.85f * u));
      b.pos.y = curFloorY + coreR * 0.84f;

      const float desiredDeposit = b.targetDepositMass * u;
      const float deltaDeposit = desiredDeposit - b.depositedMass;
      if (deltaDeposit > 0.002f) {
        snow.DepositFloorSnow(
            b.pos.x, std::max(b.initialRadius * 1.55f, 22.0f * dpiScale),
            deltaDeposit);
        b.depositedMass += deltaDeposit;
      }

      // Crumble smoothly into loose snow powder particles instead of squeezing
      if (prevTime <= 0.001f) {
        snow.EmitPowderDissolve(
            {b.pos.x, curFloorY + b.initialRadius * 0.85f}, b.initialRadius,
            10 + static_cast<int>(b.initialRadius * 0.35f), 1.0f);
      } else if (t < 0.94f &&
                 Random::Float(0.0f, 1.0f) < cdt * (26.0f * (1.0f - 0.5f * t))) {
        snow.EmitPowderDissolve(b.pos, coreR * 1.15f, 2, 0.85f);
      }

      if (t >= 1.0f) {
        const float rem = b.targetDepositMass - b.depositedMass;
        if (rem > 0.001f) {
          snow.DepositFloorSnow(
              b.pos.x, std::max(b.initialRadius * 1.55f, 22.0f * dpiScale),
              rem);
        }
        snow.EmitPowderDissolve({b.pos.x, curFloorY + 4.0f * dpiScale},
                                std::max(6.0f, b.initialRadius * 0.4f), 6, 0.7f);
        b.active = false;
      }
      continue;
    }

    // Wake from ground if accumulated snow under ball dropped cleanly (e.g. plowed)
    if (b.grounded) {
      const float restY = snow.FloorHeightAtX(b.pos.x) + b.radius * 0.86f;
      if (b.pos.y > restY + 6.0f * dpiScale) {
        b.grounded = false;
      }
    }

    if (b.grounded) {
      const float probeDx = 12.0f * dpiScale;
      const float hL = snow.FloorHeightAtX(b.pos.x - probeDx);
      const float hR = snow.FloorHeightAtX(b.pos.x + probeDx);
      const float slope = (hR - hL) / (2.0f * probeDx);
      b.vel.x -= slope * gravity * 0.42f * cdt;
      b.vel.x *= std::exp(-1.55f * cdt);
      if (std::abs(b.vel.x) > 0.05f) {
        const float rollDrag = 16.0f * dpiScale * cdt;
        if (std::abs(b.vel.x) <= rollDrag && std::abs(slope) < 0.08f) {
          b.vel.x = 0.0f;
        } else {
          b.vel.x -= std::copysign(rollDrag, b.vel.x);
        }
      }
      b.vel.y = 0.0f;
      b.pos.x += b.vel.x * cdt;
      b.pos.y = snow.FloorHeightAtX(b.pos.x) + b.radius * 0.86f;
      b.angle -= b.vel.x * cdt / std::max(8.0f, b.radius);
    } else {
      b.vel.x *= std::exp(-0.32f * cdt);
      b.vel.y -= gravity * cdt;
      b.pos += b.vel * cdt;
      b.angle -= b.vel.x * cdt / std::max(8.0f, b.radius) * 0.45f;
    }

    // Collide with left / right / top boundaries: only break if thrown hard
    const bool hitLeft = (b.pos.x - b.radius < 0.0f && b.vel.x < 0.0f);
    const bool hitRight = (b.pos.x + b.radius > screen.x && b.vel.x > 0.0f);
    const bool hitTop = (b.pos.y + b.radius > screen.y && b.vel.y > 0.0f);
    if (hitLeft || hitRight || hitTop) {
      const float normalSpeed =
          std::max((hitLeft || hitRight) ? std::abs(b.vel.x) : 0.0f,
                   hitTop ? std::abs(b.vel.y) : 0.0f);
      if (normalSpeed >= shatterWallSpeed) {
        snow.EmitPixelBurst(
            {std::clamp(b.pos.x, b.radius, std::max(b.radius, screen.x - b.radius)),
             std::clamp(b.pos.y, 8.0f, std::max(8.0f, screen.y - b.radius))},
            14 + static_cast<int>(b.radius * 0.6f), 1.15f);
        if (onGroundImpact) {
          onGroundImpact(b.pos, b.radius);
        }
        b.active = false;
        continue;
      }
      if (hitLeft) {
        b.pos.x = b.radius;
        b.vel.x = std::abs(b.vel.x) * 0.38f;
      } else if (hitRight) {
        b.pos.x = std::max(b.radius, screen.x - b.radius);
        b.vel.x = -std::abs(b.vel.x) * 0.38f;
      }
      if (hitTop) {
        b.pos.y = std::max(b.radius, screen.y - b.radius);
        b.vel.y = -std::abs(b.vel.y) * 0.38f;
      }
      b.squash = std::max(b.squash, 0.14f);
    }

    // Collide with UI panel obstacles: soft bounce if gentle, shatter only when thrown hard
    bool shatteredObs = false;
    for (const auto &obs : snow.Obstacles()) {
      const float dx = b.pos.x - obs.center.x;
      const float dy = b.pos.y - obs.center.y;
      const float hx = obs.size.x * 0.5f + b.radius;
      const float hy = obs.size.y * 0.5f + b.radius;
      if (std::abs(dx) < hx && std::abs(dy) < hy) {
        const float penX = hx - std::abs(dx);
        const float penY = hy - std::abs(dy);
        const bool hitHoriz = (penX < penY);
        const float normalSpeed =
            hitHoriz ? std::abs(b.vel.x) : std::abs(b.vel.y);
        if (normalSpeed >= shatterWallSpeed) {
          snow.EmitPixelBurst(b.pos, 16 + static_cast<int>(b.radius * 0.7f),
                              1.2f);
          if (onGroundImpact) {
            onGroundImpact(b.pos, b.radius);
          }
          b.active = false;
          shatteredObs = true;
          break;
        }
        if (hitHoriz) {
          const float sgn = (dx >= 0.0f) ? 1.0f : -1.0f;
          b.pos.x = obs.center.x + sgn * hx;
          b.vel.x = sgn * std::abs(b.vel.x) * 0.30f;
        } else {
          const float sgn = (dy >= 0.0f) ? 1.0f : -1.0f;
          b.pos.y = obs.center.y + sgn * hy;
          b.vel.y = sgn * std::abs(b.vel.y) * 0.25f;
        }
        b.squash = std::max(b.squash, 0.12f);
      }
    }
    if (shatteredObs) {
      continue;
    }

    // Gently falling snowball landing on an existing snowman top stacks naturally
    if (allowBuilder && !b.grounded && b.vel.y < 25.0f * dpiScale &&
        onStackIntoSnowman && onStackIntoSnowman(b.pos, b.radius, b.vel)) {
      b.active = false;
      continue;
    }

    if (onCustomHit && onCustomHit(b.pos, b.radius, b.vel)) {
      b.active = false;
      continue;
    }

    // Floor contact: shatter only if impact normal speed is hard!
    const float floorY = snow.FloorHeightAtX(b.pos.x);
    const float restY = floorY + b.radius * 0.86f;
    if (!b.grounded && b.pos.y <= restY) {
      const float downSpeed = std::max(0.0f, -b.vel.y);
      if (downSpeed >= shatterFloorSpeed) {
        const glm::vec2 dustOrigin{b.pos.x, floorY + 2.0f};
        snow.EmitSplash(dustOrigin, 12 + static_cast<int>(b.radius * 0.55f),
                        0.72f);
        snow.EmitPixelBurst(dustOrigin,
                            10 + static_cast<int>(b.radius * 0.55f), 0.92f);
        snow.DepositFloorSnow(b.pos.x, b.radius * 1.4f, b.radius * 0.30f);
        if (onGroundImpact) {
          onGroundImpact({b.pos.x, floorY}, b.radius);
        }
        b.active = false;
        continue;
      }

      // Soft landing / cushioned compression (never breaks!)
      b.pos.y = restY;
      b.squash = std::max(b.squash,
                          std::clamp(downSpeed / shatterFloorSpeed, 0.08f, 0.42f));
      if (downSpeed > 25.0f * dpiScale) {
        snow.EmitSplash(
            {b.pos.x, floorY + 2.0f * dpiScale},
            2 + static_cast<int>(downSpeed / (140.0f * dpiScale)), 0.38f);
      }
      if (downSpeed > 220.0f * dpiScale && std::abs(b.vel.x) > 55.0f * dpiScale) {
        b.vel.y = downSpeed * 0.14f;
      } else {
        b.vel.y = 0.0f;
        b.grounded = true;
      }
    }

    if (b.grounded) {
      if (std::abs(b.vel.x) > 7.5f * dpiScale) {
        b.restAge = 0.0f;
        if (b.radius < kMaxRadius - 0.1f) {
          const float scoop =
              snow.ScoopAt({b.pos.x, snow.FloorHeightAtX(b.pos.x)},
                           b.radius * 1.18f,
                           std::min(4.0f * dpiScale,
                                    std::abs(b.vel.x) * cdt * 0.35f));
          if (scoop > 0.05f) {
            const float newArea = kPi * b.radius * b.radius + scoop * 0.65f;
            b.radius =
                std::clamp(std::sqrt(newArea / kPi), kMinRadius, kMaxRadius);
            b.initialRadius = b.radius;
            b.pos.y = snow.FloorHeightAtX(b.pos.x) + b.radius * 0.86f;
          }
        }
        if (std::abs(b.vel.x) > 70.0f * dpiScale &&
            Random::Float(0.0f, 1.0f) < cdt * 8.0f) {
          snow.EmitSplash({b.pos.x, snow.FloorHeightAtX(b.pos.x) + 2.0f}, 1,
                          0.28f);
        }
      } else {
        b.restAge += cdt;
        const float idleLimit = allowBuilder ? 8.5f : 0.70f;
        const float meltDuration = allowBuilder ? 2.8f : 1.55f;
        if (b.restAge >= idleLimit) {
          StartDissipation(b, meltDuration);
        }
      }
    }
  }

  // Pairwise ball interactions: stacking on top OR gentle horizontal bumping
  for (size_t i = 0; i < m_balls.size(); ++i) {
    auto &a = m_balls[i];
    if (!a.active || a.held || a.dissipating) {
      continue;
    }
    for (size_t j = i + 1; j < m_balls.size(); ++j) {
      auto &c = m_balls[j];
      if (!c.active || c.held || c.dissipating) {
        continue;
      }
      const glm::vec2 diff = c.pos - a.pos;
      const float dist = glm::length(diff);
      const float minDist = (a.radius + c.radius) * 0.90f;
      if (dist >= minDist || dist <= 1e-3f) {
        continue;
      }

      const bool cOnTop = (c.pos.y >= a.pos.y);
      auto &top = cOnTop ? c : a;
      auto &bot = cOnTop ? a : c;
      const float dy = top.pos.y - bot.pos.y;
      const float dx = std::abs(top.pos.x - bot.pos.x);

      if (allowBuilder && bot.grounded && dy > bot.radius * 0.28f &&
          dx <= bot.radius * 0.85f + top.radius * 0.40f &&
          top.vel.y <= 35.0f * dpiScale) {
        const float relSpeed = glm::length(top.vel - bot.vel);
        if (relSpeed >= shatterFloorSpeed) {
          snow.EmitPixelBurst(top.pos, 14 + static_cast<int>(top.radius * 0.5f),
                              1.0f);
          top.active = false;
          bot.squash = std::max(bot.squash, 0.35f);
          bot.restAge = 0.0f;
          if (onGroundImpact) {
            onGroundImpact(top.pos, top.radius);
          }
          continue;
        }
        if (onPairStack &&
            onPairStack(bot.pos, bot.radius, top.pos, top.radius)) {
          bot.active = false;
          top.active = false;
          break;
        }
      }

      // Horizontal / glancing bump without merging sideways
      const glm::vec2 n = diff / dist;
      const float overlap = minDist - dist;
      a.pos -= n * (overlap * 0.5f);
      c.pos += n * (overlap * 0.5f);
      const float vn = glm::dot(c.vel - a.vel, n);
      if (vn < 0.0f) {
        if (-vn >= shatterFloorSpeed) {
          const bool shatterC = (glm::length(c.vel) >= glm::length(a.vel));
          auto &victim = shatterC ? c : a;
          snow.EmitPixelBurst(
              victim.pos, 14 + static_cast<int>(victim.radius * 0.5f), 1.05f);
          if (onGroundImpact) {
            onGroundImpact(victim.pos, victim.radius);
          }
          victim.active = false;
          continue;
        }
        const float impulse = -(1.0f + 0.45f) * vn * 0.5f;
        a.vel -= n * impulse;
        c.vel += n * impulse;
        if (a.grounded) {
          a.vel.y = 0.0f;
        }
        if (c.grounded) {
          c.vel.y = 0.0f;
        }
        a.restAge = 0.0f;
        c.restAge = 0.0f;
        a.squash = std::max(a.squash, 0.14f);
        c.squash = std::max(c.squash, 0.14f);
      }
    }
  }
}

void SnowballSystem::Render(const Theme::Canvas &ui, bool softShadows) const {
  const bool hasAtlas = ui.renderer.HasWinterAtlas();
  for (const auto &b : m_balls) {
    if (!b.active) {
      continue;
    }
    float alpha = 1.0f;
    glm::vec2 drawPos = b.pos;
    drawPos.y -= b.radius * b.squash * 0.14f;
    float drawR = b.radius;

    if (b.dissipating) {
      const float t = std::clamp(
          b.dissipateTime / std::max(0.25f, b.dissipateDuration), 0.0f, 1.0f);
      const float u = Hermite(t);
      drawR = b.initialRadius * (1.0f - 0.85f * u);
      alpha = std::clamp(std::pow(1.0f - t, 1.25f), 0.0f, 1.0f);
      if (alpha <= 0.01f || drawR <= 1.2f) {
        continue;
      }
    }

    if (hasAtlas) {
      const WinterSprite sp =
          (drawR < 15.0f)
              ? WinterSprite::SnowballSmall
              : ((drawR < 25.0f) ? WinterSprite::SnowballMed
                                 : WinterSprite::SnowballLarge);
      const float baseD = drawR * 2.24f;
      const glm::vec2 size{baseD, baseD};
      const float rollAngle = b.angle;
      if (softShadows) {
        DrawPixelSpriteSized(
            ui.renderer, sp, drawPos + glm::vec2(2.0f, -3.0f),
            size * 0.96f, rollAngle, false,
            Theme::Alpha(Theme::SnowShadow, 0.42f * alpha), 0.0f, true);
      }
      DrawPixelSpriteSized(ui.renderer, sp, drawPos, size, rollAngle, false,
                           Theme::Alpha(glm::vec4(1.0f), alpha));
      continue;
    }

    const float d = drawR * 2.0f;
    if (softShadows) {
      ui.renderer.DrawRoundedPanel(
          {drawPos.x - drawR, drawPos.y - drawR - 2.0f}, {d, d},
          Theme::Alpha(Theme::SnowShadow, 0.42f * alpha), drawR, 0.0f,
          Theme::SnowShadow, ui.projection);
    }
    ui.renderer.DrawRoundedPanel(
        {drawPos.x - drawR, drawPos.y - drawR}, {d, d},
        Theme::Alpha(Theme::SnowLit, alpha), drawR,
        std::max(1.0f, drawR * 0.08f), Theme::Alpha(Theme::SnowShadow, alpha),
        ui.projection);
  }
}

} // namespace Seasonal
