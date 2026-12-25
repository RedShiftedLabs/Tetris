#pragma once

#include "Seasonal/WinterAtlasData.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <initializer_list>
#include <string_view>
#include <vector>

namespace Seasonal::PixelKit {

  struct PxColor {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;
    uint8_t emissive = 0;
    uint8_t tone = 128;
    uint8_t shade = 128;
  };

  constexpr PxColor RGBA(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255,
                         uint8_t emissive = 0, uint8_t tone = 128,
                         uint8_t shade = 128) {
    return {r, g, b, a, emissive, tone, shade};
  }

// Unified modern pixel-art winter color palette (crisp colored ink outlines & cohesive ramps)
  namespace Pal {
    inline constexpr PxColor kNone = RGBA(0, 0, 0, 0);

// Rich chromatic outlines (never flat harsh black)
    inline constexpr PxColor kInkNight = RGBA(20, 24, 52, 255, 0, 32, 48);
    inline constexpr PxColor kInkPine = RGBA(14, 42, 34, 255, 0, 32, 48);
    inline constexpr PxColor kInkWood = RGBA(62, 30, 20, 255, 0, 32, 48);
    inline constexpr PxColor kInkCrimson = RGBA(92, 16, 32, 255, 0, 32, 48);
    inline constexpr PxColor kInkGold = RGBA(102, 56, 12, 255, 0, 48, 56);
    inline constexpr PxColor kInkIce = RGBA(44, 74, 124, 255, 0, 40, 52);

// Snow & frosty trim
    inline constexpr PxColor kSnowHi = RGBA(252, 254, 255, 255, 0, 224, 220);
    inline constexpr PxColor kSnowMid = RGBA(226, 238, 252, 255, 0, 148, 168);
    inline constexpr PxColor kSnowShd = RGBA(176, 202, 238, 255, 0, 96, 86);
    inline constexpr PxColor kSnowDeep = RGBA(132, 164, 212, 255, 0, 64, 54);

// Festive crimson & holly
    inline constexpr PxColor kRedHi = RGBA(252, 108, 114, 255, 0, 212, 206);
    inline constexpr PxColor kRedMid = RGBA(222, 44, 68, 255, 0, 142, 152);
    inline constexpr PxColor kRedShd = RGBA(152, 22, 48, 255, 0, 82, 74);

// Evergreen needles & peppermint leaves
    inline constexpr PxColor kPineHi = RGBA(86, 202, 126, 255, 0, 208, 204);
    inline constexpr PxColor kPineMid = RGBA(42, 148, 88, 255, 0, 136, 148);
    inline constexpr PxColor kPineShd = RGBA(22, 92, 60, 255, 0, 76, 72);

// Cool mint / cyan scarves & jackets
    inline constexpr PxColor kMintHi = RGBA(132, 240, 204, 255, 0, 210, 204);
    inline constexpr PxColor kMintMid = RGBA(58, 194, 156, 255, 0, 140, 150);
    inline constexpr PxColor kMintShd = RGBA(32, 132, 110, 255, 0, 80, 74);

// Ice & sky parka blue
    inline constexpr PxColor kBlueHi = RGBA(124, 214, 255, 255, 0, 214, 208);
    inline constexpr PxColor kBlueMid = RGBA(58, 144, 232, 255, 0, 142, 152);
    inline constexpr PxColor kBlueShd = RGBA(36, 86, 168, 255, 0, 80, 74);

// Cozy rose pink
    inline constexpr PxColor kPinkHi = RGBA(255, 164, 208, 255, 0, 210, 204);
    inline constexpr PxColor kPinkMid = RGBA(232, 92, 162, 255, 0, 140, 148);
    inline constexpr PxColor kPinkShd = RGBA(162, 46, 108, 255, 0, 80, 72);

// Gold & brass
    inline constexpr PxColor kGoldHi = RGBA(255, 242, 144, 255, 110, 230, 224);
    inline constexpr PxColor kGoldMid = RGBA(246, 186, 52, 255, 55, 156, 164);
    inline constexpr PxColor kGoldShd = RGBA(182, 114, 22, 255, 0, 84, 76);

// Carrot orange & amber plow
    inline constexpr PxColor kOrangeHi = RGBA(255, 178, 72, 255, 0, 212, 206);
    inline constexpr PxColor kOrangeMid = RGBA(242, 116, 34, 255, 0, 142, 152);
    inline constexpr PxColor kOrangeShd = RGBA(182, 66, 20, 255, 0, 82, 72);

// Skin, blush, deer fur, wood bark
    inline constexpr PxColor kSkinHi = RGBA(255, 220, 190, 255, 0, 198, 194);
    inline constexpr PxColor kSkinMid = RGBA(236, 176, 142, 255, 0, 138, 144);
    inline constexpr PxColor kCheek = RGBA(246, 130, 138, 255, 0, 156, 160);
    inline constexpr PxColor kFurHi = RGBA(202, 142, 90, 255, 0, 196, 192);
    inline constexpr PxColor kFurMid = RGBA(156, 98, 56, 255, 0, 136, 146);
    inline constexpr PxColor kFurShd = RGBA(106, 62, 34, 255, 0, 78, 70);
    inline constexpr PxColor kCream = RGBA(244, 226, 196, 255, 0, 176, 182);
    inline constexpr PxColor kBarkHi = RGBA(142, 96, 64, 255, 0, 172, 170);
    inline constexpr PxColor kBarkMid = RGBA(104, 66, 42, 255, 0, 128, 136);
    inline constexpr PxColor kBarkShd = RGBA(72, 42, 28, 255, 0, 72, 68);

// Steel, windshield, coal & dark navy
    inline constexpr PxColor kSteelHi = RGBA(218, 232, 248, 255, 0, 220, 214);
    inline constexpr PxColor kSteelMid = RGBA(148, 168, 198, 255, 0, 144, 152);
    inline constexpr PxColor kSteelShd = RGBA(86, 104, 136, 255, 0, 82, 74);
    inline constexpr PxColor kGlassHi = RGBA(194, 240, 255, 255, 45, 224, 212);
    inline constexpr PxColor kGlassMid = RGBA(98, 174, 224, 255, 0, 140, 148);
    inline constexpr PxColor kGlassShd = RGBA(54, 106, 164, 255, 0, 84, 78);
    inline constexpr PxColor kCoalHi = RGBA(98, 106, 134, 255, 0, 184, 180);
    inline constexpr PxColor kCoalMid = RGBA(56, 62, 86, 255, 0, 128, 132);
    inline constexpr PxColor kCoalShd = RGBA(32, 36, 56, 255, 0, 66, 62);
    inline constexpr PxColor kNavyHi = RGBA(72, 92, 142, 255, 0, 186, 182);
    inline constexpr PxColor kNavyMid = RGBA(42, 56, 94, 255, 0, 128, 132);
    inline constexpr PxColor kNavyShd = RGBA(24, 32, 62, 255, 0, 72, 66);
    inline constexpr PxColor kPenguinNavy = RGBA(36, 50, 84, 255, 0, 128, 132);
    inline constexpr PxColor kOrangeBeak = RGBA(252, 162, 44, 255, 0, 212, 204);

// High-emissive Christmas bulbs, beacons & stars
    inline constexpr PxColor kGlowAmber = RGBA(255, 226, 114, 255, 255, 240, 240);
    inline constexpr PxColor kGlowRed = RGBA(255, 84, 112, 255, 245, 232, 232);
    inline constexpr PxColor kGlowMint = RGBA(104, 252, 184, 255, 240, 232, 232);
    inline constexpr PxColor kGlowCyan = RGBA(126, 232, 255, 255, 240, 232, 232);
    inline constexpr PxColor kGlowWhite = RGBA(255, 252, 232, 255, 255, 255, 255);
  } // namespace Pal

  struct LegendEntry {
    char sym = '\0';
    PxColor col{};
  };

  struct PixelCanvas {
    int w = 0;
    int h = 0;
    glm::vec2 pivot{0.5f, 0.5f};
    std::vector<PxColor> px;

    PixelCanvas() = default;
    PixelCanvas(int width, int height, glm::vec2 piv = {0.5f, 0.5f})
      : w(width), h(height), pivot(piv),
        px(static_cast<size_t>(width) * height, Pal::kNone) {}

    void Set(int x, int y, PxColor c) {
      if (x >= 0 && x < w && y >= 0 && y < h) {
        px[static_cast<size_t>(y) * w + x] = c;
      }
    }

    [[nodiscard]] PxColor Get(int x, int y) const {
      if (x >= 0 && x < w && y >= 0 && y < h) {
        return px[static_cast<size_t>(y) * w + x];
      }
      return Pal::kNone;
    }

    void FillRect(int x, int y, int rw, int rh, PxColor c) {
      for (int py = y; py < y + rh; ++py) {
        for (int pxX = x; pxX < x + rw; ++pxX) {
          Set(pxX, py, c);
        }
      }
    }

    void PaintRows(int ox, int oy, std::initializer_list<const char *> rows,
                   std::initializer_list<LegendEntry> legend) {
      int ry = 0;
      for (const char *row : rows) {
        if (!row) {
          ++ry;
          continue;
        }
        const std::string_view sv(row);
        for (int rx = 0; rx < static_cast<int>(sv.size()); ++rx) {
          const char ch = sv[static_cast<size_t>(rx)];
          if (ch == '.' || ch == ' ') {
            continue;
          }
          for (const auto &entry : legend) {
            if (entry.sym == ch) {
              Set(ox + rx, oy + ry, entry.col);
              break;
            }
          }
        }
        ++ry;
      }
    }

    void FillSteppedSphere(float cx, float cy, float radius, PxColor hi,
                           PxColor mid, PxColor shd, PxColor deep,
                           PxColor outlineCol) {
      const float rSq = radius * radius;
      for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
          const float dx = (static_cast<float>(x) + 0.5f) - cx;
          const float dy = (static_cast<float>(y) + 0.5f) - cy;
          const float d2 = dx * dx + dy * dy;
          if (d2 > rSq) {
            continue;
          }
          const float nx = dx / std::max(1.0f, radius);
          const float ny = dy / std::max(1.0f, radius);
          // Upper-left crisp studio lighting + ordered 2x2 Bayer checkerboard dither
          const float light = -0.45f * nx - 0.55f * ny + 0.50f;
          const float dither = (((x ^ y) & 1) ? 0.06f : -0.06f) +
                               ((y & 1) ? 0.03f : -0.03f);
          const float v = light + dither;
          if (v >= 0.72f) {
            Set(x, y, hi);
          } else if (v >= 0.42f) {
            Set(x, y, mid);
          } else if (v >= 0.16f) {
            Set(x, y, shd);
          } else {
            Set(x, y, deep);
          }
        }
      }
      ApplyOutline(outlineCol);
    }

    // Adds a crisp 4-connected modern pixel-art outline around existing opaque pixels
    void ApplyOutline(PxColor outlineCol) {
      std::vector<PxColor> out = px;
      auto opaque = [&](int x, int y) {
        return x >= 0 && x < w && y >= 0 && y < h &&
               px[static_cast<size_t>(y) * w + x].a > 128;
      };
      for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
          if (opaque(x, y)) {
            continue;
          }
          if (opaque(x - 1, y) || opaque(x + 1, y) || opaque(x, y - 1) ||
              opaque(x, y + 1)) {
            out[static_cast<size_t>(y) * w + x] = outlineCol;
          }
        }
      }
      px = std::move(out);
    }
  };

  using SpriteCanvasList =
    std::array<PixelCanvas, static_cast<size_t>(WinterSprite::Count)>;

  void BuildPropAndPlowPixelSprites(SpriteCanvasList &out);
  void BuildAccessoryAndEmotePixelSprites(SpriteCanvasList &out);

} // namespace Seasonal::PixelKit
