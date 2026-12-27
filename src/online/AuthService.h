#pragma once

#include "CredentialStore.h"
#include "HttpClient.h"
#include "OnlineTypes.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Online {

class AuthService {
public:
  static constexpr std::string_view kSessionCredentialKey = "session.v1";

  using BrowserLauncherFn = std::function<bool(std::string_view url)>;
  using StatusObserverFn =
      std::function<void(OnlineStatus status,
                         std::optional<OnlineNotice> notice)>;

  using AuthCallback =
      std::function<void(bool ok, std::optional<AuthSession> session,
                         OnlineNotice notice)>;
  using PendingOAuthCallback = std::function<void(const OAuthPendingInfo &info)>;
  using TokenCallback =
      std::function<void(bool ok, const std::string &accessToken,
                         OnlineNotice notice)>;
  using DevicesCallback =
      std::function<void(bool ok, std::vector<DeviceInfo> devices,
                         OnlineNotice notice)>;
  using VoidCallback = std::function<void(bool ok, OnlineNotice notice)>;

  struct Options {
    // 0 = use server-provided interval (default 5s).
    int devicePollIntervalOverrideMs = 0;
    int oauthLoopbackTimeoutSec = 120;
  };

  AuthService(HttpClient &http, Platform::ICredentialStore &credentials,
              OnlineConfig config);
  AuthService(HttpClient &http, Platform::ICredentialStore &credentials,
              OnlineConfig config, Options options);
  ~AuthService();

  AuthService(const AuthService &) = delete;
  AuthService &operator=(const AuthService &) = delete;

  void SetBrowserLauncher(BrowserLauncherFn launcher);
  void SetStatusObserver(StatusObserverFn observer);
  void UpdateConfig(OnlineConfig config);

  // Restores session.v1 from ICredentialStore if present and valid.
  bool LoadSavedSession();

  // Must be called on the main thread (via OnlineClient::DrainCallbacks).
  void Tick();
  void Shutdown();

  void SignInGuest(std::string displayName, std::string deviceName,
                   AuthCallback callback);

  // An unknown list keeps older servers compatible with direct sign-in.
  void RefreshProviders();
  [[nodiscard]] bool ProviderAvailable(OAuthProvider provider) const;
  [[nodiscard]] bool IsProviderLinked(OAuthProvider provider) const;
  void RefreshCurrentUser(VoidCallback callback = {});

  void StartOAuth(OAuthProvider provider, AuthCallback callback,
                  PendingOAuthCallback pendingCallback = {});

  void StartDeviceOAuth(OAuthProvider provider,
                        PendingOAuthCallback pendingCallback,
                        AuthCallback callback);

  void CancelPendingAuth();

  void EnsureValidToken(TokenCallback callback, bool forceRefresh = false);
  void RefreshNow(TokenCallback callback);

  void ListDevices(DevicesCallback callback);
  void RevokeDevice(std::string deviceId, VoidCallback callback);
  void SignOut(VoidCallback callback);
  void DeleteAccount(VoidCallback callback);

  [[nodiscard]] bool IsAuthenticated() const noexcept;
  [[nodiscard]] std::optional<AuthSession> CurrentSession() const;
  [[nodiscard]] std::optional<UserInfo> CurrentUser() const;
  [[nodiscard]] std::optional<DeviceInfo> CurrentDevice() const;
  [[nodiscard]] std::optional<OAuthPendingInfo> PendingOAuth() const;

  // Test hook: override current session access token expiry to exercise refresh.
  void DebugExpireAccessTokenForTesting();

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
