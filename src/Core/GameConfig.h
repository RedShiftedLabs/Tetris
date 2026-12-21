#pragma once
#include <glm/vec4.hpp>

namespace GameConfig {
  constexpr int DefaultWindowWidth = 960;
  constexpr int DefaultWindowHeight = 800;
  constexpr int MinWindowWidth = 400;
  constexpr int MinWindowHeight = 600;
  constexpr char WindowTitle[] = "Tetris";

  constexpr glm::vec4 ClearColor{0.1f, 0.1f, 0.15f, 1.0f};
} // namespace GameConfig
