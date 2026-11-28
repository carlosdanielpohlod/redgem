// Signing in to GitHub with the device flow and making a repository there, against a GitHub that
// is the test's own: nothing reaches the network.
#include <doctest/doctest.h>

#include <algorithm>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>

#include "editor/vcs/github.hpp"
#include "editor/vcs/repo_actions.hpp"
#include "editor/vcs/git_runner.hpp"
#include "editor/vcs/publish.hpp"
#include "temp_dirs.hpp"

namespace vcs = redgem::vcs;

namespace {

// Answers posts in the order given, and notes each.
class ScriptedWeb : public vcs::WebClient {
 public:
  explicit ScriptedWeb(std::deque<vcs::WebAnswer> answers) : answers_(std::move(answers)) {}
  vcs::WebAnswer post(const std::string& url, const std::string& body, const std::string&) override {
    posted.push_back(url + "?" + body);
    return next();
  }
  vcs::WebAnswer get(const std::string& url, const std::string&) override {
    posted.push_back(url);
    return next();
  }
  std::vector<std::string> posted;

 private:
  vcs::WebAnswer next() {
    if (answers_.empty()) return {0, "no more answers"};
    vcs::WebAnswer answer = answers_.front();
    answers_.pop_front();
    return answer;
  }
  std::deque<vcs::WebAnswer> answers_;
};

const vcs::WebAnswer kPending{200, R"({"error":"authorization_pending"})"};
const vcs::WebAnswer kSlowDown{200, R"({"error":"slow_down"})"};
const vcs::WebAnswer kGranted{200, R"({"access_token":"gho_abc","token_type":"bearer"})"};

vcs::DeviceCode code_lasting(int seconds) {
  return {"dev", "WDJB-MJHT", "https://github.com/login/device", 5, seconds};
}

struct Sleeps {
  std::vector<int> seconds;
  vcs::DeviceWait wait() {
    return {[this](int slept) { seconds.push_back(slept); }, [] { return false; }};
  }
};

}  // namespace

TEST_CASE("GitHub's device code gives the code to show and how often to poll") {
  const auto code = vcs::parse_device_code(
      {200, R"({"device_code":"d1","user_code":"WDJB-MJHT","verification_uri":"https://github.com/login/device",)"
            R"("expires_in":900,"interval":5})"});
  REQUIRE(code.has_value());
  CHECK(code->user_code == "WDJB-MJHT");
  CHECK(code->device_code == "d1");
  CHECK(code->interval_seconds == 5);
  CHECK(code->expires_in_seconds == 900);
  CHECK_FALSE(vcs::parse_device_code({200, "not json"}).has_value());
  CHECK_FALSE(vcs::parse_device_code({404, R"({"device_code":"d1","user_code":"X"})"}).has_value());
  CHECK_FALSE(vcs::parse_device_code({200, R"({"user_code":"X"})"}).has_value());
}

TEST_CASE("a poll says whether the user confirmed, refused, or is still on their way") {
  CHECK(vcs::parse_token_answer(kPending).state == vcs::TokenState::Pending);
  CHECK(vcs::parse_token_answer(kSlowDown).state == vcs::TokenState::SlowDown);
  CHECK(vcs::parse_token_answer({200, R"({"error":"access_denied"})"}).state == vcs::TokenState::Denied);
  CHECK(vcs::parse_token_answer({200, R"({"error":"expired_token"})"}).state == vcs::TokenState::Expired);
  CHECK(vcs::parse_token_answer({500, ""}).state == vcs::TokenState::Failed);
  const vcs::TokenAnswer granted = vcs::parse_token_answer(kGranted);
  CHECK(granted.state == vcs::TokenState::Granted);
  CHECK(granted.token == "gho_abc");
}

TEST_CASE("the sign-in polls at GitHub's pace, slower when told, until it grants a token") {
  ScriptedWeb web({kPending, kSlowDown, kGranted});
  Sleeps sleeps;
  const vcs::TokenAnswer answer = vcs::wait_for_token(web, "client", code_lasting(900), sleeps.wait());
  CHECK(answer.state == vcs::TokenState::Granted);
  CHECK(answer.token == "gho_abc");
  CHECK(sleeps.seconds == std::vector<int>{5, 5, 10});
  REQUIRE(web.posted.size() == 3);
  CHECK(web.posted[0].find("grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code") != std::string::npos);
}

TEST_CASE("the sign-in ends when the code expires, the user refuses, or gives up") {
  ScriptedWeb pending({kPending, kPending, kPending, kPending});
  Sleeps sleeps;
  CHECK(vcs::wait_for_token(pending, "client", code_lasting(10), sleeps.wait()).state == vcs::TokenState::Expired);

  ScriptedWeb refused({{200, R"({"error":"access_denied"})"}});
  CHECK(vcs::wait_for_token(refused, "client", code_lasting(900), sleeps.wait()).state == vcs::TokenState::Denied);

  ScriptedWeb unused({kGranted});
  const vcs::DeviceWait gave_up{[](int) {}, [] { return true; }};
  CHECK(vcs::wait_for_token(unused, "client", code_lasting(900), gave_up).state == vcs::TokenState::Expired);
  CHECK(unused.posted.empty());
}

TEST_CASE("the device code is asked for with the app's id and the repo scope") {
  ScriptedWeb web({{200, R"({"device_code":"d","user_code":"U","verification_uri":"v","interval":5})"}});
  REQUIRE(vcs::request_device_code(web, "Iv1.abc").has_value());
  CHECK(web.posted[0] == std::string(vcs::kDeviceCodeUrl) + "?client_id=Iv1.abc&scope=repo");
}

TEST_CASE("a new repository on GitHub, or why it could not be made") {
  ScriptedWeb made(
      {{201, R"({"clone_url":"https://github.com/ana/game.git","html_url":"https://github.com/ana/game"})"}});
  const vcs::NewRepository repository = vcs::create_repository(made, "t", "game", true);
  CHECK(repository.error.empty());
  CHECK(repository.clone_url == "https://github.com/ana/game.git");
  CHECK(made.posted[0].find(R"({"name":"game","private":true})") != std::string::npos);

  ScriptedWeb taken({{422, R"({"message":"Repository creation failed."})"}});
  CHECK(vcs::create_repository(taken, "t", "game", false).error.find("already") != std::string::npos);
  ScriptedWeb offline({{0, "could not connect"}});
  CHECK(vcs::create_repository(offline, "t", "game", false).error == "could not connect");
}

TEST_CASE("the account's repository of a name, when an earlier Publish made it") {
  ScriptedWeb web({{200, R"({"clone_url":"https://github.com/ana/game.git"})"}, {404, R"({"message":"Not Found"})"}});
  CHECK(vcs::existing_repository(web, "t", "ana", "game").clone_url == "https://github.com/ana/game.git");
  CHECK(web.posted[0] == std::string(vcs::kApiUrl) + "/repos/ana/game");
  CHECK_FALSE(vcs::existing_repository(web, "t", "ana", "game").error.empty());
  ScriptedWeb taken({{422, "{}"}});
  CHECK(vcs::create_repository(taken, "t", "game", true).name_taken);
}

TEST_CASE("the signed-in account's name and number") {
  ScriptedWeb web({{200, R"({"login":"ana","id":42})"}, {401, R"({"message":"Bad credentials"})"}});
  const auto user = vcs::signed_in_user(web, "t");
  REQUIRE(user.has_value());
  CHECK(user->login == "ana");
  CHECK(user->id == 42);
  CHECK_FALSE(vcs::signed_in_user(web, "t").has_value());
}

TEST_CASE("a repository's name comes from the game's folder name") {
  CHECK(vcs::repository_name("my-game_2.0") == "my-game_2.0");
  CHECK(vcs::repository_name("My Game!") == "My-Game-");
}

TEST_CASE("a form escapes what it carries, and git's credential input ends with an empty line") {
  CHECK(vcs::form_body({{"a", "b c"}, {"d", "e&f=g"}}) == "a=b%20c&d=e%26f%3Dg");
  CHECK(vcs::credential_input("ana", "tok") == "protocol=https\nhost=github.com\nusername=ana\npassword=tok\n\n");
}

// A git that answers every command as told, and notes each.
class FakeGit : public vcs::GitRunner {
 public:
  vcs::GitResult run(const std::vector<std::string>& arguments, const std::string&) override {
    calls.push_back(arguments.front());
    return {arguments.front() == "lfs" ? lfs_exit : 0, "", ""};
  }
  int lfs_exit = 1;
  std::vector<std::string> calls;
};

TEST_CASE("setting up refuses without git-lfs, before git is asked anything else") {
  FakeGit git;
  const vcs::ActionResult result = vcs::set_up(git, "unused");
  CHECK_FALSE(result.ok());
  CHECK(git.calls == std::vector<std::string>{"lfs"});
}

namespace {

// A git that answers as a repository with nothing set up would, and notes every command whole.
class RecordingGit : public vcs::GitRunner {
 public:
  vcs::GitResult run(const std::vector<std::string>& arguments, const std::string&) override {
    std::string call;
    for (const std::string& word : arguments) call += (call.empty() ? "" : " ") + word;
    calls.push_back(call);
    if (call == "--exec-path") return {0, "/fake/git-core\n", ""};
    if (call.rfind("config --get-urlmatch credential.helper", 0) == 0) return {1, "", ""};
    if (call == "remote") return {0, "", ""};
    return {0, "", ""};
  }
  bool called(const std::string& call) const { return std::find(calls.begin(), calls.end(), call) != calls.end(); }
  std::vector<std::string> calls;
};

vcs::FindProgram finds(const std::string& found) {
  return [found](const std::string& program) {
    return program == "git-credential-libsecret" ? std::filesystem::path(found) : std::filesystem::path();
  };
}

vcs::FileExists has_file(const std::string& wanted) {
  return [wanted](const std::filesystem::path& file) { return file.generic_string() == wanted; };
}

}  // namespace

TEST_CASE("on Linux the sign-in goes to the keyring with libsecret, else to memory for hours, never to a file") {
  const vcs::CredentialHelper keyring = vcs::linux_credential_helper(true);
  CHECK(keyring.name == "libsecret");
  CHECK(keyring.lasting);
  const vcs::CredentialHelper memory = vcs::linux_credential_helper(false);
  CHECK(memory.name == "cache --timeout=" + std::to_string(vcs::kCachedSignInHours * vcs::kSecondsPerHour));
  CHECK_FALSE(memory.lasting);
  for (const bool libsecret : {true, false})
    CHECK(vcs::credential_helper(libsecret).name.find("store") == std::string::npos);
}

TEST_CASE("libsecret is found where programs are, or in git's own folder of programs") {
  RecordingGit git;
  CHECK(vcs::libsecret_installed(git, finds("/usr/bin/git-credential-libsecret"), has_file("")));
  CHECK(vcs::libsecret_installed(git, finds(""), has_file("/fake/git-core/git-credential-libsecret")));
  CHECK_FALSE(vcs::libsecret_installed(git, finds(""), has_file("/elsewhere/git-credential-libsecret")));
}

#if !defined(_WIN32) && !defined(__APPLE__)
TEST_CASE("publishing without a helper or libsecret keeps the sign-in in memory, and says for how long") {
  const redgem::test::TempDir game = redgem::test::unique_temp_dir("vcs-helper-choice");
  RecordingGit git;
  ScriptedWeb web({{200, R"({"login":"ana","id":42})"}, {201, R"({"clone_url":"https://github.com/ana/game.git"})"}});
  const vcs::PublishHooks hooks{[] { return std::string("token"); }, [](const char*) {}, finds(""), has_file("")};
  const vcs::ActionResult published = vcs::publish(git, web, game.path(), {"game", true}, hooks);
  REQUIRE_MESSAGE(published.ok(), published.error);
  CHECK(git.called("config credential.helper cache --timeout=28800"));
  CHECK_FALSE(git.called("config credential.helper store"));
  CHECK(git.called("credential approve"));
  CHECK_FALSE(published.note.empty());

  RecordingGit with_keyring;
  ScriptedWeb again({{200, R"({"login":"ana","id":42})"}, {201, R"({"clone_url":"https://github.com/ana/game.git"})"}});
  const vcs::PublishHooks keyring{[] { return std::string("token"); }, [](const char*) {}, finds("/usr/bin/x"),
                                  has_file("")};
  REQUIRE(vcs::publish(with_keyring, again, game.path(), {"game", true}, keyring).ok());
  CHECK(with_keyring.called("config credential.helper libsecret"));
}
#endif
