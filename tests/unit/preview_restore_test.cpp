#include <doctest/doctest.h>

#include <cstdint>

#include "editor/preview_restore.hpp"

using namespace redgem;

namespace {
constexpr std::uint64_t kGeneration = 4;
constexpr std::uint64_t kEdited = 5;  // the preview changed while it was being sent
}  // namespace

TEST_CASE("a preview restore is pending from the game's end until the preview is sent") {
  PreviewRestore restore;
  CHECK_FALSE(restore.pending());
  restore.begin(kGeneration);
  CHECK(restore.pending());
  CHECK_FALSE(restore.restart_for(kGeneration));  // the same preview: what was readied is kept
  restore.cancel();
  CHECK_FALSE(restore.pending());
}

TEST_CASE("a preview edited while it is restored is readied again from the start") {
  PreviewRestore restore;
  restore.begin(kGeneration);
  CHECK(restore.restart_for(kEdited));
  CHECK_FALSE(restore.restart_for(kEdited));  // once: then that one is readied
  CHECK(restore.pending());
}

TEST_CASE("nothing restarts when no restore is under way") {
  PreviewRestore restore;
  CHECK_FALSE(restore.restart_for(kEdited));
}
