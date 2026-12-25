#pragma once

#include "AudioManager.h"
#include "GameConfig.h"
#include "GameMode.h"
#include "InputManager.h"
#include "Profile.h"
#include "RunStore.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <array>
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
  void ToggleExitPrompt();
  void HandleMenuNavigation(std::vector<Button> &buttons, int &selected);

  [[nodiscard]] AudioManager *GetAudioManager() const {
    return m_audioManager.get();
  }
  Profile profile;
  RunStore runs;
  void ApplySettings();
  HighScoreManager *GetHighScoreManager(GameMode mode = GameMode::Marathon,
                                        uint32_t seed = 0,
                                        int targetLines = 40);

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

  bool m_focused = true;
  bool m_isExitPromptActive = false;
  float m_exitPromptAnimTimer = 0.0f;
  float m_bloomBoost = 0.0f;
  std::vector<Button> m_exitPromptButtons;
  int m_selectedExitButton = 0;

  void InitializeSDL();
  void InitializeGPU();
  void SetupExitPrompt();
  void LoadFonts();

  void PumpEventsAndUpdate();
  void UpdateTiming();
  void Update();
  void Render();
  void Shutdown();

  void HandleExitPromptInput();
  void RenderExitPrompt();

  void UpdateWindowSize();
  void ResetInputFrameState();

  void HandleSDLEvent(const SDL_Event &event);
};
