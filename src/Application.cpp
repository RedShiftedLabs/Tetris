// Application.cpp
#include "Application.h"
#include "Grid.h"
#include "TetrisCell.h"
#include "Tetromino.h"
#include "glm/fwd.hpp"
#include <iostream>
#include <stdexcept>

Application::Application()
    : m_window(nullptr), m_windowTitle("Tetris"), m_isRunning(false),
      m_vsyncEnabled(true), m_backgroundColor(0.1f, 0.1f, 0.1f, 1.0f),
      m_windowWidth(DEFAULT_WIDTH), m_windowHeight(DEFAULT_HEIGHT),
      m_framebufferWidth(DEFAULT_WIDTH), m_framebufferHeight(DEFAULT_HEIGHT),
      m_lastFrameTime(0.0), m_deltaTime(0.0) {}

Application::~Application() { Shutdown(); }

bool Application::Initialize() {
  try {
    InitializeGLFW();
    InitializeOpenGL();

    // Set up timing
    m_lastFrameTime = glfwGetTime();

    m_isRunning = true;
    std::cout << "Application initialized successfully" << std::endl;
    std::cout << "OpenGL Version: " << glGetString(GL_VERSION) << std::endl;
    std::cout << "GLSL Version: " << glGetString(GL_SHADING_LANGUAGE_VERSION)
              << std::endl;

    m_renderer = std::make_unique<Renderer>();
    if (!m_renderer->Initialize()) {
      throw std::runtime_error("Failed to initialize renderer");
    }

    return true;
  } catch (const std::exception &e) {
    std::cerr << "Initialization failed: " << e.what() << std::endl;
    Shutdown();
    return false;
  }
}

void Application::InitializeGLFW() {
  glfwSetErrorCallback(ErrorCallback);

  if (glfwInit() == 0) {
    throw std::runtime_error("Failed to initialize GLFW");
  }

  // Set OpenGL context hints
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
  glfwWindowHint(GLFW_SAMPLES, 4); // 4x MSAA

#ifdef __APPLE__
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

  // Create window
  GLFWwindow *window = glfwCreateWindow(
      m_windowWidth, m_windowHeight, m_windowTitle.c_str(), nullptr, nullptr);

  if (window == nullptr) {
    glfwTerminate();
    throw std::runtime_error("Failed to create GLFW window");
  }

  m_window.reset(window);

  // Set window limits
  glfwSetWindowSizeLimits(window, MIN_WIDTH, MIN_HEIGHT, GLFW_DONT_CARE,
                          GLFW_DONT_CARE);

  // Make context current and set user pointer
  glfwMakeContextCurrent(window);
  glfwSetWindowUserPointer(window, this);

  // Set up callbacks
  glfwSetKeyCallback(window, KeyCallback);
  glfwSetMouseButtonCallback(window, MouseButtonCallback);
  glfwSetCursorPosCallback(window, CursorPosCallback);
  glfwSetFramebufferSizeCallback(window, FramebufferSizeCallback);
  glfwSetWindowCloseCallback(window, WindowCloseCallback);

  // Set VSync
  glfwSwapInterval(m_vsyncEnabled ? 1 : 0);
}

void Application::InitializeOpenGL() {
  if (gladLoadGLLoader((GLADloadproc)glfwGetProcAddress) == 0) {
    throw std::runtime_error("Failed to initialize GLAD");
  }

  // Get initial framebuffer size
  glfwGetFramebufferSize(m_window.get(), &m_framebufferWidth,
                         &m_framebufferHeight);

  // Enable OpenGL features
  glEnable(GL_MULTISAMPLE); // Enable MSAA
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  // Set initial viewport
  glViewport(0, 0, m_framebufferWidth, m_framebufferHeight);
}

void Application::Run() {
  while (m_isRunning && (glfwWindowShouldClose(m_window.get()) == 0)) {
    UpdateTiming();
    Update();
    Render();
  }
}

void Application::UpdateTiming() {
  double currentTime = glfwGetTime();
  m_deltaTime = currentTime - m_lastFrameTime;
  m_lastFrameTime = currentTime;
}

void Application::Update() {
  glfwPollEvents();
  UpdateWindowSize();
}

void Application::UpdateWindowSize() {
  int newWidth;
  int newHeight;
  glfwGetWindowSize(m_window.get(), &newWidth, &newHeight);

  if (newWidth != m_windowWidth || newHeight != m_windowHeight) {
    m_windowWidth = newWidth;
    m_windowHeight = newHeight;
  }
}

void Application::Render() {
  // Update framebuffer size if changed
  int newFbWidth;
  int newFbHeight;
  glfwGetFramebufferSize(m_window.get(), &newFbWidth, &newFbHeight);

  if (newFbWidth != m_framebufferWidth || newFbHeight != m_framebufferHeight) {
    m_framebufferWidth = newFbWidth;
    m_framebufferHeight = newFbHeight;
    glViewport(0, 0, m_framebufferWidth, m_framebufferHeight);
  }

  // Clear screen
  glClearColor(m_backgroundColor.r, m_backgroundColor.g, m_backgroundColor.b,
               m_backgroundColor.a);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  // Create pixel-perfect projection matrix
  // (0,0) at top-left, (width, height) at bottom-right
  glm::mat4 projection =
      glm::ortho(0.0f, static_cast<float>(m_framebufferWidth),
                 static_cast<float>(m_framebufferHeight), 0.0f, -1.0f, 1.0f);

  // Calculate centered position for the game area
  const float cellSize = 40.0f;
  const float gameAreaWidth = Grid::WIDTH * cellSize;
  const float gameAreaHeight = Grid::HEIGHT * cellSize;

  // Center the game area in the window
  const float centerX =
      (static_cast<float>(m_framebufferWidth) - gameAreaWidth) * 0.5f;
  const float centerY =
      (static_cast<float>(m_framebufferHeight) - gameAreaHeight) * 0.5f;

  // Create centered tetromino and cell
  Tetromino tPiece(TetrominoType::O, 5, 2);
  TetrisCell cell(cellSize);
  Grid grid;

  // Set the grid offset to center the game area
  cell.SetGridOffset(centerX, centerY);

  // Begin rendering
  if (m_renderer) {
    m_renderer->BeginFrame(projection);

    // Draw the tetromino (it will use the cell's grid offset)
    tPiece.Draw(m_renderer.get(), cell);

    // Draw the grid with centered offset
    Grid::RenderGrid(m_renderer.get(), cell.GetSize(),
                     glm::vec4(0.3f, 0.3f, 0.3f, 1.0f), cell.GetGridOffsets());

    m_renderer->EndFrame();
  }

  // Swap buffers
  glfwSwapBuffers(m_window.get());
}

void Application::Shutdown() {
  if (m_window) {
    m_window.reset();
  }
  glfwTerminate();
  m_isRunning = false;
}

glm::vec2 Application::GetWindowDimensions() const {
  return glm::vec2(static_cast<float>(m_windowWidth),
                   static_cast<float>(m_windowHeight));
}

void Application::SetBackgroundColor(const glm::vec4 &color) {
  m_backgroundColor = color;
}

void Application::SetVSync(bool enabled) {
  m_vsyncEnabled = enabled;
  if (m_window) {
    glfwSwapInterval(enabled ? 1 : 0);
  }
}

void Application::SetKeyCallback(
    std::function<void(int, int, int, int)> callback) {
  m_keyCallback = std::move(callback);
}

void Application::SetMouseButtonCallback(
    std::function<void(int, int, int)> callback) {
  m_mouseButtonCallback = std::move(callback);
}

void Application::SetCursorPosCallback(
    std::function<void(double, double)> callback) {
  m_cursorPosCallback = std::move(callback);
}

void Application::SetFramebufferSizeCallback(
    std::function<void(int, int)> callback) {
  m_framebufferSizeCallback = std::move(callback);
}

// Static callback implementations
void Application::ErrorCallback(int error, const char *description) {
  std::cerr << "GLFW Error (" << error << "): " << description << std::endl;
}

void Application::KeyCallback(GLFWwindow *window, int key, int scancode,
                              int action, int mods) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if ((app != nullptr) && app->m_keyCallback) {
    app->m_keyCallback(key, scancode, action, mods);
  }

  // Built-in escape key handling
  if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
    app->m_isRunning = false;
  }
}

void Application::MouseButtonCallback(GLFWwindow *window, int button,
                                      int action, int mods) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if ((app != nullptr) && app->m_mouseButtonCallback) {
    app->m_mouseButtonCallback(button, action, mods);
  }
}

void Application::CursorPosCallback(GLFWwindow *window, double xpos,
                                    double ypos) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if ((app != nullptr) && app->m_cursorPosCallback) {
    app->m_cursorPosCallback(xpos, ypos);
  }
}

void Application::FramebufferSizeCallback(GLFWwindow *window, int width,
                                          int height) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if ((app != nullptr) && app->m_framebufferSizeCallback) {
    app->m_framebufferSizeCallback(width, height);
  }
}

void Application::WindowCloseCallback(GLFWwindow *window) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if (app != nullptr) {
    app->m_isRunning = false;
  }
}