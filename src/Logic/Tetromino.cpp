// Tetromino.cpp
#include "Tetromino.h"
#include <algorithm>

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

// SRS+ / TETR.IO 180-degree wall kick tables converted to screen Y-down coords.
constexpr std::array<std::array<Position, 6>, 4> JLSTZ_180_KICKS = {{
    {{{0, 0}, {0, -1}, {+1, -1}, {-1, -1}, {+1, 0}, {-1, 0}}},   // 0 -> 2
    {{{0, 0}, {+1, 0}, {+1, -2}, {+1, -1}, {0, -2}, {0, -1}}},   // 1 -> 3
    {{{0, 0}, {0, +1}, {-1, +1}, {+1, +1}, {-1, 0}, {+1, 0}}},   // 2 -> 0
    {{{0, 0}, {-1, 0}, {-1, -2}, {-1, -1}, {0, -2}, {0, -1}}},   // 3 -> 1
}};

constexpr std::array<std::array<Position, 6>, 4> I_180_KICKS = {{
    {{{0, 0}, {0, -1}, {-1, 0}, {+1, 0}, {-2, 0}, {+2, 0}}},     // 0 -> 2
    {{{0, 0}, {+1, 0}, {0, -1}, {0, +1}, {0, -2}, {0, +2}}},     // 1 -> 3
    {{{0, 0}, {0, +1}, {+1, 0}, {-1, 0}, {+2, 0}, {-2, 0}}},     // 2 -> 0
    {{{0, 0}, {-1, 0}, {0, +1}, {0, -1}, {0, +2}, {0, -2}}},     // 3 -> 1
}};

constexpr std::array<Position, 6> O_180_KICKS = {
    {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}}};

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

  const glm::vec4 color = TetrisCell::PieceColor(GetColor());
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

std::array<Position, 6> Tetromino::Get180WallKickData(TetrominoType type,
                                                      uint8_t fromRotation) {
  if (type == TetrominoType::O) {
    return O_180_KICKS;
  }
  if (type == TetrominoType::I) {
    return I_180_KICKS[fromRotation & 3];
  }
  return JLSTZ_180_KICKS[fromRotation & 3];
}
