#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <limits>
#include <set>
#include <thread>

#ifndef _WIN32
#include <sys/resource.h>
#include <unistd.h>
#endif

#include "core/platform.hpp"
#include "fake_clock.hpp"
#include "integration/middleman.hpp"
#include "integration/wire_text.hpp"
#include "net/discovery/lan_discovery.hpp"
#include "net/network_session.hpp"
#include "net/rooms/relay_program.hpp"
#include "net/rooms/relay_server.hpp"
#include "socket_rounds.hpp"
#include "test_support.hpp"

using namespace redgem::net;
using redgem::test::Middleman;
using redgem::test::wire_frame;

namespace {

constexpr float kShortWaitSeconds = 0.05f;
constexpr float kLongWaitSeconds = 5.0f;  // far longer than anything here takes to arrive
// Waits whose length in milliseconds is a whole number (see wait_milliseconds).
constexpr float kQuarterSecond = 0.25f;
constexpr int kQuarterSecondMs = 250;
constexpr float kSliver = 0.0001f;  // far less than a millisecond
constexpr double kMillisecondsPerSecond = 1000.0;
constexpr int kMaxRounds = 3000;  // of polling, each after a wait for the sockets (see socket_rounds.hpp)
// What a test waits for another thread at most before it gives up (a bound, never a measure).
constexpr std::chrono::seconds kGuard{30};
constexpr float kRoundSeconds = 0.001f;
constexpr float kPastJoinTimeout = 6.0f;
constexpr float kPastForgetting = 4.0f;  // seconds after which a silent game is forgotten
constexpr int kSettleRounds = 50;
constexpr int kTooManyGuesses =
    2 * kDefaultConnectionsPerAddress + 2;          // more wrong room codes than one address is allowed
constexpr int kPartyGuests = kDefaultRoomSize - 1;  // everyone a room has places for besides its opener
constexpr int kMatchRoom = 32;                      // machines of a big match: 10v10, spectators, more
constexpr int kBroadcasts = 4;
constexpr std::size_t kBroadcastBytes = 256 * 1024;
constexpr int kRoomsPerAddress = 8;
constexpr float kPastKeptOut = 125.0f;  // seconds an address stays out for guessing
constexpr float kQuietStep = 4.0f;
constexpr const char* kLocalhost = "127.0.0.1";
constexpr std::uint16_t kTestDiscoveryPort = 47831;  // not the real one: a game may be open on this machine
constexpr std::uint16_t kGamePort = 7777;
constexpr std::size_t kWelcomeBytes = 4096;  // plenty for a relay's first answer
constexpr int kManyCodes = 500;
constexpr std::string_view kCodeLetters = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
constexpr int kFloodMessages = 3 * kMaxMessagesPerPoll / 2;
constexpr std::size_t kLongTextBytes = 512 * 1024;
constexpr int kLongTexts = 10;                     // together, more than a machine may send through a relay at once
constexpr std::size_t kSmallBudget = 1024 * 1024;  // what a small relay holds for all its machines
constexpr std::size_t kLengthBytes = 4;
// The start of a message most of a small relay's budget long, the rest of which never comes.
constexpr std::uint8_t kLongAnnounced[kLengthBytes] = {0x00, 0x0E, 0x00, 0x00};
constexpr std::size_t kHalfSentBytes = 600 * 1024;

// A relay and the sessions talking through it, with everything that happened to each.
struct Meeting {
  RelayServer relay;
  std::vector<NetworkSession*> sessions;
  std::vector<std::vector<NetworkEvent>> events;
  std::vector<Middleman*> middlemen;  // networks that fail, between a session and the relay

  explicit Meeting(std::size_t buffered_bytes = kMaxRelayBufferedBytes) : relay(buffered_bytes) { start(); }
  explicit Meeting(const RelayLimits& limits) : relay(limits) { start(); }

  void start() {
    std::string error;
    REQUIRE_MESSAGE(relay.start(0, error), error);
  }

  void seat(NetworkSession& session) {
    sessions.push_back(&session);
    events.emplace_back();
  }

  bool until(const std::function<bool()>& done) {
    for (int round = 0; round < kMaxRounds; ++round) {
      for (Middleman* middleman : middlemen) middleman->pump();
      relay.poll(kRoundSeconds);
      for (std::size_t i = 0; i < sessions.size(); ++i) {
        for (NetworkEvent& event : sessions[i]->poll(kRoundSeconds)) events[i].push_back(std::move(event));
      }
      if (done()) return true;
      wait_for_sockets();
    }
    return false;
  }

  // Until one of the sockets of the relay or of the sessions is ready (see socket_rounds.hpp).
  void wait_for_sockets() const { redgem::test::wait_for_sessions(sessions, relay.watched()); }

  // Time passes for the relay alone (a held place runs out), the sessions barely noticing.
  void advance_relay(float seconds) {
    relay.poll(seconds);
    for (std::size_t i = 0; i < sessions.size(); ++i) {
      for (NetworkEvent& event : sessions[i]->poll(kRoundSeconds)) events[i].push_back(std::move(event));
    }
  }

  int count(std::size_t seat_index, NetworkEvent::Kind kind) const {
    int total = 0;
    for (const NetworkEvent& event : events[seat_index]) total += event.kind == kind ? 1 : 0;
    return total;
  }

  const NetworkEvent* last(std::size_t seat_index, NetworkEvent::Kind kind) const {
    for (auto event = events[seat_index].rbegin(); event != events[seat_index].rend(); ++event) {
      if (event->kind == kind) return &*event;
    }
    return nullptr;
  }
};

// A room with the machine that opened it and two that joined.
struct RoomOfThree {
  Meeting meeting;
  NetworkSession opener, second, third;
  static constexpr std::size_t kOpenerSeat = 0, kSecondSeat = 1, kThirdSeat = 2;

  // With an interest radius the opener says so as it opens the room; over TCP alone when told
  // no `datagrams`, so what changed is what travels, unless told whole.
  explicit RoomOfThree(float interest_radius = 0.0f, bool datagrams = true) {
    std::string error;
    for (NetworkSession* session : {&opener, &second, &third}) session->use_datagrams(datagrams);
    opener.set_interest_radius(interest_radius);
    meeting.seat(opener);
    meeting.seat(second);
    meeting.seat(third);
    REQUIRE_MESSAGE(opener.host_room(kLocalhost, meeting.relay.port(), error), error);
    REQUIRE(meeting.until([this] { return opener.state() == NetworkSession::State::Online; }));
    for (NetworkSession* guest : {&second, &third}) {
      REQUIRE_MESSAGE(guest->join_room(kLocalhost, meeting.relay.port(), opener.room(), error), error);
      REQUIRE(meeting.until([guest] { return guest->state() == NetworkSession::State::Online; }));
    }
    REQUIRE(meeting.until([this] { return opener.peers().size() == 2 && second.peers().size() == 2; }));
  }
};

// Something that is not this engine, talking to a relay over a plain connection.
struct RawMachine {
  Meeting& meeting;
  Socket socket;
  FrameBuffer heard;

  // (Connected before anything is written: a Mac refuses to send on a connection still in the making.)
  explicit RawMachine(Meeting& where) : meeting(where) {
    std::string error;
    socket = Socket::connect_to(kLocalhost, meeting.relay.port(), error);
    REQUIRE(socket.valid());
    REQUIRE(meeting.until([this] { return socket.connect_status() == IoStatus::Ok; }));
  }

  // Writes all of `bytes`; false when the relay hung up first.
  bool send(std::vector<std::uint8_t> bytes) {
    IoStatus status = IoStatus::Ok;
    meeting.until([&] {
      status = socket.write(bytes);
      return bytes.empty() || status == IoStatus::Closed;
    });
    return bytes.empty();
  }

  bool say(const std::string& text) { return send(wire_frame(text)); }

  IoStatus listen() {
    std::vector<std::uint8_t> arrived;
    const IoStatus status = socket.read(arrived, kMaxReadBytesPerPoll);
    heard.append(arrived.data(), arrived.size());
    return status;
  }

  // The next message the relay sent, waited for. (Not its offer of datagrams, after a welcome: a
  // machine of these tests has no UDP port.)
  nlohmann::json next_message() {
    nlohmann::json message;
    do {
      std::optional<std::string> text;
      REQUIRE(meeting.until([&] {
        listen();
        text = heard.next();
        return text.has_value();
      }));
      message = redgem::test::message_in(*text);
    } while (message[wire::kKind] == wire::kDatagramOffer);
    return message;
  }

  // Opens a room and returns its code.
  std::string open_room() {
    REQUIRE(say(R"({"k":"h","r":"new"})"));
    return next_message()["r"];
  }
};

// Until a search or an answer arrives for one of `machines` (see socket_rounds.hpp).
void wait_for_datagrams(std::initializer_list<const LanDiscovery*> machines) {
  std::vector<const Datagrams*> watched;
  for (const LanDiscovery* machine : machines) {
    const std::vector<const Datagrams*> theirs = machine->watched();
    watched.insert(watched.end(), theirs.begin(), theirs.end());
  }
  Datagrams::wait(watched, redgem::test::kSocketPatience);
}

// An answer to a search, written as JSON text, as the bytes that travel (MessagePack).
std::string answer(const std::string& text) {
  const std::vector<std::uint8_t> bytes = nlohmann::json::to_msgpack(nlohmann::json::parse(text));
  return {bytes.begin(), bytes.end()};
}

const std::string kVersionField = R"("v":)" + std::to_string(wire::kProtocolVersion);

// What a stranger answers a search with: nonsense, half answers, answers from no game of this
// engine, an answer as JSON text (as versions before MessagePack sent it) and one of another
// version of the protocol, then one real answer.
const std::vector<std::string> kNotAnswers = {
    "hello",
    answer(R"({"is":"redgem"})"),
    answer(R"({"is":"redgem","name":7,"port":7777,"players":1,)" + kVersionField + "}"),
    answer(R"({"is":"redgem","name":"x","port":99999,"players":1,)" + kVersionField + "}"),
    answer(R"({"is":"other","name":"x","port":7777,"players":1,)" + kVersionField + "}"),
    answer(R"({"is":"redgem","name":"x","port":7777,"players":1})"),
    R"({"is":"redgem","name":"x","port":7777,"players":1,)" + kVersionField + "}",
    answer(R"({"is":"redgem","name":"newer","port":7779,"players":1,"v":)" +
           std::to_string(wire::kProtocolVersion + 1) + "}")};
const std::string kRealAnswer =
    answer(R"({"is":"redgem","name":"real","port":7777,"players":2,)" + kVersionField + "}");

// Answers every search that reached `listener` so far with all of the above. Every one, not just
// the first: the first to arrive may be one a finder of the test before sent as it was closed (the
// system can hand a datagram over a little after it was sent), whose port nobody listens on now.
void answer_with_nonsense(Datagrams& listener) {
  std::string question, from;
  std::uint16_t from_port = 0;
  while (listener.receive(question, from, from_port)) {
    for (const std::string& bad : kNotAnswers) listener.send_to(kLocalhost, from_port, bad);
    listener.send_to(kLocalhost, from_port, kRealAnswer);
  }
}

}  // namespace

TEST_CASE("an idle relay sleeps for as long as it is told when nothing arrives") {
  Meeting meeting;
  // (How long the system then sleeps is its own: what it is asked for is checked, not timed.)
  CHECK(meeting.relay.sleep_seconds(kShortWaitSeconds) == kShortWaitSeconds);
  CHECK(meeting.relay.sleep_seconds(kLongWaitSeconds) == kLongWaitSeconds);
  CHECK_FALSE(meeting.relay.wait(kShortWaitSeconds));  // only the time ended it
}

TEST_CASE("a relay's wait ends as soon as someone connects") {
  Meeting meeting;
  std::string error;
  // The system takes the call for the relay at once, before it is accepted: the relay's own socket
  // then has someone waiting on it, which is what ends a wait (whether the call came before or
  // during it). Nothing here is timed.
  Socket caller = Socket::connect_to(kLocalhost, meeting.relay.port(), error);
  REQUIRE(caller.valid());
  // The call is all there is to end the wait before its time (an idle relay's ends with false):
  // ended by something, it was the call, which the relay then takes.
  CHECK(meeting.relay.wait(kLongWaitSeconds));
  CHECK(meeting.relay.connection_count() == 0);  // not taken before the poll after the wait
  meeting.relay.poll(kRoundSeconds);
  CHECK(meeting.relay.connection_count() == 1);
}

TEST_CASE("a relay's wait ends when a machine it knows says something, or hangs up") {
  Meeting meeting;
  RawMachine machine(meeting);
  REQUIRE(meeting.until([&] { return meeting.relay.connection_count() == 1; }));
  CHECK(meeting.relay.watched().size() == 3);  // what it listens on (TCP and UDP), and the machine's connection
  // Connected and silent: only the time ends the wait.
  CHECK_FALSE(meeting.relay.wait(kShortWaitSeconds));
  std::vector<std::uint8_t> words = wire_frame(R"({"k":"h","r":"new"})");
  REQUIRE(machine.socket.write(words) == IoStatus::Ok);
  CHECK(meeting.relay.wait(kLongWaitSeconds));
  meeting.relay.poll(kRoundSeconds);
  CHECK(meeting.relay.room_count() == 1);
  // What the relay answered has gone out: it sleeps again, until the machine hangs up.
  CHECK_FALSE(meeting.relay.wait(kShortWaitSeconds));
  machine.socket.close();
  CHECK(meeting.relay.wait(kLongWaitSeconds));
  meeting.relay.poll(kRoundSeconds);
  CHECK(meeting.relay.connection_count() == 0);
}

TEST_CASE("a relay with messages still to handle does not sleep on them") {
  Meeting meeting;
  RawMachine opener(meeting), flooder(meeting);
  const std::string code = opener.open_room();
  REQUIRE(flooder.say(R"({"k":"h","r":")" + code + R"("})"));
  CHECK(opener.next_message()["k"] == "j");
  // More messages at once than one poll handles: the rest wait inside the relay, not in a socket.
  std::vector<std::uint8_t> flood;
  const std::vector<std::uint8_t> tiny = wire_frame(R"({"k":"m","n":"x"})");
  for (int i = 0; i < kFloodMessages; ++i) flood.insert(flood.end(), tiny.begin(), tiny.end());
  while (!flood.empty()) REQUIRE(flooder.socket.write(flood) != IoStatus::Closed);
  REQUIRE(meeting.relay.wait(kLongWaitSeconds));  // the flood arrived
  meeting.relay.poll(kRoundSeconds);
  // Its sockets read empty, the relay would sleep the whole wait through (and say false) but for
  // the messages it holds.
  CHECK(meeting.relay.wait(kLongWaitSeconds));
}

TEST_CASE("a wait on no socket at all is a plain sleep, and a wait of no time does not sleep") {
  redgem::test::FakeClock clock;
  CHECK_FALSE(Socket::wait({}, kQuarterSecond, clock));
  CHECK(clock.sleeps() == 1);
  CHECK(clock.slept() == doctest::Approx(kQuarterSecond));
  const Socket closed;
  CHECK_FALSE(Socket::wait({{&closed, true}, {nullptr, false}}, 0.0f, clock));
  CHECK_FALSE(Socket::wait({}, -1.0f, clock));
  CHECK(clock.sleeps() == 1);  // neither of those slept
  Meeting meeting;
  CHECK_FALSE(meeting.relay.wait(0.0f));
  CHECK_FALSE(meeting.relay.wait(-1.0f));  // (never "for ever")
}

TEST_CASE("a wait is asked of the system in whole milliseconds, rounded up, never negative, never endless") {
  CHECK(wait_milliseconds(kQuarterSecond) == kQuarterSecondMs);
  CHECK(wait_milliseconds(kSliver) == 1);  // a short wait still sleeps
  CHECK(wait_milliseconds(0.0f) == 0);
  CHECK(wait_milliseconds(-1.0f) == 0);  // which the system would read as "for ever"
  CHECK(wait_milliseconds(std::numeric_limits<float>::quiet_NaN()) == 0);
  const auto longest = static_cast<int>(kLongestWaitSeconds * kMillisecondsPerSecond);
  CHECK(wait_milliseconds(std::numeric_limits<float>::infinity()) == longest);
}

TEST_CASE("the relay program's turns sleep until there is work, then do it") {
  Meeting meeting;
  std::atomic<bool> stopped{false};
  std::atomic<int> woken_turns{0};
  std::promise<bool> first_turn;
  // (Only this thread touches the relay while it runs.)
  std::thread program([&] {
    first_turn.set_value(serve_relay_once(meeting.relay, kRoundSeconds));
    while (!stopped) woken_turns += serve_relay_once(meeting.relay, kRoundSeconds) ? 1 : 0;
  });
  // With nobody there, only the wake time ends a turn. The program is then asleep in its next
  // turn, before anyone calls: what wakes it is what arrives.
  std::future<bool> first = first_turn.get_future();
  REQUIRE(first.wait_for(kGuard) == std::future_status::ready);
  CHECK_FALSE(first.get());
  NetworkSession opener;
  std::string error;
  REQUIRE_MESSAGE(opener.host_room(kLocalhost, meeting.relay.port(), error), error);
  for (int round = 0; round < kMaxRounds && opener.state() != NetworkSession::State::Online; ++round) {
    opener.poll(kRoundSeconds);
    redgem::test::wait_for_sockets({opener.watched()});
  }
  stopped = true;
  program.join();
  CHECK(opener.state() == NetworkSession::State::Online);
  // Turns whose sleeps only the wake time ended would count none: arrivals ended them.
  CHECK(woken_turns > 0);
  CHECK(meeting.relay.room_count() == 1);
}

TEST_CASE("a room's code is letters easy to read aloud, and no two rooms get the same") {
  std::set<std::string> codes;
  for (int i = 0; i < kManyCodes; ++i) {
    const std::string code = random_room_code();
    CHECK(code.size() == kRoomCodeLetters);
    CHECK(code.find_first_not_of(kCodeLetters) == std::string::npos);
    codes.insert(code);
  }
  CHECK(codes.size() == kManyCodes);
}

TEST_CASE("a flood of tiny messages through a relay is passed on a poll's worth at a time") {
  Meeting meeting;
  RawMachine opener(meeting), flooder(meeting);
  const std::string code = opener.open_room();
  REQUIRE(flooder.say(R"({"k":"h","r":")" + code + R"("})"));
  CHECK(opener.next_message()["k"] == "j");
  std::vector<std::uint8_t> flood;
  const std::vector<std::uint8_t> tiny = wire_frame(R"({"k":"m","n":"x"})");
  for (int i = 0; i < kFloodMessages; ++i) flood.insert(flood.end(), tiny.begin(), tiny.end());
  std::vector<std::uint8_t> unsent = flood;
  while (!unsent.empty()) REQUIRE(flooder.socket.write(unsent) != IoStatus::Closed);
  REQUIRE(meeting.relay.wait(kLongWaitSeconds));  // the flood arrived
  meeting.relay.poll(kRoundSeconds);
  REQUIRE(Socket::wait({{&opener.socket, false}}, kLongWaitSeconds));  // and what was passed on
  // (The one poll's worth may reach the opener in pieces; the relay is not polled again meanwhile.)
  int passed_on = 0;
  do {
    opener.listen();
    while (opener.heard.next()) ++passed_on;
  } while (passed_on < kMaxMessagesPerPoll && Socket::wait({{&opener.socket, false}}, kShortWaitSeconds));
  CHECK(passed_on == kMaxMessagesPerPoll);
  // The rest comes with the next polls: nothing is lost.
  REQUIRE(meeting.until([&] {
    opener.listen();
    while (opener.heard.next()) ++passed_on;
    return passed_on == kFloodMessages;
  }));
}

TEST_CASE("a machine that sends more than any game would is let go by the relay") {
  Meeting meeting;
  RawMachine flooder(meeting);
  flooder.open_room();
  REQUIRE(meeting.relay.room_count() == 1);
  const std::string long_text = R"({"k":"i","d":")" + std::string(kLongTextBytes, 'a') + R"("})";
  for (int i = 0; i < kLongTexts; ++i) flooder.say(long_text);
  REQUIRE(meeting.until([&meeting] { return meeting.relay.connection_count() == 0; }));
  CHECK(meeting.relay.room_count() == 0);
}

// Each message is work for the relay whatever its size: tiny ones, far more than a game sends,
// are a flood too, though their bytes alone are well within what a machine may send.
TEST_CASE("a machine that sends far more tiny messages than any game would is let go by the relay") {
  constexpr int kTinyFlood = 80000;  // ~1.7 MB of bytes; with what each message costs, past the burst
  Meeting meeting;
  RawMachine opener(meeting), flooder(meeting);
  const std::string code = opener.open_room();
  REQUIRE(flooder.say(R"({"k":"h","r":")" + code + R"("})"));
  CHECK(opener.next_message()["k"] == "j");
  std::vector<std::uint8_t> unsent;
  const std::vector<std::uint8_t> tiny = wire_frame(R"({"k":"m","n":"x"})");
  for (int i = 0; i < kTinyFlood; ++i) unsent.insert(unsent.end(), tiny.begin(), tiny.end());
  const auto flooding = [&] { return !unsent.empty() && meeting.relay.connection_count() == 2; };
  while (flooding() && flooder.socket.write(unsent) != IoStatus::Closed) meeting.relay.poll(kRoundSeconds);
  REQUIRE(meeting.until([&meeting] { return meeting.relay.connection_count() == 1; }));
  CHECK(meeting.relay.room_count() == 1);  // the opener plays on
}

TEST_CASE("a relay holding more than it may lets go of the newest machine with much waiting") {
  Meeting meeting(kSmallBudget);
  std::vector<std::uint8_t> half_sent(std::begin(kLongAnnounced), std::end(kLongAnnounced));
  half_sent.resize(kLengthBytes + kHalfSentBytes, 'a');
  RawMachine modest(meeting), first(meeting);
  modest.open_room();
  REQUIRE(first.send(half_sent));
  for (int round = 0; round < kSettleRounds; ++round) meeting.relay.poll(kRoundSeconds);
  CHECK(meeting.relay.connection_count() == 2);  // within what the relay may hold
  RawMachine second(meeting);
  second.send(half_sent);
  REQUIRE(meeting.until([&second] { return second.listen() == IoStatus::Closed; }));
  CHECK(meeting.relay.connection_count() == 2);
  CHECK(first.listen() == IoStatus::WouldBlock);   // whoever was there before stays ...
  CHECK(modest.listen() == IoStatus::WouldBlock);  // ... and so does whoever holds little
  CHECK(meeting.relay.room_count() == 1);
}

TEST_CASE("a room on a relay has a code, and whoever opened it is the game's host") {
  RoomOfThree room;
  CHECK(room.opener.room().size() == kRoomCodeLetters);
  CHECK(room.second.room() == room.opener.room());
  CHECK(room.opener.hosting());
  CHECK(room.opener.id() == kHostId);
  CHECK_FALSE(room.second.hosting());
  CHECK(room.second.id() == kFirstGuestId);
  CHECK(room.third.id() == kFirstGuestId + 1);
  CHECK(room.opener.peers() == std::vector<int>{kFirstGuestId, kFirstGuestId + 1});
  CHECK(room.third.peers() == std::vector<int>{kHostId, kFirstGuestId});
  CHECK(room.meeting.relay.room_count() == 1);
  CHECK(room.meeting.count(RoomOfThree::kOpenerSeat, NetworkEvent::Kind::Connected) == 1);
  CHECK(room.meeting.count(RoomOfThree::kOpenerSeat, NetworkEvent::Kind::PeerJoined) == 2);
}

TEST_CASE("messages in a room reach everyone else, or the one they are for, with who sent them") {
  RoomOfThree room;
  CHECK(room.opener.send("start", {{"level", 2}}));
  CHECK(room.second.send("whisper", "psst", kFirstGuestId + 1));
  CHECK(room.third.send("report", 7, kHostId));
  REQUIRE(room.meeting.until([&room] {
    return room.meeting.count(RoomOfThree::kOpenerSeat, NetworkEvent::Kind::Message) == 1 &&
           room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message) == 1 &&
           room.meeting.count(RoomOfThree::kThirdSeat, NetworkEvent::Kind::Message) == 2;
  }));
  CHECK(room.meeting.last(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message)->name == "start");
  CHECK(room.meeting.last(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message)->peer == kHostId);
  CHECK(room.meeting.last(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message)->data["level"] == 2);
  CHECK(room.meeting.last(RoomOfThree::kOpenerSeat, NetworkEvent::Kind::Message)->name == "report");
  CHECK(room.meeting.last(RoomOfThree::kOpenerSeat, NetworkEvent::Kind::Message)->peer == kFirstGuestId + 1);
}

TEST_CASE("rooms are apart from each other") {
  RoomOfThree room;
  NetworkSession elsewhere;
  room.meeting.seat(elsewhere);
  std::string error;
  REQUIRE(elsewhere.host_room(kLocalhost, room.meeting.relay.port(), error));
  REQUIRE(room.meeting.until([&elsewhere] { return elsewhere.state() == NetworkSession::State::Online; }));
  CHECK(elsewhere.room() != room.opener.room());
  CHECK(room.meeting.relay.room_count() == 2);
  room.opener.send("ours", 1);
  REQUIRE(room.meeting.until(
      [&room] { return room.meeting.count(RoomOfThree::kThirdSeat, NetworkEvent::Kind::Message) == 1; }));
  CHECK(room.meeting.count(3, NetworkEvent::Kind::Message) == 0);
  CHECK(elsewhere.peers().empty());
}

TEST_CASE("a guest leaving a room is told to the others; the opener leaving elects a new host") {
  RoomOfThree room;
  room.third.leave();
  REQUIRE(room.meeting.until([&room] {
    return room.meeting.count(RoomOfThree::kOpenerSeat, NetworkEvent::Kind::PeerLeft) == 1 &&
           room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::PeerLeft) == 1;
  }));
  CHECK(room.opener.peers() == std::vector<int>{kFirstGuestId});
  room.opener.leave();
  REQUIRE(room.meeting.until(
      [&room] { return room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::HostChanged) == 1; }));
  CHECK(room.second.state() == NetworkSession::State::Online);
  CHECK(room.second.hosting());
  CHECK(room.second.id() == kHostId);
  CHECK(room.second.peers().empty());
  CHECK(room.meeting.last(RoomOfThree::kSecondSeat, NetworkEvent::Kind::HostChanged)->peer == kFirstGuestId);
  CHECK(room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Disconnected) == 0);
  CHECK(room.meeting.relay.room_count() == 1);
  room.second.leave();
  REQUIRE(room.meeting.until([&room] { return room.meeting.relay.room_count() == 0; }));
  CHECK(room.meeting.relay.connection_count() == 0);
}

TEST_CASE("a wrong code, a relay that is not there, and strangers get nowhere") {
  Meeting meeting;
  NetworkSession guest;
  meeting.seat(guest);
  std::string error;
  REQUIRE(guest.join_room(kLocalhost, meeting.relay.port(), "ZZZZ", error));
  REQUIRE(meeting.until([&meeting] { return meeting.count(0, NetworkEvent::Kind::Failed) == 1; }));
  CHECK(guest.state() == NetworkSession::State::Offline);
  CHECK(guest.room().empty());
  CHECK_FALSE(guest.join_room(kLocalhost, meeting.relay.port(), "", error));

  // A machine that connects and says nothing, or nonsense, is let go.
  Socket silent = Socket::connect_to(kLocalhost, meeting.relay.port(), error);
  Socket rude = Socket::connect_to(kLocalhost, meeting.relay.port(), error);
  REQUIRE(meeting.until([&meeting] { return meeting.relay.connection_count() == 2; }));
  std::vector<std::uint8_t> nonsense = wire_frame(R"({"k":"m","n":"hit"})");  // a message before entering a room
  REQUIRE(meeting.until([&] { return rude.write(nonsense) == IoStatus::Ok; }));
  REQUIRE(meeting.until([&meeting] { return meeting.relay.connection_count() == 1; }));
  meeting.relay.poll(kPastJoinTimeout);
  CHECK(meeting.relay.connection_count() == 0);
  CHECK(meeting.relay.room_count() == 0);
}

TEST_CASE("a guest cannot pass for someone else in a room") {
  RoomOfThree room;
  // What the session will not do, a raw connection can try: claim to be the host.
  std::string error;
  Socket liar = Socket::connect_to(kLocalhost, room.meeting.relay.port(), error);
  std::vector<std::uint8_t> hello = wire_frame(std::string(R"({"k":"h","r":")") + room.opener.room() + R"("})");
  std::vector<std::uint8_t> lie = wire_frame(R"({"k":"m","n":"order","f":1,"d":"obey"})");
  REQUIRE(room.meeting.until([&] { return liar.write(hello) == IoStatus::Ok; }));
  REQUIRE(room.meeting.until([&room] { return room.opener.peers().size() == 3; }));
  REQUIRE(room.meeting.until([&] { return liar.write(lie) == IoStatus::Ok; }));
  REQUIRE(room.meeting.until(
      [&room] { return room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message) == 1; }));
  CHECK(room.meeting.last(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message)->peer == kFirstGuestId + 2);
}

TEST_CASE("a wait on datagrams ends when one arrives; only the time ends it when none does") {
  std::string error;
  Datagrams sender = Datagrams::open_on(0, error);
  Datagrams receiver = Datagrams::open_on(0, error);
  REQUIRE_MESSAGE(receiver.valid(), error);
  CHECK_FALSE(Datagrams::wait({&receiver}, kShortWaitSeconds));
  REQUIRE(sender.send_to(kLocalhost, receiver.local_port(), "hello"));
  CHECK(Datagrams::wait({&receiver, &sender}, kLongWaitSeconds));
  receiver.close();
  CHECK_FALSE(Datagrams::wait({&receiver}, kSliver));  // (a closed one is not watched)
}

TEST_CASE("games on the local network are found without typing an address") {
  LanDiscovery host, finder;
  REQUIRE(host.announce("Friday night", kGamePort, kTestDiscoveryPort));
  host.set_players(3);
  CHECK(finder.games().empty());
  REQUIRE(finder.search(kTestDiscoveryPort));
  bool found = false;
  for (int round = 0; round < kMaxRounds && !found; ++round) {
    host.update(kRoundSeconds);
    finder.update(kRoundSeconds);
    found = !finder.games().empty();
    wait_for_datagrams({&host, &finder});
  }
  REQUIRE(found);
  for (int round = 0; round < kSettleRounds; ++round) {  // time for its second answer to arrive too
    host.update(kRoundSeconds);
    finder.update(kRoundSeconds);
    wait_for_datagrams({&host, &finder});
  }
  REQUIRE(finder.games().size() == 1);  // once, though it answers as this machine and by its address
  const NearbyGame& game = finder.games().front();
  CHECK(game.name == "Friday night");
  CHECK(game.port == kGamePort);
  CHECK(game.players == 3);
  CHECK_FALSE(game.address.empty());

  // A game that stops answering is forgotten.
  host.stop_announcing();
  finder.update(kPastForgetting);
  CHECK(finder.games().empty());
  finder.stop_searching();
  CHECK_FALSE(finder.searching());
}

TEST_CASE("what is not an answer to a search is ignored") {
  redgem::test::LogCapture log;
  std::string error;
  Datagrams listener = Datagrams::open_on(kTestDiscoveryPort, error);
  REQUIRE(listener.valid());
  {  // a search from a finder that is gone by now, the first to arrive
    Datagrams gone = Datagrams::open_on(0, error);
    REQUIRE(gone.send_to(kLocalhost, kTestDiscoveryPort, kSearchQuestion));
  }
  LanDiscovery finder;
  REQUIRE(finder.search(kTestDiscoveryPort));
  bool found = false;
  for (int round = 0; round < kMaxRounds && !found; ++round) {
    finder.update(kRoundSeconds);
    found = !finder.games().empty();
    answer_with_nonsense(listener);
    std::vector<const Datagrams*> watched = finder.watched();
    watched.push_back(&listener);
    Datagrams::wait(watched, redgem::test::kSocketPatience);
  }
  REQUIRE(found);
  REQUIRE(finder.games().size() == 1);
  CHECK(finder.games().front().name == "real");
  CHECK(finder.games().front().protocol == wire::kProtocolVersion);
  // The game of another version is not listed (it could not be joined): the log says why.
  CHECK(log.contains("\"newer\""));
  CHECK(log.contains(wire::protocol_mismatch(wire::kProtocolVersion + 1)));
}

TEST_CASE("guessing room codes gets an address kept out for a while") {
  RoomOfThree room;
  std::string error;
  for (int guess = 0; guess < kTooManyGuesses; ++guess) {
    NetworkSession guesser;
    room.meeting.seat(guesser);
    const std::size_t seat = room.meeting.sessions.size() - 1;
    REQUIRE(guesser.join_room(kLocalhost, room.meeting.relay.port(), "WRONG" + std::to_string(guess), error));
    REQUIRE(room.meeting.until([&] { return room.meeting.count(seat, NetworkEvent::Kind::Failed) == 1; }));
    room.meeting.sessions.pop_back();
    room.meeting.events.pop_back();
  }
  // Even the right code no longer works from there ...
  NetworkSession late;
  room.meeting.seat(late);
  REQUIRE(late.join_room(kLocalhost, room.meeting.relay.port(), room.opener.room(), error));
  REQUIRE(room.meeting.until([&room] { return room.meeting.count(3, NetworkEvent::Kind::Failed) == 1; }));
  // ... while those already in the room play on, and after a while the address is let back in.
  CHECK(room.opener.send("still here", 1));
  REQUIRE(room.meeting.until(
      [&room] { return room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message) == 1; }));
  for (float waited = 0.0f; waited < kPastKeptOut; waited += kQuietStep) {
    room.meeting.relay.poll(kQuietStep);
    for (NetworkSession* session : room.meeting.sessions) session->poll(kQuietStep);
    room.meeting.wait_for_sockets();
  }
  REQUIRE(late.join_room(kLocalhost, room.meeting.relay.port(), room.opener.room(), error));
  REQUIRE(room.meeting.until([&late] { return late.state() == NetworkSession::State::Online; }));
}

TEST_CASE("one address can only open so many rooms") {
  Meeting meeting;
  std::vector<std::unique_ptr<NetworkSession>> openers;
  std::string error;
  for (int i = 0; i < kRoomsPerAddress + 1; ++i) {
    openers.push_back(std::make_unique<NetworkSession>());
    meeting.seat(*openers.back());
    REQUIRE(openers.back()->host_room(kLocalhost, meeting.relay.port(), error));
    REQUIRE(meeting.until([&] { return openers.back()->state() != NetworkSession::State::Connecting; }));
  }
  CHECK(meeting.relay.room_count() == kRoomsPerAddress);
  CHECK(openers.back()->state() == NetworkSession::State::Offline);
  // Closing one makes room for another.
  openers.front()->leave();
  REQUIRE(meeting.until([&meeting] { return meeting.relay.room_count() == kRoomsPerAddress - 1; }));
  REQUIRE(openers.back()->host_room(kLocalhost, meeting.relay.port(), error));
  REQUIRE(meeting.until([&] { return openers.back()->state() == NetworkSession::State::Online; }));
}

TEST_CASE("a relay told how many machines and rooms one address may hold keeps to that") {
  constexpr RelayLimits kSmallLimits{3, 1};
  Meeting meeting(kSmallLimits);
  NetworkSession opener, second_opener, first_guest, second_guest, one_too_many;
  for (NetworkSession* session : {&opener, &second_opener, &first_guest, &second_guest, &one_too_many}) {
    meeting.seat(*session);
  }
  std::string error;
  const auto settled = [](NetworkSession& session) { return session.state() != NetworkSession::State::Connecting; };
  // One room per address: the second one asked for is refused.
  REQUIRE(opener.host_room(kLocalhost, meeting.relay.port(), error));
  REQUIRE(meeting.until([&] { return opener.state() == NetworkSession::State::Online; }));
  REQUIRE(second_opener.host_room(kLocalhost, meeting.relay.port(), error));
  REQUIRE(meeting.until([&] { return settled(second_opener); }));
  CHECK(second_opener.state() == NetworkSession::State::Offline);
  CHECK(meeting.relay.room_count() == 1);
  // Three machines per address: two guests join the opener, a third is hung up on.
  for (NetworkSession* guest : {&first_guest, &second_guest, &one_too_many}) {
    REQUIRE(guest->join_room(kLocalhost, meeting.relay.port(), opener.room(), error));
    REQUIRE(meeting.until([&] { return settled(*guest); }));
  }
  CHECK(first_guest.state() == NetworkSession::State::Online);
  CHECK(second_guest.state() == NetworkSession::State::Online);
  CHECK(one_too_many.state() == NetworkSession::State::Offline);
}

TEST_CASE("a room whose opener goes silent elects its guest as the host") {
  Meeting meeting;
  NetworkSession guest;
  meeting.seat(guest);
  std::string error;
  // An opener that is not a real session: it opens the room and then freezes.
  Socket frozen = Socket::connect_to(kLocalhost, meeting.relay.port(), error);
  std::vector<std::uint8_t> hello = wire_frame(R"({"k":"h","r":"new"})");
  REQUIRE(meeting.until([&] { return frozen.write(hello) == IoStatus::Ok; }));
  REQUIRE(meeting.until([&meeting] { return meeting.relay.room_count() == 1; }));
  std::vector<std::uint8_t> arrived;
  REQUIRE(meeting.until([&] { return frozen.read(arrived, kWelcomeBytes) == IoStatus::Ok; }));
  FrameBuffer reader;
  reader.append(arrived.data(), arrived.size());
  const std::string code = redgem::test::message_in(*reader.next())["r"];
  REQUIRE(guest.join_room(kLocalhost, meeting.relay.port(), code, error));
  REQUIRE(meeting.until([&guest] { return guest.state() == NetworkSession::State::Online; }));

  for (float waited = 0.0f; waited < kSilenceTimeoutSeconds + 3.0f * kQuietStep; waited += kQuietStep) {
    meeting.relay.poll(kQuietStep);
    for (NetworkEvent& event : guest.poll(kQuietStep)) meeting.events[0].push_back(std::move(event));
    meeting.wait_for_sockets();
  }
  REQUIRE(meeting.until([&meeting] { return meeting.count(0, NetworkEvent::Kind::HostChanged) == 1; }));
  CHECK(guest.state() == NetworkSession::State::Online);
  CHECK(guest.hosting());
  CHECK(guest.id() == kHostId);
  CHECK(meeting.count(0, NetworkEvent::Kind::Disconnected) == 0);
  CHECK(meeting.relay.room_count() == 1);
  guest.leave();
  REQUIRE(meeting.until([&meeting] { return meeting.relay.room_count() == 0; }));
  CHECK(meeting.relay.connection_count() == 0);
}

namespace {

// A room's opener and as many guests as it has places for, all from this machine's one address.
// A whole party connects from one address (here, this machine), so the relay takes them all.
constexpr RelayLimits kPartyLimits{kMostConnectionsPerAddress, kDefaultRoomsPerAddress};

struct Party {
  Meeting meeting{kPartyLimits};
  NetworkSession opener;
  std::vector<std::unique_ptr<NetworkSession>> guests;

  explicit Party(int room_size = kDefaultRoomSize, int guests_asking = kPartyGuests) {
    std::string error;
    meeting.seat(opener);
    opener.set_room_size(room_size);
    REQUIRE_MESSAGE(opener.host_room(kLocalhost, meeting.relay.port(), error), error);
    REQUIRE(meeting.until([this] { return opener.state() == NetworkSession::State::Online; }));
    for (int i = 0; i < guests_asking; ++i) {
      guests.push_back(std::make_unique<NetworkSession>());
      meeting.seat(*guests.back());
    }
  }

  // Every guest asks for the room with `code` in the same moment; true once none is still trying.
  bool everyone_tries(const std::string& code) {
    std::string error;
    for (const auto& guest : guests)
      REQUIRE_MESSAGE(guest->join_room(kLocalhost, meeting.relay.port(), code, error), error);
    return meeting.until([this] { return in_state(NetworkSession::State::Connecting) == 0; });
  }

  int in_state(NetworkSession::State state) const {
    int total = 0;
    for (const auto& guest : guests) total += guest->state() == state ? 1 : 0;
    return total;
  }
};

}  // namespace

TEST_CASE("a whole party behind one address joins a room at once, and hears all its host says") {
  Party party;
  REQUIRE(party.everyone_tries(party.opener.room()));
  CHECK(party.in_state(NetworkSession::State::Online) == kPartyGuests);
  REQUIRE(party.meeting.until([&party] { return party.opener.peers().size() == kPartyGuests; }));
  // The host says a lot to everyone in one go: the relay takes it as one machine's talk.
  for (int i = 0; i < kBroadcasts; ++i) CHECK(party.opener.send("level", std::string(kBroadcastBytes, 'x')));
  REQUIRE(party.meeting.until([&party] {
    return party.meeting.count(kPartyGuests, NetworkEvent::Kind::Message) == kBroadcasts &&
           party.meeting.count(1, NetworkEvent::Kind::Message) == kBroadcasts;
  }));
  CHECK(party.in_state(NetworkSession::State::Online) == kPartyGuests);
  CHECK(party.opener.state() == NetworkSession::State::Online);
}

TEST_CASE("a room whose game takes 32 machines seats 31 guests, and turns the next one away") {
  constexpr int kGuests = kMatchRoom - 1;
  Party party(kMatchRoom, kGuests + 1);
  REQUIRE(party.everyone_tries(party.opener.room()));
  CHECK(party.in_state(NetworkSession::State::Online) == kGuests);
  CHECK(party.in_state(NetworkSession::State::Offline) == 1);
  REQUIRE(party.meeting.until([&party] { return party.opener.peers().size() == kGuests; }));
}

TEST_CASE("a room of a game that says nothing takes the default number of machines") {
  Party party(kDefaultRoomSize, kPartyGuests + 1);
  REQUIRE(party.everyone_tries(party.opener.room()));
  CHECK(party.in_state(NetworkSession::State::Online) == kPartyGuests);
  CHECK(party.in_state(NetworkSession::State::Offline) == 1);
}

TEST_CASE("a relay turning a guest away from a full room tells it why: the game is full, and its size") {
  Party party(kMinRoomSize, kMinRoomSize);  // one guest more than it has places for
  REQUIRE(party.everyone_tries(party.opener.room()));
  REQUIRE(party.in_state(NetworkSession::State::Offline) == 1);
  int told = 0;
  for (std::size_t seat = 1; seat <= party.guests.size(); ++seat) {
    const NetworkEvent* failed = party.meeting.last(seat, NetworkEvent::Kind::Failed);
    if (failed == nullptr) continue;
    CHECK(failed->name == "the game is full: no place is left of the 2 it has");
    ++told;
  }
  CHECK(told == 1);
}

TEST_CASE("a whole party getting a room's code wrong, twice, is not kept out for guessing") {
  Party party;
  for (const char* misheard : {"WRONG1", "WRONG2"}) {
    REQUIRE(party.everyone_tries(misheard));
    CHECK(party.in_state(NetworkSession::State::Offline) == kPartyGuests);
  }
  REQUIRE(party.everyone_tries(party.opener.room()));
  CHECK(party.in_state(NetworkSession::State::Online) == kPartyGuests);
}

TEST_CASE("what a machine said before it hung up is passed on to its room, and then it is gone") {
  Meeting meeting;
  RawMachine opener(meeting), talker(meeting);
  const std::string code = opener.open_room();
  REQUIRE(talker.say(R"({"k":"h","r":")" + code + R"("})"));
  CHECK(opener.next_message()["k"] == "j");
  std::vector<std::uint8_t> last_words;
  const std::vector<std::uint8_t> tiny = wire_frame(R"({"k":"m","n":"x"})");
  for (int i = 0; i < kFloodMessages; ++i) last_words.insert(last_words.end(), tiny.begin(), tiny.end());
  while (!last_words.empty()) REQUIRE(talker.socket.write(last_words) != IoStatus::Closed);
  talker.socket.close();
  int passed_on = 0;
  nlohmann::json heard = opener.next_message();
  for (; heard["k"] == "m"; heard = opener.next_message()) ++passed_on;
  CHECK(passed_on == kFloodMessages);  // more than one poll handles: none was lost to the hanging up
  CHECK(heard["k"] == "l");
}

#ifndef _WIN32
namespace {

constexpr rlim_t kFewDescriptors = 64;

// How many of the callers a system had no descriptor for it keeps waiting: one, as Linux does, or
// none, as the Mac does (it hangs up on them).
std::size_t callers_kept_without_descriptors() { return redgem::platform::is_mac() ? 0 : 1; }

// While one of these lives the process can open nothing: no file, and no connection either.
struct NoDescriptorsLeft {
  rlimit before{};
  std::vector<int> taken;

  NoDescriptorsLeft() {
    REQUIRE(getrlimit(RLIMIT_NOFILE, &before) == 0);
    rlimit few = before;
    few.rlim_cur = std::min(before.rlim_cur, kFewDescriptors);
    REQUIRE(setrlimit(RLIMIT_NOFILE, &few) == 0);
    for (int descriptor = dup(STDIN_FILENO); descriptor >= 0; descriptor = dup(STDIN_FILENO)) {
      taken.push_back(descriptor);
    }
  }
  ~NoDescriptorsLeft() {
    for (const int descriptor : taken) ::close(descriptor);
    setrlimit(RLIMIT_NOFILE, &before);
  }
};

}  // namespace

TEST_CASE("a relay that cannot take a newcomer rests before it asks again, instead of never sleeping") {
  Meeting meeting;
  std::string error;
  Socket caller = Socket::connect_to(kLocalhost, meeting.relay.port(), error);
  REQUIRE(meeting.relay.wait(kLongWaitSeconds));  // the caller is there to be taken
  {
    const NoDescriptorsLeft nothing_to_give;
    meeting.relay.poll(kRoundSeconds);
    CHECK(meeting.relay.connection_count() == 0);
    // The caller still waits, and would end every wait at once: the relay rests a moment instead,
    // not watching for callers, and sleeps no longer than that rest.
    CHECK(meeting.relay.sleep_seconds(kLongWaitSeconds) == kAcceptRestSeconds);
    CHECK_FALSE(meeting.relay.wait(kLongWaitSeconds));
  }
  // The rest is not over yet, then it is: the caller is taken, where the system kept it waiting,
  // and so is whoever calls next.
  meeting.relay.poll(kRoundSeconds);
  CHECK(meeting.relay.connection_count() == 0);
  meeting.relay.poll(kAcceptRestSeconds);
  const std::size_t kept = callers_kept_without_descriptors();
  CHECK(meeting.relay.connection_count() == kept);
  const Socket next_caller = Socket::connect_to(kLocalhost, meeting.relay.port(), error);
  CHECK(meeting.until([&] { return meeting.relay.connection_count() == kept + 1; }));
}
#endif

TEST_CASE("a relay turns away a machine of another version of the protocol, saying why") {
  redgem::test::LogCapture log;
  Meeting meeting;
  RawMachine newer(meeting);
  const int next_protocol = wire::kProtocolVersion + 1;
  REQUIRE(newer.say(R"({"k":"h","r":"new","v":)" + std::to_string(next_protocol) + "}"));
  const nlohmann::json refusal = newer.next_message();
  CHECK(refusal[wire::kKind] == wire::kRefused);
  CHECK(refusal[wire::kReason] == wire::protocol_mismatch(next_protocol));
  CHECK(refusal[wire::kVersion] == wire::kProtocolVersion);
  CHECK(meeting.relay.room_count() == 0);
  CHECK(log.contains(wire::protocol_mismatch(next_protocol)));
  // Nor is one whose hello this version could not even read.
  RawMachine odd(meeting);
  REQUIRE(odd.say(R"({"k":"h","r":["new"],"v":)" + std::to_string(next_protocol) + "}"));
  CHECK(odd.next_message()[wire::kReason] == wire::protocol_mismatch(next_protocol));
  // A session of this version gets its room.
  NetworkSession opener;
  meeting.seat(opener);
  std::string error;
  REQUIRE(opener.host_room(kLocalhost, meeting.relay.port(), error));
  REQUIRE(meeting.until([&opener] { return opener.state() == NetworkSession::State::Online; }));
}

namespace {

// A room whose host holds dropped places for `window` seconds, with two guests; the machine
// named by `through_network` (0 the host, 1 the second, 2 the third) reaches the relay through
// a middleman, so its connection can fail for real.
struct HeldRoom {
  Meeting meeting;
  NetworkSession opener, second, third;
  std::unique_ptr<Middleman> network;
  static constexpr std::size_t kOpenerSeat = 0, kSecondSeat = 1, kThirdSeat = 2;
  static constexpr float kWindow = 20.0f;

  HeldRoom(int through_network, float window = kWindow) {
    std::string error;
    meeting.seat(opener);
    meeting.seat(second);
    meeting.seat(third);
    network = std::make_unique<Middleman>(meeting.relay.port());
    REQUIRE(network->valid());
    meeting.middlemen.push_back(network.get());
    const std::uint16_t ports[3] = {meeting.relay.port(), meeting.relay.port(), meeting.relay.port()};
    std::uint16_t port_of[3] = {ports[0], ports[1], ports[2]};
    port_of[through_network] = network->port();
    opener.allow_reconnect(window);
    REQUIRE_MESSAGE(opener.host_room(kLocalhost, port_of[0], error), error);
    REQUIRE(meeting.until([this] { return opener.state() == NetworkSession::State::Online; }));
    REQUIRE_MESSAGE(second.join_room(kLocalhost, port_of[1], opener.room(), error), error);
    REQUIRE(meeting.until([this] { return second.state() == NetworkSession::State::Online; }));
    REQUIRE_MESSAGE(third.join_room(kLocalhost, port_of[2], opener.room(), error), error);
    REQUIRE(
        meeting.until([this] { return third.state() == NetworkSession::State::Online && opener.peers().size() == 2; }));
  }

  // The middleman's connection fails, and stays out of reach until let through again.
  void drop() {
    network->block(true);
    network->cut();
  }
  void let_through() { network->block(false); }
  int count(std::size_t seat, NetworkEvent::Kind kind) const { return meeting.count(seat, kind); }
};

// The poses of object `key` a machine heard, in order.
std::vector<NetworkEvent> poses_heard(const Meeting& meeting, std::size_t seat, const char* key) {
  std::vector<NetworkEvent> poses;
  for (const NetworkEvent& event : meeting.events[seat]) {
    const bool is_pose = event.kind == NetworkEvent::Kind::Message && event.name == kPoseMessageName;
    if (is_pose && event.data[0] == key) poses.push_back(event);
  }
  return poses;
}

float heard_at_x(const std::vector<NetworkEvent>& poses) { return poses.back().data[1][0].get<float>(); }

// Rounds enough for anything on its way to arrive, when a test checks that nothing does.
void settle_down(Meeting& meeting) {
  int rounds = 0;
  meeting.until([&rounds] { return ++rounds == kSettleRounds; });
}

}  // namespace

TEST_CASE("when a room's host leaves, the longest-standing guest hosts and the game goes on") {
  RoomOfThree room;
  CHECK(room.opener.send("score", 3));
  REQUIRE(room.meeting.until(
      [&room] { return room.meeting.count(RoomOfThree::kThirdSeat, NetworkEvent::Kind::Message) == 1; }));
  room.opener.leave();
  REQUIRE(room.meeting.until([&room] {
    return room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::HostChanged) == 1 &&
           room.meeting.count(RoomOfThree::kThirdSeat, NetworkEvent::Kind::HostChanged) == 1;
  }));
  CHECK(room.second.hosting());
  CHECK(room.second.id() == kHostId);
  CHECK(room.second.peers() == std::vector<int>{kFirstGuestId + 1});
  CHECK(room.third.peers() == std::vector<int>{kHostId});
  CHECK(room.meeting.last(RoomOfThree::kThirdSeat, NetworkEvent::Kind::HostChanged)->peer == kFirstGuestId);
  CHECK(room.meeting.count(RoomOfThree::kThirdSeat, NetworkEvent::Kind::PeerLeft) == 0);
  CHECK(room.meeting.relay.room_count() == 1);
  // The new host speaks as the host, and is spoken to as the host.
  CHECK(room.second.send("score", 4));
  CHECK(room.third.send("report", 7, kHostId));
  REQUIRE(room.meeting.until([&room] {
    return room.meeting.count(RoomOfThree::kThirdSeat, NetworkEvent::Kind::Message) == 2 &&
           room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::Message) == 2;
  }));
  CHECK(room.meeting.last(RoomOfThree::kThirdSeat, NetworkEvent::Kind::Message)->peer == kHostId);
  CHECK(room.meeting.last(RoomOfThree::kThirdSeat, NetworkEvent::Kind::Message)->data == 4);
  // And the room still takes newcomers, under the code it always had.
  NetworkSession newcomer;
  room.meeting.seat(newcomer);
  std::string error;
  REQUIRE_MESSAGE(newcomer.join_room(kLocalhost, room.meeting.relay.port(), room.second.room(), error), error);
  REQUIRE(room.meeting.until([&newcomer] { return newcomer.state() == NetworkSession::State::Online; }));
  CHECK(newcomer.id() == kFirstGuestId);
  CHECK(newcomer.peers() == std::vector<int>{kHostId, kFirstGuestId + 1});
}

TEST_CASE("a guest whose connection drops in a room gets its place and id back within the window") {
  HeldRoom room(1);
  room.drop();
  REQUIRE(room.meeting.until([&room] {
    return room.second.state() == NetworkSession::State::Reconnecting &&
           room.count(HeldRoom::kOpenerSeat, NetworkEvent::Kind::Reconnecting) == 1 &&
           room.count(HeldRoom::kThirdSeat, NetworkEvent::Kind::Reconnecting) == 1;
  }));
  CHECK(room.meeting.last(HeldRoom::kOpenerSeat, NetworkEvent::Kind::Reconnecting)->peer == kFirstGuestId);
  CHECK(room.opener.peers() == std::vector<int>{kFirstGuestId, kFirstGuestId + 1});
  CHECK(room.count(HeldRoom::kOpenerSeat, NetworkEvent::Kind::PeerLeft) == 0);
  room.let_through();
  REQUIRE(room.meeting.until([&room] { return room.second.state() == NetworkSession::State::Online; }));
  REQUIRE(room.meeting.until([&room] {
    return room.count(HeldRoom::kOpenerSeat, NetworkEvent::Kind::Reconnected) == 1 &&
           room.count(HeldRoom::kThirdSeat, NetworkEvent::Kind::Reconnected) == 1;
  }));
  CHECK(room.second.id() == kFirstGuestId);
  CHECK(room.second.peers() == std::vector<int>{kHostId, kFirstGuestId + 1});
  CHECK(room.count(HeldRoom::kOpenerSeat, NetworkEvent::Kind::PeerLeft) == 0);
  CHECK(room.second.send("again", 1));
  REQUIRE(room.meeting.until([&room] { return room.count(HeldRoom::kThirdSeat, NetworkEvent::Kind::Message) == 1; }));
  CHECK(room.meeting.last(HeldRoom::kThirdSeat, NetworkEvent::Kind::Message)->peer == kFirstGuestId);
}

TEST_CASE("a guest that does not get back into a room within the window is heard to leave") {
  HeldRoom room(1, 2.0f);
  room.drop();
  REQUIRE(room.meeting.until([&room] {
    return room.second.state() == NetworkSession::State::Reconnecting &&
           room.count(HeldRoom::kOpenerSeat, NetworkEvent::Kind::Reconnecting) == 1;
  }));
  room.meeting.advance_relay(3.0f);
  REQUIRE(room.meeting.until([&room] {
    return room.count(HeldRoom::kOpenerSeat, NetworkEvent::Kind::PeerLeft) == 1 &&
           room.count(HeldRoom::kThirdSeat, NetworkEvent::Kind::PeerLeft) == 1;
  }));
  CHECK(room.opener.peers() == std::vector<int>{kFirstGuestId + 1});
  // Its place is free again: a newcomer takes the id.
  NetworkSession newcomer;
  room.meeting.seat(newcomer);
  std::string error;
  REQUIRE_MESSAGE(newcomer.join_room(kLocalhost, room.meeting.relay.port(), room.opener.room(), error), error);
  REQUIRE(room.meeting.until([&newcomer] { return newcomer.state() == NetworkSession::State::Online; }));
  CHECK(newcomer.id() == kFirstGuestId);
}

TEST_CASE("a room's host that drops is waited for, and hosts again when it gets back in time") {
  HeldRoom room(0);
  room.drop();
  REQUIRE(room.meeting.until([&room] {
    return room.opener.state() == NetworkSession::State::Reconnecting &&
           room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::Reconnecting) == 1 &&
           room.count(HeldRoom::kThirdSeat, NetworkEvent::Kind::Reconnecting) == 1;
  }));
  CHECK(room.meeting.last(HeldRoom::kSecondSeat, NetworkEvent::Kind::Reconnecting)->peer == kHostId);
  CHECK(room.second.peers() == std::vector<int>{kHostId, kFirstGuestId + 1});
  CHECK(room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::HostChanged) == 0);
  room.let_through();
  REQUIRE(room.meeting.until([&room] { return room.opener.state() == NetworkSession::State::Online; }));
  REQUIRE(room.meeting.until([&room] {
    return room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::Reconnected) == 1 &&
           room.count(HeldRoom::kThirdSeat, NetworkEvent::Kind::Reconnected) == 1;
  }));
  CHECK(room.opener.hosting());
  CHECK(room.opener.id() == kHostId);
  CHECK(room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::HostChanged) == 0);
}

TEST_CASE("a room's host that does not get back within the window is replaced, and cannot return") {
  HeldRoom room(0, 2.0f);
  room.drop();
  REQUIRE(room.meeting.until([&room] {
    return room.opener.state() == NetworkSession::State::Reconnecting &&
           room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::Reconnecting) == 1;
  }));
  room.meeting.advance_relay(3.0f);
  REQUIRE(room.meeting.until([&room] {
    return room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::HostChanged) == 1 &&
           room.count(HeldRoom::kThirdSeat, NetworkEvent::Kind::HostChanged) == 1;
  }));
  CHECK(room.second.hosting());
  CHECK(room.second.id() == kHostId);
  CHECK(room.third.peers() == std::vector<int>{kHostId});
  // The old host calling again finds no place held for it.
  room.let_through();
  REQUIRE(room.meeting.until([&room] { return room.count(HeldRoom::kOpenerSeat, NetworkEvent::Kind::Lost) == 1; }));
  CHECK(room.opener.state() == NetworkSession::State::Offline);
  CHECK(room.second.state() == NetworkSession::State::Online);
}

TEST_CASE("a guarded room stays guarded under its new host, who decides on newcomers") {
  Meeting meeting;
  NetworkSession opener, second, third, newcomer;
  meeting.seat(opener);
  meeting.seat(second);
  meeting.seat(third);
  meeting.seat(newcomer);
  std::string error;
  opener.require_approval(true);
  REQUIRE_MESSAGE(opener.host_room(kLocalhost, meeting.relay.port(), error), error);
  REQUIRE(meeting.until([&opener] { return opener.state() == NetworkSession::State::Online; }));
  int expected = kFirstGuestId;
  for (NetworkSession* guest : {&second, &third}) {
    REQUIRE_MESSAGE(guest->join_room(kLocalhost, meeting.relay.port(), opener.room(), error), error);
    REQUIRE(meeting.until([&] {
      const NetworkEvent* asking = meeting.last(0, NetworkEvent::Kind::Approval);
      return asking != nullptr && asking->peer == expected;
    }));
    ++expected;
    REQUIRE(opener.decide(meeting.last(0, NetworkEvent::Kind::Approval)->ticket, true));
    REQUIRE(meeting.until([guest] { return guest->state() == NetworkSession::State::Online; }));
  }
  opener.leave();
  REQUIRE(meeting.until([&] { return meeting.count(1, NetworkEvent::Kind::HostChanged) == 1; }));
  CHECK(second.hosting());
  REQUIRE_MESSAGE(newcomer.join_room(kLocalhost, meeting.relay.port(), second.room(), error), error);
  REQUIRE(meeting.until([&] { return meeting.count(1, NetworkEvent::Kind::Approval) == 1; }));
  CHECK(newcomer.state() == NetworkSession::State::Connecting);
  REQUIRE(second.decide(meeting.last(1, NetworkEvent::Kind::Approval)->ticket, true));
  REQUIRE(meeting.until([&newcomer] { return newcomer.state() == NetworkSession::State::Online; }));
  CHECK(newcomer.peers() == std::vector<int>{kHostId, kFirstGuestId + 1});
}

TEST_CASE("in a room with an interest radius, the relay tells a machine only of the objects near its own") {
  RoomOfThree room(10.0f, false);
  const redgem::Quat facing = redgem::Quat::identity();
  const auto heard = [&room](std::size_t seat, const char* key) { return poses_heard(room.meeting, seat, key); };
  const auto settle = [&room] { settle_down(room.meeting); };
  // The opener's hero and the second guest's are near each other, the third guest's far away.
  REQUIRE(room.opener.send_pose("hero-1", {0.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.second.send_pose("hero-2", {5.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.third.send_pose("hero-3", {100.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] {
    return heard(RoomOfThree::kOpenerSeat, "hero-2").size() == 1 &&
           heard(RoomOfThree::kOpenerSeat, "hero-3").size() == 1 &&
           heard(RoomOfThree::kSecondSeat, "hero-1").size() == 1;
  }));
  settle();
  const std::size_t third_heard = heard(RoomOfThree::kThirdSeat, "hero-2").size();
  // The second guest moves a little: the opener hears it, the far guest does not.
  REQUIRE(room.second.send_pose("hero-2", {6.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kOpenerSeat, "hero-2").size() == 2; }));
  settle();
  CHECK(heard(RoomOfThree::kThirdSeat, "hero-2").size() == third_heard);
  // The third guest comes near: the next pose of the second guest's hero reaches it whole,
  // where the hero is, though the hero only said what changed.
  REQUIRE(room.third.send_pose("hero-3", {8.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kOpenerSeat, "hero-3").size() == 2; }));
  REQUIRE(room.second.send_pose("hero-2", {7.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kThirdSeat, "hero-2").size() == third_heard + 1; }));
  CHECK(heard(RoomOfThree::kThirdSeat, "hero-2").back().data[1][0].get<float>() == doctest::Approx(7.0f));
  // The opener turns the radius off: every pose goes to every machine again.
  room.opener.set_interest_radius(0.0f);
  settle();
  REQUIRE(room.third.send_pose("hero-3", {100.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kOpenerSeat, "hero-3").size() == 3; }));
  REQUIRE(room.second.send_pose("hero-2", {8.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kThirdSeat, "hero-2").size() == third_heard + 2; }));
}

TEST_CASE("a room keeps its interest radius under its new host, whose objects are the host's from there") {
  constexpr float kRadius = 10.0f;
  RoomOfThree room(kRadius, false);
  const redgem::Quat facing = redgem::Quat::identity();
  const auto heard = [&room](std::size_t seat, const char* key) { return poses_heard(room.meeting, seat, key); };
  // The two guests are far apart, and the relay knows it before the host leaves.
  REQUIRE(room.second.send_pose("hero-2", {0.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.third.send_pose("hero-3", {100.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] {
    return heard(RoomOfThree::kOpenerSeat, "hero-2").size() == 1 &&
           heard(RoomOfThree::kOpenerSeat, "hero-3").size() == 1;
  }));
  room.opener.leave();
  REQUIRE(room.meeting.until([&room] {
    return room.meeting.count(RoomOfThree::kSecondSeat, NetworkEvent::Kind::HostChanged) == 1 &&
           room.meeting.count(RoomOfThree::kThirdSeat, NetworkEvent::Kind::HostChanged) == 1;
  }));
  CHECK(room.second.interest_radius() == doctest::Approx(kRadius));
  // The new host hears the far guest, as a host does; the guest does not hear the host's object.
  const std::size_t host_heard = heard(RoomOfThree::kSecondSeat, "hero-3").size();
  REQUIRE(room.third.send_pose("hero-3", {101.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kSecondSeat, "hero-3").size() == host_heard + 1; }));
  const std::size_t guest_heard = heard(RoomOfThree::kThirdSeat, "hero-2").size();
  REQUIRE(room.second.send_pose("hero-2", {1.0f, 0.0f, 0.0f}, facing));
  settle_down(room.meeting);
  CHECK(heard(RoomOfThree::kThirdSeat, "hero-2").size() == guest_heard);
  // It comes near: the host's object reaches it where it is, though it said only what changed.
  REQUIRE(room.third.send_pose("hero-3", {5.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kSecondSeat, "hero-3").size() == host_heard + 2; }));
  REQUIRE(room.second.send_pose("hero-2", {2.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(RoomOfThree::kThirdSeat, "hero-2").size() == guest_heard + 1; }));
  CHECK(heard_at_x(heard(RoomOfThree::kThirdSeat, "hero-2")) == doctest::Approx(2.0f));
}

TEST_CASE("an interest radius set in an open room leaves the held places be, and a guest back hears what is near") {
  constexpr float kRadius = 10.0f;
  constexpr float kWithinWindow = 15.0f;  // longer than the radius is far: neither number is the other
  HeldRoom room(2);
  const redgem::Quat facing = redgem::Quat::identity();
  const auto heard = [&room](std::size_t seat, const char* key) { return poses_heard(room.meeting, seat, key); };
  room.opener.set_interest_radius(kRadius);
  REQUIRE(room.second.send_pose("hero-2", {5.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.third.send_pose("hero-3", {0.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] {
    return heard(HeldRoom::kThirdSeat, "hero-2").size() == 1 && heard(HeldRoom::kSecondSeat, "hero-3").size() == 1;
  }));
  room.drop();
  REQUIRE(
      room.meeting.until([&room] { return room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::Reconnecting) == 1; }));
  room.meeting.advance_relay(kWithinWindow);
  settle_down(room.meeting);
  CHECK(room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::PeerLeft) == 0);
  room.let_through();
  REQUIRE(room.meeting.until([&room] {
    return room.third.state() == NetworkSession::State::Online &&
           room.count(HeldRoom::kSecondSeat, NetworkEvent::Kind::Reconnected) == 1;
  }));
  REQUIRE(room.third.send_pose("hero-3", {1.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(HeldRoom::kSecondSeat, "hero-3").size() == 2; }));
  REQUIRE(room.second.send_pose("hero-2", {6.0f, 0.0f, 0.0f}, facing));
  REQUIRE(room.meeting.until([&] { return heard(HeldRoom::kThirdSeat, "hero-2").size() == 2; }));
  CHECK(heard_at_x(heard(HeldRoom::kThirdSeat, "hero-2")) == doctest::Approx(6.0f));
}

TEST_CASE("a relay lets one address start only so many TLS handshakes, then makes it wait") {
  RelayServer relay;
  std::string error;
  const auto identity = TlsIdentity::generate(error);  // (a relay always encrypts)
  REQUIRE_MESSAGE(relay.start(0, error, identity), error);
  // One knock: connect and say nothing, as a handshake flood does. Taken when the relay holds
  // the connection, hung up on when it does not; either way it is closed again before returning.
  const auto knock = [&relay, &error] {
    Socket caller = Socket::connect_to(kLocalhost, relay.port(), error);
    REQUIRE(caller.valid());
    bool taken = false;
    for (int round = 0; round < kMaxRounds && !taken; ++round) {
      relay.poll(kRoundSeconds);
      taken = relay.connection_count() == 1;
      std::vector<std::uint8_t> arrived;
      if (caller.read(arrived, 1) == IoStatus::Closed) break;  // hung up on: no handshake for it
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    caller.close();
    for (int round = 0; round < kMaxRounds && relay.connection_count() != 0; ++round) {
      relay.poll(kRoundSeconds);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return taken;
  };
  // The whole burst is let through at once: every machine the address may hold, twice over.
  const auto began = std::chrono::steady_clock::now();
  int taken = 0;
  while (knock()) {
    ++taken;
    // What time passing earns back is the only way past the burst, so this ends: a flood is
    // refused once the burst and the refill of the time it took are spent.
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    REQUIRE(taken <= static_cast<int>(kLeastHandshakeBurst + kLeastHandshakesPerSecond * seconds) + 1);
  }
  CHECK(taken >= static_cast<int>(kLeastHandshakeBurst));
  // And it is a wait, not a ban: a moment later the same address is let through again.
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  CHECK(knock());
}
