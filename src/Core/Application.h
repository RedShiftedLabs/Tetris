#pragma once

#include "AudioManager.h"
#include "GameConfig.h"
#include "GameMode.h"
#include "InputManager.h"
#include "Profile.h"
#include "RunStore.h"
#include "Seasonal/SeasonalClock.h"
#include "Seasonal/SeasonalPerfGovernor.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <array>
#include <cstdint>
#include <deque>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <string>
#include <vector>

class Renderer;
class TextRenderer;
class GameStateManager;
class HighScoreManager;
struct Button;
namespace Seasonal {
class WinterWorld;
class SeasonalAudio;
}
namespace Theme {
struct Canvas;
}
namespace Online {
class OnlineClient;
}

class Application {
public:
  static constexpr int DEFAULT_WIDTH = GameConfig::DefaultWindowWidth;
  static constexpr int DEFAULT_HEIGHT = GameConfig::DefaultWindowHeight;
  static constexpr int MIN_WIDTH = GameConfig::MinWindowWidth;
  static constexpr int MIN_HEIGHT = GameConfig::MinWindowHeight;

  Application();
  ~Application();

  bool Initialize();
  void Run();
  void RunFrame();
  void RunBenchmark(double initMs);
  void Quit();

  [[nodiscard]] bool IsRunning() const {
    return m_isRunning;
  }
  [[nodiscard]] SDL_Window *GetWindow() const {
    return m_window;
  }
  [[nodiscard]] SDL_GPUDevice *GetGPUDevice() const {
    return m_gpuDevice;
  }
  [[nodiscard]] glm::vec2 GetWindowDimensions() const;
  [[nodiscard]] glm::vec2 GetFramebufferDimensions() const {
    return {static_cast<float>(m_framebufferWidth),
            static_cast<float>(m_framebufferHeight)};
  }
  [[nodiscard]] double GetDeltaTime() const {
    return m_deltaTime;
  }
  [[nodiscard]] bool IsVSyncEnabled() const {
    return m_vsyncEnabled;
  }

  [[nodiscard]] InputManager *GetInputManager() const {
    return m_inputManager.get();
  }

  [[nodiscard]] Renderer *GetRenderer() const {
    return m_renderer.get();
  }
  [[nodiscard]] TextRenderer *GetTextRenderer() const {
    return m_textRenderer.get();
  }
  [[nodiscard]] GameStateManager *GetStateManager() const {
    return m_gameStateManager.get();
  }

  void SetBackgroundColor(const glm::vec4 &color);
  void SetVSync(bool enabled);
  void TriggerBloom(float boost);
  void ResetLiveAchievements();
  void CheckLiveAchievements(const TetrisGame &game,
                             const AchievementContext &ctx = {},
                             bool silent = false);
  void PopulateSeasonalAchievementCtx(AchievementContext &ctx) const;
  [[nodiscard]] Music_ID MenuMusicTrack() const;
  void ToggleExitPrompt();
  void HandleMenuNavigation(std::vector<Button> &buttons, int &selected);

  [[nodiscard]] AudioManager *GetAudioManager() const {
    return m_audioManager.get();
  }
  [[nodiscard]] Online::OnlineClient *Online() const noexcept {
    return m_onlineClient.get();
  }
  [[nodiscard]] uint64_t SyncApplyEpoch() const noexcept {
    return m_syncApplyEpoch;
  }
  [[nodiscard]] std::string PlayerNickname() const;
  Profile profile;
  RunStore runs;
  void ApplySettings();
  HighScoreManager *GetHighScoreManager(GameMode mode = GameMode::Marathon,
                                        uint32_t seed = 0,
                                        int targetLines = 40);
  bool ClearHighScores();
  bool OpenSaveFile(const std::filesystem::path &path);
  bool OpenSaveFileFromUtf8(const char *utf8Path);

  enum class WinterResetScope { Snow, Snowmen, All };
  [[nodiscard]] bool IsWinterActive() const { return m_winterActive; }
  [[nodiscard]] Seasonal::SeasonalDate CurrentSeasonalDate() const {
    return m_seasonalDate;
  }
  [[nodiscard]] const Seasonal::PerfSnapshot &SeasonalPerf() const {
    return m_perfGovernor.Current();
  }
  [[nodiscard]] float DetectedDisplayHz() const { return m_targetDisplayHz; }
  [[nodiscard]] float TargetFrameHz() const;
  bool ResetWinterWorld(WinterResetScope scope);
  [[nodiscard]] Seasonal::WinterWorld *Winter() const {
    return m_winterWorld.get();
  }
  [[nodiscard]] bool WinterConsumedMouse() const {
    return m_winterConsumedMouse;
  }
  void RenderWinterBackdrop(glm::vec2 screen) const;
  void RenderWinterForeground(const Theme::Canvas &ui) const;

private:
  SDL_Window *m_window = nullptr;
  SDL_GPUDevice *m_gpuDevice = nullptr;
  std::unique_ptr<Renderer> m_renderer;
  std::unique_ptr<TextRenderer> m_textRenderer;
  std::unique_ptr<GameStateManager> m_gameStateManager;
  std::unique_ptr<AudioManager> m_audioManager;
  std::array<std::unique_ptr<HighScoreManager>, 5> m_scores;
  uint32_t m_dailySeed = 0;
  int m_sprintTarget = 40;

  std::string m_windowTitle;
  bool m_isRunning;
  bool m_vsyncEnabled;
  glm::vec4 m_backgroundColor;

  int m_windowWidth;
  int m_windowHeight;
  int m_framebufferWidth;
  int m_framebufferHeight;

  double m_lastFrameTime;
  double m_deltaTime;

  std::unique_ptr<InputManager> m_inputManager;
  std::unique_ptr<Online::OnlineClient> m_onlineClient;
  uint64_t m_syncApplyEpoch = 0;
  bool m_suppressSyncNotify = false;

  bool m_focused = true;
  bool m_isExitPromptActive = false;
  float m_exitPromptAnimTimer = 0.0f;
  float m_bloomBoost = 0.0f;
  Seasonal::SeasonalDate m_seasonalDate{};
  Seasonal::SeasonalPerfGovernor m_perfGovernor;
  std::unique_ptr<Seasonal::WinterWorld> m_winterWorld;
  std::unique_ptr<Seasonal::SeasonalAudio> m_seasonalAudio;
  float m_seasonalClockCheckAccum = 0.0f;
  bool m_winterActive = false;
  bool m_themeInitialized = false;
  bool m_winterConsumedMouse = false;
  uint32_t m_cachedAchEggMask = 0;
  size_t m_cachedAchSnowmen = 0;
  size_t m_cachedAchMaxParts = 0;
  bool m_cachedAchHonked = false;
  float m_targetDisplayHz = 60.0f;
  struct ToastSpark {
    glm::vec2 pos{};
    glm::vec2 vel{};
    glm::vec4 color{};
    float size = 4.0f;
    float aspect = 2.0f;
    float life = 0.0f;
    float maxLife = 0.8f;
    float angle = 0.0f;
    float spin = 0.0f;
  };

  struct AchievementToast {
    static constexpr float kBaseDuration = 4.0f;
    static constexpr float kFastDuration = 2.8f;
    const char *title = "";
    const char *category = "";
    size_t index = 0;
    float elapsed = 0.0f;
    float duration = kBaseDuration;
    bool started = false;
  };

  std::vector<Button> m_exitPromptButtons;
  int m_selectedExitButton = 0;
  std::deque<AchievementToast> m_achievementToasts;
  std::vector<ToastSpark> m_toastSparks;
  std::array<uint64_t, 2> m_announcedAchievements{};

  void InitializeSDL();
  void InitializeGPU();
  void SetupExitPrompt();
  void LoadFonts();

  void PumpEventsAndUpdate();
  void UpdateTiming();
  void Update();
  void UpdateAchievementToasts(float dt);
  void Render();
  void Shutdown();

  void HandleExitPromptInput();
  void RenderAchievementToasts();
  void RenderExitPrompt();

  void UpdateWindowSize();
  void ResetInputFrameState();

  void HandleSDLEvent(const SDL_Event &event);
};
