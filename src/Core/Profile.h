#pragma once
#include <SDL3/SDL.h>
#include <array>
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
struct Settings {
  int master = 10, music = 10, effects = 10;
  bool vsync = true, fullscreen = false, reducedMotion = false;
  int palette = 0, delay = 150, rate = 50, sdf = 20, bloom = 0;
  bool showGhost = true, showDropTrail = false, showGrid = true;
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
constexpr std::array AchievementGoals{
  "Finish a game",      "Clear four lines at once", "Perform a T-spin",
  "Chain three clears", "Clear the entire board",   "Finish a Sprint",
  "Win a versus race",  "Clear 1,000 lines"};
struct Statistics {
  int runs = 0, lines = 0, pieces = 0, quads = 0, spins = 0, perfects = 0,
      combo = 0, sprints = 0, wins = 0;
  int64_t timeMs = 0;
  [[nodiscard]] std::array<bool, AchievementGoals.size()> Unlocked() const {
    return {runs > 0,     quads > 0,   spins > 0, combo >= 3,
            perfects > 0, sprints > 0, wins > 0,  lines >= 1000};
  }
};
struct Profile {
  Settings settings;
  Statistics stats;
  void Load(const  std::filesystem::path &directory);
  void Save() const;
  void Finish(const TetrisGame &game, bool won = false);

private:
  std::filesystem::path m_file;
};
