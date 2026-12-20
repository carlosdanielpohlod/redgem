// RelayServer: interest management in its rooms. A room whose opener said a radius is told
// only of the objects near each machine's own (net/interest.hpp), as a game hosted directly
// is; the opener hears every pose, as a host does. The relay decodes the poses to know where
// the objects are, which it otherwise never looks inside.

#include "net/rooms/relay_server.hpp"

#include <optional>
#include <vector>

namespace redgem::net {

using namespace wire;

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
  // The pose whole, for a machine it just came in reach of: what was passed on, with where
  // the object is in place of what changed.
  PoseUpdate whole;
  whole.key = update->key;
  whole.position = claimed->position;
  whole.rotation = packed_rotation(claimed->rotation);
  whole.animation = update->animation;
  nlohmann::json whole_message = passed;
  whole_message[kData] = nlohmann::json::binary(encoded(whole));
  std::optional<std::vector<std::uint8_t>> sent_bytes;
  std::optional<std::vector<std::uint8_t>> whole_bytes;
  for (Member* other : members_of(sender.room)) {
    if (other->peer == sender.peer) continue;
    const PoseReach reach = other->peer == kHostId
                                ? PoseReach::AsSent  // the opener hears every pose, as a host does
                                : poses.interest.reach(other->peer, sender.peer, update->key, claimed->position);
    if (reach == PoseReach::Skip) continue;
    if (reach == PoseReach::Whole) {
      if (!whole_bytes) whole_bytes = packed(whole_message);
      send_to(*other, *whole_bytes, unreliable);
    } else {
      if (!sent_bytes) sent_bytes = packed(passed);
      send_to(*other, *sent_bytes, unreliable);
    }
  }
  return true;
}

}  // namespace redgem::net
