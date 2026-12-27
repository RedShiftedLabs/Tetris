#include "WsClient.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <poll.h>
#endif

#include <curl/curl.h>
#include <curl/websockets.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace Online {

namespace {

bool StartsWithCaseInsensitive(std::string_view s, std::string_view prefix) noexcept {
  if (s.size() < prefix.size()) {
    return false;
  }
  for (size_t i = 0; i < prefix.size(); ++i) {
    unsigned char a = static_cast<unsigned char>(s[i]);
    unsigned char b = static_cast<unsigned char>(prefix[i]);
    if (a >= 'A' && a <= 'Z') {
      a = static_cast<unsigned char>(a - 'A' + 'a');
    }
    if (b >= 'A' && b <= 'Z') {
      b = static_cast<unsigned char>(b - 'A' + 'a');
    }
    if (a != b) {
      return false;
    }
  }
  return true;
}

bool IsLoopbackAuthority(std::string_view authority) noexcept {
  if (authority.empty()) {
    return false;
  }
  if (authority.front() == '[') {
    const auto close = authority.find(']');
    if (close == std::string_view::npos) {
      return false;
    }
    return authority.substr(0, close + 1) == "[::1]";
  }
  const auto colon = authority.find(':');
  const auto host = colon == std::string_view::npos
                        ? authority
                        : authority.substr(0, colon);
  return host == "127.0.0.1" || host == "localhost";
}

int ProgressCancelCallback(void *clientp, curl_off_t, curl_off_t, curl_off_t,
                           curl_off_t) {
  const auto *stop = static_cast<const std::atomic<bool> *>(clientp);
  return stop->load(std::memory_order_acquire) ? 1 : 0;
}

void WaitOnSocket(curl_socket_t sock, bool wantWrite, int timeoutMs) {
  if (sock == CURL_SOCKET_BAD) {
    std::this_thread::sleep_for(std::chrono::milliseconds(std::min(timeoutMs, 10)));
    return;
  }
#ifdef _WIN32
  fd_set readSet;
  fd_set writeSet;
  FD_ZERO(&readSet);
  FD_ZERO(&writeSet);
  FD_SET(static_cast<SOCKET>(sock), &readSet);
  if (wantWrite) {
    FD_SET(static_cast<SOCKET>(sock), &writeSet);
  }
  timeval tv{};
  tv.tv_sec = timeoutMs / 1000;
  tv.tv_usec = (timeoutMs % 1000) * 1000;
  select(0, &readSet, wantWrite ? &writeSet : nullptr, nullptr, &tv);
#else
  pollfd pfd{};
  pfd.fd = sock;
  pfd.events = static_cast<short>(POLLIN | (wantWrite ? POLLOUT : 0));
  poll(&pfd, 1, timeoutMs);
#endif
}

} // namespace

bool WsClient::ValidateWsUrl(std::string_view url, bool allowInsecureLoopbackWs,
                             std::string &errorOut) {
  errorOut.clear();
  if (url.empty() || url.size() > 2048) {
    errorOut = "Invalid WebSocket URL length";
    return false;
  }
  for (unsigned char c : url) {
    if (c < 0x20 || c == 0x7F) {
      errorOut = "WebSocket URL contains control characters";
      return false;
    }
  }
  if (StartsWithCaseInsensitive(url, "wss://")) {
    return true;
  }
  if (allowInsecureLoopbackWs && StartsWithCaseInsensitive(url, "ws://")) {
    const std::string_view rest = url.substr(5);
    const auto slash = rest.find('/');
    const auto q = rest.find('?');
    const size_t end = std::min(slash, q);
    const std::string_view authority =
        end == std::string_view::npos ? rest : rest.substr(0, end);
    if (IsLoopbackAuthority(authority)) {
      return true;
    }
  }
  errorOut = "Only wss:// WebSocket URLs are permitted";
  return false;
}

struct WsClient::Impl {
  Options options;
  std::atomic<WsState> state{WsState::Disconnected};
  std::atomic<uint16_t> closeCode{0};
  std::atomic<bool> stopRequested{false};

  mutable std::mutex mutex;
  std::string lastError;
  std::deque<WsMessage> txQueue;
  std::deque<WsMessage> rxQueue;

  std::jthread worker;

  explicit Impl(Options opts) : options(opts) {}
  ~Impl() { Disconnect(); }

  void SetError(std::string msg) {
    {
      std::lock_guard<std::mutex> lock(mutex);
      lastError = std::move(msg);
    }
    state.store(WsState::Error, std::memory_order_release);
  }

  void PushRx(WsMessage msg) {
    std::lock_guard<std::mutex> lock(mutex);
    if (rxQueue.size() >= options.maxRxQueue) {
      // Drop oldest low-priority binary frame if overflowing to stay bounded
      rxQueue.pop_front();
    }
    rxQueue.push_back(std::move(msg));
  }

  void Disconnect() {
    stopRequested.store(true, std::memory_order_release);
    if (worker.joinable()) {
      worker.join();
    }
    {
      std::lock_guard<std::mutex> lock(mutex);
      txQueue.clear();
    }
    if (state.load(std::memory_order_acquire) != WsState::Error) {
      state.store(WsState::Disconnected, std::memory_order_release);
    }
  }

  void Run(std::string url) {
    CURL *easy = curl_easy_init();
    if (!easy) {
      SetError("Failed to initialize WebSocket handle");
      return;
    }

    curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
    curl_easy_setopt(easy, CURLOPT_CONNECT_ONLY, 2L);
    curl_easy_setopt(easy, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(easy, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR,
                     options.allowInsecureLoopbackWs ? "wss,ws" : "wss");
    curl_easy_setopt(easy, CURLOPT_REDIR_PROTOCOLS_STR, "");
    curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS,
                     static_cast<long>(options.connectTimeoutMs));
    curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(easy, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(easy, CURLOPT_XFERINFOFUNCTION, ProgressCancelCallback);
    curl_easy_setopt(easy, CURLOPT_XFERINFODATA, &stopRequested);

    const CURLcode rc = curl_easy_perform(easy);
    if (stopRequested.load(std::memory_order_acquire)) {
      curl_easy_cleanup(easy);
      state.store(WsState::Closed, std::memory_order_release);
      return;
    }
    if (rc != CURLE_OK) {
      long httpCode = 0;
      curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &httpCode);
      std::string err = curl_easy_strerror(rc);
      if (httpCode > 0) {
        err += " (HTTP " + std::to_string(httpCode) + ")";
      }
      curl_easy_cleanup(easy);
      SetError(std::move(err));
      return;
    }

    curl_socket_t sock = CURL_SOCKET_BAD;
    curl_easy_getinfo(easy, CURLINFO_ACTIVESOCKET, &sock);
    state.store(WsState::Open, std::memory_order_release);

    std::vector<uint8_t> fragBuf;
    bool fragBinary = false;
    bool fragActive = false;

    std::vector<uint8_t> txPending;
    size_t txSent = 0;
    unsigned int txFlags = 0;
    bool txActive = false;

    std::array<char, 2048> recvBuf{};

    while (!stopRequested.load(std::memory_order_acquire)) {
      // Load next outbound frame if idle
      if (!txActive) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!txQueue.empty()) {
          WsMessage msg = std::move(txQueue.front());
          txQueue.pop_front();
          if (msg.isBinary) {
            txPending = std::move(msg.binary);
            txFlags = CURLWS_BINARY;
          } else {
            txPending.assign(msg.text.begin(), msg.text.end());
            txFlags = CURLWS_TEXT;
          }
          txSent = 0;
          txActive = true;
        }
      }

      // Send pending frame
      if (txActive) {
        size_t sentNow = 0;
        const CURLcode sRc = curl_ws_send(
            easy,
            txPending.empty() ? "" : reinterpret_cast<const char *>(txPending.data() + txSent),
            txPending.size() - txSent, &sentNow, 0, txFlags);
        if (sRc == CURLE_OK) {
          txSent += sentNow;
          if (txSent >= txPending.size()) {
            txPending.clear();
            txSent = 0;
            txActive = false;
          }
        } else if (sRc != CURLE_AGAIN) {
          curl_easy_cleanup(easy);
          SetError(std::string("WebSocket send failed: ") + curl_easy_strerror(sRc));
          return;
        }
      }

      // Receive inbound frames non-blockingly
      bool gotFrame = false;
      for (int iter = 0; iter < 16 && !stopRequested.load(std::memory_order_acquire); ++iter) {
        size_t rlen = 0;
        const struct curl_ws_frame *meta = nullptr;
        const CURLcode rRc =
            curl_ws_recv(easy, recvBuf.data(), recvBuf.size(), &rlen, &meta);
        if (rRc == CURLE_AGAIN) {
          break;
        }
        if (rRc != CURLE_OK) {
          if (rRc == CURLE_GOT_NOTHING) {
            curl_easy_cleanup(easy);
            state.store(WsState::Closed, std::memory_order_release);
            return;
          }
          curl_easy_cleanup(easy);
          SetError(std::string("WebSocket recv failed: ") + curl_easy_strerror(rRc));
          return;
        }
        gotFrame = true;
        if (!meta) {
          break;
        }
        if (meta->flags & CURLWS_CLOSE) {
          if (rlen >= 2) {
            const uint16_t code = static_cast<uint16_t>(
                (static_cast<uint8_t>(recvBuf[0]) << 8) |
                static_cast<uint8_t>(recvBuf[1]));
            closeCode.store(code, std::memory_order_release);
          }
          curl_easy_cleanup(easy);
          state.store(WsState::Closed, std::memory_order_release);
          return;
        }
        if ((meta->flags & CURLWS_PING) || (meta->flags & CURLWS_PONG)) {
          continue;
        }
        if (!fragActive) {
          fragBinary = (meta->flags & CURLWS_BINARY) != 0;
          fragBuf.clear();
          fragActive = true;
        }
        const size_t maxBytes =
            fragBinary ? options.maxBinaryBytes : options.maxTextBytes;
        if (fragBuf.size() + rlen > maxBytes) {
          size_t sentClose = 0;
          const unsigned char closePayload[2] = {0x03, 0xF1}; // 1009 too large
          curl_ws_send(easy, closePayload, 2, &sentClose, 0, CURLWS_CLOSE);
          curl_easy_cleanup(easy);
          SetError("Incoming WebSocket frame exceeded size cap");
          return;
        }
        if (rlen > 0) {
          const auto *raw = reinterpret_cast<const uint8_t *>(recvBuf.data());
          fragBuf.insert(fragBuf.end(), raw, raw + rlen);
        }
        if (meta->bytesleft == 0 && (meta->flags & CURLWS_CONT) == 0) {
          WsMessage outMsg;
          outMsg.isBinary = fragBinary;
          if (fragBinary) {
            outMsg.binary = std::move(fragBuf);
          } else {
            outMsg.text.assign(reinterpret_cast<const char *>(fragBuf.data()),
                               fragBuf.size());
          }
          fragBuf.clear();
          fragActive = false;
          PushRx(std::move(outMsg));
        }
      }

      if (!gotFrame && !txActive) {
        WaitOnSocket(sock, false, 10);
      } else if (txActive) {
        WaitOnSocket(sock, true, 5);
      }
    }

    // Graceful close frame on disconnect
    size_t sentClose = 0;
    const unsigned char normalClose[2] = {0x03, 0xE8}; // 1000 normal closure
    curl_ws_send(easy, normalClose, 2, &sentClose, 0, CURLWS_CLOSE);
    curl_easy_cleanup(easy);
    state.store(WsState::Closed, std::memory_order_release);
  }
};

WsClient::WsClient() : WsClient(Options{}) {}
WsClient::WsClient(Options options) : m(std::make_unique<Impl>(options)) {}
WsClient::~WsClient() = default;

bool WsClient::Connect(std::string_view url) {
  Disconnect();
  std::string err;
  if (!ValidateWsUrl(url, m->options.allowInsecureLoopbackWs, err)) {
    m->SetError(std::move(err));
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(m->mutex);
    m->lastError.clear();
    m->rxQueue.clear();
    m->txQueue.clear();
  }
  m->closeCode.store(0, std::memory_order_release);
  m->stopRequested.store(false, std::memory_order_release);
  m->state.store(WsState::Connecting, std::memory_order_release);
  std::string urlCopy(url);
  m->worker = std::jthread([this, u = std::move(urlCopy)]() mutable {
    m->Run(std::move(u));
  });
  return true;
}

void WsClient::Disconnect() { m->Disconnect(); }

bool WsClient::SendText(std::string text) {
  if (text.size() > m->options.maxTextBytes) {
    return false;
  }
  const WsState st = State();
  if (st != WsState::Open && st != WsState::Connecting) {
    return false;
  }
  std::lock_guard<std::mutex> lock(m->mutex);
  if (m->txQueue.size() >= m->options.maxTxQueue) {
    return false;
  }
  WsMessage msg;
  msg.isBinary = false;
  msg.text = std::move(text);
  m->txQueue.push_back(std::move(msg));
  return true;
}

bool WsClient::SendBinary(std::vector<uint8_t> data) {
  if (data.size() > m->options.maxBinaryBytes) {
    return false;
  }
  const WsState st = State();
  if (st != WsState::Open && st != WsState::Connecting) {
    return false;
  }
  std::lock_guard<std::mutex> lock(m->mutex);
  if (m->txQueue.size() >= m->options.maxTxQueue) {
    return false;
  }
  WsMessage msg;
  msg.isBinary = true;
  msg.binary = std::move(data);
  m->txQueue.push_back(std::move(msg));
  return true;
}

bool WsClient::PopMessage(WsMessage &out) {
  std::lock_guard<std::mutex> lock(m->mutex);
  if (m->rxQueue.empty()) {
    return false;
  }
  out = std::move(m->rxQueue.front());
  m->rxQueue.pop_front();
  return true;
}

WsState WsClient::State() const noexcept {
  return m->state.load(std::memory_order_acquire);
}

bool WsClient::IsOpen() const noexcept {
  return State() == WsState::Open;
}

std::string WsClient::LastError() const {
  std::lock_guard<std::mutex> lock(m->mutex);
  return m->lastError;
}

uint16_t WsClient::CloseCode() const noexcept {
  return m->closeCode.load(std::memory_order_acquire);
}

} // namespace Online
