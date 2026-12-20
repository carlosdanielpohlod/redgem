// NetworkSession: what machines in a game hear from each other, and the poses of the objects they
// move (NetworkSync), sent in a format of their own (pose_codec.hpp), saying only what changed.

#include "net/network_session.hpp"

#include <iterator>
#include <utility>

namespace redgem::net {

using namespace wire;

namespace {

nlohmann::json numbers_of(Vec3 vector) { return nlohmann::json::array({vector.x, vector.y, vector.z}); }

nlohmann::json clip_of(const std::optional<ClipPart>& clip) {
  if (!clip) return nullptr;
  return nlohmann::json::array({clip->clip, clip->time, clip->speed, clip->loop, clip->playing});
}

nlohmann::json graph_side(const std::vector<WeightedClipPart>& side) {
  auto result = nlohmann::json::array();
  for (const auto& entry : side) result.push_back(nlohmann::json::array({clip_of(entry.clip), entry.weight}));
  return result;
}

nlohmann::json animation_of(const AnimationPart& part) {
  auto result = nlohmann::json::array({part.fade, part.layer_weight, clip_of(part.own), clip_of(part.layer)});
  if (part.graph) {
    const auto& graph = *part.graph;
    result.push_back(nlohmann::json::array(
        {graph.blend, graph.remaining, graph.playing, graph_side(graph.from), graph_side(graph.to)}));
  }
  return result;
}

// A pose as the game's scripts hear it (kPoseMessageName): [key, position, rotation], then its
// animation (or nil, before an acked input number) and the acked input number when there is one.
nlohmann::json placement(const PoseUpdate& update, const Pose& pose, std::optional<std::int64_t> acked = std::nullopt) {
  nlohmann::json heard =
      nlohmann::json::array({update.key, numbers_of(pose.position), numbers_of(quat_to_euler_degrees(pose.rotation))});
  if (update.animation) heard.push_back(animation_of(*update.animation));
  if (!acked) return heard;
  if (!update.animation) heard.push_back(nullptr);
  heard.push_back(*acked);
  return heard;
}

// The sequence number a host's ack carries: its data (Network.acknowledge sends it bare), or the
// first of it; 0 when none.
std::int64_t input_ack_of(const nlohmann::json& message) {
  const nlohmann::json data = message.value(kData, nlohmann::json());
  const nlohmann::json& said = data.is_array() && !data.empty() ? data[0] : data;
  return said.is_number_integer() ? said.get<std::int64_t>() : 0;
}

nlohmann::json with_acked_input(nlohmann::json message, std::optional<std::int64_t> acked) {
  if (acked) message[kAckedInput] = *acked;
  return message;
}

// The pose an object is believed to be at, whole: what the others start from again once the host
// no longer passes on what its machine says (see NetworkSession::relay_pose).
PoseUpdate whole_pose(const PoseUpdate& update, const Pose& shown) {
  PoseUpdate whole;
  whole.key = update.key;
  whole.position = shown.position;
  whole.rotation = packed_rotation(shown.rotation);
  whole.animation = update.animation;
  return whole;
}

// That pose as a message from machine `from`, stamped with the host's clock: what a machine it
// just came in reach of is sent, and what everyone is sent while the others place the object
// where the host believes it.
nlohmann::json whole_message(const PoseUpdate& update, const Pose& shown, int from, const nlohmann::json& passed,
                             double clock) {
  const std::int64_t number = pose_number_in(passed).value_or(0);
  return with_acked_input(stamped(pose_message(encoded(whole_pose(update, shown)), from, number), clock),
                          acked_input_in(passed));
}

// The bytes of a pose as one machine is sent it, packed once however many are sent it that way.
const std::vector<std::uint8_t>& pose_bytes(PoseReach reach, const nlohmann::json& as_sent,
                                            const nlohmann::json& whole,
                                            std::optional<std::vector<std::uint8_t>>& sent_bytes,
                                            std::optional<std::vector<std::uint8_t>>& whole_bytes) {
  std::optional<std::vector<std::uint8_t>>& bytes = reach == PoseReach::Whole ? whole_bytes : sent_bytes;
  if (!bytes) bytes = packed(reach == PoseReach::Whole ? whole : as_sent);
  return *bytes;
}

}  // namespace

bool NetworkSession::send_pose(const std::string& key, Vec3 position, Quat rotation,
                               const std::optional<Animated>& animated, std::optional<std::int64_t> acked) {
  if (!can_send_pose(key, position, rotation)) return false;
  const PoseUpdate update = poses_.sent.update(key, position, rotation, animated);
  const std::int64_t number = ++pose_number_;
  const nlohmann::json message = with_acked_input(pose_message(encoded(update), id_, number), acked);
  const PoseUpdate whole = datagram_pose(key, position, rotation, update);
  // Where this machine's objects are is what the others' reach is judged from, hosting.
  if (relaying() && interest_.enabled()) interest_.track(id_, key, position);
  return deliver_pose(message, with_acked_input(pose_message(encoded(whole), id_, number), acked), key, position);
}

void NetworkSession::hear_from_game(const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  const int from = message.value(kFrom, 0);
  if (message[kKind] == kPose) return hear_pose(from, message, events);
  // (Only the host's acks count: another guest's would make this machine stop repeating.)
  if (message[kName] == kInputAckMessageName && from == kHostId) note_input_acked(input_ack_of(message));
  // (Only the host goes by when a guest says it saw the others: see Physics.rewind.)
  const std::optional<double> seen_at = relaying() ? time_in(message, kViewTime) : std::nullopt;
  events.push_back(NetworkEvent::message(from, message[kName], message.value(kData, nlohmann::json()), seen_at));
}

void NetworkSession::hear_pose(int from, const nlohmann::json& message, std::vector<NetworkEvent>& events) {
  const auto update = decoded(message[kData].get_binary());
  if (!update) return;  // not a pose: nothing of it is used
  if (const auto whole = poses_.heard.take(from, *update, pose_number_in(message).value_or(0))) {
    const auto at = time_in(message, kHostTime);
    events.push_back(
        NetworkEvent::message(from, kPoseMessageName, placement(*update, *whole, acked_input_in(message)), at));
  }
}

void NetworkSession::set_interest_radius(float radius) {
  interest_.set_radius(radius);
  if (guards_a_room()) tell_relay_the_radius();
}

void NetworkSession::tell_relay_the_radius() {
  links_.front().connection.send({{kKind, kInterest}, {kData, interest_.radius()}});
}

void NetworkSession::validate_movement(const MovementRules& rules) {
  // (What the others place where the host believed it stays so until its machine sends it whole:
  // turned off, the host still passes its poses on whole until then.)
  movement_.configure(rules);
}

void NetworkSession::relay_checked_pose(Link& link, const nlohmann::json& passed, std::vector<NetworkEvent>& events) {
  const auto update = decoded(passed[kData].get_binary());
  if (!update) return;  // not a pose: nobody hears of it
  const auto claimed = poses_.heard.take(link.peer, *update, pose_number_in(passed).value_or(0));
  if (!claimed) {
    queue_for_everyone_but(link.peer, passed);  // nothing to check it against: as without validation
    return;
  }
  check_and_relay_pose(link, *update, *claimed, passed, events);
}

void NetworkSession::relay_interest_pose(Link& link, const nlohmann::json& passed, std::vector<NetworkEvent>& events) {
  const auto update = decoded(passed[kData].get_binary());
  const auto claimed = update ? poses_.heard.take(link.peer, *update, pose_number_in(passed).value_or(0))
                              : std::nullopt;
  if (!claimed) {
    // Not a pose, or where it is is not known yet: everyone hears it, as without a radius.
    queue_for_everyone_but(link.peer, passed);
    return;
  }
  interest_.track(link.peer, update->key, claimed->position);
  queue_pose(link.peer, update->key, claimed->position, passed,
             whole_message(*update, *claimed, link.peer, passed, clock_));
  const nlohmann::json heard = placement(*update, *claimed, acked_input_in(passed));
  events.push_back(NetworkEvent::message(link.peer, kPoseMessageName, heard, clock_));
}

void NetworkSession::queue_pose(int from, const std::string& key, Vec3 position, const nlohmann::json& as_sent,
                                const nlohmann::json& whole) {
  if (!interest_.enabled()) return queue_for_everyone_but(from, as_sent);
  const bool unreliable = goes_unreliably(as_sent);
  std::optional<std::vector<std::uint8_t>> sent_bytes;
  std::optional<std::vector<std::uint8_t>> whole_bytes;
  for (Link& link : links_) {
    if (!link.is_another_than(from)) continue;
    const PoseReach reach = interest_.reach(link.peer, from, key, position);
    if (reach == PoseReach::Skip) continue;
    send_packed_on(link, pose_bytes(reach, as_sent, whole, sent_bytes, whole_bytes), unreliable);
  }
}

void NetworkSession::check_and_relay_pose(Link& link, const PoseUpdate& update, const Pose& claimed,
                                          const nlohmann::json& passed, std::vector<NetworkEvent>& events) {
  if (placed_.from_before(link.peer, update.key, claimed.position)) return drop_late_pose(link.peer, update.key);
  const MovementVerdict verdict = movement_.check(link.peer, update.key, claimed.position);
  if (verdict.ignored) return;  // more objects than are followed: nobody hears of it
  const Pose shown{verdict.position, claimed.rotation};
  relay_pose(link.peer, update, shown, passed, verdict.valid);
  events.push_back(NetworkEvent::message(link.peer, kPoseMessageName, placement(update, shown), clock_));
  if (!verdict.valid) correct(link, update.key, verdict.position, verdict.kick);
}

void NetworkSession::relay_pose(int from, const PoseUpdate& update, const Pose& shown, const nlohmann::json& passed,
                                bool valid) {
  const auto source = std::make_pair(from, update.key);
  if (interest_.enabled()) interest_.track(from, update.key, shown.position);
  if (passes_as_sent(source, update, valid)) {
    diverged_.erase(source);
    const nlohmann::json whole = interest_.enabled() ? whole_message(update, shown, from, passed, clock_) : passed;
    queue_pose(from, update.key, shown.position, passed, whole);
    return;
  }
  if (diverged_of(from) < kMaxDivergedObjects) diverged_.insert(source);
  const nlohmann::json believed = whole_message(update, shown, from, passed, clock_);
  queue_pose(from, update.key, shown.position, believed, believed);
}

bool NetworkSession::passes_as_sent(const std::pair<int, std::string>& source, const PoseUpdate& update,
                                    bool valid) const {
  return valid && (update.whole() || diverged_.count(source) == 0);
}

void NetworkSession::correct(Link& link, const std::string& key, Vec3 position, bool struck_out) {
  link.connection.send(
      game_message(kCorrectionMessageName, nlohmann::json::array({key, numbers_of(position)}), kHostId, link.peer));
  if (!struck_out) return;
  // Past kick_after it is let go, and kick tells it why first.
  kick(link, "too many moves the host did not believe (movement validation, kick_after)");
}

void NetworkSession::place_object(int owner, const std::string& key, Vec3 position) {
  movement_.place(owner, key, position);
  placed_.place(owner, key, position);
  if (interest_.enabled()) interest_.track(owner, key, position);
}

void NetworkSession::drop_late_pose(int peer, const std::string& key) {
  if (diverged_of(peer) < kMaxDivergedObjects) diverged_.insert({peer, key});
}

void NetworkSession::forget_movement_of(int peer) {
  movement_.forget(peer);
  placed_.forget(peer);
  diverged_.erase(first_diverged_of(peer), first_diverged_of(peer + 1));
}

std::size_t NetworkSession::diverged_of(int peer) const {
  return static_cast<std::size_t>(std::distance(first_diverged_of(peer), first_diverged_of(peer + 1)));
}

}  // namespace redgem::net
