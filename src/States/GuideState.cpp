#include "GuideState.h"
#include "GameStateManager.h"
#include "Icons.h"
#include "RenderUtils.h"
#include "Seasonal/WinterWorld.h"
#include <array>
#include <string>

namespace {
float Scale(glm::vec2 screen) { return Theme::Fit(screen, 640, 780); }

constexpr std::array<const char *, 3> kPageTitles{
    "Scoring & Versus Attacks", "T-Spins & Modern Tech", "Modes, Replays & Keys"};
} // namespace

void GuideState::OnEnter(Application *app) {
  m_app = app;
  Layout();
}

bool GuideState::Back() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  return false;
}

void GuideState::CyclePage(int dir) {
  m_page = (m_page + dir + 3) % 3;
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  Layout();
}

void GuideState::Layout() {
  using namespace Theme;
  auto screen = m_app->GetFramebufferDimensions();
  float s = Scale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  m_buttons.clear();
  m_buttons.emplace_back(
      "", at(-220, 272), glm::vec2(52, 42) * s, [this] { CyclePage(-1); }, Pink,
      ICON_FA_ARROW_LEFT);
  m_buttons.emplace_back(
      "", at(220, 272), glm::vec2(52, 42) * s, [this] { CyclePage(1); }, Pink,
      ICON_FA_ARROW_RIGHT);
  m_buttons.emplace_back(
      "Back", at(0, -320), glm::vec2(220, 48) * s,
      [this] {
        m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
        m_app->GetStateManager()->PopState();
      },
      Cherry);
}

void GuideState::HandleInput(Application *app) {
  const auto *input = app->GetInputManager();
  const int dir =
      int(input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
          input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
      int(input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
          input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
  if (dir != 0) {
    CyclePage(dir);
    return;
  }
  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
    app->GetStateManager()->PopState();
    return;
  }
  app->HandleMenuNavigation(m_buttons, m_selected);
}

void GuideState::Update(Application *, float dt) {
  UpdateButtons(m_buttons, m_selected, dt);
}

void GuideState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  float s = Scale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  Canvas ui{*renderer, *app->GetTextRenderer(),
            RenderUtils::CreateUIProjection(screen)};
  renderer->BeginFrame(ui.projection);
  ui.Background(screen, true);
  app->RenderWinterBackdrop(screen);

  ui.Label("Field Guide", at(0, 336), 32 * s);
  ui.Label(kPageTitles[m_page], at(0, 272), 18 * s, Pink, "Title", 360 * s);
  ui.Label(std::to_string(m_page + 1) + " / 3   (Left / Right)", at(0, 238),
           12 * s, Muted, "Default");

  ui.Panel(at(0, -18), glm::vec2(556, 480) * s, s);

  struct Row {
    const char *left;
    const char *right;
    glm::vec4 accent;
  };
  std::vector<Row> rows;
  if (m_page == 0) {
    rows = {
        {"Single / Double / Triple", "100 / 300 / 500 pts   (0 / 1 / 2 atk)",
         Paper},
        {"Tetris (4 Lines)", "800 pts   (4 garbage)", Lime},
        {"T-Spin Mini (0 / 1 / 2)", "100 / 200 / 400 pts   (0 / 0 / 1 atk)",
         Pink},
        {"T-Spin (0 / S / D / T)", "400 / 800 / 1200 / 1600   (0 / 2 / 4 / 6)",
         Pink},
        {"Back-to-Back (Quad / T-Spin)", "+50% score   and   +1 garbage", Lime},
        {"Perfect Clear (Empty board)", "+2000 pts   and   +5 garbage", Lime},
        {"Combo Chain", "+25%..+200% pts   and   +1..+4 garbage",
         Tint(Blue, .45f)},
        {"Battle Cancellation", "Your attacks cancel incoming queue first",
         Tint(Blue, .45f)},
    };
  } else if (m_page == 1) {
    rows = {
        {"3-Corner T-Spin Rule", "Rotate T onto 3+ occupied corners", Pink},
        {"Full vs Mini T-Spin", "2 front corners or Fin kick = Full; 1 = Mini",
         Paper},
        {"180 Flip", "One-press 180 rotation with SRS+ wall kicks", Lime},
        {"IRS / IHS", "Buffer Hold or Rotate during line clear flash", Lime},
        {"DAS Charge Retention", "Held Left/Right stays charged across clears",
         Tint(Blue, .45f)},
        {"0 ms ARR & Soft Drop", "Set Repeat 0 ms (instant) & SDF up to 20G",
         Tint(Blue, .45f)},
        {"Master Curve -> 20G", "Accelerates past Lv 10 to 20G at Lv 20+", Pink},
        {"Guideline Lock-Out", "Top-out only on Block-Out or full buffer lock",
         Paper},
    };
  } else {
    rows = {
        {"Custom Solo Setup", "Pick start level (1-20), target lines, or seed",
         Lime},
        {"Past Daily Dates", "Cycle YYYYMMDD dates to retry previous dailies",
         Lime},
        {"Replays & PB Ghost", "Auto-records runs; race your 40L PB live",
         Pink},
        {"Skill Telemetry", "Tracks PPS, LPM, APM, T-Spins, Quads & Finesse",
         Tint(Blue, .45f)},
        {"Safe Restart", "Mid-run Restart asks confirmation (tap R twice)",
         Paper},
        {"Visual Toggles", "Settings -> Bloom / Ghost / Trail / Grid / Tag",
         Paper},
        {"Unbeatable King CPU", "Versus CPU -> cycle past Ace for Boss + theme",
         Cherry},
        {"Online LAN Discovery", "Auto-discovers LAN hosts or connect IPv4:port",
         Tint(Blue, .45f)},
    };
  }

  for (size_t i = 0; i < rows.size(); ++i) {
    const float y = 178.f - 54.f * static_cast<float>(i);
    ui.Label(rows[i].left, at(-252, y), 14 * s, rows[i].accent, "Default",
             210 * s, 0);
    ui.Label(rows[i].right, at(252, y), 12.5f * s, Paper, "Default", 274 * s,
             1);
    if (i + 1 < rows.size()) {
      ui.Rect(at(0, y - 27.f), glm::vec2(504, 1) * s, Alpha(Edge, 0.55f));
    }
  }

  DrawButtons(ui, m_buttons, m_selected);
  app->RenderWinterForeground(ui);
  renderer->EndFrame();
}

void GuideState::GatherWinterObstacles(Seasonal::WinterWorld &world) const {
  if (!m_app) {
    return;
  }
  const glm::vec2 screen = m_app->GetFramebufferDimensions();
  const float s = Scale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  uint32_t id = 1;
  world.RegisterObstacle(
      {at(0, -18), glm::vec2(556, 480) * s, true, true, false, id++});
  for (const auto &b : m_buttons) {
    world.RegisterObstacle({b.center, b.size, true, true, false, id++});
  }
  world.ConfigureSceneDecor(Seasonal::DecorSceneKind::MenuSub, screen, 285.0f * s);
}
