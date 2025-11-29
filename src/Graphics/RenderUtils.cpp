#include "RenderUtils.h"
#include "Renderer.h"
#include "Tetromino.h"
#include "TetrisCell.h"
#include <algorithm>

namespace RenderUtils {

glm::mat4 CreateUIProjection(const glm::vec2 &framebufferSize) {
  return glm::ortho(0.0f, framebufferSize.x, 0.0f, framebufferSize.y);
}

struct PieceBounds {
  float minX, maxX, minY, maxY;
  float width, height;
};

static PieceBounds CalculatePieceBounds(
    const std::array<Position, Tetromino::BLOCKS_PER_PIECE> &positions) {
  PieceBounds bounds{
      static_cast<float>(positions[0].x), static_cast<float>(positions[0].x),
      static_cast<float>(positions[0].y), static_cast<float>(positions[0].y),
      0.0f, 0.0f};

  for (size_t i = 1; i < positions.size(); ++i) {
    const auto &pos = positions[i];
    bounds.minX = std::min(bounds.minX, static_cast<float>(pos.x));
    bounds.maxX = std::max(bounds.maxX, static_cast<float>(pos.x));
    bounds.minY = std::min(bounds.minY, static_cast<float>(pos.y));
    bounds.maxY = std::max(bounds.maxY, static_cast<float>(pos.y));
  }

  bounds.width = bounds.maxX - bounds.minX + 1.0f;
  bounds.height = bounds.maxY - bounds.minY + 1.0f;

  return bounds;
}

void RenderPiecePreview(Renderer *renderer,
                        const Tetromino &piece,
                        const glm::vec2 &panelCenter,
                        float blockSize) {
  const auto color = TetrisCell::GetColor(piece.GetColor());
  GLuint textureID = renderer->GetOrCreateBlockTexture(color);
  
  if (textureID == 0) {
    return;
  }

  // Create a piece at origin to get local positions
  const Tetromino previewPiece(piece.GetType(), 0, 0);
  std::array<Position, Tetromino::BLOCKS_PER_PIECE> localPositions;
  previewPiece.FillBlockPositions(localPositions);
  const auto bounds = CalculatePieceBounds(localPositions);

  // Adjust center slightly down for better visual balance
  const glm::vec2 adjustedCenter = {panelCenter.x, panelCenter.y - 15.0f};

  const float centeringOriginX =
      adjustedCenter.x - (bounds.width * blockSize / 2.0f);
  const float centeringOriginY =
      adjustedCenter.y + (bounds.height * blockSize / 2.0f);

  for (const auto &localPos : localPositions) {
    const float drawSize = blockSize * 0.9f;
    const glm::vec2 blockCenter = {
        centeringOriginX +
            ((static_cast<float>(localPos.x) - bounds.minX + 0.5f) * blockSize),
        centeringOriginY -
            ((static_cast<float>(localPos.y) - bounds.minY + 0.5f) * blockSize)};
    
    glm::mat4 model = glm::mat4(1.0f);
    model = glm::translate(model, glm::vec3(blockCenter, 0.0f));
    model = glm::scale(model, glm::vec3(drawSize, drawSize, 1.0f));
    renderer->DrawTexturedQuad(model, glm::vec4(1.0f), textureID);
  }
}

} // namespace RenderUtils
