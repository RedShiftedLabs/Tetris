#pragma once

#include "Controls.h"
#include "GamePhase.h"
#include "GameState.h"
#include "Graphics/ParticleSystem.h"
#include "TetrisGame.h"
#include "UI.h"
#include "UI/Button.h"
#include <vector>

class GameplayState : public GameState {
public:
  explicit GameplayState(GameMode mode = GameMode::Marathon) : m_mode(mode) {}
  explicit GameplayState(std::shared_ptr<TetrisGame> run)
      : m_tetrisGame(std::move(run)), m_mode(m_tetrisGame->Mode()) {}
  bool Back() override;
  void FocusLost() override { PauseGame(); }
  void OnEnter(Application *app) override;
  void OnExit() override;
  void HandleInput(Application *app) override;
  void Update(Application *app, float deltaTime) override;
  void Render(Application *app, Renderer *renderer) override;
  void OnResize(int newWidth, int newHeight) override;

private:
  std::shared_ptr<TetrisGame> m_tetrisGame;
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

  GameMode m_mode;
  GamePhase m_beforePause = GamePhase::Playing;
  PlayerInput m_player;
  Controls m_controls;
  HighScoreManager *Scores() const;
  float m_screenShakeTimer = 0.0f;
  float m_screenShakeIntensity = 0.0f;

  // Floating text system
  struct FloatingText {
    glm::vec2 position;
    std::string text;
    float lifeTime;
    float alpha;
  };
  std::vector<FloatingText> m_floatingTexts;

  // Combo counter display
  float m_comboDisplayScale = 1.0f;
  int m_lastComboCount = 0;

  // High Score State
  bool m_isNewHighScore = false;
  bool m_personalBest = false;
  std::vector<const char *> m_unlocks;
  bool m_saved = false;
  float m_sinceSave = 0;
  int m_highScorePosition = 0; // 1-10, or 0 if not in top 10

  void ResetGame();
  void PrepareRun();
  void Checkpoint();
  void PauseGame();
  void ResumeGame();

  static void HandleMenuInput(Application *app, std::vector<Button> &buttons,
                              int &selectedButton);
  void HandleHudInput(Application *app);

  void SetupPauseUI();
  void SetupGameOverUI();
  void SetupHudUI();

  void OpenSettings();
  void MainMenu();
  void RenderPauseOverlay(const Theme::Canvas &ui);
  void RenderGameOver(const Theme::Canvas &ui);

  void TriggerTetrisEffect(const PlaceResult &result);
  void EmitLineClearParticles(const PlaceResult &result);
  void EmitHardDropParticles(const Tetromino &piece);

  void UpdateScreenShake(float deltaTime);

  // Update Helpers
  void UpdatePlayingPhase(Application *app, float deltaTime);
  void UpdateGetReadyPhase(Application *app, float deltaTime);
  void UpdateFloatingTexts(float deltaTime);
  void CheckAndHandleHighScore(int finalScore);
};
