#include "AuthService.h"
#include "BrowserOpen.h"
#include "LoopbackHttpServer.h"
#include "Paths.h"
#include "PlatformCrypto.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace Online {

namespace {

using SteadyClock = std::chrono::steady_clock;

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
  n.errorCode = !resp.errorCode.empty() ? resp.errorCode : std::move(fallbackCode);
  n.message = resp.errorMessage;
  n.retryAfterSec = resp.retryAfterSec;
  return n;
}

bool ParseUserJson(const nlohmann::json &ju, UserInfo &out) {
  if (!ju.is_object() || !ju.contains("id") || !ju["id"].is_string() ||
      !ju.contains("handle") || !ju["handle"].is_string() ||
      !ju.contains("display_name") || !ju["display_name"].is_string() ||
      !ju.contains("is_guest") || !ju["is_guest"].is_boolean()) {
    return false;
  }
  UserInfo user;
  user.id = ju["id"].get<std::string>();
  user.handle = ju["handle"].get<std::string>();
  user.displayName = ju["display_name"].get<std::string>();
  user.isGuest = ju["is_guest"].get<bool>();
  if (ju.contains("linked_providers") && ju["linked_providers"].is_array()) {
    for (const auto &item : ju["linked_providers"]) {
      if (!item.is_string()) {
        continue;
      }
      if (auto p = ParseProvider(item.get<std::string>())) {
        if (std::ranges::find(user.linkedProviders, *p) ==
            user.linkedProviders.end()) {
          user.linkedProviders.push_back(*p);
        }
      }
    }
  }
  if (user.id.empty()) {
    return false;
  }
  out = std::move(user);
  return true;
}

nlohmann::json SerializeLinkedProvidersJson(const UserInfo &u) {
  nlohmann::json arr = nlohmann::json::array();
  for (const auto p : u.linkedProviders) {
    arr.push_back(std::string(ProviderSlug(p)));
  }
  return arr;
}

std::optional<AuthSession> ParseSessionJson(const nlohmann::json &j,
                                            int64_t nowMs) {
  if (!j.is_object()) {
    return std::nullopt;
  }
  if (!j.contains("access_token") || !j["access_token"].is_string() ||
      !j.contains("refresh_token") || !j["refresh_token"].is_string() ||
      !j.contains("user") || !j["user"].is_object() ||
      !j.contains("device") || !j["device"].is_object()) {
    return std::nullopt;
  }

  const auto &ju = j["user"];
  const auto &jd = j["device"];
  if (!jd.contains("id") || !jd["id"].is_string() ||
      !jd.contains("device_name") || !jd["device_name"].is_string() ||
      !jd.contains("platform") || !jd["platform"].is_string()) {
    return std::nullopt;
  }

  AuthSession s;
  if (!ParseUserJson(ju, s.user)) {
    return std::nullopt;
  }
  s.accessToken = j["access_token"].get<std::string>();
  s.refreshToken = j["refresh_token"].get<std::string>();
  if (j.contains("access_expires_at_ms") &&
      j["access_expires_at_ms"].is_number_integer()) {
    s.accessExpiresAtMs = j["access_expires_at_ms"].get<int64_t>();
  } else if (j.contains("expires_in") && j["expires_in"].is_number_integer()) {
    s.accessExpiresAtMs = nowMs + j["expires_in"].get<int64_t>() * 1000LL;
  } else {
    s.accessExpiresAtMs = nowMs + 900'000LL;
  }

  s.device.id = jd["id"].get<std::string>();
  s.device.deviceName = jd["device_name"].get<std::string>();
  s.device.platform = jd["platform"].get<std::string>();
  s.device.isCurrent = true;
  if (jd.contains("last_seen_at") && jd["last_seen_at"].is_number_integer()) {
    s.device.lastSeenAtMs = jd["last_seen_at"].get<int64_t>();
  } else {
    s.device.lastSeenAtMs = nowMs;
  }

  if (s.accessToken.empty() || s.refreshToken.empty() || s.user.id.empty() ||
      s.device.id.empty()) {
    return std::nullopt;
  }
  return s;
}

std::string SerializeSessionJson(const AuthSession &s) {
  nlohmann::json j = {
      {"access_token", s.accessToken},
      {"access_expires_at_ms", s.accessExpiresAtMs},
      {"refresh_token", s.refreshToken},
      {"user",
       {{"id", s.user.id},
        {"handle", s.user.handle},
        {"display_name", s.user.displayName},
        {"is_guest", s.user.isGuest},
        {"linked_providers", SerializeLinkedProvidersJson(s.user)}}},
      {"device",
       {{"id", s.device.id},
        {"device_name", s.device.deviceName},
        {"platform", s.device.platform},
        {"last_seen_at", s.device.lastSeenAtMs}}},
  };
  return j.dump();
}

} // namespace

struct AuthService::Impl {
  HttpClient &http;
  Platform::ICredentialStore &credentials;
  // The staging launcher must never load or overwrite the regular session.
  const std::string_view sessionKey =
      Paths::IsStaging() ? "session.staging.v1" : kSessionCredentialKey;
  OnlineConfig config;
  Options options;

  BrowserLauncherFn browserLauncher;
  StatusObserverFn statusObserver;

  std::optional<AuthSession> session;
  uint64_t sessionEpoch = 0;
  bool refreshInFlight = false;
  std::vector<TokenCallback> refreshWaiters;

  // Pending OAuth / Device flow state
  uint64_t nextFlowId = 1;
  uint64_t activeFlowId = 0;
  std::optional<OAuthPendingInfo> pendingOAuth;
  std::optional<std::vector<OAuthProvider>> providers;
  AuthCallback pendingAuthCallback;
  std::string pendingCodeVerifier;
  std::string pendingDeviceCode;
  bool devicePollRequestInFlight = false;
  SteadyClock::time_point nextDevicePollAt{};
  int devicePollIntervalMs = 5000;

  Platform::LoopbackHttpServer loopbackServer;
  std::jthread oauthWaitThread;

  std::mutex mainTaskMutex;
  std::deque<std::function<void()>> mainTasks;

  Impl(HttpClient &httpRef, Platform::ICredentialStore &credRef,
       OnlineConfig cfg, Options opts)
      : http(httpRef), credentials(credRef), config(std::move(cfg)),
        options(opts) {
    browserLauncher = [](std::string_view url) {
      return Platform::OpenExternalUrl(url);
    };
  }

  ~Impl() { Shutdown(); }

  std::string BuildUrl(std::string_view path) const {
    return config.baseUrl + std::string(path);
  }

  std::string EffectiveDeviceName(std::string_view overrideName = {}) const {
    if (!overrideName.empty()) {
      return std::string(overrideName);
    }
    if (!config.deviceName.empty()) {
      return config.deviceName;
    }
    return DefaultDeviceName();
  }

  std::string EffectivePlatformName() const {
    if (!config.platformName.empty()) {
      return config.platformName;
    }
    return DefaultPlatformName();
  }

  void NotifyStatus(OnlineStatus status,
                    std::optional<OnlineNotice> notice = std::nullopt) {
    if (statusObserver) {
      statusObserver(status, std::move(notice));
    }
  }

  void NotifyErrorStatusFromNotice(const OnlineNotice &notice) {
    if (notice.IsQuotaShed()) {
      NotifyStatus(OnlineStatus::QuotaShed, notice);
    } else if (notice.statusCode == 0) {
      NotifyStatus(OnlineStatus::Offline, notice);
    } else {
      NotifyStatus(OnlineStatus::Error, notice);
    }
  }

  void SaveSession(AuthSession nextSession) {
    ++sessionEpoch;
    session = std::move(nextSession);
    (void)credentials.SaveSecret(sessionKey,
                                 SerializeSessionJson(*session));
    NotifyStatus(OnlineStatus::Authenticated);
    if (refreshInFlight || !refreshWaiters.empty()) {
      FailRefreshWaiters(
          OnlineNotice{0, "stale_session", "Session replaced", 0});
    }
  }

  void ClearLocalSession(OnlineStatus nextStatus,
                         std::optional<OnlineNotice> notice = std::nullopt) {
    ++sessionEpoch;
    session.reset();
    (void)credentials.DeleteSecret(sessionKey);
    const OnlineNotice waiterNotice =
        notice ? *notice
               : OnlineNotice{401, "cancelled", "Session cleared", 0};
    NotifyStatus(nextStatus, std::move(notice));
    if (refreshInFlight || !refreshWaiters.empty()) {
      FailRefreshWaiters(waiterNotice);
    }
  }

  void PostMainTask(std::function<void()> fn) {
    std::scoped_lock lock(mainTaskMutex);
    mainTasks.push_back(std::move(fn));
  }

  void StopOAuthWaitThread() {
    loopbackServer.Cancel();
    if (oauthWaitThread.joinable()) {
      oauthWaitThread.request_stop();
      oauthWaitThread.join();
    }
  }

  void CancelPendingFlow(bool invokeCallback) {
    ++activeFlowId;
    StopOAuthWaitThread();
    pendingOAuth.reset();
    pendingCodeVerifier.clear();
    pendingDeviceCode.clear();
    devicePollRequestInFlight = false;

    auto cb = std::move(pendingAuthCallback);
    pendingAuthCallback = {};
    if (invokeCallback && cb) {
      OnlineNotice notice;
      notice.errorCode = "cancelled";
      notice.message = "Authentication cancelled";
      cb(false, std::nullopt, std::move(notice));
    }
  }

  void Shutdown() {
    CancelPendingFlow(false);
    {
      std::scoped_lock lock(mainTaskMutex);
      mainTasks.clear();
    }
    refreshWaiters.clear();
    refreshInFlight = false;
  }

  void FailRefreshWaiters(const OnlineNotice &notice) {
    auto waiters = std::move(refreshWaiters);
    refreshWaiters.clear();
    refreshInFlight = false;
    for (auto &w : waiters) {
      if (w) {
        w(false, std::string{}, notice);
      }
    }
  }

  void EnqueueExchangeCode(uint64_t flowId, std::string exchangeCode,
                           std::string codeVerifier) {
    if (flowId != activeFlowId || !config.IsConfigured()) {
      return;
    }

    nlohmann::json body = {
        {"exchange_code", std::move(exchangeCode)},
        {"code_verifier", std::move(codeVerifier)},
        {"device_name", EffectiveDeviceName()},
        {"platform", EffectivePlatformName()},
    };

    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = BuildUrl("/auth/oauth/exchange");
    req.headers = {"Content-Type: application/json", "Accept: application/json"};
    req.body = body.dump();
    req.maxRetries = 0; // exchange_code is single-use.

    http.Enqueue(std::move(req), [this, flowId](HttpResponse resp) {
      if (flowId != activeFlowId) {
        return;
      }
      auto cb = std::move(pendingAuthCallback);
      pendingAuthCallback = {};
      pendingOAuth.reset();
      pendingCodeVerifier.clear();

      if (!resp.Is2xx()) {
        OnlineNotice notice = NoticeFromResponse(resp, "oauth_exchange_failed");
        NotifyErrorStatusFromNotice(notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      const auto json = nlohmann::json::parse(resp.body, nullptr, false);
      auto parsed = ParseSessionJson(json, CurrentUnixMs());
      if (!parsed) {
        OnlineNotice notice{resp.statusCode, "invalid_json",
                            "Malformed OAuth session payload", 0};
        NotifyStatus(OnlineStatus::Error, notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      SaveSession(*parsed);
      if (cb) {
        cb(true, std::move(parsed), OnlineNotice{resp.statusCode, {}, {}, 0});
      }
    });
  }

  void SendDevicePoll(uint64_t flowId) {
    if (flowId != activeFlowId || pendingDeviceCode.empty() ||
        devicePollRequestInFlight || !config.IsConfigured()) {
      return;
    }
    if (pendingOAuth && CurrentUnixMs() >= pendingOAuth->expiresAtMs) {
      auto cb = std::move(pendingAuthCallback);
      pendingAuthCallback = {};
      pendingOAuth.reset();
      pendingDeviceCode.clear();
      OnlineNotice expired{400, "expired_token",
                           "Device authorization code expired", 0};
      NotifyStatus(session ? OnlineStatus::Authenticated : OnlineStatus::Offline,
                   expired);
      if (cb) {
        cb(false, std::nullopt, std::move(expired));
      }
      return;
    }

    devicePollRequestInFlight = true;
    nlohmann::json body = {
        {"device_code", pendingDeviceCode},
        {"device_name", EffectiveDeviceName()},
        {"platform", EffectivePlatformName()},
    };

    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = BuildUrl("/auth/device/poll");
    req.headers = {"Content-Type: application/json", "Accept: application/json"};
    req.body = body.dump();
    req.maxRetries = 0;

    http.Enqueue(std::move(req), [this, flowId](HttpResponse resp) {
      if (flowId != activeFlowId) {
        return;
      }
      devicePollRequestInFlight = false;

      if (resp.Is2xx()) {
        auto cb = std::move(pendingAuthCallback);
        pendingAuthCallback = {};
        pendingOAuth.reset();
        pendingDeviceCode.clear();

        const auto json = nlohmann::json::parse(resp.body, nullptr, false);
        auto parsed = ParseSessionJson(json, CurrentUnixMs());
        if (!parsed) {
          OnlineNotice notice{resp.statusCode, "invalid_json",
                              "Malformed device session payload", 0};
          NotifyStatus(OnlineStatus::Error, notice);
          if (cb) {
            cb(false, std::nullopt, std::move(notice));
          }
          return;
        }
        SaveSession(*parsed);
        if (cb) {
          cb(true, std::move(parsed), OnlineNotice{resp.statusCode, {}, {}, 0});
        }
        return;
      }

      if (resp.statusCode == 429) {
        const int retryMs = std::clamp(resp.retryAfterSec, 0, 600) * 1000;
        nextDevicePollAt = SteadyClock::now() +
            std::chrono::milliseconds(std::max(devicePollIntervalMs, retryMs));
        return;
      }

      if (resp.statusCode == 400 && resp.errorCode == "authorization_pending") {
        nextDevicePollAt =
            SteadyClock::now() + std::chrono::milliseconds(devicePollIntervalMs);
        return;
      }

      // Transient transport error during polling: keep polling until expiry
      // unless quota-shed or fatal error.
      if (!resp.transportOk && resp.errorCode != "cancelled" &&
          resp.errorCode != "insecure_url") {
        nextDevicePollAt =
            SteadyClock::now() + std::chrono::milliseconds(devicePollIntervalMs);
        return;
      }

      auto cb = std::move(pendingAuthCallback);
      pendingAuthCallback = {};
      pendingOAuth.reset();
      pendingDeviceCode.clear();
      OnlineNotice notice = NoticeFromResponse(resp, "device_poll_failed");
      NotifyErrorStatusFromNotice(notice);
      if (cb) {
        cb(false, std::nullopt, std::move(notice));
      }
    });
  }

  void EnsureValidToken(TokenCallback callback, bool forceRefresh) {
    if (!config.IsConfigured()) {
      if (callback) {
        callback(false, std::string{},
                 OnlineNotice{0, "not_configured",
                              "Online endpoint is not configured", 0});
      }
      return;
    }

    if (!session) {
      if (callback) {
        callback(false, std::string{},
                 OnlineNotice{401, "not_authenticated",
                              "No active session", 0});
      }
      return;
    }

    if (!forceRefresh && !session->IsAccessExpiringSoon(CurrentUnixMs())) {
      if (callback) {
        callback(true, session->accessToken, OnlineNotice{200, {}, {}, 0});
      }
      return;
    }

    if (!session->HasRefreshToken()) {
      OnlineNotice notice{401, "invalid_grant", "Missing refresh token", 0};
      ClearLocalSession(OnlineStatus::Offline, notice);
      if (callback) {
        callback(false, std::string{}, std::move(notice));
      }
      return;
    }

    if (callback) {
      refreshWaiters.push_back(std::move(callback));
    }
    if (refreshInFlight) {
      return;
    }

    refreshInFlight = true;
    const uint64_t capturedEpoch = sessionEpoch;
    nlohmann::json body = {{"refresh_token", session->refreshToken}};

    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = BuildUrl("/auth/refresh");
    req.headers = {"Content-Type: application/json", "Accept: application/json"};
    req.body = body.dump();
    req.maxRetries = 0; // Refresh token rotates on server; never auto-retry rotated token.

    http.Enqueue(std::move(req), [this, capturedEpoch](HttpResponse resp) {
      if (capturedEpoch != sessionEpoch) {
        return;
      }
      auto waiters = std::move(refreshWaiters);
      refreshWaiters.clear();
      refreshInFlight = false;

      if (!resp.Is2xx()) {
        OnlineNotice notice = NoticeFromResponse(resp, "refresh_failed");
        if (resp.statusCode == 401 &&
            (notice.errorCode == "invalid_grant" ||
             notice.errorCode == "session_revoked" ||
             notice.errorCode == "invalid_token")) {
          ClearLocalSession(OnlineStatus::Offline, notice);
        } else {
          NotifyErrorStatusFromNotice(notice);
        }
        for (auto &w : waiters) {
          if (w) {
            w(false, std::string{}, notice);
          }
        }
        return;
      }

      const auto json = nlohmann::json::parse(resp.body, nullptr, false);
      auto parsed = ParseSessionJson(json, CurrentUnixMs());
      if (!parsed) {
        OnlineNotice notice{resp.statusCode, "invalid_json",
                            "Malformed refresh response", 0};
        NotifyStatus(OnlineStatus::Error, notice);
        for (auto &w : waiters) {
          if (w) {
            w(false, std::string{}, notice);
          }
        }
        return;
      }

      SaveSession(*parsed);
      for (auto &w : waiters) {
        if (w) {
          w(true, parsed->accessToken, OnlineNotice{resp.statusCode, {}, {}, 0});
        }
      }
    });
  }
};

AuthService::AuthService(HttpClient &http,
                         Platform::ICredentialStore &credentials,
                         OnlineConfig config)
    : AuthService(http, credentials, std::move(config), Options{}) {}

AuthService::AuthService(HttpClient &http,
                         Platform::ICredentialStore &credentials,
                         OnlineConfig config, Options options)
    : m(std::make_unique<Impl>(http, credentials, std::move(config), options)) {}

AuthService::~AuthService() = default;

void AuthService::SetBrowserLauncher(BrowserLauncherFn launcher) {
  if (launcher) {
    m->browserLauncher = std::move(launcher);
  } else {
    m->browserLauncher = [](std::string_view url) {
      return Platform::OpenExternalUrl(url);
    };
  }
}

void AuthService::SetStatusObserver(StatusObserverFn observer) {
  m->statusObserver = std::move(observer);
}

void AuthService::UpdateConfig(OnlineConfig config) {
  m->config = std::move(config);
  if (!m->config.IsConfigured()) {
    m->NotifyStatus(OnlineStatus::Offline);
  } else if (m->session) {
    m->NotifyStatus(OnlineStatus::Authenticated);
  }
}

bool AuthService::LoadSavedSession() {
  ++m->sessionEpoch;
  if (m->refreshInFlight || !m->refreshWaiters.empty()) {
    m->FailRefreshWaiters(
        OnlineNotice{0, "stale_session", "Session reloaded", 0});
  }
  const auto raw = m->credentials.LoadSecret(m->sessionKey);
  if (!raw || raw->empty()) {
    m->session.reset();
    m->NotifyStatus(OnlineStatus::Offline);
    return false;
  }

  const auto json = nlohmann::json::parse(*raw, nullptr, false);
  auto parsed = ParseSessionJson(json, CurrentUnixMs());
  if (!parsed) {
    m->session.reset();
    m->NotifyStatus(OnlineStatus::Offline);
    return false;
  }

  m->session = std::move(parsed);
  m->NotifyStatus(m->config.IsConfigured() ? OnlineStatus::Authenticated
                                           : OnlineStatus::Offline);
  return true;
}

void AuthService::Tick() {
  std::deque<std::function<void()>> tasks;
  {
    std::scoped_lock lock(m->mainTaskMutex);
    tasks.swap(m->mainTasks);
  }
  while (!tasks.empty()) {
    auto fn = std::move(tasks.front());
    tasks.pop_front();
    if (fn) {
      fn();
    }
  }

  if (!m->pendingDeviceCode.empty() && !m->devicePollRequestInFlight &&
      (SteadyClock::now() >= m->nextDevicePollAt ||
       (m->pendingOAuth && CurrentUnixMs() >= m->pendingOAuth->expiresAtMs))) {
    m->SendDevicePoll(m->activeFlowId);
  }
}

void AuthService::Shutdown() { m->Shutdown(); }

void AuthService::SignInGuest(std::string displayName, std::string deviceName,
                              AuthCallback callback) {
  if (!m->config.IsConfigured()) {
    if (callback) {
      callback(false, std::nullopt,
               OnlineNotice{0, "not_configured",
                            "Online endpoint is not configured", 0});
    }
    return;
  }

  if (!m->session) {
    m->NotifyStatus(OnlineStatus::Connecting);
  }

  nlohmann::json body = {
      {"display_name", displayName.empty() ? "Guest" : displayName},
      {"device_name", m->EffectiveDeviceName(deviceName)},
      {"platform", m->EffectivePlatformName()},
  };

  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->BuildUrl("/auth/guest");
  req.headers = {"Content-Type: application/json", "Accept: application/json"};
  req.body = body.dump();

  const uint64_t capturedEpoch = m->sessionEpoch;
  m->http.Enqueue(std::move(req),
                  [this, capturedEpoch, cb = std::move(callback)](
                      HttpResponse resp) {
                    if (capturedEpoch != m->sessionEpoch) {
                      if (cb) {
                        cb(false, std::nullopt,
                           OnlineNotice{0, "cancelled",
                                        "Guest sign-in superseded by session change",
                                        0});
                      }
                      return;
                    }
                    if (!resp.Is2xx()) {
                      OnlineNotice notice =
                          NoticeFromResponse(resp, "guest_signin_failed");
                      m->NotifyErrorStatusFromNotice(notice);
                      if (cb) {
                        cb(false, std::nullopt, std::move(notice));
                      }
                      return;
                    }
                    const auto json =
                        nlohmann::json::parse(resp.body, nullptr, false);
                    auto parsed = ParseSessionJson(json, CurrentUnixMs());
                    if (!parsed) {
                      OnlineNotice notice{resp.statusCode, "invalid_json",
                                          "Malformed guest session payload", 0};
                      m->NotifyStatus(OnlineStatus::Error, notice);
                      if (cb) {
                        cb(false, std::nullopt, std::move(notice));
                      }
                      return;
                    }
                    m->SaveSession(*parsed);
                    if (cb) {
                      cb(true, std::move(parsed),
                         OnlineNotice{resp.statusCode, {}, {}, 0});
                    }
                  });
}

void AuthService::RefreshProviders() {
  if (!m->config.IsConfigured()) return;
  HttpRequest req;
  req.method = HttpMethod::Get;
  req.url = m->BuildUrl("/auth/providers");
  m->http.Enqueue(std::move(req), [this](HttpResponse resp) {
    if (!resp.Is2xx()) return;
    const auto data = nlohmann::json::parse(resp.body, nullptr, false);
    if (!data.is_object() || !data.contains("providers") ||
        !data["providers"].is_array()) return;
    std::vector<OAuthProvider> providers;
    for (const auto &value : data["providers"]) {
      if (!value.is_string()) continue;
      if (auto p = ParseProvider(value.get<std::string>())) providers.push_back(*p);
    }
    m->providers = std::move(providers);
  });
}

bool AuthService::ProviderAvailable(OAuthProvider provider) const {
  return !m->providers || std::ranges::find(*m->providers, provider) != m->providers->end();
}

bool AuthService::IsProviderLinked(OAuthProvider provider) const {
  if (!m->session) {
    return false;
  }
  return std::ranges::find(m->session->user.linkedProviders, provider) !=
         m->session->user.linkedProviders.end();
}

void AuthService::RefreshCurrentUser(VoidCallback callback) {
  if (!m->config.IsConfigured() || !m->session) {
    if (callback) {
      callback(false, OnlineNotice{0, "not_authenticated",
                                   "Not signed in", 0});
    }
    return;
  }

  const uint64_t capturedEpoch = m->sessionEpoch;
  m->EnsureValidToken(
      [this, capturedEpoch, cb = std::move(callback)](
          bool ok, const std::string &token, OnlineNotice err) mutable {
        if (!ok || capturedEpoch != m->sessionEpoch) {
          if (cb) {
            cb(false, std::move(err));
          }
          return;
        }

        auto runGet = [this, capturedEpoch, cb = std::move(cb)](
                          const std::string &jwt, bool allowRetry401) mutable {
          HttpRequest req;
          req.method = HttpMethod::Get;
          req.url = m->BuildUrl("/auth/me");
          req.headers = {"Accept: application/json",
                         "Authorization: Bearer " + jwt};

          m->http.Enqueue(
              std::move(req),
              [this, capturedEpoch, cb = std::move(cb),
               allowRetry401](HttpResponse resp) mutable {
                if (capturedEpoch != m->sessionEpoch || !m->session) {
                  if (cb) {
                    cb(false, OnlineNotice{0, "cancelled",
                                           "Session changed during refresh",
                                           0});
                  }
                  return;
                }
                if (resp.statusCode == 401 && allowRetry401) {
                  m->EnsureValidToken(
                      [this, capturedEpoch, cb = std::move(cb)](
                          bool refreshOk, const std::string &newToken,
                          OnlineNotice refreshErr) mutable {
                        if (!refreshOk || capturedEpoch != m->sessionEpoch ||
                            !m->session) {
                          if (cb) {
                            cb(false, std::move(refreshErr));
                          }
                          return;
                        }
                        HttpRequest retryReq;
                        retryReq.method = HttpMethod::Get;
                        retryReq.url = m->BuildUrl("/auth/me");
                        retryReq.headers = {"Accept: application/json",
                                            "Authorization: Bearer " + newToken};
                        m->http.Enqueue(
                            std::move(retryReq),
                            [this, capturedEpoch, cb = std::move(cb)](
                                HttpResponse retryResp) {
                              if (capturedEpoch != m->sessionEpoch ||
                                  !m->session) {
                                if (cb) {
                                  cb(false,
                                     OnlineNotice{0, "cancelled",
                                                  "Session changed during refresh",
                                                  0});
                                }
                                return;
                              }
                              if (!retryResp.Is2xx()) {
                                if (cb) {
                                  cb(false, NoticeFromResponse(
                                                retryResp, "fetch_user_failed"));
                                }
                                return;
                              }
                              const auto json = nlohmann::json::parse(
                                  retryResp.body, nullptr, false);
                              UserInfo parsedUser;
                              if (!json.is_object() || !json.contains("user") ||
                                  !ParseUserJson(json["user"], parsedUser) ||
                                  parsedUser.id != m->session->user.id) {
                                if (cb) {
                                  cb(false,
                                     OnlineNotice{retryResp.statusCode,
                                                  "invalid_json",
                                                  "Malformed /auth/me payload",
                                                  0});
                                }
                                return;
                              }
                              const auto &cur = m->session->user;
                              if (cur.handle != parsedUser.handle ||
                                  cur.displayName != parsedUser.displayName ||
                                  cur.isGuest != parsedUser.isGuest ||
                                  cur.linkedProviders !=
                                      parsedUser.linkedProviders) {
                                m->session->user = std::move(parsedUser);
                                m->SaveSession(*m->session);
                              }
                              if (cb) {
                                cb(true,
                                   OnlineNotice{retryResp.statusCode, {}, {},
                                                0});
                              }
                            });
                      },
                      true);
                  return;
                }
                if (!resp.Is2xx()) {
                  if (cb) {
                    cb(false, NoticeFromResponse(resp, "fetch_user_failed"));
                  }
                  return;
                }
                const auto json =
                    nlohmann::json::parse(resp.body, nullptr, false);
                UserInfo parsedUser;
                if (!json.is_object() || !json.contains("user") ||
                    !ParseUserJson(json["user"], parsedUser) ||
                    parsedUser.id != m->session->user.id) {
                  if (cb) {
                    cb(false, OnlineNotice{resp.statusCode, "invalid_json",
                                           "Malformed /auth/me payload", 0});
                  }
                  return;
                }
                const auto &cur = m->session->user;
                if (cur.handle != parsedUser.handle ||
                    cur.displayName != parsedUser.displayName ||
                    cur.isGuest != parsedUser.isGuest ||
                    cur.linkedProviders != parsedUser.linkedProviders) {
                  m->session->user = std::move(parsedUser);
                  m->SaveSession(*m->session);
                }
                if (cb) {
                  cb(true, OnlineNotice{resp.statusCode, {}, {}, 0});
                }
              });
        };

        runGet(token, true);
      },
      false);
}

void AuthService::StartOAuth(OAuthProvider provider, AuthCallback callback,
                             PendingOAuthCallback pendingCallback) {
  if (!m->config.IsConfigured()) {
    if (callback) {
      callback(false, std::nullopt,
               OnlineNotice{0, "not_configured",
                            "Online endpoint is not configured", 0});
    }
    return;
  }

  m->CancelPendingFlow(true);
  const uint64_t flowId = ++m->nextFlowId;
  m->activeFlowId = flowId;
  m->pendingAuthCallback = std::move(callback);

  std::array<uint8_t, 32> verifierBytes{};
  if (!Platform::RandomBytes(verifierBytes)) {
    auto cb = std::move(m->pendingAuthCallback);
    m->pendingAuthCallback = {};
    if (cb) {
      cb(false, std::nullopt,
         OnlineNotice{0, "crypto_error", "Failed to generate PKCE entropy", 0});
    }
    return;
  }

  const std::string codeVerifier = Platform::Base64UrlEncode(verifierBytes);
  const auto challengeDigest = Platform::Sha256(codeVerifier);
  const std::string codeChallenge = Platform::Base64UrlEncode(challengeDigest);

  if (!m->loopbackServer.Bind()) {
    auto cb = std::move(m->pendingAuthCallback);
    m->pendingAuthCallback = {};
    if (cb) {
      cb(false, std::nullopt,
         OnlineNotice{0, "loopback_failed",
                      "Failed to bind loopback OAuth listener", 0});
    }
    return;
  }

  m->pendingCodeVerifier = codeVerifier;
  const std::string callbackUri = m->loopbackServer.RedirectUri();

  auto sendStart = [this, flowId, provider, codeChallenge, callbackUri,
                    pendingCb = std::move(pendingCallback)](
                       const std::string &bearerToken) mutable {
    if (flowId != m->activeFlowId) {
      return;
    }

    if (!m->session) {
      m->NotifyStatus(OnlineStatus::Connecting);
    }

    nlohmann::json body = {
        {"provider", std::string(ProviderSlug(provider))},
        {"code_challenge", codeChallenge},
        {"code_challenge_method", "S256"},
        {"callback_uri", callbackUri},
    };

    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = m->BuildUrl("/auth/oauth/start");
    req.headers = {"Content-Type: application/json", "Accept: application/json"};
    if (!bearerToken.empty()) {
      req.headers.push_back("Authorization: Bearer " + bearerToken);
    }
    req.body = body.dump();

    m->http.Enqueue(std::move(req), [this, flowId, provider,
                                     pendingCb = std::move(pendingCb)](
                                        HttpResponse resp) mutable {
      if (flowId != m->activeFlowId) {
        return;
      }

      if (!resp.Is2xx()) {
        m->StopOAuthWaitThread();
        auto cb = std::move(m->pendingAuthCallback);
        m->pendingAuthCallback = {};
        m->pendingCodeVerifier.clear();
        OnlineNotice notice = NoticeFromResponse(resp, "oauth_start_failed");
        m->NotifyErrorStatusFromNotice(notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      const auto json = nlohmann::json::parse(resp.body, nullptr, false);
      if (!json.is_object() || !json.contains("authorize_url") ||
          !json["authorize_url"].is_string() || !json.contains("state") ||
          !json["state"].is_string()) {
        m->StopOAuthWaitThread();
        auto cb = std::move(m->pendingAuthCallback);
        m->pendingAuthCallback = {};
        m->pendingCodeVerifier.clear();
        OnlineNotice notice{resp.statusCode, "invalid_json",
                            "Malformed /auth/oauth/start response", 0};
        m->NotifyStatus(OnlineStatus::Error, notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      OAuthPendingInfo pending;
      pending.provider = provider;
      pending.isDeviceFlow = false;
      pending.authorizeUrl = json["authorize_url"].get<std::string>();
      pending.state = json["state"].get<std::string>();
      const int64_t expiresInSec =
          (json.contains("expires_in") && json["expires_in"].is_number_integer())
              ? json["expires_in"].get<int64_t>()
              : 300LL;
      pending.expiresAtMs = CurrentUnixMs() + expiresInSec * 1000LL;

      if (!Platform::IsAllowedExternalUrl(pending.authorizeUrl,
                                          m->config.allowInsecureLoopbackHttp)) {
        m->StopOAuthWaitThread();
        auto cb = std::move(m->pendingAuthCallback);
        m->pendingAuthCallback = {};
        m->pendingCodeVerifier.clear();
        OnlineNotice notice{0, "insecure_url",
                            "Rejected unsafe OAuth authorize_url", 0};
        m->NotifyStatus(OnlineStatus::Error, notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      if (!m->loopbackServer.BeginAccept(pending.state)) {
        m->StopOAuthWaitThread();
        auto cb = std::move(m->pendingAuthCallback);
        m->pendingAuthCallback = {};
        m->pendingCodeVerifier.clear();
        OnlineNotice notice{0, "invalid_state",
                            "Rejected invalid OAuth state from server", 0};
        m->NotifyStatus(OnlineStatus::Error, notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      m->pendingOAuth = pending;
      if (pendingCb) {
        pendingCb(pending);
      }

      const int waitTimeoutSec = std::max(1, m->options.oauthLoopbackTimeoutSec);
      m->oauthWaitThread = std::jthread([this, flowId, waitTimeoutSec](
                                            std::stop_token st) {
        Platform::LoopbackCallbackResult res = m->loopbackServer.WaitForCallback(
            std::chrono::seconds(waitTimeoutSec));
        if (st.stop_requested()) {
          return;
        }
        m->PostMainTask([this, flowId, res = std::move(res)]() mutable {
          if (flowId != m->activeFlowId) {
            return;
          }
          if (res.cancelled) {
            m->CancelPendingFlow(true);
            return;
          }
          if (res.timedOut) {
            auto cb = std::move(m->pendingAuthCallback);
            m->pendingAuthCallback = {};
            m->pendingOAuth.reset();
            m->pendingCodeVerifier.clear();
            m->StopOAuthWaitThread();
            OnlineNotice notice{0, "oauth_timeout",
                                "OAuth browser sign-in timed out", 0};
            m->NotifyStatus(
                m->session ? OnlineStatus::Authenticated : OnlineStatus::Offline,
                notice);
            if (cb) {
              cb(false, std::nullopt, std::move(notice));
            }
            return;
          }
          if (!res.ok || res.code.empty()) {
            auto cb = std::move(m->pendingAuthCallback);
            m->pendingAuthCallback = {};
            m->pendingOAuth.reset();
            m->pendingCodeVerifier.clear();
            m->StopOAuthWaitThread();
            OnlineNotice notice{
                400,
                res.error.empty() ? "oauth_denied" : res.error,
                res.errorDescription.empty() ? "OAuth sign-in failed"
                                             : res.errorDescription,
                0};
            m->NotifyStatus(OnlineStatus::Error, notice);
            if (cb) {
              cb(false, std::nullopt, std::move(notice));
            }
            return;
          }
          std::string verifier = std::move(m->pendingCodeVerifier);
          m->EnqueueExchangeCode(flowId, std::move(res.code),
                                 std::move(verifier));
        });
      });

      if (!m->browserLauncher(pending.authorizeUrl)) {
        m->StopOAuthWaitThread();
        auto cb = std::move(m->pendingAuthCallback);
        m->pendingAuthCallback = {};
        m->pendingOAuth.reset();
        m->pendingCodeVerifier.clear();
        OnlineNotice notice{0, "browser_open_failed",
                            "Failed to open system browser for sign-in", 0};
        m->NotifyStatus(OnlineStatus::Error, notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
      }
    });
  };

  if (m->session) {
    m->EnsureValidToken(
        [this, flowId, sendStart = std::move(sendStart)](
            bool ok, const std::string &token, OnlineNotice err) mutable {
          if (flowId != m->activeFlowId) {
            return;
          }
          if (!ok) {
            m->StopOAuthWaitThread();
            auto cb = std::move(m->pendingAuthCallback);
            m->pendingAuthCallback = {};
            m->pendingCodeVerifier.clear();
            if (cb) {
              cb(false, std::nullopt, std::move(err));
            }
            return;
          }
          sendStart(token);
        },
        false);
  } else {
    sendStart(std::string{});
  }
}

void AuthService::StartDeviceOAuth(OAuthProvider provider,
                                   PendingOAuthCallback pendingCallback,
                                   AuthCallback callback) {
  if (!m->config.IsConfigured()) {
    if (callback) {
      callback(false, std::nullopt,
               OnlineNotice{0, "not_configured",
                            "Online endpoint is not configured", 0});
    }
    return;
  }

  m->CancelPendingFlow(true);
  const uint64_t flowId = ++m->nextFlowId;
  m->activeFlowId = flowId;
  m->pendingAuthCallback = std::move(callback);

  auto sendStart = [this, flowId, provider,
                    pendingCb = std::move(pendingCallback)](
                       const std::string &bearerToken) mutable {
    if (flowId != m->activeFlowId) {
      return;
    }

    if (!m->session) {
      m->NotifyStatus(OnlineStatus::Connecting);
    }

    nlohmann::json body = {{"provider", std::string(ProviderSlug(provider))}};
    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = m->BuildUrl("/auth/device/start");
    req.headers = {"Content-Type: application/json", "Accept: application/json"};
    if (!bearerToken.empty()) {
      req.headers.push_back("Authorization: Bearer " + bearerToken);
    }
    req.body = body.dump();

    m->http.Enqueue(std::move(req), [this, flowId, provider,
                                     pendingCb = std::move(pendingCb)](
                                        HttpResponse resp) mutable {
      if (flowId != m->activeFlowId) {
        return;
      }

      if (!resp.Is2xx()) {
        auto cb = std::move(m->pendingAuthCallback);
        m->pendingAuthCallback = {};
        OnlineNotice notice = NoticeFromResponse(resp, "device_start_failed");
        m->NotifyErrorStatusFromNotice(notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      const auto json = nlohmann::json::parse(resp.body, nullptr, false);
      if (!json.is_object() || !json.contains("device_code") ||
          !json["device_code"].is_string() || !json.contains("user_code") ||
          !json["user_code"].is_string() ||
          !json.contains("verification_uri") ||
          !json["verification_uri"].is_string() ||
          json["verification_uri"] != m->BuildUrl("/auth/device/verify") ||
          json["device_code"].get_ref<const std::string &>().empty() ||
          json["user_code"].get_ref<const std::string &>().empty()) {
        auto cb = std::move(m->pendingAuthCallback);
        m->pendingAuthCallback = {};
        OnlineNotice notice{resp.statusCode, "invalid_json",
                            "Malformed /auth/device/start response", 0};
        m->NotifyStatus(OnlineStatus::Error, notice);
        if (cb) {
          cb(false, std::nullopt, std::move(notice));
        }
        return;
      }

      m->pendingDeviceCode = json["device_code"].get<std::string>();
      const int serverIntervalSec =
          (json.contains("interval") && json["interval"].is_number_integer())
              ? std::clamp(json["interval"].get<int>(), 1, 600)
              : 5;
      m->devicePollIntervalMs =
          m->options.devicePollIntervalOverrideMs > 0
              ? m->options.devicePollIntervalOverrideMs
              : serverIntervalSec * 1000;

      const int64_t expiresInSec =
          (json.contains("expires_in") && json["expires_in"].is_number_integer())
              ? std::clamp<int64_t>(json["expires_in"].get<int64_t>(), 0, 600)
              : 600LL;

      OAuthPendingInfo pending;
      pending.provider = provider;
      pending.isDeviceFlow = true;
      pending.userCode = json["user_code"].get<std::string>();
      pending.verificationUri = json["verification_uri"].get<std::string>();
      pending.expiresAtMs = CurrentUnixMs() + expiresInSec * 1000LL;
      pending.pollIntervalSec = serverIntervalSec;
      m->pendingOAuth = pending;
      m->nextDevicePollAt =
          SteadyClock::now() + std::chrono::milliseconds(m->devicePollIntervalMs);

      if (pendingCb) {
        pendingCb(pending);
      }
    });
  };

  if (m->session) {
    m->EnsureValidToken(
        [this, flowId, sendStart = std::move(sendStart)](
            bool ok, const std::string &token, OnlineNotice err) mutable {
          if (flowId != m->activeFlowId) {
            return;
          }
          if (!ok) {
            auto cb = std::move(m->pendingAuthCallback);
            m->pendingAuthCallback = {};
            if (cb) {
              cb(false, std::nullopt, std::move(err));
            }
            return;
          }
          sendStart(token);
        },
        false);
  } else {
    sendStart(std::string{});
  }
}

void AuthService::CancelPendingAuth() {
  const bool hadPending =
      m->pendingOAuth.has_value() || m->pendingAuthCallback != nullptr;
  m->CancelPendingFlow(true);
  if (hadPending) {
    m->NotifyStatus(m->session ? OnlineStatus::Authenticated
                               : OnlineStatus::Offline);
  }
}

void AuthService::EnsureValidToken(TokenCallback callback, bool forceRefresh) {
  m->EnsureValidToken(std::move(callback), forceRefresh);
}

void AuthService::RefreshNow(TokenCallback callback) {
  m->EnsureValidToken(std::move(callback), true);
}

void AuthService::ListDevices(DevicesCallback callback) {
  m->EnsureValidToken(
      [this, cb = std::move(callback)](bool ok, const std::string &token,
                                       OnlineNotice err) mutable {
        if (!ok) {
          if (cb) {
            cb(false, {}, std::move(err));
          }
          return;
        }

        auto runGet = [this, cb = std::move(cb)](const std::string &jwt,
                                                 bool allowRetry401) mutable {
          HttpRequest req;
          req.method = HttpMethod::Get;
          req.url = m->BuildUrl("/auth/devices");
          req.headers = {"Accept: application/json",
                         "Authorization: Bearer " + jwt};

          m->http.Enqueue(
              std::move(req),
              [this, cb = std::move(cb), allowRetry401](
                  HttpResponse resp) mutable {
                if (resp.statusCode == 401 && allowRetry401 && m->session) {
                  m->EnsureValidToken(
                      [this, cb = std::move(cb)](
                          bool refreshOk, const std::string &newToken,
                          OnlineNotice refreshErr) mutable {
                        if (!refreshOk) {
                          if (cb) {
                            cb(false, {}, std::move(refreshErr));
                          }
                          return;
                        }
                        HttpRequest retryReq;
                        retryReq.method = HttpMethod::Get;
                        retryReq.url = m->BuildUrl("/auth/devices");
                        retryReq.headers = {"Accept: application/json",
                                            "Authorization: Bearer " + newToken};
                        m->http.Enqueue(
                            std::move(retryReq),
                            [this, cb = std::move(cb)](HttpResponse retryResp) {
                              if (!retryResp.Is2xx()) {
                                OnlineNotice n = NoticeFromResponse(
                                    retryResp, "list_devices_failed");
                                m->NotifyErrorStatusFromNotice(n);
                                if (cb) {
                                  cb(false, {}, std::move(n));
                                }
                                return;
                              }
                              const auto json = nlohmann::json::parse(
                                  retryResp.body, nullptr, false);
                              if (!json.is_object() ||
                                  !json.contains("devices") ||
                                  !json["devices"].is_array()) {
                                OnlineNotice n{retryResp.statusCode,
                                               "invalid_json",
                                               "Malformed /auth/devices payload",
                                               0};
                                if (cb) {
                                  cb(false, {}, std::move(n));
                                }
                                return;
                              }
                              std::vector<DeviceInfo> out;
                              for (const auto &item : json["devices"]) {
                                if (!item.is_object()) {
                                  continue;
                                }
                                DeviceInfo d;
                                if (item.contains("id") &&
                                    item["id"].is_string()) {
                                  d.id = item["id"].get<std::string>();
                                }
                                if (item.contains("device_name") &&
                                    item["device_name"].is_string()) {
                                  d.deviceName =
                                      item["device_name"].get<std::string>();
                                }
                                if (item.contains("platform") &&
                                    item["platform"].is_string()) {
                                  d.platform =
                                      item["platform"].get<std::string>();
                                }
                                if (item.contains("last_seen_at") &&
                                    item["last_seen_at"].is_number_integer()) {
                                  d.lastSeenAtMs =
                                      item["last_seen_at"].get<int64_t>();
                                }
                                if (item.contains("revoked_at") &&
                                    item["revoked_at"].is_number_integer()) {
                                  d.revokedAtMs =
                                      item["revoked_at"].get<int64_t>();
                                }
                                if (item.contains("is_current") &&
                                    item["is_current"].is_boolean()) {
                                  d.isCurrent = item["is_current"].get<bool>();
                                }
                                if (!d.id.empty()) {
                                  out.push_back(std::move(d));
                                }
                              }
                              if (cb) {
                                cb(true, std::move(out),
                                   OnlineNotice{retryResp.statusCode, {}, {}, 0});
                              }
                            });
                      },
                      true);
                  return;
                }

                if (!resp.Is2xx()) {
                  OnlineNotice n =
                      NoticeFromResponse(resp, "list_devices_failed");
                  m->NotifyErrorStatusFromNotice(n);
                  if (cb) {
                    cb(false, {}, std::move(n));
                  }
                  return;
                }

                const auto json =
                    nlohmann::json::parse(resp.body, nullptr, false);
                if (!json.is_object() || !json.contains("devices") ||
                    !json["devices"].is_array()) {
                  OnlineNotice n{resp.statusCode, "invalid_json",
                                 "Malformed /auth/devices payload", 0};
                  if (cb) {
                    cb(false, {}, std::move(n));
                  }
                  return;
                }

                std::vector<DeviceInfo> out;
                for (const auto &item : json["devices"]) {
                  if (!item.is_object()) {
                    continue;
                  }
                  DeviceInfo d;
                  if (item.contains("id") && item["id"].is_string()) {
                    d.id = item["id"].get<std::string>();
                  }
                  if (item.contains("device_name") &&
                      item["device_name"].is_string()) {
                    d.deviceName = item["device_name"].get<std::string>();
                  }
                  if (item.contains("platform") &&
                      item["platform"].is_string()) {
                    d.platform = item["platform"].get<std::string>();
                  }
                  if (item.contains("last_seen_at") &&
                      item["last_seen_at"].is_number_integer()) {
                    d.lastSeenAtMs = item["last_seen_at"].get<int64_t>();
                  }
                  if (item.contains("revoked_at") &&
                      item["revoked_at"].is_number_integer()) {
                    d.revokedAtMs = item["revoked_at"].get<int64_t>();
                  }
                  if (item.contains("is_current") &&
                      item["is_current"].is_boolean()) {
                    d.isCurrent = item["is_current"].get<bool>();
                  }
                  if (!d.id.empty()) {
                    out.push_back(std::move(d));
                  }
                }
                if (cb) {
                  cb(true, std::move(out),
                     OnlineNotice{resp.statusCode, {}, {}, 0});
                }
              });
        };

        runGet(token, true);
      },
      false);
}

void AuthService::RevokeDevice(std::string deviceId, VoidCallback callback) {
  if (deviceId.empty()) {
    if (callback) {
      callback(false,
               OnlineNotice{400, "invalid_device_id",
                            "Device ID must not be empty", 0});
    }
    return;
  }

  m->EnsureValidToken(
      [this, deviceId = std::move(deviceId),
       cb = std::move(callback)](bool ok, const std::string &token,
                                 OnlineNotice err) mutable {
        if (!ok) {
          if (cb) {
            cb(false, std::move(err));
          }
          return;
        }

        HttpRequest req;
        req.method = HttpMethod::Delete;
        req.url = m->BuildUrl("/auth/devices/" + PercentEncode(deviceId));
        req.headers = {"Accept: application/json",
                       "Authorization: Bearer " + token};

        const uint64_t capturedEpoch = m->sessionEpoch;
        m->http.Enqueue(
            std::move(req),
            [this, capturedEpoch, deviceId, cb = std::move(cb)](
                HttpResponse resp) {
              if (capturedEpoch != m->sessionEpoch) {
                if (cb) {
                  cb(false, OnlineNotice{0, "cancelled",
                                         "Session changed during device revocation",
                                         0});
                }
                return;
              }
              if (!resp.Is2xx()) {
                OnlineNotice n =
                    NoticeFromResponse(resp, "revoke_device_failed");
                m->NotifyErrorStatusFromNotice(n);
                if (cb) {
                  cb(false, std::move(n));
                }
                return;
              }
              if (m->session && m->session->device.id == deviceId) {
                m->ClearLocalSession(OnlineStatus::Offline);
              }
              if (cb) {
                cb(true, OnlineNotice{resp.statusCode, {}, {}, 0});
              }
            });
      },
      false);
}

void AuthService::SignOut(VoidCallback callback) {
  m->CancelPendingFlow(false);
  std::string accessToken;
  if (m->session) {
    accessToken = m->session->accessToken;
  }
  m->ClearLocalSession(OnlineStatus::Offline);

  if (!m->config.IsConfigured() || accessToken.empty()) {
    if (callback) {
      callback(true, OnlineNotice{200, {}, {}, 0});
    }
    return;
  }

  HttpRequest req;
  req.method = HttpMethod::Post;
  req.url = m->BuildUrl("/auth/logout");
  req.headers = {"Accept: application/json",
                 "Authorization: Bearer " + accessToken};
  req.body = "{}";
  req.maxRetries = 1;

  m->http.Enqueue(std::move(req),
                  [cb = std::move(callback)](HttpResponse resp) {
                    if (cb) {
                      // Local session is already cleared; sign-out succeeds offline-first.
                      cb(true, OnlineNotice{resp.statusCode, {}, {}, 0});
                    }
                  });
}

void AuthService::DeleteAccount(VoidCallback callback) {
  m->EnsureValidToken(
      [this, cb = std::move(callback)](bool ok, const std::string &token,
                                       OnlineNotice err) mutable {
        if (!ok) {
          if (cb) {
            cb(false, std::move(err));
          }
          return;
        }

        HttpRequest req;
        req.method = HttpMethod::Delete;
        req.url = m->BuildUrl("/auth/account");
        req.headers = {"Accept: application/json",
                       "Authorization: Bearer " + token};
        req.maxRetries = 0;

        const uint64_t capturedEpoch = m->sessionEpoch;
        m->http.Enqueue(std::move(req),
                        [this, capturedEpoch, cb = std::move(cb)](
                            HttpResponse resp) {
                          if (capturedEpoch != m->sessionEpoch) {
                            if (cb) {
                              cb(false,
                                 OnlineNotice{
                                     0, "cancelled",
                                     "Session changed during account deletion",
                                     0});
                            }
                            return;
                          }
                          if (!resp.Is2xx()) {
                            OnlineNotice n = NoticeFromResponse(
                                resp, "delete_account_failed");
                            m->NotifyErrorStatusFromNotice(n);
                            if (cb) {
                              cb(false, std::move(n));
                            }
                            return;
                          }
                          m->CancelPendingFlow(false);
                          m->ClearLocalSession(OnlineStatus::Offline);
                          if (cb) {
                            cb(true, OnlineNotice{resp.statusCode, {}, {}, 0});
                          }
                        });
      },
      false);
}

bool AuthService::IsAuthenticated() const noexcept {
  return m->session.has_value() && m->session->HasAccessToken();
}

std::optional<AuthSession> AuthService::CurrentSession() const {
  return m->session;
}

std::optional<UserInfo> AuthService::CurrentUser() const {
  if (!m->session) {
    return std::nullopt;
  }
  return m->session->user;
}

std::optional<DeviceInfo> AuthService::CurrentDevice() const {
  if (!m->session) {
    return std::nullopt;
  }
  return m->session->device;
}

std::optional<OAuthPendingInfo> AuthService::PendingOAuth() const {
  return m->pendingOAuth;
}

void AuthService::DebugExpireAccessTokenForTesting() {
  if (m->session) {
    m->session->accessExpiresAtMs = CurrentUnixMs() - 10'000LL;
  }
}

} // namespace Online
