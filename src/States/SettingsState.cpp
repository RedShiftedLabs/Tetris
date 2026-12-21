#include "SettingsState.h"
#include "GameStateManager.h"
#include "RenderUtils.h"
#include <cmath>

namespace {
constexpr std::array labels{"Master",       "Music",      "Sound FX",
                            "VSync",        "Fullscreen", "Reduce motion",
                            "Block colors", "Move delay", "Repeat interval"};
constexpr std::array palettes{"Classic", "Ice", "Colorblind"};
float Scale(glm::vec2 screen) { return Theme::Fit(screen, 564, 780); }
} // namespace
void SettingsState::OnEnter(Application *app) {
  m_app = app;
  Layout();
}
void SettingsState::OnExit() { m_app->profile.Save(); }
void SettingsState::OnResize(int, int) { Layout(); }
bool SettingsState::Back() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  if (m_capture) {
    m_capture = false;
    return true;
  }
  if (m_player < 0)
    return false;
  m_selected = 9 + m_player;
  m_player = -1;
  Layout();
  return true;
}
void SettingsState::Layout() {
  using namespace Theme;
  auto screen = m_app->GetFramebufferDimensions();
  float s = Scale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  m_buttons.clear();
  for (int i = 0; i < 9; i++) {
    m_buttons.emplace_back("", at(0, 219 - i * 49), glm::vec2(464, 44) * s,
                           [this, i] {
                             if (m_player >= 0) {
                               m_capture = true;
                               m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                             } else
                               Adjust(i, 1);
                           });
  }
  if (m_player < 0) {
    for (int i = 0; i < 2; i++)
      m_buttons.emplace_back(
          "P" + std::to_string(i + 1) + " controls", at(i ? 124 : -124, -248),
          glm::vec2(232, 50) * s,
          [this, i] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            m_player = i;
            m_selected = 0;
            Layout();
          },
          i ? Blue : Pink);
  } else {
    m_buttons.emplace_back(
        "Reset both layouts", at(0, -248), glm::vec2(335, 50) * s,
        [this] {
          m_app->profile.settings.players = Settings{}.players;
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
        }, Pink);
  }
  m_buttons.emplace_back("Back", at(0, -318), glm::vec2(220, 48) * s, [this] {
    if (!Back())
      m_app->GetStateManager()->PopState();
  });
}

void SettingsState::Adjust(int row, int direction) {
  auto &s = m_app->profile.settings;
  bool click =
      m_app->GetInputManager()->IsMouseButtonJustPressed(SDL_BUTTON_LEFT);
  auto next = [&](int n, int low, int high, int step) {
    int value = n + direction * step;
    if (click ||
        m_app->GetInputManager()->IsKeyJustPressed(SDL_SCANCODE_RETURN) ||
        m_app->GetInputManager()->IsKeyJustPressed(SDL_SCANCODE_SPACE) ||
        m_app->GetInputManager()->IsGamepadButtonJustPressed(
            SDL_GAMEPAD_BUTTON_SOUTH)) {
      if (value > high)
        return low;
    }
    return std::clamp(value, low, high);
  };
  if (row < 3) {
    int *volumes[]{&s.master, &s.music, &s.effects};
    auto &volume = *volumes[row];
    if (click) {
      auto screen = m_app->GetFramebufferDimensions();
      auto mouse = m_app->GetInputManager()->GetMousePositionInFramebuffer(
          m_app->GetWindowDimensions(), screen);
      float x = (mouse.x - screen.x * .5f) / Scale(screen);
      volume = std::clamp(int(std::round((x + 47) / 19)), 0, 10);
    } else
      volume = next(volume, 0, 10, 1);
  }
  if (row == 3)
    s.vsync = !s.vsync;
  if (row == 4)
    s.fullscreen = !s.fullscreen;
  if (row == 5)
    s.reducedMotion = !s.reducedMotion;
  if (row == 6)
    s.palette = (s.palette + direction + 3) % 3;
  if (row == 7)
    s.delay = next(s.delay, 0, 400, 10);
  if (row == 8)
    s.rate = next(s.rate, 10, 150, 5);
  m_app->ApplySettings();
  m_app->GetAudioManager()->Play(row == 0 || row == 2 ? SFX_ID::MenuSelect
                                                      : SFX_ID::MenuClick);
}

void SettingsState::HandleInput(Application *app) {
  const auto *input = app->GetInputManager();
  if (m_capture) {
    int key = input->LastKey(), pad = input->LastButton(m_player);
    if (key == SDL_SCANCODE_F11)
      return;
    if (key > 0 || pad >= 0) {
      app->profile.settings.Bind(m_player, m_selected, pad >= 0 ? pad : key,
                                 pad >= 0);
      app->GetAudioManager()->Play(SFX_ID::MenuSelect);
      m_capture = false;
    }
    return;
  }
  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    if (!Back())
      app->GetStateManager()->PopState();
    return;
  }
  if (m_player < 0 && m_selected < 9) {
    bool left = input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
                input->IsKeyJustPressed(SDL_SCANCODE_A) ||
                input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    bool right =
        input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
        input->IsKeyJustPressed(SDL_SCANCODE_D) ||
        input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    if (left || right) {
      Adjust(m_selected, right ? 1 : -1);
      return;
    }
  }
  app->HandleMenuNavigation(m_buttons, m_selected);
}
void SettingsState::Update(Application *, float dt) {
  UpdateButtons(m_buttons, m_selected, dt);
}
void SettingsState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  float s = Scale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  Canvas ui{*renderer, *app->GetTextRenderer(),
            RenderUtils::CreateUIProjection(screen)};
  renderer->BeginFrame(ui.projection);
  ui.Background(screen);
  ui.Label(m_player < 0 ? "Settings"
                        : ("P" + std::to_string(m_player + 1) + " controls"),
           at(0, 328), 34 * s);
  ui.Label(m_capture      ? "Press a key or pad button   /   Esc cancels"
           : m_player < 0 ? "Left / right to adjust    F11 fullscreen"
                          : "Select an action to change its key or pad button",
           at(0, 279), 12 * s, Muted, "Default", 470 * s);
  ui.Panel(at(0, 23), glm::vec2(492, 462) * s, s);
  const auto &cfg = app->profile.settings;
  for (int i = 0; i < 9; i++) {
    auto &b = m_buttons[i];
    auto pos = [&](float x) { return b.center + glm::vec2(x * s, 0); };
    bool selected = m_selected == i;
    auto accent = i % 3 == 0 ? Lime : i % 3 == 1 ? Pink : Tint(Blue, .5f);
    if (selected)
      ui.Panel(b.center, b.size, s, Raised, accent);
    ui.Label(m_player < 0 ? labels[i] : ActionNames[i], pos(-213), 15 * s,
             Paper, "Default", 158 * s, 0);
    if (m_player >= 0) {
      auto &p = cfg.players[m_player];
      if (selected && m_capture) {
        ui.Label("Listening...", pos(95), 13 * s, accent);
        continue;
      }
      ui.Key(SDL_GetScancodeName(SDL_Scancode(p.keys[i])), pos(5), 112, s);
      constexpr std::array names{
          "South",       "East",          "West",           "North",
          "Back",        "Guide",         "Start",          "Left stick",
          "Right stick", "Left shoulder", "Right shoulder", "D-pad up",
          "D-pad down",  "D-pad left",    "D-pad right"};
      const char *button =
          size_t(p.pad[i]) < names.size()
              ? names[p.pad[i]]
              : SDL_GetGamepadStringForButton(SDL_GamepadButton(p.pad[i]));
      ui.Label(button ? button : "-", pos(212), 14 * s, accent, "Default",
               140 * s, 1);
    } else if (i < 3) {
      int volume = i == 0 ? cfg.master : i == 1 ? cfg.music : cfg.effects;
      ui.Meter(pos(48), glm::vec2(190, 13) * s, volume, accent);
      ui.Label(std::to_string(10 * volume) + "%", pos(215), 13 * s, Paper,
               "Default", 57 * s, 1);
    } else {
      std::string value;
      if (i < 6)
        value = (i == 3   ? cfg.vsync
                 : i == 4 ? cfg.fullscreen
                          : cfg.reducedMotion)
                    ? "On"
                    : "Off";
      if (i == 6) {
        value = palettes[cfg.palette];
        for (int k = 0; k < 7; k++)
          ui.Rect(pos(-29 + k * 14), glm::vec2(11, 16) * s,
                  TetrisCell::PieceColor(Color(k)));
      }
      if (i >= 7)
        value = std::to_string(i == 7 ? cfg.delay : cfg.rate) + " ms";
      ui.Label(value, pos(212), 15 * s, accent, "Default", 143 * s, 1);
    }
  }
  for (size_t i = 9; i < m_buttons.size(); i++)
    m_buttons[i].Render(ui, int(i) == m_selected);
  renderer->EndFrame();
}
