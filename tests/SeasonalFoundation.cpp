#include "Profile.h"
#include "FramePacing.h"
#include "BinarySave.h"
#include "Seasonal/SeasonalClock.h"
#include "Seasonal/SeasonalPerfGovernor.h"
#include "UI/Theme.h"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void Check(bool ok, const char *msg) {
  if (!ok) {
    throw std::runtime_error(msg);
  }
}

void TestCalendarBoundary() {
  using namespace Seasonal;
  Check(!SeasonalClock::IsWinterWindow({2025, 12, 4}), "Dec 4 must be inactive");
  Check(SeasonalClock::IsWinterWindow({2025, 12, 5}), "Dec 5 must be active");
  Check(SeasonalClock::IsWinterWindow({2025, 12, 24}), "Dec 24 must be active");
  Check(SeasonalClock::IsWinterWindow({2025, 12, 25}), "Dec 25 must be active");
  Check(SeasonalClock::IsChristmasDay({2025, 12, 25}), "Christmas trigger day");
  Check(!SeasonalClock::IsChristmasDay({2025, 12, 24}), "Not Christmas on 24th");
  Check(SeasonalClock::IsWinterWindow({2025, 12, 31}), "Dec 31 must be active");
  Check(SeasonalClock::IsWinterWindow({2026, 1, 1}), "Jan 1 must be active");
  Check(SeasonalClock::IsNewYearDay({2026, 1, 1}), "Jan 1 New Year trigger day");
  Check(!SeasonalClock::IsNewYearDay({2025, 12, 31}), "Not New Year on Dec 31");
  Check(SeasonalClock::IsWinterWindow({2026, 1, 10}), "Jan 10 must be active");
  Check(!SeasonalClock::IsWinterWindow({2026, 1, 11}), "Jan 11 must be inactive");

  Check(SeasonalClock::WinterSeasonYear({2025, 12, 5}) == 2025, "Dec 2025 season year");
  Check(SeasonalClock::WinterSeasonYear({2026, 1, 10}) == 2025, "Jan 2026 maps to 2025 season");
  Check(!SeasonalClock::IsValidDate(2025, 2, 29), "2025 not leap year");
  Check(SeasonalClock::IsValidDate(2024, 2, 29), "2024 is leap year");

  SeasonalDate parsed;
  Check(!SeasonalClock::ParseIsoDate("bad-date", parsed), "Reject malformed date");
  Check(SeasonalClock::ParseIsoDate("2026-12-25", parsed) &&
            parsed.year == 2026 && parsed.month == 12 && parsed.day == 25,
        "Parse valid ISO date");
}

void TestFramePacing() {
  const auto fast = FramePacing::For(FpsCapMode::Fps240, 60.f, false);
  Check(fast.limitHz == 240.f && fast.effectsHz == 60.f,
        "Rendering can exceed refresh without lowering seasonal quality");
  const auto slow = FramePacing::For(FpsCapMode::Fps30, 60.f, true);
  Check(slow.limitHz == 30.f && slow.effectsHz == 30.f,
        "VSync respects a lower FPS cap");
  const auto synced = FramePacing::For(FpsCapMode::Fps240, 60.f, true);
  Check(synced.limitHz == 60.f && synced.effectsHz == 60.f,
        "VSync enforces the display ceiling even on a faster swapchain");
  const auto unlimited = FramePacing::For(FpsCapMode::Unlimited, 120.f, false);
  Check(unlimited.limitHz == 0.f && unlimited.effectsHz == 120.f &&
            FramePacing::For(FpsCapMode::Unlimited, 120.f, true).limitHz == 120.f,
        "Uncapped mode keeps the display budget and respects VSync");
  Check(FramePacing::For(FpsCapMode::Auto, 59.94f, false).limitHz == 59.94f,
        "Auto uses the fractional display refresh rate");

  Seasonal::SeasonalPerfGovernor gov;
  gov.Reset(fast.effectsHz);
  for (int i = 0; i < 180; ++i)
    gov.Update(1.f / 60.f, fast.effectsHz, true);
  Check(gov.Current().tier == Seasonal::QualityTier::Ultra,
        "Smooth 60 Hz display should keep Ultra quality with a 240 FPS cap");
}

void TestPerfGovernorHysteresis() {
  using namespace Seasonal;
  SeasonalPerfGovernor gov;
  gov.Reset(60.0f);
  Check(gov.Current().tier == QualityTier::Ultra, "Starts at Ultra");
  Check(gov.Current().densityScale == 1.0f, "Ultra density is 1.0");

  // Brief single spike shouldn't drop quality immediately (hysteresis).
  gov.Update(0.030f, 60.0f, true);
  Check(gov.Current().tier == QualityTier::Ultra, "Single spike ignored by EMA");

  // Sustained slow frames (~24ms on 60Hz 16.6ms budget) must downgrade cleanly.
  for (int i = 0; i < 60; ++i) {
    gov.Update(0.025f, 60.0f, true);
  }
  Check(gov.Current().tier != QualityTier::Ultra, "Sustained overload downgrades");

  // Disabling adaptive returns immediately to Ultra.
  gov.Update(0.025f, 60.0f, false);
  Check(gov.Current().tier == QualityTier::Ultra, "Adaptive off forces Ultra");
}

void TestProfileV1CompatAndV2RoundTrip() {
  const auto dir =
      std::filesystem::temp_directory_path() / "tetris_seasonal_profile_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  // 1) Synthesize a strict legacy v1 profile payload (ends cleanly at unlockedBits[1]).
  {
    BinarySave::Writer w;
    const Settings d;
    w.WriteU8(8);
    w.WriteU8(6);
    w.WriteU8(7);
    w.WriteU8(0x09u); // vsync + showGhost
    w.WriteU8(1);
    w.WriteU8(1);
    w.WriteU16(140);
    w.WriteU16(40);
    w.WriteU16(20);
    w.WriteString("LEGACY");
    for (const auto &p : d.players) {
      for (int k : p.keys) w.WriteI32(k);
      for (int b : p.pad) w.WriteI32(b);
    }
    for (int i = 0; i < 16; ++i) w.WriteI32(i);
    w.WriteI64(12345);
    w.WriteU64(1);
    w.WriteU64(0);
    Check(BinarySave::WriteFile(dir / "profile.tsav",
                                BinarySave::SaveKind::Profile, w.Data(), true),
          "Write v1 profile");

    Profile loaded;
    loaded.Load(dir);
    Check(loaded.settings.playerName == "LEGACY", "v1 name loads");
    Check(loaded.settings.master == 8 && loaded.settings.music == 6, "v1 volumes load");
    Check(loaded.settings.appearance == AppearanceMode::DarkCosmic,
          "v1 defaults new appearance field cleanly");
    Check(loaded.settings.seasonalMode == SeasonalMode::Automatic,
          "v1 defaults seasonalMode cleanly");

    // The previous winter extension ended at UI scale and had no avatar.
    w.WriteU32(0x574E5431u);
    w.WriteU16(1);
    for (uint8_t value : std::array<uint8_t, 10>{1, 1, 1, 2, 0, 0, 127, 6, 7, 110})
      w.WriteU8(value);
    Check(BinarySave::WriteFile(dir / "profile.tsav",
                                BinarySave::SaveKind::Profile, w.Data(), true),
          "Write profile from before avatars");
    Profile prior;
    prior.Load(dir);
    Check(prior.settings.playerName == "LEGACY" && prior.settings.uiScalePct == 110 &&
          prior.settings.avatar == 0 && prior.settings.avatarFrame == 0,
          "Old winter profiles keep their nickname and receive the default avatar");
  }

  // 2) Save and reload full WNT1 extended fields.
  {
    Profile p;
    p.Load(dir);
    p.settings.appearance = AppearanceMode::FrostLight;
    p.settings.boardStyle = BoardStyle::FrostSlate;
    p.settings.seasonalMode = SeasonalMode::AlwaysOn;
    p.settings.snowIntensity = SnowIntensity::Blizzard;
    p.settings.musicMode = MusicMode::Seasonal;
    p.settings.fpsCap = FpsCapMode::Fps120;
    p.settings.interactiveSnow = false;
    p.settings.snowAccumulation = false;
    p.settings.snowplowEnabled = false;
    p.settings.decorationsEnabled = true;
    p.settings.crystalPieces = false;
    p.settings.spatialAudio = false;
    p.settings.adaptiveQuality = false;
    p.settings.ambienceVol = 4;
    p.settings.envSfxVol = 5;
    p.settings.avatar = 7;
    p.settings.avatarFrame = 6;
    p.settings.uiScalePct = 115;
    p.Save();

    Profile reload;
    reload.Load(dir);
    const auto &s = reload.settings;
    Check(s.avatar == 7 && s.avatarFrame == 6, "Avatar and frame saved");
    Check(s.appearance == AppearanceMode::FrostLight, "Appearance saved");
    Check(s.boardStyle == BoardStyle::FrostSlate, "BoardStyle saved");
    Check(s.seasonalMode == SeasonalMode::AlwaysOn, "SeasonalMode saved");
    Check(s.snowIntensity == SnowIntensity::Blizzard, "SnowIntensity saved");
    Check(s.musicMode == MusicMode::Seasonal, "MusicMode saved");
    Check(s.fpsCap == FpsCapMode::Fps120, "FpsCap saved");
    Check(!s.interactiveSnow && !s.snowAccumulation && !s.snowplowEnabled &&
              s.decorationsEnabled && !s.crystalPieces && !s.spatialAudio &&
              !s.adaptiveQuality,
          "Winter flags round-trip");
    Check(s.ambienceVol == 4 && s.envSfxVol == 5 && s.uiScalePct == 115,
          "Audio/UI scale values round-trip");
  }

  std::filesystem::remove_all(dir);
}

void TestThemeTransitions() {
  Theme::ReducedMotion = false;
  Theme::SetTargetTheme(false, false, false, true);
  Check(Theme::LightBlend() == 0.0f && Theme::Ink.r < 0.1f, "Dark Cosmic instant set");
  Theme::SetTargetTheme(true, true, false, false);
  for (int i = 0; i < 60; ++i) {
    Theme::UpdateTransition(0.016f);
  }
  Check(Theme::LightBlend() > 0.98f && Theme::Ink.r > 0.8f,
        "Frost Light smoothly interpolated");
  Check(Theme::BoardWell.r < 0.1f,
        "Default Frost Light keeps Obsidian BoardWell readable");
}
} // namespace

int main() {
  try {
    TestCalendarBoundary();
    TestFramePacing();
    TestPerfGovernorHysteresis();
    TestProfileV1CompatAndV2RoundTrip();
    TestThemeTransitions();
    std::cout << "seasonal_foundation_tests passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << '\n';
    return 1;
  }
}
