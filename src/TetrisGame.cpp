// TetrisGame.cpp
#include "TetrisGame.h"
#include "Renderer.h"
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

  glGenVertexArrays(1, &m_gridVAO);
  glGenBuffers(1, &m_gridVBO);
  glBindVertexArray(m_gridVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_gridVBO);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        (void *)offsetof(Vertex, position));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        (void *)offsetof(Vertex, color));
  glBindVertexArray(0);
  RebuildGridMesh();
}

TetrisGame::~TetrisGame() {
  if (m_gridVAO != 0) {
    glDeleteVertexArrays(1, &m_gridVAO);
    m_gridVAO = 0;
  }
  if (m_gridVBO != 0) {
    glDeleteBuffers(1, &m_gridVBO);
    m_gridVBO = 0;
  }
}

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

  m_grid.DestroyStaticGrid(renderer);

  if (renderer != nullptr) {
    m_grid.InitializeStaticGrid(renderer, m_cell.GetSize(),
                                m_cell.GetGridOffsets());
  }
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

  m_grid.RenderStaticGrid(renderer, glm::vec4(0.6f, 0.6f, 0.6f, 0.7f));

  if (m_gridVertexCount > 0) {
    renderer->DrawQuad(glm::mat4(1.0f), {}, false);

    glBindVertexArray(m_gridVAO);
    glDrawArrays(GL_TRIANGLES, 0, m_gridVertexCount);
    glBindVertexArray(0);
  }

  std::array<Position, Tetromino::BLOCKS_PER_PIECE> blockPositions;

  Tetromino ghostPiece = GetGhostPiece();
  if (ghostPiece.GetPosition().y != m_currentPiece.GetPosition().y) {
    auto ghostColor = TetrisCell::GetColor(ghostPiece.GetColor());
    ghostColor.a = 0.3f;

    ghostPiece.FillBlockPositions(blockPositions);
    for (const auto &pos : blockPositions) {
      if (pos.y >= Grid::BUFFER_ZONE && Grid::isValidPosition(pos.x, pos.y)) {
        int screenY = pos.y - Grid::BUFFER_ZONE;
        m_cell.DrawAt(renderer, pos.x, screenY, ghostColor);
      }
    }
  }

  m_currentPiece.FillBlockPositions(blockPositions);
  auto currentColor = TetrisCell::GetColor(m_currentPiece.GetColor());
  for (const auto &pos : blockPositions) {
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

  PlaceResult result;

  if (m_gameOver) {
    return result;
  }

  result.clearedLineIndices = m_grid.findCompleteLines();
  if (!result.clearedLineIndices.empty()) {
    result.linesCleared = static_cast<int>(result.clearedLineIndices.size());
    m_grid.clearLines(result.clearedLineIndices);
    m_totalLinesCleared += result.linesCleared;
    CalculateScore(result.linesCleared);
    UpdateLevel();
  }

  RebuildGridMesh();

  SpawnNewPiece();
  return result;
}

void TetrisGame::SpawnNewPiece() {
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
    return {};
  }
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

void TetrisGame::RebuildGridMesh() {
  std::vector<Vertex> vertices;
  const float cellSize = m_cell.GetSize();
  const glm::vec2 gridOffset = m_cell.GetGridOffsets();

  const float mainSize = cellSize * 0.9f;
  const float highlightSize = mainSize / 7.0f;

  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      const int cellValue = m_grid.getCell(x, y);
      if (cellValue == Grid::CELL_EMPTY) {
        continue;
      }

      const glm::vec4 blockColor =
          TetrisCell::GetColor(static_cast<TetrisCell::Color>(cellValue - 1));
      const glm::vec4 highlightColor =
          glm::vec4(1.0f, 1.0f, 1.0f, blockColor.a * 2.0f);
      const int screenY = y - Grid::BUFFER_ZONE;

      const float centerX = gridOffset.x + (x * cellSize) + (cellSize * 0.5f);
      const float centerY =
          gridOffset.y + (screenY * cellSize) + (cellSize * 0.5f);
      const float halfMainSize = mainSize * 0.5f;

      const glm::vec3 p1 = {centerX - halfMainSize, centerY - halfMainSize,
                            0.0f};
      const glm::vec3 p2 = {centerX + halfMainSize, centerY - halfMainSize,
                            0.0f};
      const glm::vec3 p3 = {centerX + halfMainSize, centerY + halfMainSize,
                            0.0f};
      const glm::vec3 p4 = {centerX - halfMainSize, centerY + halfMainSize,
                            0.0f};

      vertices.emplace_back(Vertex(p1, blockColor));
      vertices.emplace_back(Vertex(p4, blockColor));
      vertices.emplace_back(Vertex(p2, blockColor));
      vertices.emplace_back(Vertex(p2, blockColor));
      vertices.emplace_back(Vertex(p4, blockColor));
      vertices.emplace_back(Vertex(p3, blockColor));

      const float halfHighlight = highlightSize * 0.5f;
      const std::array<glm::vec2, 4> highlightOffsets = {
          glm::vec2(-highlightSize * 3.0f, -highlightSize * 3.0f),
          glm::vec2(-highlightSize * 2.0f, -highlightSize * 2.0f),
          glm::vec2(-highlightSize * 2.0f, -highlightSize * 1.0f),
          glm::vec2(-highlightSize * 1.0f, -highlightSize * 2.0f)};

      for (const auto &offset : highlightOffsets) {
        const float hlCenterX = centerX + offset.x;
        const float hlCenterY = centerY + offset.y;

        const glm::vec3 h_p1 = {hlCenterX - halfHighlight,
                                hlCenterY - halfHighlight, 0.0f};
        const glm::vec3 h_p2 = {hlCenterX + halfHighlight,
                                hlCenterY - halfHighlight, 0.0f};
        const glm::vec3 h_p3 = {hlCenterX + halfHighlight,
                                hlCenterY + halfHighlight, 0.0f};
        const glm::vec3 h_p4 = {hlCenterX - halfHighlight,
                                hlCenterY + halfHighlight, 0.0f};

        vertices.emplace_back(Vertex(h_p1, highlightColor));
        vertices.emplace_back(Vertex(h_p4, highlightColor));
        vertices.emplace_back(Vertex(h_p2, highlightColor));
        vertices.emplace_back(Vertex(h_p2, highlightColor));
        vertices.emplace_back(Vertex(h_p4, highlightColor));
        vertices.emplace_back(Vertex(h_p3, highlightColor));
      }
    }
  }

  m_gridVertexCount = static_cast<uint32_t>(vertices.size());

  if (m_gridVertexCount > 0) {
    glBindBuffer(GL_ARRAY_BUFFER, m_gridVBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex),
                 vertices.data(), GL_STATIC_DRAW);
  }
  glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void TetrisGame::Reset() {
  m_grid.clear();
  m_gameOver = false;
  m_score = 0;
  m_level = 1;
  m_totalLinesCleared = 0;
  m_fallTimer = 0.0f;
  m_fallSpeed = GetFallSpeedForLevel(m_level);
  RebuildGridMesh();
  SpawnNewPiece();
}