#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>

enum class GameMode { Marathon, Sprint, Ultra, Zen, Daily, Bot, Local, Online };
enum class VersusRules : uint8_t { Battle = 0, Race = 1 };

struct RunConfig {
  GameMode mode = GameMode::Marathon;
  int startLevel = 1;
  int targetLines = 40;
  std::optional<uint32_t> seed;
  bool ghostRacer = true;
};

constexpr std::array ModeNames{
    "Marathon",     "Sprint",     "Ultra",        "Zen",
    "Daily challenge", "Versus CPU", "Local versus", "Online versus"};
inline const char *ModeName(GameMode m) {
  return ModeNames[static_cast<int>(m)];
}
inline bool IsVersus(GameMode m) {
  return m == GameMode::Bot || m == GameMode::Local || m == GameMode::Online;
}
inline bool IsRace(GameMode m) {
  return m == GameMode::Sprint || IsVersus(m);
}
inline std::string FormatTime(int ms) {
  auto two = [](int n) { return (n < 10 ? "0" : "") + std::to_string(n); };
  return two(ms / 60000) + ":" + two(ms / 1000 % 60) + "." + two(ms / 10 % 100);
}
uint32_t DailySeed();
uint32_t ShiftDailySeed(uint32_t yyyymmdd, int deltaDays);
std::string FormatDailyDate(uint32_t yyyymmdd);
