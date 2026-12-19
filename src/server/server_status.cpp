#include "server/server_status.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace redgem::server {

namespace {

// The status's names (docs/dedicated-server.md shows them).
constexpr const char* kEngineVersion = "engine_version";
constexpr const char* kUptime = "uptime_seconds";
constexpr const char* kRooms = "rooms";
constexpr const char* kOpen = "open";
constexpr const char* kLimit = "limit";
constexpr const char* kList = "list";
constexpr const char* kPlayers = "players";
constexpr const char* kTotal = "total";
constexpr const char* kOpenedTotal = "opened_total";
constexpr const char* kPeakOpen = "peak_open";
constexpr const char* kJoinedTotal = "joined_total";
constexpr const char* kPeakTotal = "peak_total";
constexpr const char* kTurnedAwayTotal = "turned_away_total";
constexpr const char* kLimitPerRoom = "limit_per_room";
constexpr const char* kFrameMs = "frame_ms";
constexpr const char* kAverage = "average";
constexpr const char* kWorst = "worst";
constexpr const char* kBudget = "budget";
constexpr const char* kBytesPerSecond = "bytes_per_second";
constexpr const char* kIn = "in";
constexpr const char* kOut = "out";
constexpr const char* kThreads = "threads";
constexpr const char* kRunning = "running";
constexpr const char* kInputsDropped = "inputs_dropped";
constexpr const char* kOld = "old";
constexpr const char* kOverflow = "overflow";
constexpr const char* kCaughtUp = "caught_up";
constexpr const char* kOversized = "oversized";

constexpr double kMillisecondsPerSecond = 1000.0;
// Numbers are given to a thousandth (of a millisecond, a second, a byte a second): finer says nothing.
constexpr double kThousandths = 1000.0;
constexpr int kLineDecimals = 1;

double rounded(double value) { return std::round(value * kThousandths) / kThousandths; }
double milliseconds(double seconds) { return rounded(seconds * kMillisecondsPerSecond); }

nlohmann::json frame_json(const FrameTimes& frames) {
  return {{kAverage, milliseconds(frames.average_seconds())}, {kWorst, milliseconds(frames.worst_seconds)}};
}

nlohmann::json inputs_json(const net::InputDrops& drops) {
  return {{kOld, drops.old}, {kOverflow, drops.overflow}, {kCaughtUp, drops.caught_up}, {kOversized, drops.oversized}};
}

nlohmann::json rooms_json(const ServerStatus& status) {
  nlohmann::json list = nlohmann::json::array();
  for (const RoomStatus& room : status.rooms) {
    list.push_back(
        {{kPlayers, room.players}, {kFrameMs, frame_json(room.frames)}, {kInputsDropped, inputs_json(room.inputs)}});
  }
  return {{kOpen, status.rooms.size()},
          {kOpenedTotal, status.totals.rooms_opened},
          {kPeakOpen, status.totals.peak_rooms_open},
          {kLimit, status.max_rooms},
          {kList, std::move(list)}};
}

nlohmann::json players_json(const ServerStatus& status) {
  return {{kTotal, total_players(status)},
          {kJoinedTotal, status.totals.players_joined},
          {kPeakTotal, status.totals.peak_players},
          {kLimitPerRoom, status.max_players}};
}

nlohmann::json all_frames_json(const ServerStatus& status) {
  nlohmann::json frames = frame_json(all_frames(status));
  frames[kBudget] = milliseconds(status.tick_seconds);
  return frames;
}

std::string fixed(double value) {
  std::ostringstream text;
  text << std::fixed << std::setprecision(kLineDecimals) << value;
  return text.str();
}

// A metrics number as Prometheus reads it, whole numbers whole (a frame time in seconds keeps
// the digits it needs: Prometheus, not the document, decides what to round).
std::string metric_number(double value) {
  std::ostringstream text;
  constexpr int kMetricDigits = 15;
  text << std::setprecision(kMetricDigits) << value;
  return text.str();
}

// A label's value as Prometheus reads it: backslash, quote and line break escaped.
std::string metric_label(const std::string& value) {
  std::string escaped;
  for (const char letter : value) {
    if (letter == '\\' || letter == '"') escaped += '\\';
    if (letter == '\n') {
      escaped += "\\n";
    } else {
      escaped += letter;
    }
  }
  return escaped;
}

// One metric of the exposition: its help and type, then a sample a line.
void metric(std::ostringstream& text, const char* name, const char* help, const char* type,
            const std::vector<std::string>& samples) {
  text << "# HELP " << name << ' ' << help << '\n';
  text << "# TYPE " << name << ' ' << type << '\n';
  for (const std::string& sample : samples) text << name << sample << '\n';
}

std::string sample(const std::string& labels, double value) { return labels + ' ' + metric_number(value); }

std::string sample(double value) { return sample("", value); }

// Every room's dropped input commands together, by why they were dropped.
net::InputDrops all_inputs(const ServerStatus& status) {
  net::InputDrops drops;
  for (const RoomStatus& room : status.rooms) {
    drops.old += room.inputs.old;
    drops.overflow += room.inputs.overflow;
    drops.caught_up += room.inputs.caught_up;
    drops.oversized += room.inputs.oversized;
  }
  return drops;
}

// The totals' share of the log line (see ServerTotals).
std::string since_start_line(const ServerTotals& totals) {
  std::ostringstream text;
  text << ", since start " << totals.rooms_opened << " rooms opened";
  text << " (peak " << totals.peak_rooms_open << "), " << totals.players_joined << " players joined";
  text << " (peak " << totals.peak_players << "), " << totals.turned_away << " turned away";
  return text.str();
}

}  // namespace

std::size_t total_players(const ServerStatus& status) {
  std::size_t players = 0;
  for (const RoomStatus& room : status.rooms) players += room.players;
  return players;
}

FrameTimes all_frames(const ServerStatus& status) {
  FrameTimes frames;
  for (const RoomStatus& room : status.rooms) frames.add(room.frames);
  return frames;
}

nlohmann::json status_json(const ServerStatus& status) {
  return {{kEngineVersion, status.engine_version},
          {kUptime, rounded(status.uptime_seconds)},
          {kRooms, rooms_json(status)},
          {kPlayers, players_json(status)},
          {kTurnedAwayTotal, status.totals.turned_away},
          {kFrameMs, all_frames_json(status)},
          {kBytesPerSecond, {{kIn, rounded(status.traffic.received)}, {kOut, rounded(status.traffic.sent)}}},
          {kThreads, {{kRunning, status.threads}, {kLimit, status.max_threads}}}};
}

namespace {

// One metric of one number, as most of the exposition is.
void gauge(std::ostringstream& text, const char* name, const char* help, double value) {
  metric(text, name, help, "gauge", {sample(value)});
}
void counter(std::ostringstream& text, const char* name, const char* help, double value) {
  metric(text, name, help, "counter", {sample(value)});
}

void room_metrics(std::ostringstream& text, const ServerStatus& status) {
  gauge(text, "redgem_rooms_open", "Rooms open now.", static_cast<double>(status.rooms.size()));
  gauge(text, "redgem_rooms_limit", "The most rooms the server holds open (--rooms).", status.max_rooms);
  counter(text, "redgem_rooms_opened_total", "Rooms opened since the server started.",
          static_cast<double>(status.totals.rooms_opened));
  gauge(text, "redgem_rooms_peak_open", "The most rooms open at once since the server started.",
        static_cast<double>(status.totals.peak_rooms_open));
}

void player_metrics(std::ostringstream& text, const ServerStatus& status) {
  gauge(text, "redgem_players", "Players in the open rooms now.", static_cast<double>(total_players(status)));
  gauge(text, "redgem_players_limit_per_room", "The most players one room holds (--max-players).", status.max_players);
  counter(text, "redgem_players_joined_total", "New players handed to a room since the server started.",
          static_cast<double>(status.totals.players_joined));
  gauge(text, "redgem_players_peak", "The most players in the rooms at once since the server started.",
        static_cast<double>(status.totals.peak_players));
  counter(text, "redgem_turned_away_total", "Newcomers turned away since the server started.",
          static_cast<double>(status.totals.turned_away));
}

void frame_and_traffic_metrics(std::ostringstream& text, const ServerStatus& status) {
  const FrameTimes frames = all_frames(status);
  metric(text, "redgem_frame_seconds", "Recent frame times of every room together, and one frame's budget.", "gauge",
         {sample("{stat=\"average\"}", frames.average_seconds()), sample("{stat=\"worst\"}", frames.worst_seconds),
          sample("{stat=\"budget\"}", status.tick_seconds)});
  metric(text, "redgem_traffic_bytes_per_second", "What the game connections move, over the last seconds.", "gauge",
         {sample("{direction=\"in\"}", status.traffic.received), sample("{direction=\"out\"}", status.traffic.sent)});
}

void thread_and_input_metrics(std::ostringstream& text, const ServerStatus& status) {
  const net::InputDrops inputs = all_inputs(status);
  gauge(text, "redgem_threads_running", "Threads the rooms run on now.", static_cast<double>(status.threads));
  gauge(text, "redgem_threads_limit", "The most threads the rooms run on (--threads).", status.max_threads);
  metric(text, "redgem_inputs_dropped_total", "Input commands the open rooms' games dropped, by why.", "counter",
         {sample("{reason=\"old\"}", static_cast<double>(inputs.old)),
          sample("{reason=\"overflow\"}", static_cast<double>(inputs.overflow)),
          sample("{reason=\"caught_up\"}", static_cast<double>(inputs.caught_up)),
          sample("{reason=\"oversized\"}", static_cast<double>(inputs.oversized))});
}

}  // namespace

std::string status_metrics(const ServerStatus& status) {
  std::ostringstream text;
  metric(text, "redgem_engine_info", "The engine version of the dedicated server.", "gauge",
         {sample("{version=\"" + metric_label(status.engine_version) + "\"}", 1.0)});
  gauge(text, "redgem_uptime_seconds", "How long the dedicated server has been running.", status.uptime_seconds);
  room_metrics(text, status);
  player_metrics(text, status);
  frame_and_traffic_metrics(text, status);
  thread_and_input_metrics(text, status);
  return text.str();
}

std::string status_line(const ServerStatus& status) {
  const FrameTimes frames = all_frames(status);
  const std::string moment = "status: " + std::to_string(status.rooms.size()) + "/" + std::to_string(status.max_rooms) +
                             " rooms, " + std::to_string(total_players(status)) + " players, frame " +
                             fixed(frames.average_seconds() * kMillisecondsPerSecond) + " ms average, " +
                             fixed(frames.worst_seconds * kMillisecondsPerSecond) + " ms worst (of " +
                             fixed(status.tick_seconds * kMillisecondsPerSecond) + "), " +
                             fixed(status.traffic.received) + " B/s in, " + fixed(status.traffic.sent) +
                             " B/s out, up " + fixed(status.uptime_seconds) + " s";
  return moment + since_start_line(status.totals);
}

}  // namespace redgem::server
