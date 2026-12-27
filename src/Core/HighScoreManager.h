#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

struct ScoreEntry {
  int score;
  std::string date;
  std::string name;
  int lines = 0;
  int level = 0;
  int durationMs = 0;

  ScoreEntry() : score(0), date(), name("YOU") {}
  ScoreEntry(int s, std::string d, std::string n = "YOU", int l = 0,
             int lv = 0, int ms = 0)
      : score(s), date(std::move(d)), name(std::move(n)), lines(l), level(lv),
        durationMs(ms) {}
};

class HighScoreManager {
public:
  explicit HighScoreManager(std::filesystem::path filePath,
                            bool ascending = false, uint8_t modeKey = 0,
                            uint32_t subKey = 0)
      : m_filePath(std::move(filePath)), m_ascending(ascending),
        m_modeKey(modeKey), m_subKey(subKey) {}
  ~HighScoreManager() = default;

  void Load();
  void Save();
  void Clear();

  [[nodiscard]] bool IsHighScore(int score) const;
  void AddScore(int score, const std::string &name = "YOU", int lines = 0,
                int level = 0, int durationMs = 0);
  bool RenameEntry(int position1Based, const std::string &name);
  [[nodiscard]] int GetScorePosition(int score) const;

  [[nodiscard]] const std::vector<ScoreEntry> &GetScores() const {
    return m_scores;
  }

  static constexpr size_t kMaxTagLength = 20;
  // Resolve the legacy "YOU" placeholder without changing the saved preference.
  static std::string Nickname(const std::string &playerName,
                              const std::string &handle);
  static std::string SanitizeTag(const std::string &raw);
  static void AppendTagInput(std::string &draft, const char *text);
  static bool ClearAllBuckets(const std::filesystem::path &filePath);
  static int ReplacePlaceholderTag(const std::filesystem::path &filePath,
                                   const std::string &newTag);

private:
  std::vector<ScoreEntry> m_scores;
  std::filesystem::path m_filePath;
  bool m_ascending;
  uint8_t m_modeKey;
  uint32_t m_subKey;
  void Rank();
  bool m_isDirty = false;

  static std::string GetCurrentDate();
};
