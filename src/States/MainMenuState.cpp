#include "MainMenuState.h"
#include "GameStateManager.h"
#include "GameplayState.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "RenderUtils.h"
#include "SettingsState.h"

namespace {
float MenuScale(glm::vec2 screen) { return Theme::Fit(screen, 640, 760); }
} // namespace

void MainMenuState::OnEnter(Application *app) {
  m_app = app;
  auto dims = app->GetFramebufferDimensions();
  RecalculateLayout(dims.x, dims.y);
}

void MainMenuState::OnExit() {}

void MainMenuState::HandleInput(Application *app) {
  app->GetInputManager()->HandleMenuNavigation(m_buttons, m_selectedButton,
                                               app->GetWindowDimensions(),
                                               app->GetFramebufferDimensions());
}

void MainMenuState::Update(Application *, float deltaTime) {
  UpdateButtons(m_buttons, m_selectedButton, deltaTime);
}

void MainMenuState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  const Canvas ui{*renderer, *app->GetTextRenderer(),
                  RenderUtils::CreateUIProjection(screen)};
  const float s = MenuScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };

  renderer->BeginFrame(ui.projection);
  ui.Background(screen, true);
  ui.Logo(at(0, 174), 500 * s);
  const auto &scores = app->GetHighScoreManager()->GetScores();
  int best = scores.empty() ? 0 : scores.front().score;
  ui.Icon(ICON_FA_TROPHY, at(-95, 65), 20 * s, Pink);
  ui.Label("BEST", at(-47, 65), 13 * s, Muted, "Default");
  ui.Label(PaddedNumber(best, 6), at(50, 65), 16 * s, Paper, "Title",
           114 * s);
  for (int sign : {-1, 1}) {
    ui.Rect(at(sign * 151, 65), {55 * s, 2 * s}, Edge);
    ui.Rect(at(sign * 123, 65), glm::vec2(5 * s), Pink);
  }
  DrawButtons(ui, m_buttons, m_selectedButton);

  float k = std::max(s, .84f);
  auto hint = [&](float x) {
    return glm::vec2(screen.x * .5f + x * k, at(0, -273).y);
  };
  ui.Key(ICON_FA_ARROW_UP, hint(-137), 25, k, true);
  ui.Key(ICON_FA_ARROW_DOWN, hint(-107), 25, k, true);
  ui.Label("Navigate", hint(-44), 11 * k, Muted, "Default");
  ui.Key("ENTER", hint(44), 61, k);
  ui.Label("Select", hint(112), 11 * k, Muted, "Default");
  renderer->EndFrame();
}

void MainMenuState::OnResize(int width, int height) {
  RecalculateLayout(width, height);
}

void MainMenuState::RecalculateLayout(float width, float height) {
  const glm::vec2 screen(width, height);
  const float s = MenuScale(screen);
  auto at = [&](float y) { return screen * .5f + glm::vec2(0, y * s); };
  const auto size = glm::vec2(306, 62) * s;
  m_buttons.clear();
  m_buttons.emplace_back(
      "Play", at(-23), size,
      [this] {
        m_app->GetStateManager()->ChangeState(
            std::make_unique<GameplayState>());
      },
      Theme::Lime, ICON_FA_PLAY);
  m_buttons.emplace_back(
      "Settings", at(-105), size,
      [this] {
        m_app->GetStateManager()->PushState(std::make_unique<SettingsState>());
      },
      Theme::Pink, ICON_FA_COG);
  m_buttons.emplace_back(
      "Quit", at(-187), size, [this] { m_app->ToggleExitPrompt(); },
      Theme::Cherry, ICON_FA_POWER_OFF);
}
