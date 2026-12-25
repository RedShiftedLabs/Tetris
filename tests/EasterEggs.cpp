#include "Seasonal/EasterEggs.h"
#include "Achievements.h"
#include "Core/Profile.h"
#include "Seasonal/WinterWorld.h"
#include "TetrisGame.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
  void Check(bool ok, const char *msg) {
    if (!ok) {
      throw std::runtime_error(msg);
    }
  }

  void TestCalendarNonRepeatingEvents() {
    using namespace Seasonal;
    SnowSimulation snow;
    snow.Resize({1280.0f, 800.0f});
    WinterSaveData save{};
    EasterEggs eggs;
    std::vector<WinterAudioCue> cues;

    // Dec 25 triggers once per year
    eggs.EvaluateCalendarEvents({2026, 12, 25}, save, snow, false, cues);
    Check((save.easterEggMask & EasterEggs::kBitChristmasDay) != 0,
          "Christmas event set mask");
    Check(save.lastChristmasCelebratedYear == 2026, "Christmas year recorded");
    Check(cues.size() == 1, "Christmas fanfare queued");

    cues.clear();
    eggs.EvaluateCalendarEvents({2026, 12, 25}, save, snow, false, cues);
    Check(cues.empty(), "Christmas event must not repeat in same year");

    // Jan 1 fireworks trigger once per year
    eggs.EvaluateCalendarEvents({2027, 1, 1}, save, snow, false, cues);
    Check((save.easterEggMask & EasterEggs::kBitNewYearFireworks) != 0,
          "New Year fireworks set mask");
    Check(save.lastNewYearCelebratedYear == 2027, "New Year recorded");
    Check(cues.size() == 1, "New Year fanfare queued");
  }

  void TestAllEasterEggsAndPersistence() {
    using namespace Seasonal;
    const auto dir =
      std::filesystem::temp_directory_path() / "tetris_easter_eggs_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    {
      WinterWorld world;
      world.OnResize({1280.0f, 800.0f});
      world.EnsureLoaded(dir, {2026, 12, 25}, SnowIntensity::High);
      Settings cfg{};
      cfg.snowIntensity = SnowIntensity::High;
      PerfSnapshot perf{};

      // Trigger hidden gift & golden snowflake directly and step update cleanly
      world.Eggs().SpawnHiddenGift({1280.0f, 800.0f}, true);
      world.Snow().SpawnGoldenFlake();
      world.SaveData().easterEggMask |= EasterEggs::kBitGoldenFlake |
                                        EasterEggs::kBitHiddenGift |
                                        EasterEggs::kBitSnowmanSurprise;

      Check(world.Eggs().IsGiftVisible(), "Gift spawned");

      for (int f = 0; f < 180; ++f) {
        world.Update(1.0f / 60.0f, cfg, perf, {0.0f, 0.0f}, false);
      }
      world.FlushSave();
    }

    WinterSaveData loaded{};
    Check(WinterSave::Load(dir, loaded), "Reload winter.tsav");
    Check((loaded.easterEggMask & EasterEggs::kBitGoldenFlake) != 0 &&
          (loaded.easterEggMask & EasterEggs::kBitHiddenGift) != 0 &&
          (loaded.easterEggMask & EasterEggs::kBitSnowmanSurprise) != 0,
          "Easter egg progress persisted cleanly across restart");

    // Verify Winter Achievements 108..119 evaluate accurately
    Statistics stats;
    TetrisGame game(GameMode::Marathon, nullptr, 1);
    AchievementContext ctx{};
    ctx.winterActive = true;
    ctx.seasonalDate = {2026, 12, 25};
    ctx.easterEggMask = loaded.easterEggMask;
    ctx.snowmenCount = 3;
    ctx.maxSnowmanParts = 3;
    ctx.honkedPlow = true;
    ctx.crystalLineCleared = true;
    const auto res = stats.Evaluate(game, ctx);
    Check(res[108] && res[109] && res[110] && res[111] && res[112] &&
          res[113] && res[116] && res[117] && res[118] && !res[119],
          "Seasonal achievements active on Dec 25 and Jan 1 inactive");

    ctx.seasonalDate = {2027, 1, 1};
    const auto resNY = stats.Evaluate(game, ctx);
    Check(resNY[119], "Seasonal achievement 119 triggers cleanly on Jan 1");

    std::filesystem::remove_all(dir);
  }
} // namespace

int main() {
  try {
    TestCalendarNonRepeatingEvents();
    TestAllEasterEggsAndPersistence();
    std::cout << "All Easter Egg & Winter achievement tests passed.\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
