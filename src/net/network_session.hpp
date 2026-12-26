#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/math.hpp"
#include "net/byte_allowance.hpp"
#include "net/connection.hpp"
#include "net/handshake_allowance.hpp"
#include "net/input_window.hpp"
#include "net/interest.hpp"
#include "net/datagram/datagram_channel.hpp"
#include "net/datagram/impaired_link.hpp"
#include "net/datagram/shared_datagram_port.hpp"
#include "net/movement_validator.hpp"
#include "net/placed_objects.hpp"
#include "net/pose_baselines.hpp"
#include "net/socket/socket.hpp"
#include "net/wire.hpp"

namespace redgem::net {

// What a machine in a game hosted here (by a player or a dedicated server) may send: a game's talk
// many times over, far less than a flood (every message it sends is work for the host's scripts);
// and at once, one of the longest messages and more.
inline constexpr float kServedBytesPerSecond = 256.0f * 1024.0f;
inline constexpr float kServedBurstBytes = 2.0f * kMaxFrameBytes;
// ... and how many messages, however short: poses of dozens of objects at every frame, and room
// for a burst of them, where a flood of tiny messages sends tens of thousands a second.
inline constexpr float kServedMessagesPerSecond = 8192.0f;
inline constexpr float kServedBurstMessages = 16384.0f;
// The longest the host standing still (loading a level) is forgiven: what the others sent at their
// own pace meanwhile, arriving at once, is not a flood.
inline constexpr float kMostForgivenStallSeconds = 10.0f;
// A machine in a dedicated server's room that says nothing to the game for this long (only "I am
// here") is let go: a place in a room is for playing.
inline constexpr float kServedIdleSeconds = 300.0f;
// Machines that connected to a game hosted here and have not said hello yet: how many from one
// address unless the game says otherwise (Network.host's waiting_per_address), and how many in
// all. They hold no place in the game, so whoever connects and keeps quiet keeps nobody out but
// the next few from its own address; players behind one shared address joining together may
// need more.
inline constexpr int kDefaultWaitingPerAddress = 4;
inline constexpr int kMaxWaitingLinks = 32;
// What a pose that arrived (send_pose) is to the game's scripts: a Message event of this name
// (Network::SYNC), whose data is [key, position, rotation in degrees], from the object's machine,
// and [fade, layer weight, own clip, mixed clip] after them when it carries the object's
// animation (a clip: [name, time, speed, loops, plays], or nil; see animation_codec.hpp).
inline constexpr const char* kPoseMessageName = "$sync";
// What the host tells a machine whose object it did not believe moved where it said (movement
// validation): a Message event of this name (Network::CORRECT), whose data is [key, position],
// from the host. The object's machine puts it there.
inline constexpr const char* kCorrectionMessageName = "$correct";
// How many of a machine's newest input commands not acked yet go again with each datagram it sends:
// a command lost on the way arrives with the next one, as the host skips those it has.
inline constexpr std::size_t kRepeatedInputs = 3;
// With no new command, those not acked go again this often (a lost last command still arrives),
// for as long as the host keeps a machine's commands waiting at most.
inline constexpr float kInputRepeatSeconds = 0.1f;
inline constexpr float kUnackedInputSeconds = 0.5f;
// How many of the poses of an object over datagrams after its animation changed carry it again:
// a pose may be lost there, the animation it told with it should not.
inline constexpr int kRepeatedAnimationPoses = 3;

// The input commands the host dropped (Network.input_stats): repeats and ones older than one it
// kept, ones past what waits for a machine, ones dropped to catch up when too many waited, and
// ones too long. Counted on the host, for its scripts and a dedicated server's status.
struct InputDrops {  // 64-bit, as a script's Integer is (long is 32-bit on Windows)
  std::int64_t old = 0;
  std::int64_t overflow = 0;
  std::int64_t caught_up = 0;
  std::int64_t oversized = 0;
};
// The objects of one machine the host remembers the others place where it believes them (see
// relay_pose); past that, a new one is placed where its machine says again from its next whole pose on.
inline constexpr std::size_t kMaxDivergedObjects = kMaxCheckedObjects;

struct NetworkEvent {
  enum class Kind {
    Connected,     // this machine is in the game (hosting, or its join was accepted)
    Failed,        // a join did not work out
    Disconnected,  // the game is gone (`name` says why, when the host said it let this machine go)
    PeerJoined,    // someone else arrived
    PeerLeft,      // someone else is gone
    Message,       // `peer` sent `name` with `data`
    Approval,      // a newcomer asks to come in as `peer`, with `data`: the game decides (see decide)
    // Reconnecting (allow_reconnect): on the machine whose connection dropped, about itself; on
    // the game's host, about the machine that dropped.
    Reconnecting,  // `peer`'s connection dropped: its place is held while it calls again
    Reconnected,   // `peer` is back in its place, with its id
    Lost,          // this machine could not get back in time (`name` says why): the game is gone for it
    // Host migration, in a room on a relay: the host is gone for good and `peer`, the guest that
    // had been there longest, is the host now, with the host's id (this machine, when peer was
    // its own id). The game goes on from the state every machine already holds.
    HostChanged
  };
  Kind kind = Kind::Message;
  int peer = 0;
  std::string name;  // a message's; a Failed join's or a Disconnected game's reason, when given
  nlohmann::json data;
  int ticket = 0;  // an Approval's: what the decision names
  // A message's time on the host's clock (NetworkSession::clock), when it has one: for a pose, when
  // the host passed it on (or heard it); for a guest's message heard on the host, the time the guest
  // showed the others at as it sent it (NetworkSession::set_view_time).
  std::optional<double> time;

  // Something that happened, to or about `peer`.
  static NetworkEvent of(Kind kind, int peer = 0);
  // What `from` said, at `time` (see above).
  static NetworkEvent message(int from, const std::string& name, const nlohmann::json& data,
                              std::optional<double> time = std::nullopt);
  // A newcomer who would be `peer` asks to come in, with what it carries for the game to decide on.
  static NetworkEvent approval(int peer, int ticket, const nlohmann::json& auth);
};

// One multiplayer game over TCP (Network in Ruby). One machine hosts and the others join it;
// every message goes through the host, which passes it on. Messages arrive whole and in the order
// they were sent. Nothing here waits: call poll() every frame.
// Poses and input commands, which are better lost than late, also go over each link's datagrams
// (UDP, see net/datagram/datagram_channel.hpp) while they get through both ways, and over TCP when
// they do not: a pose lost there is made good by the next one, an input command by the repeats.
// (On a dedicated server they go through the server's one UDP port, see SharedDatagramPort.)
// When the machines cannot reach each other directly they meet in a room on a relay (see
// RelayServer): whoever opens the room is the game's host in every way but one, the relay does
// the passing on. On a dedicated server (redgem-server) each room is a game the server hosts,
// with no player of its own: the server hands the room the machines that asked for it.
class NetworkSession {
 public:
  NetworkSession() = default;
  ~NetworkSession() = default;
  // (Its datagrams go out through links that hold on to its UDP port: it stays where it is made.)
  NetworkSession(const NetworkSession&) = delete;
  NetworkSession& operator=(const NetworkSession&) = delete;
  NetworkSession(NetworkSession&&) = delete;
  NetworkSession& operator=(NetworkSession&&) = delete;

  // Reconnecting: in the game still, with its id and the others, while its connection that
  // dropped is made again (nothing can be sent meanwhile).
  enum class State { Offline, Connecting, Online, Reconnecting };

  // Starts a game others can join on `port` (0 picks a free one, see port()), with at most
  // `waiting_per_address` machines from one address waiting to be let in at once.
  // Connections are encrypted (TLS) when the session is given an `identity` to prove itself with
  // (Network.host makes a new one each time, see fingerprint()), and the others must call with TLS;
  // without one they are plaintext, which only the engine's own tests of the protocol use.
  bool host(std::uint16_t port, std::string& error, int waiting_per_address = kDefaultWaitingPerAddress,
            std::shared_ptr<const TlsIdentity> identity = nullptr);
  // Starts joining the game hosted at `address`. A Connected or Failed event tells how it went
  // (a Failed one says why, when the other side is not the one `trust` expects).
  // `auth` (a hash, or null) goes with the hello, for the game joined to decide on.
  bool join(const std::string& address, std::uint16_t port, std::string& error, const nlohmann::json& auth = nullptr,
            const TlsTrust& trust = TlsTrust::plaintext());
  // Opens a room on the relay at `address`; the Connected event comes with its code in room().
  bool host_room(const std::string& address, std::uint16_t port, std::string& error,
                 const TlsTrust& trust = TlsTrust::plaintext());
  // Joins the room with that code on the relay at `address`.
  bool join_room(const std::string& address, std::uint16_t port, const std::string& code, std::string& error,
                 const nlohmann::json& auth = nullptr, const TlsTrust& trust = TlsTrust::plaintext());
  // The fingerprint of the identity a game hosted here proves itself with (hexadecimal digits, see
  // net/secure/fingerprint.hpp): what joiners pin, whole or as its host code. Empty when not hosting
  // directly, or hosting in plaintext.
  std::string fingerprint() const;
  // Starts a game as a room of a dedicated server, under the room's code: this machine is the
  // host, with no player of its own.
  void serve_room(const std::string& code);
  // On a dedicated server's room: its links' datagrams go through the server's UDP port, `port`,
  // encrypted as the server's connections are.
  void serve_datagrams(const std::shared_ptr<SharedDatagramPort>& port);
  // Lets a machine that asked the dedicated server for this room in: it is told its id, and the
  // others of its arrival (with the next poll's events). With no place left it is let go. When
  // the game decides who comes in, it is asked first, with `auth` from the machine's hello.
  // A machine that asks for the place held for it gives its `token` instead (see
  // allow_reconnect): it gets it back, or is turned away.
  void admit_arrival(Connection connection, const nlohmann::json& auth = nullptr, const std::string& token = {});
  // Connection approval, on the machine hosting (directly, a room it opened on a relay, or a
  // dedicated server's room): with it, a newcomer is not let in until the game decides (an
  // Approval event, then decide()), and is turned away when the game has not decided within
  // kApprovalSeconds. Without it everyone is let in. It lasts while hosting other games, until
  // turned off.
  void require_approval(bool required);
  // The game's decision on the newcomer of an Approval event, named by its ticket: let in, or
  // turned away with `reason` (cut to kMaxReasonBytes). False when there is nobody to decide on any
  // more: the newcomer left, was decided on already, or the time to decide ran out.
  bool decide(int ticket, bool accepted, const std::string& reason = {});
  // Lets `peer` go from the game hosted here (one that took too long to load a level): its
  // connection closes, and everyone hears that it left. In a room this machine opened on a relay,
  // the relay is asked to. False when this machine does not host, or for nobody in the game.
  bool dismiss(int peer);
  // Reconnecting, on the machine hosting (directly, a dedicated server's room, or a room on a
  // relay, where the relay holds the places): a machine whose connection drops keeps its place
  // and id for `seconds` (at most kMostReconnectWindowSeconds; 0, the default, turns it off), and
  // gets them back by calling again with the token its welcome gave it. The others hear it left
  // only once that time is over; in a room on a relay the host's own place is held too, and a new
  // host is elected only once it is over. It lasts while hosting other games, until changed.
  void allow_reconnect(float seconds);
  float reconnect_window() const { return reconnect_window_; }
  // Movement validation (see MovementValidator), on the machine hosting directly or a dedicated
  // server's room: the poses of the machines that joined are checked against `rules` before
  // anyone hears them. One that is not believed reaches everyone (the host's scripts too) where
  // the host believes the object is, its machine is told so (kCorrectionMessageName), and the
  // violation counts against it, up to the rules' kick_after. Rules that check nothing turn it
  // off (as it starts). It lasts while hosting other games, until turned off. (In a room on a
  // relay the relay passes the poses on: nothing is checked there.)
  void validate_movement(const MovementRules& rules);
  // Interest management (see net/interest.hpp), on the machine hosting directly or a dedicated
  // server's room: with a `radius` in meters, a pose goes only to the machines with an object
  // of their own within it of the object posed (a machine with none the host knows of hears of
  // everything). 0, the default, sends every pose to every machine. The host hears every pose
  // itself, and game messages are never filtered. It lasts while hosting other games, until
  // changed. (In a room this machine opened on a relay, the relay is told the radius and does
  // the filtering there; a relay that does not know of it passes every pose to everyone.)
  void set_interest_radius(float radius);
  float interest_radius() const { return interest_.radius(); }
  const MovementRules& movement_rules() const { return movement_.rules(); }
  // How many violations of the movement rules machine `peer` was caught at in this game.
  int movement_violations(int peer) const { return movement_.violations(peer); }
  // The object that goes by `key` is new on this machine, or gone (its NetworkSync started or
  // stopped): when its moves are checked, it starts where its machine next says.
  void forget_movement_of_object(const std::string& key) { movement_.forget_object(key); }
  // The host's game put machine `owner`'s object `key` at `position` (Network.teleport): its moves
  // are checked from there, and what its machine said before it heard is not used.
  void place_object(int owner, const std::string& key, Vec3 position);
  // The code of the room this game is in, on a relay or a dedicated server; empty for a game
  // hosted directly.
  const std::string& room() const { return room_; }
  // How many machines a game hosted here takes, the host included (a dedicated server counts as
  // one): kMinRoomSize to kMaxPeers, kDefaultRoomSize until set. A newcomer past it is turned away.
  // In a room opened on a relay the relay holds it to that, as said when the room opens. It lasts
  // while hosting other games, until changed; a game already open keeps who is in it.
  void set_room_size(int machines) { room_size_ = wire::usable_room_size(machines); }
  int room_size() const { return room_size_; }
  // Sends what this machine said since the last poll (and passed on, hosting). Messages are
  // gathered and go out together, one write a machine: call it once the frame's scripts said what
  // they had to say. (A poll sends what waits as well.)
  void flush();
  // Leaves the game (ending it for everyone when hosting).
  void leave();

  // Moves messages in and out. `seconds` since the last call, for giving up on a join.
  std::vector<NetworkEvent> poll(float seconds);
  // Seconds this machine's network has run: the seconds its polls were told, added up. The host's
  // is the game's clock for what happened when (lag compensation): it stamps the poses it passes on.
  double clock() const { return clock_; }
  // What the links' datagrams did in this game, all together, and how many links send over them now.
  DatagramCounts datagram_counts() const;
  int links_on_datagrams() const;
  // A guest's input commands sent over datagrams that the host has not acked yet.
  std::size_t inputs_not_acked() const { return unacked_inputs_.size(); }
  // Whether `peer` (on the host; the host, on a guest) is reached over datagrams now.
  bool on_datagrams(int peer) const;
  // Datagrams are used when they get through (the default), or never (everything over TCP).
  void use_datagrams(bool used) { uses_datagrams_ = used; }
  // What the network does to the datagrams this machine sends from now on: some lost, some sent
  // twice or late, or none getting through (UDP blocked). For the engine's tests, and game_net.
  void impair_datagrams(const DatagramImpairment& impairment);
  // What the network does to the datagrams that arrive here from now on: some lost, every one
  // held the delay (varying by the jitter), or none getting through. A guest's own link, on
  // what the host or the server sends that guest: each guest's link its own, where what the
  // host sends would otherwise meet the same network on its way to every guest.
  void impair_incoming_datagrams(const DatagramImpairment& impairment);
  // Sends this machine's datagrams from another UDP port, as a router that maps it anew would.
  void move_datagram_port();
  // What the host dropped of the others' input commands in this game (oversized ones here, and
  // what its scripts say: note_dropped_inputs).
  const InputDrops& input_drops() const { return input_drops_; }
  void note_dropped_inputs(const InputDrops& dropped);
  // The host time this machine shows the others' objects at (Network.view_time), sent with each
  // message of its game it sends from now on (nothing: none). Only a guest's is sent.
  void set_view_time(std::optional<double> view_time) { view_time_ = view_time; }
  // What a wait for this machine's network watches (see Socket::wait): the socket a game hosted
  // here listens on first, then every connection, in the order they were made. For a loop with
  // nothing to do until something arrives (machines on one computer, in a test), between polls.
  std::vector<Watched> watched() const;
  // This machine stood still for `seconds` past what its polls were told (a level loading): what
  // the machines that joined it sent meanwhile is not held against them (up to
  // kMostForgivenStallSeconds).
  void forgive_stall(float seconds);
  // Sends a message to everyone else (kEveryone) or to one peer. False when offline or when there
  // is no such peer.
  bool send(const std::string& name, const nlohmann::json& data, int to = kEveryone);
  // Sends everyone else where an object of this machine is (NetworkSync), in as few bytes as it
  // takes (see pose_codec.hpp), with what its animation does when `animated` (only when that is
  // news: see PoseSender). False when offline, for a key longer than kMaxPoseKeyBytes, or for a
  // pose that is not numbers (infinity, NaN). `acked`: the number of the owner's last input command
  // applied, on a pose of an object the host moves for a player (kAckedInput).
  bool send_pose(const std::string& key, Vec3 position, Quat rotation,
                 const std::optional<Animated>& animated = std::nullopt,
                 std::optional<std::int64_t> acked = std::nullopt);

  // Whether the next pose of `key` would carry an animation of that revision (see PoseSender).
  bool tells_animation(const std::string& key, std::uint32_t revision) const {
    return poses_.sent.tells_animation(key, revision);
  }

  State state() const { return state_; }
  bool hosting() const { return state_ == State::Online && id_ == kHostId; }
  // This machine's id in the game (kept while reconnecting); 0 while not in one.
  int id() const { return in_game() ? id_ : 0; }
  // Everyone else's ids.
  const std::vector<int>& peers() const { return peers_; }
  // Whether this machine is a dedicated server's room: the game's host, with no player.
  bool serving() const { return server_hosted_ && hosting(); }
  // The others who play: everyone else, without a dedicated server.
  std::vector<int> players() const;
  // How many newcomers the game is deciding on (connection approval).
  std::size_t deciding() const;
  // Where the machines connected to this one connected from, one entry each (on the host).
  std::vector<std::string> addresses() const;
  // The port being hosted on, or of the game joined.
  std::uint16_t port() const { return port_; }

 private:
  // A newcomer waiting at the relay for this machine's game to decide on it.
  struct RoomAsking {
    int peer = 0;
    int ticket = 0;
    float asking_for = 0.0f;
  };

  // A connection: the host's to each machine that joined, a joiner's to the host.
  struct Link {
    Connection connection;
    int peer = 0;  // 0 on the host until the newcomer said hello and was let in
    ByteAllowance allowance{kServedBytesPerSecond, kServedBurstBytes};       // on the game's host
    ByteAllowance messages{kServedMessagesPerSecond, kServedBurstMessages};  // ... counted in messages
    float idle_for = 0.0f;      // seconds since it last said something to the game, on a dedicated server
    int asking_as = kNoPeerId;  // the id a newcomer would have, while the game decides on it
    int ticket = 0;             // ... and what the decision names
    float asking_for = 0.0f;
    std::string token{};                         // what gets its place back should it drop (empty: none is held for it)
    float window = 0.0f;                         // ... and for how long, as its welcome said
    std::string let_go_for{};                    // why the host let it go, when it did (see kick)
    std::optional<DatagramChannel> datagrams{};  // its unreliable channel, once offered
    bool on_datagrams = false;                   // ... and whether it was usable at the last poll
    bool told_given_up = false;                  // ... and whether the log said a guest gave up on it

    bool let_in() const { return peer != kNoPeerId; }
    bool asking() const { return asking_as != kNoPeerId; }
    // A newcomer that has not said hello yet.
    bool before_hello() const { return !let_in() && !asking(); }
    // Whether it is the newcomer a decision with this ticket is about, and still there to hear it.
    bool asks_with(int number) const { return asking() && ticket == number && !connection.closed(); }
    // In the game, and not the machine that is `other` there.
    bool is_another_than(int other) const { return let_in() && peer != other; }
    // A newcomer that may still say hello.
    bool waiting() const { return !let_in() && !connection.closed(); }
  };
  // A connection to another machine, whose messages are gathered (see flush).
  void add_link(Connection connection, int peer);

  // A place the host holds for a machine whose connection dropped (allow_reconnect).
  struct Held {
    int peer = 0;
    std::string token{};
    float held_for = 0.0f;
    std::vector<int> departed{};  // who left meanwhile (an id may be someone else's by its return)
    float window = 0.0f;          // how long it is held, as the machine was told
    std::string dropped_for{};    // why the host let its connection go, if it did (Connection::closed_for)
  };

  // How a guest calls its host again, with what, and for how long (allow_reconnect).
  struct Rejoin {
    std::string address;
    TlsTrust trust = TlsTrust::plaintext();
    std::string token;        // from the last welcome: empty when the host holds no place
    float window = 0.0f;      // seconds the host holds it
    float trying_for = 0.0f;  // seconds since the connection dropped
    float redial_in = 0.0f;   // seconds until the next call
  };

  // Whether the game is a room on a relay (a dedicated server's room is joined the same way).
  bool on_relay() const { return through_relay_ && !server_hosted_; }
  // In the game, connected or reconnecting.
  bool in_game() const { return state_ == State::Online || state_ == State::Reconnecting; }
  bool connect_out(const std::string& address, std::uint16_t port, const nlohmann::json& hello, const TlsTrust& trust,
                   std::string& error);
  // Whether this machine passes the others' messages on itself (a host reached directly).
  bool relaying() const { return id_ == kHostId && !through_relay_; }
  // Whether `peer` is one of the others in the game.
  bool knows(int peer) const;
  // Whether a message for `to` is one this machine, as the host, hears itself.
  static bool reaches_host(int to) { return to == kEveryone || to == kHostId; }
  bool offline() const { return state_ == State::Offline; }
  // Whether the link at that place gets its turn: there is one, and the game did not end before it.
  bool still_serving(std::size_t link) const;
  // Datagrams (network_session_datagrams.cpp).
  // Opens the host's UDP port: `port` when it can, any free one when it cannot.
  void open_datagrams(std::uint16_t port);
  // Offers a link let in (or back) its unreliable channel, when this machine hosts it directly.
  void offer_datagrams(Link& link);
  bool datagrams_open() const { return served_udp_ != nullptr || udp_.valid(); }
  std::uint16_t datagram_port() const { return served_udp_ ? served_udp_->port() : udp_.local_port(); }
  // Where this machine's datagrams go out (and, on a dedicated server's room, come in) through.
  stun::DatagramLink& datagrams_out() { return served_out_ ? *served_out_ : impaired_; }
  // Whether a channel offered now is encrypted: this machine hosts with an identity, or the room's
  // server does.
  bool encrypts_datagrams() const { return identity_ != nullptr || served_udp_ != nullptr; }
  // Whether the datagrams of `channel` come to this machine (on a dedicated server: to this room).
  bool claims(std::uint32_t channel);
  // The datagrams of a link's channel come here no more.
  void forget_channel(const Link& link);
  // A guest takes its host's offer.
  void accept_offer(const nlohmann::json& message);
  // Whether an offer can be taken: datagrams are used, and it is encrypted when the link is.
  bool takes_offer(const wire::OfferedDatagrams& offered) const;
  void receive_datagrams(std::vector<NetworkEvent>& events);
  void receive_served_datagrams(std::vector<NetworkEvent>& events);
  void take_datagram(const std::string& from, std::uint16_t port, std::vector<NetworkEvent>& events);
  Link* link_of_channel(std::uint32_t channel);
  // A message that came over `link`'s datagrams: handled as one over TCP, when it is one that may
  // come that way (a pose, an input command or its ack) and the link may send it.
  void hear_datagram(Link& link, const std::string& bytes, std::vector<NetworkEvent>& events);
  // Time passing for the links' channels; a link that falls back to TCP gets whole poses from now on.
  void tend_datagrams(float seconds);
  void tend_channel(Link& link, float seconds);
  void flush_datagrams();
  // Sends a message to one link: over its datagrams when it may go that way and they take it.
  void send_on(Link& link, const nlohmann::json& message);
  void send_packed_on(Link& link, const std::vector<std::uint8_t>& bytes, bool unreliable);
  // Whether a message this machine sends now may go over datagrams: a pose that came over them, or
  // an input command or its ack.
  bool goes_unreliably(const nlohmann::json& message) const;
  // A pose of this machine: `message` (what changed) for links on TCP, `whole` for those on datagrams.
  bool deliver_pose(const nlohmann::json& message, const nlohmann::json& whole, const std::string& key, Vec3 position);
  bool deliver_pose_as_host(const nlohmann::json& message, const nlohmann::json& whole, const std::string& key,
                            Vec3 position);
  // This machine's pose of `key` at `position` to one link, hosting: nothing out of reach of
  // it, whole to a machine it just came in reach of or one on datagrams, what changed else.
  void deliver_pose_to(Link& link, const std::string& key, Vec3 position, const std::vector<std::uint8_t>& changed,
                       const std::vector<std::uint8_t>& whole);
  // The whole pose of an object that goes over datagrams, with its animation when that is news or
  // was not long ago (kRepeatedAnimationPoses).
  PoseUpdate datagram_pose(const std::string& key, Vec3 position, Quat rotation, const PoseUpdate& update);
  std::optional<AnimationPart> repeated_animation(const std::string& key, const std::optional<AnimationPart>& told);
  // A pose that came late: one of that object newer than it was taken already.
  bool stale_pose(int from, const nlohmann::json& message) const;
  // Input commands a guest sends over datagrams, repeated until acked.
  bool queue_input(const nlohmann::json& message);
  void repeat_inputs(Link& host);
  void note_input_acked(std::int64_t sequence);
  // Ages the commands not acked: the old ones go no more, the others are due again in a while.
  void age_inputs(float seconds);
  // Datagrams to the host fell through: the commands not acked go over TCP.
  void fall_back_inputs(Link& host);
  // On the host: an input command of `from`'s that arrived already, over datagrams or TCP (a
  // repeat), which nobody hears of (see InputWindow).
  bool repeated_input(int from, const nlohmann::json& message);
  // On the host of a room on a relay: a game message passed on by the relay that nobody hears of
  // (a repeated or oversized input command), as one reaching a host directly is not heard of.
  bool refused_from_relay(const nlohmann::json& message);

  // Whether a link is one to keep in touch with: this machine is in the game, and so is the other.
  bool in_touch_with(const Link& link) const;
  // Online as the game's host, with the game told so at the next poll.
  void start_hosting();
  // One link's turn in a poll: what arrived is read and handled, what waits is sent.
  void serve(Link& link, float seconds, std::vector<NetworkEvent>& events);
  // What the game's host holds the machines that joined it to: one that sends more bytes or
  // messages than it may is let go, and on a dedicated server, one that says nothing to the game
  // for too long. (A guest trusts its host; a room on a relay is held to it by the relay.)
  void police(Link& link, std::size_t bytes, float seconds);
  // Counts one message that arrived on the link against what it may send: false, with the link
  // let go, for the one past it.
  bool police_message(Link& link);
  // The newcomers' turn in a poll: those connecting are taken in, those the game is deciding on wait.
  void tend_newcomers(float seconds);
  void receive_newcomers(float seconds);
  void accept_newcomers();
  // Whether one more machine from `address` may wait to say hello.
  bool room_to_wait(const std::string& address) const;
  // A newcomer that said hello, with `auth`: let in, or put to the game when it decides who comes in.
  void consider(Link& link, const nlohmann::json& auth, std::vector<NetworkEvent>& events);
  void admit(Link& link, std::vector<NetworkEvent>& events);
  // Lets a newcomer in as `peer` (0: there is no place left, and it is let go).
  void let_in(Link& link, int peer, std::vector<NetworkEvent>& events);
  // Connection approval (network_session_approval.cpp).
  void ask(Link& link, const nlohmann::json& auth, std::vector<NetworkEvent>& events);
  static void refuse(Link& link, const std::string& reason);
  void wait_for_decisions(float seconds);
  Link* asking_link(int ticket);
  // ... in a room this machine opened on a relay, which passes the newcomers' joins on and the
  // decisions back (network_session_room_approval.cpp).
  bool guards_a_room() const { return opening_room_ && state_ == State::Online; }
  void tell_relay_who_decides();
  // The relay is told how long a dropped machine's place is held in this room (allow_reconnect).
  void tell_relay_hold_window();
  // The relay of the room this machine opened is told its interest radius (set_interest_radius).
  void tell_relay_the_radius();
  void hear_asking(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // Whether the relay's word that `peer` asks to come in can be believed: someone who can arrive,
  // and is not asking already.
  bool new_asker(int peer) const;
  bool decide_in_room(int ticket, bool accepted, const std::string& reason);
  // Whether `peer` is another machine in the game hosted here, one it can let go.
  bool can_dismiss(int peer) const { return hosting() && peer != kHostId && knows(peer); }
  void send_verdict(int peer, bool accepted, const std::string& reason = {});
  void wait_for_room_decisions(float seconds);
  // Someone left the room, or gave up waiting to be let in.
  void peer_gone(int peer, std::vector<NetworkEvent>& events);
  // The ids of the others in the game and of the newcomers the game is deciding on.
  std::vector<int> ids_taken() const;
  // What a machine let in (or back) through `link` is told: its id and who else is here (and, on
  // a dedicated server, the room's code and that its host plays nobody; and the token that gets
  // its place back).
  nlohmann::json welcome_for(const Link& link) const;
  // The host and everyone in the game but `peer`.
  std::vector<int> others_than(int peer) const;
  void drop_silent_newcomers(float seconds);
  void await_connection(float seconds, std::vector<NetworkEvent>& events);
  void handle(Link& link, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  void handle_as_host(Link& link, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  void hear_newcomer(Link& link, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // What a machine in the game said, as the host passes it on (`passed`): to whom it is for, the
  // host included, and a pose checked first when movement is validated.
  void take_from_game(Link& link, const nlohmann::json& passed, std::vector<NetworkEvent>& events);
  // A pose a machine sent, passed on as the host believes it (movement validation) or to the
  // machines in reach of it (interest management); false when it is neither, and goes on as
  // any message does.
  bool relay_pose_from(Link& link, const nlohmann::json& passed, std::vector<NetworkEvent>& events);
  // Sends a peer's message on to whom it is for; true when that includes this machine.
  bool pass_on(int from, int to, const nlohmann::json& message);
  void handle_as_guest(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // What a machine still connecting hears: that the game is deciding on it, that it was turned
  // away, or the welcome.
  void hear_while_joining(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // What a machine still connecting waits for: the host's welcome, with its id and who else is here.
  void accept_welcome(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // Online, as the welcome that was believed says: in a room or not, of a dedicated server or not.
  void enter_game(const nlohmann::json& welcome, std::vector<NetworkEvent>& events);
  // What a machine in the game hears from its host: who came, who went, what the others said.
  void hear_of_the_game(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // ... that someone arrived, went, or is asking after this machine.
  void hear_of_presence(const std::string& kind, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // ... that someone dropped and its place is held (kDropped), reconnected (kBack), that a new
  // host was elected (kHostMoved), that this machine was given a token (kResumeGrant), or that
  // the game is over (kBye).
  void hear_of_reconnects(const std::string& kind, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // The relay elected the machine that was `was` as the host (kHostMoved, or a welcome back into
  // a room left with only held places): ids, the others and what this machine knew of their
  // objects are set right, and the game hears HostChanged.
  void hear_host_moved(int was, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // Someone dropped and its place is held, or is back in it.
  void hear_drop_or_return(const std::string& kind, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // This machine is the room's host now, with what its game asked of the relay.
  void become_host(const nlohmann::json& message);
  // What was known of the old host's objects, and the new host's under its old id, starts over.
  void forget_old_host(int was);
  // Whether a welcome can be believed: an id this machine can have, which the list of the others lacks.
  bool believable_welcome(int given, const std::vector<int>& others) const;
  // Whether a host's word that `peer` arrived can be believed: nobody arrives twice, as this
  // machine, or as nobody.
  bool can_arrive(int peer) const { return !knows(peer) && peer != id_ && peer >= kHostId; }
  // What another machine in the game sent, passed on by the host or not: a message, or a pose
  // (network_session_poses.cpp).
  void hear_from_game(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  void hear_pose(int from, const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // ... on the host, with movement validation: whether a message a machine sent is a pose to check.
  // (Also once turned off, while the others place an object where the host believed it.)
  bool checks_movement(const nlohmann::json& message) const {
    return message[wire::kKind] == wire::kPose && (movement_.enabled() || !diverged_.empty() || !placed_.empty());
  }
  // ... whether a message a machine sent is an input command longer than the host takes.
  static bool oversized_input(const nlohmann::json& message);
  // A pose from the machine at `link`, checked, passed on to everyone as the host believes it.
  void relay_checked_pose(Link& link, const nlohmann::json& passed, std::vector<NetworkEvent>& events);
  // A pose from the machine at `link`, passed on to the machines in reach of it (interest
  // management, unchecked): the host hears it, and where the object is is remembered.
  void relay_interest_pose(Link& link, const nlohmann::json& passed, std::vector<NetworkEvent>& events);
  // Sends machine `from`'s pose of `key` at `position` on to the machines in reach of it:
  // `as_sent` to those that heard the poses before, `whole` to one it just came in reach of.
  // With no radius set, `as_sent` goes to everyone else, as every pose always did.
  void queue_pose(int from, const std::string& key, Vec3 position, const nlohmann::json& as_sent,
                  const nlohmann::json& whole);
  // Checks a decoded pose against where the object was and may go, then passes it on as the host
  // believes it.
  void check_and_relay_pose(Link& link, const PoseUpdate& update, const Pose& claimed, const nlohmann::json& passed,
                            std::vector<NetworkEvent>& events);
  // Passes a checked pose on: as it came while the others place the object where its machine
  // does, whole and where the host believes it once they no longer do (until the next whole pose
  // its machine sends that is believed: from then on they place it alike again).
  void relay_pose(int from, const PoseUpdate& update, const Pose& shown, const nlohmann::json& passed, bool valid);
  // Whether a checked pose goes on as its machine sent it: believed, and the others place the
  // object where its machine does (or will, from this whole pose on).
  bool passes_as_sent(const std::pair<int, std::string>& source, const PoseUpdate& update, bool valid) const;
  // Tells the machine at `link` where its object `key` is believed to be; lets it go, told why,
  // when it `struck_out` (went past kick_after).
  void correct(Link& link, const std::string& key, Vec3 position, bool struck_out);
  // Forgets what was checked of the moves of a machine that left.
  void forget_movement_of(int peer);
  // A pose sent before its machine heard its object was placed: nobody hears of it, and the
  // others are sent the object whole again once its poses count.
  void drop_late_pose(int peer, const std::string& key);
  // How many objects of `peer` the others place where the host believes them, and where they start.
  std::size_t diverged_of(int peer) const;
  std::set<std::pair<int, std::string>>::const_iterator first_diverged_of(int peer) const {
    return diverged_.lower_bound({peer, std::string()});
  }
  // The host turned this machine away, or let it go from the game it was in: the game ends for
  // it, saying why (in its own words when the two speak different versions of the protocol).
  void turned_away(const nlohmann::json& refusal);
  void peer_arrived(int peer, std::vector<NetworkEvent>& events);
  // `peer` is gone; `why` the host let it go, if it did (the game's on_leave hears it).
  void peer_left(int peer, std::vector<NetworkEvent>& events, const std::string& why = {});
  void drop_closed_links(std::vector<NetworkEvent>& events);
  // What a poll does while this machine is on its way into the game (joining, or reconnecting).
  void on_the_way(float seconds, std::vector<NetworkEvent>& events);
  // What a poll does after every link had its turn: the links that closed are let go, and the
  // places held for too long too.
  void after_serving(float seconds, std::vector<NetworkEvent>& events);
  // Says goodbye on the way out: to the host (so that no place is held), or to everyone (the game is over).
  void say_bye();
  // Reconnecting, on the host (network_session_held.cpp).
  // Gives a machine let in (or back) a token, when places are held (none otherwise), and the
  // window its welcome tells it: its place is held that long, whatever the game sets later.
  void issue_token(Link& link) const;
  // Whether the place of a link that closed is held: it was in the game with a token, and it was
  // lost.
  static bool place_held_for(const Link& link) {
    return link.let_in() && !link.token.empty() && link.connection.lost();
  }
  void hold_place(const Link& link, std::vector<NetworkEvent>& events);
  // A machine that said goodbye.
  void let_go(Link& link);
  // Tells the others `peer` left, and the game (with why the host let it go, if it did).
  void farewell(int peer, std::vector<NetworkEvent>& events, const std::string& why = {});
  // On the host: lets a machine go for `why` (too many moves not believed, a flood, silence),
  // telling it why first when it was in, and saying so in the log as a warning; the game hears
  // why in on_leave. No place is held for it.
  void kick(Link& link, const std::string& why);
  // Why a link that closed was let go (kick's reason, else its connection's, said in the log
  // then); empty when it left by itself.
  static std::string let_go_for(const Link& link);
  void expire_held_places(float seconds, std::vector<NetworkEvent>& events);
  // A held place ran out: the machine is gone for good, said in the log and to the game.
  void let_go_after_drop(const Held& held, std::vector<NetworkEvent>& events);
  // A newcomer that asks for a held place back with `token`.
  void resume(Link& link, const std::string& token, std::vector<NetworkEvent>& events);
  // The place `token` gets back (held, or of a link still open the host has not seen drop yet,
  // which is let go, the game hearing it dropped); one of peer 0 for none.
  Held claim_place(const std::string& token, std::vector<NetworkEvent>& events);
  Held claim_held(const std::string& token);
  Held claim_open(const std::string& token, std::vector<NetworkEvent>& events);
  // Tells a machine back in its place who left while it was away (and who has their id now).
  void tell_departures(Link& link, const std::vector<int>& departed);
  // Reconnecting, on the machine whose connection dropped (network_session_reconnect.cpp).
  // Whether the link to the host that closed can be made again: it was lost, in a game that holds places.
  bool can_reconnect() const;
  void start_reconnecting(std::vector<NetworkEvent>& events);
  void keep_reconnecting(float seconds, std::vector<NetworkEvent>& events);
  // Calls the host again, saying the token.
  void redial();
  // The link of a call that did not work out is let go (a refusal ends it all).
  void call_failed(std::vector<NetworkEvent>& events);
  void hear_while_reconnecting(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  void accept_welcome_back(const nlohmann::json& message, std::vector<NetworkEvent>& events);
  // Whether a welcome back can be believed: to this machine's own id, with a list of the others
  // that can be true.
  bool believable_welcome_back(int given, const std::vector<int>& others) const;
  // The others as the welcome back lists them: who left meanwhile and who arrived are told.
  void catch_up_with(const std::vector<int>& others, std::vector<NetworkEvent>& events);
  // The game is gone for this machine: it could not get back in.
  void lose(const std::string& why, std::vector<NetworkEvent>& events);
  // Notes the token and window a welcome gave.
  void keep_resume(const nlohmann::json& welcome);
  // `peer` reconnected: poses start over between it and this machine.
  void hear_back(int peer);
  // The host's part of it: the others hear who left.
  void farewell_closed_links(std::vector<NetworkEvent>& events);
  void end_game_if_host_gone(std::vector<NetworkEvent>& events);
  // Whether the link to the host closed, and the game with it.
  bool host_gone() const;
  // Why it closed, when anything says: the host's refusal, or the connection's TLS.
  std::string why_host_gone() const;
  // Forgets the links that closed, and hands them over in the order they were held.
  std::vector<Link> take_closed_links();
  // Whether a message may go out: from a machine in a game, to someone else, within what a message may be.
  bool can_send(const std::string& name, const nlohmann::json& data, int to) const;
  // Whether a pose may go out: from a machine in a game, of an object whose key a pose can carry,
  // made of numbers.
  bool can_send_pose(const std::string& key, Vec3 position, Quat rotation) const {
    return state_ == State::Online && key.size() <= kMaxPoseKeyBytes && all_finite(position) && all_finite(rotation);
  }
  // Sends a message, to `to` or kEveryone: through the host, or as the host.
  bool deliver(const nlohmann::json& message, int to);
  // Whether a guest may address `to`: everyone, the host, or someone it knows of.
  bool can_reach(int to) const { return reaches_host(to) || knows(to); }
  bool send_through_host(const nlohmann::json& message, int to);
  bool send_as_host(const nlohmann::json& message, int to);
  void queue_for_everyone_but(int peer, const nlohmann::json& message);
  Link* link_to(int peer);
  void go_offline();
  void forget_game_state();
  // What this machine knew of the objects in the game it was in is forgotten.
  void forget_objects();

  State state_ = State::Offline;
  int id_ = 0;
  std::uint16_t port_ = 0;
  float connecting_for_ = 0.0f;
  bool through_relay_ = false;  // the game is a room on a relay
  bool opening_room_ = false;   // ... which this machine asked to open
  bool server_hosted_ = false;  // the game's host is a dedicated server
  bool approving_ = false;      // the game decides who comes in (require_approval)
  int last_ticket_ = 0;
  int waiting_per_address_ = kDefaultWaitingPerAddress;
  int room_size_ = kDefaultRoomSize;
  std::string refusal_;  // why the host turned this machine away, or let it go
  std::string room_;
  Socket listener_;
  std::shared_ptr<const TlsIdentity> identity_;  // what a game hosted here proves itself with (null: plaintext)
  HandshakeAllowance handshakes_;                // TLS handshakes one address may start, hosting (encrypted only)
  std::vector<Link> links_;
  std::vector<int> peers_;
  std::vector<RoomAsking> room_asking_;
  double clock_ = 0.0;                        // see clock()
  InputDrops input_drops_;                    // see input_drops()
  std::optional<double> view_time_;           // see set_view_time()
  std::vector<NetworkEvent> pending_events_;  // what happened between polls, for the next one
  float reconnect_window_ = 0.0f;             // seconds a dropped machine's place is held (allow_reconnect)
  std::vector<Held> held_;                    // ... on the host
  Rejoin rejoin_;                             // ... on a guest
  PoseBaselines poses_;
  std::int64_t pose_number_ = 0;  // of the last pose this machine sent (kPoseNumber)
  // Datagrams: this machine's UDP port, what arrives there (its memory kept between datagrams),
  // and whether they are used.
  Datagrams udp_;
  std::string udp_arrived_;
  bool uses_datagrams_ = true;
  stun::UdpLink udp_link_{udp_};
  ImpairedLink impaired_{udp_link_};  // what this machine's datagrams go out through
  // On a dedicated server's room: its way to the server's UDP port, and that as impaired.
  std::unique_ptr<RoomDatagrams> served_udp_;
  std::unique_ptr<ImpairedLink> served_out_;
  DatagramImpairment impairment_;           // what impair_datagrams said last
  DatagramImpairment incoming_impairment_;  // ... and impair_incoming_datagrams
  bool unreliable_turn_ = false;            // a message that came over datagrams is being handled
  // A guest's input commands sent over datagrams and not acked yet (the newest kRepeatedInputs).
  struct UnackedInput {
    std::int64_t sequence = 0;
    std::vector<std::uint8_t> bytes;
    bool sent = false;
    float age = 0.0f;
  };
  std::deque<UnackedInput> unacked_inputs_;
  bool inputs_due_ = false;         // ... and whether they go again at the next flush
  float since_inputs_went_ = 0.0f;  // ... and how long since they last went
  // On the host: which input commands of each machine (directly, or passed on by a relay) arrived,
  // from the time it joined.
  std::map<int, InputWindow> arrived_inputs_;
  // The animations of this machine's objects whose poses over datagrams tell them again.
  struct RepeatedAnimation {
    AnimationPart part;
    int left = 0;
  };
  std::unordered_map<std::string, RepeatedAnimation> repeated_animations_;
  MovementValidator movement_;  // its rules last while hosting other games, until turned off
  InterestFilter interest_;     // whose poses go to whom, hosting (its radius lasts likewise)
  // The objects (machine, key) the others place where the host believes them, not where their
  // machine does (see relay_pose).
  std::set<std::pair<int, std::string>> diverged_;
  PlacedObjects placed_;  // placed by the host's game, until their machine says they are there
};

}  // namespace redgem::net
