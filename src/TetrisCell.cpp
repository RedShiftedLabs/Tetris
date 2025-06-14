// TetrisCell.cpp
#include "TetrisCell.h"

TetrisCell::TetrisCell(float size)
    : m_cellSize(size), m_gridOffsetX(0.0f), m_gridOffsetY(0.0f) {}

void TetrisCell::DrawAt(Renderer *renderer, int gridX, int gridY,
                        const glm::vec4 &color, const glm::vec4 &tint) const {
  if (renderer == nullptr) {
    return;
  }

  // 1. Get the pre-rendered texture for this color.
  GLuint textureID = renderer->GetOrCreateBlockTexture(color);

  // 2. Calculate position and size.
  float pixelX = m_gridOffsetX + (gridX * m_cellSize) + (m_cellSize * 0.5f);
  float pixelY = m_gridOffsetY + (gridY * m_cellSize) + (m_cellSize * 0.5f);
  float drawSize = m_cellSize * 0.9f;

  // 3. Create a transform matrix.
  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, glm::vec3(pixelX, pixelY, 0.0f));
  model = glm::scale(model, glm::vec3(drawSize, drawSize, 1.0f));

  // 4. Draw one single, fast, textured quad.
  renderer->DrawTexturedQuad(model, tint, textureID);
}

// void TetrisCell::DrawAtPixel(Renderer *renderer, float pixelX, float pixelY,
//                              float cellSize, const glm::vec4 &color) {
//   if (renderer == nullptr) {
//     return;
//   }

//   float mainSize = cellSize * 0.9f;

//   renderer->DrawQuad(glm::vec3(pixelX, pixelY, 0.0f),
//                      glm::vec2(mainSize, mainSize), color);

//   float highlightSize = mainSize / 7.0f;
//   float alpha = color.a * 2;

//   renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 3),
//                                pixelY - (highlightSize * 3), 0.0f),
//                      glm::vec2(highlightSize, highlightSize),
//                      glm::vec4(1.0f) * alpha);
//   renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 2),
//                                pixelY - (highlightSize * 2), 0.0f),
//                      glm::vec2(highlightSize, highlightSize),
//                      glm::vec4(1.0f) * alpha);
//   renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 2),
//                                pixelY - (highlightSize * 1), 0.0f),
//                      glm::vec2(highlightSize, highlightSize),
//                      glm::vec4(1.0f) * alpha);
//   renderer->DrawQuad(glm::vec3(pixelX - (highlightSize * 1),
//                                pixelY - (highlightSize * 2), 0.0f),
//                      glm::vec2(highlightSize, highlightSize),
//                      glm::vec4(1.0f) * alpha);
// }

void TetrisCell::DrawAtPixel(Renderer *renderer, float pixelX, float pixelY,
                             float cellSize, const glm::vec4 &color) {
  if (renderer == nullptr) {
    return;
  }
  float mainSize = cellSize * 0.9f;
  renderer->DrawQuad(glm::vec3(pixelX, pixelY, 0.0f),
                     glm::vec2(mainSize, mainSize), color, true, true);
}