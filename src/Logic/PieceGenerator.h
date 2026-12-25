#pragma once
#include "Tetromino.h"
#include <deque>
#include <random>

class PieceGenerator {
public:
  explicit PieceGenerator(uint32_t seed = std::random_device{}());
  TetrominoType getNext();
  [[nodiscard]] TetrominoType peek(size_t ahead = 0) const {
    return m_bag.at(ahead);
  }

private:
  std::deque<TetrominoType> m_bag;
  std::mt19937 m_rng;
  void fillBag();
};
