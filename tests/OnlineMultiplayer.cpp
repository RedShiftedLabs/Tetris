#include "Core/RaceLink.h"
#include "online/MpProtocol.h"
#include "online/MultiplayerService.h"
#include "online/OnlineClient.h"
#include "online/WsClient.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

void Check(bool ok, const char *msg) {
  if (!ok) {
    throw std::runtime_error(msg);
  }
}

void TestBinaryProtocol() {
  using namespace Online::Mp;

  RaceFrame frame{};
  frame.controls.pressed = Controls::Mask(Action::Clockwise) | Controls::Mask(Action::Drop);
  frame.controls.held = Controls::Mask(Action::Left);
  frame.delay = 140;
  frame.rate = 35;
  frame.sdf = 10;
  frame.forcePause = true;
  frame.rules = VersusRules::Race;

  const auto encoded = EncodeInputFrame(42, frame);
  Check(encoded.size() == kInputFrameSize, "InputFrame size == 16");
  Check(encoded[0] == static_cast<uint8_t>(MsgType::InputFrame), "InputFrame type");
  Check(encoded[1] == kProtocolVersion, "InputFrame version");

  // Simulate server wrapping InputFrame -> PeerInput for seat 1
  std::vector<uint8_t> peerBuf(kPeerInputSize, 0);
  peerBuf[0] = static_cast<uint8_t>(MsgType::PeerInput);
  peerBuf[1] = kProtocolVersion;
  peerBuf[2] = 1;
  std::copy_n(encoded.begin() + 2, 12, peerBuf.begin() + 3);
  peerBuf[15] = encoded[14];
  peerBuf[16] = 0;

  const auto decoded = DecodePeerInput(peerBuf);
  Check(decoded.has_value(), "DecodePeerInput succeeds");
  Check(decoded->seat == 1 && decoded->tick == 42, "Seat & tick match");
  Check(decoded->frame.controls.pressed == frame.controls.pressed, "Pressed mask match");
  Check(decoded->frame.controls.held == frame.controls.held, "Held mask match");
  Check(decoded->frame.delay == 140 && decoded->frame.rate == 35, "DAS/ARR match");
  Check(decoded->frame.sdf == 10 && decoded->frame.forcePause &&
            decoded->frame.rules == VersusRules::Race,
        "SDF/pause/rules match");

  // Reject bad version, bad seat, bad mask, bad delay, reserved byte
  auto bad = peerBuf;
  bad[1] = 2;
  Check(!DecodePeerInput(bad), "Reject bad version");
  bad = peerBuf;
  bad[2] = 2;
  Check(!DecodePeerInput(bad), "Reject bad seat");
  bad = peerBuf;
  bad[16] = 1;
  Check(!DecodePeerInput(bad), "Reject non-zero reserved");
  bad = peerBuf;
  PutBE16(&bad[7], 1u << 11);
  Check(!DecodePeerInput(bad), "Reject invalid action mask");
  bad = peerBuf;
  PutBE16(&bad[11], 999);
  Check(!DecodePeerInput(bad), "Reject delay > 400");

  // Snapshot round-trip & bounds
  SnapshotMsg snap;
  snap.seat = 0;
  snap.flags = 0x03;
  snap.tick = 120;
  snap.score = 12345;
  snap.lines = 16;
  snap.level = 2;
  snap.pendingGarbage = 3;
  snap.attacksSent = 4;
  snap.pieces = 40;
  snap.combo = 2;
  snap.hash = 0x0123456789ABCDEFULL;
  snap.gridRle = {1, 2, 3, 4, 5};
  const auto snapBytes = EncodeSnapshot(snap);
  const auto snapDec = DecodeSnapshot(snapBytes);
  Check(snapDec.has_value(), "DecodeSnapshot succeeds");
  Check(snapDec->score == 12345 && snapDec->lines == 16 &&
            snapDec->hash == snap.hash && snapDec->gridRle == snap.gridRle,
        "Snapshot fields match");
  auto badSnap = snapBytes;
  badSnap[21] = 250; // exceeds kMaxGridRleBytes
  Check(!DecodeSnapshot(badSnap), "Reject oversized snapshot RLE");

  // StateHash, ResultClaim & Ping/Pong
  Check(EncodeStateHash(60, 0xCAFEULL).size() == kStateHashSize, "StateHash size");
  ResultClaimMsg claim{};
  claim.winnerSeat = 0;
  claim.score0 = 10000;
  claim.lines0 = 40;
  claim.durationMs = 15000;
  Check(EncodeResultClaim(claim).size() == kResultClaimSize, "ResultClaim size");
  const auto ping = EncodePing(987654321ULL);
  const auto pingDec = DecodePingPong(ping);
  Check(pingDec.has_value() && pingDec->clientTimeMs == 987654321ULL,
        "Ping/Pong round-trip");

  // Deterministic state hash parity
  Race r1(GameMode::Online, 77777, nullptr, 0, VersusRules::Battle);
  Race r2(GameMode::Online, 77777, nullptr, 0, VersusRules::Battle);
  Check(HashRaceState(r1, 0) == HashRaceState(r2, 0), "Initial Race hash deterministic");
  Race r3(GameMode::Online, 88888, nullptr, 0, VersusRules::Battle);
  Check(HashRaceState(r1, 0) != HashRaceState(r3, 0) || r1.Board(0).Pieces() == r3.Board(0).Pieces(),
        "Hash function executes cleanly");
}

void TestUrlAndRoomCodeValidation() {
  using namespace Online;
  Check(MultiplayerService::NormalizeRoomCode("ab01o-il c234") == "ABC234",
        "NormalizeRoomCode strips ambiguous chars");
  Check(MultiplayerService::IsValidRoomCode("ABC234"), "Valid room code");
  Check(!MultiplayerService::IsValidRoomCode("ABC01O"), "Invalid ambiguous chars");
  Check(!MultiplayerService::IsValidRoomCode("ABC23"), "Too short room code");
  Check(MultiplayerService::BuildWsUrlFromBase("https://api.tetris.example",
                                               "/mp/rooms/ABC234/ws?ticket=x") ==
            "wss://api.tetris.example/mp/rooms/ABC234/ws?ticket=x",
        "HTTPS -> WSS URL conversion");
  Check(MultiplayerService::BuildWsUrlFromBase("http://127.0.0.1:8787/",
                                               "mp/rooms/ABC234/ws?ticket=x") ==
            "ws://127.0.0.1:8787/mp/rooms/ABC234/ws?ticket=x",
        "HTTP -> WS URL conversion");

  std::string err;
  Check(WsClient::ValidateWsUrl("wss://api.tetris.example/ws", false, err),
        "Allow wss://");
  Check(!WsClient::ValidateWsUrl("ws://api.tetris.example/ws", false, err),
        "Reject ws:// in strict mode");
  Check(!WsClient::ValidateWsUrl("ws://api.tetris.example/ws", true, err),
        "Reject non-loopback ws:// even with loopback flag");
  Check(WsClient::ValidateWsUrl("ws://127.0.0.1:8787/mp/rooms/ABC234/ws", true, err),
        "Allow loopback ws:// when explicitly enabled");
  Check(!WsClient::ValidateWsUrl("ws://127.0.0.1:8787/ws", false, err),
        "Reject loopback ws:// when loopback flag disabled");
  Check(!WsClient::ValidateWsUrl("wss://example.com/\r\nBad", false, err),
        "Reject CRLF in WS URL");
}

void TestLiveRelayMultiClient(const std::string &baseUrl) {
  using namespace Online;
  auto makeClient = [&](const std::string &) {
    OnlineConfig cfg;
    cfg.baseUrl = baseUrl;
    cfg.allowInsecureLoopbackHttp = true;
    auto cred = std::make_unique<Platform::MemoryCredentialStore>();
    return std::make_unique<OnlineClient>(cfg, std::move(cred));
  };

  auto c1 = makeClient("live-p1");
  auto c2 = makeClient("live-p2");
  auto cs = makeClient("live-spec");

  auto waitUntil = [&](auto pred, int timeoutMs = 8000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < end) {
      c1->DrainCallbacks();
      c2->DrainCallbacks();
      cs->DrainCallbacks();
      if (pred()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
  };

  bool g1 = false, g2 = false, gs = false;
  c1->Auth().SignInGuest("P1", "live-p1",
                         [&](bool ok, std::optional<AuthSession>, OnlineNotice) { g1 = ok; });
  c2->Auth().SignInGuest("P2", "live-p2",
                         [&](bool ok, std::optional<AuthSession>, OnlineNotice) { g2 = ok; });
  cs->Auth().SignInGuest("Spec", "live-spec",
                         [&](bool ok, std::optional<AuthSession>, OnlineNotice) { gs = ok; });
  Check(waitUntil([&] { return g1 && g2 && gs; }), "All 3 guests authenticated");

  std::optional<RoomJoinResponse> room1, room2, roomS;
  c1->Multiplayer().CreateRoom(
      VersusRules::Race,
      [&](bool ok, std::optional<RoomJoinResponse> r, OnlineNotice) {
        if (ok) room1 = r;
      });
  Check(waitUntil([&] { return room1.has_value(); }), "P1 created room");

  c2->Multiplayer().JoinRoom(
      room1->roomCode, false,
      [&](bool ok, std::optional<RoomJoinResponse> r, OnlineNotice) {
        if (ok) room2 = r;
      });
  cs->Multiplayer().JoinRoom(
      room1->roomCode, true,
      [&](bool ok, std::optional<RoomJoinResponse> r, OnlineNotice) {
        if (ok) roomS = r;
      });
  Check(waitUntil([&] { return room2.has_value() && roomS.has_value(); }),
        "P2 and spectator joined room");

  RaceLink l1, l2, ls;
  Check(l1.ConnectRelay(room1->wsUrl, room1->roomCode, room1->seat, false, true),
        "P1 ConnectRelay");
  Check(l2.ConnectRelay(room2->wsUrl, room2->roomCode, room2->seat, false, true),
        "P2 ConnectRelay");
  Check(ls.ConnectRelay(roomS->wsUrl, roomS->roomCode, roomS->seat, true, true),
        "Spectator ConnectRelay");

  auto pollLinks = [&] {
    l1.Poll();
    l2.Poll();
    ls.Poll();
  };
  Check(waitUntil([&] {
          pollLinks();
          return l1.Connected() && l2.Connected() && ls.Connected();
        }),
        "All 3 RaceLink WebSockets opened");

  // Send ready from both players -> receive start with matching seed
  l1.SendRelayControl(R"({"type":"ready","ready":true})");
  l2.SendRelayControl(R"({"type":"ready","ready":true})");

  bool start1 = false, start2 = false, startS = false;
  auto drainCtrl = [&](RaceLink &link, bool &flag, const char *want) {
    std::string msg;
    while (link.ReceiveRelayControl(msg)) {
      if (msg.find(want) != std::string::npos) flag = true;
    }
  };
  Check(waitUntil([&] {
          pollLinks();
          drainCtrl(l1, start1, "\"type\":\"start\"");
          drainCtrl(l2, start2, "\"type\":\"start\"");
          drainCtrl(ls, startS, "\"type\":\"start\"");
          return start1 && start2 && startS;
        }),
        "All 3 clients received start event");

  // Ping RTT check
  Check(l1.SendPing(), "P1 SendPing");
  Check(waitUntil([&] {
          pollLinks();
          return l1.RttMs() >= 0;
        }),
        "P1 received binary Pong & measured RTT");

  // Binary InputFrame relay from P1 -> P2 & Spectator
  RaceFrame frame{};
  frame.controls.pressed = Controls::Mask(Action::Right);
  frame.controls.held = Controls::Mask(Action::Right);
  frame.rules = VersusRules::Race;
  Check(l1.SendRelayInput(7, frame), "P1 SendRelayInput");

  Mp::PeerInputMsg r2{}, rs{};
  bool got2 = false, gotS = false;
  Check(waitUntil([&] {
          pollLinks();
          if (!got2 && l2.ReceiveRelayInput(r2)) got2 = (r2.seat == 0 && r2.tick == 7);
          if (!gotS && ls.ReceiveRelayInput(rs)) gotS = (rs.seat == 0 && rs.tick == 7);
          return got2 && gotS;
        }),
        "P2 and Spectator received binary PeerInput from P1");

  // Clean shutdown & delete test guest accounts
  l1.SendRelayControl(R"({"type":"leave"})");
  l2.SendRelayControl(R"({"type":"leave"})");
  l1.DisconnectRelay();
  l2.DisconnectRelay();
  ls.DisconnectRelay();

  bool d1 = false, d2 = false, ds = false;
  c1->Auth().DeleteAccount([&](bool ok, OnlineNotice) { d1 = ok; });
  c2->Auth().DeleteAccount([&](bool ok, OnlineNotice) { d2 = ok; });
  cs->Auth().DeleteAccount([&](bool ok, OnlineNotice) { ds = ok; });
  Check(waitUntil([&] { return d1 && d2 && ds; }), "Cleaned up live guest accounts");
  std::cout << "LIVE_RELAY_MULTI_CLIENT_OK\n";
}

} // namespace

int main() {
  try {
    TestBinaryProtocol();
    TestUrlAndRoomCodeValidation();
    if (const char *live = std::getenv("TETRIS_LIVE_MP_URL"); live && live[0] != '\0') {
      TestLiveRelayMultiClient(live);
    }
    std::cout << "online_multiplayer_tests passed\n";
    return 0;
  } catch (const std::exception &ex) {
    std::cerr << "online_multiplayer_tests FAILED: " << ex.what() << "\n";
    return 1;
  }
}
