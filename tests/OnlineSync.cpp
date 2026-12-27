#include "BinarySave.h"
#include "HighScoreManager.h"
#include "OnlineClient.h"
#include "PlatformCrypto.h"
#include "Profile.h"
#include "Replay.h"
#include "RunStore.h"
#include "SaveMerge.h"
#include "Seasonal/SnowSimulation.h"
#include "Seasonal/SnowmanSystem.h"
#include "Seasonal/WinterSave.h"
#include "Seasonal/WinterWorld.h"
#include "SyncEngine.h"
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

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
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

  RawHttpResp JsonResp(int status, const nlohmann::json &j,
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
      const std::string_view pair =
        amp == std::string_view::npos ? query.substr(pos)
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

  std::string U64ToHex(uint64_t v) {
    static constexpr char kHex[] = "0123456789abcdef";
    if (v == 0) {
      return "0x0";
    }
    std::string digits;
    while (v > 0) {
      digits.push_back(kHex[v & 0x0Fu]);
      v >>= 4;
    }
    std::reverse(digits.begin(), digits.end());
    return "0x" + digits;
  }

  class MockSyncServer {
  public:
    MockSyncServer() {
#ifdef _WIN32
      WSADATA wsa {};
      wsaOk = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
    }

    ~MockSyncServer() {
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
      worker = std::jthread([this](std::stop_token st) {
        Run(st);
      });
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
    uint16_t Port() const {
      return port;
    }

    std::atomic<int> manifestHits{0};
    std::atomic<int> uploadHits{0};
    std::atomic<int> downloadHits{0};
    std::atomic<int> eventsPostHits{0};
    std::atomic<int> eventsGetHits{0};
    std::atomic<bool> forceQuotaShed{false};
    std::atomic<bool> injectNextUpload409{false};

    std::optional<std::vector<uint8_t>>
    GetStoredSlotBytes(const std::string &userId, const std::string &slotKey) {
      std::scoped_lock lock(stateMutex);
      auto uit = slotsByUser.find(userId);
      if (uit == slotsByUser.end()) {
        return std::nullopt;
      }
      auto sit = uit->second.find(slotKey);
      if (sit == uit->second.end()) {
        return std::nullopt;
      }
      return sit->second.bytes;
    }

    uint64_t GetStoredSlotRevision(const std::string &userId,
                                   const std::string &slotKey) {
      std::scoped_lock lock(stateMutex);
      auto uit = slotsByUser.find(userId);
      if (uit == slotsByUser.end()) {
        return 0;
      }
      auto sit = uit->second.find(slotKey);
      return sit == uit->second.end() ? 0 : sit->second.revision;
    }

    void SeedExternalUpload(const std::string &userId, const std::string &slotKey,
                            std::vector<uint8_t> bytes,
                            const std::string &deviceId = "dev_other") {
      std::scoped_lock lock(stateMutex);
      auto &slot = slotsByUser[userId][slotKey];
      slot.revision += 1;
      slot.sha256 = Platform::Sha256Hex(bytes);
      slot.bytes = std::move(bytes);
      slot.updatedAt = Online::CurrentUnixMs();
      slot.updatedDeviceId = deviceId;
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

    struct Session {
      std::string accessToken;
      std::string refreshToken;
      std::string userId;
      std::string deviceId;
    };
    struct StoredSlot {
      uint64_t revision = 0;
      std::string sha256;
      std::vector<uint8_t> bytes;
      int64_t updatedAt = 0;
      std::string updatedDeviceId;
    };
    struct StoredEvent {
      std::string eventId;
      std::string kind;
      nlohmann::json payload;
      int64_t createdAt = 0;
    };

    std::unordered_map<std::string, Session> sessionsByAccess;
    std::unordered_map<std::string, std::string> accessByRefresh;
    std::unordered_map<std::string, std::map<std::string, StoredSlot>>
    slotsByUser;
    std::unordered_map<std::string, std::vector<StoredEvent>> eventsByUser;

    std::string NextId(std::string_view p) {
      return std::string(p) + "_" + std::to_string(nextSeq++);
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

    nlohmann::json SlotDto(const std::string &key, const StoredSlot &s) {
      return {
        {"slot_key", key},
        {"revision", s.revision},
        {"sha256", s.sha256},
        {"size_bytes", s.bytes.size()},
        {"updated_at", s.updatedAt},
        {"updated_device_id", s.updatedDeviceId},
      };
    }

    nlohmann::json ComputeEventsSummary(const std::string &userId) {
      const auto &evs = eventsByUser[userId];
      int runs = 0, lines = 0, pieces = 0, quads = 0, spins = 0, perfects = 0,
          combo = 0, sprints = 0, wins = 0, doubles = 0, triples = 0,
          tSpinDoubles = 0, holds = 0, drops = 0, flips180 = 0,
          garbageCanceled = 0;
      int64_t timeMs = 0;
      uint64_t b0 = 0, b1 = 0;
      uint64_t recordsClearGen = 0;

      for (const auto &ev : evs) {
        const auto &p = ev.payload;
        if (ev.kind == "stats_delta") {
          runs += p.value("runs", 0);
          lines += p.value("lines", 0);
          pieces += p.value("pieces", 0);
          quads += p.value("quads", 0);
          spins += p.value("spins", 0);
          perfects += p.value("perfects", 0);
          combo = std::max(combo, p.value("combo", 0));
          sprints += p.value("sprints", 0);
          wins += p.value("wins", 0);
          doubles += p.value("doubles", 0);
          triples += p.value("triples", 0);
          tSpinDoubles += p.value("tSpinDoubles", 0);
          holds += p.value("holds", 0);
          drops += p.value("drops", 0);
          flips180 += p.value("flips180", 0);
          garbageCanceled += p.value("garbageCanceled", 0);
          timeMs += p.value("timeMs", int64_t{0});
          if (p.contains("unlockedBits") && p["unlockedBits"].is_array() &&
              p["unlockedBits"].size() == 2) {
            auto parseBit = [](const nlohmann::json & v) -> uint64_t {
              if (v.is_number_unsigned()) {
              return v.get<uint64_t>();
              }
              if (v.is_string()) {
              return std::stoull(v.get<std::string>(), nullptr, 0);
              }
              return 0;
            };
            b0 |= parseBit(p["unlockedBits"][0]);
            b1 |= parseBit(p["unlockedBits"][1]);
          }
        } else if (ev.kind == "records_clear") {
          recordsClearGen =
            std::max(recordsClearGen, p.value("generation", uint64_t{0}));
        }
      }

      return {
        {"event_count", evs.size()},
        {"runs", runs},
        {"lines", lines},
        {"pieces", pieces},
        {"quads", quads},
        {"spins", spins},
        {"perfects", perfects},
        {"combo", combo},
        {"sprints", sprints},
        {"wins", wins},
        {"doubles", doubles},
        {"triples", triples},
        {"tSpinDoubles", tSpinDoubles},
        {"holds", holds},
        {"drops", drops},
        {"flips180", flips180},
        {"garbageCanceled", garbageCanceled},
        {"timeMs", timeMs},
        {"unlockedBits", {U64ToHex(b0), U64ToHex(b1)}},
        {"records_clear_gen", recordsClearGen},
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
        sessionsByAccess[acc] = Session{acc, ref, uid, did};
        accessByRefresh[ref] = acc;
        return JsonResp(
        201, {
          {"access_token", acc},
          {"token_type", "Bearer"},
          {"expires_in", 900},
          {"refresh_token", ref},
          {
            "user",
            { {"id", uid},
              {"handle", "guest_" + uid},
              {"display_name", j.value("display_name", "Guest")},
              {"is_guest", true}
            }
          },
          {
            "device",
            { {"id", did},
              {"device_name", j.value("device_name", "TestClient")},
              {"platform", j.value("platform", "macos")},
              {"last_seen_at", Online::CurrentUnixMs()}
            }
          },
        });
      }

      const auto auth = Auth(req);
      if (!auth) {
        return JsonResp(401, {{"error", "unauthorized"}});
      }

      if (req.path == "/sync/manifest" && req.method == "GET") {
        ++manifestHits;
        nlohmann::json arr = nlohmann::json::array();
        uint64_t used = 0;
        for (const auto &[k, s] : slotsByUser[auth->userId]) {
          arr.push_back(SlotDto(k, s));
          used += s.bytes.size();
        }
        int64_t cursor = 0;
        for (const auto &ev : eventsByUser[auth->userId]) {
          cursor = std::max(cursor, ev.createdAt);
        }
        return JsonResp(200, {
          {"slots", std::move(arr)},
          {"used_bytes", used},
          {"max_bytes", 26214400},
          {"events_cursor", cursor},
          {"server_time_ms", Online::CurrentUnixMs()},
        });
      }

      if (req.path.starts_with("/sync/upload/") && req.method == "PUT") {
        ++uploadHits;
        const std::string slotKey = req.path.substr(13);
        if (req.body.size() < 24 || req.body.substr(0, 4) != "TSAV") {
          return JsonResp(400, {{"error", "invalid_tsav"}});
        }

        const auto imIt = req.headers.find("if-match");
        if (imIt == req.headers.end()) {
          return JsonResp(409, {{"error", "revision_conflict"},
            {"current", nullptr}
          });
        }
        uint64_t expectedRev = std::stoull(imIt->second);

        auto &userSlots = slotsByUser[auth->userId];
        auto curIt = userSlots.find(slotKey);
        const uint64_t curRev =
          (curIt == userSlots.end()) ? 0 : curIt->second.revision;

        if (injectNextUpload409.exchange(false)) {
          // Simulate another device winning a concurrent write race!
          auto &cur = userSlots[slotKey];
          if (cur.revision == 0) {
            cur.revision = 1;
            cur.bytes.assign(req.body.begin(), req.body.end());
            cur.sha256 = Platform::Sha256Hex(cur.bytes);
            cur.updatedAt = Online::CurrentUnixMs();
            cur.updatedDeviceId = "dev_racer";
          }
          return JsonResp(409, {{"error", "revision_conflict"},
            {"current", SlotDto(slotKey, cur)}
          });
        }

        if (expectedRev != curRev) {
          return JsonResp(409, {
            {"error", "revision_conflict"},
            {
              "current", curIt == userSlots.end()
                                           ? nlohmann::json(nullptr)
                                           : SlotDto(slotKey, curIt->second)
            }
          });
        }

        StoredSlot &slot = userSlots[slotKey];
        slot.revision = curRev + 1;
        slot.bytes.assign(req.body.begin(), req.body.end());
        slot.sha256 = Platform::Sha256Hex(slot.bytes);
        slot.updatedAt = Online::CurrentUnixMs();
        slot.updatedDeviceId = auth->deviceId;

        return JsonResp(200, SlotDto(slotKey, slot), {
          {
            "ETag", "\"" + std::to_string(slot.revision) + "-" +
            slot.sha256 + "\""
          },
          {"X-Sync-Revision", std::to_string(slot.revision)},
          {"X-Sync-Sha256", slot.sha256},
        });
      }

      if (req.path.starts_with("/sync/download/") && req.method == "GET") {
        ++downloadHits;
        const std::string slotKey = req.path.substr(15);
        const auto &userSlots = slotsByUser[auth->userId];
        const auto it = userSlots.find(slotKey);
        if (it == userSlots.end()) {
          return JsonResp(404, {{"error", "slot_not_found"}});
        }
        RawHttpResp r;
        r.status = 200;
        r.statusText = "OK";
        r.headers = {
          {"Content-Type", "application/octet-stream"},
          {
            "ETag", "\"" + std::to_string(it->second.revision) + "-" +
            it->second.sha256 + "\""
          },
          {"X-Sync-Revision", std::to_string(it->second.revision)},
          {"X-Sync-Sha256", it->second.sha256},
        };
        r.body.assign(reinterpret_cast<const char *>(it->second.bytes.data()),
                      it->second.bytes.size());
        return r;
      }

      if (req.path == "/sync/events" && req.method == "POST") {
        ++eventsPostHits;
        const auto j = nlohmann::json::parse(req.body, nullptr, false);
        if (!j.is_object() || !j.contains("events") || !j["events"].is_array()) {
          return JsonResp(400, {{"error", "invalid_request"}});
        }
        auto &userEvs = eventsByUser[auth->userId];
        std::vector<std::string> accepted;
        std::vector<std::string> dupes;
        const int64_t nowMs = Online::CurrentUnixMs();
        int64_t idx = 0;
        for (const auto &ej : j["events"]) {
          const std::string eid = ej.value("event_id", "");
          const std::string kind = ej.value("kind", "");
          const auto payload = ej.value("payload", nlohmann::json::object());
          bool exists = false;
          for (const auto &existing : userEvs) {
            if (existing.eventId == eid) {
              exists = true;
              break;
            }
          }
          if (exists) {
            dupes.push_back(eid);
          } else {
            userEvs.push_back(StoredEvent{eid, kind, payload, nowMs + idx++});
            accepted.push_back(eid);
          }
        }
        return JsonResp(200, {
          {"accepted_ids", accepted},
          {"duplicate_ids", dupes},
          {"summary", ComputeEventsSummary(auth->userId)},
        });
      }

      if (req.path == "/sync/events" && req.method == "GET") {
        ++eventsGetHits;
        const auto q = ParseQuery(req.query);
        int64_t since = 0;
        if (q.contains("since")) {
          since = std::stoll(q.at("since"));
        }
        size_t limit = 100;
        if (q.contains("limit")) {
          limit = static_cast<size_t>(std::stoul(q.at("limit")));
        }
        nlohmann::json arr = nlohmann::json::array();
        for (const auto &ev : eventsByUser[auth->userId]) {
          if (ev.createdAt >= since) {
            arr.push_back({
              {"event_id", ev.eventId},
              {"kind", ev.kind},
              {"payload", ev.payload},
              {"created_at", ev.createdAt},
            });
            if (arr.size() >= limit) {
              break;
            }
          }
        }
        return JsonResp(200, {
          {"events", std::move(arr)},
          {"summary", ComputeEventsSummary(auth->userId)},
          {"server_time_ms", Online::CurrentUnixMs()},
        });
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
        const size_t end = (next == std::string::npos || next > headerEnd)
                           ? headerEnd
                           : next;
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
          clientThreads.emplace_back([this, c]() {
            HandleClient(c);
          });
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
             (std::string("tetris_sync_test_") + tag + "_" +
              std::to_string(
                SteadyClock::now().time_since_epoch().count()));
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
    Check(pred(), "Timed out waiting for async sync operation");
  }

  Online::OnlineConfig MakeConfig(const std::string &baseUrl,
                                  const std::filesystem::path &saveDir) {
    Online::OnlineConfig cfg;
    cfg.baseUrl = baseUrl;
    cfg.allowInsecureLoopbackHttp = true;
    cfg.saveDir = saveDir;
    cfg.maxRetries = 1;
    return cfg;
  }

  void SignInGuestBlocking(Online::OnlineClient &client) {
    std::atomic<bool> done{false};
    bool okOut = false;
    client.Auth().SignInGuest(
            "SyncTester", "TestMac",
    [&](bool ok, std::optional<Online::AuthSession>, Online::OnlineNotice) {
      okOut = ok;
      done = true;
    });
    WaitUntil(client, [&] { return done.load(); });
    Check(okOut && client.IsAuthenticated(), "Guest sign-in succeeded");
  }

  void SyncNowBlocking(Online::OnlineClient &client, bool expectOk = true) {
    std::atomic<bool> done{false};
    bool okOut = false;
    client.RequestSyncNow([&](bool ok, Online::OnlineNotice) {
      okOut = ok;
      done = true;
    });
    WaitUntil(client, [&] { return done.load(); });
    if (expectOk) {
      Check(okOut, "Sync completed successfully");
    }
  }

  void CorruptFileBytes(const std::filesystem::path &file,
                        std::string_view garbage = "CORRUPT_TSAV") {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    Check(out.is_open(), "Open file to corrupt");
    out.write(garbage.data(), static_cast<std::streamsize>(garbage.size()));
  }

  void TestIncrementalSyncAndSha256Skip() {
    MockSyncServer server;
    Check(server.Start(), "Start mock sync server");
    TempDir dirA("incr_a");
    TempDir dirB("incr_b");

    // Seed local saves in dirA.
    Profile prof;
    prof.Load(dirA.path);
    prof.settings.playerName = "ACE";
    prof.settings.avatar = 6;
    prof.settings.avatarFrame = 4;
    prof.settings.master = 7;
    prof.stats.runs = 3;
    prof.stats.combo = 5;
    prof.stats.SetAchievement(12);
    prof.Save();

    HighScoreManager marathon(dirA.path / "records.tsav", false, 0, 0);
    marathon.AddScore(14500, "ACE", 45, 5, 62000);
    marathon.Save();

    Seasonal::WinterSaveData wData;
    wData.seasonYear = 2025;
    wData.unlockedAccessoriesMask =
      Seasonal::SnowmanSystem::kAccBasicMask |
      Seasonal::SnowmanSystem::kAccGoldCrownBit;
    Seasonal::SnowmanEntity sm;
    sm.id = 1;
    sm.name = "Frosty";
    sm.syncUuid = Seasonal::GenerateWinterUuid();
    sm.parts = {{0.0f, 24.0f, 26.0f, 0.0f}, {0.0f, 62.0f, 18.0f, 0.0f}};
    wData.snowmen.push_back(sm);
    Check(Seasonal::WinterSave::Save(dirA.path, wData), "Save winter.tsav");

    TetrisGame checkpoint(GameMode::Marathon, nullptr, 12345);
    checkpoint.Drop();
    RunStore runs(dirA.path);
    Check(runs.Save(checkpoint), "Save run-marathon.tsav");

    ReplayData rep;
    rep.mode = GameMode::Sprint;
    rep.seed = 999;
    rep.targetLines = 40;
    rep.finalScore = 31000;
    rep.finalLines = 40;
    rep.elapsedMs = 31000;
    rep.spans.push_back({120, 1, 1});
    Check(rep.Save(ReplayData::BestPath(dirA.path, GameMode::Sprint, 40)),
          "Save replay-best-sprint.tsav");

    Online::OnlineClient clientA(
      MakeConfig(server.BaseUrl(), dirA.path),
      std::make_unique<Platform::MemoryCredentialStore>());
    SignInGuestBlocking(clientA);
    SyncNowBlocking(clientA);

    Check(server.uploadHits.load() == 5, "Initial sync uploaded all 5 slots");
    Check(clientA.LastSyncUnixMs() > 0, "LastSyncUnixMs updated");

    // Second sync with zero changes must skip all uploads & downloads!
    const int prevUploads = server.uploadHits.load();
    const int prevDownloads = server.downloadHits.load();
    SyncNowBlocking(clientA);
    Check(server.uploadHits.load() == prevUploads,
          "Unchanged SHA-256 skips upload");
    Check(server.downloadHits.load() == prevDownloads,
          "Unchanged revision skips download");

    // Share session to Client B (new device) -> downloads all 5 slots cleanly!
    auto session = clientA.CurrentSession();
    Check(session.has_value(), "Session exists");
    auto credB = std::make_unique<Platform::MemoryCredentialStore>();
    credB->SaveSecret(
      Online::AuthService::kSessionCredentialKey,
      clientA.Credentials()
      .LoadSecret(Online::AuthService::kSessionCredentialKey)
      .value());

    Online::OnlineClient clientB(MakeConfig(server.BaseUrl(), dirB.path),
                                 std::move(credB));
    SyncNowBlocking(clientB);

    Profile profB;
    profB.Load(dirB.path);
    Check(profB.settings.playerName == "ACE" && profB.settings.master == 7 &&
          profB.settings.avatar == 6 && profB.settings.avatarFrame == 4 &&
          profB.stats.HasAchievement(12),
          "Client B received profile.tsav");

    HighScoreManager marathonB(dirB.path / "records.tsav", false, 0, 0);
    marathonB.Load();
    Check(marathonB.GetScores().size() == 1 &&
          marathonB.GetScores()[0].score == 14500,
          "Client B received records.tsav");

    Seasonal::WinterSaveData wDataB;
    Check(Seasonal::WinterSave::Load(dirB.path, wDataB) &&
          wDataB.snowmen.size() == 1 && wDataB.snowmen[0].name == "Frosty",
          "Client B received winter.tsav");

    RunStore runsB(dirB.path);
    auto loadedCpB = runsB.Load(GameMode::Marathon);
    Check(loadedCpB && loadedCpB->Seed() == 12345,
          "Client B received run-marathon.tsav");

    auto loadedRepB =
      ReplayData::Load(ReplayData::BestPath(dirB.path, GameMode::Sprint, 40));
    Check(loadedRepB && loadedRepB->elapsedMs == 31000,
          "Client B received replay-best-sprint.tsav");

    // Verify on-disk sha256 matches cloud manifest & stored server bytes for every slot,
    // and a second sync on Client B performs 0 uploads and 0 downloads!
    auto readDiskFile = [](const std::filesystem::path &p) {
      std::ifstream in(p, std::ios::binary);
      Check(in.is_open(), "Open synced file on disk");
      return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), {});
    };
    const std::array<std::pair<std::string, std::filesystem::path>, 5> slotsB{{
        {"profile", dirB.path / "profile.tsav"},
        {"records", dirB.path / "records.tsav"},
        {"winter", dirB.path / "winter.tsav"},
        {"run-marathon", dirB.path / "run-marathon.tsav"},
        {"replay-best-sprint",
         ReplayData::BestPath(dirB.path, GameMode::Sprint, 40)},
    }};
    for (const auto &[slotKey, filePath] : slotsB) {
      const auto diskBytes = readDiskFile(filePath);
      const std::string diskSha = Platform::Sha256Hex(diskBytes);
      const auto serverBytes = server.GetStoredSlotBytes(session->user.id, slotKey);
      Check(serverBytes.has_value(), "Server holds synced slot");
      const std::string serverSha = Platform::Sha256Hex(*serverBytes);
      const auto it = clientB.Sync().State().slots.find(slotKey);
      Check(it != clientB.Sync().State().slots.end(),
            "Client B state tracks synced slot manifest");
      Check(diskSha == serverSha && diskSha == it->second.sha256,
            "On-disk sha256 matches cloud manifest after pull");
    }

    const int uploadsBeforeSecondB = server.uploadHits.load();
    const int downloadsBeforeSecondB = server.downloadHits.load();
    SyncNowBlocking(clientB);
    Check(server.uploadHits.load() == uploadsBeforeSecondB,
          "Second sync on Client B triggers 0 uploads");
    Check(server.downloadHits.load() == downloadsBeforeSecondB,
          "Second sync on Client B triggers 0 downloads");

    // Also verify WinterWorld::ApplyMergedWinter(..., false) does not rewrite winter.tsav.
    const std::string winterShaBefore =
        Platform::Sha256Hex(readDiskFile(dirB.path / "winter.tsav"));
    Seasonal::WinterWorld worldB;
    worldB.OnResize({1280.0f, 800.0f});
    worldB.EnsureLoaded(dirB.path, {2025, 12, 26}, SnowIntensity::High);
    Seasonal::WinterSaveData wLoadedB{};
    Seasonal::WinterSyncState wSyncB{};
    Check(Seasonal::WinterSave::LoadWithSync(dirB.path, wLoadedB, wSyncB),
          "Load winter with sync");
    worldB.ApplyMergedWinter(std::move(wLoadedB), std::move(wSyncB), false);
    const std::string winterShaAfter =
        Platform::Sha256Hex(readDiskFile(dirB.path / "winter.tsav"));
    Check(winterShaBefore == winterShaAfter,
          "ApplyMergedWinter(..., false) preserves exact winter.tsav sha256");
  }

  void TestProfileMergeStatsComboAchievementsAndAtomicBindings() {
    MockSyncServer server;
    Check(server.Start(), "Start mock server");
    TempDir dirA("prof_a");
    TempDir dirB("prof_b");

    // Client A creates guest account & uploads baseline profile.
    Profile pA;
    pA.Load(dirA.path);
    pA.settings.master = 8;
    pA.settings.music = 6;
    pA.stats.SetAchievement(3);
    pA.stats.runs = 1;
    pA.stats.lines = 20;
    pA.stats.combo = 4;
    pA.Save();

    Online::OnlineClient clientA(
      MakeConfig(server.BaseUrl(), dirA.path),
      std::make_unique<Platform::MemoryCredentialStore>());
    SignInGuestBlocking(clientA);
    Statistics deltaA{};
    deltaA.runs = 1;
    deltaA.lines = 20;
    deltaA.combo = 4;
    deltaA.unlockedBits[0] = (uint64_t{1} << 3);
    clientA.Sync().NotifySettingsSaved(pA.settings, false);
    clientA.QueueStatsEvent(deltaA, false);
    SyncNowBlocking(clientA);

    // Client B shares same user session, starts from empty/older state, makes conflicting offline changes.
    auto credB = std::make_unique<Platform::MemoryCredentialStore>();
    credB->SaveSecret(
      Online::AuthService::kSessionCredentialKey,
      clientA.Credentials()
      .LoadSecret(Online::AuthService::kSessionCredentialKey)
      .value());

    Profile pB;
    pB.Load(dirB.path);
    pB.settings.music = 3; // Changed on B
    pB.settings.Bind(0, static_cast<size_t>(Action::Left), SDL_SCANCODE_H,
                     false);
    pB.stats.SetAchievement(75); // > 64 -> unlockedBits[1]
    pB.stats.runs = 1;
    pB.stats.lines = 30;
    pB.stats.combo = 7;
    pB.Save();

    Online::OnlineClient clientB(MakeConfig(server.BaseUrl(), dirB.path),
                                 std::move(credB));
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    clientB.Sync().NotifySettingsSaved(pB.settings, false);
    Statistics deltaB{};
    deltaB.runs = 1;
    deltaB.lines = 30;
    deltaB.combo = 7;
    deltaB.SetAchievement(75);
    clientB.QueueStatsEvent(deltaB, false);

    // Force 409 on upload path too to verify automatic 409 -> download -> merge -> retry!
    server.injectNextUpload409 = true;
    SyncNowBlocking(clientB);

    Profile mergedB;
    mergedB.Load(dirB.path);
    Check(mergedB.stats.HasAchievement(3) && mergedB.stats.HasAchievement(75),
          "Achievements unlockedBits unioned across devices");
    Check(mergedB.stats.runs == 2 && mergedB.stats.lines == 50,
          "Cumulative stats summed across deduplicated events");
    Check(mergedB.stats.combo == 7,
          "High-water combo aggregated with MAX (7, not 4+7=11)");
    Check(mergedB.settings.music == 3 && mergedB.settings.master == 8,
          "Field-level LWW settings merged cleanly");
    Check(Online::SaveMerge::ValidatePlayerBindings(mergedB.settings.players) &&
          mergedB.settings.players[0].keys[static_cast<size_t>(Action::Left)] ==
          SDL_SCANCODE_H,
          "Player bindings merged atomically as a valid unit");

    // Sync Client A to pull merged profile & verify idempotency.
    SyncNowBlocking(clientA);
    Profile mergedA;
    mergedA.Load(dirA.path);
    Check(mergedA.stats.runs == 2 && mergedA.stats.combo == 7 &&
          mergedA.stats.HasAchievement(75) && mergedA.settings.music == 3,
          "Client A converged to identical merged profile");
  }

  void TestRecordsMergeAndClearGen() {
    TempDir dirA("rec_a");
    TempDir dirB("rec_b");

    HighScoreManager mA(dirA.path / "records.tsav", false, 0, 0);
    mA.AddScore(10000, "ALPHA", 30, 4, 40000);
    mA.AddScore(5000, "ALPHA", 15, 2, 20000);
    mA.Save();
    HighScoreManager sA(dirA.path / "records.tsav", true, 1, 40);
    sA.AddScore(45000, "ALPHA", 40, 4, 45000);
    sA.AddScore(32000, "ALPHA", 40, 5, 32000);
    sA.Save();

    HighScoreManager mB(dirB.path / "records.tsav", false, 0, 0);
    mB.AddScore(10000, "ALPHA", 30, 4, 40000); // exact duplicate
    for (int i = 1; i <= 10; ++i) {
      mB.AddScore(6000 + i * 1000, "BETA", 20 + i, 3, 30000);
    }
    mB.Save();
    HighScoreManager sB(dirB.path / "records.tsav", true, 1, 40);
    sB.AddScore(28500, "BETA", 40, 6, 28500);
    sB.Save();

    auto readRaw = [](const std::filesystem::path & p) {
      std::ifstream in(p, std::ios::binary);
      return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), {});
    };
    const auto bytesA = readRaw(dirA.path / "records.tsav");
    const auto bytesB = readRaw(dirB.path / "records.tsav");

    auto merged = Online::SaveMerge::MergeRecords(bytesA, 0, 100, bytesB, 0, 200);
    Check(merged.has_value(), "MergeRecords succeeded");
    const auto &marList = merged->buckets.at({0, 0});
    Check(marList.size() == 10 && marList.front().score == 16000,
          "Marathon sorted descending and clamped to top 10");
    const auto &sprList = merged->buckets.at({1, 40});
    Check(sprList.size() == 3 && sprList[0].score == 28500 &&
          sprList[1].score == 32000 && sprList[2].score == 45000,
          "Sprint sorted ascending");

    // Higher recordsClearGen supersedes pre-clear entries.
    HighScoreManager::ClearAllBuckets(dirA.path / "records.tsav");
    HighScoreManager mCleared(dirA.path / "records.tsav", false, 0, 0);
    mCleared.AddScore(2500, "FRESH", 8, 1, 10000);
    mCleared.Save();
    const auto clearedBytes = readRaw(dirA.path / "records.tsav");

    auto afterClear = Online::SaveMerge::MergeRecords(clearedBytes, 1, 500,
      bytesB, 0, 400);
    Check(afterClear.has_value() && afterClear->clearGen == 1,
          "Higher clearGen wins");
    Check(afterClear->buckets.size() == 1 &&
          afterClear->buckets.at({0, 0}).size() == 1 &&
          afterClear->buckets.at({0, 0})[0].score == 2500,
          "Older clearGen entries superseded cleanly");
  }

  void TestWinterSnowmenAndTombstonesAcrossYears() {
    MockSyncServer server;
    Check(server.Start(), "Start mock server");
    TempDir dirA("win_a");
    TempDir dirB("win_b");

    // Client A creates 2 snowmen in 2025 winter season and syncs.
    Seasonal::WinterWorld worldA;
    worldA.OnResize({1280.0f, 800.0f});
    worldA.EnsureLoaded(dirA.path, {2025, 12, 25}, SnowIntensity::High);
    const uint32_t frostyId = worldA.Snowmen().CreateSnowmanFromPair(
    {300.0f, 20.0f}, 28.0f, {300.0f, 64.0f}, 20.0f, {1280.0f, 800.0f},
    worldA.Snow(), true);
    const uint32_t pipId = worldA.Snowmen().CreateSnowmanFromPair(
    {800.0f, 20.0f}, 26.0f, {800.0f, 60.0f}, 18.0f, {1280.0f, 800.0f},
    worldA.Snow(), true);
    Check(frostyId != 0 && pipId != 0 && worldA.Snowmen().SnowmanCount() == 2,
          "Created 2 snowmen on Client A");
    worldA.SaveData().easterEggMask |= 0x04u;
    worldA.SaveData().unlockedAccessoriesMask |=
            Seasonal::SnowmanSystem::kAccGoldCrownBit;
    worldA.FlushSave();

    Online::OnlineClient clientA(
      MakeConfig(server.BaseUrl(), dirA.path),
      std::make_unique<Platform::MemoryCredentialStore>());
    SignInGuestBlocking(clientA);
    SyncNowBlocking(clientA);

    // Client B syncs to receive both snowmen & their UUIDs.
    auto credB = std::make_unique<Platform::MemoryCredentialStore>();
    credB->SaveSecret(
      Online::AuthService::kSessionCredentialKey,
      clientA.Credentials()
      .LoadSecret(Online::AuthService::kSessionCredentialKey)
      .value());
    Online::OnlineClient clientB(MakeConfig(server.BaseUrl(), dirB.path),
                                 std::move(credB));
    SyncNowBlocking(clientB);

    Seasonal::WinterWorld worldB;
    worldB.OnResize({1280.0f, 800.0f});
    worldB.EnsureLoaded(dirB.path, {2025, 12, 26}, SnowIntensity::High);
    Check(worldB.Snowmen().SnowmanCount() == 2,
          "Client B loaded both synced snowmen");

    // Transition Client A to 2026 season (archives 2025 snowmen), then:
    // 1) Delete Frosty!
    // 2) Remove 1st accessory from Pip, and add Glasses to Pip!
    Seasonal::WinterSave::SyncSeasonArchive(worldA.SaveData(), worldA.SyncState(),
                                            2026);
    const size_t pipAccBefore = worldA.Snowmen().Snowmen()[1].accessories.size();
    Check(pipAccBefore >= 2, "Pip has accessories");
    const auto removedAccSprite =
      worldA.Snowmen().Snowmen()[1].accessories[0].sprite;
    Check(worldA.Snowmen().RemoveAccessory(pipId, 0),
          "Removed first accessory on Pip");
    Seasonal::AccessoryAttachment customCrown{
      WinterSprite::AccGoldCrown, 0.0f, 92.0f, 1.1f, 0.0f, false};
    Check(worldA.Snowmen().AddAccessory(pipId, customCrown),
          "Added GoldCrown accessory to Pip");
    Check(worldA.Snowmen().RemoveSnowman(frostyId), "Deleted Frosty on Client A");
    worldA.FlushSave();
    clientA.Sync().NotifyWinterChanged(true);
    WaitUntil(clientA, [&] { return !clientA.Sync().Status().syncing; });

    // Meanwhile, Client B transitions 2025 -> 2026 -> 2027 offline (Frosty still in B's archive!)
    // AND builds a new snowman Mochi on Client B!
    Seasonal::WinterSave::SyncSeasonArchive(worldB.SaveData(), worldB.SyncState(),
                                            2026);
    Seasonal::WinterSave::SyncSeasonArchive(worldB.SaveData(), worldB.SyncState(),
                                            2027);
    const uint32_t mochiId = worldB.Snowmen().CreateSnowmanFromPair(
    {540.0f, 20.0f}, 24.0f, {540.0f, 58.0f}, 17.0f, {1280.0f, 800.0f},
    worldB.Snow(), true);
    Check(mochiId != 0, "Created Mochi on Client B");
    worldB.SaveData().easterEggMask |= 0x08u;
    worldB.FlushSave();

    // Client B syncs -> Frosty MUST stay deleted across annual cycles; Pip's removed accessory
    // stays removed while GoldCrown is present; Mochi survives!
    SyncNowBlocking(clientB);

    Seasonal::WinterSaveData mergedB{};
    Seasonal::WinterSyncState mergedSyncB{};
    Check(Seasonal::WinterSave::LoadWithSync(dirB.path, mergedB, mergedSyncB),
          "Loaded merged winter.tsav + winter-sync.tsav on B");
    Check(mergedB.snowmen.size() == 2,
          "Merged active snowmen = {Pip, Mochi} (Frosty deleted!)");
    for (const auto &arch : mergedB.archivedSnowmen) {
      Check(std::abs(arch.anchorXNorm - (300.0f / 1280.0f)) >= 0.01f,
            "Tombstoned Frosty pruned from archivedSnowmen too");
    }
    bool foundPip = false;
    bool foundMochi = false;
    bool foundFrosty = false;
    for (const auto &sm : mergedB.snowmen) {
      if (sm.name == "Frosty" && sm.parts.size() == 2 &&
          std::abs(sm.anchorXNorm - (300.0f / 1280.0f)) < 0.01f) {
        foundFrosty = true;
      }
      if (std::abs(sm.anchorXNorm - (800.0f / 1280.0f)) < 0.01f) {
        foundPip = true;
        bool hasRemovedCarrot = false;
        bool hasGoldCrown = false;
        for (const auto &a : sm.accessories) {
          if (a.sprite == removedAccSprite) {
            hasRemovedCarrot = true;
          }
          if (a.sprite == WinterSprite::AccGoldCrown) {
            hasGoldCrown = true;
          }
        }
        Check(!hasRemovedCarrot,
              "Accessory tombstone prevented resurrection of removed accessory");
        Check(hasGoldCrown, "Added GoldCrown accessory synced cleanly");
      }
      if (std::abs(sm.anchorXNorm - (540.0f / 1280.0f)) < 0.01f) {
        foundMochi = true;
      }
    }
    Check(!foundFrosty && foundPip && foundMochi,
          "Tombstone deleted Frosty while preserving Pip and Mochi");
    for (const auto &arch : mergedB.archivedSnowmen) {
      Check(std::abs(arch.anchorXNorm - (300.0f / 1280.0f)) >= 0.01f,
            "Frosty absent from archivedSnowmen after tombstone propagation");
    }
    Check((mergedB.easterEggMask & 0x0Cu) == 0x0Cu &&
          (mergedB.unlockedAccessoriesMask &
           Seasonal::SnowmanSystem::kAccGoldCrownBit) != 0,
          "Masks unioned cleanly");
  }

  void TestCheckpointConflictAndResolutions() {
    MockSyncServer server;
    Check(server.Start(), "Start mock server");
    TempDir dirA("cp_a");

    Online::OnlineClient clientA(
      MakeConfig(server.BaseUrl(), dirA.path),
      std::make_unique<Platform::MemoryCredentialStore>());
    SignInGuestBlocking(clientA);
    const std::string userId = clientA.CurrentUser()->id;

    // Build local Marathon checkpoint (seed 111, score > 0).
    TetrisGame localGame(GameMode::Marathon, nullptr, 111);
    localGame.Drop();
    localGame.Update(0.4f);
    RunStore runs(dirA.path);
    Check(runs.Save(localGame), "Save local run-marathon.tsav");

    // Seed a different remote Marathon checkpoint directly on server (rev 1).
    TempDir remoteTmp("cp_remote");
    TetrisGame remoteGame(GameMode::Marathon, nullptr, 222);
    remoteGame.MoveLeft();
    remoteGame.Drop();
    remoteGame.Drop();
    remoteGame.Update(0.4f);
    RunStore remoteRuns(remoteTmp.path);
    Check(remoteRuns.Save(remoteGame), "Save remote run-marathon.tsav");
    std::vector<uint8_t> remoteBytes;
    {
      std::ifstream in(remoteTmp.path / "run-marathon.tsav", std::ios::binary);
      remoteBytes.assign((std::istreambuf_iterator<char>(in)), {});
    }
    server.SeedExternalUpload(userId, "run-marathon", remoteBytes);

    // Sync must detect explicit conflict and NEVER auto-overwrite local!
    SyncNowBlocking(clientA);
    const auto conflicts = clientA.PendingConflicts();
    Check(conflicts.size() == 1 && conflicts[0].slotKey == "run-marathon",
          "Detected explicit run-marathon conflict");
    auto stillLocal = runs.Load(GameMode::Marathon);
    Check(stillLocal && stillLocal->Seed() == 111,
          "Local checkpoint was NOT auto-overwritten on conflict");

    // 1) Test KeepBoth: saves cloud copy as run-marathon-cloud.tsav, keeps local intact!
    {
      std::atomic<bool> resolved{false};
      bool ok = false;
      clientA.ResolveConflict("run-marathon", Online::ConflictResolution::KeepBoth,
      [&](bool res, Online::OnlineNotice) {
        ok = res;
        resolved = true;
      });
      WaitUntil(clientA, [&] { return resolved.load(); });
      Check(ok && clientA.PendingConflicts().empty(), "KeepBoth resolved");
      auto activeLocal = runs.Load(GameMode::Marathon);
      auto cloudInspect =
        RunStore::LoadFromFile(dirA.path / "run-marathon-cloud.tsav");
      Check(activeLocal && activeLocal->Seed() == 111 && cloudInspect &&
            cloudInspect->Seed() == 222,
            "KeepBoth preserved both local and cloud inspection checkpoints");
    }

    // 2) Re-trigger conflict (server advances to rev 2 with seed 333) and test UseCloud!
    TetrisGame cloudGame3(GameMode::Marathon, nullptr, 333);
    cloudGame3.Drop();
    Check(remoteRuns.Save(cloudGame3), "Save seed 333");
    {
      std::ifstream in(remoteTmp.path / "run-marathon.tsav", std::ios::binary);
      remoteBytes.assign((std::istreambuf_iterator<char>(in)), {});
    }
    server.SeedExternalUpload(userId, "run-marathon", remoteBytes);
    SyncNowBlocking(clientA);
    Check(clientA.PendingConflicts().size() == 1,
          "Conflict triggered for rev 2");
    {
      std::atomic<bool> resolved{false};
      bool ok = false;
      clientA.ResolveConflict("run-marathon", Online::ConflictResolution::UseCloud,
      [&](bool res, Online::OnlineNotice) {
        ok = res;
        resolved = true;
      });
      WaitUntil(clientA, [&] { return resolved.load(); });
      Check(ok && clientA.PendingConflicts().empty(), "UseCloud resolved");
      auto activeAfter = runs.Load(GameMode::Marathon);
      Check(activeAfter && activeAfter->Seed() == 333,
            "UseCloud replaced local checkpoint with cloud seed 333");
    }

    // 3) Diverge again (local seed 444, cloud rev 3 seed 555) and test KeepLocal!
    TetrisGame localGame4(GameMode::Marathon, nullptr, 444);
    localGame4.Drop();
    Check(runs.Save(localGame4), "Save local seed 444");
    TetrisGame cloudGame5(GameMode::Marathon, nullptr, 555);
    cloudGame5.Drop();
    Check(remoteRuns.Save(cloudGame5), "Save remote seed 555");
    {
      std::ifstream in(remoteTmp.path / "run-marathon.tsav", std::ios::binary);
      remoteBytes.assign((std::istreambuf_iterator<char>(in)), {});
    }
    server.SeedExternalUpload(userId, "run-marathon", remoteBytes);
    SyncNowBlocking(clientA);
    Check(clientA.PendingConflicts().size() == 1,
          "Conflict triggered for rev 3");
    {
      std::atomic<bool> resolved{false};
      bool ok = false;
      clientA.ResolveConflict("run-marathon",
                              Online::ConflictResolution::KeepLocal,
      [&](bool res, Online::OnlineNotice) {
        ok = res;
        resolved = true;
      });
      WaitUntil(clientA, [&] { return resolved.load(); });
      Check(ok && clientA.PendingConflicts().empty(), "KeepLocal resolved");
      const auto serverBytes =
        server.GetStoredSlotBytes(userId, "run-marathon");
      Check(serverBytes.has_value(), "Server has pushed checkpoint");
      Online::SyncCheckpointSummary sum;
      Check(Online::SaveMerge::ParseCheckpointSummary(*serverBytes, sum),
            "Valid pushed checkpoint");
      Check(runs.Load(GameMode::Marathon)->Seed() == 444 &&
            server.GetStoredSlotRevision(userId, "run-marathon") == 4,
            "KeepLocal pushed local checkpoint to rev 4");
    }
  }

  void TestCorruptedLocalBakAndCloudRecovery() {
    MockSyncServer server;
    Check(server.Start(), "Start mock server");
    TempDir dir("corrupt");

    // Save profile twice so profile.tsav.bak exists, and records twice.
    Profile p;
    p.Load(dir.path);
    p.settings.playerName = "SAFE";
    p.settings.master = 9;
    p.Save();
    p.Save();

    HighScoreManager m(dir.path / "records.tsav", false, 0, 0);
    m.AddScore(42000, "SAFE", 80, 9, 95000);
    m.Save();

    Online::OnlineClient client(
      MakeConfig(server.BaseUrl(), dir.path),
      std::make_unique<Platform::MemoryCredentialStore>());
    SignInGuestBlocking(client);
    SyncNowBlocking(client);

    // 1) Corrupt primary profile.tsav while .bak is intact -> recovers from .bak!
    CorruptFileBytes(dir.path / "profile.tsav");
    // 2) Corrupt BOTH records.tsav and records.tsav.bak -> recovers from cloud!
    CorruptFileBytes(dir.path / "records.tsav");
    CorruptFileBytes(BinarySave::BackupPath(dir.path / "records.tsav"));

    SyncNowBlocking(client);

    Profile recoveredProf;
    recoveredProf.Load(dir.path);
    Check(recoveredProf.settings.playerName == "SAFE" &&
          recoveredProf.settings.master == 9,
          "Corrupted primary profile.tsav recovered from .bak");

    HighScoreManager recoveredRecs(dir.path / "records.tsav", false, 0, 0);
    recoveredRecs.Load();
    Check(recoveredRecs.GetScores().size() == 1 &&
          recoveredRecs.GetScores()[0].score == 42000,
          "Doubly-corrupted records.tsav recovered from cloud");
  }

  void TestOfflineAndQuotaShedResilience() {
    MockSyncServer server;
    Check(server.Start(), "Start mock server");
    TempDir dir("offline");

    Online::OnlineClient client(
      MakeConfig(server.BaseUrl(), dir.path),
      std::make_unique<Platform::MemoryCredentialStore>());
    SignInGuestBlocking(client);

    // Simulate 503 quota_shed.
    server.forceQuotaShed = true;
    Profile p;
    p.Load(dir.path);
    p.settings.master = 4;
    p.Save();
    Statistics delta{};
    delta.runs = 1;
    delta.lines = 12;
    delta.combo = 3;
    client.QueueStatsEvent(delta, false);

    SyncNowBlocking(client, false);
    Check(client.Status() == Online::OnlineStatus::QuotaShed &&
          client.QuotaRetryAfterSec() == 30,
          "503 quota_shed surfaces gracefully");
    Check(!client.Sync().State().outboxEvents.empty() &&
          !client.Sync().State().dirtySlots.empty(),
          "Unsent outbox & dirty slots preserved in sync-state.tsav");

    // Shut down server completely -> network unreachable must not crash or lose queue.
    const uint16_t port = server.Port();
    server.Stop();
    SyncNowBlocking(client, false);
    Check(!client.Sync().State().outboxEvents.empty(),
          "Offline outage keeps outbox persisted");

    // Bring server back on the same port and re-authenticate on server2
    // while keeping persisted outbox & dirtySlots in sync-state.tsav!
    MockSyncServer server2;
    Check(server2.Start(port), "Restart server on same port");
    SignInGuestBlocking(client);
    SyncNowBlocking(client);
    Check(client.Sync().State().outboxEvents.empty() &&
          client.Sync().State().dirtySlots.empty(),
          "Persisted outbox & dirty slots flushed once backend recovered");
  }

  void TestBestReplayMergeRules() {
    TempDir dir("rep");
    ReplayData sprintFast;
    sprintFast.mode = GameMode::Sprint;
    sprintFast.targetLines = 40;
    sprintFast.elapsedMs = 29500;
    sprintFast.finalScore = 29500;
    sprintFast.spans = {{60, 1, 1}};
    Check(sprintFast.Save(dir.path / "fast.tsav"), "Save fast sprint");

    ReplayData sprintSlow = sprintFast;
    sprintSlow.elapsedMs = 41200;
    sprintSlow.finalScore = 41200;
    Check(sprintSlow.Save(dir.path / "slow.tsav"), "Save slow sprint");

    auto readRaw = [](const std::filesystem::path & p) {
      std::ifstream in(p, std::ios::binary);
      return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), {});
    };
    const auto fastBytes = readRaw(dir.path / "fast.tsav");
    const auto slowBytes = readRaw(dir.path / "slow.tsav");

    auto sprintWin = Online::SaveMerge::MergeBestReplay(slowBytes, fastBytes, true);
    Check(sprintWin.has_value() && *sprintWin == fastBytes,
          "Sprint replay merge keeps minimum elapsedMs");

    ReplayData marLow;
    marLow.mode = GameMode::Marathon;
    marLow.finalScore = 15000;
    marLow.spans = {{60, 1, 1}};
    Check(marLow.Save(dir.path / "mlow.tsav"), "Save low marathon");
    ReplayData marHigh = marLow;
    marHigh.finalScore = 88000;
    Check(marHigh.Save(dir.path / "mhigh.tsav"), "Save high marathon");

    const auto lowBytes = readRaw(dir.path / "mlow.tsav");
    const auto highBytes = readRaw(dir.path / "mhigh.tsav");
    auto marWin = Online::SaveMerge::MergeBestReplay(lowBytes, highBytes, false);
    Check(marWin.has_value() && *marWin == highBytes,
          "Marathon replay merge keeps maximum finalScore");
  }

  void TestMergeProfileUntouchedFieldsDoNotClobber() {
  Profile localProfile;
  localProfile.settings.master = 3;
  localProfile.settings.Bind(0, static_cast<size_t>(Action::Left),
                             SDL_SCANCODE_J, false);

  Online::LocalSyncState localState;
  localState.deviceId = "dev_A";
  localState.settingsFieldTimestamps["master"] = 100;
  localState.playerBindingsTimestamp = 100;

  Profile remoteProfile;
  remoteProfile.settings.master = 10; // Untouched default on Device B
  remoteProfile.settings.music = 2;   // Edited on Device B at t = 200
  const auto remoteBytes =
      Online::SaveMerge::SerializeProfileBytes(remoteProfile, 200);

  // Device B emitted settings_lww only for music=200 (no master, no bindings_ts).
  Online::SyncEventRecord remoteEv{
      "slww_b_1",
      "settings_lww",
      nlohmann::json({{"ts", {{"music", 200}}},
                      {"bindings_ts", 0},
                      {"device_id", "dev_B"}})
          .dump(),
      200};

  auto merged = Online::SaveMerge::MergeProfile(
      localProfile, localState, remoteBytes, {remoteEv}, nullptr);
  Check(merged.has_value(), "MergeProfile succeeded");
  Check(merged->profile.settings.master == 3,
        "Untouched remote field must NOT clobber local master=3 via remoteSavedUnixMs");
  Check(merged->profile.settings.music == 2,
        "Explicitly edited remote music=2 at t=200 wins");
  Check(merged->profile.settings.players[0]
                .keys[static_cast<size_t>(Action::Left)] == SDL_SCANCODE_J,
        "Untouched remote bindings must NOT clobber local players via remoteSavedUnixMs");
}

void TestMergeWinterTombstonePreventsLegacyResurrection() {
  Seasonal::WinterSaveData remoteData;
  remoteData.seasonYear = 2026;
  Seasonal::SnowmanEntity stale;
  stale.id = 1;
  stale.name = "StaleFrosty";
  stale.anchorXNorm = 0.35f;
  stale.parts = {{0.0f, 24.0f, 26.0f, 0.0f}, {0.0f, 62.0f, 18.0f, 0.0f}};
  const Seasonal::WinterUuid uuid = Seasonal::GenerateWinterUuid();
  stale.syncUuid = uuid;
  remoteData.snowmen.push_back(stale);

  const auto remoteBytes = Online::SaveMerge::SerializeWinterBytes(remoteData);

  // Case A: remoteEvents has winter_entity (rev 1) + winter_tombstone (rev 2)
  Seasonal::WinterSyncState syncA;
  Seasonal::WinterSyncRecord rec1;
  rec1.localId = 1;
  rec1.uuid = uuid;
  rec1.revision = 1;
  rec1.updatedUnixMs = 100;
  rec1.geometryHash = Seasonal::WinterSave::HashSnowmanGeometry(stale);
  syncA.records.push_back(rec1);
  auto entityEvents = Online::SaveMerge::BuildWinterEvents(remoteData, syncA, 100);

  Seasonal::WinterSyncRecord rec2 = rec1;
  rec2.deletedTombstone = true;
  rec2.revision = 2;
  rec2.updatedUnixMs = 200;
  Seasonal::WinterSyncState syncB;
  syncB.records.push_back(rec2);
  auto tombEvents =
      Online::SaveMerge::BuildWinterEvents(Seasonal::WinterSaveData{}, syncB, 200);

  std::vector<Online::SyncEventRecord> combined = std::move(entityEvents);
  combined.insert(combined.end(), tombEvents.begin(), tombEvents.end());

  auto merged = Online::SaveMerge::MergeWinter(
      Seasonal::WinterSaveData{}, Seasonal::WinterSyncState{}, remoteBytes,
      combined, nullptr, 300);
  Check(merged.has_value() && merged->data.snowmen.empty(),
        "MergeWinter must NOT resurrect tombstoned entity under DeterministicLegacyUuid");

  // Case B: remoteEvents has ONLY winter_tombstone (winter_entity compacted/absent)
  auto mergedTombOnly = Online::SaveMerge::MergeWinter(
      Seasonal::WinterSaveData{}, Seasonal::WinterSyncState{}, remoteBytes,
      tombEvents, nullptr, 300);
  Check(mergedTombOnly.has_value() && mergedTombOnly->data.snowmen.empty(),
        "MergeWinter tombstone-only event suppresses stale copy via geometryHash");
}

void TestPreOnlineStatsSeedingPreservedWithQueuedEvent() {
  MockSyncServer server;
  Check(server.Start(), "Start mock server");
  TempDir dirA("seed_a");
  TempDir dirB("seed_b");
  TempDir dirC("seed_c");

  // Device A has pre-online baseline stats in profile.tsav.
  Profile pA;
  pA.Load(dirA.path);
  pA.settings.playerName = "VET";
  pA.stats.runs = 10;
  pA.stats.lines = 200;
  pA.stats.pieces = 800;
  pA.Save();

  Online::OnlineClient clientA(
      MakeConfig(server.BaseUrl(), dirA.path),
      std::make_unique<Platform::MemoryCredentialStore>());
  SignInGuestBlocking(clientA);

  // Queue a new run's stats event BEFORE the first SyncNowBlocking!
  pA.stats.runs += 1;
  pA.stats.lines += 15;
  pA.stats.pieces += 60;
  pA.Save();
  Statistics deltaA{};
  deltaA.runs = 1;
  deltaA.lines = 15;
  deltaA.pieces = 60;
  clientA.QueueStatsEvent(deltaA, false);

  SyncNowBlocking(clientA);

  // Device B joins with its own offline run.
  auto credB = std::make_unique<Platform::MemoryCredentialStore>();
  credB->SaveSecret(
      Online::AuthService::kSessionCredentialKey,
      clientA.Credentials()
          .LoadSecret(Online::AuthService::kSessionCredentialKey)
          .value());
  Profile pB;
  pB.Load(dirB.path);
  pB.stats.runs = 2;
  pB.stats.lines = 40;
  pB.stats.pieces = 160;
  pB.Save();
  Online::OnlineClient clientB(MakeConfig(server.BaseUrl(), dirB.path),
                               std::move(credB));
  Statistics deltaB{};
  deltaB.runs = 2;
  deltaB.lines = 40;
  deltaB.pieces = 160;
  clientB.QueueStatsEvent(deltaB, false);
  SyncNowBlocking(clientB);

  // Device C (brand new, empty save dir) pulls from cloud -> must see all 13 runs!
  auto credC = std::make_unique<Platform::MemoryCredentialStore>();
  credC->SaveSecret(
      Online::AuthService::kSessionCredentialKey,
      clientA.Credentials()
          .LoadSecret(Online::AuthService::kSessionCredentialKey)
          .value());
  Online::OnlineClient clientC(MakeConfig(server.BaseUrl(), dirC.path),
                               std::move(credC));
  SyncNowBlocking(clientC);

  Profile mergedB;
  mergedB.Load(dirB.path);
  Profile mergedC;
  mergedC.Load(dirC.path);
  Check(mergedB.stats.runs == 13 && mergedB.stats.lines == 255 &&
            mergedB.stats.pieces == 1020,
        "Device B preserved pre-online baseline + both devices' runs");
  Check(mergedC.stats.runs == 13 && mergedC.stats.lines == 255 &&
            mergedC.stats.pieces == 1020,
        "Fresh Device C received seeded baseline + all runs from cloud events");
}

void TestMergeProfileCollidingLocalBindingsRecovers() {
  TempDir dir("colliding_bindings");
  Profile localProfile;
  localProfile.settings.players[0].keys[0] =
      localProfile.settings.players[0].keys[1];
  Check(!Online::SaveMerge::ValidatePlayerBindings(
            localProfile.settings.players),
        "Local bindings intentionally collide");

  Online::LocalSyncState localState;
  localState.deviceId = "dev_A";
  localState.playerBindingsTimestamp = 500; // locBindingsTs >= remoteBindingsTs

  Profile remoteProfile;
  remoteProfile.settings.Bind(0, static_cast<size_t>(Action::Left),
                              SDL_SCANCODE_J, false);
  Check(Online::SaveMerge::ValidatePlayerBindings(
            remoteProfile.settings.players),
        "Remote bindings valid");
  const auto remoteBytes =
      Online::SaveMerge::SerializeProfileBytes(remoteProfile, 200);

  Online::SyncEventRecord remoteEv{
      "slww_b_1",
      "settings_lww",
      nlohmann::json({{"bindings_ts", 200}, {"device_id", "dev_B"}}).dump(),
      200};

  auto merged = Online::SaveMerge::MergeProfile(
      localProfile, localState, remoteBytes, {remoteEv}, nullptr);
  Check(merged.has_value(), "MergeProfile succeeded");
  Check(Online::SaveMerge::ValidatePlayerBindings(
            merged->profile.settings.players),
        "Colliding local bindings recovered to valid bindings");
  auto bindingsEqual = [](const std::array<Bindings, 2> &a,
                          const std::array<Bindings, 2> &b) {
    for (size_t p = 0; p < 2; ++p) {
      if (a[p].keys != b[p].keys || a[p].pad != b[p].pad) {
        return false;
      }
    }
    return true;
  };
  Check(bindingsEqual(merged->profile.settings.players,
                      remoteProfile.settings.players),
        "Recovered to valid remote bindings");
  Check(BinarySave::WriteRawPacket(dir.path / "profile.tsav",
                                   BinarySave::SaveKind::Profile,
                                   merged->bytes, 32u * 1024u, false),
        "WriteRawPacket succeeded for merged profile.tsav");
  Profile reloaded;
  reloaded.Load(dir.path);
  Check(bindingsEqual(reloaded.settings.players,
                      remoteProfile.settings.players),
        "Reloaded profile preserved recovered bindings");
}

void OptionalLiveBackendSmokeTest() {
    const char *envUrl = std::getenv("TETRIS_TEST_BACKEND_URL");
    if (!envUrl || envUrl[0] == '\0') {
      return;
    }
    std::cout << "Running live backend smoke sync against " << envUrl << "\n";
    TempDir dir("live_smoke");
    Profile p;
    p.Load(dir.path);
    p.settings.playerName = "LIVE";
    p.Save();

    Online::OnlineConfig cfg = MakeConfig(envUrl, dir.path);
    cfg.allowInsecureLoopbackHttp = cfg.baseUrl.starts_with("http://127.0.0.1:") ||
                                    cfg.baseUrl.starts_with("http://[::1]:");
    Online::OnlineClient client(
      cfg, std::make_unique<Platform::MemoryCredentialStore>());
    SignInGuestBlocking(client);
    auto deleteTestGuest = [&] {
      bool done = false;
      bool deleted = false;
      client.Auth().DeleteAccount([&](bool ok, Online::OnlineNotice) {
        deleted = ok;
        done = true;
      });
      WaitUntil(client, [&] { return done; });
      Check(deleted, "Deleted temporary sync guest");
    };
    try {
      Statistics delta{};
      delta.runs = 1;
      delta.lines = 10;
      delta.combo = 2;
      client.QueueStatsEvent(delta, false);
      SyncNowBlocking(client);
      Check(client.Sync().State().outboxEvents.empty() &&
                client.Sync().State().slots.contains("profile"),
            "Live Worker accepted sync_events and profile.tsav");
    } catch (...) {
      deleteTestGuest();
      throw;
    }
    deleteTestGuest();
  }

} // namespace

int main() {
  try {
    TestIncrementalSyncAndSha256Skip();
    TestProfileMergeStatsComboAchievementsAndAtomicBindings();
    TestRecordsMergeAndClearGen();
    TestWinterSnowmenAndTombstonesAcrossYears();
    TestCheckpointConflictAndResolutions();
    TestCorruptedLocalBakAndCloudRecovery();
    TestOfflineAndQuotaShedResilience();
    TestBestReplayMergeRules();
    TestMergeProfileUntouchedFieldsDoNotClobber();
    TestMergeWinterTombstonePreventsLegacyResurrection();
    TestPreOnlineStatsSeedingPreservedWithQueuedEvent();
    TestMergeProfileCollidingLocalBindingsRecovers();
    OptionalLiveBackendSmokeTest();
    std::cout << "All online sync tests passed.\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
