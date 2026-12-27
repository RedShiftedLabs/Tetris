#pragma once

#include "AuthService.h"
#include "Core/Replay.h"
#include "HttpClient.h"
#include "OnlineTypes.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

namespace Online {

class LeaderboardService {
public:
  using SubmitCallback = std::function<void(
      bool ok, ReplaySubmitResult result, OnlineNotice notice)>;
  using QueryCallback =
      std::function<void(bool ok, LeaderboardPage page, OnlineNotice notice)>;
  using DailyCallback =
      std::function<void(DailyChallengeInfo info, OnlineNotice notice)>;

  struct Options {
    int cacheTtlMs = 30000;
    size_t maxCacheEntries = 32;
  };

  LeaderboardService(HttpClient &http, AuthService &auth, OnlineConfig config);
  LeaderboardService(HttpClient &http, AuthService &auth, OnlineConfig config,
                     Options options);
  ~LeaderboardService();

  LeaderboardService(const LeaderboardService &) = delete;
  LeaderboardService &operator=(const LeaderboardService &) = delete;

  void UpdateConfig(OnlineConfig config);
  void InvalidateCache();
  void Shutdown();

  void SubmitReplay(const ReplayData &replay, SubmitCallback callback);
  void SubmitReplayBytes(std::span<const uint8_t> tsavBytes,
                         SubmitCallback callback);
  void Query(const LeaderboardQuery &query, QueryCallback callback,
             bool bypassCache = false);
  void FetchDailyToday(DailyCallback callback);
  void FetchDailySeed(uint32_t yyyymmdd, DailyCallback callback);

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
