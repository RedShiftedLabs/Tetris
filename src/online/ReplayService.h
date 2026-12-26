#pragma once

#include "Core/Replay.h"
#include "HttpClient.h"
#include "OnlineTypes.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace Online {

class ReplayService {
public:
  using ReplayCallback =
      std::function<void(bool ok, std::optional<ReplayData> replay,
                         bool fromCache, OnlineNotice notice)>;

  struct Options {
    size_t maxDiskCacheFiles = 32;
  };

  ReplayService(HttpClient &http, OnlineConfig config,
                std::filesystem::path saveDir);
  ReplayService(HttpClient &http, OnlineConfig config,
                std::filesystem::path saveDir, Options options);
  ~ReplayService();

  ReplayService(const ReplayService &) = delete;
  ReplayService &operator=(const ReplayService &) = delete;

  void UpdateConfig(OnlineConfig config);
  void ClearDiskCache();
  void Shutdown();

  void FetchReplay(std::string_view replayId, std::string_view expectedSha256,
                   ReplayCallback callback);

  [[nodiscard]] std::filesystem::path CacheDir() const;

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
