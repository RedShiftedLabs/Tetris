#pragma once

#include "GameState.h"
#include "UI/Button.h"
#include <memory>
#include <vector>

class TextRenderer;

class MainMenuState : public GameState {
public:
  void OnEnter(Application *app) override;
  void OnExit() override;
  void HandleInput(Application *app) override;
  void Update(Application *app, float deltaTime) override;
  void Render(Application *app, Renderer *renderer) override;
  void OnResize(int newWidth, int newHeight) override;

private:
  std::unique_ptr<TextRenderer> m_titleRenderer;
  float m_titlePulse = 0.0f;
  std::vector<Button> m_buttons;
  int m_selectedButton = 0;

  void RecalculateLayout(float screenWidth, float screenHeight);
};