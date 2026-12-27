#include "SnowmanSystem.h"
#include "Core/Keys.h"
#include "Core/Random.h"
#include "PlatformCrypto.h"
#include "Seasonal/WinterPixelArt.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>

namespace Seasonal {

namespace {
bool IsZeroUuid(const WinterUuid &u) noexcept {
  return std::all_of(u.begin(), u.end(), [](uint8_t b) { return b == 0; });
}

WinterUuid MakeRandomUuid() {
  WinterUuid u{};
  if (!Platform::RandomBytes(u)) {
    std::random_device rd;
    for (uint8_t &b : u) {
      b = static_cast<uint8_t>(rd() & 0xFFu);
    }
  }
  u[6] = static_cast<uint8_t>((u[6] & 0x0Fu) | 0x40u); // UUID v4
  u[8] = static_cast<uint8_t>((u[8] & 0x3Fu) | 0x80u); // RFC 4122 variant
  if (IsZeroUuid(u)) {
    u[0] = 1;
  }
  return u;
}
} // namespace

void SnowmanSystem::ClearAll() {
  for (const auto &sm : m_snowmen) {
    if (!IsZeroUuid(sm.syncUuid)) {
      m_deletedSnowmanUuids.push_back(sm.syncUuid);
    }
  }
  m_snowmen.clear();
}

void SnowmanSystem::SetSnowmen(std::vector<SnowmanEntity> entities,
                               uint32_t nextId) {
  m_snowmen = std::move(entities);
  uint32_t maxSeen = 0;
  for (auto &s : m_snowmen) {
    maxSeen = std::max(maxSeen, s.id);
    if (IsZeroUuid(s.syncUuid)) {
      s.syncUuid = MakeRandomUuid();
    }
    for (auto &acc : s.accessories) {
      if (IsZeroUuid(acc.syncUuid)) {
        acc.syncUuid = MakeRandomUuid();
      }
    }
  }
  m_nextId = std::max(nextId, maxSeen + 1);
}

bool SnowmanSystem::RemoveSnowman(uint32_t snowmanId) {
  for (auto it = m_snowmen.begin(); it != m_snowmen.end(); ++it) {
    if (it->id == snowmanId) {
      if (!IsZeroUuid(it->syncUuid)) {
        m_deletedSnowmanUuids.push_back(it->syncUuid);
      }
      m_snowmen.erase(it);
      return true;
    }
  }
  return false;
}

bool SnowmanSystem::AddAccessory(uint32_t snowmanId, AccessoryAttachment acc) {
  auto *sm = FindById(snowmanId);
  if (!sm) {
    return false;
  }
  if (IsZeroUuid(sm->syncUuid)) {
    sm->syncUuid = MakeRandomUuid();
  }
  if (IsZeroUuid(acc.syncUuid)) {
    acc.syncUuid = MakeRandomUuid();
  }
  sm->accessories.push_back(std::move(acc));
  return true;
}

bool SnowmanSystem::RemoveAccessory(uint32_t snowmanId, size_t accessoryIndex) {
  auto *sm = FindById(snowmanId);
  if (!sm || accessoryIndex >= sm->accessories.size()) {
    return false;
  }
  const auto &acc = sm->accessories[accessoryIndex];
  if (!IsZeroUuid(sm->syncUuid) && !IsZeroUuid(acc.syncUuid)) {
    m_deletedAccessoryUuids.emplace_back(sm->syncUuid, acc.syncUuid);
  }
  sm->accessories.erase(sm->accessories.begin() +
                        static_cast<std::ptrdiff_t>(accessoryIndex));
  return true;
}

bool SnowmanSystem::RemoveAccessoryByUuid(uint32_t snowmanId,
                                          const WinterUuid &accUuid) {
  auto *sm = FindById(snowmanId);
  if (!sm || IsZeroUuid(accUuid)) {
    return false;
  }
  for (size_t i = 0; i < sm->accessories.size(); ++i) {
    if (sm->accessories[i].syncUuid == accUuid) {
      return RemoveAccessory(snowmanId, i);
    }
  }
  return false;
}

std::vector<WinterUuid> SnowmanSystem::TakeDeletedSnowmanUuids() {
  std::vector<WinterUuid> out = std::move(m_deletedSnowmanUuids);
  m_deletedSnowmanUuids.clear();
  return out;
}

std::vector<std::pair<WinterUuid, WinterUuid>>
SnowmanSystem::TakeDeletedAccessoryUuids() {
  std::vector<std::pair<WinterUuid, WinterUuid>> out =
      std::move(m_deletedAccessoryUuids);
  m_deletedAccessoryUuids.clear();
  return out;
}

void SnowmanSystem::ClearPendingTombstones() {
  m_deletedSnowmanUuids.clear();
  m_deletedAccessoryUuids.clear();
}

SnowmanEntity *SnowmanSystem::FindById(uint32_t id) {
  for (auto &s : m_snowmen) {
    if (s.id == id) {
      return &s;
    }
  }
  return nullptr;
}

const SnowmanEntity *SnowmanSystem::FindById(uint32_t id) const {
  for (const auto &s : m_snowmen) {
    if (s.id == id) {
      return &s;
    }
  }
  return nullptr;
}

size_t SnowmanSystem::SnowmanCount() const {
  size_t count = 0;
  for (const auto &sm : m_snowmen) {
    if (IsSnowman(sm)) {
      ++count;
    }
  }
  return count;
}

bool SnowmanSystem::IsSnowmanId(uint32_t id) const {
  if (const auto *sm = FindById(id)) {
    return IsSnowman(*sm);
  }
  return false;
}

glm::vec2 SnowmanSystem::BaseOrigin(const SnowmanEntity &sm, glm::vec2 screen,
                                    const SnowSimulation &snow) {
  const float px = std::clamp(sm.anchorXNorm, 0.04f, 0.96f) * screen.x;
  const float baseY = std::max(8.0f, snow.FloorHeightAtX(px));
  return {px, baseY};
}

bool SnowmanSystem::FindPlacementTarget(glm::vec2 pos, float radius,
                                        glm::vec2 screen,
                                        const SnowSimulation &snow,
                                        size_t *outSnowmanIdx,
                                        glm::vec2 *outRelPos,
                                        glm::vec2 *outWorldCenter) const {
  const float r = std::clamp(radius, 9.0f, 44.0f);
  const float dpiScale = std::clamp(screen.y / 800.0f, 0.90f, 2.25f);

  size_t bestIdx = std::numeric_limits<size_t>::max();
  glm::vec2 bestSnapRel{};
  glm::vec2 bestSnapWorld{};
  float bestDist = std::numeric_limits<float>::max();

  for (size_t idx = 0; idx < m_snowmen.size(); ++idx) {
    const auto &sm = m_snowmen[idx];
    const glm::vec2 origin = BaseOrigin(sm, screen, snow);
    for (const auto &part : sm.parts) {
      const glm::vec2 partWorld = origin + glm::vec2(part.relX, part.relY);
      const float dx = pos.x - partWorld.x;
      const float dy = pos.y - partWorld.y;
      const float maxHoriz = part.radius * 0.88f + r * 0.55f;
      const float minVert = part.radius * 0.25f;
      const float maxVert = part.radius + r * 1.15f + 16.0f * dpiScale;
      if (std::abs(dx) <= maxHoriz && dy >= minVert && dy <= maxVert) {
        const glm::vec2 snapTop{part.relX + std::clamp(dx, -part.radius * 0.45f,
                                                       part.radius * 0.45f) *
                                                0.45f,
                                part.relY + part.radius + r * 0.78f};
        const float d = glm::length(pos - (origin + snapTop));
        if (d < bestDist) {
          bestDist = d;
          bestIdx = idx;
          bestSnapRel = snapTop;
          bestSnapWorld = origin + bestSnapRel;
        }
      }
    }
  }

  if (bestIdx < m_snowmen.size()) {
    if (outSnowmanIdx) {
      *outSnowmanIdx = bestIdx;
    }
    if (outRelPos) {
      *outRelPos = bestSnapRel;
    }
    if (outWorldCenter) {
      *outWorldCenter = bestSnapWorld;
    }
    return true;
  }

  const float clampedX =
      std::clamp(pos.x / std::max(1.0f, screen.x), 0.05f, 0.95f) * screen.x;
  const float floorY = std::max(8.0f, snow.FloorHeightAtX(clampedX));
  if (outRelPos) {
    *outRelPos = {0.0f, r * 0.88f};
  }
  if (outWorldCenter) {
    *outWorldCenter = {clampedX, floorY + r * 0.88f};
  }
  return false;
}

bool SnowmanSystem::PreviewPlacement(glm::vec2 pos, float radius,
                                     glm::vec2 screen,
                                     const SnowSimulation &snow,
                                     glm::vec2 &outWorldCenter,
                                     bool &outIsStack) const {
  const float r = std::clamp(radius, 9.0f, 44.0f);
  const float dpiScale = std::clamp(screen.y / 800.0f, 0.90f, 2.25f);
  outIsStack = FindPlacementTarget(pos, r, screen, snow, nullptr, nullptr,
                                   &outWorldCenter);
  if (outIsStack) {
    return std::abs(pos.y - outWorldCenter.y) <= (r * 0.85f + 16.0f * dpiScale);
  }
  return false;
}

uint32_t SnowmanSystem::CreateSnowmanFromPair(glm::vec2 basePos,
                                              float baseRadius,
                                              glm::vec2 topPos, float topRadius,
                                              glm::vec2 screen,
                                              const SnowSimulation &snow,
                                              bool autoAccessorize,
                                              uint32_t unlockedMask) {
  PlaceSnowball(basePos, baseRadius, screen, snow, false, unlockedMask);
  return PlaceSnowball(topPos, topRadius, screen, snow, autoAccessorize,
                       unlockedMask);
}

uint32_t SnowmanSystem::PlaceSnowball(glm::vec2 pos, float radius,
                                      glm::vec2 screen,
                                      const SnowSimulation &snow,
                                      bool autoAccessorize,
                                      uint32_t unlockedMask) {
  const float r = std::clamp(radius, 9.0f, 44.0f);

  size_t bestIdx = std::numeric_limits<size_t>::max();
  glm::vec2 bestSnapRel{};
  if (FindPlacementTarget(pos, r, screen, snow, &bestIdx, &bestSnapRel,
                          nullptr) &&
      bestIdx < m_snowmen.size()) {
    SnowmanEntity *bestTarget = &m_snowmen[bestIdx];
    if (IsZeroUuid(bestTarget->syncUuid)) {
      bestTarget->syncUuid = MakeRandomUuid();
    }
    bestTarget->parts.push_back({bestSnapRel.x, bestSnapRel.y, r, 1.0f});
    if (autoAccessorize && IsSnowman(*bestTarget)) {
      if (bestTarget->accessories.empty()) {
        bestTarget->accessories.push_back(
            {WinterSprite::AccCarrot, bestSnapRel.x + 2.0f,
             bestSnapRel.y + r * 0.08f, 0.85f, 0.0f, false,
             MakeRandomUuid()});
        const bool crownUnlocked = (unlockedMask & kAccGoldCrownBit) != 0;
        const WinterSprite hat =
            (crownUnlocked && Random::Int(0, 4) == 0)
                ? WinterSprite::AccGoldCrown
                : (Random::Int(0, 1) ? WinterSprite::AccTopHat
                                     : WinterSprite::AccBeanie);
        bestTarget->accessories.push_back(
            {hat, bestSnapRel.x, bestSnapRel.y + r * 0.90f, 1.0f, 0.0f, false,
             MakeRandomUuid()});
        bestTarget->accessories.push_back(
            {Random::Int(0, 1) ? WinterSprite::AccScarfRed
                               : WinterSprite::AccScarfMint,
             bestSnapRel.x, bestSnapRel.y - r * 0.82f, 1.0f, 0.0f, false,
             MakeRandomUuid()});
        if (Random::Int(0, 3) == 0) {
          bestTarget->accessories.push_back(
              {WinterSprite::AccGlasses, bestSnapRel.x,
               bestSnapRel.y + r * 0.16f, 0.92f, 0.0f, false,
               MakeRandomUuid()});
        }
      }
      if (bestTarget->parts.size() >= 3) {
        bool hasArms = false;
        for (const auto &acc : bestTarget->accessories) {
          if (acc.sprite == WinterSprite::AccStickArm) {
            hasArms = true;
            break;
          }
        }
        if (!hasArms) {
          const auto &mid = bestTarget->parts[bestTarget->parts.size() - 2];
          bestTarget->accessories.push_back(
              {WinterSprite::AccStickArm, mid.relX - mid.radius * 0.95f,
               mid.relY, 0.95f, 0.0f, true, MakeRandomUuid()});
          bestTarget->accessories.push_back(
              {WinterSprite::AccStickArm, mid.relX + mid.radius * 0.95f,
               mid.relY, 0.95f, 0.0f, false, MakeRandomUuid()});
          bestTarget->accessories.push_back(
              {WinterSprite::AccButtons, mid.relX, mid.relY, 0.90f, 0.0f, false,
               MakeRandomUuid()});
        }
      }
    }
    bestTarget->waveTimer = 1.6f;
    return bestTarget->id;
  }

  // Drop as a plain single snowball on the floor (NOT a snowman until topped by another ball).
  SnowmanEntity sm;
  sm.id = m_nextId++;
  sm.syncUuid = MakeRandomUuid();
  constexpr std::array kNames{"Frosty", "Pip", "Flurry", "Mochi", "Blizzard",
                              "Olaf Jr."};
  sm.name = kNames[sm.id % kNames.size()];
  sm.anchorXNorm = std::clamp(pos.x / std::max(1.0f, screen.x), 0.05f, 0.95f);
  sm.parts.push_back({0.0f, r * 0.88f, r, 1.0f});
  m_snowmen.push_back(std::move(sm));
  return m_snowmen.back().id;
}

bool SnowmanSystem::TryPickUpLooseSnowball(glm::vec2 pos, glm::vec2 screen,
                                           const SnowSimulation &snow,
                                           float &outRadius,
                                           glm::vec2 &outCenter) {
  const float dpiScale = std::clamp(screen.y / 800.0f, 0.90f, 2.25f);
  for (int i = static_cast<int>(m_snowmen.size()) - 1; i >= 0; --i) {
    const auto &sm = m_snowmen[static_cast<size_t>(i)];
    if (IsSnowman(sm) || sm.parts.empty()) {
      continue;
    }
    const glm::vec2 origin = BaseOrigin(sm, screen, snow);
    const auto &p = sm.parts.front();
    const glm::vec2 worldCenter = origin + glm::vec2(p.relX, p.relY);
    const float hitR = p.radius + 10.0f * dpiScale;
    const glm::vec2 diff = pos - worldCenter;
    if (glm::dot(diff, diff) <= hitR * hitR) {
      outRadius = p.radius;
      outCenter = worldCenter;
      if (!IsZeroUuid(sm.syncUuid)) {
        m_deletedSnowmanUuids.push_back(sm.syncUuid);
      }
      m_snowmen.erase(m_snowmen.begin() + i);
      return true;
    }
  }
  return false;
}

void SnowmanSystem::TriggerWave(uint32_t snowmanId) {
  if (auto *sm = FindById(snowmanId)) {
    sm->waveTimer = 1.6f;
  }
}

void SnowmanSystem::TriggerWaveNearX(float px, float rangePx) {
  for (auto &sm : m_snowmen) {
    (void)px;
    (void)rangePx;
    if (IsSnowman(sm) && sm.waveTimer <= 0.0f) {
      sm.waveTimer = 1.3f;
    }
  }
}

std::vector<ProtectedSnowmanSpan>
SnowmanSystem::ProtectedSpans(glm::vec2 screen, const SnowSimulation &snow,
                              bool includeLooseSnowballs) const {
  std::vector<ProtectedSnowmanSpan> spans;
  spans.reserve(m_snowmen.size());
  for (const auto &sm : m_snowmen) {
    if (!includeLooseSnowballs && !IsSnowman(sm)) {
      continue;
    }
    const glm::vec2 origin = BaseOrigin(sm, screen, snow);
    float minX = 0.0f, maxX = 0.0f, maxTop = 20.0f;
    for (const auto &p : sm.parts) {
      minX = std::min(minX, p.relX - p.radius);
      maxX = std::max(maxX, p.relX + p.radius);
      maxTop = std::max(maxTop, p.relY + p.radius);
    }
    const float hw = std::max(28.0f, 0.5f * (maxX - minX) + 14.0f);
    spans.push_back(
        {sm.id, origin.x + 0.5f * (minX + maxX), hw, origin.y + maxTop});
  }
  return spans;
}

bool SnowmanSystem::HitSnowman(const SnowmanEntity &sm, glm::vec2 mouseFb,
                               glm::vec2 screen,
                               const SnowSimulation &snow) {
  if (!IsSnowman(sm)) {
    return false;
  }
  const glm::vec2 origin = BaseOrigin(sm, screen, snow);
  return std::ranges::any_of(sm.parts, [&](const SnowballPart &p) {
    const glm::vec2 d = mouseFb - (origin + glm::vec2(p.relX, p.relY));
    const float hitR = p.radius + 8.0f;
    return glm::dot(d, d) <= hitR * hitR;
  });
}

SnowmanSystem::InteractionResult
SnowmanSystem::HandleInput(const InputManager &input, glm::vec2 mouseFb,
                           glm::vec2 screen, const SnowSimulation &snow,
                           bool allowBuilder) {
  InteractionResult res{};
  if (!allowBuilder) {
    return res;
  }

  if (input.IsMouseButtonJustPressed(MouseButtons::LEFT)) {
    for (int i = static_cast<int>(m_snowmen.size()) - 1; i >= 0; --i) {
      auto &sm = m_snowmen[static_cast<size_t>(i)];
      if (HitSnowman(sm, mouseFb, screen, snow)) {
        sm.waveTimer = 1.6f;
        for (auto &p : sm.parts) {
          p.wobble = 0.85f;
        }
        res.consumed = true;
        res.waved = true;
        res.hitPos = mouseFb;
        return res;
      }
    }
  }

  if (input.IsMouseButtonJustPressed(MouseButtons::RIGHT)) {
    for (int i = static_cast<int>(m_snowmen.size()) - 1; i >= 0; --i) {
      const auto &sm = m_snowmen[static_cast<size_t>(i)];
      if (HitSnowman(sm, mouseFb, screen, snow)) {
        res.hitPos = BaseOrigin(sm, screen, snow) + glm::vec2(0.0f, 32.0f);
        if (!IsZeroUuid(sm.syncUuid)) {
          m_deletedSnowmanUuids.push_back(sm.syncUuid);
        }
        m_snowmen.erase(m_snowmen.begin() + i);
        res.consumed = true;
        res.mutated = true;
        return res;
      }
    }
  }
  return res;
}

void SnowmanSystem::Update(float dt, glm::vec2 mouseFb, glm::vec2 screen,
                           bool reducedMotion) {
  if (dt <= 0.0f) {
    return;
  }
  for (auto &sm : m_snowmen) {
    for (auto &p : sm.parts) {
      if (p.wobble > 0.0f) {
        p.wobble = std::max(0.0f, p.wobble - dt * 2.4f);
      }
    }
    if (!IsSnowman(sm)) {
      sm.waveTimer = 0.0f;
      sm.lookOffset = {};
      continue;
    }
    sm.bouncePhase += dt * 2.2f;
    sm.blinkTimer -= dt;
    if (sm.blinkTimer <= -0.14f) {
      sm.blinkTimer = Random::Float(2.5f, 5.8f);
    }
    if (sm.waveTimer > 0.0f) {
      sm.waveTimer = std::max(0.0f, sm.waveTimer - dt);
    }
    const float px = sm.anchorXNorm * screen.x;
    const glm::vec2 headApprox{px, 48.0f};
    const glm::vec2 diff = mouseFb - headApprox;
    const float d = glm::length(diff);
    if (!reducedMotion && d < 220.0f && d > 1.0f) {
      const glm::vec2 target = (diff / d) * 2.5f;
      sm.lookOffset += (target - sm.lookOffset) * std::min(1.0f, dt * 8.0f);
      if (d < 65.0f && sm.waveTimer <= 0.0f) {
        sm.waveTimer = 1.1f;
      }
    } else {
      sm.lookOffset *= std::exp(-6.0f * dt);
    }
  }
}

void SnowmanSystem::RenderSnowmen(const Theme::Canvas &ui,
                                  const SnowSimulation &snow, glm::vec2 screen,
                                  bool softShadows, float animScale) const {
  const bool hasAtlas = ui.renderer.HasWinterAtlas();
  const int basePx = IntegerPixelScale(screen);
  for (const auto &sm : m_snowmen) {
    const bool isSnowman = IsSnowman(sm);
    const glm::vec2 origin = SnapToPixelGrid(BaseOrigin(sm, screen, snow));
    const float breath = (!isSnowman || Theme::ReducedMotion)
                             ? 1.0f
                             : 1.0f + 0.015f * std::sin(sm.bouncePhase);
    const float waveRot =
        (isSnowman && !Theme::ReducedMotion && sm.waveTimer > 0.0f)
            ? 0.08f * std::sin(sm.waveTimer * 14.0f)
            : 0.0f;

    // Ground contact shadow (crisp stepped pixel silhouette shadow)
    if (softShadows) {
      const float baseR =
          sm.parts.empty() ? 20.0f : sm.parts.front().radius * animScale;
      if (hasAtlas) {
        DrawPixelSpriteSized(
            ui.renderer, WinterSprite::SnowballLarge,
            origin + glm::vec2(0.0f, -1.0f),
            {baseR * 2.4f, std::max(6.0f, baseR * 0.45f)}, 0.0f, false,
            Theme::Alpha(Theme::SnowShadow, 0.44f), 0.0f, true);
      } else {
        ui.renderer.DrawRoundedPanel(
            {origin.x - baseR * 1.15f, origin.y - 4.0f},
            {baseR * 2.3f, 9.0f}, Theme::Alpha(Theme::SnowShadow, 0.45f), 4.5f,
            0.0f, Theme::SnowShadow, ui.projection);
      }
    }

    // Draw stacked freeform pixel-art snowballs bottom-up
    const SnowballPart *head = sm.parts.empty() ? nullptr : &sm.parts.back();
    for (const auto &p : sm.parts) {
      if (head && p.relY > head->relY) {
        head = &p;
      }
      const float r = p.radius * animScale;
      const float sq =
          1.0f + (Theme::ReducedMotion
                      ? 0.0f
                      : 0.10f * p.wobble * std::sin(p.wobble * 16.0f));
      const float w = r * 2.0f * sq;
      const float h = (r * 2.0f / sq) * breath;
      const glm::vec2 c = SnapToPixelGrid(origin + glm::vec2(p.relX, p.relY));
      if (hasAtlas) {
        const WinterSprite sp =
            (r < 15.0f) ? WinterSprite::SnowballSmall
                        : ((r < 25.0f) ? WinterSprite::SnowballMed
                                       : WinterSprite::SnowballLarge);
        DrawPixelSpriteSized(ui.renderer, sp, c, {w * 1.14f, h * 1.14f});
      } else {
        ui.renderer.DrawRoundedPanel(
            {c.x - w * 0.5f, c.y - h * 0.5f}, {w, h}, Theme::SnowLit,
            std::min(w, h) * 0.48f, std::max(1.2f, r * 0.07f),
            Theme::SnowShadow, ui.projection);
      }
    }

    if (!isSnowman) {
      continue;
    }

    // Expressive C++ handcrafted pixel-art face (open eyes / blink / cheer) shaded by SDL_GPU
    if (head) {
      const glm::vec2 hc =
          SnapToPixelGrid(origin + glm::vec2(head->relX, head->relY) +
                          sm.lookOffset);
      const float hr = head->radius * animScale;
      const float pxUnit = std::max(2.0f, static_cast<float>(basePx));
      const bool eyesOpen = (sm.blinkTimer > 0.0f);
      if (hasAtlas) {
        const WinterSprite faceSprite =
            !eyesOpen
                ? WinterSprite::SnowmanFaceBlink
                : (sm.waveTimer > 0.2f ? WinterSprite::SnowmanFaceCheer
                                       : WinterSprite::SnowmanFaceOpen);
        DrawPixelSpriteSized(ui.renderer, faceSprite, hc + glm::vec2(0.0f, hr * 0.04f),
                             {hr * 1.44f, hr * 0.84f}, waveRot * 0.35f);
      } else {
        const float eyeW = std::max(pxUnit, std::round(hr * 0.18f));
        const float eyeH = eyesOpen ? std::max(pxUnit, std::round(hr * 0.20f))
                                    : std::max(2.0f, pxUnit * 0.5f);
        const glm::vec4 coalDark{0.08f, 0.10f, 0.22f, 1.0f};
        for (int sgn : {-1, 1}) {
          const auto fsgn = static_cast<float>(sgn);
          ui.Rect(SnapToPixelGrid({hc.x + fsgn * hr * 0.30f, hc.y + hr * 0.22f}),
                  {eyeW, eyeH}, coalDark);
        }
      }
      if (hasAtlas && sm.waveTimer > 0.4f) {
        const float bob = std::sin(sm.waveTimer * 6.0f) * pxUnit;
        DrawPixelSprite(
            ui.renderer, WinterSprite::EmoteHeart,
            {hc.x + hr * 0.85f, hc.y + hr * 1.15f + bob},
            static_cast<float>(std::max(2, basePx - 1)), 0.0f, false,
            Theme::Alpha(glm::vec4(1.0f), std::min(1.0f, sm.waveTimer)));
      }
    }

    // Procedural pixel-art accessories
    if (hasAtlas) {
      for (const auto &acc : sm.accessories) {
        const auto idx = static_cast<size_t>(acc.sprite);
        if (idx >= static_cast<size_t>(WinterSprite::Count)) {
          continue;
        }
        const auto &spec = GetWinterSpriteRect(acc.sprite);
        const float spritePx = 40.0f * acc.scale * animScale;
        const float ratio = spec.pixelSize.y / std::max(1.0f, spec.pixelSize.x);
        const glm::vec2 pos = origin + glm::vec2(acc.relX, acc.relY);
        const float waveAdd = (acc.sprite == WinterSprite::AccStickArm)
                                  ? waveRot * 2.8f
                                  : waveRot * 0.4f;
        if (softShadows) {
          DrawPixelSpriteSized(
              ui.renderer, acc.sprite, pos + glm::vec2(1.5f, -2.0f),
              {spritePx, spritePx * ratio}, acc.rotation + waveAdd, acc.flipX,
              Theme::Alpha(Theme::ShadowColor, 0.28f), 0.0f, true);
        }
        DrawPixelSpriteSized(ui.renderer, acc.sprite, pos,
                             {spritePx, spritePx * ratio},
                             acc.rotation + waveAdd, acc.flipX);
      }
    }
  }
}

} // namespace Seasonal
