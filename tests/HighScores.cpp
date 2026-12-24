#include "HighScoreManager.h"
#include <filesystem>
#include <iostream>

int main() {
  // Use a disposable path in the build tree, never the player's save.
  const std::filesystem::path path = u8"score test \u2605.txt";
  std::filesystem::remove(path);
  HighScoreManager scores(path);
  scores.Load();
  scores.Save();
  if (!scores.GetScores().empty() || std::filesystem::exists(path)) {
    std::cerr << "Loading a missing file should leave it untouched\n";
    return 1;
  }

  for (int score = 0; score <= 1000; score += 100) {
    scores.AddScore(score, score == 600 ? "pro 1" : "AAA");
  }
  scores.Save();

  HighScoreManager reloaded(path);
  reloaded.Load();
  const auto &entries = reloaded.GetScores();
  if (entries.size() != 10 || entries.front().score != 1000 ||
      entries.back().score != 100 || entries.front().date.size() != 10 ||
      entries.front().name != "AAA" ||
      entries[4].name != "PRO1" ||
      reloaded.GetScorePosition(600) != 5 || reloaded.IsHighScore(100) ||
      !reloaded.IsHighScore(101)) {
    std::filesystem::remove(path);
    std::cerr << "Top ten scores or tags did not survive a save and reload\n";
    return 1;
  }
  if (!reloaded.RenameEntry(5, "king") ||
      reloaded.GetScores()[4].name != "KING") {
    std::filesystem::remove(path);
    std::cerr << "RenameEntry failed\n";
    return 1;
  }
  std::filesystem::remove(path);
  return 0;
}
