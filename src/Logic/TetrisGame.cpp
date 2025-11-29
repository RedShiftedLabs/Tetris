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
      m_totalLinesCleared(0), m_fallTimer(0.0f), m_fallSpeed(1.0f) {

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

TetrisGame::~TetrisGame() {}

void TetrisGame::SetCenterPosition(float windowWidth, float windowHeight,
                                   Renderer *renderer) {
  const float gameAreaWidth = Grid::WIDTH * m_cell.GetSize();
  const float gameAreaHeight = Grid::VISIBLE_HEIGHT * m_cell.GetSize();

  const float uiMargin = 40.0f;
  const float availableWidth = windowWidth - (uiMargin * 2);
  const float availableHeight = windowHeight - (uiMargin * 2);

  const float offsetX = uiMargin + ((availableWidth - gameAreaWidth) * 0.5f);
  const float offsetY = uiMargin + ((availableHeight - gameAreaHeight) * 0.5f);

  const float finalOffsetX = std::max(offsetX, 20.0f);
  const float finalOffsetY = std::max(offsetY, 20.0f);

  m_cell.SetGridOffset(finalOffsetX, finalOffsetY);

  m_grid.InitializeStaticGrid(renderer, m_cell.GetSize(),
                              m_cell.GetGridOffsets());
}

PlaceResult TetrisGame::Update(float deltaTime) {
  PlaceResult result;

  if (m_gameOver) {
    return result;
  }

  m_fallTimer += deltaTime;
  if (m_fallTimer >= m_fallSpeed) {
    m_fallTimer = 0.0f;
    result = MoveDown();
  }

  return result;
}

void TetrisGame::Render(Renderer *renderer) {
  if (renderer == nullptr) {
    return;
  }

  m_grid.RenderStaticGrid(glm::vec4(0.6f, 0.6f, 0.6f, 0.7f));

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

  PlaceResult result = m_grid.clearCompleteLines();
  if (result.linesCleared > 0) {
    if (result.linesCleared >= 4) {
      m_app->GetAudioManager()->Play(SFX_ID::Tetris);
    } else {
      m_app->GetAudioManager()->Play(SFX_ID::SingleLine);
    }
    m_totalLinesCleared += result.linesCleared;
    CalculateScore(result.linesCleared);
    UpdateLevel();
  }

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
  m_gameOver = false;
  m_score = 0;
  m_level = 1;
  m_totalLinesCleared = 0;
  m_fallTimer = 0.0f;
  m_fallSpeed = GetFallSpeedForLevel(m_level);
  m_pieceGenerator = PieceGenerator();
  m_heldPiece.reset();
  m_canSwap = true;
  SpawnNewPiece();
}