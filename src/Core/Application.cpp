// Application.cpp
#include "Application.h"
#include "GameStateManager.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "MainMenuState.h"
#include "Paths.h"
#include "RenderUtils.h"
#include "Renderer.h"
#include "TextRenderer.h"
#include "UI/Button.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace {
  void SetWindowIcon(SDL_Window *window) {
#ifdef __APPLE__
    // Let the Dock choose the matching Retina size from the bundle's ICNS.
    const char *base = SDL_GetBasePath();
    if (base && std::string_view(base).ends_with(".app/Contents/Resources/")) {
      return;
    }
#endif
    const auto path = Paths::Asset("icon.bmp").u8string();
    if (auto *icon = SDL_LoadBMP(reinterpret_cast<const char *>(path.c_str()))) {
      if (!SDL_SetWindowIcon(window, icon)) {
        SDL_Log("Failed to set window icon: %s", SDL_GetError());
      }
      SDL_DestroySurface(icon);
    } else {
      SDL_Log("Failed to load window icon: %s", SDL_GetError());
    }
  }
} // namespace

Application::Application()
  : m_window(nullptr), m_glContext(nullptr),
    m_windowTitle(GameConfig::WindowTitle), m_isRunning(false),
    m_vsyncEnabled(true), m_backgroundColor(Theme::Ink),
    m_windowWidth(DEFAULT_WIDTH), m_windowHeight(DEFAULT_HEIGHT),
    m_framebufferWidth(DEFAULT_WIDTH), m_framebufferHeight(DEFAULT_HEIGHT),
    m_lastFrameTime(0.0), m_deltaTime(0.0) {}

Application::~Application() {
  Shutdown();
}

void Application::Quit() {
  m_isRunning = false;
}

void Application::LoadFonts() {
  const auto load = [this](const char *name, const char *file, GLuint size,
  FontType type = FontType::REGULAR) {
    if (!m_textRenderer->LoadFont(name, FontWeight::REGULAR, file, type, size)) {
      throw std::runtime_error(std::string("Failed to load font ") + file);
    }
  };
  load("Default", "fonts/RussoOne-Regular.ttf", 32);
  load("Title", "fonts/Bungee-Regular.ttf", 64);
  load("FontAwesome", "fonts/fontawesome/fa-solid-900.ttf", 32,
       FontType::ICON);
  m_textRenderer->BuildAtlas();
}

bool Application::Initialize() {
  try {
    InitializeSDL();
    InitializeOpenGL();

    m_lastFrameTime = static_cast<double>(SDL_GetTicks()) / 1000.0;

    m_renderer = std::make_unique<Renderer>();
    if (!m_renderer->Initialize()) {
      throw std::runtime_error("Failed to initialize renderer");
    }

    m_textRenderer = std::make_unique<TextRenderer>();
    m_textRenderer->Initialize();

    m_audioManager = std::make_unique<AudioManager>();
    if (!m_audioManager->Initialize()) {
      SDL_Log("Audio unavailable, continuing without sound");
    }

    const auto saves = Paths::HighScores().parent_path();
    profile.Load(saves);
    runs = RunStore(saves);
    ApplySettings();

    m_inputManager = std::make_unique<InputManager>();

    LoadFonts();

    SetupExitPrompt();

    m_gameStateManager = std::make_unique<GameStateManager>(this);
    m_gameStateManager->PushState(std::make_unique<MainMenuState>());

    m_isRunning = true;
    SDL_Log("Tetris initialized with OpenGL %s",
            reinterpret_cast<const char *>(glGetString(GL_VERSION)));
    return true;
  } catch (const std::exception &e) {
    SDL_Log("Initialization failed: %s", e.what());
    return false;
  }
}

void Application::InitializeSDL() {
  SDL_SetAppMetadata(GameConfig::WindowTitle, nullptr, "com.redshiftedlabs.Tetris");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());
  }

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS,
                      SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#else
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif

  // Keep the initial layout inside the usable desktop on smaller displays.
  SDL_Rect desktop;
  if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &desktop)) {
    m_windowWidth = std::clamp(desktop.w - 40, MIN_WIDTH, DEFAULT_WIDTH);
    m_windowHeight = std::clamp(desktop.h - 60, MIN_HEIGHT, DEFAULT_HEIGHT);
  }
  // Some drivers expose a core context but no multisampled pixel format.
  for (int samples : {
         4, 0
       }) {
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples ? 1 : 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);
    m_window =
      SDL_CreateWindow(m_windowTitle.c_str(), m_windowWidth, m_windowHeight,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                       SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!m_window) {
      continue;
    }
    m_glContext = SDL_GL_CreateContext(m_window);
    if (m_glContext) {
      break;
    }
    SDL_DestroyWindow(m_window);
    m_window = nullptr;
  }
  if (!m_glContext)
    throw std::runtime_error(std::string("Cannot open OpenGL window: ") +
                             SDL_GetError());

  SetWindowIcon(m_window);
  SDL_SetWindowMinimumSize(m_window, MIN_WIDTH, MIN_HEIGHT);
  // Set VSync
  SDL_GL_SetSwapInterval(m_vsyncEnabled ? 1 : 0);
}

void Application::InitializeOpenGL() {
  if (!gladLoadGLLoader([](const char *name) {
  return reinterpret_cast<void *>(SDL_GL_GetProcAddress(name));
  }) ||
  !GLAD_GL_VERSION_3_3) {
    throw std::runtime_error("OpenGL 3.3 or later is required");
  }

  // Get logical window size
  SDL_GetWindowSize(m_window, &m_windowWidth, &m_windowHeight);

  // High-DPI framebuffers can be larger than the logical window.
  SDL_GetWindowSizeInPixels(m_window, &m_framebufferWidth,
                            &m_framebufferHeight);

  // Enable OpenGL features
  glEnable(GL_MULTISAMPLE); // Enable MSAA
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  // Set viewport to same pixel dimensions
  glViewport(0, 0, m_framebufferWidth, m_framebufferHeight);
}

void Application::SetupExitPrompt() {
  const auto screen = GetFramebufferDimensions();
  const float scale = Theme::Fit(screen, 480, 710);
  const auto size = glm::vec2(158, 52) * scale;
  m_exitPromptButtons.clear();
  m_exitPromptButtons.emplace_back(
    "Stay", screen * .5f + glm::vec2(-88, -44) * scale, size,
    [this] { ToggleExitPrompt(); }, Theme::Lime);
  m_exitPromptButtons.emplace_back(
    "Quit", screen * .5f + glm::vec2(88, -44) * scale, size,
    [this] { Quit(); }, Theme::Cherry);
}

void Application::Run() {
  constexpr auto invisible =
    SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED;
  while (m_isRunning && !m_gameStateManager->IsEmpty()) {
    if (SDL_GetWindowFlags(m_window) & invisible) {
      // No swap to pace the loop. Keep paused network matches responsive.
      SDL_WaitEventTimeout(nullptr, 16);
      PumpEventsAndUpdate();
    } else {
      RunFrame();
    }
  }
}

void Application::RunFrame() {
  PumpEventsAndUpdate();
  Render();
}

void Application::PumpEventsAndUpdate() {
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    HandleSDLEvent(event);
  }

  UpdateTiming();
  Update();
}

void Application::UpdateTiming() {
  double currentTime = static_cast<double>(SDL_GetTicks()) / 1000.0;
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
  } else if (m_focused) {
    m_gameStateManager->HandleInput();
  }

  // Suppress play while inactive, but keep exchanging paused match frames.
  if (!m_focused || m_isExitPromptActive) {
    if (auto *state = m_gameStateManager->GetCurrentState()) {
      state->FocusLost();
    }
  }
  if (Theme::ReducedMotion) {
    m_bloomBoost = 0.0f;
  } else if (m_bloomBoost > 0.0f) {
    m_bloomBoost =
        std::max(0.0f, m_bloomBoost - static_cast<float>(m_deltaTime) * 0.65f);
  }

  m_gameStateManager->Update(static_cast<float>(m_deltaTime));
  ResetInputFrameState();
}

void Application::TriggerBloom(float boost) {
  if (!Theme::ReducedMotion) {
    m_bloomBoost = std::max(m_bloomBoost, std::clamp(boost, 0.0f, 0.35f));
  }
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
  const bool bloom = m_renderer->BeginSceneCapture(
      m_framebufferWidth, m_framebufferHeight, m_backgroundColor);
  if (!bloom) {
    glClearColor(m_backgroundColor.r, m_backgroundColor.g, m_backgroundColor.b,
                 m_backgroundColor.a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  }

  m_gameStateManager->Render(m_renderer.get());

  if (m_isExitPromptActive) {
    RenderExitPrompt();
  }

  if (bloom) {
    m_renderer->EndSceneAndDrawBloom(0.26f + m_bloomBoost, 0.70f);
  }

  SDL_GL_SwapWindow(m_window);
}

void Application::RenderExitPrompt() {
  const auto screen = GetFramebufferDimensions();
  const float s = Theme::Fit(screen, 480, 710);
  const Theme::Canvas ui{*m_renderer, *m_textRenderer,
                         RenderUtils::CreateUIProjection(screen)};
  m_renderer->BeginFrame(ui.projection);
  ui.Dialog(screen, glm::vec2(410, 218) * s, s, 1 - m_exitPromptAnimTimer);
  ui.Icon(ICON_FA_POWER_OFF, screen * .5f + glm::vec2(-122, 43) * s, 32 * s,
          Theme::Tint(Theme::Cherry, .26f));
  ui.Label("Quit game?", screen * .5f + glm::vec2(25, 43) * s, 26 * s);
  DrawButtons(ui, m_exitPromptButtons, m_selectedExitButton);
  m_renderer->EndFrame();
}

void Application::HandleMenuNavigation(std::vector<Button> &buttons,
                                       int &selected) {
  const int previous = selected;
  // Activations provide their own cue and may destroy the current menu.
  if (m_inputManager->HandleMenuNavigation(buttons, selected,
      GetWindowDimensions(),
      GetFramebufferDimensions())) {
    return;
  }
  if (selected != previous) {
    m_audioManager->Play(SFX_ID::MenuMove);
  }
}

void Application::HandleExitPromptInput() {
  HandleMenuNavigation(m_exitPromptButtons, m_selectedExitButton);
  UpdateButtons(m_exitPromptButtons, m_selectedExitButton,
                static_cast<float>(m_deltaTime));
}

void Application::ToggleExitPrompt() {
  m_isExitPromptActive = !m_isExitPromptActive;
  m_audioManager->Play(m_isExitPromptActive ? SFX_ID::MenuSelect
                       : SFX_ID::MenuBack);
  if (m_isExitPromptActive) {
    m_exitPromptAnimTimer = Theme::ReducedMotion ? 0.f : 1.f;
    m_selectedExitButton = 0;
  }
}

void Application::Shutdown() {
  m_gameStateManager.reset();
  for (auto &scores : m_scores)
    if (scores) {
      scores->Save();
    }
  m_inputManager.reset();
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
  return {static_cast<float>(m_windowWidth),
          static_cast<float>(m_windowHeight)};
}

void Application::HandleSDLEvent(const SDL_Event &event) {
  if (m_inputManager) {
    m_inputManager->HandleEvent(event);
  }

  switch (event.type) {
    case SDL_EVENT_TEXT_INPUT:
      if (!m_isExitPromptActive)
        if (auto *state = m_gameStateManager->GetCurrentState()) {
          state->TextInput(event.text.text);
        }
      break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
      m_focused = true;
      break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      m_focused = false;
      [[fallthrough]];
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_QUIT:
      if (auto *state = m_gameStateManager->GetCurrentState()) {
        state->FocusLost();
      }
      if (event.type == SDL_EVENT_QUIT && !m_isExitPromptActive) {
        ToggleExitPrompt();
      }
      break;

    case SDL_EVENT_KEY_DOWN:
      if (event.key.repeat) {
        break;
      }
      if (event.key.scancode == SDL_SCANCODE_F11) {
        profile.settings.fullscreen = !profile.settings.fullscreen;
        ApplySettings();
        profile.Save();
      }
      if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
        if (m_isExitPromptActive) {
          ToggleExitPrompt();
        } else {
          auto *state = m_gameStateManager->GetCurrentState();
          if (!state || !state->Back()) {
            if (m_gameStateManager->HasPreviousState()) {
              m_gameStateManager->PopState();
            } else {
              ToggleExitPrompt();
            }
          }
        }
        m_inputManager->ResetFrameState();
      }
      break;

    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
      // Update logical window size
      UpdateWindowSize();

      int width, height;
      SDL_GetWindowSizeInPixels(m_window, &width, &height);
      if (width <= 0 || height <= 0 ||
          (width == m_framebufferWidth && height == m_framebufferHeight)) {
        break;
      }
      m_framebufferWidth = width;
      m_framebufferHeight = height;
      glViewport(0, 0, m_framebufferWidth, m_framebufferHeight);

      SetupExitPrompt();
      if (m_gameStateManager && !m_gameStateManager->IsEmpty()) {
        m_gameStateManager->GetCurrentState()->OnResize(m_framebufferWidth,
            m_framebufferHeight);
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
  if (m_inputManager) {
    m_inputManager->ResetFrameState();
  }
}

HighScoreManager *Application::GetHighScoreManager(GameMode mode,
    uint32_t seed,
    int targetLines) {
  const auto index = static_cast<size_t>(mode);
  auto &scores = m_scores.at(index);
  if (mode == GameMode::Daily) {
    if (!seed) {
      seed = DailySeed();
    }
    if (m_dailySeed != seed) {
      if (scores) {
        scores->Save();
      }
      scores.reset();
      m_dailySeed = seed;
    }
  } else if (mode == GameMode::Sprint) {
    const int safeTarget = targetLines > 0 ? targetLines : 40;
    if (m_sprintTarget != safeTarget) {
      if (scores) {
        scores->Save();
      }
      scores.reset();
      m_sprintTarget = safeTarget;
    }
  }
  if (!scores) {
    auto path = Paths::HighScores();
    if (!path.empty()) {
      if (mode == GameMode::Daily) {
        path.replace_filename("daily-" + std::to_string(seed) + ".txt");
      } else if (mode == GameMode::Sprint && m_sprintTarget != 40) {
        path.replace_filename("Sprint-" + std::to_string(m_sprintTarget) +
                              ".txt");
      } else if (mode != GameMode::Marathon) {
        path.replace_filename(std::string(ModeName(mode)) + ".txt");
      }
    }
    scores = std::make_unique<HighScoreManager>(path, mode == GameMode::Sprint);
    scores->Load();
  }
  return scores.get();
}

void Application::ApplySettings() {
  auto &s = profile.settings;
  m_audioManager->SetMasterVolume(static_cast<float>(s.master) * .1f);
  m_audioManager->SetMusicVolume(static_cast<float>(s.music) * .1f);
  m_audioManager->SetSfxVolume(static_cast<float>(s.effects) * .1f);
  if (s.vsync != m_vsyncEnabled) {
    SetVSync(s.vsync);
  }
  bool fullscreen = (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0;
  if (fullscreen != s.fullscreen &&
      !SDL_SetWindowFullscreen(m_window, s.fullscreen)) {
    s.fullscreen = fullscreen;
  }
  Theme::ReducedMotion = s.reducedMotion;
  TetrisCell::palette = s.palette;
}
