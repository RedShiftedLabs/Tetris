#pragma once

#include "GameState.h"
#include "UI/Button.h"
#include <vector>

class SettingsState : public GameState {
public:
  void OnEnter(Application *app) override;
  void OnExit() override;
  void HandleInput(Application *app) override;
  void Update(Application *app, float deltaTime) override;
  void Render(Application *app, Renderer *renderer) override;
  void OnResize(int newWidth, int newHeight) override;

private:
  std::vector<Button> m_buttons;
  int m_selectedButton = 0;

  int Volume(int row) const;
  void SetVolume(int row, int steps);

  void RecalculateLayout(float screenWidth, float screenHeight);
};