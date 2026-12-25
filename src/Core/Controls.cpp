#include "Controls.h"
#include "InputManager.h"
#include <algorithm>
#include <cmath>

Controls Controls::Read(const InputManager &input, const Settings &settings,
                        int player, bool shared) {
  Controls controls;
  const auto &p = settings.players.at(player);
  auto key = [&](size_t i, int code) {
    if (input.IsKeyJustPressed(code)) {
      controls.pressed |= 1u << i;
    }
    if (input.IsKeyPressed(code)) {
      controls.held |= 1u << i;
    }
  };
  for (size_t i = 0; i < ActionCount; i++) {
    key(i, p.keys[i]);
    if (input.IsGamepadButtonJustPressed(p.pad[i], player)) {
      controls.pressed |= 1u << i;
    }
    if (input.IsGamepadButtonPressed(p.pad[i], player)) {
      controls.held |= 1u << i;
    }
  }
  if (!shared) {
    static const Settings defaults{};
    for (size_t i = 0; i < 4; ++i) {
      int arrow = defaults.players[1].keys[i];
      if (p.keys[i] == defaults.players[0].keys[i] &&
          std::find(p.keys.begin(), p.keys.end(), arrow) == p.keys.end()) {
        key(i, arrow);
      }
    }
    if (p.pad == defaults.players[0].pad &&
        input.IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_NORTH)) {
      controls.pressed |= Mask(Action::Hold);
    }
  }
  return controls;
}

void PlayerInput::Repeat::ChargeOnly(int dir, bool pressed, float dt,
                                      int delayMs) {
  if (!dir) {
    direction = 0;
    return;
  }
  if (dir != direction || pressed) {
    direction = dir;
    remaining = static_cast<float>(delayMs);
    return;
  }
  remaining = std::max(0.f, remaining - dt * 1000.f);
}

int PlayerInput::Repeat::Steps(int dir, bool pressed, float dt, int delayMs,
                               int rateMs) {
  if (!dir) {
    direction = 0;
    return 0;
  }
  if (dir != direction || pressed) {
    direction = dir;
    remaining = static_cast<float>(delayMs);
    return (delayMs <= 0 && rateMs <= 0) ? Grid::WIDTH : 1;
  }
  remaining -= dt * 1000.f;
  if (remaining > 0.f) {
    return 0;
  }
  if (rateMs <= 0) {
    remaining = 0.f;
    return Grid::WIDTH;
  }
  int count = 0;
  while (remaining <= 0.f && count < Grid::ACTUAL_HEIGHT) {
    remaining += static_cast<float>(rateMs);
    ++count;
  }
  return count;
}

PlaceResult PlayerInput::Apply(TetrisGame &game, Controls input, float dt,
                               int delay, int rate, int sdf) {
  auto active = [&](Action a) {
    return input.Pressed(a) || input.Held(a);
  };
  const int dir = int(active(Action::Right)) - int(active(Action::Left));
  const bool lrPressed =
      input.Pressed(Action::Left) || input.Pressed(Action::Right);

  if (game.IsGameOver()) {
    *this = {};
    return {};
  }
  if (!game.CanAct()) {
    if (game.IsClearingLines()) {
      // Preserve DAS charge across line-clear delay and buffer IHS/IRS.
      m_horizontal.ChargeOnly(dir, lrPressed, dt, delay);
      m_vertical = {};
      if (input.Pressed(Action::Hold)) {
        m_bufferedHold = true;
      }
      if (input.Pressed(Action::Flip180)) {
        m_bufferedRot = 2;
      } else if (input.Pressed(Action::Clockwise)) {
        m_bufferedRot = 1;
      } else if (input.Pressed(Action::Counter)) {
        m_bufferedRot = 3;
      }
      game.QueueInitialInput(m_bufferedHold, m_bufferedRot);
    } else {
      *this = {};
    }
    return {};
  }

  m_bufferedHold = false;
  m_bufferedRot = 0;

  if (input.Pressed(Action::Hold)) {
    game.HoldPiece();
    return {};
  }
  if (input.Pressed(Action::Left)) {
    game.RecordManualPress();
  }
  if (input.Pressed(Action::Right)) {
    game.RecordManualPress();
  }
  if (input.Pressed(Action::Flip180)) {
    game.RecordManualPress();
    game.Rotate180();
  } else {
    if (input.Pressed(Action::Clockwise)) {
      game.RecordManualPress();
      game.Rotate();
    }
    if (input.Pressed(Action::Counter)) {
      game.RecordManualPress();
      game.Rotate(false);
    }
  }
  const int moves = m_horizontal.Steps(dir, lrPressed, dt, delay, rate);
  for (int i = 0; i < moves; i++) {
    dir > 0 ? game.MoveRight() : game.MoveLeft();
  }
  if (input.Pressed(Action::Drop)) {
    return game.Drop();
  }
  const float fallSec = game.FallInterval();
  if (sdf <= 0 || (game.Mode() != GameMode::Zen && fallSec <= 0.f)) {
    if (active(Action::Soft)) {
      game.SonicDrop();
    }
    m_vertical = {};
  } else {
    const float baseSec = (fallSec > 0.f) ? fallSec : 1.0f;
    const int softRateMs = std::clamp(
        static_cast<int>(std::lround((baseSec * 1000.f) / static_cast<float>(sdf))),
        1, 200);
    const int down = m_vertical.Steps(active(Action::Soft),
                                      input.Pressed(Action::Soft), dt, 0,
                                      softRateMs);
    for (int i = 0; i < down; i++) {
      game.MoveDown();
    }
  }
  return {};
}
