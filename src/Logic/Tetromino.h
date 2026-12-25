// Tetromino.h
#pragma once
#include "TetrisCell.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

enum class TetrominoType : uint8_t { I = 0, O, T, S, Z, J, L, COUNT };

struct Position {
  int8_t x, y;
  constexpr Position(int8_t x = 0, int8_t y = 0) : x(x), y(y) {}

  constexpr Position operator+(const Position &other) const {
    return {static_cast<int8_t>(x + other.x), static_cast<int8_t>(y + other.y)};
  }
};

using WallKickTests = std::array<Position, 5>;

enum class RotationTransition : uint8_t {
  R01 = 0,
  R10,
  R12,
  R21,
  R23,
  R32,
  R30,
  R03,
  COUNT
};

class Tetromino {
public:
  static constexpr uint8_t MAX_ROTATIONS = 4;
  static constexpr uint8_t BLOCKS_PER_PIECE = 4;

  constexpr Tetromino(TetrominoType type, int8_t startX = 0, int8_t startY = 0)
      : m_type(type), m_rotation(0), m_position(startX, startY) {}

  void Draw(Renderer *renderer, const TetrisCell &cell) const;
  constexpr void Move(int8_t deltaX, int8_t deltaY) {
    m_position.x = static_cast<int8_t>(m_position.x + deltaX);
    m_position.y = static_cast<int8_t>(m_position.y + deltaY);
  }
  constexpr void SetPosition(int8_t x, int8_t y) {
    m_position = Position(x, y);
  }
  constexpr void SetRotation(uint8_t rotation) { m_rotation = rotation & 3; }
  constexpr void Rotate(bool clockwise = true) {
    m_rotation = clockwise ? ((m_rotation + 1) & 3) : ((m_rotation + 3) & 3);
  }

  [[nodiscard]] constexpr TetrominoType GetType() const { return m_type; }
  [[nodiscard]] constexpr Position GetPosition() const { return m_position; }
  [[nodiscard]] constexpr uint8_t GetRotation() const { return m_rotation; }
  [[nodiscard]] constexpr int8_t GetX() const { return m_position.x; }
  [[nodiscard]] constexpr int8_t GetY() const { return m_position.y; }

  [[nodiscard]] constexpr TetrisCell::Color GetColor() const {
    return GetTetrominoColor(m_type);
  }

  [[nodiscard]] const std::array<Position, BLOCKS_PER_PIECE> &
  GetBlocks() const {
    return GetShapeData(m_type, m_rotation);
  }

  void
  FillBlockPositions(std::array<Position, BLOCKS_PER_PIECE> &positions) const;
  void FillBlockPositionsForRotation(
      uint8_t rotation,
      std::array<Position, BLOCKS_PER_PIECE> &positions) const;

  static constexpr TetrisCell::Color GetTetrominoColor(TetrominoType type) {
    constexpr std::array<TetrisCell::Color,
                         static_cast<uint8_t>(TetrominoType::COUNT)>
        colorMap = {{
            TetrisCell::Color::Blue,      // I
            TetrisCell::Color::Red,       // O
            TetrisCell::Color::Pink,      // T
            TetrisCell::Color::Green,     // S
            TetrisCell::Color::Cherry,    // Z
            TetrisCell::Color::DarkGreen, // J
            TetrisCell::Color::DarkPink   // L
        }};
    return colorMap[static_cast<uint8_t>(type)];
  }

  static constexpr const std::array<Position, BLOCKS_PER_PIECE> &
  GetShapeData(TetrominoType type, uint8_t rotation) {
    return s_shapeData[static_cast<uint8_t>(type)][rotation & 3];
  }

  // Wall kick data for SRS (Super Rotation System) - advanced feature
  static std::array<Position, 5>
  GetWallKickData(TetrominoType type, uint8_t fromRotation, uint8_t toRotation);
  static std::array<Position, 6>
  Get180WallKickData(TetrominoType type, uint8_t fromRotation);

private:
  TetrominoType m_type : 3; // Only need 3 bits for 7 types
  uint8_t m_rotation : 2;   // Only need 2 bits for 4 rotations
  Position m_position;

  static constexpr std::array<
      std::array<std::array<Position, BLOCKS_PER_PIECE>, MAX_ROTATIONS>,
      static_cast<uint8_t>(TetrominoType::COUNT)>
      s_shapeData = {
          {// I-piece
           {{{{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(2, 0)}},
             {{Position(1, -1), Position(1, 0), Position(1, 1),
               Position(1, 2)}},
             {{Position(-1, 1), Position(0, 1), Position(1, 1),
               Position(2, 1)}},
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(0, 2)}}}},

           // O-piece
           {{{{Position(0, 0), Position(1, 0), Position(0, 1), Position(1, 1)}},
             {{Position(0, 0), Position(1, 0), Position(0, 1), Position(1, 1)}},
             {{Position(0, 0), Position(1, 0), Position(0, 1), Position(1, 1)}},
             {{Position(0, 0), Position(1, 0), Position(0, 1),
               Position(1, 1)}}}},

           // T-piece
           {{{{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(0, 1)}},
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(-1, 0)}},
             {{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(0, -1)}},
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(1, 0)}}}},

           // S-piece
           {{{{Position(-1, 0), Position(0, 0), Position(0, -1),
               Position(1, -1)}},
             {{Position(0, -1), Position(0, 0), Position(1, 0),
               Position(1, 1)}},
             {{Position(-1, 1), Position(0, 1), Position(0, 0),
               Position(1, 0)}},
             {{Position(-1, -1), Position(-1, 0), Position(0, 0),
               Position(0, 1)}}}},

           // Z-piece
           {{{{Position(-1, -1), Position(0, -1), Position(0, 0),
               Position(1, 0)}},
             {{Position(1, -1), Position(1, 0), Position(0, 0),
               Position(0, 1)}},
             {{Position(-1, 0), Position(0, 0), Position(0, 1),
               Position(1, 1)}},
             {{Position(0, -1), Position(0, 0), Position(-1, 0),
               Position(-1, 1)}}}},

           // J-piece
           {{{{Position(-1, -1), Position(-1, 0), Position(0, 0),
               Position(1, 0)}},
             {{Position(0, -1), Position(1, -1), Position(0, 0),
               Position(0, 1)}},
             {{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(1, 1)}},
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(-1, 1)}}}},

           // L-piece
           {{{{Position(-1, 0), Position(0, 0), Position(1, 0),
               Position(1, -1)}},
             {{Position(0, -1), Position(0, 0), Position(0, 1),
               Position(1, 1)}},
             {{Position(-1, 1), Position(-1, 0), Position(0, 0),
               Position(1, 0)}},
             {{Position(-1, -1), Position(0, -1), Position(0, 0),
               Position(0, 1)}}}}}};
};
