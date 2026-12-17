#include <doctest/doctest.h>

#include <string>

#include "net/connection.hpp"
#include "net/rooms/code_guessers.hpp"

using namespace redgem::net;

namespace {

// Every machine one address may connect may get a room's code wrong twice before the address is
// kept out, and then only for a while: wrong codes are forgotten as time passes.
constexpr int kWrongCodesKeptOut = 2 * kDefaultConnectionsPerAddress;
constexpr float kKeptOutSeconds = 120.0f;         // an address that guessed too much is kept out this long
constexpr float kForgetWrongCodeSeconds = 30.0f;  // one wrong code is forgotten after this
constexpr float kHalfForgottenSeconds = kForgetWrongCodeSeconds / 2.0f;
constexpr float kHalfKeptOutSeconds = kKeptOutSeconds / 2.0f;
// The wrong codes forgotten while an address is kept out, so it is let back in still owing the rest.
constexpr int kForgottenWhileKeptOut = static_cast<int>(kKeptOutSeconds / kForgetWrongCodeSeconds);
constexpr float kForgetAllSeconds = static_cast<float>(kWrongCodesKeptOut - 1) * kForgetWrongCodeSeconds;
constexpr const char* kOneAddress = "192.0.2.1";
constexpr const char* kAnotherAddress = "192.0.2.2";

void note_wrong_codes(CodeGuessers& guessers, const std::string& address, int count) {
  for (int i = 0; i < count; ++i) guessers.note_wrong_code(address);
}

void keep_out(CodeGuessers& guessers, const std::string& address) {
  note_wrong_codes(guessers, address, kWrongCodesKeptOut);
}

}  // namespace

TEST_CASE("an address is kept out only once it has guessed at room codes too often") {
  CodeGuessers guessers;
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
  note_wrong_codes(guessers, kOneAddress, kWrongCodesKeptOut - 1);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
  guessers.note_wrong_code(kOneAddress);
  CHECK(guessers.keeps_out(kOneAddress));
  // What one address guessed is not held against another.
  CHECK_FALSE(guessers.keeps_out(kAnotherAddress));
  note_wrong_codes(guessers, kAnotherAddress, kWrongCodesKeptOut - 1);
  CHECK_FALSE(guessers.keeps_out(kAnotherAddress));
}

TEST_CASE("wrong codes are forgotten a little at a time as time passes") {
  CodeGuessers guessers;
  note_wrong_codes(guessers, kOneAddress, kWrongCodesKeptOut - 1);
  guessers.forgive(kHalfForgottenSeconds);
  guessers.note_wrong_code(kOneAddress);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
  guessers.note_wrong_code(kOneAddress);
  CHECK(guessers.keeps_out(kOneAddress));
}

TEST_CASE("a wrong code forgotten whole has to be guessed again to count") {
  CodeGuessers guessers;
  note_wrong_codes(guessers, kOneAddress, kWrongCodesKeptOut - 1);
  guessers.forgive(kForgetWrongCodeSeconds);
  guessers.note_wrong_code(kOneAddress);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
  guessers.note_wrong_code(kOneAddress);
  CHECK(guessers.keeps_out(kOneAddress));
}

TEST_CASE("wrong codes forgotten altogether leave an address owing nothing") {
  CodeGuessers guessers;
  note_wrong_codes(guessers, kOneAddress, kWrongCodesKeptOut - 1);
  guessers.forgive(kForgetAllSeconds);
  note_wrong_codes(guessers, kOneAddress, kWrongCodesKeptOut - 1);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
  guessers.note_wrong_code(kOneAddress);
  CHECK(guessers.keeps_out(kOneAddress));
}

TEST_CASE("an address kept out for guessing is let back in when its time is over") {
  CodeGuessers guessers;
  keep_out(guessers, kOneAddress);
  guessers.forgive(0.0f);
  CHECK(guessers.keeps_out(kOneAddress));
  guessers.forgive(kKeptOutSeconds - 1.0f);
  CHECK(guessers.keeps_out(kOneAddress));
  guessers.forgive(1.0f);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
}

TEST_CASE("an address let back in still owes the wrong codes time has not forgotten") {
  CodeGuessers guessers;
  keep_out(guessers, kOneAddress);
  guessers.forgive(kKeptOutSeconds);
  note_wrong_codes(guessers, kOneAddress, kForgottenWhileKeptOut - 1);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
  guessers.note_wrong_code(kOneAddress);
  CHECK(guessers.keeps_out(kOneAddress));
}

TEST_CASE("guessing on while kept out keeps an address out for longer") {
  CodeGuessers guessers;
  keep_out(guessers, kOneAddress);
  guessers.forgive(kHalfKeptOutSeconds);
  // Guessing again the wrong codes half the time out has forgotten starts the time over.
  note_wrong_codes(guessers, kOneAddress, kForgottenWhileKeptOut / 2);
  CHECK(guessers.keeps_out(kOneAddress));
  guessers.forgive(kKeptOutSeconds - 1.0f);
  CHECK(guessers.keeps_out(kOneAddress));
  guessers.forgive(1.0f);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
}

TEST_CASE("time passing on its own keeps nobody out") {
  CodeGuessers guessers;
  guessers.forgive(kKeptOutSeconds);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
  guessers.note_wrong_code(kOneAddress);
  guessers.forgive(kForgetAllSeconds);
  CHECK_FALSE(guessers.keeps_out(kOneAddress));
}
