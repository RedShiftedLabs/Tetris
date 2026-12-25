#pragma once

#include "Theme.h"
#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

struct Button {
  std::string text;
  glm::vec2 center;
  glm::vec2 size;
  std::function<void()> onClick;
  glm::vec4 accent;
  std::string icon;
  float focus = 0;

  Button(std::string label, glm::vec2 center, glm::vec2 size,
         std::function<void()> action, glm::vec4 accent = Theme::Lime,
         std::string icon = {})
      : text(std::move(label)), center(center), size(size),
        onClick(std::move(action)), accent(accent), icon(std::move(icon)) {}

  [[nodiscard]] bool IsHovered(glm::vec2 mouse) const {
    return glm::all(glm::lessThanEqual(glm::abs(mouse - center), size * .5f));
  }

  void Update(float dt, bool selected) {
    if (Theme::ReducedMotion)
      focus = selected ? 1.f : 0.f;
    else
      focus += ((selected ? 1.f : 0.f) - focus) * std::clamp(18 * dt, 0.f, 1.f);
  }

  void Render(const Theme::Canvas &ui, bool selected) const;
};

inline void UpdateButtons(std::vector<Button> &buttons, int selected,
                          float dt) {
  for (size_t i = 0; i < buttons.size(); ++i)
    buttons[i].Update(dt, static_cast<int>(i) == selected);
}

inline void DrawButtons(const Theme::Canvas &ui,
                        const std::vector<Button> &buttons, int selected) {
  for (size_t i = 0; i < buttons.size(); ++i)
    buttons[i].Render(ui, static_cast<int>(i) == selected);
}
