// RelayServer: datagrams. Each machine in a room gets a channel on the relay's UDP port, over
// which its poses and input commands come and go as they would with a host reached directly.
// Nothing is passed on from a datagram that did not check, nothing is sent to an address that did
// not show it hears (see DatagramChannel), and what comes over UDP counts against what a machine
// may send, as what comes over TCP does.

#include <algorithm>

#include "net/rooms/relay_server.hpp"

namespace redgem::net {

using namespace wire;

namespace {

const std::uint8_t* bytes_of(const std::string& text) { return reinterpret_cast<const std::uint8_t*>(text.data()); }

}  // namespace

void RelayServer::open_datagrams() {
  udp_ = Datagrams::open_alone(port_, datagram_failure_);
  if (!udp_.valid()) return;
  udp_link_ = std::make_unique<stun::UdpLink>(udp_);
  stun_ = std::make_unique<stun::StunResponder>(*udp_link_);
}

void RelayServer::offer_datagrams(Member& member) {
  if (!udp_.valid()) return;
  const auto offer = new_datagram_offer(identity_ != nullptr);
  // (A channel id already given, however unlikely, and this one goes over TCP.)
  if (!offer || channels_.count(offer->channel) != 0) return;
  forget_channel(member);  // (one offered before goes no more)
  member.datagrams.emplace(DatagramRole::Host, *offer);
  member.inputs = InputWindow();  // (a machine numbers its commands from 1 again as it comes back)
  channels_[offer->channel] = &member;
  member.connection.send(datagram_offer({*offer, udp_.local_port()}));
}

void RelayServer::receive_datagrams() {
  if (!udp_.valid()) return;
  // (Only so many a poll, as STUN alone would: a flood waits for the next one.)
  for (std::size_t read = 0; read < stun::kMostReadsPerPoll; ++read) {
    const auto arrival = udp_link_->receive();
    if (!arrival) return;
    take_arrival(*arrival);
  }
}

void RelayServer::take_arrival(const stun::Datagram& arrival) {
  const auto header = datagram_header(bytes_of(arrival.bytes), arrival.bytes.size());
  if (!header) {
    stun_->answer(arrival);
    return;
  }
  Member* member = member_of_channel(header->channel);
  if (member != nullptr) take_datagram(*member, *header, arrival);
}

void RelayServer::take_datagram(Member& member, const DatagramHeader& header, const stun::Datagram& arrival) {
  if (!member.datagrams) return;  // (one found by its channel has them)
  DatagramChannel& datagrams = *member.datagrams;
  const long taken = datagrams.counts().taken;
  const std::vector<std::string> messages = datagrams.take(header, bytes_of(arrival.bytes), arrival.bytes.size(),
                                                           DatagramPeer{arrival.address, arrival.port});
  // (One that did not check costs its sender nothing: anybody can send those, under any address.)
  if (datagrams.counts().taken == taken || !charge(member, arrival.bytes.size())) return;
  for (const std::string& message : messages) {
    if (!charge(member, kRelayMessageCostBytes)) return;
    hear_datagram(member, message);
  }
}

void RelayServer::hear_datagram(Member& member, const std::string& bytes) {
  const auto message = unpacked(bytes);
  if (!message || !well_formed(*message) || !may_come_unreliably(*message)) return;
  if (member.asking() || !member.in_room()) return;
  // (A guest repeats its newest commands in every datagram: each goes on once.)
  if (is_input_command(*message) && !member.inputs.take(input_sequence(*message))) return;
  try {
    pass_on(member, *message, true);
  } catch (const nlohmann::json::exception&) {
    member.connection.close();  // (as handle does: one machine never takes the relay down)
  }
}

RelayServer::Member* RelayServer::member_of_channel(std::uint32_t channel) {
  const auto found = channels_.find(channel);
  if (found == channels_.end() || found->second->connection.closed()) return nullptr;
  return found->second;
}

void RelayServer::tend_datagrams(float seconds) {
  for (const auto& member : members_) {
    if (member->datagrams) member->datagrams->update(seconds);
  }
}

void RelayServer::flush_datagrams() {
  if (!udp_.valid()) return;
  for (const auto& member : members_) {
    if (member->datagrams && !member->connection.closed()) member->datagrams->flush(*udp_link_);
  }
}

void RelayServer::forget_channel(const Member& member) {
  if (member.datagrams) channels_.erase(member.datagrams->id());
}

DatagramCounts RelayServer::datagram_counts() const {
  DatagramCounts all;
  for (const auto& member : members_) {
    if (!member->datagrams) continue;
    const DatagramCounts& counts = member->datagrams->counts();
    all.sent += counts.sent;
    all.taken += counts.taken;
    all.repeated += counts.repeated;
    all.unchecked += counts.unchecked;
    all.unanswered += counts.unanswered;
  }
  return all;
}

int RelayServer::members_on_datagrams() const {
  return static_cast<int>(std::count_if(members_.begin(), members_.end(), [](const auto& member) {
    return member->datagrams && member->datagrams->usable();
  }));
}

}  // namespace redgem::net
