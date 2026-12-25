#pragma once

#include "Renderer.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

class TetrisCell {
public:
  enum class Color : uint8_t {
    Blue = 0,
    DarkGreen,
    Green,
    DarkPink,
    Pink,
    Cherry,
    Red,
    Count
  };

  explicit TetrisCell(float size = 30.0f);

  void DrawAt(Renderer *renderer, int gridX, int gridY, const glm::vec4 &color,
              const glm::vec4 &tint = glm::vec4(1.0f),
              float scale = 1.0f) const;

  void SetSize(float size);
  void SetGridOffset(float offsetX, float offsetY);

  [[nodiscard]] float GetSize() const;
  [[nodiscard]] glm::vec2 GetGridOffsets() const;

  static inline int palette = 0;
  static inline bool crystalMode = false;
  static glm::vec4 PieceColor(Color color);
  static constexpr glm::vec4 GarbageColor() {
    return {0.42f, 0.43f, 0.53f, 1.0f};
  }
  static constexpr glm::vec4 GetColor(Color color) {
    return ColorMap[static_cast<size_t>(color)];
  }

private:
  float m_cellSize;
  float m_gridOffsetX;
  float m_gridOffsetY;

  static constexpr std::array<glm::vec4, static_cast<size_t>(Color::Count)>
      ColorMap = {{
          {0.125f, 0.21875f, 0.921875f, 1.0f},    // Blue
          {0.0f, 0.65625f, 0.0f, 1.0f},           // DarkGreen
          {0.5f, 0.8125f, 0.0625f, 1.0f},         // Green
          {0.734375f, 0.0f, 0.734375f, 1.0f},     // DarkPink
          {0.953125f, 0.46875f, 0.984375f, 1.0f}, // Pink
          {0.890625f, 0.1f, 0.34375f, 1.0f},      // Cherry
          {0.84375f, 0.15625f, 0.0f, 1.0f}        // Red
      }};
};
