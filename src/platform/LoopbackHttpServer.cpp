#include "LoopbackHttpServer.h"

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
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string_view>
#include <thread>
#include <unordered_map>

namespace Platform {

namespace {

#ifdef _WIN32
using SocketHandle = SOCKET;
using SockLen = int;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
bool IsWouldBlock() {
  const int e = WSAGetLastError();
  return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS || e == WSAEINTR;
}
void CloseSocket(SocketHandle s) {
  if (s != kInvalidSocket) {
    closesocket(s);
  }
}
bool SetNonBlocking(SocketHandle s) {
  u_long on = 1;
  return ioctlsocket(s, FIONBIO, &on) == 0;
}
#else
using SocketHandle = int;
using SockLen = socklen_t;
constexpr SocketHandle kInvalidSocket = -1;
bool IsWouldBlock() {
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS ||
         errno == EINTR;
}
void CloseSocket(SocketHandle s) {
  if (s != kInvalidSocket) {
    ::close(s);
  }
}
bool SetNonBlocking(SocketHandle s) {
#ifdef SO_NOSIGPIPE
  int on = 1;
  setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
  const int flags = fcntl(s, F_GETFL, 0);
  if (flags < 0) {
    return false;
  }
  return fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
#endif

bool ConstantTimeEqual(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  volatile uint8_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    diff = static_cast<uint8_t>(diff | (static_cast<uint8_t>(a[i]) ^
                                        static_cast<uint8_t>(b[i])));
  }
  return diff == 0;
}

int HexVal(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return 10 + (c - 'a');
  }
  if (c >= 'A' && c <= 'F') {
    return 10 + (c - 'A');
  }
  return -1;
}

std::optional<std::string> UrlDecode(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    const char c = input[i];
    if (c == '+') {
      out.push_back(' ');
    } else if (c == '%') {
      if (i + 2 >= input.size()) {
        return std::nullopt;
      }
      const int hi = HexVal(input[i + 1]);
      const int lo = HexVal(input[i + 2]);
      if (hi < 0 || lo < 0) {
        return std::nullopt;
      }
      const char decoded = static_cast<char>((hi << 4) | lo);
      if (decoded == '\0') {
        return std::nullopt;
      }
      out.push_back(decoded);
      i += 2;
    } else {
      out.push_back(c);
    }
  }
  return out;
}

bool IsSafeToken(std::string_view value, size_t maxLen) {
  if (value.empty() || value.size() > maxLen) {
    return false;
  }
  for (unsigned char c : value) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                    c == '.' || c == '~';
    if (!ok) {
      return false;
    }
  }
  return true;
}

bool IsSafePrintable(std::string_view value, size_t maxLen) {
  if (value.size() > maxLen) {
    return false;
  }
  for (unsigned char c : value) {
    if (c < 0x20 || c == 0x7F) {
      return false;
    }
  }
  return true;
}

struct ParsedHttpCallback {
  int httpStatus = 400;
  std::string statusText = "Bad Request";
  std::string bodyTitle = "Sign-in Rejected";
  std::string bodyMessage = "Invalid OAuth callback request.";
  bool validCallback = false;
  LoopbackCallbackResult result;
};

ParsedHttpCallback ParseRequest(std::string_view raw,
                                std::string_view expectedState) {
  ParsedHttpCallback out;
  const size_t lineEnd = raw.find("\r\n");
  if (lineEnd == std::string_view::npos) {
    return out;
  }
  const std::string_view reqLine = raw.substr(0, lineEnd);
  const size_t sp1 = reqLine.find(' ');
  if (sp1 == std::string_view::npos) {
    return out;
  }
  const size_t sp2 = reqLine.find(' ', sp1 + 1);
  if (sp2 == std::string_view::npos || reqLine.find(' ', sp2 + 1) != std::string_view::npos) {
    return out;
  }

  const std::string_view method = reqLine.substr(0, sp1);
  const std::string_view target = reqLine.substr(sp1 + 1, sp2 - (sp1 + 1));
  const std::string_view version = reqLine.substr(sp2 + 1);

  if (version != "HTTP/1.1" && version != "HTTP/1.0") {
    return out;
  }
  if (method != "GET") {
    out.httpStatus = 405;
    out.statusText = "Method Not Allowed";
    out.bodyTitle = "Method Not Allowed";
    out.bodyMessage = "Only GET requests are accepted.";
    return out;
  }
  if (target.find('#') != std::string_view::npos) {
    return out;
  }

  const size_t qPos = target.find('?');
  const std::string_view path =
      qPos == std::string_view::npos ? target : target.substr(0, qPos);
  if (path != "/callback") {
    out.httpStatus = 404;
    out.statusText = "Not Found";
    out.bodyTitle = "Not Found";
    out.bodyMessage = "Endpoint not found.";
    return out;
  }
  if (qPos == std::string_view::npos || qPos + 1 >= target.size()) {
    return out;
  }

  const std::string_view query = target.substr(qPos + 1);
  std::unordered_map<std::string, std::string> params;
  size_t pos = 0;
  while (pos <= query.size()) {
    const size_t amp = query.find('&', pos);
    const std::string_view pair =
        amp == std::string_view::npos ? query.substr(pos)
                                      : query.substr(pos, amp - pos);
    if (pair.empty()) {
      return out;
    }
    const size_t eq = pair.find('=');
    if (eq == std::string_view::npos || eq == 0) {
      return out;
    }
    auto key = UrlDecode(pair.substr(0, eq));
    auto val = UrlDecode(pair.substr(eq + 1));
    if (!key || !val) {
      return out;
    }
    if (*key != "code" && *key != "state" && *key != "error" &&
        *key != "error_description") {
      return out;
    }
    if (!params.emplace(std::move(*key), std::move(*val)).second) {
      return out; // Duplicate parameter rejected.
    }
    if (amp == std::string_view::npos) {
      break;
    }
    pos = amp + 1;
  }

  const auto stateIt = params.find("state");
  if (stateIt == params.end() || !IsSafeToken(stateIt->second, 512) ||
      !ConstantTimeEqual(stateIt->second, expectedState)) {
    out.bodyMessage = "State verification failed.";
    return out;
  }

  const auto codeIt = params.find("code");
  const auto errIt = params.find("error");
  const auto descIt = params.find("error_description");

  if (codeIt != params.end() && errIt != params.end()) {
    return out;
  }

  if (codeIt != params.end()) {
    if (descIt != params.end() || !IsSafeToken(codeIt->second, 512)) {
      return out;
    }
    out.httpStatus = 200;
    out.statusText = "OK";
    out.bodyTitle = "Sign-In Complete";
    out.bodyMessage =
        "You are signed in. You may close this tab and return to Tetris.";
    out.validCallback = true;
    out.result.ok = true;
    out.result.code = codeIt->second;
    out.result.state = stateIt->second;
    return out;
  }

  if (errIt != params.end()) {
    if (!IsSafeToken(errIt->second, 128)) {
      return out;
    }
    std::string desc;
    if (descIt != params.end()) {
      if (!IsSafePrintable(descIt->second, 512)) {
        return out;
      }
      desc = descIt->second;
    }
    out.httpStatus = 200;
    out.statusText = "OK";
    out.bodyTitle = "Sign-In Cancelled";
    out.bodyMessage =
        "Authentication was declined. You may close this tab and return to Tetris.";
    out.validCallback = true;
    out.result.ok = false;
    out.result.state = stateIt->second;
    out.result.error = errIt->second;
    out.result.errorDescription = std::move(desc);
    return out;
  }

  return out;
}

void SendHttpResponse(SocketHandle client, const ParsedHttpCallback &resp) {
  const std::string html =
      "<!doctype html><html><head><meta charset=\"utf-8\">"
      "<title>" +
      resp.bodyTitle +
      "</title><style>"
      "body{font-family:system-ui,-apple-system,sans-serif;background:#0e1220;"
      "color:#eef2ff;display:flex;align-items:center;justify-content:center;"
      "min-height:100vh;margin:0;}"
      ".card{background:#171d33;border:1px solid #2b355c;border-radius:12px;"
      "padding:28px 32px;max-width:440px;text-align:center;}"
      "h1{margin:0 0 10px;font-size:20px;}p{margin:0;color:#b8c2e0;font-size:14px;}"
      "</style></head><body><div class=\"card\"><h1>" +
      resp.bodyTitle + "</h1><p>" + resp.bodyMessage +
      "</p></div></body></html>";

  const std::string wire =
      "HTTP/1.1 " + std::to_string(resp.httpStatus) + " " + resp.statusText +
      "\r\n"
      "Content-Type: text/html; charset=utf-8\r\n"
      "Cache-Control: no-store\r\n"
      "X-Content-Type-Options: nosniff\r\n"
      "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n"
      "Connection: close\r\n"
      "Content-Length: " +
      std::to_string(html.size()) + "\r\n\r\n" + html;

  size_t sent = 0;
  int flags = 0;
#ifdef MSG_NOSIGNAL
  flags = MSG_NOSIGNAL;
#endif
  while (sent < wire.size()) {
    const auto n = send(client, wire.data() + sent,
                        static_cast<int>(wire.size() - sent), flags);
    if (n > 0) {
      sent += static_cast<size_t>(n);
    } else if (n < 0 && IsWouldBlock()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } else {
      break;
    }
  }
}

} // namespace

struct LoopbackHttpServer::Impl {
#ifdef _WIN32
  WSADATA wsa{};
  bool wsaInitialized = false;
#else
  int wakePipe[2]{-1, -1};
#endif
  SocketHandle listenFd = kInvalidSocket;
  uint16_t port = 0;
  std::string expectedState;

  std::mutex mutex;
  std::condition_variable cv;
  bool completed = false;
  bool cancelled = false;
  bool accepting = false;
  LoopbackCallbackResult result;

  std::jthread worker;

  Impl() {
#ifdef _WIN32
    wsaInitialized = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
  }

  ~Impl() {
    Stop();
#ifdef _WIN32
    if (wsaInitialized) {
      WSACleanup();
    }
#endif
  }

  void WakeWorker() {
#ifndef _WIN32
    if (wakePipe[1] >= 0) {
      const char byte = 1;
      const ssize_t ignored = ::write(wakePipe[1], &byte, 1);
      (void)ignored;
    }
#endif
  }

  void Stop() {
    {
      std::scoped_lock lock(mutex);
      cancelled = true;
      accepting = false;
    }
    cv.notify_all();
    if (worker.joinable()) {
      worker.request_stop();
      WakeWorker();
      worker.join();
    }
    CloseSocket(listenFd);
    listenFd = kInvalidSocket;
#ifndef _WIN32
    if (wakePipe[0] >= 0) {
      ::close(wakePipe[0]);
      wakePipe[0] = -1;
    }
    if (wakePipe[1] >= 0) {
      ::close(wakePipe[1]);
      wakePipe[1] = -1;
    }
#endif
    cv.notify_all();
  }

  void Run(std::stop_token stopToken) {
    while (!stopToken.stop_requested()) {
#ifdef _WIN32
      fd_set readSet;
      FD_ZERO(&readSet);
      FD_SET(listenFd, &readSet);
      timeval tv{0, 20000};
      const int ready = select(0, &readSet, nullptr, nullptr, &tv);
      if (ready <= 0) {
        continue;
      }
#else
      pollfd fds[2]{
          {listenFd, POLLIN, 0},
          {wakePipe[0], POLLIN, 0},
      };
      const nfds_t nfds = wakePipe[0] >= 0 ? 2 : 1;
      const int ready = poll(fds, nfds, 25);
      if (ready <= 0) {
        continue;
      }
      if (wakePipe[0] >= 0 && (fds[1].revents & POLLIN)) {
        break;
      }
      if (!(fds[0].revents & POLLIN)) {
        continue;
      }
#endif

      SocketHandle client = accept(listenFd, nullptr, nullptr);
      if (client == kInvalidSocket) {
        continue;
      }
      SetNonBlocking(client);

      std::string request;
      request.reserve(2048);
      std::array<char, 2048> buf{};
      const auto deadline =
          std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
      while (!stopToken.stop_requested() &&
             std::chrono::steady_clock::now() < deadline &&
             request.size() < 8192) {
        const auto n = recv(client, buf.data(), static_cast<int>(buf.size()), 0);
        if (n > 0) {
          request.append(buf.data(), static_cast<size_t>(n));
          if (request.find("\r\n\r\n") != std::string::npos) {
            break;
          }
        } else if (n == 0) {
          break;
        } else if (IsWouldBlock()) {
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } else {
          break;
        }
      }

      ParsedHttpCallback parsed = ParseRequest(request, expectedState);
      SendHttpResponse(client, parsed);
      CloseSocket(client);

      if (parsed.validCallback) {
        {
          std::scoped_lock lock(mutex);
          result = std::move(parsed.result);
          completed = true;
          accepting = false;
        }
        cv.notify_all();
        break;
      }
    }
    {
      std::scoped_lock lock(mutex);
      accepting = false;
    }
    cv.notify_all();
  }
};

LoopbackHttpServer::LoopbackHttpServer() : m(std::make_unique<Impl>()) {}
LoopbackHttpServer::~LoopbackHttpServer() = default;

bool LoopbackHttpServer::Bind() {
  m->Stop();
  {
    std::scoped_lock lock(m->mutex);
    m->completed = false;
    m->cancelled = false;
    m->accepting = false;
    m->result = {};
    m->port = 0;
  }
  m->expectedState.clear();

#ifndef _WIN32
  if (::pipe(m->wakePipe) == 0) {
    SetNonBlocking(m->wakePipe[0]);
    SetNonBlocking(m->wakePipe[1]);
  }
#endif

  m->listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (m->listenFd == kInvalidSocket || !SetNonBlocking(m->listenFd)) {
    m->Stop();
    {
      std::scoped_lock lock(m->mutex);
      m->cancelled = false;
    }
    return false;
  }

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(0);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  if (bind(m->listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) !=
          0 ||
      listen(m->listenFd, 8) != 0) {
    m->Stop();
    {
      std::scoped_lock lock(m->mutex);
      m->cancelled = false;
    }
    return false;
  }

  sockaddr_in bound{};
  SockLen len = sizeof(bound);
  if (getsockname(m->listenFd, reinterpret_cast<sockaddr *>(&bound), &len) !=
      0) {
    m->Stop();
    {
      std::scoped_lock lock(m->mutex);
      m->cancelled = false;
    }
    return false;
  }
  m->port = ntohs(bound.sin_port);
  if (m->port == 0) {
    m->Stop();
    {
      std::scoped_lock lock(m->mutex);
      m->cancelled = false;
    }
    return false;
  }

  return true;
}

bool LoopbackHttpServer::BeginAccept(std::string expectedState) {
  if (m->listenFd == kInvalidSocket || m->port == 0 || m->worker.joinable() ||
      !IsSafeToken(expectedState, 512)) {
    return false;
  }

  {
    std::scoped_lock lock(m->mutex);
    m->completed = false;
    m->cancelled = false;
    m->accepting = true;
    m->result = {};
  }
  m->expectedState = std::move(expectedState);
  m->worker = std::jthread(
      [impl = m.get()](std::stop_token st) { impl->Run(st); });
  return true;
}

bool LoopbackHttpServer::Start(std::string expectedState) {
  if (!IsSafeToken(expectedState, 512)) {
    m->Stop();
    std::scoped_lock lock(m->mutex);
    m->completed = false;
    m->cancelled = false;
    m->accepting = false;
    m->result = {};
    m->port = 0;
    return false;
  }
  return Bind() && BeginAccept(std::move(expectedState));
}

uint16_t LoopbackHttpServer::Port() const { return m->port; }

std::string LoopbackHttpServer::RedirectUri() const {
  if (m->port == 0) {
    return {};
  }
  return "http://127.0.0.1:" + std::to_string(m->port) + "/callback";
}

LoopbackCallbackResult
LoopbackHttpServer::WaitForCallback(std::chrono::milliseconds timeout) {
  std::unique_lock lock(m->mutex);
  if (!m->accepting && !m->completed && !m->cancelled) {
    LoopbackCallbackResult out;
    out.error = "not_started";
    return out;
  }
  const bool ready = m->cv.wait_for(
      lock, timeout,
      [&] { return m->completed || m->cancelled || !m->accepting; });
  if (m->completed) {
    return m->result;
  }
  LoopbackCallbackResult out;
  if (m->cancelled) {
    out.cancelled = true;
    out.error = "cancelled";
  } else if (!ready || !m->accepting) {
    out.timedOut = true;
    out.error = "timeout";
  }
  return out;
}

void LoopbackHttpServer::Cancel() { m->Stop(); }

} // namespace Platform
