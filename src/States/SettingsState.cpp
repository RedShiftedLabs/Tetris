#include "SettingsState.h"
#include "GameStateManager.h"
#include "HighScoreManager.h"
#include "RenderUtils.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace {
constexpr std::array labels{"Player tag",      "Master",       "Music",
                            "Sound FX",        "VSync",        "Fullscreen",
                            "Reduce motion",   "Bloom glow",   "Ghost piece",
                            "Drop trail",      "Grid lines",   "Block colors",
                            "Move delay",      "Repeat interval", "Soft drop"};
constexpr std::array bloomModes{"Full", "Subtle", "Off"};
constexpr std::array palettes{"Classic", "Ice", "Colorblind"};
constexpr int kSettingRows = 15;
float Scale(glm::vec2 screen) { return Theme::Fit(screen, 564, 860); }
} // namespace

void SettingsState::OnEnter(Application *app) {
  m_app = app;
  Layout();
}
void SettingsState::OnExit() {
  if (m_editingTag) {
    m_app->profile.settings.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_app->profile.Save();
}
void SettingsState::OnResize(int, int) { Layout(); }
bool SettingsState::Back() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  if (m_editingTag) {
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
    return true;
  }
  if (m_capture) {
    m_capture = false;
    return true;
  }
  if (m_player < 0)
    return false;
  m_selected = kSettingRows + m_player;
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
  if (m_player < 0) {
    for (int i = 0; i < kSettingRows; i++) {
      m_buttons.emplace_back("", at(0, 276 - i * 35), glm::vec2(464, 32) * s,
                             [this, i] { Adjust(i, 1); });
    }
    for (int i = 0; i < 2; i++)
      m_buttons.emplace_back(
          "P" + std::to_string(i + 1) + " controls", at(i ? 124 : -124, -284),
          glm::vec2(232, 48) * s,
          [this, i] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
            m_player = i;
            m_selected = 0;
            Layout();
          },
          i ? Blue : Pink);
  } else {
    for (int i = 0; i < int(ActionCount); i++) {
      m_buttons.emplace_back("", at(0, 232 - i * 47), glm::vec2(464, 42) * s,
                             [this] {
                               m_capture = true;
                               m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                             });
    }
    m_buttons.emplace_back(
        "Reset both layouts", at(0, -284), glm::vec2(335, 48) * s,
        [this] {
          m_app->profile.settings.players = Settings{}.players;
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
        },
        Pink);
  }
  m_buttons.emplace_back("Back", at(0, -352), glm::vec2(220, 48) * s, [this] {
    if (!Back())
      m_app->GetStateManager()->PopState();
  });
}

void SettingsState::TextInput(const char *text) {
  if (!m_editingTag) {
    return;
  }
  for (; *text && m_tagDraft.size() < 8; ++text) {
    const unsigned char ch = static_cast<unsigned char>(*text);
    if (std::isalnum(ch) || ch == '_' || ch == '-') {
      m_tagDraft.push_back(static_cast<char>(std::toupper(ch)));
    }
  }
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
  if (row == 0) {
    if (m_editingTag) {
      s.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
      m_editingTag = false;
      SDL_StopTextInput(m_app->GetWindow());
      m_app->profile.Save();
      m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
    } else {
      m_editingTag = true;
      m_tagDraft = s.playerName;
      SDL_StartTextInput(m_app->GetWindow());
      m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
    }
    return;
  }
  if (row >= 1 && row <= 3) {
    int *volumes[]{&s.master, &s.music, &s.effects};
    auto &volume = *volumes[row - 1];
    if (click) {
      auto screen = m_app->GetFramebufferDimensions();
      auto mouse = m_app->GetInputManager()->GetMousePositionInFramebuffer(
          m_app->GetWindowDimensions(), screen);
      float x = (mouse.x - screen.x * .5f) / Scale(screen);
      volume = std::clamp(int(std::round((x + 47) / 19)), 0, 10);
    } else
      volume = next(volume, 0, 10, 1);
  }
  if (row == 4)
    s.vsync = !s.vsync;
  if (row == 5)
    s.fullscreen = !s.fullscreen;
  if (row == 6)
    s.reducedMotion = !s.reducedMotion;
  if (row == 7)
    s.bloom = (s.bloom + direction + 3) % 3;
  if (row == 8)
    s.showGhost = !s.showGhost;
  if (row == 9)
    s.showDropTrail = !s.showDropTrail;
  if (row == 10)
    s.showGrid = !s.showGrid;
  if (row == 11)
    s.palette = (s.palette + direction + 3) % 3;
  if (row == 12)
    s.delay = next(s.delay, 0, 400, 10);
  if (row == 13)
    s.rate = next(s.rate, 0, 150, 5);
  if (row == 14) {
    auto it = std::find(SdfValues.begin(), SdfValues.end(), s.sdf);
    const int curIdx =
        it == SdfValues.end() ? 3 : static_cast<int>(it - SdfValues.begin());
    const int count = static_cast<int>(SdfValues.size());
    int nextIdx = curIdx + direction;
    if (click ||
        m_app->GetInputManager()->IsKeyJustPressed(SDL_SCANCODE_RETURN) ||
        m_app->GetInputManager()->IsKeyJustPressed(SDL_SCANCODE_SPACE) ||
        m_app->GetInputManager()->IsGamepadButtonJustPressed(
            SDL_GAMEPAD_BUTTON_SOUTH)) {
      nextIdx = (nextIdx + count) % count;
    } else {
      nextIdx = std::clamp(nextIdx, 0, count - 1);
    }
    s.sdf = SdfValues[nextIdx];
  }
  m_app->ApplySettings();
  m_app->GetAudioManager()->Play((row == 1 || row == 3) ? SFX_ID::MenuSelect
                                                        : SFX_ID::MenuClick);
}

void SettingsState::HandleInput(Application *app) {
  const auto *input = app->GetInputManager();
  if (m_editingTag) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) && !m_tagDraft.empty()) {
      m_tagDraft.pop_back();
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_V) &&
        (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
      if (auto *clipboard = SDL_GetClipboardText()) {
        TextInput(clipboard);
        SDL_free(clipboard);
      }
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_RETURN) ||
        input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_SOUTH)) {
      app->profile.settings.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
      m_editingTag = false;
      SDL_StopTextInput(m_app->GetWindow());
      app->profile.Save();
      app->GetAudioManager()->Play(SFX_ID::MenuSelect);
      return;
    }
    if (!input->IsMouseButtonJustPressed(SDL_BUTTON_LEFT)) {
      return;
    }
    app->profile.settings.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
    app->profile.Save();
    const glm::vec2 mouse = input->GetMousePositionInFramebuffer(
        app->GetWindowDimensions(), app->GetFramebufferDimensions());
    if (!m_buttons.empty() && m_buttons[0].IsHovered(mouse)) {
      app->GetAudioManager()->Play(SFX_ID::MenuSelect);
      return;
    }
  }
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
  if (m_player < 0 && m_selected > 0 && m_selected < kSettingRows) {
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
           at(0, 368), 34 * s);
  ui.Label(m_editingTag   ? "Type initials (A-Z / 0-9)   /   Enter saves"
           : m_capture    ? "Press a key or pad button   /   Esc cancels"
           : m_player < 0 ? "Left / right to adjust    F11 fullscreen"
                          : "Select an action to change its key or pad button",
           at(0, 324), 12 * s, Muted, "Default", 470 * s);
  ui.Panel(at(0, 29), glm::vec2(492, 552) * s, s);
  const auto &cfg = app->profile.settings;
  const int rowCount = m_player < 0 ? kSettingRows : int(ActionCount);
  for (int i = 0; i < rowCount; i++) {
    auto &b = m_buttons[i];
    auto pos = [&](float x) { return b.center + glm::vec2(x * s, 0); };
    bool selected = m_selected == i;
    auto accent = i % 3 == 0 ? Lime : i % 3 == 1 ? Pink : Tint(Blue, .5f);
    if (selected)
      ui.Panel(b.center, b.size, s, Raised, accent);
    ui.Label(m_player < 0 ? labels[i] : ActionNames[i], pos(-213), 13.5f * s,
             Paper, "Default", (m_player < 0 ? 164 : 150) * s, 0);
    if (m_player >= 0) {
      auto &p = cfg.players[m_player];
      if (selected && m_capture) {
        ui.Label("Listening...", pos(95), 13 * s, accent);
        continue;
      }
      ui.Key(SDL_GetScancodeName(SDL_Scancode(p.keys[i])), pos(4), 104, s);
      const std::string button =
          app->GetInputManager()->GamepadButtonName(p.pad[i], m_player, false);
      ui.Label(button, pos(212), 13.5f * s, accent, "Default", 140 * s, 1);
    } else if (i == 0) {
      const std::string tagVal =
          m_editingTag ? (m_tagDraft.empty() ? "_" : m_tagDraft + "_")
                       : cfg.playerName;
      ui.Label(tagVal, pos(212), 14.5f * s, m_editingTag ? Lime : accent,
               "Title", 160 * s, 1);
    } else if (i >= 1 && i <= 3) {
      int volume = i == 1 ? cfg.master : i == 2 ? cfg.music : cfg.effects;
      ui.Meter(pos(48), glm::vec2(190, 12) * s, volume, accent);
      ui.Label(std::to_string(10 * volume) + "%", pos(215), 12.5f * s, Paper,
               "Default", 57 * s, 1);
    } else {
      std::string value;
      if (i >= 4 && i <= 10 && i != 7)
        value = (i == 4   ? cfg.vsync
                 : i == 5 ? cfg.fullscreen
                 : i == 6 ? cfg.reducedMotion
                 : i == 8 ? cfg.showGhost
                 : i == 9 ? cfg.showDropTrail
                          : cfg.showGrid)
                    ? "On"
                    : "Off";
      if (i == 7) {
        value = bloomModes[std::clamp(cfg.bloom, 0, 2)];
      }
      if (i == 11) {
        value = palettes[cfg.palette];
        for (int k = 0; k < 7; k++)
          ui.Rect(pos(-29 + k * 14), glm::vec2(11, 15) * s,
                  TetrisCell::PieceColor(Color(k)));
      }
      if (i == 12 || i == 13) {
        const int ms = (i == 12 ? cfg.delay : cfg.rate);
        value = (ms == 0 && i == 13) ? "0 ms (Instant)" : (std::to_string(ms) + " ms");
      }
      if (i == 14) {
        value = cfg.sdf <= 0 ? "Instant (20G)" : (std::to_string(cfg.sdf) + "x");
      }
      ui.Label(value, pos(212), 13.5f * s, accent, "Default", 160 * s, 1);
    }
  }
  for (size_t i = size_t(rowCount); i < m_buttons.size(); i++)
    m_buttons[i].Render(ui, int(i) == m_selected);
  renderer->EndFrame();
}
