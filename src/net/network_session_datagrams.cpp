// NetworkSession: the links' datagrams, over which poses and input commands go while they get
// through (net/datagram/datagram_channel.hpp), and the rest of the game over TCP.

#include <algorithm>

#include "core/log.hpp"
#include "net/network_session.hpp"

namespace redgem::net {

using namespace wire;

namespace {

// Whether a game message is an input command or the host's ack of one.
bool is_input_talk(const nlohmann::json& message) {
  if (message[kKind] != kGameMessage) return false;
  const std::string name = message.value(kName, std::string());
  return name == kInputMessageName || name == kInputAckMessageName;
}

// The sequence number an input command carries first in its data ([sequence, command]); 0 when none.
std::int64_t input_sequence(const nlohmann::json& message) {
  const nlohmann::json data = message.value(kData, nlohmann::json());
  if (!data.is_array() || data.empty() || !data[0].is_number_integer()) return 0;
  return data[0].get<std::int64_t>();
}

const std::uint8_t* bytes_of(const std::string& text) { return reinterpret_cast<const std::uint8_t*>(text.data()); }

}  // namespace

void NetworkSession::open_datagrams(std::uint16_t port) {
  std::string error;
  udp_ = Datagrams::open_alone(port, error);
  if (!udp_.valid()) udp_ = Datagrams::open_alone(0, error);
  if (!udp_.valid()) log::info("this game sends everything over TCP: no UDP port (" + error + ")");
}

void NetworkSession::offer_datagrams(Link& link) {
  link.datagrams.reset();
  link.on_datagrams = false;
  link.newest_datagram_input = 0;  // (a machine numbers its commands from 1 again as it comes back)
  if (!uses_datagrams_ || !udp_.valid()) return;
  const auto offer = new_datagram_offer(identity_ != nullptr);
  if (!offer) return;
  link.datagrams.emplace(DatagramRole::Host, *offer);
  link.connection.send(datagram_offer({*offer, udp_.local_port()}));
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
  std::string from;
  std::uint16_t port = 0;
  for (int taken = 0; taken < kMaxMessagesPerPoll && !offline() && udp_.receive(udp_arrived_, from, port); ++taken)
    take_datagram(from, port, events);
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
  if (link.connection.closed() || !police_message(link) || repeated_input(link, *message)) return;
  unreliable_turn_ = true;
  handle(link, *message, events);
  unreliable_turn_ = false;
}

bool NetworkSession::may_come_unreliably(const nlohmann::json& message) {
  return message[kKind] == kPose ? message.contains(kData) : is_input_talk(message);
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
  log::info("no datagrams get through to the host: poses and input commands go over TCP");
}

void NetworkSession::flush_datagrams() {
  if (!udp_.valid()) return;
  if (!relaying() && !links_.empty()) repeat_inputs(links_.front());
  for (Link& link : links_)
    if (link.datagrams) link.datagrams->flush(impaired_);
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

bool NetworkSession::deliver_pose(const nlohmann::json& message, const nlohmann::json& whole) {
  if (relaying()) return deliver_pose_as_host(message, whole);
  Link& host = links_.front();
  if (!host.datagrams || !host.datagrams->add(packed(whole))) host.connection.send(message);
  return true;
}

bool NetworkSession::deliver_pose_as_host(const nlohmann::json& message, const nlohmann::json& whole) {
  const std::vector<std::uint8_t> changed = packed(stamped(message, clock_));
  const std::vector<std::uint8_t> all_of_it = packed(stamped(whole, clock_));
  for (Link& link : links_) {
    if (!link.is_another_than(id_)) continue;
    if (!link.datagrams || !link.datagrams->add(all_of_it)) link.connection.send_packed(changed);
  }
  return true;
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

bool NetworkSession::repeated_input(Link& link, const nlohmann::json& message) {
  if (!relaying() || message.value(kName, std::string()) != kInputMessageName) return false;
  const std::int64_t sequence = input_sequence(message);
  if (sequence <= link.newest_datagram_input) return true;
  link.newest_datagram_input = sequence;
  return false;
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
