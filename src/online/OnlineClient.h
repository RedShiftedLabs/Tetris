#pragma once

#include "AuthService.h"
#include "CredentialStore.h"
#include "FriendsService.h"
#include "HttpClient.h"
#include "LeaderboardService.h"
#include "MultiplayerService.h"
#include "OnlineTypes.h"
#include "ReplayService.h"
#include "SyncEngine.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Online {

class OnlineClient {
public:
  explicit OnlineClient(
      OnlineConfig config = LoadOnlineConfigFromEnv(),
      std::unique_ptr<Platform::ICredentialStore> credentialStore = nullptr,
      AuthService::Options authOptions = {});
  OnlineClient(OnlineConfig config,
               std::unique_ptr<Platform::ICredentialStore> credentialStore,
               AuthService::Options authOptions,
               SyncEngine::Options syncOptions);
  ~OnlineClient();

  OnlineClient(const OnlineClient &) = delete;
  OnlineClient &operator=(const OnlineClient &) = delete;

  // Main-thread frame pump (< 0.05 ms when idle).
  void DrainCallbacks();

  // Clean shutdown (< 50 ms even with stalled HTTP transfers).
  void Shutdown();

  // Non-blocking state snapshots for UI & gameplay threads (main-thread read).
  [[nodiscard]] OnlineStatus Status() const noexcept;
  [[nodiscard]] bool IsConfigured() const noexcept;
  [[nodiscard]] bool IsAuthenticated() const noexcept;
  [[nodiscard]] std::optional<UserInfo> CurrentUser() const;
  [[nodiscard]] std::optional<DeviceInfo> CurrentDevice() const;
  [[nodiscard]] std::optional<AuthSession> CurrentSession() const;
  [[nodiscard]] std::optional<OAuthPendingInfo> PendingOAuth() const;
  [[nodiscard]] bool IsReducedSecurityCredentialStore() const noexcept;
  [[nodiscard]] std::optional<OnlineNotice> LastError() const;
  [[nodiscard]] int QuotaRetryAfterSec() const noexcept;
  [[nodiscard]] const OnlineConfig &Config() const noexcept;
  void ClearError();

  [[nodiscard]] AuthService &Auth() noexcept;
  [[nodiscard]] const AuthService &Auth() const noexcept;
  [[nodiscard]] SyncEngine &Sync() noexcept;
  [[nodiscard]] const SyncEngine &Sync() const noexcept;
  [[nodiscard]] LeaderboardService &Leaderboards() noexcept;
  [[nodiscard]] const LeaderboardService &Leaderboards() const noexcept;
  [[nodiscard]] ReplayService &Replays() noexcept;
  [[nodiscard]] const ReplayService &Replays() const noexcept;
  [[nodiscard]] MultiplayerService &Multiplayer() noexcept;
  [[nodiscard]] const MultiplayerService &Multiplayer() const noexcept;
  [[nodiscard]] FriendsService &Friends() noexcept;
  [[nodiscard]] const FriendsService &Friends() const noexcept;
  [[nodiscard]] HttpClient &Http() noexcept;
  [[nodiscard]] Platform::ICredentialStore &Credentials() noexcept;

  // Sync status & conflict helpers for UI / Application.
  [[nodiscard]] SyncStatusSummary SyncStatus() const;
  [[nodiscard]] int64_t LastSyncUnixMs() const noexcept;
  [[nodiscard]] std::vector<SyncConflict> PendingConflicts() const;
  void ResolveConflict(std::string_view slotKey,
                       ConflictResolution resolution,
                       SyncEngine::SyncCompleteFn onComplete = {});
  void QueueStatsEvent(const Statistics &delta, bool immediateFlush = false);
  void RequestSyncNow(SyncEngine::SyncCompleteFn onComplete = {});

private:
  OnlineConfig m_config;
  std::unique_ptr<Platform::ICredentialStore> m_credentialStore;
  std::unique_ptr<HttpClient> m_httpClient;
  std::unique_ptr<AuthService> m_authService;
  std::unique_ptr<SyncEngine> m_syncEngine;
  std::unique_ptr<LeaderboardService> m_leaderboardService;
  std::unique_ptr<ReplayService> m_replayService;
  std::unique_ptr<MultiplayerService> m_multiplayerService;
  std::unique_ptr<FriendsService> m_friendsService;

  std::string m_lastAuthUserId;
  OnlineStatus m_status = OnlineStatus::Offline;
  std::optional<OnlineNotice> m_lastError;
  int m_quotaRetryAfterSec = 0;
  bool m_shutDown = false;
};

} // namespace Online
