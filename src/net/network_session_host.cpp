// NetworkSession: what the machine hosting a game does for the ones that joined it. It lets them
// in, passes their messages on, and tells the others who came and went.

#include "net/network_session.hpp"

#include <algorithm>
#include <iterator>
#include <string>

#include "core/log.hpp"
#include "net/turn_away.hpp"

namespace redgem::net {

using namespace wire;

void NetworkSession::receive_newcomers(float seconds) {
  if (!listener_.valid()) return;
  accept_newcomers();
  drop_silent_newcomers(seconds);
}

void NetworkSession::accept_newcomers() {
  for (Socket guest; listener_.accept(guest) == IoStatus::Ok;) {
    // (Too many waiting already: the newcomer is hung up on.)
    if (!room_to_wait(guest.peer_address())) continue;
    // A handshake costs a key exchange and a signature: one address may start only so many.
    // (Plaintext has no handshake to spend, and only the engine's tests use it.)
    if (identity_ != nullptr && !handshakes_.may_handshake(guest.peer_address())) continue;
    // Let in when it says hello (see admit), if the game has room.
    add_link(Connection::accepted(std::move(guest), kMaxPendingBytes, identity_), 0);
  }
}

bool NetworkSession::room_to_wait(const std::string& address) const {
  int waiting = 0;
  int from_there = 0;
  for (const Link& link : links_) {
    if (!link.waiting()) continue;
    ++waiting;
    if (link.connection.address() == address) ++from_there;
  }
  return waiting < kMaxWaitingLinks && from_there < waiting_per_address_;
}

void NetworkSession::drop_silent_newcomers(float seconds) {
  for (Link& link : links_) {
    if (link.before_hello()) link.connection.keep_waiting(seconds);
  }
}

void NetworkSession::handle_as_host(Link& link, const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  if (link.asking()) return;  // nothing it says counts while the game decides on it
  if (!link.let_in()) {
    hear_newcomer(link, message, events);
    return;
  }
  if (message[kKind] == kBye) return let_go(link);
  if (!is_game_message(message)) return;
  link.idle_for = 0.0f;
  // Who it is from is what the host knows, not what the message claims.
  take_from_game(link, passed_on(message, link.peer), events);
}

bool NetworkSession::oversized_input(const nlohmann::json& message) {
  const auto name = message.find(kName);
  if (name == message.end() || *name != kInputMessageName) return false;
  return nlohmann::json::to_msgpack(message.value(kData, nlohmann::json())).size() > kMaxInputBytes;
}

void NetworkSession::note_dropped_inputs(const InputDrops& dropped) {
  input_drops_.old += dropped.old;
  input_drops_.overflow += dropped.overflow;
  input_drops_.caught_up += dropped.caught_up;
  input_drops_.oversized += dropped.oversized;
}

void NetworkSession::take_from_game(Link& link, const nlohmann::json& given, std::vector<NetworkEvent>& events) {
  if (given[kKind] == kPose && stale_pose(link.peer, given)) return;  // (a newer one of it came first)
  if (repeated_input(link.peer, given)) return;  // (before it is weighed or passed on: it was, once)
  if (oversized_input(given)) {
    ++input_drops_.oversized;  // (nobody hears of it: a cheat flooding the host with long commands)
    return;
  }
  // A pose goes on stamped with when the host passed it on: the time the others show it at.
  const nlohmann::json passed = given[kKind] == kPose ? stamped(given, clock_) : given;
  if (relay_pose_from(link, passed, events)) return;
  if (pass_on(link.peer, passed.value(kTo, kEveryone), passed)) hear_from_game(passed, events);
}

bool NetworkSession::relay_pose_from(Link& link, const nlohmann::json& passed, std::vector<NetworkEvent>& events) {
  if (checks_movement(passed)) {
    relay_checked_pose(link, passed, events);
    return true;
  }
  if (passed[kKind] != kPose || !interest_.enabled() || passed.value(kTo, kEveryone) != kEveryone) return false;
  relay_interest_pose(link, passed, events);
  return true;
}

void NetworkSession::hear_newcomer(Link& link, const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  // A newcomer's first words must be a hello; anything else and it is not let in.
  if (message[kKind] != kHello) {
    link.connection.close();
    return;
  }
  if (message.contains(kResume)) return resume(link, message[kResume].get<std::string>(), events);
  consider(link, message.value(kAuth, nlohmann::json()), events);
}

void NetworkSession::admit(Link& link, std::vector<NetworkEvent>& events) {
  let_in(link, free_peer_id(ids_taken(), room_size_), events);
}

void NetworkSession::let_in(Link& link, int peer, std::vector<NetworkEvent>& events) {
  link.peer = peer;
  link.asking_as = 0;
  if (!link.let_in()) return refuse(link, game_full_reason(room_size_));
  issue_token(link);
  link.connection.send(welcome_for(link));
  offer_datagrams(link);
  queue_for_everyone_but(link.peer, word_about(kArrived, link.peer));
  poses_.sent.start_over();  // the newcomer knows none of this machine's objects
  peers_.push_back(link.peer);
  events.push_back(NetworkEvent::of(NetworkEvent::Kind::PeerJoined, link.peer));
}

std::vector<int> NetworkSession::others_than(int peer) const {
  std::vector<int> others{kHostId};
  std::copy_if(peers_.begin(), peers_.end(), std::back_inserter(others), [peer](int other) { return other != peer; });
  return others;
}

nlohmann::json NetworkSession::welcome_for(const Link& link) const {
  nlohmann::json welcome = {
      {kKind, kWelcome}, {kTo, link.peer}, {kPeers, others_than(link.peer)}, {kVersion, kProtocolVersion}};
  if (!link.token.empty()) {
    welcome[kResume] = link.token;
    welcome[kWindow] = link.window;
  }
  if (!server_hosted_) return welcome;
  welcome[kRoom] = room_;
  welcome[kServer] = true;
  return welcome;
}

bool NetworkSession::pass_on(int from, int to, const nlohmann::json& message) {
  if (to == kEveryone) queue_for_everyone_but(from, message);
  if (reaches_host(to)) return true;
  if (Link* other = link_to(to)) send_on(*other, message);
  return false;
}

void NetworkSession::farewell_closed_links(std::vector<NetworkEvent>& events) {
  for (const Link& link : take_closed_links()) {
    if (!link.let_in()) continue;  // never let in: nobody heard of it
    if (place_held_for(link)) {
      hold_place(link, events);
    } else {
      farewell(link.peer, events, let_go_for(link));
    }
  }
}

void NetworkSession::let_go(Link& link) {
  // It left: no place is held for it, and its token gets nothing back any more.
  link.token.clear();
  link.connection.close();
}

void NetworkSession::farewell(int peer, std::vector<NetworkEvent>& events, const std::string& why) {
  queue_for_everyone_but(peer, word_about(kGone, peer));
  for (Held& held : held_) held.departed.push_back(peer);  // (they hear when they are back)
  peer_left(peer, events, why);
}

std::string NetworkSession::let_go_for(const Link& link) {
  if (!link.let_go_for.empty() || link.connection.closed_for().empty()) return link.let_go_for;
  log::warning("let go of machine " + std::to_string(link.peer) + ": " + link.connection.closed_for());
  return link.connection.closed_for();
}

void NetworkSession::kick(Link& link, const std::string& why) {
  if (link.connection.closed()) return;
  link.let_go_for = why;
  link.token.clear();
  // (A newcomer that never got in is let go quietly: anyone may knock. One that was in is told
  // why first, as a newcomer turned away is: its on_disconnect handlers get the reason, and
  // its log says it too.)
  if (!link.let_in()) return link.connection.close();
  log::warning("let go of machine " + std::to_string(link.peer) + ": " + why);
  link.connection.refuse(why);
}

std::vector<NetworkSession::Link> NetworkSession::take_closed_links() {
  const auto open_end =
      std::stable_partition(links_.begin(), links_.end(), [](const Link& link) { return !link.connection.closed(); });
  std::vector<Link> gone(std::make_move_iterator(open_end), std::make_move_iterator(links_.end()));
  links_.erase(open_end, links_.end());
  for (const Link& link : gone) forget_channel(link);
  return gone;
}

bool NetworkSession::send_as_host(const nlohmann::json& message, int to) {
  if (to == kEveryone) {
    queue_for_everyone_but(id_, message);
    return true;
  }
  Link* link = link_to(to);
  if (link == nullptr) return false;
  send_on(*link, message);
  return true;
}

void NetworkSession::queue_for_everyone_but(int peer, const nlohmann::json& message) {
  const std::vector<std::uint8_t> bytes = packed(message);  // once, however many it goes to
  const bool unreliable = goes_unreliably(message);
  for (Link& link : links_) {
    if (link.is_another_than(peer)) send_packed_on(link, bytes, unreliable);
  }
}

NetworkSession::Link* NetworkSession::link_to(int peer) {
  const auto found = std::find_if(links_.begin(), links_.end(), [peer](const Link& link) { return link.peer == peer; });
  return found != links_.end() ? &*found : nullptr;
}

}  // namespace redgem::net
