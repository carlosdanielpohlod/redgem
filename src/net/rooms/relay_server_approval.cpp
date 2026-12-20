// RelayServer: connection approval in its rooms. The relay decides nothing: the host says
// whether its game decides who comes in; when it does, a newcomer is held with the id it would
// have, what its join carried goes to the host, and the host's decision comes back. A game that
// never answers is not waited on for ever (kRelayApprovalSeconds). The host also says here how
// long a dropped machine's place is held; everyone in the room is given a token for it.

#include <algorithm>
#include <cmath>

#include "net/rooms/relay_server.hpp"

namespace redgem::net {

using namespace wire;

namespace {

// What an opener's word on its own room or on a newcomer says: yes only when it says so.
bool says_yes(const nlohmann::json& message) {
  const nlohmann::json said = message.value(kData, nlohmann::json());
  return said.is_boolean() && said.get<bool>();
}

}  // namespace

void RelayServer::ask(Member& member, int id, const nlohmann::json& auth) {
  member.asking_as = id;
  member.auth = auth;
  member.connection.send(considering());
  Member* opener = opener_of(member.room);
  if (opener == nullptr) return;  // the host is away: asked of it (or of a new one) when there is one
  nlohmann::json asked = {{kKind, kAsking}, {kFrom, id}};
  if (!auth.is_null()) asked[kAuth] = auth;
  opener->connection.send(asked);
}

void RelayServer::hear_opener(Member& opener, const nlohmann::json& message) {
  const std::string kind = message[kKind];
  Room* room = room_of(opener.room);
  if (room == nullptr) return;
  hear_room_settings(opener, *room, message);
  if (kind == kVerdict) settle(opener.room, message);
  if (kind == kDismiss) dismiss(opener.room, message.value(kTo, 0));
}

void RelayServer::hear_room_settings(Member& opener, Room& room, const nlohmann::json& message) {
  const std::string kind = message[kKind];
  if (kind == kGuarded) room.guarded = says_yes(message);
  if (kind == kInterest) set_interest(room, message);
  if (kind == kHoldWindow) set_hold_window(opener, room, message);
}

void RelayServer::set_interest(Room& room, const nlohmann::json& message) {
  const nlohmann::json said = message.value(kData, nlohmann::json());
  if (said.is_number() && said >= 0 && said <= kMostInterestRadius) room.interest.set_radius(said.get<float>());
}

void RelayServer::set_hold_window(Member& opener, Room& room, const nlohmann::json& message) {
  const nlohmann::json said = message.value(kData, nlohmann::json());
  const double seconds = said.is_number() ? said.get<double>() : 0.0;
  room.hold_window = std::isfinite(seconds) && seconds > 0.0
                         ? static_cast<float>(std::min(seconds, double(kMostReconnectWindowSeconds)))
                         : 0.0f;
  // Everyone there gets the token (or the word there is none) for the window as it now is; a
  // place already held keeps the window it was told.
  for (Member* member : members_of(opener.room)) issue_token(*member, true);
}

void RelayServer::dismiss(const std::string& room, int peer) {
  for (Member* member : entered(room)) {
    // Told why first, as a host letting it go itself would tell it (the room hears it is gone).
    if (member->guest_of(room, peer)) member->connection.refuse("the game sent it away (Network.dismiss)");
  }
  // A place held for a machine that dropped is let go the same way: the room hears it left.
  if (Room* wanted = room_of(room)) {
    const auto held = std::find_if(wanted->held.begin(), wanted->held.end(),
                                   [peer](const HeldPlace& place) { return place.peer == peer && peer != kHostId; });
    if (held != wanted->held.end()) {
      wanted->held.erase(held);
      tell_room(room, peer, {{kKind, kGone}, {kFrom, peer}});
    }
  }
}

void RelayServer::settle(const std::string& room, const nlohmann::json& verdict) {
  Member* newcomer = asking_member(room, verdict.value(kTo, 0));
  if (newcomer == nullptr) return;  // gone, or decided on already
  if (says_yes(verdict)) {
    let_in(*newcomer, newcomer->asking_as);
  } else {
    newcomer->connection.refuse(verdict.value(kReason, std::string()));  // (the opener hears it is gone)
  }
}

void RelayServer::await_verdict(Member& member, float seconds) {
  member.asking_for += seconds;
  if (member.asking_for > kRelayApprovalSeconds) member.connection.refuse(kTooLate);
}

RelayServer::Member* RelayServer::asking_member(const std::string& room, int id) {
  const std::vector<Member*>& inside = entered(room);
  const auto found = std::find_if(inside.begin(), inside.end(),
                                  [&room, id](const Member* member) { return member->asks_as(room, id); });
  return found != inside.end() ? *found : nullptr;
}

RelayServer::Member* RelayServer::opener_of(const std::string& room) {
  for (Member* member : members_of(room)) {
    if (member->holds_room()) return member;
  }
  return nullptr;
}

std::vector<int> RelayServer::seats_taken(const std::string& room) const {
  std::vector<int> taken;
  for (const Member* member : entered(room)) {
    if (member->holds_seat_in(room)) taken.push_back(member->seat());
  }
  if (const Room* wanted = room_of(room)) {
    for (const HeldPlace& place : wanted->held) taken.push_back(place.peer);
  }
  return taken;
}

}  // namespace redgem::net
