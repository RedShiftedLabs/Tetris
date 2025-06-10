// PieceGenerator.cpp
#include "PieceGenerator.h"
#include <algorithm>
#include <chrono>

const std::array<TetrominoType, 7> PieceGenerator::ALL_PIECES = {
    TetrominoType::I, TetrominoType::O, TetrominoType::T, TetrominoType::S,
    TetrominoType::Z, TetrominoType::J, TetrominoType::L};

PieceGenerator::PieceGenerator() {
  auto seed =
      std::chrono::high_resolution_clock::now().time_since_epoch().count();
  m_rng.seed(static_cast<unsigned>(seed));
  fillBag();
}

TetrominoType PieceGenerator::getNext() {
  if (m_bag.empty()) {
    fillBag();
  }

  TetrominoType next = m_bag.front();
  m_bag.pop();
  return next;
}

TetrominoType PieceGenerator::peek(int ahead) const {
  if (ahead >= static_cast<int>(m_bag.size())) {
    return TetrominoType::I; // Default fallback
  }

  std::queue<TetrominoType> temp = m_bag;
  for (int i = 0; i < ahead; i++) {
    temp.pop();
  }
  return temp.front();
}

void PieceGenerator::fillBag() {
  std::vector<TetrominoType> pieces(ALL_PIECES.begin(), ALL_PIECES.end());
  std::shuffle(pieces.begin(), pieces.end(), m_rng);

  for (const auto &piece : pieces) {
    m_bag.push(piece);
  }
}