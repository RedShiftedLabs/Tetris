#include "LeaderboardService.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Online {

namespace {

using SteadyClock = std::chrono::steady_clock;

constexpr size_t kMaxRankedReplayBytes = 256u * 1024u;
constexpr size_t kMaxRankedReplaySpans = 60000u;
constexpr uint32_t kMaxRankedReplayTicks = 72000u;

bool IsEligibleRankedMode(GameMode mode) noexcept {
  return mode == GameMode::Marathon || mode == GameMode::Sprint ||
         mode == GameMode::Ultra || mode == GameMode::Daily;
}

std::string PercentEncode(std::string_view input) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(input.size() * 3);
  for (unsigned char c : input) {
    const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                            c == '.' || c == '~';
    if (unreserved) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0x0Fu]);
      out.push_back(kHex[c & 0x0Fu]);
    }
  }
  return out;
}

OnlineNotice NoticeFromResponse(const HttpResponse &resp,
                                std::string fallbackCode = "request_failed") {
  OnlineNotice n;
  n.statusCode = resp.statusCode;
  n.errorCode =
      !resp.errorCode.empty() ? resp.errorCode : std::move(fallbackCode);
  n.message = resp.errorMessage;
  n.retryAfterSec = resp.retryAfterSec;
  return n;
}

bool IsValidYyyymmdd(uint32_t yyyymmdd) noexcept {
  if (yyyymmdd < 19700101u || yyyymmdd > 99991231u) {
    return false;
  }
  const int y = static_cast<int>(yyyymmdd / 10000u);
  const unsigned m = (yyyymmdd / 100u) % 100u;
  const unsigned d = yyyymmdd % 100u;
  const std::chrono::year_month_day ymd{
      std::chrono::year{y}, std::chrono::month{m}, std::chrono::day{d}};
  return ymd.ok();
}

std::optional<uint32_t> ParseDayKeyYyyymmdd(std::string_view dayKey) noexcept {
  if (dayKey.size() != 10 || dayKey[4] != '-' || dayKey[7] != '-') {
    return std::nullopt;
  }
  auto parseDigits = [](std::string_view sv, uint32_t &out) -> bool {
    uint32_t v = 0;
    for (unsigned char c : sv) {
      if (c < '0' || c > '9') {
        return false;
      }
      v = v * 10u + static_cast<uint32_t>(c - '0');
    }
    out = v;
    return true;
  };
  uint32_t y = 0, m = 0, d = 0;
  if (!parseDigits(dayKey.substr(0, 4), y) ||
      !parseDigits(dayKey.substr(5, 2), m) ||
      !parseDigits(dayKey.substr(8, 2), d)) {
    return std::nullopt;
  }
  const uint32_t yyyymmdd = y * 10000u + m * 100u + d;
  return IsValidYyyymmdd(yyyymmdd) ? std::optional<uint32_t>(yyyymmdd)
                                   : std::nullopt;
}

DailyChallengeInfo MakeFallbackDaily(uint32_t yyyymmdd) {
  if (!IsValidYyyymmdd(yyyymmdd)) {
    yyyymmdd = DailySeed();
  }
  DailyChallengeInfo info;
  info.yyyymmdd = yyyymmdd;
  info.dayKey = FormatDailyDate(yyyymmdd);
  info.seed = yyyymmdd;
  info.ruleset = 0;
  info.isFallback = true;

  const int y = static_cast<int>(yyyymmdd / 10000u);
  const unsigned m = (yyyymmdd / 100u) % 100u;
  const unsigned d = yyyymmdd % 100u;
  const std::chrono::year_month_day ymd{
      std::chrono::year{y}, std::chrono::month{m}, std::chrono::day{d}};
  if (ymd.ok()) {
    const auto startTp = std::chrono::sys_days{ymd};
    info.startsAtMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                          startTp.time_since_epoch())
                          .count();
    info.endsAtMs = info.startsAtMs + 86'400'000LL - 1LL;
  }
  return info;
}

std::optional<DailyChallengeInfo>
ParseDailyChallengeJson(const nlohmann::json &j, uint32_t fallbackDate) {
  if (!j.is_object() || !j.contains("seed")) {
    return std::nullopt;
  }
  uint32_t seed = 0;
  if (j["seed"].is_number_unsigned()) {
    const uint64_t raw = j["seed"].get<uint64_t>();
    if (raw == 0 || raw > 0xFFFFFFFFULL) {
      return std::nullopt;
    }
    seed = static_cast<uint32_t>(raw);
  } else if (j["seed"].is_number_integer()) {
    const int64_t raw = j["seed"].get<int64_t>();
    if (raw <= 0 || raw > 0xFFFFFFFFLL) {
      return std::nullopt;
    }
    seed = static_cast<uint32_t>(raw);
  } else {
    return std::nullopt;
  }

  DailyChallengeInfo info;
  info.seed = seed;
  info.isFallback = false;
  if (j.contains("day_key") && j["day_key"].is_string()) {
    info.dayKey = j["day_key"].get<std::string>();
    if (const auto parsedDate = ParseDayKeyYyyymmdd(info.dayKey)) {
      info.yyyymmdd = *parsedDate;
    }
  }
  if (info.yyyymmdd == 0) {
    info.yyyymmdd =
        IsValidYyyymmdd(fallbackDate) ? fallbackDate : DailySeed();
  }
  if (info.dayKey.empty()) {
    info.dayKey = FormatDailyDate(info.yyyymmdd);
  }
  if (j.contains("ruleset") && j["ruleset"].is_number_integer()) {
    info.ruleset = j["ruleset"].get<int>();
  }
  if (j.contains("starts_at") && j["starts_at"].is_number_integer()) {
    info.startsAtMs = j["starts_at"].get<int64_t>();
  }
  if (j.contains("ends_at") && j["ends_at"].is_number_integer()) {
    info.endsAtMs = j["ends_at"].get<int64_t>();
  }
  return info;
}

std::optional<LeaderboardEntry> ParseEntryJson(const nlohmann::json &j) {
  if (!j.is_object()) {
    return std::nullopt;
  }
  LeaderboardEntry e;
  e.rank = j.value("rank", 0);
  if (j.contains("entry_id") && j["entry_id"].is_string()) {
    e.entryId = j["entry_id"].get<std::string>();
  } else if (j.contains("id") && j["id"].is_string()) {
    e.entryId = j["id"].get<std::string>();
  }
  e.userId = j.value("user_id", "");
  e.handle = j.value("handle", "");
  e.displayName = j.value("display_name", "");
  e.playerName = j.value("player_name", "");
  e.score = j.value("score", 0);
  e.lines = j.value("lines", 0);
  e.level = j.value("level", 1);
  e.startLevel = j.value("start_level", 1);
  e.durationMs = j.value("duration_ms", 0);
  e.replayId = j.value("replay_id", "");
  e.replaySha256 = j.value("replay_sha256", "");
  if (j.contains("created_at") && j["created_at"].is_number_integer()) {
    e.createdAtMs = j["created_at"].get<int64_t>();
  } else if (j.contains("created_at_ms") &&
             j["created_at_ms"].is_number_integer()) {
    e.createdAtMs = j["created_at_ms"].get<int64_t>();
  }
  return e;
}

LeaderboardQuery NormalizeQuery(LeaderboardQuery q) {
  if (q.mode == GameMode::Sprint && q.subKey == 0) {
    q.subKey = 40;
  } else if (q.mode != GameMode::Sprint && q.mode != GameMode::Daily) {
    q.subKey = 0;
  }
  q.limit = std::clamp(q.limit, 1, 100);
  q.offset = std::clamp(q.offset, 0, 10000);
  return q;
}

std::string MakeCacheKey(std::string_view userId, const LeaderboardQuery &q) {
  std::string k;
  k.reserve(96);
  k += std::to_string(userId.size());
  k.push_back(':');
  k.append(userId);
  k.push_back('|');
  k.append(ScopeSlug(q.scope));
  k.push_back('|');
  k.append(PeriodSlug(q.period));
  k.push_back('|');
  k += std::to_string(q.periodKey.size());
  k.push_back(':');
  k.append(q.periodKey);
  k.push_back('|');
  k += std::to_string(static_cast<int>(q.mode));
  k.push_back('|');
  k += std::to_string(q.subKey);
  k.push_back('|');
  k += std::to_string(q.difficulty);
  k.push_back('|');
  k += std::to_string(q.ruleset);
  k.push_back('|');
  k += std::to_string(q.gameVersion);
  k.push_back('|');
  k += std::to_string(q.limit);
  k.push_back('|');
  k += std::to_string(q.offset);
  return k;
}

std::optional<LeaderboardPage>
ParseLeaderboardPageJson(const nlohmann::json &j, const LeaderboardQuery &q) {
  if (!j.is_object() || !j.contains("entries") || !j["entries"].is_array()) {
    return std::nullopt;
  }
  LeaderboardPage page;
  page.scope = q.scope;
  if (j.contains("scope") && j["scope"].is_string()) {
    page.scope = j["scope"].get<std::string>() == "friends"
                     ? LeaderboardScope::Friends
                     : LeaderboardScope::Global;
  }
  page.period = q.period;
  if (j.contains("period") && j["period"].is_string()) {
    if (const auto p = ParseLeaderboardPeriod(j["period"].get<std::string>())) {
      page.period = *p;
    }
  }
  page.periodKey = j.value("period_key", q.periodKey);
  page.mode = q.mode;
  if (j.contains("mode") && j["mode"].is_number_integer()) {
    const int rawMode = j["mode"].get<int>();
    if (rawMode == static_cast<int>(GameMode::Marathon) ||
        rawMode == static_cast<int>(GameMode::Sprint) ||
        rawMode == static_cast<int>(GameMode::Ultra) ||
        rawMode == static_cast<int>(GameMode::Daily)) {
      page.mode = static_cast<GameMode>(rawMode);
    }
  }
  page.subKey = j.value("sub_key", q.subKey);
  page.totalCount = j.value("total_count", 0);
  page.limit = j.value("limit", q.limit);
  page.offset = j.value("offset", q.offset);

  page.entries.reserve(j["entries"].size());
  for (const auto &item : j["entries"]) {
    if (auto parsed = ParseEntryJson(item)) {
      page.entries.push_back(std::move(*parsed));
    }
  }

  if (j.contains("my_best") && j["my_best"].is_object()) {
    page.myBest = ParseEntryJson(j["my_best"]);
  }
  if (j.contains("my_rank") && j["my_rank"].is_number_integer()) {
    page.myRank = j["my_rank"].get<int>();
  }
  page.fromCache = false;
  return page;
}

std::optional<ReplaySubmitResult> ParseSubmitJson(const nlohmann::json &j,
                                                  int statusCode) {
  if (!j.is_object()) {
    return std::nullopt;
  }
  ReplaySubmitResult res;
  res.accepted = j.value("accepted", true);
  res.duplicate = j.value("duplicate", statusCode == 200);
  res.replayId = j.value("replay_id", "");
  res.replaySha256 = j.value("replay_sha256", "");

  if (j.contains("verified") && j["verified"].is_object()) {
    const auto &v = j["verified"];
    res.score = v.value("score", 0);
    res.lines = v.value("lines", 0);
    res.level = v.value("level", 1);
    res.durationMs = v.value("duration_ms", 0);
  } else {
    res.score = j.value("score", 0);
    res.lines = j.value("lines", 0);
    res.level = j.value("level", 1);
    res.durationMs = j.value("duration_ms", 0);
  }

  if (j.contains("personal_best") && j["personal_best"].is_object()) {
    const auto &pb = j["personal_best"];
    res.pbDaily = pb.value("daily", false);
    res.pbWeekly = pb.value("weekly", false);
    res.pbSeasonal = pb.value("seasonal", false);
    res.pbAllTime = pb.value("all_time", false);
  }

  if (j.contains("ranks") && j["ranks"].is_object()) {
    const auto &r = j["ranks"];
    if (r.contains("all_time") && r["all_time"].is_number_integer()) {
      res.rankAllTime = r["all_time"].get<int>();
    }
    if (r.contains("daily") && r["daily"].is_number_integer()) {
      res.rankDaily = r["daily"].get<int>();
    }
  }
  return res;
}

} // namespace

struct LeaderboardService::Impl {
  HttpClient &http;
  AuthService &auth;
  OnlineConfig config;
  Options options;
  std::shared_ptr<std::atomic<bool>> alive =
      std::make_shared<std::atomic<bool>>(true);

  struct CacheEntry {
    LeaderboardPage page;
    std::string etag;
    SteadyClock::time_point cachedAt{};
    std::list<std::string>::iterator lruIt;
  };

  uint64_t cacheGeneration = 1;
  std::list<std::string> lruOrder;
  std::unordered_map<std::string, CacheEntry> cache;
  std::unordered_map<std::string, DailyChallengeInfo> dailyCache;

  Impl(HttpClient &httpRef, AuthService &authRef, OnlineConfig cfg,
       Options opts)
      : http(httpRef), auth(authRef), config(std::move(cfg)), options(opts) {}

  ~Impl() { Shutdown(); }

  void Shutdown() {
    alive->store(false, std::memory_order_release);
    InvalidateCache();
    dailyCache.clear();
  }

  std::string CurrentUserId() const {
    const auto u = auth.CurrentUser();
    return u ? u->id : std::string{};
  }

  void InvalidateCache() {
    ++cacheGeneration;
    cache.clear();
    lruOrder.clear();
  }

  void TouchLru(std::unordered_map<std::string, CacheEntry>::iterator it) {
    lruOrder.splice(lruOrder.begin(), lruOrder, it->second.lruIt);
  }

  void PutCache(const std::string &key, LeaderboardPage page,
                std::string etag) {
    if (options.maxCacheEntries == 0) {
      return;
    }
    const auto now = SteadyClock::now();
    if (auto it = cache.find(key); it != cache.end()) {
      it->second.page = std::move(page);
      it->second.etag = std::move(etag);
      it->second.cachedAt = now;
      TouchLru(it);
      return;
    }
    while (cache.size() >= options.maxCacheEntries && !lruOrder.empty()) {
      const std::string &oldestKey = lruOrder.back();
      cache.erase(oldestKey);
      lruOrder.pop_back();
    }
    lruOrder.push_front(key);
    CacheEntry entry;
    entry.page = std::move(page);
    entry.etag = std::move(etag);
    entry.cachedAt = now;
    entry.lruIt = lruOrder.begin();
    cache.emplace(key, std::move(entry));
  }

  std::string BuildUrl(std::string_view path) const {
    return config.baseUrl + std::string(path);
  }

  std::string BuildLeaderboardUrl(const LeaderboardQuery &q) const {
    std::string url = BuildUrl("/leaderboards?");
    url += "scope=";
    url.append(ScopeSlug(q.scope));
    url += "&period=";
    url.append(PeriodSlug(q.period));
    if (!q.periodKey.empty()) {
      url += "&period_key=" + PercentEncode(q.periodKey);
    }
    url += "&mode=" + std::to_string(static_cast<int>(q.mode));
    url += "&sub_key=" + std::to_string(q.subKey);
    url += "&difficulty=" + std::to_string(q.difficulty);
    url += "&ruleset=" + std::to_string(q.ruleset);
    url += "&game_version=" + std::to_string(q.gameVersion);
    url += "&limit=" + std::to_string(q.limit);
    url += "&offset=" + std::to_string(q.offset);
    return url;
  }

  void SendSubmitWithToken(std::string packetBody, std::string accessToken,
                           bool retriedAuth, SubmitCallback callback) {
    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = BuildUrl("/leaderboards/submit");
    req.headers = {"Content-Type: application/octet-stream",
                   "Accept: application/json",
                   "Authorization: Bearer " + accessToken};
    req.body = packetBody;

    const auto aliveFlag = alive;
    http.Enqueue(
        std::move(req),
        [this, aliveFlag, retriedAuth,
         bodyCopy = std::move(packetBody), cb = std::move(callback)](
            HttpResponse resp) mutable {
          if (!aliveFlag->load(std::memory_order_acquire)) {
            return;
          }
          if (resp.statusCode == 401 && !retriedAuth) {
            auth.EnsureValidToken(
                [this, aliveFlag, bodyCopy = std::move(bodyCopy),
                 cb = std::move(cb)](bool ok, const std::string &freshToken,
                                       OnlineNotice err) mutable {
                  if (!aliveFlag->load(std::memory_order_acquire)) {
                    return;
                  }
                  if (!ok) {
                    if (cb) {
                      cb(false, ReplaySubmitResult{}, std::move(err));
                    }
                    return;
                  }
                  SendSubmitWithToken(std::move(bodyCopy), freshToken, true,
                                      std::move(cb));
                },
                true);
            return;
          }

          if (!resp.Is2xx()) {
            if (cb) {
              cb(false, ReplaySubmitResult{},
                 NoticeFromResponse(resp, "submit_failed"));
            }
            return;
          }

          const auto json = nlohmann::json::parse(resp.body, nullptr, false);
          auto parsed = ParseSubmitJson(json, resp.statusCode);
          if (!parsed || !parsed->accepted) {
            if (cb) {
              cb(false, ReplaySubmitResult{},
                 OnlineNotice{resp.statusCode, "invalid_json",
                              "Malformed leaderboard submit response", 0});
            }
            return;
          }

          InvalidateCache();
          if (cb) {
            cb(true, std::move(*parsed),
               OnlineNotice{resp.statusCode, {}, {}, 0});
          }
        });
  }

  void ExecuteQueryHttp(const LeaderboardQuery &norm, const std::string &cacheKey,
                        const std::string &capturedUserId,
                        uint64_t capturedGen, std::string etag,
                        std::string accessToken, bool retriedAuth,
                        QueryCallback callback) {
    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = BuildLeaderboardUrl(norm);
    req.headers = {"Accept: application/json"};
    if (!accessToken.empty()) {
      req.headers.push_back("Authorization: Bearer " + accessToken);
    }
    if (!etag.empty()) {
      req.headers.push_back("If-None-Match: " + etag);
    }

    const auto aliveFlag = alive;
    http.Enqueue(
        std::move(req),
        [this, aliveFlag, norm, cacheKey, capturedUserId, capturedGen,
         etag = std::move(etag), retriedAuth,
         cb = std::move(callback)](HttpResponse resp) mutable {
          if (!aliveFlag->load(std::memory_order_acquire)) {
            return;
          }

          if (resp.statusCode == 401 && !retriedAuth &&
              auth.IsAuthenticated()) {
            auth.EnsureValidToken(
                [this, aliveFlag, norm, cacheKey, capturedUserId,
                 etag = std::move(etag), cb = std::move(cb)](
                    bool ok, const std::string &freshToken,
                    OnlineNotice err) mutable {
                  if (!aliveFlag->load(std::memory_order_acquire)) {
                    return;
                  }
                  if (!ok) {
                    if (cb) {
                      cb(false, LeaderboardPage{}, std::move(err));
                    }
                    return;
                  }
                  ExecuteQueryHttp(norm, cacheKey, capturedUserId,
                                   cacheGeneration, std::move(etag), freshToken,
                                   true, std::move(cb));
                },
                true);
            return;
          }

          if (resp.statusCode == 304) {
            if (capturedGen == cacheGeneration &&
                capturedUserId == CurrentUserId()) {
              if (auto it = cache.find(cacheKey); it != cache.end()) {
                it->second.cachedAt = SteadyClock::now();
                TouchLru(it);
                LeaderboardPage cachedPage = it->second.page;
                cachedPage.fromCache = true;
                if (cb) {
                  cb(true, std::move(cachedPage), OnlineNotice{200, {}, {}, 0});
                }
                return;
              }
            }
            // Cache was invalidated while revalidating: fetch fresh without ETag.
            const std::string freshUser = CurrentUserId();
            const std::string freshKey = MakeCacheKey(freshUser, norm);
            if (norm.scope == LeaderboardScope::Friends ||
                auth.IsAuthenticated()) {
              auth.EnsureValidToken(
                  [this, aliveFlag, norm, freshKey, freshUser,
                   cb = std::move(cb)](bool ok, const std::string &tok,
                                         OnlineNotice err) mutable {
                    if (!aliveFlag->load(std::memory_order_acquire)) {
                      return;
                    }
                    if (!ok) {
                      if (cb) {
                        cb(false, LeaderboardPage{}, std::move(err));
                      }
                      return;
                    }
                    ExecuteQueryHttp(norm, freshKey, freshUser, cacheGeneration,
                                     {}, tok, true, std::move(cb));
                  },
                  false);
            } else {
              ExecuteQueryHttp(norm, freshKey, freshUser, cacheGeneration, {},
                               {}, true, std::move(cb));
            }
            return;
          }

          if (!resp.Is2xx()) {
            if (cb) {
              cb(false, LeaderboardPage{},
                 NoticeFromResponse(resp, "leaderboard_query_failed"));
            }
            return;
          }

          const auto json = nlohmann::json::parse(resp.body, nullptr, false);
          auto parsed = ParseLeaderboardPageJson(json, norm);
          if (!parsed) {
            if (cb) {
              cb(false, LeaderboardPage{},
                 OnlineNotice{resp.statusCode, "invalid_json",
                              "Malformed leaderboard payload", 0});
            }
            return;
          }

          if (capturedGen == cacheGeneration &&
              capturedUserId == CurrentUserId()) {
            PutCache(cacheKey, *parsed, resp.Header("etag"));
          }

          if (cb) {
            cb(true, std::move(*parsed),
               OnlineNotice{resp.statusCode, {}, {}, 0});
          }
        });
  }

  void FetchDailyPath(std::string path, uint32_t targetDate,
                      DailyCallback callback) {
    if (!IsValidYyyymmdd(targetDate)) {
      if (callback) {
        callback(MakeFallbackDaily(DailySeed()),
                 OnlineNotice{400, "invalid_date", "Invalid daily date", 0});
      }
      return;
    }

    const std::string dayKey = FormatDailyDate(targetDate);
    if (const auto it = dailyCache.find(dayKey);
        it != dailyCache.end() && !it->second.isFallback) {
      if (callback) {
        callback(it->second, OnlineNotice{200, {}, {}, 0});
      }
      return;
    }

    if (!config.IsConfigured()) {
      if (callback) {
        callback(MakeFallbackDaily(targetDate),
                 OnlineNotice{0, "not_configured",
                              "Online endpoint is not configured", 0});
      }
      return;
    }

    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = BuildUrl(path);
    req.headers = {"Accept: application/json"};

    const auto aliveFlag = alive;
    http.Enqueue(
        std::move(req),
        [this, aliveFlag, targetDate,
         cb = std::move(callback)](HttpResponse resp) mutable {
          if (!aliveFlag->load(std::memory_order_acquire)) {
            return;
          }
          if (!resp.Is2xx()) {
            if (cb) {
              cb(MakeFallbackDaily(targetDate),
                 NoticeFromResponse(resp, "daily_fetch_failed"));
            }
            return;
          }

          const auto json = nlohmann::json::parse(resp.body, nullptr, false);
          auto parsed = ParseDailyChallengeJson(json, targetDate);
          if (!parsed) {
            if (cb) {
              cb(MakeFallbackDaily(targetDate),
                 OnlineNotice{resp.statusCode, "invalid_json",
                              "Malformed daily challenge payload", 0});
            }
            return;
          }

          dailyCache[parsed->dayKey] = *parsed;
          if (cb) {
            cb(*parsed, OnlineNotice{resp.statusCode, {}, {}, 0});
          }
        });
  }
};

LeaderboardService::LeaderboardService(HttpClient &http, AuthService &auth,
                                       OnlineConfig config)
    : LeaderboardService(http, auth, std::move(config), Options{}) {}

LeaderboardService::LeaderboardService(HttpClient &http, AuthService &auth,
                                       OnlineConfig config, Options options)
    : m(std::make_unique<Impl>(http, auth, std::move(config), options)) {}

LeaderboardService::~LeaderboardService() = default;

void LeaderboardService::UpdateConfig(OnlineConfig config) {
  m->config = std::move(config);
  m->InvalidateCache();
  m->dailyCache.clear();
}

void LeaderboardService::InvalidateCache() { m->InvalidateCache(); }

void LeaderboardService::Shutdown() { m->Shutdown(); }

void LeaderboardService::SubmitReplay(const ReplayData &replay,
                                      SubmitCallback callback) {
  if (!m->config.IsConfigured()) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{0, "not_configured",
                            "Online endpoint is not configured", 0});
    }
    return;
  }
  if (replay.Empty()) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{400, "invalid_replay", "Replay is empty", 0});
    }
    return;
  }
  if (!IsEligibleRankedMode(replay.mode)) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{400, "unranked_mode",
                            "Mode is excluded from ranked leaderboards", 0});
    }
    return;
  }
  if (replay.spans.size() > kMaxRankedReplaySpans ||
      replay.TotalTicks() > kMaxRankedReplayTicks) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{413, "replay_too_large",
                            "Replay exceeds ranked span or tick limits", 0});
    }
    return;
  }

  const std::vector<uint8_t> packet = ReplayData::SerializeBytes(replay);
  if (packet.empty() || packet.size() > kMaxRankedReplayBytes) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{413, "payload_too_large",
                            "Replay exceeds 256 KB ranked upload limit", 0});
    }
    return;
  }

  SubmitReplayBytes(packet, std::move(callback));
}

void LeaderboardService::SubmitReplayBytes(std::span<const uint8_t> tsavBytes,
                                           SubmitCallback callback) {
  if (!m->config.IsConfigured()) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{0, "not_configured",
                            "Online endpoint is not configured", 0});
    }
    return;
  }
  if (tsavBytes.empty() || tsavBytes.size() > kMaxRankedReplayBytes) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{413, "payload_too_large",
                            "Replay exceeds 256 KB ranked upload limit", 0});
    }
    return;
  }
  const auto parsed = ReplayData::ParseBytes(tsavBytes);
  if (!parsed || parsed->Empty()) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{400, "invalid_replay",
                            "Replay packet failed validation", 0});
    }
    return;
  }
  if (!IsEligibleRankedMode(parsed->mode)) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{400, "unranked_mode",
                            "Mode is excluded from ranked leaderboards", 0});
    }
    return;
  }
  if (parsed->spans.size() > kMaxRankedReplaySpans ||
      parsed->TotalTicks() > kMaxRankedReplayTicks) {
    if (callback) {
      callback(false, ReplaySubmitResult{},
               OnlineNotice{413, "replay_too_large",
                            "Replay exceeds ranked span or tick limits", 0});
    }
    return;
  }

  std::string body(reinterpret_cast<const char *>(tsavBytes.data()),
                   tsavBytes.size());
  const auto aliveFlag = m->alive;
  m->auth.EnsureValidToken(
      [this, aliveFlag, body = std::move(body), cb = std::move(callback)](
          bool ok, const std::string &token, OnlineNotice err) mutable {
        if (!aliveFlag->load(std::memory_order_acquire)) {
          return;
        }
        if (!ok) {
          if (cb) {
            cb(false, ReplaySubmitResult{}, std::move(err));
          }
          return;
        }
        m->SendSubmitWithToken(std::move(body), token, false, std::move(cb));
      },
      false);
}

void LeaderboardService::Query(const LeaderboardQuery &query,
                               QueryCallback callback, bool bypassCache) {
  if (!m->config.IsConfigured()) {
    if (callback) {
      callback(false, LeaderboardPage{},
               OnlineNotice{0, "not_configured",
                            "Online endpoint is not configured", 0});
    }
    return;
  }

  const LeaderboardQuery norm = NormalizeQuery(query);
  if (!IsEligibleRankedMode(norm.mode)) {
    if (callback) {
      callback(false, LeaderboardPage{},
               OnlineNotice{400, "unranked_mode",
                            "Mode is excluded from ranked leaderboards", 0});
    }
    return;
  }

  if (norm.scope == LeaderboardScope::Friends && !m->auth.IsAuthenticated()) {
    if (callback) {
      callback(false, LeaderboardPage{},
               OnlineNotice{401, "not_authenticated",
                            "Sign in required for Friends leaderboard", 0});
    }
    return;
  }

  const std::string userId = m->CurrentUserId();
  const std::string cacheKey = MakeCacheKey(userId, norm);
  std::string etag;

  if (!bypassCache) {
    if (auto it = m->cache.find(cacheKey); it != m->cache.end()) {
      const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                             SteadyClock::now() - it->second.cachedAt)
                             .count();
      if (ageMs >= 0 && ageMs < m->options.cacheTtlMs) {
        m->TouchLru(it);
        LeaderboardPage cachedPage = it->second.page;
        cachedPage.fromCache = true;
        if (callback) {
          callback(true, std::move(cachedPage), OnlineNotice{200, {}, {}, 0});
        }
        return;
      }
      etag = it->second.etag;
    }
  }

  const uint64_t capturedGen = m->cacheGeneration;
  if (m->auth.IsAuthenticated()) {
    const auto aliveFlag = m->alive;
    m->auth.EnsureValidToken(
        [this, aliveFlag, norm, cacheKey, userId, capturedGen,
         etag = std::move(etag), cb = std::move(callback)](
            bool ok, const std::string &token, OnlineNotice err) mutable {
          if (!aliveFlag->load(std::memory_order_acquire)) {
            return;
          }
          if (!ok) {
            if (cb) {
              cb(false, LeaderboardPage{}, std::move(err));
            }
            return;
          }
          m->ExecuteQueryHttp(norm, cacheKey, userId, capturedGen,
                              std::move(etag), token, false, std::move(cb));
        },
        false);
    return;
  }

  m->ExecuteQueryHttp(norm, cacheKey, userId, capturedGen, std::move(etag),
                      {}, false, std::move(callback));
}

void LeaderboardService::FetchDailyToday(DailyCallback callback) {
  const uint32_t today = DailySeed();
  m->FetchDailyPath("/daily/today", today, std::move(callback));
}

void LeaderboardService::FetchDailySeed(uint32_t yyyymmdd,
                                        DailyCallback callback) {
  const uint32_t target = yyyymmdd == 0 ? DailySeed() : yyyymmdd;
  if (!IsValidYyyymmdd(target)) {
    if (callback) {
      callback(MakeFallbackDaily(DailySeed()),
               OnlineNotice{400, "invalid_date", "Invalid daily date", 0});
    }
    return;
  }
  const std::string dayKey = FormatDailyDate(target);
  m->FetchDailyPath("/daily/seed/" + dayKey, target, std::move(callback));
}

} // namespace Online
