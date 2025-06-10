// Grid.cpp
#include "Grid.h"
#include <algorithm>

Grid::Grid() { clear(); }

void Grid::clear() {
  for (auto &row : m_grid) {
    row.fill(CELL_EMPTY);
  }
}

bool Grid::isEmpty(int x, int y) const {
  return isValidPosition(x, y) && m_grid[y][x] == CELL_EMPTY;
}

int Grid::getCell(int x, int y) const {
  if (!isValidPosition(x, y)) {
    return -1;
  }
  return m_grid[y][x];
}

void Grid::setCell(int x, int y, int value) {
  if (isValidPosition(x, y)) {
    m_grid[y][x] = value;
  }
}

bool Grid::isValidPosition(int x, int y) {
  return x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT;
}

std::vector<int> Grid::findCompleteLines() const {
  std::vector<int> completeLines;

  for (int y = 0; y < HEIGHT; y++) {
    bool isComplete = true;
    for (int x = 0; x < WIDTH; x++) {
      if (m_grid[y][x] == CELL_EMPTY) {
        isComplete = false;
        break;
      }
    }
    if (isComplete) {
      completeLines.push_back(y);
    }
  }
  return completeLines;
}

void Grid::clearLines(const std::vector<int> &lines) {
  // Clear lines from bottom to top to avoid index shifting issues
  auto sortedLines = lines;
  std::sort(sortedLines.rbegin(), sortedLines.rend());

  for (int line : sortedLines) {
    // Clear the line
    for (int x = 0; x < WIDTH; x++) {
      m_grid[line][x] = CELL_EMPTY;
    }
    // Drop lines above
    dropLinesAbove(line);
  }
}

int Grid::clearCompleteLines() {
  auto completeLines = findCompleteLines();
  clearLines(completeLines);
  return static_cast<int>(completeLines.size());
}

void Grid::dropLinesAbove(int clearedLine) {
  for (int y = clearedLine; y > 0; y--) {
    for (int x = 0; x < WIDTH; x++) {
      m_grid[y][x] = m_grid[y - 1][x];
    }
  }
  // Clear top line
  for (int x = 0; x < WIDTH; x++) {
    m_grid[0][x] = CELL_EMPTY;
  }
}

void Grid::DrawGridLines(Renderer *renderer, float cellSize,
                         const glm::vec4 &lineColor, glm::vec2 gridOffsets,
                         int gridWidth, int gridHeight) {

  // Draw horizontal lines
  for (int i = 0; i <= gridHeight; ++i) {
    float yPos = gridOffsets.y + (static_cast<float>(i) * cellSize);
    glm::vec3 startPoint(gridOffsets.x, yPos, 0.0f);
    glm::vec3 endPoint(
        gridOffsets.x + (static_cast<float>(gridWidth) * cellSize), yPos, 0.0f);
    renderer->DrawLine(startPoint, endPoint, lineColor);
  }

  // Draw vertical lines
  for (int i = 0; i <= gridWidth; ++i) {
    float xPos = gridOffsets.x + (static_cast<float>(i) * cellSize);
    glm::vec3 startPoint(xPos, gridOffsets.y, 0.0f);
    glm::vec3 endPoint(
        xPos, gridOffsets.y + (static_cast<float>(gridHeight) * cellSize),
        0.0f);
    renderer->DrawLine(startPoint, endPoint, lineColor);
  }
}

void Grid::RenderGridWithStyles(Renderer *renderer, float cellSize,
                                const glm::vec4 &primaryLineColor,
                                const glm::vec4 &secondaryLineColor,
                                glm::vec2 gridOffsets, float primaryLineWidth,
                                float secondaryLineWidth) {

  float secondaryCellSize = cellSize / 2.0f;

  // Draw secondary grid first (so primary lines appear on top)
  Renderer::SetLineWidth(secondaryLineWidth);
  DrawGridLines(renderer, secondaryCellSize, secondaryLineColor, gridOffsets,
                WIDTH * 2, HEIGHT * 2);

  // Draw primary grid
  Renderer::SetLineWidth(primaryLineWidth);
  DrawGridLines(renderer, cellSize, primaryLineColor, gridOffsets, WIDTH,
                HEIGHT);

  // Reset line width
  Renderer::SetLineWidth(1.0f);
}

void Grid::RenderGrid(Renderer *renderer, float cellSize,
                      const glm::vec4 &lineColor, glm::vec2 gridOffsets) {
  for (int i = 0; i <= HEIGHT; ++i) {
    float yPos = gridOffsets.y + (static_cast<float>(i) * cellSize);
    glm::vec3 startPoint(gridOffsets.x, yPos, 0.0f);
    glm::vec3 endPoint(gridOffsets.x + (static_cast<float>(WIDTH) * cellSize),
                       yPos, 0.0f);
    renderer->DrawLine(startPoint, endPoint, lineColor);
  }
  for (int i = 0; i <= WIDTH; ++i) {
    float xPos = gridOffsets.x + (static_cast<float>(i) * cellSize);
    glm::vec3 startPoint(xPos, gridOffsets.y, 0.0f);
    glm::vec3 endPoint(
        xPos, gridOffsets.y + (static_cast<float>(HEIGHT) * cellSize), 0.0f);
    renderer->DrawLine(startPoint, endPoint, lineColor);
  }
}