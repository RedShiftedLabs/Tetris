#include "Grid.h"
#include <algorithm>
#include <utility>

Grid::Grid() : m_renderer(nullptr), m_staticGridId(0), m_hasStaticGrid(false) {
  clear();
}

Grid::~Grid() {
  if (m_hasStaticGrid && (m_renderer != nullptr)) {
    m_renderer->DestroyStaticGrid(m_staticGridId);
  }
}

Grid::Grid(Grid &&other) noexcept
    : m_grid(std::move(other.m_grid)), m_renderer(other.m_renderer),
      m_staticGridId(other.m_staticGridId),
      m_hasStaticGrid(other.m_hasStaticGrid) {
  other.m_hasStaticGrid = false;
  other.m_renderer = nullptr;
}

Grid &Grid::operator=(Grid &&other) noexcept {
  if (this != &other) {
    if (m_hasStaticGrid && (m_renderer != nullptr)) {
      m_renderer->DestroyStaticGrid(m_staticGridId);
    }

    m_grid = std::move(other.m_grid);
    m_renderer = other.m_renderer;
    m_staticGridId = other.m_staticGridId;
    m_hasStaticGrid = other.m_hasStaticGrid;

    other.m_renderer = nullptr;
  }
  return *this;
}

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

bool Grid::pushGarbage(int count, int holeX) {
  if (count <= 0) {
    return true;
  }
  const int safeHole = std::clamp(holeX, 0, WIDTH - 1);
  bool overflow = count > ACTUAL_HEIGHT;
  const int shift = std::min(count, ACTUAL_HEIGHT);
  for (int y = 0; y < shift; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      if (m_grid[y][x] != CELL_EMPTY) {
        overflow = true;
      }
    }
  }
  for (int y = 0; y < ACTUAL_HEIGHT - shift; ++y) {
    m_grid[y] = m_grid[y + shift];
  }
  for (int y = ACTUAL_HEIGHT - shift; y < ACTUAL_HEIGHT; ++y) {
    m_grid[y].fill(CELL_GARBAGE);
    m_grid[y][safeHole] = CELL_EMPTY;
  }
  return !overflow;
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
  if (m_hasStaticGrid && (m_renderer != nullptr)) {
    m_renderer->DestroyStaticGrid(m_staticGridId);
    m_hasStaticGrid = false;
  }

  m_renderer = renderer;
  if (m_renderer != nullptr) {
    m_staticGridId = m_renderer->CreateStaticGrid(WIDTH, VISIBLE_HEIGHT,
                                                  cellSize, gridOffsets);
    m_hasStaticGrid = true;
  }
}

void Grid::RenderStaticGrid(const glm::vec4 &lineColor) const {
  if (m_hasStaticGrid && (m_renderer != nullptr)) {
    m_renderer->DrawStaticGrid(m_staticGridId, lineColor);
  }
}