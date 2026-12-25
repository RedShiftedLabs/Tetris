// Application.cpp
#include "Application.h"
#include "GameStateManager.h"
#include "GameplayState.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "MainMenuState.h"
#include "Paths.h"
#include "RenderUtils.h"
#include "Renderer.h"
#include "TetrisCell.h"
#include "TetrisGame.h"
#include "TextRenderer.h"
#include "UI/Button.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <numeric>
#include <stdexcept>
#include <string_view>
#ifndef _WIN32
#include <sys/resource.h>
#endif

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
  : m_window(nullptr), m_gpuDevice(nullptr),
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
  const auto load = [this](const char *name, const char *file, uint32_t size,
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
    InitializeGPU();

    m_lastFrameTime = static_cast<double>(SDL_GetTicks()) / 1000.0;

    m_renderer = std::make_unique<Renderer>();
    if (!m_renderer->Initialize(m_gpuDevice, m_window)) {
      throw std::runtime_error("Failed to initialize SDL_GPU renderer");
    }

    m_textRenderer = std::make_unique<TextRenderer>();
    m_textRenderer->Initialize(m_renderer.get());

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
    SDL_Log("Tetris initialized with SDL_GPU (%s)",
            SDL_GetGPUDeviceDriver(m_gpuDevice));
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

  // Keep the initial layout inside the usable desktop on smaller displays.
  SDL_Rect desktop;
  if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &desktop)) {
    m_windowWidth = std::clamp(desktop.w - 40, MIN_WIDTH, DEFAULT_WIDTH);
    m_windowHeight = std::clamp(desktop.h - 60, MIN_HEIGHT, DEFAULT_HEIGHT);
  }
  m_window = SDL_CreateWindow(
      m_windowTitle.c_str(), m_windowWidth, m_windowHeight,
      SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!m_window) {
    throw std::runtime_error(std::string("Cannot open window: ") +
                             SDL_GetError());
  }

  SetWindowIcon(m_window);
  SDL_SetWindowMinimumSize(m_window, MIN_WIDTH, MIN_HEIGHT);
}

void Application::InitializeGPU() {
  SDL_GPUShaderFormat formats =
      SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV;
  std::error_code ec;
  if (std::filesystem::exists(Paths::Asset("shaders/dxil/sprite.vert.dxil"),
                              ec)) {
    formats |= SDL_GPU_SHADERFORMAT_DXIL;
  }
  if (std::filesystem::exists(Paths::Asset("shaders/dxbc/sprite.vert.dxbc"),
                              ec)) {
    formats |= SDL_GPU_SHADERFORMAT_DXBC;
  }

  m_gpuDevice = SDL_CreateGPUDevice(formats, false, nullptr);
  if (!m_gpuDevice) {
    throw std::runtime_error(std::string("SDL_CreateGPUDevice failed: ") +
                             SDL_GetError());
  }
  if (!SDL_ClaimWindowForGPUDevice(m_gpuDevice, m_window)) {
    throw std::runtime_error(
        std::string("SDL_ClaimWindowForGPUDevice failed: ") + SDL_GetError());
  }

  SetVSync(m_vsyncEnabled);

  SDL_GetWindowSize(m_window, &m_windowWidth, &m_windowHeight);
  SDL_GetWindowSizeInPixels(m_window, &m_framebufferWidth,
                            &m_framebufferHeight);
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

void Application::RunBenchmark(double initMs) {
  SetVSync(false);
  profile.settings.bloom = 0;
  profile.settings.reducedMotion = false;
  Theme::ReducedMotion = false;

  const auto freq = static_cast<double>(SDL_GetPerformanceFrequency());
  auto elapsedMs = [freq](Uint64 start, Uint64 end) {
    return 1000.0 * static_cast<double>(end - start) / freq;
  };
  auto summarize = [](const char *label, const std::vector<double> &samples) {
    std::vector<double> sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    const double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
    const double avg = sum / static_cast<double>(samples.size());
    const double p50 = sorted[sorted.size() / 2];
    const double p95 = sorted[static_cast<size_t>(sorted.size() * 0.95)];
    const double fps = avg > 0.0 ? 1000.0 / avg : 0.0;
    std::printf("BENCH %-26s frames=%zu avg=%.3fms p50=%.3fms p95=%.3fms fps=%.1f\n",
                label, samples.size(), avg, p50, p95, fps);
  };

  // Include first frame presentation in startup metric.
  const Uint64 firstStart = SDL_GetPerformanceCounter();
  RunFrame();
  const double firstFrameMs =
      elapsedMs(firstStart, SDL_GetPerformanceCounter());
  std::printf("BENCH %-26s init=%.2fms first_frame=%.2fms total_startup=%.2fms fb=%dx%d\n",
              "Startup", initMs, firstFrameMs, initMs + firstFrameMs,
              m_framebufferWidth, m_framebufferHeight);

  // 1) Main Menu + Bloom
  for (int i = 0; i < 20; ++i) {
    RunFrame();
  }
  std::vector<double> menuSamples(180);
  for (double &ms : menuSamples) {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    m_gameStateManager->Update(1.0f / 60.0f);
    Render();
    ms = elapsedMs(t0, SDL_GetPerformanceCounter());
  }
  summarize("MainMenu_BloomFull", menuSamples);

  // 2) Active Gameplay (dense board + particles + HUD + Bloom)
  auto demoGame =
      std::make_shared<TetrisGame>(GameMode::Marathon, nullptr, 1337u);
  auto &grid = demoGame->GetGrid();
  for (int y = 8; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      if ((x + y) % 5 != 0) {
        grid.setCell(x, y, 1 + ((x + y) % 7));
      }
    }
  }
  m_gameStateManager->PushState(std::make_unique<GameplayState>(demoGame));
  for (int i = 0; i < 20; ++i) {
    m_gameStateManager->Update(0.05f);
    Render();
  }
  std::vector<double> playSamples(240);
  for (size_t i = 0; i < playSamples.size(); ++i) {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    if (i % 15 == 0) {
      demoGame->Drop();
    }
    m_gameStateManager->Update(1.0f / 60.0f);
    Render();
    playSamples[i] = elapsedMs(t0, SDL_GetPerformanceCounter());
  }
  summarize("Gameplay_BloomFull", playSamples);

  // 3) Pure Batch Stress: 1000 quads + 100 textured blocks + 24 panels + 24 text labels + Bloom
  const auto fb = GetFramebufferDimensions();
  const auto down = glm::ortho(0.f, fb.x, fb.y, 0.f, -1.f, 1.f);
  const auto up = RenderUtils::CreateUIProjection(fb);
  std::array<Renderer::TextureHandle, 7> blockTex{};
  for (int i = 0; i < 7; ++i) {
    blockTex[i] = m_renderer->GetOrCreateBlockTexture(
        TetrisCell::PieceColor(static_cast<TetrisCell::Color>(i)));
  }
  auto runStressFrame = [&](int frameIdx) {
    if (!m_renderer->BeginSceneCapture(m_framebufferWidth, m_framebufferHeight,
                                       m_backgroundColor)) {
      return;
    }
    m_renderer->BeginFrame(down);
    m_renderer->DrawBackdrop(fb, Theme::Blue, Theme::Violet,
                             frameIdx * 0.016f, false, 0.6f, 0.2f, false);
    m_renderer->BeginBatchQuads();
    for (int q = 0; q < 1000; ++q) {
      const float x = static_cast<float>((q * 37) % std::max(1, int(fb.x)));
      const float y = static_cast<float>((q * 53) % std::max(1, int(fb.y)));
      glm::mat4 m = glm::translate(glm::mat4(1.f), {x, y, 0.f});
      m = glm::scale(m, {12.f, 12.f, 1.f});
      m_renderer->AddQuadToBatch(
          m, TetrisCell::PieceColor(static_cast<TetrisCell::Color>(q % 7)));
    }
    m_renderer->EndBatchQuads();
    for (int b = 0; b < 100; ++b) {
      const float x = 40.f + (b % 10) * 32.f;
      const float y = 40.f + (b / 10) * 32.f;
      glm::mat4 m = glm::translate(glm::mat4(1.f), {x, y, 0.f});
      m = glm::scale(m, {28.f, 28.f, 1.f});
      m_renderer->DrawTexturedQuad(m, glm::vec4(1.f), blockTex[b % 7]);
    }
    m_renderer->EndFrame();

    m_renderer->BeginFrame(up);
    for (int p = 0; p < 24; ++p) {
      const float px = 40.f + (p % 4) * 200.f;
      const float py = 40.f + (p / 4) * 90.f;
      m_renderer->DrawRoundedPanel({px, py}, {180.f, 70.f}, Theme::Surface,
                                   10.f, 2.f, Theme::Lime, up, 0.5f, 0.4f);
      m_textRenderer->RenderText("Default", up, "SCORE 012345 B2B", px + 14.f,
                                 py + 28.f, 0.55f, Theme::Paper);
    }
    m_renderer->EndFrame();
    m_renderer->EndSceneAndDrawBloom(0.30f, 0.68f, 0.25f);
  };
  for (int i = 0; i < 15; ++i) {
    runStressFrame(i);
  }
  std::vector<double> stressSamples(120);
  for (size_t i = 0; i < stressSamples.size(); ++i) {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    runStressFrame(static_cast<int>(i));
    stressSamples[i] = elapsedMs(t0, SDL_GetPerformanceCounter());
  }
  summarize("Stress_1kQuad_100Blk_24Txt", stressSamples);

#ifndef _WIN32
  rusage usage{};
  if (getrusage(RUSAGE_SELF, &usage) == 0) {
    std::printf("BENCH PeakRSS=%.2f MiB\n",
                static_cast<double>(usage.ru_maxrss) / (1024.0 * 1024.0));
  }
#endif
  std::fflush(stdout);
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
  if (!m_renderer->BeginSceneCapture(m_framebufferWidth, m_framebufferHeight,
                                     m_backgroundColor)) {
    return;
  }

  m_gameStateManager->Render(m_renderer.get());

  if (m_isExitPromptActive) {
    RenderExitPrompt();
  }

  const int bloomMode = profile.settings.bloom;
  if (bloomMode != 2) {
    const float baseIntensity = (bloomMode == 1) ? 0.14f : 0.30f;
    const float boostScale = (bloomMode == 1) ? 0.45f : 1.0f;
    const float threshold = (bloomMode == 1) ? 0.78f : 0.68f;
    const float punch =
        Theme::ReducedMotion
            ? 0.0f
            : std::clamp((m_bloomBoost * boostScale) / 0.28f, 0.0f, 1.0f);
    m_renderer->EndSceneAndDrawBloom(baseIntensity + m_bloomBoost * boostScale,
                                     threshold, punch);
  } else {
    m_renderer->EndSceneWithoutBloom();
  }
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

  if (m_gpuDevice && m_window) {
    SDL_ReleaseWindowFromGPUDevice(m_gpuDevice, m_window);
  }
  if (m_window) {
    SDL_DestroyWindow(m_window);
    m_window = nullptr;
  }
  if (m_gpuDevice) {
    SDL_DestroyGPUDevice(m_gpuDevice);
    m_gpuDevice = nullptr;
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
  if (!m_gpuDevice || !m_window) {
    return;
  }
  SDL_GPUPresentMode present = SDL_GPU_PRESENTMODE_VSYNC;
  if (!enabled) {
    if (SDL_WindowSupportsGPUPresentMode(m_gpuDevice, m_window,
                                         SDL_GPU_PRESENTMODE_IMMEDIATE)) {
      present = SDL_GPU_PRESENTMODE_IMMEDIATE;
    } else if (SDL_WindowSupportsGPUPresentMode(m_gpuDevice, m_window,
                                                SDL_GPU_PRESENTMODE_MAILBOX)) {
      present = SDL_GPU_PRESENTMODE_MAILBOX;
    }
  }
  if (SDL_SetGPUSwapchainParameters(m_gpuDevice, m_window,
                                    SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                                    present)) {
    if (m_renderer) {
      m_renderer->OnSwapchainChanged();
    }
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
