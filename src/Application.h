// Application.h
#pragma once
#include "ParticleSystem.h"
#include "Renderer.h"
#include "TetrisGame.h"
#include "UI.h"
#include <GLFW/glfw3.h>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <string>

class Application {
public:
  static constexpr int DEFAULT_WIDTH = 400;
  static constexpr int DEFAULT_HEIGHT = 600;
  static constexpr int MIN_WIDTH = 300;
  static constexpr int MIN_HEIGHT = 450;

  Application();
  ~Application();

  // Core lifecycle
  bool Initialize();
  void Run();
  void Shutdown();

  // Getters
  bool IsRunning() const { return m_isRunning; }
  GLFWwindow *GetWindow() const { return m_window.get(); }
  glm::vec2 GetWindowDimensions() const;
  double GetDeltaTime() const { return m_deltaTime; }

  // Configuration
  void SetBackgroundColor(const glm::vec4 &color);
  void SetVSync(bool enabled);

  // Callback setters
  void SetKeyCallback(std::function<void(int, int, int, int)> callback);
  void SetMouseButtonCallback(std::function<void(int, int, int)> callback);
  void SetCursorPosCallback(std::function<void(double, double)> callback);
  void SetFramebufferSizeCallback(std::function<void(int, int)> callback);

private:
  // Core components
  std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> m_window;
  std::unique_ptr<Renderer> m_renderer;
  std::unique_ptr<TetrisGame> m_tetrisGame;

  // --- UI's ---
  std::unique_ptr<UI> m_ui;
  std::unique_ptr<ParticleSystem> m_particleSystem;
  void EmitLineClearParticles(const PlaceResult &result);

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
  double m_lastHorizontalMoveTime = 0.0;
  double m_lastVerticalMoveTime = 0.0;
  double m_moveRepeatDelay = 0.15; // Initial delay
  double m_moveRepeatRate = 0.05;  // Repeat rate
  void ProcessGameplayInput(double currentTime);

  // Screen Shake State
  float m_screenShakeTimer;
  float m_screenShakeIntensity;
  void TriggerTetrisEffect(const PlaceResult &result);

  // User callbacks
  std::function<void(int, int, int, int)> m_keyCallback;
  std::function<void(int, int, int)> m_mouseButtonCallback;
  std::function<void(double, double)> m_cursorPosCallback;
  std::function<void(int, int)> m_framebufferSizeCallback;

  // Initialization
  void InitializeGLFW();
  void InitializeOpenGL();

  // Main loop
  void UpdateTiming();
  void Update();
  void HandleInput();
  void Render();

  // Utilities
  void UpdateWindowSize();
  bool IsKeyJustPressed(int key) const;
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
