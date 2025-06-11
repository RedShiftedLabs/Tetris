#pragma once
#include "Renderer.h"
#include <array>
#include <vector>

class Grid {
public:
  static constexpr int WIDTH = 10;
  static constexpr int VISIBLE_HEIGHT = 20;
  static constexpr int BUFFER_ZONE = 2;
  static constexpr int ACTUAL_HEIGHT = VISIBLE_HEIGHT + BUFFER_ZONE;
  static constexpr int CELL_EMPTY = 0;

  Grid();

  // Core grid operations
  void clear();
  bool isEmpty(int x, int y) const;
  int getCell(int x, int y) const;
  void setCell(int x, int y, int value);

  // Line clearing
  std::vector<int> findCompleteLines() const;
  void clearLines(const std::vector<int> &lines);
  int clearCompleteLines(); // Returns number of lines cleared

  // Validation
  static bool isValidPosition(int x, int y);

  // Optimized rendering - create static grid once
  void InitializeStaticGrid(Renderer *renderer, float cellSize,
                            const glm::vec2 &gridOffsets = glm::vec2(0.0f));
  void RenderStaticGrid(Renderer *renderer,
                        const glm::vec4 &lineColor = glm::vec4(1.0f, 1.0f, 1.0f,
                                                               1.0f)) const;
  void DestroyStaticGrid(Renderer *renderer);

private:
  std::array<std::array<int, WIDTH>, ACTUAL_HEIGHT> m_grid;
  uint32_t m_staticGridId;
  bool m_hasStaticGrid;

  void dropLinesAbove(int clearedLine);
};