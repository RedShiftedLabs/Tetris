#include "PieceGenerator.h"
#include "GameMode.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>

uint32_t DailySeed() {
  using namespace std::chrono;
  const year_month_day today{floor<days>(system_clock::now())};
  return int(today.year()) * 10000 + unsigned(today.month()) * 100 +
         unsigned(today.day());
}

uint32_t ShiftDailySeed(uint32_t yyyymmdd, int deltaDays) {
  using namespace std::chrono;
  const int y = static_cast<int>(yyyymmdd / 10000);
  const unsigned m = (yyyymmdd / 100) % 100;
  const unsigned d = yyyymmdd % 100;
  const year_month_day ymd{year{y}, month{m}, day{d}};
  if (!ymd.ok()) {
    return DailySeed();
  }
  const sys_days nextDays = sys_days{ymd} + days{deltaDays};
  const year_month_day out{nextDays};
  const year_month_day today{floor<days>(system_clock::now())};
  const year_month_day clamped = (sys_days{out} > sys_days{today}) ? today : out;
  return static_cast<uint32_t>(int(clamped.year()) * 10000 +
                               unsigned(clamped.month()) * 100 +
                               unsigned(clamped.day()));
}

std::string FormatDailyDate(uint32_t yyyymmdd) {
  auto s = std::to_string(yyyymmdd);
  if (s.size() != 8) {
    return "Today";
  }
  return s.substr(0, 4) + "-" + s.substr(4, 2) + "-" + s.substr(6, 2);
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
  for (uint32_t n = static_cast<uint32_t>(pieces.size()); n > 1; --n) {
    uint32_t draw;
    do {
      draw = m_rng();
    } while (draw < (0u - n) % n);
    std::swap(pieces[n - 1], pieces[draw % n]);
  }
  m_bag.insert(m_bag.end(), pieces.begin(), pieces.end());
}
