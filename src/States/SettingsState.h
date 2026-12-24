#pragma once
#include "GameState.h"
#include "UI/Button.h"

class SettingsState : public GameState {
public:
  void OnEnter(Application *) override;
  void OnExit() override;
  void HandleInput(Application *) override;
  void TextInput(const char *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override;
  bool Back() override;

private:
  std::vector<Button> m_buttons;
  int m_selected = 0;
  int m_player = -1;
  bool m_capture = false;
  bool m_editingTag = false;
  std::string m_tagDraft;
  void Layout();
  void Adjust(int row, int direction);
};
