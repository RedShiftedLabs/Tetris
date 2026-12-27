#pragma once
#include "UI/Theme.h"
#include <string_view>

namespace Avatar {
std::string_view Name(int id);
std::string_view FrameName(int frame);
glm::vec4 Color(int frame);
void Draw(const Theme::Canvas &ui, glm::vec2 center, float size, int id,
          int frame, bool selected = false);
} // namespace Avatar
