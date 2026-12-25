#pragma once

#include "TetrisCell.h"
#include "TextRenderer.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <string>

namespace Theme {

enum class BaseTheme : uint8_t {
  DarkCosmic = 0,
  FrostLight = 1,
};

inline bool ReducedMotion = false;

using Color = TetrisCell::Color;

struct Palette {
  glm::vec4 ink;
  glm::vec4 surface;
  glm::vec4 raised;
  glm::vec4 edge;
  glm::vec4 muted;
  glm::vec4 paper;
  glm::vec4 blue;
  glm::vec4 green;
  glm::vec4 lime;
  glm::vec4 violet;
  glm::vec4 pink;
  glm::vec4 cherry;
  glm::vec4 red;
  glm::vec4 shadow;
  glm::vec4 boardWell;
  glm::vec4 boardBorder;
  glm::vec4 snowLit;
  glm::vec4 snowShadow;
  glm::vec4 holidayGold;
  glm::vec4 evergreen;
  glm::vec4 hollyRed;
};

// Runtime-interpolated semantic colors used by every screen & widget.
inline glm::vec4 Ink{0.034f, 0.031f, 0.088f, 1.0f};
inline glm::vec4 Surface{0.080f, 0.071f, 0.164f, 1.0f};
inline glm::vec4 Raised{0.136f, 0.124f, 0.243f, 1.0f};
inline glm::vec4 Edge{0.254f, 0.236f, 0.416f, 1.0f};
inline glm::vec4 Muted{0.683f, 0.675f, 0.820f, 1.0f};
inline glm::vec4 Paper{0.978f, 0.968f, 1.0f, 1.0f};

inline glm::vec4 Blue = TetrisCell::GetColor(Color::Blue);
inline glm::vec4 Green = TetrisCell::GetColor(Color::DarkGreen);
inline glm::vec4 Lime = TetrisCell::GetColor(Color::Green);
inline glm::vec4 Violet = TetrisCell::GetColor(Color::DarkPink);
inline glm::vec4 Pink = TetrisCell::GetColor(Color::Pink);
inline glm::vec4 Cherry = TetrisCell::GetColor(Color::Cherry);
inline glm::vec4 Red = TetrisCell::GetColor(Color::Red);

inline glm::vec4 ShadowColor{0.034f, 0.031f, 0.088f, 0.80f};
inline glm::vec4 BoardWell{0.028f, 0.025f, 0.075f, 0.94f};
inline glm::vec4 BoardRim{0.254f, 0.236f, 0.416f, 1.0f};
inline glm::vec4 FrostRim{0.580f, 0.820f, 1.000f, 1.0f};
inline glm::vec4 SnowLit{0.965f, 0.982f, 1.000f, 1.0f};
inline glm::vec4 SnowShadow{0.550f, 0.680f, 0.880f, 1.0f};
inline glm::vec4 HolidayGold{1.000f, 0.800f, 0.240f, 1.0f};
inline glm::vec4 Evergreen{0.110f, 0.470f, 0.290f, 1.0f};
inline glm::vec4 HollyRed{0.891f, 0.120f, 0.300f, 1.0f};

void SetTargetTheme(bool frostLight, bool winterActive, bool frostSlateBoard,
                    bool instant = false);
void UpdateTransition(float dt);
[[nodiscard]] float LightBlend();
[[nodiscard]] float WinterBlend();
[[nodiscard]] float BoardLightBlend();

inline glm::vec4 Alpha(glm::vec4 color, float alpha) {
  color.a = alpha;
  return color;
}

inline glm::vec4 Tint(glm::vec4 color, float amount) {
  return glm::mix(color, Paper, amount);
}

[[nodiscard]] inline float SrgbToLinear(float c) {
  return (c <= 0.04045f) ? (c / 12.92f)
                         : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

[[nodiscard]] inline float RelativeLuminance(glm::vec4 c) {
  return 0.2126f * SrgbToLinear(c.r) + 0.7152f * SrgbToLinear(c.g) +
         0.0722f * SrgbToLinear(c.b);
}

[[nodiscard]] inline glm::vec4 OnAccent(glm::vec4 bg) {
  constexpr glm::vec4 kDarkInk{0.045f, 0.075f, 0.160f, 1.0f};
  constexpr glm::vec4 kCrispWhite{0.985f, 0.992f, 1.000f, 1.0f};
  const float lBg = RelativeLuminance(bg);
  const float lDark = RelativeLuminance(kDarkInk);
  const float lWhite = RelativeLuminance(kCrispWhite);
  const float cDark = (std::max(lBg, lDark) + 0.05f) / (std::min(lBg, lDark) + 0.05f);
  const float cWhite =
      (std::max(lBg, lWhite) + 0.05f) / (std::min(lBg, lWhite) + 0.05f);
  return (cDark >= cWhite) ? kDarkInk : kCrispWhite;
}

inline float Fit(glm::vec2 screen, float width, float height) {
  return std::min(screen.x / width, screen.y / height);
}

std::string PaddedNumber(int value, size_t width);
glm::mat4 ModalPopProjection(glm::mat4 baseProj, glm::vec2 center, float t);

// Coordinates are framebuffer pixels, measured from the bottom left.
// Panels, icons and labels share a center point for layout and hit testing.
struct Canvas {
  Renderer &renderer;
  TextRenderer &fonts;
  glm::mat4 projection;

  void Rect(glm::vec2 center, glm::vec2 size, glm::vec4 color) const;
  void Panel(glm::vec2 center, glm::vec2 size, float scale,
             glm::vec4 fill = Alpha(Surface, 0.90f),
             glm::vec4 border = Edge) const;
  void Pill(glm::vec2 center, glm::vec2 size, const std::string &text,
            float scale, glm::vec4 accent, glm::vec4 textColor = Paper) const;
  void Label(const std::string &text, glm::vec2 center, float height,
             glm::vec4 color = Paper, const char *font = "Title",
             float maxWidth = 0, float alignment = 0.5f) const;
  void Icon(const std::string &icon, glm::vec2 center, float height,
            glm::vec4 color) const;
  void Key(const std::string &key, glm::vec2 center, float width, float scale,
           bool icon = false) const;
  void Meter(glm::vec2 center, glm::vec2 size, int value,
             glm::vec4 color) const;
  void Logo(glm::vec2 center, float width) const;
  void Dialog(glm::vec2 screen, glm::vec2 size, float scale,
              float opacity = 1, bool drawBackdrop = true) const;
  void Background(glm::vec2 screen, bool menu = false, float intensity = 0.0f,
                  float danger = 0.0f, bool kingArena = false) const;
};

} // namespace Theme
