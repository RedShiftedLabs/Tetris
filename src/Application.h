#pragma once

#include "Renderer.h"
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <string>

class Application {
public:
  Application();
  ~Application();

  // Prevent copying
  Application(const Application &) = delete;
  Application &operator=(const Application &) = delete;

  bool Initialize();
  void Run();
  void Shutdown();

  // Getters
  GLFWwindow *GetWindow() const { return m_window.get(); }
  glm::vec2 GetWindowDimensions() const;
  bool IsRunning() const { return m_isRunning; }

  // Setters
  void SetBackgroundColor(const glm::vec4 &color);
  void SetVSync(bool enabled);

  // Event callbacks
  void SetKeyCallback(std::function<void(int, int, int, int)> callback);
  void SetMouseButtonCallback(std::function<void(int, int, int)> callback);
  void SetCursorPosCallback(std::function<void(double, double)> callback);
  void SetFramebufferSizeCallback(std::function<void(int, int)> callback);

private:
  // GLFW window deleter
  struct GLFWwindowDeleter {
    void operator()(GLFWwindow *window) {
      if (window != nullptr) {
        glfwDestroyWindow(window);
      }
    }
  };

  std::unique_ptr<GLFWwindow, GLFWwindowDeleter> m_window;
  std::string m_windowTitle;
  bool m_isRunning;
  bool m_vsyncEnabled;

  // Rendering state
  glm::vec4 m_backgroundColor;
  int m_windowWidth, m_windowHeight;
  int m_framebufferWidth, m_framebufferHeight;

  // Timing
  double m_lastFrameTime;
  double m_deltaTime;

  // User callbacks
  std::function<void(int, int, int, int)> m_keyCallback;
  std::function<void(int, int, int)> m_mouseButtonCallback;
  std::function<void(double, double)> m_cursorPosCallback;
  std::function<void(int, int)> m_framebufferSizeCallback;

  // Renderer
  std::unique_ptr<Renderer> m_renderer;

  // Window settings
  static constexpr int DEFAULT_WIDTH = 1350;
  static constexpr int DEFAULT_HEIGHT = 720;
  static constexpr int MIN_WIDTH = 800;
  static constexpr int MIN_HEIGHT = 600;

  // Private methods
  void InitializeGLFW();
  void InitializeOpenGL();
  void Update();
  void Render();
  void UpdateTiming();
  void UpdateWindowSize();

  // Static callback functions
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