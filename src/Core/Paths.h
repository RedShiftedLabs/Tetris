#pragma once
#include <filesystem>

namespace Paths {
  bool IsStaging();
  std::filesystem::path Asset(const char *relative);
  std::filesystem::path SaveDir();
  std::filesystem::path HighScores();
} // namespace Paths
