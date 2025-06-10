// PieceGenerator.h
#pragma once
#include "Tetromino.h"
#include <queue>
#include <random>

class PieceGenerator {
public:
  PieceGenerator();

  TetrominoType getNext();
  TetrominoType peek(int ahead = 0) const; // Look ahead without consuming

private:
  std::queue<TetrominoType> m_bag;
  std::mt19937 m_rng;

  void fillBag();
  static const std::array<TetrominoType, 7> ALL_PIECES;
};