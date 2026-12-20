#pragma once
#include <array>
#include <cstdint>
#include <string>

enum class GameMode { Marathon, Sprint, Ultra, Zen, Daily, Local, Online };
constexpr std::array ModeNames{
    "Marathon",        "Sprint",       "Ultra",        "Zen",
    "Daily challenge", "Local versus", "Online versus"};
inline const char *ModeName(GameMode m) {
  return ModeNames[static_cast<int>(m)];
}
inline bool IsRace(GameMode m) {
  return m == GameMode::Sprint || m == GameMode::Local || m == GameMode::Online;
}
inline std::string FormatTime(int ms) {
  auto two = [](int n) { return (n < 10 ? "0" : "") + std::to_string(n); };
  return two(ms / 60000) + ":" + two(ms / 1000 % 60) + "." + two(ms / 10 % 100);
}
uint32_t DailySeed();
