#include "Button.h"
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cmath>

void Button::Render(const Theme::Canvas &ui, bool selected) const {
  using namespace Theme;
  const float s = size.y / 64;
  const float radius = std::round(11 * s);
  const auto pos = glm::round(center - size * .5f +
                              glm::vec2(0, ReducedMotion ? 0 : 2 * focus * s));
  const auto bounds = glm::round(size);
  const auto mid = pos + bounds * .5f;
  const bool compact = size.x < size.y * 3.6f;
  const auto highlight =
      Tint(accent, accent == Cherry || accent == Blue ? .38f : .11f);
  const auto surface = selected ? highlight : Raised;
  const float ticks =
      ReducedMotion ? 0.f
                    : static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;
  const float breathe =
      (!ReducedMotion && focus > 0.02f) ? (0.5f + 0.5f * std::sin(ticks * 5.2f))
                                        : 0.f;
  const auto stroke =
      selected ? Tint(highlight, 0.48f + 0.18f * breathe)
               : glm::mix(Edge, accent, .33f);
  const auto shadow =
      selected ? glm::mix(accent, Ink, .42f) : glm::mix(Edge, Ink, .48f);
  const auto depth = glm::vec2(0, std::round(5 * s));

  if (focus > .01f) {
    const auto extra = glm::vec2((6.f + 2.5f * breathe) * s);
    ui.renderer.DrawRoundedPanel(
        pos - extra, bounds + extra * 2.f,
        Alpha(accent, (.15f + .07f * breathe) * focus), radius + extra.x, 0,
        accent, ui.projection);
  }
  ui.renderer.DrawRoundedPanel(pos - depth, bounds, shadow, radius, 0, shadow,
                               ui.projection);
  float sheen = 0.0f;
  float sheenPhase = 0.0f;
  if (!ReducedMotion && focus > 0.02f) {
    const float cycle = std::fmod(ticks, 2.6f) / 2.6f;
    sheen = focus * 0.85f;
    // Active sweep over first 42% of cycle, resting calmly otherwise.
    sheenPhase = cycle < 0.42f ? (cycle / 0.42f) : -0.5f;
  }
  ui.renderer.DrawRoundedPanel(pos, bounds, surface, radius,
                               std::max(1.f, 2 * s), stroke, ui.projection,
                               sheen, sheenPhase);
  const glm::vec4 onSel = OnAccent(highlight);
  if (!icon.empty()) {
    const auto iconCenter =
        text.empty() ? mid : glm::vec2(pos.x + 39 * s, mid.y);
    const float iconPulse =
        (!ReducedMotion && selected)
            ? (1.f + 0.07f * focus * std::sin(ticks * 6.5f))
            : 1.f;
    ui.Icon(icon, iconCenter,
            static_cast<float>(text.empty() ? 26 : 24) * s * iconPulse,
            selected ? onSel : Tint(accent, .20f));
  }
  if (!text.empty()) {
    ui.Label(text, mid, static_cast<float>(compact ? 17 : 21) * s,
             selected ? onSel : Paper, "Title",
             size.x - static_cast<float>(icon.empty() ? 26 : 118) * s);
    if (selected && !compact) {
      const float caretOffset =
          ReducedMotion ? 0.f : (2.2f * focus * std::sin(ticks * 6.5f) * s);
      // Small stepped caret, also visible when navigating without a mouse.
      for (int i = -2; i <= 2; ++i)
        ui.Rect({pos.x + size.x -
                     static_cast<float>(29 + std::abs(i) * 3) * s + caretOffset,
                 mid.y + 3.f * static_cast<float>(i) * s},
                glm::vec2(6, 3) * s, onSel);
    }
  }
}
