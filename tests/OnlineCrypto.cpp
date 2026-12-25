#include "BrowserOpen.h"
#include "LoopbackHttpServer.h"
#include "PlatformCrypto.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

#ifdef _WIN32
struct WsaGuard {
  WSADATA wsa{};
  WsaGuard() { WSAStartup(MAKEWORD(2, 2), &wsa); }
  ~WsaGuard() { WSACleanup(); }
};
#endif

std::string SendRawHttpToLoopback(uint16_t port, std::string_view rawRequest) {
#ifdef _WIN32
  WsaGuard wsaGuard;
  SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (sock == INVALID_SOCKET) {
    return {};
  }
#else
  int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (sock < 0) {
    return {};
  }
#endif

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  if (connect(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
#ifdef _WIN32
    closesocket(sock);
#else
    ::close(sock);
#endif
    return {};
  }

  size_t sent = 0;
  while (sent < rawRequest.size()) {
    const auto n = send(sock, rawRequest.data() + sent,
                        static_cast<int>(rawRequest.size() - sent), 0);
    if (n <= 0) {
      break;
    }
    sent += static_cast<size_t>(n);
  }

  std::string response;
  std::array<char, 2048> buf{};
  for (;;) {
    const auto n = recv(sock, buf.data(), static_cast<int>(buf.size()), 0);
    if (n <= 0) {
      break;
    }
    response.append(buf.data(), static_cast<size_t>(n));
  }

#ifdef _WIN32
  closesocket(sock);
#else
  ::close(sock);
#endif
  return response;
}

bool TestCryptoAndEncoding() {
  if (Platform::Sha256Hex("") !=
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") {
    std::cerr << "SHA-256 empty vector mismatch\n";
    return false;
  }
  if (Platform::Sha256Hex("abc") !=
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") {
    std::cerr << "SHA-256 'abc' vector mismatch\n";
    return false;
  }

  // RFC 7636 Appendix B PKCE S256 test vector.
  const std::string_view verifier =
      "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
  const auto digest = Platform::Sha256(verifier);
  if (Platform::Base64UrlEncode(digest) !=
      "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM") {
    std::cerr << "PKCE S256 vector mismatch\n";
    return false;
  }

  // RFC 4648 Base64 vectors (unpadded base64url).
  struct B64Case {
    std::string_view raw;
    std::string_view b64;
  };
  constexpr B64Case kCases[] = {
      {"", ""},       {"f", "Zg"},       {"fo", "Zm8"},      {"foo", "Zm9v"},
      {"foob", "Zm9vYg"}, {"fooba", "Zm9vYmE"}, {"foobar", "Zm9vYmFy"},
  };
  for (const auto &c : kCases) {
    if (Platform::Base64UrlEncode(c.raw) != c.b64) {
      std::cerr << "Base64UrlEncode failed for '" << c.raw << "'\n";
      return false;
    }
    const auto decoded = Platform::Base64UrlDecode(c.b64);
    if (!decoded ||
        std::string_view(reinterpret_cast<const char *>(decoded->data()),
                         decoded->size()) != c.raw) {
      std::cerr << "Base64UrlDecode round-trip failed for '" << c.b64 << "'\n";
      return false;
    }
  }

  const std::array<uint8_t, 3> urlUnsafeBytes{0xFB, 0xFF, 0xBF};
  const std::string encodedUrlSafe = Platform::Base64UrlEncode(urlUnsafeBytes);
  if (encodedUrlSafe != "-_-_" || encodedUrlSafe.find('+') != std::string::npos ||
      encodedUrlSafe.find('/') != std::string::npos ||
      encodedUrlSafe.find('=') != std::string::npos) {
    std::cerr << "Base64UrlEncode emitted non-URL-safe characters\n";
    return false;
  }
  const auto decodedUrlSafe = Platform::Base64UrlDecode(encodedUrlSafe);
  if (!decodedUrlSafe || decodedUrlSafe->size() != 3 ||
      (*decodedUrlSafe)[0] != 0xFB || (*decodedUrlSafe)[1] != 0xFF ||
      (*decodedUrlSafe)[2] != 0xBF) {
    std::cerr << "Base64UrlDecode binary round-trip failed\n";
    return false;
  }

  for (std::string_view bad : {"A", "A===", "A+B=", "A/B_", "Zh", "Zm9!"}) {
    if (Platform::Base64UrlDecode(bad).has_value()) {
      std::cerr << "Base64UrlDecode accepted invalid input: " << bad << "\n";
      return false;
    }
  }

  // CSPRNG check.
  std::array<uint8_t, 0> emptyBuf{};
  if (!Platform::RandomBytes(emptyBuf)) {
    std::cerr << "RandomBytes failed on empty span\n";
    return false;
  }
  std::array<uint8_t, 32> rnd1{};
  std::array<uint8_t, 32> rnd2{};
  if (!Platform::RandomBytes(rnd1) || !Platform::RandomBytes(rnd2)) {
    std::cerr << "RandomBytes failed\n";
    return false;
  }
  if (rnd1 == std::array<uint8_t, 32>{} || rnd1 == rnd2) {
    std::cerr << "RandomBytes produced degenerate output\n";
    return false;
  }

  if (!Platform::CurlSupportsWebSockets()) {
    std::cerr << "CurlSupportsWebSockets() returned false\n";
    return false;
  }

  return true;
}

bool TestBrowserOpenValidation() {
  // Strict mode (default release behavior).
  if (!Platform::IsAllowedExternalUrl(
          "https://accounts.google.com/o/oauth2/v2/auth?client_id=123", false) ||
      !Platform::IsAllowedExternalUrl("HTTPS://github.com/login/oauth/authorize",
                                      false) ||
      !Platform::IsAllowedExternalUrl("https://[::1]:8443/cb", false)) {
    std::cerr << "Valid HTTPS URLs rejected in strict mode\n";
    return false;
  }

  for (std::string_view rejectedStrict : {
           "",
           "http://127.0.0.1:8787/oauth",
           "http://[::1]:8787/oauth",
           "http://localhost:8787/oauth",
           "http://example.com/oauth",
           "javascript:alert(1)",
           "file:///etc/passwd",
           "data:text/html,<script>",
           "ftp://example.com/file",
           "https://user@evil.com/auth",
           "https://evil.com/has space",
           "https://",
           "https://.bad.com/auth",
       }) {
    if (Platform::IsAllowedExternalUrl(rejectedStrict, false)) {
      std::cerr << "Dangerous/non-HTTPS URL accepted in strict mode: "
                << rejectedStrict << "\n";
      return false;
    }
  }

  // Localhost dev/test mode.
  if (!Platform::IsAllowedExternalUrl("http://127.0.0.1:8787/auth", true) ||
      !Platform::IsAllowedExternalUrl("http://127.0.0.1/auth", true) ||
      !Platform::IsAllowedExternalUrl("http://[::1]:8787/auth", true)) {
    std::cerr << "Valid loopback HTTP URLs rejected when localhost allowed\n";
    return false;
  }

  for (std::string_view rejectedLocal : {
           "http://127.0.0.1.evil.com/auth",
           "http://127.0.0.1@evil.com/auth",
           "http://[::1].evil.com/auth",
           "http://localhost:8787/auth",
           "http://example.com/auth",
           "http://127.0.0.1:99999/auth",
           "http://127.0.0.1:0/auth",
       }) {
    if (Platform::IsAllowedExternalUrl(rejectedLocal, true)) {
      std::cerr << "Spoofed/non-loopback HTTP URL accepted in localhost mode: "
                << rejectedLocal << "\n";
      return false;
    }
  }

  // Default 1-arg overload matches TETRIS_ALLOW_LOCALHOST_OAUTH.
#ifdef TETRIS_ALLOW_LOCALHOST_OAUTH
  constexpr bool kExpectedLocalhost = true;
#else
  constexpr bool kExpectedLocalhost = false;
#endif
  if (Platform::IsAllowedExternalUrl("http://127.0.0.1:8787/auth") !=
      kExpectedLocalhost) {
    std::cerr << "Default IsAllowedExternalUrl mismatch with compile flag\n";
    return false;
  }

  return true;
}

bool TestLoopbackHttpServer() {
  // Invalid expected state rejected.
  {
    Platform::LoopbackHttpServer badServer;
    if (badServer.Start("") || badServer.Start("bad state!")) {
      std::cerr << "LoopbackHttpServer accepted invalid expectedState\n";
      return false;
    }
    const auto notStarted =
        badServer.WaitForCallback(std::chrono::milliseconds(500));
    if (notStarted.ok || notStarted.error != "not_started") {
      std::cerr << "WaitForCallback on unstarted server did not return promptly\n";
      return false;
    }
    if (badServer.BeginAccept("valid_state_without_bind")) {
      std::cerr << "BeginAccept succeeded before Bind()\n";
      return false;
    }
  }

  // Two-step Bind() -> RedirectUri() -> BeginAccept(serverState) flow.
  {
    Platform::LoopbackHttpServer server;
    if (!server.Bind() || server.Port() == 0) {
      std::cerr << "LoopbackHttpServer::Bind() failed\n";
      return false;
    }
    const std::string redirectUri = server.RedirectUri();
    const std::string expectedUri =
        "http://127.0.0.1:" + std::to_string(server.Port()) + "/callback";
    if (redirectUri != expectedUri) {
      std::cerr << "Two-step RedirectUri mismatch: " << redirectUri << "\n";
      return false;
    }
    if (server.BeginAccept("") || server.BeginAccept("bad state!")) {
      std::cerr << "BeginAccept accepted invalid expectedState\n";
      return false;
    }
    const std::string serverState = "srv_state_twostep_42";
    if (!server.BeginAccept(serverState)) {
      std::cerr << "BeginAccept failed after Bind()\n";
      return false;
    }
    if (server.BeginAccept("duplicate_start")) {
      std::cerr << "BeginAccept succeeded twice while already accepting\n";
      return false;
    }

    const std::string okResp = SendRawHttpToLoopback(
        server.Port(),
        "GET /callback?code=twostep_code_77&state=srv_state_twostep_42 "
        "HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    if (okResp.find("200 OK") == std::string::npos) {
      std::cerr << "Two-step callback expected 200 OK, got: " << okResp << "\n";
      return false;
    }

    const auto res = server.WaitForCallback(std::chrono::milliseconds(1000));
    if (!res.ok || res.cancelled || res.timedOut ||
        res.code != "twostep_code_77" || res.state != serverState) {
      std::cerr << "Two-step callback result mismatch\n";
      return false;
    }
  }

  // Valid callback after rejecting invalid method, path, and state.
  {
    Platform::LoopbackHttpServer server;
    const std::string expectedState = "state_abc_123-XYZ";
    if (!server.Start(expectedState) || server.Port() == 0) {
      std::cerr << "Failed to start LoopbackHttpServer\n";
      return false;
    }
    const std::string expectedUri =
        "http://127.0.0.1:" + std::to_string(server.Port()) + "/callback";
    if (server.RedirectUri() != expectedUri) {
      std::cerr << "Unexpected RedirectUri: " << server.RedirectUri() << "\n";
      return false;
    }

    const std::string postResp = SendRawHttpToLoopback(
        server.Port(),
        "POST /callback?code=abc&state=state_abc_123-XYZ HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n\r\n");
    if (postResp.find("405 Method Not Allowed") == std::string::npos) {
      std::cerr << "Expected 405 for POST, got: " << postResp << "\n";
      return false;
    }

    const std::string wrongPathResp = SendRawHttpToLoopback(
        server.Port(),
        "GET /other?code=abc&state=state_abc_123-XYZ HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n\r\n");
    if (wrongPathResp.find("404 Not Found") == std::string::npos) {
      std::cerr << "Expected 404 for wrong path, got: " << wrongPathResp
                << "\n";
      return false;
    }

    const std::string badStateResp = SendRawHttpToLoopback(
        server.Port(),
        "GET /callback?code=abc&state=wrong_state HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n\r\n");
    if (badStateResp.find("400 Bad Request") == std::string::npos) {
      std::cerr << "Expected 400 for bad state, got: " << badStateResp << "\n";
      return false;
    }

    const std::string dupParamResp = SendRawHttpToLoopback(
        server.Port(),
        "GET /callback?code=a&code=b&state=state_abc_123-XYZ HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n\r\n");
    if (dupParamResp.find("400 Bad Request") == std::string::npos) {
      std::cerr << "Expected 400 for duplicate param\n";
      return false;
    }

    const std::string okResp = SendRawHttpToLoopback(
        server.Port(),
        "GET /callback?code=exch_code_999&state=state_abc_123-XYZ HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n\r\n");
    if (okResp.find("200 OK") == std::string::npos) {
      std::cerr << "Expected 200 OK for valid callback, got: " << okResp << "\n";
      return false;
    }

    const auto res = server.WaitForCallback(std::chrono::milliseconds(1000));
    if (!res.ok || res.cancelled || res.timedOut ||
        res.code != "exch_code_999" || res.state != expectedState) {
      std::cerr << "Callback result mismatch\n";
      return false;
    }
  }

  // OAuth error callback (access_denied).
  {
    Platform::LoopbackHttpServer server;
    if (!server.Start("err_state_1")) {
      return false;
    }
    const std::string resp = SendRawHttpToLoopback(
        server.Port(),
        "GET /callback?error=access_denied&error_description=User%20declined&"
        "state=err_state_1 HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    if (resp.find("200 OK") == std::string::npos) {
      std::cerr << "Expected 200 OK for OAuth error callback\n";
      return false;
    }
    const auto res = server.WaitForCallback(std::chrono::milliseconds(1000));
    if (res.ok || res.cancelled || res.timedOut ||
        res.error != "access_denied" ||
        res.errorDescription != "User declined") {
      std::cerr << "OAuth error callback result mismatch\n";
      return false;
    }
  }

  // Timeout check.
  {
    Platform::LoopbackHttpServer server;
    if (!server.Start("timeout_state")) {
      return false;
    }
    const auto res = server.WaitForCallback(std::chrono::milliseconds(40));
    if (res.ok || res.cancelled || !res.timedOut) {
      std::cerr << "Expected timeout from LoopbackHttpServer\n";
      return false;
    }
  }

  // Cancellation check.
  {
    Platform::LoopbackHttpServer server;
    if (!server.Start("cancel_state")) {
      return false;
    }
    const auto start = std::chrono::steady_clock::now();
    std::jthread canceller([&server] {
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      server.Cancel();
    });
    const auto res = server.WaitForCallback(std::chrono::milliseconds(5000));
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (res.ok || !res.cancelled ||
        elapsed > std::chrono::milliseconds(1500)) {
      std::cerr << "LoopbackHttpServer cancellation did not wake promptly\n";
      return false;
    }
  }

  // Concurrent WaitForCallback() + Cancel() race regression check.
  for (int iter = 0; iter < 25; ++iter) {
    Platform::LoopbackHttpServer server;
    if (!server.Start("concurrent_cancel_" + std::to_string(iter))) {
      std::cerr << "Failed to start server for concurrent cancel test\n";
      return false;
    }
    Platform::LoopbackCallbackResult waitRes;
    std::jthread waiter([&] {
      waitRes = server.WaitForCallback(std::chrono::milliseconds(5000));
    });
    std::jthread canceller([&] { server.Cancel(); });
    waiter.join();
    canceller.join();
    if (waitRes.ok || !waitRes.cancelled) {
      std::cerr << "Concurrent WaitForCallback() + Cancel() failed on iter "
                << iter << "\n";
      return false;
    }
  }

  return true;
}

} // namespace

int main() {
  if (!TestCryptoAndEncoding()) {
    return 1;
  }
  if (!TestBrowserOpenValidation()) {
    return 1;
  }
  if (!TestLoopbackHttpServer()) {
    return 1;
  }
  std::cout << "OnlineCrypto, BrowserOpen, and LoopbackHttpServer tests passed\n";
  return 0;
}
