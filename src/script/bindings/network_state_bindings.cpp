// Network natives: what the session is like right now.

#include <mruby.h>
#include <mruby/array.h>

#include <optional>
#include <vector>

#include "core/config.hpp"
#include "net/network_session.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/network_bindings.hpp"

namespace redgem {
namespace {

constexpr const char* kReconnectWindow = "Network.reconnect_window";
constexpr const char* kInterestRadius = "Network.interest_radius";

mrb_value ids_value(mrb_state* mrb, const std::vector<int>& ids) {
  const mrb_value list = mrb_ary_new(mrb);
  for (const int id : ids) mrb_ary_push(mrb, list, mrb_int_value(mrb, id));
  return list;
}

mrb_value network_online(mrb_state* mrb, mrb_value) {
  return mrb_bool_value(network(mrb).state() == net::NetworkSession::State::Online);
}
mrb_value network_connecting(mrb_state* mrb, mrb_value) {
  return mrb_bool_value(network(mrb).state() == net::NetworkSession::State::Connecting);
}
mrb_value network_reconnecting(mrb_state* mrb, mrb_value) {
  return mrb_bool_value(network(mrb).state() == net::NetworkSession::State::Reconnecting);
}
// Network.reconnect_window = seconds: how long the game hosted here holds a dropped player's place.
mrb_value network_set_reconnect_window(mrb_state* mrb, mrb_value) {
  const mrb_float seconds = binding::float_arg(mrb);
  network(mrb).allow_reconnect(
      static_cast<float>(binding::from_to(mrb, seconds, 0.0, net::kMostReconnectWindowSeconds, kReconnectWindow)));
  return mrb_nil_value();
}
mrb_value network_reconnect_window(mrb_state* mrb, mrb_value) {
  return mrb_float_value(mrb, network(mrb).reconnect_window());
}
// Network.interest_radius = meters: how far a machine is told of the others' objects, hosting
// (net/interest.hpp); 0 tells every machine of every pose.
mrb_value network_set_interest_radius(mrb_state* mrb, mrb_value) {
  const mrb_float meters = binding::float_arg(mrb);
  network(mrb).set_interest_radius(
      static_cast<float>(binding::from_to(mrb, meters, 0.0, net::kMostInterestRadius, kInterestRadius)));
  return mrb_nil_value();
}
mrb_value network_interest_radius(mrb_state* mrb, mrb_value) {
  return mrb_float_value(mrb, network(mrb).interest_radius());
}
mrb_value network_hosting(mrb_state* mrb, mrb_value) { return mrb_bool_value(network(mrb).hosting()); }
mrb_value network_serving(mrb_state* mrb, mrb_value) { return mrb_bool_value(network(mrb).serving()); }
mrb_value network_id(mrb_state* mrb, mrb_value) { return mrb_int_value(mrb, network(mrb).id()); }
mrb_value network_port(mrb_state* mrb, mrb_value) { return mrb_int_value(mrb, network(mrb).port()); }
mrb_value network_peers(mrb_state* mrb, mrb_value) { return ids_value(mrb, network(mrb).peers()); }
mrb_value network_players(mrb_state* mrb, mrb_value) { return ids_value(mrb, network(mrb).players()); }
mrb_value network_send_hz(mrb_state* mrb, mrb_value) { return mrb_int_value(mrb, binding::context(mrb).send_hz); }
mrb_value network_time(mrb_state* mrb, mrb_value) { return mrb_float_value(mrb, network(mrb).clock()); }

// Network.__view_time = seconds or nil: the host time this machine shows the others at, for the
// messages it sends (NetworkSession::set_view_time).
mrb_value network_set_view_time(mrb_state* mrb, mrb_value) {
  mrb_value seconds = mrb_nil_value();
  mrb_get_args(mrb, "o", &seconds);
  if (mrb_nil_p(seconds)) {
    network(mrb).set_view_time(std::nullopt);
  } else {
    network(mrb).set_view_time(mrb_as_float(mrb, seconds));
  }
  return seconds;
}

// The network's clock, and when this machine shows the others (lag compensation).
void install_network_time_bindings(RClass* network_module, mrb_state* mrb) {
  mrb_define_module_function(mrb, network_module, "time", network_time, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "__view_time=", network_set_view_time, MRB_ARGS_REQ(1));
}

// Whether the game is online, and how it holds a dropped player's place.
void install_connection_functions(RClass* network_module, mrb_state* mrb) {
  mrb_define_module_function(mrb, network_module, "online?", network_online, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "connecting?", network_connecting, MRB_ARGS_NONE());
  // How long a game may hold a dropped player's place, at most (Network.reconnect_window=).
  mrb_define_const(mrb, network_module, "MOST_RECONNECT_WINDOW",
                   mrb_float_value(mrb, net::kMostReconnectWindowSeconds));
  mrb_define_module_function(mrb, network_module, "reconnecting?", network_reconnecting, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "reconnect_window=", network_set_reconnect_window, MRB_ARGS_REQ(1));
  mrb_define_module_function(mrb, network_module, "reconnect_window", network_reconnect_window, MRB_ARGS_NONE());
  // The largest interest radius a game may set (Network.interest_radius=).
  mrb_define_const(mrb, network_module, "MOST_INTEREST_RADIUS", mrb_float_value(mrb, net::kMostInterestRadius));
  mrb_define_module_function(mrb, network_module, "interest_radius=", network_set_interest_radius, MRB_ARGS_REQ(1));
  mrb_define_module_function(mrb, network_module, "interest_radius", network_interest_radius, MRB_ARGS_NONE());
}

// Who this machine is in the session, who else is in it, and how often poses go out.
void install_session_functions(RClass* network_module, mrb_state* mrb) {
  mrb_define_module_function(mrb, network_module, "host?", network_hosting, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "server?", network_serving, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "id", network_id, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "port", network_port, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "peers", network_peers, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "players", network_players, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, network_module, "send_hz", network_send_hz, MRB_ARGS_NONE());
  // The fewest and most poses a second an object's NetworkSync may send (its send_hz setting).
  mrb_define_const(mrb, network_module, "MIN_SEND_HZ", mrb_int_value(mrb, config::kMinSendHz));
  mrb_define_const(mrb, network_module, "MAX_SEND_HZ", mrb_int_value(mrb, config::kMaxSendHz));
  install_network_time_bindings(network_module, mrb);
}

}  // namespace

void install_network_state_bindings(RClass* network_module, mrb_state* mrb) {
  install_connection_functions(network_module, mrb);
  install_session_functions(network_module, mrb);
}

}  // namespace redgem
