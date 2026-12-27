#include "OnlineClient.h"
#include "Paths.h"

#include <utility>

namespace Online {

OnlineClient::OnlineClient(
    OnlineConfig config,
    std::unique_ptr<Platform::ICredentialStore> credentialStore,
    AuthService::Options authOptions)
    : OnlineClient(std::move(config), std::move(credentialStore), authOptions,
                   SyncEngine::Options{}) {}

OnlineClient::OnlineClient(
    OnlineConfig config,
    std::unique_ptr<Platform::ICredentialStore> credentialStore,
    AuthService::Options authOptions, SyncEngine::Options syncOptions)
    : m_config(std::move(config)),
      m_credentialStore(std::move(credentialStore)) {
  const std::filesystem::path resolvedSaveDir =
      m_config.saveDir.empty() ? Paths::SaveDir() : m_config.saveDir;
  if (!m_credentialStore) {
    std::optional<std::filesystem::path> fallbackDir;
    if (!resolvedSaveDir.empty()) {
      fallbackDir = resolvedSaveDir;
    }
    m_credentialStore = Platform::CreatePlatformCredentialStore(fallbackDir);
  }

  HttpClient::Options httpOpts;
  httpOpts.allowInsecureLoopbackHttp = m_config.allowInsecureLoopbackHttp;
  httpOpts.maxRetries = m_config.maxRetries;
  httpOpts.connectTimeoutMs = m_config.connectTimeoutMs;
  httpOpts.defaultTimeoutMs = m_config.defaultTimeoutMs;
  httpOpts.binaryTimeoutMs = m_config.binaryTimeoutMs;
  m_httpClient = std::make_unique<HttpClient>(httpOpts);

  m_authService = std::make_unique<AuthService>(
      *m_httpClient, *m_credentialStore, m_config, authOptions);
  m_leaderboardService = std::make_unique<LeaderboardService>(
      *m_httpClient, *m_authService, m_config);
  m_replayService = std::make_unique<ReplayService>(*m_httpClient, m_config,
                                                    resolvedSaveDir);
  m_multiplayerService = std::make_unique<MultiplayerService>(
      *m_httpClient, *m_authService, m_config);
  m_friendsService = std::make_unique<FriendsService>(
      *m_httpClient, *m_authService, m_config);

  m_authService->SetStatusObserver(
      [this](OnlineStatus status, std::optional<OnlineNotice> notice) {
        m_status = status;
        const auto currentUser = m_authService->CurrentUser();
        const std::string nextUserId =
            currentUser ? currentUser->id : std::string{};
        if (nextUserId != m_lastAuthUserId) {
          m_lastAuthUserId = nextUserId;
          if (m_leaderboardService) {
            m_leaderboardService->InvalidateCache();
          }
        }
        if (notice) {
          if (notice->IsQuotaShed()) {
            m_quotaRetryAfterSec = notice->retryAfterSec;
          }
          m_lastError = std::move(notice);
        } else if (status == OnlineStatus::Authenticated) {
          m_lastError.reset();
          m_quotaRetryAfterSec = 0;
        }
      });

  m_syncEngine = std::make_unique<SyncEngine>(
      *m_httpClient, *m_authService, m_config, resolvedSaveDir, syncOptions);
  m_syncEngine->SetStatusObserver([this](const SyncStatusSummary &syncStatus) {
    if (syncStatus.phase == SyncPhase::Syncing) {
      m_status = OnlineStatus::Syncing;
    } else if (syncStatus.phase == SyncPhase::QuotaShed) {
      m_status = OnlineStatus::QuotaShed;
      if (syncStatus.lastNotice) {
        m_quotaRetryAfterSec = syncStatus.lastNotice->retryAfterSec;
        m_lastError = syncStatus.lastNotice;
      }
    } else if (syncStatus.phase == SyncPhase::Error) {
      if (syncStatus.lastNotice) {
        m_lastError = syncStatus.lastNotice;
      }
      if (m_status == OnlineStatus::Syncing) {
        m_status = OnlineStatus::Error;
      }
    } else if (syncStatus.phase == SyncPhase::Synced ||
               syncStatus.phase == SyncPhase::Conflict ||
               syncStatus.phase == SyncPhase::Idle) {
      if (m_status == OnlineStatus::Syncing || m_status == OnlineStatus::Error) {
        m_status = IsAuthenticated() ? OnlineStatus::Authenticated
                                     : OnlineStatus::Offline;
      }
    }
  });

  // Offline launches must not request access to the OS keychain.
  if (IsConfigured()) {
    (void)m_authService->LoadSavedSession();
  }
}

OnlineClient::~OnlineClient() { Shutdown(); }

void OnlineClient::DrainCallbacks() {
  if (m_shutDown) {
    return;
  }
  if (m_httpClient) {
    m_httpClient->DrainCallbacks();
  }
  if (m_authService) {
    m_authService->Tick();
  }
  if (m_syncEngine) {
    m_syncEngine->Tick();
  }
}

void OnlineClient::Shutdown() {
  if (m_shutDown) {
    return;
  }
  m_shutDown = true;
  if (m_friendsService) {
    m_friendsService->Shutdown();
  }
  if (m_multiplayerService) {
    m_multiplayerService->Shutdown();
  }
  if (m_replayService) {
    m_replayService->Shutdown();
  }
  if (m_leaderboardService) {
    m_leaderboardService->Shutdown();
  }
  if (m_syncEngine) {
    m_syncEngine->Shutdown();
  }
  if (m_authService) {
    m_authService->Shutdown();
  }
  if (m_httpClient) {
    m_httpClient->Shutdown();
  }
  m_status = OnlineStatus::Offline;
}

OnlineStatus OnlineClient::Status() const noexcept { return m_status; }

bool OnlineClient::IsConfigured() const noexcept {
  return m_config.IsConfigured();
}

bool OnlineClient::IsAuthenticated() const noexcept {
  return m_authService && m_authService->IsAuthenticated();
}

std::optional<UserInfo> OnlineClient::CurrentUser() const {
  return m_authService ? m_authService->CurrentUser() : std::nullopt;
}

std::optional<DeviceInfo> OnlineClient::CurrentDevice() const {
  return m_authService ? m_authService->CurrentDevice() : std::nullopt;
}

std::optional<AuthSession> OnlineClient::CurrentSession() const {
  return m_authService ? m_authService->CurrentSession() : std::nullopt;
}

std::optional<OAuthPendingInfo> OnlineClient::PendingOAuth() const {
  return m_authService ? m_authService->PendingOAuth() : std::nullopt;
}

bool OnlineClient::IsReducedSecurityCredentialStore() const noexcept {
  return m_credentialStore && m_credentialStore->IsReducedSecurityFallback();
}

std::optional<OnlineNotice> OnlineClient::LastError() const {
  return m_lastError;
}

int OnlineClient::QuotaRetryAfterSec() const noexcept {
  return m_quotaRetryAfterSec;
}

const OnlineConfig &OnlineClient::Config() const noexcept { return m_config; }

void OnlineClient::ClearError() {
  m_lastError.reset();
  m_quotaRetryAfterSec = 0;
  if (m_status == OnlineStatus::Error || m_status == OnlineStatus::QuotaShed) {
    m_status = (m_config.IsConfigured() && IsAuthenticated())
                   ? OnlineStatus::Authenticated
                   : OnlineStatus::Offline;
  }
}

AuthService &OnlineClient::Auth() noexcept { return *m_authService; }

const AuthService &OnlineClient::Auth() const noexcept {
  return *m_authService;
}

SyncEngine &OnlineClient::Sync() noexcept { return *m_syncEngine; }

const SyncEngine &OnlineClient::Sync() const noexcept {
  return *m_syncEngine;
}

LeaderboardService &OnlineClient::Leaderboards() noexcept {
  return *m_leaderboardService;
}

const LeaderboardService &OnlineClient::Leaderboards() const noexcept {
  return *m_leaderboardService;
}

ReplayService &OnlineClient::Replays() noexcept { return *m_replayService; }

const ReplayService &OnlineClient::Replays() const noexcept {
  return *m_replayService;
}

MultiplayerService &OnlineClient::Multiplayer() noexcept {
  return *m_multiplayerService;
}

const MultiplayerService &OnlineClient::Multiplayer() const noexcept {
  return *m_multiplayerService;
}

FriendsService &OnlineClient::Friends() noexcept { return *m_friendsService; }

const FriendsService &OnlineClient::Friends() const noexcept {
  return *m_friendsService;
}

HttpClient &OnlineClient::Http() noexcept { return *m_httpClient; }

Platform::ICredentialStore &OnlineClient::Credentials() noexcept {
  return *m_credentialStore;
}

SyncStatusSummary OnlineClient::SyncStatus() const {
  return m_syncEngine ? m_syncEngine->Status() : SyncStatusSummary{};
}

int64_t OnlineClient::LastSyncUnixMs() const noexcept {
  return m_syncEngine ? m_syncEngine->LastSyncUnixMs() : 0;
}

std::vector<SyncConflict> OnlineClient::PendingConflicts() const {
  return m_syncEngine ? m_syncEngine->PendingConflicts()
                      : std::vector<SyncConflict>{};
}

void OnlineClient::ResolveConflict(std::string_view slotKey,
                                   ConflictResolution resolution,
                                   SyncEngine::SyncCompleteFn onComplete) {
  if (m_syncEngine) {
    m_syncEngine->ResolveConflict(slotKey, resolution, std::move(onComplete));
  }
}

void OnlineClient::QueueStatsEvent(const Statistics &delta,
                                   bool immediateFlush) {
  if (m_syncEngine) {
    m_syncEngine->QueueStatsEvent(delta, immediateFlush);
  }
}

void OnlineClient::RequestSyncNow(SyncEngine::SyncCompleteFn onComplete) {
  if (m_syncEngine) {
    m_syncEngine->RequestSyncNow(std::move(onComplete));
  }
}

} // namespace Online
