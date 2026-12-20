#pragma once
#include "GameState.h"
#include "UI/Button.h"

class MainMenuState : public GameState {
public:
  void OnEnter(Application *) override;
  void OnExit() override {}
  void HandleInput(Application *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override { Layout(); }
  bool Back() override;

private:
  enum class Page { Home, Play, Records, Stats, Achievements };
  Page m_page = Page::Home;
  int m_record = 0;
  std::vector<Button> m_buttons;
  int m_selected = 0;
  void Open(Page page, int selected = 0);
  void Layout();
  void Records(const Theme::Canvas &, glm::vec2, float) const;
};
