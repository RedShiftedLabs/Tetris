#pragma once

#include "TetrisCell.h"
#include "TextRenderer.h"
#include <algorithm>
#include <string>

namespace Theme {
inline bool ReducedMotion = false;
// Read the same swatches as the cells. Only the surrounding UI uses tints.
using Color = TetrisCell::Color;
constexpr auto Blue = TetrisCell::GetColor(Color::Blue);
constexpr auto Green = TetrisCell::GetColor(Color::DarkGreen);
constexpr auto Lime = TetrisCell::GetColor(Color::Green);
constexpr auto Violet = TetrisCell::GetColor(Color::DarkPink);
constexpr auto Pink = TetrisCell::GetColor(Color::Pink);
constexpr auto Cherry = TetrisCell::GetColor(Color::Cherry);
constexpr auto Red = TetrisCell::GetColor(Color::Red);

constexpr glm::vec4 Ink{0.034f, 0.031f, 0.088f, 1};
constexpr glm::vec4 Surface{0.080f, 0.071f, 0.164f, 1};
constexpr glm::vec4 Raised{0.136f, 0.124f, 0.243f, 1};
constexpr glm::vec4 Edge{0.254f, 0.236f, 0.416f, 1};
constexpr glm::vec4 Muted{0.683f, 0.675f, 0.820f, 1};
constexpr glm::vec4 Paper{0.978f, 0.968f, 1, 1};

inline glm::vec4 Alpha(glm::vec4 color, float alpha) {
  color.a = alpha;
  return color;
}

inline glm::vec4 Tint(glm::vec4 color, float amount) {
  return glm::mix(color, Paper, amount);
}

inline float Fit(glm::vec2 screen, float width, float height) {
  return std::min(screen.x / width, screen.y / height);
}

std::string PaddedNumber(int value, size_t width);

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
              float opacity = 1) const;
  void Background(glm::vec2 screen, bool menu = false, float intensity = 0.0f,
                  float danger = 0.0f, bool kingArena = false) const;
};
} // namespace Theme
