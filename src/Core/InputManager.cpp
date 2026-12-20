#include "InputManager.h"
#include "Keys.h"
#include "UI/Button.h"
#include <algorithm>

InputManager::InputManager() {
  std::fill(std::begin(m_keysPressed), std::end(m_keysPressed), false);
  std::fill(std::begin(m_keysJustPressed), std::end(m_keysJustPressed), false);
  std::fill(std::begin(m_mouseButtonsPressed), std::end(m_mouseButtonsPressed),
            false);
  std::fill(std::begin(m_mouseButtonsJustPressed),
            std::end(m_mouseButtonsJustPressed), false);
  std::fill(std::begin(m_gamepadButtonsPressed),
            std::end(m_gamepadButtonsPressed), false);
  std::fill(std::begin(m_gamepadButtonsJustPressed),
            std::end(m_gamepadButtonsJustPressed), false);
  std::fill(std::begin(m_gamepadAxes), std::end(m_gamepadAxes), 0.0f);
}

void InputManager::HandleEvent(const SDL_Event &event) {
  switch (event.type) {
  case SDL_EVENT_KEY_DOWN:
    if (event.key.repeat == 0 && event.key.scancode < SDL_SCANCODE_COUNT) {
      if (!m_keysPressed[event.key.scancode]) {
        m_keysJustPressed[event.key.scancode] = true;
      }
      m_keysPressed[event.key.scancode] = true;
    }
    break;

  case SDL_EVENT_KEY_UP:
    if (event.key.scancode < SDL_SCANCODE_COUNT) {
      m_keysPressed[event.key.scancode] = false;
    }
    break;

  case SDL_EVENT_MOUSE_BUTTON_DOWN: {
    m_mousePos = {event.button.x, event.button.y};
    int button = event.button.button;
    if (button >= 1 && button <= 5) {
      if (!m_mouseButtonsPressed[button - 1]) {
        m_mouseButtonsJustPressed[button - 1] = true;
      }
      m_mouseButtonsPressed[button - 1] = true;
    }
    break;
  }

  case SDL_EVENT_MOUSE_BUTTON_UP: {
    int button = event.button.button;
    if (button >= 1 && button <= 5) {
      m_mouseButtonsPressed[button - 1] = false;
    }
    break;
  }

  case SDL_EVENT_MOUSE_MOTION:
    m_mouseMoved = true;
    m_mousePos.x = static_cast<float>(event.motion.x);
    m_mousePos.y = static_cast<float>(event.motion.y);
    break;

  case SDL_EVENT_GAMEPAD_ADDED:
    if (!m_gamepad) {
      m_gamepad = SDL_OpenGamepad(event.gdevice.which);
    }
    break;

  case SDL_EVENT_GAMEPAD_REMOVED:
    if (m_gamepad && SDL_GetGamepadID(m_gamepad) == event.gdevice.which) {
      SDL_CloseGamepad(m_gamepad);
      m_gamepad = nullptr;
    }
    break;

  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    if (event.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
      if (!m_gamepadButtonsPressed[event.gbutton.button]) {
        m_gamepadButtonsJustPressed[event.gbutton.button] = true;
      }
      m_gamepadButtonsPressed[event.gbutton.button] = true;
    }
    break;

  case SDL_EVENT_GAMEPAD_BUTTON_UP:
    if (event.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
      m_gamepadButtonsPressed[event.gbutton.button] = false;
    }
    break;

  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    if (event.gaxis.axis < SDL_GAMEPAD_AXIS_COUNT) {
      // Normalize to -1.0 to 1.0
      float value = event.gaxis.value / 32767.0f;
      m_gamepadAxes[event.gaxis.axis] = value;
    }
    break;
  }
}

void InputManager::ResetFrameState() {
  m_mouseMoved = false;
  std::fill(std::begin(m_keysJustPressed), std::end(m_keysJustPressed), false);
  std::fill(std::begin(m_mouseButtonsJustPressed),
            std::end(m_mouseButtonsJustPressed), false);
  std::fill(std::begin(m_gamepadButtonsJustPressed),
            std::end(m_gamepadButtonsJustPressed), false);
}

bool InputManager::IsKeyPressed(int key) const {
  if (key >= 0 && key < SDL_SCANCODE_COUNT) {
    return m_keysPressed[key];
  }
  return false;
}

bool InputManager::IsKeyJustPressed(int key) const {
  if (key >= 0 && key < SDL_SCANCODE_COUNT) {
    return m_keysJustPressed[key];
  }
  return false;
}

bool InputManager::IsMouseButtonPressed(int button) const {
  if (button >= 1 && button <= 5) {
    return m_mouseButtonsPressed[button - 1];
  }
  return false;
}

bool InputManager::IsMouseButtonJustPressed(int button) const {
  if (button >= 1 && button <= 5) {
    return m_mouseButtonsJustPressed[button - 1];
  }
  return false;
}

bool InputManager::IsGamepadButtonPressed(int button) const {
  if (button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT) {
    return m_gamepadButtonsPressed[button];
  }
  return false;
}

bool InputManager::IsGamepadButtonJustPressed(int button) const {
  if (button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT) {
    return m_gamepadButtonsJustPressed[button];
  }
  return false;
}

float InputManager::GetGamepadAxis(int axis) const {
  if (axis >= 0 && axis < SDL_GAMEPAD_AXIS_COUNT) {
    return m_gamepadAxes[axis];
  }
  return 0.0f;
}

glm::vec2 InputManager::GetMousePositionInFramebuffer(
    const glm::vec2 &windowSize, const glm::vec2 &framebufferSize) const {
  glm::vec2 converted = m_mousePos;

  if (windowSize.x > 0.0f) {
    converted.x *= (framebufferSize.x / windowSize.x);
  }
  if (windowSize.y > 0.0f) {
    converted.y *= (framebufferSize.y / windowSize.y);
  }

  // Invert Y for UI space
  converted.y = framebufferSize.y - converted.y;

  return converted;
}

bool InputManager::HandleMenuNavigation(std::vector<Button> &buttons,
                                        int &selectedButton,
                                        const glm::vec2 &windowSize,
                                        const glm::vec2 &framebufferSize) {
  if (buttons.empty()) {
    return false;
  }

  if (IsKeyJustPressed(Keys::DOWN) || IsKeyJustPressed(Keys::S) ||
      IsKeyJustPressed(Keys::RIGHT) || IsKeyJustPressed(Keys::D) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_DOWN)) {
    selectedButton = (selectedButton + 1) % buttons.size();
    // Audio should be handled by caller or callback
    return false; // Just navigation, not activation
  }

  if (IsKeyJustPressed(Keys::UP) || IsKeyJustPressed(Keys::W) ||
      IsKeyJustPressed(Keys::LEFT) || IsKeyJustPressed(Keys::A) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_UP)) {
    selectedButton = (selectedButton - 1 + buttons.size()) % buttons.size();
    return false;
  }

  // Handle keyboard activation - ENTER/SPACE
  if (IsKeyJustPressed(Keys::ENTER) || IsKeyJustPressed(Keys::SPACE) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_SOUTH)) {
    if (selectedButton >= 0 &&
        static_cast<size_t>(selectedButton) < buttons.size()) {
      // The action may destroy the current menu.
      auto action = buttons[selectedButton].onClick;
      action();
      return true;
    }
  }

  // A stationary cursor must not undo keyboard or controller selection.
  if (!m_mouseMoved && !IsMouseButtonJustPressed(MouseButtons::LEFT))
    return false;

  glm::vec2 convertedMousePos =
      GetMousePositionInFramebuffer(windowSize, framebufferSize);

  for (size_t i = 0; i < buttons.size(); ++i) {
    const auto &button = buttons[i];
    if (button.IsHovered(convertedMousePos)) {
      selectedButton = static_cast<int>(i);

      if (IsMouseButtonJustPressed(MouseButtons::LEFT)) {
        auto action = button.onClick;
        action();
        return true;
      }
    }
  }

  return false;
}
