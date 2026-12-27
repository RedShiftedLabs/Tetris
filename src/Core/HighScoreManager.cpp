#include "HighScoreManager.h"
#include "BinarySave.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>

namespace {
constexpr uint32_t kMaxRecordsBytes = 512u * 1024u;
constexpr uint16_t kRecordsV2Marker = 0xFF02u;
using BucketKey = std::pair<uint8_t, uint32_t>;
using BucketMap = std::map<BucketKey, std::vector<ScoreEntry>>;

bool ReadAllBuckets(const std::filesystem::path &path, BucketMap &out) {
  out.clear();
  const auto packet = BinarySave::ReadFile(
      path, BinarySave::SaveKind::Records, kMaxRecordsBytes, true);
  if (!packet) {
    return false;
  }
  BinarySave::Reader r(packet->payload);
  uint16_t headerOrCount = 0;
  if (!r.ReadU16(headerOrCount)) {
    return false;
  }
  const bool hasRunMeta = (headerOrCount == kRecordsV2Marker);
  uint16_t bucketCount = headerOrCount;
  if (hasRunMeta && !r.ReadU16(bucketCount)) {
    return false;
  }
  if (bucketCount > 4096) {
    return false;
  }
  for (uint16_t b = 0; b < bucketCount; ++b) {
    uint8_t modeKey = 0;
    uint32_t subKey = 0;
    uint8_t count = 0;
    if (!r.ReadU8(modeKey) || !r.ReadU32(subKey) || !r.ReadU8(count) ||
        count > 10) {
      out.clear();
      return false;
    }
    std::vector<ScoreEntry> list;
    list.reserve(count);
    for (uint8_t i = 0; i < count; ++i) {
      int32_t score = 0;
      std::string date;
      std::string name;
      int32_t lines = 0;
      int32_t level = 0;
      int32_t durationMs = 0;
      if (!r.ReadI32(score) || !r.ReadString(date, 10) ||
          !r.ReadString(name, 32) || score < 0) {
        out.clear();
        return false;
      }
      if (hasRunMeta) {
        if (!r.ReadI32(lines) || !r.ReadI32(level) || !r.ReadI32(durationMs) ||
            lines < 0 || level < 0 || durationMs < 0) {
          out.clear();
          return false;
        }
      }
      list.emplace_back(score, std::move(date),
                        HighScoreManager::SanitizeTag(name), lines, level,
                        durationMs);
    }
    out[{modeKey, subKey}] = std::move(list);
  }
  if (!r.AtEnd()) {
    out.clear();
    return false;
  }
  return true;
}

bool WriteAllBuckets(const std::filesystem::path &path,
                     const BucketMap &buckets) {
  BinarySave::Writer w;
  w.WriteU16(kRecordsV2Marker);
  w.WriteU16(static_cast<uint16_t>(buckets.size()));
  for (const auto &[key, entries] : buckets) {
    w.WriteU8(key.first);
    w.WriteU32(key.second);
    const size_t count = std::min<size_t>(entries.size(), 10);
    w.WriteU8(static_cast<uint8_t>(count));
    for (size_t i = 0; i < count; ++i) {
      w.WriteI32(entries[i].score);
      w.WriteString(entries[i].date.size() > 10
                        ? entries[i].date.substr(0, 10)
                        : entries[i].date);
      w.WriteString(HighScoreManager::SanitizeTag(entries[i].name));
      w.WriteI32(std::max(0, entries[i].lines));
      w.WriteI32(std::max(0, entries[i].level));
      w.WriteI32(std::max(0, entries[i].durationMs));
    }
  }
  return BinarySave::WriteFile(path, BinarySave::SaveKind::Records, w.Data(),
                               true);
}
} // namespace

void HighScoreManager::AppendTagInput(std::string &draft, const char *text) {
  if (!text) {
    return;
  }
  for (; *text && draft.size() < kMaxTagLength; ++text) {
    const auto ch = static_cast<unsigned char>(*text);
    if (std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.') {
      draft.push_back(static_cast<char>(std::toupper(ch)));
    } else if (ch == ' ' && !draft.empty() && draft.back() != ' ') {
      draft.push_back(' ');
    }
  }
}

std::string HighScoreManager::SanitizeTag(const std::string &raw) {
  std::string clean;
  AppendTagInput(clean, raw.c_str());
  while (!clean.empty() && clean.back() == ' ') {
    clean.pop_back();
  }
  return clean.empty() ? "YOU" : clean;
}

std::string HighScoreManager::Nickname(const std::string &playerName,
                                       const std::string &handle) {
  const std::string tag = SanitizeTag(playerName);
  if (tag != "YOU" || handle.empty()) {
    return tag;
  }
  // Generated handles have a ten-digit hex suffix. Only the full friend ID
  // is unique. Never substitute a real name from a linked identity provider.
  const auto split = handle.find('_');
  if ((handle.starts_with("guest_") || handle.starts_with("player_")) &&
      handle.size() == split + 11 &&
      handle.find_first_not_of("0123456789abcdefABCDEF", split + 1) ==
          std::string::npos) {
    return SanitizeTag(handle.substr(0, split) + " " +
                       handle.substr(handle.size() - 5));
  }
  return SanitizeTag(handle);
}

void HighScoreManager::Load() {
  m_scores.clear();
  m_isDirty = false;
  if (m_filePath.empty()) {
    return;
  }
  BucketMap buckets;
  if (!ReadAllBuckets(m_filePath, buckets)) {
    return;
  }
  if (auto it = buckets.find({m_modeKey, m_subKey}); it != buckets.end()) {
    m_scores = std::move(it->second);
    Rank();
  }
}

void HighScoreManager::Save() {
  if (!m_isDirty || m_filePath.empty()) {
    return;
  }
  BucketMap buckets;
  (void)ReadAllBuckets(m_filePath, buckets);
  if (m_scores.empty()) {
    buckets.erase({m_modeKey, m_subKey});
  } else {
    buckets[{m_modeKey, m_subKey}] = m_scores;
  }
  if (!WriteAllBuckets(m_filePath, buckets)) {
    std::cerr << "Could not save high scores\n";
    return;
  }
  m_isDirty = false;
}

void HighScoreManager::Clear() {
  m_scores.clear();
  m_isDirty = true;
}

bool HighScoreManager::ClearAllBuckets(const std::filesystem::path &filePath) {
  if (filePath.empty()) {
    return false;
  }
  return WriteAllBuckets(filePath, BucketMap{});
}

int HighScoreManager::ReplacePlaceholderTag(
    const std::filesystem::path &filePath, const std::string &newTag) {
  if (filePath.empty()) {
    return 0;
  }
  const std::string target = SanitizeTag(newTag);
  if (target == "YOU") {
    return 0;
  }
  BucketMap buckets;
  if (!ReadAllBuckets(filePath, buckets)) {
    return 0;
  }
  int replaced = 0;
  for (auto &[key, entries] : buckets) {
    (void)key;
    for (auto &entry : entries) {
      if (SanitizeTag(entry.name) == "YOU") {
        entry.name = target;
        ++replaced;
      }
    }
  }
  if (replaced > 0 && !WriteAllBuckets(filePath, buckets)) {
    return 0;
  }
  return replaced;
}

bool HighScoreManager::IsHighScore(int score) const {
  if (m_scores.size() < 10) {
    return true;
  }
  return m_ascending ? score < m_scores[9].score : score > m_scores[9].score;
}

void HighScoreManager::AddScore(int score, const std::string &name, int lines,
                                int level, int durationMs) {
  // Put today's entry first among ties so results highlight the new run.
  m_scores.emplace(m_scores.begin(), score, GetCurrentDate(), SanitizeTag(name),
                   std::max(0, lines), std::max(0, level),
                   std::max(0, durationMs));
  Rank();
  m_isDirty = true;
}

bool HighScoreManager::RenameEntry(int position1Based,
                                   const std::string &name) {
  if (position1Based < 1 ||
      static_cast<size_t>(position1Based) > m_scores.size()) {
    return false;
  }
  m_scores[static_cast<size_t>(position1Based - 1)].name = SanitizeTag(name);
  m_isDirty = true;
  return true;
}

void HighScoreManager::Rank() {
  std::stable_sort(m_scores.begin(), m_scores.end(),
                   [this](const ScoreEntry &a, const ScoreEntry &b) {
                     return m_ascending ? a.score < b.score : a.score > b.score;
                   });

  if (m_scores.size() > 10) {
    m_scores.resize(10);
  }
}

int HighScoreManager::GetScorePosition(int score) const {
  for (size_t i = 0; i < m_scores.size(); ++i) {
    if (m_scores[i].score == score) {
      return static_cast<int>(i + 1);
    }
  }
  return 0;
}

std::string HighScoreManager::GetCurrentDate() {
  auto now = std::chrono::system_clock::now();
  auto time = std::chrono::system_clock::to_time_t(now);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &time);
#else
  localtime_r(&time, &tm);
#endif

  std::ostringstream oss;
  oss << std::put_time(&tm, "%Y-%m-%d");
  return oss.str();
}
