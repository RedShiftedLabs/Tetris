#include "Replay.h"
#include "BinarySave.h"
#include "HighScoreManager.h"
#include "TetrisGame.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>

namespace {
constexpr uint32_t kMaxReplayBytes = 2u * 1024u * 1024u;
constexpr std::array<uint8_t, 4> kTsavMagic{'T', 'S', 'A', 'V'};
constexpr uint16_t kTsavFormatVersion = 1;
constexpr size_t kTsavHeaderSize = 24;

void PutU16(uint8_t *dst, uint16_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void PutU32(uint8_t *dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void PutU64(uint8_t *dst, uint64_t v) {
  for (int i = 0; i < 8; ++i) {
    dst[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFFu);
  }
}

uint16_t GetU16(const uint8_t *src) {
  return static_cast<uint16_t>(src[0]) |
         (static_cast<uint16_t>(src[1]) << 8);
}

uint32_t GetU32(const uint8_t *src) {
  return static_cast<uint32_t>(src[0]) |
         (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) |
         (static_cast<uint32_t>(src[3]) << 24);
}

uint32_t ComputeFrameCrc(std::span<const uint8_t> header24,
                         std::span<const uint8_t> payload) {
  std::vector<uint8_t> buf;
  buf.reserve(16 + payload.size());
  buf.insert(buf.end(), header24.begin() + 4, header24.begin() + 12);
  buf.insert(buf.end(), header24.begin() + 16, header24.begin() + 24);
  buf.insert(buf.end(), payload.begin(), payload.end());
  return BinarySave::Crc32(buf);
}

std::vector<uint8_t> SerializePayload(const ReplayData &data) {
  BinarySave::Writer w;
  w.Reserve(64 + data.spans.size() * 5);
  w.WriteU8(static_cast<uint8_t>(data.mode));
  w.WriteU32(data.seed);
  w.WriteU8(static_cast<uint8_t>(data.startLevel));
  w.WriteU16(static_cast<uint16_t>(data.targetLines));
  w.WriteU16(static_cast<uint16_t>(data.delay));
  w.WriteU16(static_cast<uint16_t>(data.rate));
  w.WriteU16(static_cast<uint16_t>(data.sdf));
  w.WriteI32(data.finalScore);
  w.WriteI32(data.finalLines);
  w.WriteI32(data.elapsedMs);
  w.WriteString(HighScoreManager::SanitizeTag(data.playerName));
  w.WriteU32(static_cast<uint32_t>(data.spans.size()));
  for (const auto &span : data.spans) {
    w.WriteVarU32(span.ticks);
    w.WriteU16(span.pressed);
    w.WriteU16(span.held);
  }
  return w.Data();
}

std::optional<ReplayData> ParsePayload(std::span<const uint8_t> payload) {
  BinarySave::Reader r(payload);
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
  const auto payload = SerializePayload(*this);
  if (payload.size() > kMaxReplayBytes) {
    return false;
  }
  return BinarySave::WriteFile(file, BinarySave::SaveKind::Replay, payload,
                               false);
}

std::optional<ReplayData>
ReplayData::Load(const std::filesystem::path &file) {
  const auto packet = BinarySave::ReadFile(
      file, BinarySave::SaveKind::Replay, kMaxReplayBytes, false);
  if (!packet) {
    return std::nullopt;
  }
  return ParsePayload(packet->payload);
}

std::vector<uint8_t> ReplayData::SerializeBytes(const ReplayData &data,
                                                uint64_t savedUnixMs) {
  if (data.spans.empty()) {
    return {};
  }
  const auto payload = SerializePayload(data);
  if (payload.size() > kMaxReplayBytes) {
    return {};
  }
  if (savedUnixMs == 0) {
    savedUnixMs = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
  }
  std::vector<uint8_t> out(kTsavHeaderSize + payload.size());
  std::memcpy(out.data(), kTsavMagic.data(), kTsavMagic.size());
  PutU16(out.data() + 4, static_cast<uint16_t>(BinarySave::SaveKind::Replay));
  PutU16(out.data() + 6, kTsavFormatVersion);
  PutU32(out.data() + 8, static_cast<uint32_t>(payload.size()));
  PutU64(out.data() + 16, savedUnixMs);
  if (!payload.empty()) {
    std::memcpy(out.data() + kTsavHeaderSize, payload.data(), payload.size());
  }
  const uint32_t crc = ComputeFrameCrc(
      std::span<const uint8_t>(out.data(), kTsavHeaderSize), payload);
  PutU32(out.data() + 12, crc);
  return out;
}

std::optional<ReplayData>
ReplayData::ParseBytes(std::span<const uint8_t> bytes) {
  if (bytes.size() < kTsavHeaderSize ||
      bytes.size() > kTsavHeaderSize + static_cast<size_t>(kMaxReplayBytes)) {
    return std::nullopt;
  }
  if (!std::equal(kTsavMagic.begin(), kTsavMagic.end(), bytes.begin())) {
    return std::nullopt;
  }
  const uint16_t rawKind = GetU16(bytes.data() + 4);
  const uint16_t version = GetU16(bytes.data() + 6);
  const uint32_t payloadSize = GetU32(bytes.data() + 8);
  const uint32_t expectedCrc = GetU32(bytes.data() + 12);

  if (rawKind != static_cast<uint16_t>(BinarySave::SaveKind::Replay) ||
      version != kTsavFormatVersion || payloadSize > kMaxReplayBytes ||
      static_cast<size_t>(payloadSize) + kTsavHeaderSize != bytes.size()) {
    return std::nullopt;
  }

  const auto hdr = bytes.subspan(0, kTsavHeaderSize);
  const auto payload = bytes.subspan(kTsavHeaderSize);
  if (ComputeFrameCrc(hdr, payload) != expectedCrc) {
    return std::nullopt;
  }
  return ParsePayload(payload);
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
