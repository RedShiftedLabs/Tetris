#pragma once
#include "Race.h"
#include <memory>
#include <string>

class RaceLink {
public:
  static constexpr uint16_t Port = 47832;
  RaceLink();
  ~RaceLink();
  bool Host(uint16_t port = Port, bool loopback = false);
  bool Join(const std::string &ipv4, uint16_t port = Port);
  void Poll();
  bool Connected() const;
  uint16_t LocalPort() const;
  const std::string &Error() const;
  bool Send(const RaceFrame &frame, uint32_t seed);
  bool Receive(RaceFrame &frame, uint32_t &seed);

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};
