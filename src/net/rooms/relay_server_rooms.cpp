// RelayServer: its rooms. Whoever asks for a new one opens it and gets its code, the others
// enter with the code. A room does not end with its host: a dropped machine's place is held when
// the game asked for it, and a host gone for good is replaced by the guest that has been there
// longest, so the game goes on (see relay_server.hpp).

#include "net/rooms/relay_server.hpp"

#include <algorithm>
#include <cmath>

#include "net/resume_token.hpp"
#include "net/turn_away.hpp"

namespace redgem::net {

using namespace wire;

namespace {

// A newcomer's first words say which room it wants.
bool asks_for_a_room(const nlohmann::json& message) { return message[kKind] == kHello && message.contains(kRoom); }

// How long places are held, as a hello or the host says it: seconds there can be, none otherwise.
float hold_window_in(const nlohmann::json& message, const char* key) {
  const nlohmann::json said = message.value(key, nlohmann::json());
  if (!said.is_number()) return 0.0f;
  const double seconds = said.get<double>();
  if (!std::isfinite(seconds) || seconds <= 0.0) return 0.0f;
  return static_cast<float>(std::min(seconds, double(kMostReconnectWindowSeconds)));
}

}  // namespace

std::string RelayServer::new_room_code() const {
  return unused_room_code([this](const std::string& code) { return rooms_.count(code) != 0; });
}

RelayServer::Room* RelayServer::room_of(const std::string& code) {
  const auto found = rooms_.find(code);
  return found != rooms_.end() ? &found->second : nullptr;
}

const RelayServer::Room* RelayServer::room_of(const std::string& code) const {
  const auto found = rooms_.find(code);
  return found != rooms_.end() ? &found->second : nullptr;
}

void RelayServer::hear_newcomer(Member& member, const nlohmann::json& message) {
  // Anything else than which room, and it is not let in.
  if (!asks_for_a_room(message)) {
    member.connection.close();
    return;
  }
  const std::string wanted = message[kRoom];
  const std::string token = message.value(kResume, std::string());
  if (!token.empty() && wanted != kNewRoom) return resume_room(member, wanted, token);
  if (wanted == kNewRoom) {
    // What the game of a room it opens asks of the relay: from the start, before anyone joins.
    return open_room(member, message.value(kGuards, false),
                     usable_room_size(message.value(kRoomSize, kDefaultRoomSize)), hold_window_in(message, kWindow));
  }
  if (rooms_.count(wanted) == 0) return note_wrong_code(member);
  join_room(member, wanted, message.value(kAuth, nlohmann::json()));
}

int RelayServer::rooms_opened_by(const std::string& address) const {
  int opened = 0;
  for (const auto& room : rooms_) {
    opened += static_cast<int>(std::count_if(room.second.inside.begin(), room.second.inside.end(),
                                             [&address](const Member* member) {
                                               return member->holds_room() && member->connected_from(address);
                                             }));
  }
  return opened;
}

void RelayServer::open_room(Member& member, bool guarded, int room_size, float hold_window) {
  const bool room_to_give =
      rooms_.size() < kMaxRelayRooms && rooms_opened_by(member.connection.address()) < limits_.rooms_per_address;
  const std::string code = room_to_give ? new_room_code() : std::string();
  if (code.empty()) {
    member.connection.close();
    return;
  }
  Room& room = rooms_[code];
  room.guarded = guarded;
  room.room_size = usable_room_size(room_size);
  room.hold_window = hold_window;
  place_in(member, code);
  member.peer = kHostId;
  issue_token(member, false);
  member.connection.send(welcome_for(member));
  offer_datagrams(member);
}

void RelayServer::join_room(Member& member, const std::string& room, const nlohmann::json& auth) {
  Room* wanted = room_of(room);
  if (wanted == nullptr) return member.connection.close();
  // A room left with only held places has no game to join yet: whoever held a place may come
  // back to it (and host it), a stranger may not.
  if (members_of(room).empty() && !wanted->host_held()) return member.connection.refuse("the game's host is gone");
  const int id = free_peer_id(seats_taken(room), wanted->room_size);
  if (id == kNoPeerId) return member.connection.refuse(game_full_reason(wanted->room_size));
  place_in(member, room);
  if (wanted->guarded) {
    ask(member, id, auth);
  } else {
    let_in(member, id);
  }
}

void RelayServer::resume_room(Member& member, const std::string& room, const std::string& token) {
  Room* wanted = room_of(room);
  if (wanted == nullptr) return member.connection.refuse(kResumeRefused);
  // Its old connection may still be open here (this side has not noticed the drop yet): the
  // place goes on through the new one, and the room hears nothing of the old.
  for (Member* other : entered(room)) {
    if (other->in_room() && same_resume_token(token, other->token)) {
      const int id = other->peer;
      other->superseded = true;
      other->token.clear();
      other->connection.close();
      place_in(member, room);
      return let_in(member, id, true);
    }
  }
  const auto held = std::find_if(wanted->held.begin(), wanted->held.end(),
                                 [&token](const HeldPlace& place) { return same_resume_token(token, place.token); });
  if (held == wanted->held.end()) return member.connection.refuse(kResumeRefused);
  const int id = held->peer;
  wanted->held.erase(held);
  place_in(member, room);
  // A room whose host is gone for good and that nobody is in: whoever comes back hosts it.
  if (id != kHostId && opener_of(room) == nullptr && !wanted->host_held() && members_of(room).empty()) {
    member.peer = kHostId;
    wanted->host_was = id;
    issue_token(member, false);
    nlohmann::json welcome = welcome_for(member);
    welcome[kHostMoved] = id;  // it was that machine, and is the host now
    welcome[kGuards] = wanted->guarded;
    welcome[kRoomSize] = wanted->room_size;
    welcome[kWindow] = wanted->hold_window;
    member.connection.send(welcome);
    offer_datagrams(member);
    return;
  }
  let_in(member, id, true);
}

void RelayServer::let_in(Member& member, int id, bool back) {
  member.peer = id;
  member.asking_as = kNoPeerId;
  member.auth = nullptr;
  issue_token(member, false);  // a token gets a place back once: a new one from here
  nlohmann::json welcome = welcome_for(member);
  // One that was away while a new host was elected is told who it was, to set its ids right.
  if (back && id != kHostId) {
    if (const Room* room = room_of(member.room); room != nullptr && room->host_was != kNoPeerId) {
      welcome[kHostMoved] = room->host_was;
    }
  }
  member.connection.send(welcome);
  offer_datagrams(member);
  tell_room(member.room, id, {{kKind, back ? kBack : kArrived}, {kFrom, id}});
  // The host is back: newcomers nobody decided on while it was away are asked of it.
  if (id == kHostId) {
    if (const Room* room = room_of(member.room); room != nullptr && room->guarded) {
      for (Member* other : entered(member.room)) {
        if (other->asking() && !other->connection.closed()) ask(*other, other->asking_as, other->auth);
      }
    }
  }
}

void RelayServer::issue_token(Member& member, bool grant) {
  const Room* room = room_of(member.room);
  const float window = room != nullptr ? room->hold_window : 0.0f;
  member.token = window > 0.0f ? new_resume_token() : std::string();
  member.window = member.token.empty() ? 0.0f : window;
  if (grant) {
    member.connection.send({{kKind, kResumeGrant}, {kResume, member.token}, {kWindow, member.window}});
  }
}

std::vector<int> RelayServer::others_in(const std::string& room, int except) const {
  std::vector<int> others;
  for (const Member* other : entered(room)) {
    if (other->in_room() && !other->connection.closed() && other->peer != except) others.push_back(other->peer);
  }
  if (const Room* wanted = room_of(room)) {
    for (const HeldPlace& place : wanted->held) {
      if (place.peer != except) others.push_back(place.peer);
    }
  }
  std::sort(others.begin(), others.end());
  return others;
}

nlohmann::json RelayServer::welcome_for(const Member& member) const {
  nlohmann::json welcome = {{kKind, kWelcome},
                            {kTo, member.peer},
                            {kPeers, others_in(member.room, member.peer)},
                            {kRoom, member.room},
                            {kVersion, kProtocolVersion}};
  if (!member.token.empty()) {
    welcome[kResume] = member.token;
    welcome[kWindow] = member.window;
  }
  return welcome;
}

bool RelayServer::settle_rooms() {
  bool told = false;
  for (const auto& member : members_) {
    if (!member->left_untold()) continue;
    member->farewelled = true;
    if (!missed_by_a_room(*member)) continue;
    settle_departure(*member);
    told = true;
  }
  return told;
}

void RelayServer::settle_departure(Member& member) {
  Room* room = room_of(member.room);
  if (room == nullptr || member.superseded) return;
  if (member.asking()) {
    // A newcomer that gave up waiting to be let in: the host hears it is gone, as before.
    tell_room(member.room, member.asking_as, {{kKind, kGone}, {kFrom, member.asking_as}});
    return;
  }
  if (!member.in_room()) return;
  if (member.place_held()) {
    room->held.push_back({member.peer, member.token, member.window, 0.0f});
    tell_room(member.room, member.peer, {{kKind, kDropped}, {kFrom, member.peer}});
    return;
  }
  if (member.peer == kHostId) return elect_host(member.room);
  tell_room(member.room, member.peer, {{kKind, kGone}, {kFrom, member.peer}});
}

void RelayServer::elect_host(const std::string& room) {
  Room* wanted = room_of(room);
  if (wanted == nullptr) return;
  std::vector<Member*> inside = members_of(room);
  inside.erase(std::remove_if(inside.begin(), inside.end(),
                              [](const Member* member) { return member->peer == kHostId; }),
               inside.end());
  if (inside.empty()) return;  // nobody to elect: the room waits for a held place, or closes
  Member* elected = *std::min_element(inside.begin(), inside.end(),
                                      [](const Member* a, const Member* b) { return a->peer < b->peer; });
  const int was = elected->peer;
  elected->peer = kHostId;
  wanted->host_was = was;
  issue_token(*elected, false);  // its old token named a guest's place: a host's from here
  for (Member* member : members_of(room)) {
    nlohmann::json moved = {{kKind, kHostMoved}, {kFrom, was}};
    if (member == elected) {
      moved[kGuards] = wanted->guarded;
      moved[kRoomSize] = wanted->room_size;
      moved[kWindow] = wanted->hold_window;
      if (!elected->token.empty()) moved[kResume] = elected->token;
    }
    member->connection.send(moved);
  }
  // Newcomers the old host had not decided on are asked of the new one.
  if (wanted->guarded) {
    for (Member* member : entered(room)) {
      if (member->asking() && !member->connection.closed()) ask(*member, member->asking_as, member->auth);
    }
  }
}

void RelayServer::expire_held_places(float seconds) {
  std::vector<std::string> hostless;
  for (auto& [code, room] : rooms_) {
    for (HeldPlace& place : room.held) place.held_for += seconds;
    std::vector<HeldPlace> gone;
    room.held.erase(std::remove_if(room.held.begin(), room.held.end(),
                                   [&gone](const HeldPlace& place) {
                                     if (place.held_for <= place.window) return false;
                                     gone.push_back(place);
                                     return true;
                                   }),
                    room.held.end());
    for (const HeldPlace& place : gone) {
      if (place.peer == kHostId) {
        hostless.push_back(code);
      } else {
        tell_room(code, place.peer, {{kKind, kGone}, {kFrom, place.peer}});
      }
    }
  }
  for (const std::string& code : hostless) elect_host(code);
  close_empty_rooms();
}

void RelayServer::close_empty_rooms() {
  for (auto room = rooms_.begin(); room != rooms_.end();) {
    const bool empty = room->second.held.empty() && members_of(room->first).empty() &&
                       std::none_of(room->second.inside.begin(), room->second.inside.end(), [](const Member* member) {
                         return member->asking() && !member->connection.closed();
                       });
    room = empty ? rooms_.erase(room) : std::next(room);
  }
}

bool RelayServer::missed_by_a_room(const Member& member) const {
  return member.seat() != kNoPeerId && rooms_.count(member.room) != 0;
}

void RelayServer::tell_room(const std::string& room, int except, const nlohmann::json& message) {
  for (Member* member : members_of(room)) {
    if (member->peer != except) member->connection.send(message);
  }
}

const std::vector<RelayServer::Member*>& RelayServer::entered(const std::string& room) const {
  static const std::vector<Member*> kNobody;
  const auto found = rooms_.find(room);
  return found != rooms_.end() ? found->second.inside : kNobody;
}

std::vector<RelayServer::Member*> RelayServer::members_of(const std::string& room) {
  std::vector<Member*> found;
  for (Member* member : entered(room)) {
    if (member->inside(room)) found.push_back(member);
  }
  return found;
}

void RelayServer::place_in(Member& member, const std::string& code) {
  member.room = code;
  rooms_[code].inside.push_back(&member);
}

void RelayServer::take_out_of_room(const Member& member) {
  Room* room = room_of(member.room);
  if (room == nullptr) return;  // (its room closed first)
  std::vector<Member*>& inside = room->inside;
  inside.erase(std::remove(inside.begin(), inside.end(), &member), inside.end());
}

}  // namespace redgem::net
