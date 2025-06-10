#pragma once
#include "Renderer.h"
#include <array>
#include <vector>

class Grid {
public:
  static constexpr int WIDTH = 10;
  static constexpr int HEIGHT = 20;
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
  static void RenderGridWithStyles(
      Renderer *renderer, float cellSize,
      const glm::vec4 &primaryLineColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
      const glm::vec4 &secondaryLineColor = glm::vec4(0.5f, 0.5f, 0.5f, 0.3f),
      glm::vec2 gridOffsets = glm::vec2(0.0f, 0.0f),
      float primaryLineWidth = 2.0f, float secondaryLineWidth = 1.0f);
  static void RenderGrid(
      Renderer *renderer, float cellSize,
      const glm::vec4 &primaryLineColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f),
      glm::vec2 gridOffsets = glm::vec2(0.0f, 0.0f));

private:
  std::array<std::array<int, WIDTH>, HEIGHT> m_grid;
  void dropLinesAbove(int clearedLine);
  static void DrawGridLines(Renderer *renderer, float cellSize,
                            const glm::vec4 &lineColor, glm::vec2 gridOffsets,
                            int gridWidth, int gridHeight);
};