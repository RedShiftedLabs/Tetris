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
    if (result.tSpin) {
      audio.Play(SFX_ID::Spin, pitch);
    } else if (levelUp && result.linesCleared < 4) {
      audio.Play(SFX_ID::LevelUp);
    } else if (result.linesCleared > 0) {
      audio.Play(clears[std::min(result.linesCleared, 4) - 1], pitch);
    }
  }
} // namespace

TetrisGame::TetrisGame(GameMode mode, AudioManager *audio,
                       std::optional<uint32_t> seed)
  : m_mode(mode), m_audio(audio),
    m_seed(seed ? * seed
           : (mode == GameMode::Daily ? DailySeed()
              : std::random_device{}())),
    m_pieceGenerator(m_seed) {
  Spawn(m_pieceGenerator.getNext());
}

void TetrisGame::Reset(std::optional<uint32_t> seed) {
  // Restart with an entirely new queue, keeping today's challenge
  // deterministic.
  *this = TetrisGame(m_mode, m_audio, seed);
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

void TetrisGame::Spawn(TetrominoType type) {
  // Every shape starts fully visible, including in gravity-free Zen.
  int top = 0;
  for (auto block : Tetromino::GetShapeData(type, 0)) {
    top = std::min(top, int(block.y));
  }
  m_currentPiece =
    Tetromino(type, Grid::WIDTH / 2 - 1, Grid::BUFFER_ZONE - top);
  m_rotated = false;
  m_lockTimer = m_fallTimer = 0;
  m_lockResets = 0;
  if (!Fits(m_currentPiece)) {
    m_gameOver = true;
  }
}

void TetrisGame::Reposition(Tetromino piece, bool rotated) {
  if (Grounded() && m_lockResets < MAX_LOCK_RESETS) {
    m_lockTimer = 0;
    ++m_lockResets;
  }
  m_currentPiece = piece;
  m_rotated = rotated;
  if (m_audio) {
    m_audio->Play(rotated ? SFX_ID::Rotate : SFX_ID::Move);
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
  for (auto offset : Tetromino::GetWallKickData(rotated.GetType(),
      m_currentPiece.GetRotation(),
      rotated.GetRotation())) {
    auto candidate = rotated;
    candidate.Move(offset.x, offset.y);
    if (Fits(candidate)) {
      Reposition(candidate, true);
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
  const float interval = std::max(.05f, 1.f - m_level * .1f);
  while (deltaTime > 0) {
    if (Grounded()) {
      m_lockTimer += deltaTime;
      if (m_lockTimer >= LOCK_DELAY) {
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
    int corners = 0;
    for (int x : {
           -1, 1
         })
      for (int y : {
             -1, 1
           })
        if (!m_grid.isEmpty(m_currentPiece.GetX() + x,
                            m_currentPiece.GetY() + y)) {
          ++corners;
        }
    result.tSpin = corners >= 3;
  }
  for (auto b : m_currentPiece.GetBlocks()) {
    auto pos = m_currentPiece.GetPosition() + b;
    m_grid.setCell(pos.x, pos.y,
                   1 + static_cast<int>(m_currentPiece.GetColor()));
    if (pos.y < Grid::BUFFER_ZONE) {
      m_gameOver = true;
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
  if (IsRace(m_mode) && m_totalLinesCleared >= 40) {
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
  const int n = r.linesCleared;
  int points = r.tSpin ? spin[std::min(n, 3)] : normal[std::min(n, 4)];
  if (n) {
    const bool difficult = n == 4 || r.tSpin;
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
  m_spins += r.tSpin;
  m_perfects += r.perfect;
  m_quads += n == 4;
  r.points = points * m_level;
  m_score += r.points;
  m_totalLinesCleared += n;
  int newLevel = 1 + m_totalLinesCleared / 10;
  // The race result has its own cue on the finishing frame.
  if (m_audio && (n || r.tSpin) &&
      !(IsRace(m_mode) && m_totalLinesCleared >= 40)) {
    PlayScore(*m_audio, r, m_comboCount, newLevel != m_level);
  }
  m_level = newLevel;
}

void TetrisGame::SetBoardLayout(glm::vec2 topLeft, float cellSize,
                                Renderer *renderer) {
  m_cell.SetSize(cellSize);
  m_cell.SetGridOffset(topLeft.x, topLeft.y);
  m_grid.InitializeStaticGrid(renderer, cellSize, topLeft);
}

void TetrisGame::Render(Renderer *renderer, bool reducedMotion) {
  if (renderer == nullptr) {
    return;
  }

  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      int cellValue = m_grid.getCell(x, y);
      if (cellValue != Grid::CELL_EMPTY && y >= Grid::BUFFER_ZONE) {
        int screenY = y - Grid::BUFFER_ZONE;
        auto color = TetrisCell::PieceColor(
                       static_cast<TetrisCell::Color>(cellValue - 1));
        m_cell.DrawAt(renderer, x, screenY, color);
      }
    }
  }

  if (CanAct()) {
    Tetromino ghostPiece = GetGhostPiece();
    if (ghostPiece.GetPosition().y != m_currentPiece.GetPosition().y) {
      auto color = TetrisCell::PieceColor(ghostPiece.GetColor());
      glm::vec4 tint = glm::vec4(1.0f, 1.0f, 1.0f, 0.3f);
      std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
      ghostPiece.FillBlockPositions(positions);
      for (const auto &pos : positions) {
        if (pos.y >= Grid::BUFFER_ZONE && Grid::isValidPosition(pos.x, pos.y)) {
          int screenY = pos.y - Grid::BUFFER_ZONE;
          m_cell.DrawAt(renderer, pos.x, screenY, color, tint);
        }
      }
    }

    std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
    m_currentPiece.FillBlockPositions(positions);
    auto currentColor = TetrisCell::PieceColor(m_currentPiece.GetColor());
    for (const auto &pos : positions) {
      if (pos.y >= Grid::BUFFER_ZONE && Grid::isValidPosition(pos.x, pos.y)) {
        int screenY = pos.y - Grid::BUFFER_ZONE;
        m_cell.DrawAt(renderer, pos.x, screenY, currentColor);
      }
    }
  }
  // Reuse one texture and fade its tint, keeping the cache independent of time.
  if (m_clearingLines && !reducedMotion) {
    float flashAlpha =
      1.0f - (m_clearAnimationTimer / CLEAR_ANIMATION_DURATION);
    glm::vec4 flashTint = {1.0f, 1.0f, 1.0f, flashAlpha * 0.8f};

    for (int row : m_linesToClear) {
      if (row >= Grid::BUFFER_ZONE) {
        int screenY = row - Grid::BUFFER_ZONE;
        for (int x = 0; x < Grid::WIDTH; ++x) {
          m_cell.DrawAt(renderer, x, screenY, glm::vec4(1), flashTint);
        }
      }
    }
  }
}
