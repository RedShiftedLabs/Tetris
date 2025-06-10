// TetrisGame.cpp
#include "TetrisGame.h"
#include <algorithm>

TetrisGame::TetrisGame()
    : m_currentPiece(TetrominoType::T, Grid::WIDTH / 2, 0),
      m_nextPiece(TetrominoType::I, Grid::WIDTH / 2, 0), m_gameOver(false),
      m_score(0), m_level(1), m_totalLinesCleared(0), m_fallTimer(0.0f),
      m_fallSpeed(1.0f), m_rng(std::random_device{}()),
      m_pieceDistribution(0, static_cast<int>(TetrominoType::COUNT) - 1) {
  // Initialize cell with appropriate size
  const float cellSize = 35.0f;
  m_cell.SetSize(cellSize);

  // Calculate game area dimensions
  const float gameAreaWidth = Grid::WIDTH * cellSize;
  const float gameAreaHeight = Grid::HEIGHT * cellSize;

  // Default window dimensions (will be updated by SetCenterPosition)
  const float defaultWindowWidth = 800.0f;
  const float defaultWindowHeight = 600.0f;

  // Calculate centered position
  const float offsetX = (defaultWindowWidth - gameAreaWidth) * 0.5f;
  const float offsetY = (defaultWindowHeight - gameAreaHeight) * 0.5f;

  m_cell.SetGridOffset(offsetX, offsetY);

  // Generate first pieces
  SpawnNewPiece();
  m_nextPiece = CreateRandomPiece();

  m_fallSpeed = GetFallSpeedForLevel(m_level);
}

void TetrisGame::SetCenterPosition(float windowWidth, float windowHeight) {
  const float gameAreaWidth = Grid::WIDTH * m_cell.GetSize();
  const float gameAreaHeight = Grid::HEIGHT * m_cell.GetSize();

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
}

void TetrisGame::Update(float deltaTime) {
  if (m_gameOver) {
    return;
  }

  m_fallTimer += deltaTime;

  // Automatic piece falling
  if (m_fallTimer >= m_fallSpeed) {
    MoveDown();
    m_fallTimer = 0.0f;
  }
}

void TetrisGame::Render(Renderer *renderer) {
  if (renderer == nullptr) {
    return;
  }

  // Render the grid background
  //   Grid::RenderGridWithStyles(
  //       renderer, m_cell.GetSize(),
  //       glm::vec4(0.8f, 0.8f, 0.8f, 1.0f), // Primary lines
  //       glm::vec4(0.4f, 0.4f, 0.4f, 0.3f), // Secondary lines
  //       m_cell.GetGridOffsets());

  // Render the grid
  Grid::RenderGrid(renderer, m_cell.GetSize(),
                   glm::vec4(0.6f, 0.6f, 0.6f, 0.7f), m_cell.GetGridOffsets());

  // Render placed pieces in the grid
  for (int y = 0; y < Grid::HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      int cellValue = m_grid.getCell(x, y);
      if (cellValue != Grid::CELL_EMPTY) {
        // Convert cell value back to color
        auto color =
            TetrisCell::GetColor(static_cast<TetrisCell::Color>(cellValue - 1));
        m_cell.DrawAt(renderer, x, y, color);
      }
    }
  }

  // Render ghost piece (preview)
  Tetromino ghostPiece = GetGhostPiece();
  if (ghostPiece.GetPosition().y != m_currentPiece.GetPosition().y) {
    // Draw ghost piece with reduced opacity
    auto ghostColor = TetrisCell::GetColor(ghostPiece.GetColor());
    ghostColor.a = 0.3f; // Make it semi-transparent

    auto positions = ghostPiece.GetBlockPositions();
    for (const auto &pos : positions) {
      if (Grid::isValidPosition(pos.x, pos.y)) {
        m_cell.DrawAt(renderer, pos.x, pos.y, ghostColor);
      }
    }
  }

  // Render current falling piece
  m_currentPiece.Draw(renderer, m_cell);

  // TODO: Render next piece preview, score, level, etc.
}

bool TetrisGame::CanPlacePiece(const Tetromino &piece) const {
  auto positions = piece.GetBlockPositions();

  for (const auto &pos : positions) {
    // Check bounds
    if (!Grid::isValidPosition(pos.x, pos.y)) {
      return false;
    }

    // Check collision with existing blocks
    if (!m_grid.isEmpty(pos.x, pos.y)) {
      return false;
    }
  }

  return true;
}

bool TetrisGame::CanPlacePieceAt(const Tetromino &piece, int8_t x, int8_t y,
                                 uint8_t rotation) const {
  Tetromino testPiece = piece;
  testPiece.SetPosition(x, y);
  testPiece.SetRotation(rotation);
  return CanPlacePiece(testPiece);
}

void TetrisGame::PlacePiece(const Tetromino &piece) {
  auto positions = piece.GetBlockPositions();
  int colorValue =
      static_cast<int>(piece.GetColor()) + 1; // +1 since 0 is empty

  for (const auto &pos : positions) {
    if (Grid::isValidPosition(pos.x, pos.y)) {
      m_grid.setCell(pos.x, pos.y, colorValue);
    }
  }

  // Clear completed lines
  int linesCleared = m_grid.clearCompleteLines();
  if (linesCleared > 0) {
    m_totalLinesCleared += linesCleared;
    CalculateScore(linesCleared);
    UpdateLevel();
  }

  // Spawn next piece
  SpawnNewPiece();
}

void TetrisGame::SpawnNewPiece() {
  m_currentPiece = m_nextPiece;
  m_currentPiece.SetPosition(Grid::WIDTH / 2, 0);
  m_nextPiece = CreateRandomPiece();

  // Check for game over
  if (!CanPlacePiece(m_currentPiece)) {
    m_gameOver = true;
  }
}

Tetromino TetrisGame::CreateRandomPiece() {
  auto type = static_cast<TetrominoType>(m_pieceDistribution(m_rng));
  return Tetromino(type, Grid::WIDTH / 2, 0);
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

void TetrisGame::MoveDown() {
  Tetromino testPiece = m_currentPiece;
  testPiece.Move(0, 1);

  if (CanPlacePiece(testPiece)) {
    m_currentPiece = testPiece;
  } else {
    // Piece hit bottom or another piece - place it
    PlacePiece(m_currentPiece);
  }
}

void TetrisGame::Rotate(bool clockwise) {
  if (!TryRotateWithWallKick(clockwise)) {
    // Simple rotation without wall kick as fallback
    Tetromino testPiece = m_currentPiece;
    testPiece.Rotate(clockwise);

    if (CanPlacePiece(testPiece)) {
      m_currentPiece = testPiece;
    }
  }
}

bool TetrisGame::TryRotateWithWallKick(bool clockwise) {
  uint8_t fromRotation = m_currentPiece.GetRotation();
  uint8_t toRotation =
      clockwise ? ((fromRotation + 1) & 3) : ((fromRotation + 3) & 3);

  auto wallKicks = Tetromino::GetWallKickData(m_currentPiece.GetType(),
                                              fromRotation, toRotation);

  for (const auto &kick : wallKicks) {
    int8_t testX = m_currentPiece.GetPosition().x + kick.x;
    int8_t testY = m_currentPiece.GetPosition().y + kick.y;

    if (CanPlacePieceAt(m_currentPiece, testX, testY, toRotation)) {
      m_currentPiece.SetPosition(testX, testY);
      m_currentPiece.SetRotation(toRotation);
      return true;
    }
  }

  return false;
}

void TetrisGame::Drop() {
  while (true) {
    Tetromino testPiece = m_currentPiece;
    testPiece.Move(0, 1);

    if (CanPlacePiece(testPiece)) {
      m_currentPiece = testPiece;
    } else {
      PlacePiece(m_currentPiece);
      break;
    }
  }
}

Tetromino TetrisGame::GetGhostPiece() const {
  Tetromino ghostPiece = m_currentPiece;

  // Drop the ghost piece to the bottom
  while (true) {
    Tetromino testPiece = ghostPiece;
    testPiece.Move(0, 1);

    if (CanPlacePiece(testPiece)) {
      ghostPiece = testPiece;
    } else {
      break;
    }
  }

  return ghostPiece;
}

void TetrisGame::CalculateScore(int linesCleared) {
  // Standard Tetris scoring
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
  // Level up every 10 lines
  int newLevel = (m_totalLinesCleared / 10) + 1;
  if (newLevel != m_level) {
    m_level = newLevel;
    m_fallSpeed = GetFallSpeedForLevel(m_level);
  }
}

float TetrisGame::GetFallSpeedForLevel(int level) const {
  // Exponential fall speed increase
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
  m_nextPiece = CreateRandomPiece();
}