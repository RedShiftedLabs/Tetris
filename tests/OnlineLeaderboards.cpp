#include "BinarySave.h"
#include "Controls.h"
#include "GameMode.h"
#include "LeaderboardService.h"
#include "OnlineClient.h"
#include "PlatformCrypto.h"
#include "Replay.h"
#include "ReplayService.h"
#include "TetrisGame.h"

#include <nlohmann/json.hpp>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using SteadyClock = std::chrono::steady_clock;

void Check(bool ok, const char *msg) {
  if (!ok) {
    throw std::runtime_error(msg);
  }
}

#ifdef _WIN32
using SocketHandle = SOCKET;
using SockLen = int;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
void CloseSocket(SocketHandle s) {
  if (s != kInvalidSocket) {
    closesocket(s);
  }
}
bool SetNonBlocking(SocketHandle s) {
  u_long on = 1;
  return ioctlsocket(s, FIONBIO, &on) == 0;
}
#else
using SocketHandle = int;
using SockLen = socklen_t;
constexpr SocketHandle kInvalidSocket = -1;
void CloseSocket(SocketHandle s) {
  if (s != kInvalidSocket) {
    ::close(s);
  }
}
bool SetNonBlocking(SocketHandle s) {
#ifdef SO_NOSIGPIPE
  int on = 1;
  setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
  const int flags = fcntl(s, F_GETFL, 0);
  return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
#endif

bool SendAll(SocketHandle s, std::string_view data) {
  size_t sent = 0;
  int flags = 0;
#ifdef MSG_NOSIGNAL
  flags = MSG_NOSIGNAL;
#endif
  while (sent < data.size()) {
    const auto n =
        send(s, data.data() + sent, static_cast<int>(data.size() - sent), flags);
    if (n > 0) {
      sent += static_cast<size_t>(n);
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      if (sent == 0 && n == 0) {
        return false;
      }
    }
  }
  return true;
}

std::string ToLower(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

struct ParsedHttpReq {
  std::string method;
  std::string path;
  std::string query;
  std::unordered_map<std::string, std::string> headers;
  std::string body;
};

struct RawHttpResp {
  int status = 200;
  std::string statusText = "OK";
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
};

RawHttpResp
JsonResp(int status, const nlohmann::json &j,
         std::vector<std::pair<std::string, std::string>> extra = {}) {
  RawHttpResp r;
  r.status = status;
  if (status == 200) {
    r.statusText = "OK";
  } else if (status == 201) {
    r.statusText = "Created";
  } else if (status == 304) {
    r.statusText = "Not Modified";
  } else if (status == 400) {
    r.statusText = "Bad Request";
  } else if (status == 401) {
    r.statusText = "Unauthorized";
  } else if (status == 404) {
    r.statusText = "Not Found";
  } else if (status == 409) {
    r.statusText = "Conflict";
  } else if (status == 413) {
    r.statusText = "Payload Too Large";
  } else if (status == 429) {
    r.statusText = "Too Many Requests";
  } else if (status == 503) {
    r.statusText = "Service Unavailable";
  }
  r.headers = std::move(extra);
  r.headers.emplace_back("Content-Type", "application/json; charset=utf-8");
  r.body = j.dump();
  return r;
}

std::unordered_map<std::string, std::string>
ParseQuery(std::string_view query) {
  std::unordered_map<std::string, std::string> out;
  size_t pos = 0;
  while (pos < query.size()) {
    const size_t amp = query.find('&', pos);
    const std::string_view pair = amp == std::string_view::npos
                                      ? query.substr(pos)
                                      : query.substr(pos, amp - pos);
    const size_t eq = pair.find('=');
    if (eq != std::string_view::npos) {
      out[std::string(pair.substr(0, eq))] = std::string(pair.substr(eq + 1));
    }
    if (amp == std::string_view::npos) {
      break;
    }
    pos = amp + 1;
  }
  return out;
}

class MockLeaderboardServer {
public:
  MockLeaderboardServer() {
#ifdef _WIN32
    WSADATA wsa{};
    wsaOk = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
  }

  ~MockLeaderboardServer() {
    Stop();
#ifdef _WIN32
    if (wsaOk) {
      WSACleanup();
    }
#endif
  }

  bool Start(uint16_t requestedPort = 0) {
    listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenFd == kInvalidSocket || !SetNonBlocking(listenFd)) {
      return false;
    }
    int yes = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char *>(&yes), sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(requestedPort);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) !=
            0 ||
        listen(listenFd, 128) != 0) {
      CloseSocket(listenFd);
      listenFd = kInvalidSocket;
      return false;
    }
    sockaddr_in bound{};
    SockLen len = sizeof(bound);
    if (getsockname(listenFd, reinterpret_cast<sockaddr *>(&bound), &len) !=
        0) {
      CloseSocket(listenFd);
      listenFd = kInvalidSocket;
      return false;
    }
    port = ntohs(bound.sin_port);
    worker = std::jthread([this](std::stop_token st) { Run(st); });
    return port != 0;
  }

  void Stop() {
    if (worker.joinable()) {
      worker.request_stop();
      worker.join();
    }
    CloseSocket(listenFd);
    listenFd = kInvalidSocket;
    std::scoped_lock lock(connMutex);
    for (auto &t : clientThreads) {
      if (t.joinable()) {
        t.join();
      }
    }
    clientThreads.clear();
  }

  std::string BaseUrl() const {
    return "http://127.0.0.1:" + std::to_string(port);
  }

  std::atomic<int> submitHits{0};
  std::atomic<int> leaderboardHits{0};
  std::atomic<int> notModifiedHits{0};
  std::atomic<int> dailyHits{0};
  std::atomic<int> replayDownloadHits{0};
  std::atomic<int> refreshHits{0};

  std::atomic<bool> forceQuotaShed{false};
  std::atomic<bool> rejectNextSubmitWith401{false};
  std::atomic<bool> tamperNextReplayDownload{false};

  std::string LastIfNoneMatch() {
    std::scoped_lock lock(stateMutex);
    return lastIfNoneMatch;
  }

  std::pair<std::string, std::string>
  SeedDirectReplay(const ReplayData &replay) {
    std::scoped_lock lock(stateMutex);
    const std::vector<uint8_t> bytes = ReplayData::SerializeBytes(replay);
    const std::string sha = Platform::Sha256Hex(bytes);
    const std::string id = NextId("replay-direct");
    replaysById[id] = StoredReplay{id, "seed_user", sha, bytes};
    return {id, sha};
  }

private:
#ifdef _WIN32
  bool wsaOk = false;
#endif
  SocketHandle listenFd = kInvalidSocket;
  uint16_t port = 0;
  std::jthread worker;
  std::mutex connMutex;
  std::vector<std::jthread> clientThreads;

  std::mutex stateMutex;
  int nextSeq = 1;
  uint64_t etagGen = 1;
  std::string lastIfNoneMatch;

  struct Session {
    std::string accessToken;
    std::string refreshToken;
    std::string userId;
    std::string handle;
    std::string displayName;
    std::string deviceId;
  };

  struct StoredReplay {
    std::string id;
    std::string userId;
    std::string sha256;
    std::vector<uint8_t> bytes;
  };

  struct StoredEntry {
    std::string entryId;
    std::string userId;
    std::string handle;
    std::string displayName;
    std::string playerName;
    int mode = 0;
    uint32_t subKey = 0;
    int startLevel = 1;
    std::string periodType;
    std::string periodKey;
    int score = 0;
    int lines = 0;
    int level = 1;
    int durationMs = 0;
    std::string replayId;
    std::string replaySha256;
    int64_t createdAt = 0;
  };

  std::unordered_map<std::string, Session> sessionsByAccess;
  std::unordered_map<std::string, Session> sessionsByRefresh;
  std::unordered_map<std::string, StoredReplay> replaysById;
  std::vector<StoredEntry> entries;

  std::string NextId(std::string_view p) {
    return std::string(p) + "-" + std::to_string(nextSeq++);
  }

  std::optional<Session> Auth(const ParsedHttpReq &req) const {
    const auto it = req.headers.find("authorization");
    if (it == req.headers.end() || !it->second.starts_with("Bearer ")) {
      return std::nullopt;
    }
    const auto sit = sessionsByAccess.find(it->second.substr(7));
    if (sit == sessionsByAccess.end()) {
      return std::nullopt;
    }
    return sit->second;
  }

  static std::string DefaultPeriodKey(std::string_view period) {
    if (period == "daily") {
      return FormatDailyDate(DailySeed());
    }
    if (period == "weekly") {
      return "2026-W52";
    }
    if (period == "seasonal") {
      return "2026-Q4";
    }
    return "all";
  }

  static uint32_t SeedForDayKey(std::string_view dayKey) {
    const auto digest = Platform::Sha256("daily:" + std::string(dayKey));
    const uint32_t raw = (static_cast<uint32_t>(digest[0]) << 24) |
                         (static_cast<uint32_t>(digest[1]) << 16) |
                         (static_cast<uint32_t>(digest[2]) << 8) |
                         static_cast<uint32_t>(digest[3]);
    return raw == 0 ? 1u : raw;
  }

  static nlohmann::json EntryDto(const StoredEntry &e, int rank) {
    return {
        {"rank", rank},
        {"entry_id", e.entryId},
        {"user_id", e.userId},
        {"handle", e.handle},
        {"display_name", e.displayName},
        {"player_name", e.playerName},
        {"score", e.score},
        {"lines", e.lines},
        {"level", e.level},
        {"start_level", e.startLevel},
        {"duration_ms", e.durationMs},
        {"replay_id", e.replayId},
        {"replay_sha256", e.replaySha256},
        {"created_at", e.createdAt},
    };
  }

  RawHttpResp HandleRequest(const ParsedHttpReq &req) {
    if (forceQuotaShed.load()) {
      return JsonResp(503, {{"error", "quota_shed"}, {"retryAfterSec", 30}},
                      {{"Retry-After", "30"}});
    }

    std::scoped_lock lock(stateMutex);

    if (req.path == "/auth/guest" && req.method == "POST") {
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string uid = NextId("user");
      const std::string did = NextId("dev");
      const std::string acc = NextId("jwt");
      const std::string ref = NextId("rt");
      const std::string handle = "guest_" + uid;
      const std::string display = j.value("display_name", "Guest");
      Session s{acc, ref, uid, handle, display, did};
      sessionsByAccess[acc] = s;
      sessionsByRefresh[ref] = s;
      return JsonResp(
          201,
          {
              {"access_token", acc},
              {"token_type", "Bearer"},
              {"expires_in", 900},
              {"refresh_token", ref},
              {"user",
               {{"id", uid},
                {"handle", handle},
                {"display_name", display},
                {"is_guest", true}}},
              {"device",
               {{"id", did},
                {"device_name", j.value("device_name", "TestClient")},
                {"platform", j.value("platform", "macos")},
                {"last_seen_at", Online::CurrentUnixMs()}}},
          });
    }

    if (req.path == "/auth/refresh" && req.method == "POST") {
      ++refreshHits;
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string ref = j.value("refresh_token", "");
      const auto it = sessionsByRefresh.find(ref);
      if (it == sessionsByRefresh.end()) {
        return JsonResp(401, {{"error", "invalid_grant"}});
      }
      Session s = it->second;
      sessionsByAccess.erase(s.accessToken);
      sessionsByRefresh.erase(ref);
      s.accessToken = NextId("jwt");
      s.refreshToken = NextId("rt");
      sessionsByAccess[s.accessToken] = s;
      sessionsByRefresh[s.refreshToken] = s;
      return JsonResp(
          200,
          {
              {"access_token", s.accessToken},
              {"token_type", "Bearer"},
              {"expires_in", 900},
              {"refresh_token", s.refreshToken},
              {"user",
               {{"id", s.userId},
                {"handle", s.handle},
                {"display_name", s.displayName},
                {"is_guest", true}}},
              {"device",
               {{"id", s.deviceId},
                {"device_name", "TestClient"},
                {"platform", "macos"},
                {"last_seen_at", Online::CurrentUnixMs()}}},
          });
    }

    if (req.path == "/auth/logout" && req.method == "POST") {
      if (const auto auth = Auth(req)) {
        sessionsByRefresh.erase(auth->refreshToken);
        sessionsByAccess.erase(auth->accessToken);
      }
      return JsonResp(200, {{"ok", true}});
    }

    if (req.path == "/auth/account" && req.method == "DELETE") {
      const auto auth = Auth(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }
      sessionsByRefresh.erase(auth->refreshToken);
      sessionsByAccess.erase(auth->accessToken);
      ++etagGen;
      return JsonResp(200, {{"deleted", true}});
    }

    if (req.path == "/daily/today" && req.method == "GET") {
      ++dailyHits;
      const uint32_t today = DailySeed();
      const std::string dayKey = FormatDailyDate(today);
      const uint32_t seed = SeedForDayKey(dayKey);
      const int64_t nowMs = Online::CurrentUnixMs();
      return JsonResp(200, {
                               {"day_key", dayKey},
                               {"seed", seed},
                               {"ruleset", 0},
                               {"starts_at", nowMs - 1000},
                               {"ends_at", nowMs + 86400000},
                           });
    }

    if (req.path.starts_with("/daily/seed/") && req.method == "GET") {
      ++dailyHits;
      const std::string dayKey = req.path.substr(12);
      const std::string todayKey = FormatDailyDate(DailySeed());
      if (dayKey.size() != 10 || dayKey > todayKey) {
        return JsonResp(400, {{"error", "invalid_date"}});
      }
      const uint32_t seed = SeedForDayKey(dayKey);
      const int64_t nowMs = Online::CurrentUnixMs();
      return JsonResp(200, {
                               {"day_key", dayKey},
                               {"seed", seed},
                               {"ruleset", 0},
                               {"starts_at", nowMs - 86400000},
                               {"ends_at", nowMs},
                           });
    }

    if (req.path == "/leaderboards/submit" && req.method == "POST") {
      ++submitHits;
      const auto auth = Auth(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }
      if (rejectNextSubmitWith401.exchange(false)) {
        return JsonResp(401, {{"error", "token_expired"}});
      }
      const std::span<const uint8_t> raw(
          reinterpret_cast<const uint8_t *>(req.body.data()), req.body.size());
      const auto parsed = ReplayData::ParseBytes(raw);
      if (!parsed) {
        return JsonResp(400, {{"error", "invalid_replay"}});
      }
      const int modeInt = static_cast<int>(parsed->mode);
      if (modeInt != 0 && modeInt != 1 && modeInt != 2 && modeInt != 4) {
        return JsonResp(400, {{"error", "unranked_mode"}});
      }
      const std::string sha = Platform::Sha256Hex(raw);
      for (const auto &[rid, r] : replaysById) {
        if (r.userId == auth->userId && r.sha256 == sha) {
          return JsonResp(
              200,
              {
                  {"accepted", true},
                  {"duplicate", true},
                  {"replay_id", rid},
                  {"replay_sha256", sha},
                  {"verified",
                   {{"score", parsed->finalScore},
                    {"lines", parsed->finalLines},
                    {"level", parsed->startLevel},
                    {"duration_ms", parsed->elapsedMs}}},
                  {"personal_best",
                   {{"daily", false},
                    {"weekly", false},
                    {"seasonal", false},
                    {"all_time", false}}},
                  {"ranks", {{"all_time", 1}, {"daily", 1}}},
              });
        }
      }

      const std::string replayId = NextId("replay-lb");
      replaysById[replayId] = StoredReplay{
          replayId, auth->userId, sha,
          std::vector<uint8_t>(raw.begin(), raw.end())};
      const uint32_t subKey =
          parsed->mode == GameMode::Sprint
              ? static_cast<uint32_t>(parsed->targetLines)
              : 0u;
      const int64_t nowMs = Online::CurrentUnixMs();
      const std::array<std::string, 4> periods{"daily", "weekly", "seasonal",
                                               "all_time"};
      std::unordered_map<std::string, bool> pbs;
      for (const auto &pt : periods) {
        const std::string pk = DefaultPeriodKey(pt);
        auto it = std::find_if(entries.begin(), entries.end(), [&](const StoredEntry &e) {
          return e.userId == auth->userId && e.mode == modeInt &&
                 e.subKey == subKey && e.periodType == pt &&
                 e.periodKey == pk;
        });
        auto isBetter = [&](const StoredEntry &old) {
          if (parsed->mode == GameMode::Sprint) {
            return parsed->elapsedMs < old.durationMs ||
                   (parsed->elapsedMs == old.durationMs &&
                    parsed->finalScore > old.score);
          }
          return parsed->finalScore > old.score ||
                 (parsed->finalScore == old.score &&
                  parsed->elapsedMs < old.durationMs);
        };
        if (it == entries.end()) {
          entries.push_back(StoredEntry{
              NextId("entry"), auth->userId, auth->handle, auth->displayName,
              parsed->playerName, modeInt, subKey, parsed->startLevel, pt, pk,
              parsed->finalScore, parsed->finalLines, parsed->startLevel,
              parsed->elapsedMs, replayId, sha, nowMs});
          pbs[pt] = true;
        } else if (isBetter(*it)) {
          it->score = parsed->finalScore;
          it->lines = parsed->finalLines;
          it->durationMs = parsed->elapsedMs;
          it->playerName = parsed->playerName;
          it->replayId = replayId;
          it->replaySha256 = sha;
          it->createdAt = nowMs;
          pbs[pt] = true;
        } else {
          pbs[pt] = false;
        }
      }
      ++etagGen;
      return JsonResp(
          201,
          {
              {"accepted", true},
              {"duplicate", false},
              {"replay_id", replayId},
              {"replay_sha256", sha},
              {"verified",
               {{"score", parsed->finalScore},
                {"lines", parsed->finalLines},
                {"level", parsed->startLevel},
                {"duration_ms", parsed->elapsedMs}}},
              {"personal_best",
               {{"daily", pbs["daily"]},
                {"weekly", pbs["weekly"]},
                {"seasonal", pbs["seasonal"]},
                {"all_time", pbs["all_time"]}}},
              {"ranks", {{"all_time", 1}, {"daily", 1}}},
          });
    }

    if (req.path == "/leaderboards" && req.method == "GET") {
      ++leaderboardHits;
      const auto q = ParseQuery(req.query);
      const std::string scope = q.contains("scope") ? q.at("scope") : "global";
      const std::string period =
          q.contains("period") ? q.at("period") : "all_time";
      const std::string periodKey = q.contains("period_key")
                                        ? q.at("period_key")
                                        : DefaultPeriodKey(period);
      const int mode = q.contains("mode") ? std::stoi(q.at("mode")) : 0;
      const uint32_t subKey = q.contains("sub_key")
                                  ? static_cast<uint32_t>(std::stoul(q.at("sub_key")))
                                  : 0u;
      const int limit = q.contains("limit") ? std::stoi(q.at("limit")) : 25;
      const int offset = q.contains("offset") ? std::stoi(q.at("offset")) : 0;

      const auto auth = Auth(req);
      if (scope == "friends" && !auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }

      const std::string userScope = auth ? auth->userId : "anon";
      const std::string etag = "\"" + std::to_string(etagGen) + "-" +
                               userScope + "-" + scope + "-" + period + "-" +
                               std::to_string(mode) + "-" +
                               std::to_string(subKey) + "-" +
                               std::to_string(limit) + "-" +
                               std::to_string(offset) + "\"";
      if (const auto inm = req.headers.find("if-none-match");
          inm != req.headers.end()) {
        lastIfNoneMatch = inm->second;
        if (inm->second == etag) {
          ++notModifiedHits;
          RawHttpResp r;
          r.status = 304;
          r.statusText = "Not Modified";
          r.headers = {{"ETag", etag}};
          return r;
        }
      }

      std::vector<StoredEntry> matched;
      for (const auto &e : entries) {
        if (e.mode != mode || e.subKey != subKey || e.periodType != period ||
            e.periodKey != periodKey) {
          continue;
        }
        if (scope == "friends" && auth && e.userId != auth->userId) {
          continue;
        }
        matched.push_back(e);
      }

      std::sort(matched.begin(), matched.end(),
                [mode](const StoredEntry &a, const StoredEntry &b) {
                  if (mode == static_cast<int>(GameMode::Sprint)) {
                    if (a.durationMs != b.durationMs) {
                      return a.durationMs < b.durationMs;
                    }
                    return a.score > b.score;
                  }
                  if (a.score != b.score) {
                    return a.score > b.score;
                  }
                  return a.durationMs < b.durationMs;
                });

      nlohmann::json arr = nlohmann::json::array();
      const int start = std::max(0, offset);
      const int end =
          std::min<int>(static_cast<int>(matched.size()), start + limit);
      for (int i = start; i < end; ++i) {
        arr.push_back(EntryDto(matched[static_cast<size_t>(i)], i + 1));
      }

      nlohmann::json myBest = nullptr;
      nlohmann::json myRank = nullptr;
      if (auth) {
        for (size_t i = 0; i < matched.size(); ++i) {
          if (matched[i].userId == auth->userId) {
            myRank = static_cast<int>(i + 1);
            myBest = EntryDto(matched[i], static_cast<int>(i + 1));
            break;
          }
        }
      }

      return JsonResp(200,
                      {
                          {"scope", scope},
                          {"period", period},
                          {"period_key", periodKey},
                          {"mode", mode},
                          {"sub_key", subKey},
                          {"total_count", static_cast<int>(matched.size())},
                          {"limit", limit},
                          {"offset", offset},
                          {"entries", std::move(arr)},
                          {"my_best", std::move(myBest)},
                          {"my_rank", std::move(myRank)},
                      },
                      {{"ETag", etag}});
    }

    if (req.path.starts_with("/replays/") && req.method == "GET") {
      ++replayDownloadHits;
      const std::string id = req.path.substr(9);
      const auto it = replaysById.find(id);
      if (it == replaysById.end()) {
        return JsonResp(404, {{"error", "replay_not_found"}});
      }
      std::vector<uint8_t> bytes = it->second.bytes;
      if (tamperNextReplayDownload.exchange(false) && bytes.size() > 30) {
        bytes.back() ^= 0xFFu;
      }
      RawHttpResp r;
      r.status = 200;
      r.statusText = "OK";
      r.headers = {
          {"Content-Type", "application/octet-stream"},
          {"ETag", "\"" + it->second.sha256 + "\""},
          {"X-Replay-Sha256", it->second.sha256},
          {"X-Replay-Id", id},
      };
      r.body.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());
      return r;
    }

    return JsonResp(404, {{"error", "not_found"}});
  }

  void HandleClient(SocketHandle client) {
    SetNonBlocking(client);
    std::string raw;
    raw.reserve(8192);
    std::array<char, 4096> buf{};
    const auto deadline = SteadyClock::now() + std::chrono::seconds(3);
    size_t headerEnd = std::string::npos;
    size_t expectedBodyLen = 0;

    while (SteadyClock::now() < deadline) {
      const auto n = recv(client, buf.data(), static_cast<int>(buf.size()), 0);
      if (n > 0) {
        raw.append(buf.data(), static_cast<size_t>(n));
        if (headerEnd == std::string::npos) {
          headerEnd = raw.find("\r\n\r\n");
          if (headerEnd != std::string::npos) {
            const std::string lowerHdrs =
                ToLower(std::string_view(raw.data(), headerEnd));
            const size_t clPos = lowerHdrs.find("content-length:");
            if (clPos != std::string::npos) {
              size_t p = clPos + 15;
              while (p < lowerHdrs.size() && lowerHdrs[p] == ' ') {
                ++p;
              }
              size_t len = 0;
              while (p < lowerHdrs.size() && lowerHdrs[p] >= '0' &&
                     lowerHdrs[p] <= '9') {
                len = len * 10 + static_cast<size_t>(lowerHdrs[p] - '0');
                ++p;
              }
              expectedBodyLen = len;
            }
          }
        }
        if (headerEnd != std::string::npos &&
            raw.size() >= headerEnd + 4 + expectedBodyLen) {
          break;
        }
      } else if (n == 0) {
        break;
      } else {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    }

    if (headerEnd == std::string::npos) {
      CloseSocket(client);
      return;
    }

    ParsedHttpReq parsed;
    const size_t lineEnd = raw.find("\r\n");
    const std::string_view reqLine(raw.data(), lineEnd);
    const size_t sp1 = reqLine.find(' ');
    const size_t sp2 = reqLine.find(' ', sp1 + 1);
    if (sp1 == std::string_view::npos || sp2 == std::string_view::npos) {
      CloseSocket(client);
      return;
    }
    parsed.method = std::string(reqLine.substr(0, sp1));
    const std::string_view target = reqLine.substr(sp1 + 1, sp2 - sp1 - 1);
    const size_t qPos = target.find('?');
    if (qPos == std::string_view::npos) {
      parsed.path = std::string(target);
    } else {
      parsed.path = std::string(target.substr(0, qPos));
      parsed.query = std::string(target.substr(qPos + 1));
    }

    size_t pos = lineEnd + 2;
    while (pos < headerEnd) {
      const size_t next = raw.find("\r\n", pos);
      const size_t end =
          (next == std::string::npos || next > headerEnd) ? headerEnd : next;
      const std::string_view line(raw.data() + pos, end - pos);
      const size_t colon = line.find(':');
      if (colon != std::string_view::npos) {
        std::string key = ToLower(line.substr(0, colon));
        std::string_view val = line.substr(colon + 1);
        while (!val.empty() && val.front() == ' ') {
          val.remove_prefix(1);
        }
        parsed.headers[std::move(key)] = std::string(val);
      }
      pos = end + 2;
    }
    if (raw.size() >= headerEnd + 4 + expectedBodyLen) {
      parsed.body = raw.substr(headerEnd + 4, expectedBodyLen);
    }

    const RawHttpResp resp = HandleRequest(parsed);
    std::string out = "HTTP/1.1 " + std::to_string(resp.status) + " " +
                      resp.statusText + "\r\n";
    out += "Connection: close\r\n";
    out += "Content-Length: " + std::to_string(resp.body.size()) + "\r\n";
    for (const auto &[hk, hv] : resp.headers) {
      out += hk + ": " + hv + "\r\n";
    }
    out += "\r\n";
    out += resp.body;
    SendAll(client, out);
    CloseSocket(client);
  }

  void Run(std::stop_token st) {
    while (!st.stop_requested()) {
      sockaddr_in cli{};
      SockLen cliLen = sizeof(cli);
      SocketHandle c =
          accept(listenFd, reinterpret_cast<sockaddr *>(&cli), &cliLen);
      if (c != kInvalidSocket) {
        std::scoped_lock lock(connMutex);
        clientThreads.emplace_back([this, c]() { HandleClient(c); });
      } else {
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
      }
    }
  }
};

struct TempDir {
  std::filesystem::path path;
  explicit TempDir(const char *tag) {
    path = std::filesystem::temp_directory_path() /
           (std::string("tetris_lb_test_") + tag + "_" +
            std::to_string(SteadyClock::now().time_since_epoch().count()));
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

template <typename Pred>
void WaitUntil(Online::OnlineClient &client, Pred &&pred,
               int timeoutMs = 6000) {
  const auto deadline =
      SteadyClock::now() + std::chrono::milliseconds(timeoutMs);
  while (SteadyClock::now() < deadline) {
    client.DrainCallbacks();
    if (pred()) {
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  client.DrainCallbacks();
  Check(pred(), "Timed out waiting for async leaderboard operation");
}

template <typename Pred>
void WaitHttpUntil(Online::HttpClient &http, Pred &&pred,
                   int timeoutMs = 6000) {
  const auto deadline =
      SteadyClock::now() + std::chrono::milliseconds(timeoutMs);
  while (SteadyClock::now() < deadline) {
    http.DrainCallbacks();
    if (pred()) {
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  http.DrainCallbacks();
  Check(pred(), "Timed out waiting for async HTTP operation");
}

Online::OnlineConfig MakeConfig(const std::string &baseUrl,
                                const std::filesystem::path &saveDir,
                                int maxRetries = 1) {
  Online::OnlineConfig cfg;
  cfg.baseUrl = baseUrl;
  cfg.allowInsecureLoopbackHttp = true;
  cfg.saveDir = saveDir;
  cfg.maxRetries = maxRetries;
  return cfg;
}

void SignInGuestBlocking(Online::OnlineClient &client,
                         std::string displayName = "LbTester") {
  std::atomic<bool> done{false};
  bool okOut = false;
  client.Auth().SignInGuest(
      std::move(displayName), "TestMac",
      [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
        okOut = ok;
        done = true;
      });
  WaitUntil(client, [&] { return done.load(); });
  Check(okOut, "Guest sign-in failed");
}

ReplayData MakeSimulatedReplay(GameMode mode, uint32_t seed, int targetLines,
                               int ticks, std::string playerName) {
  TetrisGame game(mode, nullptr, seed, false, 1, targetLines);
  PlayerInput input;
  ReplayRecorder rec;
  rec.Begin(game, 120, 30, 20, playerName);
  constexpr float kStep = 1.0f / 60.0f;
  for (int t = 0; t < ticks && !game.IsGameOver(); ++t) {
    Controls c{};
    if (t % 19 == 2) {
      c.pressed |= Controls::Mask(Action::Clockwise);
    }
    if (t % 11 == 0) {
      c.pressed |= Controls::Mask(Action::Left);
      c.held |= Controls::Mask(Action::Left);
    } else if (t % 11 < 4) {
      c.held |= Controls::Mask(Action::Left);
    }
    if (t % 29 == 5) {
      c.pressed |= Controls::Mask(Action::Hold);
    }
    if (t % 13 == 12) {
      c.pressed |= Controls::Mask(Action::Drop);
    }
    rec.RecordTick(c);
    input.Apply(game, c, kStep, 120, 30, 20);
    game.Update(kStep);
  }
  return rec.Finish(game);
}

Online::ReplaySubmitResult SubmitBlocking(Online::OnlineClient &client,
                                          const ReplayData &replay) {
  std::atomic<bool> done{false};
  bool okOut = false;
  Online::ReplaySubmitResult resOut;
  Online::OnlineNotice noticeOut;
  client.Leaderboards().SubmitReplay(
      replay, [&](bool ok, Online::ReplaySubmitResult res,
                  Online::OnlineNotice notice) {
        okOut = ok;
        resOut = std::move(res);
        noticeOut = std::move(notice);
        done = true;
      });
  WaitUntil(client, [&] { return done.load(); });
  Check(okOut && noticeOut.Ok(), "SubmitReplay failed unexpectedly");
  return resOut;
}

Online::LeaderboardPage QueryBlocking(Online::OnlineClient &client,
                                      const Online::LeaderboardQuery &q,
                                      bool bypassCache = false) {
  std::atomic<bool> done{false};
  bool okOut = false;
  Online::LeaderboardPage pageOut;
  Online::OnlineNotice noticeOut;
  client.Leaderboards().Query(
      q,
      [&](bool ok, Online::LeaderboardPage page, Online::OnlineNotice notice) {
        okOut = ok;
        pageOut = std::move(page);
        noticeOut = std::move(notice);
        done = true;
      },
      bypassCache);
  WaitUntil(client, [&] { return done.load(); });
  Check(okOut && noticeOut.Ok(), "Leaderboard Query failed unexpectedly");
  return pageOut;
}

void TestReplayBytesAndFileParity() {
  TempDir dir("replay_bytes");
  const ReplayData orig =
      MakeSimulatedReplay(GameMode::Sprint, 424242u, 40, 240, "alpha");
  Check(!orig.Empty() && orig.TotalTicks() > 0, "Simulated replay non-empty");

  const std::vector<uint8_t> bytes =
      ReplayData::SerializeBytes(orig, 1735171200000ULL);
  Check(bytes.size() > 24 && bytes[0] == 'T' && bytes[1] == 'S' &&
            bytes[2] == 'A' && bytes[3] == 'V',
        "SerializeBytes emits TSAV header");
  Check(bytes[4] == static_cast<uint8_t>(BinarySave::SaveKind::Replay) &&
            bytes[5] == 0,
        "SerializeBytes uses SaveKind::Replay");

  const auto parsed = ReplayData::ParseBytes(bytes);
  Check(parsed.has_value(), "ParseBytes round-trips valid replay");
  Check(parsed->mode == orig.mode && parsed->seed == orig.seed &&
            parsed->startLevel == orig.startLevel &&
            parsed->targetLines == orig.targetLines &&
            parsed->delay == orig.delay && parsed->rate == orig.rate &&
            parsed->sdf == orig.sdf &&
            parsed->finalScore == orig.finalScore &&
            parsed->finalLines == orig.finalLines &&
            parsed->elapsedMs == orig.elapsedMs &&
            parsed->playerName == "ALPHA" &&
            parsed->spans.size() == orig.spans.size(),
        "ParseBytes preserves all metadata and spans");

  const auto rawFile = dir.path / "raw.tsav";
  Check(BinarySave::WriteRawPacket(rawFile, BinarySave::SaveKind::Replay, bytes,
                                   2u * 1024u * 1024u, false),
        "WriteRawPacket accepts SerializeBytes output");
  const auto loaded = ReplayData::Load(rawFile);
  Check(loaded.has_value() && loaded->TotalTicks() == orig.TotalTicks() &&
            loaded->finalScore == orig.finalScore,
        "ReplayData::Load reads SerializeBytes packet identically");

  // Tamper payload -> CRC mismatch
  auto tampered = bytes;
  tampered.back() ^= 0x55u;
  Check(!ReplayData::ParseBytes(tampered).has_value(),
        "ParseBytes rejects CRC-tampered replay");

  // Truncated / trailing byte -> rejected
  auto truncated = bytes;
  truncated.pop_back();
  Check(!ReplayData::ParseBytes(truncated).has_value(),
        "ParseBytes rejects truncated replay");
  auto withTrail = bytes;
  withTrail.push_back(0);
  Check(!ReplayData::ParseBytes(withTrail).has_value(),
        "ParseBytes rejects trailing garbage");

  // Unranked Bot mode rejected by ParseBytes
  ReplayData botReplay = orig;
  botReplay.mode = GameMode::Bot;
  const auto botBytes = ReplayData::SerializeBytes(botReplay, 12345ULL);
  Check(!ReplayData::ParseBytes(botBytes).has_value(),
        "ParseBytes rejects non-solo mode");
}

void TestSubmitReplayAnd401RefreshRetry() {
  MockLeaderboardServer server;
  Check(server.Start(), "Start MockLeaderboardServer");

  TempDir dir("submit_401");
  Online::OnlineClient client(
      MakeConfig(server.BaseUrl(), dir.path),
      std::make_unique<Platform::MemoryCredentialStore>());
  SignInGuestBlocking(client, "Submitter");

  // Unranked Zen replay is rejected locally without hitting server.
  ReplayData zenReplay =
      MakeSimulatedReplay(GameMode::Zen, 777u, 40, 120, "ZEN");
  {
    std::atomic<bool> done{false};
    bool okOut = true;
    Online::OnlineNotice noticeOut;
    client.Leaderboards().SubmitReplay(
        zenReplay, [&](bool ok, Online::ReplaySubmitResult,
                       Online::OnlineNotice notice) {
          okOut = ok;
          noticeOut = std::move(notice);
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(!okOut && noticeOut.errorCode == "unranked_mode" &&
              server.submitHits.load() == 0,
          "Zen mode rejected locally before network submit");
  }

  // Simulate expired token causing server 401 -> automatic refresh + retry.
  ReplayData sprintReplay =
      MakeSimulatedReplay(GameMode::Sprint, 1001u, 40, 180, "ACE");
  const std::vector<uint8_t> sprintPacket =
      ReplayData::SerializeBytes(sprintReplay, 1735171200000ULL);
  server.rejectNextSubmitWith401 = true;
  Online::ReplaySubmitResult res;
  {
    std::atomic<bool> done{false};
    bool okOut = false;
    client.Leaderboards().SubmitReplayBytes(
        sprintPacket, [&](bool ok, Online::ReplaySubmitResult r,
                          Online::OnlineNotice notice) {
          Check(ok && notice.Ok(), "SubmitReplayBytes ok after 401 refresh");
          okOut = ok;
          res = std::move(r);
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(okOut, "SubmitReplayBytes completed");
  }
  Check(res.accepted && !res.duplicate && !res.replayId.empty() &&
            !res.replaySha256.empty() && res.pbAllTime && res.pbDaily &&
            res.rankAllTime == 1,
        "SubmitReplay succeeded after 401 token refresh retry");
  Check(server.refreshHits.load() == 1 && server.submitHits.load() == 2,
        "SubmitReplay triggered /auth/refresh and retried POST once");

  // Duplicate submission returns idempotently with duplicate=true.
  Online::ReplaySubmitResult dup;
  {
    std::atomic<bool> done{false};
    client.Leaderboards().SubmitReplayBytes(
        sprintPacket, [&](bool ok, Online::ReplaySubmitResult r,
                          Online::OnlineNotice notice) {
          Check(ok && notice.Ok(), "Duplicate SubmitReplayBytes ok");
          dup = std::move(r);
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
  }
  Check(dup.accepted && dup.duplicate && dup.replayId == res.replayId &&
            dup.replaySha256 == res.replaySha256,
        "Duplicate replay returns idempotent 200 duplicate=true");

  // Also verify SubmitReplay(ReplayData) end-to-end.
  const ReplayData marathonReplay =
      MakeSimulatedReplay(GameMode::Marathon, 1002u, 40, 180, "ACE");
  const auto mRes = SubmitBlocking(client, marathonReplay);
  Check(mRes.accepted && !mRes.replayId.empty(),
        "SubmitReplay(ReplayData) succeeded");
}

void TestQueryCaching304PaginationAndCrossAccountIsolation() {
  MockLeaderboardServer server;
  Check(server.Start(), "Start MockLeaderboardServer");

  // Client A submits a score.
  TempDir dirA("clientA");
  Online::OnlineClient clientA(
      MakeConfig(server.BaseUrl(), dirA.path),
      std::make_unique<Platform::MemoryCredentialStore>());
  SignInGuestBlocking(clientA, "Alpha");
  const auto userAId = clientA.CurrentUser()->id;
  ReplayData repA =
      MakeSimulatedReplay(GameMode::Marathon, 2001u, 40, 300, "ALPHA");
  repA.finalScore = 5000;
  repA.elapsedMs = 5000;
  (void)SubmitBlocking(clientA, repA);

  // Client B submits a higher score.
  TempDir dirB("clientB");
  Online::OnlineClient clientB(
      MakeConfig(server.BaseUrl(), dirB.path),
      std::make_unique<Platform::MemoryCredentialStore>());
  SignInGuestBlocking(clientB, "Beta");
  const auto userBId = clientB.CurrentUser()->id;
  ReplayData repB =
      MakeSimulatedReplay(GameMode::Marathon, 2002u, 40, 300, "BETA");
  repB.finalScore = 9000;
  repB.elapsedMs = 5000;
  (void)SubmitBlocking(clientB, repB);

  // Query Global page 1 (limit=1, offset=0) on Client A -> Beta #1, myRank=2.
  Online::LeaderboardQuery q;
  q.scope = Online::LeaderboardScope::Global;
  q.period = Online::LeaderboardPeriod::AllTime;
  q.mode = GameMode::Marathon;
  q.limit = 1;
  q.offset = 0;

  const int hitsBefore = server.leaderboardHits.load();
  const auto page1 = QueryBlocking(clientA, q);
  Check(!page1.fromCache && page1.totalCount == 2 &&
            page1.entries.size() == 1 && page1.entries[0].playerName == "BETA" &&
            page1.myRank == 2 && page1.myBest &&
            page1.myBest->userId == userAId,
        "Global paginated page 1 shows top entry and caller myRank/myBest");
  Check(server.leaderboardHits.load() == hitsBefore + 1, "Hit server once");

  // Second identical query within 30s hits in-memory LRU cache.
  const auto page1Cached = QueryBlocking(clientA, q);
  Check(page1Cached.fromCache && page1Cached.entries.size() == 1 &&
            page1Cached.myRank == 2 &&
            server.leaderboardHits.load() == hitsBefore + 1,
        "30s cache returned page without hitting server");

  // Pagination page 2 (offset=1) returns Alpha #2.
  Online::LeaderboardQuery qPage2 = q;
  qPage2.offset = 1;
  const auto page2 = QueryBlocking(clientA, qPage2);
  Check(!page2.fromCache && page2.entries.size() == 1 &&
            page2.entries[0].rank == 2 &&
            page2.entries[0].playerName == "ALPHA",
        "Paginated page 2 returned rank #2");

  // Friends scope only includes caller's entry in mock (and requires auth).
  Online::LeaderboardQuery qFriends = q;
  qFriends.scope = Online::LeaderboardScope::Friends;
  qFriends.limit = 25;
  const auto friendsPage = QueryBlocking(clientA, qFriends);
  Check(friendsPage.entries.size() == 1 &&
            friendsPage.entries[0].userId == userAId,
        "Friends scope returned authenticated user's entries");

  // Weekly / Seasonal / Daily periods work cleanly.
  for (auto p : {Online::LeaderboardPeriod::Daily,
                 Online::LeaderboardPeriod::Weekly,
                 Online::LeaderboardPeriod::Seasonal}) {
    Online::LeaderboardQuery qp = q;
    qp.period = p;
    qp.limit = 10;
    const auto pRes = QueryBlocking(clientA, qp);
    Check(pRes.period == p && pRes.totalCount == 2,
          "Period query returned expected bucket entries");
  }

  // Submitting a new PB on Client A invalidates Client A's cache.
  ReplayData repA2 =
      MakeSimulatedReplay(GameMode::Marathon, 2003u, 40, 320, "ALPHA");
  repA2.finalScore = 12000;
  repA2.elapsedMs = 5333;
  (void)SubmitBlocking(clientA, repA2);
  const int hitsAfterSubmit = server.leaderboardHits.load();
  const auto pageAfterSubmit = QueryBlocking(clientA, q);
  Check(!pageAfterSubmit.fromCache &&
            pageAfterSubmit.entries[0].playerName == "ALPHA" &&
            pageAfterSubmit.myRank == 1 &&
            server.leaderboardHits.load() == hitsAfterSubmit + 1,
        "SubmitReplay invalidated Client A leaderboard cache");

  // Cross-account isolation on SignOut -> anonymous -> SignIn new user -> DeleteAccount:
  std::atomic<bool> signOutDone{false};
  clientA.Auth().SignOut(
      [&](bool ok, Online::OnlineNotice) {
        Check(ok, "SignOut ok");
        signOutDone = true;
      });
  WaitUntil(clientA, [&] { return signOutDone.load(); });

  // Anonymous query MUST NOT return Client A's cached myBest/myRank!
  const auto anonPage = QueryBlocking(clientA, q);
  Check(!anonPage.fromCache && !anonPage.myBest.has_value() &&
            !anonPage.myRank.has_value(),
        "SignOut invalidated cache so anonymous query has no leaked myBest/myRank");

  // Anonymous Friends query rejected with 401 not_authenticated.
  {
    std::atomic<bool> done{false};
    bool okOut = true;
    Online::OnlineNotice noticeOut;
    clientA.Leaderboards().Query(
        qFriends,
        [&](bool ok, Online::LeaderboardPage, Online::OnlineNotice notice) {
          okOut = ok;
          noticeOut = std::move(notice);
          done = true;
        });
    WaitUntil(clientA, [&] { return done.load(); });
    Check(!okOut && noticeOut.statusCode == 401,
          "Friends query fails with 401 when anonymous");
  }

  // Sign in new user C on same clientA -> cache must not leak prior session.
  SignInGuestBlocking(clientA, "Gamma");
  const auto userCId = clientA.CurrentUser()->id;
  Check(userCId != userAId && userCId != userBId, "New guest user ID distinct");
  const auto pageC = QueryBlocking(clientA, q);
  Check(!pageC.fromCache && !pageC.myBest.has_value() &&
            !pageC.myRank.has_value(),
        "New user session sees clean non-leaked leaderboard page");

  // DeleteAccount also clears session & invalidates cache.
  std::atomic<bool> delDone{false};
  clientA.Auth().DeleteAccount([&](bool ok, Online::OnlineNotice) {
    Check(ok, "DeleteAccount ok");
    delDone = true;
  });
  WaitUntil(clientA, [&] { return delDone.load(); });
  const auto postDel = QueryBlocking(clientA, q);
  Check(!postDel.fromCache, "DeleteAccount invalidated leaderboard cache");

  // Verify 304 ETag revalidation & 32-page LRU eviction via short-TTL LeaderboardService.
  {
    Online::HttpClient http(Online::HttpClient::Options{
        .allowInsecureLoopbackHttp = true, .maxRetries = 1});
    Platform::MemoryCredentialStore creds;
    const auto cfg = MakeConfig(server.BaseUrl(), dirB.path);
    Online::AuthService auth(http, creds, cfg);
    Online::LeaderboardService::Options opts;
    opts.cacheTtlMs = 20;
    opts.maxCacheEntries = 32;
    Online::LeaderboardService svc(http, auth, cfg, opts);

    Online::LeaderboardQuery lq;
    lq.mode = GameMode::Marathon;
    lq.limit = 1;
    lq.offset = 0;

    std::atomic<bool> done{false};
    bool okOut = false;
    Online::LeaderboardPage pOut;
    svc.Query(lq, [&](bool ok, Online::LeaderboardPage page,
                      Online::OnlineNotice) {
      okOut = ok;
      pOut = std::move(page);
      done = true;
    });
    WaitHttpUntil(http, [&] { return done.load(); });
    Check(okOut && !pOut.fromCache, "Initial short-TTL query fetched from server");

    std::this_thread::sleep_for(std::chrono::milliseconds(35));
    const int nmBefore = server.notModifiedHits.load();
    done = false;
    okOut = false;
    Online::OnlineNotice n304;
    svc.Query(lq, [&](bool ok, Online::LeaderboardPage page,
                      Online::OnlineNotice notice) {
      okOut = ok;
      pOut = std::move(page);
      n304 = std::move(notice);
      done = true;
    });
    WaitHttpUntil(http, [&] { return done.load(); });
    Check(okOut && n304.Ok() && pOut.fromCache &&
              server.notModifiedHits.load() == nmBefore + 1,
          "Expired cache entry revalidated via If-None-Match -> 304 Not Modified");

    // Fill 33 distinct queries to verify max 32 LRU eviction with long TTL.
    Online::LeaderboardService::Options lruOpts;
    lruOpts.cacheTtlMs = 30000;
    lruOpts.maxCacheEntries = 32;
    Online::LeaderboardService lruSvc(http, auth, cfg, lruOpts);
    for (int off = 0; off < 33; ++off) {
      Online::LeaderboardQuery qOff = lq;
      qOff.offset = off;
      done = false;
      lruSvc.Query(qOff, [&](bool ok, Online::LeaderboardPage,
                             Online::OnlineNotice) {
        Check(ok, "LRU populate ok");
        done = true;
      });
      WaitHttpUntil(http, [&] { return done.load(); });
    }
    // Offset 1..32 should still be cached; offset 0 was evicted.
    const int hitsBeforeLruCheck = server.leaderboardHits.load();
    Online::LeaderboardQuery q1 = lq;
    q1.offset = 1;
    done = false;
    lruSvc.Query(q1, [&](bool ok, Online::LeaderboardPage page,
                         Online::OnlineNotice) {
      Check(ok && page.fromCache, "Offset 1 still in 32-entry LRU cache");
      done = true;
    });
    WaitHttpUntil(http, [&] { return done.load(); });
    Check(server.leaderboardHits.load() == hitsBeforeLruCheck,
          "Cached LRU entry did not hit server");

    Online::LeaderboardQuery q0 = lq;
    q0.offset = 0;
    done = false;
    lruSvc.Query(q0, [&](bool ok, Online::LeaderboardPage page,
                         Online::OnlineNotice) {
      Check(ok && !page.fromCache, "Evicted offset 0 fetched fresh from server");
      done = true;
    });
    WaitHttpUntil(http, [&] { return done.load(); });
    Check(server.leaderboardHits.load() == hitsBeforeLruCheck + 1,
          "Evicted LRU entry hit server");

    lruSvc.Shutdown();
    svc.Shutdown();
    auth.Shutdown();
    http.Shutdown();
  }
}

void TestDailyTodaySeedAndFallback() {
  MockLeaderboardServer server;
  Check(server.Start(), "Start MockLeaderboardServer");

  TempDir dir("daily");
  Online::OnlineClient client(
      MakeConfig(server.BaseUrl(), dir.path, 0),
      std::make_unique<Platform::MemoryCredentialStore>());

  // 1. FetchDailyToday -> server verified seed
  std::atomic<bool> done{false};
  Online::DailyChallengeInfo todayInfo;
  Online::OnlineNotice todayNotice;
  client.Leaderboards().FetchDailyToday(
      [&](Online::DailyChallengeInfo info, Online::OnlineNotice notice) {
        todayInfo = std::move(info);
        todayNotice = std::move(notice);
        done = true;
      });
  WaitUntil(client, [&] { return done.load(); });
  Check(!todayInfo.isFallback && todayNotice.Ok() &&
            todayInfo.yyyymmdd == DailySeed() &&
            todayInfo.seed != DailySeed() &&
            todayInfo.dayKey == FormatDailyDate(DailySeed()),
        "FetchDailyToday returned server-verified seed");
  Check(server.dailyHits.load() == 1, "FetchDailyToday hit server once");

  // Second FetchDailyToday uses session cache.
  done = false;
  Online::DailyChallengeInfo todayCached;
  client.Leaderboards().FetchDailyToday(
      [&](Online::DailyChallengeInfo info, Online::OnlineNotice) {
        todayCached = std::move(info);
        done = true;
      });
  WaitUntil(client, [&] { return done.load(); });
  Check(!todayCached.isFallback && todayCached.seed == todayInfo.seed &&
            server.dailyHits.load() == 1,
        "FetchDailyToday used session cache");

  // 2. FetchDailySeed for yesterday
  const uint32_t yesterday = ShiftDailySeed(DailySeed(), -1);
  done = false;
  Online::DailyChallengeInfo yInfo;
  client.Leaderboards().FetchDailySeed(
      yesterday,
      [&](Online::DailyChallengeInfo info, Online::OnlineNotice notice) {
        Check(notice.Ok(), "Yesterday daily seed ok");
        yInfo = std::move(info);
        done = true;
      });
  WaitUntil(client, [&] { return done.load(); });
  Check(!yInfo.isFallback && yInfo.yyyymmdd == yesterday &&
            yInfo.dayKey == FormatDailyDate(yesterday),
        "FetchDailySeed fetched yesterday's server seed");

  // 3. 503 quota_shed fallback on fresh client
  server.forceQuotaShed = true;
  Online::OnlineClient shedClient(
      MakeConfig(server.BaseUrl(), dir.path, 0),
      std::make_unique<Platform::MemoryCredentialStore>());
  done = false;
  Online::DailyChallengeInfo shedInfo;
  Online::OnlineNotice shedNotice;
  shedClient.Leaderboards().FetchDailyToday(
      [&](Online::DailyChallengeInfo info, Online::OnlineNotice notice) {
        shedInfo = std::move(info);
        shedNotice = std::move(notice);
        done = true;
      });
  WaitUntil(shedClient, [&] { return done.load(); });
  Check(shedInfo.isFallback && shedInfo.seed == DailySeed() &&
            shedInfo.yyyymmdd == DailySeed() && shedNotice.IsQuotaShed(),
        "503 quota_shed fell back gracefully to local DailySeed()");

  // 4. Offline / unconfigured fallback
  Online::OnlineClient offlineClient(
      Online::OnlineConfig{},
      std::make_unique<Platform::MemoryCredentialStore>());
  done = false;
  Online::DailyChallengeInfo offlineInfo;
  offlineClient.Leaderboards().FetchDailyToday(
      [&](Online::DailyChallengeInfo info, Online::OnlineNotice) {
        offlineInfo = std::move(info);
        done = true;
      });
  WaitUntil(offlineClient, [&] { return done.load(); });
  Check(offlineInfo.isFallback && offlineInfo.seed == DailySeed() &&
            offlineInfo.yyyymmdd == DailySeed(),
        "Offline client fell back to local DailySeed()");
}

void TestReplayServiceDownloadDiskCacheAndShaVerification() {
  MockLeaderboardServer server;
  Check(server.Start(), "Start MockLeaderboardServer");

  TempDir dir("replay_svc");
  Online::OnlineClient client(
      MakeConfig(server.BaseUrl(), dir.path),
      std::make_unique<Platform::MemoryCredentialStore>());
  SignInGuestBlocking(client, "ReplayUser");

  const ReplayData orig =
      MakeSimulatedReplay(GameMode::Ultra, 5555u, 40, 200, "ULTRA");
  const auto submitRes = SubmitBlocking(client, orig);

  // 1. Invalid replay ID rejected locally (path traversal prevention).
  {
    std::atomic<bool> done{false};
    bool okOut = true;
    Online::OnlineNotice noticeOut;
    client.Replays().FetchReplay(
        "../evil-path", submitRes.replaySha256,
        [&](bool ok, std::optional<ReplayData>, bool,
            Online::OnlineNotice notice) {
          okOut = ok;
          noticeOut = std::move(notice);
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(!okOut && noticeOut.errorCode == "invalid_replay_id" &&
              server.replayDownloadHits.load() == 0,
          "Invalid replayId rejected without network call");
  }

  // 2. First fetch downloads from server & caches verbatim .tsav on disk.
  {
    std::atomic<bool> done{false};
    bool okOut = false;
    bool fromCacheOut = true;
    std::optional<ReplayData> fetched;
    client.Replays().FetchReplay(
        submitRes.replayId, submitRes.replaySha256,
        [&](bool ok, std::optional<ReplayData> r, bool fromCache,
            Online::OnlineNotice notice) {
          Check(notice.Ok(), "FetchReplay notice Ok");
          okOut = ok;
          fromCacheOut = fromCache;
          fetched = std::move(r);
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(okOut && !fromCacheOut && fetched.has_value() &&
              fetched->finalScore == orig.finalScore &&
              fetched->TotalTicks() == orig.TotalTicks() &&
              server.replayDownloadHits.load() == 1,
          "First FetchReplay downloaded from server and parsed replay");

    // Verify cached file on disk has exact matching SHA-256!
    const auto cachePath =
        client.Replays().CacheDir() / (submitRes.replayId + ".tsav");
    Check(std::filesystem::exists(cachePath), "Cached .tsav file exists on disk");
    std::ifstream in(cachePath, std::ios::binary);
    std::vector<uint8_t> diskBytes((std::istreambuf_iterator<char>(in)), {});
    Check(Platform::Sha256Hex(diskBytes) == submitRes.replaySha256,
          "On-disk cached .tsav matches expectedSha256 verbatim");
  }

  // 3. Second fetch hits verbatim disk cache without network request.
  {
    std::atomic<bool> done{false};
    bool okOut = false;
    bool fromCacheOut = false;
    client.Replays().FetchReplay(
        submitRes.replayId, submitRes.replaySha256,
        [&](bool ok, std::optional<ReplayData> r, bool fromCache,
            Online::OnlineNotice) {
          okOut = ok && r.has_value();
          fromCacheOut = fromCache;
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(okOut && fromCacheOut && server.replayDownloadHits.load() == 1,
          "Second FetchReplay hit disk cache without downloading");
  }

  // 4. Corrupting cached file on disk recovers by re-downloading valid file.
  {
    const auto cachePath =
        client.Replays().CacheDir() / (submitRes.replayId + ".tsav");
    std::fstream io(cachePath, std::ios::in | std::ios::out | std::ios::binary);
    io.seekp(-1, std::ios::end);
    char b = 0;
    io.get(b);
    io.seekp(-1, std::ios::end);
    b ^= 0x3Cu;
    io.put(b);
    io.close();

    std::atomic<bool> done{false};
    bool okOut = false;
    bool fromCacheOut = true;
    client.Replays().FetchReplay(
        submitRes.replayId, submitRes.replaySha256,
        [&](bool ok, std::optional<ReplayData> r, bool fromCache,
            Online::OnlineNotice) {
          okOut = ok && r.has_value();
          fromCacheOut = fromCache;
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(okOut && !fromCacheOut && server.replayDownloadHits.load() == 2,
          "Corrupted disk cache entry evicted and re-downloaded cleanly");
  }

  // 5. Tampered server download is rejected on SHA-256 mismatch and not cached.
  {
    const ReplayData other =
        MakeSimulatedReplay(GameMode::Marathon, 6666u, 40, 150, "TAMPER");
    const auto [otherId, expectedSha] = server.SeedDirectReplay(other);
    server.tamperNextReplayDownload = true;

    std::atomic<bool> done{false};
    bool okOut = true;
    Online::OnlineNotice noticeOut;
    client.Replays().FetchReplay(
        otherId, expectedSha,
        [&](bool ok, std::optional<ReplayData>, bool,
            Online::OnlineNotice notice) {
          okOut = ok;
          noticeOut = std::move(notice);
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(!okOut && noticeOut.errorCode == "sha256_mismatch",
          "Tampered server download rejected with sha256_mismatch");
    Check(!std::filesystem::exists(client.Replays().CacheDir() /
                                   (otherId + ".tsav")),
          "Tampered download was not written to disk cache");
  }

  // 6. LRU cap of 32 files on disk.
  for (int i = 0; i < 34; ++i) {
    ReplayData r = MakeSimulatedReplay(GameMode::Marathon,
                                       static_cast<uint32_t>(7000 + i), 40, 90,
                                       "LRU");
    const auto [id, sha] = server.SeedDirectReplay(r);
    std::atomic<bool> done{false};
    bool okOut = false;
    client.Replays().FetchReplay(
        id, sha,
        [&](bool ok, std::optional<ReplayData>, bool, Online::OnlineNotice) {
          okOut = ok;
          done = true;
        });
    WaitUntil(client, [&] { return done.load(); });
    Check(okOut, "LRU replay download ok");
  }
  size_t cachedFileCount = 0;
  for (const auto &de :
       std::filesystem::directory_iterator(client.Replays().CacheDir())) {
    if (de.is_regular_file() && de.path().extension() == ".tsav") {
      ++cachedFileCount;
    }
  }
  Check(cachedFileCount <= 32u,
        "ReplayService disk cache pruned to <= 32 files");
}

void TestGeneralizedGhostRaceParity() {
  for (GameMode mode :
       {GameMode::Marathon, GameMode::Sprint, GameMode::Ultra, GameMode::Daily}) {
    const uint32_t seed = (mode == GameMode::Daily) ? 0x1234ABCDu : 9911u;
    const int targetLines = (mode == GameMode::Sprint) ? 20 : 40;
    const ReplayData recorded =
        MakeSimulatedReplay(mode, seed, targetLines, 260, "GHOST");
    const auto bytes = ReplayData::SerializeBytes(recorded, 1735171200000ULL);
    const auto decoded = ReplayData::ParseBytes(bytes);
    Check(decoded.has_value(), "Round-trip replay valid for ghost race");

    RunConfig cfg;
    cfg.mode = mode;
    cfg.startLevel = decoded->startLevel;
    cfg.targetLines = decoded->targetLines;
    cfg.seed = decoded->seed;
    cfg.ghostReplay = std::make_shared<const ReplayData>(*decoded);
    cfg.ghostLabel = "@GHOST";
    if (mode == GameMode::Daily) {
      cfg.dailyDate = DailySeed();
      cfg.dailyServerVerified = true;
    }

    TetrisGame ghostGame(cfg.mode, nullptr, cfg.seed, false, cfg.startLevel,
                         cfg.targetLines);
    PlayerInput ghostInput;
    ReplayReader reader;
    reader.Reset(*cfg.ghostReplay);
    constexpr float kStep = 1.0f / 60.0f;
    Controls c{};
    while (reader.NextTick(c) && !ghostGame.IsGameOver()) {
      ghostInput.Apply(ghostGame, c, kStep, cfg.ghostReplay->delay,
                       cfg.ghostReplay->rate, cfg.ghostReplay->sdf);
      ghostGame.Update(kStep);
    }
    Check(ghostGame.GetScore() == recorded.finalScore &&
              ghostGame.GetLinesCleared() == recorded.finalLines &&
              ghostGame.ElapsedMs() == recorded.elapsedMs,
          "Ghost playback matches recorded score, lines, and elapsedMs");
  }
}

void OptionalLiveBackendSmokeTest() {
  const char *envUrl = std::getenv("TETRIS_TEST_BACKEND_URL");
  if (!envUrl || envUrl[0] == '\0') {
    return;
  }
  std::cout << "Running live backend leaderboard smoke test against " << envUrl
            << "\n";
  TempDir dir("live_lb");
  Online::OnlineConfig cfg = MakeConfig(envUrl, dir.path);
  Online::OnlineClient client(
      cfg, std::make_unique<Platform::MemoryCredentialStore>());
  SignInGuestBlocking(client, "LiveLB");

  std::atomic<bool> dailyDone{false};
  Online::DailyChallengeInfo dailyInfo;
  client.Leaderboards().FetchDailyToday(
      [&](Online::DailyChallengeInfo info, Online::OnlineNotice) {
        dailyInfo = std::move(info);
        dailyDone = true;
      });
  WaitUntil(client, [&] { return dailyDone.load(); });
  Check(!dailyInfo.isFallback && dailyInfo.seed != 0,
        "Live backend /daily/today succeeded");

  Online::LeaderboardQuery q;
  q.mode = GameMode::Marathon;
  const auto page = QueryBlocking(client, q);
  Check(!page.fromCache, "Live backend /leaderboards succeeded");
}

} // namespace

int main() {
  try {
    TestReplayBytesAndFileParity();
    TestSubmitReplayAnd401RefreshRetry();
    TestQueryCaching304PaginationAndCrossAccountIsolation();
    TestDailyTodaySeedAndFallback();
    TestReplayServiceDownloadDiskCacheAndShaVerification();
    TestGeneralizedGhostRaceParity();
    OptionalLiveBackendSmokeTest();
    std::cout << "All online leaderboard tests passed.\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
