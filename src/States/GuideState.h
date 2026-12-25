#pragma once
#include "GameState.h"
#include "UI/Button.h"
#include <vector>

class GuideState : public GameState {
public:
  void OnEnter(Application *app) override;
  void OnExit() override {}
  void HandleInput(Application *app) override;
  void Update(Application *app, float dt) override;
  void Render(Application *app, Renderer *renderer) override;
  void OnResize(int, int) override { Layout(); }
  bool Back() override;
  [[nodiscard]] WinterScreenPolicy WinterPolicy() const override {
    return {true, true, false};
  }
  void GatherWinterObstacles(Seasonal::WinterWorld &) const override;

private:
  std::vector<Button> m_buttons;
  int m_selected = 0;
  int m_page = 0;

  void Layout();
  void CyclePage(int dir);
};
