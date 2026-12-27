#include "SettingsState.h"
#include "UI/Avatar.h"
#include "Application.h"
#include "GameStateManager.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "InputManager.h"
#include "Keys.h"
#include "OnlineClient.h"
#include "Paths.h"
#include "RenderUtils.h"
#include "Seasonal/SeasonalClock.h"
#include "Seasonal/WinterWorld.h"
#include "TetrisCell.h"
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_misc.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>

using SettingsUI::Category;
using SettingsUI::ItemKind;

namespace {
constexpr std::array kCategoryNames{
    "Gameplay", "Appearance", "Winter",  "Audio",
    "Controls", "Performance", "Profile", "Account", "Saves & Reset"};
constexpr std::array kCategoryIcons{
    ICON_FA_GAMEPAD, ICON_FA_EYE,   ICON_FA_STAR, ICON_FA_VOLUME_UP,
    ICON_FA_COG,     ICON_FA_CLOCK, ICON_FA_USER, ICON_FA_LOCK, ICON_FA_SAVE};

constexpr std::array kBloomModes{"Full", "Subtle", "Off"};
constexpr std::array kPalettes{"Classic", "Ice", "Colorblind"};
constexpr std::array kAppearances{"Dark Cosmic", "Frost Light", "System"};
constexpr std::array kBoardStyles{"Auto", "Dark Obsidian", "Frost Slate"};
constexpr std::array kSeasonalModes{"Automatic (Dec 5 - Jan 10)", "Always On",
                                    "Off"};
constexpr std::array kSnowIntensities{"Low", "Medium", "High", "Blizzard"};
constexpr std::array kMusicModes{"Original", "Seasonal", "Hybrid"};
constexpr std::array kFpsCaps{"Auto (Display Hz)", "30 FPS",  "60 FPS",
                              "90 FPS",            "120 FPS", "144 FPS",
                              "165 FPS",           "240 FPS", "Unlimited"};

int CycleEnum(int cur, int count, int dir) {
  return (cur + count + dir) % count;
}

template <size_t N>
int StepListValue(int current, const std::array<int, N> &values, int dir) {
  auto it = std::find(values.begin(), values.end(), current);
  int idx = (it == values.end()) ? 0 : static_cast<int>(it - values.begin());
  idx = (idx + dir + static_cast<int>(N)) % static_cast<int>(N);
  return values[static_cast<size_t>(idx)];
}

std::string FormatSyncTimestamp(int64_t unixMs) {
  if (unixMs <= 0) {
    return "Never";
  }
  const int64_t ageSec =
      std::max<int64_t>(0, (Online::CurrentUnixMs() - unixMs) / 1000);
  if (ageSec < 15) {
    return "just now";
  }
  if (ageSec < 60) {
    return std::to_string(ageSec) + "s ago";
  }
  if (ageSec < 3600) {
    return std::to_string(ageSec / 60) + "m ago";
  }
  if (ageSec < 86400) {
    return std::to_string(ageSec / 3600) + "h ago";
  }
  const std::time_t secs = static_cast<std::time_t>(unixMs / 1000);
  std::tm tm{};
#ifdef _WIN32
  const bool valid = localtime_s(&tm, &secs) == 0;
#else
  const bool valid = localtime_r(&secs, &tm) != nullptr;
#endif
  char buf[32]{};
  if (valid && std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm)) {
    return buf;
  }
  return std::to_string(ageSec / 86400) + "d ago";
}

std::string
FormatLinkedProviders(const std::vector<Online::OAuthProvider> &providers) {
  std::string out;
  for (const auto p : providers) {
    if (!out.empty()) {
      out += ", ";
    }
    out += Online::ProviderDisplayName(p);
  }
  return out;
}

std::string FriendlyCheckpointSlotName(std::string_view slotKey) {
  if (slotKey == "run-marathon") {
    return "Marathon";
  }
  if (slotKey == "run-sprint") {
    return "Sprint";
  }
  if (slotKey == "run-ultra") {
    return "Ultra";
  }
  if (slotKey == "run-zen") {
    return "Zen";
  }
  if (slotKey == "run-daily") {
    return "Daily";
  }
  return std::string(slotKey);
}

std::string FormatCheckpointSummary(const Online::SyncCheckpointSummary &s) {
  if (s.mode == GameMode::Sprint) {
    std::string out = FormatTime(s.elapsedMs) + " · " +
                      std::to_string(s.lines) + "L · Lv" +
                      std::to_string(s.level);
    if (s.score > 0) {
      out += " · " + std::to_string(s.score) + " pts";
    }
    return out;
  }
  return std::to_string(s.score) + " pts · " + std::to_string(s.lines) +
         "L · Lv" + std::to_string(s.level) + " · " + FormatTime(s.elapsedMs);
}
} // namespace

SettingsState::SettingsState(SettingsUI::Category initialCategory)
    : m_category(initialCategory) {}

SettingsState::~SettingsState() {
  if (m_alive) {
    *m_alive = false;
  }
}

void SettingsState::OnEnter(Application *app) {
  m_app = app;
  if (!m_alive) {
    m_alive = std::make_shared<bool>(true);
  } else {
    *m_alive = true;
  }
  SyncObservedOnlineState();
  if (m_category == Category::Account && m_app->Online()) {
    m_app->Online()->Auth().RefreshProviders();
    if (m_app->Online()->IsAuthenticated()) {
      m_app->Online()->Auth().RefreshCurrentUser();
    }
  }
  m_openFriends = m_openFriends && m_observedAuth;
  if (m_openFriends) {
    m_accountGroup = AccountGroup::Friends;
    RefreshFriends();
  }
  RebuildChrome();
  RebuildItems();
  if (m_accountGroup == AccountGroup::Friends) {
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
      if (m_items[i].label == "Add friend") {
        m_rowIndex[static_cast<int>(m_category)] = i;
        EnsureRowVisible(i);
        break;
      }
    }
  }
}

void SettingsState::OnExit() {
  if (m_alive) {
    *m_alive = false;
  }
  if (m_editingFriendHandle) {
    m_editingFriendHandle = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  if (m_editingTag) {
    if (Profile::ValidNickname(m_tagDraft)) {
      m_app->profile.settings.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
      m_settingsDirty = true;
    }
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_app->profile.Save();
  if (m_settingsDirty && m_app && m_app->Online()) {
    m_settingsDirty = false;
    m_app->Online()->Sync().NotifySettingsSaved(m_app->profile.settings, true);
  }
}

void SettingsState::OnResize(int, int) {
  RebuildChrome();
  const int cat = static_cast<int>(m_category);
  const float maxS = MaxScroll();
  m_scrollY[cat] = std::clamp(m_scrollY[cat], 0.0f, maxS);
  m_targetScrollY[cat] = std::clamp(m_targetScrollY[cat], 0.0f, maxS);
}

bool SettingsState::Back() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  if (m_editingFriendHandle) {
    m_editingFriendHandle = false;
    SDL_StopTextInput(m_app->GetWindow());
    return true;
  }
  if (m_editingTag) {
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
    return true;
  }
  if (m_capture) {
    m_capture = false;
    return true;
  }
  if (!m_armedConfirmKey.empty()) {
    m_armedConfirmKey.clear();
    return true;
  }
  if (m_category == Category::Account && m_observedPendingOAuth && m_app->Online()) {
    m_app->Online()->Auth().CancelPendingAuth();
    m_accountNeedsRebuild = true;
    return true;
  }
  if (m_category == Category::Account && m_accountGroup != AccountGroup::None && !m_openFriends) {
    OpenGroup(AccountGroup::None);
    return true;
  }
  return false;
}

void SettingsState::OpenGroup(AccountGroup group) {
  m_armedConfirmKey.clear();
  m_accountGroup = group;
  m_zone = FocusZone::Content;
  const int cat = static_cast<int>(Category::Account);
  m_rowIndex[cat] = 0;
  m_scrollY[cat] = m_targetScrollY[cat] = 0;
  m_accountNeedsRebuild = true;
  if (group == AccountGroup::Friends) RefreshFriends();
  if (group == AccountGroup::Devices) RefreshAccountDevices();
  if (group == AccountGroup::SignIn) {
    m_app->Online()->Auth().RefreshProviders();
    if (m_app->Online()->IsAuthenticated()) {
      m_app->Online()->Auth().RefreshCurrentUser();
    }
  }
}

void SettingsState::SwitchCategory(SettingsUI::Category next) {
  if (next == m_category) {
    return;
  }
  if (m_editingFriendHandle) {
    m_editingFriendHandle = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  if (m_editingTag) {
    if (Profile::ValidNickname(m_tagDraft)) {
      m_app->profile.settings.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
      m_settingsDirty = true;
    }
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_capture = false;
  m_armedConfirmKey.clear();
  m_openFriends = false;
  m_accountGroup = AccountGroup::None;
  m_category = next;
  if (next == Category::Account && m_app->Online()) {
    m_app->Online()->Auth().RefreshProviders();
    if (m_app->Online()->IsAuthenticated()) {
      m_app->Online()->Auth().RefreshCurrentUser();
    }
  }
  RebuildChrome();
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  SyncObservedOnlineState();
  RebuildItems();
  if (m_category == Category::Account && m_observedAuth) {
    RefreshFriends();
  }
  const int cat = static_cast<int>(m_category);
  if (!m_items.empty()) {
    m_rowIndex[cat] =
        std::clamp(m_rowIndex[cat], 0, static_cast<int>(m_items.size()) - 1);
  } else {
    m_rowIndex[cat] = 0;
  }
  const float maxS = MaxScroll();
  m_scrollY[cat] = std::clamp(m_scrollY[cat], 0.0f, maxS);
  m_targetScrollY[cat] = std::clamp(m_targetScrollY[cat], 0.0f, maxS);
}

void SettingsState::RebuildChrome() {
  using namespace Theme;
  const glm::vec2 screen = m_app->GetFramebufferDimensions();
  const float aspect = screen.x / std::max(1.0f, screen.y);
  m_wide = (screen.x >= 860.0f && aspect >= 1.05f);

  const float uiUserScale =
      static_cast<float>(std::clamp(m_app->profile.settings.uiScalePct, 85, 125)) /
      100.0f;
  const float baseFit =
      (m_wide ? Fit(screen, 1040.0f, 755.0f) : Fit(screen, 620.0f, 850.0f)) *
      0.70f;
  const float maxFit = m_wide ? Fit(screen, 1000.0f, 710.0f)
                              : Fit(screen, 595.0f, 810.0f);
  m_scale = std::clamp(baseFit * uiUserScale, 0.62f, std::max(0.62f, maxFit));
  const float s = m_scale;

  auto at = [&](float x, float y) {
    return screen * 0.5f + glm::vec2(x, y) * s;
  };

  m_tabButtons.clear();
  if (m_wide) {
    m_tabPanelCenter = at(-372.f, 6.f);
    m_tabPanelSize = glm::vec2(236.f, 504.f) * s;
    const glm::vec2 tabSize = glm::vec2(212.f, 43.f) * s;
    for (int i = 0; i < kCatCount; ++i) {
      const float y = 210.f - static_cast<float>(i) * 51.f;
      m_tabButtons.emplace_back(
          kCategoryNames[static_cast<size_t>(i)], at(-372.f, y), tabSize,
          [this, i] {
            SwitchCategory(static_cast<SettingsUI::Category>(i));
          },
          i == 2 ? HolidayGold : (i % 2 ? Pink : Lime),
          kCategoryIcons[static_cast<size_t>(i)]);
    }
    const glm::vec2 panelCenter = at(130.f, 6.f);
    const glm::vec2 panelSize = glm::vec2(720.f, 504.f) * s;
    m_viewSize = panelSize - glm::vec2(30.f, 26.f) * s;
    m_viewOrigin = panelCenter - m_viewSize * 0.5f;
  } else {
    for (int i = 0; i < kCatCount; ++i) {
      const int row = i / 3;
      const int col = i % 3;
      constexpr int countInRow = 3;
      constexpr float bw = 180.f;
      constexpr float gap = 10.f;
      const float totalW =
          static_cast<float>(countInRow) * bw +
          static_cast<float>(countInRow - 1) * gap;
      const float x =
          -totalW * 0.5f + bw * 0.5f + static_cast<float>(col) * (bw + gap);
      const float y = 313.f - static_cast<float>(row) * 43.f;
      m_tabButtons.emplace_back(
          kCategoryNames[static_cast<size_t>(i)], at(x, y),
          glm::vec2(bw, 36.f) * s,
          [this, i] {
            SwitchCategory(static_cast<SettingsUI::Category>(i));
          },
          i == 2 ? HolidayGold : (i % 2 ? Pink : Lime));
    }
    const glm::vec2 panelCenter = at(0.f, -24.f);
    const glm::vec2 panelSize = glm::vec2(572.f, 456.f) * s;
    m_viewSize = panelSize - glm::vec2(24.f, 22.f) * s;
    m_viewOrigin = panelCenter - m_viewSize * 0.5f;
  }

  m_rowHeight = (m_category == Category::Profile ? 80.f : 47.f) * s;
  m_rowGap = 9.f * s;

  m_footerButtons.clear();
  const float footY = m_wide ? -316.f : -336.f;
  const bool account = m_category == Category::Account || m_category == Category::Profile;
  if (!account) {
    const bool resetArmed = (m_armedConfirmKey == "footer_reset");
    m_footerButtons.emplace_back(
        resetArmed ? "Confirm reset tab?" : "Reset category",
        at(m_wide ? -136.f : -124.f, footY), glm::vec2(244.f, 48.f) * s,
        [this] {
          if (m_armedConfirmKey != "footer_reset") {
            m_armedConfirmKey = "footer_reset";
            m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
            RebuildChrome();
            return;
          }
          m_armedConfirmKey.clear();
          ResetCurrentCategory();
          RebuildChrome();
        },
        Cherry, ICON_FA_REDO);
  }
  m_footerIndex = static_cast<int>(m_footerButtons.size());
  m_footerButtons.emplace_back(
      "Back", at(account ? 0.f : (m_wide ? 136.f : 124.f), footY), glm::vec2(244.f, 48.f) * s,
      [this] {
        if (!Back()) {
          m_app->GetStateManager()->PopState();
        }
      },
      Pink, ICON_FA_HOME);
}

void SettingsState::RebuildItems() {
  using namespace SettingsUI;
  m_items.clear();
  auto &cfg = m_app->profile.settings;

  auto applyAndSave = [this]() {
    m_settingsDirty = true;
    m_app->ApplySettings();
    m_app->profile.Save();
  };

  auto winterParentOn = [&cfg]() {
    return cfg.seasonalMode != SeasonalMode::Off;
  };

  auto addNickname = [this] {
    m_items.push_back(
        {"Nickname",
         "Used on new scores and replays. Your friend ID stays the same.",
         ItemKind::TagEdit, -1, false, nullptr, nullptr, nullptr, nullptr,
         [this] {
           m_editingTag = true;
           const auto &name = m_app->profile.settings.playerName;
           m_tagDraft = name == "YOU" ? "" : name;
           SDL_StartTextInput(m_app->GetWindow());
           m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
         },
         nullptr, ""});
  };

  switch (m_category) {
  case Category::Profile: {
    addNickname();
    auto choose = [this](uint8_t &value, int count, int delta) {
      value = static_cast<uint8_t>((value + count + delta) % count);
      m_settingsDirty = true;
      m_app->profile.Save();
    };
    m_items.push_back({"Portrait", "Choose a portrait with the arrows or click a character.",
        ItemKind::Portrait, -1, false, nullptr, nullptr, nullptr,
        [choose, &cfg](int d) { choose(cfg.avatar, Settings::kAvatarCount, d); }, nullptr});
    m_items.push_back({"Frame color", "Choose a frame color. Your profile saves automatically.",
        ItemKind::FrameColor, -1, false, nullptr, nullptr, nullptr,
        [choose, &cfg](int d) { choose(cfg.avatarFrame, Settings::kFrameCount, d); }, nullptr});
    break;
  }
  case Category::Gameplay: {
    m_items.push_back(
        {"Ghost piece", "Show landing silhouette under the active piece.",
         ItemKind::Toggle, -1, false, [] { return true; }, nullptr,
         [&cfg] { return cfg.showGhost ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.showGhost = !cfg.showGhost;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.showGhost = !cfg.showGhost;
           applyAndSave();
         }});
    m_items.push_back(
        {"Drop trail", "Highlight drop guide columns between active and ghost.",
         ItemKind::Toggle, -1, false, [] { return true; }, nullptr,
         [&cfg] { return cfg.showDropTrail ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.showDropTrail = !cfg.showDropTrail;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.showDropTrail = !cfg.showDropTrail;
           applyAndSave();
         }});
    m_items.push_back(
        {"Grid lines", "Show subtle cell guidelines inside the Tetris playfield.",
         ItemKind::Toggle, -1, false, [] { return true; }, nullptr,
         [&cfg] { return cfg.showGrid ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.showGrid = !cfg.showGrid;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.showGrid = !cfg.showGrid;
           applyAndSave();
         }});
    m_items.push_back(
        {"Block colors",
         "Classic arcade neon, Cool Winter Ice, or Okabe-Ito Colorblind palette.",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] { return std::string(kPalettes[std::clamp(cfg.palette, 0, 2)]); },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.palette = CycleEnum(cfg.palette, 3, d);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.palette = CycleEnum(cfg.palette, 3, 1);
           applyAndSave();
         }});
    m_items.push_back(
        {"Move delay (DAS)",
         "Initial delay before held left/right begins auto-repeating (0-400 ms).",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] { return std::to_string(cfg.delay) + " ms"; }, nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.delay = std::clamp(cfg.delay + d * 10, 0, 400);
           applyAndSave();
         },
         nullptr});
    m_items.push_back(
        {"Repeat interval (ARR)",
         "Auto-shift interval between horizontal steps (0 ms = instant wall snap).",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] {
           return cfg.rate == 0 ? std::string("0 ms (Instant)")
                                : (std::to_string(cfg.rate) + " ms");
         },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.rate = std::clamp(cfg.rate + d * 10, 0, 150);
           applyAndSave();
         },
         nullptr});
    m_items.push_back(
        {"Soft drop speed",
         "Downward speed multiplier when holding Soft Drop (Instant = 20G drop).",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] {
           return cfg.sdf <= 0 ? std::string("Instant (20G)")
                               : (std::to_string(cfg.sdf) + "x");
         },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.sdf = StepListValue(cfg.sdf, SdfValues, d);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.sdf = StepListValue(cfg.sdf, SdfValues, 1);
           applyAndSave();
         }});
    break;
  }

  case Category::Appearance: {
    m_items.push_back(
        {"Base theme",
         "Switch smoothly between Dark Cosmic, Frost Light, or System OS theme.",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] {
           return std::string(
               kAppearances[std::clamp(int(cfg.appearance), 0, 2)]);
         },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.appearance =
               static_cast<AppearanceMode>(CycleEnum(int(cfg.appearance), 3, d));
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.appearance =
               static_cast<AppearanceMode>(CycleEnum(int(cfg.appearance), 3, 1));
           applyAndSave();
         }});
    m_items.push_back(
        {"Board appearance",
         "Keep a high-contrast Dark Obsidian well or switch to Frost Slate.",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] {
           return std::string(
               kBoardStyles[std::clamp(int(cfg.boardStyle), 0, 2)]);
         },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.boardStyle =
               static_cast<BoardStyle>(CycleEnum(int(cfg.boardStyle), 3, d));
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.boardStyle =
               static_cast<BoardStyle>(CycleEnum(int(cfg.boardStyle), 3, 1));
           applyAndSave();
         }});
    m_items.push_back(
        {"Bloom glow", "HDR dual-stage post-process bloom intensity.",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] { return std::string(kBloomModes[std::clamp(cfg.bloom, 0, 2)]); },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.bloom = CycleEnum(cfg.bloom, 3, d);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.bloom = CycleEnum(cfg.bloom, 3, 1);
           applyAndSave();
         }});
    m_items.push_back(
        {"UI scale", "Scale menus and panels relative to automatic DPI fit (85%-125%).",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] { return std::to_string(cfg.uiScalePct) + "%"; }, nullptr,
         [this, &cfg, applyAndSave](int d) {
           cfg.uiScalePct = std::clamp(cfg.uiScalePct + d * 5, 85, 125);
           applyAndSave();
           RebuildChrome();
         },
         nullptr});
    break;
  }

  case Category::Winter: {
    m_items.push_back(
        {"Seasonal status",
         "Local date determines automatic Dec 5 - Jan 10 seasonal activation.",
         ItemKind::InfoReadout, -1, false, [] { return true; },
         [this] {
           return Seasonal::SeasonalClock::FormatIsoDate(
                      m_app->CurrentSeasonalDate()) +
                  (m_app->IsWinterActive() ? "  (ACTIVE)" : "  (Dormant)");
         },
         nullptr, nullptr, nullptr});
    m_items.push_back(
        {"Seasonal theme",
         "Automatic enables Winter every Dec 5 to Jan 10 inclusive; Always On previews anytime.",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] {
           return std::string(
               kSeasonalModes[std::clamp(int(cfg.seasonalMode), 0, 2)]);
         },
         nullptr,
         [this, &cfg, applyAndSave](int d) {
           cfg.seasonalMode =
               static_cast<SeasonalMode>(CycleEnum(int(cfg.seasonalMode), 3, d));
           applyAndSave();
           RebuildItems();
         },
         [this, &cfg, applyAndSave] {
           cfg.seasonalMode =
               static_cast<SeasonalMode>(CycleEnum(int(cfg.seasonalMode), 3, 1));
           applyAndSave();
           RebuildItems();
         }});
    m_items.push_back(
        {"Snowfall intensity",
         "Adjust falling 6-fold crystal flake density across parallax depth layers.",
         ItemKind::Stepper, -1, false, winterParentOn,
         [&cfg] {
           return std::string(
               kSnowIntensities[std::clamp(int(cfg.snowIntensity), 0, 3)]);
         },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.snowIntensity = static_cast<SnowIntensity>(
               CycleEnum(int(cfg.snowIntensity), 4, d));
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.snowIntensity = static_cast<SnowIntensity>(
               CycleEnum(int(cfg.snowIntensity), 4, 1));
           applyAndSave();
         }});
    m_items.push_back(
        {"Interactive snow physics",
         "Allow cursor wake, rolling snowballs, throwing, and building snowmen.",
         ItemKind::Toggle, -1, false, winterParentOn, nullptr,
         [&cfg] { return cfg.interactiveSnow ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.interactiveSnow = !cfg.interactiveSnow;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.interactiveSnow = !cfg.interactiveSnow;
           applyAndSave();
         }});
    m_items.push_back(
        {"Snow accumulation",
         "Build persistent snow heightfields on bottom edges, panels, and outer board rims.",
         ItemKind::Toggle, -1, false, winterParentOn, nullptr,
         [&cfg] { return cfg.snowAccumulation ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.snowAccumulation = !cfg.snowAccumulation;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.snowAccumulation = !cfg.snowAccumulation;
           applyAndSave();
         }});
    m_items.push_back(
        {"Autonomous snowplow",
         "Let the miniature snowplow patrol bottom drifts while politely steering around snowmen.",
         ItemKind::Toggle, -1, false,
         [winterParentOn, &cfg] {
           return winterParentOn() && cfg.snowAccumulation;
         },
         nullptr, [&cfg] { return cfg.snowplowEnabled ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.snowplowEnabled = !cfg.snowplowEnabled;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.snowplowEnabled = !cfg.snowplowEnabled;
           applyAndSave();
         }});
    m_items.push_back(
        {"Christmas decorations",
         "Enable fairy lights, corner frost, swinging ornaments, pine trees, and presents.",
         ItemKind::Toggle, -1, false, winterParentOn, nullptr,
         [&cfg] { return cfg.decorationsEnabled ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.decorationsEnabled = !cfg.decorationsEnabled;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.decorationsEnabled = !cfg.decorationsEnabled;
           applyAndSave();
         }});
    m_items.push_back(
        {"Crystalline Tetrominoes",
         "Subtle ice-crystal sheen & winter bursts during clears without hiding piece hues.",
         ItemKind::Toggle, -1, false, winterParentOn, nullptr,
         [&cfg] { return cfg.crystalPieces ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.crystalPieces = !cfg.crystalPieces;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.crystalPieces = !cfg.crystalPieces;
           applyAndSave();
         }});
    break;
  }

  case Category::Audio: {
    m_items.push_back(
        {"Master volume", "Overall output gain before the peak limiter.",
         ItemKind::Meter, -1, false, [] { return true; }, nullptr,
         [&cfg] { return static_cast<float>(cfg.master) / 10.f; },
         [&cfg, applyAndSave](int d) {
           cfg.master = std::clamp(cfg.master + d, 0, 10);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.master = (cfg.master + 1) % 11;
           applyAndSave();
         }});
    m_items.push_back(
        {"Music volume", "Controls gameplay and seasonal soundtrack level.",
         ItemKind::Meter, -1, false, [] { return true; }, nullptr,
         [&cfg] { return static_cast<float>(cfg.music) / 10.f; },
         [&cfg, applyAndSave](int d) {
           cfg.music = std::clamp(cfg.music + d, 0, 10);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.music = (cfg.music + 1) % 11;
           applyAndSave();
         }});
    m_items.push_back(
        {"Gameplay SFX", "Piece drops, line clears, T-spins, and menu cues.",
         ItemKind::Meter, -1, false, [] { return true; }, nullptr,
         [&cfg] { return static_cast<float>(cfg.effects) / 10.f; },
         [&cfg, applyAndSave](int d) {
           cfg.effects = std::clamp(cfg.effects + d, 0, 10);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.effects = (cfg.effects + 1) % 11;
           applyAndSave();
         }});
    m_items.push_back(
        {"Music mode",
         "Original keeps classic BGM; Seasonal switches to winter scores; Hybrid blends festive stems.",
         ItemKind::Stepper, -1, false, winterParentOn,
         [&cfg] {
           return std::string(kMusicModes[std::clamp(int(cfg.musicMode), 0, 2)]);
         },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.musicMode =
               static_cast<MusicMode>(CycleEnum(int(cfg.musicMode), 3, d));
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.musicMode =
               static_cast<MusicMode>(CycleEnum(int(cfg.musicMode), 3, 1));
           applyAndSave();
         }});
    m_items.push_back(
        {"Winter ambience",
         "Soft wind bed and distant sleigh bells scaled by snowfall intensity.",
         ItemKind::Meter, -1, false, winterParentOn, nullptr,
         [&cfg] { return static_cast<float>(cfg.ambienceVol) / 10.f; },
         [&cfg, applyAndSave](int d) {
           cfg.ambienceVol = std::clamp(cfg.ambienceVol + d, 0, 10);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.ambienceVol = (cfg.ambienceVol + 1) % 11;
           applyAndSave();
         }});
    m_items.push_back(
        {"Environmental SFX",
         "Snow crunching, snowball impacts, plow engine, horn, and ornament chimes.",
         ItemKind::Meter, -1, false, winterParentOn, nullptr,
         [&cfg] { return static_cast<float>(cfg.envSfxVol) / 10.f; },
         [&cfg, applyAndSave](int d) {
           cfg.envSfxVol = std::clamp(cfg.envSfxVol + d, 0, 10);
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.envSfxVol = (cfg.envSfxVol + 1) % 11;
           applyAndSave();
         }});
    m_items.push_back(
        {"Spatial audio",
         "Pan seasonal sound effects dynamically based on horizontal screen position.",
         ItemKind::Toggle, -1, false, winterParentOn, nullptr,
         [&cfg] { return cfg.spatialAudio ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.spatialAudio = !cfg.spatialAudio;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.spatialAudio = !cfg.spatialAudio;
           applyAndSave();
         }});
    break;
  }

  case Category::Controls: {
    m_items.push_back(
        {"Active player", "Switch between Player 1 and Player 2 bindings.",
         ItemKind::Stepper, -1, true, [] { return true; },
         [this] {
           return m_controlsPlayer == 0 ? std::string("Player 1")
                                        : std::string("Player 2");
         },
         nullptr,
         [this](int d) {
           m_capture = false;
           m_controlsPlayer = (m_controlsPlayer + (d >= 0 ? 1 : -1) + 2) % 2;
           RebuildItems();
         },
         [this] {
           m_capture = false;
           m_controlsPlayer = 1 - m_controlsPlayer;
           RebuildItems();
         }});
    for (int a = 0; a < static_cast<int>(ActionCount); ++a) {
      m_items.push_back(
          {ActionNames[static_cast<size_t>(a)],
           "Click or press Enter, then press any key or gamepad button (Esc cancels).",
           ItemKind::KeyBind, a, false, [] { return true; }, nullptr, nullptr,
           nullptr,
           [this] {
             m_capture = true;
             m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
           }});
    }
    m_items.push_back(
        {"Reset both layouts", "Restore factory keyboard and gamepad bindings.",
         ItemKind::Action, -1, false, [] { return true; },
         [] { return std::string("Restore defaults"); }, nullptr, nullptr,
         [&cfg, applyAndSave, this] {
           cfg.players = Settings{}.players;
           applyAndSave();
           m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
         }});
    break;
  }

  case Category::Performance: {
    m_items.push_back(
        {"Game frame rate",
         "Measured frames per second and average time per frame, including waits.",
         ItemKind::InfoReadout, -1, false, nullptr,
         [this] {
           if (m_measuredFrameMs <= 0.f)
             return std::string("Measuring...");
           const float ms = m_measuredFrameMs;
           char buf[48]{};
           std::snprintf(buf, sizeof(buf), "%.0f FPS  |  %.2f ms", 1000.f / ms, ms);
           return std::string(buf);
         },
         nullptr, nullptr, nullptr});
    m_items.push_back(
        {"Display refresh",
         "How often this screen refreshes. Changing the FPS limit leaves it unchanged.",
         ItemKind::InfoReadout, -1, false, nullptr,
         [this] {
           return std::to_string(std::lround(m_app->DetectedDisplayHz())) + " Hz";
         },
         nullptr, nullptr, nullptr});
    m_items.push_back(
        {"VSync",
         "Match the display to reduce tearing. Lower FPS limits still apply.",
         ItemKind::Toggle, -1, false, [] { return true; }, nullptr,
         [&cfg] { return cfg.vsync ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.vsync = !cfg.vsync;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.vsync = !cfg.vsync;
           applyAndSave();
         }});
    m_items.push_back(
        {"Frame rate limit",
         "Sets a maximum. Your display and hardware can keep the actual FPS lower.",
         ItemKind::Stepper, -1, false, [] { return true; },
         [this, &cfg] {
           const auto hz = std::to_string(std::lround(m_app->DetectedDisplayHz()));
           if (cfg.fpsCap == FpsCapMode::Auto)
             return "Auto (" + hz + " FPS)";
           std::string choice = kFpsCaps[std::clamp(int(cfg.fpsCap), 0, 8)];
           if (m_app->IsVSyncEnabled() &&
               m_app->TargetFrameHz() == m_app->DetectedDisplayHz())
             return choice + "  |  Sync " + hz + " FPS";
           return choice;
         },
         nullptr,
         [&cfg, applyAndSave](int d) {
           cfg.fpsCap =
               static_cast<FpsCapMode>(CycleEnum(int(cfg.fpsCap), 9, d));
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.fpsCap =
               static_cast<FpsCapMode>(CycleEnum(int(cfg.fpsCap), 9, 1));
           applyAndSave();
         }});
    m_items.push_back(
        {"Adaptive quality",
         "Adjust snow and shadows to keep frames smooth at the display rate or a lower cap.",
         ItemKind::Toggle, -1, false, [] { return true; },
         [this, &cfg] {
           constexpr std::array tiers{"Ultra", "High", "Medium", "Low"};
           return cfg.adaptiveQuality && m_app->IsWinterActive()
                      ? std::string(tiers[static_cast<size_t>(m_app->SeasonalPerf().tier)])
                      : std::string{};
         },
         [&cfg] { return cfg.adaptiveQuality ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.adaptiveQuality = !cfg.adaptiveQuality;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.adaptiveQuality = !cfg.adaptiveQuality;
           applyAndSave();
         }});
    m_items.push_back(
        {"Reduce motion",
         "Calms wind gusts, shakes, pendulum sway, and toast bursts.",
         ItemKind::Toggle, -1, false, [] { return true; }, nullptr,
         [&cfg] { return cfg.reducedMotion ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.reducedMotion = !cfg.reducedMotion;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.reducedMotion = !cfg.reducedMotion;
           applyAndSave();
         }});
    m_items.push_back(
        {"Fullscreen", "Toggle native desktop fullscreen presentation (or F11).",
         ItemKind::Toggle, -1, false, [] { return true; }, nullptr,
         [&cfg] { return cfg.fullscreen ? 1.f : 0.f; },
         [&cfg, applyAndSave](int) {
           cfg.fullscreen = !cfg.fullscreen;
           applyAndSave();
         },
         [&cfg, applyAndSave] {
           cfg.fullscreen = !cfg.fullscreen;
           applyAndSave();
         }});
    break;
  }

  case Category::Account: {
    Online::OnlineClient *online = m_app ? m_app->Online() : nullptr;
    const bool configured = online && online->IsConfigured();
    const bool authed = online && online->IsAuthenticated();
    const auto user = online ? online->CurrentUser() : std::nullopt;
    const auto pending = online ? online->PendingOAuth() : std::nullopt;
    const bool hub = m_accountGroup == AccountGroup::None && !pending;
    auto group = [this, hub, &pending](AccountGroup id, const char *label, const char *hint,
                             const char *icon, std::string summary) {
      if (hub) {
        m_items.push_back({label, hint, ItemKind::Disclosure, -1, false, nullptr,
            [summary] { return summary; }, nullptr, nullptr,
            [this, id] { OpenGroup(id); }, nullptr, icon});
      }
      return !pending && m_accountGroup == id;
    };

    if (configured && authed && hub) {
      const std::string linkedSummary =
          user ? FormatLinkedProviders(user->linkedProviders) : std::string{};
      group(AccountGroup::SignIn, "Sign-in options",
            user && user->isGuest
                ? "Guest cloud saves expire after 90 days offline. Link an account to keep them."
                : "Manage sign-in options and reconnect Google Drive.",
            ICON_FA_LOCK, linkedSummary.empty() ? "Connect" : linkedSummary);
      const auto sync = online->SyncStatus();
      const auto conflicts = online->PendingConflicts();
      m_items.push_back(
          {"Sync Now",
           "Update your cloud saves with the latest progress from this device.",
           ItemKind::PrimaryAction, -1, false,
           [this, sync, pending] {
             return !m_accountBusy && !sync.syncing && !pending.has_value();
           },
           [sync] {
             return sync.syncing ? std::string("Syncing...")
                                 : std::string("Sync Now");
           },
           nullptr, nullptr,
           [this, online] {
             if (!online || m_accountBusy || online->SyncStatus().syncing) {
               return;
             }
             m_accountFeedback = "Syncing cloud saves...";
             m_accountNeedsRebuild = true;
             online->RequestSyncNow(
                 [this, alive = m_alive](bool ok, Online::OnlineNotice notice) {
                   if (!*alive) {
                     return;
                   }
                   if (ok) {
                     const auto conflicts =
                         m_app && m_app->Online()
                             ? m_app->Online()->PendingConflicts()
                             : std::vector<Online::SyncConflict>{};
                     if (!conflicts.empty()) {
                       m_accountFeedback =
                           "Checkpoint conflict needs resolution (" +
                           std::to_string(conflicts.size()) + ")";
                     } else {
                       m_accountFeedback = "Cloud saves synced";
                     }
                     m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                   } else {
                     m_accountFeedback = notice.message.empty()
                                             ? "Cloud sync failed"
                                             : notice.message;
                     m_app->GetAudioManager()->Play(SFX_ID::Error);
                   }
                   m_accountNeedsRebuild = true;
                 });
           }});

      for (const auto &conflict : conflicts) {
        const std::string friendly =
            FriendlyCheckpointSlotName(conflict.slotKey);
        const std::string slotKey = conflict.slotKey;

        m_items.push_back(
            {"Conflict: " + friendly,
             "Local and cloud checkpoints diverged; choose Keep Local, Use Cloud, or Keep Both.",
             ItemKind::InfoReadout,
             -1,
             false,
             [] { return true; },
             [rev = conflict.remoteRevision] {
               return "Local vs Cloud (rev " + std::to_string(rev) + ")";
             },
             nullptr,
             nullptr,
             nullptr,
             [] { return Theme::HolidayGold; }});

        m_items.push_back(
            {"  Local (" + friendly + ")",
             "Checkpoint currently stored on this device.",
             ItemKind::InfoReadout,
             -1,
             false,
             [] { return true; },
             [localSum = conflict.local] {
               return FormatCheckpointSummary(localSum);
             },
             nullptr,
             nullptr,
             nullptr,
             [] { return Theme::Lime; }});

        m_items.push_back(
            {"  Cloud (" + friendly + ")",
             "Checkpoint currently stored in the cloud.",
             ItemKind::InfoReadout,
             -1,
             false,
             [] { return true; },
             [remoteSum = conflict.remote] {
               return FormatCheckpointSummary(remoteSum);
             },
             nullptr,
             nullptr,
             nullptr,
             [] { return Theme::Blue; }});

        auto resolveWith = [this, online, slotKey](
                               Online::ConflictResolution resolution,
                               const std::string &busyMsg,
                               std::string okMsg) {
          if (!online || m_accountBusy) {
            return;
          }
          m_accountBusy = true;
          m_accountFeedback = busyMsg;
          m_accountNeedsRebuild = true;
          online->ResolveConflict(
              slotKey, resolution,
              [this, alive = m_alive, okMsg = std::move(okMsg)](
                  bool ok, Online::OnlineNotice notice) {
                if (!*alive) {
                  return;
                }
                m_accountBusy = false;
                if (ok) {
                  m_accountFeedback = okMsg;
                  m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                } else {
                  m_accountFeedback = notice.message.empty()
                                          ? "Conflict resolution failed"
                                          : notice.message;
                  m_app->GetAudioManager()->Play(SFX_ID::Error);
                }
                m_accountNeedsRebuild = true;
              });
        };

        m_items.push_back(
            {"Keep Local · " + friendly,
             "Upload your local " + friendly +
                 " checkpoint to overwrite the cloud revision.",
             ItemKind::Action,
             -1,
             false,
             [this, sync, configured, authed] {
               return configured && authed && !m_accountBusy && !sync.syncing;
             },
             [] { return std::string("Push local"); },
             nullptr,
             nullptr,
             [resolveWith, friendly] {
               resolveWith(Online::ConflictResolution::KeepLocal,
                           "Uploading local checkpoint...",
                           "Kept local " + friendly + " checkpoint");
             }});

        m_items.push_back(
            {"Use Cloud · " + friendly,
             "Replace your local " + friendly +
                 " checkpoint with the cloud checkpoint.",
             ItemKind::Action,
             -1,
             false,
             [this, sync] { return !m_accountBusy && !sync.syncing; },
             [] { return std::string("Use cloud"); },
             nullptr,
             nullptr,
             [resolveWith, friendly] {
               resolveWith(Online::ConflictResolution::UseCloud,
                           "Applying cloud checkpoint...",
                           "Applied cloud " + friendly + " checkpoint");
             }});

        m_items.push_back(
            {"Keep Both · " + friendly,
             "Keep local active and save the cloud version to " + slotKey +
                 "-cloud.tsav.",
             ItemKind::Action,
             -1,
             false,
             [this, sync] { return !m_accountBusy && !sync.syncing; },
             [] { return std::string("Save cloud copy"); },
             nullptr,
             nullptr,
             [resolveWith, slotKey] {
               resolveWith(Online::ConflictResolution::KeepBoth,
                           "Saving cloud checkpoint copy...",
                           "Saved " + slotKey + "-cloud.tsav");
             }});
      }
    }

    if (configured) {
      if (pending) {
        const std::string providerName(
            Online::ProviderDisplayName(pending->provider));
        if (pending->isDeviceFlow) {
          m_items.push_back(
              {providerName + " device code",
               "Open the link below on a trusted device and enter this code.",
               ItemKind::InfoReadout,
               -1,
               false,
               [] { return true; },
               [pending] { return pending->userCode; },
               nullptr,
               nullptr,
               nullptr,
               [] { return Theme::HolidayGold; }});
          m_items.push_back(
              {"Copy sign-in link",
               "Copy the verification URL to paste into your browser.",
               ItemKind::Action,
               -1,
               false,
               [] { return true; },
               [pending] { return pending->verificationUri; },
               nullptr,
               nullptr,
               [this, pending] {
                 m_accountFeedback =
                     SDL_SetClipboardText(pending->verificationUri.c_str())
                         ? "Sign-in link copied"
                         : "Could not copy sign-in link";
                 m_accountNeedsRebuild = true;
               }});
        } else {
          m_items.push_back(
              {providerName + " sign-in",
               "Finish signing in using your system browser, or cancel below.",
               ItemKind::InfoReadout,
               -1,
               false,
               [] { return true; },
               [] { return std::string("Waiting for browser callback..."); },
               nullptr,
               nullptr,
               nullptr,
               [] { return Theme::Blue; }});
        }

        m_items.push_back(
            {"Cancel Sign-In",
             "Abort the pending browser or device-code authentication flow.",
             ItemKind::Action,
             -1,
             false,
             [] { return true; },
             [] { return std::string("Cancel pending"); },
             nullptr,
             nullptr,
             [this, online] {
               if (!online) {
                 return;
               }
               online->Auth().CancelPendingAuth();
               m_accountBusy = false;
               m_accountFeedback = "Sign-in cancelled";
               m_accountNeedsRebuild = true;
             }});
      }

      if ((!authed || m_accountGroup == AccountGroup::SignIn) && !pending) {
        m_items.push_back(
            {"Sign-in method",
             "Use your browser here or enter a code on another device.",
             ItemKind::Stepper,
             -1,
             false,
             [this, pending] { return !m_accountBusy && !pending.has_value(); },
             [this] {
               return m_useDeviceFlow ? std::string("Another device")
                                      : std::string("This browser");
             },
             nullptr,
             [this](int) {
               m_useDeviceFlow = !m_useDeviceFlow;
               m_accountNeedsRebuild = true;
             },
             [this] {
               m_useDeviceFlow = !m_useDeviceFlow;
               m_accountNeedsRebuild = true;
             }});

        constexpr std::array kProviders{Online::OAuthProvider::Google,
                                        Online::OAuthProvider::GitHub,
                                        Online::OAuthProvider::Discord};
        for (const auto provider : kProviders) {
          const std::string pName(Online::ProviderDisplayName(provider));
          const bool linked = authed && online->Auth().IsProviderLinked(provider);
          if (linked && provider != Online::OAuthProvider::Google) {
            m_items.push_back(
                {pName,
                 "Your account is signed in with " + pName + ".",
                 ItemKind::InfoReadout,
                 -1,
                 false,
                 [] { return true; },
                 [] { return std::string("Connected"); },
                 nullptr,
                 nullptr,
                 nullptr,
                 [] { return Theme::Lime; }});
            continue;
          }
          const std::string label =
              linked ? "Reconnect Google Drive" :
              std::string(authed ? "Link " : "Sign in with ") + pName;
          const std::string desc =
              provider == Online::OAuthProvider::Google
                  ? "Use the same Google account to store private saves in the game's Drive folder."
                  : authed
                  ? ("Link your account to " + pName +
                     " for cross-device sign-in.")
                  : ("Sign in or create a linked account with " + pName + ".");
          m_items.push_back(
              {label,
               desc,
               ItemKind::Action,
               -1,
               false,
               [this, online, provider] {
                 return !m_accountBusy && online->Auth().ProviderAvailable(provider);
               },
               [this, online, provider] {
                 if (!online->Auth().ProviderAvailable(provider)) return std::string("Unavailable");
                 return m_useDeviceFlow ? std::string("Get device code")
                                        : std::string("Open browser");
               },
               nullptr,
               nullptr,
               [this, online, provider, pName] {
                 if (!online || m_accountBusy) {
                   return;
                 }
                 m_accountBusy = true;
                 m_accountFeedback = "Starting " + pName + " sign-in...";
                 m_accountNeedsRebuild = true;

                 auto pendingCb = [this, alive = m_alive, pName](
                                      const Online::OAuthPendingInfo &info) {
                   if (!*alive) {
                     return;
                   }
                   m_accountBusy = false;
                   m_accountFeedback =
                       info.isDeviceFlow
                           ? (pName + " code: " + info.userCode)
                           : ("Waiting for " + pName + " in browser...");
                   m_accountNeedsRebuild = true;
                 };
                 auto authCb = [this, alive = m_alive, pName](
                                   bool ok,
                                   std::optional<Online::AuthSession> sess,
                                   Online::OnlineNotice notice) {
                   if (!*alive) {
                     return;
                   }
                   m_accountBusy = false;
                   if (ok && sess) {
                     m_accountFeedback =
                         "Signed in as " + m_app->PlayerNickname();
                     OpenGroup(AccountGroup::None);
                     if (auto *cli = m_app ? m_app->Online() : nullptr) {
                       cli->RequestSyncNow();
                     }
                   } else {
                     m_accountFeedback =
                         notice.message.empty() ? (pName + " sign-in failed")
                                                : notice.message;
                   }
                   m_accountNeedsRebuild = true;
                 };

                 if (m_useDeviceFlow) {
                   online->Auth().StartDeviceOAuth(provider, std::move(pendingCb),
                                                   std::move(authCb));
                 } else {
                   online->Auth().StartOAuth(provider, std::move(authCb),
                                             std::move(pendingCb));
                 }
               }});
        }

      }

      if (authed && group(AccountGroup::Friends, "Friends",
                          "Add players and respond to friend requests.", ICON_FA_HEART,
                          m_friendsSnap.incoming.empty() ? "View" :
                          std::to_string(m_friendsSnap.incoming.size()) + " new")) {
        if (user && !user->handle.empty()) {
          const std::string id = "@" + user->handle;
          m_items.push_back(
              {"Copy friend ID", "Share this ID so friends can add you.",
               ItemKind::Action, -1, false, nullptr, [id] { return id; },
               nullptr, nullptr,
               [this, id] {
                 m_accountFeedback = SDL_SetClipboardText(id.c_str())
                                         ? "Friend ID copied"
                                         : "Couldn't copy friend ID";
                 m_accountNeedsRebuild = true;
               }});
        }
        m_items.push_back(
            {"Refresh friends",
             "Friends appear on Records > Friends leaderboards.",
             ItemKind::InfoReadout,
             -1,
             false,
             [this] { return !m_friendsLoading; },
             [this] {
               if (m_friendsLoading) {
                 return std::string("Loading...");
               }
               return std::to_string(m_friendsSnap.friends.size()) +
                      " friends · " +
                      std::to_string(m_friendsSnap.incoming.size()) + " requests";
             },
             nullptr,
             nullptr,
             [this] { RefreshFriends(); }});

        m_items.push_back(
            {"Add friend",
             "Type or paste a friend ID and press Enter to send a request.",
             ItemKind::Action,
             -1,
             false,
             [this] { return !m_accountBusy; },
             [this] {
               if (m_editingFriendHandle) {
                 return m_friendHandleDraft.empty()
                            ? std::string("Type friend ID...")
                            : ("@" + m_friendHandleDraft + "_");
               }
               return m_friendHandleDraft.empty()
                          ? std::string("Enter friend ID")
                          : ("@" + m_friendHandleDraft);
             },
             nullptr,
             nullptr,
             [this, online] {
               if (!online || m_accountBusy) return;
               if (!m_editingFriendHandle) {
                 m_editingFriendHandle = true;
                 SDL_StartTextInput(m_app->GetWindow());
                 m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                 return;
               }
               m_editingFriendHandle = false;
               SDL_StopTextInput(m_app->GetWindow());
               if (m_friendHandleDraft.size() < 2) {
                 m_accountFeedback = "Enter a friend ID";
                 m_accountNeedsRebuild = true;
                 m_app->GetAudioManager()->Play(SFX_ID::Error);
                 return;
               }
               m_accountBusy = true;
               m_accountFeedback = "Sending friend request...";
               online->Friends().SendRequest(
                   m_friendHandleDraft,
                   [this, alive = m_alive](bool ok, std::string st,
                                           Online::OnlineNotice notice) {
                     if (!*alive) return;
                     m_accountBusy = false;
                     if (ok) {
                       m_friendHandleDraft.clear();
                       m_accountFeedback = (st == "accepted")
                                               ? "Friend request accepted!"
                                               : "Friend request sent";
                       RefreshFriends();
                       m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                     } else {
                       m_accountFeedback = notice.message.empty()
                                               ? "Friend request failed"
                                               : notice.message;
                       m_app->GetAudioManager()->Play(SFX_ID::Error);
                     }
                     m_accountNeedsRebuild = true;
                   });
             }});

        if (!m_friendsSnap.incoming.empty()) {
          m_items.push_back(
              {"Incoming request",
               "Use Left/Right to cycle pending requests; Enter accepts.",
               ItemKind::Stepper,
               -1,
               false,
               [this] { return !m_accountBusy; },
               [this] {
                 if (m_friendsSnap.incoming.empty()) return std::string("None");
                 const int idx = std::clamp(
                     m_selectedIncomingIdx, 0,
                     static_cast<int>(m_friendsSnap.incoming.size()) - 1);
                 return "@" + m_friendsSnap.incoming[static_cast<size_t>(idx)].handle +
                        " (Accept)";
               },
               nullptr,
               [this](int dir) {
                 if (m_friendsSnap.incoming.empty()) return;
                 m_selectedIncomingIdx = CycleEnum(
                     m_selectedIncomingIdx,
                     static_cast<int>(m_friendsSnap.incoming.size()), dir);
               },
               [this, online] {
                 if (!online || m_accountBusy || m_friendsSnap.incoming.empty()) return;
                 const int idx = std::clamp(
                     m_selectedIncomingIdx, 0,
                     static_cast<int>(m_friendsSnap.incoming.size()) - 1);
                 const auto req = m_friendsSnap.incoming[static_cast<size_t>(idx)];
                 m_accountBusy = true;
                 online->Friends().AcceptRequest(
                     req.userId,
                     [this, alive = m_alive, req](bool ok, std::string,
                                                  Online::OnlineNotice notice) {
                       if (!*alive) return;
                       m_accountBusy = false;
                       if (ok) {
                         m_accountFeedback = "Accepted @" + req.handle;
                         RefreshFriends();
                         m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                       } else {
                         m_accountFeedback = notice.message.empty()
                                                 ? "Could not accept request"
                                                 : notice.message;
                         m_app->GetAudioManager()->Play(SFX_ID::Error);
                       }
                       m_accountNeedsRebuild = true;
                     });
               }});

          m_items.push_back(
              {"Decline request",
               "Decline the currently selected incoming friend request.",
               ItemKind::Action,
               -1,
               false,
               [this] { return !m_accountBusy && !m_friendsSnap.incoming.empty(); },
               [] { return std::string("Decline"); },
               nullptr,
               nullptr,
               [this, online] {
                 if (!online || m_accountBusy || m_friendsSnap.incoming.empty()) return;
                 const int idx = std::clamp(
                     m_selectedIncomingIdx, 0,
                     static_cast<int>(m_friendsSnap.incoming.size()) - 1);
                 const auto req = m_friendsSnap.incoming[static_cast<size_t>(idx)];
                 m_accountBusy = true;
                 online->Friends().RejectRequest(
                     req.userId,
                     [this, alive = m_alive, req](bool ok, std::string,
                                                  Online::OnlineNotice) {
                       if (!*alive) return;
                       m_accountBusy = false;
                       if (ok) {
                         m_accountFeedback = "Declined @" + req.handle;
                         RefreshFriends();
                       }
                       m_accountNeedsRebuild = true;
                     });
               }});
        }

        if (!m_friendsSnap.friends.empty()) {
          m_items.push_back(
              {"Selected friend",
               "Use Left/Right to choose a friend to remove or block.",
               ItemKind::Stepper,
               -1,
               false,
               [] { return true; },
               [this] {
                 if (m_friendsSnap.friends.empty()) return std::string("None");
                 const int idx = std::clamp(
                     m_selectedFriendIdx, 0,
                     static_cast<int>(m_friendsSnap.friends.size()) - 1);
                 return "@" + m_friendsSnap.friends[static_cast<size_t>(idx)].handle;
               },
               nullptr,
               [this](int dir) {
                 if (m_friendsSnap.friends.empty()) return;
                 m_selectedFriendIdx = CycleEnum(
                     m_selectedFriendIdx,
                     static_cast<int>(m_friendsSnap.friends.size()), dir);
               },
               [this] {
                 if (m_friendsSnap.friends.empty()) return;
                 m_selectedFriendIdx = CycleEnum(
                     m_selectedFriendIdx,
                     static_cast<int>(m_friendsSnap.friends.size()), 1);
               }});

          m_items.push_back(
              {"Remove friend",
               "Remove the selected friend from your friends list.",
               ItemKind::ActionConfirm,
               -1,
               false,
               [this] { return !m_accountBusy && !m_friendsSnap.friends.empty(); },
               [] { return std::string("Remove"); },
               nullptr,
               nullptr,
               [this, online] {
                 if (!online || m_accountBusy || m_friendsSnap.friends.empty()) return;
                 if (m_armedConfirmKey != "remove_friend") {
                   m_armedConfirmKey = "remove_friend";
                   m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                   return;
                 }
                 m_armedConfirmKey.clear();
                 const int idx = std::clamp(
                     m_selectedFriendIdx, 0,
                     static_cast<int>(m_friendsSnap.friends.size()) - 1);
                 const auto target = m_friendsSnap.friends[static_cast<size_t>(idx)];
                 m_accountBusy = true;
                 online->Friends().RemoveFriend(
                     target.userId,
                     [this, alive = m_alive, target](bool ok, std::string,
                                                     Online::OnlineNotice) {
                       if (!*alive) return;
                       m_accountBusy = false;
                       if (ok) {
                         m_accountFeedback = "Removed @" + target.handle;
                         RefreshFriends();
                       }
                       m_accountNeedsRebuild = true;
                     });
               }});

          m_items.push_back(
              {"Block player",
               "Block the selected friend and hide them from searches/requests.",
               ItemKind::ActionConfirm,
               -1,
               false,
               [this] { return !m_accountBusy && !m_friendsSnap.friends.empty(); },
               [] { return std::string("Block"); },
               nullptr,
               nullptr,
               [this, online] {
                 if (!online || m_accountBusy || m_friendsSnap.friends.empty()) return;
                 if (m_armedConfirmKey != "block_friend") {
                   m_armedConfirmKey = "block_friend";
                   m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                   return;
                 }
                 m_armedConfirmKey.clear();
                 const int idx = std::clamp(
                     m_selectedFriendIdx, 0,
                     static_cast<int>(m_friendsSnap.friends.size()) - 1);
                 const auto target = m_friendsSnap.friends[static_cast<size_t>(idx)];
                 m_accountBusy = true;
                 online->Friends().BlockUser(
                     target.userId,
                     [this, alive = m_alive, target](bool ok, std::string,
                                                     Online::OnlineNotice) {
                       if (!*alive) return;
                       m_accountBusy = false;
                       if (ok) {
                         m_accountFeedback = "Blocked @" + target.handle;
                         RefreshFriends();
                       }
                       m_accountNeedsRebuild = true;
                     });
               },
               [] { return Theme::Cherry; }});
        }
      }

      if (authed && group(AccountGroup::Devices, "Devices",
                          "Review where you are signed in and sign out a device.",
                          ICON_FA_PHONE, "Manage")) {
        m_items.push_back(
            {"Refresh devices",
             "Fetch the list of devices linked to your account.",
             ItemKind::Action,
             -1,
             false,
             [this] { return !m_devicesLoading; },
             [this] {
               return m_devicesLoading
                          ? std::string("Refreshing...")
                          : (std::to_string(m_devices.size()) + " linked");
             },
             nullptr,
             nullptr,
             [this] { RefreshAccountDevices(); }});

        m_items.push_back(
            {"Linked device",
             "Choose which device to sign out.",
             ItemKind::Stepper,
             -1,
             false,
             [this] { return !m_devices.empty(); },
             [this] {
               if (m_devices.empty()) {
                 return std::string("None loaded (refresh)");
               }
               const int idx = std::clamp(
                   m_selectedDeviceIdx, 0,
                   static_cast<int>(m_devices.size()) - 1);
               const auto &d = m_devices[static_cast<size_t>(idx)];
               std::string tag = d.deviceName;
               if (!d.platform.empty()) {
                 tag += " (" + d.platform + ")";
               }
               if (d.isCurrent) {
                 tag += " [Current]";
               } else if (d.revokedAtMs.has_value()) {
                 tag += " [Revoked]";
               }
               return tag;
             },
             nullptr,
             [this](int dir) {
               if (m_devices.empty()) {
                 return;
               }
               m_armedConfirmKey.clear();
               m_selectedDeviceIdx = CycleEnum(
                   m_selectedDeviceIdx, static_cast<int>(m_devices.size()), dir);
             },
             [this] {
               if (m_devices.empty()) {
                 return;
               }
               m_armedConfirmKey.clear();
               m_selectedDeviceIdx = CycleEnum(
                   m_selectedDeviceIdx, static_cast<int>(m_devices.size()), 1);
             }});

        m_items.push_back(
            {"Sign out device",
             "Revoke this device's online access. Local saves stay intact.",
             ItemKind::ActionConfirm,
             -1,
             false,
             [this] {
               if (m_devices.empty() || m_accountBusy) {
                 return false;
               }
               const int idx = std::clamp(
                   m_selectedDeviceIdx, 0,
                   static_cast<int>(m_devices.size()) - 1);
               return !m_devices[static_cast<size_t>(idx)].revokedAtMs.has_value();
             },
             [this] {
               if (m_devices.empty()) {
                 return std::string("No device selected");
               }
               const int idx = std::clamp(
                   m_selectedDeviceIdx, 0,
                   static_cast<int>(m_devices.size()) - 1);
               const auto &d = m_devices[static_cast<size_t>(idx)];
               if (d.revokedAtMs.has_value()) {
                 return std::string("Already revoked");
               }
               return d.isCurrent ? std::string("This device")
                                  : std::string("Sign out");
             },
             nullptr,
             nullptr,
             [this, online] {
               if (!online || m_devices.empty() || m_accountBusy) {
                 return;
               }
               if (m_armedConfirmKey != "revoke_device") {
                 m_armedConfirmKey = "revoke_device";
                 m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                 return;
               }
               m_armedConfirmKey.clear();
               const int idx = std::clamp(
                   m_selectedDeviceIdx, 0,
                   static_cast<int>(m_devices.size()) - 1);
               const auto target = m_devices[static_cast<size_t>(idx)];
               m_accountBusy = true;
               m_accountFeedback = "Revoking " + target.deviceName + "...";
               m_accountNeedsRebuild = true;
               online->Auth().RevokeDevice(
                   target.id,
                   [this, alive = m_alive, target](bool ok,
                                                   Online::OnlineNotice notice) {
                     if (!*alive) {
                       return;
                     }
                     m_accountBusy = false;
                     if (ok) {
                       m_accountFeedback = "Revoked " + target.deviceName;
                       if (target.isCurrent) {
                         m_devices.clear();
                         m_selectedDeviceIdx = 0;
                       } else {
                         RefreshAccountDevices();
                       }
                       m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                     } else {
                       m_accountFeedback =
                           notice.message.empty() ? "Failed to revoke device"
                                                  : notice.message;
                       m_app->GetAudioManager()->Play(SFX_ID::Error);
                     }
                     m_accountNeedsRebuild = true;
                   });
             }});
      }
    }

    if (authed && group(AccountGroup::Manage, "Account settings",
                        "Sign out or delete your online account.", ICON_FA_COG, "Manage")) {
      m_items.push_back(
          {"Sign out",
           "Sign out on this device. Local saves stay here.",
           ItemKind::ActionConfirm,
           -1,
           false,
           [this] { return !m_accountBusy; },
           [] { return std::string("Sign out"); },
           nullptr,
           nullptr,
           [this, online] {
             if (!online || m_accountBusy) {
               return;
             }
             if (m_armedConfirmKey != "sign_out") {
               m_armedConfirmKey = "sign_out";
               m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
               return;
             }
             m_armedConfirmKey.clear();
             m_accountBusy = true;
             m_accountFeedback = "Signing out...";
             m_accountNeedsRebuild = true;
             online->Auth().SignOut(
                 [this, alive = m_alive](bool, Online::OnlineNotice) {
                   if (!*alive) {
                     return;
                   }
                   m_accountBusy = false;
                   m_devices.clear();
                   m_selectedDeviceIdx = 0;
                   m_accountFeedback = "Signed out";
                   m_accountNeedsRebuild = true;
                   m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                 });
           }});

      if (configured) {
        m_items.push_back(
            {"Delete account",
             user && user->isGuest
                 ? "Erase guest cloud saves. Local saves and ranked scores with your nickname stay."
                 : "Permanently delete your online account and cloud data. Local saves stay.",
             ItemKind::ActionConfirm,
             -1,
             false,
             [this] { return !m_accountBusy; },
             [] { return std::string("Delete permanently"); },
             nullptr,
             nullptr,
             [this, online] {
               if (!online || m_accountBusy) {
                 return;
               }
               if (m_armedConfirmKey != "delete_account") {
                 m_armedConfirmKey = "delete_account";
                 m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                 return;
               }
               m_armedConfirmKey.clear();
               m_accountBusy = true;
               m_accountFeedback = "Deleting account...";
               m_accountNeedsRebuild = true;
               online->Auth().DeleteAccount(
                   [this, alive = m_alive](bool ok,
                                           Online::OnlineNotice notice) {
                     if (!*alive) {
                       return;
                     }
                     m_accountBusy = false;
                     if (ok) {
                       m_devices.clear();
                       m_selectedDeviceIdx = 0;
                       m_accountFeedback = "Account deleted";
                       m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                     } else {
                       m_accountFeedback =
                           notice.message.empty() ? "Account deletion failed"
                                                  : notice.message;
                       m_app->GetAudioManager()->Play(SFX_ID::Error);
                     }
                     m_accountNeedsRebuild = true;
                   });
             },
             [] { return Theme::Cherry; }});
      }
    }
    break;
  }

  case Category::SavesReset: {
    m_items.push_back(
        {"Open saves folder",
         "Reveal profile.tsav, winter.tsav, high scores, and replay files in Finder.",
         ItemKind::Action, -1, false, [] { return true; },
         [] { return std::string("Open folder"); }, nullptr, nullptr,
         [this] { OpenSaveDirectory(); }});
    m_items.push_back(
        {"Reset high scores",
         "Clear all solo records across Marathon, Sprint, Ultra, Zen, and Daily.",
         ItemKind::ActionConfirm, -1, false, [] { return true; },
         [] { return std::string("Clear records"); }, nullptr, nullptr,
         [this] {
           if (m_armedConfirmKey != "reset_scores") {
             m_armedConfirmKey = "reset_scores";
             m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
             return;
           }
           m_armedConfirmKey.clear();
           m_app->GetAudioManager()->Play(
               m_app->ClearHighScores() ? SFX_ID::MenuSelect : SFX_ID::Error);
         }});
    m_items.push_back(
        {"Clear accumulated snow",
         "Sweep floor, ledge, and board rim drifts back to clean baseline.",
         ItemKind::ActionConfirm, -1, false, [] { return true; },
         [] { return std::string("Sweep drifts"); }, nullptr, nullptr,
         [this] {
           if (m_armedConfirmKey != "reset_snow") {
             m_armedConfirmKey = "reset_snow";
             m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
             return;
           }
           m_armedConfirmKey.clear();
           m_app->ResetWinterWorld(Application::WinterResetScope::Snow);
           m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
         }});
    m_items.push_back(
        {"Remove all snowmen",
         "Dismantle player-built snowmen cleanly while keeping unlocked accessories.",
         ItemKind::ActionConfirm, -1, false, [] { return true; },
         [] { return std::string("Remove snowmen"); }, nullptr, nullptr,
         [this] {
           if (m_armedConfirmKey != "reset_snowmen") {
             m_armedConfirmKey = "reset_snowmen";
             m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
             return;
           }
           m_armedConfirmKey.clear();
           m_app->ResetWinterWorld(Application::WinterResetScope::Snowmen);
           m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
         }});
    m_items.push_back(
        {"Reset winter world",
         "Erase winter.tsav snow drifts, snowmen, and seasonal world discoveries.",
         ItemKind::ActionConfirm, -1, false, [] { return true; },
         [] { return std::string("Full winter reset"); }, nullptr, nullptr,
         [this] {
           if (m_armedConfirmKey != "reset_winter") {
             m_armedConfirmKey = "reset_winter";
             m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
             return;
           }
           m_armedConfirmKey.clear();
           m_app->ResetWinterWorld(Application::WinterResetScope::All);
           m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
         }});
    break;
  }

  case Category::Count:
    break;
  }
}

void SettingsState::ResetCurrentCategory() {
  auto &s = m_app->profile.settings;
  const Settings defaults;
  switch (m_category) {
  case Category::Gameplay:
    // Gameplay resets leave the shared account nickname intact.
    s.showGhost = defaults.showGhost;
    s.showDropTrail = defaults.showDropTrail;
    s.showGrid = defaults.showGrid;
    s.palette = defaults.palette;
    s.delay = defaults.delay;
    s.rate = defaults.rate;
    s.sdf = defaults.sdf;
    break;
  case Category::Appearance:
    s.appearance = defaults.appearance;
    s.boardStyle = defaults.boardStyle;
    s.bloom = defaults.bloom;
    s.uiScalePct = defaults.uiScalePct;
    break;
  case Category::Winter:
    s.seasonalMode = defaults.seasonalMode;
    s.snowIntensity = defaults.snowIntensity;
    s.interactiveSnow = defaults.interactiveSnow;
    s.snowAccumulation = defaults.snowAccumulation;
    s.snowplowEnabled = defaults.snowplowEnabled;
    s.decorationsEnabled = defaults.decorationsEnabled;
    s.crystalPieces = defaults.crystalPieces;
    break;
  case Category::Audio:
    s.master = defaults.master;
    s.music = defaults.music;
    s.effects = defaults.effects;
    s.musicMode = defaults.musicMode;
    s.ambienceVol = defaults.ambienceVol;
    s.envSfxVol = defaults.envSfxVol;
    s.spatialAudio = defaults.spatialAudio;
    break;
  case Category::Controls:
    s.players = defaults.players;
    break;
  case Category::Performance:
    s.vsync = defaults.vsync;
    s.fpsCap = defaults.fpsCap;
    s.adaptiveQuality = defaults.adaptiveQuality;
    s.reducedMotion = defaults.reducedMotion;
    s.fullscreen = defaults.fullscreen;
    break;
  case Category::Profile:
    s.avatar = defaults.avatar;
    s.avatarFrame = defaults.avatarFrame;
    break;
  case Category::Account:
    m_useDeviceFlow = false;
    m_accountFeedback.clear();
    break;
  case Category::SavesReset:
  case Category::Count:
    break;
  }
  m_settingsDirty = true;
  m_app->ApplySettings();
  m_app->profile.Save();
  m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
  RebuildChrome();
  RebuildItems();
}

void SettingsState::OpenSaveDirectory() {
  const auto dir = Paths::SaveDir();
  if (dir.empty()) {
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    return;
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  const auto uri = "file://" + dir.generic_string();
  if (!SDL_OpenURL(uri.c_str())) {
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    return;
  }
  m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
}

float SettingsState::RowAreaHeight() const {
  if (m_category == Category::Profile || m_category == Category::Account)
    return m_viewSize.y - 149.f * m_scale;
  return m_viewSize.y;
}

float SettingsState::RowWidth(int) const {
  return m_viewSize.x - 16.f * m_scale;
}

void SettingsState::DrawProfileHeader(const Theme::Canvas &ui) const {
  using namespace Theme;
  const auto &cfg = m_app->profile.settings;
  const float s = m_scale;
  const auto color = Avatar::Color(cfg.avatarFrame);
  const auto c = m_viewOrigin + glm::vec2(m_viewSize.x / 2, m_viewSize.y - 72*s);
  const float left = m_viewOrigin.x;
  ui.Panel(c, {m_viewSize.x - 16*s, 128*s}, s,
           glm::mix(Surface, color, .11f), glm::mix(Edge, color, .68f));
  Avatar::Draw(ui, {left + 79*s, c.y}, 98*s, cfg.avatar, cfg.avatarFrame);
  const float width = m_viewSize.x - 182*s;
  ui.Label("PLAYER PROFILE", {left + 154*s, c.y + 35*s}, 11*s, color, "Default", width, 0);
  ui.Label(m_editingTag ? m_tagDraft : m_app->PlayerNickname(),
           {left + 154*s, c.y}, 23*s, Paper, "Title", width, 0);
  ui.Label(std::string(Avatar::Name(cfg.avatar)) + "   /   " +
           std::string(Avatar::FrameName(cfg.avatarFrame)),
           {left + 154*s, c.y - 34*s}, 13*s, Muted, "Default", width, 0);
}

void SettingsState::DrawAccountHeader(const Theme::Canvas &ui) const {
  using namespace Theme;
  const auto *online = m_app->Online();
  const bool configured = online && online->IsConfigured();
  const float s = m_scale;
  const float w = m_viewSize.x / s;
  const float h = m_viewSize.y / s;
  auto at = [&](float x, float down) {
    return m_viewOrigin + glm::vec2(x, h - down) * s;
  };
  const float mid = w * 0.5f;
  const auto sky = Tint(Blue, 0.5f);
  const auto pending = m_observedPendingOutbox + m_observedPendingUploads;
  const bool paused =
      m_observedOnlineStatus == Online::OnlineStatus::QuotaShed ||
      m_observedSyncPhase == Online::SyncPhase::QuotaShed;
  const bool failed = m_observedOnlineStatus == Online::OnlineStatus::Error ||
                      m_observedSyncPhase == Online::SyncPhase::Error;
  const auto user = online ? online->CurrentUser() : std::nullopt;
  const float left = 142.f;
  ui.Panel(at(mid, 72), {(w - 16) * s, 128 * s}, s,
           glm::mix(Surface, Blue, .09f), glm::mix(Edge, Blue, .38f));
  const auto &cfg = m_app->profile.settings;
  Avatar::Draw(ui, at(76, 72), 92*s, cfg.avatar, cfg.avatarFrame);
  const auto nickname = m_app->PlayerNickname();
  ui.Label(user ? nickname : "Cloud saves", at(left, user ? 30.f : 38.f), 19 * s,
           Paper, "Default", (w - left - 146) * s, 0);
  if (user) {
    const std::string linkedNames = FormatLinkedProviders(user->linkedProviders);
    const std::string sub =
        linkedNames.empty()
            ? ("Friend ID  @" + user->handle)
            : ("Signed in with " + linkedNames + "  ·  @" + user->handle);
    ui.Label(sub, at(left, 57), 11 * s,
             linkedNames.empty() ? Muted : Tint(Lime, 0.72f),
             "Default", (w - left - 146) * s, 0);
    std::string badge = "Linked";
    glm::vec4 badgeColor = sky;
    if (user->linkedProviders.size() == 1) {
      badge = std::string(Online::ProviderDisplayName(user->linkedProviders[0]));
      badgeColor = Lime;
    } else if (!user->linkedProviders.empty()) {
      badge = "Linked";
      badgeColor = Lime;
    } else if (user->isGuest) {
      badge = "Offline";
    }
    ui.Pill(at(w - 78, 38), {102 * s, 24 * s}, badge, s, badgeColor);
  }
  std::string status = "Ready to sync";
  glm::vec4 color = sky;
  if (!configured) {
    status = "Playing offline";
  } else if (m_observedPendingOAuth) {
    status = "Finish signing in";
  } else if (paused) {
    status = "Sync paused. Try again later.";
    color = HolidayGold;
  } else if (m_observedConflictCount ||
             m_observedSyncPhase == Online::SyncPhase::Conflict) {
    status = "Choose which save to keep below";
    color = HolidayGold;
  } else if (m_observedSyncing ||
             m_observedSyncPhase == Online::SyncPhase::Syncing) {
    status = "Saving to the cloud...";
  } else if (failed) {
    status = "Couldn't connect. Try again.";
    color = HolidayGold;
  } else if (!m_observedAuth) {
    status = "Sign in to sync your progress";
  } else if (m_observedSyncPhase == Online::SyncPhase::Offline) {
    status = "Offline. Saving on this device.";
    color = HolidayGold;
  } else if (pending) {
    status =
        std::to_string(pending) +
        (pending == 1 ? " change waiting to sync" : " changes waiting to sync");
  } else if (m_observedSyncPhase == Online::SyncPhase::Synced) {
    status = "Cloud saves up to date";
    color = Lime;
  }
  ui.Label(status, at(left, user ? 87.f : 73.f), 14 * s, color, "Default", (w - left - 28) * s,
           0);
  std::string detail = "Your progress is saved on this device.";
  if (m_observedAuth && m_observedLastSyncMs > 0) {
    detail = "Last synced " + FormatSyncTimestamp(m_observedLastSyncMs);
  }
  if (!m_accountFeedback.empty() && m_feedbackTime > 0)
    detail = m_accountFeedback;
  ui.Label(detail, at(left, user ? 113.f : 103.f), 12 * s, Muted, "Default", (w - left - 28) * s,
           0);
}

float SettingsState::MaxScroll() const {
  if (m_items.empty()) {
    return 0.0f;
  }
  const float totalH =
      static_cast<float>(m_items.size()) * m_rowHeight +
      static_cast<float>(std::max(0, static_cast<int>(m_items.size()) - 1)) *
          m_rowGap +
      16.0f * m_scale;
  return std::max(0.0f, totalH - RowAreaHeight());
}

glm::vec2 SettingsState::RowCenter(int idx) const {
  const int cat = static_cast<int>(m_category);
  const float topY = m_viewOrigin.y + RowAreaHeight() - 8.0f * m_scale + m_scrollY[cat];
  const float y =
      topY - m_rowHeight * 0.5f - static_cast<float>(idx) * (m_rowHeight + m_rowGap);
  return {m_viewOrigin.x + m_viewSize.x * 0.5f, y};
}

void SettingsState::EnsureRowVisible(int idx) {
  if (m_items.empty()) {
    return;
  }
  const int cat = static_cast<int>(m_category);
  const float pitch = m_rowHeight + m_rowGap;
  const float rowTop = static_cast<float>(idx) * pitch;
  const float rowBottom = rowTop + m_rowHeight + 12.0f * m_scale;
  if (rowTop < m_targetScrollY[cat]) {
    m_targetScrollY[cat] = std::max(0.0f, rowTop);
  } else if (rowBottom > m_targetScrollY[cat] + RowAreaHeight()) {
    m_targetScrollY[cat] =
        std::min(MaxScroll(), rowBottom - RowAreaHeight());
  }
}

void SettingsState::AdjustCurrentRow(int dir) {
  const int cat = static_cast<int>(m_category);
  if (m_items.empty()) {
    return;
  }
  const int idx = std::clamp(m_rowIndex[cat], 0, static_cast<int>(m_items.size()) - 1);
  const auto &item = m_items[static_cast<size_t>(idx)];
  if (item.isEnabled && !item.isEnabled()) {
    return;
  }
  if (item.adjust) {
    item.adjust(dir);
    m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  }
}

void SettingsState::ActivateCurrentRow() {
  const int cat = static_cast<int>(m_category);
  if (m_items.empty()) {
    return;
  }
  const int idx = std::clamp(m_rowIndex[cat], 0, static_cast<int>(m_items.size()) - 1);
  // An action may replace the current page and its items.
  const auto item = m_items[static_cast<size_t>(idx)];
  if (item.isEnabled && !item.isEnabled()) {
    m_app->GetAudioManager()->Play(SFX_ID::HoldFail);
    return;
  }
  if (item.activate) {
    if (m_category == Category::Account && item.kind != ItemKind::ActionConfirm &&
        item.kind != ItemKind::PrimaryAction) m_armedConfirmKey.clear();
    item.activate();
    if (item.kind != ItemKind::ActionConfirm && item.kind != ItemKind::KeyBind &&
        item.kind != ItemKind::TagEdit) {
      m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
    }
  } else if (item.adjust) {
    item.adjust(1);
    m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  }
}

void SettingsState::TextInput(const char *text) {
  if (m_editingFriendHandle) {
    for (; *text && m_friendHandleDraft.size() < 32; ++text) {
      const unsigned char uc = static_cast<unsigned char>(*text);
      if ((uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z') ||
          (uc >= '0' && uc <= '9') || uc == '_' || uc == '-') {
        m_friendHandleDraft.push_back(static_cast<char>(uc));
      }
    }
    return;
  }
  if (!m_editingTag) {
    return;
  }
  HighScoreManager::AppendTagInput(m_tagDraft, text);
}

void SettingsState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  const int cat = static_cast<int>(m_category);

  if ((m_editingTag || m_editingFriendHandle) &&
      input->IsKeyJustPressed(SDL_SCANCODE_V) &&
      (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
    if (auto *clipboard = SDL_GetClipboardText()) {
      TextInput(clipboard);
      SDL_free(clipboard);
    }
  }

  if (m_editingFriendHandle) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) &&
        !m_friendHandleDraft.empty()) {
      m_friendHandleDraft.pop_back();
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_RETURN)) {
      ActivateCurrentRow();
    }
    return;
  }

  if (m_editingTag) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) &&
        !m_tagDraft.empty()) {
      m_tagDraft.pop_back();
    }
    if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
      Back();
      return;
    }
    const bool clicked = input->IsMouseButtonJustPressed(MouseButtons::LEFT);
    if (clicked) {
      const auto mouse = input->GetMousePositionInFramebuffer(
          app->GetWindowDimensions(), app->GetFramebufferDimensions());
      if (m_footerButtons.back().IsHovered(mouse)) {
        Back();
        return;
      }
      const int idx = m_rowIndex[cat];
      const auto delta = glm::abs(mouse - RowCenter(idx));
      if (delta.x > RowWidth(idx) * .5f || delta.y > m_rowHeight * .5f)
        return;
    }
    if (clicked || input->IsKeyJustPressed(SDL_SCANCODE_RETURN) ||
        input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_SOUTH)) {
      if (!Profile::ValidNickname(m_tagDraft)) {
        app->GetAudioManager()->Play(SFX_ID::Error);
        return;
      }
      app->profile.settings.playerName =
          HighScoreManager::SanitizeTag(m_tagDraft);
      m_editingTag = false;
      m_settingsDirty = true;
      SDL_StopTextInput(app->GetWindow());
      app->profile.Save();
      if (auto *online = app->Online()) {
        online->Sync().NotifySettingsSaved(app->profile.settings, false);
      }
      app->GetAudioManager()->Play(SFX_ID::MenuSelect);
    }
    return;
  }

  if (m_capture && m_category == SettingsUI::Category::Controls) {
    const int idx = std::clamp(m_rowIndex[cat], 0,
                               static_cast<int>(m_items.size()) - 1);
    const int act = m_items[static_cast<size_t>(idx)].keyActionIndex;
    if (act >= 0) {
      if (int k = input->LastKey(); k >= 0) {
        if (k == SDL_SCANCODE_ESCAPE) {
          m_capture = false;
          return;
        }
        auto before = app->profile.settings.players;
        app->profile.settings.Bind(m_controlsPlayer, static_cast<size_t>(act), k,
                                   false);
        if (app->profile.settings.players[m_controlsPlayer].keys !=
            before[m_controlsPlayer].keys) {
          m_capture = false;
          m_settingsDirty = true;
          app->profile.Save();
          if (auto *online = app->Online()) {
            online->Sync().NotifySettingsSaved(app->profile.settings, false);
          }
          app->GetAudioManager()->Play(SFX_ID::MenuSelect);
        } else {
          app->GetAudioManager()->Play(SFX_ID::Error);
        }
      } else if (int b = input->LastButton(m_controlsPlayer); b >= 0) {
        if (b == SDL_GAMEPAD_BUTTON_EAST) {
          m_capture = false;
          return;
        }
        app->profile.settings.Bind(m_controlsPlayer, static_cast<size_t>(act), b,
                                   true);
        m_capture = false;
        m_settingsDirty = true;
        app->profile.Save();
        if (auto *online = app->Online()) {
          online->Sync().NotifySettingsSaved(app->profile.settings, false);
        }
        app->GetAudioManager()->Play(SFX_ID::MenuSelect);
      }
      return;
    }
  }

  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    if (!Back()) {
      app->GetStateManager()->PopState();
    }
    return;
  }

  // Bumper / shoulder shortcuts cycle categories cleanly from anywhere.
  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) {
    SwitchCategory(static_cast<SettingsUI::Category>(CycleEnum(cat, kCatCount, -1)));
    return;
  }
  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) {
    SwitchCategory(static_cast<SettingsUI::Category>(CycleEnum(cat, kCatCount, 1)));
    return;
  }

  // Mouse interaction (only active when mouse moved or clicked)
  const glm::vec2 win = app->GetWindowDimensions();
  const glm::vec2 fb = app->GetFramebufferDimensions();
  const glm::vec2 mouse = input->GetMousePositionInFramebuffer(win, fb);
  if (std::abs(input->WheelDeltaY()) > 0.01f &&
      mouse.x >= m_viewOrigin.x && mouse.x <= m_viewOrigin.x + m_viewSize.x &&
      mouse.y >= m_viewOrigin.y && mouse.y <= m_viewOrigin.y + RowAreaHeight()) {
    m_targetScrollY[cat] =
        std::clamp(m_targetScrollY[cat] - input->WheelDeltaY() * 38.f * m_scale,
                   0.0f, MaxScroll());
  }

  if (input->MouseMoved() || input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
    for (int i = 0; i < kCatCount; ++i) {
      if (m_tabButtons[static_cast<size_t>(i)].IsHovered(mouse)) {
        m_zone = FocusZone::Tabs;
        if (input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
          SwitchCategory(static_cast<SettingsUI::Category>(i));
          m_zone = FocusZone::Content;
          return;
        }
      }
    }
    for (size_t i = 0; i < m_footerButtons.size(); ++i) {
      if (m_footerButtons[i].IsHovered(mouse)) {
        m_zone = FocusZone::Footer;
        m_footerIndex = static_cast<int>(i);
        if (input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
          m_footerButtons[i].onClick();
          return;
        }
      }
    }
    if (mouse.x >= m_viewOrigin.x && mouse.x <= m_viewOrigin.x + m_viewSize.x &&
        mouse.y >= m_viewOrigin.y && mouse.y <= m_viewOrigin.y + RowAreaHeight()) {
      for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        const glm::vec2 rc = RowCenter(i);
        const glm::vec2 rs{RowWidth(i), m_rowHeight};
        if (std::abs(mouse.x - rc.x) <= rs.x * 0.5f &&
            std::abs(mouse.y - rc.y) <= rs.y * 0.5f) {
          m_zone = FocusZone::Content;
          if (m_category == Category::Account && m_rowIndex[cat] != i) m_armedConfirmKey.clear();
          m_rowIndex[cat] = i;
          if (input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
            const auto &it = m_items[static_cast<size_t>(i)];
            if (it.kind == ItemKind::Portrait || it.kind == ItemKind::FrameColor) {
              const auto &cfg = app->profile.settings;
              const bool portrait = it.kind == ItemKind::Portrait;
              const int count = portrait ? Settings::kAvatarCount : Settings::kFrameCount;
              const int current = portrait ? cfg.avatar : cfg.avatarFrame;
              const int choice = std::clamp(static_cast<int>(
                  ((mouse.x - rc.x) / rs.x + .5f) * float(count)), 0, count - 1);
              AdjustCurrentRow(choice - current);
              return;
            }
            if (it.kind == SettingsUI::ItemKind::Meter &&
                mouse.x > rc.x) {
              // Allow direct click-set on meter bar.
              const float barRight = rc.x + rs.x * 0.5f - 124.f * m_scale;
              const float barLeft = barRight - 138.f * m_scale;
              if (mouse.x >= barLeft - 12.f * m_scale &&
                  mouse.x <= barRight + 12.f * m_scale) {
                const float frac =
                    std::clamp((mouse.x - barLeft) / (138.f * m_scale), 0.f, 1.f);
                const int target = static_cast<int>(std::lround(frac * 10.f));
                const int cur = static_cast<int>(std::lround(it.meterFraction() * 10.f));
                if (target != cur && it.adjust) {
                  it.adjust(target - cur);
                  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                  return;
                }
              }
            }
            ActivateCurrentRow();
            return;
          }
          break;
        }
      }
    }
  }

  const bool up = input->IsKeyJustPressed(SDL_SCANCODE_UP) ||
                  input->IsKeyJustPressed(SDL_SCANCODE_W) ||
                  input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_UP);
  const bool down =
      input->IsKeyJustPressed(SDL_SCANCODE_DOWN) ||
      input->IsKeyJustPressed(SDL_SCANCODE_S) ||
      input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
  const bool left =
      input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
      input->IsKeyJustPressed(SDL_SCANCODE_A) ||
      input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
  const bool right =
      input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
      input->IsKeyJustPressed(SDL_SCANCODE_D) ||
      input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
  const bool submit =
      input->IsKeyJustPressed(SDL_SCANCODE_RETURN) ||
      input->IsKeyJustPressed(SDL_SCANCODE_SPACE) ||
      input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_SOUTH);

  if (m_zone == FocusZone::Tabs) {
    if ((m_wide && up) || (!m_wide && left)) {
      SwitchCategory(static_cast<SettingsUI::Category>(CycleEnum(cat, kCatCount, -1)));
    } else if ((m_wide && down) || (!m_wide && right)) {
      SwitchCategory(static_cast<SettingsUI::Category>(CycleEnum(cat, kCatCount, 1)));
    } else if ((m_wide && right) || (!m_wide && down) || submit) {
      m_zone = FocusZone::Content;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    }
    return;
  }

  if (m_zone == FocusZone::Footer) {
    if ((left || right) && m_footerButtons.size() > 1) {
      m_footerIndex = 1 - m_footerIndex;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    } else if (up) {
      m_zone = FocusZone::Content;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    } else if (submit) {
      m_footerButtons[static_cast<size_t>(m_footerIndex)].onClick();
    }
    return;
  }

  // FocusZone::Content
  if (up) {
    if (m_rowIndex[cat] > 0) {
      --m_rowIndex[cat];
      EnsureRowVisible(m_rowIndex[cat]);
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    } else {
      m_zone = FocusZone::Tabs;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    }
    m_armedConfirmKey.clear();
  } else if (down) {
    if (m_rowIndex[cat] + 1 < static_cast<int>(m_items.size())) {
      ++m_rowIndex[cat];
      EnsureRowVisible(m_rowIndex[cat]);
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    } else {
      m_zone = FocusZone::Footer;
      m_footerIndex = static_cast<int>(m_footerButtons.size()) - 1;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    }
    m_armedConfirmKey.clear();
  } else if (left && m_items.empty()) {
    m_zone = FocusZone::Tabs;
  } else if ((left || right) && !m_items.empty()) {
    const auto &curItem =
        m_items[static_cast<size_t>(std::clamp(m_rowIndex[cat], 0,
                                               static_cast<int>(m_items.size()) - 1))];
    if (curItem.adjust) {
      AdjustCurrentRow(right ? 1 : -1);
    } else if (m_wide && left) {
      m_armedConfirmKey.clear();
      m_zone = FocusZone::Tabs;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    }
  } else if (submit && m_items.empty()) {
    m_zone = FocusZone::Footer;
  } else if (submit) {
    ActivateCurrentRow();
  }
}

void SettingsState::Update(Application *app, float dt) {
  if (m_category == Category::Performance && dt > 0.f &&
      !(SDL_GetWindowFlags(app->GetWindow()) &
        (SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED | SDL_WINDOW_MINIMIZED))) {
    m_sampleSeconds += dt;
    ++m_sampleFrames;
    if (m_sampleSeconds >= .5f) {
      m_measuredFrameMs = m_sampleSeconds * 1000.f / static_cast<float>(m_sampleFrames);
      m_sampleSeconds = 0.f;
      m_sampleFrames = 0;
    }
  } else {
    m_sampleSeconds = m_measuredFrameMs = 0.f;
    m_sampleFrames = 0;
  }
  m_feedbackTime = std::max(0.f, m_feedbackTime - dt);
  if (m_accountNeedsRebuild && !m_accountFeedback.empty()) m_feedbackTime = 4.f;
  if (m_feedbackTime == 0.f && !m_accountBusy) m_accountFeedback.clear();
  if (SyncObservedOnlineState() || m_accountNeedsRebuild) {
    m_accountNeedsRebuild = false;
    if (m_category == Category::Account) {
      RebuildAccountPreservingSelection();
    }
  }
  const int cat = static_cast<int>(m_category);
  const float maxS = MaxScroll();
  m_targetScrollY[cat] = std::clamp(m_targetScrollY[cat], 0.0f, maxS);
  if (Theme::ReducedMotion) {
    m_scrollY[cat] = m_targetScrollY[cat];
  } else {
    m_scrollY[cat] +=
        (m_targetScrollY[cat] - m_scrollY[cat]) * std::clamp(dt * 14.0f, 0.0f, 1.0f);
  }

  for (size_t i = 0; i < m_tabButtons.size(); ++i) {
    const bool sel = (static_cast<int>(i) == cat);
    m_tabButtons[i].Update(dt, sel);
  }
  for (size_t i = 0; i < m_footerButtons.size(); ++i) {
    const bool sel =
        (m_zone == FocusZone::Footer && static_cast<int>(i) == m_footerIndex);
    m_footerButtons[i].Update(dt, sel);
  }
}

bool SettingsState::SyncObservedOnlineState() {
  Online::OnlineClient *online = m_app ? m_app->Online() : nullptr;
  const Online::OnlineStatus nextStatus =
      online ? online->Status() : Online::OnlineStatus::Offline;
  const bool nextAuth = online && online->IsAuthenticated();
  const auto pending = online ? online->PendingOAuth() : std::nullopt;
  const bool nextPending = pending.has_value();
  const bool nextPendingDevice = pending && pending->isDeviceFlow;
  const std::string nextPendingCode = pending ? pending->userCode : std::string{};
  const auto user = online ? online->CurrentUser() : std::nullopt;
  const std::string nextUserId = user ? user->id : std::string{};
  const std::string nextUserHandle = user ? user->handle : std::string{};
  const bool nextIsGuest = user ? user->isGuest : true;
  const std::vector<Online::OAuthProvider> nextLinkedProviders =
      user ? user->linkedProviders : std::vector<Online::OAuthProvider>{};
  const auto err = online ? online->LastError() : std::nullopt;
  const std::string nextErrMsg = err ? err->message : std::string{};
  const auto sync =
      online ? online->SyncStatus() : Online::SyncStatusSummary{};
  const size_t nextConflicts =
      online ? std::max(sync.conflictCount, online->PendingConflicts().size())
             : 0;

  const bool changed =
      nextStatus != m_observedOnlineStatus || nextAuth != m_observedAuth ||
      nextPending != m_observedPendingOAuth ||
      nextPendingDevice != m_observedPendingDeviceFlow ||
      nextPendingCode != m_observedPendingCode ||
      nextUserId != m_observedUserId ||
      nextUserHandle != m_observedUserHandle ||
      nextIsGuest != m_observedIsGuest ||
      nextLinkedProviders != m_observedLinkedProviders ||
      nextErrMsg != m_observedErrorMsg ||
      sync.phase != m_observedSyncPhase || sync.syncing != m_observedSyncing ||
      sync.lastSyncUnixMs != m_observedLastSyncMs ||
      sync.pendingOutboxCount != m_observedPendingOutbox ||
      sync.pendingUploadCount != m_observedPendingUploads ||
      nextConflicts != m_observedConflictCount;

  if (!changed) {
    return false;
  }

  const bool becameAuthed = !m_observedAuth && nextAuth;
  const bool signedOut = m_observedAuth && !nextAuth;

  m_observedOnlineStatus = nextStatus;
  m_observedAuth = nextAuth;
  m_observedPendingOAuth = nextPending;
  m_observedPendingDeviceFlow = nextPendingDevice;
  m_observedPendingCode = nextPendingCode;
  m_observedUserId = nextUserId;
  m_observedUserHandle = nextUserHandle;
  m_observedIsGuest = nextIsGuest;
  m_observedLinkedProviders = nextLinkedProviders;
  m_observedErrorMsg = nextErrMsg;
  m_observedSyncPhase = sync.phase;
  m_observedSyncing = sync.syncing;
  m_observedLastSyncMs = sync.lastSyncUnixMs;
  m_observedPendingOutbox = sync.pendingOutboxCount;
  m_observedPendingUploads = sync.pendingUploadCount;
  m_observedConflictCount = nextConflicts;

  if (signedOut && m_category == Category::Account && m_editingTag) {
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  if (signedOut || becameAuthed) {
    if (m_editingFriendHandle) {
      m_editingFriendHandle = false;
      SDL_StopTextInput(m_app->GetWindow());
    }
    m_friendHandleDraft.clear();
    m_accountGroup = AccountGroup::None;
    if (m_category == Category::Account) m_armedConfirmKey.clear();
    m_friendsSnap = {};
    m_selectedFriendIdx = m_selectedIncomingIdx = 0;
  }
  if (signedOut) {
    m_devices.clear();
    m_selectedDeviceIdx = 0;
  } else if (becameAuthed && m_category == Category::Account && online &&
             online->IsConfigured()) {
    RefreshFriends();
  }
  return true;
}

void SettingsState::RebuildAccountPreservingSelection() {
  const int cat = static_cast<int>(m_category);
  std::string prevLabel;
  if (!m_items.empty()) {
    const int idx = std::clamp(m_rowIndex[cat], 0,
                               static_cast<int>(m_items.size()) - 1);
    prevLabel = m_items[static_cast<size_t>(idx)].label;
  }

  RebuildItems();

  if (m_items.empty()) {
    m_rowIndex[cat] = 0;
    m_scrollY[cat] = 0.0f;
    m_targetScrollY[cat] = 0.0f;
    return;
  }

  int nextIdx = std::clamp(m_rowIndex[cat], 0,
                           static_cast<int>(m_items.size()) - 1);
  if (!prevLabel.empty()) {
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
      if (m_items[static_cast<size_t>(i)].label == prevLabel) {
        nextIdx = i;
        break;
      }
    }
  }
  m_rowIndex[cat] = nextIdx;
  EnsureRowVisible(nextIdx);
  const float maxS = MaxScroll();
  m_scrollY[cat] = std::clamp(m_scrollY[cat], 0.0f, maxS);
  m_targetScrollY[cat] = std::clamp(m_targetScrollY[cat], 0.0f, maxS);
}

void SettingsState::RefreshAccountDevices() {
  Online::OnlineClient *online = m_app ? m_app->Online() : nullptr;
  if (!online || !online->IsConfigured() || !online->IsAuthenticated() ||
      m_devicesLoading) {
    return;
  }
  m_devicesLoading = true;
  m_accountNeedsRebuild = true;
  online->Auth().ListDevices(
      [this, alive = m_alive](bool ok, std::vector<Online::DeviceInfo> devices,
                              Online::OnlineNotice notice) {
        if (!*alive) {
          return;
        }
        m_devicesLoading = false;
        if (ok) {
          m_devices = std::move(devices);
          if (m_devices.empty()) {
            m_selectedDeviceIdx = 0;
          } else {
            m_selectedDeviceIdx = std::clamp(
                m_selectedDeviceIdx, 0,
                static_cast<int>(m_devices.size()) - 1);
          }
        } else {
          m_accountFeedback =
              notice.message.empty() ? "Failed to refresh devices"
                                     : notice.message;
        }
        m_accountNeedsRebuild = true;
      });
}

void SettingsState::RefreshFriends() {
  Online::OnlineClient *online = m_app ? m_app->Online() : nullptr;
  if (!online || !online->IsConfigured() || !online->IsAuthenticated() ||
      m_friendsLoading) {
    return;
  }
  m_friendsLoading = true;
  m_accountNeedsRebuild = true;
  online->Friends().ListFriends(
      [this, alive = m_alive](bool ok, Online::FriendsSnapshot snap,
                              Online::OnlineNotice notice) {
        if (!*alive) {
          return;
        }
        m_friendsLoading = false;
        if (ok) {
          m_friendsSnap = std::move(snap);
          m_selectedFriendIdx = m_friendsSnap.friends.empty()
                                    ? 0
                                    : std::clamp(m_selectedFriendIdx, 0,
                                                 static_cast<int>(m_friendsSnap.friends.size()) - 1);
          m_selectedIncomingIdx = m_friendsSnap.incoming.empty()
                                      ? 0
                                      : std::clamp(m_selectedIncomingIdx, 0,
                                                   static_cast<int>(m_friendsSnap.incoming.size()) - 1);
        } else {
          m_accountFeedback = notice.message.empty()
                                  ? "Failed to refresh friends"
                                  : notice.message;
        }
        m_accountNeedsRebuild = true;
      });
}

void SettingsState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  const glm::vec2 screen = app->GetFramebufferDimensions();
  const float s = m_scale;
  auto at = [&](float x, float y) {
    return screen * 0.5f + glm::vec2(x, y) * s;
  };
  const int cat = static_cast<int>(m_category);

  Canvas ui{*renderer, *app->GetTextRenderer(),
            RenderUtils::CreateUIProjection(screen)};
  renderer->BeginFrame(ui.projection);
  ui.Background(screen);
  app->RenderWinterBackdrop(screen);
  app->RenderWinterForeground(ui);

  std::string title = "Settings";
  if (m_category == Category::Account) {
    switch (m_accountGroup) {
    case AccountGroup::SignIn: title = "Sign-in options"; break;
    case AccountGroup::Friends: title = "Friends"; break;
    case AccountGroup::Devices: title = "Devices"; break;
    case AccountGroup::Manage: title = "Manage account"; break;
    case AccountGroup::None: break;
    }
  }
  ui.Label(title, at(0.f, m_wide ? 326.f : 374.f), 34.f * s, Paper, "Title", 560*s);
  std::string hint;
  if (m_editingFriendHandle) {
    hint = "Paste a friend ID or type it here. Enter sends a request. Esc cancels.";
  } else if (m_editingTag) {
    hint = Profile::ValidNickname(m_tagDraft)
               ? "Nickname  " + std::to_string(m_tagDraft.size()) +
                     "/20    Enter saves    Esc cancels"
               : "Use a letter or number. YOU is reserved. Esc cancels.";
  } else if (m_capture) {
    hint = "Press any keyboard key or gamepad button   /   Esc cancels";
  } else if (m_category == Category::Account && app->Online() &&
             !m_observedAuth && app->Online()->IsReducedSecurityCredentialStore()) {
    hint = "This device stores your sign-in in a local file because secure storage is unavailable.";
  } else if (!m_items.empty()) {
    const int idx = std::clamp(m_rowIndex[cat], 0,
                               static_cast<int>(m_items.size()) - 1);
    hint = m_items[static_cast<size_t>(idx)].description;
  }
  ui.Label(hint, at(0.f, m_wide ? -264.f : -278.f), 12.5f * s, Muted,
           "Default", m_wide ? 940.f * s : 560.f * s);

  if (m_wide) {
    ui.Panel(m_tabPanelCenter, m_tabPanelSize, s);
  }
  for (size_t i = 0; i < m_tabButtons.size(); ++i) {
    m_tabButtons[i].Render(ui, static_cast<int>(i) == cat);
  }

  const glm::vec2 panelCenter = m_viewOrigin + m_viewSize * 0.5f;
  const glm::vec2 panelSize =
      m_viewSize + glm::vec2(m_wide ? 30.f : 24.f, m_wide ? 26.f : 22.f) * s;
  ui.Panel(panelCenter, panelSize, s);

  // Scissored scrollable settings rows inside viewport
  if (m_category == Category::Account) DrawAccountHeader(ui);
  if (m_category == Category::Profile) DrawProfileHeader(ui);
  renderer->PushScissor(m_viewOrigin, {m_viewSize.x, RowAreaHeight()}, screen.y);
  for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
    const glm::vec2 rc = RowCenter(i);
    if (rc.y + m_rowHeight * 0.5f < m_viewOrigin.y - 4.f ||
        rc.y - m_rowHeight * 0.5f > m_viewOrigin.y + RowAreaHeight() + 4.f) {
      continue;
    }
    const auto &item = m_items[static_cast<size_t>(i)];
    const bool enabled = !item.isEnabled || item.isEnabled();
    const bool selected = (m_zone == FocusZone::Content && m_rowIndex[cat] == i);
    const glm::vec4 accent =
        (m_category == SettingsUI::Category::Winter)
            ? (i % 2 ? Pink : HolidayGold)
            : (i % 3 == 0 ? Lime : (i % 3 == 1 ? Pink : Tint(Blue, 0.45f)));

    bool armed = false;
    if (item.kind == SettingsUI::ItemKind::ActionConfirm && !m_armedConfirmKey.empty()) {
      if ((item.label == "Reset high scores" && m_armedConfirmKey == "reset_scores") ||
          (item.label == "Clear accumulated snow" && m_armedConfirmKey == "reset_snow") ||
          (item.label == "Remove all snowmen" && m_armedConfirmKey == "reset_snowmen") ||
          (item.label == "Reset winter world" && m_armedConfirmKey == "reset_winter") ||
          (item.label == "Sign out device" && m_armedConfirmKey == "revoke_device") ||
          (item.label == "Remove friend" && m_armedConfirmKey == "remove_friend") ||
          (item.label == "Block player" && m_armedConfirmKey == "block_friend") ||
          (item.label == "Sign out" && m_armedConfirmKey == "sign_out") ||
          (item.label == "Delete account" && m_armedConfirmKey == "delete_account")) {
        armed = true;
      }
    }

    if (item.kind == ItemKind::Portrait || item.kind == ItemKind::FrameColor) {
      const bool portrait = item.kind == ItemKind::Portrait;
      const auto &cfg = app->profile.settings;
      const int count = portrait ? Settings::kAvatarCount : Settings::kFrameCount;
      const float width = RowWidth(i);
      const float step = width / float(count);
      ui.Label(item.label, {rc.x - width / 2 + 10*s, rc.y + 30*s}, 12*s,
               selected ? Lime : Muted, "Default", width, 0);
      for (int j = 0; j < count; ++j) {
        const auto pos = rc + glm::vec2((float(j) + .5f) * step - width/2, -12*s);
        if (portrait) {
          Avatar::Draw(ui, pos, 52*s, j, cfg.avatarFrame, cfg.avatar == j);
        } else {
          ui.Panel(pos, {step - 12*s, 38*s}, s, Avatar::Color(j),
                   cfg.avatarFrame == j ? Paper : Edge);
          if (cfg.avatarFrame == j) ui.Icon(ICON_FA_CHECK, pos, 17*s, Ink);
        }
      }
      continue;
    }
    SettingsUI::DrawSettingRow(
        ui, item, rc, {RowWidth(i), m_rowHeight}, s, selected,
        enabled, m_editingTag, m_tagDraft, m_capture, armed, m_controlsPlayer,
        *app, accent);

    // Inline visual swatches on Gameplay -> Block colors & Appearance -> Base theme
    if ((m_category == SettingsUI::Category::Gameplay &&
         item.label == "Block colors") ||
        (m_category == SettingsUI::Category::Appearance &&
         item.label == "Base theme")) {
      const glm::vec2 swCenter{rc.x + 12.f * s, rc.y};
      for (int k = 0; k < 7; ++k) {
        ui.Rect({swCenter.x + static_cast<float>(k - 3) * 14.f * s, swCenter.y},
                glm::vec2(10.f, 15.f) * s, TetrisCell::PieceColor(Color(k)));
      }
    }
  }
  renderer->ClearScissor();

  // Subtle scrollbar indicator when overflowing
  const float maxS = MaxScroll();
  if (maxS > 1.0f) {
    const float trackX = m_viewOrigin.x + m_viewSize.x - 3.f * s;
    const float trackH = RowAreaHeight() - 16.f * s;
    const float thumbH = std::max(
        26.f * s, trackH * (RowAreaHeight() / (RowAreaHeight() + maxS)));
    const float frac = std::clamp(m_scrollY[cat] / maxS, 0.f, 1.f);
    const float thumbY =
        m_viewOrigin.y + RowAreaHeight() - 8.f * s - thumbH * 0.5f -
        frac * (trackH - thumbH);
    ui.Rect({trackX, m_viewOrigin.y + RowAreaHeight() * 0.5f},
            {3.f * s, trackH}, Alpha(Edge, 0.45f));
    ui.Rect({trackX, thumbY}, {4.f * s, thumbH}, Lime);
  }

  for (size_t i = 0; i < m_footerButtons.size(); ++i) {
    const bool sel =
        (m_zone == FocusZone::Footer && static_cast<int>(i) == m_footerIndex);
    m_footerButtons[i].Render(ui, sel);
  }
  renderer->EndFrame();
}

void SettingsState::GatherWinterObstacles(Seasonal::WinterWorld &world) const {
  if (!m_app) {
    return;
  }
  const glm::vec2 screen = m_app->GetFramebufferDimensions();
  const float s = m_scale;
  uint32_t id = 1;
  const glm::vec2 panelCenter = m_viewOrigin + m_viewSize * 0.5f;
  const glm::vec2 panelSize =
      m_viewSize + glm::vec2(m_wide ? 30.f : 24.f, m_wide ? 26.f : 22.f) * s;
  world.RegisterObstacle({panelCenter, panelSize, true, true, false, id++});
  if (m_wide) {
    world.RegisterObstacle(
        {m_tabPanelCenter, m_tabPanelSize, true, true, false, id++});
  } else {
    for (const auto &b : m_tabButtons) {
      world.RegisterObstacle({b.center, b.size, true, true, false, id++});
    }
  }
  for (const auto &b : m_footerButtons) {
    world.RegisterObstacle({b.center, b.size, true, true, false, id++});
  }
  const float halfW = m_wide ? 495.0f * s : 300.0f * s;
  world.ConfigureSceneDecor(Seasonal::DecorSceneKind::MenuSub, screen, halfW);
}
