#include "MultiplayerService.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <string>
#include <utility>

namespace Online {

namespace {

constexpr std::string_view kRoomAlphabet = "23456789ABCDEFGHJKMNPQRSTVWXYZ";

OnlineNotice NoticeFromResponse(const HttpResponse &resp,
                                std::string fallback = "mp_request_failed") {
  OnlineNotice n;
  n.statusCode = resp.statusCode;
  n.errorCode = !resp.errorCode.empty() ? resp.errorCode : std::move(fallback);
  n.message = resp.errorMessage;
  n.retryAfterSec = resp.retryAfterSec;
  return n;
}

bool IsValidTicketId(std::string_view id) noexcept {
  if (id.size() < 8 || id.size() > 64) {
    return false;
  }
  for (unsigned char c : id) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '-';
    if (!ok) {
      return false;
    }
  }
  return true;
}

std::optional<RoomJoinResponse> ParseRoomJoinJson(const nlohmann::json &j,
                                                  std::string_view httpBase) {
  if (!j.is_object() || !j.contains("room_code") || !j.contains("ws_path")) {
    return std::nullopt;
  }
  RoomJoinResponse out;
  out.roomCode = j.value("room_code", "");
  out.seat = static_cast<uint8_t>(j.value("seat", 0));
  out.isSpectator = j.value("role", "player") == "spectator" || out.seat == 255;
  out.rules = j.value("rules", 0) == 1 ? VersusRules::Race : VersusRules::Battle;
  out.wsTicket = j.value("ws_ticket", "");
  const std::string wsPath = j.value("ws_path", "");
  out.wsUrl = MultiplayerService::BuildWsUrlFromBase(httpBase, wsPath);
  out.expiresAtMs = j.value("expires_at", int64_t{0});
  if (out.roomCode.size() != 6 || out.wsUrl.empty()) {
    return std::nullopt;
  }
  return out;
}

std::optional<MatchmakeResponse> ParseMatchmakeJson(const nlohmann::json &j,
                                                    std::string_view httpBase) {
  if (!j.is_object() || !j.contains("status")) {
    return std::nullopt;
  }
  MatchmakeResponse out;
  const std::string st = j.value("status", "");
  out.rules = j.value("rules", 0) == 1 ? VersusRules::Race : VersusRules::Battle;
  out.expiresAtMs = j.value("expires_at", int64_t{0});
  if (st == "matched") {
    out.matched = true;
    out.roomCode = j.value("room_code", "");
    out.seat = static_cast<uint8_t>(j.value("seat", 0));
    out.wsTicket = j.value("ws_ticket", "");
    out.wsUrl =
        MultiplayerService::BuildWsUrlFromBase(httpBase, j.value("ws_path", ""));
    if (out.roomCode.size() != 6 || out.wsUrl.empty()) {
      return std::nullopt;
    }
    return out;
  }
  if (st == "queued") {
    out.matched = false;
    out.ticketId = j.value("ticket_id", "");
    out.pollAfterMs = std::clamp(j.value("poll_after_ms", 1000), 250, 5000);
    return out.ticketId.empty() ? std::nullopt
                                : std::optional<MatchmakeResponse>(out);
  }
  return std::nullopt;
}

} // namespace

struct MultiplayerService::Impl {
  HttpClient &http;
  AuthService &auth;
  OnlineConfig config;
  std::shared_ptr<std::atomic<bool>> alive =
      std::make_shared<std::atomic<bool>>(true);

  Impl(HttpClient &h, AuthService &a, OnlineConfig cfg)
      : http(h), auth(a), config(std::move(cfg)) {}

  ~Impl() { Shutdown(); }

  void Shutdown() { alive->store(false, std::memory_order_release); }

  void SendAuthed(HttpRequest req, HttpCallback cb, bool retried = false) {
    if (!config.IsConfigured()) {
      cb(HttpResponse{false, 0, {}, {}, "not_configured",
                      "Online endpoint is not configured", 0});
      return;
    }
    const auto session = auth.CurrentSession();
    if (!session || session->accessToken.empty()) {
      cb(HttpResponse{false, 401, {}, {}, "not_authenticated",
                      "Sign in to play online via relay", 0});
      return;
    }
    req.headers.push_back("Authorization: Bearer " + session->accessToken);
    const auto aliveFlag = alive;
    const auto reqCopy = req;
    http.Enqueue(
        std::move(req),
        [this, aliveFlag, reqCopy, cb = std::move(cb), retried](HttpResponse resp) mutable {
          if (!aliveFlag->load(std::memory_order_acquire)) {
            return;
          }
          if (resp.statusCode == 401 && !retried) {
            auth.RefreshNow(
                [this, aliveFlag, reqCopy = std::move(reqCopy),
                 cb = std::move(cb)](bool refreshed, const std::string &,
                                     OnlineNotice) mutable {
                  if (!aliveFlag->load(std::memory_order_acquire)) {
                    return;
                  }
                  if (refreshed) {
                    // Strip stale Authorization header before retrying.
                    reqCopy.headers.erase(
                        std::remove_if(reqCopy.headers.begin(),
                                       reqCopy.headers.end(),
                                       [](const std::string &h) {
                                         return h.rfind("Authorization:", 0) == 0;
                                       }),
                        reqCopy.headers.end());
                    SendAuthed(std::move(reqCopy), std::move(cb), true);
                  } else {
                    cb(HttpResponse{false, 401, {}, {}, "session_expired",
                                    "Session expired; please sign in again", 0});
                  }
                });
            return;
          }
          cb(std::move(resp));
        });
  }
};

MultiplayerService::MultiplayerService(HttpClient &http, AuthService &auth,
                                       OnlineConfig config)
    : m(std::make_unique<Impl>(http, auth, std::move(config))) {}

MultiplayerService::~MultiplayerService() = default;

void MultiplayerService::UpdateConfig(OnlineConfig config) {
  m->config = std::move(config);
}

void MultiplayerService::Shutdown() { m->Shutdown(); }

std::string MultiplayerService::BuildWsUrlFromBase(std::string_view httpBaseUrl,
                                                   std::string_view wsPath) {
  if (httpBaseUrl.empty() || wsPath.empty()) {
    return {};
  }
  std::string out;
  if (httpBaseUrl.rfind("https://", 0) == 0) {
    out = "wss://" + std::string(httpBaseUrl.substr(8));
  } else if (httpBaseUrl.rfind("http://", 0) == 0) {
    out = "ws://" + std::string(httpBaseUrl.substr(7));
  } else {
    return {};
  }
  while (!out.empty() && out.back() == '/') {
    out.pop_back();
  }
  if (wsPath.front() != '/') {
    out.push_back('/');
  }
  out.append(wsPath);
  return out;
}

bool MultiplayerService::IsValidRoomCode(std::string_view code) noexcept {
  if (code.size() != 6) {
    return false;
  }
  return std::all_of(code.begin(), code.end(), [](char c) {
    return kRoomAlphabet.find(c) != std::string_view::npos;
  });
}

std::string MultiplayerService::NormalizeRoomCode(std::string_view raw) {
  std::string out;
  out.reserve(6);
  for (unsigned char c : raw) {
    if (out.size() >= 6) {
      break;
    }
    const char up = static_cast<char>(std::toupper(c));
    if (kRoomAlphabet.find(up) != std::string_view::npos) {
      out.push_back(up);
    }
  }
  return out;
}

void MultiplayerService::CreateRoom(VersusRules rules,
                                    RoomJoinCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->config.baseUrl + "/mp/rooms";
  req.headers = {"Content-Type: application/json"};
  req.body = nlohmann::json{{"rules", rules == VersusRules::Race ? 1 : 0}}.dump();
  req.maxRetries = 1;
  const std::string base = m->config.baseUrl;
  m->SendAuthed(std::move(req),
                [base, cb = std::move(callback)](HttpResponse resp) {
                  if (!resp.Is2xx()) {
                    if (cb) cb(false, std::nullopt, NoticeFromResponse(resp));
                    return;
                  }
                  const auto j = nlohmann::json::parse(resp.body, nullptr, false);
                  auto parsed = ParseRoomJoinJson(j, base);
                  if (!parsed) {
                    if (cb)
                      cb(false, std::nullopt,
                         OnlineNotice{resp.statusCode, "invalid_response",
                                      "Invalid room response", 0});
                    return;
                  }
                  if (cb) cb(true, std::move(parsed), OnlineNotice{resp.statusCode, {}, {}, 0});
                });
}

void MultiplayerService::JoinRoom(std::string_view roomCode, bool spectator,
                                  RoomJoinCallback callback) {
  const std::string code = NormalizeRoomCode(roomCode);
  if (!IsValidRoomCode(code)) {
    if (callback) {
      callback(false, std::nullopt,
               OnlineNotice{400, "invalid_room_code", "Enter a 6-character room code", 0});
    }
    return;
  }
  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->config.baseUrl + "/mp/rooms/" + code + "/join";
  req.headers = {"Content-Type: application/json"};
  req.body = nlohmann::json{{"spectator", spectator}}.dump();
  req.maxRetries = 1;
  const std::string base = m->config.baseUrl;
  m->SendAuthed(std::move(req),
                [base, cb = std::move(callback)](HttpResponse resp) {
                  if (!resp.Is2xx()) {
                    if (cb) cb(false, std::nullopt, NoticeFromResponse(resp));
                    return;
                  }
                  const auto j = nlohmann::json::parse(resp.body, nullptr, false);
                  auto parsed = ParseRoomJoinJson(j, base);
                  if (!parsed) {
                    if (cb)
                      cb(false, std::nullopt,
                         OnlineNotice{resp.statusCode, "invalid_response",
                                      "Invalid room join response", 0});
                    return;
                  }
                  if (cb) cb(true, std::move(parsed), OnlineNotice{resp.statusCode, {}, {}, 0});
                });
}

void MultiplayerService::JoinMatchmaking(VersusRules rules,
                                         MatchmakeCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->config.baseUrl + "/mp/matchmake/join";
  req.headers = {"Content-Type: application/json"};
  req.body = nlohmann::json{{"rules", rules == VersusRules::Race ? 1 : 0}}.dump();
  req.maxRetries = 1;
  const std::string base = m->config.baseUrl;
  m->SendAuthed(std::move(req),
                [base, cb = std::move(callback)](HttpResponse resp) {
                  if (!resp.Is2xx()) {
                    if (cb) cb(false, std::nullopt, NoticeFromResponse(resp));
                    return;
                  }
                  const auto j = nlohmann::json::parse(resp.body, nullptr, false);
                  auto parsed = ParseMatchmakeJson(j, base);
                  if (!parsed) {
                    if (cb)
                      cb(false, std::nullopt,
                         OnlineNotice{resp.statusCode, "invalid_response",
                                      "Invalid matchmaking response", 0});
                    return;
                  }
                  if (cb) cb(true, std::move(parsed), OnlineNotice{resp.statusCode, {}, {}, 0});
                });
}

void MultiplayerService::PollMatchmaking(std::string_view ticketId,
                                         MatchmakeCallback callback) {
  if (!IsValidTicketId(ticketId)) {
    if (callback) {
      callback(false, std::nullopt,
               OnlineNotice{400, "invalid_ticket_id", "Invalid ticket ID", 0});
    }
    return;
  }
  HttpRequest req;
  req.method = HttpMethod::Get;
  req.url = m->config.baseUrl + "/mp/matchmake/status/" + std::string(ticketId);
  req.maxRetries = 0;
  const std::string base = m->config.baseUrl;
  m->SendAuthed(std::move(req),
                [base, cb = std::move(callback)](HttpResponse resp) {
                  if (!resp.Is2xx()) {
                    if (cb) cb(false, std::nullopt, NoticeFromResponse(resp));
                    return;
                  }
                  const auto j = nlohmann::json::parse(resp.body, nullptr, false);
                  auto parsed = ParseMatchmakeJson(j, base);
                  if (!parsed) {
                    if (cb)
                      cb(false, std::nullopt,
                         OnlineNotice{resp.statusCode, "invalid_response",
                                      "Invalid matchmaking status response", 0});
                    return;
                  }
                  if (cb) cb(true, std::move(parsed), OnlineNotice{resp.statusCode, {}, {}, 0});
                });
}

void MultiplayerService::CancelMatchmaking(std::string_view ticketId,
                                           CancelCallback callback) {
  if (!IsValidTicketId(ticketId)) {
    if (callback) callback(true, OnlineNotice{});
    return;
  }
  HttpRequest req;
  req.method = HttpMethod::Delete;
  req.url = m->config.baseUrl + "/mp/matchmake/" + std::string(ticketId);
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (cb) cb(resp.Is2xx(), NoticeFromResponse(resp));
  });
}

void MultiplayerService::FetchMatchHistory(int limit,
                                           HistoryCallback callback) {
  const int clamped = std::clamp(limit, 1, 50);
  HttpRequest req;
  req.method = HttpMethod::Get;
  req.url = m->config.baseUrl + "/mp/matches/history?limit=" +
            std::to_string(clamped);
  req.maxRetries = 1;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    const auto j = nlohmann::json::parse(resp.body, nullptr, false);
    if (!j.is_object() || !j.contains("matches") || !j["matches"].is_array()) {
      if (cb)
        cb(false, {},
           OnlineNotice{resp.statusCode, "invalid_response",
                        "Invalid match history response", 0});
      return;
    }
    std::vector<MatchHistoryItem> out;
    for (const auto &row : j["matches"]) {
      if (!row.is_object()) continue;
      MatchHistoryItem item;
      item.id = row.value("id", "");
      item.roomCode = row.value("room_code", "");
      item.rules = row.value("rules", 0) == 1 ? VersusRules::Race : VersusRules::Battle;
      item.winnerSeat = row.value("winner_seat", 2);
      item.endReason = row.value("end_reason", "");
      item.durationMs = row.value("duration_ms", 0);
      item.endedAtMs = row.value("ended_at", int64_t{0});
      item.mySeat = row.value("my_seat", 0);
      item.myScore = row.value("my_score", 0);
      item.myLines = row.value("my_lines", 0);
      item.myAttacks = row.value("my_attacks", 0);
      item.myResult = row.value("my_result", "");
      item.opponentHandle = row.value("opponent_handle", "");
      item.opponentScore = row.value("opponent_score", 0);
      item.opponentLines = row.value("opponent_lines", 0);
      out.push_back(std::move(item));
    }
    if (cb) cb(true, std::move(out), OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

} // namespace Online
