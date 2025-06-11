// TetrisCell.cpp
#include "TetrisCell.h"

TetrisCell::TetrisCell(float size)
    : m_cellSize(size), m_gridOffsetX(0.0f), m_gridOffsetY(0.0f) {}

void TetrisCell::DrawAt(Renderer *renderer, int gridX, int gridY,
                        const glm::vec4 &color) const {
  if (renderer == nullptr) {
    return;
  }

  // Convert grid coordinates to pixel coordinates
  float pixelX = m_gridOffsetX + (gridX * m_cellSize) + (m_cellSize * 0.5f);
  float pixelY = m_gridOffsetY + (gridY * m_cellSize) + (m_cellSize * 0.5f);

  DrawAtPixel(renderer, pixelX, pixelY, m_cellSize, color);
}

void TetrisCell::DrawAtPixel(Renderer *renderer, float pixelX, float pixelY,
                             float cellSize, const glm::vec4 &color) {
  if (renderer == nullptr) {
    return;
  }

  float mainSize = cellSize * 0.9f;

  renderer->DrawQuad(glm::vec3(pixelX, pixelY, 0.0f),
                     glm::vec2(mainSize, mainSize), color);

  float highlightSize = mainSize / 7.0f;
  float alpha = color.a * 2;

  renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 3),
                               pixelY - (highlightSize * 3), 0.0f),
                     glm::vec2(highlightSize, highlightSize),
                     glm::vec4(1.0f) * alpha);
  renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 2),
                               pixelY - (highlightSize * 2), 0.0f),
                     glm::vec2(highlightSize, highlightSize),
                     glm::vec4(1.0f) * alpha);
  renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 2),
                               pixelY - (highlightSize * 1), 0.0f),
                     glm::vec2(highlightSize, highlightSize),
                     glm::vec4(1.0f) * alpha);
  renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 1),
                               pixelY - (highlightSize * 2), 0.0f),
                     glm::vec2(highlightSize, highlightSize),
                     glm::vec4(1.0f) * alpha);
}
