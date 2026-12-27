#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

enum class GameMode { Marathon, Sprint, Ultra, Zen, Daily, Bot, Local, Online };
enum class VersusRules : uint8_t { Battle = 0, Race = 1 };

struct ReplayData;

struct RunConfig {
  GameMode mode = GameMode::Marathon;
  int startLevel = 1;
  int targetLines = 40;
  std::optional<uint32_t> seed;
  bool ghostRacer = true;
  uint32_t dailyDate = 0; // YYYYMMDD UTC for Daily mode (0 => DailySeed())
  bool dailyServerVerified = false; // true only when /daily/today succeeded for today's UTC date
  std::shared_ptr<const ReplayData> ghostReplay;
  std::string ghostLabel;

  RunConfig() = default;
  RunConfig(GameMode m, int startLvl = 1, int lines = 40,
            std::optional<uint32_t> s = std::nullopt, bool ghost = true,
            uint32_t dDate = 0, bool dVerified = false,
            std::shared_ptr<const ReplayData> gReplay = nullptr,
            std::string gLabel = {})
      : mode(m), startLevel(startLvl), targetLines(lines), seed(s),
        ghostRacer(ghost), dailyDate(dDate), dailyServerVerified(dVerified),
        ghostReplay(std::move(gReplay)), ghostLabel(std::move(gLabel)) {}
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
