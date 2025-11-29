// Application.cpp
#include "Application.h"
#include "GameStateManager.h"
#include "Keys.h"
#include "MainMenuState.h"
#include "Renderer.h"
#include "TextRenderer.h"
#include "UI/Button.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <print>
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
    : m_window(nullptr), m_glContext(nullptr), m_windowTitle("Tetris Game"),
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
  std::println("Loading fonts...");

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
    InitializeSDL();
    InitializeOpenGL();

    m_lastFrameTime = SDL_GetTicks() / 1000.0;

    m_renderer = std::make_unique<Renderer>();
    if (!m_renderer->Initialize()) {
      throw std::runtime_error("Failed to initialize renderer");
    }

    m_textRenderer = std::make_unique<TextRenderer>();
    m_textRenderer->Initialize();

    m_audioManager = std::make_unique<AudioManager>();
    if (!m_audioManager->Initialize()) {
      std::println("Failed to initialize audio system");
      std::println("Continuing without audio...");
      throw std::runtime_error("Failed to initialize audio system");
    }

    LoadFonts();

    SetupExitPrompt();

    m_gameStateManager = std::make_unique<GameStateManager>(this);
    m_gameStateManager->PushState(std::make_unique<MainMenuState>());

    m_isRunning = true;
    std::println("Tetris Game initialized successfully");
    std::println("OpenGL Version: {}",
                 reinterpret_cast<const char *>(glGetString(GL_VERSION)));
    return true;
  } catch (const std::exception &e) {
    std::println("Initialization failed: {}", e.what());
    Shutdown();
    return false;
  }
}

void Application::InitializeSDL() {
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
    throw std::runtime_error(std::string("Failed to initialize SDL: ") + SDL_GetError());
  }

  // Set OpenGL context attributes
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
  SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4); // 4x MSAA

#ifdef __APPLE__
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif

  // Create window (SDL3 removed SDL_WINDOW_SHOWN flag)
  m_window = SDL_CreateWindow(
      m_windowTitle.c_str(),
      m_windowWidth, m_windowHeight,
      SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE
  );

  if (m_window == nullptr) {
    SDL_Quit();
    throw std::runtime_error(std::string("Failed to create SDL window: ") + SDL_GetError());
  }

  // Set window minimum size
  SDL_SetWindowMinimumSize(m_window, MIN_WIDTH, MIN_HEIGHT);

  // Create OpenGL context
  m_glContext = SDL_GL_CreateContext(m_window);
  if (m_glContext == nullptr) {
    SDL_DestroyWindow(m_window);
    SDL_Quit();
    throw std::runtime_error(std::string("Failed to create OpenGL context: ") + SDL_GetError());
  }

  // Set VSync
  SDL_GL_SetSwapInterval(m_vsyncEnabled ? 1 : 0);
}

void Application::InitializeOpenGL() {
  if (gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress) == 0) {
    throw std::runtime_error("Failed to initialize GLAD");
  }

  // Get logical window size
  SDL_GetWindowSize(m_window, &m_windowWidth, &m_windowHeight);
  
  // Use pixel dimensions for framebuffer - matches GLFW's glfwGetFramebufferSize
  // This is the actual rendering resolution (2x on Retina displays)
  SDL_GetWindowSizeInPixels(m_window, &m_framebufferWidth, &m_framebufferHeight);

  // Enable OpenGL features
  glEnable(GL_MULTISAMPLE); // Enable MSAA
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  // Set viewport to same pixel dimensions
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
  SDL_Event event;
  while (m_isRunning && !m_gameStateManager->IsEmpty()) {
    // Process events
    while (SDL_PollEvent(&event)) {
      HandleSDLEvent(event);
    }
    
    UpdateTiming();
    Update();
    Render();
  }
}

void Application::UpdateTiming() {
  double currentTime = SDL_GetTicks() / 1000.0;
  m_deltaTime = currentTime - m_lastFrameTime;
  m_lastFrameTime = currentTime;
}

void Application::Update() {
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
  if (key >= 0 && key < SDL_SCANCODE_COUNT) {
    return m_keysJustPressed[key];
  }
  return false;
}

bool Application::IsMouseButtonJustPressed(int button) const {
  // SDL mouse buttons are 1-5, we store them as 0-4
  if (button >= 1 && button <= 5) {
    return m_mouseButtonsJustPressed[button - 1];
  }
  return false;
}

void Application::UpdateWindowSize() {
  int newWidth;
  int newHeight;
  SDL_GetWindowSize(m_window, &newWidth, &newHeight);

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

  SDL_GL_SwapWindow(m_window);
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
  if (IsKeyJustPressed(Keys::LEFT) || IsKeyJustPressed(Keys::A)) {
    m_selectedExitButton = (m_selectedExitButton - 1 + 2) % 2;
  }
  if (IsKeyJustPressed(Keys::RIGHT) || IsKeyJustPressed(Keys::D)) {
    m_selectedExitButton = (m_selectedExitButton + 1) % 2;
  }
  if (IsKeyJustPressed(Keys::ENTER) || IsKeyJustPressed(Keys::SPACE)) {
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
      if (IsMouseButtonJustPressed(MouseButtons::LEFT)) {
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

  if (m_glContext) {
    SDL_GL_DestroyContext(m_glContext);
    m_glContext = nullptr;
  }

  if (m_window) {
    SDL_DestroyWindow(m_window);
    m_window = nullptr;
  }

  SDL_Quit();
}

glm::vec2 Application::GetWindowDimensions() const {
  return glm::vec2(static_cast<float>(m_windowWidth),
                   static_cast<float>(m_windowHeight));
}

void Application::HandleSDLEvent(const SDL_Event &event) {
  switch (event.type) {
    case SDL_EVENT_QUIT:
      if (!m_isExitPromptActive) {
        ToggleExitPrompt();
      }
      break;

    case SDL_EVENT_KEY_DOWN:
      if (event.key.repeat == 0 && event.key.scancode < SDL_SCANCODE_COUNT) {
        if (!m_keysPressed[event.key.scancode]) {
          m_keysJustPressed[event.key.scancode] = true;
        }
        m_keysPressed[event.key.scancode] = true;
      }
      // Handle ESC key
      if (event.key.scancode == SDL_SCANCODE_ESCAPE && event.key.repeat == 0) {
        ToggleExitPrompt();
      }
      break;

    case SDL_EVENT_KEY_UP:
      if (event.key.scancode < SDL_SCANCODE_COUNT) {
        m_keysPressed[event.key.scancode] = false;
      }
      break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
      int button = event.button.button;
      if (button >= 1 && button <= 5) {
        if (!m_mouseButtonsPressed[button - 1]) {
          m_mouseButtonsJustPressed[button - 1] = true;
        }
        m_mouseButtonsPressed[button - 1] = true;
      }
      break;
    }

    case SDL_EVENT_MOUSE_BUTTON_UP: {
      int button = event.button.button;
      if (button >= 1 && button <= 5) {
        m_mouseButtonsPressed[button - 1] = false;
      }
      break;
    }

    case SDL_EVENT_MOUSE_MOTION:
      m_mousePos.x = static_cast<float>(event.motion.x);
      m_mousePos.y = static_cast<float>(event.motion.y);
      break;

    case SDL_EVENT_WINDOW_RESIZED:
      // Update logical window size
      m_windowWidth = event.window.data1;
      m_windowHeight = event.window.data2;
      
      // Use pixel dimensions for framebuffer - matches GLFW behavior
      SDL_GetWindowSizeInPixels(m_window, &m_framebufferWidth, &m_framebufferHeight);
      glViewport(0, 0, m_framebufferWidth, m_framebufferHeight);
      
      SetupExitPrompt();
      if (m_gameStateManager && !m_gameStateManager->IsEmpty()) {
        m_gameStateManager->GetCurrentState()->OnResize(m_framebufferWidth, m_framebufferHeight);
      }
      break;
  }
}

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