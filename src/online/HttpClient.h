#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Online {

enum class HttpMethod { Get, Post, Put, Delete };

struct HttpRequest {
  HttpMethod method = HttpMethod::Get;
  std::string url;
  std::vector<std::string> headers;
  std::string body;
  std::chrono::milliseconds connectTimeout{5000};
  // 0 = auto (30s for .tsav / sync / replay binary routes, 15s otherwise).
  std::chrono::milliseconds totalTimeout{0};
  // -1 = use HttpClient::Options::maxRetries.
  int maxRetries = -1;
};

struct HttpResponse {
  bool transportOk = false;
  int statusCode = 0;
  std::string body;
  std::unordered_map<std::string, std::string> headers;
  std::string errorCode;
  std::string errorMessage;
  int retryAfterSec = 0;

  [[nodiscard]] bool Is2xx() const noexcept {
    return transportOk && statusCode >= 200 && statusCode < 300;
  }

  [[nodiscard]] std::string Header(std::string_view lowerName) const;
};

using HttpCallback = std::function<void(HttpResponse)>;

class HttpClient {
public:
  struct Options {
    bool allowInsecureLoopbackHttp = false;
    int maxRetries = 3;
    int baseBackoffMs = 500;
    int maxBackoffMs = 16000;
    int maxRetryAfterSec = 16;
    int connectTimeoutMs = 5000;
    int defaultTimeoutMs = 15000;
    int binaryTimeoutMs = 30000;
    size_t maxQueueSize = 64;
    size_t maxResponseBytes = 4 * 1024 * 1024;
  };

  HttpClient();
  explicit HttpClient(Options options);
  ~HttpClient();

  HttpClient(const HttpClient &) = delete;
  HttpClient &operator=(const HttpClient &) = delete;

  void Enqueue(HttpRequest request, HttpCallback callback);
  void DrainCallbacks();
  void Shutdown();

  [[nodiscard]] size_t PendingCount() const;

  [[nodiscard]] static bool ValidateUrl(std::string_view url,
                                        bool allowInsecureLoopbackHttp,
                                        bool &isLoopbackHttp,
                                        std::string &errorOut);

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
