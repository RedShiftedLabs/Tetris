#pragma once

#include "Race.h"
#include <cstdint>
#include <random>

enum class BotDifficulty : uint8_t {
  Novice = 0,
  Easy = 1,
  Normal = 2,
  Hard = 3,
  Master = 4,
  King = 5,
  Count = 6
};

inline const char *BotDifficultyName(BotDifficulty d) {
  switch (d) {
  case BotDifficulty::Novice:
    return "Novice";
  case BotDifficulty::Easy:
    return "Chill";
  case BotDifficulty::Normal:
    return "Solid";
  case BotDifficulty::Hard:
    return "Pro";
  case BotDifficulty::Master:
    return "Ace";
  case BotDifficulty::King:
    return "King";
  case BotDifficulty::Count:
    break;
  }
  return "Novice";
}

class BotPlayer {
public:
  explicit BotPlayer(BotDifficulty difficulty = BotDifficulty::Novice,
                     uint32_t seed = 1337);

  void Reset(uint32_t seed = 1337);
  void SetDifficulty(BotDifficulty difficulty);
  [[nodiscard]] BotDifficulty Difficulty() const { return m_difficulty; }

  RaceFrame Think(const TetrisGame &game, int pendingGarbage, float dt);

private:
  struct Plan {
    bool valid = false;
    bool useHold = false;
    int spawnX = 0;
    int spawnY = 0;
    int rotatedX = 0;
    int targetX = 0;
    uint8_t targetRotation = 0;
    int expectedLines = 0;
  };

  BotDifficulty m_difficulty;
  std::mt19937 m_rng;
  Plan m_plan;

  int m_plannedPieces = -1;
  TetrominoType m_plannedType = TetrominoType::I;
  bool m_plannedCanHold = true;

  float m_thinkTimer = 0.f;
  float m_stepTimer = 0.f;
  int m_lastX = 0;
  uint8_t m_lastRot = 0;
  int m_stuckTicks = 0;

  void BuildPlan(const TetrisGame &game, int pendingGarbage);
  [[nodiscard]] float ThinkDelay() const;
  [[nodiscard]] float StepInterval() const;
};
