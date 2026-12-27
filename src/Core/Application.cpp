// Application.cpp
#include "Application.h"
#include "BinarySave.h"
#include "FramePacing.h"
#include "GameStateManager.h"
#include "GameplayState.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "MainMenuState.h"
#include "PlayerSetupState.h"
#include "OnlineClient.h"
#include "Paths.h"
#include "Random.h"
#include "RenderUtils.h"
#include "Renderer.h"
#include "Replay.h"
#include "Seasonal/SeasonalAudio.h"
#include "Seasonal/WinterPixelArt.h"
#include "Seasonal/WinterWorld.h"
#include "TetrisCell.h"
#include "TetrisGame.h"
#include "TextRenderer.h"
#include "UI/Button.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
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

std::string Application::PlayerNickname() const {
  const auto user = m_onlineClient ? m_onlineClient->CurrentUser() : std::nullopt;
  return HighScoreManager::Nickname(profile.settings.playerName,
                                    user ? user->handle : "");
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

    const auto saves = Paths::SaveDir();
    profile.Load(saves);
    ResetLiveAchievements();
    runs = RunStore(saves);
    Online::OnlineConfig onlineCfg = Online::LoadOnlineConfigFromEnv();
    onlineCfg.saveDir = saves;
    m_onlineClient =
        std::make_unique<Online::OnlineClient>(std::move(onlineCfg));
    if (Profile::ValidNickname(profile.settings.playerName)) {
      if (HighScoreManager::ReplacePlaceholderTag(
              Paths::HighScores(), profile.settings.playerName) > 0) {
        m_onlineClient->Sync().NotifyRecordsChanged(false, false);
      }
    }
    m_onlineClient->Sync().SetSlotAppliedCallback(
        [this](const std::string &slotKey) {
          ++m_syncApplyEpoch;
          if (slotKey == "profile") {
            profile.Load(Paths::SaveDir());
            m_suppressSyncNotify = true;
            ApplySettings();
            m_suppressSyncNotify = false;
            ResetLiveAchievements();
          } else if (slotKey == "records") {
            for (auto &mgr : m_scores) {
              if (mgr) {
                mgr->Load();
              }
            }
          } else if (slotKey == "winter") {
            if (m_winterWorld && m_winterActive) {
              const auto saveDir = Paths::SaveDir();
              Seasonal::WinterSaveData data{};
              Seasonal::WinterSyncState sync{};
              if (Seasonal::WinterSave::LoadWithSync(saveDir, data, sync)) {
                const auto prevSeasonYear = data.seasonYear;
                const auto prevArchivedSeasonYear = data.archivedSeasonYear;
                const auto prevSnowmenCount = data.snowmen.size();
                const auto prevArchivedCount = data.archivedSnowmen.size();
                Seasonal::WinterSave::SyncSeasonArchive(
                    data, sync,
                    Seasonal::SeasonalClock::WinterSeasonYear(m_seasonalDate));
                const bool archiveChanged =
                    data.seasonYear != prevSeasonYear ||
                    data.archivedSeasonYear != prevArchivedSeasonYear ||
                    data.snowmen.size() != prevSnowmenCount ||
                    data.archivedSnowmen.size() != prevArchivedCount;
                m_winterWorld->ApplyMergedWinter(std::move(data),
                                                 std::move(sync),
                                                 archiveChanged);
                if (archiveChanged) {
                  m_onlineClient->Sync().NotifyWinterChanged(false);
                }
              } else {
                m_winterWorld->ReleaseResources();
                m_winterWorld->EnsureLoaded(saveDir, m_seasonalDate,
                                            profile.settings.snowIntensity);
              }
            }
          }
        });
    m_seasonalDate = Seasonal::SeasonalClock::ResolveLocalDate();
    m_targetDisplayHz = m_renderer ? m_renderer->DetectedDisplayHz() : 60.0f;
    m_perfGovernor.Reset(FramePacing::For(profile.settings.fpsCap, m_targetDisplayHz,
                                        profile.settings.vsync).effectsHz);
    m_winterWorld = std::make_unique<Seasonal::WinterWorld>();
    m_seasonalAudio = std::make_unique<Seasonal::SeasonalAudio>();
    ApplySettings();
    m_themeInitialized = true;
    if (m_onlineClient->IsConfigured() && m_onlineClient->IsAuthenticated()) {
      m_onlineClient->RequestSyncNow();
    }

    m_inputManager = std::make_unique<InputManager>();

    LoadFonts();

    SetupExitPrompt();

    m_gameStateManager = std::make_unique<GameStateManager>(this);
    if (profile.SetupComplete()) {
      m_gameStateManager->PushState(std::make_unique<MainMenuState>());
    } else {
      m_gameStateManager->PushState(std::make_unique<PlayerSetupState>());
    }

    m_lastFrameTime = static_cast<double>(SDL_GetTicksNS()) * 1e-9;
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
  const Uint64 frameStartNs = SDL_GetTicksNS();
  PumpEventsAndUpdate();
  Render();
  // Some swapchains queue frames faster than the screen refreshes. Only
  // wait for the part of the budget that rendering and presentation left.
  const float limit = TargetFrameHz();
  if (limit > 0.f) {
    const auto targetNs =
        static_cast<uint64_t>(1'000'000'000.0 / static_cast<double>(limit));
    const uint64_t elapsedNs = SDL_GetTicksNS() - frameStartNs;
    if (elapsedNs < targetNs) {
      SDL_DelayPrecise(targetNs - elapsedNs);
    }
  }
}

void Application::RunBenchmark(double initMs) {
  const bool prevSuppress = m_suppressSyncNotify;
  m_suppressSyncNotify = true;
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
    const double p95 =
        sorted[static_cast<size_t>(static_cast<double>(sorted.size()) * 0.95)];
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
                             static_cast<float>(frameIdx) * 0.016f, false, 0.6f,
                             0.2f, false);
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
      const int col = b % 10;
      const int row = b / 10;
      const float x = 40.f + static_cast<float>(col) * 32.f;
      const float y = 40.f + static_cast<float>(row) * 32.f;
      glm::mat4 m = glm::translate(glm::mat4(1.f), {x, y, 0.f});
      m = glm::scale(m, {28.f, 28.f, 1.f});
      m_renderer->DrawTexturedQuad(m, glm::vec4(1.f), blockTex[b % 7]);
    }
    m_renderer->EndFrame();

    m_renderer->BeginFrame(up);
    for (int p = 0; p < 24; ++p) {
      const int col = p % 4;
      const int row = p / 4;
      const float px = 40.f + static_cast<float>(col) * 200.f;
      const float py = 40.f + static_cast<float>(row) * 90.f;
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

  // 4) Full Winter Blizzard Stress: Blizzard particles + Active Snowplow + 5 Snowmen + Bloom
  profile.settings.seasonalMode = SeasonalMode::AlwaysOn;
  profile.settings.snowIntensity = SnowIntensity::Blizzard;
  profile.settings.snowAccumulation = true;
  profile.settings.snowplowEnabled = true;
  profile.settings.decorationsEnabled = true;
  profile.settings.crystalPieces = true;
  profile.settings.adaptiveQuality = false;
  ApplySettings();
  SetVSync(false);

  if (m_winterWorld) {
    m_winterWorld->ClearAll();
    m_winterWorld->Snow().ApplyOfflineAccumulation(36000.0,
                                                   SnowIntensity::Blizzard);
    for (int k = 0; k < 5; ++k) {
      const float x = fb.x * (0.14f + 0.18f * static_cast<float>(k));
      m_winterWorld->Snowmen().PlaceSnowball({x, 22.0f}, 26.0f, fb,
                                             m_winterWorld->Snow(), true);
      m_winterWorld->Snowmen().PlaceSnowball({x, 62.0f}, 19.0f, fb,
                                             m_winterWorld->Snow(), true);
    }
    m_winterWorld->Plow().Summon(fb, 1);
  }
  for (int i = 0; i < 20; ++i) {
    if (m_winterWorld) {
      m_winterWorld->BeginFrameLayout();
      if (auto *cur = m_gameStateManager->GetCurrentState()) {
        cur->GatherWinterObstacles(*m_winterWorld);
      }
      m_winterWorld->Update(1.0f / 60.0f, profile.settings,
                            m_perfGovernor.Current(), fb * 0.5f, true);
    }
    m_gameStateManager->Update(1.0f / 60.0f);
    Render();
  }
  std::vector<double> winterSamples(180);
  for (double &sample : winterSamples) {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    if (m_winterWorld) {
      m_winterWorld->BeginFrameLayout();
      if (auto *cur = m_gameStateManager->GetCurrentState()) {
        cur->GatherWinterObstacles(*m_winterWorld);
      }
      m_winterWorld->Update(1.0f / 60.0f, profile.settings,
                            m_perfGovernor.Current(), fb * 0.5f, true);
    }
    m_gameStateManager->Update(1.0f / 60.0f);
    Render();
    sample = elapsedMs(t0, SDL_GetPerformanceCounter());
  }
  summarize("WinterBlizzard_5Snowmen_Plow", winterSamples);
  if (m_winterWorld) {
    m_winterWorld->ClearAll();
  }
  m_suppressSyncNotify = prevSuppress;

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

  if (m_onlineClient) {
    m_onlineClient->DrainCallbacks();
  }

  UpdateTiming();
  Update();
}

void Application::UpdateTiming() {
  const double currentTime = static_cast<double>(SDL_GetTicksNS()) * 1e-9;
  m_deltaTime = currentTime - m_lastFrameTime;
  m_lastFrameTime = currentTime;
}

void Application::Update() {
  UpdateWindowSize();
  m_winterConsumedMouse = false;

  const auto winFlags = SDL_GetWindowFlags(m_window);
  const bool windowVisible =
      (winFlags &
       (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) == 0;
  const glm::vec2 fbSize = GetFramebufferDimensions();
  const glm::vec2 mouseFb = m_inputManager->GetMousePositionInFramebuffer(
      GetWindowDimensions(), fbSize);
  const bool mouseInside =
      m_focused && (winFlags & SDL_WINDOW_MOUSE_FOCUS) != 0 &&
      mouseFb.x >= 0.0f && mouseFb.y >= 0.0f && mouseFb.x <= fbSize.x &&
      mouseFb.y <= fbSize.y;

  if (m_isExitPromptActive) {
    HandleExitPromptInput();
    if (m_exitPromptAnimTimer > 0.0f) {
      m_exitPromptAnimTimer -= static_cast<float>(m_deltaTime) * 4.0f;
      m_exitPromptAnimTimer = std::max(0.0f, m_exitPromptAnimTimer);
    }
  } else if (m_focused) {
    if (m_winterWorld && m_winterActive) {
      auto *curState = m_gameStateManager->GetCurrentState();
      const auto policy =
          curState ? curState->WinterPolicy() : WinterScreenPolicy{};
      m_winterWorld->BeginFrameLayout();
      if (curState) {
        curState->GatherWinterObstacles(*m_winterWorld);
      }
      m_winterConsumedMouse = m_winterWorld->HandleInput(
          *m_inputManager, mouseFb, profile.settings,
          policy.allowSnowInteraction, policy.allowSnowmanBuilder,
          policy.isGameplayActive);
      if (policy.isGameplayActive || !m_winterConsumedMouse) {
        m_gameStateManager->HandleInput();
      }
    } else {
      m_gameStateManager->HandleInput();
    }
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

  m_seasonalClockCheckAccum += static_cast<float>(m_deltaTime);
  if (m_seasonalClockCheckAccum >= 1.0f) {
    m_seasonalClockCheckAccum = 0.0f;
    const auto today = Seasonal::SeasonalClock::ResolveLocalDate();
    if (today != m_seasonalDate) {
      m_seasonalDate = today;
      ApplySettings();
    }
  }
  Theme::UpdateTransition(static_cast<float>(m_deltaTime));
  m_backgroundColor = Theme::Ink;
  const auto pacing = FramePacing::For(profile.settings.fpsCap, m_targetDisplayHz,
                                       m_vsyncEnabled);
  if (windowVisible) {
    m_perfGovernor.Update(static_cast<float>(m_deltaTime), pacing.effectsHz,
                          profile.settings.adaptiveQuality);
  }

  if (m_winterWorld && m_winterActive && windowVisible) {
    m_winterWorld->Update(static_cast<float>(m_deltaTime), profile.settings,
                          m_perfGovernor.Current(), mouseFb, mouseInside);
    AchievementContext seaCtx{};
    PopulateSeasonalAchievementCtx(seaCtx);
    const bool changed =
        seaCtx.easterEggMask != m_cachedAchEggMask ||
        seaCtx.snowmenCount != m_cachedAchSnowmen ||
        seaCtx.maxSnowmanParts != m_cachedAchMaxParts ||
        seaCtx.honkedPlow != m_cachedAchHonked;
    if (changed) {
      m_cachedAchEggMask = seaCtx.easterEggMask;
      m_cachedAchSnowmen = seaCtx.snowmenCount;
      m_cachedAchMaxParts = seaCtx.maxSnowmanParts;
      m_cachedAchHonked = seaCtx.honkedPlow;
      TetrisGame idleStub(GameMode::Marathon, nullptr, 1);
      CheckLiveAchievements(idleStub, seaCtx, false);
    }
  }
  if (m_seasonalAudio && m_winterWorld && m_audioManager) {
    m_seasonalAudio->Update(static_cast<float>(m_deltaTime), m_winterActive,
                            windowVisible, profile.settings, *m_winterWorld,
                            *m_audioManager);
  }

  m_gameStateManager->Update(static_cast<float>(m_deltaTime));
  if (m_winterWorld && m_winterActive && windowVisible) {
    m_winterWorld->BeginFrameLayout();
    if (auto *curState = m_gameStateManager->GetCurrentState()) {
      curState->GatherWinterObstacles(*m_winterWorld);
    }
    m_winterWorld->ReconcileLayout(profile.settings.reducedMotion);
  }
  UpdateAchievementToasts(static_cast<float>(m_deltaTime));
  ResetInputFrameState();
}

void Application::TriggerBloom(float boost) {
  if (!Theme::ReducedMotion) {
    m_bloomBoost = std::max(m_bloomBoost, std::clamp(boost, 0.0f, 0.35f));
  }
}

void Application::ResetLiveAchievements() {
  profile.stats.SyncFromCounters();
  m_announcedAchievements = profile.stats.unlockedBits;
}

void Application::PopulateSeasonalAchievementCtx(
    AchievementContext &ctx) const {
  ctx.winterActive = m_winterActive;
  ctx.seasonalDate = m_seasonalDate;
  if (!m_winterWorld || !m_winterActive) {
    return;
  }
  ctx.easterEggMask = m_winterWorld->SaveData().easterEggMask;
  const auto &snowmen = m_winterWorld->Snowmen().Snowmen();
  ctx.snowmenCount = m_winterWorld->Snowmen().SnowmanCount();
  for (const auto &sm : snowmen) {
    if (Seasonal::SnowmanSystem::IsSnowman(sm)) {
      ctx.maxSnowmanParts = std::max(ctx.maxSnowmanParts, sm.parts.size());
    }
  }
  ctx.honkedPlow = m_winterWorld->HonkedPlow();
}

Music_ID Application::MenuMusicTrack() const {
  if (!m_winterActive || profile.settings.musicMode == MusicMode::Original ||
      profile.settings.musicMode == MusicMode::Hybrid) {
    return Music_ID::MenuBGM;
  }
  return Music_ID::WinterMenuBGM;
}

void Application::CheckLiveAchievements(const TetrisGame &game,
                                        const AchievementContext &ctx,
                                        bool silent) {
  AchievementContext enriched = ctx;
  PopulateSeasonalAchievementCtx(enriched);
  const auto permanent = profile.stats.Unlocked();
  const auto live = profile.stats.Evaluate(game, enriched);
  bool unlockedAnyNew = false;
  for (size_t i = 0; i < kAchievementCount; ++i) {
    const uint64_t bit = uint64_t{1} << (i & 63);
    auto &mask = m_announcedAchievements[i >> 6];
    if (permanent[i]) {
      mask |= bit;
      continue;
    }
    if (live[i] && (mask & bit) == 0) {
      mask |= bit;
      if (!silent) {
        profile.stats.SetAchievement(i);
        unlockedAnyNew = true;
        m_achievementToasts.push_back(
            {kAchievementDefs[i].title, kAchievementDefs[i].category, i, 0.0f,
             AchievementToast::kBaseDuration, false});
      }
    }
  }
  if (unlockedAnyNew) {
    profile.Save();
    if (m_onlineClient) {
      Statistics unlockDelta{};
      unlockDelta.unlockedBits = profile.stats.unlockedBits;
      m_onlineClient->QueueStatsEvent(unlockDelta, false);
    }
  }
}

void Application::UpdateAchievementToasts(float dt) {
  for (size_t i = 0; i < m_toastSparks.size();) {
    auto &sp = m_toastSparks[i];
    sp.life -= dt;
    if (sp.life <= 0.0f) {
      m_toastSparks[i] = m_toastSparks.back();
      m_toastSparks.pop_back();
      continue;
    }
    sp.vel *= std::exp(-2.8f * dt);
    sp.vel.y -= 170.0f * dt;
    sp.pos += sp.vel * dt;
    sp.angle += sp.spin * dt;
    ++i;
  }

  if (m_achievementToasts.empty()) {
    return;
  }
  auto &front = m_achievementToasts.front();
  if (!front.started) {
    front.started = true;
    front.duration = m_achievementToasts.size() > 1
                         ? AchievementToast::kFastDuration
                         : AchievementToast::kBaseDuration;
    if (m_audioManager) {
      m_audioManager->Play(SFX_ID::Unlock);
    }
    TriggerBloom(0.22f);
    if (!Theme::ReducedMotion) {
      constexpr glm::vec4 gold{1.0f, 0.80f, 0.20f, 1.0f};
      const std::array palette{gold, Theme::Lime, Theme::Pink,
                               Theme::Tint(Theme::Blue, 0.45f), Theme::Paper};
      for (int k = 0; k < 18; ++k) {
        const float baseAngle =
            (static_cast<float>(k) / 18.0f) * 6.2831853f +
            Random::Float(-0.18f, 0.18f);
        const float speed = Random::Float(95.0f, 245.0f);
        ToastSpark sp;
        sp.pos = {Random::Float(-8.f, 8.f), Random::Float(-8.f, 8.f)};
        sp.vel = {std::cos(baseAngle) * speed,
                  std::sin(baseAngle) * speed + 45.0f};
        sp.color = palette[static_cast<size_t>(k) % palette.size()];
        sp.size = Random::Float(3.2f, 5.4f);
        sp.aspect = Random::Float(1.4f, 2.5f);
        sp.maxLife = Random::Float(0.55f, 0.95f);
        sp.life = sp.maxLife;
        sp.angle = baseAngle;
        sp.spin = Random::Float(-9.0f, 9.0f);
        m_toastSparks.push_back(sp);
      }
    }
  }
  front.elapsed += dt;
  if (front.elapsed >= front.duration) {
    m_achievementToasts.pop_front();
  }
}

void Application::UpdateWindowSize() {
  int newWidth = m_windowWidth;
  int newHeight = m_windowHeight;
  SDL_GetWindowSize(m_window, &newWidth, &newHeight);

  if (newWidth != m_windowWidth || newHeight != m_windowHeight) {
    m_windowWidth = newWidth;
    m_windowHeight = newHeight;
  }

  int fbW = m_framebufferWidth;
  int fbH = m_framebufferHeight;
  SDL_GetWindowSizeInPixels(m_window, &fbW, &fbH);
  if (fbW > 0 && fbH > 0 &&
      (fbW != m_framebufferWidth || fbH != m_framebufferHeight)) {
    m_framebufferWidth = fbW;
    m_framebufferHeight = fbH;
    SetupExitPrompt();
    if (m_winterWorld) {
      m_winterWorld->OnResize(GetFramebufferDimensions());
    }
    if (m_gameStateManager && !m_gameStateManager->IsEmpty()) {
      m_gameStateManager->GetCurrentState()->OnResize(m_framebufferWidth,
                                                      m_framebufferHeight);
    }
  }
}

void Application::Render() {
  if (!m_renderer->BeginSceneCapture(m_framebufferWidth, m_framebufferHeight,
                                     m_backgroundColor)) {
    return;
  }

  m_gameStateManager->Render(m_renderer.get());

  if (!m_achievementToasts.empty()) {
    RenderAchievementToasts();
  }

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

void Application::RenderAchievementToasts() {
  if (m_achievementToasts.empty() && m_toastSparks.empty()) {
    return;
  }
  const auto screen = GetFramebufferDimensions();
  const float s = std::clamp(Theme::Fit(screen, 860.f, 780.f), 0.58f, 1.30f);
  const Theme::Canvas ui{*m_renderer, *m_textRenderer,
                         RenderUtils::CreateUIProjection(screen)};

  constexpr glm::vec4 gold{1.0f, 0.80f, 0.20f, 1.0f};
  const float margin = 20.f * s;
  const glm::vec2 baseCardSize = glm::vec2(356.f, 74.f) * s;
  const glm::vec2 anchorTarget{screen.x - baseCardSize.x * 0.5f - margin,
                               screen.y - baseCardSize.y * 0.5f - margin};

  if (m_achievementToasts.empty()) {
    // Let leftover confetti sparks finish fading gracefully.
    m_renderer->BeginFrame(ui.projection);
    const glm::vec2 badgeOrigin = anchorTarget + glm::vec2(-132.f * s, 1.f * s);
    m_renderer->BeginBatchQuads();
    for (const auto &sp : m_toastSparks) {
      const float frac = std::clamp(sp.life / sp.maxLife, 0.0f, 1.0f);
      glm::mat4 m = glm::translate(
          glm::mat4(1.0f), {badgeOrigin + sp.pos * s, 0.0f});
      m = glm::rotate(m, sp.angle, {0.0f, 0.0f, 1.0f});
      m = glm::scale(m, {sp.size * sp.aspect * s * frac, sp.size * s * frac, 1.0f});
      m_renderer->AddQuadToBatch(m, Theme::Alpha(sp.color, frac * frac));
    }
    m_renderer->EndBatchQuads();
    m_renderer->EndFrame();
    return;
  }

  const auto &toast = m_achievementToasts.front();
  const float t = toast.elapsed;
  const float dur = toast.duration;

  float slideIn = 1.0f;
  if (t < 0.42f && !Theme::ReducedMotion) {
    const float u = std::clamp(t / 0.42f, 0.0f, 1.0f);
    constexpr float c1 = 1.70158f;
    constexpr float c3 = c1 + 1.0f;
    const float x = u - 1.0f;
    slideIn = 1.0f + c3 * x * x * x + c1 * x * x;
  }
  const float exitStart = dur - 0.45f;
  const float exitU = std::clamp((t - exitStart) / 0.45f, 0.0f, 1.0f);
  const float slideOut = Theme::ReducedMotion ? exitU : (exitU * exitU);
  const float alpha = (t < 0.14f) ? std::clamp(t / 0.14f, 0.0f, 1.0f)
                                  : (1.0f - exitU);
  if (alpha <= 0.01f) {
    return;
  }

  const float pop = std::max(0.0f, 1.0f - t / 0.55f);
  const float cardScale =
      Theme::ReducedMotion
          ? 1.0f
          : (1.0f + 0.055f * std::sin(std::clamp(t / 0.42f, 0.0f, 1.0f) *
                                      3.14159f));
  const glm::vec2 cardSize = baseCardSize * cardScale;
  const float offY =
      (1.0f - slideIn + slideOut) * (cardSize.y + margin * 1.6f);
  const glm::vec2 center{anchorTarget.x, anchorTarget.y + offY};
  const glm::vec2 pos = glm::round(center - cardSize * 0.5f);

  const float pulse =
      Theme::ReducedMotion ? 0.5f : (0.5f + 0.5f * std::sin(t * 5.6f));
  const glm::vec4 accent = glm::mix(gold, Theme::Lime, pulse * 0.55f);

  m_renderer->BeginFrame(ui.projection);
  if (pop > 0.01f && !Theme::ReducedMotion) {
    const glm::vec2 extra((6.f + 5.f * (1.f - pop)) * s);
    m_renderer->DrawRoundedPanel(
        pos - extra, glm::round(cardSize + extra * 2.f),
        Theme::Alpha(gold, 0.28f * pop * alpha), 15.f * s, 0.0f, gold,
        ui.projection);
  }

  float sheen = 0.0f;
  float sheenPhase = -0.5f;
  if (!Theme::ReducedMotion && t >= 0.20f && t <= 1.05f) {
    sheen = 1.0f;
    sheenPhase = (t - 0.20f) / 0.85f;
  } else if (!Theme::ReducedMotion && t >= 1.55f && t <= 2.30f) {
    sheen = 0.65f;
    sheenPhase = (t - 1.55f) / 0.75f;
  }
  m_renderer->DrawRoundedPanel(pos, glm::round(cardSize),
                               Theme::Alpha(Theme::Surface, 0.96f * alpha),
                               12.f * s, std::max(1.5f, 2.0f * s),
                               Theme::Alpha(accent, 0.95f * alpha),
                               ui.projection, sheen, sheenPhase);

  // Left trophy emblem badge + double shockwave ripple rings + starburst + confetti
  const glm::vec2 badgeCenter = center + glm::vec2(-132.f * s, 1.f * s);
  const glm::vec2 badgeSize = glm::vec2(46.f, 46.f) * s;

  if (!Theme::ReducedMotion && t < 0.80f) {
    for (int ring = 0; ring < 2; ++ring) {
      const float delay = static_cast<float>(ring) * 0.14f;
      const float rt = std::clamp((t - delay) / 0.56f, 0.0f, 1.0f);
      if (rt > 0.0f && rt < 1.0f) {
        const float rSize = (46.0f + 42.0f * rt) * s;
        const float rAlpha = (1.0f - rt) * (1.0f - rt) * 0.75f * alpha;
        const glm::vec4 rCol = ring == 0 ? gold : Theme::Lime;
        m_renderer->DrawRoundedPanel(
            glm::round(badgeCenter - glm::vec2(rSize * 0.5f)),
            glm::round(glm::vec2(rSize)), Theme::Alpha(rCol, 0.0f),
            rSize * 0.28f, std::max(1.5f, (2.8f - 1.6f * rt) * s),
            Theme::Alpha(rCol, rAlpha), ui.projection);
      }
    }
  }

  m_renderer->DrawRoundedPanel(glm::round(badgeCenter - badgeSize * 0.5f),
                               glm::round(badgeSize),
                               Theme::Alpha(Theme::Raised, 0.95f * alpha),
                               10.f * s, std::max(1.f, 1.5f * s),
                               Theme::Alpha(gold, 0.88f * alpha),
                               ui.projection);

  if (!Theme::ReducedMotion && t < 0.75f) {
    const float rayFade = std::max(0.0f, 1.0f - t / 0.75f) * alpha;
    m_renderer->BeginBatchQuads();
    for (int k = 0; k < 6; ++k) {
      const float ang = t * 1.9f + static_cast<float>(k) * 1.047197f;
      glm::mat4 m = glm::translate(glm::mat4(1.0f), {badgeCenter, 0.0f});
      m = glm::rotate(m, ang, {0.0f, 0.0f, 1.0f});
      m = glm::scale(m, {28.f * s, 2.2f * s, 1.0f});
      m_renderer->AddQuadToBatch(m, Theme::Alpha(gold, 0.34f * rayFade));
    }
    m_renderer->EndBatchQuads();
  }

  const float iconWiggle =
      Theme::ReducedMotion
          ? 1.0f
          : (1.0f + 0.26f * std::exp(-t * 5.5f) * std::sin(t * 20.0f));
  ui.Icon(ICON_FA_TROPHY, badgeCenter, 22.f * s * iconWiggle,
          Theme::Alpha(gold, alpha));

  if (!Theme::ReducedMotion && !m_toastSparks.empty()) {
    m_renderer->BeginBatchQuads();
    for (const auto &sp : m_toastSparks) {
      const float frac = std::clamp(sp.life / sp.maxLife, 0.0f, 1.0f);
      glm::mat4 m = glm::translate(
          glm::mat4(1.0f), {badgeCenter + sp.pos * s, 0.0f});
      m = glm::rotate(m, sp.angle, {0.0f, 0.0f, 1.0f});
      m = glm::scale(
          m, {sp.size * sp.aspect * s * frac, sp.size * s * frac, 1.0f});
      m_renderer->AddQuadToBatch(m,
                                 Theme::Alpha(sp.color, frac * frac * alpha));
    }
    m_renderer->EndBatchQuads();
  }

  if (!Theme::ReducedMotion && t < 2.4f) {
    const float sparkFade = std::clamp(1.0f - (t - 1.4f), 0.0f, 1.0f) * alpha;
    for (int k = 0; k < 4; ++k) {
      const float ang = t * 2.8f + static_cast<float>(k) * 1.570796f;
      const float dist = (26.f + 5.f * std::sin(t * 7.f + static_cast<float>(k))) * s;
      const glm::vec2 sp =
          badgeCenter + glm::vec2(std::cos(ang), std::sin(ang)) * dist;
      const glm::vec4 spCol = (k % 2 == 0) ? Theme::Lime : gold;
      ui.Rect(sp, glm::vec2(4.f * s), Theme::Alpha(spCol, 0.85f * sparkFade));
    }
  }

  const float leftX = center.x - 92.f * s;
  const std::string headerTxt =
      std::string("UNLOCKED  /  ") + toast.category;
  ui.Label(headerTxt, {leftX, center.y + 13.f * s}, 11.f * s,
           Theme::Alpha(gold, alpha), "Title", 248.f * s, 0.0f);
  ui.Label(toast.title, {leftX, center.y - 8.f * s}, 14.f * s,
           Theme::Alpha(Theme::Paper, alpha), "Default", 248.f * s, 0.0f);

  const float barW = 316.f * s;
  const float remain = std::clamp(1.0f - t / dur, 0.0f, 1.0f);
  const float barY = pos.y + 7.f * s;
  const float fillW = std::max(2.f * s, barW * remain);
  const float fillCenterX = center.x - barW * 0.5f * (1.0f - remain);
  ui.Rect({center.x, barY}, {barW, 3.f * s},
          Theme::Alpha(Theme::Edge, 0.45f * alpha));
  ui.Rect({fillCenterX, barY}, {fillW, 3.f * s},
          Theme::Alpha(glm::mix(Theme::Lime, gold, remain), alpha));
  if (!Theme::ReducedMotion && remain > 0.02f) {
    const float headX = center.x - barW * 0.5f + barW * remain;
    ui.Rect({headX, barY}, {6.f * s, 5.f * s}, Theme::Alpha(Theme::Paper, alpha));
  }

  if (m_achievementToasts.size() > 1) {
    const std::string more =
        "+" + std::to_string(m_achievementToasts.size() - 1) + " MORE";
    ui.Pill({pos.x + cardSize.x - 42.f * s, pos.y + cardSize.y - 2.f * s},
            glm::vec2(72.f, 20.f) * s, more, s, Theme::Pink, Theme::Paper);
  }

  m_renderer->EndFrame();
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
  if (m_seasonalAudio && m_audioManager) {
    Seasonal::SeasonalAudio::Stop(*m_audioManager);
  }
  m_seasonalAudio.reset();
  if (m_winterWorld) {
    m_winterWorld->FlushSave();
    m_winterWorld.reset();
  }
  m_gameStateManager.reset();
  if (m_onlineClient) {
    m_onlineClient->Shutdown();
    m_onlineClient.reset();
  }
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
      if (!m_isExitPromptActive) {
        if (auto *state = m_gameStateManager->GetCurrentState()) {
          state->TextInput(event.text.text);
        }
      }
      break;
    case SDL_EVENT_DROP_FILE:
      if (event.drop.data) {
        (void)OpenSaveFileFromUtf8(event.drop.data);
      }
      break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
      m_focused = true;
      break;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
      m_suppressSyncNotify = true;
      ApplySettings();
      m_suppressSyncNotify = false;
      break;
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
      if (m_renderer) {
        m_targetDisplayHz = m_renderer->DetectedDisplayHz();
      }
      break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      m_focused = false;
      if (m_winterWorld) {
        m_winterWorld->Snowballs().ForceDropDrag();
      }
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
      if (m_winterWorld) {
        m_winterWorld->OnResize(GetFramebufferDimensions());
      }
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
    m_vsyncEnabled = present == SDL_GPU_PRESENTMODE_VSYNC;
    if (m_renderer) {
      m_renderer->OnSwapchainChanged();
    }
  } else {
    SDL_Log("Could not apply VSync setting: %s", SDL_GetError());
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
  const int safeTarget =
      (mode == GameMode::Sprint && targetLines > 0) ? targetLines : 40;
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
    if (m_sprintTarget != safeTarget) {
      if (scores) {
        scores->Save();
      }
      scores.reset();
      m_sprintTarget = safeTarget;
    }
  }
  if (!scores) {
    const uint32_t subKey =
        (mode == GameMode::Daily)
            ? seed
            : (mode == GameMode::Sprint ? static_cast<uint32_t>(m_sprintTarget)
                                        : 0u);
    scores = std::make_unique<HighScoreManager>(
        Paths::HighScores(), mode == GameMode::Sprint,
        static_cast<uint8_t>(mode), subKey);
    scores->Load();
  }
  return scores.get();
}

bool Application::ClearHighScores() {
  for (auto &scores : m_scores) {
    scores.reset();
  }
  const bool ok = HighScoreManager::ClearAllBuckets(Paths::HighScores());
  if (ok && m_onlineClient) {
    m_onlineClient->Sync().NotifyRecordsChanged(true);
  }
  return ok;
}

bool Application::OpenSaveFileFromUtf8(const char *utf8Path) {
  if (!utf8Path || !*utf8Path) {
    return false;
  }
  const std::u8string u8(
      reinterpret_cast<const char8_t *>(utf8Path),
      reinterpret_cast<const char8_t *>(utf8Path + SDL_strlen(utf8Path)));
  return OpenSaveFile(std::filesystem::path(u8));
}

bool Application::OpenSaveFile(const std::filesystem::path &path) {
  const auto kind = BinarySave::PeekKind(path);
  if (!kind || !m_gameStateManager) {
    if (m_audioManager) {
      m_audioManager->Play(SFX_ID::Error);
    }
    return false;
  }
  if (*kind == BinarySave::SaveKind::Replay) {
    if (auto replay = ReplayData::Load(path)) {
      m_isExitPromptActive = false;
      if (m_audioManager) {
        m_audioManager->Play(SFX_ID::MenuSelect);
      }
      m_gameStateManager->ChangeState(
          std::make_unique<GameplayState>(std::move(*replay)));
      return true;
    }
  } else if (*kind == BinarySave::SaveKind::RunCheckpoint) {
    if (auto run = RunStore::LoadFromFile(path, std::nullopt,
                                          m_audioManager.get())) {
      m_isExitPromptActive = false;
      if (m_audioManager) {
        m_audioManager->Play(SFX_ID::MenuSelect);
      }
      m_gameStateManager->ChangeState(
          std::make_unique<GameplayState>(std::move(run)));
      return true;
    }
  }
  if (m_audioManager) {
    m_audioManager->Play(SFX_ID::Error);
  }
  return false;
}

void Application::ApplySettings() {
  auto &s = profile.settings;
  m_audioManager->SetMasterVolume(static_cast<float>(s.master) * .1f);
  m_audioManager->SetMusicVolume(static_cast<float>(s.music) * .1f);
  m_audioManager->SetSfxVolume(static_cast<float>(s.effects) * .1f);
  m_audioManager->SetAmbienceVolume(static_cast<float>(s.ambienceVol) * .1f);
  m_audioManager->SetEnvSfxVolume(static_cast<float>(s.envSfxVol) * .1f);
  if (s.vsync != m_vsyncEnabled) {
    SetVSync(s.vsync);
    s.vsync = m_vsyncEnabled;
  }
  bool fullscreen = (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0;
  if (fullscreen != s.fullscreen &&
      !SDL_SetWindowFullscreen(m_window, s.fullscreen)) {
    s.fullscreen = fullscreen;
  }
  SDL_GetWindowSize(m_window, &m_windowWidth, &m_windowHeight);
  SDL_GetWindowSizeInPixels(m_window, &m_framebufferWidth,
                            &m_framebufferHeight);
  SetupExitPrompt();
  Theme::ReducedMotion = s.reducedMotion;
  TetrisCell::palette = s.palette;

  m_seasonalDate = Seasonal::SeasonalClock::ResolveLocalDate();
  m_winterActive =
      (s.seasonalMode == SeasonalMode::AlwaysOn) ||
      (s.seasonalMode == SeasonalMode::Automatic &&
       Seasonal::SeasonalClock::IsWinterWindow(m_seasonalDate));
  TetrisCell::crystalMode = m_winterActive && s.crystalPieces;
  m_audioManager->SetSeasonalContext(m_winterActive, s.musicMode);

  const bool useFrostLight =
      (s.appearance == AppearanceMode::FrostLight) ||
      (s.appearance == AppearanceMode::System &&
       SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT);
  const bool frostSlateBoard = (s.boardStyle == BoardStyle::FrostSlate);
  Theme::SetTargetTheme(useFrostLight, m_winterActive, frostSlateBoard,
                        !m_themeInitialized);
  if (!m_themeInitialized) {
    m_backgroundColor = Theme::Ink;
  }

  if (m_renderer) {
    if (m_winterActive && !m_renderer->HasWinterAtlas()) {
      const auto &atlas = Seasonal::BuildWinterPixelAtlas();
      if (!m_renderer->UploadWinterPixelAtlas(atlas.width, atlas.height,
                                              atlas.albedoRgba.data(),
                                              atlas.attrRgba.data())) {
        SDL_Log("Failed to upload native winter pixel-art atlas");
      }
    } else if (!m_winterActive && m_renderer->HasWinterAtlas()) {
      m_renderer->ReleaseWinterAtlas();
    }
  }
  if (m_winterWorld) {
    if (m_winterActive) {
      m_winterWorld->OnResize(GetFramebufferDimensions());
      m_winterWorld->EnsureLoaded(Paths::HighScores().parent_path(),
                                  m_seasonalDate, s.snowIntensity);
    } else {
      m_winterWorld->ReleaseResources();
    }
  }
  if (m_audioManager && m_gameStateManager && !m_gameStateManager->IsEmpty()) {
    if (auto *cur = m_gameStateManager->GetCurrentState()) {
      const auto policy = cur->WinterPolicy();
      if (!policy.isGameplayActive && m_audioManager->IsMusicPlaying()) {
        // Keep Menu music synchronized live when toggling Winter/MusicMode in Settings.
        m_audioManager->Play(MenuMusicTrack(), true, true);
      }
    }
  }
  if (m_themeInitialized && !m_suppressSyncNotify && m_onlineClient) {
    m_onlineClient->Sync().NotifySettingsSaved(profile.settings, false);
  }
}

void Application::RenderWinterBackdrop(glm::vec2 screen) const {
  if (m_winterWorld && m_winterActive && m_renderer) {
    m_winterWorld->RenderBackdropSnow(
        *m_renderer, RenderUtils::CreateUIProjection(screen), profile.settings);
  }
}

void Application::RenderWinterForeground(const Theme::Canvas &ui) const {
  if (m_winterWorld && m_winterActive) {
    m_winterWorld->RenderForeground(ui, profile.settings,
                                    m_perfGovernor.Current());
  }
}

float Application::TargetFrameHz() const {
  return FramePacing::For(profile.settings.fpsCap, m_targetDisplayHz,
                          m_vsyncEnabled).limitHz;
}

bool Application::ResetWinterWorld(WinterResetScope scope) {
  const auto savesDir = Paths::SaveDir();
  bool ok = false;
  if (m_winterWorld && m_winterActive) {
    if (scope == WinterResetScope::Snow) {
      m_winterWorld->ClearSnow();
      ok = true;
    } else if (scope == WinterResetScope::Snowmen) {
      m_winterWorld->ClearSnowmen();
      ok = true;
    } else {
      m_winterWorld->ClearAll();
      ok = true;
    }
  } else if (!savesDir.empty()) {
    if (scope == WinterResetScope::All) {
      ok = Seasonal::WinterSave::Remove(savesDir);
    } else {
      Seasonal::WinterSaveData data{};
      Seasonal::WinterSyncState sync{};
      if (!Seasonal::WinterSave::LoadWithSync(savesDir, data, sync)) {
        ok = true;
      } else {
        std::vector<Seasonal::WinterUuid> deletedSnowmen;
        if (scope == WinterResetScope::Snow) {
          data.floorHeightPx.fill(0.0f);
        } else if (scope == WinterResetScope::Snowmen) {
          for (const auto &sm : data.snowmen) {
            if (!Seasonal::IsZeroUuid(sm.syncUuid)) {
              deletedSnowmen.push_back(sm.syncUuid);
            }
          }
          data.snowmen.clear();
        }
        ok = Seasonal::WinterSave::SaveWithSync(savesDir, data, sync,
                                                deletedSnowmen);
      }
    }
  }
  if (ok && m_onlineClient) {
    m_onlineClient->Sync().NotifyWinterChanged();
  }
  return ok;
}
