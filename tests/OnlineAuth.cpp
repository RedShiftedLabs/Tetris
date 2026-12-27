#include "OnlineClient.h"
#include "PlatformCrypto.h"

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
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using SteadyClock = std::chrono::steady_clock;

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

std::string UrlDecode(std::string_view in) {
  std::string out;
  for (size_t i = 0; i < in.size(); ++i) {
    if (in[i] == '+') {
      out.push_back(' ');
    } else if (in[i] == '%' && i + 2 < in.size()) {
      auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
      };
      const int hi = hex(in[i + 1]);
      const int lo = hex(in[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
      }
    } else {
      out.push_back(in[i]);
    }
  }
  return out;
}

std::unordered_map<std::string, std::string>
ParseQuery(std::string_view query) {
  std::unordered_map<std::string, std::string> out;
  size_t pos = 0;
  while (pos < query.size()) {
    const size_t amp = query.find('&', pos);
    const std::string_view pair =
        amp == std::string_view::npos ? query.substr(pos)
                                      : query.substr(pos, amp - pos);
    const size_t eq = pair.find('=');
    if (eq != std::string_view::npos) {
      out[UrlDecode(pair.substr(0, eq))] = UrlDecode(pair.substr(eq + 1));
    }
    if (amp == std::string_view::npos) {
      break;
    }
    pos = amp + 1;
  }
  return out;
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

RawHttpResp JsonResp(int status, const nlohmann::json &j,
                     std::vector<std::pair<std::string, std::string>> extra = {}) {
  RawHttpResp r;
  r.status = status;
  if (status == 200) r.statusText = "OK";
  else if (status == 201) r.statusText = "Created";
  else if (status == 302) r.statusText = "Found";
  else if (status == 400) r.statusText = "Bad Request";
  else if (status == 401) r.statusText = "Unauthorized";
  else if (status == 404) r.statusText = "Not Found";
  else if (status == 409) r.statusText = "Conflict";
  else if (status == 429) r.statusText = "Too Many Requests";
  else if (status == 500) r.statusText = "Internal Server Error";
  else if (status == 503) r.statusText = "Service Unavailable";
  r.headers = std::move(extra);
  r.headers.emplace_back("Content-Type", "application/json");
  r.body = j.dump();
  return r;
}

class MockAuthTestServer {
public:
  MockAuthTestServer() {
#ifdef _WIN32
    WSADATA wsa{};
    wsaOk = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
  }

  ~MockAuthTestServer() {
    Stop();
#ifdef _WIN32
    if (wsaOk) {
      WSACleanup();
    }
#endif
  }

  bool Start() {
    listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenFd == kInvalidSocket || !SetNonBlocking(listenFd)) {
      return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(0);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
        listen(listenFd, 128) != 0) {
      CloseSocket(listenFd);
      listenFd = kInvalidSocket;
      return false;
    }
    sockaddr_in bound{};
    SockLen len = sizeof(bound);
    if (getsockname(listenFd, reinterpret_cast<sockaddr *>(&bound), &len) != 0) {
      CloseSocket(listenFd);
      listenFd = kInvalidSocket;
      return false;
    }
    port = ntohs(bound.sin_port);
    worker = std::jthread([this](std::stop_token st) { Run(st); });
    return port != 0;
  }

  void Stop() {
    releaseStalled = true;
    stallCv.notify_all();
    ReleaseHeldAuth();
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

  void ReleaseStalled() {
    releaseStalled = true;
    stallCv.notify_all();
  }

  void ReleaseHeldAuth() {
    {
      std::scoped_lock lock(holdAuthMutex);
      holdRefresh = false;
      holdGuest = false;
    }
    holdAuthCv.notify_all();
  }

  std::string BaseUrl() const {
    return "http://127.0.0.1:" + std::to_string(port);
  }

  // Counters for test assertions
  std::atomic<int> dedupHits{0};
  std::atomic<int> transient500Hits{0};
  std::atomic<int> rateLimit429Hits{0};
  std::atomic<int> quotaShedHits{0};
  std::atomic<int> refreshHits{0};
  std::atomic<int> logoutHits{0};
  std::atomic<int> deleteAccountHits{0};
  std::atomic<bool> forceInvalidGrantOnRefresh{false};
  std::atomic<int> devicePollCount{0};
  std::atomic<bool> holdRefresh{false};
  std::atomic<bool> refreshInServer{false};
  std::atomic<bool> holdGuest{false};
  std::atomic<bool> guestInServer{false};

  void ForceLinkProvider(const std::string &userId, const std::string &provider,
                         const std::string &newHandle) {
    std::scoped_lock lock(stateMutex);
    auto it = users.find(userId);
    if (it != users.end()) {
      it->second.isGuest = false;
      it->second.handle = newHandle;
      if (std::ranges::find(it->second.linkedProviders, provider) ==
          it->second.linkedProviders.end()) {
        it->second.linkedProviders.push_back(provider);
      }
    }
  }

  void ApproveDeviceCode(const std::string &userCode) {
    std::scoped_lock lock(stateMutex);
    approvedUserCodes[userCode] = true;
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
  std::atomic<bool> releaseStalled{false};
  std::mutex stallMutex;
  std::condition_variable stallCv;
  std::mutex holdAuthMutex;
  std::condition_variable holdAuthCv;

  std::mutex stateMutex;
  int nextSeq = 1;
  struct UserRec {
    std::string id;
    std::string handle;
    std::string displayName;
    bool isGuest = true;
    std::vector<std::string> linkedProviders;
  };
  struct DeviceRec {
    std::string id;
    std::string userId;
    std::string deviceName;
    std::string platform;
    int64_t lastSeenAt = 0;
    bool revoked = false;
  };
  struct SessionRec {
    std::string accessToken;
    std::string refreshToken;
    std::string userId;
    std::string deviceId;
    bool revoked = false;
  };
  struct OAuthStateRec {
    std::string state;
    std::string provider;
    std::string codeChallenge;
    std::string callbackUri;
    std::string linkUserId;
    std::string exchangeCode;
    std::string authorizedUserId;
    bool consumed = false;
  };
  struct DeviceFlowRec {
    std::string deviceCode;
    std::string userCode;
    std::string provider;
    std::string linkUserId;
    bool consumed = false;
  };

  std::unordered_map<std::string, UserRec> users;
  std::unordered_map<std::string, DeviceRec> devices;
  std::unordered_map<std::string, SessionRec> sessionsByAccess;
  std::unordered_map<std::string, std::string> accessByRefresh;
  std::unordered_map<std::string, OAuthStateRec> oauthStates;
  std::unordered_map<std::string, std::string> stateByExchangeCode;
  std::unordered_map<std::string, DeviceFlowRec> deviceFlows;
  std::unordered_map<std::string, bool> approvedUserCodes;

  std::string NextId(std::string_view prefix) {
    return std::string(prefix) + "_" + std::to_string(nextSeq++);
  }

  nlohmann::json CreateSessionLocked(const std::string &userId,
                                     const std::string &deviceName,
                                     const std::string &platform) {
    const auto &u = users.at(userId);
    const std::string devId = NextId("dev");
    const std::string access = NextId("jwt_access");
    const std::string refresh = NextId("rt_refresh");

    devices[devId] = DeviceRec{devId, userId, deviceName, platform, 1700000000000LL,
                               false};
    sessionsByAccess[access] =
        SessionRec{access, refresh, userId, devId, false};
    accessByRefresh[refresh] = access;

    return {
        {"access_token", access},
        {"token_type", "Bearer"},
        {"expires_in", 900},
        {"refresh_token", refresh},
        {"user",
         {{"id", u.id},
          {"handle", u.handle},
          {"display_name", u.displayName},
          {"is_guest", u.isGuest},
          {"linked_providers", u.linkedProviders}}},
        {"device",
         {{"id", devId},
          {"device_name", deviceName},
          {"platform", platform},
          {"last_seen_at", 1700000000000LL}}},
    };
  }

  std::optional<SessionRec>
  AuthenticateLocked(const ParsedHttpReq &req) const {
    const auto it = req.headers.find("authorization");
    if (it == req.headers.end() || !it->second.starts_with("Bearer ")) {
      return std::nullopt;
    }
    const std::string token = it->second.substr(7);
    const auto sit = sessionsByAccess.find(token);
    if (sit == sessionsByAccess.end() || sit->second.revoked) {
      return std::nullopt;
    }
    const auto dit = devices.find(sit->second.deviceId);
    if (dit == devices.end() || dit->second.revoked) {
      return std::nullopt;
    }
    if (users.find(sit->second.userId) == users.end()) {
      return std::nullopt;
    }
    return sit->second;
  }

  RawHttpResp HandleRequest(const ParsedHttpReq &req) {
    // Test harness routes for HttpClient
    if (req.path == "/test/dedup" && req.method == "GET") {
      const int hit = ++dedupHits;
      std::this_thread::sleep_for(std::chrono::milliseconds(60));
      const auto authIt = req.headers.find("authorization");
      return JsonResp(200, {
                               {"hit", hit},
                               {"auth", authIt != req.headers.end()
                                            ? authIt->second
                                            : ""},
                           });
    }
    if (req.path == "/test/retry-500" && req.method == "GET") {
      const int hit = ++transient500Hits;
      if (hit < 3) {
        return JsonResp(500, {{"error", "upstream_fail"},
                              {"message", "Transient 500"}});
      }
      return JsonResp(200, {{"ok", true}, {"attempts", hit}});
    }
    if (req.path == "/test/retry-429" && req.method == "GET") {
      const int hit = ++rateLimit429Hits;
      if (hit == 1) {
        return JsonResp(429, {{"error", "rate_limited"}},
                        {{"Retry-After", "1"}});
      }
      return JsonResp(200, {{"ok", true}, {"attempts", hit}});
    }
    if (req.path == "/test/quota-shed" && req.method == "GET") {
      ++quotaShedHits;
      return JsonResp(503, {{"error", "quota_shed"}, {"retryAfterSec", 42}},
                      {{"Retry-After", "42"}});
    }
    if (req.path == "/test/stall" && req.method == "GET") {
      std::unique_lock lock(stallMutex);
      stallCv.wait_for(lock, std::chrono::seconds(20),
                       [&] { return releaseStalled.load(); });
      return JsonResp(200, {{"stalled", false}});
    }

    if (req.path == "/auth/providers" && req.method == "GET") {
      return JsonResp(200, {{"providers", {"google", "github", "future"}}});
    }

    if (req.path == "/auth/guest" && req.method == "POST") {
      if (holdGuest.load()) {
        guestInServer = true;
        std::unique_lock hlock(holdAuthMutex);
        holdAuthCv.wait_for(hlock, std::chrono::seconds(5),
                            [&] { return !holdGuest.load(); });
      }
      std::scoped_lock lock(stateMutex);
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string display = j.value("display_name", "Guest");
      const std::string devName = j.value("device_name", "Desktop Client");
      const std::string platform = j.value("platform", "unknown");
      const std::string uid = NextId("user");
      users[uid] = UserRec{uid, "guest_" + uid, display, true, {}};
      return JsonResp(201, CreateSessionLocked(uid, devName, platform));
    }

    if (req.path == "/auth/refresh" && req.method == "POST") {
      ++refreshHits;
      if (holdRefresh.load()) {
        refreshInServer = true;
        std::unique_lock hlock(holdAuthMutex);
        holdAuthCv.wait_for(hlock, std::chrono::seconds(5),
                            [&] { return !holdRefresh.load(); });
      }
      if (forceInvalidGrantOnRefresh) {
        return JsonResp(401, {{"error", "invalid_grant"},
                              {"message", "Session revoked"}});
      }
      std::scoped_lock lock(stateMutex);
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string rt = j.value("refresh_token", "");
      const auto rit = accessByRefresh.find(rt);
      if (rit == accessByRefresh.end()) {
        return JsonResp(401, {{"error", "invalid_grant"}});
      }
      const std::string oldAccess = rit->second;
      auto sit = sessionsByAccess.find(oldAccess);
      if (sit == sessionsByAccess.end() || sit->second.revoked) {
        return JsonResp(401, {{"error", "invalid_grant"}});
      }
      const auto oldSession = sit->second;
      const auto dit = devices.find(oldSession.deviceId);
      if (dit == devices.end() || dit->second.revoked) {
        return JsonResp(401, {{"error", "session_revoked"}});
      }

      // Rotate tokens
      accessByRefresh.erase(rit);
      sessionsByAccess.erase(sit);
      const std::string newAccess = NextId("jwt_access");
      const std::string newRefresh = NextId("rt_refresh");
      sessionsByAccess[newAccess] = SessionRec{
          newAccess, newRefresh, oldSession.userId, oldSession.deviceId, false};
      accessByRefresh[newRefresh] = newAccess;

      const auto &u = users.at(oldSession.userId);
      const auto &d = dit->second;
      return JsonResp(200, {
                               {"access_token", newAccess},
                               {"token_type", "Bearer"},
                               {"expires_in", 900},
                               {"refresh_token", newRefresh},
                               {"user",
                                {{"id", u.id},
                                 {"handle", u.handle},
                                 {"display_name", u.displayName},
                                 {"is_guest", u.isGuest},
                                 {"linked_providers", u.linkedProviders}}},
                               {"device",
                                {{"id", d.id},
                                 {"device_name", d.deviceName},
                                 {"platform", d.platform},
                                 {"last_seen_at", d.lastSeenAt}}},
                           });
    }

    // Auth API routes matching backend/src/auth/routes.ts
    std::scoped_lock lock(stateMutex);

    if (req.path == "/auth/oauth/start" && req.method == "POST") {
      std::string linkUserId;
      if (req.headers.contains("authorization")) {
        auto auth = AuthenticateLocked(req);
        if (!auth) {
          return JsonResp(401, {{"error", "unauthorized"}});
        }
        linkUserId = auth->userId;
      }
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string provider = j.value("provider", "");
      const std::string challenge = j.value("code_challenge", "");
      const std::string cbUri = j.value("callback_uri", "");
      // Generate server-authoritative state (matching backend/src/auth/routes.ts).
      const std::string state = NextId("oauth_state_0123456789");
      oauthStates[state] = OAuthStateRec{
          state, provider, challenge, cbUri, linkUserId, "", "", false};

      const std::string authorizeUrl =
          BaseUrl() + "/auth/mock/authorize?provider=" + provider +
          "&state=" + state;
      return JsonResp(200, {
                               {"authorize_url", authorizeUrl},
                               {"state", state},
                               {"expires_in", 300},
                           });
    }

    if (req.path == "/auth/mock/authorize" && req.method == "GET") {
      const auto q = ParseQuery(req.query);
      const auto stIt = q.find("state");
      if (stIt == q.end() || oauthStates.find(stIt->second) == oauthStates.end()) {
        return JsonResp(400, {{"error", "invalid_state"}});
      }
      auto &rec = oauthStates.at(stIt->second);
      std::string uid = rec.linkUserId;
      if (uid.empty()) {
        uid = NextId("user");
        users[uid] = UserRec{uid, "player_" + uid, "OAuth Player", false,
                             {rec.provider}};
      } else {
        users[uid].isGuest = false;
        users[uid].displayName = "LinkedPlayer";
        if (users[uid].handle.starts_with("guest_")) {
          users[uid].handle = "player_" + uid;
        }
        if (std::ranges::find(users[uid].linkedProviders, rec.provider) ==
            users[uid].linkedProviders.end()) {
          users[uid].linkedProviders.push_back(rec.provider);
        }
      }
      rec.authorizedUserId = uid;
      rec.exchangeCode = NextId("exch_code_0123456789");
      stateByExchangeCode[rec.exchangeCode] = rec.state;

      // Redirect ONLY with exchange_code + state (zero access/refresh tokens!)
      RawHttpResp r;
      r.status = 302;
      r.statusText = "Found";
      r.headers.emplace_back("Location", rec.callbackUri + "?code=" +
                                             rec.exchangeCode + "&state=" +
                                             rec.state);
      return r;
    }

    if (req.path == "/auth/oauth/exchange" && req.method == "POST") {
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string code = j.value("exchange_code", "");
      const std::string verifier = j.value("code_verifier", "");
      const std::string devName = j.value("device_name", "Desktop Client");
      const std::string platform = j.value("platform", "unknown");

      const auto mapIt = stateByExchangeCode.find(code);
      if (mapIt == stateByExchangeCode.end()) {
        return JsonResp(401, {{"error", "invalid_grant"}});
      }
      auto &rec = oauthStates.at(mapIt->second);
      if (rec.consumed) {
        return JsonResp(401, {{"error", "invalid_grant"}});
      }
      const std::string expectedChallenge =
          Platform::Base64UrlEncode(Platform::Sha256(verifier));
      if (expectedChallenge != rec.codeChallenge) {
        return JsonResp(401, {{"error", "invalid_grant"},
                              {"message", "PKCE mismatch"}});
      }
      rec.consumed = true;
      return JsonResp(200,
                      CreateSessionLocked(rec.authorizedUserId, devName, platform));
    }

    if (req.path == "/auth/device/start" && req.method == "POST") {
      std::string linkUserId;
      if (req.headers.contains("authorization")) {
        auto auth = AuthenticateLocked(req);
        if (!auth) {
          return JsonResp(401, {{"error", "unauthorized"}});
        }
        linkUserId = auth->userId;
      }
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string provider = j.value("provider", "github");
      const std::string devCode = NextId("dev_code_0123456789");
      const std::string userCode = "ABCD-2345";
      deviceFlows[devCode] =
          DeviceFlowRec{devCode, userCode, provider, linkUserId, false};
      return JsonResp(200, {
                               {"device_code", devCode},
                               {"user_code", userCode},
                               {"verification_uri",
                                BaseUrl() + "/auth/device/verify"},
                               {"expires_in", 600},
                               {"interval", 1},
                           });
    }

    if (req.path == "/auth/device/poll" && req.method == "POST") {
      if (++devicePollCount == 1) {
        return JsonResp(429, {{"error", "rate_limited"}, {"retryAfterSec", 1}});
      }
      const auto j = nlohmann::json::parse(req.body, nullptr, false);
      const std::string devCode = j.value("device_code", "");
      const std::string devName = j.value("device_name", "Desktop Client");
      const std::string platform = j.value("platform", "unknown");

      auto it = deviceFlows.find(devCode);
      if (it == deviceFlows.end() || it->second.consumed) {
        return JsonResp(400, {{"error", "invalid_grant"}});
      }
      if (!approvedUserCodes[it->second.userCode]) {
        return JsonResp(400, {{"error", "authorization_pending"}, {"interval", 1}});
      }
      it->second.consumed = true;
      std::string uid = it->second.linkUserId;
      if (uid.empty()) {
        uid = NextId("user");
        users[uid] = UserRec{uid, "devuser_" + uid, "Device User", false,
                             {it->second.provider}};
      } else {
        users[uid].isGuest = false;
        if (users[uid].handle.starts_with("guest_")) {
          users[uid].handle = "player_" + uid;
        }
        if (std::ranges::find(users[uid].linkedProviders, it->second.provider) ==
            users[uid].linkedProviders.end()) {
          users[uid].linkedProviders.push_back(it->second.provider);
        }
      }
      return JsonResp(200, CreateSessionLocked(uid, devName, platform));
    }

    if (req.path == "/auth/me" && req.method == "GET") {
      auto auth = AuthenticateLocked(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }
      const auto &u = users.at(auth->userId);
      return JsonResp(200, {{"user",
                             {{"id", u.id},
                              {"handle", u.handle},
                              {"display_name", u.displayName},
                              {"is_guest", u.isGuest},
                              {"linked_providers", u.linkedProviders}}}});
    }

    if (req.path == "/auth/logout" && req.method == "POST") {
      ++logoutHits;
      auto auth = AuthenticateLocked(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }
      sessionsByAccess[auth->accessToken].revoked = true;
      return JsonResp(200, {{"ok", true}});
    }

    if (req.path == "/auth/devices" && req.method == "GET") {
      auto auth = AuthenticateLocked(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }
      nlohmann::json arr = nlohmann::json::array();
      for (const auto &[id, d] : devices) {
        if (d.userId == auth->userId) {
          arr.push_back({
              {"id", d.id},
              {"device_name", d.deviceName},
              {"platform", d.platform},
              {"last_seen_at", d.lastSeenAt},
              {"revoked_at", d.revoked ? nlohmann::json(1700000001000LL)
                                       : nlohmann::json(nullptr)},
              {"is_current", d.id == auth->deviceId},
          });
        }
      }
      return JsonResp(200, {{"devices", arr}});
    }

    if (req.path.starts_with("/auth/devices/") && req.method == "DELETE") {
      auto auth = AuthenticateLocked(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }
      const std::string targetId = req.path.substr(14);
      auto dit = devices.find(targetId);
      if (dit == devices.end() || dit->second.userId != auth->userId) {
        return JsonResp(404, {{"error", "device_not_found"}});
      }
      dit->second.revoked = true;
      return JsonResp(200, {{"ok", true}, {"revoked_device_id", targetId}});
    }

    if (req.path == "/auth/account" && req.method == "DELETE") {
      ++deleteAccountHits;
      auto auth = AuthenticateLocked(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }
      const std::string uid = auth->userId;
      users.erase(uid);
      for (auto it = sessionsByAccess.begin(); it != sessionsByAccess.end();) {
        if (it->second.userId == uid) {
          accessByRefresh.erase(it->second.refreshToken);
          it = sessionsByAccess.erase(it);
        } else {
          ++it;
        }
      }
      return JsonResp(200, {{"ok", true}, {"deleted_user_id", uid}});
    }

    return JsonResp(404, {{"error", "not_found"}});
  }

  void HandleClient(SocketHandle client) {
    SetNonBlocking(client);
    std::string raw;
    raw.reserve(4096);
    std::array<char, 2048> buf{};
    const auto deadline = SteadyClock::now() + std::chrono::seconds(2);
    size_t headerEnd = std::string::npos;
    size_t expectedBodyLen = 0;

    while (SteadyClock::now() < deadline) {
      const auto n = recv(client, buf.data(), static_cast<int>(buf.size()), 0);
      if (n > 0) {
        raw.append(buf.data(), static_cast<size_t>(n));
        if (headerEnd == std::string::npos) {
          headerEnd = raw.find("\r\n\r\n");
          if (headerEnd != std::string::npos) {
            const std::string_view hdrs(raw.data(), headerEnd);
            const std::string lowerHdrs = ToLower(hdrs);
            const size_t clPos = lowerHdrs.find("content-length:");
            if (clPos != std::string::npos) {
              size_t p = clPos + 15;
              while (p < lowerHdrs.size() && lowerHdrs[p] == ' ') ++p;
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
      const size_t end = next == std::string::npos ? headerEnd : next;
      const std::string_view line(raw.data() + pos, end - pos);
      const size_t colon = line.find(':');
      if (colon != std::string_view::npos) {
        std::string key = ToLower(line.substr(0, colon));
        std::string_view val = line.substr(colon + 1);
        while (!val.empty() && (val.front() == ' ' || val.front() == '\t')) {
          val.remove_prefix(1);
        }
        parsed.headers[std::move(key)] = std::string(val);
      }
      pos = end + 2;
    }

    if (raw.size() >= headerEnd + 4) {
      parsed.body = raw.substr(headerEnd + 4, expectedBodyLen);
    }

    const RawHttpResp resp = HandleRequest(parsed);
    std::string wire = "HTTP/1.1 " + std::to_string(resp.status) + " " +
                       resp.statusText + "\r\nConnection: close\r\n";
    for (const auto &[k, v] : resp.headers) {
      wire += k + ": " + v + "\r\n";
    }
    wire += "Content-Length: " + std::to_string(resp.body.size()) + "\r\n\r\n" +
            resp.body;
    (void)SendAll(client, wire);
    CloseSocket(client);
  }

  void Run(std::stop_token st) {
    while (!st.stop_requested()) {
#ifdef _WIN32
      fd_set readSet;
      FD_ZERO(&readSet);
      FD_SET(listenFd, &readSet);
      timeval tv{0, 10000};
      if (select(0, &readSet, nullptr, nullptr, &tv) <= 0) {
        continue;
      }
#else
      pollfd pfd{listenFd, POLLIN, 0};
      if (poll(&pfd, 1, 10) <= 0) {
        continue;
      }
#endif
      SocketHandle client = accept(listenFd, nullptr, nullptr);
      if (client != kInvalidSocket) {
        std::scoped_lock lock(connMutex);
        clientThreads.emplace_back(
            [this, client](std::stop_token) { HandleClient(client); });
      }
    }
  }
};

uint16_t ReserveUnusedClosedPort() {
  SocketHandle s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == kInvalidSocket) {
    return 59999;
  }
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(0);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  uint16_t port = 59999;
  if (bind(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
    sockaddr_in bound{};
    SockLen len = sizeof(bound);
    if (getsockname(s, reinterpret_cast<sockaddr *>(&bound), &len) == 0) {
      port = ntohs(bound.sin_port);
    }
  }
  CloseSocket(s);
  return port;
}

Online::HttpRequest MakeGet(std::string url) {
  Online::HttpRequest r;
  r.method = Online::HttpMethod::Get;
  r.url = std::move(url);
  return r;
}

template <typename Pred>
bool WaitUntil(Online::HttpClient &http, Pred &&pred,
               std::chrono::milliseconds timeout = std::chrono::seconds(8)) {
  const auto deadline = SteadyClock::now() + timeout;
  while (SteadyClock::now() < deadline) {
    http.DrainCallbacks();
    if (pred()) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  http.DrainCallbacks();
  return pred();
}

template <typename Pred>
bool WaitUntil(Online::OnlineClient &client, Pred &&pred,
               std::chrono::milliseconds timeout = std::chrono::seconds(8)) {
  const auto deadline = SteadyClock::now() + timeout;
  while (SteadyClock::now() < deadline) {
    client.DrainCallbacks();
    if (pred()) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  client.DrainCallbacks();
  return pred();
}

bool TestHttpClient(MockAuthTestServer &server) {
  std::cout << "[1/6] Testing HttpClient dedup, queue cap, retry, 503 quota_shed, TLS & <50ms shutdown...\n";

  // 1. Strict https:// enforcement & loopback rules
  {
    Online::HttpClient::Options strictOpts;
    strictOpts.allowInsecureLoopbackHttp = false;
    Online::HttpClient strictHttp(strictOpts);

    std::atomic<int> done{0};
    Online::HttpResponse rLoopback, rRemote, rFile;
    strictHttp.Enqueue(MakeGet(server.BaseUrl() + "/test/dedup"),
                       [&](Online::HttpResponse r) {
                         rLoopback = std::move(r);
                         ++done;
                       });
    strictHttp.Enqueue(
        MakeGet("http://example.com/insecure"),
        [&](Online::HttpResponse r) {
          rRemote = std::move(r);
          ++done;
        });
    strictHttp.Enqueue(MakeGet("file:///etc/passwd"),
                       [&](Online::HttpResponse r) {
                         rFile = std::move(r);
                         ++done;
                       });

    if (!WaitUntil(strictHttp, [&] { return done.load() == 3; })) {
      std::cerr << "TLS check callbacks timed out\n";
      return false;
    }
    if (rLoopback.errorCode != "insecure_url" ||
        rRemote.errorCode != "insecure_url" ||
        rFile.errorCode != "insecure_url") {
      std::cerr << "Expected insecure_url rejections\n";
      return false;
    }
  }

  Online::HttpClient::Options opts;
  opts.allowInsecureLoopbackHttp = true;
  opts.baseBackoffMs = 60;
  opts.maxBackoffMs = 400;
  opts.maxRetries = 3;
  Online::HttpClient http(opts);

  // Also ensure allowInsecureLoopbackHttp=true STILL rejects non-loopback http://
  {
    bool done = false;
    Online::HttpResponse resp;
    http.Enqueue(MakeGet("http://example.com/bad"),
                 [&](Online::HttpResponse r) {
                   resp = std::move(r);
                   done = true;
                 });
    if (!WaitUntil(http, [&] { return done; }) ||
        resp.errorCode != "insecure_url") {
      std::cerr << "Non-loopback HTTP was not rejected when allowInsecureLoopbackHttp=true\n";
      return false;
    }
  }

  // 2. In-flight GET deduplication: 4 concurrent identical GETs -> 1 server hit
  {
    server.dedupHits = 0;
    std::vector<Online::HttpResponse> resps(4);
    std::atomic<int> done{0};
    for (int i = 0; i < 4; ++i) {
      Online::HttpRequest req;
      req.method = Online::HttpMethod::Get;
      req.url = server.BaseUrl() + "/test/dedup";
      req.headers = {"Authorization: Bearer tokA", "Accept: application/json"};
      http.Enqueue(std::move(req), [&, i](Online::HttpResponse r) {
        resps[static_cast<size_t>(i)] = std::move(r);
        ++done;
      });
    }
    // Different auth header must NOT coalesce with tokA
    Online::HttpResponse diffResp;
    bool diffDone = false;
    {
      Online::HttpRequest req;
      req.method = Online::HttpMethod::Get;
      req.url = server.BaseUrl() + "/test/dedup";
      req.headers = {"Authorization: Bearer tokB", "Accept: application/json"};
      http.Enqueue(std::move(req), [&](Online::HttpResponse r) {
        diffResp = std::move(r);
        diffDone = true;
      });
    }

    if (!WaitUntil(http, [&] { return done.load() == 4 && diffDone; })) {
      std::cerr << "GET dedup timed out\n";
      return false;
    }
    if (server.dedupHits.load() != 2) {
      std::cerr << "Expected 2 total hits (1 for 4 coalesced + 1 diff auth), got "
                << server.dedupHits.load() << "\n";
      return false;
    }
    for (int i = 0; i < 4; ++i) {
      if (!resps[static_cast<size_t>(i)].Is2xx() ||
          resps[static_cast<size_t>(i)].body != resps[0].body) {
        std::cerr << "Coalesced response mismatch at " << i << "\n";
        return false;
      }
    }
  }

  // 3. Exponential backoff retry on transient 500
  {
    server.transient500Hits = 0;
    bool done = false;
    Online::HttpResponse resp;
    http.Enqueue(MakeGet(server.BaseUrl() + "/test/retry-500"),
                 [&](Online::HttpResponse r) {
                   resp = std::move(r);
                   done = true;
                 });
    if (!WaitUntil(http, [&] { return done; }) || !resp.Is2xx() ||
        server.transient500Hits.load() != 3) {
      std::cerr << "Transient 500 retry failed (hits="
                << server.transient500Hits.load() << ", status=" << resp.statusCode
                << ")\n";
      return false;
    }
  }

  // 4. 429 Retry-After
  {
    server.rateLimit429Hits = 0;
    bool done = false;
    Online::HttpResponse resp;
    http.Enqueue(MakeGet(server.BaseUrl() + "/test/retry-429"),
                 [&](Online::HttpResponse r) {
                   resp = std::move(r);
                   done = true;
                 });
    if (!WaitUntil(http, [&] { return done; }) || !resp.Is2xx() ||
        server.rateLimit429Hits.load() != 2) {
      std::cerr << "429 Retry-After retry failed\n";
      return false;
    }
  }

  // 5. 503 quota_shed surfaces immediately with zero retries
  {
    server.quotaShedHits = 0;
    bool done = false;
    Online::HttpResponse resp;
    http.Enqueue(MakeGet(server.BaseUrl() + "/test/quota-shed"),
                 [&](Online::HttpResponse r) {
                   resp = std::move(r);
                   done = true;
                 });
    if (!WaitUntil(http, [&] { return done; }) || resp.statusCode != 503 ||
        resp.errorCode != "quota_shed" || resp.retryAfterSec != 42 ||
        server.quotaShedHits.load() != 1) {
      std::cerr << "503 quota_shed behavior failed (hits="
                << server.quotaShedHits.load() << ", code=" << resp.errorCode
                << ", retryAfter=" << resp.retryAfterSec << ")\n";
      return false;
    }
  }

  // 6. Bounded queue cap (64) & < 50ms shutdown during stalled requests
  {
    Online::HttpClient::Options capOpts;
    capOpts.allowInsecureLoopbackHttp = true;
    capOpts.maxQueueSize = 64;
    capOpts.maxRetries = 0;
    Online::HttpClient capHttp(capOpts);

    for (int i = 0; i < 64; ++i) {
      Online::HttpRequest req;
      req.method = Online::HttpMethod::Get;
      req.url = server.BaseUrl() + "/test/stall?i=" + std::to_string(i);
      req.totalTimeout = std::chrono::milliseconds(20000);
      capHttp.Enqueue(std::move(req), [](Online::HttpResponse) {});
    }

    bool overflowDone = false;
    Online::HttpResponse overflowResp;
    const auto t0 = SteadyClock::now();
    capHttp.Enqueue(MakeGet(server.BaseUrl() + "/test/stall?overflow=1"),
                    [&](Online::HttpResponse r) {
                      overflowResp = std::move(r);
                      overflowDone = true;
                    });
    const auto enqueueMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            SteadyClock::now() - t0)
            .count();

    capHttp.DrainCallbacks();
    if (!overflowDone || overflowResp.errorCode != "queue_full" ||
        enqueueMs > 20) {
      std::cerr << "Bounded queue cap 64 check failed (done=" << overflowDone
                << ", code=" << overflowResp.errorCode
                << ", enqueueMs=" << enqueueMs << ")\n";
      return false;
    }

    const auto shutStart = SteadyClock::now();
    capHttp.Shutdown();
    const auto shutMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            SteadyClock::now() - shutStart)
                            .count();
    std::cout << "  Stalled-transfer shutdown latency: " << shutMs << " ms\n";
    if (shutMs >= 50) {
      std::cerr << "Shutdown exceeded 50 ms budget (" << shutMs << " ms)\n";
      return false;
    }
    server.ReleaseStalled();
  }

  return true;
}

bool TestGuestPersistenceAndLink(MockAuthTestServer &server) {
  std::cout << "[2/6] Testing guest login, credential store restore & guest->OAuth linking...\n";
  auto sharedStore = std::make_shared<Platform::MemoryCredentialStore>();

  struct StoreForwarder final : public Platform::ICredentialStore {
    std::shared_ptr<Platform::MemoryCredentialStore> inner;
    explicit StoreForwarder(std::shared_ptr<Platform::MemoryCredentialStore> p)
        : inner(std::move(p)) {}
    bool SaveSecret(std::string_view k, std::string_view v) override {
      return inner->SaveSecret(k, v);
    }
    std::optional<std::string> LoadSecret(std::string_view k) override {
      return inner->LoadSecret(k);
    }
    bool DeleteSecret(std::string_view k) override {
      return inner->DeleteSecret(k);
    }
    bool ClearPrefix(std::string_view p) override {
      return inner->ClearPrefix(p);
    }
    bool IsReducedSecurityFallback() const override { return false; }
  };

  Online::OnlineConfig cfg;
  cfg.baseUrl = server.BaseUrl();
  cfg.allowInsecureLoopbackHttp = true;
  cfg.deviceName = "TestMac";
  cfg.platformName = "macos";

  std::string guestUserId;
  std::string guestDeviceId;
  {
    Online::OnlineClient client(cfg, std::make_unique<StoreForwarder>(sharedStore));
    if (client.IsAuthenticated()) {
      std::cerr << "Unexpected initial auth\n";
      return false;
    }

    bool done = false;
    bool ok = false;
    client.Auth().SignInGuest(
        "GuestHero", "TestMac",
        [&](bool s, std::optional<Online::AuthSession> sess, Online::OnlineNotice) {
          ok = s;
          if (sess) {
            guestUserId = sess->user.id;
            guestDeviceId = sess->device.id;
          }
          done = true;
        });

    if (!WaitUntil(client, [&] { return done; }) || !ok ||
        !client.IsAuthenticated() ||
        client.Status() != Online::OnlineStatus::Authenticated ||
        !client.CurrentUser()->isGuest) {
      std::cerr << "Guest login failed\n";
      return false;
    }
  }

  // Restore session in fresh OnlineClient instance
  {
    Online::OnlineClient restored(cfg, std::make_unique<StoreForwarder>(sharedStore));
    if (!restored.IsAuthenticated() ||
        restored.Status() != Online::OnlineStatus::Authenticated ||
        !restored.CurrentUser() || restored.CurrentUser()->id != guestUserId ||
        !restored.CurrentDevice() || restored.CurrentDevice()->id != guestDeviceId) {
      std::cerr << "Session restore failed on new OnlineClient\n";
      return false;
    }

    // Link guest -> Discord OAuth via PKCE loopback
    Online::HttpClient helperHttp(Online::HttpClient::Options{
        .allowInsecureLoopbackHttp = true, .maxRetries = 0});
    bool sawPending = false;
    bool oauthDone = false;
    bool oauthOk = false;
    std::string callbackRedirectUrl;

    restored.Auth().SetBrowserLauncher([&](std::string_view authUrl) {
      // Simulate user browser hitting /auth/mock/authorize and following 302 to loopback
      helperHttp.Enqueue(
          MakeGet(std::string(authUrl)),
          [&](Online::HttpResponse authResp) {
            if (authResp.statusCode != 302) {
              return;
            }
            callbackRedirectUrl = authResp.Header("location");
            // Assert zero tokens in callback URL!
            if (callbackRedirectUrl.find("access_token") != std::string::npos ||
                callbackRedirectUrl.find("refresh_token") != std::string::npos) {
              return;
            }
            helperHttp.Enqueue(
                MakeGet(callbackRedirectUrl),
                [](Online::HttpResponse) {});
          });
      return true;
    });

    restored.Auth().StartOAuth(
        Online::OAuthProvider::Discord,
        [&](bool s, std::optional<Online::AuthSession>, Online::OnlineNotice n) {
          oauthOk = s;
          if (!s) {
            std::cerr << "Guest->OAuth link error: " << n.errorCode << " "
                      << n.message << "\n";
          }
          oauthDone = true;
        },
        [&](const Online::OAuthPendingInfo &) { sawPending = true; });

    const auto deadline = SteadyClock::now() + std::chrono::seconds(8);
    while (SteadyClock::now() < deadline && !oauthDone) {
      helperHttp.DrainCallbacks();
      restored.DrainCallbacks();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    helperHttp.DrainCallbacks();
    restored.DrainCallbacks();

    if (!sawPending || !oauthDone || !oauthOk ||
        !restored.CurrentUser() ||
        restored.CurrentUser()->id != guestUserId ||
        restored.CurrentUser()->isGuest ||
        restored.CurrentUser()->handle.starts_with("guest_") ||
        !restored.Auth().IsProviderLinked(Online::OAuthProvider::Discord) ||
        restored.Auth().IsProviderLinked(Online::OAuthProvider::Google)) {
      std::cerr << "Guest->OAuth linking failed (sawPending=" << sawPending
                << ", done=" << oauthDone << ", ok=" << oauthOk << ")\n";
      return false;
    }

    // Verify GET /auth/me (RefreshCurrentUser) updates linked providers & handle
    server.ForceLinkProvider(guestUserId, "google", "player_refreshed");
    bool meDone = false;
    bool meOk = false;
    restored.Auth().RefreshCurrentUser([&](bool ok, Online::OnlineNotice) {
      meOk = ok;
      meDone = true;
    });
    if (!WaitUntil(restored, [&] { return meDone; }) || !meOk ||
        !restored.Auth().IsProviderLinked(Online::OAuthProvider::Google) ||
        !restored.Auth().IsProviderLinked(Online::OAuthProvider::Discord) ||
        restored.CurrentUser()->handle != "player_refreshed") {
      std::cerr << "RefreshCurrentUser (/auth/me) did not update linkedProviders/handle\n";
      return false;
    }
  }

  return true;
}

bool TestFullPkceOAuthAndDeviceFlow(MockAuthTestServer &server) {
  std::cout << "[3/6] Testing standalone PKCE OAuth & device authorization polling...\n";
  Online::OnlineConfig cfg;
  cfg.baseUrl = server.BaseUrl();
  cfg.allowInsecureLoopbackHttp = true;

  {
    Online::OnlineClient client(
        cfg, std::make_unique<Platform::MemoryCredentialStore>());
    auto &auth = client.Auth();
    auth.RefreshProviders();
    using Online::OAuthProvider;
    if (!WaitUntil(client, [&] { return !auth.ProviderAvailable(OAuthProvider::Discord); }) ||
        !auth.ProviderAvailable(OAuthProvider::Google) ||
        !auth.ProviderAvailable(OAuthProvider::GitHub) || client.IsAuthenticated()) {
      std::cerr << "Provider discovery must respect the configured list without signing in\n";
      return false;
    }
  }

  // Standalone PKCE OAuth (Google)
  {
    Online::OnlineClient client(
        cfg, std::make_unique<Platform::MemoryCredentialStore>());
    Online::HttpClient browserHttp(Online::HttpClient::Options{
        .allowInsecureLoopbackHttp = true, .maxRetries = 0});

    std::string capturedCallbackUrl;
    client.Auth().SetBrowserLauncher([&](std::string_view authUrl) {
      browserHttp.Enqueue(
          MakeGet(std::string(authUrl)),
          [&](Online::HttpResponse r) {
            if (r.statusCode == 302) {
              capturedCallbackUrl = r.Header("location");
              browserHttp.Enqueue(
                  MakeGet(capturedCallbackUrl),
                  [](Online::HttpResponse) {});
            }
          });
      return true;
    });

    bool done = false;
    bool ok = false;
    client.Auth().StartOAuth(
        Online::OAuthProvider::Google,
        [&](bool s, std::optional<Online::AuthSession>, Online::OnlineNotice) {
          ok = s;
          done = true;
        });

    const auto deadline = SteadyClock::now() + std::chrono::seconds(8);
    while (SteadyClock::now() < deadline && !done) {
      browserHttp.DrainCallbacks();
      client.DrainCallbacks();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (!done || !ok || !client.IsAuthenticated() ||
        client.CurrentUser()->isGuest ||
        capturedCallbackUrl.find("access_token") != std::string::npos ||
        capturedCallbackUrl.find("refresh_token") != std::string::npos ||
        capturedCallbackUrl.find("code=") == std::string::npos ||
        capturedCallbackUrl.find("state=") == std::string::npos) {
      std::cerr << "Standalone PKCE OAuth failed\n";
      return false;
    }
  }

  // Device flow polling (GitHub)
  {
    server.devicePollCount = 0;
    Online::AuthService::Options authOpts;
    authOpts.devicePollIntervalOverrideMs = 50;
    Online::OnlineClient client(
        cfg, std::make_unique<Platform::MemoryCredentialStore>(), authOpts);

    bool pendingSeen = false;
    std::string userCode;
    bool done = false;
    bool ok = false;

    client.Auth().StartDeviceOAuth(
        Online::OAuthProvider::GitHub,
        [&](const Online::OAuthPendingInfo &info) {
          pendingSeen = info.isDeviceFlow && !info.userCode.empty() &&
                        !info.verificationUri.empty();
          userCode = info.userCode;
        },
        [&](bool s, std::optional<Online::AuthSession>, Online::OnlineNotice) {
          ok = s;
          done = true;
        });

    if (!WaitUntil(client, [&] { return pendingSeen && server.devicePollCount.load() >= 2; })) {
      std::cerr << "Device flow did not reach pending poll state\n";
      return false;
    }
    server.ApproveDeviceCode(userCode);

    if (!WaitUntil(client, [&] { return done; }) || !ok ||
        !client.IsAuthenticated() || client.CurrentUser()->isGuest) {
      std::cerr << "Device flow completion failed\n";
      return false;
    }
  }

  return true;
}

bool TestSingleFlightRefreshAndLifecycle(MockAuthTestServer &server) {
  std::cout << "[4/6] Testing single-flight refresh (5 callers -> 1 /auth/refresh), 401 clear, devices, sign-out & delete...\n";
  Online::OnlineConfig cfg;
  cfg.baseUrl = server.BaseUrl();
  cfg.allowInsecureLoopbackHttp = true;

  Online::OnlineClient client(
      cfg, std::make_unique<Platform::MemoryCredentialStore>());

  bool signedIn = false;
  client.Auth().SignInGuest(
      "RefreshUser", "PrimaryMac",
      [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
        signedIn = ok;
      });
  if (!WaitUntil(client, [&] { return signedIn; }) || !client.IsAuthenticated()) {
    std::cerr << "SignInGuest failed in refresh test\n";
    return false;
  }

  const std::string originalAccess = client.CurrentSession()->accessToken;
  client.Auth().DebugExpireAccessTokenForTesting();
  server.refreshHits = 0;

  // Fire 5 concurrent EnsureValidToken calls -> must coalesce into exactly 1 /auth/refresh
  std::vector<std::string> tokens(5);
  std::atomic<int> okCount{0};
  std::atomic<int> doneCount{0};
  for (int i = 0; i < 5; ++i) {
    client.Auth().EnsureValidToken(
        [&, i](bool ok, const std::string &tok, Online::OnlineNotice) {
          if (ok) {
            tokens[static_cast<size_t>(i)] = tok;
            ++okCount;
          }
          ++doneCount;
        });
  }

  if (!WaitUntil(client, [&] { return doneCount.load() == 5; }) ||
      okCount.load() != 5 || server.refreshHits.load() != 1) {
    std::cerr << "Single-flight refresh failed (ok=" << okCount.load()
              << ", refreshHits=" << server.refreshHits.load() << ")\n";
    return false;
  }
  for (int i = 0; i < 5; ++i) {
    if (tokens[static_cast<size_t>(i)].empty() ||
        tokens[static_cast<size_t>(i)] == originalAccess ||
        tokens[static_cast<size_t>(i)] != tokens[0]) {
      std::cerr << "Coalesced refresh token mismatch at " << i << "\n";
      return false;
    }
  }

  // ListDevices & RevokeDevice
  bool devicesDone = false;
  std::vector<Online::DeviceInfo> devs;
  client.Auth().ListDevices(
      [&](bool ok, std::vector<Online::DeviceInfo> list, Online::OnlineNotice) {
        if (ok) {
          devs = std::move(list);
        }
        devicesDone = true;
      });
  if (!WaitUntil(client, [&] { return devicesDone; }) || devs.size() != 1 ||
      !devs[0].isCurrent) {
    std::cerr << "ListDevices failed\n";
    return false;
  }

  bool revokeDone = false;
  bool revokeOk = false;
  client.Auth().RevokeDevice(devs[0].id, [&](bool ok, Online::OnlineNotice) {
    revokeOk = ok;
    revokeDone = true;
  });
  if (!WaitUntil(client, [&] { return revokeDone; }) || !revokeOk ||
      client.IsAuthenticated()) {
    std::cerr << "RevokeDevice failed\n";
    return false;
  }

  // Sign in again -> test 401 invalid_grant on refresh clears session + credential store
  signedIn = false;
  client.Auth().SignInGuest(
      "RefreshUser2", "PrimaryMac2",
      [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
        signedIn = ok;
      });
  if (!WaitUntil(client, [&] { return signedIn; }) || !client.IsAuthenticated()) {
    std::cerr << "SignInGuest 2 failed\n";
    return false;
  }

  // 401 invalid_grant on refresh clears session + credential store
  server.forceInvalidGrantOnRefresh = true;
  bool refreshFailDone = false;
  bool refreshFailOk = true;
  client.Auth().RefreshNow(
      [&](bool ok, const std::string &, Online::OnlineNotice) {
        refreshFailOk = ok;
        refreshFailDone = true;
      });
  if (!WaitUntil(client, [&] { return refreshFailDone; }) || refreshFailOk ||
      client.IsAuthenticated() ||
      client.Credentials()
          .LoadSecret(Online::AuthService::kSessionCredentialKey)
          .has_value()) {
    std::cerr << "401 invalid_grant did not clear session & credential store\n";
    return false;
  }
  server.forceInvalidGrantOnRefresh = false;

  // Sign in again -> SignOut clears session & calls /auth/logout
  signedIn = false;
  client.Auth().SignInGuest(
      "LogoutUser", "Mac2",
      [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
        signedIn = ok;
      });
  if (!WaitUntil(client, [&] { return signedIn; })) {
    return false;
  }
  server.logoutHits = 0;
  bool logoutDone = false;
  client.Auth().SignOut([&](bool ok, Online::OnlineNotice) {
    logoutDone = ok;
  });
  if (!WaitUntil(client, [&] { return logoutDone; }) ||
      server.logoutHits.load() != 1 || client.IsAuthenticated()) {
    std::cerr << "SignOut failed\n";
    return false;
  }

  // Sign in again -> DeleteAccount calls DELETE /auth/account and clears session
  signedIn = false;
  client.Auth().SignInGuest(
      "DeleteUser", "Mac3",
      [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
        signedIn = ok;
      });
  if (!WaitUntil(client, [&] { return signedIn; })) {
    return false;
  }
  server.deleteAccountHits = 0;
  bool delDone = false;
  bool delOk = false;
  client.Auth().DeleteAccount([&](bool ok, Online::OnlineNotice) {
    delOk = ok;
    delDone = true;
  });
  if (!WaitUntil(client, [&] { return delDone; }) || !delOk ||
      server.deleteAccountHits.load() != 1 || client.IsAuthenticated() ||
      client.Credentials()
          .LoadSecret(Online::AuthService::kSessionCredentialKey)
          .has_value()) {
    std::cerr << "DeleteAccount failed\n";
    return false;
  }

  // Regression test: in-flight /auth/refresh and /auth/guest must NOT resurrect
  // session after SignOut()!
  {
    signedIn = false;
    client.Auth().SignInGuest(
        "RaceUser", "MacRace",
        [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
          signedIn = ok;
        });
    if (!WaitUntil(client, [&] { return signedIn; }) ||
        !client.IsAuthenticated()) {
      std::cerr << "SignInGuest failed before race test\n";
      return false;
    }

    client.Auth().DebugExpireAccessTokenForTesting();
    server.refreshInServer = false;
    server.holdRefresh = true;

    bool staleRefreshDone = false;
    bool staleRefreshOk = true;
    client.Auth().RefreshNow(
        [&](bool ok, const std::string &, Online::OnlineNotice) {
          staleRefreshOk = ok;
          staleRefreshDone = true;
        });

    if (!WaitUntil(client, [&] { return server.refreshInServer.load(); })) {
      server.ReleaseHeldAuth();
      std::cerr << "Server did not observe held /auth/refresh\n";
      return false;
    }

    bool signOutDone = false;
    client.Auth().SignOut([&](bool, Online::OnlineNotice) { signOutDone = true; });
    if (!staleRefreshDone || staleRefreshOk || client.IsAuthenticated() ||
        client.Credentials()
            .LoadSecret(Online::AuthService::kSessionCredentialKey)
            .has_value()) {
      server.ReleaseHeldAuth();
      std::cerr << "SignOut did not immediately fail refresh waiter and clear session\n";
      return false;
    }

    server.ReleaseHeldAuth();
    // Wait for logout & stale refresh HTTP responses to arrive and drain.
    if (!WaitUntil(client, [&] { return signOutDone; })) {
      std::cerr << "SignOut callback timed out\n";
      return false;
    }
    for (int i = 0; i < 15; ++i) {
      client.DrainCallbacks();
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    if (client.IsAuthenticated() || client.CurrentSession().has_value() ||
        client.Status() != Online::OnlineStatus::Offline ||
        client.Credentials()
            .LoadSecret(Online::AuthService::kSessionCredentialKey)
            .has_value()) {
      std::cerr << "Stale /auth/refresh resurrected session after SignOut!\n";
      return false;
    }

    // Also verify in-flight /auth/guest superseded by SignOut() does not resurrect.
    server.guestInServer = false;
    server.holdGuest = true;
    bool staleGuestDone = false;
    bool staleGuestOk = true;
    client.Auth().SignInGuest(
        "StaleGuest", "MacRace",
        [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
          staleGuestOk = ok;
          staleGuestDone = true;
        });
    if (!WaitUntil(client, [&] { return server.guestInServer.load(); })) {
      server.ReleaseHeldAuth();
      std::cerr << "Server did not observe held /auth/guest\n";
      return false;
    }
    client.Auth().SignOut([](bool, Online::OnlineNotice) {});
    server.ReleaseHeldAuth();
    if (!WaitUntil(client, [&] { return staleGuestDone; }) || staleGuestOk ||
        client.IsAuthenticated() || client.CurrentSession().has_value() ||
        client.Credentials()
            .LoadSecret(Online::AuthService::kSessionCredentialKey)
            .has_value()) {
      std::cerr << "Stale /auth/guest resurrected session after SignOut!\n";
      return false;
    }
  }

  return true;
}

bool TestOfflineResilience() {
  std::cout << "[5/6] Testing offline resilience against closed loopback port...\n";
  const uint16_t closedPort = ReserveUnusedClosedPort();
  Online::OnlineConfig cfg;
  cfg.baseUrl = "http://127.0.0.1:" + std::to_string(closedPort);
  cfg.allowInsecureLoopbackHttp = true;
  cfg.maxRetries = 0;
  cfg.connectTimeoutMs = 500;
  cfg.defaultTimeoutMs = 1000;

  Online::OnlineClient client(
      cfg, std::make_unique<Platform::MemoryCredentialStore>());

  bool done = false;
  bool ok = true;
  Online::OnlineNotice notice;
  client.Auth().SignInGuest(
      "OfflinePlayer", "Mac",
      [&](bool s, std::optional<Online::AuthSession>, Online::OnlineNotice n) {
        ok = s;
        notice = std::move(n);
        done = true;
      });

  if (!WaitUntil(client, [&] { return done; }) || ok ||
      client.Status() != Online::OnlineStatus::Offline ||
      notice.statusCode != 0 || notice.errorCode.empty()) {
    std::cerr << "Offline resilience test failed (done=" << done << ", ok=" << ok
              << ", code=" << notice.errorCode << ")\n";
    return false;
  }

  return true;
}

bool TestOptionalLiveWranglerSmoke() {
  const char *envBackend = std::getenv("TETRIS_TEST_BACKEND_URL");
  if (!envBackend || std::string_view(envBackend).empty()) {
    std::cout << "[6/6] TETRIS_TEST_BACKEND_URL not set; skipping live Worker smoke check.\n";
    return true;
  }

  std::cout << "[6/6] Running live Worker smoke flow against " << envBackend << "...\n";
  Online::OnlineConfig cfg;
  cfg.baseUrl = envBackend;
  while (!cfg.baseUrl.empty() && cfg.baseUrl.back() == '/') {
    cfg.baseUrl.pop_back();
  }
  cfg.allowInsecureLoopbackHttp =
      cfg.baseUrl.starts_with("http://127.0.0.1") ||
      cfg.baseUrl.starts_with("http://[::1]");

  Online::OnlineClient client(
      cfg, std::make_unique<Platform::MemoryCredentialStore>());

  bool guestDone = false;
  bool guestOk = false;
  client.Auth().SignInGuest(
      "LiveSmoke", "CTestMac",
      [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice n) {
        guestOk = ok;
        if (!ok) {
          std::cerr << "Live guest signin failed: " << n.statusCode << " "
                    << n.errorCode << " " << n.message << "\n";
        }
        guestDone = true;
      });
  if (!WaitUntil(client, [&] { return guestDone; }) || !guestOk) {
    return false;
  }

  // Single-flight refresh against live D1 Worker
  client.Auth().DebugExpireAccessTokenForTesting();
  std::atomic<int> refreshDone{0};
  std::atomic<int> refreshOk{0};
  for (int i = 0; i < 3; ++i) {
    client.Auth().EnsureValidToken(
        [&](bool ok, const std::string &, Online::OnlineNotice) {
          if (ok) ++refreshOk;
          ++refreshDone;
        });
  }
  if (!WaitUntil(client, [&] { return refreshDone.load() == 3; }) ||
      refreshOk.load() != 3) {
    std::cerr << "Live Worker single-flight refresh failed\n";
    return false;
  }

  bool delDone = false;
  bool delOk = false;
  client.Auth().DeleteAccount([&](bool ok, Online::OnlineNotice) {
    delOk = ok;
    delDone = true;
  });
  if (!WaitUntil(client, [&] { return delDone; }) || !delOk) {
    std::cerr << "Live Worker DeleteAccount failed\n";
    return false;
  }

  // Full PKCE OAuth loopback verification against live Worker (/auth/oauth/start -> /auth/mock/authorize -> /auth/oauth/callback -> loopback -> /auth/oauth/exchange)
  {
    Online::OnlineClient oauthClient(
        cfg, std::make_unique<Platform::MemoryCredentialStore>());
    Online::HttpClient browserHttp(Online::HttpClient::Options{
        .allowInsecureLoopbackHttp = true, .maxRetries = 0});

    std::string finalCallbackUrl;
    std::string hopError;
    oauthClient.Auth().SetBrowserLauncher([&](std::string_view authUrl) {
      std::array<uint8_t, 6> rnd{};
      (void)Platform::RandomBytes(rnd);
      std::string url(authUrl);
      url += (url.find('?') == std::string::npos ? '?' : '&');
      url += "sub=ctest_live_" + Platform::Base64UrlEncode(rnd);

      // Hop 1: /auth/mock/authorize -> 302 /auth/oauth/callback
      browserHttp.Enqueue(MakeGet(std::move(url)), [&](Online::HttpResponse r1) {
        if (r1.statusCode != 302) {
          hopError = "Expected 302 from authorize_url, got " +
                     std::to_string(r1.statusCode);
          return;
        }
        const std::string workerCb = r1.Header("location");
        if (workerCb.empty()) {
          hopError = "Missing Location from authorize_url";
          return;
        }
        // Hop 2: /auth/oauth/callback -> 302 http://127.0.0.1:<port>/callback?code=...&state=...
        browserHttp.Enqueue(MakeGet(workerCb), [&](Online::HttpResponse r2) {
          if (r2.statusCode != 302) {
            hopError = "Expected 302 from /auth/oauth/callback, got " +
                       std::to_string(r2.statusCode);
            return;
          }
          finalCallbackUrl = r2.Header("location");
          if (finalCallbackUrl.find("access_token") != std::string::npos ||
              finalCallbackUrl.find("refresh_token") != std::string::npos) {
            hopError = "Tokens leaked in loopback callback URL";
            return;
          }
          // Hop 3: deliver exchange_code + state to LoopbackHttpServer
          browserHttp.Enqueue(MakeGet(finalCallbackUrl),
                              [](Online::HttpResponse) {});
        });
      });
      return true;
    });

    bool oauthDone = false;
    bool oauthOk = false;
    oauthClient.Auth().StartOAuth(
        Online::OAuthProvider::Google,
        [&](bool ok, std::optional<Online::AuthSession>,
            Online::OnlineNotice n) {
          oauthOk = ok;
          if (!ok) {
            std::cerr << "Live Worker PKCE OAuth failed: " << n.statusCode
                      << " " << n.errorCode << " " << n.message << "\n";
          }
          oauthDone = true;
        });

    const auto deadline = SteadyClock::now() + std::chrono::seconds(10);
    while (SteadyClock::now() < deadline && !oauthDone) {
      browserHttp.DrainCallbacks();
      oauthClient.DrainCallbacks();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    browserHttp.DrainCallbacks();
    oauthClient.DrainCallbacks();

    if (!hopError.empty()) {
      std::cerr << "Live Worker PKCE OAuth hop error: " << hopError << "\n";
      return false;
    }
    if (!oauthDone || !oauthOk || !oauthClient.IsAuthenticated() ||
        !oauthClient.CurrentUser() || oauthClient.CurrentUser()->isGuest) {
      std::cerr << "Live Worker PKCE OAuth authentication incomplete\n";
      return false;
    }

    bool cleanupDone = false;
    bool cleanupOk = false;
    oauthClient.Auth().DeleteAccount([&](bool ok, Online::OnlineNotice) {
      cleanupOk = ok;
      cleanupDone = true;
    });
    if (!WaitUntil(oauthClient, [&] { return cleanupDone; }) || !cleanupOk) {
      std::cerr << "Live Worker OAuth account cleanup failed\n";
      return false;
    }
  }

  return true;
}

} // namespace

int main() {
#ifndef _WIN32
  {
    const char *value = std::getenv("TETRIS_ONLINE_URL");
    const std::string original = value ? value : "";
    const bool hadOverride = value != nullptr;
    unsetenv("TETRIS_ONLINE_URL");
    const auto defaults = Online::LoadOnlineConfigFromEnv();
    setenv("TETRIS_ONLINE_URL", "", 1);
    const auto offline = Online::LoadOnlineConfigFromEnv();
    setenv("TETRIS_ONLINE_URL", "https://example.org/", 1);
    const auto custom = Online::LoadOnlineConfigFromEnv();
    if (hadOverride) {
      setenv("TETRIS_ONLINE_URL", original.c_str(), 1);
    } else {
      unsetenv("TETRIS_ONLINE_URL");
    }
    if (defaults.baseUrl != "https://tetris-online-backend-staging.redshiftedlabs.workers.dev" ||
        offline.IsConfigured() || custom.baseUrl != "https://example.org") {
      std::cerr << "Unexpected desktop online configuration\n";
      return 1;
    }
  }
#endif
  MockAuthTestServer server;
  if (!server.Start()) {
    std::cerr << "Failed to start in-process MockAuthTestServer\n";
    return 1;
  }

  const bool ok = TestHttpClient(server) && TestGuestPersistenceAndLink(server) &&
                  TestFullPkceOAuthAndDeviceFlow(server) &&
                  TestSingleFlightRefreshAndLifecycle(server) &&
                  TestOfflineResilience() && TestOptionalLiveWranglerSmoke();

  server.Stop();
  return ok ? 0 : 1;
}
