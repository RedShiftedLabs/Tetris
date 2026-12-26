#pragma once

#include "Achievements.h"
#include "Controls.h"
#include "GamePhase.h"
#include "GameState.h"
#include "Graphics/ParticleSystem.h"
#include "Replay.h"
#include "TetrisGame.h"
#include "UI.h"
#include "UI/Button.h"
#include <optional>
#include <vector>

class GameplayState : public GameState {
public:
  explicit GameplayState(GameMode mode = GameMode::Marathon);
  explicit GameplayState(RunConfig config);
  explicit GameplayState(ReplayData replay);
  explicit GameplayState(std::shared_ptr<TetrisGame> run);
  ~GameplayState() override;

  bool Back() override;
  void FocusLost() override { PauseGame(); }
  void OnEnter(Application *app) override;
  void OnExit() override;
  void HandleInput(Application *app) override;
  void TextInput(const char *text) override;
  void Update(Application *app, float deltaTime) override;
  void Render(Application *app, Renderer *renderer) override;
  void OnResize(int newWidth, int newHeight) override;
  [[nodiscard]] WinterScreenPolicy WinterPolicy() const override {
    const bool modal = (m_currentPhase == GamePhase::Paused ||
                        m_currentPhase == GamePhase::ConfirmRestart ||
                        m_currentPhase == GamePhase::GameOver);
    const bool play = (m_currentPhase == GamePhase::Playing ||
                       m_currentPhase == GamePhase::GetReady);
    return {!modal, false, play};
  }
  void GatherWinterObstacles(Seasonal::WinterWorld &) const override;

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
  std::vector<Button> m_confirmButtons;
  int m_selectedConfirmButton = 0;
  std::vector<Button> m_gameOverButtons;
  int m_selectedGameOverButton = 0;
  std::vector<Button> m_hudButtons;
  int m_selectedHudButton = -1;

  RunConfig m_config;
  GameMode m_mode;
  bool m_resumed = false;
  bool m_isReplay = false;
  bool m_recordReplay = true;
  int m_replaySpeed = 1;
  ReplayData m_replay;
  ReplayReader m_replayReader;
  ReplayRecorder m_recorder;
  ReplayData m_lastReplay;

  std::optional<ReplayData> m_pbGhostReplay;
  std::unique_ptr<TetrisGame> m_pbGhostGame;
  ReplayReader m_pbGhostReader;
  PlayerInput m_pbGhostInput;
  std::string m_ghostLabel = "PB GHOST";

  enum class LbSubmitState { None, Pending, Verified, Failed, LocalOnly };
  LbSubmitState m_lbSubmitState = LbSubmitState::None;
  std::string m_lbSubmitStatus;
  uint64_t m_lbSubmitToken = 0;
  std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

  GamePhase m_beforePause = GamePhase::Playing;
  PlayerInput m_player;
  Controls m_controls;
  float m_simTime = 0.0f;
  [[nodiscard]] HighScoreManager *Scores() const;
  float m_screenShakeTimer = 0.0f;
  float m_screenShakeIntensity = 0.0f;

  struct FloatingText {
    glm::vec2 position{};
    std::string text;
    float lifeTime = 0.0f;
    float alpha = 1.0f;
  };
  std::vector<FloatingText> m_floatingTexts;

  float m_comboDisplayScale = 1.0f;
  int m_lastComboCount = 0;
  float m_overlayAnim = 1.0f;
  float m_arenaIntensity = 0.0f;
  float m_arenaDanger = 0.0f;

  // High Score State & Tag Editing
  bool m_isNewHighScore = false;
  bool m_personalBest = false;
  bool m_crystalClearedThisRun = false;
  bool m_editingTag = false;
  std::string m_tagDraft;
  float m_rewardDelay = 0;
  std::array<bool, kAchievementCount> m_startAchievements{};
  std::vector<const char *> m_unlocks;
  bool m_saved = false;
  float m_sinceSave = 0;
  int m_highScorePosition = 0;

  void ResetGame();
  void PrepareRun();
  void Checkpoint();
  void PauseGame();
  void ResumeGame();
  void OpenRestartPrompt();

  void HandleHudInput(Application *app);

  void SetupPauseUI();
  void SetupConfirmUI();
  void SetupGameOverUI();
  void SetupHudUI();

  void OpenSettings();
  void OpenGuide();
  void MainMenu();
  void RenderPauseOverlay(const Theme::Canvas &ui);
  void RenderConfirmOverlay(const Theme::Canvas &ui);
  void RenderGameOver(const Theme::Canvas &ui);

  void TriggerTetrisEffect(const PlaceResult &result);
  void HandleHardDropVisual(const Tetromino &preDrop, const PlaceResult &res);

  void UpdateScreenShake(float deltaTime);

  void FinishRun(Application *app);
  void UpdatePlayingPhase(Application *app, float deltaTime);
  void UpdateGetReadyPhase(Application *app, float deltaTime);
  void UpdateFloatingTexts(float deltaTime);
  void CheckAndHandleHighScore(int finalScore);
  void CommitTagEdit();
  void StopTagEdit();
};
