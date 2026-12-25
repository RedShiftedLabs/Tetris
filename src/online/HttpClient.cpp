#include "HttpClient.h"
#include "PlatformCrypto.h"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Online {

namespace {

using SteadyClock = std::chrono::steady_clock;

std::once_flag g_curlGlobalInitOnce;
void EnsureCurlGlobalInit() {
  std::call_once(g_curlGlobalInitOnce, []() {
    curl_global_init(CURL_GLOBAL_DEFAULT);
  });
}

std::string ToLowerAscii(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

std::string_view TrimAscii(std::string_view sv) {
  while (!sv.empty() &&
         (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' ||
          sv.front() == '\n')) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() &&
         (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' ||
          sv.back() == '\n')) {
    sv.remove_suffix(1);
  }
  return sv;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

bool IsValidPort(std::string_view portStr) {
  if (portStr.empty() || portStr.size() > 5) {
    return false;
  }
  uint32_t port = 0;
  for (unsigned char c : portStr) {
    if (c < '0' || c > '9') {
      return false;
    }
    port = port * 10u + static_cast<uint32_t>(c - '0');
  }
  return port >= 1u && port <= 65535u;
}

bool IsSafeUrlChars(std::string_view url) {
  if (url.empty() || url.size() > 8192) {
    return false;
  }
  for (unsigned char c : url) {
    if (c <= 0x20 || c == 0x7F || c == '"' || c == '<' || c == '>' ||
        c == '\\') {
      return false;
    }
  }
  return true;
}

bool IsLoopbackAuthority(std::string_view authority) {
  if (authority.empty() || authority.find('@') != std::string_view::npos) {
    return false;
  }
  std::string_view rest;
  if (authority.starts_with("127.0.0.1")) {
    rest = authority.substr(9);
  } else if (authority.starts_with("[::1]")) {
    rest = authority.substr(5);
  } else {
    return false;
  }
  if (rest.empty()) {
    return true;
  }
  if (!rest.starts_with(':')) {
    return false;
  }
  return IsValidPort(rest.substr(1));
}

bool IsValidHttpsAuthority(std::string_view authority) {
  if (authority.empty() || authority.find('@') != std::string_view::npos) {
    return false;
  }
  if (authority.starts_with('[')) {
    const size_t closeBracket = authority.find(']');
    if (closeBracket == std::string_view::npos || closeBracket <= 1) {
      return false;
    }
    const std::string_view after = authority.substr(closeBracket + 1);
    if (!after.empty()) {
      if (!after.starts_with(':') || !IsValidPort(after.substr(1))) {
        return false;
      }
    }
    return true;
  }
  std::string_view host = authority;
  const size_t colon = authority.find(':');
  if (colon != std::string_view::npos) {
    host = authority.substr(0, colon);
    if (!IsValidPort(authority.substr(colon + 1))) {
      return false;
    }
    if (host.find(':') != std::string_view::npos) {
      return false;
    }
  }
  if (host.empty() || host.starts_with('.') || host.ends_with('.')) {
    return false;
  }
  for (unsigned char c : host) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '.';
    if (!ok) {
      return false;
    }
  }
  return true;
}

bool IsBinaryRouteUrl(std::string_view url) {
  const size_t qPos = url.find('?');
  const std::string_view pathPart =
      qPos == std::string_view::npos ? url : url.substr(0, qPos);
  return pathPart.ends_with(".tsav") ||
         pathPart.find("/sync/upload/") != std::string_view::npos ||
         pathPart.find("/sync/download/") != std::string_view::npos ||
         pathPart.find("/replays/") != std::string_view::npos;
}

std::string MakeGetDedupKey(const HttpRequest &req) {
  std::string authVal;
  std::string acceptVal;
  for (const std::string &h : req.headers) {
    const size_t colon = h.find(':');
    if (colon == std::string::npos) {
      continue;
    }
    const std::string_view name = TrimAscii(std::string_view(h).substr(0, colon));
    const std::string_view val = TrimAscii(std::string_view(h).substr(colon + 1));
    if (EqualsIgnoreCase(name, "authorization")) {
      authVal = std::string(val);
    } else if (EqualsIgnoreCase(name, "accept")) {
      acceptVal = std::string(val);
    }
  }
  const std::string authHash =
      authVal.empty() ? std::string{} : Platform::Sha256Hex(authVal);
  return req.url + "\n" + authHash + "\n" + acceptVal;
}

int ParseRetryAfterSeconds(std::string_view value) {
  value = TrimAscii(value);
  if (value.empty() || value.size() > 8) {
    return 0;
  }
  int secs = 0;
  for (unsigned char c : value) {
    if (c < '0' || c > '9') {
      return 0;
    }
    secs = secs * 10 + static_cast<int>(c - '0');
    if (secs > 86400) {
      return 86400;
    }
  }
  return secs;
}

bool IsTransientCurlError(CURLcode code) noexcept {
  switch (code) {
  case CURLE_COULDNT_RESOLVE_HOST:
  case CURLE_COULDNT_CONNECT:
  case CURLE_OPERATION_TIMEDOUT:
  case CURLE_GOT_NOTHING:
  case CURLE_SEND_ERROR:
  case CURLE_RECV_ERROR:
  case CURLE_PARTIAL_FILE:
  case CURLE_HTTP2:
  case CURLE_HTTP2_STREAM:
  case CURLE_AGAIN:
    return true;
  default:
    return false;
  }
}

std::string CurlErrorCodeLabel(CURLcode code) {
  switch (code) {
  case CURLE_OPERATION_TIMEDOUT:
    return "timeout";
  case CURLE_ABORTED_BY_CALLBACK:
    return "cancelled";
  case CURLE_PEER_FAILED_VERIFICATION:
  case CURLE_SSL_CERTPROBLEM:
  case CURLE_SSL_CACERT_BADFILE:
  case CURLE_SSL_INVALIDCERTSTATUS:
  case CURLE_SSL_CONNECT_ERROR:
    return "tls_error";
  default:
    return "network_error";
  }
}

uint64_t RandomUint64() {
  std::array<uint8_t, 8> bytes{};
  if (Platform::RandomBytes(bytes)) {
    uint64_t v = 0;
    for (uint8_t b : bytes) {
      v = (v << 8) | static_cast<uint64_t>(b);
    }
    return v;
  }
  thread_local std::mt19937_64 rng{std::random_device{}()};
  return rng();
}

int ComputeFullJitterBackoffMs(int baseMs, int maxMs, int retryAttempt) {
  const int safeBase = std::max(1, baseMs);
  const int safeMax = std::max(safeBase, maxMs);
  const int shift = std::clamp(retryAttempt, 0, 15);
  const uint64_t scaled = static_cast<uint64_t>(safeBase) << shift;
  const uint64_t cap = std::min<uint64_t>(static_cast<uint64_t>(safeMax), scaled);
  if (cap == 0) {
    return 0;
  }
  return static_cast<int>(RandomUint64() % (cap + 1));
}

struct CurlSlistDeleter {
  void operator()(curl_slist *list) const noexcept {
    if (list) {
      curl_slist_free_all(list);
    }
  }
};

struct Transfer {
  HttpRequest request;
  bool isLoopbackHttp = false;
  std::string dedupKey;
  int attemptsMade = 0;
  int maxRetries = 3;
  std::vector<HttpCallback> callbacks;

  // Per-attempt scratch state
  CURL *easy = nullptr;
  std::unique_ptr<curl_slist, CurlSlistDeleter> headerList;
  std::string responseBody;
  std::unordered_map<std::string, std::string> responseHeaders;
  size_t maxResponseBytes = 4 * 1024 * 1024;
  bool responseOverflow = false;
  SteadyClock::time_point retryAt{};
  std::atomic<bool> *stopRequestedFlag = nullptr;
};

struct CompletedDelivery {
  std::vector<HttpCallback> callbacks;
  HttpResponse response;
};

size_t WriteBodyCallback(char *ptr, size_t size, size_t nmemb, void *userdata) {
  auto *t = static_cast<Transfer *>(userdata);
  const size_t total = size * nmemb;
  if (total == 0) {
    return 0;
  }
  if (t->responseBody.size() + total > t->maxResponseBytes) {
    t->responseOverflow = true;
    return 0;
  }
  t->responseBody.append(ptr, total);
  return total;
}

size_t WriteHeaderCallback(char *buffer, size_t size, size_t nitems,
                           void *userdata) {
  auto *t = static_cast<Transfer *>(userdata);
  const size_t total = size * nitems;
  std::string_view line(buffer, total);
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
    line.remove_suffix(1);
  }
  if (line.starts_with("HTTP/")) {
    t->responseHeaders.clear();
    return total;
  }
  const size_t colon = line.find(':');
  if (colon != std::string_view::npos && colon > 0) {
    std::string key = ToLowerAscii(TrimAscii(line.substr(0, colon)));
    std::string val(TrimAscii(line.substr(colon + 1)));
    if (!key.empty()) {
      t->responseHeaders[std::move(key)] = std::move(val);
    }
  }
  return total;
}

int ProgressAbortCallback(void *clientp, curl_off_t /*dltotal*/,
                          curl_off_t /*dlnow*/, curl_off_t /*ultotal*/,
                          curl_off_t /*ulnow*/) {
  auto *t = static_cast<Transfer *>(clientp);
  if (t && t->stopRequestedFlag &&
      t->stopRequestedFlag->load(std::memory_order_relaxed)) {
    return 1;
  }
  return 0;
}

} // namespace

std::string HttpResponse::Header(std::string_view lowerName) const {
  const auto it = headers.find(ToLowerAscii(lowerName));
  if (it == headers.end()) {
    return {};
  }
  return it->second;
}

bool HttpClient::ValidateUrl(std::string_view url,
                             bool allowInsecureLoopbackHttp,
                             bool &isLoopbackHttp, std::string &errorOut) {
  isLoopbackHttp = false;
  if (!IsSafeUrlChars(url)) {
    errorOut = "URL contains invalid or unsafe characters";
    return false;
  }
  const size_t schemeEnd = url.find("://");
  if (schemeEnd == std::string_view::npos || schemeEnd == 0) {
    errorOut = "URL must include scheme";
    return false;
  }
  const std::string_view scheme = url.substr(0, schemeEnd);
  const std::string_view afterScheme = url.substr(schemeEnd + 3);
  const size_t authEnd = afterScheme.find_first_of("/?#");
  const std::string_view authority = authEnd == std::string_view::npos
                                         ? afterScheme
                                         : afterScheme.substr(0, authEnd);

  if (EqualsIgnoreCase(scheme, "https")) {
    if (!IsValidHttpsAuthority(authority)) {
      errorOut = "HTTPS URL has invalid authority";
      return false;
    }
    return true;
  }

  if (EqualsIgnoreCase(scheme, "http")) {
    if (!allowInsecureLoopbackHttp) {
      errorOut = "Plaintext HTTP is disabled; HTTPS is required";
      return false;
    }
    if (!IsLoopbackAuthority(authority)) {
      errorOut = "Plaintext HTTP is restricted strictly to 127.0.0.1 or [::1]";
      return false;
    }
    isLoopbackHttp = true;
    return true;
  }

  errorOut = "Unsupported URL scheme; only HTTPS is permitted";
  return false;
}

struct HttpClient::Impl {
  Options options;
  CURLM *multi = nullptr;
  std::atomic<CURLM *> multiAtomic{nullptr};
  std::atomic<bool> stopRequested{false};
  std::atomic<bool> shuttingDown{false};

  mutable std::mutex queueMutex;
  size_t inFlightCount = 0;
  std::deque<std::shared_ptr<Transfer>> queued;
  std::vector<std::shared_ptr<Transfer>> active;
  std::vector<std::shared_ptr<Transfer>> retryPending;
  std::unordered_map<std::string, std::shared_ptr<Transfer>> inFlightGets;

  std::mutex callbackMutex;
  std::vector<CompletedDelivery> completedCallbacks;

  std::jthread worker;

  explicit Impl(Options opts) : options(std::move(opts)) {
    EnsureCurlGlobalInit();
    multi = curl_multi_init();
    multiAtomic.store(multi, std::memory_order_release);
    worker = std::jthread([this](std::stop_token st) { WorkerLoop(st); });
  }

  ~Impl() {
    Shutdown();
    CURLM *mHandle = multiAtomic.exchange(nullptr, std::memory_order_acq_rel);
    if (mHandle) {
      curl_multi_cleanup(mHandle);
    }
    multi = nullptr;
  }

  void Shutdown() {
    shuttingDown.store(true, std::memory_order_release);
    stopRequested.store(true, std::memory_order_release);
    if (worker.joinable()) {
      worker.request_stop();
      if (CURLM *mHandle = multiAtomic.load(std::memory_order_acquire)) {
        curl_multi_wakeup(mHandle);
      }
      worker.join();
    }
  }

  void PushCompleted(std::vector<HttpCallback> callbacks,
                     HttpResponse response) {
    if (callbacks.empty()) {
      return;
    }
    std::scoped_lock lock(callbackMutex);
    completedCallbacks.push_back(
        CompletedDelivery{std::move(callbacks), std::move(response)});
  }

  bool StartEasyHandle(const std::shared_ptr<Transfer> &t) {
    CURL *easy = curl_easy_init();
    if (!easy) {
      return false;
    }

    t->responseBody.clear();
    t->responseHeaders.clear();
    t->responseOverflow = false;
    t->maxResponseBytes = options.maxResponseBytes;
    t->stopRequestedFlag = &stopRequested;

    curl_easy_setopt(easy, CURLOPT_URL, t->request.url.c_str());
    curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(easy, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(easy, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(easy, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
    curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR,
                     t->isLoopbackHttp ? "http,https" : "https");
    curl_easy_setopt(easy, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(easy, CURLOPT_ACCEPT_ENCODING, "");

    const long connectMs =
        t->request.connectTimeout.count() > 0
            ? static_cast<long>(t->request.connectTimeout.count())
            : static_cast<long>(options.connectTimeoutMs);
    long totalMs = static_cast<long>(t->request.totalTimeout.count());
    if (totalMs <= 0) {
      totalMs = IsBinaryRouteUrl(t->request.url)
                    ? static_cast<long>(options.binaryTimeoutMs)
                    : static_cast<long>(options.defaultTimeoutMs);
    }
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS, connectMs);
    curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, totalMs);

    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, &WriteBodyCallback);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, t.get());
    curl_easy_setopt(easy, CURLOPT_HEADERFUNCTION, &WriteHeaderCallback);
    curl_easy_setopt(easy, CURLOPT_HEADERDATA, t.get());
    curl_easy_setopt(easy, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(easy, CURLOPT_XFERINFOFUNCTION, &ProgressAbortCallback);
    curl_easy_setopt(easy, CURLOPT_XFERINFODATA, t.get());
    curl_easy_setopt(easy, CURLOPT_PRIVATE, t.get());

    switch (t->request.method) {
    case HttpMethod::Get:
      curl_easy_setopt(easy, CURLOPT_HTTPGET, 1L);
      break;
    case HttpMethod::Post:
      curl_easy_setopt(easy, CURLOPT_POST, 1L);
      curl_easy_setopt(easy, CURLOPT_POSTFIELDS, t->request.body.data());
      curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE,
                       static_cast<curl_off_t>(t->request.body.size()));
      break;
    case HttpMethod::Put:
      curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, "PUT");
      curl_easy_setopt(easy, CURLOPT_POSTFIELDS, t->request.body.data());
      curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE,
                       static_cast<curl_off_t>(t->request.body.size()));
      break;
    case HttpMethod::Delete:
      curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, "DELETE");
      if (!t->request.body.empty()) {
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, t->request.body.data());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE,
                         static_cast<curl_off_t>(t->request.body.size()));
      }
      break;
    }

    curl_slist *rawList = nullptr;
    rawList = curl_slist_append(rawList, "Expect:");
    for (const std::string &h : t->request.headers) {
      rawList = curl_slist_append(rawList, h.c_str());
    }
    t->headerList.reset(rawList);
    if (rawList) {
      curl_easy_setopt(easy, CURLOPT_HTTPHEADER, rawList);
    }

    if (curl_multi_add_handle(multi, easy) != CURLM_OK) {
      t->headerList.reset();
      curl_easy_cleanup(easy);
      return false;
    }
    t->easy = easy;
    return true;
  }

  void CleanupEasyHandle(const std::shared_ptr<Transfer> &t) {
    if (t->easy) {
      curl_multi_remove_handle(multi, t->easy);
      curl_easy_cleanup(t->easy);
      t->easy = nullptr;
    }
    t->headerList.reset();
  }

  void FinalizeTransfer(const std::shared_ptr<Transfer> &t,
                        HttpResponse resp) {
    std::vector<HttpCallback> callbacks;
    {
      std::scoped_lock lock(queueMutex);
      if (!t->dedupKey.empty()) {
        auto it = inFlightGets.find(t->dedupKey);
        if (it != inFlightGets.end() && it->second.get() == t.get()) {
          inFlightGets.erase(it);
        }
      }
      if (inFlightCount > 0) {
        --inFlightCount;
      }
      callbacks = std::move(t->callbacks);
    }
    PushCompleted(std::move(callbacks), std::move(resp));
  }

  void HandleDoneTransfer(const std::shared_ptr<Transfer> &t, CURLcode rc) {
    long httpStatus = 0;
    if (t->easy) {
      curl_easy_getinfo(t->easy, CURLINFO_RESPONSE_CODE, &httpStatus);
    }
    CleanupEasyHandle(t);

    if (stopRequested.load(std::memory_order_acquire)) {
      HttpResponse cancelled;
      cancelled.errorCode = "cancelled";
      cancelled.errorMessage = "HTTP client shut down";
      FinalizeTransfer(t, std::move(cancelled));
      return;
    }

    HttpResponse resp;
    resp.statusCode = static_cast<int>(httpStatus);
    resp.body = std::move(t->responseBody);
    resp.headers = std::move(t->responseHeaders);

    if (t->responseOverflow) {
      resp.transportOk = false;
      resp.statusCode = 0;
      resp.errorCode = "response_too_large";
      resp.errorMessage = "HTTP response exceeded maximum allowed size";
      FinalizeTransfer(t, std::move(resp));
      return;
    }

    if (const auto raIt = resp.headers.find("retry-after");
        raIt != resp.headers.end()) {
      resp.retryAfterSec = ParseRetryAfterSeconds(raIt->second);
    }

    if (rc == CURLE_OK && resp.statusCode > 0) {
      resp.transportOk = true;
      if (resp.statusCode >= 400 && !resp.body.empty()) {
        const auto parsed = nlohmann::json::parse(resp.body, nullptr, false);
        if (parsed.is_object()) {
          if (parsed.contains("error") && parsed["error"].is_string()) {
            resp.errorCode = parsed["error"].get<std::string>();
          }
          if (parsed.contains("message") && parsed["message"].is_string()) {
            resp.errorMessage = parsed["message"].get<std::string>();
          }
          if (resp.retryAfterSec == 0 && parsed.contains("retryAfterSec") &&
              parsed["retryAfterSec"].is_number_integer()) {
            resp.retryAfterSec =
                std::max(0, parsed["retryAfterSec"].get<int>());
          }
        }
      }

      // Never hammer on 503 quota_shed: surface immediately!
      if (resp.statusCode == 503 && resp.errorCode == "quota_shed") {
        FinalizeTransfer(t, std::move(resp));
        return;
      }

      const bool retryableStatus =
          resp.statusCode == 429 ||
          (resp.statusCode >= 500 && resp.statusCode <= 599);

      if (retryableStatus && t->attemptsMade <= t->maxRetries) {
        int delayMs = -1;
        if (resp.statusCode == 429 && resp.retryAfterSec > 0) {
          if (resp.retryAfterSec <= options.maxRetryAfterSec) {
            delayMs = resp.retryAfterSec * 1000;
          } else {
            // Bounded Retry-After exceeded; surface 429 immediately.
            FinalizeTransfer(t, std::move(resp));
            return;
          }
        } else {
          delayMs = ComputeFullJitterBackoffMs(
              options.baseBackoffMs, options.maxBackoffMs, t->attemptsMade - 1);
        }

        t->retryAt =
            SteadyClock::now() + std::chrono::milliseconds(delayMs);
        std::scoped_lock lock(queueMutex);
        retryPending.push_back(t);
        return;
      }

      if (resp.statusCode >= 400 && resp.errorCode.empty()) {
        resp.errorCode = "http_" + std::to_string(resp.statusCode);
        resp.errorMessage = "HTTP request failed with status " +
                            std::to_string(resp.statusCode);
      }
      FinalizeTransfer(t, std::move(resp));
      return;
    }

    // Transport error
    resp.transportOk = false;
    resp.statusCode = 0;
    resp.errorCode = CurlErrorCodeLabel(rc);
    resp.errorMessage = curl_easy_strerror(rc);

    if (IsTransientCurlError(rc) && t->attemptsMade <= t->maxRetries) {
      const int delayMs = ComputeFullJitterBackoffMs(
          options.baseBackoffMs, options.maxBackoffMs, t->attemptsMade - 1);
      t->retryAt = SteadyClock::now() + std::chrono::milliseconds(delayMs);
      std::scoped_lock lock(queueMutex);
      retryPending.push_back(t);
      return;
    }

    FinalizeTransfer(t, std::move(resp));
  }

  void WorkerLoop(std::stop_token st) {
    std::stop_callback stopCb(st, [this]() {
      stopRequested.store(true, std::memory_order_release);
      if (CURLM *mHandle = multiAtomic.load(std::memory_order_acquire)) {
        curl_multi_wakeup(mHandle);
      }
    });

    while (!st.stop_requested()) {
      // Promote queued and due-retry transfers into curl multi.
      std::vector<std::shared_ptr<Transfer>> toStart;
      int nextPollTimeoutMs = 100;
      {
        std::scoped_lock lock(queueMutex);
        const auto now = SteadyClock::now();
        for (auto it = retryPending.begin(); it != retryPending.end();) {
          if ((*it)->retryAt <= now) {
            toStart.push_back(*it);
            it = retryPending.erase(it);
          } else {
            const auto remainMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    (*it)->retryAt - now)
                    .count();
            if (remainMs >= 0 && remainMs < nextPollTimeoutMs) {
              nextPollTimeoutMs = std::max(1, static_cast<int>(remainMs));
            }
            ++it;
          }
        }
        while (!queued.empty()) {
          toStart.push_back(std::move(queued.front()));
          queued.pop_front();
        }
      }

      for (auto &t : toStart) {
        if (st.stop_requested()) {
          HttpResponse cancelled;
          cancelled.errorCode = "cancelled";
          cancelled.errorMessage = "HTTP client shut down";
          FinalizeTransfer(t, std::move(cancelled));
          continue;
        }
        t->attemptsMade += 1;
        if (StartEasyHandle(t)) {
          std::scoped_lock lock(queueMutex);
          active.push_back(t);
        } else {
          HttpResponse err;
          err.errorCode = "curl_init_failed";
          err.errorMessage = "Failed to initialize libcurl easy handle";
          FinalizeTransfer(t, std::move(err));
        }
      }

      if (st.stop_requested()) {
        break;
      }

      int stillRunning = 0;
      curl_multi_perform(multi, &stillRunning);

      // Drain completed easy handles from curl multi.
      int msgsLeft = 0;
      while (CURLMsg *msg = curl_multi_info_read(multi, &msgsLeft)) {
        if (msg->msg == CURLMSG_DONE) {
          CURL *easy = msg->easy_handle;
          void *priv = nullptr;
          curl_easy_getinfo(easy, CURLINFO_PRIVATE, &priv);
          const CURLcode rc = msg->data.result;

          std::shared_ptr<Transfer> found;
          {
            std::scoped_lock lock(queueMutex);
            for (auto it = active.begin(); it != active.end(); ++it) {
              if (it->get() == priv) {
                found = *it;
                active.erase(it);
                break;
              }
            }
          }
          if (found) {
            HandleDoneTransfer(found, rc);
          }
        }
      }

      if (st.stop_requested()) {
        break;
      }

      // Check if retryPending or queued became non-empty while performing.
      bool hasImmediateWork = false;
      {
        std::scoped_lock lock(queueMutex);
        if (!queued.empty()) {
          hasImmediateWork = true;
        } else if (!retryPending.empty()) {
          const auto now = SteadyClock::now();
          for (const auto &rt : retryPending) {
            if (rt->retryAt <= now) {
              hasImmediateWork = true;
              break;
            }
            const auto remainMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    rt->retryAt - now)
                    .count();
            if (remainMs >= 0 && remainMs < nextPollTimeoutMs) {
              nextPollTimeoutMs = std::max(1, static_cast<int>(remainMs));
            }
          }
        }
      }

      if (!hasImmediateWork && !st.stop_requested()) {
        curl_multi_poll(multi, nullptr, 0, nextPollTimeoutMs, nullptr);
      }
    }

    // Immediate teardown on stop_token cancellation.
    std::vector<std::shared_ptr<Transfer>> leftovers;
    {
      std::scoped_lock lock(queueMutex);
      for (auto &t : active) {
        leftovers.push_back(std::move(t));
      }
      active.clear();
      for (auto &t : queued) {
        leftovers.push_back(std::move(t));
      }
      queued.clear();
      for (auto &t : retryPending) {
        leftovers.push_back(std::move(t));
      }
      retryPending.clear();
      inFlightGets.clear();
      inFlightCount = 0;
    }

    for (auto &t : leftovers) {
      CleanupEasyHandle(t);
      HttpResponse cancelled;
      cancelled.errorCode = "cancelled";
      cancelled.errorMessage = "HTTP client shut down";
      PushCompleted(std::move(t->callbacks), std::move(cancelled));
    }
  }
};

HttpClient::HttpClient() : HttpClient(Options{}) {}

HttpClient::HttpClient(Options options)
    : m(std::make_unique<Impl>(std::move(options))) {}

HttpClient::~HttpClient() = default;

void HttpClient::Enqueue(HttpRequest request, HttpCallback callback) {
  if (!callback) {
    return;
  }

  if (m->shuttingDown.load(std::memory_order_acquire)) {
    HttpResponse resp;
    resp.errorCode = "cancelled";
    resp.errorMessage = "HTTP client is shutting down";
    m->PushCompleted({std::move(callback)}, std::move(resp));
    return;
  }

  bool isLoopbackHttp = false;
  std::string urlErr;
  if (!ValidateUrl(request.url, m->options.allowInsecureLoopbackHttp,
                   isLoopbackHttp, urlErr)) {
    HttpResponse resp;
    resp.errorCode = "insecure_url";
    resp.errorMessage = std::move(urlErr);
    m->PushCompleted({std::move(callback)}, std::move(resp));
    return;
  }

  const bool canDedup =
      request.method == HttpMethod::Get && request.body.empty();
  const std::string dedupKey = canDedup ? MakeGetDedupKey(request) : std::string{};

  bool wakeWorker = false;
  {
    std::scoped_lock lock(m->queueMutex);
    if (canDedup) {
      auto it = m->inFlightGets.find(dedupKey);
      if (it != m->inFlightGets.end()) {
        it->second->callbacks.push_back(std::move(callback));
        return;
      }
    }

    if (m->inFlightCount >= m->options.maxQueueSize) {
      HttpResponse fullResp;
      fullResp.errorCode = "queue_full";
      fullResp.errorMessage = "HTTP client request queue is full";
      m->PushCompleted({std::move(callback)}, std::move(fullResp));
      return;
    }

    auto transfer = std::make_shared<Transfer>();
    transfer->maxRetries =
        request.maxRetries >= 0 ? request.maxRetries : m->options.maxRetries;
    transfer->request = std::move(request);
    transfer->isLoopbackHttp = isLoopbackHttp;
    transfer->dedupKey = dedupKey;
    transfer->callbacks.push_back(std::move(callback));

    if (canDedup) {
      m->inFlightGets.emplace(dedupKey, transfer);
    }
    ++m->inFlightCount;
    m->queued.push_back(std::move(transfer));
    wakeWorker = true;
  }

  if (wakeWorker) {
    if (CURLM *mHandle = m->multiAtomic.load(std::memory_order_acquire)) {
      curl_multi_wakeup(mHandle);
    }
  }
}

void HttpClient::DrainCallbacks() {
  std::vector<CompletedDelivery> batch;
  {
    std::scoped_lock lock(m->callbackMutex);
    if (m->completedCallbacks.empty()) {
      return;
    }
    batch.swap(m->completedCallbacks);
  }

  for (auto &delivery : batch) {
    const size_t n = delivery.callbacks.size();
    for (size_t i = 0; i < n; ++i) {
      if (delivery.callbacks[i]) {
        if (i + 1 == n) {
          delivery.callbacks[i](std::move(delivery.response));
        } else {
          delivery.callbacks[i](delivery.response);
        }
      }
    }
  }
}

void HttpClient::Shutdown() { m->Shutdown(); }

size_t HttpClient::PendingCount() const {
  std::scoped_lock lock(m->queueMutex);
  return m->inFlightCount;
}

} // namespace Online
