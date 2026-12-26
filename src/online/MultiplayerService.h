#pragma once

#include "AuthService.h"
#include "GameMode.h"
#include "HttpClient.h"
#include "OnlineTypes.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Online {

struct RoomJoinResponse {
  std::string roomCode;
  uint8_t seat = 0; // 0/1 player, 255 spectator
  bool isSpectator = false;
  VersusRules rules = VersusRules::Battle;
  std::string wsTicket;
  std::string wsUrl;
  int64_t expiresAtMs = 0;
};

struct MatchmakeResponse {
  bool matched = false;
  std::string ticketId;
  std::string roomCode;
  uint8_t seat = 0;
  VersusRules rules = VersusRules::Battle;
  std::string wsTicket;
  std::string wsUrl;
  int pollAfterMs = 1000;
  int64_t expiresAtMs = 0;
};

struct MatchHistoryItem {
  std::string id;
  std::string roomCode;
  VersusRules rules = VersusRules::Battle;
  int winnerSeat = 2;
  std::string endReason;
  int durationMs = 0;
  int64_t endedAtMs = 0;
  int mySeat = 0;
  int myScore = 0;
  int myLines = 0;
  int myAttacks = 0;
  std::string myResult;
  std::string opponentHandle;
  int opponentScore = 0;
  int opponentLines = 0;
};

class MultiplayerService {
public:
  using RoomJoinCallback =
      std::function<void(bool ok, std::optional<RoomJoinResponse> result,
                         OnlineNotice notice)>;
  using MatchmakeCallback =
      std::function<void(bool ok, std::optional<MatchmakeResponse> result,
                         OnlineNotice notice)>;
  using CancelCallback = std::function<void(bool ok, OnlineNotice notice)>;
  using HistoryCallback =
      std::function<void(bool ok, std::vector<MatchHistoryItem> matches,
                         OnlineNotice notice)>;

  MultiplayerService(HttpClient &http, AuthService &auth, OnlineConfig config);
  ~MultiplayerService();

  MultiplayerService(const MultiplayerService &) = delete;
  MultiplayerService &operator=(const MultiplayerService &) = delete;

  void UpdateConfig(OnlineConfig config);
  void Shutdown();

  void CreateRoom(VersusRules rules, RoomJoinCallback callback);
  void JoinRoom(std::string_view roomCode, bool spectator,
                RoomJoinCallback callback);
  void JoinMatchmaking(VersusRules rules, MatchmakeCallback callback);
  void PollMatchmaking(std::string_view ticketId, MatchmakeCallback callback);
  void CancelMatchmaking(std::string_view ticketId, CancelCallback callback);
  void FetchMatchHistory(int limit, HistoryCallback callback);

  [[nodiscard]] static std::string
  BuildWsUrlFromBase(std::string_view httpBaseUrl, std::string_view wsPath);
  [[nodiscard]] static bool IsValidRoomCode(std::string_view code) noexcept;
  [[nodiscard]] static std::string NormalizeRoomCode(std::string_view raw);

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
