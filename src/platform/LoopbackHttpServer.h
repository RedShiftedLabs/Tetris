#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace Platform {

struct LoopbackCallbackResult {
  bool ok = false;
  bool cancelled = false;
  bool timedOut = false;
  std::string code;
  std::string state;
  std::string error;
  std::string errorDescription;
};

class LoopbackHttpServer {
public:
  LoopbackHttpServer();
  ~LoopbackHttpServer();

  LoopbackHttpServer(const LoopbackHttpServer &) = delete;
  LoopbackHttpServer &operator=(const LoopbackHttpServer &) = delete;

  [[nodiscard]] bool Bind();
  [[nodiscard]] bool BeginAccept(std::string expectedState);
  [[nodiscard]] bool Start(std::string expectedState);
  [[nodiscard]] uint16_t Port() const;
  [[nodiscard]] std::string RedirectUri() const;
  [[nodiscard]] LoopbackCallbackResult
  WaitForCallback(std::chrono::milliseconds timeout);
  void Cancel();

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Platform
