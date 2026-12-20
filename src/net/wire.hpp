#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "net/datagram/datagram_offer.hpp"
#include "net/frame_buffer.hpp"

// What machines in a game say to each other, and to a relay or a dedicated server: maps, one per
// frame, in MessagePack (see wire_codec.hpp).
namespace redgem::net {

// Who a message is for, besides one peer's id.
inline constexpr int kEveryone = 0;
// The id of the machine hosting the game. Whoever joins gets 2, 3, ... in the order they arrive.
inline constexpr int kHostId = 1;
inline constexpr int kFirstGuestId = kHostId + 1;
inline constexpr int kNoPeerId = 0;  // no machine: what free_peer_id gives for a full room
// Machines in one game, the host included: the most the protocol carries (ids 1 to kMaxPeers),
// and how many a game takes unless it says (game.json's "network": {"max_players": N}, see
// NetworkSession::set_room_size). Two at the least: a host and one more.
inline constexpr int kMaxPeers = 64;
// The ports machines meet on unless told otherwise: a game's (Network::DEFAULT_PORT, and a
// dedicated server's), a relay's (Network::DEFAULT_RELAY_PORT), and where games on a local
// network ask each other who is hosting (Network::DISCOVERY_PORT, net/discovery/lan_discovery.hpp).
inline constexpr std::uint16_t kDefaultPort = 7777;
inline constexpr std::uint16_t kDefaultRelayPort = 7778;
inline constexpr int kDefaultRoomSize = 16;
inline constexpr int kMinRoomSize = 2;
// What a message may be: how long its name and the keys of its hashes, and how deep its data may
// nest (arrays in hashes in arrays...). Checked where a message is sent and again where it arrives,
// since what arrives may come from a program that is not this one.
inline constexpr std::size_t kMaxNameBytes = 64;
inline constexpr int kMaxDataDepth = 16;
// ... and how many things one of its arrays or hashes may hold (every one of them becomes a value
// in the game's memory on arrival).
inline constexpr std::size_t kMaxDataMembers = 4096;
// How long a machine that connected may keep quiet before saying what it wants (and how long one
// that joins waits for an answer, on the real clock), and why the one that joins gives up.
inline constexpr float kJoinTimeoutSeconds = 5.0f;
inline constexpr const char* kNoAnswer = "the game did not answer in time";
// A machine that stopped listening is let go once this much is waiting to be sent to it.
inline constexpr std::size_t kMaxPendingBytes = 8 * 1024 * 1024;
// What one poll takes from one machine (at least a whole message, so there is always progress).
inline constexpr std::size_t kMaxReadBytesPerPoll = 2 * kMaxFrameBytes;
// The messages of one machine handled in one poll; the rest wait for the next, and nothing more is
// read from it while that much is waiting. However small its messages, one machine cannot keep a
// poll busy: far more than a game sends in a frame, far less than a flood.
inline constexpr int kMaxMessagesPerPoll = 1024;
// A machine with nothing to say still says "I am here" this often; one not heard from for this
// long is gone (its cable pulled, its battery flat), whatever the connection claims.
inline constexpr float kPingEverySeconds = 10.0f;
inline constexpr float kSilenceTimeoutSeconds = 45.0f;
// A room on a relay is named by a short code (long enough that guessing one is hopeless); asking
// for this one opens a new room.
inline constexpr std::size_t kRoomCodeLetters = 6;
inline constexpr const char* kNewRoom = "new";
// Connection approval (Network.authenticate): what a newcomer's hello may carry for the game it
// joins to decide on (a hash, at most this long written out), how long that game has to decide
// (one that never does turns the newcomer away), and how long the reason of a refusal may be.
inline constexpr std::size_t kMaxAuthBytes = 4096;
inline constexpr float kApprovalSeconds = 10.0f;
inline constexpr std::size_t kMaxReasonBytes = 256;
// Why a newcomer is turned away when the game did not decide on it in time, or cannot take what
// its join carried.
inline constexpr const char* kTooLate = "the game did not decide in time";
inline constexpr const char* kUnreadableAuth = "what the join carried for the game (auth:) is not a hash it can take";
// Reconnecting (Network.reconnect_window): a machine whose connection dropped (not one that left,
// nor one let go) keeps its place and id for as long as the game hosting it says, at most this
// long, and gets them back by proving it is the one that held them, with the secret token its
// last welcome gave it (this many random bytes, written in hexadecimal). Meanwhile it calls again
// this often. A token that names no place held is turned away with this reason.
inline constexpr float kMostReconnectWindowSeconds = 300.0f;
inline constexpr std::size_t kResumeTokenBytes = 16;
inline constexpr std::size_t kResumeTokenDigits = 2 * kResumeTokenBytes;
inline constexpr float kRedialSeconds = 1.0f;
inline constexpr const char* kResumeRefused = "the game holds no place for this machine any more";
// Why a machine that was reconnecting is out of the game: nobody answered in time.
inline constexpr const char* kReconnectTimedOut = "the game could not be reached again in time";

// A machine's input command to the host (Network.input): a game message of this name, whose data
// is [sequence number, the command]. The host refuses one longer than kMaxInputBytes, as it
// travels (MessagePack): a command says what a player asked for in one step, a few keys and axes.
inline constexpr const char* kInputMessageName = "$input";
inline constexpr std::size_t kMaxInputBytes = 512;
// The host's word to a machine that its commands were applied up to [sequence number]
// (Network.input_acked): over the link's datagrams when it can, as input commands go.
inline constexpr const char* kInputAckMessageName = "$input_ack";

namespace wire {

// The version of what machines say to each other and how (the kinds of message, what each holds,
// how it travels). Every connection starts by saying it: a newcomer's hello, and the welcome,
// refusal or "considering" it gets first (and so does a game's answer to a LAN search). A machine of another version is
// turned away, told why, and both sides log it: nothing of one version is understood by another.
// What says so never changes, so that every version understands it: a frame (length, then
// MessagePack) holding a map with kKind, kVersion and, in a refusal, kReason.
inline constexpr int kProtocolVersion = 6;
// The largest a version that arrives can be (a number past it is not one).
inline constexpr int kLargestProtocolVersion = 65535;

// The keys of a message, and the kinds of message there are.
inline constexpr const char* kKind = "k";
inline constexpr const char* kName = "n";
inline constexpr const char* kFrom = "f";
inline constexpr const char* kTo = "t";
inline constexpr const char* kData = "d";
inline constexpr const char* kPeers = "p";
inline constexpr const char* kRoom = "r";
// In a welcome: the game's host is a dedicated server, which plays nobody. (Programs that do not
// know of it never look for it.)
inline constexpr const char* kServer = "s";
// In a hello: what the game joined decides on (Network.join's auth:). In a refusal: why. (Programs
// that do not know of them never look for them: a host of version 0.2.0 lets everyone in.)
inline constexpr const char* kAuth = "a";
inline constexpr const char* kReason = "y";
// In a hello that opens a room on a relay: whether the opener's game decides who comes in, so that
// the room is guarded from the start (later changes come as kGuarded), and how long a dropped
// machine's place is held (kWindow, later changes as kHoldWindow).
inline constexpr const char* kGuards = "g";
// ... and how many machines its game takes, the opener included (kMinRoomSize to kMaxPeers; the
// relay takes kDefaultRoomSize from a hello without it).
inline constexpr const char* kRoomSize = "M";
// In a hello that opens a room on a relay: how far, in meters, a machine in it is told of the
// others' objects (interest management, net/interest.hpp; 0 or absent: every pose to every
// machine, as a relay that does not know of it does with any number here).
inline constexpr const char* kInterestRadius = "R";
inline constexpr const char* kVersion = "v";  // in every first message of a connection: kProtocolVersion
inline constexpr const char* kGameMessage = "m";
inline constexpr const char* kPose = "o";     // where an object is (NetworkSync): its pose in kData (pose_codec.hpp)
inline constexpr const char* kHello = "h";    // a newcomer: let me in (to a relay: into this room)
inline constexpr const char* kWelcome = "w";  // to a newcomer: your id, and who else is here
inline constexpr const char* kArrived = "j";  // to the others: someone joined
inline constexpr const char* kGone = "l";     // to the others: someone left
inline constexpr const char* kPing = "i";     // nothing to say: I am here
inline constexpr const char* kConsidering = "c";  // to a newcomer: the game is deciding on your hello
inline constexpr const char* kRefused = "x";      // you are not let in, or are let go, and why
// Connection approval in a room on a relay, which decides nothing: it passes the newcomer's hello
// to the room's opener, and the opener's decision back.
inline constexpr const char* kGuarded = "g";  // opener to relay: whether its game decides who comes in (kData)
inline constexpr const char* kAsking = "q";   // relay to opener: newcomer kFrom asks to come in, with kAuth
inline constexpr const char* kVerdict = "v";  // opener to relay: newcomer kTo is let in (kData), or not and why
// The opener's game lets machine kTo go (one late to load a level, see NetworkSession::dismiss).
inline constexpr const char* kDismiss = "u";
// Opener to relay: the room's interest radius is now kData meters (kInterestRadius in its
// hello said it when the room opened). A relay that does not know of it lets it go by.
inline constexpr const char* kInterest = "I";
// Reconnecting. In a welcome: the token that gets this machine's place back should its connection
// drop, and for how many seconds the game holds it (kWindow). In a hello: the token of the place
// to get back, instead of a new one.
inline constexpr const char* kResume = "u";
inline constexpr const char* kWindow = "z";
inline constexpr const char* kBye =
    "e";  // a guest to its host: I leave (no place to hold); the host to all: the game is over
inline constexpr const char* kBack = "b";  // to the others: kFrom reconnected (it missed what was said meanwhile)
// Host migration and reconnecting in a room on a relay, which holds the places and elects the
// next host (see RelayServer). The opener tells the relay how long places are held (kHoldWindow,
// kData in seconds, as in its hello's kWindow); the relay gives each machine the token that gets
// its place back (kResumeGrant, with kResume and kWindow, as a welcome does), tells the others a
// machine dropped and its place is held (kDropped, kFrom), and, when the host is gone for good,
// that the machine that was kFrom is the host now, with the host's id (kHostMoved; to that machine
// it also carries the room's kGuards, kRoomSize, kWindow and kInterestRadius, and its new kResume
// token).
inline constexpr const char* kHoldWindow = "R";   // opener to relay: hold a dropped place this long (kData)
inline constexpr const char* kResumeGrant = "T";  // relay to a machine: the token that gets its place back
inline constexpr const char* kDropped = "D";      // relay to the others: kFrom dropped, its place is held
inline constexpr const char* kHostMoved = "H";    // relay to the room: kFrom is the host now, as kHostId
// Lag compensation. On a pose the host passes on (and one it sends): its clock when it did, in
// seconds (NetworkSession::clock). On a guest's game message: the host time the guest showed the
// others at as it sent it (Network.view_time).
inline constexpr const char* kHostTime = "ht";
inline constexpr const char* kViewTime = "vt";
// On a pose the host sends of an object it moves for a player (NetworkSync authority: :host): the
// number of that player's last input command it applied (Network.take_input).
inline constexpr const char* kAckedInput = "q";
// On a pose: its number, one more for each pose its machine sends in a game (from 1), kept as the
// host passes it on. Of one object, a pose older than one shown already is dropped: over datagrams
// a pose may arrive after a newer one.
inline constexpr const char* kPoseNumber = "N";
// The unreliable channel of a link (net/datagram/): the machine its datagrams go through offers
// it to the other end, after the welcome, with the channel's id (kChannel), the UDP port to send
// to (kDatagramPort) and, encrypted, a key for each way (kToHostKey, kToGuestKey: kDatagramKeyBytes
// bytes each, both or none). A reconnect is offered a new one.
inline constexpr const char* kDatagramOffer = "U";
inline constexpr const char* kChannel = "C";
inline constexpr const char* kDatagramPort = "P";
inline constexpr const char* kToHostKey = "K";
inline constexpr const char* kToGuestKey = "G";

// An offer of a channel, and the port its datagrams go to.
struct OfferedDatagrams {
  DatagramOffer offer;
  std::uint16_t port = 0;
};

// The lowest id no machine in `taken` has, for a newcomer; 0 when the game is full: `room_size`
// machines, the host included. Ids are handed out again once free, so they never outgrow what a
// message may carry.
int free_peer_id(const std::vector<int>& taken, int room_size = kMaxPeers);
// A game's room size as it may be: kMinRoomSize to kMaxPeers.
int usable_room_size(int asked);

// A newcomer's first words: let me in (with what else it says added to it).
nlohmann::json hello();
// A message a game sent (to kEveryone unless said), and an object's pose (to everyone).
nlohmann::json game_message(const std::string& name, const nlohmann::json& data, int from, int to);
nlohmann::json pose_message(const std::vector<std::uint8_t>& pose, int from, std::int64_t number = 0);
// The number a pose carries (kPoseNumber), when it carries one: a whole number from 1.
std::optional<std::int64_t> pose_number_in(const nlohmann::json& message);
// The offer of a link's unreliable channel, and what one that is well formed holds.
nlohmann::json datagram_offer(const OfferedDatagrams& offered);
OfferedDatagrams offer_in(const nlohmann::json& message);
// A message from a machine in the game as it is passed on to the others: from whom the host (or
// relay) knows it is, whatever it claims, and to whom it says.
nlohmann::json passed_on(const nlohmann::json& message, int from);
// Whether `message` holds a time under `key` (kHostTime, kViewTime): a finite number.
bool holds_time(const nlohmann::json& message, const char* key);
// That time, when it holds one.
std::optional<double> time_in(const nlohmann::json& message, const char* key);
// The acked input number a pose carries (kAckedInput), when it carries one: a whole number from 1.
std::optional<std::int64_t> acked_input_in(const nlohmann::json& message);
// `message` (a pose) stamped with the host's clock as it passes it on.
nlohmann::json stamped(nlohmann::json message, double host_time);
// Whether what arrived is a message of ours, every field of the kind it should be (a list of
// peers: ids there can be, each once, and fewer than a full game). Anything else comes from a
// broken or hostile program, and nothing of it is used.
bool well_formed(const nlohmann::json& message);
// Whether what a hello carries for the game to decide on can be handed to it: nothing, or a hash
// within the limits of a message's data and kMaxAuthBytes.
bool acceptable_auth(const nlohmann::json& auth);
// What turns a newcomer away, or tells a machine let go from its game, saying why (cut to
// kMaxReasonBytes).
nlohmann::json refusal(const std::string& reason);
// What the first words of a machine of protocol `theirs` are to this one: being turned away by it.
nlohmann::json refusal_of_protocol(int theirs);
// What tells a newcomer that the game is deciding on its hello.
nlohmann::json considering();
// A hello that asks for the place `token` holds back.
nlohmann::json resume_hello(const std::string& token);
// A word that has nothing else in it but its kind (kBye), or that and whom it is about (kBack).
nlohmann::json word(const char* kind);
nlohmann::json word_about(const char* kind, int peer);
// Whether a message that is well formed is one a game sent (under a name to hear it by), or a pose.
bool is_game_message(const nlohmann::json& message);
// Whether a message that is well formed is an input command or the host's ack of one.
bool is_input_talk(const nlohmann::json& message);
// The sequence number an input command carries first in its data ([sequence, command]); 0 when none.
std::int64_t input_sequence(const nlohmann::json& message);
// Whether a message that is well formed is an input command (not its ack).
bool is_input_command(const nlohmann::json& message);
// Whether a message that came over datagrams may: a whole pose, an input command or its ack.
bool may_come_unreliably(const nlohmann::json& message);
// The version of the protocol a message says it speaks, whatever else it holds (0 when it says
// none, or nothing that is a version), and whether that is this one's.
int protocol_of(const nlohmann::json& message);
bool speaks_our_protocol(const nlohmann::json& message);
// Why a machine of protocol `theirs` and this one cannot play together, as this side says it:
// "this game runs protocol 1, the other side 2".
std::string protocol_mismatch(int theirs);
// Whether the id a welcome hands this machine can be its own: only the host is 1 (as is whoever
// opened a room on a relay, who can be nothing else), and nobody is 0.
bool own_id_believable(int given, bool through_relay, bool opening_room);

}  // namespace wire

// Whether `data` is something a message may carry.
bool acceptable_data(const nlohmann::json& data);

}  // namespace redgem::net
