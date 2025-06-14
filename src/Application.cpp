// Application.cpp
#include "Application.h"
#include "GameStateManager.h"
#include "MainMenuState.h"
#include "Renderer.h"
#include "TextRenderer.h"
#include <GLFW/glfw3.h>
#include <iostream>
#include <stdexcept>

Application::Application()
    : m_window(nullptr, glfwDestroyWindow), m_windowTitle("Tetris Game"),
      m_isRunning(false), m_vsyncEnabled(true),
      m_backgroundColor(0.05f, 0.05f, 0.08f, 1.0f),
      m_windowWidth(DEFAULT_WIDTH), m_windowHeight(DEFAULT_HEIGHT),
      m_framebufferWidth(DEFAULT_WIDTH), m_framebufferHeight(DEFAULT_HEIGHT),
      m_lastFrameTime(0.0), m_deltaTime(0.0) {}

Application::~Application() { Shutdown(); }

void Application::Quit() { m_isRunning = false; }

bool Application::Initialize() {
  try {
    InitializeGLFW();
    InitializeOpenGL();

    m_lastFrameTime = glfwGetTime();

    m_renderer = std::make_unique<Renderer>();
    if (!m_renderer->Initialize()) {
      throw std::runtime_error("Failed to initialize renderer");
    }

    m_textRenderer = std::make_unique<TextRenderer>();
    m_textRenderer->Initialize();

    // Pre-load all fonts required by the application to avoid re-building the
    // atlas later.
    std::cout << "Loading fonts..." << std::endl;
    m_textRenderer->LoadFont("Default", "data/fonts/JetBrainsMono-SemiBold.ttf",
                             FontType::REGULAR, 20);
    m_textRenderer->LoadFont("TitleLarge",
                             "data/fonts/JetBrainsMono-SemiBold.ttf",
                             FontType::REGULAR, 64);
    m_textRenderer->LoadFont("Title", "data/fonts/JetBrainsMono-SemiBold.ttf",
                             FontType::REGULAR, 32);
    m_textRenderer->LoadFont("FontAwesome",
                             "data/fonts/fontawesome/fa-solid-900.ttf",
                             FontType::ICON, 18);
    m_textRenderer
        ->BuildAtlas(); // Build the atlas once after loading all fonts.

    m_gameStateManager = std::make_unique<GameStateManager>(this);
    m_gameStateManager->PushState(std::make_unique<MainMenuState>());

    m_isRunning = true;
    std::cout << "Tetris Game initialized successfully" << std::endl;
    std::cout << "OpenGL Version: " << glGetString(GL_VERSION) << std::endl;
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
  while (m_isRunning && !m_gameStateManager->IsEmpty() &&
         (glfwWindowShouldClose(m_window.get()) == 0)) {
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
  m_gameStateManager->HandleInput();
  m_gameStateManager->Update(static_cast<float>(m_deltaTime));
  ResetInputFrameState();
}

bool Application::IsKeyJustPressed(int key) const {
  if (key >= 0 && key <= GLFW_KEY_LAST) {
    return m_keysJustPressed[key];
  }
  return false;
}

bool Application::IsMouseButtonJustPressed(int button) const {
  if (button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST) {
    return m_mouseButtonsJustPressed[button];
  }
  return false;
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
  glClearColor(m_backgroundColor.r, m_backgroundColor.g, m_backgroundColor.b,
               m_backgroundColor.a);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  m_gameStateManager->Render(m_renderer.get());
  glfwSwapBuffers(m_window.get());
}

void Application::Shutdown() {
  m_gameStateManager.reset();
  m_textRenderer.reset();
  m_renderer.reset();

  if (m_window) {
    m_window.reset();
  }

  glfwTerminate();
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

void Application::ErrorCallback(int error, const char *description) {
  std::cerr << "GLFW Error (" << error << "): " << description << std::endl;
}

void Application::KeyCallback(GLFWwindow *window, int key,
                              [[maybe_unused]] int scancode, int action,
                              [[maybe_unused]] int mods) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if (app == nullptr) {
    return;
  }

  if (key >= 0 && key <= GLFW_KEY_LAST) {
    if (action == GLFW_PRESS) {
      if (!app->m_keysPressed[key]) {
        app->m_keysJustPressed[key] = true;
      }
      app->m_keysPressed[key] = true;
    } else if (action == GLFW_RELEASE) {
      app->m_keysPressed[key] = false;
    }
  }

  if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
    app->Quit();
  }
}

void Application::ResetInputFrameState() {
  std::fill(std::begin(m_keysJustPressed), std::end(m_keysJustPressed), false);
  std::fill(std::begin(m_mouseButtonsJustPressed),
            std::end(m_mouseButtonsJustPressed), false);
}

void Application::MouseButtonCallback(GLFWwindow *window, int button,
                                      int action, [[maybe_unused]] int mods) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if (app == nullptr) {
    return;
  }

  if (button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST) {
    if (action == GLFW_PRESS) {
      if (!app->m_mouseButtonsPressed[button]) {
        app->m_mouseButtonsJustPressed[button] = true;
      }
      app->m_mouseButtonsPressed[button] = true;
    } else if (action == GLFW_RELEASE) {
      app->m_mouseButtonsPressed[button] = false;
    }
  }
}

void Application::CursorPosCallback(GLFWwindow *window, double xpos,
                                    double ypos) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if (app == nullptr) {
    return;
  }

  app->m_mousePos.x = static_cast<float>(xpos);
  app->m_mousePos.y = static_cast<float>(ypos);
}

void Application::FramebufferSizeCallback(GLFWwindow *window, int width,
                                          int height) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if (app != nullptr) {
    app->m_framebufferWidth = width;
    app->m_framebufferHeight = height;

    glViewport(0, 0, width, height);

    if (app->m_gameStateManager && !app->m_gameStateManager->IsEmpty()) {
      app->m_gameStateManager->GetCurrentState()->OnResize(width, height);
    }
  }
}

void Application::WindowCloseCallback(GLFWwindow *window) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if (app != nullptr) {
    app->Quit();
  }
}