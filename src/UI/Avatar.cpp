#include "Avatar.h"
#include "Profile.h"
#include "Renderer.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Avatar {
namespace {
struct Portrait {
  std::string_view name;
  glm::vec4 fur;
  std::array<std::string_view, 12> pixels;
};
// Each row is painted in horizontal runs so even small portraits stay crisp.
constexpr Portrait portraits[] = {
    {"Mochi",
     {1, .64f, .27f, 1},
     {".mm......mm.", ".mpm....mpm.", ".mppm..mppm.", ".mmmmmmmmmms",
      ".mmwmwwmwmm.", "mmmmmwwmmmms", "mmkkmmmmkkms", "mwkkwwwwkkws",
      "wppwwkkwwppw", ".wwwkwwkwww.", "..wwwwwwww..", "...ssssss..."}},
    {"Orbit",
     {.29f, .84f, 1, 1},
     {".....pp.....", ".....ss.....", "..wwmmmmms..", ".wmmmmmmmms.",
      ".mkkkkkkkks.", "smkwwkkwwkss", "smkmmkkmmkss", ".mkkkkkkkks.",
      ".mmwwwwwwms.", "..ssssssss..", "...mppppm...", "..ssmmmmss.."}},
    {"Sprout",
     {.54f, .92f, .29f, 1},
     {"........mm..", "...mm..ms...", "....smms....", "..mmmmmmmm..",
      ".mwwmmmmmmm.", "mwwmmmmmmmms", "mmmmmmmmmmms", "mmkkmmmmkkms",
      "mwkkmkkmkkws", "mppwwwwwwpps", ".mwwwwwwwws.", "..ssssssss.."}},
    {"Luna",
     {.79f, .54f, 1, 1},
     {".mm......mm.", "mpwm....mwps", "mpwm....mwps", "mpwm....mwps",
      ".msmmmmmmss.", ".mwwwwwwwms.", "mwwwwwwwwwms", "mwwkwwwwkwms",
      "mwwkwppwkwms", "mppwwkkwwpps", ".mwwwwwwwms.", "..ssssssss.."}},
    {"Pip",
     {.34f, .55f, 1, 1},
     {".....mm.....", "...mmmmmm...", "..mwmmmmms..", ".mmmmmmmmms.",
      ".mwwwmmwwws.", "mmwwwwwwwwms", "mwwkkwwkkwws", "mwwkkwwkkwws",
      "mwppwyywppws", ".mwwwwwwwms.", "..swwwwwws..", "..yyy..yyy.."}},
    {"Ember",
     {1, .35f, .20f, 1},
     {".....m......", ".....mm.....", "..m..mmm....", "..mmmmmm..m.",
      ".mmmmmmmmmm.", ".mmmyymmmms.", "mmmyyyymmmms", "mmykyyyykyms",
      "mmykyyyykyms", ".myywyywyys.", ".ssywwwwyss.", "...ssssss..."}},
    {"Cosmo",
     {1, .5f, .76f, 1},
     {"...mmmmmm...", "..mwwmmmms..", ".mwmmmmmmms.", ".mmmmmmmmms.",
      "mmmmmmmmmmms", "mmwwmmmmwwms", "mmkkmmmmkkms", "mmkkmmmmkkms",
      "mppmmkkmmpps", ".mmmmmmmmms.", "mmssmmssmmss", ".s..ss..ss.."}},
    {"Sunny",
     {1, .84f, .23f, 1},
     {".....mm.....", "....mwwm....", "....mwwm....", "mmmmmmmmmmmm",
      "smmwmmmmmmms", ".smmmmmmmms.", "..mkkmmkkm..", "..mkkmmkkm..",
      ".mmppkkppms.", ".mmmmmmmmms.", ".mmms..smms.", ".ss......ss."}},
};
struct Frame {
  std::string_view name;
  glm::vec4 color;
};
constexpr Frame frames[] = {
    {"Iris", {.54f, .56f, 1, 1}},    {"Rose", {1, .41f, .68f, 1}},
    {"Mango", {1, .65f, .2f, 1}},    {"Honey", {1, .86f, .31f, 1}},
    {"Lime", {.64f, .94f, .21f, 1}}, {"Mint", {.28f, .94f, .73f, 1}},
    {"Ice", {.29f, .8f, 1, 1}},      {"Lilac", {.82f, .47f, 1, 1}}};
static_assert(std::size(portraits) == Settings::kAvatarCount);
static_assert(std::size(frames) == Settings::kFrameCount);
static_assert([] {
  for (const auto &portrait : portraits)
    for (auto row : portrait.pixels)
      if (row.size() != 12)
        return false;
  return true;
}());
} // namespace

std::string_view Name(int id) {
  return portraits[std::clamp(id, 0, Settings::kAvatarCount - 1)].name;
}
std::string_view FrameName(int id) {
  return frames[std::clamp(id, 0, Settings::kFrameCount - 1)].name;
}
glm::vec4 Color(int id) {
  return frames[std::clamp(id, 0, Settings::kFrameCount - 1)].color;
}

void Draw(const Theme::Canvas &ui, glm::vec2 center, float size, int id,
          int frame, bool selected) {
  const auto &p = portraits[std::clamp(id, 0, Settings::kAvatarCount - 1)];
  const auto accent = Color(frame);
  const glm::vec4 ink{.055f, .045f, .15f, 1};
  const auto fill = glm::mix(ink, accent, selected ? .48f : .21f);
  ui.renderer.DrawRoundedPanel(glm::round(center - glm::vec2(size / 2)),
                               glm::vec2(std::round(size)), fill, size * .19f,
                               size * (selected ? .066f : .033f),
                               selected ? glm::vec4(1) : accent, ui.projection);
  const float px = std::max(1.f, std::round(size / 16.f));
  const auto top = glm::round(center) + glm::vec2(-6, 6) * px;
  for (int y = 0; y < 12; ++y) {
    const auto row = p.pixels[y];
    for (int x = 0; x < 12;) {
      const char ch = row[x];
      int end = x + 1;
      while (end < 12 && row[end] == ch)
        ++end;
      if (ch != '.') {
        const auto color = ch == 'm'   ? p.fur
                           : ch == 's' ? glm::mix(p.fur, ink, .38f)
                           : ch == 'w' ? glm::vec4(.98f, .98f, 1, 1)
                           : ch == 'p' ? glm::vec4(1, .47f, .62f, 1)
                           : ch == 'y' ? glm::vec4(1, .78f, .16f, 1)
                                       : ink;
        ui.Rect(top + glm::vec2(float(x + end) / 2, -float(y) - .5f) * px,
                glm::vec2(end - x, 1) * px, color);
      }
      x = end;
    }
  }
}
} // namespace Avatar
