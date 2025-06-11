// Tetromino.cpp
#include "Tetromino.h"
#include <algorithm>
#include <random>

namespace {
constexpr std::array<WallKickTests, 8> JLSTZ_KICKS = {{
    {{{0, 0}, {-1, 0}, {-1, -1}, {0, 2}, {-1, 2}}},
    {{{0, 0}, {+1, 0}, {+1, 1}, {0, -2}, {+1, -2}}},
    {{{0, 0}, {+1, 0}, {+1, 1}, {0, -2}, {+1, -2}}},
    {{{0, 0}, {-1, 0}, {-1, -1}, {0, 2}, {-1, 2}}},
    {{{0, 0}, {+1, 0}, {+1, -1}, {0, 2}, {+1, 2}}},
    {{{0, 0}, {-1, 0}, {-1, 1}, {0, -2}, {-1, -2}}},
    {{{0, 0}, {-1, 0}, {-1, 1}, {0, -2}, {-1, -2}}},
    {{{0, 0}, {+1, 0}, {+1, -1}, {0, 2}, {+1, 2}}},
}};

constexpr std::array<WallKickTests, 8> I_KICKS = {{
    {{{0, 0}, {-2, 0}, {+1, 0}, {-2, 1}, {+1, -2}}},
    {{{0, 0}, {+2, 0}, {-1, 0}, {+2, -1}, {-1, 2}}},
    {{{0, 0}, {-1, 0}, {+2, 0}, {-1, -2}, {+2, 1}}},
    {{{0, 0}, {+1, 0}, {-2, 0}, {+1, 2}, {-2, -1}}},
    {{{0, 0}, {+2, 0}, {-1, 0}, {+2, -1}, {-1, 2}}},
    {{{0, 0}, {-2, 0}, {+1, 0}, {-2, 1}, {+1, -2}}},
    {{{0, 0}, {+1, 0}, {-2, 0}, {+1, 2}, {-2, -1}}},
    {{{0, 0}, {-1, 0}, {+2, 0}, {-1, -2}, {+2, 1}}},
}};
constexpr WallKickTests O_KICKS_SINGLE_TEST = {
    {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}}};

RotationTransition GetTransitionType(uint8_t fromRotation, uint8_t toRotation) {
  if (fromRotation == 0 && toRotation == 1) {
    return RotationTransition::R01;
  }
  if (fromRotation == 1 && toRotation == 0) {
    return RotationTransition::R10;
  }
  if (fromRotation == 1 && toRotation == 2) {
    return RotationTransition::R12;
  }
  if (fromRotation == 2 && toRotation == 1) {
    return RotationTransition::R21;
  }
  if (fromRotation == 2 && toRotation == 3) {
    return RotationTransition::R23;
  }
  if (fromRotation == 3 && toRotation == 2) {
    return RotationTransition::R32;
  }
  if (fromRotation == 3 && toRotation == 0) {
    return RotationTransition::R30;
  }
  if (fromRotation == 0 && toRotation == 3) {
    return RotationTransition::R03;
  }
  return RotationTransition::R01;
}
} // namespace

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

void Tetromino::FillBlockPositions(
    std::array<Position, Tetromino::BLOCKS_PER_PIECE> &positions) const {
  const auto &shapeData = s_shapeData[static_cast<uint8_t>(m_type)][m_rotation];

  // Transform local shape data to world positions based on the piece's pivot
  std::transform(
      shapeData.begin(), shapeData.end(), positions.begin(),
      [this](const Position &relativePos) { return m_position + relativePos; });
}

void Tetromino::FillBlockPositionsForRotation(
    uint8_t rotation,
    std::array<Position, Tetromino::BLOCKS_PER_PIECE> &positions) const {
  const auto &shapeData =
      s_shapeData[static_cast<uint8_t>(m_type)][rotation & 3];

  std::transform(
      shapeData.begin(), shapeData.end(), positions.begin(),
      [this](const Position &relativePos) { return m_position + relativePos; });
}

std::array<Position, 5> Tetromino::GetWallKickData(TetrominoType type,
                                                   uint8_t fromRotation,
                                                   uint8_t toRotation) {
  // O-piece does not kick (or only uses (0,0) test)
  if (type == TetrominoType::O) {
    return O_KICKS_SINGLE_TEST;
  }

  RotationTransition transition = GetTransitionType(fromRotation, toRotation);

  if (type == TetrominoType::I) {
    return I_KICKS[static_cast<uint8_t>(transition)];
  } // J, L, S, Z, T pieces
  return JLSTZ_KICKS[static_cast<uint8_t>(transition)];
}

// Factory function for random piece generation
inline Tetromino CreateRandomTetromino(int8_t x, int8_t y) {
  static thread_local std::random_device rd;
  static thread_local std::mt19937 gen(rd());
  static thread_local std::uniform_int_distribution<int> dis(
      0, static_cast<int>(TetrominoType::COUNT) - 1);

  return Tetromino(static_cast<TetrominoType>(dis(gen)), x, y);
}
