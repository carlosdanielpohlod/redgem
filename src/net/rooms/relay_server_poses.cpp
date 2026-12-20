// RelayServer: interest management in its rooms. A room whose opener said a radius is told
// only of the objects near each machine's own (net/interest.hpp), as a game hosted directly
// is; the opener hears every pose, as a host does. The relay decodes the poses to know where
// the objects are, which it otherwise never looks inside.

#include "net/rooms/relay_server.hpp"

#include <optional>
#include <vector>

namespace redgem::net {

using namespace wire;

namespace {

// The pose whole, for a machine it just came in reach of: what was passed on, with where the
// object is in place of what changed.
nlohmann::json whole_message(const nlohmann::json& passed, const PoseUpdate& update, const Pose& claimed) {
  PoseUpdate whole;
  whole.key = update.key;
  whole.position = claimed.position;
  whole.rotation = packed_rotation(claimed.rotation);
  whole.animation = update.animation;
  nlohmann::json message = passed;
  message[kData] = nlohmann::json::binary(encoded(whole));
  return message;
}

// Whether machine `receiver` is told of machine `sender`'s object, and how: the opener hears
// every pose, as a host does.
PoseReach reach_of(InterestFilter& interest, int receiver, int sender, const std::string& key, Vec3 position) {
  if (receiver == kHostId) return PoseReach::AsSent;
  return interest.reach(receiver, sender, key, position);
}

// The bytes of a pose as one machine is sent it, packed once however many are sent it that way.
const std::vector<std::uint8_t>& pose_bytes(PoseReach reach, const nlohmann::json& as_sent, const nlohmann::json& whole,
                                            std::optional<std::vector<std::uint8_t>>& sent_bytes,
                                            std::optional<std::vector<std::uint8_t>>& whole_bytes) {
  std::optional<std::vector<std::uint8_t>>& bytes = reach == PoseReach::Whole ? whole_bytes : sent_bytes;
  if (!bytes) bytes = packed(reach == PoseReach::Whole ? whole : as_sent);
  return *bytes;
}

}  // namespace

void RelayServer::send_to(Member& member, const std::vector<std::uint8_t>& bytes, bool unreliable) {
  // (What came over TCP goes on over TCP: a pose there may say only what changed.)
  const bool went = unreliable && member.datagrams && member.datagrams->add(bytes);
  if (!went) member.connection.send_packed(bytes);
}

bool RelayServer::pass_pose_on(Member& sender, const nlohmann::json& passed, bool unreliable) {
  const auto room = room_poses_.find(sender.room);
  if (room == room_poses_.end() || !room->second.interest.enabled()) return false;
  RoomPoses& poses = room->second;
  const auto update = decoded(passed[kData].get_binary());
  if (!update) return false;  // not a pose: nobody makes anything of it, as without a radius
  const std::int64_t number = pose_number_in(passed).value_or(0);
  if (poses.heard.stale(sender.peer, update->key, number)) return true;  // a newer one went on already
  const auto claimed = poses.heard.take(sender.peer, *update, number);
  if (!claimed) return false;  // where it is is not known yet: everyone hears it
  poses.interest.track(sender.peer, update->key, claimed->position);
  send_pose_on(sender, passed, *update, *claimed, unreliable);
  return true;
}

void RelayServer::send_pose_on(Member& sender, const nlohmann::json& passed, const PoseUpdate& update,
                               const Pose& claimed, bool unreliable) {
  InterestFilter& interest = room_poses_[sender.room].interest;
  const nlohmann::json whole = whole_message(passed, update, claimed);
  std::optional<std::vector<std::uint8_t>> sent_bytes;
  std::optional<std::vector<std::uint8_t>> whole_bytes;
  for (Member* other : members_of(sender.room)) {
    if (other->peer == sender.peer) continue;
    const PoseReach reach = reach_of(interest, other->peer, sender.peer, update.key, claimed.position);
    if (reach == PoseReach::Skip) continue;
    send_to(*other, pose_bytes(reach, passed, whole, sent_bytes, whole_bytes), unreliable);
  }
}

}  // namespace redgem::net
