// RelayServer: its rooms. Whoever asks for a new one opens it and gets its code, the others
// enter with the code. A room does not end with its host: a dropped machine's place is held when
// the game asked for it, and a host gone for good is replaced by the guest that has been there
// longest, so the game goes on (see relay_server.hpp).

#include "net/rooms/relay_server.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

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
  if (!asks_for_a_room(message)) return member.connection.close();  // anything else is not let in
  const std::string wanted = message[kRoom];
  const std::string token = message.value(kResume, std::string());
  if (!token.empty() && wanted != kNewRoom) return resume_room(member, wanted, token);
  if (wanted != kNewRoom) {
    if (rooms_.count(wanted) == 0) return note_wrong_code(member);
    return join_room(member, wanted, message.value(kAuth, nlohmann::json()));
  }
  // What the game of a room it opens asks of the relay: from the start, before anyone joins.
  open_room(member, asked_room(message));
}

RelayServer::Room RelayServer::asked_room(const nlohmann::json& hello) {
  Room room;
  room.guarded = hello.value(kGuards, false);
  room.room_size = usable_room_size(hello.value(kRoomSize, kDefaultRoomSize));
  room.hold_window = hold_window_in(hello, kWindow);
  room.interest.set_radius(hello.value(kInterestRadius, 0.0f));
  return room;
}

int RelayServer::rooms_opened_by(const std::string& address) const {
  int opened = 0;
  for (const auto& room : rooms_) {
    opened += static_cast<int>(std::count_if(
        room.second.inside.begin(), room.second.inside.end(),
        [&address](const Member* member) { return member->holds_room() && member->connected_from(address); }));
  }
  return opened;
}

void RelayServer::open_room(Member& member, Room room) {
  const bool room_to_give =
      rooms_.size() < kMaxRelayRooms && rooms_opened_by(member.connection.address()) < limits_.rooms_per_address;
  const std::string code = room_to_give ? new_room_code() : std::string();
  if (code.empty()) return member.connection.close();
  rooms_[code] = std::move(room);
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
  if (resume_open(member, room, token)) return;
  if (!resume_held(member, *wanted, room, token)) member.connection.refuse(kResumeRefused);
}

bool RelayServer::resume_open(Member& member, const std::string& room, const std::string& token) {
  // Its old connection may still be open here (this side has not noticed the drop yet): the
  // place goes on through the new one, and the room hears nothing of the old.
  for (Member* other : entered(room)) {
    if (!other->in_room() || !same_resume_token(token, other->token)) continue;
    const int id = other->peer;
    other->superseded = true;
    other->token.clear();
    other->connection.close();
    room_of(room)->forget_poses_of(id);
    place_in(member, room);
    let_in(member, id, true);
    return true;
  }
  return false;
}

bool RelayServer::resume_held(Member& member, Room& room, const std::string& code, const std::string& token) {
  const auto held = std::find_if(room.held.begin(), room.held.end(),
                                 [&token](const HeldPlace& place) { return same_resume_token(token, place.token); });
  if (held == room.held.end()) return false;
  const int id = held->peer;
  room.held.erase(held);
  place_in(member, code);
  // A room whose host is gone for good and that nobody is in: whoever comes back hosts it.
  const bool hostless = id != kHostId && opener_of(code) == nullptr && !room.host_held() && members_of(code).empty();
  if (hostless) {
    host_held_room(member, room, id);
  } else {
    let_in(member, id, true);
  }
  return true;
}

void RelayServer::host_held_room(Member& member, Room& room, int was) {
  member.peer = kHostId;
  room.host_was = was;
  issue_token(member, false);
  nlohmann::json welcome = welcome_for(member);
  welcome[kHostMoved] = was;  // it was that machine, and is the host now
  add_settings(welcome, room);
  member.connection.send(welcome);
  offer_datagrams(member);
}

void RelayServer::let_in(Member& member, int id, bool back) {
  member.peer = id;
  member.asking_as = kNoPeerId;
  member.auth = nullptr;
  issue_token(member, false);  // a token gets a place back once: a new one from here
  member.connection.send(welcome_back(member, back));
  offer_datagrams(member);
  tell_room(member.room, id, {{kKind, back ? kBack : kArrived}, {kFrom, id}});
  if (id == kHostId) ask_waiting_newcomers(member.room);  // the host is back: asked of it now
}

nlohmann::json RelayServer::welcome_back(const Member& member, bool back) const {
  nlohmann::json welcome = welcome_for(member);
  const Room* room = room_of(member.room);
  // One that was away while a new host was elected is told who it was, to set its ids right.
  if (back && member.peer != kHostId && room != nullptr && room->host_was != kNoPeerId) {
    welcome[kHostMoved] = room->host_was;
  }
  return welcome;
}

void RelayServer::ask_waiting_newcomers(const std::string& room) {
  const Room* wanted = room_of(room);
  if (wanted == nullptr || !wanted->guarded || opener_of(room) == nullptr) return;
  for (Member* member : entered(room)) {
    if (member->asking() && !member->connection.closed()) ask(*member, member->asking_as, member->auth);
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
    if (other->inside(room) && other->peer != except) others.push_back(other->peer);
  }
  held_others_in(room, except, others);
  std::sort(others.begin(), others.end());
  return others;
}

void RelayServer::held_others_in(const std::string& room, int except, std::vector<int>& others) const {
  const Room* wanted = room_of(room);
  if (wanted == nullptr) return;
  for (const HeldPlace& place : wanted->held) {
    if (place.peer != except) others.push_back(place.peer);
  }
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
  if (room == nullptr || member.superseded || (!member.in_room() && !member.asking())) return;
  room->forget_poses_of(member.seat());
  if (member.asking()) {  // gave up waiting to be let in: the host hears it is gone
    return tell_room(member.room, member.asking_as, {{kKind, kGone}, {kFrom, member.asking_as}});
  }
  if (member.place_held()) {
    room->held.push_back({member.peer, member.token, member.window, 0.0f});
    return tell_room(member.room, member.peer, {{kKind, kDropped}, {kFrom, member.peer}});
  }
  if (member.peer == kHostId) return elect_host(member.room);
  tell_room(member.room, member.peer, {{kKind, kGone}, {kFrom, member.peer}});
}

void RelayServer::elect_host(const std::string& room) {
  Member* elected = elected_member(room);
  if (elected == nullptr) return;  // nobody to elect: the room waits for a held place, or closes
  const int was = elected->peer;
  elected->peer = kHostId;
  Room& wanted = *room_of(room);
  wanted.host_was = was;
  wanted.forget_poses_of(was);  // its objects are the host's from here, and everyone sends whole again
  wanted.forget_poses_of(kHostId);
  issue_token(*elected, false);  // its old token named a guest's place: a host's from here
  tell_room_host_moved(room, *elected, was);
  ask_waiting_newcomers(room);  // newcomers the old host had not decided on, asked of the new one
}

RelayServer::Member* RelayServer::elected_member(const std::string& room) {
  std::vector<Member*> inside = members_of(room);
  inside.erase(
      std::remove_if(inside.begin(), inside.end(), [](const Member* member) { return member->peer == kHostId; }),
      inside.end());
  if (inside.empty()) return nullptr;
  return *std::min_element(inside.begin(), inside.end(),
                           [](const Member* a, const Member* b) { return a->peer < b->peer; });
}

void RelayServer::add_settings(nlohmann::json& message, const Room& room) {
  message[kGuards] = room.guarded;
  message[kRoomSize] = room.room_size;
  message[kWindow] = room.hold_window;
  message[kInterestRadius] = room.interest.radius();
}

void RelayServer::tell_room_host_moved(const std::string& room, Member& elected, int was) {
  const Room* wanted = room_of(room);
  for (Member* member : members_of(room)) {
    nlohmann::json moved = {{kKind, kHostMoved}, {kFrom, was}};
    if (member == &elected) {
      add_settings(moved, *wanted);
      if (!elected.token.empty()) moved[kResume] = elected.token;
    }
    member->connection.send(moved);
  }
}

void RelayServer::expire_held_places(float seconds) {
  std::vector<std::string> hostless;
  for (auto& [code, room] : rooms_) {
    if (expire_room(code, room, seconds)) hostless.push_back(code);
  }
  for (const std::string& code : hostless) elect_host(code);
  close_empty_rooms();
}

bool RelayServer::expire_room(const std::string& code, Room& room, float seconds) {
  bool host_gone = false;
  for (const HeldPlace& place : take_expired(room, seconds)) {
    if (place.peer == kHostId) {
      host_gone = true;
    } else {
      tell_room(code, place.peer, {{kKind, kGone}, {kFrom, place.peer}});
    }
  }
  return host_gone;
}

std::vector<RelayServer::HeldPlace> RelayServer::take_expired(Room& room, float seconds) {
  std::vector<HeldPlace> gone;
  for (HeldPlace& place : room.held) place.held_for += seconds;
  room.held.erase(std::remove_if(room.held.begin(), room.held.end(),
                                 [&gone](const HeldPlace& place) {
                                   if (place.held_for <= place.window) return false;
                                   gone.push_back(place);
                                   return true;
                                 }),
                  room.held.end());
  return gone;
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
