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
  enum class Page { Home, Play, Saved, Replace, Records, Stats, Achievements };
  Page m_page = Page::Home;
  int m_record = 0;
  std::vector<std::shared_ptr<TetrisGame>> m_runs;
  int m_slot = 0;
  bool m_fromPlay = false;
  bool m_replaceFailed = false;
  void SwitchRun(int direction);
  void SwitchRecord(int direction);
  void Saved(const Theme::Canvas &, glm::vec2, float) const;
  std::vector<Button> m_buttons;
  int m_selected = 0;
  void Open(Page page, SFX_ID cue = SFX_ID::MenuSelect, int selected = 0);
  void Layout();
  void Records(const Theme::Canvas &, glm::vec2, float) const;
};
