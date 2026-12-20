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

  // Gamepad support
  bool IsGamepadButtonPressed(int button) const;
  bool IsGamepadButtonJustPressed(int button) const;
  float GetGamepadAxis(int axis) const; // -1.0 to 1.0

private:
  bool m_keysPressed[SDL_SCANCODE_COUNT] = {};
  bool m_keysJustPressed[SDL_SCANCODE_COUNT] = {};
  bool m_mouseButtonsPressed[5] = {};
  bool m_mouseButtonsJustPressed[5] = {};
  bool m_mouseMoved = false;
  glm::vec2 m_mousePos{0.0f, 0.0f};

  // Gamepad state
  SDL_Gamepad *m_gamepad = nullptr;
  bool m_gamepadButtonsPressed[SDL_GAMEPAD_BUTTON_COUNT] = {};
  bool m_gamepadButtonsJustPressed[SDL_GAMEPAD_BUTTON_COUNT] = {};
  float m_gamepadAxes[SDL_GAMEPAD_AXIS_COUNT] = {};
};
