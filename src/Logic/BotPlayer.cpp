#include "BotPlayer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace {
using Board = std::array<uint16_t, Grid::ACTUAL_HEIGHT>;
constexpr uint16_t kFullRow = (1u << Grid::WIDTH) - 1u;

Board SnapshotGrid(const Grid &grid) {
  Board b{};
  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    uint16_t row = 0;
    for (int x = 0; x < Grid::WIDTH; ++x) {
      if (!grid.isEmpty(x, y)) {
        row |= static_cast<uint16_t>(1u << x);
      }
    }
    b[y] = row;
  }
  return b;
}

int CountHoles(const Board &board) {
  int holes = 0;
  for (int x = 0; x < Grid::WIDTH; ++x) {
    const auto bit = static_cast<uint16_t>(1u << x);
    bool seen = false;
    for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
      if (board[y] & bit) {
        seen = true;
      } else if (seen) {
        ++holes;
      }
    }
  }
  return holes;
}

bool FitsOn(const Board &board, const Tetromino &piece) {
  return std::ranges::all_of(piece.GetBlocks(), [&](const Position &blk) {
    const int x = piece.GetX() + blk.x;
    const int y = piece.GetY() + blk.y;
    return x >= 0 && x < Grid::WIDTH && y >= 0 && y < Grid::ACTUAL_HEIGHT &&
           (board[y] & static_cast<uint16_t>(1u << x)) == 0;
  });
}

Tetromino SpawnForType(TetrominoType type) {
  int top = 0;
  for (auto block : Tetromino::GetShapeData(type, 0)) {
    top = std::min(top, static_cast<int>(block.y));
  }
  return {type, static_cast<int8_t>(Grid::WIDTH / 2 - 1),
          static_cast<int8_t>(Grid::BUFFER_ZONE - top)};
}

bool RotateWithKicks(const Board &board, Tetromino &piece, bool cw) {
  auto next = piece;
  next.Rotate(cw);
  for (auto offset : Tetromino::GetWallKickData(
           next.GetType(), piece.GetRotation(), next.GetRotation())) {
    auto candidate = next;
    candidate.Move(offset.x, offset.y);
    if (FitsOn(board, candidate)) {
      piece = candidate;
      return true;
    }
  }
  return false;
}

bool Rotate180WithKicks(const Board &board, Tetromino &piece) {
  auto next = piece;
  next.SetRotation((next.GetRotation() + 2) & 3);
  for (auto offset :
       Tetromino::Get180WallKickData(next.GetType(), piece.GetRotation())) {
    auto candidate = next;
    candidate.Move(offset.x, offset.y);
    if (FitsOn(board, candidate)) {
      piece = candidate;
      return true;
    }
  }
  return false;
}

int ComputeAttack(int lines, bool b2b, bool perfect, int comboAfter) {
  if (lines <= 0) {
    return 0;
  }
  constexpr int normal[]{0, 0, 1, 2, 4};
  int attack = normal[std::min(lines, 4)];
  if (b2b) {
    ++attack;
  }
  if (perfect) {
    attack += 5;
  }
  if (comboAfter >= 2) {
    if (comboAfter <= 3) {
      attack += 1;
    } else if (comboAfter <= 5) {
      attack += 2;
    } else if (comboAfter <= 7) {
      attack += 3;
    } else {
      attack += 4;
    }
  }
  return attack;
}

struct Placement {
  int rotatedX = 0;
  int targetX = 0;
  uint8_t targetRot = 0;
  int linesCleared = 0;
  bool perfect = false;
  bool aboveBuffer = false;
  int attack = 0;
  float attackReward = 0.f;
  float boardEval = -1e9f;
  float score = -1e9f;
  Board resultingBoard{};
};

int ClearLinesOnBoard(Board &board, bool &perfectOut) {
  Board next{};
  int writeY = Grid::ACTUAL_HEIGHT - 1;
  int cleared = 0;
  bool hasAny = false;
  for (int y = Grid::ACTUAL_HEIGHT - 1; y >= 0; --y) {
    if (board[y] == kFullRow) {
      ++cleared;
    } else {
      const uint16_t row = board[y];
      next[writeY--] = row;
      if (row != 0) {
        hasAny = true;
      }
    }
  }
  if (cleared > 0) {
    board = next;
  }
  perfectOut = cleared > 0 && !hasAny;
  return cleared;
}

void AnalyzeAndScore(const Board &board, int holesBefore, int linesCleared,
                     bool perfect, bool b2bWasActive, int comboAfter,
                     BotDifficulty diff, int pendingGarbage, int goalLinesLeft,
                     float &boardEvalOut, float &attackRewardOut) {
  std::array<int, Grid::WIDTH> heights{};
  int aggHeight = 0;
  int maxHeight = 0;
  int holes = 0;
  int blockades = 0;
  int rowTransitions = 0;
  int colTransitions = 0;

  for (int x = 0; x < Grid::WIDTH; ++x) {
    const auto bit = static_cast<uint16_t>(1u << x);
    bool foundTop = false;
    int colHoles = 0;
    bool prevFilled = true;
    for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
      const bool filled = (board[y] & bit) != 0;
      if (filled && !foundTop) {
        heights[x] = Grid::ACTUAL_HEIGHT - y;
        aggHeight += heights[x];
        maxHeight = std::max(maxHeight, heights[x]);
        foundTop = true;
      }
      if (foundTop) {
        if (!filled) {
          ++holes;
          ++colHoles;
        } else if (colHoles > 0) {
          blockades += colHoles;
        }
      }
      if (y >= Grid::BUFFER_ZONE && filled != prevFilled) {
        ++colTransitions;
      }
      prevFilled = filled;
    }
    if (!prevFilled) {
      ++colTransitions;
    }
  }

  for (int y = Grid::BUFFER_ZONE; y < Grid::ACTUAL_HEIGHT; ++y) {
    const uint16_t row = board[y];
    bool prevFilled = true;
    for (int x = 0; x < Grid::WIDTH; ++x) {
      const bool filled = (row & static_cast<uint16_t>(1u << x)) != 0;
      if (filled != prevFilled) {
        ++rowTransitions;
      }
      prevFilled = filled;
    }
    if (!prevFilled) {
      ++rowTransitions;
    }
  }

  const bool urgent = maxHeight >= 11 || pendingGarbage >= 3;
  const bool smartWell = (diff >= BotDifficulty::Hard) && !urgent;
  int wellCol = -1;
  if (smartWell) {
    if (diff == BotDifficulty::King) {
      wellCol = (heights[0] <= heights[Grid::WIDTH - 1] && heights[0] + 2 <= heights[1])
                    ? 0
                    : Grid::WIDTH - 1;
    } else if (maxHeight <= 11) {
      wellCol = Grid::WIDTH - 1;
    }
  }

  int bumpiness = 0;
  for (int x = 0; x < Grid::WIDTH - 1; ++x) {
    if (x == wellCol || x + 1 == wellCol) {
      continue;
    }
    bumpiness += std::abs(heights[x] - heights[x + 1]);
  }

  // Count non-well I-piece dependencies (deep 3+ crevices that trap stacks).
  int nonWellCliffs = 0;
  if (diff == BotDifficulty::King) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      if (x == wellCol) {
        continue;
      }
      const int leftDiff =
          (x == 0) ? 99 : std::max(0, heights[x - 1] - heights[x]);
      const int rightDiff =
          (x == Grid::WIDTH - 1) ? 99 : std::max(0, heights[x + 1] - heights[x]);
      if (std::min(leftDiff, rightDiff) >= 3) {
        ++nonWellCliffs;
      }
    }
  }

  float wellBonus = 0.f;
  if (wellCol >= 0) {
    const int neighbor = (wellCol == 0) ? heights[1] : heights[Grid::WIDTH - 2];
    const int wellDepth = std::max(0, neighbor - heights[wellCol]);
    const int idealCap = (diff == BotDifficulty::King) ? 7 : 6;
    wellBonus += static_cast<float>(std::min(wellDepth, idealCap)) *
                 (diff == BotDifficulty::King ? 2.4f : 1.4f);
    if (heights[wellCol] == 0) {
      wellBonus += (diff == BotDifficulty::King ? 5.5f : 3.0f);
    }
  }

  const int holesUncovered =
      linesCleared > 0 ? std::max(0, holesBefore - holes) : 0;
  const int attack =
      ComputeAttack(linesCleared, linesCleared == 4 && b2bWasActive, perfect, comboAfter);

  float clearScore = 0.f;
  if (diff == BotDifficulty::King) {
    if (perfect) {
      clearScore += 440.f;
    }
    if (linesCleared == 4) {
      clearScore += 105.f + (b2bWasActive ? 24.f : 0.f);
    } else if (linesCleared == 3) {
      clearScore += (urgent || pendingGarbage > 0) ? 46.f : 26.f;
      if (b2bWasActive && !urgent) {
        clearScore -= 4.f;
      }
    } else if (linesCleared == 2) {
      clearScore +=
          (urgent || pendingGarbage > 0 || comboAfter >= 2) ? 28.f : 9.f;
      if (b2bWasActive && !urgent && holesUncovered == 0) {
        clearScore -= 5.f;
      }
    } else if (linesCleared == 1) {
      clearScore +=
          (urgent || pendingGarbage > 0 || holesUncovered > 0) ? 16.f : -6.5f;
    }
    clearScore += static_cast<float>(attack) * 15.f +
                  static_cast<float>(holesUncovered) * 24.f;
    if (goalLinesLeft > 0 && goalLinesLeft <= 6 && linesCleared > 0) {
      clearScore += static_cast<float>(linesCleared) * 28.f;
      if (linesCleared >= goalLinesLeft) {
        clearScore += 600.f;
      }
    }
  } else {
    if (linesCleared == 4) {
      clearScore = (diff >= BotDifficulty::Hard) ? 72.f : 42.f;
    } else if (linesCleared == 3) {
      clearScore = urgent ? 34.f : 22.f;
    } else if (linesCleared == 2) {
      clearScore = urgent ? 20.f : 10.f;
    } else if (linesCleared == 1) {
      if (diff >= BotDifficulty::Hard && !urgent) {
        clearScore = -3.5f;
      } else {
        clearScore = urgent ? 11.f : 3.f;
      }
    }
  }

  float dangerPenalty = 0.f;
  if (diff == BotDifficulty::King) {
    if (maxHeight > 12) {
      dangerPenalty = float((maxHeight - 12) * (maxHeight - 12)) * 8.5f;
    }
  } else if (maxHeight > 14) {
    dangerPenalty = float((maxHeight - 14) * (maxHeight - 14)) * 4.5f;
  }

  float holeWeight = 13.5f;
  float heightWeight = 1.05f;
  float bumpWeight = 1.65f;
  float blockadeWeight = 1.35f;
  float transWeight = (diff >= BotDifficulty::Hard) ? 0.55f : 0.25f;
  if (diff == BotDifficulty::Novice) {
    holeWeight = 3.8f;
    heightWeight = 0.45f;
    bumpWeight = 0.55f;
  } else if (diff == BotDifficulty::Easy) {
    holeWeight = 6.5f;
    heightWeight = 0.65f;
    bumpWeight = 0.9f;
  } else if (diff == BotDifficulty::King) {
    holeWeight = 22.0f;
    heightWeight = 1.30f;
    bumpWeight = 2.05f;
    blockadeWeight = 3.2f;
    transWeight = 0.95f;
  }

  boardEvalOut = wellBonus - static_cast<float>(aggHeight) * heightWeight -
                 static_cast<float>(holes) * holeWeight -
                 static_cast<float>(blockades) * blockadeWeight -
                 static_cast<float>(bumpiness) * bumpWeight -
                 static_cast<float>(rowTransitions + colTransitions) *
                     transWeight -
                 static_cast<float>(nonWellCliffs) * 14.0f - dangerPenalty;
  attackRewardOut = clearScore;
}

std::vector<Placement> GeneratePlacements(const Board &board, int holesBefore,
                                          TetrominoType type,
                                          BotDifficulty diff, bool b2bWasActive,
                                          int comboBefore, int pendingGarbage,
                                          int goalLinesLeft) {
  std::vector<Placement> out;
  out.reserve(38);
  const Tetromino spawn = SpawnForType(type);
  if (!FitsOn(board, spawn)) {
    return out;
  }

  const int maxRot = (type == TetrominoType::O) ? 1 : 4;
  for (int rot = 0; rot < maxRot; ++rot) {
    Tetromino rotated = spawn;
    bool ok = true;
    if (rot == 1) {
      ok = RotateWithKicks(board, rotated, true);
    } else if (rot == 2) {
      ok = (diff == BotDifficulty::King)
               ? Rotate180WithKicks(board, rotated)
               : (RotateWithKicks(board, rotated, true) &&
                  RotateWithKicks(board, rotated, true));
    } else if (rot == 3) {
      ok = RotateWithKicks(board, rotated, false);
    }
    if (!ok) {
      continue;
    }
    const int rotatedX = static_cast<int8_t>(rotated.GetX()) + 0;

    for (int dir : {-1, 1}) {
      const int startShift = (dir == -1) ? 0 : 1;
      for (int step = startShift; step <= 6; ++step) {
        Tetromino candidate = rotated;
        bool validShift = true;
        for (int s = 0; s < step; ++s) {
          candidate.Move(static_cast<int8_t>(dir), 0);
          if (!FitsOn(board, candidate)) {
            validShift = false;
            break;
          }
        }
        if (!validShift) {
          break;
        }
        const int targetX = static_cast<int8_t>(candidate.GetX()) + 0;
        while (FitsOn(board, candidate)) {
          candidate.Move(0, 1);
        }
        candidate.Move(0, -1);

        Board nextBoard = board;
        bool aboveBuffer = false;
        for (const auto &blk : candidate.GetBlocks()) {
          const int bx = candidate.GetX() + blk.x;
          const int by = candidate.GetY() + blk.y;
          if (by < Grid::BUFFER_ZONE) {
            aboveBuffer = true;
          }
          nextBoard[by] |= static_cast<uint16_t>(1u << bx);
        }
        bool perfect = false;
        const int cleared = ClearLinesOnBoard(nextBoard, perfect);
        const int comboAfter = cleared > 0 ? comboBefore + 1 : 0;
        const int atk = ComputeAttack(cleared, cleared == 4 && b2bWasActive,
                                      perfect, comboAfter);

        float boardEval = 0.f;
        float attackReward = 0.f;
        AnalyzeAndScore(nextBoard, holesBefore, cleared, perfect, b2bWasActive,
                        comboAfter, diff, pendingGarbage, goalLinesLeft,
                        boardEval, attackReward);
        float total = boardEval + attackReward;
        if (aboveBuffer && cleared == 0) {
          total -= 5000.f;
          boardEval -= 5000.f;
        }
        out.push_back({rotatedX, targetX, candidate.GetRotation(), cleared,
                       perfect, aboveBuffer, atk, attackReward, boardEval,
                       total, nextBoard});
      }
    }
  }

  std::sort(out.begin(), out.end(),
            [](const Placement &a, const Placement &b) {
              return a.score > b.score;
            });
  return out;
}

float BestWithLookahead(const Board &board, TetrominoType type,
                        std::optional<TetrominoType> nextType,
                        BotDifficulty diff, int pendingGarbage,
                        Placement &bestOut) {
  const int holes = CountHoles(board);
  auto candidates = GeneratePlacements(board, holes, type, diff, false, 0,
                                       pendingGarbage, -1);
  if (candidates.empty()) {
    return -1e9f;
  }
  if (!nextType ||
      (diff != BotDifficulty::Hard && diff != BotDifficulty::Master)) {
    bestOut = candidates.front();
    return bestOut.score;
  }
  const size_t limit = std::min<size_t>(candidates.size(), 4);
  float bestCombined = -1e9f;
  size_t bestIdx = 0;
  for (size_t i = 0; i < limit; ++i) {
    const int nextHoles = CountHoles(candidates[i].resultingBoard);
    auto follow = GeneratePlacements(
        candidates[i].resultingBoard, nextHoles, *nextType, diff, false, 0,
        std::max(0, pendingGarbage - candidates[i].attack), -1);
    const float nextScore = follow.empty() ? -4000.f : follow.front().score;
    const float total = candidates[i].score * 0.55f + nextScore * 0.45f;
    if (total > bestCombined) {
      bestCombined = total;
      bestIdx = i;
    }
  }
  bestOut = candidates[bestIdx];
  return bestCombined;
}

struct BeamState {
  Board board{};
  int holes = 0;
  bool b2b = false;
  int combo = 0;
  int pending = 0;
  int goalLeft = -1;
  float accReward = 0.f;
  float rankScore = -1e9f;
  Placement first{};
};

float BestChainKing(const Board &board, std::array<TetrominoType, 4> queue,
                    std::optional<TetrominoType> heldInReserve,
                    bool b2bStart, int comboStart, int pendingGarbage,
                    int goalLinesLeft, Placement &bestOut) {
  const int holes0 = CountHoles(board);
  auto rootPlacements = GeneratePlacements(
      board, holes0, queue[0], BotDifficulty::King, b2bStart, comboStart,
      pendingGarbage, goalLinesLeft);
  if (rootPlacements.empty()) {
    return -1e9f;
  }

  constexpr std::array<size_t, 3> kBeamWidths{6, 4, 3};
  std::vector<BeamState> beam;
  const size_t k0 = std::min(rootPlacements.size(), kBeamWidths[0]);
  beam.reserve(k0);
  for (size_t i = 0; i < k0; ++i) {
    const auto &p = rootPlacements[i];
    const int nextPending = std::max(0, pendingGarbage - p.attack);
    const int nextGoal =
        goalLinesLeft > 0 ? std::max(0, goalLinesLeft - p.linesCleared) : -1;
    const bool nextB2b = p.linesCleared > 0 ? (p.linesCleared == 4) : b2bStart;
    const int nextCombo = p.linesCleared > 0 ? comboStart + 1 : 0;
    beam.push_back({p.resultingBoard, CountHoles(p.resultingBoard), nextB2b,
                    nextCombo, nextPending, nextGoal, p.attackReward, p.score, p});
  }

  for (size_t ply = 1; ply < queue.size(); ++ply) {
    std::vector<BeamState> nextBeam;
    nextBeam.reserve(beam.size() * 3);
    const float discount = (ply == 1) ? 0.94f : (ply == 2 ? 0.88f : 0.82f);

    for (const auto &state : beam) {
      if (state.goalLeft == 0) {
        nextBeam.push_back(state);
        continue;
      }
      auto cands = GeneratePlacements(
          state.board, state.holes, queue[ply], BotDifficulty::King, state.b2b,
          state.combo, state.pending, state.goalLeft);
      if (cands.empty()) {
        BeamState dead = state;
        dead.accReward -= 4000.f;
        dead.rankScore = dead.accReward - 4000.f;
        nextBeam.push_back(dead);
        continue;
      }
      const size_t branchKeep = (ply == 1) ? 3 : 2;
      const size_t take = std::min(cands.size(), branchKeep);
      for (size_t j = 0; j < take; ++j) {
        const auto &c = cands[j];
        const int nextPending = std::max(0, state.pending - c.attack);
        const int nextGoal = state.goalLeft > 0
                                 ? std::max(0, state.goalLeft - c.linesCleared)
                                 : -1;
        const bool nextB2b =
            c.linesCleared > 0 ? (c.linesCleared == 4) : state.b2b;
        const int nextCombo = c.linesCleared > 0 ? state.combo + 1 : 0;
        const float acc = state.accReward + c.attackReward * discount;
        const float rank = acc + c.boardEval;
        nextBeam.push_back({c.resultingBoard, CountHoles(c.resultingBoard),
                            nextB2b, nextCombo, nextPending, nextGoal, acc,
                            rank, state.first});
      }
    }

    if (nextBeam.empty()) {
      break;
    }
    std::sort(nextBeam.begin(), nextBeam.end(),
              [](const BeamState &a, const BeamState &b) {
                return a.rankScore > b.rankScore;
              });
    const size_t keep = (ply < 3) ? kBeamWidths[ply] : 1;
    if (nextBeam.size() > keep) {
      nextBeam.resize(keep);
    }
    beam = std::move(nextBeam);
  }

  bestOut = beam.front().first;
  float finalScore = beam.front().rankScore;
  if (heldInReserve == TetrominoType::I && pendingGarbage < 3) {
    finalScore += 7.5f;
  }
  return finalScore;
}
} // namespace

BotPlayer::BotPlayer(BotDifficulty difficulty, uint32_t seed)
    : m_difficulty(difficulty), m_rng(seed) {}

void BotPlayer::Reset(uint32_t seed) {
  m_rng.seed(seed);
  m_plan = {};
  m_plannedPieces = -1;
  m_thinkTimer = 0.f;
  m_stepTimer = 0.f;
  m_stuckTicks = 0;
}

void BotPlayer::SetDifficulty(BotDifficulty difficulty) {
  m_difficulty = difficulty;
}

float BotPlayer::ThinkDelay() const {
  switch (m_difficulty) {
  case BotDifficulty::Novice:
    return 0.48f;
  case BotDifficulty::Easy:
    return 0.28f;
  case BotDifficulty::Normal:
    return 0.13f;
  case BotDifficulty::Hard:
    return 0.05f;
  case BotDifficulty::Master:
    return 0.015f;
  case BotDifficulty::King:
    return 0.f;
  case BotDifficulty::Count:
    break;
  }
  return 0.48f;
}

float BotPlayer::StepInterval() const {
  switch (m_difficulty) {
  case BotDifficulty::Novice:
    return 0.21f;
  case BotDifficulty::Easy:
    return 0.125f;
  case BotDifficulty::Normal:
    return 0.068f;
  case BotDifficulty::Hard:
    return 0.032f;
  case BotDifficulty::Master:
    return 0.015f;
  case BotDifficulty::King:
    return 0.f;
  case BotDifficulty::Count:
    break;
  }
  return 0.21f;
}

void BotPlayer::BuildPlan(const TetrisGame &game, int pendingGarbage) {
  const Board board = SnapshotGrid(game.GetGrid());
  const auto curType = game.Current().GetType();
  const auto next0 = game.GetNextPiece(0).GetType();

  m_plan = {};
  m_plannedPieces = game.Pieces();
  m_plannedType = curType;
  m_plannedCanHold = game.CanHold();
  m_thinkTimer = ThinkDelay();
  m_stepTimer = 0.f;
  m_stuckTicks = 0;
  m_lastX = static_cast<int8_t>(game.Current().GetX()) + 0;
  m_lastRot = game.Current().GetRotation();

  const Tetromino spawn = SpawnForType(curType);
  const int spawnX = static_cast<int8_t>(spawn.GetX()) + 0;
  const int spawnY = static_cast<int8_t>(spawn.GetY()) + 0;

  if (m_difficulty == BotDifficulty::Novice ||
      m_difficulty == BotDifficulty::Easy) {
    auto candidates = GeneratePlacements(board, CountHoles(board), curType,
                                         m_difficulty, false, 0, pendingGarbage,
                                         -1);
    if (candidates.empty()) {
      return;
    }
    const bool novice = m_difficulty == BotDifficulty::Novice;
    const size_t pool = std::min<size_t>(candidates.size(), novice ? 4 : 3);
    std::uniform_int_distribution<size_t> dist(0, pool - 1);
    const size_t pick =
        (m_rng() % 100 < (novice ? 40u : 62u)) ? 0 : dist(m_rng);
    m_plan = {true,
              false,
              spawnX,
              spawnY,
              candidates[pick].rotatedX,
              candidates[pick].targetX,
              candidates[pick].targetRot,
              candidates[pick].linesCleared};
    return;
  }

  if (m_difficulty == BotDifficulty::King) {
    const auto next1 = game.GetNextPiece(1).GetType();
    const auto next2 = game.GetNextPiece(2).GetType();
    const auto next3 = game.GetNextPiece(3).GetType();
    const auto heldOpt = game.GetHeldPiece();
    const std::optional<TetrominoType> heldType =
        heldOpt ? std::optional<TetrominoType>(heldOpt->GetType())
                : std::nullopt;
    const int goalLeft =
        game.HasLineGoal() ? std::max(0, 40 - game.GetLinesCleared()) : -1;

    Placement bestPrimary;
    const float primaryScore = BestChainKing(
        board, {curType, next0, next1, next2}, heldType, game.B2BActive(),
        game.GetComboCount(), pendingGarbage, goalLeft, bestPrimary);

    bool useHold = false;
    if (game.CanHold()) {
      const TetrominoType altType = heldType ? *heldType : next0;
      const std::array<TetrominoType, 4> holdQueue =
          heldType ? std::array<TetrominoType, 4>{altType, next0, next1, next2}
                   : std::array<TetrominoType, 4>{altType, next1, next2, next3};
      if (altType != curType) {
        Placement holdBest;
        const float holdScore = BestChainKing(
            board, holdQueue, curType, game.B2BActive(), game.GetComboCount(),
            pendingGarbage, goalLeft, holdBest);
        if (holdScore > primaryScore + 0.25f) {
          useHold = true;
        }
      }
    }

    if (useHold) {
      m_plan = {true, true, spawnX, spawnY, spawnX, 0, 0, 0};
    } else {
      m_plan = {true,
                false,
                spawnX,
                spawnY,
                bestPrimary.rotatedX,
                bestPrimary.targetX,
                bestPrimary.targetRot,
                bestPrimary.linesCleared};
    }
    return;
  }

  Placement primaryBest;
  float primaryScore = BestWithLookahead(board, curType, next0, m_difficulty,
                                         pendingGarbage, primaryBest);
  if (m_difficulty == BotDifficulty::Normal && (m_rng() % 100 < 14)) {
    auto all = GeneratePlacements(board, CountHoles(board), curType,
                                  m_difficulty, false, 0, pendingGarbage, -1);
    if (all.size() >= 2) {
      primaryBest = all[1];
    }
  }

  bool useHold = false;
  if (game.CanHold()) {
    const auto heldOpt = game.GetHeldPiece();
    const TetrominoType altType = heldOpt ? heldOpt->GetType() : next0;
    const TetrominoType altNext =
        heldOpt ? next0 : game.GetNextPiece(1).GetType();
    if (altType != curType) {
      Placement holdBest;
      const float holdScore = BestWithLookahead(
          board, altType, altNext, m_difficulty, pendingGarbage, holdBest);
      if (holdScore > primaryScore + 1.5f) {
        useHold = true;
      }
    }
  }

  if (useHold) {
    m_plan = {true, true, spawnX, spawnY, spawnX, 0, 0, 0};
  } else {
    m_plan = {true,
              false,
              spawnX,
              spawnY,
              primaryBest.rotatedX,
              primaryBest.targetX,
              primaryBest.targetRot,
              primaryBest.linesCleared};
  }
}

RaceFrame BotPlayer::Think(const TetrisGame &game, int pendingGarbage, float dt) {
  RaceFrame frame{};
  frame.delay = 150;
  frame.rate = 50;
  if (!game.CanAct()) {
    m_plannedPieces = -1;
    return frame;
  }

  const auto &cur = game.Current();
  if (!m_plan.valid || m_plannedPieces != game.Pieces() ||
      m_plannedType != cur.GetType() || m_plannedCanHold != game.CanHold()) {
    BuildPlan(game, pendingGarbage);
  }
  if (!m_plan.valid) {
    frame.controls.pressed |= Controls::Mask(Action::Drop);
    return frame;
  }

  if (m_thinkTimer > 0.f) {
    m_thinkTimer -= dt;
    return frame;
  }
  if (m_stepTimer > 0.f) {
    m_stepTimer -= dt;
    return frame;
  }

  if (m_plan.useHold && game.CanHold()) {
    frame.controls.pressed |= Controls::Mask(Action::Hold);
    m_plan.valid = false;
    return frame;
  }

  if (m_difficulty == BotDifficulty::King) {
    if (cur.GetRotation() != m_plan.targetRotation) {
      const int diff =
          (int(m_plan.targetRotation) - int(cur.GetRotation()) + 4) & 3;
      const bool flip180 = (diff == 2);
      frame.controls.pressed |= Controls::Mask(
          flip180 ? Action::Flip180
                  : (diff == 3 ? Action::Counter : Action::Clockwise));
      const bool undisturbedSpawn =
          (cur.GetX() == m_plan.spawnX && cur.GetY() == m_plan.spawnY &&
           cur.GetRotation() == 0);
      if (undisturbedSpawn) {
        const int dx = m_plan.targetX - m_plan.rotatedX;
        if (dx == 0) {
          frame.controls.pressed |= Controls::Mask(Action::Drop);
          return frame;
        }
        if (dx == 1 || dx == -1) {
          frame.controls.pressed |=
              Controls::Mask(dx > 0 ? Action::Right : Action::Left) |
              Controls::Mask(Action::Drop);
          return frame;
        }
        frame.controls.pressed |=
            Controls::Mask(dx > 0 ? Action::Right : Action::Left);
      }
      return frame;
    }

    const int dx = m_plan.targetX - cur.GetX();
    if (dx == 0) {
      frame.controls.pressed |= Controls::Mask(Action::Drop);
      return frame;
    }
    frame.controls.pressed |=
        Controls::Mask(dx > 0 ? Action::Right : Action::Left);
    if (dx == 1 || dx == -1) {
      frame.controls.pressed |= Controls::Mask(Action::Drop);
      return frame;
    }
  } else {
    if (cur.GetRotation() != m_plan.targetRotation) {
      const int diff =
          (int(m_plan.targetRotation) - int(cur.GetRotation()) + 4) & 3;
      frame.controls.pressed |=
          Controls::Mask(diff == 3 ? Action::Counter : Action::Clockwise);
      m_stepTimer = StepInterval();
    } else if (cur.GetX() != m_plan.targetX) {
      frame.controls.pressed |= Controls::Mask(
          cur.GetX() < m_plan.targetX ? Action::Right : Action::Left);
      m_stepTimer = StepInterval();
    } else {
      frame.controls.pressed |= Controls::Mask(Action::Drop);
      m_stepTimer = StepInterval();
      return frame;
    }
  }

  const int maxStuck = (m_difficulty == BotDifficulty::King) ? 5 : 12;
  if (cur.GetX() == m_lastX && cur.GetRotation() == m_lastRot) {
    if (++m_stuckTicks > maxStuck || game.LockProgress() > 0.72f) {
      frame.controls.pressed |= Controls::Mask(Action::Drop);
    }
  } else {
    m_stuckTicks = 0;
    m_lastX = static_cast<int8_t>(cur.GetX()) + 0;
    m_lastRot = cur.GetRotation();
  }
  return frame;
}
