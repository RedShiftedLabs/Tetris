#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace Online {

enum class OnlineStatus {
  Offline,
  Connecting,
  Authenticated,
  Syncing,
  Error,
  QuotaShed
};

[[nodiscard]] constexpr std::string_view
ToString(OnlineStatus status) noexcept {
  switch (status) {
  case OnlineStatus::Offline:
    return "Offline";
  case OnlineStatus::Connecting:
    return "Connecting";
  case OnlineStatus::Authenticated:
    return "Authenticated";
  case OnlineStatus::Syncing:
    return "Syncing";
  case OnlineStatus::Error:
    return "Error";
  case OnlineStatus::QuotaShed:
    return "QuotaShed";
  }
  return "Offline";
}

enum class OAuthProvider { Google, GitHub, Discord };

[[nodiscard]] constexpr std::string_view
ProviderSlug(OAuthProvider provider) noexcept {
  switch (provider) {
  case OAuthProvider::Google:
    return "google";
  case OAuthProvider::GitHub:
    return "github";
  case OAuthProvider::Discord:
    return "discord";
  }
  return "google";
}

[[nodiscard]] constexpr std::string_view
ProviderDisplayName(OAuthProvider provider) noexcept {
  switch (provider) {
  case OAuthProvider::Google:
    return "Google";
  case OAuthProvider::GitHub:
    return "GitHub";
  case OAuthProvider::Discord:
    return "Discord";
  }
  return "Google";
}

[[nodiscard]] inline std::optional<OAuthProvider>
ParseProvider(std::string_view slug) noexcept {
  if (slug == "google") {
    return OAuthProvider::Google;
  }
  if (slug == "github") {
    return OAuthProvider::GitHub;
  }
  if (slug == "discord") {
    return OAuthProvider::Discord;
  }
  return std::nullopt;
}

struct UserInfo {
  std::string id;
  std::string handle;
  std::string displayName;
  bool isGuest = true;
};

struct DeviceInfo {
  std::string id;
  std::string deviceName;
  std::string platform;
  int64_t lastSeenAtMs = 0;
  std::optional<int64_t> revokedAtMs;
  bool isCurrent = false;
};

struct AuthSession {
  std::string accessToken;
  int64_t accessExpiresAtMs = 0;
  std::string refreshToken;
  UserInfo user;
  DeviceInfo device;

  [[nodiscard]] bool HasAccessToken() const noexcept {
    return !accessToken.empty();
  }

  [[nodiscard]] bool HasRefreshToken() const noexcept {
    return !refreshToken.empty();
  }

  [[nodiscard]] bool
  IsAccessExpiringSoon(int64_t nowMs,
                       int64_t leewayMs = 60'000) const noexcept {
    if (accessToken.empty() || accessExpiresAtMs <= 0) {
      return true;
    }
    return nowMs + leewayMs >= accessExpiresAtMs;
  }
};

struct OAuthPendingInfo {
  OAuthProvider provider = OAuthProvider::Google;
  bool isDeviceFlow = false;
  std::string state;
  std::string authorizeUrl;
  std::string userCode;
  std::string verificationUri;
  int64_t expiresAtMs = 0;
  int pollIntervalSec = 5;
};

struct OnlineNotice {
  int statusCode = 0;
  std::string errorCode;
  std::string message;
  int retryAfterSec = 0;

  [[nodiscard]] bool Ok() const noexcept {
    return errorCode.empty() && statusCode >= 200 && statusCode < 300;
  }

  [[nodiscard]] bool IsQuotaShed() const noexcept {
    return statusCode == 503 && errorCode == "quota_shed";
  }

  [[nodiscard]] bool IsAuthFailure() const noexcept {
    return statusCode == 401;
  }
};

struct OnlineConfig {
  std::string baseUrl;
  bool allowInsecureLoopbackHttp = false;
  std::string deviceName;
  std::string platformName;
  int maxRetries = 3;
  int connectTimeoutMs = 5000;
  int defaultTimeoutMs = 15000;
  int binaryTimeoutMs = 30000;

  [[nodiscard]] bool IsConfigured() const noexcept { return !baseUrl.empty(); }
};

[[nodiscard]] inline int64_t CurrentUnixMs() noexcept {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

[[nodiscard]] inline std::string DefaultPlatformName() {
#if defined(__APPLE__)
  return "macos";
#elif defined(_WIN32)
  return "windows";
#elif defined(__linux__)
  return "linux";
#else
  return "desktop";
#endif
}

[[nodiscard]] inline std::string DefaultDeviceName() {
#if defined(__APPLE__)
  return "Mac Client";
#elif defined(_WIN32)
  return "Windows Client";
#elif defined(__linux__)
  return "Linux Client";
#else
  return "Desktop Client";
#endif
}

[[nodiscard]] inline OnlineConfig LoadOnlineConfigFromEnv() {
  OnlineConfig cfg;
  cfg.platformName = DefaultPlatformName();
  cfg.deviceName = DefaultDeviceName();

  if (const char *envUrl = std::getenv("TETRIS_ONLINE_URL")) {
    cfg.baseUrl = envUrl;
    while (!cfg.baseUrl.empty() && cfg.baseUrl.back() == '/') {
      cfg.baseUrl.pop_back();
    }
  }

#ifdef TETRIS_ALLOW_LOCALHOST_OAUTH
  cfg.allowInsecureLoopbackHttp = true;
#else
  if (const char *allowLoopback =
          std::getenv("TETRIS_ALLOW_INSECURE_LOOPBACK_HTTP")) {
    const std::string_view v(allowLoopback);
    if (v == "1" || v == "true" || v == "TRUE") {
      cfg.allowInsecureLoopbackHttp = true;
    }
  }
#endif

  return cfg;
}

} // namespace Online
