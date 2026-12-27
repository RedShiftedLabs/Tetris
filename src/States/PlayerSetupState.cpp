#include "PlayerSetupState.h"
#include "GameStateManager.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "Keys.h"
#include "MainMenuState.h"
#include "OnlineClient.h"
#include "RenderUtils.h"
#include "UI/SettingsWidgets.h"
#include <cctype>

namespace {
float Scale(glm::vec2 screen) { return Theme::Fit(screen, 610, 760); }
} // namespace

void PlayerSetupState::OnEnter(Application *app) {
  m_app = app;
  app->GetAudioManager()->Play(app->MenuMusicTrack(), true, true);
  if (Profile::ValidNickname(app->profile.settings.playerName))
    m_name = app->profile.settings.playerName;
  Show(Step::Name);
}

void PlayerSetupState::OnExit() {
  *m_alive = false;
  SDL_StopTextInput(m_app->GetWindow());
}

void PlayerSetupState::Show(Step step) {
  m_step = step;
  m_selectAll = false;
  m_selected = 0;
  m_notice.clear();
  if (step == Step::Providers)
    m_app->Online()->Auth().RefreshProviders();
  if (step == Step::Providers)
    SDL_StopTextInput(m_app->GetWindow());
  else
    SDL_StartTextInput(m_app->GetWindow());
  Layout();
}

void PlayerSetupState::Home() {
  m_app->GetStateManager()->ChangeState(std::make_unique<MainMenuState>());
}

bool PlayerSetupState::Back() {
  if (m_busy) {
    if (m_step == Step::Providers)
      m_app->Online()->Auth().CancelPendingAuth();
    return true;
  }
  if (m_step == Step::Name)
    return false;
  if (m_step == Step::Friends)
    Home();
  else
    Show(Step::Name);
  return true;
}

void PlayerSetupState::Choose(bool online) {
  if (!Profile::ValidNickname(m_name)) {
    m_notice = HighScoreManager::SanitizeTag(m_name) == "YOU" && !m_name.empty()
                   ? "Pick a nickname other than YOU."
                   : "Include at least one letter or number.";
    return;
  }
  m_name = HighScoreManager::SanitizeTag(m_name);
  if (online && !m_app->Online()->IsAuthenticated())
    Show(Step::Providers);
  else
    Finish();
}

void PlayerSetupState::SignIn(Online::OAuthProvider provider) {
  auto &auth = m_app->Online()->Auth();
  if (!auth.ProviderAvailable(provider)) {
    m_notice = "Unavailable right now. Try another sign-in method.";
    return;
  }
  m_busy = true;
  m_notice = "Finish in your browser. Press Esc to cancel.";
  auth.StartOAuth(provider, [this, alive = m_alive](
                                bool ok,
                                std::optional<Online::AuthSession> session,
                                Online::OnlineNotice notice) {
    if (!*alive)
      return;
    m_busy = false;
    if (ok && session) {
      Finish();
    } else {
      m_notice = notice.errorCode == "provider_not_configured"
                     ? "This sign-in is unavailable. Try another method."
                     : "Sign-in didn't finish. Try again or go back.";
    }
  });
}

void PlayerSetupState::Finish() {
  if (!m_app->profile.CompleteSetup(m_name)) {
    Show(Step::Name);
    m_notice = "Couldn't save your profile. Check your disk and retry.";
    return;
  }
  auto *online = m_app->Online();
  if (online && online->IsConfigured() && online->IsAuthenticated()) {
    online->Sync().NotifySettingsSaved(m_app->profile.settings, true);
    Show(Step::Friends);
  } else {
    Home();
  }
}

void PlayerSetupState::SendRequest() {
  const auto user = m_app->Online()->CurrentUser();
  if (!user || m_friend.size() < 2 || m_friend == user->handle) {
    m_notice = !user ? "Offline. Add friends later from Home."
                     : "Enter another player's friend ID.";
    return;
  }
  m_busy = true;
  m_notice = "Sending request...";
  m_app->Online()->Friends().SendRequest(
      m_friend, [this, alive = m_alive](bool ok, std::string status,
                                        Online::OnlineNotice) {
        if (!*alive)
          return;
        m_busy = false;
        if (ok) {
          m_friend.clear();
          m_notice =
              status == "accepted" ? "You're friends!" : "Friend request sent!";
          m_selected = 1;
        } else {
          m_notice = "Couldn't send. Check the ID and your connection.";
        }
      });
}

void PlayerSetupState::Layout() {
  using namespace Theme;
  const auto screen = m_app->GetFramebufferDimensions();
  const float s = Scale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  m_buttons.clear();
  auto action = [&](const char *text, float y, auto fn, glm::vec4 accent,
                    const char *icon) {
    m_buttons.emplace_back(text, at(0, y), glm::vec2(404, 51) * s, fn, accent,
                           icon);
  };
  auto *online = m_app->Online();
  if (m_step == Step::Name) {
    m_existingAccount =
        online && online->IsConfigured() && online->IsAuthenticated();
    if (m_existingAccount) {
      action(
          "Save & continue", -85, [this] { Choose(true); }, Lime,
          ICON_FA_CHECK);
    } else {
      const bool enabled = online && online->IsConfigured();
      if (enabled)
        action(
            "Sign in or create", -65, [this] { Choose(true); }, Lime,
            ICON_FA_WIFI);
      action(
          "Play offline", enabled ? -168.f : -85.f, [this] { Choose(false); },
          enabled ? Blue : Lime, ICON_FA_GAMEPAD);
    }
    m_buttons.emplace_back(
        "", at(176, 48), glm::vec2(52, 52) * s,
        [this] {
          constexpr const char *names[] = {"NOVA",  "PIXEL", "ORBIT",
                                           "COMET", "ECHO",  "COSMO"};
          m_selectAll = false;
          m_name = std::string(names[SDL_rand(6)]) +
                   std::to_string(10 + SDL_rand(90));
          m_notice.clear();
          m_selected = 0;
        },
        Pink, ICON_FA_REDO);
  } else if (m_step == Step::Providers) {
    using Online::OAuthProvider;
    for (auto provider : {OAuthProvider::Google, OAuthProvider::GitHub,
                          OAuthProvider::Discord}) {
      action(
          Online::ProviderDisplayName(provider).data(),
          44.f - 66.f * float(m_buttons.size()),
          [this, provider] { SignIn(provider); }, Blue, ICON_FA_LOCK);
    }
    action(
        "Back", -168, [this] { Show(Step::Name); }, Pink, ICON_FA_ARROW_LEFT);
  } else {
    action("Send request", -90, [this] { SendRequest(); }, Pink, ICON_FA_PLUS);
    action("Go to home", -166, [this] { Home(); }, Lime, ICON_FA_HOME);
    m_buttons.emplace_back(
        "Copy ID", at(150, 78), glm::vec2(104, 34) * s,
        [this] {
          const auto user = m_app->Online()->CurrentUser();
          m_notice = user && SDL_SetClipboardText(("@" + user->handle).c_str())
                         ? "Friend ID copied!"
                         : "Couldn't copy your ID.";
        },
        Blue);
  }
  m_selected = std::min(m_selected, static_cast<int>(m_buttons.size()) - 1);
}

void PlayerSetupState::TextInput(const char *text) {
  if (m_busy || m_step == Step::Providers || !text)
    return;
  m_notice.clear();
  m_selected = 0;
  if (m_step == Step::Name) {
    if (m_selectAll)
      m_name.clear();
    HighScoreManager::AppendTagInput(m_name, text);
  } else {
    std::string draft = m_selectAll ? "" : m_friend;
    if (*text == '@' && draft.empty())
      ++text;
    for (; *text; ++text) {
      const auto ch = static_cast<unsigned char>(*text);
      if (draft.size() >= 32 || !(std::isalnum(ch) || ch == '_' || ch == '-')) {
        m_notice = "Use the exact friend ID, like @player_12345abcde.";
        return;
      }
      draft.push_back(static_cast<char>(std::tolower(ch)));
    }
    m_friend = std::move(draft);
  }
  m_selectAll = false;
}

void PlayerSetupState::HandleInput(Application *app) {
  if (m_busy) {
    if (app->GetInputManager()->IsGamepadButtonJustPressed(
            SDL_GAMEPAD_BUTTON_EAST))
      Back();
    return;
  }
  auto *input = app->GetInputManager();
  auto key = [&](SDL_Scancode code) { return input->IsKeyJustPressed(code); };
  auto pad = [&](SDL_GamepadButton b) {
    return input->IsGamepadButtonJustPressed(b);
  };
  if (pad(SDL_GAMEPAD_BUTTON_EAST)) {
    if (!Back())
      app->ToggleExitPrompt();
    return;
  }
  if (m_step == Step::Name || m_step == Step::Friends) {
    auto &draft = m_step == Step::Name ? m_name : m_friend;
    const bool command =
        (SDL_GetModState() & (SDL_KMOD_GUI | SDL_KMOD_CTRL)) != 0;
    if (command && key(SDL_SCANCODE_A))
      m_selectAll = !draft.empty();
    if (command && key(SDL_SCANCODE_V)) {
      auto *clipboard = SDL_GetClipboardText();
      TextInput(clipboard);
      SDL_free(clipboard);
    }
    if (key(SDL_SCANCODE_BACKSPACE) && !draft.empty()) {
      if (command || m_selectAll)
        draft.clear();
      else
        draft.pop_back();
      m_selectAll = false;
      m_notice.clear();
    }
  }
  const int count = static_cast<int>(m_buttons.size());
  if (key(SDL_SCANCODE_UP) || pad(SDL_GAMEPAD_BUTTON_DPAD_UP))
    m_selected = (m_selected + count - 1) % count;
  if (key(SDL_SCANCODE_DOWN) || key(SDL_SCANCODE_TAB) ||
      pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN))
    m_selected = (m_selected + 1) % count;
  bool activate = key(SDL_SCANCODE_RETURN) || key(SDL_SCANCODE_KP_ENTER) ||
                  pad(SDL_GAMEPAD_BUTTON_SOUTH);
  const bool click = input->IsMouseButtonJustPressed(MouseButtons::LEFT);
  if (input->MouseMoved() || click) {
    const auto mouse = input->GetMousePositionInFramebuffer(
        app->GetWindowDimensions(), app->GetFramebufferDimensions());
    for (int i = 0; i < count; ++i) {
      if (m_buttons[i].IsHovered(mouse)) {
        m_selected = i;
        activate |= click;
        break;
      }
    }
  }
  if (activate) {
    auto fn = m_buttons[m_selected].onClick;
    app->GetAudioManager()->Play(SFX_ID::MenuSelect);
    fn();
  }
}

void PlayerSetupState::Update(Application *, float dt) {
  if (m_step == Step::Name && m_app->Online() &&
      m_app->Online()->IsConfigured() &&
      m_existingAccount != m_app->Online()->IsAuthenticated())
    Layout();
  if (m_step == Step::Providers) {
    for (int i = 0; i < 3; ++i) {
      const auto provider = static_cast<Online::OAuthProvider>(i);
      const bool ready = m_app->Online()->Auth().ProviderAvailable(provider);
      m_buttons[i].text = std::string(Online::ProviderDisplayName(provider)) +
                          (ready ? "" : "  /  Unavailable");
      m_buttons[i].accent = ready ? Theme::Blue : Theme::Muted;
    }
  }
  UpdateButtons(m_buttons, m_selected, dt);
}

void PlayerSetupState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  const auto screen = app->GetFramebufferDimensions();
  const float s = Scale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  const Canvas ui{*renderer, *app->GetTextRenderer(),
                  RenderUtils::CreateUIProjection(screen)};
  renderer->BeginFrame(ui.projection);
  ui.Background(screen, true);
  app->RenderWinterBackdrop(screen);
  ui.Logo(at(0, 278), 326 * s);
  ui.Panel(at(0, -35), glm::vec2(482, 470) * s, s, Alpha(Surface, .96f),
           glm::mix(Edge, Blue, .45f));
  auto info = [&](const std::string &text, float y, glm::vec4 color = Muted) {
    ui.Label(text, at(0, y), 12 * s, color, "Default", 410 * s);
  };
  auto field = [&](float x, float y, float w, const std::string &text,
                   const char *hint, const char *icon) {
    ui.Panel(at(x, y), glm::vec2(w, 52) * s, s, Ink, Tint(Blue, .4f));
    ui.Icon(icon, at(x - w / 2 + 26, y), 17 * s, Tint(Blue, .6f));
    const auto start = at(x - w / 2 + 49, y);
    const float limit = (w - 69) * s;
    const float fontScale =
        16 * s / std::max(1.f, ui.fonts.MeasureText("Default", "H", 1.f).y);
    const float width =
        text.empty()
            ? 0.f
            : std::min(limit,
                       ui.fonts.MeasureText("Default", text, fontScale).x);
    if (m_selectAll && width > 0)
      ui.Rect(start + glm::vec2(width / 2, 0), {width, 24 * s},
              Alpha(Blue, .8f));
    else if (!m_busy && (ReducedMotion || SDL_GetTicks() % 1000 < 600))
      ui.Rect(start + glm::vec2(text.empty() ? -3 * s : width + 3 * s, 0),
              {1.5f * s, 19 * s}, Lime);
    ui.Label(text.empty() ? hint : text, start, 16 * s,
             text.empty() ? Muted : Paper, "Default", limit, 0);
  };
  const auto sky = Tint(Blue, .65f);
  if (m_step == Step::Name) {
    ui.Label("Pick a nickname", at(0, 150), 26 * s, Paper, "Title", 414 * s);
    info("This name appears on new scores and replays.", 110);
    field(-33, 48, 338, m_name, "Type a nickname", ICON_FA_USER);
    ui.Label(std::to_string(m_name.size()) + " / 20 characters", at(-201, -1),
             10 * s, Muted, "Default", 235 * s, 0);
    ui.Label("Shuffle", at(176, -1), 10 * s, Pink, "Default", 58 * s);
    if (app->Online() && app->Online()->IsConfigured() &&
        !app->Online()->IsAuthenticated()) {
      info("Cloud saves, friends and online leaderboards", -113, sky);
      info("Save on this device. Go online later in Account.", -216);
    } else if (app->Online() && app->Online()->IsConfigured()) {
      const auto user = app->Online()->CurrentUser();
      if (user)
        info("Your friend ID stays @" + user->handle, -142, sky);
    } else {
      info("Offline play. Saves stay on this device.", -142);
    }
  } else if (m_step == Step::Providers) {
    ui.Label("Cloud profile", at(0, 161), 23 * s, Paper, "Title", 406 * s);
    info("Sync saves and settings. Online scores are public.", 118);
  } else {
    ui.Label("Add friends", at(0, 152), 26 * s, Paper, "Title", 405 * s);
    const auto user = app->Online()->CurrentUser();
    ui.Label("YOUR FRIEND ID", at(-200, 99), 10 * s, sky, "Default", 265 * s,
             0);
    ui.Label(user ? "@" + user->handle : "Offline", at(-200, 72), 15 * s, Paper,
             "Default", 278 * s, 0);
    field(0, 5, 404, m_friend.empty() ? "" : "@" + m_friend,
          "Enter a friend ID", ICON_FA_HEART);
    info("You can add more friends from Home.", -217);
  }
  DrawButtons(ui, m_buttons, m_selected);
  if (!m_notice.empty())
    info(m_notice, -247, HolidayGold);
  if (m_step == Step::Name)
    info("Change your nickname anytime in Settings.", -312);
  renderer->EndFrame();
}
