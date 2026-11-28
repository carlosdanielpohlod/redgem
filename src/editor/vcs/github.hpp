#pragma once

// Signing in to GitHub and making a repository there, for Publish. The sign-in is GitHub's device
// flow: the editor shows a short code, the user opens github.com/login/device and confirms it
// there. The editor never asks for a password or a typed token. Every request goes through a
// WebClient, which tests stand in for: no test reaches the network.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace redgem::vcs {

// The OAuth app the device flow signs in to. TODO(owner): register a GitHub OAuth app with the
// device flow on and put its client id here. Empty, the editor signs in with the gh CLI's login
// instead (gh_token).
inline constexpr const char* kGitHubOAuthClientId = "";
// What the token may do: make repositories and push to them.
inline constexpr const char* kGitHubScope = "repo";
inline constexpr const char* kGitHubHost = "github.com";
inline constexpr const char* kDeviceCodeUrl = "https://github.com/login/device/code";
inline constexpr const char* kAccessTokenUrl = "https://github.com/login/oauth/access_token";
inline constexpr const char* kApiUrl = "https://api.github.com";
// Where the user types the code. (The editor opens this address, never one an answer names.)
inline constexpr const char* kDeviceLoginUrl = "https://github.com/login/device";
// How long to wait between polls unless GitHub says, and how much longer after a "slow down".
inline constexpr int kDefaultPollSeconds = 5;
inline constexpr int kSlowDownSeconds = 5;

struct WebAnswer {
  int status = 0;    // 0 when no answer came
  std::string body;  // or why none came
};

// One HTTPS request at a time, waited for: called off the editor's thread.
class WebClient {
 public:
  virtual ~WebClient() = default;
  // `token`, when given, goes in the Authorization header; `body` is JSON for the API and a form
  // for the sign-in.
  virtual WebAnswer post(const std::string& url, const std::string& body, const std::string& token) = 0;
  virtual WebAnswer get(const std::string& url, const std::string& token) = 0;
};
std::unique_ptr<WebClient> https_client();

// What GitHub gives to show the user.
struct DeviceCode {
  std::string device_code;  // kept by the editor, never shown
  std::string user_code;    // shown: what the user types on GitHub ("WDJB-MJHT")
  std::string verification_uri;
  int interval_seconds = kDefaultPollSeconds;
  int expires_in_seconds = 0;
};

// The code to show, from GitHub's answer to kDeviceCodeUrl; nullopt when it gave none.
std::optional<DeviceCode> parse_device_code(const WebAnswer& answer);

// What a poll of kAccessTokenUrl says.
enum class TokenState { Pending, SlowDown, Granted, Denied, Expired, Failed };
struct TokenAnswer {
  TokenState state = TokenState::Failed;
  std::string token;  // when Granted
};
TokenAnswer parse_token_answer(const WebAnswer& answer);

// Waits for the user to confirm `code` on GitHub: polls every interval (as GitHub asks) until it
// grants a token, refuses, or the code expires. `sleep` waits that many seconds (a test's returns at
// once); `cancelled` stops the wait.
struct DeviceWait {
  std::function<void(int seconds)> sleep;
  std::function<bool()> cancelled;
};
TokenAnswer wait_for_token(WebClient& web, const std::string& client_id, const DeviceCode& code,
                           const DeviceWait& wait);
// Asks GitHub for a code to show.
std::optional<DeviceCode> request_device_code(WebClient& web, const std::string& client_id);

// The gh CLI's token, when gh is installed and logged in; empty otherwise.
std::string gh_token();

// The account a token signs in as.
struct GitHubUser {
  std::string login;
  long long id = 0;
};
std::optional<GitHubUser> signed_in_user(WebClient& web, const std::string& token);

// A repository made on GitHub, or why not.
struct NewRepository {
  std::string clone_url;  // https
  std::string web_url;
  std::string error;
  bool name_taken = false;  // the account has a repository of that name already
};
NewRepository create_repository(WebClient& web, const std::string& token, const std::string& name, bool is_private);
// The account's repository of that name (one an earlier Publish made, then failed after).
NewRepository existing_repository(WebClient& web, const std::string& token, const std::string& login,
                                  const std::string& name);

// A repository name GitHub takes, from a game's folder name: what is not a letter, a digit, '-',
// '_' or '.' becomes '-' ("My Game!" is "My-Game-").
std::string repository_name(const std::string& folder_name);

// A form's body (`key=value&...`), each value escaped.
using FormFields = std::vector<std::pair<std::string, std::string>>;
std::string form_body(const FormFields& fields);

// What `git credential approve` reads to keep `token` for `login` on github.com.
std::string credential_input(const std::string& login, const std::string& token);

}  // namespace redgem::vcs
