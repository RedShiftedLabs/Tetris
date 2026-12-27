#pragma once

#include "Controls.h"
#include "GameMode.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct ReplaySpan {
  uint32_t ticks = 1;
  uint16_t pressed = 0;
  uint16_t held = 0;
};

struct ReplayData {
  GameMode mode = GameMode::Sprint;
  uint32_t seed = 0;
  int startLevel = 1;
  int targetLines = 40;
  int delay = 150;
  int rate = 50;
  int sdf = 20;
  int finalScore = 0;
  int finalLines = 0;
  int elapsedMs = 0;
  std::string playerName = "YOU";
  std::vector<ReplaySpan> spans;

  [[nodiscard]] bool Empty() const { return spans.empty(); }
  [[nodiscard]] uint32_t TotalTicks() const;
  [[nodiscard]] bool Save(const std::filesystem::path &file) const;
  [[nodiscard]] static std::optional<ReplayData>
  Load(const std::filesystem::path &file);
  [[nodiscard]] static std::vector<uint8_t>
  SerializeBytes(const ReplayData &data, uint64_t savedUnixMs = 0);
  [[nodiscard]] static std::optional<ReplayData>
  ParseBytes(std::span<const uint8_t> bytes);

  static std::filesystem::path LastPath(const std::filesystem::path &dir);
  static std::filesystem::path BestPath(const std::filesystem::path &dir,
                                        GameMode mode, int targetLines = 40);
};

class ReplayRecorder {
public:
  void Begin(const TetrisGame &game, int delay, int rate, int sdf,
             const std::string &playerName);
  void RecordTick(Controls controls);
  [[nodiscard]] ReplayData Finish(const TetrisGame &game) const;

private:
  ReplayData m_data;
};

class ReplayReader {
public:
  void Reset(const ReplayData &data);
  bool NextTick(Controls &out);
  [[nodiscard]] bool Finished() const { return m_finished; }
  [[nodiscard]] uint32_t TickIndex() const { return m_tickIndex; }

private:
  const ReplayData *m_data = nullptr;
  size_t m_spanIndex = 0;
  uint32_t m_spanOffset = 0;
  uint32_t m_tickIndex = 0;
  bool m_finished = true;
};
