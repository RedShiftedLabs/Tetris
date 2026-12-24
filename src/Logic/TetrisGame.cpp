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
  m_currentPiece =
    Tetromino(type, Grid::WIDTH / 2 - 1, Grid::BUFFER_ZONE - top);
  m_rotated = false;
  m_lastKickIndex = 0;
  m_lockTimer = m_fallTimer = 0;
  m_lockResets = 0;
  m_piecePresses = 0;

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
  next.Move(dx, 0);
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

PlaceResult TetrisGame::Drop() {
  if (!CanAct())
    return {};
  auto ghost = GetGhostPiece();
  int distance = ghost.GetY() - m_currentPiece.GetY();
  if (distance > 0) {
    m_score += 2 * distance;
    m_rotated = false;
    m_currentPiece = ghost;
    if (m_audio) {
      m_audio->Play(SFX_ID::HardDrop);
    }
  }
  return Lock();
}

PlaceResult TetrisGame::Update(float deltaTime) {
  if (m_gameOver || deltaTime <= 0)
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
    const int8_t backX = static_cast<int8_t>(-tip.x);
    const int8_t backY = static_cast<int8_t>(-tip.y);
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
  for (auto b : m_currentPiece.GetBlocks()) {
    auto pos = m_currentPiece.GetPosition() + b;
    m_grid.setCell(pos.x, pos.y,
                   1 + static_cast<int>(m_currentPiece.GetColor()));
    if (pos.y >= Grid::BUFFER_ZONE) {
      allInBuffer = false;
    }
  }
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
    const int curX = m_currentPiece.GetX();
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
  if (!m_clearingLines && !Fits(m_currentPiece)) {
    bool lifted = false;
    for (int dy = 1; dy <= count; ++dy) {
      auto candidate = m_currentPiece;
      candidate.Move(0, -dy);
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
  float danger = std::clamp((6 - screenY) / 4.f, 0.25f, 1.f);
  if (spawnThreat) {
    danger = std::max(danger, screenY <= 2 ? 1.f : 0.75f);
  }
  return danger;
}

void TetrisGame::Render(Renderer *renderer, bool reducedMotion,
                        bool showGhost) {
  if (renderer == nullptr) {
    return;
  }

  const float cellSize = m_cell.GetSize();
  const glm::vec2 origin = m_cell.GetGridOffsets();
  const float danger = DangerLevel();
  if (danger > 0.f) {
    const float pulse =
        reducedMotion
            ? 0.85f
            : 0.55f + 0.45f * std::sin(static_cast<float>(m_elapsed) *
                                       (6.f + 6.f * danger));
    const float boardWidth = Grid::WIDTH * cellSize;
    for (int row = 0; row < 4; ++row) {
      const float rowWeight = (4 - row) / 4.f;
      const float alpha = danger * pulse * rowWeight * 0.14f;
      renderer->DrawQuad({origin.x, origin.y + row * cellSize, 0.f},
                         {boardWidth, cellSize},
                         {0.890625f, 0.1f, 0.34375f, alpha});
    }
    if (danger >= 0.5f) {
      const float barHeight = std::max(2.f, cellSize * 0.10f);
      renderer->DrawQuad({origin.x + 3.f * cellSize, origin.y, 0.f},
                         {4.f * cellSize, barHeight},
                         {0.978f, 0.28f, 0.42f,
                          (0.35f + 0.45f * danger) * pulse});
    }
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

  if (CanAct()) {
    if (showGhost) {
      Tetromino ghostPiece = GetGhostPiece();
      if (ghostPiece.GetPosition().y != m_currentPiece.GetPosition().y) {
        auto color = TetrisCell::PieceColor(ghostPiece.GetColor());
        glm::vec4 tint = glm::vec4(1.0f, 1.0f, 1.0f, 0.3f);
        std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
        ghostPiece.FillBlockPositions(positions);
        for (const auto &pos : positions) {
          if (pos.y >= Grid::BUFFER_ZONE - 1 &&
              Grid::isValidPosition(pos.x, pos.y)) {
            int screenY = pos.y - Grid::BUFFER_ZONE;
            auto cellTint =
                pos.y < Grid::BUFFER_ZONE
                    ? glm::vec4(tint.r, tint.g, tint.b, tint.a * 0.6f)
                    : tint;
            m_cell.DrawAt(renderer, pos.x, screenY, color, cellTint);
          }
        }
      }
    }

    const float lockProg = LockProgress();
    const int resetsLeft = LockResetsRemaining();
    glm::vec4 activeTint(1.0f);
    if (lockProg > 0.f) {
      const float shade = 1.0f - 0.38f * lockProg;
      activeTint = glm::vec4(shade, shade, shade, 1.0f);
      if (lockProg > 0.65f || resetsLeft <= 3) {
        const float urgency =
            reducedMotion ? 0.55f : 0.5f + 0.5f * std::sin(m_lockTimer * 28.f);
        activeTint =
            glm::mix(activeTint, glm::vec4(1.0f, 0.88f, 0.72f, 1.0f),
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
        m_cell.DrawAt(renderer, pos.x, screenY, currentColor, cellTint);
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
              {trackX + i * pipStep + (pipStep - pipW) * 0.5f, pipY, 0.f},
              {pipW, pipH},
              available ? glm::vec4(0.978f, 0.968f, 1.f, 0.85f)
                        : glm::vec4(0.890625f, 0.1f, 0.34375f, 0.45f));
        }
      }
    }
  }
  // Reuse one texture and fade its tint, keeping the cache independent of time.
  if (m_clearingLines && !reducedMotion) {
    float flashAlpha =
      1.0f - (m_clearAnimationTimer / CLEAR_ANIMATION_DURATION);
    glm::vec4 flashTint = {1.0f, 1.0f, 1.0f, flashAlpha * 0.8f};

    for (int row : m_linesToClear) {
      if (row >= Grid::BUFFER_ZONE - 1) {
        int screenY = row - Grid::BUFFER_ZONE;
        for (int x = 0; x < Grid::WIDTH; ++x) {
          m_cell.DrawAt(renderer, x, screenY, glm::vec4(1), flashTint);
        }
      }
    }
  }
}
