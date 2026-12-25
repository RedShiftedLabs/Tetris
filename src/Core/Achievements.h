#pragma once

#include "GameMode.h"
#include "Seasonal/SeasonalClock.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

enum class BotDifficulty : uint8_t;

struct AchievementDef {
  const char *title;
  const char *category;
};

inline constexpr size_t kAchievementCount = 120;

inline constexpr std::array<AchievementDef, kAchievementCount>
    kAchievementDefs{{
        // 0..7 Core milestones (original 8 preserved in slots 0..7)
        {"Finish a game", "Core"},
        {"Clear four lines at once", "Power"},
        {"Perform a T-spin", "T-Spin"},
        {"Chain three clears", "Chain"},
        {"Clear the entire board", "Chain"},
        {"Finish a Sprint", "Modes"},
        {"Win a versus race", "Versus"},
        {"Clear 1,000 lines", "Lines"},

        // 8..17 Career games, time & pieces
        {"Play 5 games", "Career"},
        {"Play 25 games", "Career"},
        {"Play 50 games", "Career"},
        {"Play 100 games", "Career"},
        {"Play for 10 minutes", "Career"},
        {"Play for 1 hour", "Career"},
        {"Play for 5 hours", "Career"},
        {"Place 250 pieces", "Career"},
        {"Place 2,500 pieces", "Career"},
        {"Place 10,000 pieces", "Career"},

        // 18..27 Lifetime & single-run lines
        {"Clear 50 lines", "Lines"},
        {"Clear 250 lines", "Lines"},
        {"Clear 500 lines", "Lines"},
        {"Clear 2,500 lines", "Lines"},
        {"Clear 5,000 lines", "Lines"},
        {"Clear 10,000 lines", "Lines"},
        {"Single-run 50 lines", "Lines"},
        {"Single-run 100 lines", "Lines"},
        {"Single-run 150 lines", "Lines"},
        {"Single-run 200 lines", "Lines"},

        // 28..37 Quads, Triples & Doubles
        {"5 lifetime Quads", "Power"},
        {"25 lifetime Quads", "Power"},
        {"100 lifetime Quads", "Power"},
        {"250 lifetime Quads", "Power"},
        {"3 Quads in one game", "Power"},
        {"6 Quads in one game", "Power"},
        {"12 Quads in one game", "Power"},
        {"5 Triples in one game", "Power"},
        {"Clear 25 Triples", "Power"},
        {"Clear 100 Doubles", "Power"},

        // 38..47 T-Spin mastery
        {"5 lifetime T-Spins", "T-Spin"},
        {"25 lifetime T-Spins", "T-Spin"},
        {"100 lifetime T-Spins", "T-Spin"},
        {"3 T-Spins in one game", "T-Spin"},
        {"7 T-Spins in one game", "T-Spin"},
        {"T-Spin Mini", "T-Spin"},
        {"T-Spin Single", "T-Spin"},
        {"T-Spin Double", "T-Spin"},
        {"T-Spin Triple", "T-Spin"},
        {"10 T-Spin Doubles", "T-Spin"},

        // 48..57 Combos, Back-to-Back & Perfect Clears
        {"Chain 4 clears", "Chain"},
        {"Chain 5 clears", "Chain"},
        {"Chain 7 clears", "Chain"},
        {"Chain 10 clears", "Chain"},
        {"Chain 12 clears", "Chain"},
        {"Back-to-Back clear", "Chain"},
        {"B2B x3 streak", "Chain"},
        {"B2B x6 streak", "Chain"},
        {"3 Perfect Clears", "Chain"},
        {"10 Perfect Clears", "Chain"},

        // 58..67 Score & PPS speed
        {"Score 10,000 pts", "Score"},
        {"Score 25,000 pts", "Score"},
        {"Score 50,000 pts", "Score"},
        {"Score 100,000 pts", "Score"},
        {"Score 250,000 pts", "Score"},
        {"Score 500,000 pts", "Score"},
        {"2.0 PPS in a game", "Speed"},
        {"3.0 PPS in a game", "Speed"},
        {"4.0 PPS in a game", "Speed"},
        {"Hold 200 pieces", "Speed"},

        // 68..77 Levels, gravity & flips
        {"Reach Level 5", "Level"},
        {"Reach Level 10", "Level"},
        {"Reach Level 15", "Level"},
        {"Reach Level 20 (20G)", "Level"},
        {"Reach Level 25", "Level"},
        {"Start at Level 10+", "Level"},
        {"Survive 60s at Lv 15+", "Level"},
        {"Hard drop 500 pieces", "Level"},
        {"Flip 180 25 times", "Level"},
        {"Clear using 180 flip", "Level"},

        // 78..87 Mode mastery
        {"Sprint 20L complete", "Modes"},
        {"Sprint 100L complete", "Modes"},
        {"Sprint 40L under 2:00", "Modes"},
        {"Sprint 40L under 1:00", "Modes"},
        {"Sprint 40L under 0:45", "Modes"},
        {"Ultra 15,000 pts", "Modes"},
        {"Ultra 40,000 pts", "Modes"},
        {"Zen 50 lines", "Modes"},
        {"Daily Challenge finisher", "Modes"},
        {"Daily 30,000 pts", "Modes"},

        // 88..97 Precision, finesse & clutch
        {"Zero finesse game", "Skill"},
        {"Sprint 40L zero finesse", "Skill"},
        {"90% finesse (50+ pcs)", "Skill"},
        {"No-Hold Marathon 20L", "Skill"},
        {"Comeback from Danger", "Skill"},
        {"Clutch Lock Reset", "Skill"},
        {"Use 3 IRS/IHS buffers", "Skill"},
        {"Hold 10 times in a run", "Skill"},
        {"1,000 lifetime Holds", "Skill"},
        {"2,500 lifetime Drops", "Skill"},

        // 98..107 Versus & Battle feats
        {"Win 5 Versus matches", "Versus"},
        {"Win 25 Versus matches", "Versus"},
        {"Beat Chill CPU", "Versus"},
        {"Beat Solid CPU", "Versus"},
        {"Beat Pro CPU", "Versus"},
        {"Beat Ace CPU", "Versus"},
        {"Dethrone King CPU", "Versus"},
        {"Send 25 garbage lines", "Versus"},
        {"Cancel 10 garbage lines", "Versus"},
        {"Clean sheet Battle win", "Versus"},

        // 108..119 Winter Seasonal Experience feats
        {"Build your first Snowman", "Winter"},
        {"Sculpt a 3-part Snowman", "Winter"},
        {"Honk at the Snowplow", "Winter"},
        {"Catch a Golden Snowflake", "Winter"},
        {"Unwrap a Hidden Present", "Winter"},
        {"Sculpt 3 Snowmen", "Winter"},
        {"T-Spin in Winter Snow", "Winter"},
        {"Score a Winter Tetris", "Winter"},
        {"Shatter rows with Ice", "Winter"},
        {"Discover 3 Winter Secrets", "Winter"},
        {"Play on Christmas Day", "Winter"},
        {"Ring in the New Year", "Winter"},
    }};

struct AchievementContext {
  bool finished = false;
  bool won = false;
  bool isVersus = false;
  VersusRules rules = VersusRules::Battle;
  std::optional<BotDifficulty> botDiff;
  int versusAttacksSent = 0;
  int versusGarbageCanceled = 0;
  int versusGarbageReceived = 0;

  // Phase 4 Seasonal achievement telemetry
  bool winterActive = false;
  Seasonal::SeasonalDate seasonalDate{};
  uint32_t easterEggMask = 0;
  size_t snowmenCount = 0;
  size_t maxSnowmanParts = 0;
  bool honkedPlow = false;
  bool crystalLineCleared = false;
};
