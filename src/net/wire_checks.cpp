// Whether what arrived is a message of ours: every field there of the kind it should be.

#include <algorithm>
#include <cmath>
#include <limits>

#include "net/interest.hpp"
#include "net/pose_codec.hpp"
#include "net/wire.hpp"

namespace redgem::net {

namespace {

constexpr int kCompact = -1;  // nlohmann's "no indentation"
constexpr int kLargestId = kMaxPeers;

bool acceptable_at(const nlohmann::json& data, int depth);

bool acceptable_members(const nlohmann::json& object, int depth) {
  for (const auto& [key, value] : object.items()) {
    if (key.size() > kMaxNameBytes) return false;
    if (!acceptable_at(value, depth)) return false;
  }
  return true;
}

bool acceptable_elements(const nlohmann::json& array, int depth) {
  return std::all_of(array.begin(), array.end(),
                     [depth](const nlohmann::json& value) { return acceptable_at(value, depth); });
}

// Whether an array or a hash found `depth` levels down may be there, and holds no more than one may.
bool within_limits(const nlohmann::json& data, int depth) {
  return depth < kMaxDataDepth && data.size() <= kMaxDataMembers;
}

// Nil, true or false, a whole number, a number that is one (not infinity, not NaN), or a text: not
// bytes, which a game's data never is.
bool acceptable_scalar(const nlohmann::json& data) {
  if (data.is_number_float()) return std::isfinite(data.get<double>());
  return !data.is_binary();
}

bool acceptable_at(const nlohmann::json& data, int depth) {
  if (!data.is_structured()) return acceptable_scalar(data);
  if (!within_limits(data, depth)) return false;
  return data.is_object() ? acceptable_members(data, depth + 1) : acceptable_elements(data, depth + 1);
}

bool has_kind(const nlohmann::json& message) {
  return message.is_object() && message.contains(wire::kKind) && message[wire::kKind].is_string();
}

// A whole number from `lowest` to `highest`.
bool is_number_between(const nlohmann::json& value, int lowest, int highest) {
  return value.is_number_integer() && value >= lowest && value <= highest;
}

// The fields below may be missing; one that is there must be of its kind.
bool is_id(const nlohmann::json& message, const char* key) {
  return !message.contains(key) || is_number_between(message[key], 0, kLargestId);
}

// How many machines the game of a room takes (kRoomSize), when it says.
bool is_room_size(const nlohmann::json& message) {
  return !message.contains(wire::kRoomSize) || is_number_between(message[wire::kRoomSize], kMinRoomSize, kMaxPeers);
}

// How far a machine in a room is told of the others' objects (kInterestRadius), when it says.
bool is_interest_radius(const nlohmann::json& message) {
  if (!message.contains(wire::kInterestRadius)) return true;
  const nlohmann::json& radius = message[wire::kInterestRadius];
  return radius.is_number() && radius >= 0 && radius <= kMostInterestRadius;
}

bool is_version(const nlohmann::json& message) {
  return !message.contains(wire::kVersion) ||
         is_number_between(message[wire::kVersion], 0, wire::kLargestProtocolVersion);
}

bool is_text_up_to(const nlohmann::json& message, const char* key, std::size_t most_bytes) {
  return !message.contains(key) ||
         (message[key].is_string() && message[key].get_ref<const std::string&>().size() <= most_bytes);
}

bool is_short_text(const nlohmann::json& message, const char* key) {
  return is_text_up_to(message, key, kMaxNameBytes);
}

bool is_flag(const nlohmann::json& message, const char* key) {
  return !message.contains(key) || message[key].is_boolean();
}

bool is_peer_id(const nlohmann::json& entry) { return is_number_between(entry, kHostId, kLargestId); }

// A list short enough to be the others of a game, of ids there can be.
bool is_list_of_ids(const nlohmann::json& list) {
  return list.is_array() && list.size() < static_cast<std::size_t>(kMaxPeers) &&
         std::all_of(list.begin(), list.end(), is_peer_id);
}

// Who else is in a game: ids there can be, each once, and never a full game's worth (whoever is
// told is in it too).
bool is_list_of_peers(const nlohmann::json& message, const char* key) {
  if (!message.contains(key)) return true;
  const nlohmann::json& list = message[key];
  if (!is_list_of_ids(list)) return false;
  std::vector<int> ids = list.get<std::vector<int>>();
  std::sort(ids.begin(), ids.end());
  return std::adjacent_find(ids.begin(), ids.end()) == ids.end();
}

// How long a welcome says its game holds a place that dropped: a number of seconds there can be.
bool is_window(const nlohmann::json& message) {
  if (!message.contains(wire::kWindow)) return true;
  const nlohmann::json& seconds = message[wire::kWindow];
  return seconds.is_number() && seconds >= 0 && seconds <= kMostReconnectWindowSeconds;
}

// What reconnecting adds to a hello or a welcome: a token as long as one is, and a window.
bool resumes_well(const nlohmann::json& message) {
  return is_text_up_to(message, wire::kResume, kResumeTokenDigits) && is_window(message);
}

// An acked input number, when there is one: a whole number from 1.
bool is_acked_input(const nlohmann::json& message) {
  return !message.contains(wire::kAckedInput) || wire::acked_input_in(message).has_value();
}

// A pose's number, when there is one: a whole number from 1.
bool is_pose_number(const nlohmann::json& message) {
  return !message.contains(wire::kPoseNumber) || wire::pose_number_in(message).has_value();
}

bool is_key(const nlohmann::json& message, const char* name) {
  if (!message.contains(name)) return true;
  const nlohmann::json& key = message[name];
  return key.is_binary() && key.get_binary().size() == kDatagramKeyBytes;
}

constexpr int kLargestPort = 65535;

// What an offer of a channel holds: a channel id, a port, and its keys both ways or none.
bool offers_well(const nlohmann::json& message) {
  if (message[wire::kKind] != wire::kDatagramOffer) return true;
  const nlohmann::json& channel = message.value(wire::kChannel, nlohmann::json());
  const bool numbered = channel.is_number_unsigned() && channel <= std::numeric_limits<std::uint32_t>::max();
  const bool keys = is_key(message, wire::kToHostKey) && is_key(message, wire::kToGuestKey) &&
                    message.contains(wire::kToHostKey) == message.contains(wire::kToGuestKey);
  return numbered && is_number_between(message.value(wire::kDatagramPort, nlohmann::json()), 1, kLargestPort) && keys;
}

bool is_pose(const nlohmann::json& data) { return data.is_binary() && data.get_binary().size() <= kMaxPoseBytes; }

// What a message carries: a pose's bytes, or a game's data.
bool carries_what_it_may(const nlohmann::json& message) {
  if (!message.contains(wire::kData)) return true;
  const nlohmann::json& data = message[wire::kData];
  return message[wire::kKind] == wire::kPose ? is_pose(data) : acceptable_data(data);
}

}  // namespace

bool acceptable_data(const nlohmann::json& data) { return acceptable_at(data, 0); }

namespace wire {

bool well_formed(const nlohmann::json& message) {
  return has_kind(message) && is_id(message, kFrom) && is_id(message, kTo) && is_short_text(message, kName) &&
         is_list_of_peers(message, kPeers) && is_short_text(message, kRoom) && is_flag(message, kServer) &&
         is_flag(message, kGuards) && is_text_up_to(message, kReason, kMaxReasonBytes) && is_version(message) &&
         is_room_size(message) && is_interest_radius(message) && resumes_well(message) && is_acked_input(message) &&
         is_pose_number(message) &&
         offers_well(message) && carries_what_it_may(message);
}

bool acceptable_auth(const nlohmann::json& auth) {
  if (auth.is_null()) return true;
  return auth.is_object() && acceptable_data(auth) &&
         auth.dump(kCompact, ' ', false, nlohmann::json::error_handler_t::replace).size() <= kMaxAuthBytes;
}

int protocol_of(const nlohmann::json& message) {
  const nlohmann::json said = message.is_object() ? message.value(kVersion, nlohmann::json()) : nlohmann::json();
  return is_number_between(said, 0, kLargestProtocolVersion) ? said.get<int>() : 0;
}

bool speaks_our_protocol(const nlohmann::json& message) { return protocol_of(message) == kProtocolVersion; }

bool is_game_message(const nlohmann::json& message) {
  const bool named_message = message[kKind] == kGameMessage && message.contains(kName);
  const bool pose = message[kKind] == kPose && message.contains(kData);
  return named_message || pose;
}

bool is_input_talk(const nlohmann::json& message) {
  if (message[kKind] != kGameMessage) return false;
  const std::string name = message.value(kName, std::string());
  return name == kInputMessageName || name == kInputAckMessageName;
}

std::int64_t input_sequence(const nlohmann::json& message) {
  const nlohmann::json data = message.value(kData, nlohmann::json());
  if (!data.is_array() || data.empty() || !data[0].is_number_integer()) return 0;
  return data[0].get<std::int64_t>();
}

bool is_input_command(const nlohmann::json& message) {
  return message[kKind] == kGameMessage && message.value(kName, std::string()) == kInputMessageName;
}

bool may_come_unreliably(const nlohmann::json& message) {
  return message[kKind] == kPose ? message.contains(kData) : is_input_talk(message);
}

}  // namespace wire

}  // namespace redgem::net
