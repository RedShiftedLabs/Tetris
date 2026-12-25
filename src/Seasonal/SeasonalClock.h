#pragma once

#include <string>
#include <string_view>

namespace Seasonal {

struct SeasonalDate {
  int year = 2026;
  int month = 1; // 1..12
  int day = 1;   // 1..31

  [[nodiscard]] bool operator==(const SeasonalDate &) const = default;
};

class SeasonalClock {
public:
  // Inclusive seasonal window: December 5 through January 10 every year.
  [[nodiscard]] static bool IsWinterWindow(SeasonalDate date);
  [[nodiscard]] static bool IsChristmasDay(SeasonalDate date);
  [[nodiscard]] static bool IsNewYearDay(SeasonalDate date);

  // Maps Jan 1..10 back to the Dec year that started that winter season.
  [[nodiscard]] static int WinterSeasonYear(SeasonalDate date);

  [[nodiscard]] static bool IsValidDate(int year, int month, int day);
  [[nodiscard]] static bool ParseIsoDate(std::string_view text,
                                         SeasonalDate &outDate);

  // Checks TETRIS_SEASONAL_DATE=YYYY-MM-DD override first, then local clock.
  [[nodiscard]] static SeasonalDate ResolveLocalDate();
  [[nodiscard]] static std::string FormatIsoDate(SeasonalDate date);
};

} // namespace Seasonal
