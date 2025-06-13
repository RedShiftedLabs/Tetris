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

PlaceResult Grid::clearCompleteLines() {
  PlaceResult result;
  std::array<std::array<int, WIDTH>, ACTUAL_HEIGHT> newGrid;
  for (auto &row : newGrid) {
    row.fill(CELL_EMPTY);
  }

  int writeRow = ACTUAL_HEIGHT - 1;
  for (int readRow = ACTUAL_HEIGHT - 1; readRow >= 0; --readRow) {
    bool isComplete = true;
    for (int x = 0; x < WIDTH; ++x) {
      if (m_grid[readRow][x] == CELL_EMPTY) {
        isComplete = false;
        break;
      }
    }

    if (isComplete) {
      result.clearedLineIndices.push_back(readRow);
    } else {
      newGrid[writeRow] = m_grid[readRow];
      writeRow--;
    }
  }

  if (!result.clearedLineIndices.empty()) {
    result.linesCleared = static_cast<int>(result.clearedLineIndices.size());
    m_grid = newGrid;
  }

  std::sort(result.clearedLineIndices.begin(), result.clearedLineIndices.end());

  return result;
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