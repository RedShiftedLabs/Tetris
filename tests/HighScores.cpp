#include "BinarySave.h"
#include "HighScoreManager.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {
  bool CorruptFile(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(in)), {});
    in.close();
    if (bytes.size() < 25) {
      return false;
    }
    bytes.back() ^= 0x5Au;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    return bool(out);
  }
} // namespace

int main() {
  const std::string guest = "guest_12345abcde";
  if (HighScoreManager::Nickname("YOU", guest) != "GUEST ABCDE" ||
      HighScoreManager::Nickname("YOU", "player_0123456789") != "PLAYER 56789" ||
      HighScoreManager::Nickname("", "rival_9") != "RIVAL_9" ||
      HighScoreManager::Nickname("YOU", "") != "YOU" ||
      HighScoreManager::Nickname("rocket-7", guest) != "ROCKET-7" ||
      HighScoreManager::Nickname("rocket-7", "") != "ROCKET-7" ||
      HighScoreManager::Nickname("A LONG NAME FOR THE PLAYER", guest) !=
          "A LONG NAME FOR THE" ||
      HighScoreManager::Nickname("123456789012345678901", guest) !=
          "12345678901234567890") {
    std::cerr << "Profile nickname or friend ID fallback failed\n";
    return 1;
  }
  namespace fs = std::filesystem;
  const fs::path path = u8"score test \u2605.tsav";
  const fs::path bak = BinarySave::BackupPath(path);
  fs::remove(path);
  fs::remove(bak);

  HighScoreManager scores(path, false, 0, 0);
  scores.Load();
  scores.Save();
  if (!scores.GetScores().empty() || fs::exists(path)) {
    std::cerr << "Loading a missing file should leave it untouched\n";
    return 1;
  }

  for (int score = 0; score <= 1000; score += 100) {
    scores.AddScore(score, score == 600 ? "pro 1" : "AAA", score / 10,
                    1 + score / 150, score * 95);
  }
  scores.Save();

  // Save a second bucket into the same unified records.tsav database.
  HighScoreManager sprint(path, true, 1, 40);
  sprint.AddScore(32500, "SPRINT", 40, 4, 32500);
  sprint.AddScore(29100, "ACE", 40, 4, 29100);
  sprint.Save();

  HighScoreManager reloaded(path, false, 0, 0);
  reloaded.Load();
  const auto &entries = reloaded.GetScores();
  if (entries.size() != 10 || entries.front().score != 1000 ||
      entries.back().score != 100 || entries.front().date.size() != 10 ||
      entries.front().name != "AAA" || entries[4].name != "PRO 1" ||
      entries.front().lines != 100 || entries.front().level != 7 ||
      entries.front().durationMs != 95000 ||
      reloaded.GetScorePosition(600) != 5 || reloaded.IsHighScore(100) ||
      !reloaded.IsHighScore(101)) {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "Top ten scores or tags did not survive a binary reload\n";
    return 1;
  }
  if (!reloaded.RenameEntry(5, "redshifted labs") ||
      reloaded.GetScores()[4].name != "REDSHIFTED LABS") {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "RenameEntry failed\n";
    return 1;
  }
  reloaded.Save();

  HighScoreManager sprintReloaded(path, true, 1, 40);
  sprintReloaded.Load();
  if (sprintReloaded.GetScores().size() != 2 ||
      sprintReloaded.GetScores().front().score != 29100 ||
      sprintReloaded.GetScores().front().name != "ACE") {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "Unified multi-bucket records failed to stay isolated\n";
    return 1;
  }

  // Corrupt primary and verify automatic recovery from rolling .bak backup.
  if (!CorruptFile(path)) {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "Failed to corrupt test fixture\n";
    return 1;
  }
  HighScoreManager recovered(path, false, 0, 0);
  recovered.Load();
  if (recovered.GetScores().size() != 10 ||
      recovered.GetScores()[4].name != "PRO 1") {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "Backup recovery failed on corrupted primary records.tsav\n";
    return 1;
  }

  // ReplacePlaceholderTag updates only legacy "YOU" entries across all buckets.
  sprintReloaded.AddScore(35000, "YOU", 40, 5, 35000);
  sprintReloaded.Save();
  recovered.AddScore(2000, "YOU", 20, 3, 20000);
  recovered.Save();
  if (HighScoreManager::ReplacePlaceholderTag(path, "YOU") != 0 ||
      HighScoreManager::ReplacePlaceholderTag(path, "   ") != 0 ||
      HighScoreManager::ReplacePlaceholderTag(path, "redshifted") != 2) {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "ReplacePlaceholderTag did not update expected entries\n";
    return 1;
  }
  HighScoreManager marAfter(path, false, 0, 0);
  marAfter.Load();
  HighScoreManager sprAfter(path, true, 1, 40);
  sprAfter.Load();
  if (marAfter.GetScores().front().name != "REDSHIFTED" ||
      marAfter.GetScores()[1].name != "AAA" ||
      sprAfter.GetScores().front().name != "ACE" ||
      sprAfter.GetScores().back().name != "REDSHIFTED") {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "ReplacePlaceholderTag corrupted custom tags or missed YOU\n";
    return 1;
  }

  if (!HighScoreManager::ClearAllBuckets(path)) {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "ClearAllBuckets failed\n";
    return 1;
  }
  HighScoreManager cleared(path, true, 1, 40);
  cleared.Load();
  if (!cleared.GetScores().empty()) {
    fs::remove(path);
    fs::remove(bak);
    std::cerr << "ClearAllBuckets left scores behind\n";
    return 1;
  }

  fs::remove(path);
  fs::remove(bak);
  return 0;
}
