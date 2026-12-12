#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "net/socket/socket.hpp"
#include "net/stun/datagram_link.hpp"

// A dedicated server's one UDP port (the number of its TCP port), through which the datagrams of
// every room's links come and go (see DatagramChannel). The rooms play on threads of their own:
// whichever room takes its turn reads what waited at the port and hands each datagram to the room
// whose channel it is (the channel id in its header); what is no room's is dropped unread. A room
// sends from its own thread straight out of the port.
namespace redgem::net {

// Datagrams of one channel that wait for its room's turn, at most: past that (a flood) the newest
// are dropped. (Per channel: a machine that floods its own channel crowds out nobody else's.)
inline constexpr std::size_t kMostWaitingDatagrams = 32;
// Datagrams read from the port at one turn of a room, at most: the rest wait for the next turn.
inline constexpr std::size_t kMostRoutedPerTurn = 256;

class SharedDatagramPort;

// One room's way to the port: what it sends goes out of the port, and what came for the channels
// it claimed arrives here. Its channels are let go with it.
class RoomDatagrams final : public stun::DatagramLink {
 public:
  RoomDatagrams(std::shared_ptr<SharedDatagramPort> port, int room);
  ~RoomDatagrams() override;
  RoomDatagrams(const RoomDatagrams&) = delete;
  RoomDatagrams& operator=(const RoomDatagrams&) = delete;
  RoomDatagrams(RoomDatagrams&&) = delete;
  RoomDatagrams& operator=(RoomDatagrams&&) = delete;

  bool send(const stun::Datagram& datagram) override;
  std::optional<stun::Datagram> receive() override;
  // Datagrams of `channel` come to this room from now on; false when another room has it.
  bool claim(std::uint32_t channel);
  void release(std::uint32_t channel);
  std::uint16_t port() const;

 private:
  std::shared_ptr<SharedDatagramPort> port_;
  int room_;
};

class SharedDatagramPort {
 public:
  // Opens UDP `port` (0: any free one); null with `error` when it cannot.
  static std::shared_ptr<SharedDatagramPort> open(std::uint16_t port, std::string& error);
  // A new room's way to it.
  static std::unique_ptr<RoomDatagrams> room_of(const std::shared_ptr<SharedDatagramPort>& port);
  std::uint16_t port() const { return socket_.local_port(); }
  // Hands what waits at the port to the rooms whose channels it is of.
  void route_waiting();
  // Reads what waits at the port, kMostRoutedPerTurn at most (without the lock: rooms take theirs
  // meanwhile).
  std::vector<stun::Datagram> read_waiting();
  // How many datagrams were dropped: of no room's channel (or of no channel at all), or for a room
  // with too many waiting.
  long dropped() const;

  explicit SharedDatagramPort(Datagrams socket) : socket_(std::move(socket)) {}

 private:
  friend class RoomDatagrams;

  int new_room();
  void forget_room(int room);
  bool send(const stun::Datagram& datagram);
  std::optional<stun::Datagram> take(int room);
  bool claim(std::uint32_t channel, int room);
  void release(std::uint32_t channel, int room);
  // A datagram waiting for its room's turn, and the channel it is of.
  struct Waiting {
    std::uint32_t channel = 0;
    stun::Datagram datagram;
  };
  // Puts a datagram read from the port where it goes (with the lock held).
  void route_locked(stun::Datagram arrival);
  // The room a datagram's channel is of, its queue, and how many of that channel wait in it;
  // nothing when it is no room's, or too many of that channel wait already.
  struct Route {  // (of a room's queue, under the lock)
    std::uint32_t channel = 0;
    std::deque<Waiting>* queue = nullptr;
    std::size_t* waiting = nullptr;
  };
  std::optional<Route> route_of_locked(const stun::Datagram& arrival);

  Datagrams socket_;
  std::mutex reading_;       // one thread reads the port at a time
  mutable std::mutex lock_;  // guards everything below
  std::unordered_map<std::uint32_t, int> rooms_of_channels_;
  std::unordered_map<std::uint32_t, std::size_t> waiting_of_channels_;  // how many of each wait
  std::unordered_map<int, std::deque<Waiting>> waiting_;                // by room, in the order they came
  int next_room_ = 1;
  long dropped_ = 0;
};

}  // namespace redgem::net
