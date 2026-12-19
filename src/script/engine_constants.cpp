#include "script/engine_constants.hpp"

#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/variable.h>

#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <utility>

#include "script/ruby_classes.hpp"

namespace redgem {

namespace {

constexpr const char* kNameSeparator = ", ";
constexpr const char* kStuck = " (could not be put back)";
constexpr const char* kReassignedError =
    "EngineConstantError: a script cannot set the engine's constants to something else or remove them; put back: ";

using Found = std::vector<std::pair<mrb_sym, mrb_value>>;

// mrb_iv_foreach's visitor: keeps the constants among a class's variables.
int collect(mrb_state* mrb, mrb_sym name, mrb_value value, void* found) {
  if (ruby_classes::constant_name(mrb, name)) static_cast<Found*>(found)->emplace_back(name, value);
  return 0;  // (go on)
}

// One constant as remember() gathers it, before its owner and value are kept.
struct Entry {
  mrb_value owner;
  mrb_sym name;
  mrb_value value;
  std::string shown;
};

// A float's bits, as a whole number: NaN's bits are its own, though NaN is unequal to itself.
std::uint64_t float_bits(mrb_float value) {
  static_assert(sizeof(mrb_float) == sizeof(std::uint64_t));
  std::uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

// Whether `now` is still the remembered `kept`. A float constant may be NaN (Float::NAN), which
// mrb_obj_eq calls unequal to itself, so floats count as the same when their bits are.
bool same(mrb_state* mrb, mrb_value now, mrb_value kept) {
  if (mrb_obj_eq(mrb, now, kept)) return true;
  if (!mrb_float_p(now) || !mrb_float_p(kept)) return false;
  return float_bits(mrb_float(now)) == float_bits(mrb_float(kept));
}

// Whether `owner` still has the constant `name`, as `kept`.
bool intact(mrb_state* mrb, mrb_value owner, mrb_sym name, mrb_value kept) {
  RObject* holder = mrb_obj_ptr(owner);
  return mrb_obj_iv_defined(mrb, holder, name) && same(mrb, mrb_obj_iv_get(mrb, holder, name), kept);
}

struct Restoring {
  mrb_value owner;
  mrb_sym name;
  mrb_value value;
};

mrb_value set_constant(mrb_state* mrb, void* data) {
  const auto* restoring = static_cast<const Restoring*>(data);
  mrb_obj_iv_set(mrb, mrb_obj_ptr(restoring->owner), restoring->name, restoring->value);
  return mrb_nil_value();
}

// Sets the constant back; false when Ruby refused (a script froze its owner, no memory left).
bool put_back(mrb_state* mrb, mrb_value owner, mrb_sym name, mrb_value value) {
  Restoring restoring{owner, name, value};
  mrb_bool failed = FALSE;
  mrb_protect_error(mrb, set_constant, &restoring, &failed);
  return !failed;
}

// The constants gathered so far, the owners still to walk (with the path to each), and the
// owners already walked.
struct Gathering {
  std::vector<Entry> entries;
  std::vector<std::pair<mrb_value, std::string>> waiting;
  std::unordered_set<RClass*> walked;
};

// The constants of one owner, gathered; each class or module among them waits to be walked into,
// unless it was walked already (one reached by two names is walked once, under the first).
void gather_from(mrb_state* mrb, Gathering& gathering, mrb_value owner, const std::string& path) {
  Found found;
  mrb_iv_foreach(mrb, owner, collect, &found);
  for (const auto& [name, value] : found) {
    std::string shown = path.empty() ? mrb_sym_name(mrb, name) : path + "::" + mrb_sym_name(mrb, name);
    gathering.entries.push_back({owner, name, value, shown});
    const bool holder = mrb_type(value) == MRB_TT_CLASS || mrb_type(value) == MRB_TT_MODULE;
    if (holder && gathering.walked.insert(mrb_class_ptr(value)).second) {
      gathering.waiting.emplace_back(value, std::move(shown));
    }
  }
}

// Every constant there is, gathered before any is kept: nothing is allocated in Ruby while the
// variables are walked, and every owner and value gathered stays reachable from the top level
// until it is kept. The walk goes into each class and module found, so the constants inside them
// are gathered too; Object is not walked into again, as its constants are the top level's.
std::vector<Entry> gather_constants(mrb_state* mrb) {
  Gathering gathering;
  gathering.walked.insert(mrb->object_class);
  gathering.waiting.emplace_back(mrb_obj_value(mrb->object_class), std::string());
  for (std::size_t next = 0; next < gathering.waiting.size(); ++next) {
    const mrb_value owner = gathering.waiting[next].first;
    const std::string path = gathering.waiting[next].second;  // copied: waiting grows while this owner is walked
    gather_from(mrb, gathering, owner, path);
  }
  return std::move(gathering.entries);
}

}  // namespace

void EngineConstants::remember(mrb_state* mrb) {
  const std::vector<Entry> entries = gather_constants(mrb);
  kept_ = mrb_ary_new(mrb);
  mrb_obj_ptr(kept_)->c = nullptr;  // (out of ObjectSpace's reach, as the host's other roots)
  mrb_gc_register(mrb, kept_);
  for (const Entry& entry : entries) {
    watched_.push_back({entry.name, entry.shown, false});
    mrb_ary_push(mrb, kept_, entry.owner);
    mrb_ary_push(mrb, kept_, entry.value);
  }
}

std::vector<std::string> EngineConstants::restore(mrb_state* mrb) {
  std::vector<std::string> restored;
  for (std::size_t i = 0; i < watched_.size(); ++i) {
    const mrb_value owner = mrb_ary_ref(mrb, kept_, static_cast<mrb_int>(2 * i));
    const mrb_value kept = mrb_ary_ref(mrb, kept_, static_cast<mrb_int>(2 * i + 1));
    if (intact(mrb, owner, watched_[i].name, kept)) continue;
    if (put_back(mrb, owner, watched_[i].name, kept)) {
      restored.push_back(watched_[i].shown);
    } else if (!watched_[i].stuck) {
      watched_[i].stuck = true;
      restored.push_back(watched_[i].shown + kStuck);
    }
  }
  return restored;
}

std::string reassigned_constants_error(const std::vector<std::string>& names) {
  std::string listed;
  for (const std::string& name : names) listed += (listed.empty() ? "" : kNameSeparator) + name;
  return kReassignedError + listed;
}

}  // namespace redgem
