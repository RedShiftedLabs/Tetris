#pragma once

#include "AudioManager.h"
#include <glad/glad.h>
#include <SDL.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <string>
#include <vector>

class Renderer;
class TextRenderer;
class GameStateManager;
struct Button;

class Application {
public:
  static constexpr int DEFAULT_WIDTH = 400;
  static constexpr int DEFAULT_HEIGHT = 600;
  static constexpr int MIN_WIDTH = 260;
  static constexpr int MIN_HEIGHT = 560;

  Application();
  ~Application();

  bool Initialize();
  void Run();
  void Quit();

  bool IsRunning() const { return m_isRunning; }
  SDL_Window *GetWindow() const { return m_window; }
  SDL_GLContext GetGLContext() const { return m_glContext; }
  glm::vec2 GetWindowDimensions() const;
  glm::vec2 GetFramebufferDimensions() const {
    return {static_cast<float>(m_framebufferWidth),
            static_cast<float>(m_framebufferHeight)};
  }
  double GetDeltaTime() const { return m_deltaTime; }
  bool IsVSyncEnabled() const { return m_vsyncEnabled; }

  bool IsKeyJustPressed(int key) const;
  bool IsMouseButtonJustPressed(int button) const;
  glm::vec2 GetMousePosition() const { return m_mousePos; }

  Renderer *GetRenderer() const { return m_renderer.get(); }
  TextRenderer *GetTextRenderer() const { return m_textRenderer.get(); }
  GameStateManager *GetStateManager() const { return m_gameStateManager.get(); }

  const bool *GetKeysPressed() const { return m_keysPressed; }

  void SetBackgroundColor(const glm::vec4 &color);
  void SetVSync(bool enabled);
  void ToggleExitPrompt();

  AudioManager *GetAudioManager() const { return m_audioManager.get(); }

private:
  SDL_Window *m_window = nullptr;
  SDL_GLContext m_glContext = nullptr;
  std::unique_ptr<Renderer> m_renderer;
  std::unique_ptr<TextRenderer> m_textRenderer;
  std::unique_ptr<GameStateManager> m_gameStateManager;
  std::unique_ptr<AudioManager> m_audioManager;

  std::string m_windowTitle;
  bool m_isRunning;
  bool m_vsyncEnabled;
  glm::vec4 m_backgroundColor;

  int m_windowWidth;
  int m_windowHeight;
  int m_framebufferWidth;
  int m_framebufferHeight;

  double m_lastFrameTime;
  double m_deltaTime;

  bool m_keysPressed[SDL_NUM_SCANCODES] = {};
  bool m_keysJustPressed[SDL_NUM_SCANCODES] = {};
  bool m_mouseButtonsPressed[5] = {}; // SDL supports 5 mouse buttons commonly
  bool m_mouseButtonsJustPressed[5] = {};
  glm::vec2 m_mousePos{0.0f, 0.0f};

  bool m_isExitPromptActive = false;
  float m_exitPromptAnimTimer = 0.0f;
  std::vector<Button> m_exitPromptButtons;
  int m_selectedExitButton = 0;

  void InitializeSDL();
  void InitializeOpenGL();
  void SetupExitPrompt();
  void LoadFonts();

  void UpdateTiming();
  void Update();
  void Render();
  void Shutdown();

  void HandleExitPromptInput();
  void RenderExitPrompt();

  void UpdateWindowSize();
  void ResetInputFrameState();

  static void ErrorCallback(int error, const char *description);
  // SDL event handling (no callbacks, handled in Poll method)
  void HandleSDLEvent(const SDL_Event &event);
  static void CursorPosCallback(GLFWwindow *window, double xpos, double ypos);
  static void FramebufferSizeCallback(GLFWwindow *window, int width,
                                      int height);
  static void WindowCloseCallback(GLFWwindow *window);
};