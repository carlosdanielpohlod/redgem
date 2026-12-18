#include "net/socket/socket_native.hpp"

#include <algorithm>
#include <cstring>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace redgem::net::os {

namespace {

constexpr int kEnabled = 1;
constexpr std::size_t kDiscardChunkBytes = 16 * 1024;
#ifdef _WIN32
constexpr WORD kWinsockVersion = MAKEWORD(2, 2);
#endif

}  // namespace

#ifdef _WIN32
// Winsock has to be started once before any socket call.
void start_sockets() {
  static const bool started = [] {
    WSADATA data;
    return WSAStartup(kWinsockVersion, &data) == 0;
  }();
  static_cast<void>(started);
}

bool would_block() {
  const int error = WSAGetLastError();
  // No buffer space is a reason to try again later, not a connection gone: a send the system
  // has no room for yet says so this way on Windows.
  return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAENOBUFS;
}

void close_native(NativeSocket socket) { closesocket(socket); }

void shut_both(NativeSocket socket) { shutdown(socket, SD_BOTH); }

bool make_non_blocking(NativeSocket socket) {
  u_long enabled = kEnabled;
  return ioctlsocket(socket, FIONBIO, &enabled) == 0;
}

int connection_answered(NativeSocket socket) {
  fd_set writable;
  fd_set failed;
  FD_ZERO(&writable);
  FD_ZERO(&failed);
  FD_SET(socket, &writable);
  FD_SET(socket, &failed);
  timeval no_wait{};
  return select(0, nullptr, &writable, &failed, &no_wait);  // (Windows ignores the first argument)
}

std::string last_error() { return "socket error " + std::to_string(WSAGetLastError()); }

int wait_native(std::vector<Waiting>& waiting, int milliseconds) {
  return WSAPoll(waiting.data(), static_cast<ULONG>(waiting.size()), milliseconds);
}

void no_signal_on_closed(NativeSocket) {}  // (Windows sends no signals)
#else
void start_sockets() {}

// (An interrupted call did nothing wrong either: it is tried again next frame. No buffer space
// is likewise a reason to try again later, not a connection gone.)
bool would_block() {
  return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS || errno == EINTR || errno == ENOBUFS;
}

void close_native(NativeSocket socket) { ::close(socket); }

void shut_both(NativeSocket socket) { ::shutdown(socket, SHUT_RDWR); }

bool make_non_blocking(NativeSocket socket) {
  const int flags = fcntl(socket, F_GETFL, 0);
  return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
}

std::string last_error() { return std::strerror(errno); }

int connection_answered(NativeSocket socket) {
  pollfd waiting{socket, POLLOUT, 0};
  return poll(&waiting, 1, 0);
}

int wait_native(std::vector<Waiting>& waiting, int milliseconds) {
  return poll(waiting.data(), static_cast<nfds_t>(waiting.size()), milliseconds);
}

#ifdef SO_NOSIGPIPE
void no_signal_on_closed(NativeSocket socket) { set_option(socket, SOL_SOCKET, SO_NOSIGPIPE); }
#else
void no_signal_on_closed(NativeSocket) {}  // (every send says so itself: kSendFlags)
#endif
#endif

IoStatus later_or_closed() { return would_block() ? IoStatus::WouldBlock : IoStatus::Closed; }

void discard_unread(NativeSocket socket, std::size_t most_bytes) {
  char chunk[kDiscardChunkBytes];
  for (std::size_t discarded = 0; discarded < most_bytes;) {
    const std::size_t asked = std::min(sizeof(chunk), most_bytes - discarded);
    const auto count = recv(socket, chunk, static_cast<int>(asked), 0);
    if (count <= 0) return;  // nothing more for now, or nothing more ever
    discarded += static_cast<std::size_t>(count);
  }
}

void reset_on_close(NativeSocket socket) {
  linger at_once{};
  at_once.l_onoff = 1;  // (and l_linger 0: the connection is reset, nothing waits to be sent)
  setsockopt(socket, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&at_once), sizeof(at_once));
}

namespace {

void set_option_to(NativeSocket socket, int level, int option, int value) {
  setsockopt(socket, level, option, reinterpret_cast<const char*>(&value), sizeof(value));
}

}  // namespace

void set_option(NativeSocket socket, int level, int option) { set_option_to(socket, level, option, kEnabled); }

void clear_option(NativeSocket socket, int level, int option) { set_option_to(socket, level, option, 0); }

int family_of(const std::string& address) {
  in_addr ipv4{};
  if (inet_pton(AF_INET, address.c_str(), &ipv4) == 1) return AF_INET;
  in6_addr ipv6{};
  if (inet_pton(AF_INET6, address.c_str(), &ipv6) == 1) return AF_INET6;
  return AF_UNSPEC;
}

std::intptr_t open_non_blocking(int family, int type, int protocol, std::string& error) {
  start_sockets();
  const NativeSocket socket = ::socket(family, type, protocol);
  if (!is_socket(socket)) {
    error = last_error();
    return kInvalidSocket;
  }
  if (make_non_blocking(socket)) return static_cast<std::intptr_t>(socket);
  error = last_error();
  close_native(socket);
  return kInvalidSocket;
}

namespace {

// Port `port` of the IPv4 address `host` (in the network's byte order).
sockaddr_in ipv4(std::uint32_t host, std::uint16_t port) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = host;
  address.sin_port = htons(port);
  return address;
}

bool bind_ipv4(NativeSocket socket, const sockaddr_in& address) {
  return bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
}

bool bind_ipv6(NativeSocket socket, const std::string& address, std::uint16_t port) {
  sockaddr_in6 where{};
  where.sin6_family = AF_INET6;
  where.sin6_port = htons(port);
  inet_pton(AF_INET6, address.c_str(), &where.sin6_addr);
  return bind(socket, reinterpret_cast<const sockaddr*>(&where), sizeof(where)) == 0;
}

}  // namespace

bool bind_to_port(NativeSocket socket, std::uint16_t port) { return bind_ipv4(socket, ipv4(htonl(INADDR_ANY), port)); }

bool bind_local_port(NativeSocket socket, std::uint16_t port) {
  return bind_ipv4(socket, ipv4(htonl(INADDR_LOOPBACK), port));
}

bool bind_to_address(NativeSocket socket, const std::string& address, std::uint16_t port, std::string& error) {
  if (family_of(address) == AF_INET6) {
    if (bind_ipv6(socket, address, port)) return true;
    error = last_error();
    return false;
  }
  sockaddr_in where = ipv4(0, port);
  if (inet_pton(AF_INET, address.c_str(), &where.sin_addr) != 1) {
    error = "not an address in numbers: " + address;
    return false;
  }
  if (bind_ipv4(socket, where)) return true;
  error = last_error();
  return false;
}

std::uint16_t bound_port(NativeSocket socket) {
  sockaddr_storage address{};
  Length size = sizeof(address);
  if (getsockname(socket, reinterpret_cast<sockaddr*>(&address), &size) != 0) return 0;
  if (address.ss_family == AF_INET6) return ntohs(reinterpret_cast<const sockaddr_in6&>(address).sin6_port);
  return ntohs(reinterpret_cast<const sockaddr_in&>(address).sin_port);
}

std::string in_numbers(const sockaddr_in& address) {
  char text[INET_ADDRSTRLEN] = {};
  inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
  return text;
}

std::string in_numbers(const sockaddr_storage& address) {
  char text[INET6_ADDRSTRLEN] = {};
  if (address.ss_family == AF_INET6) {
    inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6&>(address).sin6_addr, text, sizeof(text));
  } else {
    inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in&>(address).sin_addr, text, sizeof(text));
  }
  return text;
}

}  // namespace redgem::net::os
