// Application.cpp
#include "Application.h"
#include "Random.h"
#include <iostream>
#include <stdexcept>

Application::Application()
    : m_window(nullptr, glfwDestroyWindow), m_windowTitle("Tetris Game"),
      m_isRunning(false), m_vsyncEnabled(true),
      m_backgroundColor(0.05f, 0.05f, 0.08f, 1.0f),
      m_windowWidth(DEFAULT_WIDTH), m_windowHeight(DEFAULT_HEIGHT),
      m_framebufferWidth(DEFAULT_WIDTH), m_framebufferHeight(DEFAULT_HEIGHT),
      m_lastFrameTime(0.0), m_deltaTime(0.0) {
  std::fill(std::begin(m_keysPressed), std::end(m_keysPressed), false);
  std::fill(std::begin(m_keysJustPressed), std::end(m_keysJustPressed), false);
  m_screenShakeTimer = 0.0f;
  m_screenShakeIntensity = 0.0f;
}

Application::~Application() { Shutdown(); }

bool Application::Initialize() {
  try {
    InitializeGLFW();
    InitializeOpenGL();

    m_lastFrameTime = glfwGetTime();

    m_renderer = std::make_unique<Renderer>();
    if (!m_renderer->Initialize()) {
      throw std::runtime_error("Failed to initialize renderer");
    }

    m_ui = std::make_unique<UI>();
    if (!m_ui->Initialize()) {
      throw std::runtime_error("Failed to initialize UI system");
    }

    m_particleSystem = std::make_unique<ParticleSystem>();
    m_tetrisGame = std::make_unique<TetrisGame>();
    m_tetrisGame->SetCenterPosition(static_cast<float>(m_framebufferWidth),
                                    static_cast<float>(m_framebufferHeight),
                                    m_renderer.get());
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

  HandleInput();

  if (m_tetrisGame && !m_tetrisGame->IsGameOver()) {
    PlaceResult result = m_tetrisGame->Update(static_cast<float>(m_deltaTime));
    TriggerTetrisEffect(result);
  }

  if (m_ui) {
    m_ui->Update(static_cast<float>(m_deltaTime));
  }

  // Update the screen shake timer
  if (m_screenShakeTimer > 0.0f) {
    m_screenShakeTimer -= static_cast<float>(m_deltaTime);
    m_screenShakeIntensity =
        std::max(0.0f, 10.0f * (m_screenShakeTimer / 0.3f));
  } else {
    m_screenShakeTimer = 0.0f;
    m_screenShakeIntensity = 0.0f;
  }

  m_particleSystem->Update(static_cast<float>(m_deltaTime));

  ResetInputFrameState();
}

void Application::HandleInput() {
  if (!m_tetrisGame) {
    return;
  }

  if (IsKeyJustPressed(GLFW_KEY_R)) {
    m_tetrisGame->Reset();
    if (m_ui) {
      m_ui->Reset();
    }
    std::cout << "Game Reset!" << std::endl;
    return;
  }

  if (m_tetrisGame->IsGameOver()) {
    return;
  }

  ProcessGameplayInput(glfwGetTime());
}

bool Application::IsKeyJustPressed(int key) const {
  if (key >= 0 && key <= GLFW_KEY_LAST) {
    return m_keysJustPressed[key];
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
  int newFbWidth;
  int newFbHeight;
  glfwGetFramebufferSize(m_window.get(), &newFbWidth, &newFbHeight);

  if (newFbWidth != m_framebufferWidth || newFbHeight != m_framebufferHeight) {
    m_framebufferWidth = newFbWidth;
    m_framebufferHeight = newFbHeight;
    glViewport(0, 0, m_framebufferWidth, m_framebufferHeight);

    if (m_tetrisGame) {
      m_tetrisGame->SetCenterPosition(static_cast<float>(m_framebufferWidth),
                                      static_cast<float>(m_framebufferHeight),
                                      m_renderer.get());
    }
  }

  glClearColor(m_backgroundColor.r, m_backgroundColor.g, m_backgroundColor.b,
               m_backgroundColor.a);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  glm::mat4 gameProjection =
      glm::ortho(0.0f, static_cast<float>(m_framebufferWidth),
                 static_cast<float>(m_framebufferHeight), 0.0f, -1.0f, 1.0f);

  if (m_screenShakeTimer > 0.0f) {
    float xOffset =
        Random::Float(-m_screenShakeIntensity, m_screenShakeIntensity);
    float yOffset =
        Random::Float(-m_screenShakeIntensity, m_screenShakeIntensity);
    gameProjection =
        glm::translate(gameProjection, glm::vec3(xOffset, yOffset, 0.0f));
  }

  glm::mat4 uiProjection =
      glm::ortho(0.0f, static_cast<float>(m_framebufferWidth), 0.0f,
                 static_cast<float>(m_framebufferHeight));

  // Render Game
  if (m_renderer && m_tetrisGame) {
    m_renderer->BeginFrame(gameProjection);

    if (m_tetrisGame) {
      m_tetrisGame->Render(m_renderer.get());
    }

    if (m_particleSystem) {
      m_particleSystem->Render(m_renderer.get());
    }

    m_renderer->EndFrame();
  }

  // Render UI
  if (m_ui && m_tetrisGame) {
    m_ui->Render(m_renderer.get(), *m_tetrisGame, uiProjection,
                 static_cast<float>(m_framebufferWidth),
                 static_cast<float>(m_framebufferHeight));
  }

  // Swap buffers
  glfwSwapBuffers(m_window.get());
}

void Application::Shutdown() {
  m_tetrisGame.reset();
  m_renderer.reset();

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

void Application::ErrorCallback(int error, const char *description) {
  std::cerr << "GLFW Error (" << error << "): " << description << std::endl;
}

void Application::KeyCallback(GLFWwindow *window, int key, int scancode,
                              int action, int mods) {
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

  if (app->m_keyCallback) {
    app->m_keyCallback(key, scancode, action, mods);
  }

  if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
    app->m_isRunning = false;
  }
}

void Application::ResetInputFrameState() {
  for (int i = 0; i <= GLFW_KEY_LAST; ++i) {
    m_keysJustPressed[i] = false;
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

void Application::EmitLineClearParticles(const PlaceResult &result) {
  if (result.linesCleared == 0) {
    return;
  }

  const auto &cell = m_tetrisGame->GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 gridOffset = cell.GetGridOffsets();

  for (int lineIndex : result.clearedLineIndices) {
    float screenY = gridOffset.y +
                    ((lineIndex - Grid::BUFFER_ZONE) * cellSize) +
                    (cellSize / 2.0f);

    int numParticlesPerLine = 40;

    for (int i = 0; i < numParticlesPerLine; ++i) {
      Particle props;

      float screenX =
          gridOffset.x + Random::Float(0.0f, Grid::WIDTH * cellSize);
      props.position = {screenX, screenY};

      props.velocity = {Random::Float(-40.0f, 40.0f),
                        Random::Float(-80.0f, -20.0f)};

      props.color = {Random::Float(0.8f, 1.0f), Random::Float(0.8f, 1.0f),
                     Random::Float(0.8f, 1.0f), 1.0f};
      props.size = Random::Float(2.0f, 5.0f);
      props.life = Random::Float(0.5f, 1.2f);
      props.angularVelocity = Random::Float(-270.0f, 270.0f);

      m_particleSystem->Emit(props);
    }
  }
}

void Application::ProcessGameplayInput(double currentTime) {
  if (IsKeyJustPressed(GLFW_KEY_W) || IsKeyJustPressed(GLFW_KEY_UP)) {
    m_tetrisGame->Rotate();
  }

  if (IsKeyJustPressed(GLFW_KEY_SPACE)) {
    PlaceResult result = m_tetrisGame->Drop();
    TriggerTetrisEffect(result);
  }

  bool leftPressed = m_keysPressed[GLFW_KEY_A] || m_keysPressed[GLFW_KEY_LEFT];
  bool rightPressed =
      m_keysPressed[GLFW_KEY_D] || m_keysPressed[GLFW_KEY_RIGHT];

  if (IsKeyJustPressed(GLFW_KEY_A) || IsKeyJustPressed(GLFW_KEY_LEFT)) {
    m_tetrisGame->MoveLeft();
    m_lastHorizontalMoveTime = currentTime + m_moveRepeatDelay;
  } else if (IsKeyJustPressed(GLFW_KEY_D) || IsKeyJustPressed(GLFW_KEY_RIGHT)) {
    m_tetrisGame->MoveRight();
    m_lastHorizontalMoveTime = currentTime + m_moveRepeatDelay;
  }
  if (currentTime > m_lastHorizontalMoveTime) {
    if (leftPressed && !rightPressed) {
      m_tetrisGame->MoveLeft();
      m_lastHorizontalMoveTime = currentTime + m_moveRepeatRate;
    } else if (rightPressed && !leftPressed) {
      m_tetrisGame->MoveRight();
      m_lastHorizontalMoveTime = currentTime + m_moveRepeatRate;
    }
  }
  bool downPressed = m_keysPressed[GLFW_KEY_S] || m_keysPressed[GLFW_KEY_DOWN];

  if (IsKeyJustPressed(GLFW_KEY_S) || IsKeyJustPressed(GLFW_KEY_DOWN)) {
    PlaceResult result = m_tetrisGame->MoveDown();
    TriggerTetrisEffect(result);
    m_lastVerticalMoveTime = currentTime + m_moveRepeatDelay;
  }

  if (downPressed && currentTime > m_lastVerticalMoveTime) {
    PlaceResult result = m_tetrisGame->MoveDown();
    TriggerTetrisEffect(result);
    m_lastVerticalMoveTime = currentTime + m_moveRepeatRate;
  }
}

void Application::TriggerTetrisEffect(const PlaceResult &result) {
  if (result.linesCleared == 0) {
    return;
  }

  EmitLineClearParticles(result);

  if (result.linesCleared >= 4) {
    m_screenShakeTimer = 0.3f;
    m_screenShakeIntensity = 10.0f;
  }
}