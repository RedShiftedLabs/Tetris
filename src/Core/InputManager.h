#pragma once

#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <vector>

struct Button;

class InputManager {
public:
  InputManager();
  ~InputManager() = default;

  void HandleEvent(const SDL_Event &event);
  void ResetFrameState();

  bool IsKeyPressed(int key) const;
  bool IsKeyJustPressed(int key) const;
  bool IsMouseButtonPressed(int button) const;
  bool IsMouseButtonJustPressed(int button) const;
  glm::vec2 GetMousePosition() const { return m_mousePos; }

  // Helper to convert mouse coordinates
  glm::vec2
  GetMousePositionInFramebuffer(const glm::vec2 &windowSize,
                                const glm::vec2 &framebufferSize) const;

  // Menu navigation helper
  bool HandleMenuNavigation(std::vector<Button> &buttons, int &selectedButton,
                            const glm::vec2 &windowSize,
                            const glm::vec2 &framebufferSize);

private:
  bool m_keysPressed[SDL_SCANCODE_COUNT] = {};
  bool m_keysJustPressed[SDL_SCANCODE_COUNT] = {};
  bool m_mouseButtonsPressed[5] = {};
  bool m_mouseButtonsJustPressed[5] = {};
  glm::vec2 m_mousePos{0.0f, 0.0f};
};
