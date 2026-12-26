#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "RaceLink.h"
#include "online/WsClient.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>

namespace {
#ifdef _WIN32
  using Socket = SOCKET;
  using Length = int;
  constexpr auto Invalid = INVALID_SOCKET;
  bool Again() {
    int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS || e == WSAEINTR;
  }
  bool NonBlocking(Socket s) {
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0;
  }
  void Close(Socket s) {
    if (s != Invalid) {
      closesocket(s);
    }
  }
#else
  using Socket = int;
  using Length = socklen_t;
  constexpr auto Invalid = -1;
  bool Again() {
    return errno == EINPROGRESS || errno == EAGAIN || errno == EWOULDBLOCK ||
           errno == EINTR;
  }
  bool NonBlocking(Socket s) {
#ifdef SO_NOSIGPIPE
    int on = 1;
    if (setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)) < 0) {
      return false;
    }
#endif
    return fcntl(s, F_SETFL, O_NONBLOCK) == 0;
  }
  void Close(Socket s) {
    if (s != Invalid) {
      close(s);
    }
  }
#endif
  using Clock = std::chrono::steady_clock;
  using Packet = std::array<uint8_t, 16>;
  void Put(Packet &data, int i, uint16_t n) {
    data[i] = n >> 8;
    data[i + 1] = n & 255;
  }
  uint16_t Get(const Packet &data, int i) {
    return (data[i] << 8) | data[i + 1];
  }
} // namespace

struct RaceLink::Impl {
  enum class State { Idle, Waiting, Connecting, Ready };
  State state = State::Idle;
  Socket fd = Invalid;
  std::string error;
  Clock::time_point last;
  Packet tx{}, rx{};
  size_t sent = tx.size(), received = 0;
#ifdef _WIN32
  WSADATA wsa {};
  bool initialized = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
  ~Impl() {
    Close(fd);
#ifdef _WIN32
    if (initialized) {
      WSACleanup();
    }
#endif
  }
  bool Fail(const char *reason) {
    error = reason;
    Close(fd);
    fd = Invalid;
    state = State::Idle;
    return false;
  }
  bool Open() {
    fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == Invalid || !NonBlocking(fd)) {
      return Fail("Network unavailable");
    }
    last = Clock::now();
    return true;
  }
  void Ready() {
    int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY,
               reinterpret_cast<const char *>(&on), sizeof(on));
    state = State::Ready;
    last = Clock::now();
  }
  void Flush() {
    if (sent == tx.size()) {
      return;
    }
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    auto n = send(fd, reinterpret_cast<const char *>(tx.data() + sent),
                  int(tx.size() - sent), flags);
    if (n > 0) {
      sent += n;
    } else if (n == 0 || !Again()) {
      Fail("Peer disconnected");
    }
  }
};

struct RaceLink::LanImpl {
  Socket tx = Invalid;
  Socket rx = Invalid;
  uint16_t rxPort = 0;
  Clock::time_point lastBeacon{};
  struct Entry {
    LanRoom room;
    Clock::time_point seen;
  };
  std::vector<Entry> entries;
  std::vector<LanRoom> publicRooms;

  ~LanImpl() {
    Reset();
  }
  void Reset() {
    Close(tx);
    Close(rx);
    tx = Invalid;
    rx = Invalid;
    rxPort = 0;
    entries.clear();
    publicRooms.clear();
  }
  bool EnsureTx() {
    if (tx != Invalid) {
      return true;
    }
    tx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (tx == Invalid || !NonBlocking(tx)) {
      Close(tx);
      tx = Invalid;
      return false;
    }
    int broadcast = 1;
    setsockopt(tx, SOL_SOCKET, SO_BROADCAST,
               reinterpret_cast<const char *>(&broadcast), sizeof(broadcast));
    return true;
  }
  bool EnsureRx(uint16_t port) {
    if (rx != Invalid && rxPort == port) {
      return true;
    }
    Close(rx);
    rx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (rx == Invalid || !NonBlocking(rx)) {
      Close(rx);
      rx = Invalid;
      return false;
    }
    int on = 1;
    setsockopt(rx, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char *>(&on), sizeof(on));
#ifdef SO_REUSEPORT
    setsockopt(rx, SOL_SOCKET, SO_REUSEPORT,
               reinterpret_cast<const char *>(&on), sizeof(on));
#endif
    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(rx, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
      Close(rx);
      rx = Invalid;
      return false;
    }
    rxPort = port;
    return true;
  }
};

struct RaceLink::RelayImpl {
  std::unique_ptr<Online::WsClient> ws;
  std::string roomCode;
  std::string error;
  int seat = 0;
  bool isSpectator = false;
  uint32_t txTick = 0;
  int rttMs = -1;
  uint16_t closeCode = 0;
  Clock::time_point lastPing{};
  std::deque<std::string> controlRx;
  std::deque<Online::Mp::PeerInputMsg> inputRx;
  std::deque<Online::Mp::SnapshotMsg> snapRx;

  void Drain() {
    if (!ws) {
      return;
    }
    Online::WsMessage msg;
    while (ws->PopMessage(msg)) {
      if (!msg.isBinary) {
        if (controlRx.size() >= 128) {
          controlRx.pop_front();
        }
        controlRx.push_back(std::move(msg.text));
      } else if (!msg.binary.empty()) {
        const auto type = static_cast<Online::Mp::MsgType>(msg.binary[0]);
        if (type == Online::Mp::MsgType::PeerInput) {
          if (auto pi = Online::Mp::DecodePeerInput(msg.binary)) {
            if (inputRx.size() >= 256) {
              inputRx.pop_front();
            }
            inputRx.push_back(*pi);
          }
        } else if (type == Online::Mp::MsgType::Snapshot) {
          if (auto snap = Online::Mp::DecodeSnapshot(msg.binary)) {
            if (snapRx.size() >= 64) {
              snapRx.pop_front();
            }
            snapRx.push_back(std::move(*snap));
          }
        } else if (type == Online::Mp::MsgType::Pong) {
          if (auto pong = Online::Mp::DecodePingPong(msg.binary)) {
            const uint64_t nowMs = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    Clock::now().time_since_epoch())
                    .count());
            if (nowMs >= pong->clientTimeMs) {
              rttMs = static_cast<int>(std::min<uint64_t>(
                  nowMs - pong->clientTimeMs, 9999));
            }
          }
        }
      }
    }
    const auto st = ws->State();
    if (st == Online::WsState::Error) {
      error = ws->LastError().empty() ? "Relay connection error" : ws->LastError();
      closeCode = ws->CloseCode();
    } else if (st == Online::WsState::Closed && error.empty()) {
      closeCode = ws->CloseCode();
      error = closeCode == 1000 ? "Disconnected from room"
                                : "Relay connection closed";
    }
  }
};

RaceLink::RaceLink()
  : m(std::make_unique<Impl>()), d(std::make_unique<LanImpl>()) {}
RaceLink::~RaceLink() = default;
bool RaceLink::Connected() const {
  if (r && r->ws) {
    return r->ws->IsOpen();
  }
  return m->state == Impl::State::Ready;
}
bool RaceLink::IsRelay() const {
  return r != nullptr;
}
bool RaceLink::RelayConnecting() const {
  return r && r->ws && r->ws->State() == Online::WsState::Connecting;
}
const std::string &RaceLink::Error() const {
  if (r) {
    return r->error;
  }
  return m->error;
}
uint16_t RaceLink::CloseCode() const {
  return r ? r->closeCode : 0;
}
int RaceLink::Seat() const {
  return r ? r->seat : 0;
}
bool RaceLink::IsSpectator() const {
  return r && r->isSpectator;
}
const std::string &RaceLink::RoomCode() const {
  static const std::string kEmpty;
  return r ? r->roomCode : kEmpty;
}
int RaceLink::RttMs() const {
  return r ? r->rttMs : -1;
}
bool RaceLink::ConnectRelay(const std::string &wsUrl, std::string roomCode,
                            int seat, bool isSpectator,
                            bool allowInsecureLoopbackWs) {
  m = std::make_unique<Impl>();
  d->Reset();
  r = std::make_unique<RelayImpl>();
  r->roomCode = std::move(roomCode);
  r->seat = seat;
  r->isSpectator = isSpectator;
  Online::WsClient::Options opts;
  opts.allowInsecureLoopbackWs = allowInsecureLoopbackWs;
  r->ws = std::make_unique<Online::WsClient>(opts);
  if (!r->ws->Connect(wsUrl)) {
    r->error = r->ws->LastError();
    return false;
  }
  r->lastPing = Clock::now();
  return true;
}
void RaceLink::DisconnectRelay() {
  if (r && r->ws) {
    r->ws->Disconnect();
  }
  r.reset();
}
uint16_t RaceLink::LocalPort() const {
  if (r) {
    return 0;
  }
  sockaddr_in addr{};
  Length len = sizeof(addr);
  if (getsockname(m->fd, reinterpret_cast<sockaddr *>(&addr), &len) != 0) {
    return 0;
  }
  return ntohs(addr.sin_port);
}
bool RaceLink::Host(uint16_t port, bool loopback) {
  r.reset();
  m = std::make_unique<Impl>();
  if (!m->Open()) {
    return false;
  }
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
#ifndef _WIN32
  int on = 1;
  setsockopt(m->fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
#endif
  if (bind(m->fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
      listen(m->fd, 1) != 0) {
    return m->Fail("Cannot host on this port");
  }
  m->state = Impl::State::Waiting;
  return true;
}
bool RaceLink::Join(const std::string &ipv4, uint16_t port) {
  r.reset();
  m = std::make_unique<Impl>();
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (inet_pton(AF_INET, ipv4.c_str(), &addr.sin_addr) != 1) {
    return m->Fail("Enter a valid IPv4 address");
  }
  if (!m->Open()) {
    return false;
  }
  if (connect(m->fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
    m->Ready();
  } else if (Again()) {
    m->state = Impl::State::Connecting;
  } else {
    return m->Fail("Could not connect");
  }
  return true;
}

void RaceLink::Poll() {
  if (r) {
    r->Drain();
    if (r->ws && r->ws->IsOpen() &&
        Clock::now() - r->lastPing >= std::chrono::seconds(2)) {
      SendPing();
      r->lastPing = Clock::now();
    }
    return;
  }
  using State = Impl::State;
  if (m->state == State::Idle) {
    return;
  }
  if (m->state == State::Waiting) {
    auto client = accept(m->fd, nullptr, nullptr);
    if (client == Invalid) {
      if (!Again()) {
        m->Fail("Could not accept player");
      }
      return;
    }
    Close(m->fd);
    m->fd = client;
    if (!NonBlocking(client)) {
      m->Fail("Could not open match");
      return;
    }
    m->Ready();
  }
  if (m->state != State::Waiting &&
      Clock::now() - m->last > std::chrono::seconds(12)) {
    m->Fail("Connection timed out");
    return;
  }
  if (m->state == State::Connecting) {
#ifdef _WIN32
    fd_set write, except;
    FD_ZERO(&write);
    FD_ZERO(&except);
    FD_SET(m->fd, &write);
    FD_SET(m->fd, &except);
    timeval timeout{};
    int result = select(0, nullptr, &write, &except, &timeout);
#else
    pollfd writable {m->fd, POLLOUT, 0};
    int result = poll(&writable, 1, 0);
#endif
    if (!result) {
      return;
    }
    int error = 0;
    Length size = sizeof(error);
    if (result < 0 ||
        getsockopt(m->fd, SOL_SOCKET, SO_ERROR,
                   reinterpret_cast<char *>(&error), &size) != 0 ||
        error) {
      m->Fail("Could not connect");
      return;
    }
    m->Ready();
  }
  m->Flush();
}

// One fixed-size big-endian input frame per simulation tick, in TCP order.
// No raw structs, platform-specific enum layouts or remote board data.
bool RaceLink::Send(const RaceFrame &frame, uint32_t seed) {
  if (r) {
    return SendRelayInput(r->txTick++, frame);
  }
  if (!Connected() || m->sent != m->tx.size()) {
    return false;
  }
  auto &data = m->tx;
  uint8_t sdfIdx = 0;
  for (size_t i = 0; i < SdfWireOrder.size(); ++i) {
    if (SdfWireOrder[i] == frame.sdf) {
      sdfIdx = static_cast<uint8_t>(i);
      break;
    }
  }
  const uint8_t flags = static_cast<uint8_t>(frame.forcePause) |
                        (static_cast<uint8_t>(frame.rules) << 1) |
                        static_cast<uint8_t>((sdfIdx & 7u) << 2);
  data = {'T', 'R', 1, flags};
  Put(data, 4, static_cast<uint16_t>((seed >> 16) & 0xFFFFu));
  Put(data, 6, static_cast<uint16_t>(seed & 0xFFFFu));
  Put(data, 8, frame.controls.pressed);
  Put(data, 10, frame.controls.held);
  Put(data, 12, static_cast<uint16_t>(std::clamp(frame.delay, 0, 65535)));
  Put(data, 14, static_cast<uint16_t>(std::clamp(frame.rate, 0, 65535)));
  m->sent = 0;
  m->Flush();
  return Connected();
}
bool RaceLink::Receive(RaceFrame &frame, uint32_t &seed) {
  if (r) {
    Online::Mp::PeerInputMsg pi;
    if (!ReceiveRelayInput(pi)) {
      return false;
    }
    frame = pi.frame;
    seed = 0;
    return true;
  }
  if (!Connected()) {
    return false;
  }
  auto &data = m->rx;
  auto n = recv(m->fd, reinterpret_cast<char *>(data.data() + m->received),
                int(data.size() - m->received), 0);
  if (n <= 0) {
    if (n == 0 || !Again()) {
      m->Fail("Peer disconnected");
    }
    return false;
  }
  m->received += n;
  if (m->received < data.size()) {
    return false;
  }
  m->received = 0;
  m->last = Clock::now();
  const auto sdfIdx = static_cast<uint8_t>((data[3] >> 2) & 7u);
  if (data[0] != 'T' || data[1] != 'R' || data[2] != 1 || data[3] > 0x1F ||
      sdfIdx >= SdfWireOrder.size() || Get(data, 8) >= (1 << ActionCount) ||
      Get(data, 10) >= (1 << ActionCount) || Get(data, 12) > 400 ||
      Get(data, 14) > 150) {
    return m->Fail("Incompatible match data");
  }
  seed = (uint32_t(Get(data, 4)) << 16) | Get(data, 6);
  frame = {{Get(data, 8), Get(data, 10)},
    Get(data, 12),
    Get(data, 14),
    SdfWireOrder[sdfIdx],
    (data[3] & 1) != 0,
    static_cast<VersusRules>((data[3] >> 1) & 1)
  };
  return true;
}

bool RaceLink::SendRelayInput(uint32_t tick, const RaceFrame &frame) {
  if (!r || !r->ws || !r->ws->IsOpen() || r->isSpectator) {
    return false;
  }
  return r->ws->SendBinary(Online::Mp::EncodeInputFrame(tick, frame));
}
bool RaceLink::ReceiveRelayInput(Online::Mp::PeerInputMsg &out) {
  if (!r || r->inputRx.empty()) {
    return false;
  }
  out = r->inputRx.front();
  r->inputRx.pop_front();
  return true;
}
bool RaceLink::SendRelayControl(const std::string &jsonText) {
  if (!r || !r->ws || !r->ws->IsOpen()) {
    return false;
  }
  return r->ws->SendText(jsonText);
}
bool RaceLink::ReceiveRelayControl(std::string &out) {
  if (!r || r->controlRx.empty()) {
    return false;
  }
  out = std::move(r->controlRx.front());
  r->controlRx.pop_front();
  return true;
}
bool RaceLink::SendStateHash(uint32_t tick, uint64_t hash) {
  if (!r || !r->ws || !r->ws->IsOpen() || r->isSpectator) {
    return false;
  }
  return r->ws->SendBinary(Online::Mp::EncodeStateHash(tick, hash));
}
bool RaceLink::SendSnapshot(const Online::Mp::SnapshotMsg &snap) {
  if (!r || !r->ws || !r->ws->IsOpen() || r->isSpectator) {
    return false;
  }
  return r->ws->SendBinary(Online::Mp::EncodeSnapshot(snap));
}
bool RaceLink::ReceiveRelaySnapshot(Online::Mp::SnapshotMsg &out) {
  if (!r || r->snapRx.empty()) {
    return false;
  }
  out = std::move(r->snapRx.front());
  r->snapRx.pop_front();
  return true;
}
bool RaceLink::SendResultClaim(const Online::Mp::ResultClaimMsg &claim) {
  if (!r || !r->ws || !r->ws->IsOpen() || r->isSpectator) {
    return false;
  }
  return r->ws->SendBinary(Online::Mp::EncodeResultClaim(claim));
}
bool RaceLink::SendPing() {
  if (!r || !r->ws || !r->ws->IsOpen()) {
    return false;
  }
  const uint64_t nowMs = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          Clock::now().time_since_epoch())
          .count());
  return r->ws->SendBinary(Online::Mp::EncodePing(nowMs));
}

bool RaceLink::ParseEndpoint(const std::string &text, uint16_t defaultPort,
                             std::string &ipOut, uint16_t &portOut) {
  if (text.empty()) {
    ipOut = "127.0.0.1";
    portOut = defaultPort;
    return true;
  }
  const auto colon = text.find(':');
  if (colon == std::string::npos) {
    ipOut = text;
    portOut = defaultPort;
    return true;
  }
  if (text.find(':', colon + 1) != std::string::npos || colon == 0 ||
      colon + 1 >= text.size()) {
    return false;
  }
  unsigned long parsed = 0;
  for (size_t i = colon + 1; i < text.size(); ++i) {
    const char c = text[i];
    if (c < '0' || c > '9') {
      return false;
    }
    parsed = parsed * 10 + static_cast<unsigned long>(c - '0');
    if (parsed > 65535) {
      return false;
    }
  }
  if (parsed == 0) {
    return false;
  }
  ipOut = text.substr(0, colon);
  portOut = static_cast<uint16_t>(parsed);
  return true;
}

void RaceLink::AdvertiseLan(uint16_t tcpPort, VersusRules rules,
                            bool loopback) {
  if (!d || tcpPort == 0 || !d->EnsureTx()) {
    return;
  }
  const auto now = Clock::now();
  if (d->lastBeacon != Clock::time_point{} &&
      now - d->lastBeacon < std::chrono::milliseconds(400)) {
    return;
  }
  d->lastBeacon = now;

  std::array<uint8_t, 8> beacon{
    'T', 'L', 'A', 'N', 1, static_cast<uint8_t>(rules),
    static_cast<uint8_t>(tcpPort >> 8), static_cast<uint8_t>(tcpPort & 255)};

  auto sendTo = [&](uint32_t ipv4HostOrder) {
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(DiscoveryPort);
    dst.sin_addr.s_addr = htonl(ipv4HostOrder);
    sendto(d->tx, reinterpret_cast<const char *>(beacon.data()),
           int(beacon.size()), 0, reinterpret_cast<sockaddr *>(&dst),
           sizeof(dst));
  };
  sendTo(INADDR_LOOPBACK);
  if (!loopback) {
    sendTo(INADDR_BROADCAST);
  }
}

void RaceLink::ScanLan(uint16_t discoveryPort) {
  if (!d || !d->EnsureRx(discoveryPort)) {
    return;
  }
  const auto now = Clock::now();
  std::array<uint8_t, 16> buf{};
  for (int iter = 0; iter < 16; ++iter) {
    sockaddr_in src{};
    Length len = sizeof(src);
    auto n = recvfrom(d->rx, reinterpret_cast<char *>(buf.data()),
                      int(buf.size()), 0, reinterpret_cast<sockaddr *>(&src),
                      &len);
    if (n <= 0) {
      break;
    }
    if (n < 8 || buf[0] != 'T' || buf[1] != 'L' || buf[2] != 'A' ||
        buf[3] != 'N' || buf[4] != 1 || buf[5] > 1) {
      continue;
    }
    const uint16_t tcpPort = (uint16_t(buf[6]) << 8) | buf[7];
    if (tcpPort == 0) {
      continue;
    }
    char ipBuf[INET_ADDRSTRLEN] {};
    if (!inet_ntop(AF_INET, &src.sin_addr, ipBuf, sizeof(ipBuf))) {
      continue;
    }
    const std::string ip(ipBuf);
    const auto rules = static_cast<VersusRules>(buf[5]);
    auto it = std::find_if(d->entries.begin(), d->entries.end(),
    [&](const LanImpl::Entry & e) {
      return e.room.ip == ip && e.room.port == tcpPort;
    });
    if (it != d->entries.end()) {
      it->room.rules = rules;
      it->seen = now;
    } else {
      d->entries.push_back({{ip, tcpPort, rules}, now});
    }
  }
  d->entries.erase(std::remove_if(d->entries.begin(), d->entries.end(),
  [&](const LanImpl::Entry & e) {
    return now - e.seen >
           std::chrono::milliseconds(2500);
  }),
  d->entries.end());
  d->publicRooms.clear();
  for (const auto &e : d->entries) {
    d->publicRooms.push_back(e.room);
  }
}

void RaceLink::StopLan() {
  if (d) {
    d->Reset();
  }
}

const std::vector<LanRoom> &RaceLink::LanRooms() const {
  static const std::vector<LanRoom> empty;
  return d ? d->publicRooms : empty;
}
