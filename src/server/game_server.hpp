#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/engine.hpp"
#include "core/clock.hpp"
#include "core/config.hpp"
#include "net/rooms/lobby.hpp"
#include "net/wire.hpp"
#include "scene/scene_desc.hpp"
#include "server/room_choice.hpp"
#include "server/room_slot.hpp"
#include "server/room_thread.hpp"
#include "server/save_database.hpp"
#include "server/server_status.hpp"
#include "server/status_port.hpp"
#include "server/traffic_rate.hpp"

namespace redgem::server {

// Where games join a dedicated server unless told otherwise: the port a game is joined at by
// its address (Network::DEFAULT_PORT).
inline constexpr std::uint16_t kDefaultServerPort = net::kDefaultPort;
// How big a server is unless told otherwise, and at most: the players of one room (every place of
// a game but the host's, which is the server's; unless told, as many as the game holds: game.json's
// "network": {"max_players": N}), and the rooms open at once (each a whole game running: memory
// and time on the server).
inline constexpr int kGamesPlayers = 0;  // RoomLimits::max_players: as many as the game holds
inline constexpr int kMostPlayersPerRoom = net::kMaxPeers - 1;
inline constexpr int kDefaultMaxRooms = 8;
inline constexpr int kMostRooms = 64;
// The threads its rooms run on, at most: a room never needs more than one.
inline constexpr int kMostThreads = kMostRooms;
// Where a server keeps what its game saves (Save), unless told: a folder beside the game's,
// named after it with this ("games/platformer" -> "games/platformer-data"), holding a database
// (see SaveDatabase).
inline constexpr const char* kDataFolderSuffix = "-data";
inline constexpr const char* kSaveDatabaseName = "save.sqlite3";

// The folder beside the game's that keeps its saves on a server.
std::filesystem::path data_dir_beside(const std::filesystem::path& game_dir);
// How many threads this machine runs at once (its processors' cores): a server's rooms run on as
// many unless told otherwise.
int processor_count();

// Where a server's status is asked for unless told otherwise: this machine only.
inline constexpr const char* kDefaultStatusAddress = net::kThisMachine;
// The longest a server may be told to wait between two statuses in its log: a day.
inline constexpr int kMostStatusLogSeconds = 24 * 60 * 60;

// Whether, and where, a server says how busy it is (see server_status.hpp).
struct StatusSettings {
  std::optional<std::uint16_t> port;            // none: no status port (0 picks a free one)
  std::string address = kDefaultStatusAddress;  // in numbers, IPv4 or IPv6
  int log_every_seconds = 0;                    // 0: in the log only when asked (SIGUSR1)
};

// What a dedicated server is asked to be.
struct ServerSettings {
  std::filesystem::path game_dir;
  std::uint16_t port = kDefaultServerPort;  // 0 picks a free one (see GameServer::port)
  RoomLimits limits{kGamesPlayers, kDefaultMaxRooms};
  int connections_per_address = net::kDefaultConnectionsPerAddress;  // machines one address may connect
  std::filesystem::path data_dir;   // where Save is kept; empty: nothing is written (kept in memory for this run)
  int threads = processor_count();  // the threads the rooms run on, at most
  // What the network does to the datagrams each room sends: none, unless a test asks for a
  // share of them to be dropped on the way. (MCP's game_net impairs each guest's link instead,
  // so what a room sends meets that guest's own lag, jitter and drop.)
  net::DatagramImpairment impairment;
  StatusSettings status;
  // What the server's turns and its rooms keep to: a test's own clock in tests, which outlives the
  // server; the steady clock when null.
  Clock* clock = nullptr;
};

// A game played on a server with nobody at it (redgem-server): everyone joins, nobody hosts. One
// port, several rooms; each room is a match of its own, the game running with no window in an
// engine of its own (where Network.server? is true). A room opens for the first player who
// needs one and closes when its match ends: the game quits (Game.quit), or everyone left. Its
// players are told the game is gone, and the next ones get a new room, with a new game.
// The lobby (the port, and who goes to which room) runs on the thread that calls tick; each room
// runs on a thread of the server's (RoomThread), one room per thread while there are no more
// rooms than threads, so that rooms neither wait for each other nor share a core. What the game
// saves (Save) is the server's, kept in its data folder for every room at once and for the next
// time it runs (see SaveDatabase).
class GameServer {
 public:
  explicit GameServer(ServerSettings settings) : settings_(std::move(settings)) {}
  ~GameServer();
  GameServer(const GameServer&) = delete;
  GameServer& operator=(const GameServer&) = delete;

  // Reads the game, opens its saves, takes its TLS identity, opens the port and the status port
  // (when it has one); false with `error` when any cannot be done. Every connection is encrypted:
  // the identity is kept in the data folder (made there the first time), or made for this run
  // when the server has none.
  bool start(std::string& error);
  std::uint16_t port() const { return lobby_.port(); }
  // The fingerprint players pin the server by (hexadecimal digits, see net/secure/fingerprint.hpp);
  // empty before start.
  std::string fingerprint() const;
  // The lobby's turn: newcomers are heard and handed to their rooms, and the rooms whose match
  // ended are let go. (The rooms play on their own threads meanwhile, on the server's clock.)
  void tick(float seconds);
  // How many turns a second the lobby and every room take: the game's game.json "tick_hz" (read
  // by start), each turn a fixed step of the room's game.
  int tick_hz() const { return tick_hz_; }
  double tick_seconds() const { return config::tick_seconds(tick_hz_); }
  // The clock the server keeps to (see ServerSettings::clock).
  Clock& clock() const { return settings_.clock != nullptr ? *settings_.clock : steady_clock(); }
  // Ends every match (their players are told the game is gone), waits for the rooms' threads to
  // end, and closes the port.
  void stop();

  std::size_t room_count() const { return rooms_.size(); }
  std::size_t player_count() const;
  std::size_t thread_count() const { return threads_.size(); }
  // The port its status is asked for on; 0 when it has none.
  std::uint16_t status_port() const { return status_port_.port(); }
  // How busy it is now (from the lobby's thread, as tick).
  ServerStatus status() const;
  // Writes the status in the log.
  void log_status() const;
  // Runs `visitor` with the game of the room with that code, on the room's thread between two of
  // its frames, and waits for it. False when no room has that code, or it closed first.
  bool visit(const std::string& code, const std::function<void(Engine&)>& visitor);

 private:
  struct Room {
    std::shared_ptr<RoomSlot> slot;
    RoomThread* thread;

    // Whether it is still open, on `other`. (One that closed is let go at the lobby's next turn.)
    bool runs_on(const RoomThread& other) const { return thread == &other && !slot->closed(); }
  };

  // What game.json says the server keeps to: its tick, and its rooms' players unless told.
  void read_game_settings();
  bool open_saves(std::string& error);
  bool take_identity(std::string& error);
  // The lobby on the server's port, and the UDP port of the same number beside it (see
  // open_datagrams).
  bool open_lobby(std::string& error);
  // Without it the server still serves: every room's links go over TCP alone.
  void open_datagrams();
  bool open_status(std::string& error);
  // The status's share of the lobby's turn: the traffic noted, the status port served, and the
  // status logged when it is due.
  void report(float seconds);
  void log_when_due(float seconds);
  // The most rooms open and players in them at once, kept for the status (see ServerTotals).
  void note_peaks();
  // The totals as `status` shows them: its peaks never below what the document itself shows.
  ServerTotals totals_shown(const ServerStatus& status) const;
  void place(net::Arrival arrival);
  // A machine that reconnects goes back to the room it names, full or not (the place is its own):
  // the room's game checks its token. A room nobody has counts as a guess.
  void place_back(net::Arrival& arrival);
  // A newcomer with no place for it is told why, before it is hung up on.
  void turn_away_full(net::Arrival& arrival);
  // A newcomer asking for a room nobody has is hung up on, and kept out for a while.
  void turn_away_guess(net::Arrival& arrival);
  // Whether `room` took the machine: false when there is no room, or it closed meanwhile.
  static bool handed_to(Room* room, net::Arrival& arrival);
  // A room for a newcomer, not running yet (see run); nullptr when no code was found for it.
  Room* open_room();
  void run(Room& room);
  // The thread a new room goes to: one with no room, a new one while there may be more, or else
  // the one with the fewest rooms.
  RoomThread& thread_for_new_room();
  RoomThread* least_busy_thread() const;
  int rooms_on(const RoomThread& thread) const;
  bool needs_new_thread(const RoomThread* least_busy) const;
  Room* find_room(const std::string& code);
  std::vector<RoomSeats> seats() const;
  // How many from `address` the rooms hold.
  int players_from(const std::string& address) const;
  void forget_closed_rooms();

  ServerSettings settings_;
  SceneDesc scene_;                      // the game's first scene, read once: every room starts from it
  std::unique_ptr<SaveDatabase> saves_;  // shared by every room
  std::shared_ptr<const net::TlsIdentity> identity_;
  net::Lobby lobby_;
  std::shared_ptr<net::SharedDatagramPort> datagrams_;  // null: none could be opened
  std::vector<Room> rooms_;                             // in the order they opened
  std::vector<std::unique_ptr<RoomThread>> threads_;
  double started_at_ = 0.0;  // on the server's clock, when it started
  int tick_hz_ = config::kDefaultTickHz;
  StatusPort status_port_;
  TrafficRate traffic_;
  ServerTotals totals_;  // since the server started, for its status
  float since_status_logged_ = 0.0f;
};

}  // namespace redgem::server
