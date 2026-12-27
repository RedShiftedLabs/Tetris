#pragma once

#include "GameState.h"
#include "OnlineTypes.h"
#include "UI/Button.h"
#include <memory>

class PlayerSetupState final : public GameState {
public:
  ~PlayerSetupState() override { *m_alive = false; }
  void OnEnter(Application *) override;
  void OnExit() override;
  void HandleInput(Application *) override;
  void TextInput(const char *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override { Layout(); }
  bool Back() override;
  [[nodiscard]] WinterScreenPolicy WinterPolicy() const override {
    return {false, false, false};
  }

private:
  enum class Step { Name, Providers, Friends };
  Step m_step = Step::Name;
  std::vector<Button> m_buttons;
  int m_selected = 0;
  std::string m_name, m_friend, m_notice;
  bool m_existingAccount = false;
  bool m_busy = false;
  bool m_selectAll = false;
  std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

  void Show(Step);
  void Layout();
  void Choose(bool online);
  void SignIn(Online::OAuthProvider provider);
  void Finish();
  void SendRequest();
  void Home();
};
