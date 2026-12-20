#pragma once

#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <vector>

struct Button;

class InputManager {
public:
  InputManager();
  ~InputManager();
  int LastKey() const { return m_lastKey; }
  int LastButton(int player) const { return m_pads[player].last; }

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
  bool IsGamepadButtonPressed(int button, int player = 0) const;
  bool IsGamepadButtonJustPressed(int button, int player = 0) const;

private:
  bool m_keysPressed[SDL_SCANCODE_COUNT] = {};
  bool m_keysJustPressed[SDL_SCANCODE_COUNT] = {};
  bool m_mouseButtonsPressed[5] = {};
  bool m_mouseButtonsJustPressed[5] = {};
  bool m_mouseMoved = false;
  glm::vec2 m_mousePos{0.0f, 0.0f};

  int m_lastKey = -1;
  struct Pad {
    SDL_Gamepad *device = nullptr;
    int last = -1;
    bool held[SDL_GAMEPAD_BUTTON_COUNT] = {};
    bool pressed[SDL_GAMEPAD_BUTTON_COUNT] = {};
  } m_pads[2];
};
