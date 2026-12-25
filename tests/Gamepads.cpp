#include "Controls.h"
#include "InputManager.h"
#include <iostream>

namespace {
  bool Fail(const char *msg) {
    std::cerr << msg << '\n';
    return false;
  }

  bool Exercise() {
    InputManager input;
    SDL_VirtualJoystickDesc desc{};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    auto a = SDL_AttachVirtualJoystick(&desc);
    auto b = SDL_AttachVirtualJoystick(&desc);
    if (!a || !b) {
      return Fail("AttachVirtualJoystick failed");
    }
    auto poll = [&] {
      SDL_Event event;
      while (SDL_PollEvent(&event)) {
        if ((event.type == SDL_EVENT_GAMEPAD_ADDED ||
             event.type == SDL_EVENT_GAMEPAD_REMOVED) &&
            (event.gdevice.which == a || event.gdevice.which == b)) {
          input.HandleEvent(event);
        }
        if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
            event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
          input.HandleEvent(event);
        }
      }
    };
    poll();
    auto *one = SDL_GetJoystickFromID(a);
    auto *two = SDL_GetJoystickFromID(b);
    if (!one || !two) {
      return Fail("GetJoystickFromID failed");
    }
    if (input.UsingGamepad() || !input.HasGamepad(0) || !input.HasGamepad(1)) {
      return Fail("Initial HasGamepad/UsingGamepad check failed");
    }
    if (!SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true) ||
        !SDL_SetJoystickVirtualButton(two, SDL_GAMEPAD_BUTTON_DPAD_DOWN, true)) {
      return Fail("SetJoystickVirtualButton failed");
    }
    poll();
    if (!input.UsingGamepad()) {
      return Fail("UsingGamepad did not become true on pad button");
    }
    if (input.GamepadButtonName(SDL_GAMEPAD_BUTTON_DPAD_LEFT, 0, true).empty() ||
        input.GamepadButtonName(SDL_GAMEPAD_BUTTON_SOUTH, 0, false).empty()) {
      return Fail("GamepadButtonName returned empty");
    }
    Settings settings;
    auto p1 = Controls::Read(input, settings, 0, true);
    auto p2 = Controls::Read(input, settings, 1, true);
    if (!p1.Pressed(Action::Left) || p1.Pressed(Action::Soft) ||
        !p2.Pressed(Action::Soft) || p2.Pressed(Action::Left)) {
      return Fail("Simultaneous pad Controls::Read failed");
    }
    TetrisGame g(GameMode::Zen);
    int start = static_cast<int8_t>(g.Current().GetX()) + 0;
    PlayerInput player;
    player.Apply(g, p1, .01f, 150, 50);
    input.ResetFrameState();
    auto held = Controls::Read(input, settings, 0, true);
    if (held.pressed || !held.Held(Action::Left)) {
      return Fail("Held pad check failed");
    }
    player.Apply(g, held, .21f, 150, 50);
    if (g.Current().GetX() != start - 3) {
      return Fail("Pad DAS repeat failed");
    }
    settings.Bind(1, size_t(Action::Drop), SDL_GAMEPAD_BUTTON_DPAD_DOWN, true);
    if (!Controls::Read(input, settings, 1, true).Held(Action::Drop)) {
      return Fail("Rebound P2 pad check failed");
    }

    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.scancode = SDL_SCANCODE_A;
    input.HandleEvent(key);
    key.type = SDL_EVENT_KEY_UP;
    input.HandleEvent(key);
    if (input.UsingGamepad()) {
      return Fail("UsingGamepad stayed true after key press");
    }
    if (!SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_DPAD_LEFT, false)) {
      return Fail("Release virtual button failed");
    }
    poll();
    if (!SDL_SetJoystickVirtualButton(one, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true)) {
      return Fail("Re-press virtual button failed");
    }
    poll();
    if (!input.UsingGamepad()) {
      return Fail("UsingGamepad did not return to true on re-press");
    }

    SDL_DetachVirtualJoystick(a);
    SDL_DetachVirtualJoystick(b);
    poll();
    if (input.UsingGamepad() || input.HasGamepad(0) || input.HasGamepad(1)) {
      return Fail("Detach did not clear HasGamepad/UsingGamepad");
    }
    return !Controls::Read(input, settings, 0, true).held &&
           !Controls::Read(input, settings, 1, true).held;
  }
} // namespace
int main() {
  if (!SDL_Init(SDL_INIT_GAMEPAD)) {
    return 1;
  }
  bool ok = Exercise();
  if (!ok)
    std::cerr << "Two-controller mapping or repeat failed. SDL reported "
              << SDL_GetError() << '\n';
  SDL_Quit();
  return ok ? 0 : 1;
}
