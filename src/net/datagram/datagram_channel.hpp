#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "net/datagram/datagram_frames.hpp"
#include "net/datagram/datagram_offer.hpp"
#include "net/datagram/datagram_packet.hpp"
#include "net/datagram/replay_window.hpp"
#include "net/stun/datagram_link.hpp"

// One link's unreliable channel: what of a game may be lost on the way, and is better lost than
// late (poses, input commands), goes over UDP beside the link's TCP connection while UDP gets
// through both ways, and over the connection when it does not. Each end decides alone which way
// it sends: over UDP while it heard lately that the other end hears it, over TCP otherwise.
//
// The guest (a machine that joined, or one served by a relay or a dedicated server) knows where
// the host's datagrams come from (its offer says, over TLS), and probes it until the host
// answers. The host learns where the guest is from the first datagram that checks, and moves
// there when a newer one comes from somewhere else (a router that mapped the guest's port anew).
// It sends nothing but small answers to an address until a datagram from it shows it heard what
// was sent there: nobody can make it flood a third machine.
// Nothing here waits: update() and flush() it every poll, and take() what arrives for it.
namespace redgem::net {

enum class DatagramRole { Host, Guest };

// How often a guest probes while it heard nothing back, and how long until it gives up: the link
// then stays on TCP for the rest of the game.
inline constexpr float kProbeEverySeconds = 0.25f;
inline constexpr float kDatagramGiveUpSeconds = 5.0f;
// How often an end says "I am here" when it sent nothing else, and how long it sends over UDP
// after it last heard that the other end hears it.
inline constexpr float kKeepAliveSeconds = 1.0f;
inline constexpr float kDatagramSilenceSeconds = 3.0f;
// How many probes a host answers a second to an address not shown to hear it yet, at most.
inline constexpr float kMostProbeAnswersPerSecond = 8.0f;

// Where datagrams go to, or came from.
struct DatagramPeer {
  std::string address;
  std::uint16_t port = 0;

  bool known() const { return port != 0; }
  bool operator==(const DatagramPeer& other) const { return port == other.port && address == other.address; }
  bool operator!=(const DatagramPeer& other) const { return !(*this == other); }
};

// What a channel did, for a game's statistics and a server's status.
struct DatagramCounts {
  long sent = 0;        // datagrams
  long taken = 0;       // datagrams that checked, and were new
  long repeated = 0;    // taken before, or older than the replay window: dropped
  long unchecked = 0;   // did not open (changed, forged, another key): dropped
  long unanswered = 0;  // probes past what a host answers a second
};

class DatagramChannel {
 public:
  // A guest's channel knows `host` (from the offer); a host's learns where the guest is. One of
  // an offer that is not consistent (a key one way only) is never used.
  DatagramChannel(DatagramRole role, const DatagramOffer& offer, DatagramPeer host = {});

  std::uint32_t id() const { return id_; }
  // Whether unreliable messages go over UDP now.
  bool usable() const;
  // Whether a guest gave up on UDP (nothing came back in time): the link stays on TCP.
  bool gave_up() const { return gave_up_; }
  // Queues a framed message (wire::packed) to go with the next flush; false when it cannot go
  // this way (UDP is not usable now, or it is longer than a datagram holds): it goes over TCP.
  bool add(const std::vector<std::uint8_t>& framed);
  // Time passing.
  void update(float seconds);
  // Sends what was queued, and the probes, answers and keepalives that are due.
  void flush(stun::DatagramLink& link);
  // A datagram of this channel that arrived (its header read: datagram_header) from `from`: the
  // messages it holds (MessagePack, see wire::unpacked); none when it was dropped.
  std::vector<std::string> take(const DatagramHeader& header, const std::uint8_t* bytes, std::size_t size,
                                const DatagramPeer& from);
  const DatagramCounts& counts() const { return counts_; }
  // Where this end sends its datagrams; unknown on a host before a datagram from the guest checked.
  const DatagramPeer& peer() const { return peer_; }

 private:
  // Opens a datagram that is fresh (counted as dropped when it is not, or does not check).
  bool admitted(const DatagramHeader& header, const std::uint8_t* bytes, std::size_t size, DatagramBody& body,
                std::size_t& body_size);
  // On a host: where the guest is now, and an answer owed to an address not shown to hear it.
  void note_sender(std::uint64_t sequence, const DatagramPeer& from);
  void move_to(const DatagramPeer& to);
  // The other end says the newest of this end's sequences it heard.
  void note_heard(std::uint64_t heard);
  void owe_answer();
  // Whether a probe or a keepalive is due now.
  bool word_due() const;
  float word_interval() const { return proven_ ? kKeepAliveSeconds : kProbeEverySeconds; }
  // Whether this end may send to its peer at all: it knows where it is, and has not given up.
  bool can_send() const { return peer_.known() && !gave_up_ && !refused_; }
  void send_data(stun::DatagramLink& link);
  void send_answers(stun::DatagramLink& link);
  void send_body(stun::DatagramLink& link, const std::vector<std::uint8_t>& frames);

  DatagramRole role_;
  std::uint32_t id_;
  DatagramCipher sealer_;  // this end's way out
  DatagramCipher opener_;  // ... and in
  ReplayWindow window_;
  DatagramPacker packer_;
  DatagramPeer peer_;
  bool verified_;                    // the peer showed it hears what goes to its address (a guest's host: always)
  std::uint64_t first_to_peer_ = 1;  // the first sequence sent to the peer's address
  std::uint64_t next_sequence_ = 1;
  std::uint64_t heard_of_mine_ = 0;  // the newest of this end's sequences the other said it heard
  bool proven_ = false;              // it ever said so
  float since_proof_ = 0.0f;         // seconds since it last said so (of a newer one)
  float age_ = 0.0f;
  float since_sent_ = 0.0f;
  int answers_owed_ = 0;
  float answers_left_ = kMostProbeAnswersPerSecond;  // answers this second may still take (refused probes cost none)
  bool gave_up_ = false;
  bool refused_;  // its offer was not consistent
  DatagramCounts counts_;
};

}  // namespace redgem::net
