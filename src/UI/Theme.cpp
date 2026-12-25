#include "Theme.h"
#include "Tetromino.h"
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace Theme {
namespace {
constexpr Palette kDarkCosmic{
    {0.034f, 0.031f, 0.088f, 1.0f},
    {0.080f, 0.071f, 0.164f, 1.0f},
    {0.136f, 0.124f, 0.243f, 1.0f},
    {0.254f, 0.236f, 0.416f, 1.0f},
    {0.683f, 0.675f, 0.820f, 1.0f},
    {0.978f, 0.968f, 1.000f, 1.0f},
    TetrisCell::GetColor(Color::Blue),
    TetrisCell::GetColor(Color::DarkGreen),
    TetrisCell::GetColor(Color::Green),
    TetrisCell::GetColor(Color::DarkPink),
    TetrisCell::GetColor(Color::Pink),
    TetrisCell::GetColor(Color::Cherry),
    TetrisCell::GetColor(Color::Red),
    {0.034f, 0.031f, 0.088f, 0.80f},
    {0.028f, 0.025f, 0.075f, 0.94f},
    {0.254f, 0.236f, 0.416f, 1.00f},
    {0.965f, 0.982f, 1.000f, 1.00f},
    {0.550f, 0.680f, 0.880f, 1.00f},
    {1.000f, 0.800f, 0.240f, 1.00f},
    {0.110f, 0.470f, 0.290f, 1.00f},
    {0.891f, 0.120f, 0.300f, 1.0f},
};

constexpr Palette kFrostLight{
    {0.875f, 0.922f, 0.980f, 1.0f},
    {0.960f, 0.980f, 1.000f, 0.94f},
    {0.845f, 0.900f, 0.968f, 1.0f},
    {0.580f, 0.695f, 0.855f, 1.0f},
    {0.295f, 0.375f, 0.515f, 1.0f},
    {0.080f, 0.125f, 0.225f, 1.0f},
    {0.145f, 0.385f, 0.865f, 1.0f},
    {0.110f, 0.495f, 0.265f, 1.0f},
    {0.175f, 0.615f, 0.225f, 1.0f},
    {0.485f, 0.260f, 0.785f, 1.0f},
    {0.785f, 0.205f, 0.545f, 1.0f},
    {0.805f, 0.115f, 0.285f, 1.0f},
    {0.820f, 0.195f, 0.165f, 1.0f},
    {0.310f, 0.440f, 0.640f, 0.24f},
    {0.032f, 0.044f, 0.095f, 0.96f},
    {0.420f, 0.615f, 0.865f, 1.00f},
    {1.000f, 1.000f, 1.000f, 1.0f},
    {0.680f, 0.800f, 0.940f, 1.0f},
    {0.880f, 0.590f, 0.060f, 1.0f},
    {0.090f, 0.430f, 0.260f, 1.0f},
    {0.825f, 0.115f, 0.265f, 1.0f},
};

float g_lightBlend = 0.0f;
float g_targetLight = 0.0f;
float g_winterBlend = 0.0f;
float g_targetWinter = 0.0f;
float g_boardLightBlend = 0.0f;
float g_targetBoardLight = 0.0f;

void ApplyInterpolatedPalette() {
  const float t = g_lightBlend;
  const float w = g_winterBlend;
  const float b = g_boardLightBlend;

  Ink = glm::mix(kDarkCosmic.ink, kFrostLight.ink, t);
  Surface = glm::mix(kDarkCosmic.surface, kFrostLight.surface, t);
  Raised = glm::mix(kDarkCosmic.raised, kFrostLight.raised, t);
  Edge = glm::mix(kDarkCosmic.edge, kFrostLight.edge, t);
  Muted = glm::mix(kDarkCosmic.muted, kFrostLight.muted, t);
  Paper = glm::mix(kDarkCosmic.paper, kFrostLight.paper, t);
  Blue = glm::mix(kDarkCosmic.blue, kFrostLight.blue, t);
  Green = glm::mix(kDarkCosmic.green, kFrostLight.green, t);
  Lime = glm::mix(kDarkCosmic.lime, kFrostLight.lime, t);
  Violet = glm::mix(kDarkCosmic.violet, kFrostLight.violet, t);
  Pink = glm::mix(kDarkCosmic.pink, kFrostLight.pink, t);
  Cherry = glm::mix(kDarkCosmic.cherry, kFrostLight.cherry, t);
  Red = glm::mix(kDarkCosmic.red, kFrostLight.red, t);
  ShadowColor = glm::mix(kDarkCosmic.shadow, kFrostLight.shadow, t);

  const glm::vec4 obsidianWell =
      glm::mix(kDarkCosmic.boardWell, kFrostLight.boardWell, t);
  const glm::vec4 frostSlateWell{0.115f, 0.175f, 0.300f, 0.96f};
  BoardWell = glm::mix(obsidianWell, frostSlateWell, b);

  const glm::vec4 darkIceRim =
      glm::mix(kDarkCosmic.edge, {0.42f, 0.68f, 0.98f, 1.0f}, w * 0.55f);
  BoardRim = glm::mix(darkIceRim, kFrostLight.boardBorder, t);

  SnowLit = glm::mix(kDarkCosmic.snowLit, kFrostLight.snowLit, t);
  SnowShadow = glm::mix(kDarkCosmic.snowShadow, kFrostLight.snowShadow, t);
  HolidayGold = glm::mix(kDarkCosmic.holidayGold, kFrostLight.holidayGold, t);
  Evergreen = glm::mix(kDarkCosmic.evergreen, kFrostLight.evergreen, t);
  HollyRed = glm::mix(kDarkCosmic.hollyRed, kFrostLight.hollyRed, t);
}
} // namespace

void SetTargetTheme(bool frostLight, bool winterActive, bool frostSlateBoard,
                    bool instant) {
  g_targetLight = frostLight ? 1.0f : 0.0f;
  g_targetWinter = winterActive ? 1.0f : 0.0f;
  g_targetBoardLight = frostSlateBoard ? 1.0f : 0.0f;
  if (instant || ReducedMotion) {
    g_lightBlend = g_targetLight;
    g_winterBlend = g_targetWinter;
    g_boardLightBlend = g_targetBoardLight;
  }
  ApplyInterpolatedPalette();
}

void UpdateTransition(float dt) {
  if (dt <= 0.0f) {
    return;
  }
  const float rate = ReducedMotion ? 1.0f : std::clamp(dt / 0.14f, 0.0f, 1.0f);
  auto stepTo = [rate](float &cur, float target) {
    cur += (target - cur) * rate;
    if (std::abs(target - cur) < 0.002f) {
      cur = target;
    }
  };
  stepTo(g_lightBlend, g_targetLight);
  stepTo(g_winterBlend, g_targetWinter);
  stepTo(g_boardLightBlend, g_targetBoardLight);
  ApplyInterpolatedPalette();
}

float LightBlend() { return g_lightBlend; }
float WinterBlend() { return g_winterBlend; }
float BoardLightBlend() { return g_boardLightBlend; }

glm::mat4 ModalPopProjection(glm::mat4 baseProj, glm::vec2 center, float t) {
  if (ReducedMotion || t >= 0.999f) {
    return baseProj;
  }
  const float clamped = std::clamp(t, 0.f, 1.f);
  const float u = clamped - 1.f;
  const float back = 1.f + 2.2f * u * u * u + 1.2f * u * u;
  const float pop = 0.92f + 0.08f * back;
  glm::mat4 m = glm::translate(baseProj, glm::vec3(center, 0.f));
  m = glm::scale(m, glm::vec3(pop, pop, 1.f));
  return glm::translate(m, glm::vec3(-center, 0.f));
}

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
                            glm::round(size), ShadowColor, radius, 0,
                            ShadowColor, projection);
  const glm::vec4 effectiveBorder =
      (g_winterBlend > 0.05f && border == Edge)
          ? glm::mix(border, FrostRim, 0.25f * g_winterBlend)
          : border;
  renderer.DrawRoundedPanel(pos, glm::round(size), fill, radius, stroke,
                            effectiveBorder, projection);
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
    Rect({center.x + (static_cast<float>(i) - 4.5f) * step, center.y},
         {step * .82f, size.y}, i < value ? color : Edge);
  }
}

void Canvas::Logo(glm::vec2 center, float width) const {
  struct Glyph {
    int width;
    glm::vec4 color;
    std::array<const char *, 10> rows;
  };
  const std::array<Glyph, 6> letters{{
      {9, Cherry, {"#########", "#########", "#########", "...###...", "...###...", "...###...", "...###...", "...###...", "...###...", "...###..."}},
      {8, Red,    {"########", "########", "###.....", "###.....", "#######.", "#######.", "###.....", "###.....", "########", "########"}},
      {9, Lime,   {"#########", "#########", "#########", "...###...", "...###...", "...###...", "...###...", "...###...", "...###...", "...###..."}},
      {9, Green,  {"########.", "#########", "###...###", "###...###", "###...###", "#########", "########.", "###.####.", "###..####", "###...###"}},
      {3, Blue,   {"###", "###", "###", "###", "###", "###", "###", "###", "###", "###"}},
      {8, Pink,   {".#######", "########", "###.....", "###.....", "#######.", ".#######", ".....###", ".....###", "########", "#######."}},
  }};
  constexpr int units = 9 + 8 + 9 + 9 + 3 + 8 + 5;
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
  const glm::vec4 logoShadow =
      g_lightBlend > 0.5f ? glm::mix(Ink, {0.15f, 0.24f, 0.42f, 1.f}, 0.7f)
                          : Ink;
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
            block(x + static_cast<float>(start),
                  static_cast<float>(y) + 1.f,
                  static_cast<float>(i - start), 1.95f, logoShadow);
          } else if (layer == 1) {
            block(x + static_cast<float>(start),
                  static_cast<float>(y) + .5f,
                  static_cast<float>(i - start), 2,
                  glm::mix(letter.color, logoShadow, .5f));
          } else {
            block(x + static_cast<float>(start), static_cast<float>(y),
                  static_cast<float>(i - start), 1,
                  Tint(letter.color, y < 4 ? .13f : .02f));
            for (int j = start; j < i; ++j) {
              if (!y || letter.rows[y - 1][j] == '.')
                block(x + static_cast<float>(j), static_cast<float>(y), 1,
                      .38f, Tint(letter.color, .52f));
            }
          }
        }
      }
    }
    if (u >= 5) {
      float shine = x + (letter.rows[0][0] == '.' ? 1.f : 0.f);
      block(shine + .46f, .5f, .65f, .65f, {1.f, 1.f, 1.f, 1.f});
      block(shine + 1.11f, 1.15f, .44f, .44f, Tint(letter.color, .75f));
    }
    x += static_cast<float>(letter.width + 1);
  }
  renderer.EndBatchQuads();
}

void Canvas::Dialog(glm::vec2 screen, glm::vec2 size, float scale,
                    float opacity, bool drawBackdrop) const {
  if (drawBackdrop) {
    const glm::vec4 dim =
        g_lightBlend > 0.5f ? glm::vec4(0.10f, 0.16f, 0.28f, 0.62f * opacity)
                            : Alpha(Ink, .84f * opacity);
    Rect(screen * .5f, screen, dim);
  }
  Panel(screen * .5f, size, scale, Surface, Edge);
}

void Canvas::Background(glm::vec2 screen, bool menu, float intensity,
                        float danger, bool kingArena) const {
  float time = ReducedMotion
                   ? 0.f
                   : static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;
  renderer.DrawBackdrop(screen, Blue, Violet, time, menu, intensity, danger,
                        kingArena, g_lightBlend);
  if (!menu || screen.x < screen.y * 1.30f)
    return;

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
    const float aura =
        ReducedMotion ? 0.5f : 0.5f + 0.5f * std::sin(phase * 1.3f);
    const float auraR = tile * (1.75f + 0.16f * aura);
    renderer.DrawRoundedPanel(center - glm::vec2(auraR),
                              glm::vec2(auraR * 2.f),
                              Alpha(color, 0.055f + 0.025f * aura), auraR, 0,
                              color, projection);
    for (int layer = 1; layer >= 0; --layer) {
      for (auto cell : piece.GetBlocks()) {
        auto offset = (glm::vec2(cell.x, -cell.y) - pivot) * tile;
        auto model = glm::translate(
            basis,
            glm::vec3(offset.x, offset.y - static_cast<float>(layer) * tile * .16f,
                      0));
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
