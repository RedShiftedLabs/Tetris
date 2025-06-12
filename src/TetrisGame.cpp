// TetrisGame.cpp
#include "TetrisGame.h"
#include <algorithm>

TetrisGame::TetrisGame()
    : m_currentPiece(TetrominoType::I, 0, 0),
      m_nextPiece(TetrominoType::I, 0, 0), m_gameOver(false), m_score(0),
      m_level(1), m_totalLinesCleared(0), m_fallTimer(0.0f), m_fallSpeed(1.0f) {
  const float cellSize = 35.0f;
  m_cell.SetSize(cellSize);

  const float gameAreaWidth = Grid::WIDTH * cellSize;
  const float gameAreaHeight = Grid::VISIBLE_HEIGHT * cellSize;
  const float defaultWindowWidth = 800.0f;
  const float defaultWindowHeight = 600.0f;
  const float offsetX = (defaultWindowWidth - gameAreaWidth) * 0.5f;
  const float offsetY = (defaultWindowHeight - gameAreaHeight) * 0.5f;
  m_cell.SetGridOffset(offsetX, offsetY);

  m_nextPiece = CreateRandomPiece();
  SpawnNewPiece();

  m_fallSpeed = GetFallSpeedForLevel(m_level);
}

void TetrisGame::SetCenterPosition(float windowWidth, float windowHeight,
                                   Renderer *renderer) {
  const float gameAreaWidth = Grid::WIDTH * m_cell.GetSize();
  const float gameAreaHeight = Grid::VISIBLE_HEIGHT * m_cell.GetSize();

  // Reserve space for UI elements (score, next piece, etc.)
  const float uiMargin = 40.0f;
  const float availableWidth = windowWidth - (uiMargin * 2);
  const float availableHeight = windowHeight - (uiMargin * 2);

  // Calculate centered position within available space
  const float offsetX = uiMargin + ((availableWidth - gameAreaWidth) * 0.5f);
  const float offsetY = uiMargin + ((availableHeight - gameAreaHeight) * 0.5f);

  // Ensure minimum margins
  const float finalOffsetX = std::max(offsetX, 20.0f);
  const float finalOffsetY = std::max(offsetY, 20.0f);

  m_cell.SetGridOffset(finalOffsetX, finalOffsetY);

  m_grid.DestroyStaticGrid(renderer);

  // Reinitialize static grid with new position
  if (renderer != nullptr) {
    m_grid.InitializeStaticGrid(renderer, m_cell.GetSize(),
                                m_cell.GetGridOffsets());
  }
}

PlaceResult TetrisGame::Update(float deltaTime) {
  PlaceResult result; // Default: 0 lines cleared

  if (m_gameOver) {
    return result;
  }

  m_fallTimer += deltaTime;
  if (m_fallTimer >= m_fallSpeed) {
    m_fallTimer = 0.0f;
    // MoveDown can result in a placement, so it needs to return the result
    result = MoveDown();
  }

  return result;
}

void TetrisGame::Render(Renderer *renderer) {
  if (renderer == nullptr) {
    return;
  }

  m_grid.RenderStaticGrid(renderer, glm::vec4(0.6f, 0.6f, 0.6f, 0.7f));

  // Render placed pieces in the grid
  for (int y = Grid::BUFFER_ZONE; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      int cellValue = m_grid.getCell(x, y);
      if (cellValue != Grid::CELL_EMPTY) {
        auto color =
            TetrisCell::GetColor(static_cast<TetrisCell::Color>(cellValue - 1));
        int screenY = y - Grid::BUFFER_ZONE;
        m_cell.DrawAt(renderer, x, screenY, color);
      }
    }
  }

  std::array<Position, Tetromino::BLOCKS_PER_PIECE> blockPositions;

  // Render ghost piece (preview)
  Tetromino ghostPiece = GetGhostPiece();
  if (ghostPiece.GetPosition().y != m_currentPiece.GetPosition().y) {
    auto ghostColor = TetrisCell::GetColor(ghostPiece.GetColor());
    ghostColor.a = 0.3f;

    ghostPiece.FillBlockPositions(blockPositions); // Fill the array
    for (const auto &pos : blockPositions) {       // Use the filled array
      if (pos.y >= Grid::BUFFER_ZONE && Grid::isValidPosition(pos.x, pos.y)) {
        int screenY = pos.y - Grid::BUFFER_ZONE;
        m_cell.DrawAt(renderer, pos.x, screenY, ghostColor);
      }
    }
  }

  m_currentPiece.FillBlockPositions(blockPositions); // Re-fill the array
  auto currentColor = TetrisCell::GetColor(m_currentPiece.GetColor());
  for (const auto &pos : blockPositions) { // Use the filled array
    if (pos.y >= Grid::BUFFER_ZONE && Grid::isValidPosition(pos.x, pos.y)) {
      int screenY = pos.y - Grid::BUFFER_ZONE;
      m_cell.DrawAt(renderer, pos.x, screenY, currentColor);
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

  PlaceResult result; // Create our return object

  if (m_gameOver) {
    return result; // Return default (0 lines cleared) if game over
  }

  // Find which lines are complete BEFORE clearing them
  result.clearedLineIndices = m_grid.findCompleteLines();
  result.linesCleared = static_cast<int>(result.clearedLineIndices.size());

  // Now, clear the lines from the grid
  if (result.linesCleared > 0) {
    m_grid.clearLines(
        result.clearedLineIndices); // Use clearLines, not clearCompleteLines

    m_totalLinesCleared += result.linesCleared;
    CalculateScore(result.linesCleared);
    UpdateLevel();
  }

  SpawnNewPiece();
  return result;
}

void TetrisGame::SpawnNewPiece() {
  m_currentPiece = m_nextPiece;
  m_currentPiece.SetPosition(Grid::WIDTH / 2, 1);
  m_nextPiece = CreateRandomPiece();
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
  }
}

void TetrisGame::MoveRight() {
  Tetromino testPiece = m_currentPiece;
  testPiece.Move(1, 0);

  if (CanPlacePiece(testPiece)) {
    m_currentPiece = testPiece;
  }
}

PlaceResult TetrisGame::MoveDown() {
  Tetromino testPiece = m_currentPiece;
  testPiece.Move(0, 1);

  if (CanPlacePiece(testPiece)) {
    m_currentPiece = testPiece;
    return {}; // Return empty result, no placement happened
  } // Piece hit the bottom, place it and return the result
  return PlacePiece(m_currentPiece);
}

void TetrisGame::Rotate(bool clockwise) { TryRotateWithWallKick(clockwise); }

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

PlaceResult TetrisGame::Drop() {
  for (int i = 0; i < Grid::ACTUAL_HEIGHT; ++i) {
    Tetromino testPiece = m_currentPiece;
    testPiece.Move(0, 1);
    if (CanPlacePiece(testPiece)) {
      m_currentPiece = testPiece;
    } else {
      break;
    }
  }
  return PlacePiece(m_currentPiece);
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
  }
}

float TetrisGame::GetFallSpeedForLevel(int level) {
  return std::max(0.05f, 1.0f - (level * 0.1f));
}

void TetrisGame::Reset() {
  m_grid.clear();
  m_gameOver = false;
  m_score = 0;
  m_level = 1;
  m_totalLinesCleared = 0;
  m_fallTimer = 0.0f;
  m_fallSpeed = GetFallSpeedForLevel(m_level);

  SpawnNewPiece();
}