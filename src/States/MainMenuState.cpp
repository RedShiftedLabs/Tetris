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
  m_runs = app->runs.List(app->GetAudioManager());
  Layout();
}
void MainMenuState::Open(Page page, SFX_ID cue, int selected) {
  m_app->GetAudioManager()->Play(cue);
  m_page = page;
  m_selected = selected;
  Layout();
}
bool MainMenuState::Back() {
  if (m_page == Page::Home)
    return false;
  if (m_page == Page::Replace)
    Open(Page::Saved, SFX_ID::MenuBack, 1);
  else if (m_page == Page::Saved) {
    if (m_fromPlay)
      Open(Page::Play, SFX_ID::MenuBack, int(m_runs[m_slot]->Mode()));
    else
      Open(Page::Home, SFX_ID::MenuBack);
  } else if (m_page == Page::Stats || m_page == Page::Achievements)
    Open(Page::Records, SFX_ID::MenuBack, 2);
  else
    Open(Page::Home, SFX_ID::MenuBack,
         int(!m_runs.empty()) + (m_page == Page::Play ? 0 : 1));
  return true;
}
void MainMenuState::SwitchRun(int direction) {
  int count = int(m_runs.size());
  if (count < 2)
    return;
  m_slot = (m_slot + count + direction) % count;
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
}
void MainMenuState::SwitchRecord(int direction) {
  m_record = (m_record + direction + 5) % 5;
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
}
void MainMenuState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    if (!Back())
      app->ToggleExitPrompt();
    return;
  }
  if (m_page == Page::Records || m_page == Page::Saved) {
    int change =
        int(input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
        int(input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    if (change) {
      if (m_page == Page::Saved)
        SwitchRun(change);
      else
        SwitchRecord(change);
      return;
    }
  }
  app->HandleMenuNavigation(m_buttons, m_selected);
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
    const bool saved = !m_runs.empty();
    auto size = glm::vec2(322, saved ? 50 : 57) * s;
    if (saved)
      m_buttons.emplace_back(
          "Continue", at(0, 20), size,
          [this] {
            m_fromPlay = false;
            m_slot = 0;
            Open(Page::Saved);
          },
          Lime, ICON_FA_PLAY);
    m_buttons.emplace_back(
        "Play", at(0, saved ? -44 : 2), size, [this] { Open(Page::Play); },
        saved ? Blue : Lime, saved ? ICON_FA_GAMEPAD : ICON_FA_PLAY);
    m_buttons.emplace_back(
        "Records", at(0, saved ? -108 : -71), size,
        [this] { Open(Page::Records); }, Pink, ICON_FA_TROPHY);
    m_buttons.emplace_back(
        "Settings", at(0, saved ? -172 : -144), size,
        [this] {
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_app->GetStateManager()->PushState(
              std::make_unique<SettingsState>());
        },
        Blue, ICON_FA_COG);
    m_buttons.emplace_back(
        "Quit", at(0, saved ? -236 : -217), size,
        [this] { m_app->ToggleExitPrompt(); }, Cherry, ICON_FA_POWER_OFF);
    return;
  }
  if (m_page == Page::Saved) {
    m_buttons.emplace_back(
        "Resume", at(0, -175), glm::vec2(426, 55) * s,
        [this] {
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_app->GetStateManager()->ChangeState(
              std::make_unique<GameplayState>(m_runs[m_slot]));
        },
        Lime, ICON_FA_PLAY);
    m_buttons.emplace_back(
        "Start over", at(-111, -247), glm::vec2(204, 49) * s,
        [this] {
          m_replaceFailed = false;
          Open(Page::Replace);
        },
        Cherry);
    m_buttons.emplace_back(
        "Back", at(111, -247), glm::vec2(204, 49) * s, [this] { Back(); },
        Pink);
    if (m_runs.size() > 1)
      for (int d : {-1, 1})
        m_buttons.emplace_back(
            "", at(d * 195, 244), glm::vec2(52, 42) * s,
            [this, d] { SwitchRun(d); }, Pink,
            d < 0 ? ICON_FA_ARROW_LEFT : ICON_FA_ARROW_RIGHT);
    return;
  }
  if (m_page == Page::Replace) {
    m_buttons.emplace_back(
        "Keep run", at(-110, -74), glm::vec2(201, 52) * s, [this] { Back(); },
        Lime);
    m_buttons.emplace_back(
        "Start over", at(110, -74), glm::vec2(201, 52) * s,
        [this] {
          auto mode = m_runs[m_slot]->Mode();
          if (!m_app->runs.Remove(mode)) {
            m_replaceFailed = true;
            m_app->GetAudioManager()->Play(SFX_ID::Error);
            return;
          }
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_app->GetStateManager()->ChangeState(
              std::make_unique<GameplayState>(mode));
        },
        Cherry);
    return;
  }
  if (m_page == Page::Play) {
    for (size_t i = 0; i < ModeNames.size(); i++) {
      auto mode = GameMode(i);
      auto run =
          std::find_if(m_runs.begin(), m_runs.end(), [mode](const auto &game) {
            return game->Mode() == mode;
          });
      int slot = run == m_runs.end() ? -1 : int(run - m_runs.begin());
      m_buttons.emplace_back(
          ModeName(mode), at(0, 205 - 65 * int(i)), glm::vec2(375, 50) * s,
          [this, mode, slot] {
            if (slot >= 0) {
              m_fromPlay = true;
              m_slot = slot;
              Open(Page::Saved);
              return;
            }
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            auto *manager = m_app->GetStateManager();
            if (mode == GameMode::Local || mode == GameMode::Online)
              manager->ChangeState(std::make_unique<VersusState>(mode));
            else
              manager->ChangeState(std::make_unique<GameplayState>(mode));
          },
          i < 4    ? Lime
          : i == 4 ? Pink
                   : Blue,
          slot >= 0 ? ICON_FA_SAVE : "");
    }
  } else {
    if (m_page == Page::Records) {
      for (int d : {-1, 1})
        m_buttons.emplace_back(
            "", at(193 * d, 214), glm::vec2(54, 42) * s,
            [this, d] { SwitchRecord(d); }, Pink,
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
      ui.Label(names[i], at(-208, 149 - i * 30), 15 * s, Paper, "Default",
               288 * s, 0);
      ui.Label(std::to_string(values[i]), at(208, 149 - i * 30), 15 * s, Lime,
               "Default", 117 * s, 1);
    }
  } else {
    const auto unlocked = t.Unlocked();
    ui.Label(
        std::to_string(std::count(unlocked.begin(), unlocked.end(), true)) +
            " / 8 unlocked",
        at(0, 214), 21 * s, Pink);
    for (size_t i = 0; i < AchievementGoals.size(); i++) {
      float y = 145.f - 37.f * i;
      ui.Icon(ICON_FA_TROPHY, at(-202, y), 18 * s, unlocked[i] ? Lime : Edge);
      ui.Label(AchievementGoals[i], at(-168, y), 15 * s,
               unlocked[i] ? Paper : Muted, "Default", 301 * s, 0);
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
  } else if (m_page == Page::Saved || m_page == Page::Replace)
    Saved(ui, screen, s);
  else
    Records(ui, screen, s);
  DrawButtons(ui, m_buttons, m_selected);
  renderer->EndFrame();
}

void MainMenuState::Saved(const Theme::Canvas &ui, glm::vec2 screen,
                          float s) const {
  using namespace Theme;
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  const auto &game = *m_runs[m_slot];
  auto mode = game.Mode();
  if (m_page == Page::Replace) {
    ui.Dialog(screen, glm::vec2(480, 282) * s, s);
    ui.Label("Start over?", at(0, 80), 30 * s, Paper);
    ui.Label(m_replaceFailed ? "Unable to remove this save."
                             : std::string("Your saved ") + ModeName(mode) +
                                   " run will be lost.",
             at(0, 12), 13 * s, Muted, "Default", 430 * s);
    return;
  }

  ui.Label("Saved runs", at(0, 320), 34 * s);
  ui.Label(ModeName(mode), at(0, 244), 22 * s, Pink, "Title", 302 * s);
  if (mode == GameMode::Daily) {
    auto date = std::to_string(game.Seed());
    if (date.size() == 8)
      date = date.substr(0, 4) + "-" + date.substr(4, 2) + "-" + date.substr(6);
    ui.Label(date + " UTC", at(0, 207), 12 * s, Muted, "Default");
  } else if (m_runs.size() > 1) {
    for (int i = 0; i < int(m_runs.size()); ++i)
      ui.Rect(at((i - (m_runs.size() - 1) * .5f) * 20, 206),
              glm::vec2(13, 4) * s, i == m_slot ? Lime : Edge);
  }
  ui.Panel(at(0, 34), glm::vec2(452, 300) * s, s);
  ui.Panel(at(-128, 34), glm::vec2(144, 272) * s, s, Ink, Edge);
  // Draw a read-only preview. The game clock and its pending clear stay frozen.
  auto cell = [&](int x, int y, glm::vec4 color) {
    if (y >= Grid::BUFFER_ZONE)
      ui.Rect(
          at(-128 + (x - 4.5f) * 13, 34 + (9.5f - y + Grid::BUFFER_ZONE) * 13),
          glm::vec2(11.6f) * s, color);
  };
  for (int y = Grid::BUFFER_ZONE; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      int value = game.GetGrid().getCell(x, y);
      cell(x, y, value ? TetrisCell::PieceColor(Color(value - 1)) : Surface);
    }
  }
  if (game.CanAct()) {
    const auto &piece = game.Current();
    for (auto block : piece.GetBlocks())
      cell(piece.GetX() + block.x, piece.GetY() + block.y,
           TetrisCell::PieceColor(piece.GetColor()));
  }

  const auto ms = game.ElapsedMs();
  const bool ultra = mode == GameMode::Ultra;
  ui.Label("Score", at(82, 145), 13 * s, Lime);
  ui.Label(PaddedNumber(game.GetScore(), 6), at(82, 109), 26 * s, Paper,
           "Title", 220 * s);
  ui.Rect(at(82, 79), glm::vec2(214, 1.5f) * s, Edge);
  auto stat = [&](const char *label, const std::string &value, float y) {
    ui.Label(label, at(-23, y), 14 * s, Muted, "Default", 90 * s, 0);
    ui.Label(value, at(187, y), 15 * s, Paper, "Default", 111 * s, 1);
  };
  stat(ultra ? "Time left" : "Played", FormatTime(ultra ? 120000 - ms : ms),
       53);
  stat("Lines",
       std::to_string(game.GetLinesCleared()) +
           (mode == GameMode::Sprint ? " / 40" : ""),
       18);
  stat("Level", std::to_string(game.GetLevel()), -17);
  ui.Rect(at(82, -43), glm::vec2(214, 1.5f) * s, Edge);
  ui.Label("Next", at(-23, -79), 12 * s, Pink, "Title", 48 * s, 0);
  for (int i = 0; i < 5; ++i)
    RenderUtils::RenderPiecePreview(&ui.renderer, game.GetNextPiece(i),
                                    at(50 + 31 * i, -79), 7.4f * s);
  if (m_runs.size() > 1)
    ui.Label("Left / right to switch runs", at(0, -319), 13 * s, Muted,
             "Default", 415 * s);
}
