#pragma once
#include "Controls.h"

struct RaceFrame {
  Controls controls;
  int delay = 150, rate = 50;
  bool forcePause = false;
};

class Race {
public:
  static constexpr float Step = 1.f / 60;
  Race(GameMode mode, uint32_t seed, AudioManager *audio = nullptr,
       int localPlayer = 0);
  void Tick(const RaceFrame &first, const RaceFrame &second);
  TetrisGame &Board(int player) { return m_boards.at(player); }
  bool Paused() const { return m_paused; }
  int Countdown() const { return (m_countdown + 59) / 60; }
  int Winner() const { return m_winner; } // -1 playing, 0/1 player, 2 draw
  bool Finished() const { return m_winner != -1; }

private:
  std::array<TetrisGame, 2> m_boards;
  std::array<PlayerInput, 2> m_input{};
  bool m_paused = false;
  int m_countdown = 180, m_winner = -1;
};
