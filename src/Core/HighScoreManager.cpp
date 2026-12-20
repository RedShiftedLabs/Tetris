#include "HighScoreManager.h"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

void HighScoreManager::Load() {
  if (m_filePath.empty())
    return;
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

    if (iss >> score >> date && score >= 0 && date.size() <= 10) {
      m_scores.emplace_back(score, date);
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
    file << entry.score << " " << entry.date << "\n";
  }

  file.close();
  if (!file) {
    std::cerr << "Could not save high scores\n";
    return;
  }
  m_isDirty = false;
}

bool HighScoreManager::IsHighScore(int score) const {
  // Always a high score if we have less than 10 entries
  if (m_scores.size() < 10) {
    return true;
  }

  // Check if score beats the 10th place
  return m_ascending ? score < m_scores[9].score : score > m_scores[9].score;
}

void HighScoreManager::AddScore(int score) {
  // Put today's entry first among ties so results highlight the new run.
  m_scores.emplace(m_scores.begin(), score, GetCurrentDate());

  Rank();
  m_isDirty = true;
}
void HighScoreManager::Rank() {
  std::stable_sort(m_scores.begin(), m_scores.end(),
                   [this](const ScoreEntry &a, const ScoreEntry &b) {
                     return m_ascending ? a.score < b.score : a.score > b.score;
                   });

  // Keep only top 10
  if (m_scores.size() > 10) {
    m_scores.resize(10);
  }
}

int HighScoreManager::GetScorePosition(int score) const {
  for (size_t i = 0; i < m_scores.size(); ++i) {
    if (m_scores[i].score == score) {
      return static_cast<int>(i + 1); // 1-indexed position
    }
  }
  return 0; // Not in top 10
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
