// Network natives for input commands (network_inputs.rb): how long a command is as it travels,
// and what the host dropped of the others' commands (NetworkSession::input_drops).

#include <cstdint>

#include <mruby.h>
#include <mruby/hash.h>

#include <nlohmann/json.hpp>

#include "net/network_session.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/message_values.hpp"
#include "script/bindings/network_bindings.hpp"

namespace redgem {
namespace {

using namespace binding;

mrb_value count_value(mrb_state* mrb, std::int64_t count) { return mrb_int_value(mrb, static_cast<mrb_int>(count)); }

// Network.__input_bytes(data): how many bytes a command takes as it travels (MessagePack); a
// TypeError, as Network.emit's, for what cannot travel.
mrb_value network_input_bytes(mrb_state* mrb, mrb_value) {
  mrb_value data;
  mrb_get_args(mrb, "o", &data);
  return mrb_int_value(mrb, static_cast<mrb_int>(nlohmann::json::to_msgpack(json_from(mrb, data)).size()));
}

// Network.__inputs_dropped(old, overflow, caught_up, oversized): the host's scripts dropped these.
mrb_value network_inputs_dropped(mrb_state* mrb, mrb_value) {
  mrb_int old = 0, overflow = 0, caught_up = 0, oversized = 0;
  mrb_get_args(mrb, "iiii", &old, &overflow, &caught_up, &oversized);
  network(mrb).note_dropped_inputs({old, overflow, caught_up, oversized});
  return mrb_nil_value();
}

// Network.input_stats: {old:, overflow:, caught_up:, oversized:}, the commands the host dropped.
mrb_value network_input_stats(mrb_state* mrb, mrb_value) {
  const net::InputDrops& drops = network(mrb).input_drops();
  mrb_value stats = mrb_hash_new(mrb);
  set_entry(mrb, stats, "old", count_value(mrb, drops.old));
  set_entry(mrb, stats, "overflow", count_value(mrb, drops.overflow));
  set_entry(mrb, stats, "caught_up", count_value(mrb, drops.caught_up));
  set_entry(mrb, stats, "oversized", count_value(mrb, drops.oversized));
  return stats;
}

}  // namespace

void install_network_input_bindings(RClass* network_module, mrb_state* mrb) {
  // Bytes a command takes at most as it travels: the host refuses a longer one.
  mrb_define_const(mrb, network_module, "MAX_INPUT_BYTES",
                   mrb_int_value(mrb, static_cast<mrb_int>(net::kMaxInputBytes)));
  mrb_define_module_function(mrb, network_module, "__input_bytes", network_input_bytes, MRB_ARGS_REQ(1));
  mrb_define_module_function(mrb, network_module, "__inputs_dropped", network_inputs_dropped, MRB_ARGS_REQ(4));
  mrb_define_module_function(mrb, network_module, "input_stats", network_input_stats, MRB_ARGS_NONE());
}

}  // namespace redgem
