// SDL Event Handler implementation
// Add this after the Update method in Application.cpp

void Application::HandleSDLEvent(const SDL_Event &event) {
  switch (event.type) {
    case SDL_QUIT:
      if (!m_isExitPromptActive) {
        ToggleExitPrompt();
      }
      break;

    case SDL_KEYDOWN:
      if (event.key.repeat == 0 && event.key.keysym.scancode < SDL_NUM_SCANCODES) {
        if (!m_keysPressed[event.key.keysym.scancode]) {
          m_keysJustPressed[event.key.keysym.scancode] = true;
        }
        m_keysPressed[event.key.keysym.scancode] = true;
      }
      // Handle ESC key
      if (event.key.keysym.scancode == SDL_SCANCODE_ESCAPE && event.key.repeat == 0) {
        ToggleExitPrompt();
      }
      break;

    case SDL_KEYUP:
      if (event.key.keysym.scancode < SDL_NUM_SCANCODES) {
        m_keysPressed[event.key.keysym.scancode] = false;
      }
      break;

    case SDL_MOUSEBUTTONDOWN: {
      int button = event.button.button;
      if (button >= 1 && button <= 5) {
        if (!m_mouseButtonsPressed[button - 1]) {
          m_mouseButtonsJustPressed[button - 1] = true;
        }
        m_mouseButtonsPressed[button - 1] = true;
      }
      break;
    }

    case SDL_MOUSEBUTTONUP: {
      int button = event.button.button;
      if (button >= 1 && button <= 5) {
        m_mouseButtonsPressed[button - 1] = false;
      }
      break;
    }

    case SDL_MOUSEMOTION:
      m_mousePos.x = static_cast<float>(event.motion.x);
      m_mousePos.y = static_cast<float>(event.motion.y);
      break;

    case SDL_WINDOWEVENT:
      if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
        m_framebufferWidth = event.window.data1;
        m_framebufferHeight = event.window.data2;
        glViewport(0, 0, m_framebufferWidth, m_framebufferHeight);
        SetupExitPrompt();
        if (m_gameStateManager && !m_gameStateManager->IsEmpty()) {
          m_gameStateManager->GetCurrentState()->OnResize(m_framebufferWidth, m_framebufferHeight);
        }
      }
      break;
  }
}
