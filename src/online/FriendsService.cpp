#include "FriendsService.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <string>
#include <utility>

namespace Online {

namespace {

OnlineNotice NoticeFromResponse(const HttpResponse &resp,
                                std::string fallback = "social_request_failed") {
  OnlineNotice n;
  n.statusCode = resp.statusCode;
  n.errorCode = !resp.errorCode.empty() ? resp.errorCode : std::move(fallback);
  n.message = resp.errorMessage;
  n.retryAfterSec = resp.retryAfterSec;
  return n;
}

std::string NormalizeHandle(std::string_view raw) {
  std::string s(raw);
  while (!s.empty() && (s.front() == ' ' || s.front() == '@')) {
    s.erase(s.begin());
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

std::vector<FriendEntry> ParseEntryList(const nlohmann::json &arr) {
  std::vector<FriendEntry> out;
  if (!arr.is_array()) {
    return out;
  }
  for (const auto &row : arr) {
    if (!row.is_object()) continue;
    FriendEntry e;
    e.userId = row.value("user_id", "");
    e.handle = row.value("handle", "");
    e.displayName = row.value("display_name", "");
    e.updatedAtMs = row.value("updated_at", int64_t{0});
    if (!e.userId.empty()) {
      out.push_back(std::move(e));
    }
  }
  return out;
}

std::string PercentEncode(std::string_view in) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(in.size() * 3);
  for (unsigned char c : in) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0x0Fu]);
      out.push_back(kHex[c & 0x0Fu]);
    }
  }
  return out;
}

} // namespace

struct FriendsService::Impl {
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
                      "Sign in to manage friends", 0});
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

FriendsService::FriendsService(HttpClient &http, AuthService &auth,
                               OnlineConfig config)
    : m(std::make_unique<Impl>(http, auth, std::move(config))) {}

FriendsService::~FriendsService() = default;

void FriendsService::UpdateConfig(OnlineConfig config) {
  m->config = std::move(config);
}

void FriendsService::Shutdown() { m->Shutdown(); }

void FriendsService::ListFriends(ListCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Get;
  req.url = m->config.baseUrl + "/friends";
  req.maxRetries = 1;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    const auto j = nlohmann::json::parse(resp.body, nullptr, false);
    if (!j.is_object()) {
      if (cb)
        cb(false, {},
           OnlineNotice{resp.statusCode, "invalid_response",
                        "Invalid friends response", 0});
      return;
    }
    FriendsSnapshot snap;
    snap.friends = ParseEntryList(j.value("friends", nlohmann::json::array()));
    snap.incoming = ParseEntryList(j.value("incoming_requests", nlohmann::json::array()));
    snap.outgoing = ParseEntryList(j.value("outgoing_requests", nlohmann::json::array()));
    snap.blocked = ParseEntryList(j.value("blocked", nlohmann::json::array()));
    if (cb) cb(true, std::move(snap), OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

void FriendsService::SearchHandles(std::string_view prefix,
                                   SearchCallback callback) {
  const std::string norm = NormalizeHandle(prefix);
  if (norm.size() < 2) {
    if (callback) {
      callback(false, {},
               OnlineNotice{400, "invalid_query",
                            "Enter at least 2 characters to search", 0});
    }
    return;
  }
  HttpRequest req;
  req.method = HttpMethod::Get;
  req.url = m->config.baseUrl + "/friends/search?q=" + PercentEncode(norm);
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    const auto j = nlohmann::json::parse(resp.body, nullptr, false);
    if (!j.is_object()) {
      if (cb)
        cb(false, {},
           OnlineNotice{resp.statusCode, "invalid_response",
                        "Invalid search response", 0});
      return;
    }
    auto list = ParseEntryList(j.value("results", nlohmann::json::array()));
    if (cb) cb(true, std::move(list), OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

void FriendsService::SendRequest(std::string_view handle,
                                 ActionCallback callback) {
  const std::string norm = NormalizeHandle(handle);
  if (norm.size() < 2 || norm.size() > 32) {
    if (callback) {
      callback(false, {},
               OnlineNotice{400, "invalid_handle", "Enter a valid player handle", 0});
    }
    return;
  }
  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->config.baseUrl + "/friends/request";
  req.headers = {"Content-Type: application/json"};
  req.body = nlohmann::json{{"handle", norm}}.dump();
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    const auto j = nlohmann::json::parse(resp.body, nullptr, false);
    const std::string st = j.is_object() ? j.value("status", "pending") : "pending";
    if (cb) cb(true, st, OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

void FriendsService::AcceptRequest(std::string_view userId,
                                   ActionCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->config.baseUrl + "/friends/accept";
  req.headers = {"Content-Type: application/json"};
  req.body = nlohmann::json{{"user_id", userId}}.dump();
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    if (cb) cb(true, "accepted", OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

void FriendsService::RejectRequest(std::string_view userId,
                                   ActionCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->config.baseUrl + "/friends/reject";
  req.headers = {"Content-Type: application/json"};
  req.body = nlohmann::json{{"user_id", userId}}.dump();
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    if (cb) cb(true, "rejected", OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

void FriendsService::RemoveFriend(std::string_view userId,
                                  ActionCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Delete;
  req.url = m->config.baseUrl + "/friends/" + PercentEncode(userId);
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    if (cb) cb(true, "removed", OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

void FriendsService::BlockUser(std::string_view userId,
                               ActionCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->config.baseUrl + "/friends/block";
  req.headers = {"Content-Type: application/json"};
  req.body = nlohmann::json{{"user_id", userId}}.dump();
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    if (cb) cb(true, "blocked", OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

void FriendsService::UnblockUser(std::string_view userId,
                                 ActionCallback callback) {
  HttpRequest req;
  req.method = HttpMethod::Delete;
  req.url = m->config.baseUrl + "/friends/block/" + PercentEncode(userId);
  req.maxRetries = 0;
  m->SendAuthed(std::move(req), [cb = std::move(callback)](HttpResponse resp) {
    if (!resp.Is2xx()) {
      if (cb) cb(false, {}, NoticeFromResponse(resp));
      return;
    }
    if (cb) cb(true, "unblocked", OnlineNotice{resp.statusCode, {}, {}, 0});
  });
}

} // namespace Online
