#include "MainMenuState.h"
#include "GameStateManager.h"
#include "GameplayState.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "RenderUtils.h"
#include "SettingsState.h"
#include "VersusState.h"

namespace {
float MenuScale(glm::vec2 screen) { return Theme::Fit(screen, 610, 760); }
constexpr std::array descriptions{
    "Clear lines as the speed increases",
    "Clear 40 lines as fast as possible",
    "Score as much as you can in two minutes",
    "No gravity or lock timer. Hard drop to place.",
    "A shared sequence that changes at midnight UTC",
    "Race to 40 lines on one keyboard or two pads",
    "Host or join a two-player race by IP address",
    "Return to the main menu"};
} // namespace
void MainMenuState::OnEnter(Application *app) {
  m_app = app;
  Layout();
}
void MainMenuState::Open(Page page, int selected) {
  m_page = page;
  m_selected = selected;
  Layout();
}
bool MainMenuState::Back() {
  if (m_page == Page::Home)
    return false;
  if (m_page == Page::Stats || m_page == Page::Achievements)
    Open(Page::Records, 2);
  else
    Open(Page::Home, m_page == Page::Play ? 0 : 1);
  return true;
}
void MainMenuState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    if (!Back())
      app->ToggleExitPrompt();
    return;
  }
  if (m_page == Page::Records) {
    int change =
        int(input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
        int(input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    if (change) {
      m_record = (m_record + change + 5) % 5;
      return;
    }
  }
  input->HandleMenuNavigation(m_buttons, m_selected, app->GetWindowDimensions(),
                              app->GetFramebufferDimensions());
}
void MainMenuState::Update(Application *, float dt) {
  UpdateButtons(m_buttons, m_selected, dt);
}
void MainMenuState::Layout() {
  using namespace Theme;
  auto screen = m_app->GetFramebufferDimensions();
  float s = MenuScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  m_buttons.clear();
  if (m_page == Page::Home) {
    auto size = glm::vec2(322, 57) * s;
    m_buttons.emplace_back(
        "Play", at(0, 2), size, [this] { Open(Page::Play); }, Lime,
        ICON_FA_PLAY);
    m_buttons.emplace_back(
        "Records", at(0, -71), size, [this] { Open(Page::Records); }, Pink,
        ICON_FA_TROPHY);
    m_buttons.emplace_back(
        "Settings", at(0, -144), size,
        [this] {
          m_app->GetStateManager()->PushState(
              std::make_unique<SettingsState>());
        },
        Blue, ICON_FA_COG);
    m_buttons.emplace_back(
        "Quit", at(0, -217), size, [this] { m_app->ToggleExitPrompt(); },
        Cherry, ICON_FA_POWER_OFF);
    return;
  }
  if (m_page == Page::Play) {
    for (size_t i = 0; i < ModeNames.size(); i++) {
      auto mode = GameMode(i);
      m_buttons.emplace_back(
          ModeName(mode), at(0, 205 - 65 * int(i)), glm::vec2(375, 50) * s,
          [this, mode] {
            auto *manager = m_app->GetStateManager();
            if (mode == GameMode::Local || mode == GameMode::Online)
              manager->ChangeState(std::make_unique<VersusState>(mode));
            else
              manager->ChangeState(std::make_unique<GameplayState>(mode));
          },
          i < 4    ? Lime
          : i == 4 ? Pink
                   : Blue);
    }
  } else {
    if (m_page == Page::Records) {
      for (int d : {-1, 1})
        m_buttons.emplace_back(
            "", at(193 * d, 214), glm::vec2(54, 42) * s,
            [this, d] { m_record = (m_record + 5 + d) % 5; }, Pink,
            d < 0 ? ICON_FA_ARROW_LEFT : ICON_FA_ARROW_RIGHT);
    }
    m_buttons.emplace_back(
        m_page == Page::Stats ? "Leaderboard" : "Statistics", at(-125, -207),
        glm::vec2(232, 50) * s,
        [this] { Open(m_page == Page::Stats ? Page::Records : Page::Stats); },
        Blue);
    m_buttons.emplace_back(
        m_page == Page::Achievements ? "Leaderboard" : "Achievements",
        at(125, -207), glm::vec2(232, 50) * s,
        [this] {
          Open(m_page == Page::Achievements ? Page::Records
                                            : Page::Achievements);
        },
        Pink);
  }
  m_buttons.emplace_back(
      "Back", at(0, -281), glm::vec2(218, 49) * s, [this] { Back(); }, Cherry);
}
void MainMenuState::Records(const Theme::Canvas &ui, glm::vec2 screen,
                            float s) const {
  using namespace Theme;
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  bool board = m_page == Page::Records;
  bool stats = m_page == Page::Stats;
  ui.Label(board   ? "Leaderboard"
           : stats ? "Statistics"
                   : "Achievements",
           at(0, 309), 34 * s);
  ui.Panel(at(0, 15), glm::vec2(485, 325) * s, s);
  if (board) {
    auto mode = GameMode(m_record);
    ui.Label(ModeName(mode), at(0, 214), 21 * s, Pink, "Title", 300 * s);
    const auto &scores = m_app->GetHighScoreManager(mode)->GetScores();
    if (scores.empty())
      ui.Label(mode == GameMode::Sprint ? "Finish a sprint to set a time"
                                        : "Finish a run to set a score",
               at(0, 15), 15 * s, Muted, "Default", 422 * s);
    for (size_t i = 0; i < scores.size(); i++) {
      float y = 149 - 30 * int(i);
      ui.Label(PaddedNumber(i + 1, 2), at(-211, y), 14 * s, Muted, "Default", 0,
               0);
      ui.Label(mode == GameMode::Sprint ? FormatTime(scores[i].score)
                                        : PaddedNumber(scores[i].score, 6),
               at(-123, y), 15 * s, i ? Paper : Lime, "Default", 156 * s, 0);
      ui.Label(scores[i].date, at(210, y), 13 * s, Muted, "Default", 146 * s,
               1);
    }
    return;
  }
  const auto &t = m_app->profile.stats;
  if (stats) {
    ui.Label("Lifetime totals", at(0, 214), 21 * s, Pink);
    constexpr std::array names{"Finished games",    "Time played (min)",
                               "Pieces placed",     "Lines cleared",
                               "Four-line clears",  "T-spins",
                               "Perfect clears",    "Longest combo",
                               "Sprints completed", "Versus wins"};
    const int64_t values[]{
        t.runs,  t.timeMs / 60000, t.pieces, t.lines,   t.quads,
        t.spins, t.perfects,       t.combo,  t.sprints, t.wins};
    for (int i = 0; i < 10; i++) {
      ui.Label(names[i], at(-208, 149 - i * 30), 15 * s, Paper, "Heading",
               288 * s, 0);
      ui.Label(std::to_string(values[i]), at(208, 149 - i * 30), 15 * s, Lime,
               "Default", 117 * s, 1);
    }
  } else {
    constexpr std::array goals{
        "Finish a game",      "Clear four lines at once", "Perform a T-spin",
        "Chain three clears", "Clear the entire board",   "Finish a Sprint",
        "Win a versus race",  "Clear 1,000 lines"};
    const std::array unlocked{t.runs > 0,   t.quads > 0,    t.spins > 0,
                              t.combo >= 3, t.perfects > 0, t.sprints > 0,
                              t.wins > 0,   t.lines >= 1000};
    ui.Label(
        std::to_string(std::count(unlocked.begin(), unlocked.end(), true)) +
            " / 8 unlocked",
        at(0, 214), 21 * s, Pink);
    for (int i = 0; i < 8; i++) {
      float y = 145 - 37 * i;
      ui.Icon(ICON_FA_TROPHY, at(-202, y), 18 * s, unlocked[i] ? Lime : Edge);
      ui.Label(goals[i], at(-168, y), 15 * s, unlocked[i] ? Paper : Muted,
               "Heading", 301 * s, 0);
      ui.Label(unlocked[i] ? "Done" : "Locked", at(212, y), 13 * s,
               unlocked[i] ? Lime : Muted, "Default", 78 * s, 1);
    }
  }
}
void MainMenuState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  float s = MenuScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  const Canvas ui{*renderer, *app->GetTextRenderer(),
                  RenderUtils::CreateUIProjection(screen)};
  renderer->BeginFrame(ui.projection);
  ui.Background(screen, true);
  if (m_page == Page::Home) {
    ui.Logo(at(0, 205), 500 * s);
    auto &scores = app->GetHighScoreManager()->GetScores();
    ui.Icon(ICON_FA_TROPHY, at(-95, 87), 20 * s, Pink);
    ui.Label("BEST", at(-47, 87), 13 * s, Muted, "Default");
    ui.Label(PaddedNumber(scores.empty() ? 0 : scores.front().score, 6),
             at(50, 87), 16 * s, Paper, "Title", 114 * s);
    for (int sign : {-1, 1}) {
      ui.Rect(at(sign * 151, 87), {55 * s, 2 * s}, Edge);
      ui.Rect(at(sign * 123, 87), glm::vec2(5 * s), Pink);
    }
    ui.Key(ICON_FA_ARROW_UP, at(-137, -303), 25, s, true);
    ui.Key(ICON_FA_ARROW_DOWN, at(-107, -303), 25, s, true);
    ui.Label("Navigate", at(-44, -303), 11 * s, Muted, "Default");
    ui.Key("ENTER", at(44, -303), 61, s);
    ui.Label("Select", at(112, -303), 11 * s, Muted, "Default");
  } else if (m_page == Page::Play) {
    ui.Label("Choose mode", at(0, 322), 34 * s);
    ui.Label(descriptions[m_selected], at(0, 269), 14 * s, Muted, "Default",
             535 * s);
  } else
    Records(ui, screen, s);
  DrawButtons(ui, m_buttons, m_selected);
  renderer->EndFrame();
}
