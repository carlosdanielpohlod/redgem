// The properties of an object the engine reads, checked as the tools set them, and listed in the
// docs as they are.

#include <doctest/doctest.h>

#include <fstream>
#include <sstream>
#include <string>

#include "project/prop_words.hpp"

using namespace redgem;
using namespace redgem::tools;

namespace {

bool takes(const std::string& key, const PropertyValue& value, bool environment = false) {
  return prop_value_problem(key, value, environment).empty();
}

std::string doc(const char* name) {
  std::ifstream in(std::string(REDGEM_SOURCE_DIR) + "/docs/" + name);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

}  // namespace

TEST_CASE("a property the engine reads takes only the values it can read") {
  CHECK(takes("body", std::string("dynamic")));
  CHECK(prop_value_problem("body", std::string("dynamc"), false) ==
        "body is one of static, dynamic, kinematic, character, vehicle, not dynamc");
  CHECK(takes("trigger", true));
  CHECK(takes("visible", 0.0));  // (Blender stores a toggle as 0 or 1)
  CHECK_FALSE(takes("visible", std::string("no")));
  CHECK(takes("mass", 2.5));
  CHECK(prop_value_problem("mass", -1.0, false) == "mass takes a number from 0.001 to 1000000, not -1");
  CHECK_FALSE(takes("mass", std::string("heavy")));
  CHECK(takes("tint", std::string("#ff8800")));
  CHECK_FALSE(takes("tint", std::string("orange")));
  CHECK(takes("tag", std::string("coin")));
  CHECK_FALSE(takes("tag", 5.0));
  CHECK(takes("lod_level", 2.0));
  CHECK_FALSE(takes("lod_level", 1.5));
  CHECK_FALSE(takes("joint_damping", 2.0));
  CHECK(takes("redline_rpm", 9000.0));
  CHECK_FALSE(takes("redline_rpm", 1000.0));
  CHECK(takes("shift_up_rpm", 8000.0));
  CHECK_FALSE(takes("shift_down_rpm", 0.0));
  CHECK(takes("joint_low", -90.0));
}

TEST_CASE("a property of the game's own takes anything, and an environment's settings are checked") {
  CHECK(takes("speed", std::string("fast")));
  CHECK(takes("fog_density", -1.0));  // (not an environment object: a property of the game's)
  CHECK_FALSE(takes("fog_density", -1.0, true));
  CHECK(takes("fog_density", 0.02, true));
}

TEST_CASE("the docs list every property word the tools check") {
  const std::string listed = doc("mcp.md");
  for (const std::string& key : prop_word_keys()) {
    CAPTURE(key);
    CHECK(listed.find("`" + key + "`") != std::string::npos);
  }
}
