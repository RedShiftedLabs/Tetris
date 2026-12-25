#pragma once

#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <string>
#include <vector>

struct Button;

class InputManager {
public:
  InputManager();
  ~InputManager();
  [[nodiscard]] int LastKey() const {
    return m_lastKey;
  }
  [[nodiscard]] int LastButton(int player) const {
    return m_pads[player].last;
  }

  void HandleEvent(const SDL_Event &event);
  void ResetFrameState();

  [[nodiscard]] bool IsKeyPressed(int key) const;
  [[nodiscard]] bool IsKeyJustPressed(int key) const;
  [[nodiscard]] bool IsMouseButtonPressed(int button) const;
  [[nodiscard]] bool IsMouseButtonJustPressed(int button) const;
  [[nodiscard]] bool IsMouseButtonJustReleased(int button) const;
  [[nodiscard]] float WheelDeltaY() const { return m_wheelY; }
  [[nodiscard]] bool MouseMoved() const { return m_mouseMoved; }
  [[nodiscard]] glm::vec2 GetMousePosition() const {
    return m_mousePos;
  }

  // Helper to convert mouse coordinates
  [[nodiscard]] glm::vec2
  GetMousePositionInFramebuffer(const glm::vec2 &windowSize,
                                const glm::vec2 &framebufferSize) const;

  // Menu navigation helper
  bool HandleMenuNavigation(std::vector<Button> &buttons, int &selectedButton,
                            const glm::vec2 &windowSize,
                            const glm::vec2 &framebufferSize) const;

  // Gamepad support
  [[nodiscard]] bool IsGamepadButtonPressed(int button, int player = 0) const;
  [[nodiscard]] bool IsGamepadButtonJustPressed(int button, int player = 0) const;
  [[nodiscard]] bool HasGamepad(int player = 0) const;
  [[nodiscard]] bool UsingGamepad() const;
  [[nodiscard]] std::string GamepadButtonName(int button, int player = 0,
      bool compact = false) const;

private:
  bool m_keysPressed[SDL_SCANCODE_COUNT] = {};
  bool m_keysJustPressed[SDL_SCANCODE_COUNT] = {};
  bool m_mouseButtonsPressed[5] = {};
  bool m_mouseButtonsJustPressed[5] = {};
  bool m_mouseButtonsJustReleased[5] = {};
  float m_wheelY = 0.0f;
  bool m_mouseMoved = false;
  bool m_usingGamepad = false;
  glm::vec2 m_mousePos{0.0f, 0.0f};

  int m_lastKey = -1;
  struct Pad {
    SDL_Gamepad *device = nullptr;
    int last = -1;
    bool held[SDL_GAMEPAD_BUTTON_COUNT] = {};
    bool pressed[SDL_GAMEPAD_BUTTON_COUNT] = {};
  } m_pads[2];
};
