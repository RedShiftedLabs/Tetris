#include "Replay.h"
#include "BinarySave.h"
#include "HighScoreManager.h"
#include "TetrisGame.h"
#include <algorithm>

namespace {
constexpr uint32_t kMaxReplayBytes = 2u * 1024u * 1024u;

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
  return dir / "replay-last.tsav";
}

std::filesystem::path ReplayData::BestPath(const std::filesystem::path &dir,
                                           GameMode mode, int targetLines) {
  if (dir.empty() || IsVersus(mode)) {
    return {};
  }
  return dir / ("replay-best-" + ModeSlug(mode, targetLines) + ".tsav");
}

bool ReplayData::Save(const std::filesystem::path &file) const {
  if (file.empty() || spans.empty()) {
    return false;
  }
  BinarySave::Writer w;
  w.Reserve(64 + spans.size() * 5);
  w.WriteU8(static_cast<uint8_t>(mode));
  w.WriteU32(seed);
  w.WriteU8(static_cast<uint8_t>(startLevel));
  w.WriteU16(static_cast<uint16_t>(targetLines));
  w.WriteU16(static_cast<uint16_t>(delay));
  w.WriteU16(static_cast<uint16_t>(rate));
  w.WriteU16(static_cast<uint16_t>(sdf));
  w.WriteI32(finalScore);
  w.WriteI32(finalLines);
  w.WriteI32(elapsedMs);
  w.WriteString(HighScoreManager::SanitizeTag(playerName));
  w.WriteU32(static_cast<uint32_t>(spans.size()));
  for (const auto &span : spans) {
    w.WriteVarU32(span.ticks);
    w.WriteU16(span.pressed);
    w.WriteU16(span.held);
  }
  return BinarySave::WriteFile(file, BinarySave::SaveKind::Replay, w.Data(),
                               false);
}

std::optional<ReplayData>
ReplayData::Load(const std::filesystem::path &file) {
  const auto packet = BinarySave::ReadFile(
      file, BinarySave::SaveKind::Replay, kMaxReplayBytes, false);
  if (!packet) {
    return std::nullopt;
  }
  BinarySave::Reader r(packet->payload);
  uint8_t modeInt = 0, startLevel = 0;
  uint16_t targetLines = 0, delay = 0, rate = 0, sdf = 0;
  uint32_t spanCount = 0;
  ReplayData data;
  if (!r.ReadU8(modeInt) || !r.ReadU32(data.seed) || !r.ReadU8(startLevel) ||
      !r.ReadU16(targetLines) || !r.ReadU16(delay) || !r.ReadU16(rate) ||
      !r.ReadU16(sdf) || !r.ReadI32(data.finalScore) ||
      !r.ReadI32(data.finalLines) || !r.ReadI32(data.elapsedMs) ||
      !r.ReadString(data.playerName, 32) || !r.ReadU32(spanCount)) {
    return std::nullopt;
  }
  if (modeInt > static_cast<uint8_t>(GameMode::Daily) || spanCount == 0 ||
      spanCount > 500000u) {
    return std::nullopt;
  }
  data.mode = static_cast<GameMode>(modeInt);
  data.startLevel = std::clamp<int>(startLevel, 1, 20);
  data.targetLines = std::clamp<int>(targetLines, 1, 1000);
  data.delay = std::clamp<int>(delay, 0, 400);
  data.rate = std::clamp<int>(rate, 0, 150);
  data.sdf = std::clamp<int>(sdf, 0, 40);
  data.playerName = HighScoreManager::SanitizeTag(data.playerName);
  data.spans.reserve(spanCount);

  for (uint32_t i = 0; i < spanCount; ++i) {
    ReplaySpan span;
    if (!r.ReadVarU32(span.ticks) || !r.ReadU16(span.pressed) ||
        !r.ReadU16(span.held) || span.ticks == 0 || span.ticks > 3600000u ||
        span.pressed >= (1u << ActionCount) ||
        span.held >= (1u << ActionCount)) {
      return std::nullopt;
    }
    data.spans.push_back(span);
  }
  if (!r.AtEnd()) {
    return std::nullopt;
  }
  return data;
}

void ReplayRecorder::Begin(const TetrisGame &game, int delay, int rate, int sdf,
                           const std::string &playerName) {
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
