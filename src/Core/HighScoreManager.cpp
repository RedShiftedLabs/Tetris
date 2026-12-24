#include "HighScoreManager.h"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

std::string HighScoreManager::SanitizeTag(const std::string &raw) {
  std::string clean;
  for (unsigned char ch : raw) {
    if (std::isalnum(ch) || ch == '_' || ch == '-') {
      clean.push_back(static_cast<char>(std::toupper(ch)));
      if (clean.size() >= 8) {
        break;
      }
    }
  }
  return clean.empty() ? "YOU" : clean;
}

void HighScoreManager::Load() {
  if (m_filePath.empty()) {
    return;
  }
  std::ifstream file(m_filePath);
  if (!file.is_open()) {
    return;
  }

  m_scores.clear();
  std::string line;
  while (std::getline(file, line)) {
    std::istringstream iss(line);
    int score;
    std::string date;
    std::string name;

    if (iss >> score >> date && score >= 0 && date.size() <= 10) {
      if (!(iss >> name)) {
        name = "YOU";
      }
      m_scores.emplace_back(score, date, SanitizeTag(name));
    }
  }

  Rank();
  m_isDirty = false;
}

void HighScoreManager::Save() {
  if (!m_isDirty || m_filePath.empty()) {
    return;
  }

  std::ofstream file(m_filePath);
  for (const auto &entry : m_scores) {
    file << entry.score << " " << entry.date << " "
         << SanitizeTag(entry.name) << "\n";
  }

  file.close();
  if (!file) {
    std::cerr << "Could not save high scores\n";
    return;
  }
  m_isDirty = false;
}

bool HighScoreManager::IsHighScore(int score) const {
  if (m_scores.size() < 10) {
    return true;
  }
  return m_ascending ? score < m_scores[9].score : score > m_scores[9].score;
}

void HighScoreManager::AddScore(int score, const std::string &name) {
  // Put today's entry first among ties so results highlight the new run.
  m_scores.emplace(m_scores.begin(), score, GetCurrentDate(), SanitizeTag(name));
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
