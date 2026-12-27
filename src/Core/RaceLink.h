#pragma once
#include "Race.h"
#include "online/MpProtocol.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct LanRoom {
  std::string ip;
  uint16_t port = 47832;
  VersusRules rules = VersusRules::Battle;
};

class RaceLink {
public:
  static constexpr uint16_t Port = 47832;
  static constexpr uint16_t DiscoveryPort = Port + 1;

  RaceLink();
  ~RaceLink();
  bool Host(uint16_t port = Port, bool loopback = false);
  bool Join(const std::string &ipv4, uint16_t port = Port);
  bool ConnectRelay(const std::string &wsUrl, std::string roomCode, int seat,
                    bool isSpectator = false,
                    bool allowInsecureLoopbackWs = false);
  void DisconnectRelay();
  void Poll();
  [[nodiscard]] bool Connected() const;
  [[nodiscard]] bool IsRelay() const;
  [[nodiscard]] bool RelayConnecting() const;
  [[nodiscard]] uint16_t LocalPort() const;
  [[nodiscard]] const std::string &Error() const;
  [[nodiscard]] uint16_t CloseCode() const;
  [[nodiscard]] int Seat() const;
  [[nodiscard]] bool IsSpectator() const;
  [[nodiscard]] const std::string &RoomCode() const;
  [[nodiscard]] int RttMs() const;
  bool Send(const RaceFrame &frame, uint32_t seed);
  bool Receive(RaceFrame &frame, uint32_t &seed);

  // Relay-specific binary & JSON control helpers (no-op for direct TCP).
  bool SendRelayInput(uint32_t tick, const RaceFrame &frame);
  bool ReceiveRelayInput(Online::Mp::PeerInputMsg &out);
  bool SendRelayControl(const std::string &jsonText);
  bool ReceiveRelayControl(std::string &out);
  bool SendStateHash(uint32_t tick, uint64_t hash);
  bool SendSnapshot(const Online::Mp::SnapshotMsg &snap);
  bool ReceiveRelaySnapshot(Online::Mp::SnapshotMsg &out);
  bool SendResultClaim(const Online::Mp::ResultClaimMsg &claim);
  bool SendPing();

  static bool ParseEndpoint(const std::string &text, uint16_t defaultPort,
                            std::string &ipOut, uint16_t &portOut);

  void AdvertiseLan(uint16_t tcpPort, VersusRules rules, bool loopback = false);
  void ScanLan(uint16_t discoveryPort = DiscoveryPort);
  void StopLan();
  [[nodiscard]] const std::vector<LanRoom> &LanRooms() const;

private:
  struct Impl;
  struct LanImpl;
  struct RelayImpl;
  std::unique_ptr<Impl> m;
  std::unique_ptr<LanImpl> d;
  std::unique_ptr<RelayImpl> r;
};
