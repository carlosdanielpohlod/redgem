// NetworkSession: the links' datagrams, over which poses and input commands go while they get
// through (net/datagram/datagram_channel.hpp), and the rest of the game over TCP.

#include <algorithm>
#include <utility>

#include "core/log.hpp"
#include "net/network_session.hpp"

namespace redgem::net {

using namespace wire;

namespace {

const std::uint8_t* bytes_of(const std::string& text) { return reinterpret_cast<const std::uint8_t*>(text.data()); }

}  // namespace

void NetworkSession::open_datagrams(std::uint16_t port) {
  if (!uses_datagrams_) return;  // (told to send everything over TCP: no port is taken for nothing)
  std::string error;
  udp_ = Datagrams::open_alone(port, error);
  if (!udp_.valid()) udp_ = Datagrams::open_alone(0, error);
  if (!udp_.valid()) log::info("this game sends everything over TCP: no UDP port (" + error + ")");
}

void NetworkSession::serve_datagrams(const std::shared_ptr<SharedDatagramPort>& port) {
  if (!uses_datagrams_ || port == nullptr) return;
  served_udp_ = SharedDatagramPort::room_of(port);
  served_out_ = std::make_unique<ImpairedLink>(*served_udp_);
  served_out_->impair(impairment_);
  served_out_->impair_incoming(incoming_impairment_);
}

void NetworkSession::impair_datagrams(const DatagramImpairment& impairment) {
  impairment_ = impairment;
  impaired_.impair(impairment);
  if (served_out_) served_out_->impair(impairment);
}

void NetworkSession::impair_incoming_datagrams(const DatagramImpairment& impairment) {
  incoming_impairment_ = impairment;
  impaired_.impair_incoming(impairment);
  if (served_out_) served_out_->impair_incoming(impairment);
}

void NetworkSession::offer_datagrams(Link& link) {
  forget_channel(link);  // (one offered before goes no more)
  link.datagrams.reset();
  link.on_datagrams = false;
  arrived_inputs_.erase(link.peer);  // (a machine numbers its commands from 1 again as it comes back)
  if (!uses_datagrams_ || !datagrams_open()) return;
  const auto offer = new_datagram_offer(encrypts_datagrams());
  // (A channel id another room has, however unlikely, and this link goes over TCP.)
  if (!offer || !claims(offer->channel)) return;
  link.datagrams.emplace(DatagramRole::Host, *offer);
  link.connection.send(datagram_offer({*offer, datagram_port()}));
}

bool NetworkSession::claims(std::uint32_t channel) { return served_udp_ == nullptr || served_udp_->claim(channel); }

void NetworkSession::forget_channel(const Link& link) {
  if (served_udp_ && link.datagrams) served_udp_->release(link.datagrams->id());
}

void NetworkSession::accept_offer(const nlohmann::json& message) {
  const OfferedDatagrams offered = offer_in(message);
  if (links_.empty() || !takes_offer(offered)) return;
  std::string error;
  if (!udp_.valid()) udp_ = Datagrams::open_alone(0, error);
  if (!udp_.valid()) return;
  Link& host = links_.front();
  host.datagrams.emplace(DatagramRole::Guest, offered.offer, DatagramPeer{host.connection.address(), offered.port});
  host.on_datagrams = false;
}

bool NetworkSession::takes_offer(const OfferedDatagrams& offered) const {
  // (An encrypted link takes only encrypted datagrams: nothing of it goes in the clear.)
  return uses_datagrams_ && offered.offer.consistent() &&
         offered.offer.to_host.has_value() == rejoin_.trust.encrypted();
}

void NetworkSession::receive_datagrams(std::vector<NetworkEvent>& events) {
  if (served_out_) return receive_served_datagrams(events);
  // Through the impaired link, so what arrives meets what impair_incoming_datagrams said.
  for (int taken = 0; taken < kMaxMessagesPerPoll && !offline(); ++taken) {
    std::optional<stun::Datagram> arrival = impaired_.receive();
    if (!arrival) return;
    udp_arrived_ = std::move(arrival->bytes);
    take_datagram(arrival->address, arrival->port, events);
  }
}

void NetworkSession::receive_served_datagrams(std::vector<NetworkEvent>& events) {
  for (int taken = 0; taken < kMaxMessagesPerPoll && !offline(); ++taken) {
    auto arrival = served_out_->receive();
    if (!arrival) return;
    udp_arrived_ = std::move(arrival->bytes);
    take_datagram(arrival->address, arrival->port, events);
  }
}

void NetworkSession::take_datagram(const std::string& from, std::uint16_t port, std::vector<NetworkEvent>& events) {
  // (What is not a datagram of a channel here is dropped before anything is made of it.)
  const auto header = datagram_header(bytes_of(udp_arrived_), udp_arrived_.size());
  if (!header) return;
  Link* link = link_of_channel(header->channel);
  if (link == nullptr || !link->datagrams) return;
  for (const std::string& message :
       link->datagrams->take(*header, bytes_of(udp_arrived_), udp_arrived_.size(), {from, port}))
    hear_datagram(*link, message, events);
}

NetworkSession::Link* NetworkSession::link_of_channel(std::uint32_t channel) {
  const auto found = std::find_if(links_.begin(), links_.end(), [channel](const Link& link) {
    return link.datagrams && link.datagrams->id() == channel && !link.connection.closed();
  });
  return found != links_.end() ? &*found : nullptr;
}

void NetworkSession::hear_datagram(Link& link, const std::string& bytes, std::vector<NetworkEvent>& events) {
  const auto message = unpacked(bytes);
  if (!message || !well_formed(*message) || !may_come_unreliably(*message)) return;
  police(link, bytes.size(), 0.0f);
  if (link.connection.closed() || !police_message(link)) return;
  unreliable_turn_ = true;
  handle(link, *message, events);
  unreliable_turn_ = false;
}

void NetworkSession::tend_datagrams(float seconds) {
  for (Link& link : links_) tend_channel(link, seconds);
  if (!relaying()) age_inputs(seconds);
}

void NetworkSession::tend_channel(Link& link, float seconds) {
  if (!link.datagrams) return;
  link.datagrams->update(seconds);
  const bool usable = link.datagrams->usable();
  // Fallen back to TCP: what it heard over datagrams may have been lost, so this machine's poses
  // start over whole (and its input commands go over TCP as before).
  if (link.on_datagrams && !usable) poses_.sent.start_over();
  if (!usable && !relaying()) fall_back_inputs(link);
  link.on_datagrams = usable;
  if (!link.datagrams->gave_up() || link.told_given_up) return;
  link.told_given_up = true;
  log::info(std::string("no datagrams get through to the ") + (through_relay_ ? "relay" : "host") +
            ": poses and input commands go over TCP");
}

void NetworkSession::flush_datagrams() {
  if (!datagrams_open()) return;
  if (!relaying() && !links_.empty()) repeat_inputs(links_.front());
  for (Link& link : links_)
    if (link.datagrams) link.datagrams->flush(datagrams_out());
  // A turn of the impaired link: what its delay held and is due goes on (see DatagramImpairment).
  impaired_.turn();
  if (served_out_) served_out_->turn();
}

void NetworkSession::send_on(Link& link, const nlohmann::json& message) {
  send_packed_on(link, packed(message), goes_unreliably(message));
}

void NetworkSession::send_packed_on(Link& link, const std::vector<std::uint8_t>& bytes, bool unreliable) {
  if (unreliable && link.datagrams && link.datagrams->add(bytes)) return;
  link.connection.send_packed(bytes);
}

bool NetworkSession::goes_unreliably(const nlohmann::json& message) const {
  // (A pose passed on goes as it came: one that came over TCP may say only what changed, which
  // means nothing to a machine that lost the pose before it.)
  return message[kKind] == kPose ? unreliable_turn_ : is_input_talk(message);
}

bool NetworkSession::deliver_pose(const nlohmann::json& message, const nlohmann::json& whole, const std::string& key,
                                  Vec3 position) {
  if (relaying()) return deliver_pose_as_host(message, whole, key, position);
  Link& host = links_.front();
  if (!host.datagrams || !host.datagrams->add(packed(whole))) host.connection.send(message);
  return true;
}

bool NetworkSession::deliver_pose_as_host(const nlohmann::json& message, const nlohmann::json& whole,
                                          const std::string& key, Vec3 position) {
  const std::vector<std::uint8_t> changed = packed(stamped(message, clock_));
  const std::vector<std::uint8_t> all_of_it = packed(stamped(whole, clock_));
  for (Link& link : links_) {
    if (link.is_another_than(id_)) deliver_pose_to(link, key, position, changed, all_of_it);
  }
  return true;
}

void NetworkSession::deliver_pose_to(Link& link, const std::string& key, Vec3 position,
                                     const std::vector<std::uint8_t>& changed, const std::vector<std::uint8_t>& whole) {
  const PoseReach reach = interest_.reach(link.peer, id_, key, position);
  if (reach == PoseReach::Skip) return;
  if (!link.datagrams || !link.datagrams->add(whole)) {
    link.connection.send_packed(reach == PoseReach::Whole ? whole : changed);
  }
}

PoseUpdate NetworkSession::datagram_pose(const std::string& key, Vec3 position, Quat rotation,
                                         const PoseUpdate& update) {
  PoseUpdate whole;
  whole.key = key;
  whole.position = position;
  whole.rotation = packed_rotation(rotation);
  whole.animation = repeated_animation(key, update.animation);
  return whole;
}

std::optional<AnimationPart> NetworkSession::repeated_animation(const std::string& key,
                                                                const std::optional<AnimationPart>& told) {
  if (told) {
    const bool full = repeated_animations_.size() >= kMaxRememberedPoses && repeated_animations_.count(key) == 0;
    if (full) repeated_animations_.clear();
    repeated_animations_[key] = {*told, kRepeatedAnimationPoses};
    return told;
  }
  const auto found = repeated_animations_.find(key);
  if (found == repeated_animations_.end() || found->second.left <= 0) return std::nullopt;
  --found->second.left;
  return found->second.part;
}

bool NetworkSession::stale_pose(int from, const nlohmann::json& message) const {
  const auto number = pose_number_in(message);
  if (!number) return false;
  const auto update = decoded(message[kData].get_binary());
  return update && poses_.heard.stale(from, update->key, *number);
}

bool NetworkSession::queue_input(const nlohmann::json& message) {
  Link& host = links_.front();
  if (!host.datagrams || !host.datagrams->usable()) return false;
  unacked_inputs_.push_back({input_sequence(message), packed(message), false});
  inputs_due_ = true;
  if (unacked_inputs_.size() <= kRepeatedInputs) return true;
  // (The oldest goes no more; if it never went, it goes over TCP: a burst of commands in one
  // datagram must not all be lost with it.)
  if (!unacked_inputs_.front().sent) host.connection.send_packed(unacked_inputs_.front().bytes);
  unacked_inputs_.pop_front();
  return true;
}

void NetworkSession::repeat_inputs(Link& host) {
  if (!inputs_due_) return;
  inputs_due_ = false;
  since_inputs_went_ = 0.0f;
  for (UnackedInput& input : unacked_inputs_) {
    const bool went = host.datagrams && host.datagrams->add(input.bytes);
    if (!went && !input.sent) host.connection.send_packed(input.bytes);  // (datagrams fell through meanwhile)
    input.sent = true;
  }
}

void NetworkSession::note_input_acked(std::int64_t sequence) {
  while (!unacked_inputs_.empty() && unacked_inputs_.front().sequence <= sequence) unacked_inputs_.pop_front();
}

void NetworkSession::age_inputs(float seconds) {
  since_inputs_went_ += seconds;
  for (UnackedInput& input : unacked_inputs_) input.age += seconds;
  while (!unacked_inputs_.empty() && unacked_inputs_.front().age > kUnackedInputSeconds) unacked_inputs_.pop_front();
  if (!unacked_inputs_.empty() && since_inputs_went_ >= kInputRepeatSeconds) inputs_due_ = true;
}

void NetworkSession::fall_back_inputs(Link& host) {
  for (const UnackedInput& input : unacked_inputs_) host.connection.send_packed(input.bytes);
  unacked_inputs_.clear();
}

bool NetworkSession::repeated_input(int from, const nlohmann::json& message) {
  if (id_ != kHostId || message.value(kName, std::string()) != kInputMessageName) return false;
  return !arrived_inputs_[from].take(input_sequence(message));
}

bool NetworkSession::refused_from_relay(const nlohmann::json& message) {
  if (id_ != kHostId || !is_game_message(message)) return false;
  if (oversized_input(message)) {
    ++input_drops_.oversized;
    return true;
  }
  return repeated_input(message.value(kFrom, kNoPeerId), message);
}

DatagramCounts NetworkSession::datagram_counts() const {
  DatagramCounts all;
  for (const Link& link : links_) {
    if (!link.datagrams) continue;
    const DatagramCounts& counts = link.datagrams->counts();
    all.sent += counts.sent;
    all.taken += counts.taken;
    all.repeated += counts.repeated;
    all.unchecked += counts.unchecked;
    all.unanswered += counts.unanswered;
  }
  return all;
}

int NetworkSession::links_on_datagrams() const {
  return static_cast<int>(
      std::count_if(links_.begin(), links_.end(), [](const Link& link) { return link.on_datagrams; }));
}

bool NetworkSession::on_datagrams(int peer) const {
  const auto found = std::find_if(links_.begin(), links_.end(), [peer](const Link& link) { return link.peer == peer; });
  return found != links_.end() && found->on_datagrams;
}

void NetworkSession::move_datagram_port() {
  std::string error;
  Datagrams moved = Datagrams::open_alone(0, error);
  if (moved.valid()) udp_ = std::move(moved);
}

}  // namespace redgem::net
