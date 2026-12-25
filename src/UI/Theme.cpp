#include "Theme.h"
#include "Tetromino.h"
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace Theme {
std::string PaddedNumber(int value, size_t width) {
  auto digits = std::to_string(value);
  if (digits.size() < width)
    digits.insert(0, width - digits.size(), '0');
  return digits;
}

void Canvas::Rect(glm::vec2 center, glm::vec2 size, glm::vec4 color) const {
  auto pos = glm::round(center - size * .5f);
  renderer.DrawQuad(glm::vec3(pos, 0), glm::max(glm::round(size), glm::vec2(1)),
                    color);
}

void Canvas::Panel(glm::vec2 center, glm::vec2 size, float scale,
                   glm::vec4 fill, glm::vec4 border) const {
  float stroke = std::max(1.f, std::round(1.5f * scale));
  float radius = std::min(size.y * .25f, std::round(12 * scale));
  auto pos = glm::round(center - size * .5f);
  renderer.DrawRoundedPanel(pos - glm::vec2(0, std::round(4 * scale)),
                            glm::round(size), Alpha(Ink, .8f), radius, 0, Ink,
                            projection);
  renderer.DrawRoundedPanel(pos, glm::round(size), fill, radius, stroke, border,
                            projection);
}

void Canvas::Pill(glm::vec2 center, glm::vec2 size, const std::string &text,
                  float scale, glm::vec4 accent, glm::vec4 textColor) const {
  const auto snappedSize = glm::round(size);
  const auto pos = glm::round(center - snappedSize * .5f);
  const float stroke = std::max(1.f, std::round(1.25f * scale));
  const float radius = snappedSize.y * .45f;
  const glm::vec4 fill = Alpha(glm::mix(accent, Ink, .70f), .92f);
  renderer.DrawRoundedPanel(pos, snappedSize, fill, radius, stroke, accent,
                            projection);
  Label(text, center, std::max(8.5f, snappedSize.y * .56f), textColor,
        "Title", snappedSize.x - 8.f * scale);
}

void Canvas::Label(const std::string &text, glm::vec2 center, float height,
                   glm::vec4 color, const char *font, float maxWidth,
                   float alignment) const {
  // Align to the capital height so changing digits never move the baseline.
  float scale = height / std::max(1.f, fonts.MeasureText(font, "H", 1).y);
  float width = fonts.MeasureText(font, text, scale).x;
  if (maxWidth > 0 && width > maxWidth) {
    scale *= maxWidth / width;
    height *= maxWidth / width;
    width = maxWidth;
  }
  const auto pos =
      glm::round(center - glm::vec2(alignment * width, .5f * height));
  fonts.RenderText(font, projection, text, pos.x, pos.y, scale, color);
}

void Canvas::Icon(const std::string &icon, glm::vec2 center, float height,
                  glm::vec4 color) const {
  fonts.RenderCenteredIcon(projection, icon, center, height, color);
}

void Canvas::Key(const std::string &key, glm::vec2 center, float width,
                 float scale, bool icon) const {
  const auto size = glm::vec2(width, 25) * scale;
  renderer.DrawRoundedPanel(glm::round(center - size * .5f), glm::round(size),
                            Raised, 5 * scale, std::max(1.f, scale), Edge,
                            projection);
  if (icon)
    Icon(key, center, 13 * scale, Paper);
  else
    Label(key, center, std::max(9.f, 11 * scale), Paper, "Title",
          size.x - 6 * scale);
}

void Canvas::Meter(glm::vec2 center, glm::vec2 size, int value,
                   glm::vec4 color) const {
  float step = size.x / 10;
  for (int i = 0; i < 10; ++i) {
    Rect({center.x + (i - 4.5f) * step, center.y}, {step * .82f, size.y},
         i < value ? color : Edge);
  }
}

void Canvas::Dialog(glm::vec2 screen, glm::vec2 size, float scale,
                    float opacity) const {
  Rect(screen * .5f, screen, Alpha(Ink, .84f * opacity));
  Panel(screen * .5f, size, scale, Surface, Edge);
}

// A hand-lettered pixel wordmark. Each run is a horizontal span on a 10-row
// grid.
void Canvas::Logo(glm::vec2 center, float width) const {
  struct Glyph {
    int width;
    glm::vec4 color;
    std::array<const char *, 10> rows;
  };
  static constexpr Glyph t{9,
                           Cherry,
                           {"#########", "#########", "#########", "...###...",
                            "...###...", "...###...", "...###...", "...###...",
                            "...###...", "...###..."}};
  static constexpr std::array<Glyph, 6> letters{
      {t,
       {8,
        Red,
        {"########", "########", "###.....", "###.....", "#######.", "#######.",
         "###.....", "###.....", "########", "########"}},
       {9, Lime, t.rows},
       {9,
        Green,
        {"########.", "#########", "###...###", "###...###", "###...###",
         "#########", "########.", "###.####.", "###..####", "###...###"}},
       {3,
        Blue,
        {"###", "###", "###", "###", "###", "###", "###", "###", "###", "###"}},
       {8,
        Pink,
        {".#######", "########", "###.....", "###.....", "#######.", ".#######",
         ".....###", ".....###", "########", "#######."}}}};
  constexpr int units = [] {
    int w = letters.size() - 1; // single space between letters
    for (const auto &letter : letters)
      w += letter.width;
    return w;
  }();
  const float u = width / units;
  renderer.BeginBatchQuads();
  auto block = [&](float x, float y, float w, float h, glm::vec4 color) {
    auto low =
        glm::round(center + glm::vec2(x - units * .5f, 5.75f - y - h) * u);
    auto high =
        glm::round(center + glm::vec2(x + w - units * .5f, 5.75f - y) * u);
    auto model = glm::translate(glm::mat4(1), glm::vec3((low + high) * .5f, 0));
    renderer.AddQuadToBatch(glm::scale(model, glm::vec3(high - low, 1)), color);
  };
  float x = 0;
  for (const auto &letter : letters) {
    for (int layer = 2; layer >= 0; --layer) {
      for (int y = 0; y < 10; ++y) {
        const char *row = letter.rows[y];
        for (int i = 0; i < letter.width;) {
          if (row[i] == '.') {
            ++i;
            continue;
          }
          int start = i;
          while (row[i] == '#')
            ++i;
          if (layer == 2) {
            block(x + start, y + 1, i - start, 1.95f, Ink);
          } else if (layer == 1) {
            block(x + start, y + .5f, i - start, 2,
                  glm::mix(letter.color, Ink, .5f));
          } else {
            block(x + start, y, i - start, 1,
                  Tint(letter.color, y < 4 ? .13f : .02f));
            for (int j = start; j < i; ++j) {
              if (!y || letter.rows[y - 1][j] == '.')
                block(x + j, y, 1, .38f, Tint(letter.color, .52f));
            }
          }
        }
      }
    }
    if (u >= 5) {
      float shine = x + (letter.rows[0][0] == '.' ? 1 : 0);
      block(shine + .46f, .5f, .65f, .65f, Paper);
      block(shine + 1.11f, 1.15f, .44f, .44f, Tint(letter.color, .75f));
    }
    x += letter.width + 1;
  }
  renderer.EndBatchQuads();
}

void Canvas::Background(glm::vec2 screen, bool menu, float intensity,
                        float danger, bool kingArena) const {
  float time = ReducedMotion
                   ? 0.f
                   : static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;
  renderer.DrawBackdrop(screen, Blue, Violet, time, menu, intensity, danger,
                        kingArena);
  if (!menu || screen.x < screen.y * 1.30f)
    return;

  // Keep the middle clear for the action list, including in portrait windows.
  struct Decoration {
    TetrominoType type;
    float x, y, size, angle;
  };
  static constexpr Decoration ornaments[] = {
      {TetrominoType::T, .104f, .895f, 32, 18},
      {TetrominoType::S, .879f, .893f, 28, -17},
      {TetrominoType::I, .075f, .478f, 26, 72},
      {TetrominoType::O, .89f, .54f, 28, 13},
      {TetrominoType::Z, .136f, .181f, 27, -17},
      {TetrominoType::L, .894f, .186f, 35, -19},
      {TetrominoType::J, .804f, .061f, 19, 8}};
  const float scale = Fit(screen, 805, 770);
  for (const auto &item : ornaments) {

    auto piece = Tetromino(item.type);
    glm::vec2 pivot(0);
    for (auto cell : piece.GetBlocks())
      pivot += glm::vec2(cell.x, -cell.y) * .25f;
    const float phase = time * .68f + item.y * 14;
    auto center = screen * glm::vec2(item.x, item.y);
    center.y += 5 * scale * std::sin(phase);
    auto basis = glm::translate(glm::mat4(1), glm::vec3(center, 0));
    basis = glm::rotate(basis, glm::radians(item.angle + 2 * std::cos(phase)),
                        {0, 0, 1});
    const auto color = TetrisCell::PieceColor(piece.GetColor());
    const auto texture = renderer.GetOrCreateBlockTexture(color);
    float tile = item.size * scale;
    for (int layer = 1; layer >= 0; --layer) {
      for (auto cell : piece.GetBlocks()) {
        auto offset = (glm::vec2(cell.x, -cell.y) - pivot) * tile;
        auto model = glm::translate(
            basis, glm::vec3(offset.x, offset.y - layer * tile * .16f, 0));
        model = glm::scale(model, {.94f * tile, -.94f * tile, 1});
        if (layer == 1)
          renderer.DrawQuad(model, glm::mix(color, Ink, .5f));
        else
          renderer.DrawTexturedQuad(model, glm::vec4(1), texture);
      }
    }
  }
}
} // namespace Theme
