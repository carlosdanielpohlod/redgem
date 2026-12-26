#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "net/byte_allowance.hpp"
#include "net/connection.hpp"
#include "net/handshake_allowance.hpp"
#include "net/datagram/datagram_channel.hpp"
#include "net/input_window.hpp"
#include "net/interest.hpp"
#include "net/pose_baselines.hpp"
#include "net/rooms/code_guessers.hpp"
#include "net/rooms/room_codes.hpp"
#include "net/socket/socket.hpp"
#include "net/stun/stun_responder.hpp"
#include "net/wire.hpp"

namespace redgem::net {

// What a relay holds for all its machines together, of what arrived and of what waits to be sent.
// Each machine's own limits, times the machines there may be, would be far more memory than a
// small server has.
inline constexpr std::size_t kMaxRelayBufferedBytes = 256 * 1024 * 1024;
// What one machine may send through a relay: this much a second over time, and at once as much as
// a few of the longest messages. Far more than a game says; a machine past it is let go.
inline constexpr float kRelayBytesPerSecond = 1024.0f * 1024.0f;
inline constexpr float kRelayBurstBytes = 4.0f * kRelayBytesPerSecond;
// What each message costs on top of its bytes: passing one on is work whatever its size, so a
// machine sending floods of tiny ones runs out as one sending big ones does. (Poses of dozens of
// objects at every frame stay far below it.)
inline constexpr std::size_t kRelayMessageCostBytes = 64;
// Machines a relay serves at once, and rooms it holds.
inline constexpr std::size_t kMaxRelayConnections = 1024;
inline constexpr std::size_t kMaxRelayRooms = 256;
// The rooms one address may have open on a relay unless it is told otherwise.
inline constexpr int kDefaultRoomsPerAddress = 8;
// How long a relay that could not take a newcomer (the system had no connection left to give)
// leaves the ones waiting alone before it tries again.
inline constexpr float kAcceptRestSeconds = 0.25f;
// How long a newcomer may wait for the game of a room it asked into to decide on it: the game's
// own time to decide, and a little more for its refusal to come through first.
inline constexpr float kRelayApprovalSeconds = kApprovalSeconds + 2.0f;

// What one address may hold on a relay: machines connected, and rooms open (redgem-relay's
// --per-address and --rooms-per-address).
struct RelayLimits {
  int connections_per_address = kDefaultConnectionsPerAddress;
  int rooms_per_address = kDefaultRoomsPerAddress;
};

// A meeting point on the internet for games whose players cannot reach each other directly
// (home routers let connections out, not in). Every machine connects out to the relay; the
// first opens a room and gets a short code, the others join with the code, and the relay passes
// their messages on. It does for a room what a host does for the machines that joined it, so
// the machines talk to it exactly as guests talk to a host. The redgem-relay program runs one
// (net/rooms/relay_program.hpp).
// It faces the internet, so it trusts nobody: what one address may open, try and pile up is
// limited, and silent machines are let go. A room does not end with whoever opened it: when the
// host leaves or drops for good, the relay elects the guest that has been there longest (the
// lowest id) as the new host, with the host's id, and the game goes on from the state every
// machine already holds (host migration). When the game's host asked it to, the relay also holds
// a dropped machine's place and id for a while, the host's included: it gets them back with the
// token its welcome gave it, and the others hear it left (or, for the host, that a new one was
// elected) only once that time is over (reconnecting, as a game hosted directly holds places).
// When the game of a room decides who comes in (Network.authenticate), the relay decides
// nothing: it passes what a newcomer's join carries to the room's opener, and the opener's
// decision back (relay_server_approval.cpp).
// A room's opener may say an interest radius (in its hello, and changed with kInterest): a
// pose then goes only to the machines with an object of their own within it, and to the
// opener, which hears every pose as a host does (relay_server_poses.cpp).
// On the same port number over UDP it offers each machine in a room a datagram channel, and
// passes poses and input commands on over them as a host does (relay_server_datagrams.cpp); it
// answers STUN there too. A datagram is ours by its first byte (kDatagramMagic), which no STUN
// message starts with.
class RelayServer {
 public:
  RelayServer() = default;
  RelayServer(const RelayServer&) = delete;
  RelayServer& operator=(const RelayServer&) = delete;
  RelayServer(RelayServer&&) = delete;
  RelayServer& operator=(RelayServer&&) = delete;
  ~RelayServer() = default;
  // A relay that holds at most `buffered_bytes` for all its machines (a small server's may be less).
  explicit RelayServer(std::size_t buffered_bytes) : max_buffered_bytes_(buffered_bytes) {}
  // A relay that lets each address hold what `limits` say.
  explicit RelayServer(const RelayLimits& limits) : limits_(limits) {}

  // Listens on `port`. With an `identity` every machine's connection is encrypted, the relay
  // proving itself with it (redgem-relay always has one); without, they are plaintext, which only
  // the engine's own tests of the protocol use.
  bool start(std::uint16_t port, std::string& error, std::shared_ptr<const TlsIdentity> identity = nullptr);
  std::uint16_t port() const { return port_; }
  // Moves messages in and out; `seconds` since the last call.
  void poll(float seconds);
  // Sleeps until there is something for poll to do: someone connects, a machine says something
  // or hangs up, or one that could not be sent to can again; for `seconds` at most (what poll
  // does by the clock, letting silent machines go and asking the quiet ones if they are there,
  // still needs calling now and then). True when it was not the time that ended the wait.
  bool wait(float seconds) const;
  // What that wait watches: the socket it listens on (not while it rests) and every machine's.
  std::vector<Watched> watched() const;
  // The longest wait(`seconds`) sleeps: `seconds`, or less while the relay rests from a newcomer it
  // could not take (see kAcceptRestSeconds), whose call does not end a wait meanwhile.
  float sleep_seconds(float seconds) const;

  std::size_t room_count() const { return rooms_.size(); }
  std::size_t connection_count() const { return members_.size(); }

  // Whether it has its UDP port (the same number as its TCP one), and why not when it does not:
  // without, everything goes over TCP and nobody gets STUN answers.
  bool answers_datagrams() const { return udp_.valid(); }
  const std::string& datagram_failure() const { return datagram_failure_; }
  // What its machines' datagram channels did, all together, and how many send over them now.
  DatagramCounts datagram_counts() const;
  int members_on_datagrams() const;

 private:
  // A machine connected to the relay: in no room until it said which.
  struct Member {
    Connection connection;
    std::string room;
    int peer = 0;
    ByteAllowance allowance{kRelayBytesPerSecond, kRelayBurstBytes};
    bool farewelled = false;    // the room was told it is gone, or its place is held: nothing more to say
    bool said_bye = false;      // it left by choice: no place is held, and a host is replaced at once
    bool superseded = false;    // its place was taken over by its own return: the room hears nothing
    int asking_as = kNoPeerId;  // the id it would have, while the game of its room decides on it
    float asking_for = 0.0f;
    nlohmann::json auth;  // what its join carried, while the game decides (asked again of a new host)
    std::string token;    // what gets its place back should it drop (empty: none is held for it)
    float window = 0.0f;  // ... and for how long, as its welcome (or its grant) said
    std::optional<DatagramChannel> datagrams{};  // its unreliable channel, once in a room
    InputWindow inputs;                          // ... and the input commands that came over it

    bool in_room() const { return peer != kNoPeerId; }
    bool asking() const { return asking_as != kNoPeerId; }
    // The id it holds in its room: its own, or the one it would have.
    int seat() const { return in_room() ? peer : asking_as; }
    // Holding a place in room `code` (in it, or waiting to be let in). One that left holds it until
    // the room was told: its id is nobody else's before then, or the room would hear of the
    // newcomer and then that the id left.
    bool holds_seat_in(const std::string& code) const { return seat() != 0 && !farewelled && room == code; }
    // Still there, waiting in room `code` for its game to decide on it as `id`.
    bool asks_as(const std::string& code, int id) const {
      return asking() && asking_as == id && !connection.closed() && room == code;
    }
    bool connected_from(const std::string& address) const {
      return !connection.closed() && connection.address() == address;
    }
    // Whether it is its room's host, and still there.
    bool holds_room() const { return peer == kHostId && !connection.closed(); }
    // Whether its place is held should it drop: it was in the game, with a token, and was lost
    // (not one that left, nor one let go).
    bool place_held() const { return in_room() && !token.empty() && !said_bye && !superseded && connection.lost(); }
    bool inside(const std::string& code) const {
      return in_room() && !superseded && !connection.closed() && room == code;
    }
    // In room `code` as `id`, which is not its opener's.
    bool guest_of(const std::string& code, int id) const { return inside(code) && peer == id && id != kHostId; }
    // Gone, with the others in its room not told yet.
    bool left_untold() const { return connection.closed() && !farewelled; }
  };
  // A place held for a machine whose connection dropped (see Member::place_held).
  struct HeldPlace {
    int peer = 0;
    std::string token;
    float window = 0.0f;    // how long it is held, as the machine was told
    float held_for = 0.0f;  // ... and how long it has been
  };
  // A room: whoever entered it, the places held in it, and what its game asked of the relay
  // (which outlives its host: a new host inherits it). A room with nobody in it and no place
  // held is closed; one whose host is held, or gone with only held places left, waits.
  struct Room {
    std::vector<Member*> inside;  // whoever entered, gone or not, until dropped
    std::vector<HeldPlace> held;
    bool guarded = false;              // its game decides who comes in
    int room_size = kDefaultRoomSize;  // how many machines its game takes, the host included
    float hold_window = 0.0f;          // seconds a dropped machine's place is held (0: none)
    int host_was = kNoPeerId;          // who was elected host last, for one that was away then
    // What its poses are judged by: how far a machine is told of the others' objects, and where
    // those are (relay_server_poses.cpp). With no interest radius nothing here is worth reading.
    InterestFilter interest;
    PoseReceiver heard;

    bool host_held() const {
      return std::any_of(held.begin(), held.end(), [](const HeldPlace& place) { return place.peer == kHostId; });
    }
    // The objects of machine `peer` are gone with it, or start over: its id is another machine's
    // now, or it is back and knows none of the others' objects.
    void forget_poses_of(int peer) {
      interest.forget(peer);
      heard.forget(peer);
    }
  };
  void accept_newcomers();
  // Whether it rests from newcomers now (see kAcceptRestSeconds).
  bool resting() const { return accept_rest_ > 0.0f; }
  // Whether one more machine from `address` may connect, and may start its handshake now.
  bool may_connect(const std::string& address);
  bool room_for(const std::string& address) const;
  int connections_from(const std::string& address) const;
  int rooms_opened_by(const std::string& address) const;
  // One member's turn in a poll: what arrived is read and handled, what waits is sent.
  void serve(Member& member, float seconds);
  // What time passing does to a member not in a room yet: given up on when it keeps quiet, or
  // when its room's game does not decide on it.
  void wait_on(Member& member, float seconds);
  // Takes what arrived out of what the member may send; over it, the member is let go (false).
  bool charge(Member& member, std::size_t bytes);
  // Lets a member go: one in a room is told why first; a newcomer is let go quietly, as
  // anyone may knock.
  void let_go(Member& member, const char* why);
  // Lets go of the newest machines with much waiting, while the relay holds more than it may.
  void shed_load();
  void handle(Member& member, const nlohmann::json& message);
  void act_on(Member& member, const nlohmann::json& message);
  void hear_newcomer(Member& member, const nlohmann::json& message);
  // The room a newcomer's hello asks for, with what its game asks of the relay.
  static Room asked_room(const nlohmann::json& hello);
  void open_room(Member& member, Room room);
  void note_wrong_code(Member& member);
  void join_room(Member& member, const std::string& room, const nlohmann::json& auth);
  // A newcomer that asks for a place held for it in `room`, with its token: it gets the place
  // back (or, in a room left with only held places, becomes its host), or is turned away.
  void resume_room(Member& member, const std::string& room, const std::string& token);
  // A place taken over from a connection still open here, or held for one that dropped; false
  // when the token names no place in the room.
  bool resume_open(Member& member, const std::string& room, const std::string& token);
  bool resume_held(Member& member, Room& room, const std::string& code, const std::string& token);
  // Whoever comes back to a room left with only held places hosts it, as the machine it was.
  void host_held_room(Member& member, Room& room, int was);
  // Lets a member into its room as `id`, telling it (and the room) so. `back`: it held the place
  // already, and the room hears it reconnected instead of arrived.
  void let_in(Member& member, int id, bool back = false);
  // The welcome let_in sends, saying who was elected host while a returning machine was away.
  nlohmann::json welcome_back(const Member& member, bool back) const;
  // Newcomers nobody decided on are asked of the room's host, when it has one and decides.
  void ask_waiting_newcomers(const std::string& room);
  // Gives a member in a room the token that gets its place back, when places are held there
  // (none otherwise), and tells it so when `grant` (its welcome tells it otherwise).
  void issue_token(Member& member, bool grant);
  // The welcome of a member let into its room: its id, who else is there (held places included:
  // they are in the game still), the room's code, and its token when places are held.
  nlohmann::json welcome_for(const Member& member) const;
  // Everyone else in a room, there or held: the ids a welcome lists.
  std::vector<int> others_in(const std::string& room, int except) const;
  void held_others_in(const std::string& room, int except, std::vector<int>& others) const;
  // Connection approval (relay_server_approval.cpp).
  void ask(Member& member, int id, const nlohmann::json& auth);
  void hear_opener(Member& opener, const nlohmann::json& message);
  // What the host's game now asks of the relay for its room (see Room).
  void hear_room_settings(Member& opener, Room& room, const nlohmann::json& message);
  // The host says how far a machine in its room is told of the others' objects.
  static void set_interest(Room& room, const nlohmann::json& message);
  // The host says how long a dropped machine's place is held: everyone there gets a token for it.
  void set_hold_window(Member& opener, Room& room, const nlohmann::json& message);
  void settle(const std::string& room, const nlohmann::json& verdict);
  // The opener's game lets one of its room's guests go.
  void dismiss(const std::string& room, int peer);
  static void await_verdict(Member& member, float seconds);
  Member* asking_member(const std::string& room, int id);
  Member* opener_of(const std::string& room);
  // The ids of a room's members and of the newcomers its game is deciding on.
  std::vector<int> seats_taken(const std::string& room) const;
  // `unreliable`: it came over datagrams, and goes on over each one's datagrams when they take it.
  void pass_on(Member& sender, const nlohmann::json& message, bool unreliable = false);
  // A pose passed on in a room with an interest radius (relay_server_poses.cpp): only to the
  // machines in reach of it, whole to one it just came in reach of, and always to the opener.
  // False when the room has no radius, or where the object is is not known yet: pass_on then
  // sends it to everyone, as it always did.
  bool pass_pose_on(Member& sender, const nlohmann::json& passed, bool unreliable);
  // That pose, where the object is claimed to be, to the machines of the room in reach of it.
  void send_pose_on(const Member& sender, Room& room, const nlohmann::json& passed, const PoseUpdate& update,
                    const Pose& claimed, bool unreliable);
  // One message to one member: over its datagrams when `unreliable` and they take it.
  static void send_to(Member& member, const std::vector<std::uint8_t>& bytes, bool unreliable);
  // Datagrams (relay_server_datagrams.cpp).
  void open_datagrams();
  // Offers a member just in a room its channel, over its connection.
  void offer_datagrams(Member& member);
  // Reads what arrived on the UDP port: STUN answered, datagrams of a channel taken.
  void receive_datagrams();
  void take_arrival(const stun::Datagram& arrival);
  void take_datagram(Member& member, const DatagramHeader& header, const stun::Datagram& arrival);
  // A message that came over a member's datagrams: passed on, when it is one that may come that way.
  void hear_datagram(Member& member, const std::string& bytes);
  Member* member_of_channel(std::uint32_t channel);
  void tend_datagrams(float seconds);
  void flush_datagrams();
  void forget_channel(const Member& member);
  void drop_closed_members();
  void flush_members();  // writes what each member was told this poll
  // What a poll does about who went: a dropped place is held, a guest that is gone is told to
  // its room, and a room whose host is gone for good elects a new one. True when a room was told.
  bool settle_rooms();
  // One member that went, settled with its room (see settle_rooms).
  void settle_departure(Member& member);
  // The host of `room` is gone for good: the guest that has been there longest (the lowest id)
  // becomes the host, with the host's id, and the room is told. Nobody there to elect: the room
  // waits for a held place to come back to it, or closes when none is left.
  void elect_host(const std::string& room);
  // The guest an election picks, or nobody when none is there.
  Member* elected_member(const std::string& room);
  // What a new host is told of its room: everything the game asked of the relay for it.
  static void add_settings(nlohmann::json& message, const Room& room);
  void tell_room_host_moved(const std::string& room, Member& elected, int was);
  // Places held for too long are let go: a guest's room hears it left, a host's elects a new one.
  void expire_held_places(float seconds);
  // One room's held places run out; true when its host's did.
  bool expire_room(const std::string& code, Room& room, float seconds);
  // The held places of a room whose time is over, taken out of it.
  static std::vector<HeldPlace> take_expired(Room& room, float seconds);
  // A room with nobody in it and no place held is closed.
  void close_empty_rooms();
  // Whether a member that left held a place in a room that is still open: someone is there to tell.
  bool missed_by_a_room(const Member& member) const;
  void tell_room(const std::string& room, int except, const nlohmann::json& message);
  std::vector<Member*> members_of(const std::string& room);
  // Whoever entered a room and was not dropped yet (gone or not); nobody for a room not open.
  const std::vector<Member*>& entered(const std::string& room) const;
  // The room of that code, or nothing when no room has it.
  Room* room_of(const std::string& code);
  const Room* room_of(const std::string& code) const;
  // Puts a member in room `code`, and in its room's list.
  void place_in(Member& member, const std::string& code);
  // Takes a member that is being dropped out of its room's list.
  void take_out_of_room(const Member& member);
  // A code no open room has; empty when none was found.
  std::string new_room_code() const;

  Socket listener_;
  std::uint16_t port_ = 0;
  std::shared_ptr<const TlsIdentity> identity_;  // null: plaintext
  std::vector<std::unique_ptr<Member>> members_;
  // The open rooms by code: what a message passed on looks through, instead of every machine on
  // the relay. (Those who went are taken out as they are dropped.)
  std::map<std::string, Room> rooms_;
  CodeGuessers guessers_;
  HandshakeAllowance handshakes_;  // TLS handshakes one address may start (encrypted only)
  std::size_t max_buffered_bytes_ = kMaxRelayBufferedBytes;
  RelayLimits limits_;
  float accept_rest_ = 0.0f;  // seconds until newcomers are taken again (see kAcceptRestSeconds)
  Datagrams udp_;
  std::string datagram_failure_;
  std::unique_ptr<stun::UdpLink> udp_link_;
  std::unique_ptr<stun::StunResponder> stun_;
  std::unordered_map<std::uint32_t, Member*> channels_;  // the members' channels by id
};

}  // namespace redgem::net
