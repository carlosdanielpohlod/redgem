// NetworkSession: getting into a game and out of it, and the turn every poll gives each machine.

#include "net/network_session.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace redgem::net {

using namespace wire;

namespace {

// Whether a text can be the code of a room to join (the word that opens a new one is no room's).
bool names_a_room(const std::string& code) { return !code.empty() && code != kNewRoom; }

// A newcomer's first words, with what the game joined decides on when there is any.
nlohmann::json hello_with(const nlohmann::json& auth) {
  nlohmann::json said = hello();
  if (!auth.is_null()) said[kAuth] = auth;
  return said;
}

}  // namespace

NetworkEvent NetworkEvent::of(Kind kind, int peer) {
  NetworkEvent event;
  event.kind = kind;
  event.peer = peer;
  return event;
}

NetworkEvent NetworkEvent::approval(int peer, int ticket, const nlohmann::json& auth) {
  NetworkEvent event = of(Kind::Approval, peer);
  event.ticket = ticket;
  event.data = auth;
  return event;
}

NetworkEvent NetworkEvent::message(int from, const std::string& name, const nlohmann::json& data,
                                   std::optional<double> time) {
  NetworkEvent event = of(Kind::Message, from);
  event.name = name;
  event.data = data;
  event.time = time;
  return event;
}

bool NetworkSession::host(std::uint16_t port, std::string& error, int waiting_per_address,
                          std::shared_ptr<const TlsIdentity> identity) {
  leave();
  waiting_per_address_ = waiting_per_address;
  listener_ = Socket::listen_on(port, error);
  if (!listener_.valid()) return false;
  port_ = listener_.local_port();
  identity_ = std::move(identity);
  // Sized for a whole room behind one address, or as many waiting as the game allows there.
  handshakes_.reset(std::max(room_size_, waiting_per_address_));
  open_datagrams(port_);
  start_hosting();
  return true;
}

std::vector<Watched> NetworkSession::watched() const {
  std::vector<Watched> watched;
  if (listener_.valid()) watched.push_back({&listener_, false});
  for (const Link& link : links_) watched.push_back(link.connection.watched());
  if (udp_.valid()) watched.push_back({nullptr, false, &udp_});  // (poses and input commands come there too)
  return watched;
}

std::string NetworkSession::fingerprint() const {
  return identity_ != nullptr ? identity_->fingerprint() : std::string();
}

void NetworkSession::start_hosting() {
  id_ = kHostId;
  state_ = State::Online;
  pending_events_.push_back(NetworkEvent::of(NetworkEvent::Kind::Connected, id_));
}

bool NetworkSession::connect_out(const std::string& address, std::uint16_t port, const nlohmann::json& hello,
                                 const TlsTrust& trust, std::string& error) {
  leave();
  Socket socket = Socket::connect_to(address, port, error);
  if (!socket.valid()) return false;
  add_link(Connection::calling(std::move(socket), trust), kHostId);
  links_.front().connection.send(hello);  // goes out once the connection is made
  rejoin_.address = address;
  rejoin_.trust = trust;
  port_ = port;
  connecting_for_ = 0.0f;
  state_ = State::Connecting;
  return true;
}

bool NetworkSession::join(const std::string& address, std::uint16_t port, std::string& error,
                          const nlohmann::json& auth, const TlsTrust& trust) {
  return connect_out(address, port, hello_with(auth), trust, error);
}

bool NetworkSession::host_room(const std::string& address, std::uint16_t port, std::string& error,
                               const TlsTrust& trust) {
  nlohmann::json said = hello();
  said[kRoom] = kNewRoom;
  said[kGuards] = approving_;
  said[kRoomSize] = room_size_;
  said[kWindow] = reconnect_window_;
  said[kInterestRadius] = interest_.radius();
  if (!connect_out(address, port, said, trust, error)) return false;
  through_relay_ = true;
  opening_room_ = true;
  return true;
}

bool NetworkSession::join_room(const std::string& address, std::uint16_t port, const std::string& code,
                               std::string& error, const nlohmann::json& auth, const TlsTrust& trust) {
  if (!names_a_room(code)) {
    error = "a room's code is needed to join it";
    return false;
  }
  nlohmann::json said = hello_with(auth);
  said[kRoom] = code;
  if (!connect_out(address, port, said, trust, error)) return false;
  through_relay_ = true;
  return true;
}

void NetworkSession::leave() {
  if (in_game()) say_bye();
  // A last try to deliver what was already said.
  for (Link& link : links_) link.connection.flush();
  go_offline();
  identity_.reset();  // (only a game hosted here has one, and only leaving ends it)
}

void NetworkSession::go_offline() {
  for (const Link& link : links_) forget_channel(link);
  links_.clear();
  listener_.close();
  udp_.close();
  peers_.clear();
  room_asking_.clear();
  state_ = State::Offline;
  id_ = 0;
  port_ = 0;
  through_relay_ = false;
  opening_room_ = false;
  server_hosted_ = false;
  forget_game_state();
}

void NetworkSession::forget_game_state() {
  view_time_.reset();  // (of the game left: another host's clock)
  input_drops_ = InputDrops();
  room_.clear();
  refusal_.clear();
  pending_events_.clear();
  held_.clear();
  rejoin_ = Rejoin();
  pose_number_ = 0;
  unacked_inputs_.clear();
  inputs_due_ = false;
  since_inputs_went_ = 0.0f;
  arrived_inputs_.clear();
  forget_objects();
}

void NetworkSession::forget_objects() {
  poses_ = PoseBaselines();
  repeated_animations_.clear();
  movement_.clear();
  diverged_.clear();
  interest_.clear();
}

void NetworkSession::say_bye() {
  // (A relay is told too: leaving by choice holds no place, and a host that leaves is replaced
  // at once instead of being waited for.)
  if (on_relay()) {
    if (!links_.empty()) links_.front().connection.send(word(kBye));
    return;
  }
  if (relaying()) {
    queue_for_everyone_but(id_, word(kBye));
  } else if (!links_.empty()) {
    links_.front().connection.send(word(kBye));
  }
}

std::vector<NetworkEvent> NetworkSession::poll(float seconds) {
  std::vector<NetworkEvent> events;
  if (offline()) return events;
  clock_ += seconds;
  events.swap(pending_events_);
  movement_.advance(seconds);
  placed_.advance(seconds);
  tend_newcomers(seconds);
  on_the_way(seconds, events);
  // By index: handling a message may add nothing to links_, but keep it obvious. (And any of
  // them may end the game: nobody after that gets a turn.)
  for (std::size_t i = 0; still_serving(i); ++i) serve(links_[i], seconds, events);
  after_serving(seconds, events);
  return events;
}

void NetworkSession::on_the_way(float seconds, std::vector<NetworkEvent>& events) {
  if (state_ == State::Connecting) await_connection(seconds, events);
  if (state_ == State::Reconnecting) keep_reconnecting(seconds, events);
}

void NetworkSession::after_serving(float seconds, std::vector<NetworkEvent>& events) {
  if (offline()) return;
  receive_datagrams(events);
  tend_datagrams(seconds);
  if (offline()) return;  // (what came over them may have ended the game)
  drop_closed_links(events);
  if (relaying()) expire_held_places(seconds, events);
  flush();  // what was passed on in this poll, a write a machine
}

void NetworkSession::flush() {
  flush_datagrams();  // (what fell through to TCP since goes with the connections)
  for (Link& link : links_) link.connection.flush();
}

void NetworkSession::add_link(Connection connection, int peer) {
  links_.push_back({std::move(connection), peer});
  links_.back().connection.gather_writes();
}

bool NetworkSession::still_serving(std::size_t link) const { return link < links_.size() && !offline(); }

void NetworkSession::serve(Link& link, float seconds, std::vector<NetworkEvent>& events) {
  police(link, link.connection.pump(), seconds);
  if (in_touch_with(link)) link.connection.keep_in_touch(seconds);
  // (Only so many a poll: the rest wait for the next one, see kMaxMessagesPerPoll.)
  while (!offline()) {
    const auto message = link.connection.next_message();
    if (!message) break;
    if (!police_message(link)) break;  // the message past what the machine may send goes nowhere
    handle(link, *message, events);
  }
}

bool NetworkSession::in_touch_with(const Link& link) const { return state_ == State::Online && link.let_in(); }

void NetworkSession::handle(Link& link, const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  try {
    if (relaying()) {
      handle_as_host(link, message, events);
    } else {
      handle_as_guest(message, events);
    }
  } catch (const nlohmann::json::exception&) {
    kick(link, "it sent a message that is not well formed");  // (well_formed should have caught it)
  }
}

bool NetworkSession::knows(int peer) const { return std::find(peers_.begin(), peers_.end(), peer) != peers_.end(); }

void NetworkSession::peer_left(int peer, std::vector<NetworkEvent>& events, const std::string& why) {
  const auto gone = std::remove(peers_.begin(), peers_.end(), peer);
  if (gone == peers_.end()) return;  // nobody the game heard of
  peers_.erase(gone, peers_.end());
  poses_.heard.forget(peer);
  forget_movement_of(peer);
  interest_.forget(peer);
  NetworkEvent left = NetworkEvent::of(NetworkEvent::Kind::PeerLeft, peer);
  left.name = why;
  events.push_back(std::move(left));
}

void NetworkSession::drop_closed_links(std::vector<NetworkEvent>& events) {
  if (relaying()) {
    farewell_closed_links(events);
  } else {
    end_game_if_host_gone(events);
  }
}

bool NetworkSession::send(const std::string& name, const nlohmann::json& data, int to) {
  if (!can_send(name, data, to)) return false;
  nlohmann::json message = game_message(name, data, id_, to);
  if (view_time_ && !relaying()) message[kViewTime] = *view_time_;
  return deliver(message, to);
}

bool NetworkSession::deliver(const nlohmann::json& message, int to) {
  return relaying() ? send_as_host(message, to) : send_through_host(message, to);
}

bool NetworkSession::can_send(const std::string& name, const nlohmann::json& data, int to) const {
  return state_ == State::Online && to != id_ && name.size() <= kMaxNameBytes && acceptable_data(data);
}

}  // namespace redgem::net
