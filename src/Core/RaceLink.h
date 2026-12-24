#pragma once
#include "Race.h"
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
  void Poll();
  [[nodiscard]] bool Connected() const;
  [[nodiscard]] uint16_t LocalPort() const;
  [[nodiscard]] const std::string &Error() const;
  bool Send(const RaceFrame &frame, uint32_t seed);
  bool Receive(RaceFrame &frame, uint32_t &seed);

  static bool ParseEndpoint(const std::string &text, uint16_t defaultPort,
                            std::string &ipOut, uint16_t &portOut);

  void AdvertiseLan(uint16_t tcpPort, VersusRules rules, bool loopback = false);
  void ScanLan(uint16_t discoveryPort = DiscoveryPort);
  void StopLan();
  [[nodiscard]] const std::vector<LanRoom> &LanRooms() const;

private:
  struct Impl;
  struct LanImpl;
  std::unique_ptr<Impl> m;
  std::unique_ptr<LanImpl> d;
};
