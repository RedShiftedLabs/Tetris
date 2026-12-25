#include "TetrisCell.h"

TetrisCell::TetrisCell(float size)
    : m_cellSize(size), m_gridOffsetX(0.0f), m_gridOffsetY(0.0f) {}

void TetrisCell::SetSize(float size) { m_cellSize = size; }

void TetrisCell::SetGridOffset(float offsetX, float offsetY) {
  m_gridOffsetX = offsetX;
  m_gridOffsetY = offsetY;
}

float TetrisCell::GetSize() const { return m_cellSize; }

glm::vec2 TetrisCell::GetGridOffsets() const {
  return {m_gridOffsetX, m_gridOffsetY};
}

void TetrisCell::DrawAt(Renderer *renderer, int gridX, int gridY,
                        const glm::vec4 &color, const glm::vec4 &tint,
                        float scale) const {
  if (renderer == nullptr) {
    return;
  }

  float pixelX =
      m_gridOffsetX + (static_cast<float>(gridX) * m_cellSize) + (m_cellSize * 0.5f);
  float pixelY =
      m_gridOffsetY + (static_cast<float>(gridY) * m_cellSize) + (m_cellSize * 0.5f);
  float drawSize = m_cellSize * 0.9f * scale;

  auto model = glm::mat4(1.0f);
  model = glm::translate(model, glm::vec3(pixelX, pixelY, 0.0f));
  model = glm::scale(model, glm::vec3(drawSize, drawSize, 1.0f));

  const auto textureID = renderer->GetOrCreateBlockTexture(color);

  if (textureID == 0) {
    renderer->DrawQuad(model, color * tint);
  } else {
    renderer->DrawTexturedQuad(model, tint, textureID);
  }

  // Subtle crystalline facet shimmer when Winter Crystal Pieces is active (preserves hue & ghost contrast)
  if (crystalMode && tint.a >= 0.70f) {
    auto rim = glm::translate(
        glm::mat4(1.0f), {pixelX - drawSize * 0.14f, pixelY - drawSize * 0.14f, 0.0f});
    rim = glm::rotate(rim, 0.785398f, {0.0f, 0.0f, 1.0f});
    rim = glm::scale(rim, {drawSize * 0.36f, drawSize * 0.11f, 1.0f});
    renderer->DrawQuad(rim, {0.92f, 0.97f, 1.0f, 0.24f * tint.a});
  }
}
glm::vec4 TetrisCell::PieceColor(Color color) {
  constexpr glm::vec4 ice[]{{.25, .45, .96, 1}, {.08, .6, .56, 1},
                            {.52, .96, .77, 1}, {.53, .3, .94, 1},
                            {.9, .66, 1, 1},    {.24, .79, .96, 1},
                            {.87, .96, 1, 1}};
  // Okabe-Ito palette, with the black swatch omitted on the dark board.
  constexpr glm::vec4 accessible[]{{0, .447, .698, 1},   {0, .62, .45, 1},
                                   {.94, .894, .259, 1}, {.337, .706, .914, 1},
                                   {.8, .475, .655, 1},  {.902, .624, 0, 1},
                                   {.835, .369, 0, 1}};
  auto i = static_cast<size_t>(color);
  if (palette == 1)
    return ice[i];
  if (palette == 2)
    return accessible[i];
  return GetColor(color);
}
