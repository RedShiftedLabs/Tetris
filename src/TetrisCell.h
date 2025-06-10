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

  // Constructor
  TetrisCell(float size = 30.0f);

  // Draw at grid coordinates
  void DrawAt(Renderer *renderer, int gridX, int gridY,
              const glm::vec4 &color = DefaultColor()) const;

  // Draw at pixel coordinates
  static void DrawAtPixel(Renderer *renderer, float pixelX, float pixelY,
                          float cellSize,
                          const glm::vec4 &color = DefaultColor());

  // Setters
  void SetSize(float size) { m_cellSize = size; }
  void SetGridOffset(float offsetX, float offsetY) {
    m_gridOffsetX = offsetX;
    m_gridOffsetY = offsetY;
  }

  // Getters
  float GetSize() const { return m_cellSize; }

  static constexpr glm::vec4 GetColor(Color color) {
    return ColorMap[static_cast<size_t>(color)];
  }

  static constexpr glm::vec4 DefaultColor() { return GetColor(Color::Blue); }

  glm::vec2 GetGridOffsets() const {
    return glm::vec2(m_gridOffsetX, m_gridOffsetY);
  }

private:
  float m_cellSize = 30.0f;
  float m_gridOffsetX = 0.0f;
  float m_gridOffsetY = 0.0f;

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
