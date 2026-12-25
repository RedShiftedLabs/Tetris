#include "SeasonalClock.h"
#include <SDL3/SDL_stdinc.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace Seasonal {

bool SeasonalClock::IsValidDate(int year, int month, int day) {
  if (year < 1970 || year > 9999 || month < 1 || month > 12 || day < 1) {
    return false;
  }
  static constexpr int kDaysInMonth[12]{31, 28, 31, 30, 31, 30,
                                        31, 31, 30, 31, 30, 31};
  int maxDay = kDaysInMonth[month - 1];
  if (month == 2) {
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    if (leap) {
      maxDay = 29;
    }
  }
  return day <= maxDay;
}

bool SeasonalClock::IsWinterWindow(SeasonalDate date) {
  if (!IsValidDate(date.year, date.month, date.day)) {
    return false;
  }
  return (date.month == 12 && date.day >= 5) ||
         (date.month == 1 && date.day <= 10);
}

bool SeasonalClock::IsChristmasDay(SeasonalDate date) {
  return IsValidDate(date.year, date.month, date.day) && date.month == 12 &&
         date.day == 25;
}

bool SeasonalClock::IsNewYearDay(SeasonalDate date) {
  return IsValidDate(date.year, date.month, date.day) && date.month == 1 &&
         date.day == 1;
}

int SeasonalClock::WinterSeasonYear(SeasonalDate date) {
  return (date.month == 1) ? (date.year - 1) : date.year;
}

bool SeasonalClock::ParseIsoDate(std::string_view text, SeasonalDate &outDate) {
  if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
    return false;
  }
  auto parseInt = [](std::string_view sv, int &val) -> bool {
    int n = 0;
    for (char ch : sv) {
      if (ch < '0' || ch > '9') {
        return false;
      }
      n = n * 10 + (ch - '0');
    }
    val = n;
    return true;
  };
  int y = 0, m = 0, d = 0;
  if (!parseInt(text.substr(0, 4), y) || !parseInt(text.substr(5, 2), m) ||
      !parseInt(text.substr(8, 2), d)) {
    return false;
  }
  if (!IsValidDate(y, m, d)) {
    return false;
  }
  outDate = SeasonalDate{y, m, d};
  return true;
}

SeasonalDate SeasonalClock::ResolveLocalDate() {
  if (const char *env = SDL_getenv("TETRIS_SEASONAL_DATE")) {
    SeasonalDate parsed;
    if (ParseIsoDate(env, parsed)) {
      return parsed;
    }
  }
  const auto now = std::chrono::system_clock::now();
  const std::time_t t = std::chrono::system_clock::to_time_t(now);
  std::tm localTm{};
#ifdef _WIN32
  localtime_s(&localTm, &t);
#else
  localtime_r(&t, &localTm);
#endif
  return SeasonalDate{localTm.tm_year + 1900, localTm.tm_mon + 1,
                      localTm.tm_mday};
}

std::string SeasonalClock::FormatIsoDate(SeasonalDate date) {
  char buf[16]{};
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", date.year, date.month,
                date.day);
  return {buf};
}

} // namespace Seasonal
