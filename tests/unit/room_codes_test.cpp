#include <doctest/doctest.h>

#include <set>
#include <string>
#include <vector>

#include "net/rooms/room_codes.hpp"
#include "net/wire.hpp"

using namespace redgem::net;

namespace {

// The letters and digits a code is drawn from: none of them is mistaken for another when the
// code is read out or typed (no I, O, 0 or 1).
constexpr const char* kCodeAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
constexpr const char* kMistakenLetters = "IO01";
constexpr int kManyCodes = 256;           // codes drawn to see the whole alphabet turn up
constexpr int kFewestDistinct = 240;      // of those, nearly all are different codes
constexpr int kRefusedBeforeFree = 5;     // codes a room already has, passed over for the next
constexpr int kTriesBeforeGivingUp = 64;  // codes tried before an unused one is given up on

bool well_formed(const std::string& code) {
  return code.size() == kRoomCodeLetters && code.find_first_not_of(kCodeAlphabet) == std::string::npos;
}

std::set<char> letters_in(const std::vector<std::string>& codes) {
  std::set<char> letters;
  for (const std::string& code : codes) letters.insert(code.begin(), code.end());
  return letters;
}

}  // namespace

TEST_CASE("a room code is as long as rooms are named, in letters nobody mistakes for another") {
  for (int i = 0; i < kManyCodes; ++i) {
    const std::string code = random_room_code();
    REQUIRE(code.size() == kRoomCodeLetters);
    CHECK(well_formed(code));
    CHECK(code.find_first_of(kMistakenLetters) == std::string::npos);
  }
}

TEST_CASE("every letter of the alphabet turns up in room codes, and codes do not repeat themselves") {
  std::vector<std::string> codes;
  for (int i = 0; i < kManyCodes; ++i) codes.push_back(random_room_code());
  const std::set<char> letters = letters_in(codes);
  for (const char* letter = kCodeAlphabet; *letter != '\0'; ++letter) CHECK(letters.count(*letter) == 1);
  const std::set<std::string> distinct(codes.begin(), codes.end());
  CHECK(distinct.size() >= static_cast<std::size_t>(kFewestDistinct));
}

TEST_CASE("an unused room code is the first code no room has") {
  std::vector<std::string> offered;
  const std::string code = unused_room_code([&offered](const std::string& candidate) {
    offered.push_back(candidate);
    return false;
  });
  REQUIRE(offered.size() == 1);
  CHECK(code == offered.front());
  CHECK(well_formed(code));
}

TEST_CASE("a room code a room already has is passed over for the next one") {
  std::vector<std::string> offered;
  const std::string code = unused_room_code([&offered](const std::string& candidate) {
    offered.push_back(candidate);
    return static_cast<int>(offered.size()) <= kRefusedBeforeFree;
  });
  REQUIRE(offered.size() == static_cast<std::size_t>(kRefusedBeforeFree + 1));
  for (const std::string& candidate : offered) CHECK(well_formed(candidate));
  CHECK(code == offered.back());
}

TEST_CASE("when every code tried is a room's already, there is no unused code") {
  int offered = 0;
  const std::string code = unused_room_code([&offered](const std::string& candidate) {
    ++offered;
    CHECK(well_formed(candidate));
    return true;
  });
  CHECK(code.empty());
  CHECK(offered == kTriesBeforeGivingUp);
}
