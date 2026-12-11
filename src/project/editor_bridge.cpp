#include "project/editor_bridge.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "net/private_address.hpp"
#include "project/editor_bridge_wire.hpp"

namespace redgem::tools {
namespace {
using namespace bridge;

std::string listen_address(const std::string& asked) {
  if (asked.empty()) return net::kThisMachine;
  if (!bridge_address_allowed(asked)) throw std::runtime_error("the editor bridge listens on private addresses only");
  return asked;
}

// (Loopback as before the address could be chosen.)
net::Socket listener(const std::string& address) {
  std::string error;
  auto socket =
      address == net::kThisMachine ? net::Socket::listen_local(0, error) : net::Socket::listen_at(address, 0, error);
  if (!socket.valid()) throw std::runtime_error("cannot listen for local editor tools");
  return socket;
}

bool matches_game(const Address& address, const Json& asked) {
  if (!asked.value("game", Json()).is_string()) return false;
  const auto game = asked["game"].get<std::string>();
  if (game.find('\0') != std::string::npos) return false;
  return std::filesystem::equivalent(address.game, std::filesystem::u8path(game));
}

// One client: its hello, answered with the proof, then its request, answered with the result.
class Peer {
 public:
  explicit Peer(net::Socket socket, EditorBridgeClock clock)
      : socket_(std::move(socket)), clock_(std::move(clock)), started_(clock_()) {}
  bool pump(const Address& address, const mcp::Invoke& invoke) {
    if (clock_() - started_ > kTimeout) return false;
    if (!output_.empty()) return send();
    if (stage_ == Stage::Done) return false;
    return receive(address, invoke);
  }

 private:
  enum class Stage { Hello, Request, Done };

  // Writes what is waiting; false when the client went or everything of the last answer is out.
  bool send() {
    if (socket_.write(output_) == net::IoStatus::Closed) return false;
    return !output_.empty() || stage_ != Stage::Done;
  }
  bool receive(const Address& address, const mcp::Invoke& invoke) {
    if (socket_.read(input_, kMaxRequest) == net::IoStatus::Closed) return false;
    if (input_.size() > kMaxRequest) return false;
    if (!complete(input_)) return true;
    try {
      const Json asked = parse(take_line(input_));
      return stage_ == Stage::Hello ? greet(address, asked) : answer(address, invoke, asked);
    } catch (const std::exception&) {
      return false;  // malformed or unauthenticated peers get no protocol or credential detail
    }
  }
  bool greet(const Address& address, const Json& asked) {
    if (!asked.is_object() || !valid_nonce(asked.value("hello", Json()))) return false;
    output_ = encode({{"proof", server_proof(address.token, asked["hello"].get<std::string>())}});
    stage_ = Stage::Request;
    return true;
  }
  bool answer(const Address& address, const mcp::Invoke& invoke, const Json& asked) {
    if (!asked.is_object() || !same_token(address.token, asked.value("token", Json()))) return false;
    if (!matches_game(address, asked)) return false;
    if (!asked.value("name", Json()).is_string() || !asked.value("arguments", Json()).is_object()) return false;
    output_ = encode(invoke(asked["name"], asked["arguments"]));
    stage_ = Stage::Done;
    return output_.size() <= kMaxReply;
  }
  net::Socket socket_;
  Bytes input_, output_;
  EditorBridgeClock clock_;
  Clock::time_point started_;
  Stage stage_ = Stage::Hello;
};
}  // namespace

class EditorBridge::Impl {
 public:
  Impl(const std::filesystem::path& game, const std::filesystem::path& root, EditorBridgeClock clock,
       const std::string& host)
      : listener_(listener(host)),
        address_{std::filesystem::canonical(game), listener_.local_port(), random_token(), host},
        file_(address_, root),
        clock_(clock_or_steady(std::move(clock))) {}
  const std::filesystem::path& path() const { return file_.path(); }
  void tick(const mcp::Invoke& invoke) {
    accept();
    peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](Peer& peer) { return !peer.pump(address_, invoke); }),
                 peers_.end());
  }

 private:
  void accept() {
    if (peers_.size() == kMaxClients) return;
    net::Socket socket;
    if (listener_.accept(socket) == net::IoStatus::Ok) peers_.emplace_back(std::move(socket), clock_);
  }
  net::Socket listener_;
  Address address_;
  ConnectionFile file_;
  EditorBridgeClock clock_;
  std::vector<Peer> peers_;
};

bool bridge_address_allowed(const std::string& address) { return net::is_private_address(address); }

EditorBridge::EditorBridge(const std::filesystem::path& game, const std::filesystem::path& root,
                           EditorBridgeClock clock, const std::string& address)
    : impl_(std::make_unique<Impl>(game, root, std::move(clock), listen_address(address))) {}
EditorBridge::~EditorBridge() = default;
const std::filesystem::path& EditorBridge::connection_file() const { return impl_->path(); }
void EditorBridge::tick(const mcp::Invoke& invoke) { impl_->tick(invoke); }
}  // namespace redgem::tools
