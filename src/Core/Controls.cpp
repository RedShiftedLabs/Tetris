#include "Controls.h"
#include "InputManager.h"
#include <algorithm>

Controls Controls::Read(const InputManager &input, const Settings &settings,
                        int player, bool shared) {
  Controls c;
  const auto &p = settings.players.at(player);
  auto key = [&](size_t i, int code) {
    if (input.IsKeyJustPressed(code))
      c.pressed |= 1u << i;
    if (input.IsKeyPressed(code))
      c.held |= 1u << i;
  };
  for (size_t i = 0; i < ActionCount; i++) {
    key(i, p.keys[i]);
    if (input.IsGamepadButtonJustPressed(p.pad[i], player))
      c.pressed |= 1u << i;
    if (input.IsGamepadButtonPressed(p.pad[i], player))
      c.held |= 1u << i;
  }
  if (!shared) {
    constexpr Settings defaults{};
    for (size_t i = 0; i < 4; ++i) {
      int arrow = defaults.players[1].keys[i];
      if (p.keys[i] == defaults.players[0].keys[i] &&
          std::find(p.keys.begin(), p.keys.end(), arrow) == p.keys.end())
        key(i, arrow);
    }
    if (p.pad == defaults.players[0].pad &&
        input.IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_NORTH))
      c.pressed |= Mask(Action::Hold);
  }
  return c;
}

int PlayerInput::Repeat::Steps(int dir, bool pressed, float dt, int delayMs,
                               int rateMs) {
  if (!dir) {
    direction = 0;
    return 0;
  }
  if (dir != direction || pressed) {
    direction = dir;
    remaining = delayMs;
    return 1;
  }
  remaining -= dt * 1000;
  int count = 0;
  while (remaining <= 0 && count < Grid::ACTUAL_HEIGHT) {
    remaining += rateMs;
    ++count;
  }
  return count;
}

PlaceResult PlayerInput::Apply(TetrisGame &game, Controls c, float dt,
                               int delay, int rate) {
  if (!game.CanAct()) {
    *this = {};
    return {};
  }
  if (c.Pressed(Action::Hold)) {
    game.HoldPiece();
    return {};
  }
  if (c.Pressed(Action::Clockwise))
    game.Rotate();
  if (c.Pressed(Action::Counter))
    game.Rotate(false);
  auto active = [&](Action a) { return c.Pressed(a) || c.Held(a); };
  int dir = int(active(Action::Right)) - int(active(Action::Left));
  int moves = m_horizontal.Steps(
      dir, c.Pressed(Action::Left) || c.Pressed(Action::Right), dt, delay,
      rate);
  for (int i = 0; i < moves; i++)
    dir > 0 ? game.MoveRight() : game.MoveLeft();
  if (c.Pressed(Action::Drop))
    return game.Drop();
  int down = m_vertical.Steps(active(Action::Soft), c.Pressed(Action::Soft), dt,
                              delay, rate);
  for (int i = 0; i < down; i++)
    game.MoveDown();
  return {};
}
