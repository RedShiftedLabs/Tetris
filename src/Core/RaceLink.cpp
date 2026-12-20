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
#include <chrono>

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
  if (s != Invalid)
    closesocket(s);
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
  if (setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)) < 0)
    return false;
#endif
  return fcntl(s, F_SETFL, O_NONBLOCK) == 0;
}
void Close(Socket s) {
  if (s != Invalid)
    close(s);
}
#endif
using Clock = std::chrono::steady_clock;
using Packet = std::array<uint8_t, 16>;
void Put(Packet &data, int i, uint16_t n) {
  data[i] = n >> 8;
  data[i + 1] = n & 255;
}
uint16_t Get(const Packet &data, int i) { return (data[i] << 8) | data[i + 1]; }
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
  WSADATA wsa{};
  bool initialized = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
  ~Impl() {
    Close(fd);
#ifdef _WIN32
    if (initialized)
      WSACleanup();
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
    if (fd == Invalid || !NonBlocking(fd))
      return Fail("Network unavailable");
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
    if (sent == tx.size())
      return;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    auto n = send(fd, reinterpret_cast<const char *>(tx.data() + sent),
                  int(tx.size() - sent), flags);
    if (n > 0)
      sent += n;
    else if (n == 0 || !Again())
      Fail("Peer disconnected");
  }
};

RaceLink::RaceLink() : m(std::make_unique<Impl>()) {}
RaceLink::~RaceLink() = default;
bool RaceLink::Connected() const { return m->state == Impl::State::Ready; }
const std::string &RaceLink::Error() const { return m->error; }
uint16_t RaceLink::LocalPort() const {
  sockaddr_in addr{};
  Length len = sizeof(addr);
  if (getsockname(m->fd, reinterpret_cast<sockaddr *>(&addr), &len) != 0)
    return 0;
  return ntohs(addr.sin_port);
}
bool RaceLink::Host(uint16_t port, bool loopback) {
  m = std::make_unique<Impl>();
  if (!m->Open())
    return false;
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
#ifndef _WIN32
  int on = 1;
  setsockopt(m->fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
#endif
  if (bind(m->fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
      listen(m->fd, 1) != 0)
    return m->Fail("Cannot host on this port");
  m->state = Impl::State::Waiting;
  return true;
}
bool RaceLink::Join(const std::string &ipv4, uint16_t port) {
  m = std::make_unique<Impl>();
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (inet_pton(AF_INET, ipv4.c_str(), &addr.sin_addr) != 1)
    return m->Fail("Enter a valid IPv4 address");
  if (!m->Open())
    return false;
  if (connect(m->fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0)
    m->Ready();
  else if (Again())
    m->state = Impl::State::Connecting;
  else
    return m->Fail("Could not connect");
  return true;
}

void RaceLink::Poll() {
  using State = Impl::State;
  if (m->state == State::Idle)
    return;
  if (m->state == State::Waiting) {
    auto client = accept(m->fd, nullptr, nullptr);
    if (client == Invalid) {
      if (!Again())
        m->Fail("Could not accept player");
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
  if (Clock::now() - m->last > std::chrono::seconds(12)) {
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
    pollfd writable{m->fd, POLLOUT, 0};
    int result = poll(&writable, 1, 0);
#endif
    if (!result)
      return;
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
  if (!Connected() || m->sent != m->tx.size())
    return false;
  auto &data = m->tx;
  data = {'T', 'R', 1, uint8_t(frame.forcePause)};
  Put(data, 4, seed >> 16);
  Put(data, 6, seed & 65535);
  Put(data, 8, frame.controls.pressed);
  Put(data, 10, frame.controls.held);
  Put(data, 12, frame.delay);
  Put(data, 14, frame.rate);
  m->sent = 0;
  m->Flush();
  return Connected();
}
bool RaceLink::Receive(RaceFrame &frame, uint32_t &seed) {
  if (!Connected())
    return false;
  auto &data = m->rx;
  auto n = recv(m->fd, reinterpret_cast<char *>(data.data() + m->received),
                int(data.size() - m->received), 0);
  if (n <= 0) {
    if (n == 0 || !Again())
      m->Fail("Peer disconnected");
    return false;
  }
  m->received += n;
  if (m->received < data.size())
    return false;
  m->received = 0;
  m->last = Clock::now();
  if (data[0] != 'T' || data[1] != 'R' || data[2] != 1 || data[3] > 1 ||
      Get(data, 8) >= (1 << ActionCount) ||
      Get(data, 10) >= (1 << ActionCount) || Get(data, 12) > 400 ||
      Get(data, 14) < 10 || Get(data, 14) > 150)
    return m->Fail("Incompatible match data");
  seed = (uint32_t(Get(data, 4)) << 16) | Get(data, 6);
  frame = {{Get(data, 8), Get(data, 10)},
           Get(data, 12),
           Get(data, 14),
           bool(data[3])};
  return true;
}
