// Network natives: where the objects this machine moves are (NetworkSync), and what their own
// animations do, sent to the others in a format of their own (net/pose_codec.hpp). They arrive as
// the $sync message (Network::SYNC).

#include <mruby.h>

#include <cstdint>
#include <optional>
#include <string>

#include "core/math.hpp"
#include "net/network_session.hpp"
#include "script/bindings/animation_sync.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/network_bindings.hpp"

namespace redgem {
namespace {

// The acked input number a pose carries: a whole number from 1, or none.
std::optional<std::int64_t> acked_of(mrb_value acked) {
  const bool numbered = mrb_integer_p(acked) && mrb_integer(acked) >= 1;
  if (!numbered) return std::nullopt;
  return static_cast<std::int64_t>(mrb_integer(acked));
}

// Network.__pose(key, position, rotation, animated = nil, acked = nil): true when it went (online,
// with a key a pose can carry). With `animated`, a GameObject, the pose also carries what its own
// animation does when that is news to the others; with `acked`, the number of the owner's last
// input command the host applied (NetworkSync authority: :host).
mrb_value network_pose(mrb_state* mrb, mrb_value) {
  const char* key = nullptr;
  mrb_int key_size = 0;
  mrb_value position;
  mrb_value rotation;
  mrb_value animated = mrb_nil_value();
  mrb_value acked = mrb_nil_value();
  mrb_get_args(mrb, "soo|oo", &key, &key_size, &position, &rotation, &animated, &acked);
  const Quat turned = quat_from_euler_degrees(binding::to_vec3(mrb, rotation));
  const std::string name(key, static_cast<std::size_t>(key_size));
  return mrb_bool_value(network(mrb).send_pose(name, binding::to_vec3(mrb, position), turned,
                                               animated_of(mrb, animated, name), acked_of(acked)));
}

}  // namespace

void install_network_pose_bindings(RClass* network_module, mrb_state* mrb) {
  mrb_define_module_function(mrb, network_module, "__pose", network_pose, MRB_ARGS_ARG(3, 2));
}

}  // namespace redgem
