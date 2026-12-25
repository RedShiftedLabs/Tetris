#include "Button.h"
#include <SDL3/SDL_timer.h>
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
  const auto stroke =
      selected ? Tint(highlight, .48f) : glm::mix(Edge, accent, .33f);
  const auto shadow =
      selected ? glm::mix(accent, Ink, .42f) : glm::mix(Edge, Ink, .48f);
  const auto depth = glm::vec2(0, std::round(5 * s));

  if (focus > .01f) {
    const auto extra = glm::vec2(6 * s);
    ui.renderer.DrawRoundedPanel(pos - extra, bounds + extra * 2.f,
                                 Alpha(accent, .15f * focus), radius + extra.x,
                                 0, accent, ui.projection);
  }
  ui.renderer.DrawRoundedPanel(pos - depth, bounds, shadow, radius, 0, shadow,
                               ui.projection);
  float sheen = 0.0f;
  float sheenPhase = 0.0f;
  if (!ReducedMotion && focus > 0.02f) {
    const float cycle = static_cast<float>(SDL_GetTicks() % 2600) / 2600.f;
    sheen = focus * 0.85f;
    // Active sweep over first 42% of cycle, resting calmly otherwise.
    sheenPhase = cycle < 0.42f ? (cycle / 0.42f) : -0.5f;
  }
  ui.renderer.DrawRoundedPanel(pos, bounds, surface, radius,
                               std::max(1.f, 2 * s), stroke, ui.projection,
                               sheen, sheenPhase);
  if (!icon.empty()) {
    const auto iconCenter =
        text.empty() ? mid : glm::vec2(pos.x + 39 * s, mid.y);
    ui.Icon(icon, iconCenter, (text.empty() ? 26 : 24) * s,
            selected ? Ink : Tint(accent, .20f));
  }
  if (!text.empty()) {
    ui.Label(text, mid, (compact ? 17 : 21) * s, selected ? Ink : Paper,
             "Title", size.x - (icon.empty() ? 26 : 118) * s);
    if (selected && !compact) {
      // Small stepped caret, also visible when navigating without a mouse.
      for (int i = -2; i <= 2; ++i)
        ui.Rect(
            {pos.x + size.x - (29 + std::abs(i) * 3) * s, mid.y + 3 * i * s},
            glm::vec2(6, 3) * s, Ink);
    }
  }
}
