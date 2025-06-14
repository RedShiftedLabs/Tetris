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
  return glm::vec2(m_gridOffsetX, m_gridOffsetY);
}

void TetrisCell::DrawAt(Renderer *renderer, int gridX, int gridY,
                        const glm::vec4 &color, const glm::vec4 &tint) const {
  if (renderer == nullptr) {
    return;
  }

  float pixelX = m_gridOffsetX + (gridX * m_cellSize) + (m_cellSize * 0.5f);
  float pixelY = m_gridOffsetY + (gridY * m_cellSize) + (m_cellSize * 0.5f);
  float drawSize = m_cellSize * 0.9f;

  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, glm::vec3(pixelX, pixelY, 0.0f));
  model = glm::scale(model, glm::vec3(drawSize, drawSize, 1.0f));

  GLuint textureID = renderer->GetOrCreateBlockTexture(color);

  // FIX: Check for a valid texture ID. If texture creation fails, it returns 0.
  // Using texture ID 0 in a textured draw call causes the "unloadable" error on
  // macOS.
  if (textureID == 0) {
    // Fallback: draw a simple, untextured quad with the desired color.
    renderer->DrawQuad(model, color * tint);
  } else {
    renderer->DrawTexturedQuad(model, tint, textureID);
  }
}