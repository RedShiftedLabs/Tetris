#include "PieceGenerator.h"
#include "GameMode.h"
#include <chrono>

uint32_t DailySeed() {
  using namespace std::chrono;
  const year_month_day today{floor<days>(system_clock::now())};
  return int(today.year()) * 10000 + unsigned(today.month()) * 100 +
         unsigned(today.day());
}

PieceGenerator::PieceGenerator(uint32_t seed) : m_rng(seed) { fillBag(); }

TetrominoType PieceGenerator::getNext() {
  auto next = m_bag.front();
  m_bag.pop_front();
  if (m_bag.size() < 5)
    fillBag();
  return next;
}

void PieceGenerator::fillBag() {
  std::array pieces{TetrominoType::I, TetrominoType::O, TetrominoType::T,
                    TetrominoType::S, TetrominoType::Z, TetrominoType::J,
                    TetrominoType::L};
  // Unlike std::shuffle, this gives identical seeded bags across standard
  // libraries.
  for (uint32_t n = pieces.size(); n > 1; --n) {
    uint32_t draw;
    do {
      draw = m_rng();
    } while (draw < (0u - n) % n);
    std::swap(pieces[n - 1], pieces[draw % n]);
  }
  m_bag.insert(m_bag.end(), pieces.begin(), pieces.end());
}
