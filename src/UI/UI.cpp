#include "UI.h"
#include "Icons.h"
#include "InputManager.h"
#include "RenderUtils.h"
#include "Seasonal/WinterWorld.h"
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

using namespace Theme;

namespace {
constexpr float Cell = 35;
constexpr float Rail = 198;
constexpr float BoardWidth = Grid::WIDTH * Cell;
constexpr float BoardHeight = Grid::VISIBLE_HEIGHT * Cell;

std::string FormatRate(double val, const char *suffix) {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(1) << val << suffix;
  return oss.str();
}

std::string FormatCommaInt(int64_t val) {
  const bool neg = val < 0;
  std::string raw = std::to_string(neg ? -val : val);
  std::string out;
  out.reserve(raw.size() + raw.size() / 3 + 1);
  for (size_t i = 0; i < raw.size(); ++i) {
    if (i > 0 && (raw.size() - i) % 3 == 0) {
      out.push_back(',');
    }
    out.push_back(raw[i]);
  }
  return neg ? ("-" + out) : out;
}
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
  m_displayScore = 0;
  m_level = 1;
  m_quads = 0;
  m_spins = 0;
  m_pieces = 0;
  m_holdType = -1;
  m_nextType = -1;
  m_canHold = true;
  m_b2b = false;
  m_scorePulse = m_levelPulse = m_rimPulse = m_holdPulse = m_nextPulse = 0;
  m_rimColor = Lime;
}

void UI::Update(float dt, const TetrisGame &game) {
  m_scorePulse = std::max(0.f, m_scorePulse - dt * 2.7f);
  m_levelPulse = std::max(0.f, m_levelPulse - dt);
  m_rimPulse = std::max(0.f, m_rimPulse - dt * 1.85f);
  m_holdPulse = std::max(0.f, m_holdPulse - dt * 3.8f);
  m_nextPulse = std::max(0.f, m_nextPulse - dt * 4.2f);

  const auto held = game.GetHeldPiece();
  const int curHold = held ? static_cast<int>(held->GetType()) : -1;
  const int curNext = static_cast<int>(game.GetNextPiece(0).GetType());
  if ((m_canHold && !game.CanHold()) ||
      (curHold >= 0 && curHold != m_holdType)) {
    m_holdPulse = 1.f;
  }
  if (m_nextType >= 0 &&
      (curNext != m_nextType || game.Pieces() != m_pieces)) {
    m_nextPulse = 1.f;
  }

  if (m_score < game.GetScore()) {
    m_scorePulse = 1;
  }
  if (m_level < game.GetLevel()) {
    m_levelPulse = 1;
    m_rimPulse = 1.f;
    m_rimColor = Lime;
  } else if (game.B2BActive() &&
             (game.Quads() > m_quads || game.Spins() > m_spins)) {
    m_rimPulse = 1.f;
    m_rimColor = m_b2b ? glm::vec4(1.f, 0.78f, 0.18f, 1.f) : Pink;
  }

  const auto target = static_cast<float>(game.GetScore());
  if (ReducedMotion || target < m_displayScore) {
    m_displayScore = target;
  } else if (m_displayScore < target) {
    const float diff = target - m_displayScore;
    const float step = std::max(diff * std::min(1.f, dt * 14.f), 60.f * dt);
    m_displayScore = std::min(target, m_displayScore + step);
  }

  if (ReducedMotion) {
    m_scorePulse = m_levelPulse = m_rimPulse = m_holdPulse = m_nextPulse = 0;
  }
  m_score = game.GetScore();
  m_level = game.GetLevel();
  m_quads = game.Quads();
  m_spins = game.Spins();
  m_pieces = game.Pieces();
  m_holdType = curHold;
  m_nextType = curNext;
  m_canHold = game.CanHold();
  m_b2b = game.B2BActive();
}

void UI::RenderBoard(const Canvas &ui, float danger) const {
  const auto size = glm::vec2(BoardWidth, BoardHeight) * m_scale;
  const glm::vec2 center(m_boardCenter.x, m_screen.y - m_boardCenter.y);
  const float time = static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;
  const float pulse =
      ReducedMotion ? 0.85f
                    : 0.55f + 0.45f * std::sin(time * (6.f + 6.f * danger));
  glm::vec4 borderColor =
      danger > 0.f ? glm::mix(BoardRim, Cherry, danger * pulse) : BoardRim;
  if (m_rimPulse > 0.01f) {
    borderColor = glm::mix(borderColor, m_rimColor, m_rimPulse * 0.85f);
  }
  ui.Panel(center, size + glm::vec2(18 * m_scale), m_scale, BoardWell,
           borderColor);
  ui.Rect(center, size, BoardWell);
  // Inlaid corner markers keep the playfield distinct from the side panels.
  for (int x : {-1, 1}) {
    for (int y : {-1, 1}) {
      const auto corner =
          center + glm::vec2(x, y) * (size * .5f + glm::vec2(5 * m_scale));
      auto color =
          y < 0 ? (x < 0 ? Pink : Lime) : (x < 0 ? Tint(Blue, .25f) : Cherry);
      if (m_rimPulse > 0.01f) {
        color = glm::mix(color, m_rimColor, m_rimPulse * 0.7f);
      }
      if (danger >= 0.5f) {
        color = glm::mix(color, Cherry, danger * pulse);
      }
      ui.Rect(corner - glm::vec2(static_cast<float>(x) * 12 * m_scale, 0),
              glm::vec2(28, 4) * m_scale, color);
      ui.Rect(corner - glm::vec2(0, static_cast<float>(y) * 12 * m_scale),
              glm::vec2(4, 28) * m_scale, color);
    }
  }
}

void UI::Stats(const Canvas &ui, const TetrisGame &game, int best,
               const TetrisGame *pbGhost, int pbTimeMs,
               std::string_view ghostLabel, int ghostTargetScore) const {
  (void)ghostLabel;
  (void)ghostTargetScore;
  const float s = m_scale;
  const float h = m_portrait ? 250.f : 348.f;
  const auto center = m_portrait ? At(189, 197) : At(-302, 64);
  const auto at = [&](float x, float y) {
    return center + glm::vec2(x, y * h / 348) * s;
  };
  const float label = std::max(10.f, 13 * s);
  const float number = static_cast<float>(m_portrait ? 18 : 22) * s;
  ui.Panel(center, glm::vec2(Rail, h) * s, s);
  const bool sprint = game.Mode() == GameMode::Sprint;
  const bool ultra = game.Mode() == GameMode::Ultra;
  const std::string modeTitle =
      sprint ? ("Sprint " + std::to_string(game.GoalLines()) + "L")
             : ModeName(game.Mode());
  if (game.B2BActive()) {
    const float b2bWave =
        ReducedMotion
            ? 0.f
            : 0.5f +
                  0.5f * std::sin(static_cast<float>(SDL_GetTicks() % 3600000) /
                                  1000.f * 7.f);
    const float pillScale = s * (1.f + 0.04f * b2bWave);
    const glm::vec4 b2bColor =
        glm::mix(Pink, glm::vec4(1.f, 0.78f, 0.18f, 1.f), 0.28f * b2bWave);
    ui.Label(modeTitle, at(-78, 140), label, Lime, "Title", 104 * s, 0);
    ui.Pill(at(56, 140), glm::vec2(46, 18) * pillScale, "B2B", pillScale,
            b2bColor, Paper);
  } else {
    ui.Label(modeTitle, at(0, 140), label, Lime, "Title", 166 * s);
  }
  ui.Label(sprint ? FormatTime(game.ElapsedMs())
                  : PaddedNumber(static_cast<int>(std::lround(m_displayScore)),
                                 6),
           at(0, 98), (25 + m_scorePulse * 2) * s,
           glm::mix(Paper, Lime, m_scorePulse), "Title", 166 * s);
  ui.Icon(ICON_FA_TROPHY, at(-71, 50), 17 * s, Pink);
  ui.Label("BEST", at(-34, 50), label * .90f, Muted, "Default", 45 * s);
  ui.Label(sprint ? (best ? FormatTime(best) : "--:--.--")
                  : PaddedNumber(std::max(best, game.GetScore()), 6),
           at(80, 50), label, Paper, "Default", 90 * s, 1);
  ui.Rect(at(0, 22), {156 * s, 1.5f * s}, Edge);
  ui.Label("Level", at(-78, -11), label, Pink, "Default", 80 * s, 0);
  ui.Label(PaddedNumber(game.GetLevel(), 2), at(78, -11),
           number * .92f * (1.f + .26f * m_levelPulse),
           glm::mix(Paper, Pink, m_levelPulse), "Title", 68 * s, 1);
  ui.Label("Lines", at(-78, -48), label, Tint(Blue, .55f), "Default", 80 * s,
           0);
  ui.Label(sprint ? (std::to_string(game.GetLinesCleared()) + "/" +
                     std::to_string(game.GoalLines()))
                  : std::to_string(game.GetLinesCleared()),
           at(78, -48), number * .92f, Paper, "Title", 80 * s, 1);

  const int faults = game.FinesseFaults();
  ui.Label(FormatRate(game.PiecesPerSec(), " PPS"), at(-78, -83), label * .90f,
           Tint(Blue, .6f), "Default", 92 * s, 0);
  ui.Label(std::to_string(faults) + "F", at(78, -83), label * .90f,
           faults == 0 ? Lime : Pink, "Default", 64 * s, 1);

  if (ultra) {
    if (pbGhost) {
      ui.Label("Time left", at(0, -108), label * .88f, Muted, "Default");
      ui.Label(FormatTime(std::max(0, 120000 - game.ElapsedMs())), at(0, -131),
               number * .90f, game.ElapsedMs() > 110000 ? Cherry : Lime,
               "Title", 166 * s);
      const int diff = game.GetScore() - pbGhost->GetScore();
      const std::string pace = (diff >= 0 ? "+" : "-") +
                               FormatCommaInt(std::abs(diff)) +
                               " pts vs GHOST";
      ui.Label(pace, at(0, -155), std::max(9.f, 10.f * s),
               diff >= 0 ? Lime : Cherry, "Default", 168 * s);
    } else {
      ui.Label("Time left", at(0, -116), label * .92f, Muted, "Default");
      ui.Label(FormatTime(std::max(0, 120000 - game.ElapsedMs())), at(0, -148),
               number, game.ElapsedMs() > 110000 ? Cherry : Lime, "Title",
               166 * s);
    }
    return;
  }
  const int goal = std::max(1, game.GoalLines());
  const int linesMod = game.GetLinesCleared() % 10;
  const int segments =
      sprint ? std::clamp((game.GetLinesCleared() * 10) / goal, 0, 10)
             : linesMod;
  ui.Meter(at(0, -120), glm::vec2(161, 10) * s, segments, Pink);

  if (sprint && pbGhost) {
    const float ghostFrac =
        std::clamp(static_cast<float>(pbGhost->GetLinesCleared()) /
                       static_cast<float>(goal),
                   0.f, 1.f);
    const float barW = 161.f * s;
    const float markerX = at(0, -120).x - barW * 0.5f + barW * ghostFrac;
    ui.Rect({markerX, at(0, -120).y}, glm::vec2(3.f * s, 15.f * s), Lime);
    const int diff = game.GetLinesCleared() - pbGhost->GetLinesCleared();
    const std::string pace =
        (diff == 0 && pbTimeMs > 0)
            ? ("PB " + FormatTime(pbTimeMs))
            : ((diff >= 0 ? "+" : "") + std::to_string(diff) +
               "L vs GHOST");
    ui.Label(pace, at(0, -147), std::max(9.f, 10.5f * s),
             diff >= 0 ? Lime : Cherry, "Default", 168 * s);
  } else if (!sprint && pbGhost && game.Mode() != GameMode::Zen) {
    const int diff = game.GetScore() - pbGhost->GetScore();
    const std::string pace = (diff >= 0 ? "+" : "-") +
                             FormatCommaInt(std::abs(diff)) +
                             " pts vs GHOST";
    ui.Label(pace, at(0, -147), std::max(9.f, 10.5f * s),
             diff >= 0 ? Lime : Cherry, "Default", 168 * s);
  } else {
    ui.Label(sprint ? std::to_string(std::max(0, goal - game.GetLinesCleared())) +
                          " remaining"
             : game.Mode() == GameMode::Zen
                 ? "Hard drop to lock"
                 : std::to_string(10 - linesMod) + " to level up",
             at(0, -147), std::max(9.f, 10.5f * s), Muted, "Default", 168 * s);
  }
}

void UI::GhostBoard(const Canvas &ui, const TetrisGame &ghost, int pbTimeMs,
                    std::string_view ghostLabel, int ghostTargetScore) const {
  (void)ghostTargetScore;
  const float s = m_scale;
  const auto center = At(-485, 0);
  ui.Panel(center, glm::vec2(138, 286) * s, s, Surface, Pink);
  const std::string header(ghostLabel.empty() ? "PB GHOST" : ghostLabel);
  ui.Label(header, center + glm::vec2(0, 124 * s), 12 * s, Pink, "Title",
           124 * s);
  ui.Rect(center + glm::vec2(0, -8 * s), glm::vec2(114, 224) * s, BoardWell);

  const float cellSize = 10.8f * s;
  auto drawCell = [&](int x, int y, glm::vec4 col) {
    if (y < Grid::BUFFER_ZONE || y >= Grid::ACTUAL_HEIGHT)
      return;
    const float px = center.x + (static_cast<float>(x) - 4.5f) * cellSize;
    const float py =
        center.y - 8.f * s +
        (9.5f - static_cast<float>(y - Grid::BUFFER_ZONE)) * cellSize;
    ui.Rect({px, py}, glm::vec2(cellSize * 0.9f), col);
  };
  for (int y = Grid::BUFFER_ZONE; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      const int v = ghost.GetGrid().getCell(x, y);
      if (v > 0) {
        auto col = v == Grid::CELL_GARBAGE
                       ? TetrisCell::GarbageColor()
                       : TetrisCell::PieceColor(Color(v - 1));
        drawCell(x, y, Alpha(col, 0.72f));
      }
    }
  }
  if (ghost.CanAct()) {
    const auto &cur = ghost.Current();
    auto col = TetrisCell::PieceColor(cur.GetColor());
    for (const auto &b : cur.GetBlocks()) {
      drawCell(cur.GetX() + b.x, cur.GetY() + b.y, col);
    }
  }
  const std::string footer =
      (ghost.Mode() == GameMode::Sprint)
          ? (std::to_string(ghost.GetLinesCleared()) + "/" +
             std::to_string(ghost.GoalLines()) +
             (pbTimeMs > 0 ? ("  " + FormatTime(pbTimeMs)) : ""))
          : (FormatCommaInt(ghost.GetScore()) + " pts · " +
             std::to_string(ghost.GetLinesCleared()) + "L");
  ui.Label(footer, center + glm::vec2(0, -129 * s), 10 * s, Muted, "Default",
           128 * s);
}

void UI::Preview(const Canvas &ui, glm::vec2 center, const TetrisGame &game,
                 bool hold, const Bindings &bindings,
                 const InputManager *input) const {
  const auto piece =
      hold ? game.GetHeldPiece() : std::optional{game.GetNextPiece()};
  const float s = m_scale;
  const float h = m_portrait ? 128.f : 216.f;
  const bool dimmedHold = hold && !game.CanHold();
  const glm::vec4 panelFill =
      dimmedHold ? Alpha(BoardWell, 0.78f) : Alpha(Surface, 0.90f);
  const glm::vec4 panelBorder =
      dimmedHold ? Alpha(Edge, 0.48f)
                 : (hold && piece ? glm::mix(Edge, Pink, 0.25f) : Edge);
  ui.Panel(center, glm::vec2(Rail, h) * s, s, panelFill, panelBorder);
  auto header =
      center + glm::vec2(0, (h * .5f - static_cast<float>(m_portrait ? 24 : 35)) * s);
  const auto accent = hold ? (game.CanHold() ? Pink : Muted) : Lime;
  ui.Label(hold ? "Hold" : "Next", header,
           static_cast<float>(m_portrait ? 15 : 17) * s, accent);
  for (int sign : {-1, 1})
    ui.Rect(header + glm::vec2(static_cast<float>(sign) * 61 * s, 0),
            glm::vec2(30, 2) * s, glm::mix(Edge, accent, .45f));
  auto content =
      center - glm::vec2(0, static_cast<float>(m_portrait ? 17 : 21) * s);
  if (!hold) {
    const float pulse = ReducedMotion ? 0.f : m_nextPulse * m_nextPulse;
    const glm::vec2 pedSize =
        glm::vec2(m_portrait ? 142 : 156, m_portrait ? 44 : 86) * s *
        (1.f + 0.05f * pulse);
    const glm::vec2 pedCenter = center + glm::vec2(0, 2 * s);
    ui.renderer.DrawRoundedPanel(
        glm::round(pedCenter - pedSize * .5f), glm::round(pedSize),
        glm::mix(Alpha(Raised, 0.74f), Alpha(Lime, 0.24f), pulse * 0.55f),
        8 * s, std::max(1.f, s),
        glm::mix(Alpha(Lime, 0.42f), Paper, pulse * 0.55f), ui.projection);
    RenderUtils::RenderPiecePreview(&ui.renderer, *piece, pedCenter,
                                    static_cast<float>(m_portrait ? 20 : 31) * s *
                                        (1.f + 0.12f * pulse));
    for (int i = 1; i < 5; i++)
      RenderUtils::RenderPiecePreview(
          &ui.renderer, game.GetNextPiece(i),
          center + glm::vec2(45 * (static_cast<float>(i) - 2.5f),
                             static_cast<float>(m_portrait ? -39 : -64)) *
                       s,
          10 * s);
  } else if (piece) {
    const float pulse = ReducedMotion ? 0.f : m_holdPulse * m_holdPulse;
    const glm::vec2 pedSize =
        glm::vec2(m_portrait ? 142 : 154, m_portrait ? 54 : 88) * s *
        (1.f + 0.06f * pulse);
    const glm::vec4 baseFill =
        dimmedHold ? Alpha(Ink, 0.52f) : Alpha(Raised, 0.58f);
    const glm::vec4 baseBorder =
        dimmedHold ? Alpha(Edge, 0.30f) : Alpha(Pink, 0.35f);
    ui.renderer.DrawRoundedPanel(
        glm::round(content - pedSize * .5f), glm::round(pedSize),
        glm::mix(baseFill, Alpha(Pink, 0.26f), pulse * 0.55f), 8 * s,
        std::max(1.f, s),
        glm::mix(baseBorder, dimmedHold ? Pink : Paper, pulse * 0.6f),
        ui.projection);
    RenderUtils::RenderPiecePreview(&ui.renderer, *piece, content,
                                    static_cast<float>(m_portrait ? 30 : 35) * s *
                                        (1.f + 0.14f * pulse));
  } else {
    const bool usePad = input && input->UsingGamepad();
    const std::string prompt =
        usePad ? input->GamepadButtonName(bindings.pad[size_t(Action::Hold)], 0,
                                          true)
               : SDL_GetScancodeName(
                     SDL_Scancode(bindings.keys[size_t(Action::Hold)]));
    ui.Key(prompt, content + glm::vec2(0, 13 * s), 74, s);
    ui.Label("Press to hold", content - glm::vec2(0, 17 * s),
             std::max(9.f, 11 * s), Muted, "Default", 166 * s);
  }
}

void UI::Controls(const Canvas &ui, const Bindings &bindings,
                  const InputManager *input) const {
  float s = m_scale;
  const bool usePad = input && input->UsingGamepad();
  if (!m_portrait) {
    ui.Panel(At(302, -72), glm::vec2(Rail, 364) * s, s);
    if (usePad) {
      ui.Icon(ICON_FA_GAMEPAD, At(239, 82), 16 * s, Tint(Blue, .53f));
      ui.Label("Controls", At(314, 82), 16 * s, Tint(Blue, .53f));
    } else {
      ui.Label("Controls", At(302, 82), 16 * s, Tint(Blue, .53f));
    }
  }
  auto name = [&](int i) -> std::string {
    if (usePad) {
      return input->GamepadButtonName(bindings.pad[i], 0, true);
    }
    return SDL_GetScancodeName(SDL_Scancode(bindings.keys[i]));
  };
  for (int i = 0; i < 9; i++) {
    const int col = i % 3;
    const int row = i / 3;
    auto pos = m_portrait
                   ? At(static_cast<float>(-278 + col * 195),
                        static_cast<float>(-346 - row * 35))
                   : At(221, 43.f - static_cast<float>(i) * 32.f);
    float w = m_portrait ? 50.f : 63.f;
    std::string cap;
    if (i == 0) {
      if (usePad && bindings.pad[0] == SDL_GAMEPAD_BUTTON_DPAD_LEFT &&
          bindings.pad[1] == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
        cap = "D-L / R";
      } else {
        cap = name(0) + " " + name(1);
      }
    } else {
      cap = name(i + 1);
    }
    ui.Key(cap, pos + glm::vec2(w * s * .5f, 0), w, s);
    ui.Label(i == 0 ? "Move" : ActionNames[i + 1],
             pos + glm::vec2((w + 8) * s, 0), 12 * s, Paper, "Default",
             static_cast<float>(m_portrait ? 118 : 94) * s, 0);
  }
}

void UI::Render(const Canvas &ui, const TetrisGame &game, int best,
                const Bindings &bindings, const InputManager *input,
                bool isReplay, int replaySpeed, const TetrisGame *pbGhost,
                int pbTimeMs, std::string_view ghostLabel,
                int ghostTargetScore) const {
  ui.Logo(m_portrait ? At(189, 373) : At(-302, 314), Rail * m_scale);
  Stats(ui, game, best, pbGhost, pbTimeMs, ghostLabel, ghostTargetScore);
  if (!m_portrait && pbGhost && m_screen.x >= 1140 * m_scale) {
    GhostBoard(ui, *pbGhost, pbTimeMs, ghostLabel, ghostTargetScore);
  }
  Preview(ui, m_portrait ? At(189, -10) : At(302, 242), game, false, bindings,
          input);
  Preview(ui, m_portrait ? At(189, -156) : At(-302, -242), game, true,
          bindings, input);
  Controls(ui, bindings, input);
  if (isReplay) {
    ui.Label("REPLAY   " + std::to_string(replaySpeed) + "x",
             m_boardCenter - glm::vec2(0, (BoardHeight * .5f + 26) * m_scale),
             13 * m_scale, Tint(Blue, 0.55f), "Title");
  }
  const float danger = game.DangerLevel();
  if (danger >= 0.5f && !isReplay) {
    const float time = static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;
    const float pulse =
        ReducedMotion ? 0.9f
                      : 0.55f + 0.45f * std::sin(time * (6.f + 6.f * danger));
    ui.Label("DANGER",
             m_boardCenter - glm::vec2(0, (BoardHeight * .5f + 26) * m_scale),
             13 * m_scale, Alpha(Tint(Cherry, .35f * pulse), 0.7f + 0.3f * pulse),
             "Title");
  }
}

void UI::GatherWinterObstacles(Seasonal::WinterWorld &world,
                               bool hasPbGhost) const {
  const float s = m_scale;
  // Active Tetris board + rim: protect playfield & accumulate snow only on top frame
  const glm::vec2 boardPanelSize =
      glm::vec2(BoardWidth, BoardHeight) * s + glm::vec2(18.0f * s);
  world.RegisterObstacle({m_boardCenter, boardPanelSize, true, true, true, 1});

  const float statsH = m_portrait ? 250.0f : 348.0f;
  const glm::vec2 statsCenter = m_portrait ? At(189, 197) : At(-302, 64);
  world.RegisterObstacle(
      {statsCenter, glm::vec2(Rail, statsH) * s, true, true, false, 2});

  const float prevH = m_portrait ? 128.0f : 216.0f;
  world.RegisterObstacle({m_portrait ? At(189, -10) : At(302, 242),
                          glm::vec2(Rail, prevH) * s, true, true, false, 3});
  world.RegisterObstacle({m_portrait ? At(189, -156) : At(-302, -242),
                          glm::vec2(Rail, prevH) * s, true, true, false, 4});

  if (!m_portrait) {
    world.RegisterObstacle(
        {At(302, -72), glm::vec2(Rail, 364.0f) * s, true, true, false, 5});
    if (hasPbGhost && m_screen.x >= 1140.0f * s) {
      world.RegisterObstacle(
          {At(-485, 0), glm::vec2(138.0f, 286.0f) * s, true, true, false, 6});
    }
  }
}
