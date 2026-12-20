#include "SettingsState.h"
#include "GameStateManager.h"
#include "Icons.h"
#include "Keys.h"
#include "RenderUtils.h"
#include <array>
#include <cmath>

namespace {
constexpr float MeterWidth = 264;
constexpr std::array<const char *, 3> labels{"Master", "Music", "Sound FX"};
const std::array accents{Theme::Lime, Theme::Pink,
                         Theme::Tint(Theme::Blue, .38f)};
float SettingsScale(glm::vec2 screen) { return Theme::Fit(screen, 506, 702); }
} // namespace

void SettingsState::OnEnter(Application *app) {
  m_app = app;
  auto dims = app->GetFramebufferDimensions();
  RecalculateLayout(dims.x, dims.y);
}

void SettingsState::OnExit() {}

int SettingsState::Volume(int row) const {
  const auto *audio = m_app->GetAudioManager();
  const float values[]{audio->GetMasterVolume(), audio->GetMusicVolume(),
                       audio->GetSfxVolume()};
  return std::lround(values[row] * 10);
}

void SettingsState::SetVolume(int row, int steps) {
  auto *audio = m_app->GetAudioManager();
  const float volume = std::clamp(steps, 0, 10) / 10.f;
  if (row == 0)
    audio->SetMasterVolume(volume);
  if (row == 1)
    audio->SetMusicVolume(volume);
  if (row == 2)
    audio->SetSfxVolume(volume);
  audio->Play(SFX_ID::MenuClick);
}

void SettingsState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  const auto screen = app->GetFramebufferDimensions();
  const auto mouse =
      input->GetMousePositionInFramebuffer(app->GetWindowDimensions(), screen);
  const float s = SettingsScale(screen);
  const bool left =
      input->IsKeyJustPressed(Keys::LEFT) || input->IsKeyJustPressed(Keys::A) ||
      input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
  const bool right =
      input->IsKeyJustPressed(Keys::RIGHT) ||
      input->IsKeyJustPressed(Keys::D) ||
      input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
  if ((left || right) && m_selectedButton < 4) {
    if (m_selectedButton == 3)
      app->SetVSync(right);
    else
      SetVolume(m_selectedButton, Volume(m_selectedButton) + (right ? 1 : -1));
    return;
  }
  if (input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
    for (int row = 0; row < 3; ++row) {
      if (!m_buttons[row].IsHovered(mouse))
        continue;
      m_selectedButton = row;
      const float x = (mouse.x - screen.x * .5f) / s;
      if (std::abs(x) > 145)
        SetVolume(row, Volume(row) + (x > 0 ? 1 : -1));
      else if (mouse.y < m_buttons[row].center.y)
        SetVolume(row, static_cast<int>(std::ceil(5 + x * 10 / MeterWidth)));
      return;
    }
  }
  input->HandleMenuNavigation(m_buttons, m_selectedButton,
                              app->GetWindowDimensions(), screen);
}

void SettingsState::Update(Application *, float deltaTime) {
  UpdateButtons(m_buttons, m_selectedButton, deltaTime);
}

void SettingsState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  const Canvas ui{*renderer, *app->GetTextRenderer(),
                  RenderUtils::CreateUIProjection(screen)};
  float s = SettingsScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  const auto cursor = app->GetInputManager()->GetMousePositionInFramebuffer(
      app->GetWindowDimensions(), screen);
  renderer->BeginFrame(ui.projection);
  ui.Background(screen);
  ui.Icon(ICON_FA_COG, at(-139, 265), 37 * s, Pink);
  ui.Label("Settings", at(32, 265), 35 * s);
  ui.Panel(at(0, 23), glm::vec2(444, 390) * s, s);
  for (int row = 0; row < 4; ++row) {
    const auto &button = m_buttons[row];
    const bool selected = m_selectedButton == row;
    auto pos = [&](float x, float y) {
      return button.center + glm::vec2(x, y) * s;
    };
    const auto accent = row < 3 ? accents[row] : Tint(Cherry, .33f);
    if (selected)
      ui.Panel(button.center, button.size, s, Raised, accent);
    if (row == 3) {
      ui.Label("VSync", pos(-130, 0), 16 * s, Paper, "Heading", 0, 0);
      const bool on = app->IsVSyncEnabled();
      ui.Label(on ? "ON" : "OFF", pos(99, 0), 14 * s, on ? Lime : Muted);
      ui.Panel(pos(164, 0), glm::vec2(56, 30) * s, s, on ? Lime : Edge,
               on ? Lime : Muted);
      ui.Rect(pos(on ? 176 : 152, 0), glm::vec2(18 * s), on ? Ink : Paper);
    } else {
      const int steps = Volume(row);
      ui.Label(labels[row], pos(-130, 15), 16 * s, Paper, "Heading", 0, 0);
      ui.Label(std::to_string(steps * 10) + "%", pos(130, 15), 14 * s, accent,
               "Default", 0, 1);
      ui.Meter(pos(0, -13), glm::vec2(MeterWidth, 11) * s, steps, accent);
      for (int sign : {-1, 1}) {
        auto distance = glm::abs(cursor - pos(sign * 170, 0));
        bool hovered = selected && distance.x <= 25 * s && distance.y <= 25 * s;
        ui.Panel(pos(sign * 170, 0), glm::vec2(44 * s), s,
                 hovered ? accent : Surface, hovered ? Paper : Edge);
        ui.Icon(sign < 0 ? ICON_FA_MINUS : ICON_FA_PLUS, pos(sign * 170, 0),
                17 * s, hovered ? Ink : accent);
      }
    }
  }
  m_buttons.back().Render(ui, m_selectedButton == 4);
  ui.Key(ICON_FA_ARROW_LEFT, at(-124, -301), 25, s, true);
  ui.Key(ICON_FA_ARROW_RIGHT, at(-94, -301), 25, s, true);
  ui.Label("Adjust", at(-39, -301), 11 * s, Muted, "Default");
  ui.Key("ESC", at(46, -301), 44, s);
  ui.Label("Back", at(101, -301), 11 * s, Muted, "Default");
  renderer->EndFrame();
}

void SettingsState::OnResize(int width, int height) {
  RecalculateLayout(width, height);
}

void SettingsState::RecalculateLayout(float width, float height) {
  const glm::vec2 screen(width, height);
  float s = SettingsScale(screen);
  auto at = [&](float y) { return screen * .5f + glm::vec2(0, y * s); };
  m_buttons.clear();
  for (int row = 0; row < 3; ++row) {
    m_buttons.emplace_back(
        labels[row], at(158 - row * 90), glm::vec2(412, 80) * s,
        [this, row] { SetVolume(row, (Volume(row) + 1) % 11); });
  }
  m_buttons.emplace_back("VSync", at(-112), glm::vec2(412, 80) * s,
                         [this] { m_app->SetVSync(!m_app->IsVSyncEnabled()); });
  m_buttons.emplace_back(
      "Back", at(-233), glm::vec2(265, 55) * s,
      [this] { m_app->GetStateManager()->PopState(); }, Theme::Pink,
      ICON_FA_ARROW_LEFT);
}
