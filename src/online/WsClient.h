#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Online {

enum class WsState { Disconnected, Connecting, Open, Closed, Error };

struct WsMessage {
  bool isBinary = false;
  std::string text;
  std::vector<uint8_t> binary;
};

// Non-blocking WSS/WS client backed by libcurl's WebSocket API (CONNECT_ONLY=2)
// running on a dedicated std::jthread. Never blocks render or gameplay threads.
class WsClient {
public:
  struct Options {
    bool allowInsecureLoopbackWs = false;
    int connectTimeoutMs = 7000;
    size_t maxTxQueue = 256;
    size_t maxRxQueue = 256;
    size_t maxBinaryBytes = 512;
    size_t maxTextBytes = 4096;
  };

  WsClient();
  explicit WsClient(Options options);
  ~WsClient();

  WsClient(const WsClient &) = delete;
  WsClient &operator=(const WsClient &) = delete;

  bool Connect(std::string_view url);
  void Disconnect();

  bool SendText(std::string text);
  bool SendBinary(std::vector<uint8_t> data);
  bool PopMessage(WsMessage &out);

  [[nodiscard]] WsState State() const noexcept;
  [[nodiscard]] bool IsOpen() const noexcept;
  [[nodiscard]] std::string LastError() const;
  [[nodiscard]] uint16_t CloseCode() const noexcept;

  [[nodiscard]] static bool ValidateWsUrl(std::string_view url,
                                          bool allowInsecureLoopbackWs,
                                          std::string &errorOut);

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
