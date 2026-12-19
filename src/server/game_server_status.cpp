// GameServer: how busy it is, on its status port and in its log.

#include <algorithm>

#include "app/crash_report.hpp"
#include "core/log.hpp"
#include "net/traffic.hpp"
#include "server/game_server.hpp"

namespace redgem::server {

namespace {

// An address and port as one reads them: an IPv6 address in brackets, as in [::1]:7778.
std::string shown(const std::string& address, std::uint16_t port) {
  const std::string host = address.find(':') == std::string::npos ? address : "[" + address + "]";
  return host + ":" + std::to_string(port);
}

}  // namespace

bool GameServer::open_status(std::string& error) {
  const StatusSettings& wanted = settings_.status;
  if (!wanted.port) return true;
  if (!status_port_.open(wanted.address, *wanted.port, error)) {
    error = "cannot open the status port: " + error;
    return false;
  }
  log::info("status on " + shown(wanted.address, status_port_.port()));
  return true;
}

ServerStatus GameServer::status() const {
  ServerStatus status;
  status.engine_version = crash::engine_version();
  status.uptime_seconds = clock().now() - started_at_;
  status.max_rooms = settings_.limits.max_rooms;
  status.max_players = settings_.limits.max_players;
  status.tick_seconds = tick_seconds();
  status.threads = threads_.size();
  status.max_threads = settings_.threads;
  status.traffic = traffic_.per_second();
  for (const Room& room : rooms_) {
    status.rooms.push_back({room.slot->players(), room.slot->frame_times(), room.slot->input_drops()});
  }
  status.totals = totals_shown(status);
  return status;
}

ServerTotals GameServer::totals_shown(const ServerStatus& status) const {
  ServerTotals totals = totals_;
  totals.peak_rooms_open = std::max(totals.peak_rooms_open, status.rooms.size());
  totals.peak_players = std::max(totals.peak_players, total_players(status));
  return totals;
}

void GameServer::note_peaks() {
  totals_.peak_rooms_open = std::max(totals_.peak_rooms_open, seats().size());
  totals_.peak_players = std::max(totals_.peak_players, player_count());
}

void GameServer::log_status() const { log::info(status_line(status())); }

void GameServer::report(float seconds) {
  note_peaks();
  traffic_.note(clock().now(), net::traffic_totals());
  status_port_.serve(seconds, [this] {
    const ServerStatus now = status();
    return StatusDocuments{status_json(now).dump(), status_metrics(now)};
  });
  log_when_due(seconds);
}

void GameServer::log_when_due(float seconds) {
  if (settings_.status.log_every_seconds == 0) return;
  since_status_logged_ += seconds;
  if (since_status_logged_ < static_cast<float>(settings_.status.log_every_seconds)) return;
  since_status_logged_ = 0.0f;
  log_status();
}

}  // namespace redgem::server
