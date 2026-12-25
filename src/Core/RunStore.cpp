#include "RunStore.h"
#include "BinarySave.h"
#include "TetrisGame.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr std::array Slots{"marathon", "sprint", "ultra", "zen", "daily"};
constexpr int8_t NoHold = -1;
constexpr uint32_t kMaxCheckpointBytes = 4096u;

bool ValidPiece(int type) {
  return type >= 0 && type < int(TetrominoType::COUNT);
}
} // namespace

RunStore::RunStore(std::filesystem::path directory)
    : m_directory(std::move(directory)) {}

std::filesystem::path RunStore::Path(GameMode mode) const {
  const auto index = size_t(mode);
  if (m_directory.empty() || index >= Slots.size()) {
    return {};
  }
  return m_directory / (std::string("run-") + Slots[index] + ".tsav");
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

  BinarySave::Writer w;
  w.Reserve(256);
  const auto &piece = g.Current();
  w.WriteU8(static_cast<uint8_t>(g.Mode()));
  w.WriteU32(g.Seed());
  w.WriteU8(static_cast<uint8_t>(g.m_startLevel));
  w.WriteU16(static_cast<uint16_t>(g.m_targetLines));

  w.WriteI32(g.m_score);
  w.WriteI32(g.m_totalLinesCleared);
  w.WriteI32(g.m_pieces);
  w.WriteI32(g.m_comboCount);
  w.WriteI32(g.m_bestCombo);
  w.WriteI32(g.m_spins);
  w.WriteI32(g.m_perfects);
  w.WriteI32(g.m_quads);
  w.WriteI32(g.m_totalAttack);
  w.WriteI32(g.m_finesseFaults);
  w.WriteBool(g.m_difficult);

  w.WriteU8(static_cast<uint8_t>(piece.GetType()));
  w.WriteU8(static_cast<uint8_t>(piece.GetRotation()));
  w.WriteU8(static_cast<uint8_t>(static_cast<int8_t>(piece.GetX())));
  w.WriteU8(static_cast<uint8_t>(static_cast<int8_t>(piece.GetY())));
  w.WriteU8(static_cast<uint8_t>(
      g.m_heldPiece ? static_cast<int8_t>(g.m_heldPiece->GetType()) : NoHold));
  w.WriteBool(g.m_canSwap);
  w.WriteBool(g.m_rotated);

  w.WriteF64(g.m_elapsed);
  w.WriteF64(g.m_fallTimer);
  w.WriteF64(g.m_lockTimer);
  w.WriteU8(static_cast<uint8_t>(g.m_lockResets));
  w.WriteBool(g.m_clearingLines);
  w.WriteF64(g.m_clearAnimationTimer);

  // Nibble-pack 22x10 board cells into 110 bytes (values 0..8).
  for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; x += 2) {
      const auto lo = static_cast<uint8_t>(g.m_grid.getCell(x, y) & 0x0F);
      const auto hi =
          static_cast<uint8_t>(g.m_grid.getCell(x + 1, y) & 0x0F);
      w.WriteU8(static_cast<uint8_t>(lo | (hi << 4)));
    }
  }

  return BinarySave::WriteFile(path, BinarySave::SaveKind::RunCheckpoint,
                               w.Data(), false);
}

std::shared_ptr<TetrisGame> RunStore::LoadFromFile(
    const std::filesystem::path &path,
    std::optional<GameMode> expectedMode, AudioManager *audio) {
  const auto packet = BinarySave::ReadFile(
      path, BinarySave::SaveKind::RunCheckpoint, kMaxCheckpointBytes, false);
  if (!packet) {
    return {};
  }

  BinarySave::Reader r(packet->payload);
  uint8_t savedMode = 0, startLevel = 0;
  uint16_t targetLines = 0;
  uint32_t seed = 0;
  if (!r.ReadU8(savedMode) || !r.ReadU32(seed) || !r.ReadU8(startLevel) ||
      !r.ReadU16(targetLines) || savedMode >= Slots.size()) {
    return {};
  }
  const auto mode = static_cast<GameMode>(savedMode);
  if (expectedMode && mode != *expectedMode) {
    return {};
  }
  if (startLevel < 1 || startLevel > 20 || targetLines < 1 ||
      targetLines > 1000) {
    return {};
  }

  auto game = std::make_shared<TetrisGame>(mode, audio, seed, false, startLevel,
                                           targetLines);
  auto &g = *game;

  uint8_t type = 0, rotation = 0, rawX = 0, rawY = 0, rawHeld = 0,
          lockResets = 0;
  bool difficult = false, canSwap = false, rotated = false,
       clearingLines = false;
  double fallT = 0.0, lockT = 0.0, clearT = 0.0;
  if (!r.ReadI32(g.m_score) || !r.ReadI32(g.m_totalLinesCleared) ||
      !r.ReadI32(g.m_pieces) || !r.ReadI32(g.m_comboCount) ||
      !r.ReadI32(g.m_bestCombo) || !r.ReadI32(g.m_spins) ||
      !r.ReadI32(g.m_perfects) || !r.ReadI32(g.m_quads) ||
      !r.ReadI32(g.m_totalAttack) || !r.ReadI32(g.m_finesseFaults) ||
      !r.ReadBool(difficult) || !r.ReadU8(type) || !r.ReadU8(rotation) ||
      !r.ReadU8(rawX) || !r.ReadU8(rawY) || !r.ReadU8(rawHeld) ||
      !r.ReadBool(canSwap) || !r.ReadBool(rotated) || !r.ReadF64(g.m_elapsed) ||
      !r.ReadF64(fallT) || !r.ReadF64(lockT) ||
      !r.ReadU8(lockResets) || !r.ReadBool(clearingLines) ||
      !r.ReadF64(clearT)) {
    return {};
  }
  g.m_difficult = difficult;
  g.m_canSwap = canSwap;
  g.m_rotated = rotated;
  g.m_lockResets = lockResets;
  g.m_clearingLines = clearingLines;
  g.m_fallTimer = static_cast<float>(fallT);
  g.m_lockTimer = static_cast<float>(lockT);
  g.m_clearAnimationTimer = static_cast<float>(clearT);

  auto decodeI8 = [](uint8_t v) -> int {
    return (v >= 128u) ? static_cast<int>(v) - 256 : static_cast<int>(v);
  };
  const int x = decodeI8(rawX);
  const int y = decodeI8(rawY);
  const int held = decodeI8(rawHeld);

  if (!ValidPiece(type) || rotation >= Tetromino::MAX_ROTATIONS || x < -2 ||
      x > Grid::WIDTH + 1 || y < -2 || y > Grid::ACTUAL_HEIGHT + 1 ||
      (held != NoHold && !ValidPiece(held)) || (held == NoHold && !g.m_canSwap)) {
    return {};
  }
  if (g.m_score < 0 || g.m_score > 2000000000 || g.m_pieces < 0 ||
      g.m_pieces > 1000000 || g.m_totalLinesCleared < 0 ||
      g.m_totalLinesCleared > g.m_pieces * 4 || g.m_comboCount < 0 ||
      g.m_comboCount > g.m_bestCombo ||
      (mode == GameMode::Sprint && g.m_totalLinesCleared >= g.m_targetLines)) {
    return {};
  }
  for (int count : {g.m_bestCombo, g.m_spins, g.m_perfects, g.m_quads}) {
    if (count < 0 || count > g.m_pieces) {
      return {};
    }
  }
  auto timer = [](double value, double limit) {
    return std::isfinite(value) && value >= 0 && value < limit;
  };
  if (!timer(g.m_elapsed, mode == GameMode::Ultra ? 120 : 2000000) ||
      !timer(g.m_fallTimer, 1) ||
      !timer(g.m_clearAnimationTimer, TetrisGame::CLEAR_ANIMATION_DURATION) ||
      !timer(g.m_lockTimer,
             g.m_clearingLines ? 2000000 : TetrisGame::LOCK_DELAY) ||
      g.m_lockResets < 0 || g.m_lockResets > TetrisGame::MAX_LOCK_RESETS) {
    return {};
  }

  for (int row = 0; row < Grid::ACTUAL_HEIGHT; ++row) {
    bool full = true;
    for (int col = 0; col < Grid::WIDTH; col += 2) {
      uint8_t packed = 0;
      if (!r.ReadU8(packed)) {
        return {};
      }
      const int v0 = packed & 0x0F;
      const int v1 = (packed >> 4) & 0x0F;
      if (v0 > Grid::CELL_GARBAGE || v1 > Grid::CELL_GARBAGE ||
          (row == 0 && (v0 || v1))) {
        return {};
      }
      g.m_grid.setCell(col, row, v0);
      g.m_grid.setCell(col + 1, row, v1);
      if (!v0 || !v1) {
        full = false;
      }
    }
    if (full) {
      g.m_linesToClear.push_back(row);
    }
  }
  if (!r.AtEnd() || g.m_clearingLines != !g.m_linesToClear.empty() ||
      g.m_linesToClear.size() > 4 ||
      (g.m_clearingLines && (!g.m_pieces || !g.m_canSwap))) {
    return {};
  }

  g.m_currentPiece = Tetromino(TetrominoType(type), static_cast<int8_t>(x),
                               static_cast<int8_t>(y));
  g.m_currentPiece.SetRotation(rotation);
  if (g.m_clearingLines) {
    for (auto block : g.m_currentPiece.GetBlocks()) {
      if (g.m_grid.getCell(x + block.x, y + block.y) !=
          1 + int(g.m_currentPiece.GetColor())) {
        return {};
      }
    }
  } else if (!g.Fits(g.m_currentPiece)) {
    return {};
  }

  if (held != NoHold) {
    g.m_heldPiece = Tetromino(TetrominoType(held));
  }
  g.m_level = g.m_startLevel + g.m_totalLinesCleared / 10;
  const int draws =
      g.m_pieces + int(g.m_heldPiece.has_value()) - int(g.m_clearingLines);
  for (int i = 0; i < draws; i++) {
    g.m_pieceGenerator.getNext();
  }
  return game;
}

std::shared_ptr<TetrisGame> RunStore::Load(GameMode mode,
                                           AudioManager *audio) const {
  const auto path = Path(mode);
  if (path.empty()) {
    return {};
  }
  return LoadFromFile(path, mode, audio);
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
  std::stable_sort(runs.begin(), runs.end(), [&](const auto &a, const auto &b) {
    return times[size_t(a->Mode())] > times[size_t(b->Mode())];
  });
  return runs;
}
