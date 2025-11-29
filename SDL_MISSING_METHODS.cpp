// Add these methods after HandleSDLEvent in Application.cpp

void Application::SetBackgroundColor(const glm::vec4 &color) {
  m_backgroundColor = color;
}

void Application::SetVSync(bool enabled) {
  m_vsyncEnabled = enabled;
  if (m_window) {
    SDL_GL_SetSwapInterval(enabled ? 1 : 0);
  }
}

void Application::ResetInputFrameState() {
  std::fill(std::begin(m_keysJustPressed), std::end(m_keysJustPressed), false);
  std::fill(std::begin(m_mouseButtonsJustPressed),
            std::end(m_mouseButtonsJustPressed), false);
}

void Application::ErrorCallback(int error, const char *description) {
  std::println("SDL Error ('{}'): {}", error, description);
}
