// Application.cpp
#include "Application.h"
#include "GameStateManager.h"
#include "MainMenuState.h"
#include "Renderer.h"
#include "TextRenderer.h"
#include "UI/Button.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>

static float EaseOutBounce(float t) {
  constexpr float n1 = 7.5625f;
  constexpr float d1 = 2.75f;
  t = std::clamp(t, 0.0f, 1.0f);

  if (t < 1.0f / d1) {
    return n1 * t * t;
  }
  if (t < 2.0f / d1) {
    t -= 1.5f / d1;
    return (n1 * t * t) + 0.75f;
  }
  if (t < 2.5f / d1) {
    t -= 2.25f / d1;
    return (n1 * t * t) + 0.9375f;
  }
  t -= 2.625f / d1;
  return (n1 * t * t) + 0.984375f;
}

Application::Application()
    : m_window(nullptr, glfwDestroyWindow), m_windowTitle("Tetris Game"),
      m_isRunning(false), m_vsyncEnabled(true),
      m_backgroundColor(0.05f, 0.05f, 0.08f, 1.0f),
      m_windowWidth(DEFAULT_WIDTH), m_windowHeight(DEFAULT_HEIGHT),
      m_framebufferWidth(DEFAULT_WIDTH), m_framebufferHeight(DEFAULT_HEIGHT),
      m_lastFrameTime(0.0), m_deltaTime(0.0) {}

Application::~Application() { Shutdown(); }

void Application::Quit() {
  if (m_audioManager) {
    m_audioManager->Play(SFX_ID::MenuBack);
  }
  m_isRunning = false;
}

void Application::LoadFonts() {
  std::cout << "Loading menu state..." << std::endl;

  // Default UI Font (JetBrains Mono)
  m_textRenderer->LoadFont("Default", FontWeight::REGULAR,
                           "data/fonts/JetBrainsMono-SemiBold.ttf",
                           FontType::REGULAR, 20);
  // Using SpaceMono-Bold as the bold variant for our default font
  m_textRenderer->LoadFont("Default", FontWeight::BOLD,
                           "data/fonts/SpaceMono-Bold.ttf", FontType::REGULAR,
                           20);

  // Title Font (Bungee)
  m_textRenderer->LoadFont("Title", FontWeight::REGULAR,
                           "data/fonts/Bungee-Regular.ttf", FontType::REGULAR,
                           64);

  // Secondary Title / Heading Font (Russo One)
  m_textRenderer->LoadFont("Heading", FontWeight::REGULAR,
                           "data/fonts/RussoOne-Regular.ttf", FontType::REGULAR,
                           32);

  // Pixel-style Font (Press Start 2P)
  m_textRenderer->LoadFont("Pixel", FontWeight::REGULAR,
                           "data/fonts/PressStart2P-Regular.ttf",
                           FontType::REGULAR, 16);

  // Arcade-style Font (Arcade Classic)
  m_textRenderer->LoadFont("Arcade", FontWeight::REGULAR,
                           "data/fonts/Arcade Classic.ttf", FontType::REGULAR,
                           28);

  // Icon Font (Font Awesome)
  m_textRenderer->LoadFont("FontAwesome", FontWeight::REGULAR,
                           "data/fonts/fontawesome/fa-solid-900.ttf",
                           FontType::ICON, 18);

  m_textRenderer->BuildAtlas();
}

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

    m_audioManager = std::make_unique<AudioManager>();
    if (!m_audioManager->Initialize()) {
      std::cerr << "Failed to initialize audio system" << std::endl;
      throw std::runtime_error("Failed to initialize audio system");
    }

    LoadFonts();

    SetupExitPrompt();

    m_gameStateManager = std::make_unique<GameStateManager>(this);
    m_gameStateManager->PushState(std::make_unique<MainMenuState>());

    m_isRunning = true;
    std::cout << "Audio system initialized successfully" << std::endl;
    std::cout << "OpenGL Version: " << reinterpret_cast<const char *>(glGetString(GL_VERSION)) << std::endl;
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

void Application::SetupExitPrompt() {
  float fbWidth = static_cast<float>(m_framebufferWidth);
  float fbHeight = static_cast<float>(m_framebufferHeight);
  float panelWidth = 300.0f;
  float panelHeight = 150.0f;
  float panelX = (fbWidth - panelWidth) / 2.0f;
  float panelY = (fbHeight - panelHeight) / 2.0f;

  float buttonWidth = 120.0f;
  float buttonHeight = 40.0f;
  float buttonY = panelY + 20.0f;
  float buttonSpacing = 20.0f;
  float totalButtonsWidth = (buttonWidth * 2) + buttonSpacing;
  float buttonStartX = panelX + ((panelWidth - totalButtonsWidth) / 2.0f);

  ButtonStyle dangerStyle;
  dangerStyle.normalColor = {0.6f, 0.1f, 0.15f, 1.0f};   // Dark Red
  dangerStyle.selectedColor = {0.8f, 0.2f, 0.25f, 1.0f}; // Brighter Red
  dangerStyle.borderColor = {1.0f, 0.5f, 0.5f, 1.0f};    // Light Red border

  m_exitPromptButtons.clear();
  m_exitPromptButtons.emplace_back("No, Stay", glm::vec2(buttonStartX, buttonY),
                                   glm::vec2(buttonWidth, buttonHeight),
                                   [this]() { ToggleExitPrompt(); });

  m_exitPromptButtons.emplace_back(
      "Quit", glm::vec2(buttonStartX + buttonWidth + buttonSpacing, buttonY),
      glm::vec2(buttonWidth, buttonHeight), [this]() { Quit(); }, dangerStyle);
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

  if (m_isExitPromptActive) {
    HandleExitPromptInput();
    if (m_exitPromptAnimTimer > 0.0f) {
      m_exitPromptAnimTimer -= static_cast<float>(m_deltaTime) * 4.0f;
      m_exitPromptAnimTimer = std::max(0.0f, m_exitPromptAnimTimer);
    }
  } else {
    m_gameStateManager->HandleInput();
    m_gameStateManager->Update(static_cast<float>(m_deltaTime));
  }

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

  if (m_isExitPromptActive) {
    RenderExitPrompt();
  }

  glfwSwapBuffers(m_window.get());
}

void Application::RenderExitPrompt() {
  glm::vec2 fbSize = GetFramebufferDimensions();
  glm::mat4 projection = glm::ortho(0.0f, fbSize.x, 0.0f, fbSize.y);

  float animT = 1.0f - m_exitPromptAnimTimer;
  float scale = EaseOutBounce(animT);
  float alpha = animT;

  m_renderer->DrawQuad({0, 0, 0}, fbSize, {0.0f, 0.0f, 0.0f, 0.5f * alpha});

  float panelWidth = 400.0f;
  float panelHeight = 180.0f;
  float panelX = (fbSize.x - panelWidth) / 2.0f;
  float panelY = (fbSize.y - panelHeight) / 2.0f;
  glm::vec2 panelCenter = {panelX + (panelWidth / 2.0f),
                           panelY + (panelHeight / 2.0f)};

  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, glm::vec3(panelCenter, 0.0f));
  model = glm::scale(model, glm::vec3(scale, scale, 1.0f));
  model = glm::translate(model, glm::vec3(-panelCenter, 0.0f));
  glm::mat4 finalProjection = projection * model;

  m_renderer->DrawRoundedPanel({panelX, panelY}, {panelWidth, panelHeight},
                               {0.1f, 0.1f, 0.15f, 0.95f * alpha}, 8.0f, 2.0f,
                               {0.3f, 0.3f, 0.4f, alpha}, finalProjection);

  std::string title = "Are you sure you want to quit?";
  glm::vec2 textSize = m_textRenderer->MeasureText("Default", title, 1.0f);
  glm::vec2 textPos = {panelX + ((panelWidth - textSize.x) / 2.0f),
                       panelY + panelHeight - 50.0f};
  glm::vec4 textColor = {1.0f, 1.0f, 1.0f, alpha};
  m_textRenderer->RenderText("Default", finalProjection, title, textPos.x,
                             textPos.y, 1.0f, textColor);

  for (size_t i = 0; i < m_exitPromptButtons.size(); ++i) {
    bool isSelected = (static_cast<int>(i) == m_selectedExitButton);
    m_exitPromptButtons[i].Render(m_renderer.get(), m_textRenderer.get(),
                                  finalProjection, isSelected);
  }
}

void Application::HandleExitPromptInput() {
  if (IsKeyJustPressed(GLFW_KEY_LEFT) || IsKeyJustPressed(GLFW_KEY_A)) {
    m_selectedExitButton = (m_selectedExitButton - 1 + 2) % 2;
  }
  if (IsKeyJustPressed(GLFW_KEY_RIGHT) || IsKeyJustPressed(GLFW_KEY_D)) {
    m_selectedExitButton = (m_selectedExitButton + 1) % 2;
  }
  if (IsKeyJustPressed(GLFW_KEY_ENTER) || IsKeyJustPressed(GLFW_KEY_SPACE)) {
    if (m_selectedExitButton >= 0 &&
        m_selectedExitButton < static_cast<int>(m_exitPromptButtons.size())) {
      m_exitPromptButtons[m_selectedExitButton].onClick();
      return;
    }
  }

  glm::vec2 mousePos = GetMousePosition();
  glm::vec2 windowSize = GetWindowDimensions();
  glm::vec2 fbSize = GetFramebufferDimensions();

  if (windowSize.x > 0.0f) {
    mousePos.x *= (fbSize.x / windowSize.x);
  }
  if (windowSize.y > 0.0f) {
    mousePos.y *= (fbSize.y / windowSize.y);
  }
  mousePos.y = fbSize.y - mousePos.y;

  for (size_t i = 0; i < m_exitPromptButtons.size(); ++i) {
    const auto &button = m_exitPromptButtons[i];
    if (mousePos.x >= button.position.x &&
        mousePos.x <= button.position.x + button.size.x &&
        mousePos.y >= button.position.y &&
        mousePos.y <= button.position.y + button.size.y) {
      m_selectedExitButton = static_cast<int>(i);
      if (IsMouseButtonJustPressed(GLFW_MOUSE_BUTTON_LEFT)) {
        button.onClick();
        return;
      }
    }
  }
}

void Application::ToggleExitPrompt() {
  m_isExitPromptActive = !m_isExitPromptActive;
  if (m_isExitPromptActive) {
    m_exitPromptAnimTimer = 1.0f;
    m_selectedExitButton = 0;
  }
}

void Application::Shutdown() {
  m_gameStateManager.reset();
  m_audioManager.reset();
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
    app->ToggleExitPrompt();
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

    app->SetupExitPrompt();

    if (app->m_gameStateManager && !app->m_gameStateManager->IsEmpty()) {
      app->m_gameStateManager->GetCurrentState()->OnResize(width, height);
    }
  }
}

void Application::WindowCloseCallback(GLFWwindow *window) {
  Application *app =
      static_cast<Application *>(glfwGetWindowUserPointer(window));
  if (app != nullptr) {
    if (!app->m_isExitPromptActive) {
      app->ToggleExitPrompt();
    }
  }
}