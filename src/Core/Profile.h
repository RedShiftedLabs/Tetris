#pragma once
#include "Achievements.h"
#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <filesystem>

class TetrisGame;

enum class Action {
  Left,
  Right,
  Soft,
  Clockwise,
  Counter,
  Drop,
  Hold,
  Pause,
  Restart,
  Flip180,
  Count
};
constexpr size_t ActionCount = static_cast<size_t>(Action::Count);
constexpr std::array<const char *, ActionCount> ActionNames{
  "Left",      "Right", "Soft drop", "Rotate CW", "Rotate CCW",
  "Hard drop", "Hold",  "Pause",     "Restart",   "Flip 180"};
using Mapping = std::array<int, ActionCount>;
struct Bindings {
  Mapping keys;
  Mapping pad{SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
    SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_SOUTH,
    SDL_GAMEPAD_BUTTON_EAST,      SDL_GAMEPAD_BUTTON_DPAD_UP,
    SDL_GAMEPAD_BUTTON_WEST,      SDL_GAMEPAD_BUTTON_START,
    SDL_GAMEPAD_BUTTON_BACK,      SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER};
};
constexpr std::array<int, 7> SdfValues{5, 10, 15, 20, 30, 40, 0};
constexpr std::array<int, 7> SdfWireOrder{20, 5, 10, 15, 30, 40, 0};
enum class AppearanceMode : uint8_t {
  DarkCosmic = 0,
  FrostLight = 1,
  System = 2,
};

enum class BoardStyle : uint8_t {
  Auto = 0,
  DarkObsidian = 1,
  FrostSlate = 2,
};

enum class SeasonalMode : uint8_t {
  Automatic = 0,
  AlwaysOn = 1,
  Off = 2,
};

enum class SnowIntensity : uint8_t {
  Low = 0,
  Medium = 1,
  High = 2,
  Blizzard = 3,
};

enum class MusicMode : uint8_t {
  Original = 0,
  Seasonal = 1,
  Hybrid = 2,
};

enum class FpsCapMode : uint8_t {
  Auto = 0,
  Fps30 = 1,
  Fps60 = 2,
  Fps90 = 3,
  Fps120 = 4,
  Fps144 = 5,
  Fps165 = 6,
  Fps240 = 7,
  Unlimited = 8,
};

struct Settings {
  int master = 10, music = 10, effects = 10;
  int ambienceVol = 8, envSfxVol = 9;
  bool vsync = true, fullscreen = false, reducedMotion = false;
  int palette = 0, delay = 150, rate = 50, sdf = 20, bloom = 0;
  bool showGhost = true, showDropTrail = false, showGrid = true;

  // Appearance, Seasonal Winter & Performance preferences (saved in WNT1 ext)
  AppearanceMode appearance = AppearanceMode::DarkCosmic;
  BoardStyle boardStyle = BoardStyle::Auto;
  SeasonalMode seasonalMode = SeasonalMode::Automatic;
  SnowIntensity snowIntensity = SnowIntensity::High;
  MusicMode musicMode = MusicMode::Hybrid;
  FpsCapMode fpsCap = FpsCapMode::Auto;
  bool interactiveSnow = true;
  bool snowAccumulation = true;
  bool snowplowEnabled = true;
  bool decorationsEnabled = true;
  bool crystalPieces = true;
  bool spatialAudio = true;
  bool adaptiveQuality = true;
  int uiScalePct = 100; // 85..125

  static constexpr int kAvatarCount = 8;
  static constexpr int kFrameCount = 8;
  uint8_t avatar = 0;
  uint8_t avatarFrame = 0;
  std::string playerName = "YOU";
  std::array<Bindings, 2> players{
    { { {
          SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_S, SDL_SCANCODE_W,
          SDL_SCANCODE_Z, SDL_SCANCODE_SPACE, SDL_SCANCODE_C, SDL_SCANCODE_P,
          SDL_SCANCODE_R, SDL_SCANCODE_Q
        }
      },
      { {
          SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_DOWN,
          SDL_SCANCODE_UP, SDL_SCANCODE_K, SDL_SCANCODE_RETURN,
          SDL_SCANCODE_RSHIFT, SDL_SCANCODE_O, SDL_SCANCODE_I,
          SDL_SCANCODE_L
        }
      }
    }};
  void Bind(int player, size_t action, int value, bool controller);
};
struct Statistics {
  int runs = 0, lines = 0, pieces = 0, quads = 0, spins = 0, perfects = 0,
      combo = 0, sprints = 0, wins = 0;
  int doubles = 0, triples = 0, tSpinDoubles = 0, holds = 0, drops = 0,
      flips180 = 0, garbageCanceled = 0;
  int64_t timeMs = 0;
  std::array<uint64_t, 2> unlockedBits{};

  [[nodiscard]] bool HasAchievement(size_t index) const {
    if (index >= kAchievementCount) {
      return false;
    }
    return (unlockedBits[index >> 6] & (uint64_t{1} << (index & 63))) != 0;
  }
  void SetAchievement(size_t index) {
    if (index < kAchievementCount) {
      unlockedBits[index >> 6] |= (uint64_t{1} << (index & 63));
    }
  }
  void SyncFromCounters();
  [[nodiscard]] std::array<bool, kAchievementCount> Unlocked() const;
  [[nodiscard]] std::array<bool, kAchievementCount>
  Evaluate(const TetrisGame &game, const AchievementContext &ctx) const;
};
struct Profile {
  Settings settings;
  Statistics stats;
  void Load(const  std::filesystem::path &directory);
  bool Save() const;
  [[nodiscard]] static bool ValidNickname(const std::string &name);
  [[nodiscard]] bool SetupComplete() const;
  [[nodiscard]] bool CompleteSetup(const std::string &name);
  void Finish(const TetrisGame &game, bool won = false,
              const AchievementContext *ctx = nullptr);

private:
  std::filesystem::path m_file;
};
