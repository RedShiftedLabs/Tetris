#include "UI.h"
#include "Icons.h"
#include "RenderUtils.h"
#include <algorithm>

using namespace Theme;

namespace {
constexpr float Cell = 35;
constexpr float Rail = 198;
constexpr float BoardWidth = Grid::WIDTH * Cell;
constexpr float BoardHeight = Grid::VISIBLE_HEIGHT * Cell;
} // namespace

glm::vec2 UI::At(float x, float y) const {
  return m_screen * .5f + glm::vec2(x, y) * m_scale;
}

glm::vec2 UI::ActionCenter() const {
  return m_portrait ? At(189, -270) : At(302, -316);
}

void UI::OnResize(glm::vec2 screen, TetrisGame &game, Renderer *renderer) {
  m_screen = screen;
  m_portrait = screen.x < screen.y * .9f;
  m_scale = m_portrait ? Fit(screen, 628, 906) : Fit(screen, 870, 788);
  m_boardCenter = m_portrait ? At(-113, 50) : At(0, 0);
  // Gameplay uses a top-left origin. Keep both projections on the same grid.
  const auto top = glm::vec2(m_boardCenter.x, screen.y - m_boardCenter.y);
  game.SetBoardLayout(top -
                          glm::vec2(BoardWidth, BoardHeight) * (.5f * m_scale),
                      Cell * m_scale, renderer);
}

void UI::Reset() {
  m_score = 0;
  m_level = 1;
  m_scorePulse = m_levelPulse = 0;
}

void UI::Update(float dt, const TetrisGame &game) {
  m_scorePulse = std::max(0.f, m_scorePulse - dt * 2.7f);
  m_levelPulse = std::max(0.f, m_levelPulse - dt);
  if (m_score < game.GetScore())
    m_scorePulse = 1;
  if (m_level < game.GetLevel())
    m_levelPulse = 1;
  if (ReducedMotion)
    m_scorePulse = m_levelPulse = 0;
  m_score = game.GetScore();
  m_level = game.GetLevel();
}

void UI::RenderBoard(const Canvas &ui) const {
  const auto size = glm::vec2(BoardWidth, BoardHeight) * m_scale;
  const glm::vec2 center(m_boardCenter.x, m_screen.y - m_boardCenter.y);
  ui.Panel(center, size + glm::vec2(18 * m_scale), m_scale, Surface,
           Tint(Edge, .18f));
  ui.Rect(center, size, Ink);
  // Inlaid corner markers keep the playfield distinct from the side panels.
  for (int x : {-1, 1}) {
    for (int y : {-1, 1}) {
      const auto corner =
          center + glm::vec2(x, y) * (size * .5f + glm::vec2(5 * m_scale));
      const auto color =
          y < 0 ? (x < 0 ? Pink : Lime) : (x < 0 ? Tint(Blue, .25f) : Cherry);
      ui.Rect(corner - glm::vec2(x * 12 * m_scale, 0),
              glm::vec2(28, 4) * m_scale, color);
      ui.Rect(corner - glm::vec2(0, y * 12 * m_scale),
              glm::vec2(4, 28) * m_scale, color);
    }
  }
}

void UI::Stats(const Canvas &ui, const TetrisGame &game, int best) const {
  const float s = m_scale;
  const float h = m_portrait ? 250 : 348;
  const auto center = m_portrait ? At(189, 197) : At(-302, 64);
  const auto at = [&](float x, float y) {
    return center + glm::vec2(x, y * h / 348) * s;
  };
  const float label = std::max(10.f, 13 * s);
  const float number = (m_portrait ? 18 : 22) * s;
  ui.Panel(center, glm::vec2(Rail, h) * s, s);
  bool sprint = game.Mode() == GameMode::Sprint;
  bool ultra = game.Mode() == GameMode::Ultra;
  ui.Label(ModeName(game.Mode()), at(0, 138), label, Lime, "Title", 166 * s);
  ui.Label(sprint ? FormatTime(game.ElapsedMs())
                  : PaddedNumber(game.GetScore(), 6),
           at(0, 95), (26 + m_scorePulse * 2) * s,
           glm::mix(Paper, Lime, m_scorePulse), "Title", 166 * s);
  ui.Icon(ICON_FA_TROPHY, at(-71, 45), 18 * s, Pink);
  ui.Label("BEST", at(-37, 45), label * .92f, Muted, "Default", 45 * s);
  ui.Label(sprint ? (best ? FormatTime(best) : "--:--.--")
                  : PaddedNumber(std::max(best, game.GetScore()), 6),
           at(80, 45), label, Paper, "Default", 90 * s, 1);
  ui.Rect(at(0, 12), {156 * s, 1.5f * s}, Edge);
  ui.Label("Level", at(-78, -25), label, Pink, "Heading", 80 * s, 0);
  ui.Label(PaddedNumber(game.GetLevel(), 2), at(78, -25), number,
           glm::mix(Paper, Pink, m_levelPulse), "Title", 68 * s, 1);
  ui.Label("Lines", at(-78, -73), label, Tint(Blue, .55f), "Heading", 80 * s,
           0);
  ui.Label(std::to_string(game.GetLinesCleared()), at(78, -73), number, Paper,
           "Title", 68 * s, 1);
  if (ultra) {
    ui.Label("Time left", at(0, -112), label, Muted, "Heading");
    ui.Label(FormatTime(120000 - game.ElapsedMs()), at(0, -148), number,
             game.ElapsedMs() > 110000 ? Cherry : Lime, "Title", 166 * s);
    return;
  }
  int lines = game.GetLinesCleared() % 10;
  ui.Meter(at(0, -119), glm::vec2(161, 10) * s,
           sprint ? game.GetLinesCleared() / 4 : lines, Pink);
  ui.Label(sprint ? std::to_string(std::max(0, 40 - game.GetLinesCleared())) +
                        " remaining"
           : game.Mode() == GameMode::Zen
               ? "Hard drop to lock"
               : std::to_string(10 - lines) + " to level up",
           at(0, -146), std::max(9.f, 11 * s), Muted, "Default", 168 * s);
}

void UI::Preview(const Canvas &ui, glm::vec2 center, const TetrisGame &game,
                 bool hold, const Bindings &bindings) const {
  const auto piece =
      hold ? game.GetHeldPiece() : std::optional{game.GetNextPiece()};
  const float s = m_scale;
  float h = m_portrait ? 128 : 216;
  ui.Panel(center, glm::vec2(Rail, h) * s, s);
  auto header = center + glm::vec2(0, (h * .5f - (m_portrait ? 24 : 35)) * s);
  const auto accent = hold ? (game.CanHold() ? Pink : Muted) : Lime;
  ui.Label(hold ? "Hold" : "Next", header, (m_portrait ? 15 : 17) * s, accent);
  for (int sign : {-1, 1})
    ui.Rect(header + glm::vec2(sign * 61 * s, 0), glm::vec2(30, 2) * s,
            glm::mix(Edge, accent, .45f));
  auto content = center - glm::vec2(0, (m_portrait ? 17 : 21) * s);
  if (!hold) {
    RenderUtils::RenderPiecePreview(&ui.renderer, *piece,
                                    center + glm::vec2(0, 2 * s),
                                    (m_portrait ? 20 : 31) * s);
    for (int i = 1; i < 5; i++)
      RenderUtils::RenderPiecePreview(
          &ui.renderer, game.GetNextPiece(i),
          center + glm::vec2(45 * (i - 2.5f), m_portrait ? -39 : -64) * s,
          10 * s);
  } else if (piece) {
    RenderUtils::RenderPiecePreview(&ui.renderer, *piece, content,
                                    (m_portrait ? 30 : 35) * s);
  } else {
    ui.Key(
        SDL_GetScancodeName(SDL_Scancode(bindings.keys[size_t(Action::Hold)])),
        content + glm::vec2(0, 13 * s), 74, s);
    ui.Label("Press to hold", content - glm::vec2(0, 17 * s),
             std::max(9.f, 11 * s), Muted, "Default", 166 * s);
  }
}

void UI::Controls(const Canvas &ui, const Bindings &bindings) const {
  float s = m_scale;
  if (!m_portrait) {
    ui.Panel(At(302, -72), glm::vec2(Rail, 364) * s, s);
    ui.Label("Controls", At(302, 74), 16 * s, Tint(Blue, .53f));
  }
  auto name = [&](int i) {
    return std::string(SDL_GetScancodeName(SDL_Scancode(bindings.keys[i])));
  };
  for (int i = 0; i < 8; i++) {
    auto pos = m_portrait ? At(-286 + (i % 4) * 147, -352 - (i / 4) * 44)
                          : At(221, 30 - i * 36);
    float w = m_portrait ? 50 : 63;
    ui.Key(i == 0 ? name(0) + " " + name(1) : name(i + 1),
           pos + glm::vec2(w * s * .5f, 0), w, s);
    ui.Label(i == 0 ? "Move" : ActionNames[i + 1],
             pos + glm::vec2((w + 8) * s, 0), 12 * s, Paper, "Default",
             (m_portrait ? 82 : 94) * s, 0);
  }
}

void UI::Render(const Canvas &ui, const TetrisGame &game, int best,
                const Bindings &bindings) const {
  ui.Logo(m_portrait ? At(189, 373) : At(-302, 314), Rail * m_scale);
  Stats(ui, game, best);
  Preview(ui, m_portrait ? At(189, -10) : At(302, 242), game, false, bindings);
  Preview(ui, m_portrait ? At(189, -156) : At(-302, -242), game, true,
          bindings);
  Controls(ui, bindings);
}
