// GameServer: starting and stopping, and the lobby's turn.

#include "server/game_server.hpp"

#include <algorithm>
#include <thread>
#include <variant>

#include "app/game_settings.hpp"
#include "app/scene_files.hpp"
#include "core/files.hpp"
#include "core/log.hpp"

namespace redgem::server {

namespace {

constexpr std::uint16_t kAnyFreePort = 0;

}  // namespace

std::filesystem::path data_dir_beside(const std::filesystem::path& game_dir) {
  const std::filesystem::path game = normalized_folder(game_dir);
  return game.parent_path() / (game.filename().string() + kDataFolderSuffix);
}

bool GameServer::start(std::string& error) {
  auto scene = read_game_scene(settings_.game_dir, TerrainReading::Weights);  // (nothing is drawn here)
  if (const auto* failed = std::get_if<std::string>(&scene)) {
    error = *failed;
    return false;
  }
  scene_ = std::move(std::get<SceneDesc>(scene));
  read_game_settings();
  started_at_ = clock().now();
  return open_saves(error) && take_identity(error) && open_lobby(error) && open_status(error);
}

bool GameServer::open_lobby(std::string& error) {
  if (!lobby_.open(settings_.port, error, settings_.connections_per_address, identity_)) return false;
  open_datagrams();
  return true;
}

void GameServer::open_datagrams() {
  std::string error;
  datagrams_ = net::SharedDatagramPort::open(lobby_.port(), error);
  if (datagrams_ != nullptr) return;
  // (The players are told the port in their offers: any free one works where the firewall lets it.)
  datagrams_ = net::SharedDatagramPort::open(kAnyFreePort, error);
  const std::string taken = "UDP port " + std::to_string(lobby_.port()) + " is taken (" + error + ")";
  if (datagrams_ == nullptr) return log::warning(taken + ": poses and input commands go over TCP");
  log::warning(taken + ": poses and input commands go over UDP " + std::to_string(datagrams_->port()));
}

void GameServer::read_game_settings() {
  const GameManifest game = read_game_manifest(settings_.game_dir);
  if (!game.tick_hz_error.empty()) log::warning(game.tick_hz_error);
  if (!game.max_players_error.empty()) log::warning(game.max_players_error);
  tick_hz_ = game.settings.tick_hz;
  if (settings_.limits.max_players == kGamesPlayers) settings_.limits.max_players = game.settings.max_players;
}

bool GameServer::take_identity(std::string& error) {
  const std::filesystem::path& folder = settings_.data_dir;
  identity_ = folder.empty() ? net::TlsIdentity::generate(error) : net::TlsIdentity::kept_in(folder, error);
  if (identity_ == nullptr) error = "cannot take the server's TLS identity: " + error;
  return identity_ != nullptr;
}

std::string GameServer::fingerprint() const { return identity_ != nullptr ? identity_->fingerprint() : std::string(); }

bool GameServer::open_saves(std::string& error) {
  const std::filesystem::path& folder = settings_.data_dir;
  saves_ = SaveDatabase::open(folder.empty() ? folder : folder / kSaveDatabaseName, error);
  if (saves_ == nullptr) error = "cannot keep the game's saves: " + error;
  return saves_ != nullptr;
}

void GameServer::tick(float seconds) {
  const auto in_rooms = [this](const std::string& address) { return players_from(address); };
  // (Before placing anyone: a room that closed since the last turn holds no place any more.)
  forget_closed_rooms();
  for (net::Arrival& arrival : lobby_.poll(seconds, in_rooms)) place(std::move(arrival));
  forget_closed_rooms();
  report(seconds);
}

GameServer::~GameServer() { stop(); }

void GameServer::stop() {
  // (All asked first: each ends after a turn's wait, and they wait out theirs together.)
  for (auto& thread : threads_) thread->ask_to_stop();
  for (auto& thread : threads_) thread->stop();
  threads_.clear();
  rooms_.clear();
  lobby_.close();
  status_port_.close();
}

std::size_t GameServer::player_count() const {
  std::size_t players = 0;
  for (const Room& room : rooms_) players += room.slot->players();
  return players;
}

bool GameServer::visit(const std::string& code, const std::function<void(Engine&)>& visitor) {
  Room* room = find_room(code);
  return room != nullptr && room->slot->visit(visitor);
}

int GameServer::players_from(const std::string& address) const {
  int players = 0;
  for (const Room& room : rooms_) players += room.slot->links_from(address);
  return players;
}

void GameServer::forget_closed_rooms() {
  // (A room closes on its own thread, which lets go of its game: here only its place is freed.)
  rooms_.erase(std::remove_if(rooms_.begin(), rooms_.end(), [](const Room& room) { return room.slot->closed(); }),
               rooms_.end());
}

int processor_count() { return std::max(1, static_cast<int>(std::thread::hardware_concurrency())); }

}  // namespace redgem::server
