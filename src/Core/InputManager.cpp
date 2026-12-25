#include "InputManager.h"
#include "Keys.h"
#include "UI/Button.h"
#include <algorithm>
#include <array>

InputManager::InputManager() = default;
InputManager::~InputManager() {
  for (auto &p : m_pads)
    if (p.device) {
      SDL_CloseGamepad(p.device);
    }
}

void InputManager::HandleEvent(const SDL_Event &event) {
  switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
      m_usingGamepad = false;
      if (event.key.repeat == 0 && event.key.scancode < SDL_SCANCODE_COUNT) {
        if (!m_keysPressed[event.key.scancode]) {
          m_keysJustPressed[event.key.scancode] = true;
          m_lastKey = event.key.scancode;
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
      m_usingGamepad = false;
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
      m_mousePos = {event.button.x, event.button.y};
      int button = event.button.button;
      if (button >= 1 && button <= 5) {
        if (m_mouseButtonsPressed[button - 1]) {
          m_mouseButtonsJustReleased[button - 1] = true;
        }
        m_mouseButtonsPressed[button - 1] = false;
      }
      break;
    }

    case SDL_EVENT_MOUSE_WHEEL:
      m_wheelY += event.wheel.y;
      break;

    case SDL_EVENT_MOUSE_MOTION:
      m_mouseMoved = true;
      m_mousePos.x = static_cast<float>(event.motion.x);
      m_mousePos.y = static_cast<float>(event.motion.y);
      break;

    case SDL_EVENT_WINDOW_FOCUS_LOST:
      ResetFrameState();
      std::fill_n(m_keysPressed, SDL_SCANCODE_COUNT, false);
      std::fill_n(m_mouseButtonsPressed, 5, false);
      for (auto &p : m_pads) {
        std::fill_n(p.held, SDL_GAMEPAD_BUTTON_COUNT, false);
      }
      break;
    case SDL_EVENT_GAMEPAD_ADDED:
      for (auto &p : m_pads)
        if (!p.device) {
          p.device = SDL_OpenGamepad(event.gdevice.which);
          break;
        }
      break;
    case SDL_EVENT_GAMEPAD_REMOVED:
      for (auto &p : m_pads)
        if (p.device && SDL_GetGamepadID(p.device) == event.gdevice.which) {
          SDL_CloseGamepad(p.device);
          p = {};
        }
      if (!HasGamepad(0) && !HasGamepad(1)) {
        m_usingGamepad = false;
      }
      break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
      for (auto &p : m_pads)
        if (p.device && SDL_GetGamepadID(p.device) == event.gbutton.which) {
          int b = event.gbutton.button;
          if (b >= SDL_GAMEPAD_BUTTON_COUNT) {
            break;
          }
          bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
          if (down) {
            m_usingGamepad = true;
            if (!p.held[b]) {
              p.pressed[b] = true;
              p.last = b;
            }
          }
          p.held[b] = down;
        }
      break;
  }
}

void InputManager::ResetFrameState() {
  m_mouseMoved = false;
  m_wheelY = 0.0f;
  std::fill(std::begin(m_keysJustPressed), std::end(m_keysJustPressed), false);
  std::fill(std::begin(m_mouseButtonsJustPressed),
            std::end(m_mouseButtonsJustPressed), false);
  std::fill(std::begin(m_mouseButtonsJustReleased),
            std::end(m_mouseButtonsJustReleased), false);
  m_lastKey = -1;
  for (auto &p : m_pads) {
    p.last = -1;
    std::fill_n(p.pressed, SDL_GAMEPAD_BUTTON_COUNT, false);
  }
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

bool InputManager::IsMouseButtonJustReleased(int button) const {
  if (button >= 1 && button <= 5) {
    return m_mouseButtonsJustReleased[button - 1];
  }
  return false;
}

bool InputManager::IsGamepadButtonPressed(int button, int player) const {
  return player >= 0 && player < 2 && button >= 0 &&
         button < SDL_GAMEPAD_BUTTON_COUNT && m_pads[player].held[button];
}
bool InputManager::IsGamepadButtonJustPressed(int button, int player) const {
  return player >= 0 && player < 2 && button >= 0 &&
         button < SDL_GAMEPAD_BUTTON_COUNT && m_pads[player].pressed[button];
}

bool InputManager::HasGamepad(int player) const {
  return player >= 0 && player < 2 && m_pads[player].device != nullptr;
}

bool InputManager::UsingGamepad() const {
  return m_usingGamepad && (HasGamepad(0) || HasGamepad(1));
}

std::string InputManager::GamepadButtonName(int button, int player,
    bool compact) const {
  const auto btn = static_cast<SDL_GamepadButton>(button);
  SDL_Gamepad *pad =
    (player >= 0 && player < 2) ? m_pads[player].device : nullptr;
  if (!pad && player == 0 && m_pads[1].device) {
    pad = m_pads[1].device;
  }
  if (pad) {
    switch (SDL_GetGamepadButtonLabel(pad, btn)) {
      case SDL_GAMEPAD_BUTTON_LABEL_A:
        return "A";
      case SDL_GAMEPAD_BUTTON_LABEL_B:
        return "B";
      case SDL_GAMEPAD_BUTTON_LABEL_X:
        return "X";
      case SDL_GAMEPAD_BUTTON_LABEL_Y:
        return "Y";
      case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
        return "Cross";
      case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
        return "Circle";
      case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:
        return "Square";
      case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
        return compact ? "Tri" : "Triangle";
      default:
        break;
    }
  }
  static constexpr std::array fullNames{
    "South",       "East",          "West",           "North",
    "Back",        "Guide",         "Start",          "Left stick",
    "Right stick", "Left shoulder", "Right shoulder", "D-pad up",
    "D-pad down",  "D-pad left",    "D-pad right"};
  static constexpr std::array shortNames{
    "South", "East",  "West",   "North",  "Back",
    "Guide", "Start", "L3",     "R3",     "LB",
    "RB",    "D-Up",  "D-Down", "D-Left", "D-Right"};
  if (button >= 0 && static_cast<size_t>(button) < fullNames.size()) {
    return compact ? shortNames[button] : fullNames[button];
  }
  const char *sdlName = SDL_GetGamepadStringForButton(btn);
  return sdlName ? sdlName : "-";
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
                                        const glm::vec2 &framebufferSize) const {
  if (buttons.empty()) {
    return false;
  }

  if (IsKeyJustPressed(Keys::DOWN) || IsKeyJustPressed(Keys::S) ||
      IsKeyJustPressed(Keys::RIGHT) || IsKeyJustPressed(Keys::D) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_DOWN)) {
    selectedButton = static_cast<int>((selectedButton + 1) % buttons.size());
    // Audio should be handled by caller or callback
    return false; // Just navigation, not activation
  }

  if (IsKeyJustPressed(Keys::UP) || IsKeyJustPressed(Keys::W) ||
      IsKeyJustPressed(Keys::LEFT) || IsKeyJustPressed(Keys::A) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT) ||
      IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_UP)) {
    selectedButton = static_cast<int>((selectedButton - 1 + buttons.size()) % buttons.size());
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
  if (!m_mouseMoved && !IsMouseButtonJustPressed(MouseButtons::LEFT)) {
    return false;
  }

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
