#include "RunStore.h"
#include "TetrisGame.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <utility>

namespace {
  constexpr std::array Slots{"marathon", "sprint", "ultra", "zen", "daily"};
  constexpr int NoHold = -1;

  bool ValidPiece(int type) {
    return type >= 0 && type < int(TetrominoType::COUNT);
  }
} // namespace

RunStore::RunStore(std::filesystem::path directory)
  : m_directory(std::move(directory)) {}

std::filesystem::path RunStore::Path(GameMode mode) const {
  const auto index = size_t(mode);
  if (m_directory.empty() || index >= Slots.size())
    return {};
  return m_directory / (std::string("run-") + Slots[index] + ".txt");
}

bool RunStore::Remove(GameMode mode) const {
  const auto path = Path(mode);
  if (path.empty()) {
    return false;
  }
  std::error_code error;
  std::filesystem::remove(path, error);
  return !error;
}

bool RunStore::Save(const TetrisGame &g) const {
  const auto path = Path(g.Mode());
  if (path.empty() || g.IsGameOver()) {
    return false;
  }

  // Only replace the previous checkpoint once the complete file is closed.
  auto temp = path;
  temp += ".tmp";
  std::ofstream out(temp, std::ios::binary);
  if (!out) {
    return false;
  }
  out.imbue(std::locale::classic());
  out << std::setprecision(std::numeric_limits<double>::max_digits10);
  const auto &piece = g.Current();
  out << "RUN2 " << int(g.Mode()) << ' ' << g.Seed() << ' ' << g.m_startLevel
      << ' ' << g.m_targetLines << '\n'
      << g.m_score << ' ' << g.m_totalLinesCleared << ' ' << g.m_pieces << ' '
      << g.m_comboCount << ' ' << g.m_bestCombo << ' ' << g.m_spins << ' '
      << g.m_perfects << ' ' << g.m_quads << ' ' << g.m_totalAttack << ' '
      << g.m_finesseFaults << ' ' << g.m_difficult << '\n'
      << int(piece.GetType()) << ' ' << int(piece.GetRotation()) << ' '
      << int(piece.GetX()) << ' ' << int(piece.GetY()) << ' '
      << (g.m_heldPiece ? int(g.m_heldPiece->GetType()) : NoHold) << ' '
      << g.m_canSwap << ' ' << g.m_rotated << '\n'
      << g.m_elapsed << ' ' << g.m_fallTimer << ' ' << g.m_lockTimer << ' '
      << g.m_lockResets << ' ' << g.m_clearingLines << ' '
      << g.m_clearAnimationTimer << '\n';
  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      out << g.m_grid.getCell(x, y);
    }
    out << '\n';
  }
  out.close();
  std::error_code error;
  if (out) {
    std::filesystem::rename(temp, path, error);
  }
  if (out && !error) {
    return true;
  }
  std::filesystem::remove(temp, error);
  return false;
}

std::shared_ptr<TetrisGame> RunStore::Load(GameMode mode,
    AudioManager *audio) const {
  const auto path = Path(mode);
  std::error_code error;
  if (path.empty() || std::filesystem::file_size(path, error) > 4096 || error)
    return {};
  std::ifstream in(path, std::ios::binary);
  in.imbue(std::locale::classic());
  std::string version;
  int savedMode;
  uint32_t seed;
  if (!(in >> version >> savedMode >> seed) ||
      (version != "RUN1" && version != "RUN2") || savedMode != int(mode))
    return {};

  int startLevel = 1;
  int targetLines = 40;
  if (version == "RUN2" && !(in >> startLevel >> targetLines))
    return {};
  if (startLevel < 1 || startLevel > 20 || targetLines < 1 || targetLines > 1000)
    return {};

  auto game = std::make_shared<TetrisGame>(mode, audio, seed, false, startLevel,
                                           targetLines);
  auto &g = *game;
  int type, rotation, x, y, held;
  bool readOk = false;
  if (version == "RUN2") {
    readOk = bool(
        in >> g.m_score >> g.m_totalLinesCleared >> g.m_pieces >>
        g.m_comboCount >> g.m_bestCombo >> g.m_spins >> g.m_perfects >>
        g.m_quads >> g.m_totalAttack >> g.m_finesseFaults >> g.m_difficult >>
        type >> rotation >> x >> y >> held >> g.m_canSwap >> g.m_rotated >>
        g.m_elapsed >> g.m_fallTimer >> g.m_lockTimer >> g.m_lockResets >>
        g.m_clearingLines >> g.m_clearAnimationTimer);
  } else {
    readOk = bool(
        in >> g.m_score >> g.m_totalLinesCleared >> g.m_pieces >>
        g.m_comboCount >> g.m_bestCombo >> g.m_spins >> g.m_perfects >>
        g.m_quads >> g.m_difficult >> type >> rotation >> x >> y >> held >>
        g.m_canSwap >> g.m_rotated >> g.m_elapsed >> g.m_fallTimer >>
        g.m_lockTimer >> g.m_lockResets >> g.m_clearingLines >>
        g.m_clearAnimationTimer);
  }
  if (!readOk)
    return {};

  // Validate values before narrowing coordinates, indexing shapes or advancing
  // the bag.
  if (!ValidPiece(type) || rotation < 0 ||
      rotation >= Tetromino::MAX_ROTATIONS || x < -2 || x > Grid::WIDTH + 1 ||
      y < -2 || y > Grid::ACTUAL_HEIGHT + 1 ||
      (held != NoHold && !ValidPiece(held)) || (held == NoHold && !g.m_canSwap))
    return {};
  if (g.m_score < 0 || g.m_score > 2000000000 || g.m_pieces < 0 ||
      g.m_pieces > 1000000 || g.m_totalLinesCleared < 0 ||
      g.m_totalLinesCleared > g.m_pieces * 4 || g.m_comboCount < 0 ||
      g.m_comboCount > g.m_bestCombo ||
      (mode == GameMode::Sprint && g.m_totalLinesCleared >= g.m_targetLines))
    return {};
  for (int count : {
         g.m_bestCombo, g.m_spins, g.m_perfects, g.m_quads
       })
    if (count < 0 || count > g.m_pieces)
      return {};
  auto timer = [](double value, double limit) {
    return std::isfinite(value) && value >= 0 && value < limit;
  };
  if (!timer(g.m_elapsed, mode == GameMode::Ultra ? 120 : 2000000) ||
      !timer(g.m_fallTimer, 1) ||
      !timer(g.m_clearAnimationTimer, g.CLEAR_ANIMATION_DURATION) ||
      !timer(g.m_lockTimer, g.m_clearingLines ? 2000000 : g.LOCK_DELAY) ||
      g.m_lockResets < 0 || g.m_lockResets > g.MAX_LOCK_RESETS)
    return {};

  for (int row = 0; row < Grid::ACTUAL_HEIGHT; row++) {
    std::string cells;
    if (!(in >> cells) || cells.size() != Grid::WIDTH)
      return {};
    bool full = true;
    for (int col = 0; col < Grid::WIDTH; col++) {
      int value = cells[col] - '0';
      if (value < 0 || value > Grid::CELL_GARBAGE ||
          (row == 0 && value))
        return {};
      g.m_grid.setCell(col, row, value);
      if (!value) {
        full = false;
      }
    }
    if (full) {
      g.m_linesToClear.push_back(row);
    }
  }
  in >> std::ws;
  if (!in.eof() || g.m_clearingLines != !g.m_linesToClear.empty() ||
      g.m_linesToClear.size() > 4 ||
      (g.m_clearingLines && (!g.m_pieces || !g.m_canSwap)))
    return {};

  g.m_currentPiece = Tetromino(TetrominoType(type), x, y);
  g.m_currentPiece.SetRotation(rotation);
  if (g.m_clearingLines) {
    // While rows flash, the last piece has already been written into the grid.
    for (auto block : g.m_currentPiece.GetBlocks())
      if (g.m_grid.getCell(x + block.x, y + block.y) !=
          1 + int(g.m_currentPiece.GetColor()))
        return {};
  } else if (!g.Fits(g.m_currentPiece))
    return {};

  if (held != NoHold) {
    g.m_heldPiece = Tetromino(TetrominoType(held));
  }
  g.m_level = g.m_startLevel + g.m_totalLinesCleared / 10;
  // The constructor consumed the opening piece. Only the first hold draws
  // an extra one. A clear defers its next draw until the rows collapse.
  const int draws =
    g.m_pieces + int(g.m_heldPiece.has_value()) - int(g.m_clearingLines);
  for (int i = 0; i < draws; i++) {
    g.m_pieceGenerator.getNext();
  }
  return game;
}

std::vector<std::shared_ptr<TetrisGame>>
RunStore::List(AudioManager *audio) const {
  std::vector<std::shared_ptr<TetrisGame>> runs;
  std::array<std::filesystem::file_time_type, Slots.size()> times{};
  for (size_t i = 0; i < Slots.size(); i++) {
    auto mode = GameMode(i);
    if (auto game = Load(mode, audio)) {
      std::error_code error;
      times[i] = std::filesystem::last_write_time(Path(mode), error);
      runs.push_back(std::move(game));
    }
  }
  std::stable_sort(runs.begin(), runs.end(), [&](const auto & a, const auto & b) {
    return times[size_t(a->Mode())] > times[size_t(b->Mode())];
  });
  return runs;
}
