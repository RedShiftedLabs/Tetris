#pragma once

#include "GamePhase.h"
#include "GameState.h"
#include "ParticleSystem.h"
#include "TetrisGame.h"
#include "UI.h"
#include "UI/Button.h"
#include <vector>

class GameplayState : public GameState {
public:
  void OnEnter(Application *app) override;
  void OnExit() override;
  void HandleInput(Application *app) override;
  void Update(Application *app, float deltaTime) override;
  void Render(Application *app, Renderer *renderer) override;
  void OnResize(int newWidth, int newHeight) override;

private:
  std::unique_ptr<TetrisGame> m_tetrisGame;
  std::unique_ptr<UI> m_ui;
  std::unique_ptr<ParticleSystem> m_particleSystem;

  // Game Phase Management
  GamePhase m_currentPhase = GamePhase::GetReady;
  float m_getReadyTimer = 3.5f;

  // UI Elements
  std::vector<Button> m_pauseButtons;
  int m_selectedPauseButton = 0;
  std::vector<Button> m_gameOverButtons;
  int m_selectedGameOverButton = 0;
  std::vector<Button> m_hudButtons;
  int m_selectedHudButton = -1; // -1 for no selection

  double m_horizontalMoveTimer = 0.0;
  double m_verticalMoveTimer = 0.0;
  double m_moveRepeatDelay = 0.15;
  double m_moveRepeatRate = 0.05;

  float m_screenShakeTimer = 0.0f;
  float m_screenShakeIntensity = 0.0f;

  void ResetGame();
  void PauseGame();
  void ResumeGame();

  void HandlePlayingInput(Application *app);
  static void HandleMenuInput(Application *app, std::vector<Button> &buttons,
                              int &selectedButton);
  void HandleHudInput(Application *app);

  void SetupPauseUI();
  void SetupGameOverUI();
  void SetupHudUI();

  void RenderGetReadyOverlay(TextRenderer *textRenderer,
                             const glm::mat4 &projection);
  void RenderPauseOverlay(Renderer *renderer, TextRenderer *textRenderer,
                          const glm::mat4 &projection);
  void RenderGameOverButtons(Renderer *renderer, TextRenderer *textRenderer,
                             const glm::mat4 &projection);
  void RenderHudButtons(Renderer *renderer, TextRenderer *textRenderer,
                        const glm::mat4 &projection);

  void TriggerTetrisEffect(const PlaceResult &result);
  void EmitLineClearParticles(const PlaceResult &result);

  void ProcessSustainedInput(Application *app, float deltaTime);
  void UpdateScreenShake(float deltaTime);
};