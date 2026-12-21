#include "VersusState.h"
#include "GameStateManager.h"
#include "MainMenuState.h"
#include "RenderUtils.h"
#include <random>

namespace {
float Scale(glm::vec2 screen) { return Theme::Fit(screen, 582, 710); }
float RaceScale(glm::vec2 screen) { return Theme::Fit(screen, 756, 856); }
} // namespace
void VersusState::OnEnter(Application *app) {
  m_app = app;
  if (m_mode == GameMode::Local)
    Start(std::random_device{}());
  else
    Show(Page::Lobby);
}
void VersusState::OnExit() {
  if (m_page == Page::Address)
    SDL_StopTextInput(m_app->GetWindow());
  m_app->GetAudioManager()->StopMusic();
}
void VersusState::Menu() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  m_app->GetStateManager()->ChangeState(std::make_unique<MainMenuState>());
}
void VersusState::Show(Page page) {
  auto *audio = m_app->GetAudioManager();
  if (page == Page::Error)
    audio->Play(SFX_ID::Error);
  else if (page == Page::Lobby && m_page != Page::Lobby)
    audio->Play(SFX_ID::MenuBack);
  else if (page == Page::Address || page == Page::Waiting)
    audio->Play(SFX_ID::MenuSelect);
  if (m_page == Page::Address)
    SDL_StopTextInput(m_app->GetWindow());
  m_page = page;
  if (page == Page::Address)
    SDL_StartTextInput(m_app->GetWindow());
  if (page == Page::Lobby || page == Page::Error) {
    m_link.reset();
    m_race.reset();
    m_sent.clear();
    m_pending = {};
    m_time = 0;
    m_app->GetAudioManager()->StopMusic();
  }
  m_selected = 0;
  Layout();
}
void VersusState::Connect(bool host) {
  m_link = std::make_unique<RaceLink>();
  m_local = host ? 0 : 1;
  m_seed = host ? std::random_device{}() : 0;
  if (host)
    m_link->Host();
  else
    m_link->Join(m_address.empty() ? "127.0.0.1" : m_address);
  Show(Page::Waiting);
}
void VersusState::Start(uint32_t seed) {
  m_seed = seed;
  m_race =
      std::make_unique<Race>(m_mode, seed, m_app->GetAudioManager(), m_local);
  m_pending = {};
  Show(Page::Playing);
  auto screen = m_app->GetFramebufferDimensions();
  OnResize(screen.x, screen.y);
  m_app->GetAudioManager()->StartRun(m_race->Countdown());
}
void VersusState::Layout() {
  auto screen = m_app->GetFramebufferDimensions();
  float s = Scale(screen);
  m_buttons.clear();
  auto button = [&](const char *name, float y, auto fn,
                    glm::vec4 color = Theme::Lime) {
    m_buttons.emplace_back(name, screen * .5f + glm::vec2(0, y * s),
                           glm::vec2(305, 54) * s, fn, color);
  };
  switch (m_page) {
  case Page::Lobby:
    button("Host match", 36, [this] { Connect(true); });
    button("Join by IP", -36, [this] { Show(Page::Address); }, Theme::Pink);
    button("Main menu", -123, [this] { Menu(); }, Theme::Cherry);
    break;
  case Page::Address:
    button("Connect", -48, [this] { Connect(false); });
    button("Back", -120, [this] { Show(Page::Lobby); }, Theme::Cherry);
    break;
  case Page::Error:
  case Page::Waiting:
    button(
        m_page == Page::Waiting ? "Cancel" : "Back", -96,
        [this] { Show(Page::Lobby); }, Theme::Pink);
    break;
  case Page::Paused:
  case Page::Finished:
    if (m_page == Page::Paused)
      button("Resume", 8, [this] { Back(); });
    if (m_mode == GameMode::Local || m_local == 0)
      button(
          "Restart", m_page == Page::Paused ? -60 : 8,
          [this] {
            m_pending[0].controls.pressed |= Controls::Mask(Action::Restart);
          },
          Theme::Pink);
    button(
        "Main menu", m_page == Page::Paused ? -128 : -70, [this] { Menu(); },
        Theme::Cherry);
    break;
  case Page::Playing:
    break;
  }
}
void VersusState::OnResize(int width, int height) {
  Layout();
  if (!m_race)
    return;
  glm::vec2 screen(width, height);
  float s = RaceScale(screen);
  for (int i = 0; i < 2; i++)
    m_race->Board(i).SetBoardLayout(screen * .5f +
                                        glm::vec2(i ? 26 : -326, -300) * s,
                                    30 * s, m_app->GetRenderer());
}
void VersusState::TextInput(const char *text) {
  if (m_page != Page::Address)
    return;
  for (; *text && m_address.size() < 15; ++text)
    if ((*text >= '0' && *text <= '9') || *text == '.')
      m_address += *text;
}
void VersusState::FocusLost() {
  if (m_page == Page::Playing || m_page == Page::Paused ||
      m_page == Page::Waiting) {
    m_pending[m_local].controls = {};
    m_pending[m_local].forcePause = true;
  }
}
bool VersusState::Back() {
  if (m_page == Page::Lobby || m_page == Page::Finished)
    Menu();
  else if (m_page == Page::Paused || m_page == Page::Playing)
    m_pending[m_local].controls.pressed |= Controls::Mask(Action::Pause);
  else
    Show(Page::Lobby);
  return true;
}
void VersusState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  if (m_page == Page::Address) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) && !m_address.empty())
      m_address.pop_back();
    if (input->IsKeyJustPressed(SDL_SCANCODE_V) &&
        (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
      if (auto *clipboard = SDL_GetClipboardText()) {
        m_address.clear();
        TextInput(clipboard);
        SDL_free(clipboard);
      }
    }
  }
  if (m_page == Page::Playing || m_page == Page::Paused ||
      m_page == Page::Finished) {
    bool shared = m_mode == GameMode::Local;
    for (int i = 0; i < (shared ? 2 : 1); i++) {
      auto c = Controls::Read(*input, app->profile.settings, i, shared);
      if (m_page != Page::Playing) {
        c.pressed &=
            Controls::Mask(Action::Pause) | Controls::Mask(Action::Restart);
        c.held = 0;
      }
      auto &target = m_pending[shared ? i : m_local].controls;
      target.pressed |= c.pressed;
      target.held = c.held;
      if (c.Pressed(Action::Pause) || c.Pressed(Action::Restart))
        return;
    }
    if (m_page == Page::Playing)
      return;
  } else if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    Back();
    return;
  }
  app->HandleMenuNavigation(m_buttons, m_selected);
}

void VersusState::Tick(RaceFrame a, RaceFrame b) {
  if (a.controls.Pressed(Action::Restart) ||
      (m_mode == GameMode::Local && b.controls.Pressed(Action::Restart))) {
    Start(m_seed * 1664525u + 1013904223u);
    return;
  }
  if (m_race->Finished())
    return;
  auto *audio = m_app->GetAudioManager();
  const int count = m_race->Countdown();
  m_race->Tick(a, b);
  if (count != m_race->Countdown())
    audio->PlayCountdown(m_race->Countdown());
  if (m_race->Finished()) {
    Show(Page::Finished);
    audio->StopMusic();
    if (m_race->Winner() == 2)
      audio->Play(SFX_ID::Draw);
    else if (m_mode == GameMode::Local || m_race->Winner() == m_local)
      audio->Play(SFX_ID::Victory);
    else
      audio->Play(SFX_ID::GameOver);
    m_app->profile.Finish(m_race->Board(m_local), m_race->Winner() == m_local);
  } else if (m_race->Paused() != (m_page == Page::Paused)) {
    audio->SetPaused(m_race->Paused());
    Show(m_race->Paused() ? Page::Paused : Page::Playing);
  }
}
void VersusState::Update(Application *app, float dt) {
  UpdateButtons(m_buttons, m_selected, dt);
  if (m_link) {
    m_link->Poll();
    if (!m_link->Error().empty()) {
      m_message = m_link->Error();
      Show(Page::Error);
      return;
    }
    if (!m_link->Connected())
      return;
  } else if (!m_race)
    return;

  // Keep a bounded lead so a slower peer can catch up without dropping inputs.
  m_time = std::min(.2f, m_time + dt);
  for (auto &f : m_pending) {
    f.delay = app->profile.settings.delay;
    f.rate = app->profile.settings.rate;
  }
  while (m_time >= Race::Step) {
    if (m_link) {
      if (m_sent.size() >= 8 || !m_link->Send(m_pending[m_local], m_seed))
        break;
      m_sent.push_back(m_pending[m_local]);
    } else
      Tick(m_pending[0], m_pending[1]);
    for (auto &f : m_pending) {
      f.controls.pressed = 0;
      f.forcePause = false;
    }
    m_time -= Race::Step;
  }
  while (!m_sent.empty()) {
    RaceFrame peer;
    uint32_t seed;
    if (!m_link->Receive(peer, seed))
      break;
    if (!m_race)
      Start(m_local ? seed : m_seed);
    auto own = m_sent.front();
    m_sent.pop_front();
    if (m_local)
      Tick(peer, own);
    else
      Tick(own, peer);
  }
}
void VersusState::RenderRace(const Theme::Canvas &ui, glm::vec2 screen) {
  using namespace Theme;
  float s = RaceScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  auto &r = ui.renderer;
  auto down = glm::ortho(0.f, screen.x, screen.y, 0.f, -1.f, 1.f);
  r.BeginFrame(down);
  ui.Background(screen);
  Canvas board{r, ui.fonts, down};
  for (int i = 0; i < 2; i++) {
    auto &game = m_race->Board(i);
    auto center = at(i ? 176 : -176, 0);
    board.Panel(center, glm::vec2(316, 616) * s, s, Surface, i ? Pink : Lime);
    board.Rect(center, glm::vec2(300, 600) * s, Ink);
    game.GetGrid().RenderStaticGrid(Alpha(Edge, .65f));
    game.Render(&r, ReducedMotion);
  }
  r.EndFrame();
  r.BeginFrame(ui.projection);
  for (int i = 0; i < 2; i++) {
    auto &game = m_race->Board(i);
    int x = i ? 176 : -176;
    auto color = i ? Pink : Lime;
    auto label = m_mode == GameMode::Local
                     ? (i ? "Player 2" : "Player 1")
                     : (i == m_local ? "You" : "Opponent");
    ui.Label(label, at(x - 150, 383), 19 * s, color, "Title", 170 * s, 0);
    ui.Label(std::to_string(game.GetLinesCleared()) + " / 40", at(x + 150, 383),
             18 * s, Paper, "Title", 126 * s, 1);
    ui.Meter(at(x, 341), glm::vec2(300, 11) * s, game.GetLinesCleared() / 4,
             color);
    ui.Panel(at(x, -355), glm::vec2(316, 60) * s, s);
    ui.Label("Hold", at(x - 118, -336), 10 * s, game.CanHold() ? color : Muted);
    if (auto held = game.GetHeldPiece())
      RenderUtils::RenderPiecePreview(&r, *held, at(x - 118, -363), 14 * s);
    ui.Rect(at(x - 77, -355), glm::vec2(2, 44) * s, Edge);
    for (int k = 0; k < 5; k++)
      RenderUtils::RenderPiecePreview(&r, game.GetNextPiece(k),
                                      at(x - 51 + 45 * k, -355), 11 * s);
  }
  ui.Label("First to 40 lines   /   Esc to pause", at(0, -407), 13 * s, Muted,
           "Default");
  if (m_page == Page::Playing && m_race->Countdown()) {
    for (int sign : {-1, 1})
      ui.Label(std::to_string(m_race->Countdown()), at(176 * sign, 0), 78 * s,
               sign > 0 ? Pink : Lime);
  }
}
void VersusState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  float s = Scale(screen);
  auto at = [&](float y) { return screen * .5f + glm::vec2(0, y * s); };
  Canvas ui{*renderer, *app->GetTextRenderer(),
            RenderUtils::CreateUIProjection(screen)};
  if (m_race)
    RenderRace(ui, screen);
  else {
    renderer->BeginFrame(ui.projection);
    ui.Background(screen, true);
  }
  if (m_page != Page::Playing) {
    ui.Dialog(screen, glm::vec2(502, 408) * s, s);
    std::string title = "Online versus", hint;
    switch (m_page) {
    case Page::Lobby:
      hint = "Direct IPv4   /   TCP " + std::to_string(RaceLink::Port);
      break;
    case Page::Address:
      title = "Join match";
      hint = "Type or paste the host IPv4 address";
      ui.Panel(at(33), glm::vec2(370, 52) * s, s, Raised, Lime);
      ui.Label(m_address.empty() ? "127.0.0.1" : m_address, at(33), 20 * s,
               m_address.empty() ? Muted : Paper, "Default");
      break;
    case Page::Waiting:
      title = m_local ? "Connecting" : "Hosting";
      hint = m_local ? "Waiting for host"
                     : "Waiting for player 2 on TCP " +
                           std::to_string(RaceLink::Port);
      break;
    case Page::Error:
      title = "Match closed";
      hint = m_message;
      break;
    case Page::Paused:
      title = "Paused";
      hint = m_mode == GameMode::Online ? "Either player can resume"
                                        : "Local versus";
      break;
    case Page::Finished: {
      int winner = m_race->Winner();
      title = winner == 2 ? "Draw"
              : m_mode == GameMode::Local
                  ? (winner ? "Player 2 wins" : "Player 1 wins")
                  : (winner == m_local ? "You win" : "Opponent wins");
      hint = m_local ? "Host can restart the match"
                     : FormatTime(m_race->Board(0).ElapsedMs());
      break;
    }
    case Page::Playing:
      break;
    }
    ui.Label(title, at(142), 31 * s, Paper, "Title", 450 * s);
    ui.Label(hint, at(88), 14 * s, Muted, "Default", 444 * s);
    DrawButtons(ui, m_buttons, m_selected);
  }
  renderer->EndFrame();
}
