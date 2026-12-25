#include "SettingsState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "InputManager.h"
#include "Keys.h"
#include "Paths.h"
#include "RenderUtils.h"
#include "Seasonal/SeasonalClock.h"
#include "Seasonal/WinterWorld.h"
#include "TetrisCell.h"
#include <SDL3/SDL_misc.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

using SettingsUI::Category;
using SettingsUI::ItemKind;

namespace {
constexpr std::array kCategoryNames{
    "Gameplay", "Appearance", "Winter",      "Audio",
    "Controls", "Performance", "Saves & Reset"};
constexpr std::array kCategoryIcons{
    ICON_FA_GAMEPAD, ICON_FA_EYE, ICON_FA_STAR, ICON_FA_VOLUME_UP,
    ICON_FA_COG,     ICON_FA_CLOCK, ICON_FA_SAVE};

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
} // namespace

void SettingsState::OnEnter(Application *app) {
  m_app = app;
  RebuildChrome();
  RebuildItems();
}

void SettingsState::OnExit() {
  if (m_editingTag) {
    m_app->profile.settings.playerName =
        HighScoreManager::SanitizeTag(m_tagDraft);
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_app->profile.Save();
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
  return false;
}

void SettingsState::SwitchCategory(SettingsUI::Category next) {
  if (next == m_category) {
    return;
  }
  if (m_editingTag) {
    m_app->profile.settings.playerName =
        HighScoreManager::SanitizeTag(m_tagDraft);
    m_editingTag = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_capture = false;
  m_armedConfirmKey.clear();
  m_category = next;
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  RebuildItems();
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
    const glm::vec2 tabSize = glm::vec2(212.f, 49.f) * s;
    for (int i = 0; i < kCatCount; ++i) {
      const float y = 180.f - static_cast<float>(i) * 58.f;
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
      const int row = i / 4;
      const int col = i % 4;
      const int countInRow = (row == 0) ? 4 : 3;
      const float bw = (row == 0 ? 132.f : 168.f);
      const float gap = 10.f;
      const float totalW =
          static_cast<float>(countInRow) * bw +
          static_cast<float>(countInRow - 1) * gap;
      const float x =
          -totalW * 0.5f + bw * 0.5f + static_cast<float>(col) * (bw + gap);
      const float y = 266.f - static_cast<float>(row) * 44.f;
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

  m_rowHeight = 47.f * s;
  m_rowGap = 9.f * s;

  m_footerButtons.clear();
  const float footY = m_wide ? -316.f : -336.f;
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
  m_footerButtons.emplace_back(
      "Back", at(m_wide ? 136.f : 124.f, footY), glm::vec2(244.f, 48.f) * s,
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
    m_app->ApplySettings();
    m_app->profile.Save();
  };

  auto winterParentOn = [&cfg]() {
    return cfg.seasonalMode != SeasonalMode::Off;
  };

  switch (m_category) {
  case Category::Gameplay: {
    m_items.push_back(
        {"Player name",
         "Displayed on high score boards and saved replays (Enter to edit).",
         ItemKind::TagEdit, -1, false, [] { return true; }, nullptr, nullptr,
         nullptr,
         [this, &cfg] {
           if (m_editingTag) {
             cfg.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
             m_editingTag = false;
             SDL_StopTextInput(m_app->GetWindow());
             m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
             m_app->profile.Save();
           } else {
             m_editingTag = true;
             m_tagDraft = cfg.playerName;
             SDL_StartTextInput(m_app->GetWindow());
             m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
           }
         }});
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
        {"Display telemetry",
         "Detected active display refresh rate and smoothed GPU frame time.",
         ItemKind::InfoReadout, -1, false, [] { return true; },
         [this] {
           const auto &snap = m_app->SeasonalPerf();
           constexpr std::array tierNames{"Ultra", "High", "Medium", "Low"};
           char buf[64]{};
           std::snprintf(buf, sizeof(buf), "%.0f Hz  |  %.2f ms EMA  |  %s",
                         m_app->DetectedDisplayHz(), snap.emaFrameMs,
                         tierNames[std::clamp(int(snap.tier), 0, 3)]);
           return std::string(buf);
         },
         nullptr, nullptr, nullptr});
    m_items.push_back(
        {"VSync",
         "Synchronize swaps with display refresh to eliminate screen tearing (Recommended On).",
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
         "Target display refresh automatically, choose a manual cap, or Unlimited (VSync Off).",
         ItemKind::Stepper, -1, false, [] { return true; },
         [&cfg] {
           return std::string(kFpsCaps[std::clamp(int(cfg.fpsCap), 0, 8)]);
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
         "Automatically scale decorative snow/shadows smoothly before dropping target FPS.",
         ItemKind::Toggle, -1, false, [] { return true; }, nullptr,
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
    s.playerName = defaults.playerName;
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
  case Category::SavesReset:
  case Category::Count:
    break;
  }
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

float SettingsState::MaxScroll() const {
  if (m_items.empty()) {
    return 0.0f;
  }
  const float totalH =
      static_cast<float>(m_items.size()) * m_rowHeight +
      static_cast<float>(std::max(0, static_cast<int>(m_items.size()) - 1)) *
          m_rowGap +
      16.0f * m_scale;
  return std::max(0.0f, totalH - m_viewSize.y);
}

glm::vec2 SettingsState::RowCenter(int idx) const {
  const int cat = static_cast<int>(m_category);
  const float topY = m_viewOrigin.y + m_viewSize.y - 8.0f * m_scale + m_scrollY[cat];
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
  } else if (rowBottom > m_targetScrollY[cat] + m_viewSize.y) {
    m_targetScrollY[cat] =
        std::min(MaxScroll(), rowBottom - m_viewSize.y);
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
  const auto &item = m_items[static_cast<size_t>(idx)];
  if (item.isEnabled && !item.isEnabled()) {
    m_app->GetAudioManager()->Play(SFX_ID::HoldFail);
    return;
  }
  if (item.activate) {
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
  if (!m_editingTag) {
    return;
  }
  for (; *text && m_tagDraft.size() < 20; ++text) {
    char c = static_cast<char>(std::toupper(static_cast<unsigned char>(*text)));
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
        (c == ' ' && !m_tagDraft.empty() && m_tagDraft.back() != ' ')) {
      m_tagDraft += c;
    }
  }
}

void SettingsState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  const int cat = static_cast<int>(m_category);

  if (m_editingTag) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) &&
        !m_tagDraft.empty()) {
      m_tagDraft.pop_back();
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_RETURN)) {
      app->profile.settings.playerName =
          HighScoreManager::SanitizeTag(m_tagDraft);
      m_editingTag = false;
      SDL_StopTextInput(app->GetWindow());
      app->profile.Save();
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
          app->profile.Save();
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
        app->profile.Save();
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
      mouse.y >= m_viewOrigin.y && mouse.y <= m_viewOrigin.y + m_viewSize.y) {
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
        mouse.y >= m_viewOrigin.y && mouse.y <= m_viewOrigin.y + m_viewSize.y) {
      for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        const glm::vec2 rc = RowCenter(i);
        const glm::vec2 rs{m_viewSize.x - 16.f * m_scale, m_rowHeight};
        if (std::abs(mouse.x - rc.x) <= rs.x * 0.5f &&
            std::abs(mouse.y - rc.y) <= rs.y * 0.5f) {
          m_zone = FocusZone::Content;
          m_rowIndex[cat] = i;
          if (input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
            const auto &it = m_items[static_cast<size_t>(i)];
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
    if (left || right) {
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
      m_footerIndex = 1;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    }
    m_armedConfirmKey.clear();
  } else if (left || right) {
    const auto &curItem =
        m_items[static_cast<size_t>(std::clamp(m_rowIndex[cat], 0,
                                               static_cast<int>(m_items.size()) - 1))];
    if (curItem.adjust) {
      AdjustCurrentRow(right ? 1 : -1);
    } else if (m_wide && left) {
      m_zone = FocusZone::Tabs;
      app->GetAudioManager()->Play(SFX_ID::MenuMove);
    }
  } else if (submit) {
    ActivateCurrentRow();
  }
}

void SettingsState::Update(Application *app, float dt) {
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
  (void)app;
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

  ui.Label("Settings", at(0.f, m_wide ? 326.f : 374.f), 34.f * s);
  std::string hint;
  if (m_editingTag) {
    hint = "Type name (A-Z / 0-9 / Space)   /   Enter saves";
  } else if (m_capture) {
    hint = "Press any keyboard key or gamepad button   /   Esc cancels";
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
  renderer->PushScissor(m_viewOrigin, m_viewSize, screen.y);
  for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
    const glm::vec2 rc = RowCenter(i);
    if (rc.y + m_rowHeight * 0.5f < m_viewOrigin.y - 4.f ||
        rc.y - m_rowHeight * 0.5f > m_viewOrigin.y + m_viewSize.y + 4.f) {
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
          (item.label == "Reset winter world" && m_armedConfirmKey == "reset_winter")) {
        armed = true;
      }
    }

    SettingsUI::DrawSettingRow(
        ui, item, rc, {m_viewSize.x - 16.f * s, m_rowHeight}, s, selected,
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
    const float trackH = m_viewSize.y - 16.f * s;
    const float thumbH = std::max(
        26.f * s, trackH * (m_viewSize.y / (m_viewSize.y + maxS)));
    const float frac = std::clamp(m_scrollY[cat] / maxS, 0.f, 1.f);
    const float thumbY =
        m_viewOrigin.y + m_viewSize.y - 8.f * s - thumbH * 0.5f -
        frac * (trackH - thumbH);
    ui.Rect({trackX, m_viewOrigin.y + m_viewSize.y * 0.5f},
            {3.f * s, trackH}, Alpha(Edge, 0.45f));
    ui.Rect({trackX, thumbY}, {4.f * s, thumbH}, Lime);
  }

  for (size_t i = 0; i < m_footerButtons.size(); ++i) {
    const bool sel =
        (m_zone == FocusZone::Footer && static_cast<int>(i) == m_footerIndex);
    m_footerButtons[i].Render(ui, sel);
  }
  app->RenderWinterForeground(ui);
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
