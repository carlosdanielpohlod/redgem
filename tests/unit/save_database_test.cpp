#include <doctest/doctest.h>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <sqlite3.h>

#include "server/key_locks.hpp"
#include "server/save_database.hpp"
#include "temp_dirs.hpp"

using namespace redgem;
using redgem::server::KeyLocks;
using redgem::server::SaveDatabase;

namespace {

constexpr int kRooms = 4;  // threads writing at once, as a server's rooms do
constexpr int kWritesPerRoom = 200;
constexpr double kVolume = 0.35;

// A server's data folder that does not exist yet, removed when the test ends.
struct TempData {
  std::filesystem::path dir = redgem::test::temp_root() / "redgem-save-database-test";
  std::filesystem::path database = dir / "data" / "save.sqlite3";
  TempData() { std::filesystem::remove_all(dir); }
  ~TempData() { std::filesystem::remove_all(dir); }
};

std::unique_ptr<SaveDatabase> opened(const std::filesystem::path& file) {
  std::string error;
  auto database = SaveDatabase::open(file, error);
  REQUIRE_MESSAGE(database != nullptr, error);
  return database;
}

#ifndef _WIN32  // (on Windows a file takes its folder's ACL: see KNOWN_LIMITATIONS.md)
// Whether only a file's owner may read or write it.
bool owners_only(const std::filesystem::path& file) {
  const auto mine = std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
  return (std::filesystem::status(file).permissions() & std::filesystem::perms::all) == mine;
}
#endif

}  // namespace

TEST_CASE("a server's saves are written one key at a time, and are there after a restart") {
  const TempData temp;
  auto database = opened(temp.database);
  CHECK(database->set("best", 1250.0));
  CHECK(database->set("players", {{"user-1", {{"coins", 12.0}}}}));
  CHECK(database->set("volume", kVolume));
  // Each change is in the file as soon as it is made: another reader sees it with the store still open.
  auto reader = opened(temp.database);
  CHECK(reader->get("best")->is_number_integer());  // whole numbers come back whole
  CHECK((*reader->get("players"))["user-1"]["coins"] == 12);
  CHECK(database->set("best", 900.0));
  CHECK(*reader->get("best") == 900);

  database.reset();
  reader.reset();
  auto restarted = opened(temp.database);
  CHECK(restarted->keys() == std::vector<std::string>{"best", "players", "volume"});
  CHECK(restarted->get("volume")->get<double>() == doctest::Approx(kVolume));
}

TEST_CASE("saved values are removed one by one, by saving nothing, or all at once") {
  const TempData temp;
  auto database = opened(temp.database);
  database->set("a", 1);
  database->set("b", 2);
  database->set("c", 3);
  CHECK(database->remove("a"));
  CHECK(database->set("b", nullptr));
  CHECK(database->remove("never-there"));
  CHECK(opened(temp.database)->keys() == std::vector<std::string>{"c"});
  CHECK(database->clear());
  CHECK(opened(temp.database)->keys().empty());
  CHECK_FALSE(database->get("c").has_value());
}

TEST_CASE("rooms writing at once from their own threads lose nothing") {
  const TempData temp;
  auto database = opened(temp.database);
  std::vector<std::thread> rooms;
  for (int room = 0; room < kRooms; ++room) {
    rooms.emplace_back([&database, room] {
      for (int write = 0; write < kWritesPerRoom; ++write) {
        const std::string key = "room-" + std::to_string(room) + "-" + std::to_string(write);
        database->set(key, write);
        database->get(key);
        database->set("last", room);
      }
    });
  }
  for (std::thread& room : rooms) room.join();
  const std::vector<std::string> keys = opened(temp.database)->keys();
  CHECK(keys.size() == static_cast<std::size_t>(kRooms * kWritesPerRoom + 1));
  CHECK(*database->get("room-3-199") == 199);
}

TEST_CASE("an update reads and writes a key with no other room's in between: no change is lost") {
  const TempData temp;
  auto database = opened(temp.database);
  std::vector<std::thread> rooms;
  for (int room = 0; room < kRooms; ++room) {
    rooms.emplace_back([&database] {
      for (int write = 0; write < kWritesPerRoom; ++write) {
        database->update("visits",
                         [](const std::optional<nlohmann::json>& visits) { return visits.value_or(0).get<int>() + 1; });
      }
    });
  }
  for (std::thread& room : rooms) room.join();
  CHECK(*database->get("visits") == kRooms * kWritesPerRoom);
  // A change that fails leaves the key as it was; one that makes nothing removes it.
  CHECK_THROWS(database->update("visits", [](const std::optional<nlohmann::json>&) -> nlohmann::json {
    throw std::runtime_error("the game's block failed");
  }));
  CHECK(*database->get("visits") == kRooms * kWritesPerRoom);
  CHECK(database->update("visits", [](const std::optional<nlohmann::json>&) { return nlohmann::json(); }));
  CHECK_FALSE(database->get("visits").has_value());
}

TEST_CASE("a row that holds no value, written by something else than the server, is none") {
  const TempData temp;
  auto database = opened(temp.database);
  database->set("good", 1);
  sqlite3* other = nullptr;
  REQUIRE(sqlite3_open(temp.database.string().c_str(), &other) == SQLITE_OK);
  CHECK(sqlite3_exec(other, "INSERT INTO saves VALUES ('broken', '{ not json')", nullptr, nullptr, nullptr) ==
        SQLITE_OK);
  sqlite3_close(other);
  CHECK_FALSE(database->get("broken").has_value());
  CHECK(database->keys() == std::vector<std::string>{"good"});
}

TEST_CASE("each read sees the database as it is now, however often the store was read before") {
  const TempData temp;
  auto database = opened(temp.database);
  auto other = opened(temp.database);
  for (int value = 0; value < kWritesPerRoom; ++value) {
    other->set("seen", value);
    CHECK(*database->get("seen") == value);
    CHECK(database->keys() == std::vector<std::string>{"seen"});
  }
}

TEST_CASE("a database in memory keeps values for this run only, and one that cannot be opened says why") {
  const TempData temp;
  auto memory = opened({});
  CHECK(memory->set("best", 3));
  CHECK(*memory->get("best") == 3);
  CHECK(memory->where().empty());

  // A file where the data folder should be: nothing can be made under it.
  std::filesystem::create_directories(temp.dir);
  std::ofstream(temp.dir / "data") << "in the way";
  std::string error;
  CHECK(SaveDatabase::open(temp.database, error) == nullptr);
  CHECK_FALSE(error.empty());
}

#ifndef _WIN32
// Players' saves are nobody else's on the machine: the database is its owner's alone, and so are
// the files sqlite keeps beside it.
TEST_CASE("a server's save database is made readable by its owner only") {
  const TempData temp;
  opened(temp.database)->set("best", 1);
  CHECK(owners_only(temp.database));
  std::filesystem::permissions(temp.database, std::filesystem::perms::all, std::filesystem::perm_options::add);
  const std::filesystem::path log = temp.database.string() + "-wal";
  std::ofstream(log, std::ios::binary);  // an empty log, as a run that ended may leave
  std::filesystem::permissions(log, std::filesystem::perms::all, std::filesystem::perm_options::add);
  const auto again = opened(temp.database);  // ones left open to everyone are closed again
  CHECK(owners_only(temp.database));
  REQUIRE(std::filesystem::exists(log));
  CHECK(owners_only(log));
}
#endif

TEST_CASE("a database whose saves table is not the server's does not open as if it could be used") {
  const TempData temp;
  std::filesystem::create_directories(temp.database.parent_path());
  sqlite3* other = nullptr;
  REQUIRE(sqlite3_open(temp.database.string().c_str(), &other) == SQLITE_OK);
  REQUIRE(sqlite3_exec(other, "CREATE TABLE saves (key TEXT)", nullptr, nullptr, nullptr) == SQLITE_OK);
  sqlite3_close(other);
  std::string error;
  CHECK(SaveDatabase::open(temp.database, error) == nullptr);
  CHECK(error.find("no such column") != std::string::npos);
}

namespace {

// Far longer than two threads take to meet when nothing keeps them apart: a guard against a hang.
constexpr std::chrono::seconds kMeetingPatience{5};
// Far longer than a clear takes when no update holds it up: how long one is given to finish.
constexpr std::chrono::milliseconds kClearPatience{200};
constexpr int kInnerValue = 7;
constexpr int kOuterValue = 1;
constexpr int kHolderValue = 2;

// A flag one thread raises and another waits for, woken by the raise rather than looking again.
class Signal {
 public:
  void raise() {
    {
      const std::lock_guard<std::mutex> hold(mutex_);
      raised_ = true;
    }
    raised_cv_.notify_all();
  }
  // Whether it is raised, waiting for the raise up to kMeetingPatience.
  bool comes_up() const {
    std::unique_lock<std::mutex> hold(mutex_);
    return raised_cv_.wait_for(hold, kMeetingPatience, [this] { return raised_; });
  }

 private:
  mutable std::mutex mutex_;
  mutable std::condition_variable raised_cv_;
  bool raised_ = false;
};

// An update of `key` whose block says it began, then waits for `other` to begin too: whether it did.
bool met_inside_update(SaveDatabase& database, const std::string& key, Signal& began, const Signal& other) {
  bool met = false;
  database.update(key, [&](const std::optional<nlohmann::json>&) {
    began.raise();
    met = other.comes_up();
    return nlohmann::json(met);
  });
  return met;
}

}  // namespace

TEST_CASE("updates of different keys run side by side: one's block does not wait for the other's") {
  const TempData temp;
  auto database = opened(temp.database);
  Signal first_began;
  Signal second_began;
  bool first_met = false;
  std::thread first([&] { first_met = met_inside_update(*database, "room-1", first_began, second_began); });
  const bool second_met = met_inside_update(*database, "room-2", second_began, first_began);
  first.join();
  CHECK(first_met);
  CHECK(second_met);
  CHECK(*database->get("room-1") == true);
}

TEST_CASE("rooms updating their own keys and a shared one at once lose no change, in the save and its slots") {
  const TempData temp;
  auto database = opened(temp.database);
  auto slot = database->open_slot("arena");
  std::vector<std::thread> rooms;
  const auto add_one = [](const std::optional<nlohmann::json>& count) { return count.value_or(0).get<int>() + 1; };
  for (int room = 0; room < kRooms; ++room) {
    rooms.emplace_back([&, room] {
      for (int write = 0; write < kWritesPerRoom; ++write) {
        database->update("room-" + std::to_string(room), add_one);
        database->update("visits", add_one);
        slot->update("visits", add_one);
      }
    });
  }
  for (std::thread& room : rooms) room.join();
  for (int room = 0; room < kRooms; ++room) CHECK(*database->get("room-" + std::to_string(room)) == kWritesPerRoom);
  CHECK(*database->get("visits") == kRooms * kWritesPerRoom);
  CHECK(*slot->get("visits") == kRooms * kWritesPerRoom);
}

TEST_CASE("a block that writes a key another room is updating is refused after a bounded wait, never deadlocks") {
  const TempData temp;
  auto database = opened(temp.database);
  Signal holding;
  Signal released;
  std::thread holder([&] {
    database->update("b", [&](const std::optional<nlohmann::json>&) {
      holding.raise();
      released.comes_up();
      return nlohmann::json(kHolderValue);
    });
  });
  REQUIRE(holding.comes_up());
  bool refused = false;
  const auto started = std::chrono::steady_clock::now();
  CHECK(database->update("a", [&](const std::optional<nlohmann::json>&) {
    CHECK_THROWS_AS(database->set("b", kInnerValue), redgem::SaveKeyBusy);
    refused = true;
    return nlohmann::json(kOuterValue);
  }));
  CHECK(std::chrono::steady_clock::now() - started >= redgem::server::kNestedKeyWait);
  released.raise();
  holder.join();
  CHECK(refused);
  CHECK(*database->get("a") == kOuterValue);
  CHECK(*database->get("b") == kHolderValue);
}

namespace {

// An update of a key the store does not hold yet, whose block says it began, then waits.
void blocked_update(SaveStore& store, Signal& holding, const Signal& released) {
  store.update("fresh", [&](const std::optional<nlohmann::json>&) {
    holding.raise();
    released.comes_up();
    return nlohmann::json(kHolderValue);
  });
}

// A clear while that update's block runs: it waits for the block, clears what it wrote with the
// rest, and a write starting meanwhile is made after the clear rather than wiped by it.
void check_clear_waits(SaveStore& store) {
  store.set("coins", kOuterValue);
  Signal holding;
  Signal released;
  std::thread holder([&] { blocked_update(store, holding, released); });
  REQUIRE(holding.comes_up());
  auto cleared = std::async(std::launch::async, [&store] { return store.clear(); });
  CHECK(cleared.wait_for(kClearPatience) == std::future_status::timeout);
  auto written = std::async(std::launch::async, [&store] { return store.set("late", kInnerValue); });
  released.raise();
  holder.join();
  CHECK(cleared.get());
  CHECK(written.get());
  CHECK(store.keys() == std::vector<std::string>{"late"});
}

}  // namespace

TEST_CASE("a clear waits for an update whose block is running: its key is not written back after") {
  const TempData temp;
  auto database = opened(temp.database);
  check_clear_waits(*database);
  auto slot = database->open_slot("arena");
  check_clear_waits(*slot);
}

TEST_CASE("a clear from inside an update block clears its own save, and is refused while another room updates") {
  const TempData temp;
  auto database = opened(temp.database);
  database->set("b", kInnerValue);
  CHECK(database->update("a", [&](const std::optional<nlohmann::json>&) {
    CHECK(database->clear());
    return nlohmann::json(kOuterValue);
  }));
  CHECK(database->keys() == std::vector<std::string>{"a"});

  Signal holding;
  Signal released;
  std::thread holder([&] {
    database->update("b", [&](const std::optional<nlohmann::json>&) {
      holding.raise();
      released.comes_up();
      return nlohmann::json(kHolderValue);
    });
  });
  REQUIRE(holding.comes_up());
  const auto started = std::chrono::steady_clock::now();
  CHECK(database->update("a", [&](const std::optional<nlohmann::json>&) {
    CHECK_THROWS_AS(database->clear(), redgem::SaveKeyBusy);
    return nlohmann::json(kOuterValue);
  }));
  CHECK(std::chrono::steady_clock::now() - started >= redgem::server::kNestedKeyWait);
  released.raise();
  holder.join();
  CHECK(*database->get("a") == kOuterValue);
  CHECK(*database->get("b") == kHolderValue);
}

TEST_CASE("a key's lock is taken again by the thread holding it, and is gone once nobody holds it") {
  KeyLocks locks;
  {
    const KeyLocks::Hold outer = locks.hold("", "coins");
    const KeyLocks::Hold again = locks.hold("", "coins");  // (an update's block saving its own key)
    const KeyLocks::Hold slot = locks.hold("arena", "coins");
    CHECK(locks.size() == 2);
  }
  CHECK(locks.size() == 0);
}
