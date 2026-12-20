#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

struct ScoreEntry {
  int score;
  std::string date;

  ScoreEntry() : score(0), date("") {}
  ScoreEntry(int s, std::string d) : score(s), date(std::move(d)) {}
};

class HighScoreManager {
public:
  explicit HighScoreManager(std::filesystem::path filePath)
      : m_filePath(std::move(filePath)) {}
  ~HighScoreManager() = default;

  void Load();
  void Save();

  bool IsHighScore(int score) const;
  void AddScore(int score);
  int GetScorePosition(int score) const; // Returns 1-10, or 0 if not in top 10

  const std::vector<ScoreEntry> &GetScores() const { return m_scores; }

private:
  std::vector<ScoreEntry> m_scores;
  std::filesystem::path m_filePath;
  bool m_isDirty = false;

  static std::string GetCurrentDate();
};
