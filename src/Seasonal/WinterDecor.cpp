#include "WinterDecor.h"
#include "Seasonal/WinterPixelArt.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace Seasonal {
namespace {
void DrawDecorSprite(Renderer &renderer, WinterSprite sprite, glm::vec2 pos,
                     glm::vec2 size, float angleRad, bool flipX = false,
                     const glm::vec4 &tint = glm::vec4(1.0f),
                     float emissiveBoost = 0.0f, bool shadow = false) {
  DrawPixelSpriteSized(renderer, sprite, pos, size, angleRad, flipX, tint,
                       emissiveBoost, shadow);
}
} // namespace

void WinterDecor::Clear() {
  for (auto &o : m_ornaments) {
    o = OrnamentBody{};
  }
  m_propWobbles.fill(0.0f);
  m_activeOrnaments = 0;
  m_props.clear();
  m_garlands.clear();
  m_windSway = 0.0f;
  m_pendingClink = false;
}

void WinterDecor::ClearFrameLayout() {
  m_activeOrnaments = 0;
  m_props.clear();
  m_garlands.clear();
}

void WinterDecor::AddOrnament(WinterSprite sprite, glm::vec2 anchor,
                              float sizePx, float pendulumLen) {
  if (m_activeOrnaments >= kMaxOrnaments) {
    return;
  }
  auto &o = m_ornaments[m_activeOrnaments];
  o.sprite = sprite;
  o.sizePx = sizePx;
  o.length = std::max(18.0f, pendulumLen);
  o.radius = sizePx * 0.42f;
  o.active = true;

  const bool resetChain =
      !o.initialized || std::abs(o.length - o.lastLength) > 4.0f ||
      glm::length(anchor - o.lastAnchor) > 80.0f;
  if (resetChain) {
    const float segLen =
        o.length / static_cast<float>(OrnamentBody::kRopeNodes - 1);
    for (size_t k = 0; k < OrnamentBody::kRopeNodes; ++k) {
      const glm::vec2 pt =
          anchor + glm::vec2(0.0f, -segLen * static_cast<float>(k));
      o.nodes[k] = pt;
      o.prevNodes[k] = pt;
    }
    o.angle = 0.0f;
    o.angVel = 0.0f;
    o.bobAngle = 0.0f;
    o.bobVel = 0.0f;
    o.lastBobVx = 0.0f;
    o.initialized = true;
  } else {
    const glm::vec2 shift = anchor - o.lastAnchor;
    if (glm::dot(shift, shift) > 1e-6f) {
      for (size_t k = 0; k < OrnamentBody::kRopeNodes; ++k) {
        o.nodes[k] += shift;
        o.prevNodes[k] += shift;
      }
    }
    o.nodes[0] = anchor;
    o.prevNodes[0] = anchor;
  }
  o.anchor = anchor;
  o.lastAnchor = anchor;
  o.lastLength = o.length;
  ++m_activeOrnaments;
}

void WinterDecor::AddProp(WinterSprite sprite, glm::vec2 pos, glm::vec2 size,
                          float phase, bool twinkleStar, bool flipX) {
  m_props.push_back({sprite, pos, size, phase, twinkleStar, flipX});
}

void WinterDecor::AddBoardGarland(glm::vec2 boardCenter, glm::vec2 boardSize,
                                  float scale) {
  m_garlands.push_back({boardCenter, boardSize, scale, true});
}

bool WinterDecor::ConsumeClinkEvent() {
  const bool was = m_pendingClink;
  m_pendingClink = false;
  return was;
}

bool WinterDecor::CheckSnowballHit(glm::vec2 pos, float radius,
                                   SnowSimulation &snow,
                                   bool &outHitOrnament) {
  outHitOrnament = false;
  for (size_t i = 0; i < m_activeOrnaments; ++i) {
    auto &o = m_ornaments[i];
    if (!o.active || !o.initialized) {
      continue;
    }
    const glm::vec2 bob =
        o.nodes.back() +
        glm::vec2(std::sin(o.bobAngle), -std::cos(o.bobAngle)) *
            (o.sizePx * 0.42f);
    if (glm::length(pos - bob) <= o.radius + radius) {
      const float pushDir = (pos.x >= bob.x) ? -1.0f : 1.0f;
      const float impulsePx = pushDir * std::max(28.0f, o.length * 1.4f) * o.lastSubDt;
      o.prevNodes.back().x -= impulsePx;
      o.prevNodes[OrnamentBody::kRopeNodes - 2].x -= impulsePx * 0.65f;
      o.bobVel = std::clamp(o.bobVel + pushDir * 6.5f, -8.5f, 8.5f);
      o.angVel = o.bobVel;
      m_pendingClink = true;
      outHitOrnament = true;
      snow.EmitPixelBurst(bob, 14, 1.05f, true);
      return true;
    }
    for (size_t k = 1; k + 1 < OrnamentBody::kRopeNodes; ++k) {
      if (glm::length(pos - o.nodes[k]) <= radius + 12.0f) {
        const float pushDir = (pos.x >= o.nodes[k].x) ? -1.0f : 1.0f;
        const float kickPx = pushDir * std::max(20.0f, o.length * 1.1f) * o.lastSubDt;
        o.prevNodes[k].x -= kickPx;
        snow.EmitPixelBurst(o.nodes[k], 8, 0.85f, true);
        return true;
      }
    }
  }
  for (size_t i = 0; i < m_props.size(); ++i) {
    const auto &p = m_props[i];
    const float centerY = p.pos.y + p.size.y * 0.44f;
    if (std::abs(pos.x - p.pos.x) <= p.size.x * 0.38f + radius &&
        std::abs(pos.y - centerY) <= p.size.y * 0.45f + radius) {
      if (i < kMaxPropWobbles) {
        m_propWobbles[i] = 1.0f;
      }
      const bool goldSpark = (p.sprite == WinterSprite::PineTreeA ||
                              p.sprite == WinterSprite::PineTreeB ||
                              p.sprite == WinterSprite::GiftGold);
      snow.EmitPixelBurst(pos, 16, 1.10f, goldSpark);
      return true;
    }
  }
  return false;
}

void WinterDecor::Update(float dt, glm::vec2 mouseFb, glm::vec2 mouseVel,
                         bool mouseValid, bool reducedMotion, float windX) {
  const float cdt = std::clamp(dt, 0.0f, 0.04f);
  if (cdt <= 0.0f) {
    return;
  }
  m_time += cdt;
  for (float &w : m_propWobbles) {
    if (w > 0.0f) {
      w = std::max(0.0f, w - cdt * 1.9f);
    }
  }

  if (reducedMotion) {
    m_windSway = 0.0f;
    for (size_t i = 0; i < m_activeOrnaments; ++i) {
      auto &o = m_ornaments[i];
      if (!o.active) {
        continue;
      }
      const float segLen =
          o.length / static_cast<float>(OrnamentBody::kRopeNodes - 1);
      for (size_t k = 0; k < OrnamentBody::kRopeNodes; ++k) {
        const glm::vec2 pt =
            o.anchor + glm::vec2(0.0f, -segLen * static_cast<float>(k));
        o.nodes[k] = pt;
        o.prevNodes[k] = pt;
      }
      o.angle = 0.0f;
      o.angVel = 0.0f;
      o.bobAngle = 0.0f;
      o.bobVel = 0.0f;
      o.lastBobVx = 0.0f;
    }
    return;
  }

  const float targetSway = std::clamp(windX * 0.00055f, -0.045f, 0.045f);
  m_windSway += (targetSway - m_windSway) * std::min(1.0f, cdt * 2.5f);

  // Flexible multi-link Verlet rope simulation + hinged ornament bob pivot.
  constexpr int kSubsteps = 4;
  constexpr int kConstraintIters = 10;
  const float h = cdt / static_cast<float>(kSubsteps);
  const float mouseSpeed = mouseValid ? glm::length(mouseVel) : 0.0f;

  for (size_t i = 0; i < m_activeOrnaments; ++i) {
    auto &o = m_ornaments[i];
    if (!o.active || !o.initialized) {
      continue;
    }
    const float lenScale = std::max(0.75f, o.length / 56.0f);
    const float segLen =
        o.length / static_cast<float>(OrnamentBody::kRopeNodes - 1);
    const float gravity = 1350.0f * lenScale;
    const float velScale =
        (o.lastSubDt > 1e-5f) ? std::clamp(h / o.lastSubDt, 0.25f, 2.5f) : 1.0f;
    o.lastSubDt = h;

    // 1) Cursor interaction across the flexible string segments & bauble
    if (mouseValid && mouseSpeed > 32.0f) {
      bool clinked = false;
      for (size_t k = 1; k < OrnamentBody::kRopeNodes; ++k) {
        const bool isBob = (k == OrnamentBody::kRopeNodes - 1);
        const glm::vec2 center =
            isBob ? (o.nodes[k] - glm::vec2(0.0f, o.sizePx * 0.42f))
                  : o.nodes[k];
        const float hitR = isBob ? (o.radius + 18.0f) : (16.0f * lenScale);
        const glm::vec2 d = mouseFb - center;
        if (glm::dot(d, d) <= hitR * hitR) {
          const float pushX =
              std::clamp(mouseVel.x, -950.0f * lenScale, 950.0f * lenScale) *
              (isBob ? 0.52f : 0.72f);
          const float pushY =
              std::clamp(mouseVel.y, -480.0f * lenScale, 480.0f * lenScale) *
              (isBob ? 0.25f : 0.35f);
          o.prevNodes[k].x = o.nodes[k].x - pushX * h;
          o.prevNodes[k].y = o.nodes[k].y - pushY * h;
          if (isBob) {
            const float torque =
                std::clamp(mouseVel.x * 0.0045f, -3.5f, 3.5f) * cdt * 24.0f;
            if (!clinked && std::abs(o.bobVel) < 1.1f &&
                std::abs(torque) > 0.22f) {
              m_pendingClink = true;
              clinked = true;
            }
            o.bobVel = std::clamp(o.bobVel + torque, -8.5f, 8.5f);
          }
        }
      }
    }

    // 2) Verlet integration + distance constraints across substeps
    const float cordDrag = std::exp(-1.95f * h);
    const float bobDrag = std::exp(-1.25f * h);
    for (int sub = 0; sub < kSubsteps; ++sub) {
      o.nodes[0] = o.anchor;
      o.prevNodes[0] = o.anchor;
      for (size_t k = 1; k < OrnamentBody::kRopeNodes; ++k) {
        const bool isBob = (k == OrnamentBody::kRopeNodes - 1);
        const float factor = (sub == 0) ? velScale : 1.0f;
        const glm::vec2 vel =
            (o.nodes[k] - o.prevNodes[k]) * factor * (isBob ? bobDrag : cordDrag);
        o.prevNodes[k] = o.nodes[k];

        const float tFrac =
            static_cast<float>(k) / static_cast<float>(OrnamentBody::kRopeNodes - 1);
        const auto fk = static_cast<float>(k);
        const auto fi = static_cast<float>(i);
        // Wind ripples down the cord with subtle wave phase per link
        const float gust =
            windX * (0.45f + 0.55f * std::sin(m_time * 3.1f + fk * 0.72f + fi * 1.9f));
        const float breezeWave =
            std::sin(m_time * 1.65f + fi * 2.1f + fk * 0.55f) * 32.0f * lenScale;
        const float accX =
            (gust * 6.5f + breezeWave) * (0.35f + 0.65f * tFrac) *
            (isBob ? 0.55f : 1.15f);
        o.nodes[k] += vel + glm::vec2(accX, -gravity) * (h * h);
      }

      // Distance constraints: lighter silk cord links yield around heavy bob weight
      for (int iter = 0; iter < kConstraintIters; ++iter) {
        o.nodes[0] = o.anchor;
        for (size_t k = 0; k + 1 < OrnamentBody::kRopeNodes; ++k) {
          glm::vec2 delta = o.nodes[k + 1] - o.nodes[k];
          float dist = glm::length(delta);
          if (dist < 1e-4f) {
            delta = {0.0f, -1.0f};
            dist = 1.0f;
          }
          const float w0 = (k == 0) ? 0.0f : 1.0f;
          const float w1 = (k + 1 == OrnamentBody::kRopeNodes - 1) ? 0.25f : 1.0f;
          const float wSum = w0 + w1;
          const float diff = (dist - segLen) / (dist * wSum);
          o.nodes[k] += delta * (diff * w0);
          o.nodes[k + 1] -= delta * (diff * w1);
        }
        // Keep cord cleanly below ceiling anchor and within bounded swing envelope
        const float maxHoriz = o.length * 0.90f;
        for (size_t k = 1; k < OrnamentBody::kRopeNodes; ++k) {
          const float minDrop = 1.5f * static_cast<float>(k);
          if (o.nodes[k].y > o.anchor.y - minDrop) {
            o.nodes[k].y = o.anchor.y - minDrop;
          }
          o.nodes[k].x =
              std::clamp(o.nodes[k].x, o.anchor.x - maxHoriz, o.anchor.x + maxHoriz);
        }
      }
    }

    // 3) Independent ornament loop pivot follows lower cord tangent + inertia lag
    const glm::vec2 tailSeg =
        o.nodes[OrnamentBody::kRopeNodes - 1] -
        o.nodes[OrnamentBody::kRopeNodes - 2];
    const float cordTangent =
        std::atan2(tailSeg.x, std::max(1.0f, -tailSeg.y));
    const float bobVx =
        (o.nodes.back().x - o.prevNodes.back().x) / std::max(1e-4f, h);
    const float bobAx = std::clamp((bobVx - o.lastBobVx) / std::max(1e-3f, cdt),
                                   -4000.0f, 4000.0f);
    o.lastBobVx = bobVx;
    const float pivotTorque =
        -76.0f * (o.bobAngle - cordTangent * 0.70f) - 4.4f * o.bobVel -
        bobAx * 0.0022f;
    o.bobVel = std::clamp(o.bobVel + pivotTorque * cdt, -8.5f, 8.5f);
    o.bobAngle = std::clamp(o.bobAngle + o.bobVel * cdt, -1.25f, 1.25f);

    const glm::vec2 net = o.nodes.back() - o.anchor;
    o.angle = std::clamp(std::atan2(net.x, std::max(1.0f, -net.y)), -1.25f, 1.25f);
    o.angVel = o.bobVel;
  }
}

void WinterDecor::RenderPropsAndGarlands(const Theme::Canvas &ui,
                                         bool softShadows,
                                         bool reducedMotion) const {
  const bool lightTheme = (Theme::LightBlend() > 0.5f);

  // 1) Festive pixel-art props (Pine trees, gifts, candy canes, wreaths, mistletoe)
  if (ui.renderer.HasWinterAtlas()) {
    for (size_t i = 0; i < m_props.size(); ++i) {
      const auto &p = m_props[i];
      const float wobble =
          (i < kMaxPropWobbles && !reducedMotion)
              ? std::sin(m_propWobbles[i] * 18.0f) * m_propWobbles[i] * 0.09f
              : 0.0f;
      const bool grounded =
          (p.sprite == WinterSprite::PineTreeA ||
           p.sprite == WinterSprite::PineTreeB ||
           p.sprite == WinterSprite::GiftRed ||
           p.sprite == WinterSprite::GiftBlue ||
           p.sprite == WinterSprite::GiftGold ||
           p.sprite == WinterSprite::CandyCane);
      const float sway =
          reducedMotion
              ? 0.0f
              : (m_windSway * (grounded ? 1.0f : 0.45f) +
                 std::sin(m_time * 1.15f + p.phase) * 0.018f + wobble);

      if (softShadows && grounded) {
        DrawDecorSprite(
            ui.renderer, WinterSprite::SnowballLarge,
            {p.pos.x + 1.0f, p.pos.y - 1.0f},
            {p.size.x * 0.72f, std::max(5.0f, p.size.y * 0.08f)}, 0.0f, false,
            Theme::Alpha(Theme::SnowShadow, 0.45f), 0.0f, true);
      }

      // Warm bounce light softly cast onto the snow drift beneath trees
      if ((p.sprite == WinterSprite::PineTreeA ||
           p.sprite == WinterSprite::PineTreeB) &&
          !lightTheme) {
        const float glowPulse =
            reducedMotion ? 0.8f : 0.72f + 0.28f * std::sin(m_time * 2.4f + p.phase);
        const float glowH = p.size.y * 0.14f;
        ui.renderer.DrawRoundedPanel(
            {p.pos.x - p.size.x * 0.42f, p.pos.y - glowH * 0.25f},
            {p.size.x * 0.84f, glowH},
            Theme::Alpha(Theme::HolidayGold, 0.11f * glowPulse),
            glowH * 0.5f, 0.0f, Theme::HolidayGold, ui.projection);
      }

      DrawDecorSprite(ui.renderer, p.sprite, p.pos, p.size, sway, p.flipX);

      if (p.hasTwinkleStar) {
        const float starPulse =
            reducedMotion ? 0.85f
                          : 0.68f + 0.32f * std::sin(m_time * 3.1f + p.phase);
        const glm::vec2 starPos{p.pos.x, p.pos.y + p.size.y * 0.91f};
        const float starSz = p.size.x * 0.34f * (0.94f + 0.08f * starPulse);
        // Subtle circular warm glow fallback + HDR emissive Bloom on C++ TreeStar pixel art
        const float rOuter = starSz * 0.42f;
        ui.renderer.DrawRoundedPanel(
            starPos - glm::vec2(rOuter), glm::vec2(rOuter * 2.0f),
            Theme::Alpha(Theme::HolidayGold, 0.09f * starPulse), rOuter, 0.0f,
            Theme::HolidayGold, ui.projection);
        DrawDecorSprite(ui.renderer, WinterSprite::TreeStar, starPos,
                        glm::vec2(starSz), reducedMotion ? 0.0f : sway * 0.5f,
                        false, glm::vec4(1.0f), 1.45f * starPulse);
      }
    }
  }

  // 2) Exterior C++ pixel-art fairy-light bulbs & wire garland (shaded + bloomed by SDL_GPU)
  const glm::vec4 wireCol = lightTheme ? glm::vec4(0.18f, 0.24f, 0.38f, 0.88f)
                                       : glm::vec4(0.12f, 0.18f, 0.26f, 0.92f);
  constexpr std::array kBulbSprites{
      WinterSprite::FairyBulbAmber,
      WinterSprite::FairyBulbRed,
      WinterSprite::FairyBulbMint,
      WinterSprite::FairyBulbCyan,
  };
  constexpr std::array kBulbAuraColors{
      glm::vec4(1.00f, 0.80f, 0.34f, 1.0f),
      glm::vec4(0.95f, 0.24f, 0.36f, 1.0f),
      glm::vec4(0.28f, 0.88f, 0.58f, 1.0f),
      glm::vec4(0.44f, 0.82f, 1.00f, 1.0f),
  };

  for (const auto &g : m_garlands) {
    if (!g.active) {
      continue;
    }
    const float halfW = g.boardSize.x * 0.5f;
    const float halfH = g.boardSize.y * 0.5f;
    const float outPad = 14.0f * g.scale;
    const float topY = g.boardCenter.y + halfH + outPad;
    const float leftX = g.boardCenter.x - halfW - outPad;
    const float rightX = g.boardCenter.x + halfW + outPad;

    ui.renderer.BeginBatchQuads();
    constexpr int kTopBulbs = 11;
    glm::vec2 prevPt{};
    for (int i = 0; i < kTopBulbs; ++i) {
      const float u = static_cast<float>(i) / static_cast<float>(kTopBulbs - 1);
      const float x = leftX + (rightX - leftX) * u;
      const float swag = std::abs(std::sin(u * 3.14159f * 3.0f)) * 9.0f * g.scale;
      const glm::vec2 pt{x, topY - swag};
      if (i > 0) {
        const glm::vec2 mid = glm::round((prevPt + pt) * 0.5f);
        const glm::vec2 d = pt - prevPt;
        const float len = glm::length(d);
        const float ang = std::atan2(d.y, d.x);
        glm::mat4 wm = glm::translate(glm::mat4(1.0f), {mid, 0.0f});
        wm = glm::rotate(wm, ang, {0.0f, 0.0f, 1.0f});
        wm = glm::scale(wm, {len + 1.0f, std::max(2.0f, 2.0f * g.scale), 1.0f});
        ui.renderer.AddQuadToBatch(wm, wireCol);
      }
      prevPt = pt;
    }
    ui.renderer.EndBatchQuads();

    const glm::vec2 bulbSize = glm::vec2(10.0f, 14.0f) * std::max(0.85f, g.scale);
    auto drawPixelBulb = [&](glm::vec2 wirePt, size_t idx, float phaseOffset,
                             float hangAngle) {
      const float glow =
          reducedMotion
              ? 0.78f
              : 0.45f + 0.55f * std::sin(m_time * 3.4f + phaseOffset);
      const float auraR = 6.8f * std::max(0.85f, g.scale);
      ui.renderer.DrawRoundedPanel(
          wirePt - glm::vec2(auraR, auraR + bulbSize.y * 0.42f),
          glm::vec2(auraR * 2.0f),
          Theme::Alpha(kBulbAuraColors[idx],
                       (lightTheme ? 0.07f : 0.13f) * glow),
          auraR, 0.0f, kBulbAuraColors[idx], ui.projection);
      if (ui.renderer.HasWinterAtlas()) {
        DrawDecorSprite(ui.renderer, kBulbSprites[idx], wirePt, bulbSize,
                        hangAngle, false, glm::vec4(1.0f), 1.35f * glow);
      }
    };

    for (int side : {-1, 1}) {
      const float sx = (side < 0) ? leftX : rightX;
      for (int j = 0; j < 7; ++j) {
        const float v = static_cast<float>(j) / 6.0f;
        const float y = topY - v * (halfH * 1.15f);
        const float sway =
            std::sin(v * 6.28318f) * 3.5f * g.scale * static_cast<float>(side);
        const float hangAng =
            reducedMotion ? (0.35f * static_cast<float>(side))
                          : (0.42f * static_cast<float>(side) +
                             0.08f * std::sin(m_time * 2.1f + static_cast<float>(j)));
        const auto idx = static_cast<size_t>((j + (side > 0 ? 2 : 0)) % 4);
        drawPixelBulb({sx + sway, y}, idx,
                      static_cast<float>(j) * 1.1f + static_cast<float>(side),
                      hangAng);
      }
    }

    for (int i = 0; i < kTopBulbs; ++i) {
      const float u = static_cast<float>(i) / static_cast<float>(kTopBulbs - 1);
      const float x = leftX + (rightX - leftX) * u;
      const float swag = std::abs(std::sin(u * 3.14159f * 3.0f)) * 9.0f * g.scale;
      const float hangAng =
          reducedMotion ? 0.0f
                        : m_windSway * 1.8f +
                              0.06f * std::sin(m_time * 1.9f + static_cast<float>(i));
      const auto idx = static_cast<size_t>(i) % kBulbSprites.size();
      drawPixelBulb({x, topY - swag}, idx, static_cast<float>(i) * 0.9f, hangAng);
    }
  }
}

void WinterDecor::RenderOrnaments(const Theme::Canvas &ui,
                                  bool softShadows) const {
  if (!ui.renderer.HasWinterAtlas()) {
    return;
  }
  const glm::vec4 cordShadow = Theme::Alpha(Theme::Ink, 0.55f);
  const glm::vec4 cordCol = Theme::Alpha(Theme::HolidayGold, 0.90f);
  const glm::vec4 cordHi = Theme::Alpha(Theme::SnowLit, 0.65f);

  for (size_t i = 0; i < m_activeOrnaments; ++i) {
    const auto &o = m_ornaments[i];
    if (!o.active || !o.initialized) {
      continue;
    }
    const float cordW = std::max(1.8f, o.sizePx * 0.055f);

    // Draw flexible curved multi-segment rope from ceiling anchor to loop knot
    ui.renderer.BeginBatchQuads();
    for (size_t k = 0; k + 1 < OrnamentBody::kRopeNodes; ++k) {
      const glm::vec2 a = o.nodes[k];
      const glm::vec2 b = o.nodes[k + 1];
      const glm::vec2 d = b - a;
      const float segLen = std::max(1.0f, glm::length(d));
      const float ang = std::atan2(d.y, d.x);
      const glm::vec2 mid = (a + b) * 0.5f;

      // Subtle cord shadow rim + warm gold twine thread (+0.8px joint overlap)
      glm::mat4 ms = glm::translate(glm::mat4(1.0f), {mid + glm::vec2(1.0f, -0.5f), 0.0f});
      ms = glm::rotate(ms, ang, {0.0f, 0.0f, 1.0f});
      ms = glm::scale(ms, {segLen + cordW * 0.65f, cordW + 1.2f, 1.0f});
      ui.renderer.AddQuadToBatch(ms, cordShadow);

      glm::mat4 mc = glm::translate(glm::mat4(1.0f), {mid, 0.0f});
      mc = glm::rotate(mc, ang, {0.0f, 0.0f, 1.0f});
      mc = glm::scale(mc, {segLen + cordW * 0.55f, cordW, 1.0f});
      ui.renderer.AddQuadToBatch(mc, cordCol);

      if ((k & 1u) == 0u) {
        glm::mat4 mh = glm::translate(glm::mat4(1.0f), {mid, 0.0f});
        mh = glm::rotate(mh, ang, {0.0f, 0.0f, 1.0f});
        mh = glm::scale(mh, {segLen * 0.55f, std::max(1.0f, cordW * 0.45f), 1.0f});
        ui.renderer.AddQuadToBatch(mh, cordHi);
      }
    }
    // Ceiling hook bead & eyelet knot bead
    const float knotSz = cordW * 2.1f;
    glm::mat4 topKnot = glm::translate(glm::mat4(1.0f), {o.nodes.front(), 0.0f});
    topKnot = glm::scale(topKnot, {knotSz, knotSz, 1.0f});
    ui.renderer.AddQuadToBatch(topKnot, cordCol);
    glm::mat4 botKnot = glm::translate(glm::mat4(1.0f), {o.nodes.back(), 0.0f});
    botKnot = glm::scale(botKnot, {knotSz * 0.9f, knotSz * 0.9f, 1.0f});
    ui.renderer.AddQuadToBatch(botKnot, cordHi);
    ui.renderer.EndBatchQuads();

    // Ornament bauble pivots organically around its brass loop at the rope tip
    const glm::vec2 hookPt = o.nodes.back();
    if (softShadows) {
      DrawDecorSprite(ui.renderer, o.sprite,
                      hookPt + glm::vec2(3.0f, -4.0f),
                      {o.sizePx * 0.88f, o.sizePx * 1.05f}, o.bobAngle, false,
                      Theme::Alpha(Theme::ShadowColor, 0.36f));
    }
    DrawDecorSprite(ui.renderer, o.sprite, hookPt,
                    {o.sizePx * 0.88f, o.sizePx * 1.05f}, o.bobAngle, false);
  }
}

} // namespace Seasonal
