#pragma once

#include "GameState.h"
#include "ParticleSystem.h"
#include "TetrisGame.h"
#include "UI.h"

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

  double m_horizontalMoveTimer = 0.0;
  double m_verticalMoveTimer = 0.0;
  double m_moveRepeatDelay = 0.15;
  double m_moveRepeatRate = 0.05;

  float m_screenShakeTimer = 0.0f;
  float m_screenShakeIntensity = 0.0f;

  void TriggerTetrisEffect(const PlaceResult &result);
  void EmitLineClearParticles(const PlaceResult &result);

  void ProcessSustainedInput(Application *app, float deltaTime);
  void UpdateScreenShake(float deltaTime);
};