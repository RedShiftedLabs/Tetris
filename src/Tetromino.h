// Tetromino.h
#pragma once
#include "TetrisCell.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

enum class TetrominoType : uint8_t {
  I = 1,
  O = 2,
  T = 3,
  S = 4,
  Z = 5,
  J = 6,
  L = 7
};

struct Position {
  int x, y;
  Position(int x = 0, int y = 0) : x(x), y(y) {}
};

class Tetromino {
public:
  static constexpr int MAX_ROTATIONS = 4;
  static constexpr int BLOCKS_PER_PIECE = 4;

  // Constructor
  Tetromino(TetrominoType type, int startX = 0, int startY = 0);

  // Core functionality
  void Draw(Renderer *renderer, const TetrisCell &cell) const;
  void Move(int deltaX, int deltaY);
  void SetPosition(int x, int y);
  bool Rotate(bool clockwise = true);

  // Getters
  TetrominoType GetType() const { return m_type; }
  Position GetPosition() const { return m_position; }
  int GetRotation() const { return m_rotation; }
  TetrisCell::Color GetColor() const { return GetTetrominoColor(m_type); }

  // Get current block positions (absolute coordinates)
  std::vector<Position> GetBlockPositions() const;

  // Get block positions for a specific rotation (relative to piece origin)
  std::vector<Position> GetBlockPositionsForRotation(int rotation) const;

private:
  TetrominoType m_type;
  Position m_position;
  int m_rotation; // 0-3

  // Static data for all tetromino shapes
  static const std::array<
      std::array<std::array<Position, BLOCKS_PER_PIECE>, MAX_ROTATIONS>, 8>
      s_shapeData;

  // Color mapping for each tetromino type
  static TetrisCell::Color GetTetrominoColor(TetrominoType type);
};