#pragma once

// The operating systems' own socket calls, where POSIX and Windows spell them differently, and
// what Socket and Datagrams both build on them. Only the files that make those two include this:
// nothing else in the engine sees a system's socket header.

#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#endif

#include "net/socket/socket.hpp"

namespace redgem::net::os {

#ifdef _WIN32
using NativeSocket = SOCKET;
using Length = int;
using Waiting = WSAPOLLFD;
inline constexpr int kSendFlags = 0;
// (Windows refuses a wait that also asks for urgent data, which POLLIN would: only the usual kind.)
inline constexpr short kArrivals = POLLRDNORM;
inline constexpr short kRoomToSend = POLLWRNORM;
#else
using NativeSocket = int;
using Length = socklen_t;
using Waiting = pollfd;
#ifdef MSG_NOSIGNAL
inline constexpr int kSendFlags = MSG_NOSIGNAL;  // a closed connection is an error to handle, not a signal
#else
inline constexpr int kSendFlags = 0;  // (the Mac has no such flag: each connection is told instead)
#endif
inline constexpr short kArrivals = POLLIN;
inline constexpr short kRoomToSend = POLLOUT;
#endif

inline constexpr std::intptr_t kInvalidSocket = -1;

inline NativeSocket native(std::intptr_t handle) { return static_cast<NativeSocket>(handle); }
// Whether the system gave a socket when asked for one.
inline bool is_socket(NativeSocket socket) { return static_cast<std::intptr_t>(socket) >= 0; }

// Has to be called before any other socket call (Windows starts its sockets on the first one).
void start_sockets();
// Whether the last call did nothing only because there was nothing to do yet.
bool would_block();
// What a call that did nothing means: try again later, or the connection is gone.
IoStatus later_or_closed();
std::string last_error();
void close_native(NativeSocket socket);
// Reads and drops what arrived on a connection and was never read. A connection closed with that
// still in it ends with a reset instead of a goodbye, and on Windows a reset makes the other side
// lose what it had not read yet of what this one said last. At most `most_bytes`: a machine still
// sending at full speed is not waited out.
void discard_unread(NativeSocket socket, std::size_t most_bytes);
// Ends a connection both ways, the socket left open.
void shut_both(NativeSocket socket);
// Makes closing the socket reset the connection at once: nothing unread is read, nothing unsent sent.
void reset_on_close(NativeSocket socket);
bool make_non_blocking(NativeSocket socket);
// Whether a connection in the making has an answer yet: 1 yes, 0 not yet, negative on an error.
int connection_answered(NativeSocket socket);
// Sleeps until one of `waiting` has what it waits for, `milliseconds` at most. How many have;
// negative when the system refused (or a signal cut the sleep short).
int wait_native(std::vector<Waiting>& waiting, int milliseconds);
// Sleeps until one of `waiting` has what it waits for, `seconds` at most (see Socket::wait); with
// nothing to watch, on `clock`. True when one of them ended the wait.
bool wait_or_sleep(std::vector<Waiting>& waiting, float seconds, Clock& clock);

void set_option(NativeSocket socket, int level, int option);
// The same option, turned off instead (IPV6_V6ONLY, so that an IPv6 listener takes IPv4 too).
void clear_option(NativeSocket socket, int level, int option);
// Which kind of address `address` is, in numbers: AF_INET or AF_INET6, AF_UNSPEC when it is
// neither (a name, say).
int family_of(const std::string& address);
// Makes sending on a connection the other side closed an error to handle, not a signal that ends
// the program, where the send itself cannot say so (kSendFlags).
void no_signal_on_closed(NativeSocket socket);
// A socket of the given kind and address family (AF_INET or AF_INET6) that never waits;
// kInvalidSocket, with `error` set, when there is none to have.
std::intptr_t open_non_blocking(int family, int type, int protocol, std::string& error);
// Takes a port of this machine, on every address it has.
bool bind_to_port(NativeSocket socket, std::uint16_t port);
bool bind_local_port(NativeSocket socket, std::uint16_t port);
// Takes a port on one address of this machine, given in numbers, IPv4 or IPv6 (the socket is
// of that address's family: see family_of); false when that is no address in numbers (`error`
// says so) or the port cannot be had there.
bool bind_to_address(NativeSocket socket, const std::string& address, std::uint16_t port, std::string& error);
// The port a socket got; 0 when it has none.
std::uint16_t bound_port(NativeSocket socket);
std::string in_numbers(const sockaddr_in& address);
std::string in_numbers(const sockaddr_storage& address);

}  // namespace redgem::net::os
