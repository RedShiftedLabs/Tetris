// Keys.h - SDL3 key definitions for Tetris
// This file defines the key constants used throughout the game
#pragma once

#include <SDL3/SDL_scancode.h>

// Map common keys to SDL scancodes
namespace Keys {
// Arrow keys
  constexpr auto UP = SDL_SCANCODE_UP;
  constexpr auto DOWN = SDL_SCANCODE_DOWN;
  constexpr auto LEFT = SDL_SCANCODE_LEFT;
  constexpr auto RIGHT = SDL_SCANCODE_RIGHT;

// Letter keys (WASD)
  constexpr auto W = SDL_SCANCODE_W;
  constexpr auto A = SDL_SCANCODE_A;
  constexpr auto S = SDL_SCANCODE_S;
  constexpr auto D = SDL_SCANCODE_D;

// Other keys
  constexpr auto SPACE = SDL_SCANCODE_SPACE;
  constexpr auto ENTER = SDL_SCANCODE_RETURN;
  constexpr auto ESCAPE = SDL_SCANCODE_ESCAPE;
  constexpr auto P = SDL_SCANCODE_P;
  constexpr auto R = SDL_SCANCODE_R;
  constexpr auto C = SDL_SCANCODE_C;
} // namespace Keys

// Mouse buttons (SDL uses 1-based indexing)
namespace MouseButtons {
  constexpr int LEFT = 1;
  constexpr int MIDDLE = 2;
  constexpr int RIGHT = 3;
} // namespace MouseButtons
