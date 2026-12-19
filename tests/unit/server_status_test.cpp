// A dedicated server's status: its frame times and traffic, the JSON and log line it makes of them,
// and what its status port answers to what a connection says.

#include <doctest/doctest.h>

#include <csignal>
#include <cstdint>
#include <string>

#include "net/traffic.hpp"
#include "server/frame_window.hpp"
#include "server/server_status.hpp"
#include "server/status_request.hpp"
#include "server/status_signal.hpp"
#include "server/traffic_rate.hpp"

using namespace redgem::server;

namespace {

constexpr double kShortFrame = 0.002;
constexpr double kLongFrame = 0.010;
constexpr double kTick = 1.0 / 60.0;
constexpr double kStart = 100.0;
constexpr std::uint64_t kBytesInASecond = 500;
constexpr std::uint64_t kBytesOutASecond = 2000;
constexpr std::size_t kFirstRoomPlayers = 3;
constexpr std::size_t kSecondRoomPlayers = 2;
constexpr int kMaxRooms = 8;
constexpr int kMaxPlayers = 4;
constexpr double kUptime = 12.5;
constexpr float kNoTime = 0.0f;
constexpr double kMilliseconds = 1000.0;  // in a second
constexpr double kTolerance = 1e-3;
constexpr std::uint64_t kRoomsOpened = 12;
constexpr std::size_t kPeakRoomsOpen = 3;
constexpr std::uint64_t kPlayersJoined = 40;
constexpr std::size_t kPeakPlayers = 7;
constexpr std::uint64_t kTurnedAway = 3;
constexpr std::size_t kThreads = 2;
constexpr int kMaxThreads = 4;
constexpr std::size_t kRooms = 2;
constexpr const char* kGet = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
constexpr const char* kDocument = "{\"a\":1}";
constexpr const char* kMetrics = "redgem_rooms_open 2\n";

constexpr std::int64_t kCaughtUpInputs = 4;  // commands the first room's game skipped to catch up
constexpr int kPast32BitsShift = 40;
constexpr std::int64_t kManyOldInputs = std::int64_t{1} << kPast32BitsShift;  // more than 32 bits hold

// Two rooms: one with short frames, the other with one long frame among them.
ServerStatus two_rooms() {
  ServerStatus status;
  status.engine_version = "1.2.3";
  status.uptime_seconds = kUptime;
  status.max_rooms = kMaxRooms;
  status.max_players = kMaxPlayers;
  status.tick_seconds = kTick;
  status.threads = kThreads;
  status.max_threads = kMaxThreads;
  redgem::net::InputDrops caught_up;
  caught_up.caught_up = kCaughtUpInputs;
  status.rooms.push_back({kFirstRoomPlayers, {2, 2 * kShortFrame, kShortFrame}, caught_up});
  status.rooms.push_back({kSecondRoomPlayers, {2, kShortFrame + kLongFrame, kLongFrame}, {}});
  status.traffic = {static_cast<double>(kBytesInASecond), static_cast<double>(kBytesOutASecond)};
  status.totals = {kRoomsOpened, kPeakRoomsOpen, kPlayersJoined, kPeakPlayers, kTurnedAway};
  return status;
}

}  // namespace

TEST_CASE("a room's frame window keeps the times of its last frames, the oldest pushed out") {
  FrameWindow window;
  CHECK(window.times().frames == 0);
  CHECK(window.times().average_seconds() == 0.0);
  window.note(kLongFrame);
  for (std::size_t i = 1; i < kFrameWindowFrames; ++i) window.note(kShortFrame);
  FrameTimes full = window.times();
  CHECK(full.frames == kFrameWindowFrames);
  CHECK(full.worst_seconds == doctest::Approx(kLongFrame));
  window.note(kShortFrame);  // the long one leaves the window
  full = window.times();
  CHECK(full.frames == kFrameWindowFrames);
  CHECK(full.worst_seconds == doctest::Approx(kShortFrame));
  CHECK(full.average_seconds() == doctest::Approx(kShortFrame));
}

TEST_CASE("a server's traffic rate is over the samples of the last seconds, one a second at most") {
  TrafficRate rate;
  rate.note(kStart, {0, 0});
  CHECK(rate.per_second().received == 0.0);                                              // (one sample makes no rate)
  rate.note(kStart + kTrafficSampleSeconds / 2.0, {kBytesInASecond, kBytesOutASecond});  // too soon: not kept
  CHECK(rate.per_second().received == 0.0);
  for (std::size_t second = 1; second <= kTrafficSamples * 2; ++second) {
    rate.note(kStart + static_cast<double>(second), {kBytesInASecond * second, kBytesOutASecond * second});
  }
  CHECK(rate.per_second().received == doctest::Approx(static_cast<double>(kBytesInASecond)));
  CHECK(rate.per_second().sent == doctest::Approx(static_cast<double>(kBytesOutASecond)));
}

TEST_CASE("the bytes the connections move are counted from every thread") {
  const redgem::net::TrafficTotals before = redgem::net::traffic_totals();
  redgem::net::count_received(kBytesInASecond);
  redgem::net::count_sent(kBytesOutASecond);
  const redgem::net::TrafficTotals after = redgem::net::traffic_totals();
  CHECK(after.received - before.received >= kBytesInASecond);
  CHECK(after.sent - before.sent >= kBytesOutASecond);
}

TEST_CASE("a server's status is one JSON document of counts and times, in milliseconds") {
  const nlohmann::json json = status_json(two_rooms());
  CHECK(json["engine_version"] == "1.2.3");
  CHECK(json["uptime_seconds"] == kUptime);
  CHECK(json["rooms"]["open"] == kRooms);
  CHECK(json["rooms"]["limit"] == kMaxRooms);
  REQUIRE(json["rooms"]["list"].size() == kRooms);
  CHECK(json["rooms"]["list"][0]["players"] == kFirstRoomPlayers);
  CHECK(json["rooms"]["list"][1]["frame_ms"]["worst"].get<double>() == doctest::Approx(kLongFrame * kMilliseconds));
  CHECK(json["rooms"]["list"][0]["inputs_dropped"]["caught_up"] == kCaughtUpInputs);
  CHECK(json["rooms"]["list"][1]["inputs_dropped"]["oversized"] == 0);
  CHECK(json["rooms"]["opened_total"] == kRoomsOpened);
  CHECK(json["rooms"]["peak_open"] == kPeakRoomsOpen);
  CHECK(json["players"]["total"] == kFirstRoomPlayers + kSecondRoomPlayers);
  CHECK(json["players"]["joined_total"] == kPlayersJoined);
  CHECK(json["players"]["peak_total"] == kPeakPlayers);
  CHECK(json["turned_away_total"] == kTurnedAway);
  CHECK(json["players"]["limit_per_room"] == kMaxPlayers);
  // (Three short frames and a long one.)
  const double average = (3 * kShortFrame + kLongFrame) / 4 * kMilliseconds;
  CHECK(json["frame_ms"]["average"].get<double>() == doctest::Approx(average).epsilon(kTolerance));
  CHECK(json["frame_ms"]["worst"].get<double>() == doctest::Approx(kLongFrame * kMilliseconds));
  CHECK(json["frame_ms"]["budget"].get<double>() == doctest::Approx(kTick * kMilliseconds).epsilon(kTolerance));
  CHECK(json["bytes_per_second"]["in"] == kBytesInASecond);
  CHECK(json["bytes_per_second"]["out"] == kBytesOutASecond);
  CHECK(json["threads"]["running"] == kThreads);
  CHECK(json["threads"]["limit"] == kMaxThreads);
}

TEST_CASE("a room's dropped input commands are counted past 32 bits, as a script's Integer is") {
  ServerStatus status = two_rooms();
  status.rooms[0].inputs.old = kManyOldInputs;
  const nlohmann::json json = status_json(status);
  CHECK(json["rooms"]["list"][0]["inputs_dropped"]["old"].get<std::int64_t>() == kManyOldInputs);
}

TEST_CASE("a server's status says nothing of its rooms' codes or players, and fits on one log line") {
  ServerStatus empty;
  const nlohmann::json json = status_json(empty);
  CHECK(json["rooms"]["list"].empty());
  CHECK(json["frame_ms"]["average"] == 0.0);
  const std::string line = status_line(two_rooms());
  CHECK(line.find('\n') == std::string::npos);
  CHECK(line.find("2/8 rooms") != std::string::npos);
  CHECK(line.find("5 players") != std::string::npos);
  CHECK(line.find("10.0 ms worst") != std::string::npos);
  CHECK(line.find("500.0 B/s in") != std::string::npos);
  CHECK(line.find("since start 12 rooms opened (peak 3)") != std::string::npos);
  CHECK(line.find("40 players joined (peak 7), 3 turned away") != std::string::npos);
}

TEST_CASE("the status port answers an HTTP request once its head arrived, and a quiet connection plainly") {
  CHECK(status_reply("", kNoTime, false) == StatusReply::Wait);
  CHECK(status_reply("GET / HTTP/1.1\r\n", kNoTime, false) == StatusReply::Wait);
  CHECK(status_reply(kGet, kNoTime, false) == StatusReply::Http);
  CHECK(status_reply("GET /\n\n", kNoTime, false) == StatusReply::Http);
  CHECK(status_reply("", kPlainAnswerAfterSeconds, false) == StatusReply::Plain);
  CHECK(status_reply("", kStatusRequestSeconds - kPlainAnswerAfterSeconds, false) == StatusReply::Plain);
  CHECK(status_reply("", kPlainAnswerAfterSeconds, true) == StatusReply::Drop);  // (a check that the port is open)
}

TEST_CASE("the status port lets a request go unanswered when it is too long, too slow, or cut short") {
  CHECK(status_reply(std::string(kMostStatusRequestBytes + 1, 'x'), kNoTime, false) == StatusReply::Drop);
  CHECK(status_reply("GET / HTTP/1.1\r\n", kStatusRequestSeconds, false) == StatusReply::Drop);
  // A head that comes whole only at the deadline is too late; just before it, it is answered.
  const float just_before = kStatusRequestSeconds - kPlainAnswerAfterSeconds;
  CHECK(status_reply(kGet, just_before, false) == StatusReply::Http);
  CHECK(status_reply(kGet, kStatusRequestSeconds, false) == StatusReply::Drop);
  CHECK(status_reply("GET / HTTP/1.1\r\n", kNoTime, true) == StatusReply::Drop);
}

TEST_CASE("the status port's HTTP answer is the document to a GET, and a refusal to anything else") {
  const std::string ok = http_status_answer(kGet, kDocument, kMetrics);
  CHECK(ok.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  CHECK(ok.find("Content-Type: application/json\r\n") != std::string::npos);
  CHECK(ok.find("Content-Length: 7\r\n") != std::string::npos);
  CHECK(ok.find("Connection: close\r\n") != std::string::npos);
  CHECK(ok.substr(ok.size() - std::string(kDocument).size()) == kDocument);
  const std::string refused = http_status_answer("POST / HTTP/1.1\r\n\r\n", kDocument, kMetrics);
  CHECK(refused.rfind("HTTP/1.1 405 Method Not Allowed\r\n", 0) == 0);
  CHECK(refused.find(kDocument) == std::string::npos);
  CHECK(plain_status_answer(kDocument) == std::string(kDocument) + "\n");
  const std::string head = http_status_answer("\r\nHEAD / HTTP/1.1\r\n\r\n", kDocument, kMetrics);
  CHECK(head.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  CHECK(head.find("Content-Length: 7\r\n") != std::string::npos);
  CHECK(head.find(kDocument) == std::string::npos);
  CHECK(http_status_answer("\r\nGET / HTTP/1.1\r\n\r\n", kDocument, kMetrics).rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  // A Prometheus scrape asks for /metrics (its query and all) and gets the metrics text, not JSON.
  const std::string scraped =
      http_status_answer("GET /metrics?job=server HTTP/1.1\r\nHost: localhost\r\n\r\n", kDocument, kMetrics);
  CHECK(scraped.find("Content-Type: text/plain; version=0.0.4") != std::string::npos);
  CHECK(scraped.substr(scraped.size() - std::string(kMetrics).size()) == kMetrics);
  CHECK(scraped.find(kDocument) == std::string::npos);
  const std::string metrics_head = http_status_answer("HEAD /metrics HTTP/1.1\r\n\r\n", kDocument, kMetrics);
  CHECK(metrics_head.find("Content-Length: " + std::to_string(std::string(kMetrics).size()) + "\r\n") !=
        std::string::npos);
  CHECK(metrics_head.find(kMetrics) == std::string::npos);
  // A path that only starts with the metrics path is the document, as any other path is.
  const std::string other = http_status_answer("GET /metrics2 HTTP/1.1\r\n\r\n", kDocument, kMetrics);
  CHECK(other.substr(other.size() - std::string(kDocument).size()) == kDocument);
}

TEST_CASE("a server's status as Prometheus metrics: gauges of the moment, counters since it started") {
  const std::string metrics = status_metrics(two_rooms());
  CHECK(metrics.find("# TYPE redgem_rooms_open gauge\nredgem_rooms_open 2\n") != std::string::npos);
  CHECK(metrics.find("redgem_engine_info{version=\"1.2.3\"} 1\n") != std::string::npos);
  CHECK(metrics.find("redgem_uptime_seconds 12.5\n") != std::string::npos);
  CHECK(metrics.find("# TYPE redgem_rooms_opened_total counter\nredgem_rooms_opened_total 12\n") !=
        std::string::npos);
  CHECK(metrics.find("redgem_players 5\n") != std::string::npos);
  CHECK(metrics.find("redgem_players_joined_total 40\n") != std::string::npos);
  CHECK(metrics.find("redgem_turned_away_total 3\n") != std::string::npos);
  CHECK(metrics.find("redgem_frame_seconds{stat=\"worst\"} 0.01\n") != std::string::npos);
  CHECK(metrics.find("redgem_traffic_bytes_per_second{direction=\"out\"} 2000\n") != std::string::npos);
  CHECK(metrics.find("redgem_inputs_dropped_total{reason=\"caught_up\"} 4\n") != std::string::npos);
  CHECK(metrics.find("redgem_inputs_dropped_total{reason=\"old\"} 0\n") != std::string::npos);
  // Every line is a comment or a sample, and the text ends with a line break, as a scrape expects.
  CHECK(metrics.back() == '\n');
  CHECK(metrics.find("\n\n") == std::string::npos);
}

TEST_CASE("SIGUSR1 asks a server for its status in the log, once each time") {
  StatusSignal signal;
  CHECK_FALSE(signal.taken());
  if (!StatusSignal::supported()) return;
#ifdef SIGUSR1
  std::raise(SIGUSR1);
#endif
  CHECK(signal.taken());
  CHECK_FALSE(signal.taken());
}
