#pragma once
#include "GameState.h"
#include "RaceLink.h"
#include "UI/Button.h"
#include <deque>

class VersusState : public GameState {
public:
  explicit VersusState(GameMode mode) : m_mode(mode) {}
  void OnEnter(Application *) override;
  void OnExit() override;
  void HandleInput(Application *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override;
  void FocusLost() override;
  void TextInput(const char *) override;
  bool Back() override;

private:
  GameMode m_mode;
  enum class Page { Lobby, Address, Waiting, Playing, Paused, Finished, Error };
  Page m_page = Page::Lobby;
  std::unique_ptr<Race> m_race;
  std::unique_ptr<RaceLink> m_link;
  std::deque<RaceFrame> m_sent;
  std::array<RaceFrame, 2> m_pending{};
  int m_local = 0;
  uint32_t m_seed = 0;
  std::string m_address, m_message;
  std::vector<Button> m_buttons;
  int m_selected = 0;
  float m_time = 0;

  void Show(Page);
  void Layout();
  void Menu();
  void Connect(bool host);
  void Start(uint32_t seed);
  void Tick(RaceFrame a, RaceFrame b);
  void RenderRace(const Theme::Canvas &, glm::vec2);
};
