// RelayServer: a poll's turn for every machine, and what keeps one machine from costing the
// others more than its share.

#include "net/rooms/relay_server.hpp"

#include <algorithm>

#include "net/stun/step_time.hpp"

namespace redgem::net {

using namespace wire;

namespace {

// Whether a message for `to`, passed on in a room, goes to the machine that is `peer` there.
bool is_for(int to, int peer) { return to == kEveryone || to == peer; }

}  // namespace

bool RelayServer::start(std::uint16_t port, std::string& error, std::shared_ptr<const TlsIdentity> identity) {
  identity_ = std::move(identity);
  listener_ = Socket::listen_on(port, error);
  if (!listener_.valid()) return false;
  port_ = listener_.local_port();
  open_datagrams();  // (the relay works without: everything goes over TCP)
  return true;
}

// (What a poll passed on goes out together, a write a machine, before what is still held is
// weighed; the news of who left goes out in the same poll.)
void RelayServer::poll(float seconds) {
  if (!listener_.valid()) return;
  guessers_.forgive(seconds);
  accept_rest_ = std::max(0.0f, accept_rest_ - seconds);
  accept_newcomers();
  // By index: nothing below adds members, but entering a room touches other members.
  for (std::size_t i = 0; i < members_.size(); ++i) serve(*members_[i], seconds);
  receive_datagrams();
  tend_datagrams(seconds);
  flush_datagrams();
  flush_members();
  shed_load();
  drop_closed_members();
  flush_members();
}

void RelayServer::flush_members() {
  for (const auto& member : members_) member->connection.flush();
}

bool RelayServer::wait(float seconds) const {
  // Messages that arrived and still wait their turn (see kMaxMessagesPerPoll) are work for now,
  // as is what arrived and waits in a connection's TLS.
  const auto has_work = [](const auto& member) { return member->connection.work_waiting(); };
  if (std::any_of(members_.begin(), members_.end(), has_work)) return true;
  return Socket::wait(watched(), sleep_seconds(seconds));
}

std::vector<Watched> RelayServer::watched() const {
  // (A newcomer that cannot be taken would end every wait at once: it is not watched for a while.)
  std::vector<Watched> watched;
  if (!resting()) watched.push_back({&listener_, false});
  if (udp_.valid()) watched.push_back({nullptr, false, &udp_});
  for (const auto& member : members_) watched.push_back(member->connection.watched());
  return watched;
}

float RelayServer::sleep_seconds(float seconds) const {
  // (A channel's clocks count so much of a turn at most: a longer sleep would slow them.)
  if (!channels_.empty()) seconds = std::min(seconds, stun::kLongestCountedStepSeconds);
  return resting() ? std::min(seconds, accept_rest_) : seconds;
}

void RelayServer::serve(Member& member, float seconds) {
  Connection& connection = member.connection;
  if (!member.in_room()) wait_on(member, seconds);
  member.allowance.refill(seconds);
  charge(member, connection.pump());
  if (member.in_room()) connection.keep_in_touch(seconds);
  // (Only so many a poll: the rest wait for the next one, see kMaxMessagesPerPoll.)
  while (const auto message = connection.next_message()) {
    if (!charge(member, kRelayMessageCostBytes)) break;  // the message past what it may send goes nowhere
    handle(member, *message);
  }
}

void RelayServer::wait_on(Member& member, float seconds) {
  if (member.asking()) {
    await_verdict(member, seconds);
  } else {
    member.connection.keep_waiting(seconds);  // for it to say which room
  }
}

bool RelayServer::charge(Member& member, std::size_t bytes) {
  if (member.allowance.charge(bytes)) return true;
  // No game talks this much: a flood. One in a room is told why first; a newcomer is let go
  // quietly, as anyone may knock.
  if (member.in_room()) {
    member.connection.refuse("it sent more bytes than a game does (a flood)");
  } else {
    member.connection.close();
  }
  return false;
}

void RelayServer::shed_load() {
  std::size_t held = 0;
  for (const auto& member : members_) held += member->connection.held();
  // Whoever holds less than an even share is never the reason: with every machine under it the
  // total fits. The newest above it go first; those who were here before keep playing.
  const std::size_t share = max_buffered_bytes_ / kMaxRelayConnections;
  for (auto member = members_.rbegin(); member != members_.rend(); ++member) {
    if (held <= max_buffered_bytes_) return;
    const std::size_t holding = (*member)->connection.held();
    if (holding <= share) continue;
    // One in a room is told why first, as for a flood; a newcomer is let go quietly.
    if ((*member)->in_room()) {
      (*member)->connection.refuse("the relay let it go to shed load");
    } else {
      (*member)->connection.close();
    }
    held -= holding;
  }
}

void RelayServer::handle(Member& member, const nlohmann::json& message) {
  try {
    act_on(member, message);
  } catch (const nlohmann::json::exception&) {
    member.connection.close();  // (well_formed should have caught it: one machine never takes the relay down)
  }
}

void RelayServer::act_on(Member& member, const nlohmann::json& message) {
  if (member.asking()) return;  // nothing it says counts while the game of its room decides on it
  if (!member.in_room()) {
    hear_newcomer(member, message);
  } else if (is_game_message(message)) {
    pass_on(member, message);
  } else if (member.holds_room()) {
    hear_opener(member, message);
  }
}

void RelayServer::pass_on(Member& sender, const nlohmann::json& message, bool unreliable) {
  // Who it is from is what the relay knows, not what the message claims.
  const nlohmann::json passed = passed_on(message, sender.peer);
  const int to = passed.value(kTo, kEveryone);
  const std::vector<std::uint8_t> bytes = packed(passed);  // once, however many it goes to
  for (Member* other : members_of(sender.room)) {
    if (other->peer == sender.peer) continue;
    if (!is_for(to, other->peer)) continue;
    // (What came over TCP goes on over TCP: a pose there may say only what changed.)
    const bool went = unreliable && other->datagrams && other->datagrams->add(bytes);
    if (!went) other->connection.send_packed(bytes);
  }
}

void RelayServer::drop_closed_members() {
  // Telling a room that someone left can itself find another member gone (and that one may have
  // been the room's opener): go round until nothing more changes.
  for (bool changed = true; changed;) {
    close_rooms_without_opener();
    changed = tell_rooms_who_left();
  }
  for (const auto& member : members_) {
    if (!member->connection.closed()) continue;
    take_out_of_room(*member);
    forget_channel(*member);
  }
  members_.erase(std::remove_if(members_.begin(), members_.end(),
                                [](const std::unique_ptr<Member>& member) { return member->connection.closed(); }),
                 members_.end());
}

}  // namespace redgem::net
