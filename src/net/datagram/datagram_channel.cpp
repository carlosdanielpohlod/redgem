#include "net/datagram/datagram_channel.hpp"

#include <utility>

#include "net/stun/step_time.hpp"

namespace redgem::net {

namespace {

constexpr float kOneAnswer = 1.0f;

Direction outgoing(DatagramRole role) { return role == DatagramRole::Host ? Direction::ToGuest : Direction::ToHost; }
Direction incoming(DatagramRole role) { return role == DatagramRole::Host ? Direction::ToHost : Direction::ToGuest; }

const std::optional<DatagramKey>& key_for(Direction direction, const DatagramOffer& offer) {
  return direction == Direction::ToHost ? offer.to_host : offer.to_guest;
}

}  // namespace

DatagramChannel::DatagramChannel(DatagramRole role, const DatagramOffer& offer, DatagramPeer host)
    : role_(role),
      id_(offer.channel),
      sealer_(key_for(outgoing(role), offer), outgoing(role)),
      opener_(key_for(incoming(role), offer), incoming(role)),
      peer_(std::move(host)),
      verified_(role == DatagramRole::Guest) {}

bool DatagramChannel::usable() const {
  return verified_ && proven_ && since_proof_ < kDatagramSilenceSeconds && can_send();
}

bool DatagramChannel::add(const std::vector<std::uint8_t>& framed) { return usable() && packer_.add(framed); }

void DatagramChannel::update(float seconds) {
  age_ += stun::counted_step(seconds);  // (a frame that hitched does not use up the time to hear back)
  since_proof_ += seconds;
  since_sent_ += seconds;
  answers_.refill(seconds);
  if (role_ == DatagramRole::Guest && !proven_ && age_ >= kDatagramGiveUpSeconds) gave_up_ = true;
}

void DatagramChannel::flush(stun::DatagramLink& link) {
  if (!can_send()) {
    packer_.take();
    answers_owed_ = 0;
    return;
  }
  send_answers(link);
  send_data(link);
  if (word_due()) send_body(link, {});
}

std::vector<std::string> DatagramChannel::take(const DatagramHeader& header, const std::uint8_t* bytes,
                                               std::size_t size, const DatagramPeer& from) {
  DatagramBody body;
  std::size_t body_size = 0;
  if (!admitted(header, bytes, size, body, body_size)) return {};
  note_sender(header.sequence, from);
  window_.mark(header.sequence);
  ++counts_.taken;
  note_heard(read_heard(body.data()));
  return messages_in(body.data() + kHeardBytes, body_size - kHeardBytes);
}

bool DatagramChannel::admitted(const DatagramHeader& header, const std::uint8_t* bytes, std::size_t size,
                               DatagramBody& body, std::size_t& body_size) {
  if (!window_.fresh(header.sequence)) {
    ++counts_.repeated;
    return false;
  }
  const bool checks = opener_.open(header, bytes, size, body, body_size) && body_size >= kHeardBytes;
  if (!checks) ++counts_.unchecked;
  return checks;
}

void DatagramChannel::note_sender(std::uint64_t sequence, const DatagramPeer& from) {
  if (role_ == DatagramRole::Guest) return;  // (the host is where its offer said)
  // (A late datagram from where the guest was before never moves it back.)
  const bool newest = sequence > window_.newest();
  if (!peer_.known() || (newest && from != peer_)) move_to(from);
  if (!verified_ && from == peer_) owe_answer();
}

void DatagramChannel::move_to(const DatagramPeer& to) {
  peer_ = to;
  verified_ = false;
  first_to_peer_ = next_sequence_;
}

void DatagramChannel::note_heard(std::uint64_t heard) {
  if (heard >= next_sequence_) return;  // (more than was ever sent: nothing of it is believed)
  if (heard >= first_to_peer_) verified_ = true;
  if (heard <= heard_of_mine_) return;
  heard_of_mine_ = heard;
  proven_ = true;
  since_proof_ = 0.0f;
}

void DatagramChannel::owe_answer() {
  if (answers_.charge(static_cast<std::size_t>(kOneAnswer))) {
    ++answers_owed_;
    return;
  }
  ++counts_.unanswered;
}

bool DatagramChannel::word_due() const {
  return since_sent_ >= word_interval() && (role_ == DatagramRole::Guest || verified_);
}

void DatagramChannel::send_data(stun::DatagramLink& link) {
  for (const auto& frames : packer_.take())
    if (usable()) send_body(link, frames);
}

void DatagramChannel::send_answers(stun::DatagramLink& link) {
  // (An answer holds "heard" alone: never longer than the datagram it answers, which holds it too.)
  for (; answers_owed_ > 0; --answers_owed_) send_body(link, {});
}

void DatagramChannel::send_body(stun::DatagramLink& link, const std::vector<std::uint8_t>& frames) {
  std::vector<std::uint8_t> body;
  body.reserve(kHeardBytes + frames.size());
  write_heard(window_.newest(), body);
  body.insert(body.end(), frames.begin(), frames.end());
  std::string sealed = sealer_.seal({id_, next_sequence_}, body.data(), body.size());
  if (sealed.empty()) return;
  ++next_sequence_;
  link.send({std::move(sealed), peer_.address, peer_.port});
  since_sent_ = 0.0f;
  ++counts_.sent;
}

}  // namespace redgem::net
