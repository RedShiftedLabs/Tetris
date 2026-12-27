#pragma once

#include "GameMode.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
    std::vector<OAuthProvider> linkedProviders;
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

  struct SyncSlotMeta {
    std::string slotKey;
    uint64_t revision = 0;
    std::string sha256;
    uint64_t sizeBytes = 0;
    int64_t updatedAtMs = 0;
    std::string updatedDeviceId;
  };

  struct CloudManifest {
    std::vector<SyncSlotMeta> slots;
    uint64_t usedBytes = 0;
    uint64_t maxBytes = 26214400;
    int64_t eventsCursorMs = 0;
    int64_t serverTimeMs = 0;
  };

  struct SyncEventRecord {
    std::string eventId;
    std::string kind;
    std::string payloadJson;
    int64_t createdAtMs = 0;
  };

  struct SyncCheckpointSummary {
    GameMode mode = GameMode::Marathon;
    int score = 0;
    int lines = 0;
    int level = 1;
    int elapsedMs = 0;
    int64_t savedUnixMs = 0;
    std::string sha256;
  };

  struct SyncConflict {
    std::string slotKey;
    SyncCheckpointSummary local;
    SyncCheckpointSummary remote;
    uint64_t remoteRevision = 0;
    std::string remoteSha256;
    std::vector<uint8_t> localBytes;
    std::vector<uint8_t> remoteBytes;
  };

  enum class ConflictResolution { KeepLocal, UseCloud, KeepBoth };

  enum class SyncPhase { Idle, Syncing, Synced, Conflict, Offline, Error, QuotaShed };

  struct SyncStatusSummary {
    SyncPhase phase = SyncPhase::Idle;
    bool syncing = false;
    int64_t lastSyncUnixMs = 0;
    size_t pendingOutboxCount = 0;
    size_t pendingUploadCount = 0;
    size_t conflictCount = 0;
    std::optional<OnlineNotice> lastNotice;
  };

  enum class LeaderboardScope { Global, Friends };

  [[nodiscard]] constexpr std::string_view
  ScopeSlug(LeaderboardScope scope) noexcept {
    switch (scope) {
      case LeaderboardScope::Global:
        return "global";
      case LeaderboardScope::Friends:
        return "friends";
    }
    return "global";
  }

  enum class LeaderboardPeriod { Daily, Weekly, Seasonal, AllTime };

  [[nodiscard]] constexpr std::string_view
  PeriodSlug(LeaderboardPeriod period) noexcept {
    switch (period) {
      case LeaderboardPeriod::Daily:
        return "daily";
      case LeaderboardPeriod::Weekly:
        return "weekly";
      case LeaderboardPeriod::Seasonal:
        return "seasonal";
      case LeaderboardPeriod::AllTime:
        return "all_time";
    }
    return "all_time";
  }

  [[nodiscard]] inline std::optional<LeaderboardPeriod>
  ParseLeaderboardPeriod(std::string_view slug) noexcept {
    if (slug == "daily") {
      return LeaderboardPeriod::Daily;
    }
    if (slug == "weekly") {
      return LeaderboardPeriod::Weekly;
    }
    if (slug == "seasonal") {
      return LeaderboardPeriod::Seasonal;
    }
    if (slug == "all_time") {
      return LeaderboardPeriod::AllTime;
    }
    return std::nullopt;
  }

  struct LeaderboardQuery {
    LeaderboardScope scope = LeaderboardScope::Global;
    LeaderboardPeriod period = LeaderboardPeriod::AllTime;
    std::string periodKey;
    GameMode mode = GameMode::Marathon;
    uint32_t subKey = 0;
    int difficulty = 0;
    int ruleset = 0;
    int gameVersion = 1;
    int limit = 25;
    int offset = 0;
  };

  struct LeaderboardEntry {
    int rank = 0;
    std::string entryId;
    std::string userId;
    std::string handle;
    std::string displayName;
    std::string playerName;
    int score = 0;
    int lines = 0;
    int level = 1;
    int startLevel = 1;
    int durationMs = 0;
    std::string replayId;
    std::string replaySha256;
    int64_t createdAtMs = 0;
  };

  struct LeaderboardPage {
    LeaderboardScope scope = LeaderboardScope::Global;
    LeaderboardPeriod period = LeaderboardPeriod::AllTime;
    std::string periodKey;
    GameMode mode = GameMode::Marathon;
    uint32_t subKey = 0;
    int totalCount = 0;
    int limit = 25;
    int offset = 0;
    std::vector<LeaderboardEntry> entries;
    std::optional<LeaderboardEntry> myBest;
    std::optional<int> myRank;
    bool fromCache = false;
  };

  struct DailyChallengeInfo {
    std::string dayKey;
    uint32_t yyyymmdd = 0;
    uint32_t seed = 0;
    int ruleset = 0;
    int64_t startsAtMs = 0;
    int64_t endsAtMs = 0;
    bool isFallback = false;
  };

  struct ReplaySubmitResult {
    bool accepted = false;
    bool duplicate = false;
    std::string replayId;
    std::string replaySha256;
    int score = 0;
    int lines = 0;
    int level = 1;
    int durationMs = 0;
    bool pbDaily = false;
    bool pbWeekly = false;
    bool pbSeasonal = false;
    bool pbAllTime = false;
    std::optional<int> rankAllTime;
    std::optional<int> rankDaily;
  };

  inline constexpr char kGuestServer[] =
      "https://tetris-online-backend-staging.redshiftedlabs.workers.dev";

  struct OnlineConfig {
    std::string baseUrl;
    bool allowInsecureLoopbackHttp = false;
    std::string deviceName;
    std::string platformName;
    std::filesystem::path saveDir;
    int maxRetries = 3;
    int connectTimeoutMs = 5000;
    int defaultTimeoutMs = 15000;
    int binaryTimeoutMs = 30000;

    [[nodiscard]] bool IsConfigured() const noexcept {
      return !baseUrl.empty();
    }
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

    // An explicit empty override still allows fully offline launches.
    cfg.baseUrl = kGuestServer;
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
