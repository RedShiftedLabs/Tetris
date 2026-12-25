#include "TetrisGame.h"
#include "AudioManager.h"
#include <algorithm>
#include <cmath>

namespace {
  void PlayScore(AudioManager &audio, const PlaceResult &result, int combo,
                 bool levelUp) {
    // One musical phrase per placement, even if it earns several bonuses.
    if (result.perfect) {
      audio.Play(SFX_ID::PerfectClear);
      return;
    }
    constexpr SFX_ID clears[] {SFX_ID::SingleLine, SFX_ID::DoubleLine,
                               SFX_ID::TripleLine, SFX_ID::Tetris
                              };
    const int steps = std::clamp(combo - 1, 0, 5) + (result.backToBack ? 2 : 0);
    const float pitch = std::exp2((static_cast<float>(steps) / 12.f));
    if (result.tSpin || result.tSpinMini) {
      audio.Play(SFX_ID::Spin, pitch);
    } else if (levelUp && result.linesCleared < 4) {
      audio.Play(SFX_ID::LevelUp);
    } else if (result.linesCleared > 0) {
      audio.Play(clears[std::min(result.linesCleared, 4) - 1], pitch);
    }
  }
} // namespace

TetrisGame::TetrisGame(GameMode mode, AudioManager *audio,
                       std::optional<uint32_t> seed, bool endlessVersus,
                       int startLevel, int targetLines)
    : m_mode(mode), m_audio(audio),
      m_seed(seed ? *seed
                  : (mode == GameMode::Daily ? DailySeed()
                                             : std::random_device{}())),
      m_pieceGenerator(m_seed),
      m_hasLineGoal(m_mode == GameMode::Sprint ||
                    (IsVersus(m_mode) && !endlessVersus)),
      m_startLevel(std::clamp(startLevel, 1, 20)), m_level(m_startLevel),
      m_targetLines(targetLines > 0 ? std::clamp(targetLines, 1, 1000) : 40) {
  Spawn(m_pieceGenerator.getNext());
}

void TetrisGame::Reset(std::optional<uint32_t> seed) {
  // Restart with an entirely new queue, keeping today's challenge
  // deterministic.
  const bool endless = IsVersus(m_mode) && !m_hasLineGoal;
  const int savedStartLevel = m_startLevel;
  const int savedTargetLines = m_targetLines;
  *this = TetrisGame(m_mode, m_audio, seed, endless, savedStartLevel,
                     savedTargetLines);
}

double TetrisGame::PiecesPerSec() const {
  if (m_elapsed <= 0.05 || m_pieces <= 0) {
    return 0.0;
  }
  return static_cast<double>(m_pieces) / m_elapsed;
}

double TetrisGame::LinesPerMin() const {
  if (m_elapsed <= 0.05 || m_totalLinesCleared <= 0) {
    return 0.0;
  }
  return (static_cast<double>(m_totalLinesCleared) * 60.0) / m_elapsed;
}

double TetrisGame::AttackPerMin() const {
  if (m_elapsed <= 0.05 || m_totalAttack <= 0) {
    return 0.0;
  }
  return (static_cast<double>(m_totalAttack) * 60.0) / m_elapsed;
}

bool TetrisGame::Fits(const Tetromino &piece) const {
  return std::ranges::all_of(piece.GetBlocks(), [&](const auto & b) {
    return m_grid.isEmpty(piece.GetX() + b.x, piece.GetY() + b.y);
  });
}

bool TetrisGame::Grounded() const {
  auto next = m_currentPiece;
  next.Move(0, 1);
  return !Fits(next);
}

void TetrisGame::QueueInitialInput(bool hold, int rot) {
  if (m_clearingLines) {
    m_queuedHold = hold;
    m_queuedRot = rot & 3;
  }
}

float TetrisGame::FallInterval() const {
  if (m_mode == GameMode::Zen) {
    return 0.f;
  }
  if (m_level <= 1) {
    return 0.9f;
  }
  if (m_level >= 20) {
    return 0.f;
  }
  const double base = 0.8 - static_cast<double>(m_level - 1) * 0.007;
  return static_cast<float>(
      std::min(0.9, std::pow(base, static_cast<double>(m_level - 1))));
}

float TetrisGame::EffectiveLockDelay() const {
  if (m_level < 20) {
    return LOCK_DELAY;
  }
  return std::max(0.30f, LOCK_DELAY - static_cast<float>(m_level - 19) * 0.02f);
}

void TetrisGame::Spawn(TetrominoType type) {
  const bool doHold = m_queuedHold;
  const int initRot = m_queuedRot;
  m_queuedHold = false;
  m_queuedRot = 0;

  if (doHold && m_canSwap) {
    ++m_holds;
    ++m_bufferedActions;
    const TetrominoType outgoing = type;
    if (m_heldPiece) {
      type = m_heldPiece->GetType();
      m_heldPiece = Tetromino(outgoing);
      if (m_audio) {
        m_audio->Play(SFX_ID::Swap);
      }
    } else {
      m_heldPiece = Tetromino(outgoing);
      type = m_pieceGenerator.getNext();
      if (m_audio) {
        m_audio->Play(SFX_ID::Hold);
      }
    }
    m_canSwap = false;
  }

  // Every shape starts visible just below the buffer zone.
  int top = 0;
  for (auto block : Tetromino::GetShapeData(type, 0)) {
    top = std::min(top, int(block.y));
  }
  m_currentPiece = Tetromino(type, static_cast<int8_t>(Grid::WIDTH / 2 - 1),
                             static_cast<int8_t>(Grid::BUFFER_ZONE - top));
  m_rotated = false;
  m_flippedThisPiece = false;
  m_lastKickIndex = 0;
  m_lockTimer = m_fallTimer = 0;
  m_lockResets = 0;
  m_piecePresses = 0;
  m_spawnAnimTimer = SPAWN_ANIM_DURATION;
  m_rotateAnimTimer = 0.0f;

  if (initRot != 0) {
    ++m_bufferedActions;
  }
  if (initRot == 1 || initRot == 3) {
    const bool cw = (initRot == 1);
    auto rotated = m_currentPiece;
    rotated.Rotate(cw);
    const auto kicks = Tetromino::GetWallKickData(
        rotated.GetType(), m_currentPiece.GetRotation(), rotated.GetRotation());
    for (size_t k = 0; k < kicks.size(); ++k) {
      auto candidate = rotated;
      candidate.Move(kicks[k].x, kicks[k].y);
      if (Fits(candidate)) {
        m_currentPiece = candidate;
        m_rotated = true;
        m_flippedThisPiece = true;
        ++m_flips180;
        m_lastKickIndex = static_cast<int>(k);
        if (m_audio) {
          m_audio->Play(SFX_ID::Rotate);
        }
        break;
      }
    }
  } else if (initRot == 2) {
    auto rotated = m_currentPiece;
    rotated.SetRotation((rotated.GetRotation() + 2) & 3);
    const auto kicks = Tetromino::Get180WallKickData(rotated.GetType(), 0);
    for (size_t k = 0; k < kicks.size(); ++k) {
      auto candidate = rotated;
      candidate.Move(kicks[k].x, kicks[k].y);
      if (Fits(candidate)) {
        m_currentPiece = candidate;
        m_rotated = true;
        m_flippedThisPiece = true;
        ++m_flips180;
        m_lastKickIndex = static_cast<int>(k);
        if (m_audio) {
          m_audio->Play(SFX_ID::Rotate);
        }
        break;
      }
    }
  }

  if (!Fits(m_currentPiece)) {
    m_gameOver = true;
    return;
  }
  if (m_rotated) {
    m_piecePresses = 1;
    m_rotateAnimTimer = ROTATE_ANIM_DURATION;
  }
  if (m_mode != GameMode::Zen && FallInterval() <= 0.f) {
    while (Fall()) {}
  }
}

void TetrisGame::Reposition(Tetromino piece, bool rotated, int kickIndex) {
  if (Grounded() && m_lockResets < MAX_LOCK_RESETS) {
    m_lockTimer = 0;
    ++m_lockResets;
  }
  m_currentPiece = piece;
  m_rotated = rotated;
  m_lastKickIndex = rotated ? kickIndex : 0;
  if (rotated) {
    m_rotateAnimTimer = ROTATE_ANIM_DURATION;
  }
  if (m_audio) {
    m_audio->Play(rotated ? SFX_ID::Rotate : SFX_ID::Move);
  }
  if (m_mode != GameMode::Zen && FallInterval() <= 0.f) {
    while (Fall()) {}
  }
}

void TetrisGame::Shift(int dx) {
  if (!CanAct()) {
    return;
  }
  auto next = m_currentPiece;
  next.Move(static_cast<int8_t>(dx), 0);
  if (Fits(next)) {
    Reposition(next, false);
  }
}

void TetrisGame::MoveLeft() {
  Shift(-1);
}
void TetrisGame::MoveRight() {
  Shift(1);
}

void TetrisGame::Rotate(bool clockwise) {
  if (!CanAct()) {
    return;
  }
  auto rotated = m_currentPiece;
  rotated.Rotate(clockwise);
  const auto kicks = Tetromino::GetWallKickData(
      rotated.GetType(), m_currentPiece.GetRotation(), rotated.GetRotation());
  for (size_t k = 0; k < kicks.size(); ++k) {
    auto candidate = rotated;
    candidate.Move(kicks[k].x, kicks[k].y);
    if (Fits(candidate)) {
      Reposition(candidate, true, static_cast<int>(k));
      return;
    }
  }
}

void TetrisGame::Rotate180() {
  if (!CanAct()) {
    return;
  }
  auto rotated = m_currentPiece;
  rotated.SetRotation((rotated.GetRotation() + 2) & 3);
  const auto kicks = Tetromino::Get180WallKickData(
      rotated.GetType(), m_currentPiece.GetRotation());
  for (size_t k = 0; k < kicks.size(); ++k) {
    auto candidate = rotated;
    candidate.Move(kicks[k].x, kicks[k].y);
    if (Fits(candidate)) {
      m_flippedThisPiece = true;
      ++m_flips180;
      Reposition(candidate, true, static_cast<int>(k));
      return;
    }
  }
}

void TetrisGame::HoldPiece() {
  if (!CanAct()) {
    return;
  }
  if (!m_canSwap) {
    if (m_audio) {
      m_audio->Play(SFX_ID::HoldFail);
    }
    return;
  }
  ++m_holds;
  const auto old = m_currentPiece.GetType();
  const bool swapping = m_heldPiece.has_value();
  Spawn(m_heldPiece ? m_heldPiece->GetType() : m_pieceGenerator.getNext());
  m_heldPiece = Tetromino(old);
  m_canSwap = false;
  if (m_audio) {
    m_audio->Play(swapping ? SFX_ID::Swap : SFX_ID::Hold);
  }
}

bool TetrisGame::Fall() {
  if (Grounded()) {
    return false;
  }
  m_currentPiece.Move(0, 1);
  m_rotated = false;
  return true;
}

void TetrisGame::MoveDown() {
  if (CanAct() && Fall()) {
    ++m_score;
    if (m_audio) {
      m_audio->Play(SFX_ID::SoftDrop);
    }
  }
}

bool TetrisGame::SonicDrop() {
  if (!CanAct()) {
    return false;
  }
  bool moved = false;
  while (Fall()) {
    ++m_score;
    moved = true;
  }
  if (moved && m_audio) {
    m_audio->Play(SFX_ID::SoftDrop);
  }
  return moved;
}

Tetromino TetrisGame::GetGhostPiece() const {
  auto ghost = m_currentPiece;
  do {
    ghost.Move(0, 1);
  } while (Fits(ghost));
  ghost.Move(0, -1);
  return ghost;
}

void TetrisGame::UpdateVisualEffects(float deltaTime) {
  if (m_lockFlashTimer > 0.f) {
    m_lockFlashTimer = std::max(0.f, m_lockFlashTimer - deltaTime);
  }
  if (m_spawnAnimTimer > 0.f) {
    m_spawnAnimTimer = std::max(0.f, m_spawnAnimTimer - deltaTime);
  }
  if (m_rotateAnimTimer > 0.f) {
    m_rotateAnimTimer = std::max(0.f, m_rotateAnimTimer - deltaTime);
  }
  if (m_garbageFlashTimer > 0.f) {
    m_garbageFlashTimer = std::max(0.f, m_garbageFlashTimer - deltaTime);
    if (m_garbageFlashTimer <= 0.f) {
      m_garbageFlashRows = 0;
    }
  }
  for (auto &beam : m_dropBeams) {
    beam.timer -= deltaTime;
  }
  m_dropBeams.erase(
      std::remove_if(m_dropBeams.begin(), m_dropBeams.end(),
                     [](const DropBeam &b) { return b.timer <= 0.f; }),
      m_dropBeams.end());
}

PlaceResult TetrisGame::Drop() {
  if (!CanAct())
    return {};
  auto ghost = GetGhostPiece();
  int distance = ghost.GetY() - m_currentPiece.GetY();
  if (distance > 0) {
    DropBeam beam;
    beam.color = TetrisCell::PieceColor(m_currentPiece.GetColor());
    beam.timer = DROP_BEAM_DURATION;
    beam.duration = DROP_BEAM_DURATION;
    std::array<Position, Tetromino::BLOCKS_PER_PIECE> startPos;
    std::array<Position, Tetromino::BLOCKS_PER_PIECE> ghostPos;
    m_currentPiece.FillBlockPositions(startPos);
    ghost.FillBlockPositions(ghostPos);
    for (size_t i = 0; i < Tetromino::BLOCKS_PER_PIECE; ++i) {
      const int colX = static_cast<int8_t>(startPos[i].x) + 0;
      const int topY = static_cast<int8_t>(startPos[i].y) + 0;
      const int botY = static_cast<int8_t>(ghostPos[i].y) + 0;
      int found = -1;
      for (int c = 0; c < beam.columnCount; ++c) {
        if (beam.columns[c].x == colX) {
          found = c;
          break;
        }
      }
      if (found >= 0) {
        beam.columns[found].topY = std::min(beam.columns[found].topY, topY);
        beam.columns[found].bottomY =
            std::max(beam.columns[found].bottomY, botY);
      } else if (beam.columnCount < 4) {
        beam.columns[beam.columnCount++] = {colX, topY, botY};
      }
    }
    if (beam.columnCount > 0) {
      if (m_dropBeams.size() >= 6) {
        m_dropBeams.erase(m_dropBeams.begin());
      }
      m_dropBeams.push_back(beam);
    }

    m_score += 2 * distance;
    m_rotated = false;
    m_currentPiece = ghost;
    if (m_audio) {
      m_audio->Play(SFX_ID::HardDrop);
    }
  }
  ++m_hardDrops;
  return Lock();
}

PlaceResult TetrisGame::Update(float deltaTime) {
  if (deltaTime <= 0)
    return {};
  UpdateVisualEffects(deltaTime);
  if (m_gameOver)
    return {};
  const double previousElapsed = m_elapsed;
  m_elapsed += deltaTime;
  if (m_mode == GameMode::Ultra && m_elapsed >= 120) {
    m_elapsed = 120;
    m_gameOver = m_completed = true;
    return {};
  }
  if (m_audio && m_mode == GameMode::Ultra && m_elapsed >= 115 &&
      std::floor(m_elapsed) != std::floor(previousElapsed)) {
    m_audio->Play(SFX_ID::TimeWarning);
  }
  if (m_clearingLines) {
    m_clearAnimationTimer += deltaTime;
    if (m_clearAnimationTimer >= CLEAR_ANIMATION_DURATION) {
      m_grid.clearCompleteLines();
      m_clearingLines = false;
      m_clearAnimationTimer = 0;
      m_linesToClear.clear();
      Spawn(m_pieceGenerator.getNext());
    }
    return {};
  }
  if (m_mode == GameMode::Zen)
    return {};
  const float lockLimit = EffectiveLockDelay();
  const float interval = FallInterval();
  if (interval <= 0.f) {
    while (Fall()) {}
    if (Grounded()) {
      m_lockTimer += deltaTime;
      if (m_lockTimer >= lockLimit) {
        return Lock();
      }
    }
    return {};
  }
  while (deltaTime > 0) {
    if (Grounded()) {
      m_lockTimer += deltaTime;
      if (m_lockTimer >= lockLimit) {
        return Lock();
      }
      break;
    }
    const float remaining = interval - m_fallTimer;
    if (deltaTime < remaining) {
      m_fallTimer += deltaTime;
      break;
    }
    deltaTime -= remaining;
    m_fallTimer = 0;
    Fall();
  }
  return {};
}

PlaceResult TetrisGame::Lock() {
  PlaceResult result;
  result.locked = true;
  ++m_pieces;
  if (m_rotated && m_currentPiece.GetType() == TetrominoType::T) {
    const auto &blocks = m_currentPiece.GetBlocks();
    const Position tip = blocks[3];
    const auto backX = static_cast<int8_t>(-tip.x);
    const auto backY = static_cast<int8_t>(-tip.y);
    const std::array<Position, 2> frontOffsets =
        (tip.y != 0) ? std::array<Position, 2>{{{-1, tip.y}, {1, tip.y}}}
                     : std::array<Position, 2>{{{tip.x, -1}, {tip.x, 1}}};
    const std::array<Position, 2> backOffsets =
        (tip.y != 0) ? std::array<Position, 2>{{{-1, backY}, {1, backY}}}
                     : std::array<Position, 2>{{{backX, -1}, {backX, 1}}};
    int front = 0;
    for (const auto &o : frontOffsets) {
      front += !m_grid.isEmpty(m_currentPiece.GetX() + o.x,
                               m_currentPiece.GetY() + o.y);
    }
    int back = 0;
    for (const auto &o : backOffsets) {
      back += !m_grid.isEmpty(m_currentPiece.GetX() + o.x,
                              m_currentPiece.GetY() + o.y);
    }
    if (front + back >= 3) {
      if (front == 2 || m_lastKickIndex == 4) {
        result.tSpin = true;
      } else {
        result.tSpinMini = true;
      }
    }
  }
  bool allInBuffer = true;
  m_lastLockedPiece = m_currentPiece;
  size_t lockIdx = 0;
  for (auto b : m_currentPiece.GetBlocks()) {
    auto pos = m_currentPiece.GetPosition() + b;
    m_grid.setCell(pos.x, pos.y,
                   1 + static_cast<int>(m_currentPiece.GetColor()));
    m_lastLockedCells[lockIdx++] = pos;
    if (pos.y >= Grid::BUFFER_ZONE) {
      allInBuffer = false;
    }
  }
  m_lockFlashTimer = allInBuffer ? 0.f : LOCK_FLASH_DURATION;
  m_spawnAnimTimer = 0.f;
  m_rotateAnimTimer = 0.f;
  if (allInBuffer) {
    m_gameOver = true;
  } else if (m_piecePresses > 0) {
    int minDx = Grid::WIDTH, maxDx = -Grid::WIDTH;
    const auto &blocks = m_currentPiece.GetBlocks();
    int minBlockX = 4, maxBlockX = -4;
    for (const auto &b : blocks) {
      minBlockX = std::min(minBlockX, int(b.x));
      maxBlockX = std::max(maxBlockX, int(b.x));
    }
    const int minValidX = -minBlockX;
    const int maxValidX = (Grid::WIDTH - 1) - maxBlockX;
    const int spawnX = Grid::WIDTH / 2 - 1;
    const int curX = static_cast<int8_t>(m_currentPiece.GetX()) + 0;
    const int dx = std::abs(curX - spawnX);
    (void)minDx;
    (void)maxDx;
    const int optRot = (m_currentPiece.GetRotation() == 0) ? 0 : 1;
    int optHoriz = 2;
    if (dx == 0) {
      optHoriz = 0;
    } else if (dx == 1 || curX == minValidX || curX == maxValidX) {
      optHoriz = 1;
    }
    const int optimal = optRot + optHoriz;
    if (m_piecePresses > optimal) {
      m_finesseFaults += (m_piecePresses - optimal);
    }
  }
  if (m_audio) {
    m_audio->Play(SFX_ID::Lock);
  }
  if (m_gameOver) {
    return result;
  }
  if (m_lockResets >= 10) {
    m_clutchLock = true;
  }

  bool emptyAfterClear = true;
  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    int filled = 0;
    for (int x = 0; x < Grid::WIDTH; ++x) {
      filled += !m_grid.isEmpty(x, y);
    }
    if (filled == Grid::WIDTH) {
      result.clearedLineIndices.push_back(y);
    } else if (filled) {
      emptyAfterClear = false;
    }
  }
  result.linesCleared = static_cast<int>(result.clearedLineIndices.size());
  result.perfect = emptyAfterClear && result.linesCleared > 0;
  Score(result);
  if (m_flippedThisPiece && result.linesCleared > 0) {
    ++m_flip180Clears;
  }
  const float dangerNow = DangerLevel();
  if (dangerNow >= 0.75f) {
    m_wasInDanger = true;
  } else if (m_wasInDanger && dangerNow <= 0.30f) {
    m_dangerRecovered = true;
  }
  m_canSwap = true;
  if (m_hasLineGoal && m_totalLinesCleared >= m_targetLines) {
    m_grid.clearCompleteLines();
    m_gameOver = m_completed = true;
  } else if (result.linesCleared) {
    // No controllable piece exists until collapse finishes.
    m_clearingLines = true;
    m_clearAnimationTimer = 0;
    m_linesToClear = result.clearedLineIndices;
  } else {
    Spawn(m_pieceGenerator.getNext());
  }
  return result;
}

void TetrisGame::Score(PlaceResult &r) {
  constexpr int normal[] {0, 100, 300, 500, 800};
  constexpr int spin[] {400, 800, 1200, 1600};
  constexpr int mini[] {100, 200, 400};
  const int n = r.linesCleared;
  int points = r.tSpin      ? spin[std::min(n, 3)]
               : r.tSpinMini ? mini[std::min(n, 2)]
                             : normal[std::min(n, 4)];
  if (n) {
    const bool difficult = n == 4 || r.tSpin || r.tSpinMini;
    r.backToBack = difficult && m_difficult;
    m_difficult = difficult;
    if (r.backToBack) {
      points = points * 3 / 2;
      ++m_b2bs;
      ++m_b2bStreak;
      m_maxB2BStreak = std::max(m_maxB2BStreak, m_b2bStreak);
    } else if (!difficult) {
      m_b2bStreak = 0;
    }
    ++m_comboCount;
    m_bestCombo = std::max(m_bestCombo, m_comboCount);
    points = points * ComboPercent() / 100;
    if (r.perfect) {
      points += 2000;
    }
  } else {
    m_comboCount = 0;
  }
  m_spins += (r.tSpin || r.tSpinMini);
  m_tSpinMinis += r.tSpinMini;
  if (r.tSpin) {
    m_tSpinSingles += (n == 1);
    m_tSpinDoubles += (n == 2);
    m_tSpinTriples += (n == 3);
  }
  m_doubles += (n == 2 && !r.tSpin && !r.tSpinMini);
  m_triples += (n == 3 && !r.tSpin && !r.tSpinMini);
  m_perfects += r.perfect;
  m_quads += n == 4;
  r.points = points * m_level;
  m_score += r.points;
  m_totalLinesCleared += n;
  int newLevel = m_startLevel + m_totalLinesCleared / 10;
  r.attackSent = AttackPower(r);
  m_totalAttack += r.attackSent;
  // The race result has its own cue on the finishing frame.
  if (m_audio && (n || r.tSpin || r.tSpinMini) &&
      !(m_hasLineGoal && m_totalLinesCleared >= m_targetLines)) {
    PlayScore(*m_audio, r, m_comboCount, newLevel != m_level);
  }
  m_level = newLevel;
}

int TetrisGame::AttackPower(const PlaceResult &r) const {
  if (r.linesCleared <= 0) {
    return 0;
  }
  constexpr int normal[] {0, 0, 1, 2, 4};
  constexpr int spin[] {0, 2, 4, 6};
  constexpr int mini[] {0, 0, 1};
  int attack =
      r.tSpin       ? spin[std::min(r.linesCleared, 3)]
      : r.tSpinMini ? mini[std::min(r.linesCleared, 2)]
                    : normal[std::min(r.linesCleared, 4)];
  if (r.backToBack) {
    ++attack;
  }
  if (r.perfect) {
    attack += 5;
  }
  if (m_comboCount >= 2) {
    if (m_comboCount <= 3) {
      attack += 1;
    } else if (m_comboCount <= 5) {
      attack += 2;
    } else if (m_comboCount <= 7) {
      attack += 3;
    } else {
      attack += 4;
    }
  }
  return attack;
}

bool TetrisGame::ApplyGarbage(int count, int holeX) {
  if (m_gameOver || count <= 0) {
    return !m_gameOver;
  }
  if (!m_grid.pushGarbage(count, holeX)) {
    m_gameOver = true;
    return false;
  }
  for (auto &cell : m_lastLockedCells) {
    cell.y = static_cast<int8_t>(std::max(-10, int(cell.y) - count));
  }
  for (auto &beam : m_dropBeams) {
    for (int c = 0; c < beam.columnCount; ++c) {
      beam.columns[c].topY -= count;
      beam.columns[c].bottomY -= count;
    }
  }
  m_garbageFlashTimer = GARBAGE_FLASH_DURATION;
  m_garbageFlashRows = std::clamp(count, 1, Grid::VISIBLE_HEIGHT);
  if (!m_clearingLines && !Fits(m_currentPiece)) {
    bool lifted = false;
    for (int dy = 1; dy <= count; ++dy) {
      auto candidate = m_currentPiece;
      candidate.Move(0, static_cast<int8_t>(-dy));
      if (Fits(candidate)) {
        m_currentPiece = candidate;
        lifted = true;
        break;
      }
    }
    if (!lifted) {
      m_gameOver = true;
      return false;
    }
  }
  if (m_audio) {
    m_audio->Play(SFX_ID::GarbageHit);
  }
  return true;
}

void TetrisGame::SetBoardLayout(glm::vec2 topLeft, float cellSize,
                                Renderer *renderer) {
  m_cell.SetSize(cellSize);
  m_cell.SetGridOffset(topLeft.x, topLeft.y);
  m_grid.InitializeStaticGrid(renderer, cellSize, topLeft);
}

float TetrisGame::LockProgress() const {
  if (!CanAct() || m_mode == GameMode::Zen || !Grounded()) {
    return 0.f;
  }
  return std::clamp(m_lockTimer / EffectiveLockDelay(), 0.f, 1.f);
}

float TetrisGame::DangerLevel() const {
  if (m_gameOver) {
    return 0.f;
  }
  int topRow = Grid::ACTUAL_HEIGHT;
  bool spawnThreat = false;
  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      if (!m_grid.isEmpty(x, y)) {
        topRow = std::min(topRow, y);
        if (y <= Grid::BUFFER_ZONE + 3 && x >= 3 && x <= 6) {
          spawnThreat = true;
        }
      }
    }
  }
  const int screenY = topRow - Grid::BUFFER_ZONE;
  if (screenY > 5) {
    return 0.f;
  }
  float danger = std::clamp(static_cast<float>(6 - screenY) / 4.f, 0.25f, 1.f);
  if (spawnThreat) {
    danger = std::max(danger, screenY <= 2 ? 1.f : 0.75f);
  }
  return danger;
}

void TetrisGame::Render(Renderer *renderer, bool reducedMotion,
                        bool showGhost, bool showDropTrail) {
  if (renderer == nullptr) {
    return;
  }

  const float cellSize = m_cell.GetSize();
  const glm::vec2 origin = m_cell.GetGridOffsets();
  const float boardWidth = Grid::WIDTH * cellSize;

  // Subtle checkerboard playfield shading (batched single draw call) for column readability.
  renderer->BeginBatchQuads();
  constexpr glm::vec4 checkerColor{0.136f, 0.124f, 0.243f, 0.16f};
  for (int row = 0; row < Grid::VISIBLE_HEIGHT; ++row) {
    for (int col = (row & 1); col < Grid::WIDTH; col += 2) {
      const float cx = origin.x + (static_cast<float>(col) + 0.5f) * cellSize;
      const float cy = origin.y + (static_cast<float>(row) + 0.5f) * cellSize;
      glm::mat4 model = glm::translate(glm::mat4(1.0f), {cx, cy, 0.f});
      model = glm::scale(model, {cellSize, cellSize, 1.0f});
      renderer->AddQuadToBatch(model, checkerColor);
    }
  }
  renderer->EndBatchQuads();

  // Vanish-zone top horizon separator line between visible row 0 and buffer row 1.
  renderer->DrawQuad(
      {origin.x, origin.y - std::max(1.f, cellSize * 0.04f), 0.f},
      {boardWidth, std::max(1.5f, cellSize * 0.055f)},
      {0.42f, 0.40f, 0.65f, 0.52f});

  const float danger = DangerLevel();
  if (danger > 0.f) {
    const float pulse =
        reducedMotion
            ? 0.85f
            : 0.55f + 0.45f * std::sin(static_cast<float>(m_elapsed) *
                                       (6.f + 6.f * danger));
    for (int row = 0; row < 4; ++row) {
      const float rowWeight = static_cast<float>(4 - row) / 4.f;
      const float alpha = danger * pulse * rowWeight * 0.14f;
      renderer->DrawQuad(
          {origin.x, origin.y + static_cast<float>(row) * cellSize, 0.f},
          {boardWidth, cellSize}, {0.890625f, 0.1f, 0.34375f, alpha});
    }
    if (danger >= 0.5f) {
      const float barHeight = std::max(2.f, cellSize * 0.10f);
      renderer->DrawQuad({origin.x + 3.f * cellSize, origin.y, 0.f},
                         {4.f * cellSize, barHeight},
                         {0.978f, 0.28f, 0.42f,
                          (0.35f + 0.45f * danger) * pulse});
    }
  }

  // Hard-drop gradient light beams rendered behind the locked stack.
  if (!reducedMotion && !m_dropBeams.empty()) {
    const float boardBottom = origin.y + Grid::VISIBLE_HEIGHT * cellSize;
    renderer->BeginBatchQuads();
    for (const auto &beam : m_dropBeams) {
      const float life = std::clamp(beam.timer / beam.duration, 0.f, 1.f);
      const float prog = 1.f - life;
      const float tailSweep = prog * prog * 0.85f;
      const glm::vec3 coreRgb =
          glm::mix(glm::vec3(beam.color), glm::vec3(1.f), 0.58f);
      constexpr int kSlices = 6;
      for (int c = 0; c < beam.columnCount; ++c) {
        const auto &col = beam.columns[c];
        const float topY =
            std::max(origin.y,
                     origin.y +
                         static_cast<float>(col.topY - Grid::BUFFER_ZONE) *
                             cellSize);
        const float botY =
            std::min(boardBottom,
                     origin.y +
                         static_cast<float>(col.bottomY + 1 - Grid::BUFFER_ZONE) *
                             cellSize);
        const float animTopY = topY + (botY - topY) * tailSweep;
        const float spanH = botY - animTopY;
        if (spanH <= 2.f) {
          continue;
        }
        const float centerX =
            origin.x + (static_cast<float>(col.x) + 0.5f) * cellSize;
        const float sliceH = spanH / static_cast<float>(kSlices);
        for (int s = 0; s < kSlices; ++s) {
          const float tMid =
              (static_cast<float>(s) + 0.5f) / static_cast<float>(kSlices);
          const float grad = tMid * tMid;
          const float sliceY =
              animTopY + (static_cast<float>(s) + 0.5f) * sliceH;
          glm::mat4 outerModel =
              glm::translate(glm::mat4(1.f), {centerX, sliceY, 0.f});
          outerModel =
              glm::scale(outerModel, {cellSize * 0.90f, sliceH + 0.5f, 1.f});
          renderer->AddQuadToBatch(
              outerModel,
              {beam.color.r, beam.color.g, beam.color.b, 0.28f * grad * life});
          if (tMid > 0.30f) {
            glm::mat4 coreModel =
                glm::translate(glm::mat4(1.f), {centerX, sliceY, 0.f});
            coreModel =
                glm::scale(coreModel, {cellSize * 0.42f, sliceH + 0.5f, 1.f});
            renderer->AddQuadToBatch(
                coreModel,
                {coreRgb.r, coreRgb.g, coreRgb.b, 0.32f * grad * life});
          }
        }
      }
    }
    renderer->EndBatchQuads();
  }

  for (int y = Grid::BUFFER_ZONE - 1; y < Grid::ACTUAL_HEIGHT; ++y) {
    const int screenY = y - Grid::BUFFER_ZONE;
    const glm::vec4 bufTint =
        y < Grid::BUFFER_ZONE ? glm::vec4(1.f, 1.f, 1.f, 0.56f) : glm::vec4(1.f);
    for (int x = 0; x < Grid::WIDTH; ++x) {
      int cellValue = m_grid.getCell(x, y);
      if (cellValue != Grid::CELL_EMPTY) {
        auto color = cellValue == Grid::CELL_GARBAGE
                         ? TetrisCell::GarbageColor()
                         : TetrisCell::PieceColor(
                               static_cast<TetrisCell::Color>(cellValue - 1));
        m_cell.DrawAt(renderer, x, screenY, color, bufTint);
      }
    }
  }

  // Brief tactile white-sheen glint on the just-locked tetromino cells.
  if (!reducedMotion && m_lockFlashTimer > 0.f) {
    const float t = std::clamp(m_lockFlashTimer / LOCK_FLASH_DURATION, 0.f, 1.f);
    const float flashAlpha = 0.62f * t * t;
    for (const auto &pos : m_lastLockedCells) {
      if (m_clearingLines &&
          std::find(m_linesToClear.begin(), m_linesToClear.end(), pos.y) !=
              m_linesToClear.end()) {
        continue;
      }
      if (pos.y >= Grid::BUFFER_ZONE - 1 &&
          Grid::isValidPosition(pos.x, pos.y) && !m_grid.isEmpty(pos.x, pos.y)) {
        const float bufScale = pos.y < Grid::BUFFER_ZONE ? 0.6f : 1.f;
        m_cell.DrawAt(renderer, pos.x, pos.y - Grid::BUFFER_ZONE,
                      glm::vec4(1.f), {1.f, 1.f, 1.f, flashAlpha * bufScale});
      }
    }
  }

  if (CanAct()) {
    if (showGhost || showDropTrail) {
      Tetromino ghostPiece = GetGhostPiece();
      if (ghostPiece.GetPosition().y != m_currentPiece.GetPosition().y) {
        auto color = TetrisCell::PieceColor(ghostPiece.GetColor());
        std::array<Position, Tetromino::BLOCKS_PER_PIECE> ghostPos;
        ghostPiece.FillBlockPositions(ghostPos);

        if (showDropTrail) {
          // Subtle column drop guide lanes from active piece to ghost landing silhouette.
          std::array<Position, Tetromino::BLOCKS_PER_PIECE> activePos;
          m_currentPiece.FillBlockPositions(activePos);
          int minCol = Grid::WIDTH;
          int maxCol = -1;
          int minScreenY = Grid::VISIBLE_HEIGHT;
          int maxScreenY = 0;
          for (const auto &p : activePos) {
            minCol = std::min(minCol, int(p.x));
            maxCol = std::max(maxCol, int(p.x));
            minScreenY = std::min(minScreenY, p.y - Grid::BUFFER_ZONE);
          }
          for (const auto &p : ghostPos) {
            maxScreenY = std::max(maxScreenY, p.y - Grid::BUFFER_ZONE);
          }
          const int guideTop = std::max(0, minScreenY);
          const int guideBot = std::min(Grid::VISIBLE_HEIGHT - 1, maxScreenY);
          if (guideBot > guideTop && minCol <= maxCol) {
            const float railX = origin.x + static_cast<float>(minCol) * cellSize;
            const float railY = origin.y + static_cast<float>(guideTop) * cellSize;
            const float railW =
                static_cast<float>(maxCol - minCol + 1) * cellSize;
            const float railH =
                static_cast<float>(guideBot - guideTop + 1) * cellSize;
            renderer->DrawQuad({railX, railY, 0.f}, {railW, railH},
                               {color.r, color.g, color.b, 0.045f});
            const float edgeW = std::max(1.f, cellSize * 0.03f);
            renderer->DrawQuad({railX, railY, 0.f}, {edgeW, railH},
                               {color.r, color.g, color.b, 0.14f});
            renderer->DrawQuad({railX + railW - edgeW, railY, 0.f},
                               {edgeW, railH},
                               {color.r, color.g, color.b, 0.14f});
          }
        }

        if (showGhost) {
          const float ghostPulse =
              reducedMotion
                  ? 0.5f
                  : 0.5f + 0.5f * std::sin(static_cast<float>(m_elapsed) * 4.6f);
          const float spawnGhost =
              reducedMotion || m_spawnAnimTimer <= 0.f
                  ? 1.0f
                  : 1.0f - std::clamp(m_spawnAnimTimer / SPAWN_ANIM_DURATION,
                                      0.f, 1.f);
          const float ghostScale =
              reducedMotion ? 1.0f : (0.93f + 0.04f * ghostPulse);
          const glm::vec4 ghostTint(
              1.0f, 1.0f, 1.0f,
              (0.22f + 0.12f * ghostPulse) * (0.45f + 0.55f * spawnGhost));
          for (const auto &pos : ghostPos) {
            if (pos.y >= Grid::BUFFER_ZONE - 1 &&
                Grid::isValidPosition(pos.x, pos.y)) {
              int screenY = pos.y - Grid::BUFFER_ZONE;
              auto cellTint =
                  pos.y < Grid::BUFFER_ZONE
                      ? glm::vec4(ghostTint.r, ghostTint.g, ghostTint.b,
                                  ghostTint.a * 0.6f)
                      : ghostTint;
              m_cell.DrawAt(renderer, pos.x, screenY, color, cellTint,
                            ghostScale);
            }
          }
        }
      }
    }

    const float lockProg = LockProgress();
    const int resetsLeft = LockResetsRemaining();
    glm::vec4 activeTint(1.0f);
    float activeScale = 1.0f;
    if (!reducedMotion && m_spawnAnimTimer > 0.f) {
      const float sp =
          1.0f - std::clamp(m_spawnAnimTimer / SPAWN_ANIM_DURATION, 0.f, 1.f);
      const float u = sp - 1.0f;
      const float backOut = 1.0f + 2.4f * u * u * u + 1.4f * u * u;
      activeScale *= 0.78f + 0.22f * backOut;
      activeTint.a *= 0.65f + 0.35f * sp;
    }
    if (!reducedMotion && m_rotateAnimTimer > 0.f) {
      const float rt =
          std::clamp(m_rotateAnimTimer / ROTATE_ANIM_DURATION, 0.f, 1.f);
      const float snap = rt * rt;
      activeScale *= 1.0f + 0.065f * snap;
      activeTint =
          glm::mix(activeTint, glm::vec4(1.16f, 1.16f, 1.16f, 1.0f),
                   0.38f * snap);
    }
    if (lockProg > 0.f) {
      const float shade = 1.0f - 0.38f * lockProg;
      activeTint = glm::vec4(shade, shade, shade, activeTint.a);
      if (lockProg > 0.65f || resetsLeft <= 3) {
        const float urgency =
            reducedMotion ? 0.55f : 0.5f + 0.5f * std::sin(m_lockTimer * 28.f);
        activeTint =
            glm::mix(activeTint, glm::vec4(1.0f, 0.88f, 0.72f, activeTint.a),
                     0.45f * urgency);
      }
    }

    std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
    m_currentPiece.FillBlockPositions(positions);
    auto currentColor = TetrisCell::PieceColor(m_currentPiece.GetColor());
    for (const auto &pos : positions) {
      if (pos.y >= Grid::BUFFER_ZONE - 1 &&
          Grid::isValidPosition(pos.x, pos.y)) {
        int screenY = pos.y - Grid::BUFFER_ZONE;
        auto cellTint =
            pos.y < Grid::BUFFER_ZONE
                ? glm::vec4(activeTint.r, activeTint.g, activeTint.b,
                            activeTint.a * 0.65f)
                : activeTint;
        m_cell.DrawAt(renderer, pos.x, screenY, currentColor, cellTint,
                      activeScale);
      }
    }

    if (m_mode != GameMode::Zen && Grounded() &&
        (lockProg > 0.f || m_lockResets > 0)) {
      const float boardW = Grid::WIDTH * cellSize;
      const float trackW = boardW * 0.68f;
      const float trackH = std::max(2.f, cellSize * 0.11f);
      const float trackX = origin.x + (boardW - trackW) * 0.5f;
      const float trackY = origin.y + Grid::VISIBLE_HEIGHT * cellSize +
                           std::max(1.5f, cellSize * 0.07f);
      renderer->DrawQuad({trackX, trackY, 0.f}, {trackW, trackH},
                         {0.254f, 0.236f, 0.416f, 0.55f});
      const float remain = std::max(0.f, 1.f - lockProg);
      const glm::vec4 barColor =
          lockProg < 0.5f
              ? glm::mix(glm::vec4(0.5f, 0.8125f, 0.0625f, 0.95f),
                         glm::vec4(0.953125f, 0.46875f, 0.984375f, 0.95f),
                         lockProg * 2.f)
              : glm::mix(glm::vec4(0.953125f, 0.46875f, 0.984375f, 0.95f),
                         glm::vec4(0.890625f, 0.1f, 0.34375f, 0.95f),
                         (lockProg - 0.5f) * 2.f);
      renderer->DrawQuad({trackX, trackY, 0.f}, {trackW * remain, trackH},
                         barColor);

      if (m_lockResets > 0) {
        const float pipStep = trackW / MAX_LOCK_RESETS;
        const float pipW = std::max(1.5f, pipStep * 0.55f);
        const float pipH = std::max(1.5f, cellSize * 0.06f);
        const float pipY = trackY - pipH - std::max(1.f, cellSize * 0.04f);
        for (int i = 0; i < MAX_LOCK_RESETS; ++i) {
          const bool available = i < resetsLeft;
          renderer->DrawQuad(
              {trackX + static_cast<float>(i) * pipStep +
                   (pipStep - pipW) * 0.5f,
               pipY, 0.f},
              {pipW, pipH},
              available ? glm::vec4(0.978f, 0.968f, 1.f, 0.85f)
                        : glm::vec4(0.890625f, 0.1f, 0.34375f, 0.45f));
        }
      }
    }
  }
  // Crimson impact flash on newly risen garbage rows in Versus Battle.
  if (!reducedMotion && m_garbageFlashTimer > 0.f && m_garbageFlashRows > 0) {
    const float gt =
        std::clamp(m_garbageFlashTimer / GARBAGE_FLASH_DURATION, 0.f, 1.f);
    const int topScreenRow =
        std::max(0, Grid::VISIBLE_HEIGHT - m_garbageFlashRows);
    const float slamY =
        origin.y + static_cast<float>(topScreenRow) * cellSize;
    const float slamH =
        static_cast<float>(Grid::VISIBLE_HEIGHT - topScreenRow) * cellSize;
    renderer->DrawQuad({origin.x, slamY, 0.f}, {boardWidth, slamH},
                       {0.96f, 0.16f, 0.36f, 0.24f * gt * gt});
    renderer->DrawQuad({origin.x, slamY, 0.f},
                       {boardWidth, std::max(2.f, cellSize * 0.12f)},
                       {1.f, 0.45f, 0.58f, 0.72f * gt});
  }

  // Animated center-outward laser shockwave and tile vaporization across cleared rows.
  if (m_clearingLines && !reducedMotion && !m_linesToClear.empty()) {
    const float p =
        std::clamp(m_clearAnimationTimer / CLEAR_ANIMATION_DURATION, 0.f, 1.f);
    const bool isQuad = m_linesToClear.size() >= 4;
    const float centerX = origin.x + boardWidth * 0.5f;
    const float sw = std::min(1.f, p / 0.34f);
    const float invSw = 1.f - sw;
    const float easeOut = 1.f - invSw * invSw * invSw;
    const float sweepW = boardWidth * easeOut;
    const float dissolveT = std::clamp((p - 0.30f) / 0.70f, 0.f, 1.f);
    const float maskAlpha = 0.90f * dissolveT * dissolveT;
    const float rowFlashAlpha = (1.f - p) * (1.f - p) * (isQuad ? 0.58f : 0.46f);
    const glm::vec4 accent = isQuad ? glm::vec4(0.68f, 0.94f, 1.f, 1.f)
                                    : glm::vec4(0.96f, 0.85f, 1.f, 1.f);
    const float haloH = cellSize * (0.94f * (1.f - 0.72f * p));
    const float haloAlpha = (1.f - p) * (isQuad ? 0.78f : 0.62f);
    const float coreH =
        std::max(2.f, cellSize * (0.42f * (1.f - 0.78f * p)));
    const float coreAlpha = (1.f - p * 0.65f) * 0.95f;

    renderer->BeginBatchQuads();
    for (int row : m_linesToClear) {
      if (row < Grid::BUFFER_ZONE - 1) {
        continue;
      }
      const float rowMidY =
          origin.y +
          (static_cast<float>(row - Grid::BUFFER_ZONE) + 0.5f) * cellSize;
      if (maskAlpha > 0.01f) {
        glm::mat4 maskM =
            glm::translate(glm::mat4(1.f), {centerX, rowMidY, 0.f});
        maskM = glm::scale(maskM, {boardWidth, cellSize, 1.f});
        renderer->AddQuadToBatch(maskM, {0.034f, 0.031f, 0.088f, maskAlpha});
      }
      if (rowFlashAlpha > 0.01f) {
        glm::mat4 flashM =
            glm::translate(glm::mat4(1.f), {centerX, rowMidY, 0.f});
        flashM = glm::scale(flashM, {boardWidth, cellSize * 0.95f, 1.f});
        renderer->AddQuadToBatch(
            flashM, {accent.r, accent.g, accent.b, rowFlashAlpha});
      }
      if (sweepW > 2.f) {
        glm::mat4 haloM =
            glm::translate(glm::mat4(1.f), {centerX, rowMidY, 0.f});
        haloM = glm::scale(haloM, {sweepW, haloH, 1.f});
        renderer->AddQuadToBatch(
            haloM, {accent.r, accent.g, accent.b, haloAlpha});

        glm::mat4 coreM =
            glm::translate(glm::mat4(1.f), {centerX, rowMidY, 0.f});
        coreM = glm::scale(coreM, {sweepW, coreH, 1.f});
        renderer->AddQuadToBatch(coreM, {1.f, 1.f, 1.f, coreAlpha});

        if (p < 0.42f) {
          const float halfSpan = sweepW * 0.5f;
          const float tipAlpha = (1.f - p / 0.42f) * 0.90f;
          const float tipW = std::max(2.f, cellSize * 0.34f);
          for (float side : {-1.f, 1.f}) {
            glm::mat4 tipM = glm::translate(
                glm::mat4(1.f), {centerX + side * halfSpan, rowMidY, 0.f});
            tipM = glm::scale(tipM, {tipW, cellSize * 1.12f, 1.f});
            renderer->AddQuadToBatch(tipM, {1.f, 1.f, 1.f, tipAlpha});
          }
        }
      }
    }
    renderer->EndBatchQuads();
  }
}
