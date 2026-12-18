// Sky pictures kept on the card for a swap back (render/sky_cache.hpp): swapping between skies
// loads each once, a file changed on disk is loaded anew, and what is kept is bounded.

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "render/sky_cache.hpp"
#include "render/sky_picture.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using namespace redgem::render_detail;

namespace {

constexpr std::uint32_t kWidest = 8192;
constexpr std::size_t kRoomy = 1024;  // bytes: more than any stand-in sky below

// A stand-in for a sky on the card: which loading made it, so a reload is told from a keeping.
struct FakeSky {
  int loading = 0;
};

void write_file(const std::filesystem::path& file, const std::string& bytes) {
  std::ofstream out(file, std::ios::binary);
  out << bytes;
}

// The renderer's swap, with the card and the light worked out left out: the sky being drawn is
// held apart, the one it replaces is put away, and a sky asked for is taken from the keeping
// when its file is unchanged and loaded (counted) otherwise.
struct Swapping {
  explicit Swapping(std::filesystem::path folder) : folder(std::move(folder)) {}

  void use(const std::string& name, std::uint32_t widest = kWidest) {
    if (drawn && drawn->folder == folder && drawn->name == name && drawn->widest == widest) return;
    SkyCacheKey key{folder, name, widest, name.empty() ? std::nullopt : sky_picture_stamp(folder, name)};
    std::vector<FakeSky> stale;
    const std::optional<FakeSky> kept = name.empty() ? std::nullopt : cache.take(key, stale);
    if (drawn && !drawn->name.empty()) let_go(cache.put(*drawn, sky, kSkyBytes));
    drawn = key;
    sky = FakeSky{};
    if (kept)
      sky = *kept;
    else if (!name.empty())
      sky = FakeSky{++loadings};
    let_go(stale);
  }

  void let_go(const std::vector<FakeSky>& skies) {
    for (const FakeSky& gone : skies) released.push_back(gone.loading);
  }

  static constexpr std::size_t kSkyBytes = 100;

  std::filesystem::path folder;
  SkyCache<FakeSky> cache{kRoomy, 4};
  std::optional<SkyCacheKey> drawn;
  FakeSky sky;
  int loadings = 0;
  std::vector<int> released;
};

SkyCacheKey key_of(const std::string& name, std::uint32_t widest = kWidest) {
  return SkyCacheKey{std::filesystem::path("images"), name, widest, std::nullopt};
}

}  // namespace

TEST_CASE("swapping between skies loads each picture once") {
  const test::TempDir images = test::unique_temp_dir("sky-cache-swap");
  write_file(images / "day.hdr", "day");
  write_file(images / "night.hdr", "night");
  Swapping swapping(images.path());

  swapping.use("day");
  swapping.use("day");  // the same sky again, frame after frame: nothing is read
  CHECK(swapping.loadings == 1);
  swapping.use("night");
  CHECK(swapping.loadings == 2);
  swapping.use("day");  // back to a sky drawn before: kept, not read or worked out again
  CHECK(swapping.loadings == 2);
  CHECK(swapping.sky.loading == 1);
  swapping.use("");
  swapping.use("night");
  CHECK(swapping.loadings == 2);
  CHECK(swapping.sky.loading == 2);
  CHECK(swapping.released.empty());
}

TEST_CASE("a sky whose file changed on disk is loaded anew when swapped back to") {
  const test::TempDir images = test::unique_temp_dir("sky-cache-changed");
  write_file(images / "day.hdr", "day");
  write_file(images / "night.hdr", "night");
  Swapping swapping(images.path());
  swapping.use("day");
  swapping.use("night");

  write_file(images / "day.hdr", "a longer day");  // changed while another sky was drawn
  swapping.use("day");
  CHECK(swapping.loadings == 3);
  CHECK(swapping.sky.loading == 3);
  CHECK(swapping.released == std::vector<int>{1});  // the kept copy of the old file, let go

  swapping.use("night");
  swapping.use("day");  // unchanged since: kept again
  CHECK(swapping.loadings == 3);
}

TEST_CASE("a sky that was missing is kept as missing until its file appears") {
  const test::TempDir images = test::unique_temp_dir("sky-cache-missing");
  write_file(images / "day.hdr", "day");
  Swapping swapping(images.path());
  swapping.use("nowhere");
  swapping.use("day");
  swapping.use("nowhere");  // still no file: not looked for again beyond its stamp
  CHECK(swapping.loadings == 2);

  write_file(images / "nowhere.hdr", "here now");
  swapping.use("day");
  swapping.use("nowhere");  // the file is there now: loaded anew
  CHECK(swapping.loadings == 3);
  CHECK(swapping.sky.loading == 3);
}

TEST_CASE("a sky picture's stamp tells its file, its size and when it was written") {
  const test::TempDir images = test::unique_temp_dir("sky-cache-stamp");
  CHECK_FALSE(sky_picture_stamp(images.path(), "day").has_value());
  write_file(images / "day.png", "png");
  write_file(images / "day.hdr", "hdr!");
  const std::optional<SkyPictureStamp> stamp = sky_picture_stamp(images.path(), "day");
  REQUIRE(stamp.has_value());
  CHECK(stamp->file == images.path() / "day.hdr");  // looked for as the loader looks
  CHECK(stamp->size == 4);
  CHECK(stamp->written.has_value());
  CHECK_FALSE(stamp->archived);
  CHECK(sky_picture_stamp(images.path(), "day").value() == stamp.value());

  write_file(images / "day.hdr", "hdr?");  // same size, written again
  std::filesystem::last_write_time(images.path() / "day.hdr", *stamp->written + std::chrono::seconds(2));
  CHECK_FALSE(sky_picture_stamp(images.path(), "day").value() == stamp.value());

  std::filesystem::remove(images.path() / "day.hdr");
  const std::optional<SkyPictureStamp> png = sky_picture_stamp(images.path(), "day");
  REQUIRE(png.has_value());
  CHECK(png->file == images.path() / "day.png");
}

TEST_CASE("kept skies are let go least recently put away first, over the budget or the count") {
  SkyCache<FakeSky> cache(250, 2);
  std::vector<FakeSky> stale;
  CHECK(cache.put(key_of("day"), FakeSky{1}, 100).empty());
  CHECK(cache.put(key_of("night"), FakeSky{2}, 100).empty());
  const std::vector<FakeSky> let_go = cache.put(key_of("dusk"), FakeSky{3}, 100);
  REQUIRE(let_go.size() == 1);
  CHECK(let_go.front().loading == 1);  // the day, put away longest ago
  CHECK(cache.entries() == 2);
  CHECK(cache.bytes() == 200);
  CHECK_FALSE(cache.take(key_of("day"), stale).has_value());
  const std::optional<FakeSky> night = cache.take(key_of("night"), stale);
  REQUIRE(night.has_value());
  CHECK(night->loading == 2);
  CHECK(stale.empty());
}

TEST_CASE("the sky most recently put away is kept however large it is") {
  SkyCache<FakeSky> cache(10, 4);  // a budget one 8K sky alone is far over
  std::vector<FakeSky> stale;
  CHECK(cache.put(key_of("day"), FakeSky{1}, 268).empty());
  const std::optional<FakeSky> day = cache.take(key_of("day"), stale);
  REQUIRE(day.has_value());
  CHECK(day->loading == 1);
  // A second huge sky put away pushes the first out: only the newest is kept over the budget.
  cache.put(key_of("day"), FakeSky{1}, 268);
  const std::vector<FakeSky> let_go = cache.put(key_of("night"), FakeSky{2}, 268);
  REQUIRE(let_go.size() == 1);
  CHECK(let_go.front().loading == 1);
  CHECK(cache.entries() == 1);
}

TEST_CASE("a kept sky is only the same picture at the same width from the same folder") {
  SkyCache<FakeSky> cache(kRoomy, 4);
  std::vector<FakeSky> stale;
  cache.put(key_of("day"), FakeSky{1}, 100);
  CHECK_FALSE(cache.take(key_of("day", kWidest / 2), stale).has_value());  // another quality's width
  SkyCacheKey elsewhere = key_of("day");
  elsewhere.folder = "other-images";
  CHECK_FALSE(cache.take(elsewhere, stale).has_value());
  CHECK(stale.empty());  // neither was the kept picture, so it is still kept
  const std::optional<FakeSky> day = cache.take(key_of("day"), stale);
  REQUIRE(day.has_value());
  CHECK(day->loading == 1);

  cache.put(key_of("day"), FakeSky{1}, 100);
  const std::vector<FakeSky> cleared = cache.clear();
  REQUIRE(cleared.size() == 1);
  CHECK(cache.entries() == 0);
  CHECK(cache.bytes() == 0);
}
