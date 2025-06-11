#include "Grid.h"
#include <algorithm>

Grid::Grid() : m_staticGridId(0), m_hasStaticGrid(false) { clear(); }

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
  return x >= 0 && x < WIDTH && y >= 0 && y < ACTUAL_HEIGHT;
}

std::vector<int> Grid::findCompleteLines() const {
  std::vector<int> completeLines;

  for (int y = 0; y < ACTUAL_HEIGHT; y++) {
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

void Grid::InitializeStaticGrid(Renderer *renderer, float cellSize,
                                const glm::vec2 &gridOffsets) {
  if (m_hasStaticGrid) {
    DestroyStaticGrid(renderer);
  }

  m_staticGridId =
      renderer->CreateStaticGrid(WIDTH, VISIBLE_HEIGHT, cellSize, gridOffsets);
  m_hasStaticGrid = true;
}

void Grid::RenderStaticGrid(Renderer *renderer,
                            const glm::vec4 &lineColor) const {
  if (m_hasStaticGrid) {
    renderer->DrawStaticGrid(m_staticGridId, lineColor);
  }
}

void Grid::DestroyStaticGrid(Renderer *renderer) {
  if (m_hasStaticGrid) {
    renderer->DestroyStaticGrid(m_staticGridId);
    m_hasStaticGrid = false;
    m_staticGridId = 0;
  }
}