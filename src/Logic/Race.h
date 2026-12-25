#pragma once
#include "Controls.h"
#include <deque>
#include <optional>
#include <random>

struct RaceFrame {
  Controls controls;
  int delay = 150, rate = 50, sdf = 20;
  bool forcePause = false;
  VersusRules rules = VersusRules::Battle;
};

class Race {
public:
  static constexpr float Step = 1.f / 60;
  Race(GameMode mode, uint32_t seed, AudioManager *audio = nullptr,
       int localPlayer = 0, VersusRules rules = VersusRules::Battle);
  void Tick(const RaceFrame &first, const RaceFrame &second);
  [[nodiscard]] TetrisGame &Board(int player) { return m_boards.at(player); }
  [[nodiscard]] const TetrisGame &Board(int player) const {
    return m_boards.at(player);
  }
  [[nodiscard]] bool Paused() const { return m_paused; }
  [[nodiscard]] int Countdown() const { return (m_countdown + 59) / 60; }
  [[nodiscard]] int Winner() const {
    return m_winner;
  } // -1 playing, 0/1 player, 2 draw
  [[nodiscard]] bool Finished() const { return m_winner != -1; }
  [[nodiscard]] VersusRules Rules() const { return m_rules; }

  [[nodiscard]] int PendingGarbage(int player) const;
  [[nodiscard]] int ReadyGarbage(int player) const;
  [[nodiscard]] int AttacksSent(int player) const {
    return m_attacksSent.at(player);
  }
  [[nodiscard]] int GarbageCanceled(int player) const {
    return m_garbageCanceled.at(player);
  }
  [[nodiscard]] int GarbageReceived(int player) const {
    return m_garbageReceived.at(player);
  }
  [[nodiscard]] const PlaceResult &LastResult(int player) const {
    return m_lastResults.at(player);
  }
  [[nodiscard]] int LastGarbageApplied(int player) const {
    return m_lastGarbageApplied.at(player);
  }
  [[nodiscard]] const std::optional<Tetromino> &LastHardDrop(int player) const {
    return m_lastHardDrops.at(player);
  }
  [[nodiscard]] int LastDropDistance(int player) const {
    return m_lastDropDistances.at(player);
  }

private:
  struct GarbageBatch {
    int lines = 0;
    int delayTicks = 0;
    int holeX = 0;
  };

  GameMode m_mode;
  VersusRules m_rules;
  AudioManager *m_audio;
  int m_localPlayer;
  std::mt19937 m_garbageRng;
  std::array<TetrisGame, 2> m_boards;
  std::array<PlayerInput, 2> m_input{};
  std::array<std::deque<GarbageBatch>, 2> m_garbageQueue{};
  std::array<int, 2> m_attacksSent{};
  std::array<int, 2> m_garbageCanceled{};
  std::array<int, 2> m_garbageReceived{};
  std::array<PlaceResult, 2> m_lastResults{};
  std::array<int, 2> m_lastGarbageApplied{};
  std::array<std::optional<Tetromino>, 2> m_lastHardDrops{};
  std::array<int, 2> m_lastDropDistances{};
  bool m_paused = false;
  int m_countdown = 180, m_winner = -1;
};
