#include "RaceLink.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>

int main() {
  RaceLink host;
  if (!host.Host(0, true)) {
    return 1;
  }
  auto wait = [&](auto ready) {
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do {
      if (ready()) {
        return true;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < end);
    return false;
  };
  {
    RaceLink peer;
    if (!peer.Join("127.0.0.1", host.LocalPort())) {
      return 1;
    }
    if (!wait([&] {
    host.Poll();
    peer.Poll();
    return host.Connected() && peer.Connected();
  }))
    return 2;
    constexpr uint32_t seed = 0xabcde123;
    Race a(GameMode::Online, seed), b(GameMode::Online, seed);
    for (int tick = 0; tick < 420; tick++) {
      RaceFrame local, remote, first, second;
      local.controls.pressed = tick % 41 ? 0 : Controls::Mask(Action::Drop);
      local.controls.held = tick % 77 < 20 ? Controls::Mask(Action::Left) : 0;
      remote.controls.pressed = tick % 44 ? 0 : Controls::Mask(Action::Counter);
      remote.controls.held = Controls::Mask(Action::Soft);
      remote.delay = 280;
      remote.rate = (tick == 100) ? 0 : 65;
      remote.sdf = (tick == 100) ? 0 : (tick == 101 ? 40 : 20);
      remote.forcePause = tick == 200;
      local.rules = (tick % 2) ? VersusRules::Race : VersusRules::Battle;
      if (tick == 225) {
        local.controls.pressed = Controls::Mask(Action::Pause);
      }
      if (!host.Send(local, seed) || !peer.Send(remote, 0)) {
        return 3;
      }
      uint32_t one = 0, two = 0;
      bool gotA = false, gotB = false;
      if (!wait([&] {
      host.Poll();
      peer.Poll();
      gotA = gotA || host.Receive(second, two);
      gotB = gotB || peer.Receive(first, one);
      return gotA && gotB;
    }))
      return 4;
      if (one != seed || two != 0 || second.delay != 280 ||
          second.rate != remote.rate || second.sdf != remote.sdf ||
          first.rules != local.rules) {
        return 5;
      }
      a.Tick(local, second);
      b.Tick(first, remote);
      if (a.Paused() != b.Paused() || a.Winner() != b.Winner()) {
        return 6;
      }
      for (int i : {
             0, 1
           }) {
        const auto &x = a.Board(i), &y = b.Board(i);
        if (x.Current().GetX() != y.Current().GetX() ||
            x.Current().GetY() != y.Current().GetY() ||
            x.GetScore() != y.GetScore() ||
            x.Current().GetRotation() != y.Current().GetRotation()) {
          return 7;
        }
        for (int row = 0; row < Grid::ACTUAL_HEIGHT; row++)
          for (int col = 0; col < Grid::WIDTH; col++)
            if (x.GetGrid().getCell(col, row) != y.GetGrid().getCell(col, row)) {
              return 8;
            }
      }
    }
  }
  if (!wait([&] {
  host.Poll();
  RaceFrame frame;
  uint32_t seed;
  host.Receive(frame, seed);
  return !host.Error().empty();
}))
  return 9;
  RaceLink invalid;
  if (invalid.Join("300.400.500.600")) {
    return 10;
  }

  std::string parsedIp;
  uint16_t parsedPort = 0;
  if (!RaceLink::ParseEndpoint("192.168.1.42:49000", RaceLink::Port, parsedIp,
                               parsedPort) ||
      parsedIp != "192.168.1.42" || parsedPort != 49000) {
    return 11;
  }
  if (!RaceLink::ParseEndpoint("10.0.0.5", 47835, parsedIp, parsedPort) ||
      parsedIp != "10.0.0.5" || parsedPort != 47835) {
    return 12;
  }
  if (!RaceLink::ParseEndpoint("", RaceLink::Port, parsedIp, parsedPort) ||
      parsedIp != "127.0.0.1" || parsedPort != RaceLink::Port) {
    return 13;
  }
  for (const char *bad : {
         ":80", "1.2.3.4:", "1.2.3.4:0", "1.2.3.4:70000", "1.2.3.4:abc",
         "1.2.3.4:1:2"
       }) {
    if (RaceLink::ParseEndpoint(bad, RaceLink::Port, parsedIp, parsedPort)) {
      return 14;
    }
  }

  // Loopback LAN discovery check (AdvertiseLan beacons on DiscoveryPort).
  RaceLink lanHost, scanner;
  if (lanHost.Host(0, true)) {
    const uint16_t tcpPort = lanHost.LocalPort();
    scanner.ScanLan();
    const bool found = wait([&] {
      lanHost.AdvertiseLan(tcpPort, VersusRules::Race, true);
      scanner.ScanLan();
      return std::ranges::any_of(scanner.LanRooms(), [&](const auto & room) {
        return room.ip == "127.0.0.1" && room.port == tcpPort &&
        room.rules == VersusRules::Race;
      });
    });
    lanHost.StopLan();
    scanner.StopLan();
    if (!found) {
      return 15;
    }
  }

  std::cout << "Local peers stayed synchronized and detected disconnect\n";
}
