// Network natives: hosting and joining a game, sending messages, what the session is like.

#include "script/bindings/network_bindings.hpp"

#include <mruby.h>

#include <limits>
#include <string>

#include "core/log.hpp"
#include "core/ports.hpp"
#include "net/discovery/lan_discovery.hpp"
#include "net/network_session.hpp"
#include "net/wire.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"
#include "script/bindings/message_values.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr const char* kUnavailable = "Network is only available while a game runs";

bool is_a_port(mrb_int port) { return port >= 0 && port <= kLargestPort; }

// (Made once and kept: mrb_raise leaves the function without running destructors.)
const std::string& port_refusal() {
  static const std::string refusal = "a port is a number from 0 to " + std::to_string(kLargestPort);
  return refusal;
}

bool fits_an_int(mrb_int number) {
  return number >= std::numeric_limits<int>::min() && number <= std::numeric_limits<int>::max();
}

// What a native answers when what it was asked to start did not: false, with the reason logged.
mrb_value not_started(const std::string& failure, const std::string& error) {
  log::warning(failure + ": " + error);
  return mrb_false_value();
}

// Lets machines on the same network find the hosted game, under `name` (the game's title when empty).
void announce_hosted_game(mrb_state* mrb, const char* name, mrb_int discovery_port) {
  const std::string shown = *name != '\0' ? std::string(name) : context(mrb).game_title;
  if (!discovery(mrb).announce(shown, network(mrb).port(), port_arg(mrb, discovery_port))) {
    log::warning("the game is hosted, but machines nearby will not find it by themselves: they join by its address");
  }
}

// Hosts a game on `port` that proves itself with an identity made for it (Network.fingerprint);
// false, with `error`, when either cannot be.
bool host_encrypted(mrb_state* mrb, std::uint16_t port, int waiting, std::string& error) {
  const auto identity = net::TlsIdentity::generate(error);
  return identity != nullptr && network(mrb).host(port, error, waiting, identity);
}

// How many machines from one address may wait to be let in at once, as a script asked: an
// ArgumentError for a number Network.host does not take (asked before the game it is in is left).
mrb_value network_waiting_per_address(mrb_state* mrb, mrb_value) {
  mrb_int asked = 0;
  mrb_get_args(mrb, "i", &asked);
  from_to(mrb, static_cast<mrb_float>(asked), 1.0, static_cast<mrb_float>(net::kMaxWaitingLinks),
          "Network.host's waiting_per_address");
  return mrb_int_value(mrb, asked);
}

// True when the game is being hosted; false (with the reason logged) when the port cannot be used.
// `visible` lets machines on the same network find it; `waiting` is checked already.
mrb_value network_host(mrb_state* mrb, mrb_value) {
  mrb_int port = 0, discovery_port = 0, waiting = 0;
  const char* name = nullptr;
  mrb_bool visible = true;
  mrb_get_args(mrb, "izbii", &port, &name, &visible, &discovery_port, &waiting);
  std::string error;
  discovery(mrb).stop_announcing();  // whatever game was hosted before is no longer there to find
  if (!host_encrypted(mrb, port_arg(mrb, port), static_cast<int>(waiting), error)) {
    return not_started("cannot host a game on port " + std::to_string(port), error);
  }
  if (visible) announce_hosted_game(mrb, name, discovery_port);
  return mrb_true_value();
}

// Opens a room on a relay, or joins one by its code. True when it started (the outcome comes as an event).
mrb_value network_host_room(mrb_state* mrb, mrb_value) {
  const char* address = nullptr;
  const char* fingerprint = nullptr;
  mrb_int port = 0;
  mrb_get_args(mrb, "ziz!", &address, &port, &fingerprint);
  const std::uint16_t relay_port = port_arg(mrb, port);
  const net::TlsTrust trust = trust_arg(mrb, fingerprint, address, relay_port);
  std::string error;
  if (network(mrb).host_room(address, relay_port, error, trust)) return mrb_true_value();
  return not_started(std::string("cannot reach the relay at ") + address, error);
}

mrb_value network_join_room(mrb_state* mrb, mrb_value) {
  const char* address = nullptr;
  const char* code = nullptr;
  const char* fingerprint = nullptr;
  mrb_int port = 0;
  mrb_value auth;
  mrb_get_args(mrb, "zizoz!", &address, &port, &code, &auth, &fingerprint);
  const std::uint16_t server_port = port_arg(mrb, port);
  const net::TlsTrust trust = trust_arg(mrb, fingerprint, address, server_port);
  std::string error;
  if (network(mrb).join_room(address, server_port, code, error, auth_arg(mrb, auth), trust)) return mrb_true_value();
  return not_started(std::string("cannot join room ") + code + " at " + address, error);
}

// The code of the room this game is in, or nil for a game hosted directly.
mrb_value network_room(mrb_state* mrb, mrb_value) {
  const std::string& room = network(mrb).room();
  return room.empty() ? mrb_nil_value() : text_value(mrb, room);
}

// True when the join started (its outcome comes as an event); false when the address means nothing.
mrb_value network_join(mrb_state* mrb, mrb_value) {
  const char* address = nullptr;
  const char* fingerprint = nullptr;
  mrb_int port = 0;
  mrb_value auth;
  mrb_get_args(mrb, "zioz!", &address, &port, &auth, &fingerprint);
  const std::uint16_t host_port = port_arg(mrb, port);
  const net::TlsTrust trust = trust_arg(mrb, fingerprint, address, host_port);
  std::string error;
  if (network(mrb).join(address, host_port, error, auth_arg(mrb, auth), trust)) return mrb_true_value();
  return not_started(std::string("cannot join ") + address, error);
}

mrb_value network_leave(mrb_state* mrb, mrb_value) {
  discovery(mrb).stop_announcing();
  network(mrb).leave();
  return mrb_nil_value();
}

// Whom a message goes to, as the int the session takes: a number past that is no machine's id,
// and cut down to one it could be everyone's (kEveryone) or the host's.
int recipient_arg(mrb_state* mrb, mrb_int to) {
  if (!fits_an_int(to)) mrb_raise(mrb, E_ARGUMENT_ERROR, "no machine has that id");
  return static_cast<int>(to);
}

mrb_value network_emit(mrb_state* mrb, mrb_value) {
  const char* name = nullptr;
  mrb_value data;
  mrb_int to = 0;
  mrb_get_args(mrb, "zoi", &name, &data, &to);
  if (std::string(name).size() > net::kMaxNameBytes) mrb_raise(mrb, E_ARGUMENT_ERROR, "a message's name is too long");
  const int recipient = recipient_arg(mrb, to);
  return mrb_bool_value(network(mrb).send(name, json_from(mrb, data), recipient));
}

// The numbers and names a game and the engine must agree on, the engine's own (see
// ruby/engine/network.rb): the ports machines meet on, whom a message goes to, how many
// machines one game holds, and what a machine's input commands are called.
void install_connection_constants(RClass* network_module, mrb_state* mrb) {
  mrb_define_const(mrb, network_module, "DEFAULT_PORT", mrb_int_value(mrb, net::kDefaultPort));
  mrb_define_const(mrb, network_module, "DEFAULT_RELAY_PORT", mrb_int_value(mrb, net::kDefaultRelayPort));
  mrb_define_const(mrb, network_module, "DISCOVERY_PORT", mrb_int_value(mrb, net::kDiscoveryPort));
  mrb_define_const(mrb, network_module, "EVERYONE", mrb_int_value(mrb, net::kEveryone));
  mrb_define_const(mrb, network_module, "HOST", mrb_int_value(mrb, net::kHostId));
  mrb_define_const(mrb, network_module, "MAX_PEERS", mrb_int_value(mrb, net::kMaxPeers));
  mrb_define_const(mrb, network_module, "INPUT", mrb_obj_freeze(mrb, mrb_str_new_cstr(mrb, net::kInputMessageName)));
  mrb_define_const(mrb, network_module, "INPUT_ACK",
                   mrb_obj_freeze(mrb, mrb_str_new_cstr(mrb, net::kInputAckMessageName)));
  // How many machines from one address may wait to be let in at once: unless the game says, and at most.
  mrb_define_const(mrb, network_module, "WAITING_PER_ADDRESS", mrb_int_value(mrb, net::kDefaultWaitingPerAddress));
  mrb_define_const(mrb, network_module, "MOST_WAITING_PER_ADDRESS", mrb_int_value(mrb, net::kMaxWaitingLinks));
}

void install_connection_bindings(RClass* network_module, mrb_state* mrb) {
  install_connection_constants(network_module, mrb);
  mrb_define_module_function(mrb, network_module, "__waiting_per_address", network_waiting_per_address,
                             MRB_ARGS_REQ(1));
  mrb_define_module_function(mrb, network_module, "__host", network_host, MRB_ARGS_REQ(5));
  mrb_define_module_function(mrb, network_module, "__host_room", network_host_room, MRB_ARGS_REQ(3));
  mrb_define_module_function(mrb, network_module, "__join_room", network_join_room, MRB_ARGS_REQ(5));
  mrb_define_module_function(mrb, network_module, "room", network_room, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "__join", network_join, MRB_ARGS_REQ(4));
  mrb_define_module_function(mrb, network_module, "__emit", network_emit, MRB_ARGS_REQ(3));
  mrb_define_module_function(mrb, network_module, "__leave", network_leave, MRB_ARGS_NONE());
}

}  // namespace

net::NetworkSession& network(mrb_state* mrb) { return binding::required(mrb, context(mrb).network, kUnavailable); }
net::LanDiscovery& discovery(mrb_state* mrb) { return binding::required(mrb, context(mrb).discovery, kUnavailable); }

std::uint16_t port_arg(mrb_state* mrb, mrb_int port) {
  if (!is_a_port(port)) mrb_raise(mrb, E_ARGUMENT_ERROR, port_refusal().c_str());
  return static_cast<std::uint16_t>(port);
}

void install_network_bindings(mrb_state* mrb) {
  RClass* network_module = mrb_define_module(mrb, "Network");
  install_connection_bindings(network_module, mrb);
  install_network_security_bindings(network_module, mrb);
  install_network_approval_bindings(network_module, mrb);
  install_network_search_bindings(network_module, mrb);
  install_network_state_bindings(network_module, mrb);
  install_network_pose_bindings(network_module, mrb);
  install_network_movement_bindings(network_module, mrb);
  install_network_input_bindings(network_module, mrb);
}

}  // namespace redgem
