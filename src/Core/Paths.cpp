#include "Paths.h"
#include <SDL3/SDL.h>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
// SDL returns UTF-8 even when the native filesystem uses wide paths.
std::filesystem::path FromSDL(const char *path) {
  return std::u8string(path, path + SDL_strlen(path));
}
} // namespace

bool Paths::IsStaging() {
  const char *value = std::getenv("TETRIS_STAGING");
  return value && std::string_view(value) == "1";
}

std::filesystem::path Paths::Asset(const char *relative) {
  const char *base = SDL_GetBasePath();
  if (!base) {
    throw std::runtime_error(SDL_GetError());
  }
  return FromSDL(base) / "data" / relative;
}

std::filesystem::path Paths::SaveDir() {
  std::unique_ptr<char, decltype(&SDL_free)> dir(
      SDL_GetPrefPath("RedShiftedLabs", IsStaging() ? "Tetris Staging" : "Tetris"),
      SDL_free);
  if (!dir) {
    SDL_Log("Save directory unavailable: %s", SDL_GetError());
    return {};
  }
  return FromSDL(dir.get());
}

std::filesystem::path Paths::HighScores() {
  const auto dir = SaveDir();
  if (dir.empty()) {
    return {};
  }
  return dir / "records.tsav";
}
