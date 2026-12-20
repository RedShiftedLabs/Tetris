// TetrisGame.cpp
#include "TetrisGame.h"
#include "Application.h"
#include "Renderer.h"
#include <algorithm>
#include <utility>

TetrisGame::TetrisGame(Application *app)
    : m_app(app), m_currentPiece(TetrominoType::I, 0, 0),
      m_nextPiece(TetrominoType::I, 0, 0), m_heldPiece(std::nullopt),
      m_gameOver(false), m_canSwap(true), m_score(0), m_level(1),
      m_totalLinesCleared(0), m_fallTimer(0.0f), m_fallSpeed(1.0f),
      m_comboCount(0), m_timeSinceLastClear(0.0f) {

  m_nextPiece = CreateRandomPiece();
  SpawnNewPiece();
  m_fallSpeed = GetFallSpeedForLevel(m_level);
}

TetrisGame::~TetrisGame() {}

void TetrisGame::SetBoardLayout(glm::vec2 topLeft, float cellSize,
                                Renderer *renderer) {
  m_cell.SetSize(cellSize);
  m_cell.SetGridOffset(topLeft.x, topLeft.y);
  m_grid.InitializeStaticGrid(renderer, cellSize, topLeft);
}

PlaceResult TetrisGame::Update(float deltaTime) {
  if (m_gameOver) {
    return {};
  }

  // Update combo timeout
  m_timeSinceLastClear += deltaTime;
  if (m_timeSinceLastClear >= COMBO_TIMEOUT) {
    m_comboCount = 0;
  }

  // Handle line clear animation
  if (m_clearingLines) {
    m_clearAnimationTimer += deltaTime;
    if (m_clearAnimationTimer >= CLEAR_ANIMATION_DURATION) {
      // Animation complete, manually clear the lines
      // Create new grid and copy non-cleared rows
      std::array<std::array<int, Grid::WIDTH>, Grid::ACTUAL_HEIGHT> newGrid;
      for (auto &row : newGrid) {
        row.fill(Grid::CELL_EMPTY);
      }

      int writeRow = Grid::ACTUAL_HEIGHT - 1;
      for (int readRow = Grid::ACTUAL_HEIGHT - 1; readRow >= 0; --readRow) {
        // Skip rows that are being cleared
        bool shouldClear = false;
        for (int clearedRow : m_linesToClear) {
          if (readRow == clearedRow) {
            shouldClear = true;
            break;
          }
        }

        if (!shouldClear) {
          for (int x = 0; x < Grid::WIDTH; ++x) {
            newGrid[writeRow][x] = m_grid.getCell(x, readRow);
          }
          writeRow--;
        }
      }

      // Apply the new grid
      for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
        for (int x = 0; x < Grid::WIDTH; ++x) {
          m_grid.setCell(x, y, newGrid[y][x]);
        }
      }

      m_linesToClear.clear();
      m_clearingLines = false;
      m_clearAnimationTimer = 0.0f;
    }
    return {}; // Don't progress game during animation
  }

  m_fallTimer += deltaTime;
  if (m_fallTimer >= m_fallSpeed) {
    m_fallTimer = 0.0f;
    PlaceResult result = MoveDown();
    return result;
  }

  return {};
}

void TetrisGame::Render(Renderer *renderer) {
  if (renderer == nullptr) {
    return;
  }

  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      int cellValue = m_grid.getCell(x, y);
      if (cellValue != Grid::CELL_EMPTY && y >= Grid::BUFFER_ZONE) {
        int screenY = y - Grid::BUFFER_ZONE;
        auto color =
            TetrisCell::GetColor(static_cast<TetrisCell::Color>(cellValue - 1));
        m_cell.DrawAt(renderer, x, screenY, color);
      }
    }
  }

  Tetromino ghostPiece = GetGhostPiece();
  if (ghostPiece.GetPosition().y != m_currentPiece.GetPosition().y) {
    auto color = TetrisCell::GetColor(ghostPiece.GetColor());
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
  auto currentColor = TetrisCell::GetColor(m_currentPiece.GetColor());
  for (const auto &pos : positions) {
    if (pos.y >= Grid::BUFFER_ZONE && Grid::isValidPosition(pos.x, pos.y)) {
      int screenY = pos.y - Grid::BUFFER_ZONE;
      m_cell.DrawAt(renderer, pos.x, screenY, currentColor);
    }
  }

  // Reuse one texture and fade its tint, keeping the cache independent of time.
  if (m_clearingLines) {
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

bool TetrisGame::CanPlacePiece(const Tetromino &piece) const {
  std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
  piece.FillBlockPositions(positions);

  return std::ranges::all_of(positions, [this](const auto &pos) {
    return Grid::isValidPosition(pos.x, pos.y) && m_grid.isEmpty(pos.x, pos.y);
  });
}

bool TetrisGame::CanPlacePieceAt(const Tetromino &piece, int8_t x, int8_t y,
                                 uint8_t rotation) const {
  Tetromino testPiece = piece;
  testPiece.SetPosition(x, y);
  testPiece.SetRotation(rotation);
  return CanPlacePiece(testPiece);
}

void TetrisGame::SpawnNewPiece() {
  m_canSwap = true;
  m_currentPiece = m_nextPiece;
  m_currentPiece.SetPosition(Grid::WIDTH / 2, 1);
  m_nextPiece = CreateRandomPiece();
  if (!CanPlacePiece(m_currentPiece)) {
    m_gameOver = true;
  }
}

Tetromino TetrisGame::CreateRandomPiece() {
  TetrominoType type = m_pieceGenerator.getNext();
  return Tetromino(type, 0, 0);
}

void TetrisGame::MoveLeft() {
  Tetromino testPiece = m_currentPiece;
  testPiece.Move(-1, 0);

  if (CanPlacePiece(testPiece)) {
    m_currentPiece = testPiece;
    m_app->GetAudioManager()->Play(SFX_ID::Move);
  }
}

void TetrisGame::MoveRight() {
  Tetromino testPiece = m_currentPiece;
  testPiece.Move(1, 0);

  if (CanPlacePiece(testPiece)) {
    m_currentPiece = testPiece;
    m_app->GetAudioManager()->Play(SFX_ID::Move);
  }
}

PlaceResult TetrisGame::MoveDown() {
  Tetromino testPiece = m_currentPiece;
  testPiece.Move(0, 1);

  if (CanPlacePiece(testPiece)) {
    m_currentPiece = testPiece;
    m_app->GetAudioManager()->Play(SFX_ID::SoftDrop);
    return {};
  }
  return PlacePiece(m_currentPiece);
}

void TetrisGame::Rotate(bool clockwise) {
  if (TryRotateWithWallKick(clockwise)) {
    m_app->GetAudioManager()->Play(SFX_ID::Rotate);
  }
}

PlaceResult TetrisGame::Drop() {
  int cellsDropped = 0;
  for (int i = 0; i < Grid::ACTUAL_HEIGHT; ++i) {
    Tetromino testPiece = m_currentPiece;
    testPiece.Move(0, 1);
    if (CanPlacePiece(testPiece)) {
      m_currentPiece = testPiece;
      cellsDropped++;
    } else {
      break;
    }
  }
  if (cellsDropped > 0) {
    m_app->GetAudioManager()->Play(SFX_ID::HardDrop);
  }
  return PlacePiece(m_currentPiece);
}

void TetrisGame::HoldPiece() {
  if (!m_canSwap) {
    m_app->GetAudioManager()->Play(SFX_ID::HoldFail);
    return;
  }
  m_app->GetAudioManager()->Play(SFX_ID::Hold);
  m_canSwap = false;

  if (!m_heldPiece) {
    m_heldPiece = m_currentPiece;
    SpawnNewPiece();
  } else {
    std::swap(m_currentPiece, *m_heldPiece);
    m_currentPiece.SetPosition(Grid::WIDTH / 2, 1);
    m_currentPiece.SetRotation(0);
    if (!CanPlacePiece(m_currentPiece)) {
      m_gameOver = true;
    }
  }
}

PlaceResult TetrisGame::PlacePiece(const Tetromino &piece) {
  std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
  piece.FillBlockPositions(positions);
  int colorValue = static_cast<int>(piece.GetColor()) + 1;

  for (const auto &pos : positions) {
    if (Grid::isValidPosition(pos.x, pos.y)) {
      m_grid.setCell(pos.x, pos.y, colorValue);
    }
    if (pos.y < Grid::BUFFER_ZONE) {
      m_gameOver = true;
    }
  }

  m_app->GetAudioManager()->Play(SFX_ID::Lock);

  if (m_gameOver) {
    return {};
  }

  // Check for complete lines but don't clear them yet
  PlaceResult result;
  for (int y = Grid::ACTUAL_HEIGHT - 1; y >= 0; --y) {
    bool isComplete = true;
    for (int x = 0; x < Grid::WIDTH; ++x) {
      if (m_grid.isEmpty(x, y)) {
        isComplete = false;
        break;
      }
    }
    if (isComplete) {
      result.clearedLineIndices.push_back(y);
    }
  }

  result.linesCleared = result.clearedLineIndices.size();

  if (result.linesCleared > 0) {
    // Start animation instead of clearing immediately
    m_clearingLines = true;
    m_clearAnimationTimer = 0.0f;
    m_linesToClear = result.clearedLineIndices;

    // Increment combo on line clear
    m_comboCount++;
    m_timeSinceLastClear = 0.0f;

    if (result.linesCleared >= 4) {
      m_app->GetAudioManager()->Play(SFX_ID::Tetris);
    } else {
      m_app->GetAudioManager()->Play(SFX_ID::SingleLine);
    }

    const int previousScore = m_score;
    CalculateScore(result.linesCleared);
    result.points = m_score - previousScore;
    m_totalLinesCleared += result.linesCleared;
    UpdateLevel();
  }

  m_canSwap = true;
  SpawnNewPiece();

  return result;
}

bool TetrisGame::TryRotateWithWallKick(bool clockwise) {
  uint8_t fromRotation = m_currentPiece.GetRotation();
  uint8_t toRotation =
      clockwise ? ((fromRotation + 1) & 3) : ((fromRotation + 3) & 3);

  auto wallKicks = Tetromino::GetWallKickData(m_currentPiece.GetType(),
                                              fromRotation, toRotation);

  return std::ranges::any_of(wallKicks, [this, toRotation](const auto &kick) {
    int8_t testX = m_currentPiece.GetPosition().x + kick.x;
    int8_t testY = m_currentPiece.GetPosition().y + kick.y;

    if (CanPlacePieceAt(m_currentPiece, testX, testY, toRotation)) {
      m_currentPiece.SetPosition(testX, testY);
      m_currentPiece.SetRotation(toRotation);
      return true;
    }
    return false;
  });
}

Tetromino TetrisGame::GetGhostPiece() const {
  Tetromino ghostPiece = m_currentPiece;
  for (int i = 0; i < Grid::ACTUAL_HEIGHT; ++i) {
    Tetromino nextTest = ghostPiece;
    nextTest.Move(0, 1);
    if (CanPlacePiece(nextTest)) {
      ghostPiece = nextTest;
    } else {
      break;
    }
  }
  return ghostPiece;
}

void TetrisGame::CalculateScore(int linesCleared) {
  int baseScore = 0;
  switch (linesCleared) {
  case 1:
    baseScore = 100;
    break;
  case 2:
    baseScore = 300;
    break;
  case 3:
    baseScore = 500;
    break;
  case 4:
    baseScore = 800;
    break; // Tetris!
  default:
    break;
  }

  m_score += baseScore * m_level;
}

void TetrisGame::UpdateLevel() {
  int newLevel = (m_totalLinesCleared / 10) + 1;
  if (newLevel != m_level) {
    m_level = newLevel;
    m_fallSpeed = GetFallSpeedForLevel(m_level);
    m_app->GetAudioManager()->Play(SFX_ID::LevelUp);
  }
}

float TetrisGame::GetFallSpeedForLevel(int level) {
  return std::max(0.05f, 1.0f - (level * 0.1f));
}

void TetrisGame::Reset() {
  m_grid.clear();
  m_linesToClear.clear();
  m_clearingLines = false;
  m_clearAnimationTimer = 0;
  m_gameOver = false;
  m_score = 0;
  m_level = 1;
  m_totalLinesCleared = 0;
  m_fallTimer = 0.0f;
  m_fallSpeed = GetFallSpeedForLevel(m_level);
  m_pieceGenerator = PieceGenerator();
  m_heldPiece.reset();
  m_canSwap = true;
  m_comboCount = 0;
  m_timeSinceLastClear = 0.0f;
  SpawnNewPiece();
}