// NetworkSession: what a machine that joined a game hears from its host (or from the relay its
// room is on), and how it speaks to the others through it.

#include "net/network_session.hpp"

#include <algorithm>

#include "core/log.hpp"

namespace redgem::net {

using namespace wire;

void NetworkSession::await_connection(float seconds, std::vector<NetworkEvent>& events) {
  // Connected to the host, the game starts when its welcome arrives (accept_welcome); refused, the
  // link closes and the game ends with it (end_game_if_host_gone).
  connecting_for_ += seconds;
  if (connecting_for_ <= kJoinTimeoutSeconds) return;
  go_offline();
  NetworkEvent failed = NetworkEvent::of(NetworkEvent::Kind::Failed);
  failed.name = kNoAnswer;
  events.push_back(failed);
}

void NetworkSession::handle_as_guest(const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  if (state_ == State::Connecting) {
    hear_while_joining(message, events);
  } else if (state_ == State::Online) {
    hear_of_the_game(message, events);
  } else if (state_ == State::Reconnecting) {
    hear_while_reconnecting(message, events);
  }
}

void NetworkSession::hear_of_the_game(const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  const std::string kind = message[kKind];
  if (kind == kRefused) turned_away(message);  // let go by the host, told why
  hear_of_presence(kind, message, events);
  if (kind == kDatagramOffer) accept_offer(message);
  hear_of_reconnects(kind, message, events);
  if (is_game_message(message) && !refused_from_relay(message)) hear_from_game(message, events);
}

void NetworkSession::hear_of_presence(const std::string& kind, const nlohmann::json& message,
                                      std::vector<NetworkEvent>& events) {
  if (kind == kArrived) peer_arrived(message.value(kFrom, 0), events);
  if (kind == kGone) peer_gone(message.value(kFrom, 0), events);
  if (kind == kAsking) hear_asking(message, events);
}

void NetworkSession::hear_of_reconnects(const std::string& kind, const nlohmann::json& message,
                                        std::vector<NetworkEvent>& events) {
  if (kind == kDropped || kind == kBack) hear_drop_or_return(kind, message, events);
  if (kind == kHostMoved) hear_host_moved(message.value(kFrom, 0), message, events);
  if (kind == kResumeGrant) keep_resume(message);       // a token for the window as it now is
  if (kind == kBye) links_.front().connection.close();  // the game is over: nothing to call back
}

void NetworkSession::hear_drop_or_return(const std::string& kind, const nlohmann::json& message,
                                         std::vector<NetworkEvent>& events) {
  const int peer = message.value(kFrom, 0);
  if (!knows(peer)) return;
  if (kind == kBack) hear_back(peer);
  const auto heard = kind == kBack ? NetworkEvent::Kind::Reconnected : NetworkEvent::Kind::Reconnecting;
  events.push_back(NetworkEvent::of(heard, peer));
}

void NetworkSession::hear_host_moved(int was, const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  // Only a room on a relay elects a host, and only a guest that was there can be elected.
  const bool in_game = state_ == State::Online || state_ == State::Reconnecting;
  if (!on_relay() || !in_game || was < kFirstGuestId || (was != id_ && !knows(was))) return;
  // The old host is gone and `was` is the host now, with its id: the others keep the host in
  // their list and lose `was`; the elected machine loses the old host and is the host itself.
  peers_.erase(std::remove(peers_.begin(), peers_.end(), was == id_ ? kHostId : was), peers_.end());
  if (was == id_) become_host(message);
  forget_old_host(was);
  events.push_back(NetworkEvent::of(NetworkEvent::Kind::HostChanged, was));
}

void NetworkSession::become_host(const nlohmann::json& message) {
  id_ = kHostId;
  opening_room_ = true;
  // What the room's game asked of the relay goes on with the new host.
  approving_ = message.value(kGuards, approving_);
  room_size_ = wire::usable_room_size(message.value(kRoomSize, room_size_));
  reconnect_window_ = message.value(kWindow, reconnect_window_);
  interest_.set_radius(message.value(kInterestRadius, interest_.radius()));
  keep_resume(message);  // a host's token, for the place it holds now
  room_asking_.clear();
}

void NetworkSession::forget_old_host(int was) {
  poses_.sent.start_over();
  poses_.heard.forget(kHostId);
  poses_.heard.forget(was);
  arrived_inputs_.erase(kHostId);
  arrived_inputs_.erase(was);
  view_time_.reset();
  forget_movement_of(kHostId);
  forget_movement_of(was);
}

void NetworkSession::hear_while_joining(const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  const std::string kind = message[kKind];
  // The host's game takes its time to decide on this machine: this machine waits for it.
  if (kind == kConsidering) connecting_for_ = -kApprovalSeconds;
  if (kind == kRefused) turned_away(message);
  accept_welcome(message, events);
}

void NetworkSession::turned_away(const nlohmann::json& refusal) {
  if (speaks_our_protocol(refusal)) {
    refusal_ = refusal.value(kReason, std::string());
    // Let go from a game it was in: said in its log too, as the host's log says it. (A newcomer
    // turned away hears why in on_fail, and nothing is logged for it.)
    if (state_ == State::Online && !refusal_.empty()) log::warning("the host let this machine go: " + refusal_);
  } else {
    refusal_ = protocol_mismatch(protocol_of(refusal));
    log::warning("cannot join the game: " + refusal_);
  }
  links_.front().connection.close();  // the game ends with it, saying why (end_game_if_host_gone)
}

void NetworkSession::accept_welcome(const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  if (message[kKind] != kWelcome) return;
  const int given = message.value(kTo, 0);
  // (well_formed saw to the list: ids there can be, each once. This machine is not one of the others.)
  const std::vector<int> others = message.value(kPeers, std::vector<int>{});
  if (!believable_welcome(given, others)) {
    links_.front().connection.close();
    return;
  }
  id_ = given;
  peers_ = others;
  keep_resume(message);
  enter_game(message, events);
}

void NetworkSession::enter_game(const nlohmann::json& welcome, std::vector<NetworkEvent>& events) {
  room_ = welcome.value(kRoom, std::string());
  server_hosted_ = welcome.value(kServer, false);
  state_ = State::Online;
  events.push_back(NetworkEvent::of(NetworkEvent::Kind::Connected, id_));
}

bool NetworkSession::believable_welcome(int given, const std::vector<int>& others) const {
  const bool listed_itself = std::find(others.begin(), others.end(), given) != others.end();
  return !listed_itself && own_id_believable(given, through_relay_, opening_room_);
}

void NetworkSession::peer_arrived(int peer, std::vector<NetworkEvent>& events) {
  // What a host says is checked like anything else.
  if (!can_arrive(peer)) return;
  poses_.sent.start_over();  // the newcomer knows none of this machine's objects
  arrived_inputs_.erase(peer);
  peers_.push_back(peer);
  events.push_back(NetworkEvent::of(NetworkEvent::Kind::PeerJoined, peer));
}

bool NetworkSession::host_gone() const { return !links_.empty() && links_.front().connection.closed(); }

void NetworkSession::end_game_if_host_gone(std::vector<NetworkEvent>& events) {
  if (!host_gone()) return;
  if (state_ == State::Reconnecting) return call_failed(events);
  if (can_reconnect()) return start_reconnecting(events);
  // The host is gone, and the game with it.
  const bool was_in = state_ == State::Online;
  NetworkEvent ended = NetworkEvent::of(was_in ? NetworkEvent::Kind::Disconnected : NetworkEvent::Kind::Failed);
  ended.name = why_host_gone();
  go_offline();
  events.push_back(ended);
}

std::string NetworkSession::why_host_gone() const {
  // The host's own words, or what the connection's TLS found (another machine than the one expected).
  return refusal_.empty() ? links_.front().connection.failure() : refusal_;
}

bool NetworkSession::send_through_host(const nlohmann::json& message, int to) {
  // Everything goes to the host (or the relay), which passes it on.
  if (!can_reach(to)) return false;
  if (message[kKind] == kGameMessage && message.value(kName, std::string()) == kInputMessageName &&
      queue_input(message))
    return true;
  send_on(links_.front(), message);  // (input talk over datagrams when it can)
  return true;
}

}  // namespace redgem::net
