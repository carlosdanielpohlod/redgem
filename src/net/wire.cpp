// The messages machines send each other, as they are made.

#include "net/wire.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace redgem::net::wire {

nlohmann::json hello() { return {{kKind, kHello}, {kVersion, kProtocolVersion}}; }

nlohmann::json game_message(const std::string& name, const nlohmann::json& data, int from, int to) {
  nlohmann::json message = {{kKind, kGameMessage}, {kName, name}, {kFrom, from}, {kData, data}};
  if (to != kEveryone) message[kTo] = to;  // (everyone, when it says nobody: the bytes are saved)
  return message;
}

nlohmann::json pose_message(const std::vector<std::uint8_t>& pose, int from, std::int64_t number) {
  nlohmann::json message = {{kKind, kPose}, {kFrom, from}, {kData, nlohmann::json::binary(pose)}};
  if (number > 0) message[kPoseNumber] = number;
  return message;
}

bool holds_time(const nlohmann::json& message, const char* key) {
  const auto found = message.find(key);
  return found != message.end() && found->is_number() && std::isfinite(found->get<double>());
}

std::optional<double> time_in(const nlohmann::json& message, const char* key) {
  if (!holds_time(message, key)) return std::nullopt;
  return message[key].get<double>();
}

namespace {

// A whole number from 1 that fits 64 bits with its sign, when `value` is one.
std::optional<std::int64_t> counted_from_one(const nlohmann::json& value) {
  if (value.is_number_unsigned()) {
    const auto number = value.get<std::uint64_t>();
    if (number < 1 || number > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
      return std::nullopt;
    return static_cast<std::int64_t>(number);
  }
  if (!value.is_number_integer() || value.get<std::int64_t>() < 1) return std::nullopt;
  return value.get<std::int64_t>();
}

}  // namespace

std::optional<std::int64_t> acked_input_in(const nlohmann::json& message) {
  const auto found = message.find(kAckedInput);
  if (found == message.end()) return std::nullopt;
  return counted_from_one(*found);
}

std::optional<std::int64_t> pose_number_in(const nlohmann::json& message) {
  const auto found = message.find(kPoseNumber);
  if (found == message.end()) return std::nullopt;
  return counted_from_one(*found);
}

namespace {

nlohmann::json key_bytes(const DatagramKey& key) { return nlohmann::json::binary({key.begin(), key.end()}); }

std::optional<DatagramKey> key_in(const nlohmann::json& message, const char* name) {
  if (!message.contains(name)) return std::nullopt;
  const auto& bytes = message[name].get_binary();
  DatagramKey key{};
  std::copy(bytes.begin(), bytes.end(), key.begin());  // (well_formed saw to its length)
  return key;
}

}  // namespace

nlohmann::json datagram_offer(const OfferedDatagrams& offered) {
  nlohmann::json message = {{kKind, kDatagramOffer}, {kChannel, offered.offer.channel}, {kDatagramPort, offered.port}};
  if (offered.offer.to_host) message[kToHostKey] = key_bytes(*offered.offer.to_host);
  if (offered.offer.to_guest) message[kToGuestKey] = key_bytes(*offered.offer.to_guest);
  return message;
}

OfferedDatagrams offer_in(const nlohmann::json& message) {
  OfferedDatagrams offered;
  offered.offer.channel = message.value(kChannel, std::uint32_t{0});
  offered.port = message.value(kDatagramPort, std::uint16_t{0});
  offered.offer.to_host = key_in(message, kToHostKey);
  offered.offer.to_guest = key_in(message, kToGuestKey);
  return offered;
}

nlohmann::json stamped(nlohmann::json message, double host_time) {
  message[kHostTime] = host_time;
  return message;
}

nlohmann::json passed_on(const nlohmann::json& message, int from) {
  nlohmann::json passed = {{kKind, message[kKind]}, {kFrom, from}, {kData, message.value(kData, nlohmann::json())}};
  if (message.contains(kName)) passed[kName] = message[kName];
  if (holds_time(message, kViewTime)) passed[kViewTime] = message[kViewTime];
  if (const auto acked = acked_input_in(message)) passed[kAckedInput] = *acked;
  if (const auto number = pose_number_in(message)) passed[kPoseNumber] = *number;
  const int to = message.value(kTo, kEveryone);
  if (to != kEveryone) passed[kTo] = to;
  return passed;
}

nlohmann::json refusal(const std::string& reason) {
  return {{kKind, kRefused}, {kReason, reason.substr(0, kMaxReasonBytes)}, {kVersion, kProtocolVersion}};
}

nlohmann::json refusal_of_protocol(int theirs) { return {{kKind, kRefused}, {kVersion, theirs}}; }

nlohmann::json considering() { return {{kKind, kConsidering}, {kVersion, kProtocolVersion}}; }

nlohmann::json resume_hello(const std::string& token) {
  nlohmann::json said = hello();
  said[kResume] = token;
  return said;
}

nlohmann::json word(const char* kind) { return {{kKind, kind}}; }

nlohmann::json word_about(const char* kind, int peer) { return {{kKind, kind}, {kFrom, peer}}; }

std::string protocol_mismatch(int theirs) {
  return "this game runs protocol " + std::to_string(kProtocolVersion) + ", the other side " + std::to_string(theirs);
}

bool own_id_believable(int given, bool through_relay, bool opening_room) {
  const bool opens_on_relay = through_relay && opening_room;
  const int lowest = opens_on_relay ? kHostId : kFirstGuestId;
  return given >= lowest && (!opening_room || given == kHostId);
}

int usable_room_size(int asked) { return std::clamp(asked, kMinRoomSize, kMaxPeers); }

int free_peer_id(const std::vector<int>& taken, int room_size) {
  const int largest = usable_room_size(room_size);
  for (int id = kFirstGuestId; id <= largest; ++id) {
    if (std::find(taken.begin(), taken.end(), id) == taken.end()) return id;
  }
  return kNoPeerId;
}

}  // namespace redgem::net::wire
