#include <doctest/doctest.h>

#include <string>

#include "core/string_helpers.hpp"

using redgem::ends_with;
using redgem::lowered;
using redgem::starts_with;
using redgem::trimmed;

TEST_CASE("lowered puts ASCII letters in small case and leaves the rest") {
  CHECK(lowered("Main Camera") == "main camera");
  CHECK(lowered("ABC xyz 123 .PNG") == "abc xyz 123 .png");
  CHECK(lowered("") == "");
  CHECK(lowered("already small") == "already small");
}

TEST_CASE("starts_with and ends_with, empty and longer parts included") {
  CHECK(starts_with("key:space", "key:"));
  CHECK(starts_with("key:space", ""));
  CHECK(starts_with("", ""));
  CHECK_FALSE(starts_with("key:space", "mouse:"));
  CHECK_FALSE(starts_with("key", "key:space"));
  CHECK(ends_with("hero.rb", ".rb"));
  CHECK(ends_with("hero.rb", ""));
  CHECK(ends_with("", ""));
  CHECK_FALSE(ends_with("hero.rb", ".png"));
  CHECK_FALSE(ends_with(".rb", "hero.rb"));
}

TEST_CASE("trimmed takes each place's own blanks off a text's ends") {
  CHECK(trimmed("  hero  ", " ") == "hero");
  CHECK(trimmed("\t hero \t", " \t") == "hero");        // a header's value
  CHECK(trimmed("..hero. .", " .") == "hero");          // a folder's name
  CHECK(trimmed("\r\n hero \n", " \t\r\n") == "hero");  // a command's answer
  CHECK(trimmed("  hero  ", " \t") == "hero");
  CHECK(trimmed("hero", " ") == "hero");
  CHECK(trimmed("", " ") == "");
  CHECK(trimmed("   ", " ") == "");
  CHECK(trimmed(" . . ", " .") == "");
  // The blanks of one end need not be the other's, and an empty set trims nothing off its end.
  CHECK(trimmed("  hero  ", " ", "") == "hero  ");                // a message's first line
  CHECK(trimmed("\t hero \t", " ", " \t\n\v\f\r") == "\t hero");  // a markdown line
  CHECK(trimmed("  \t", " ", " \t\n\v\f\r") == "");
  CHECK(trimmed("hero", "", "") == "hero");
}
