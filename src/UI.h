// src/UI.h

#pragma once

#include "Renderer.h"
#include "TetrisGame.h"
#include "TextRenderer.h"
#include <memory>
#include <string>

class UI {
public:
  UI();
  ~UI();

  // Loads fonts and prepares the UI system.
  bool Initialize();

  // Draws all UI elements.
  void Render(Renderer *renderer, const TetrisGame &game,
              const glm::mat4 &projection, float framebufferWidth,
              float framebufferHeight);

private:
  std::unique_ptr<TextRenderer> m_textRenderer;
  std::unique_ptr<TextRenderer> m_iconRenderer;
};