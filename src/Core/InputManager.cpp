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
    m_mousePos.x = static_cast<float>(event.motion.x);
    m_mousePos.y = static_cast<float>(event.motion.y);
    break;
  }
}

void InputManager::ResetFrameState() {
  std::fill(std::begin(m_keysJustPressed), std::end(m_keysJustPressed), false);
  std::fill(std::begin(m_mouseButtonsJustPressed),
            std::end(m_mouseButtonsJustPressed), false);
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

  // Handle keyboard navigation - DOWN/S
  if (IsKeyJustPressed(Keys::DOWN) || IsKeyJustPressed(Keys::S)) {
    selectedButton = (selectedButton + 1) % buttons.size();
    // Audio should be handled by caller or callback
    return false; // Just navigation, not activation
  }

  // Handle keyboard navigation - UP/W
  if (IsKeyJustPressed(Keys::UP) || IsKeyJustPressed(Keys::W)) {
    selectedButton = (selectedButton - 1 + buttons.size()) % buttons.size();
    return false;
  }

  // Handle keyboard activation - ENTER/SPACE
  if (IsKeyJustPressed(Keys::ENTER) || IsKeyJustPressed(Keys::SPACE)) {
    if (selectedButton >= 0 &&
        static_cast<size_t>(selectedButton) < buttons.size()) {
      buttons[selectedButton].onClick();
      return true;
    }
  }

  // Handle mouse navigation
  glm::vec2 convertedMousePos =
      GetMousePositionInFramebuffer(windowSize, framebufferSize);

  for (size_t i = 0; i < buttons.size(); ++i) {
    const auto &button = buttons[i];
    if (button.IsHovered(convertedMousePos)) {
      selectedButton = static_cast<int>(i);

      if (IsMouseButtonJustPressed(MouseButtons::LEFT)) {
        button.onClick();
        return true;
      }
    }
  }

  return false;
}
