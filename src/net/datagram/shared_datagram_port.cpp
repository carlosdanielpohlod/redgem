#include "net/datagram/shared_datagram_port.hpp"

#include <utility>

#include "net/datagram/datagram_packet.hpp"
#include "net/traffic.hpp"

namespace redgem::net {

namespace {

const std::uint8_t* bytes_of(const std::string& text) { return reinterpret_cast<const std::uint8_t*>(text.data()); }

// Whether a datagram is let wait for its room: it is some room's, and not too many of its channel wait.
template <typename Route>
bool takes_more(const std::optional<Route>& route) {
  return route.has_value() && *route->waiting < kMostWaitingDatagrams;
}

}  // namespace

// --- A room's way -------------------------------------------------------------------------------

RoomDatagrams::RoomDatagrams(std::shared_ptr<SharedDatagramPort> port, int room)
    : port_(std::move(port)), room_(room) {}

RoomDatagrams::~RoomDatagrams() { port_->forget_room(room_); }

bool RoomDatagrams::send(const stun::Datagram& datagram) { return port_->send(datagram); }

std::optional<stun::Datagram> RoomDatagrams::receive() {
  auto arrived = port_->take(room_);
  if (arrived) return arrived;
  // (Nothing waits for this room: what came to the port since another room's turn is handed out.)
  port_->route_waiting();
  return port_->take(room_);
}

bool RoomDatagrams::claim(std::uint32_t channel) { return port_->claim(channel, room_); }

void RoomDatagrams::release(std::uint32_t channel) { port_->release(channel, room_); }

std::uint16_t RoomDatagrams::port() const { return port_->port(); }

// --- The port -----------------------------------------------------------------------------------

std::shared_ptr<SharedDatagramPort> SharedDatagramPort::open(std::uint16_t port, std::string& error) {
  Datagrams socket = Datagrams::open_alone(port, error);
  if (!socket.valid()) return nullptr;
  return std::make_shared<SharedDatagramPort>(std::move(socket));
}

std::unique_ptr<RoomDatagrams> SharedDatagramPort::room_of(const std::shared_ptr<SharedDatagramPort>& port) {
  return std::make_unique<RoomDatagrams>(port, port->new_room());
}

void SharedDatagramPort::route_waiting() {
  std::vector<stun::Datagram> arrived = read_waiting();
  const std::lock_guard<std::mutex> held(lock_);
  for (stun::Datagram& arrival : arrived) route_locked(std::move(arrival));
}

std::vector<stun::Datagram> SharedDatagramPort::read_waiting() {
  // (One room's thread reads at a time; the others take theirs from their queues meanwhile.)
  const std::lock_guard<std::mutex> reading(reading_);
  std::vector<stun::Datagram> arrived;
  for (std::size_t read = 0; read < kMostRoutedPerTurn; ++read) {
    stun::Datagram arrival;
    if (!socket_.receive(arrival.bytes, arrival.address, arrival.port)) break;
    count_received(arrival.bytes.size());
    arrived.push_back(std::move(arrival));
  }
  return arrived;
}

long SharedDatagramPort::dropped() const {
  const std::lock_guard<std::mutex> held(lock_);
  return dropped_;
}

int SharedDatagramPort::new_room() {
  const std::lock_guard<std::mutex> held(lock_);
  const int room = next_room_++;
  waiting_[room];
  return room;
}

void SharedDatagramPort::forget_room(int room) {
  const std::lock_guard<std::mutex> held(lock_);
  waiting_.erase(room);
  for (auto it = rooms_of_channels_.begin(); it != rooms_of_channels_.end();) {
    if (it->second != room) {
      ++it;
      continue;
    }
    waiting_of_channels_.erase(it->first);
    it = rooms_of_channels_.erase(it);
  }
}

bool SharedDatagramPort::send(const stun::Datagram& datagram) {
  // (Sending on one UDP socket from several threads at once is safe: each datagram goes whole.)
  const bool sent = socket_.send_to(datagram.address, datagram.port, datagram.bytes);
  if (sent) count_sent(datagram.bytes.size());
  return sent;
}

std::optional<stun::Datagram> SharedDatagramPort::take(int room) {
  const std::lock_guard<std::mutex> held(lock_);
  auto found = waiting_.find(room);
  if (found == waiting_.end() || found->second.empty()) return std::nullopt;
  Waiting first = std::move(found->second.front());
  found->second.pop_front();
  const auto count = waiting_of_channels_.find(first.channel);
  if (count != waiting_of_channels_.end() && --count->second == 0) waiting_of_channels_.erase(count);
  return std::move(first.datagram);
}

bool SharedDatagramPort::claim(std::uint32_t channel, int room) {
  const std::lock_guard<std::mutex> held(lock_);
  return rooms_of_channels_.emplace(channel, room).second;
}

void SharedDatagramPort::release(std::uint32_t channel, int room) {
  const std::lock_guard<std::mutex> held(lock_);
  const auto found = rooms_of_channels_.find(channel);
  if (found != rooms_of_channels_.end() && found->second == room) rooms_of_channels_.erase(found);
}

void SharedDatagramPort::route_locked(stun::Datagram arrival) {
  const std::optional<Route> route = route_of_locked(arrival);
  if (!takes_more(route)) {
    ++dropped_;
    return;
  }
  ++*route->waiting;
  route->queue->push_back({route->channel, std::move(arrival)});
}

std::optional<SharedDatagramPort::Route> SharedDatagramPort::route_of_locked(const stun::Datagram& arrival) {
  // (What is not a datagram of a channel, or of no room's, goes nowhere: it is not even opened.)
  const auto header = datagram_header(bytes_of(arrival.bytes), arrival.bytes.size());
  if (!header) return std::nullopt;
  const auto channel = rooms_of_channels_.find(header->channel);
  if (channel == rooms_of_channels_.end()) return std::nullopt;
  const auto room = waiting_.find(channel->second);
  if (room == waiting_.end()) return std::nullopt;
  return Route{header->channel, &room->second, &waiting_of_channels_[header->channel]};
}

}  // namespace redgem::net
