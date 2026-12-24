#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

struct ScoreEntry {
  int score;
  std::string date;
  std::string name;

  ScoreEntry() : score(0), date(), name("YOU") {}
  ScoreEntry(int s, std::string d, std::string n = "YOU")
      : score(s), date(std::move(d)), name(std::move(n)) {}
};

class HighScoreManager {
public:
  explicit HighScoreManager(std::filesystem::path filePath,
                            bool ascending = false)
      : m_filePath(std::move(filePath)), m_ascending(ascending) {}
  ~HighScoreManager() = default;

  void Load();
  void Save();

  [[nodiscard]] bool IsHighScore(int score) const;
  void AddScore(int score, const std::string &name = "YOU");
  bool RenameEntry(int position1Based, const std::string &name);
  [[nodiscard]] int GetScorePosition(int score) const;

  [[nodiscard]] const std::vector<ScoreEntry> &GetScores() const {
    return m_scores;
  }

  static std::string SanitizeTag(const std::string &raw);

private:
  std::vector<ScoreEntry> m_scores;
  std::filesystem::path m_filePath;
  bool m_ascending;
  void Rank();
  bool m_isDirty = false;

  static std::string GetCurrentDate();
};
