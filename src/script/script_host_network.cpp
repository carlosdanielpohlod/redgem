// Handing what happens on the network to the scripts listening for it.

#include <mruby.h>

#include "core/safe_path.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/message_values.hpp"
#include "script/script_host.hpp"

namespace redgem {

namespace {

constexpr const char* kNetworkModule = "Network";
// What forgets the handlers of a scene when another takes its place (Input: a capture waiting;
// Interaction: the scene's Interactables and Interactors too; Perception: the scene's senses;
// Dialogue: the conversations, which end with the scene; Quests: the game's checks; QuestMarkers:
// where the game says objectives happen, and how it draws them).
constexpr const char* kResettingModules[] = {kNetworkModule, "HTTP",     "Input",         "Game",   "Interaction",
                                             "Perception",   "Dialogue", "GameVariables", "Quests", "QuestMarkers"};
constexpr const char* kNetworkEventEntry = "__event";
constexpr const char* kSceneResetEntry = "__scene_reset";
constexpr const char* kLevelTickEntry = "__level_tick";

// What Ruby calls each kind of network event.
struct EventName {
  net::NetworkEvent::Kind kind;
  const char* name;
};
constexpr const char* kMessageEvent = "message";
constexpr EventName kEventNames[] = {
    {net::NetworkEvent::Kind::Connected, "connected"},
    {net::NetworkEvent::Kind::Failed, "failed"},
    {net::NetworkEvent::Kind::Disconnected, "disconnected"},
    {net::NetworkEvent::Kind::PeerJoined, "joined"},
    {net::NetworkEvent::Kind::PeerLeft, "left"},
    {net::NetworkEvent::Kind::Message, kMessageEvent},
    {net::NetworkEvent::Kind::Approval, "approval"},
    {net::NetworkEvent::Kind::Reconnecting, "reconnecting"},
    {net::NetworkEvent::Kind::Reconnected, "reconnected"},
    {net::NetworkEvent::Kind::Lost, "lost"},
    {net::NetworkEvent::Kind::HostChanged, "host_changed"},
};

const char* network_event_name(net::NetworkEvent::Kind kind) {
  for (const EventName& known : kEventNames) {
    if (known.kind == kind) return known.name;
  }
  return kMessageEvent;
}

// A network event as what Network.__event takes. This makes Ruby values, which can fail: only
// for where Ruby errors are caught.
// The last of an event's arguments: a message's time on the host's clock (nil without one), or an
// approval's ticket.
mrb_value event_detail(mrb_state* mrb, const net::NetworkEvent& event) {
  if (event.kind != net::NetworkEvent::Kind::Message) return mrb_int_value(mrb, event.ticket);
  return event.time ? mrb_float_value(mrb, *event.time) : mrb_nil_value();
}

std::vector<mrb_value> event_arguments(mrb_state* mrb, const net::NetworkEvent& event) {
  return {mrb_symbol_value(mrb_intern_cstr(mrb, network_event_name(event.kind))), mrb_int_value(mrb, event.peer),
          binding::text_value(mrb, event.name), value_from(mrb, event.data), event_detail(mrb, event)};
}

}  // namespace

void ScriptHost::scene_was_reset() {
  for (const char* name : kResettingModules) {
    const RubyResult result = vm_.call(module_named(name), kSceneResetEntry);
    if (!result.ok) report_error(std::string("resetting the handlers of ") + name, result.error);
  }
}

void ScriptHost::wait_for_level(float unscaled_delta) {
  const int arena = mrb_gc_arena_save(vm_.state());
  const RubyResult result =
      vm_.call(module_named(kNetworkModule), kLevelTickEntry, {mrb_float_value(vm_.state(), unscaled_delta)});
  mrb_gc_arena_restore(vm_.state(), arena);
  if (!result.ok) report_error("the network's level change", result.error);
}

void ScriptHost::dispatch(const net::NetworkEvent& event) {
  mrb_state* mrb = vm_.state();
  const int arena = mrb_gc_arena_save(mrb);
  // What another machine sent becomes Ruby values inside the protected call: should there be no
  // memory for them, that is one message lost, not the game.
  const RubyResult result = vm_.call_with(module_named(kNetworkModule), kNetworkEventEntry,
                                          [&event](mrb_state* vm) { return event_arguments(vm, event); });
  mrb_gc_arena_restore(mrb, arena);
  if (result.ok) return;
  // A failing handler does not take the game down, nor the connection. (The message's name is the
  // other machine's choice: it is shown with nothing in it that fakes log lines.)
  const std::string handler = std::string(network_event_name(event.kind)) + " " + printable(event.name);
  report_error("a Network handler (" + handler + ")", result.error);
}

}  // namespace redgem
