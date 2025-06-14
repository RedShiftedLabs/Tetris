#pragma once

#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <string>
#include <vector>

// Forward declarations
class Renderer;
class TextRenderer;
class GameStateManager;
struct Button; // Forward declare Button struct

class Application {
public:
  static constexpr int DEFAULT_WIDTH = 400;
  static constexpr int DEFAULT_HEIGHT = 600;
  static constexpr int MIN_WIDTH = 260;
  static constexpr int MIN_HEIGHT = 560;

  Application();
  ~Application();

  // Core lifecycle
  bool Initialize();
  void Run();
  void Quit();

  // Getters

  bool IsRunning() const { return m_isRunning; }
  GLFWwindow *GetWindow() const { return m_window.get(); }
  glm::vec2 GetWindowDimensions() const;
  glm::vec2 GetFramebufferDimensions() const {
    return {static_cast<float>(m_framebufferWidth),
            static_cast<float>(m_framebufferHeight)};
  }
  double GetDeltaTime() const { return m_deltaTime; }
  bool IsVSyncEnabled() const { return m_vsyncEnabled; }

  // Input Getters
  bool IsKeyJustPressed(int key) const;
  bool IsMouseButtonJustPressed(int button) const;
  glm::vec2 GetMousePosition() const { return m_mousePos; }

  Renderer *GetRenderer() const { return m_renderer.get(); }
  TextRenderer *GetTextRenderer() const { return m_textRenderer.get(); }
  GameStateManager *GetStateManager() const { return m_gameStateManager.get(); }

  const bool *GetKeysPressed() const { return m_keysPressed; }

  // Configuration
  void SetBackgroundColor(const glm::vec4 &color);
  void SetVSync(bool enabled);
  void ToggleExitPrompt();

private:
  // Core components
  std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> m_window;
  std::unique_ptr<Renderer> m_renderer;
  std::unique_ptr<TextRenderer> m_textRenderer;
  std::unique_ptr<GameStateManager> m_gameStateManager;

  // Window properties
  std::string m_windowTitle;
  bool m_isRunning;
  bool m_vsyncEnabled;
  glm::vec4 m_backgroundColor;

  // Window dimensions
  int m_windowWidth;
  int m_windowHeight;
  int m_framebufferWidth;
  int m_framebufferHeight;

  // Timing
  double m_lastFrameTime;
  double m_deltaTime;

  // Input tracking
  bool m_keysPressed[GLFW_KEY_LAST + 1] = {};
  bool m_keysJustPressed[GLFW_KEY_LAST + 1] = {};
  bool m_mouseButtonsPressed[GLFW_MOUSE_BUTTON_LAST + 1] = {};
  bool m_mouseButtonsJustPressed[GLFW_MOUSE_BUTTON_LAST + 1] = {};
  glm::vec2 m_mousePos{0.0f, 0.0f};

  // Exit Prompt state
  bool m_isExitPromptActive = false;
  float m_exitPromptAnimTimer = 0.0f;
  std::vector<Button> m_exitPromptButtons;
  int m_selectedExitButton = 0;

  // Initialization
  void InitializeGLFW();
  void InitializeOpenGL();
  void SetupExitPrompt();

  // Main loop
  void UpdateTiming();
  void Update();
  void Render();
  void Shutdown();

  // Exit Prompt methods
  void HandleExitPromptInput();
  void RenderExitPrompt();

  // Utilities
  void UpdateWindowSize();
  void ResetInputFrameState();

  // Static callbacks
  static void ErrorCallback(int error, const char *description);
  static void KeyCallback(GLFWwindow *window, int key, int scancode, int action,
                          int mods);
  static void MouseButtonCallback(GLFWwindow *window, int button, int action,
                                  int mods);
  static void CursorPosCallback(GLFWwindow *window, double xpos, double ypos);
  static void FramebufferSizeCallback(GLFWwindow *window, int width,
                                      int height);
  static void WindowCloseCallback(GLFWwindow *window);
};