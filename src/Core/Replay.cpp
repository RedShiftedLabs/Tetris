#include "Replay.h"
#include "HighScoreManager.h"
#include "TetrisGame.h"
#include <algorithm>
#include <fstream>
#include <sstream>

namespace {
std::string ModeSlug(GameMode mode, int targetLines) {
  switch (mode) {
  case GameMode::Marathon:
    return "marathon";
  case GameMode::Sprint:
    return targetLines == 40 ? "sprint"
                             : ("sprint-" + std::to_string(targetLines));
  case GameMode::Ultra:
    return "ultra";
  case GameMode::Zen:
    return "zen";
  case GameMode::Daily:
    return "daily";
  default:
    return "solo";
  }
}
} // namespace

uint32_t ReplayData::TotalTicks() const {
  uint32_t total = 0;
  for (const auto &s : spans) {
    total += s.ticks;
  }
  return total;
}

std::filesystem::path ReplayData::LastPath(const std::filesystem::path &dir) {
  if (dir.empty()) {
    return {};
  }
  return dir / "replay-last.txt";
}

std::filesystem::path ReplayData::BestPath(const std::filesystem::path &dir,
                                           GameMode mode, int targetLines) {
  if (dir.empty() || IsVersus(mode)) {
    return {};
  }
  return dir / ("replay-best-" + ModeSlug(mode, targetLines) + ".txt");
}

bool ReplayData::Save(const std::filesystem::path &file) const {
  if (file.empty() || spans.empty()) {
    return false;
  }
  auto temp = file;
  temp += ".tmp";
  std::ofstream out(temp, std::ios::binary);
  if (!out) {
    return false;
  }
  out << "RPL1 " << static_cast<int>(mode) << ' ' << seed << ' ' << startLevel
      << ' ' << targetLines << ' ' << delay << ' ' << rate << ' ' << sdf << ' '
      << finalScore << ' ' << finalLines << ' ' << elapsedMs << ' '
      << HighScoreManager::SanitizeTag(playerName) << '\n';
  for (const auto &span : spans) {
    out << span.ticks << ' ' << span.pressed << ' ' << span.held << '\n';
  }
  out.close();
  std::error_code ec;
  if (out) {
    std::filesystem::rename(temp, file, ec);
  }
  if (out && !ec) {
    return true;
  }
  std::filesystem::remove(temp, ec);
  return false;
}

std::optional<ReplayData>
ReplayData::Load(const std::filesystem::path &file) {
  std::error_code ec;
  if (file.empty() || !std::filesystem::exists(file, ec) || ec ||
      std::filesystem::file_size(file, ec) > 2 * 1024 * 1024) {
    return std::nullopt;
  }
  std::ifstream in(file);
  if (!in) {
    return std::nullopt;
  }
  std::string version;
  int modeInt = 0;
  ReplayData data;
  if (!(in >> version >> modeInt >> data.seed >> data.startLevel >>
        data.targetLines >> data.delay >> data.rate >> data.sdf >>
        data.finalScore >> data.finalLines >> data.elapsedMs >>
        data.playerName) ||
      version != "RPL1" || modeInt < 0 || modeInt > int(GameMode::Daily)) {
    return std::nullopt;
  }
  data.mode = static_cast<GameMode>(modeInt);
  data.startLevel = std::clamp(data.startLevel, 1, 20);
  data.targetLines = std::clamp(data.targetLines, 1, 1000);
  data.delay = std::clamp(data.delay, 0, 400);
  data.rate = std::clamp(data.rate, 0, 150);
  data.sdf = std::clamp(data.sdf, 0, 40);
  data.playerName = HighScoreManager::SanitizeTag(data.playerName);

  ReplaySpan span;
  while (in >> span.ticks >> span.pressed >> span.held) {
    if (span.ticks == 0 || span.ticks > 3600000u ||
        span.pressed >= (1u << ActionCount) ||
        span.held >= (1u << ActionCount)) {
      return std::nullopt;
    }
    data.spans.push_back(span);
    if (data.spans.size() > 500000) {
      return std::nullopt;
    }
  }
  if (data.spans.empty()) {
    return std::nullopt;
  }
  return data;
}

void ReplayRecorder::Begin(const TetrisGame &game, int delay, int rate, int sdf,
                           std::string playerName) {
  m_data = {};
  m_data.mode = game.Mode();
  m_data.seed = game.Seed();
  m_data.startLevel = game.StartLevel();
  m_data.targetLines = game.GoalLines();
  m_data.delay = delay;
  m_data.rate = rate;
  m_data.sdf = sdf;
  m_data.playerName = HighScoreManager::SanitizeTag(playerName);
}

void ReplayRecorder::RecordTick(Controls controls) {
  if (!m_data.spans.empty() &&
      m_data.spans.back().pressed == controls.pressed &&
      m_data.spans.back().held == controls.held) {
    ++m_data.spans.back().ticks;
    return;
  }
  m_data.spans.push_back({1, controls.pressed, controls.held});
}

ReplayData ReplayRecorder::Finish(const TetrisGame &game) const {
  ReplayData out = m_data;
  out.finalScore = game.GetScore();
  out.finalLines = game.GetLinesCleared();
  out.elapsedMs = game.ElapsedMs();
  return out;
}

void ReplayReader::Reset(const ReplayData &data) {
  m_data = &data;
  m_spanIndex = 0;
  m_spanOffset = 0;
  m_tickIndex = 0;
  m_finished = data.spans.empty();
}

bool ReplayReader::NextTick(Controls &out) {
  out = {};
  if (m_finished || !m_data || m_spanIndex >= m_data->spans.size()) {
    m_finished = true;
    return false;
  }
  const auto &span = m_data->spans[m_spanIndex];
  out.pressed = span.pressed;
  out.held = span.held;
  ++m_tickIndex;
  ++m_spanOffset;
  if (m_spanOffset >= span.ticks) {
    m_spanOffset = 0;
    ++m_spanIndex;
    if (m_spanIndex >= m_data->spans.size()) {
      m_finished = true;
    }
  }
  return true;
}
