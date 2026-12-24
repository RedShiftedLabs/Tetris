#pragma once
#include "Profile.h"
#include "TetrisGame.h"
class InputManager;
struct Controls {
  uint16_t pressed = 0, held = 0;
  static constexpr uint16_t Mask(Action a) {
    return 1u << static_cast<int>(a);
  }
  [[nodiscard]] bool Pressed(Action a) const {
    return pressed & Mask(a);
  }
  [[nodiscard]] bool Held(Action a) const {
    return held & Mask(a);
  }
  static Controls Read(const InputManager &input, const Settings &settings,
                       int player = 0, bool shared = false);
};

class PlayerInput {
public:
  PlaceResult Apply(TetrisGame &game, Controls input, float dt, int delayMs,
                    int rateMs, int sdf = 20);

private:
  struct Repeat {
    int direction = 0;
    float remaining = 0;
    int Steps(int dir, bool pressed, float dt, int delayMs, int rateMs);
    void ChargeOnly(int dir, bool pressed, float dt, int delayMs);
  };
  Repeat m_horizontal, m_vertical;
  bool m_bufferedHold = false;
  int m_bufferedRot = 0;
};
