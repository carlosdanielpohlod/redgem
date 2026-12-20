#include "project/net_run.hpp"

#include <mruby.h>
#include <mruby/string.h>

#include <chrono>
#include <cmath>
#include <exception>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "app/engine.hpp"
#include "app/game_settings.hpp"
#include "core/message_lines.hpp"
#include "core/short_text.hpp"
#include "net/middleman.hpp"
#include "net/socket/socket.hpp"
#include "project/script_messages.hpp"
#include "project/tool_play.hpp"
#include "server/game_server.hpp"
#include "server/server_status.hpp"

namespace redgem::tools {
namespace {

using Clock = std::chrono::steady_clock;

constexpr const char* kExpressionFile = "game_net.rb";
constexpr double kMillisecondsPerSecond = 1000.0;
constexpr std::size_t kMostValueBytes = 512;  // of one machine's print
constexpr const char* kCut = "...";
constexpr const char* kHostName = "host";
constexpr const char* kServerName = "server";
constexpr const char* kGuestName = "guest ";
constexpr const char* kTrue = "true";
constexpr const char* kNil = "nil";
// What every guest is told before it joins: why its join did not work out, if it did not.
constexpr const char* kWatchJoin =
    "$__game_net = {}\n"
    "Network.on_fail { |reason| $__game_net[:failed] = reason || 'no reason given' }\n"
    "Network.on_disconnect { $__game_net[:gone] = true }\n";
constexpr const char* kFailReason = "($__game_net || {})[:failed]";
constexpr const char* kHost = "Network.online? || Network.host(port: 0, visible: false)";
constexpr double kPercent = 100.0;
// Each guest's link varies from its own seed (this, and the guest's number), so no two guests
// lag alike, and a run asked for again varies the same way.
constexpr std::uint32_t kJitterSeed = 20261219;
constexpr int kBothWays = 2;  // a guest's lag there and back

// One machine: its game, the folder it saves in, and (a guest's) the link it joins through.
struct Machine {
  std::string name;
  ScratchFolder scratch;
  std::unique_ptr<Engine> engine;
  std::unique_ptr<net::Middleman> line;
};

std::string cut(std::string_view text) {
  if (text.size() <= kMostValueBytes) return std::string(text);
  return std::string(utf8_prefix(text, kMostValueBytes)) + kCut;
}

std::string text_of(mrb_value value) { return {RSTRING_PTR(value), static_cast<std::size_t>(RSTRING_LEN(value))}; }

// What `code` gives on `engine`, inspected; what it raised, when it did.
std::string shown(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval("begin\n" + code + "\nend.inspect", kExpressionFile);
  if (!result.ok) return "raised " + compact_message(result.error, {});
  const bool is_text = mrb_string_p(result.value);
  if (!is_text) return "(no text)";
  return cut(text_of(result.value));
}

// Whether `code` is true on `engine` (false when it raised).
bool holds(Engine& engine, const std::string& code) {
  const RubyResult result = engine.scripts().eval(code, kExpressionFile);
  return result.ok && mrb_test(result.value);
}

// "#2, peers [1, 3]".
std::string ids_text(const net::NetworkSession& session) {
  std::string text = "#" + std::to_string(session.id()) + ", peers [";
  for (std::size_t at = 0; at < session.peers().size(); ++at)
    text += (at == 0 ? "" : ", ") + std::to_string(session.peers()[at]);
  text += "]";
  if (!session.room().empty()) text += ", room " + session.room();
  return text;
}

std::string offline_text(Engine& engine) {
  const std::string reason = shown(engine, kFailReason);
  return reason == kNil ? "not in the game" : "not in the game: " + reason;
}

std::string state_text(Engine& engine) {
  const net::NetworkSession& session = engine.network();
  switch (session.state()) {
    case net::NetworkSession::State::Online:
      return "online as " + ids_text(session);
    case net::NetworkSession::State::Connecting:
      return "still joining";
    case net::NetworkSession::State::Reconnecting:
      return "reconnecting as " + ids_text(session);
    case net::NetworkSession::State::Offline:
      break;
  }
  return offline_text(engine);
}

std::string bytes_text(const Machine& machine) {
  if (!machine.line) return {};
  return "; its link carried " + std::to_string(machine.line->bytes_to_target()) + " bytes there and " +
         std::to_string(machine.line->bytes_from_target()) + " back";
}

// What a host dropped of the others' input commands (Network.input_stats).
std::string drops_text(const net::InputDrops& drops) {
  return "input commands dropped: old " + std::to_string(drops.old) + ", overflow " + std::to_string(drops.overflow) +
         ", caught_up " + std::to_string(drops.caught_up) + ", oversized " + std::to_string(drops.oversized);
}

// A line for each room of a server: its players, and the input commands its game dropped.
std::string rooms_text(const server::ServerStatus& status) {
  std::string text;
  for (std::size_t at = 0; at < status.rooms.size(); ++at) {
    const server::RoomStatus& room = status.rooms[at];
    text += "  room " + std::to_string(at + 1) + ": " + std::to_string(room.players) + " players, " +
            drops_text(room.inputs) + "\n";
  }
  return text;
}

// What the game's settings make of a match: its room size, and how far back a shot is judged.
std::string settings_text(const GameSettings& settings) {
  return "the game holds " + std::to_string(settings.max_players) +
         " players a game (network.max_players); Physics.rewind goes back " + std::to_string(settings.max_rewind_ms) +
         " ms at most (network.max_rewind_ms)\n";
}

int frames_ms(int frames, int tick_hz) {
  return static_cast<int>(std::lround(frames * kMillisecondsPerSecond / tick_hz));
}

// A lag or a jitter as whole frames of the game, which is how a link holds what it carries.
int frames_of(int milliseconds, int tick_hz) {
  return static_cast<int>(std::lround(milliseconds / kMillisecondsPerSecond * tick_hz));
}

// One guest's link as it plays: the run's settings, with that guest's own where it was given
// any (guest_links, in guest order; a guest past the list, or a field left out, keeps the run's).
struct LinkSettings {
  int latency_ms = 0;
  int jitter_ms = 0;
  int drop_percent = 0;
};

LinkSettings link_of(const NetRunRequest& request, int guest) {
  LinkSettings link{request.latency_ms, request.jitter_ms, request.drop_percent};
  const std::size_t at = static_cast<std::size_t>(guest - 1);
  if (at >= request.guest_links.size()) return link;
  const GuestLink& own = request.guest_links[at];
  if (own.latency_ms) link.latency_ms = *own.latency_ms;
  if (own.jitter_ms) link.jitter_ms = *own.jitter_ms;
  if (own.drop_percent) link.drop_percent = *own.drop_percent;
  return link;
}

// How far a link's hold varies, said after the hold itself; nothing when it does not vary. On
// the run's settings every guest's link varies, each from its own seed, so no two lag alike;
// a guest given settings of its own is said of alone.
std::string varying_text(int jitter_frames, int tick_hz, bool shared) {
  if (jitter_frames == 0) return {};
  return ", varying by up to " + std::to_string(jitter_frames) + " frames (" +
         std::to_string(frames_ms(jitter_frames, tick_hz)) + " ms) either way from chunk to chunk" +
         (shared ? ", and no two guests alike" : "");
}

// Said when the lag at its worst takes a guest past what the host rewinds.
std::string rewind_text(int worst_round_trip_ms, int jitter_frames, const GameSettings& settings) {
  if (worst_round_trip_ms <= settings.max_rewind_ms) return {};
  if (jitter_frames == 0) return ", past max_rewind_ms: its shots are judged at that limit";
  return ", past max_rewind_ms when the lag is at its worst: its shots are judged at that limit";
}

// What a link holds back: whole frames of the game, said as the milliseconds they are, and how
// far the hold varies. `whose` is the link's owner ("each guest's", "guest 1's") and `actor` who
// is seen late ("a guest", "guest 1"); on the run's settings a link that holds nothing is not
// worth a line, where a guest given settings of its own is said to hold nothing back.
std::string lag_text(const std::string& whose, const std::string& actor, const LinkSettings& link, int tick_hz,
                     const GameSettings& settings, bool shared) {
  const int frames = frames_of(link.latency_ms, tick_hz);
  const int jitter_frames = frames_of(link.jitter_ms, tick_hz);
  if (frames == 0 && jitter_frames == 0) return shared ? std::string() : whose + " link holds nothing back\n";
  if (frames == 0)
    return whose + " link holds what it carries up to " + std::to_string(jitter_frames) + " frames (" +
           std::to_string(frames_ms(jitter_frames, tick_hz)) + " ms) each way, varying from chunk to chunk" +
           (shared ? ", and no two guests alike" : "") + "\n";
  const int lag_ms = frames_ms(frames, tick_hz);
  const int worst_ms = lag_ms + frames_ms(jitter_frames, tick_hz);
  return whose + " link holds what it carries " + std::to_string(frames) + " frames (" + std::to_string(lag_ms) +
         " ms) each way" + varying_text(jitter_frames, tick_hz, shared) + ": what " + actor +
         " does reaches the host " + std::to_string(kBothWays * lag_ms) +
         " ms after the host's world it saw, and more" + rewind_text(kBothWays * worst_ms, jitter_frames, settings) +
         "\n";
}

// What share of the datagrams `who` sends is dropped on the way; nothing when none is.
std::string drop_text(const std::string& who, int drop_percent) {
  if (drop_percent == 0) return {};
  return "about " + std::to_string(drop_percent) + "% of the datagrams " + who +
         " sends (poses and input commands) are dropped on the way; what goes over TCP still gets "
         "through, as it would once sent again\n";
}

// How long the host's or the server's datagrams are held, said as the frames and the
// milliseconds they are, and how far the hold varies.
std::string held_datagrams_text(int frames, int jitter_frames, int tick_hz) {
  if (frames == 0)
    return "up to " + std::to_string(jitter_frames) + " frames (" + std::to_string(frames_ms(jitter_frames, tick_hz)) +
           " ms), varying from datagram to datagram";
  std::string text = std::to_string(frames) + " frames (" + std::to_string(frames_ms(frames, tick_hz)) + " ms)";
  if (jitter_frames != 0)
    text += ", varying by up to " + std::to_string(jitter_frames) + " frames (" +
            std::to_string(frames_ms(jitter_frames, tick_hz)) + " ms) either way from datagram to datagram";
  return text;
}

// What the host's or the server's datagrams meet on the way, when the guests have settings of
// their own: the run's lag, its variation and its drop, the same to every guest, as what it
// sends over TCP goes by each guest's own link. Nothing when the run holds and drops nothing.
std::string host_datagrams_text(const std::string& who, const LinkSettings& link, int tick_hz) {
  const int frames = frames_of(link.latency_ms, tick_hz);
  const int jitter_frames = frames_of(link.jitter_ms, tick_hz);
  if (frames == 0 && jitter_frames == 0) return drop_text(who, link.drop_percent);
  std::string text = who + "'s datagrams (poses and input commands) are held " +
                     held_datagrams_text(frames, jitter_frames, tick_hz) + " on the way to every guest";
  if (link.drop_percent != 0) text += ", and about " + std::to_string(link.drop_percent) + "% of them are dropped";
  return text + "; what it sends over TCP goes by each guest's own link\n";
}

// What the guests' links do to what they carry: the lag and its variation, and the drop, the
// datagrams a guest sends held and dropped as what it sends over TCP is held. On the run's
// settings that is a line for every guest at once; with settings of their own, a line (or two)
// a guest, and what the host's or the server's datagrams meet after them, as it kept the run's.
std::string impairment_text(const NetRunRequest& request, int tick_hz, const GameSettings& settings) {
  if (request.guest_links.empty())
    return lag_text("each guest's", "a guest", {request.latency_ms, request.jitter_ms, request.drop_percent}, tick_hz,
                    settings, true) +
           drop_text("each machine", request.drop_percent);
  std::string text;
  for (int guest = 1; guest <= request.guests; ++guest) {
    const LinkSettings link = link_of(request, guest);
    const std::string name = std::string(kGuestName) + std::to_string(guest);
    text += lag_text(name + "'s", name, link, tick_hz, settings, false) + drop_text(name, link.drop_percent);
  }
  return text + host_datagrams_text(request.dedicated ? "the server" : "the host",
                                    {request.latency_ms, request.jitter_ms, request.drop_percent}, tick_hz);
}

class NetPlay {
 public:
  explicit NetPlay(const NetRunRequest& request)
      : request_(request), messages_(request.game_dir), settings_(read_game_settings(request.game_dir)) {}

  NetRunResult run() {
    try {
      start();
      play();
      return report();
    } catch (const std::exception& problem) {
      stop_server();
      return {true, messages_.lines() + problem.what() + "\n"};
    }
  }

 private:
  std::unique_ptr<Machine> machine(std::string name) {
    auto made = std::make_unique<Machine>();
    made->name = std::move(name);
    auto created = engine_for({request_.game_dir, request_.scene, {}, 0}, nullptr, made->scratch);
    if (auto* problem = std::get_if<std::string>(&created)) throw std::runtime_error(*problem);
    made->engine = std::move(std::get<std::unique_ptr<Engine>>(created));
    return made;
  }

  // What the network does to the datagrams a machine sends: held the link's lag, varying by its
  // jitter, and the share dropped on the way. The host and the server keep the run's settings,
  // the same to every guest; a guest may have its own.
  net::DatagramImpairment impairment(const LinkSettings& link) const {
    return {static_cast<float>(link.drop_percent / kPercent),
            0.0f,
            0.0f,
            false,
            turns_of(link.latency_ms),
            turns_of(link.jitter_ms)};
  }

  // The run's own link settings, as the host or the server sends by them.
  LinkSettings run_link() const { return {request_.latency_ms, request_.jitter_ms, request_.drop_percent}; }

  // The port the guests join: the hosting player's, or the dedicated server's.
  std::uint16_t open_host() {
    if (request_.dedicated) return open_server();
    machines_.push_back(machine(kHostName));
    Engine& host = *machines_.back()->engine;
    host.network().impair_datagrams(impairment(run_link()));
    const std::string hosted = shown(host, kHost);
    if (hosted != kTrue) throw std::runtime_error("the host could not host the game: " + hosted);
    return host.network().port();
  }

  std::uint16_t open_server() {
    server::ServerSettings settings;
    settings.game_dir = request_.game_dir;
    settings.port = 0;
    settings.limits = {server::kGamesPlayers, server::kOneRoom};  // (the guests play one game together)
    settings.threads = 1;
    settings.impairment = impairment(run_link());
    server_ = std::make_unique<server::GameServer>(std::move(settings));
    std::string error;
    if (!server_->start(error)) throw std::runtime_error("the server could not start: " + error);
    return server_->port();
  }

  // A link that holds what it carries for so many milliseconds each way: that many of the
  // game's frames. The jitter is whole frames too.
  int turns_of(int milliseconds) const { return frames_of(milliseconds, settings_.tick_hz); }

  double step_seconds() const { return 1.0 / settings_.tick_hz; }

  void join(std::uint16_t port, int guest) {
    machines_.push_back(machine(kGuestName + std::to_string(guest)));
    Machine& joining = *machines_.back();
    joining.line = std::make_unique<net::Middleman>(port);
    if (!joining.line->valid()) throw std::runtime_error("no port on this computer for a guest's link");
    const LinkSettings link = link_of(request_, guest);
    joining.line->delay(turns_of(link.latency_ms));
    joining.line->jitter(turns_of(link.jitter_ms), kJitterSeed + static_cast<std::uint32_t>(guest));
    joining.engine->network().impair_datagrams(impairment(link));
    const std::string asked =
        "Network.join('" + std::string(net::kThisMachine) + "', port: " + std::to_string(joining.line->port()) + ")";
    const std::string joined = shown(*joining.engine, kWatchJoin + asked);
    if (joined != kTrue) throw std::runtime_error(joining.name + " could not join: " + joined);
  }

  void start() {
    const std::uint16_t port = open_host();
    for (int guest = 1; guest <= request_.guests; ++guest) join(port, guest);
  }

  // One frame of every machine (the server's lobby turn first), each guest's link carrying first.
  void round() {
    if (server_) server_->tick(static_cast<float>(step_seconds()));
    for (auto& playing : machines_) {
      if (playing->line) playing->line->pump();
      if (!playing->engine->finished()) playing->engine->frame(playing->engine->fixed_delta());
    }
  }

  // The frames, each at its time: the network's timers keep to the real clock.
  void play() {
    const double step = step_seconds();
    const auto started = Clock::now();
    for (long long frame = 1; frame <= request_.frames; ++frame) {
      round();
      std::this_thread::sleep_until(started + std::chrono::duration<double>(static_cast<double>(frame) * step));
    }
  }

  // The room a guest got on the server, to read the server's game in.
  std::string served_room() const {
    for (const auto& playing : machines_)
      if (!playing->engine->network().room().empty()) return playing->engine->network().room();
    return {};
  }

  // `visit` on the server's game of the first guest's room; false when there is none.
  bool in_server_game(const std::function<void(Engine&)>& visit) const {
    const std::string room = served_room();
    return !room.empty() && server_->visit(room, visit);
  }

  std::string server_lines() const {
    if (!server_) return {};
    const server::ServerStatus status = server_->status();
    std::string text = std::string(kServerName) + ": " + server::status_line(status) + "\n" + rooms_text(status);
    std::string read;
    if (request_.print && in_server_game([&](Engine& game) { read = shown(game, *request_.print); }))
      text += "  print: " + read + "\n";
    return text;
  }

  // Whether the assert holds on the server's game (when there is one to read).
  bool server_holds() const {
    bool held = true;
    if (server_ && request_.assertion) in_server_game([&](Engine& game) { held = holds(game, *request_.assertion); });
    return held;
  }

  std::string machine_lines(Machine& playing) const {
    const net::NetworkSession& session = playing.engine->network();
    std::string text = playing.name + ": " + state_text(*playing.engine) + bytes_text(playing) + "\n";
    if (session.hosting()) text += "  " + drops_text(session.input_drops()) + "\n";
    if (request_.print) text += "  print: " + shown(*playing.engine, *request_.print) + "\n";
    return text;
  }

  // The machines on which the assert is not true, by name.
  std::string assert_failures() const {
    if (!request_.assertion) return {};
    std::string failing = server_holds() ? "" : kServerName;
    for (const auto& playing : machines_) {
      if (holds(*playing->engine, *request_.assertion)) continue;
      failing += (failing.empty() ? "" : ", ") + playing->name;
    }
    return failing;
  }

  // (The server's rooms stop before what the scripts said is read: their threads add to it.)
  NetRunResult report() {
    std::string text = "after " + std::to_string(request_.frames) + " frames:\n" + server_lines();
    for (const auto& playing : machines_) text += machine_lines(*playing);
    text += settings_text(settings_) + impairment_text(request_, settings_.tick_hz, settings_);
    const std::string failing = assert_failures();
    if (!failing.empty()) text += "assert is not true on " + failing + "\n";
    stop_server();
    return {!failing.empty(), text + messages_.lines()};
  }

  void stop_server() {
    if (server_) server_->stop();
  }

  const NetRunRequest& request_;
  MessageCollector messages_;
  GameSettings settings_;
  // (The server is let go of after the machines that joined it: they hear it closing.)
  std::unique_ptr<server::GameServer> server_;
  std::vector<std::unique_ptr<Machine>> machines_;
};

}  // namespace

NetRunResult run_network_game(const NetRunRequest& request) { return NetPlay(request).run(); }

}  // namespace redgem::tools
