#pragma once
#include "Renderer.h"
#include <array>
#include <vector>

struct PlaceResult {
  int linesCleared = 0;
  int points = 0;
  int attackSent = 0;
  int garbageCanceled = 0;
  std::vector<int> clearedLineIndices;
  bool locked = false;
  bool tSpin = false;
  bool tSpinMini = false;
  bool perfect = false;
  bool backToBack = false;
};

class Grid {
public:
  static constexpr int WIDTH = 10;
  static constexpr int VISIBLE_HEIGHT = 20;
  static constexpr int BUFFER_ZONE = 2;
  static constexpr int ACTUAL_HEIGHT = VISIBLE_HEIGHT + BUFFER_ZONE;
  static constexpr int CELL_EMPTY = 0;
  static constexpr int CELL_GARBAGE = 8;

  Grid();
  ~Grid();

  Grid(const Grid &) = delete;
  Grid &operator=(const Grid &) = delete;

  Grid(Grid &&) noexcept;
  Grid &operator=(Grid &&) noexcept;

  void clear();
  [[nodiscard]] bool isEmpty(int x, int y) const;
  [[nodiscard]] int getCell(int x, int y) const;
  void setCell(int x, int y, int value);

  PlaceResult clearCompleteLines();
  bool pushGarbage(int count, int holeX);

  static bool isValidPosition(int x, int y);

  void InitializeStaticGrid(Renderer *renderer, float cellSize,
                            const glm::vec2 &gridOffsets = glm::vec2(0.0f));
  void RenderStaticGrid(const glm::vec4 &lineColor = glm::vec4(1.0f, 1.0f, 1.0f,
                                                               1.0f)) const;

private:
  std::array<std::array<int, WIDTH>, ACTUAL_HEIGHT> m_grid{};
  Renderer *m_renderer = nullptr;
  uint32_t m_staticGridId = 0;
  bool m_hasStaticGrid;
};
