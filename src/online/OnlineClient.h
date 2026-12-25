#pragma once

#include "AuthService.h"
#include "CredentialStore.h"
#include "HttpClient.h"
#include "OnlineTypes.h"

#include <memory>
#include <optional>

namespace Online {

class OnlineClient {
public:
  explicit OnlineClient(
      OnlineConfig config = LoadOnlineConfigFromEnv(),
      std::unique_ptr<Platform::ICredentialStore> credentialStore = nullptr,
      AuthService::Options authOptions = {});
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
  [[nodiscard]] HttpClient &Http() noexcept;
  [[nodiscard]] Platform::ICredentialStore &Credentials() noexcept;

private:
  OnlineConfig m_config;
  std::unique_ptr<Platform::ICredentialStore> m_credentialStore;
  std::unique_ptr<HttpClient> m_httpClient;
  std::unique_ptr<AuthService> m_authService;

  OnlineStatus m_status = OnlineStatus::Offline;
  std::optional<OnlineNotice> m_lastError;
  int m_quotaRetryAfterSec = 0;
  bool m_shutDown = false;
};

} // namespace Online
