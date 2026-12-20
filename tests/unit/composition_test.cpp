#include <doctest/doctest.h>

#include <string>

#include "input/composition.hpp"
#include "input/input.hpp"

using namespace redgem;

TEST_CASE("a composition's pre-edit text changes as the player types") {
  CompositionTracker tracker;
  CHECK_FALSE(tracker.current().active());
  tracker.update("か", 3);
  CHECK(tracker.current().preedit == "か");
  CHECK(tracker.current().cursor == 3);
  tracker.update("かな", 3);
  CHECK(tracker.current().preedit == "かな");
  CHECK(tracker.current().active());
}

TEST_CASE("a commit hands over finished text and leaves no pre-edit behind") {
  CompositionTracker tracker;
  tracker.update("かな", 6);
  tracker.commit("仮名");
  CHECK_FALSE(tracker.current().active());
  CHECK(tracker.take_committed() == "仮名");
  CHECK(tracker.take_committed().empty());
  // A commit may leave a new pre-edit behind, for the next word.
  tracker.update("か", 3);
  tracker.commit("仮");
  tracker.update("な", 3);
  CHECK(tracker.current().preedit == "な");
  CHECK(tracker.take_committed() == "仮");
}

TEST_CASE("a composition called off leaves nothing, committed or composed") {
  CompositionTracker tracker;
  tracker.update("かな", 6);
  tracker.end();
  CHECK_FALSE(tracker.current().active());
  CHECK(tracker.take_committed().empty());
}

TEST_CASE("a composition's cursor stays inside its pre-edit text, on a letter") {
  CompositionTracker tracker;
  tracker.update("かな", 99);
  CHECK(tracker.current().cursor == 6);
  tracker.update("かな", 4);  // inside the second letter's bytes
  CHECK(tracker.current().cursor == 3);
  tracker.update("かな", 0);
  CHECK(tracker.current().cursor == 0);
}

TEST_CASE("the frame's input carries the composition apart from the typed text") {
  ScriptedInputSource source;
  InputState input;
  source.type_text("a");
  source.set_composition({"かな", 6});
  input.update(source);
  CHECK(input.typed_text() == "a");
  CHECK(input.composition().preedit == "かな");
  CHECK(input.composition().cursor == 6);
  source.set_composition({});
  source.type_text("仮名");
  input.update(source);
  CHECK(input.typed_text() == "仮名");
  CHECK_FALSE(input.composition().active());
}
