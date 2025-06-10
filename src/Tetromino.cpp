// Tetromino.cpp
#include "Tetromino.h"

// Define all tetromino shapes and their rotations
// Each shape has 4 rotations, each rotation has 4 block positions
const std::array<std::array<std::array<Position, Tetromino::BLOCKS_PER_PIECE>,
                            Tetromino::MAX_ROTATIONS>,
                 8>
    Tetromino::s_shapeData = {
        {// Empty (index 0, unused)
         {{{{Position(0, 0), Position(0, 0), Position(0, 0), Position(0, 0)}},
           {{Position(0, 0), Position(0, 0), Position(0, 0), Position(0, 0)}},
           {{Position(0, 0), Position(0, 0), Position(0, 0), Position(0, 0)}},
           {{Position(0, 0), Position(0, 0), Position(0, 0), Position(0, 0)}}}},

         // I-piece (index 1)
         {{
             {{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(2, 0)}}, // Horizontal
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(0, 2)}}, // Vertical
             {{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(2, 0)}}, // Horizontal
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(0, 2)}} // Vertical
         }},

         // O-piece (index 2)
         {{{{Position(0, 0), Position(1, 0), Position(0, 1), Position(1, 1)}},
           {{Position(0, 0), Position(1, 0), Position(0, 1), Position(1, 1)}},
           {{Position(0, 0), Position(1, 0), Position(0, 1), Position(1, 1)}},
           {{Position(0, 0), Position(1, 0), Position(0, 1), Position(1, 1)}}}},

         // T-piece (index 3)
         {{
             {{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(0, 1)}}, // T pointing up
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(-1, 0)}}, // T pointing right
             {{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(0, -1)}}, // T pointing down
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(1, 0)}} // T pointing left
         }},

         // S-piece (index 4)
         {{{{Position(-1, 0), Position(0, 0), Position(0, 1), Position(1, 1)}},
           {{Position(0, -1), Position(0, 0), Position(-1, 0),
             Position(-1, 1)}},
           {{Position(-1, -1), Position(0, -1), Position(0, 0),
             Position(1, 0)}},
           {{Position(1, -1), Position(1, 0), Position(0, 0),
             Position(0, 1)}}}},

         // Z-piece (index 5)
         {{{{Position(-1, 1), Position(0, 1), Position(0, 0), Position(1, 0)}},
           {{Position(-1, -1), Position(-1, 0), Position(0, 0),
             Position(0, 1)}},
           {{Position(-1, 0), Position(0, 0), Position(0, -1),
             Position(1, -1)}},
           {{Position(0, -1), Position(0, 0), Position(1, 0),
             Position(1, 1)}}}},

         // J-piece (index 6)
         {{{{Position(-1, 0), Position(0, 0), Position(1, 0), Position(-1, 1)}},
           {{Position(0, -1), Position(0, 0), Position(0, 1),
             Position(-1, -1)}},
           {{Position(-1, 0), Position(0, 0), Position(1, 0), Position(1, -1)}},
           {{Position(0, -1), Position(0, 0), Position(0, 1),
             Position(1, 1)}}}},

         // L-piece (index 7)
         {{{{Position(-1, 0), Position(0, 0), Position(1, 0), Position(1, 1)}},
           {{Position(0, -1), Position(0, 0), Position(0, 1), Position(-1, 1)}},
           {{Position(-1, -1), Position(-1, 0), Position(0, 0),
             Position(1, 0)}},
           {{Position(0, -1), Position(0, 0), Position(0, 1),
             Position(1, -1)}}}}}};

Tetromino::Tetromino(TetrominoType type, int startX, int startY)
    : m_type(type), m_position(startX, startY), m_rotation(0) {}

void Tetromino::Draw(Renderer *renderer, const TetrisCell &cell) const {
  if (renderer == nullptr) {
    return;
  }

  glm::vec4 color = TetrisCell::GetColor(GetColor());
  auto blockPositions = GetBlockPositions();

  for (const auto &pos : blockPositions) {
    cell.DrawAt(renderer, pos.x, pos.y, color);
  }
}

void Tetromino::Move(int deltaX, int deltaY) {
  m_position.x += deltaX;
  m_position.y += deltaY;
}

void Tetromino::SetPosition(int x, int y) {
  m_position.x = x;
  m_position.y = y;
}

bool Tetromino::Rotate(bool clockwise) {
  int newRotation = m_rotation;
  if (clockwise) {
    newRotation = (m_rotation + 1) % MAX_ROTATIONS;
  } else {
    newRotation = (m_rotation - 1 + MAX_ROTATIONS) % MAX_ROTATIONS;
  }

  // You would typically check for collision here before applying rotation
  // For now, we'll just apply it directly
  m_rotation = newRotation;
  return true;
}

std::vector<Position> Tetromino::GetBlockPositions() const {
  std::vector<Position> positions;
  positions.reserve(BLOCKS_PER_PIECE);

  const auto &shapeRotation = s_shapeData[static_cast<int>(m_type)][m_rotation];

  for (const auto &relativePos : shapeRotation) {
    positions.emplace_back(m_position.x + relativePos.x,
                           m_position.y + relativePos.y);
  }

  return positions;
}

std::vector<Position>
Tetromino::GetBlockPositionsForRotation(int rotation) const {
  std::vector<Position> positions;
  positions.reserve(BLOCKS_PER_PIECE);

  int clampedRotation = rotation % MAX_ROTATIONS;
  const auto &shapeRotation =
      s_shapeData[static_cast<int>(m_type)][clampedRotation];

  for (const auto &relativePos : shapeRotation) {
    positions.emplace_back(m_position.x + relativePos.x,
                           m_position.y + relativePos.y);
  }

  return positions;
}

TetrisCell::Color Tetromino::GetTetrominoColor(TetrominoType type) {
  switch (type) {
  case TetrominoType::I:
    return TetrisCell::Color::Blue;
  case TetrominoType::O:
    return TetrisCell::Color::Red;
  case TetrominoType::T:
    return TetrisCell::Color::Pink;
  case TetrominoType::S:
    return TetrisCell::Color::Green;
  case TetrominoType::Z:
    return TetrisCell::Color::Cherry;
  case TetrominoType::J:
    return TetrisCell::Color::DarkGreen;
  case TetrominoType::L:
    return TetrisCell::Color::DarkPink;
  default:
    return TetrisCell::Color::Blue;
  }
}