// Tetromino.cpp
#include "Tetromino.h"
#include <algorithm>
#include <random>

void Tetromino::Draw(Renderer *renderer, const TetrisCell &cell) const {
  if (renderer == nullptr) {
    [[unlikely]] return;
  }

  const glm::vec4 color = TetrisCell::GetColor(GetColor());
  const auto &shapeData = s_shapeData[static_cast<uint8_t>(m_type)][m_rotation];

  // Unroll loop for better performance (only 4 iterations)
  cell.DrawAt(renderer, m_position.x + shapeData[0].x,
              m_position.y + shapeData[0].y, color);
  cell.DrawAt(renderer, m_position.x + shapeData[1].x,
              m_position.y + shapeData[1].y, color);
  cell.DrawAt(renderer, m_position.x + shapeData[2].x,
              m_position.y + shapeData[2].y, color);
  cell.DrawAt(renderer, m_position.x + shapeData[3].x,
              m_position.y + shapeData[3].y, color);
}

std::array<Position, Tetromino::BLOCKS_PER_PIECE>
Tetromino::GetBlockPositions() const {
  std::array<Position, BLOCKS_PER_PIECE> positions;
  const auto &shapeData = s_shapeData[static_cast<uint8_t>(m_type)][m_rotation];

  // Transform using constexpr operator+ for efficiency
  std::transform(
      shapeData.begin(), shapeData.end(), positions.begin(),
      [this](const Position &relativePos) { return m_position + relativePos; });

  return positions;
}

std::array<Position, Tetromino::BLOCKS_PER_PIECE>
Tetromino::GetBlockPositionsForRotation(uint8_t rotation) const {
  std::array<Position, BLOCKS_PER_PIECE> positions;
  const auto &shapeData =
      s_shapeData[static_cast<uint8_t>(m_type)][rotation & 3];

  std::transform(
      shapeData.begin(), shapeData.end(), positions.begin(),
      [this](const Position &relativePos) { return m_position + relativePos; });

  return positions;
}

// Wall kick implementation for SRS (Super Rotation System)
std::array<Position, 5> Tetromino::GetWallKickData(TetrominoType type,
                                                   uint8_t fromRotation,
                                                   uint8_t toRotation) {
  // Simplified wall kick data - you can expand this for full SRS compliance
  if (type == TetrominoType::I) {
    // I-piece has special wall kick rules
    return {{Position(0, 0), Position(-2, 0), Position(1, 0), Position(-2, -1),
             Position(1, 2)}};
  }
  // Standard pieces
  return {{Position(0, 0), Position(-1, 0), Position(-1, 1), Position(0, -2),
           Position(-1, -2)}};
}

// Factory function for random piece generation
inline Tetromino CreateRandomTetromino(int8_t x, int8_t y) {
  static thread_local std::random_device rd;
  static thread_local std::mt19937 gen(rd());
  static thread_local std::uniform_int_distribution<int> dis(
      0, static_cast<int>(TetrominoType::COUNT) - 1);

  return Tetromino(static_cast<TetrominoType>(dis(gen)), x, y);
}