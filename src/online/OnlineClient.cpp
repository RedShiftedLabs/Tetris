#include "OnlineClient.h"
#include "Paths.h"

#include <utility>

namespace Online {

OnlineClient::OnlineClient(
    OnlineConfig config,
    std::unique_ptr<Platform::ICredentialStore> credentialStore,
    AuthService::Options authOptions)
    : m_config(std::move(config)),
      m_credentialStore(std::move(credentialStore)) {
  if (!m_credentialStore) {
    const auto saveDir = Paths::SaveDir();
    std::optional<std::filesystem::path> fallbackDir;
    if (!saveDir.empty()) {
      fallbackDir = saveDir;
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
  m_authService->SetStatusObserver(
      [this](OnlineStatus status, std::optional<OnlineNotice> notice) {
        m_status = status;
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

  (void)m_authService->LoadSavedSession();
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
}

void OnlineClient::Shutdown() {
  if (m_shutDown) {
    return;
  }
  m_shutDown = true;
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

HttpClient &OnlineClient::Http() noexcept { return *m_httpClient; }

Platform::ICredentialStore &OnlineClient::Credentials() noexcept {
  return *m_credentialStore;
}

} // namespace Online
