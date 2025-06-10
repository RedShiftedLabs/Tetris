// Tetromino.h
#pragma once
#include "TetrisCell.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

enum class TetrominoType : uint8_t { I = 0, O, T, S, Z, J, L, COUNT };

struct Position {
  int8_t x, y; // int8_t is sufficient for Tetris coordinates
  constexpr Position(int8_t x = 0, int8_t y = 0) : x(x), y(y) {}

  constexpr Position operator+(const Position &other) const {
    return Position(x + other.x, y + other.y);
  }
};

class Tetromino {
public:
  static constexpr uint8_t MAX_ROTATIONS = 4;
  static constexpr uint8_t BLOCKS_PER_PIECE = 4;

  // Constructor
  constexpr Tetromino(TetrominoType type, int8_t startX = 0, int8_t startY = 0)
      : m_type(type), m_position(startX, startY), m_rotation(0) {}

  // Core functionality
  void Draw(Renderer *renderer, const TetrisCell &cell) const;
  constexpr void Move(int8_t deltaX, int8_t deltaY) {
    m_position.x += deltaX;
    m_position.y += deltaY;
  }
  constexpr void SetPosition(int8_t x, int8_t y) {
    m_position = Position(x, y);
  }
  constexpr void SetRotation(uint8_t rotation) {
    m_rotation = rotation & 3; // Fast modulo 4 using bitwise AND
  }
  constexpr void Rotate(bool clockwise = true) {
    m_rotation = clockwise ? ((m_rotation + 1) & 3) : ((m_rotation + 3) & 3);
  }

  // Getters
  constexpr TetrominoType GetType() const { return m_type; }
  constexpr Position GetPosition() const { return m_position; }
  constexpr uint8_t GetRotation() const { return m_rotation; }
  constexpr TetrisCell::Color GetColor() const {
    return GetTetrominoColor(m_type);
  }

  // Get current block positions (returns span of 4 positions)
  std::array<Position, BLOCKS_PER_PIECE> GetBlockPositions() const;

  // Get block positions for a specific rotation
  std::array<Position, BLOCKS_PER_PIECE>
  GetBlockPositionsForRotation(uint8_t rotation) const;

  // Static utility functions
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

  // Wall kick data for SRS (Super Rotation System) - optional advanced feature
  static constexpr std::array<Position, 5>
  GetWallKickData(TetrominoType type, uint8_t fromRotation, uint8_t toRotation);

private:
  TetrominoType m_type : 3; // Only need 3 bits for 7 types
  uint8_t m_rotation : 2;   // Only need 2 bits for 4 rotations
  Position m_position;

  // Compact shape data - using bit-packed representation would be even more
  // efficient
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
