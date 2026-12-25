#pragma once

#include "GameMode.h"
#include <filesystem>
#include <memory>
#include <vector>

class AudioManager;
class TetrisGame;

// One unfinished run per solo mode. An empty directory disables disk writes.
class RunStore {
public:
  explicit RunStore(std::filesystem::path directory = {});
  [[nodiscard]] bool Save(const TetrisGame &game) const;
  [[nodiscard]] bool Remove(GameMode mode) const;
  std::shared_ptr<TetrisGame> Load(GameMode mode,
                                   AudioManager *audio = nullptr) const;
  static std::shared_ptr<TetrisGame>
  LoadFromFile(const std::filesystem::path &path,
               std::optional<GameMode> expectedMode = std::nullopt,
               AudioManager *audio = nullptr);
  std::vector<std::shared_ptr<TetrisGame>> List(AudioManager *audio) const;

private:
  std::filesystem::path m_directory;
  [[nodiscard]] std::filesystem::path Path(GameMode mode) const;
};
