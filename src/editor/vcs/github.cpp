#include "editor/vcs/github.hpp"

#include <cctype>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>

#include "editor/agent/child_process.hpp"
#include "editor/vcs/git_runner.hpp"
#include "net/http/http_client.hpp"

namespace redgem::vcs {
namespace {

using Json = nlohmann::json;

constexpr int kOk = 200;
constexpr int kCreated = 201;
constexpr int kNameTaken = 422;
constexpr float kRequestSeconds = 30.0f;
constexpr const char* kGrantType = "urn:ietf:params:oauth:grant-type:device_code";
constexpr const char* kGhProgram = "gh";
constexpr const char* kHexDigits = "0123456789ABCDEF";
constexpr unsigned kHighNibble = 4;
constexpr unsigned kLowNibble = 0xF;
constexpr const char* kSpaces = " \t\r\n";
constexpr const char* kFallbackRepository = "game";  // a folder name with nothing GitHub takes

Json json_of(const WebAnswer& answer) { return Json::parse(answer.body, nullptr, false); }

std::string text_at(const Json& json, const char* key) {
  const auto found = json.find(key);
  return found != json.end() && found->is_string() ? found->get<std::string>() : "";
}

int number_at(const Json& json, const char* key, int otherwise) {
  const auto found = json.find(key);
  return found != json.end() && found->is_number_integer() ? found->get<int>() : otherwise;
}

TokenState state_of_error(const std::string& error) {
  if (error == "authorization_pending") return TokenState::Pending;
  if (error == "slow_down") return TokenState::SlowDown;
  if (error == "access_denied") return TokenState::Denied;
  return error == "expired_token" ? TokenState::Expired : TokenState::Failed;
}

bool unreserved(unsigned char letter) {
  return std::isalnum(letter) != 0 || letter == '-' || letter == '_' || letter == '.' || letter == '~';
}

std::string escaped(const std::string& value) {
  std::string text;
  for (const unsigned char letter : value) {
    if (unreserved(letter)) {
      text += static_cast<char>(letter);
    } else {
      text += {'%', kHexDigits[letter >> kHighNibble], kHexDigits[letter & kLowNibble]};
    }
  }
  return text;
}

bool repository_letter(unsigned char letter) {
  return std::isalnum(letter) != 0 || letter == '-' || letter == '_' || letter == '.';
}

// The GitHub API's answer to a repository that could not be made, in words for the user.
std::string creation_error(const WebAnswer& answer, const std::string& name) {
  if (answer.status == kNameTaken) return "a repository named '" + name + "' is already on your GitHub account";
  const std::string message = text_at(json_of(answer), "message");
  if (!message.empty()) return "GitHub: " + message;
  return answer.status == 0 ? answer.body : "GitHub answered " + std::to_string(answer.status);
}

NewRepository repository_of(const WebAnswer& answer) {
  const Json json = json_of(answer);
  NewRepository found{text_at(json, "clone_url"), text_at(json, "html_url"), "", false};
  if (found.clone_url.empty()) found.error = "GitHub did not say where the repository is";
  return found;
}

bool keep_waiting(const TokenAnswer& answer) {
  return answer.state == TokenState::Pending || answer.state == TokenState::SlowDown;
}

net::HttpHeaders headers_for(const std::string& token, bool json) {
  net::HttpHeaders headers{{"Accept", json ? "application/vnd.github+json" : "application/json"},
                           {"User-Agent", "RedGem-editor"}};
  if (json) headers.emplace_back("Content-Type", "application/json");
  if (!token.empty()) headers.emplace_back("Authorization", "Bearer " + token);
  return headers;
}

// net::HttpClient, one request at a time, waited for.
class HttpsClient : public WebClient {
 public:
  WebAnswer post(const std::string& url, const std::string& body, const std::string& token) override {
    const bool api = url.rfind(kApiUrl, 0) == 0;
    net::HttpHeaders headers = headers_for(token, api);
    if (!api) headers.emplace_back("Content-Type", "application/x-www-form-urlencoded");
    return send({"POST", url, headers, body, kRequestSeconds});
  }
  WebAnswer get(const std::string& url, const std::string& token) override {
    return send({"GET", url, headers_for(token, true), "", kRequestSeconds});
  }

 private:
  WebAnswer send(net::HttpRequest request) {
    std::string error;
    if (client_.start(std::move(request), error) == 0) return {0, error};
    while (!client_.wait(kRequestSeconds)) {
    }
    const std::vector<net::HttpResult> results = client_.poll();
    if (results.empty()) return {0, "no answer"};
    const net::HttpResponse& response = results.front().response;
    return {response.status, response.status == 0 ? response.error : response.body};
  }

  net::HttpClient client_;
};

}  // namespace

std::unique_ptr<WebClient> https_client() { return std::make_unique<HttpsClient>(); }

std::optional<DeviceCode> parse_device_code(const WebAnswer& answer) {
  if (answer.status != kOk) return std::nullopt;
  const Json json = json_of(answer);
  if (!json.is_object()) return std::nullopt;
  DeviceCode code{text_at(json, "device_code"), text_at(json, "user_code"), text_at(json, "verification_uri"),
                  number_at(json, "interval", kDefaultPollSeconds), number_at(json, "expires_in", 0)};
  if (code.device_code.empty() || code.user_code.empty()) return std::nullopt;
  return code;
}

TokenAnswer parse_token_answer(const WebAnswer& answer) {
  const Json json = json_of(answer);
  if (answer.status != kOk || !json.is_object()) return {};
  const std::string token = text_at(json, "access_token");
  if (!token.empty()) return {TokenState::Granted, token};
  return {state_of_error(text_at(json, "error")), ""};
}

std::optional<DeviceCode> request_device_code(WebClient& web, const std::string& client_id) {
  return parse_device_code(
      web.post(kDeviceCodeUrl, form_body({{"client_id", client_id}, {"scope", kGitHubScope}}), ""));
}

TokenAnswer wait_for_token(WebClient& web, const std::string& client_id, const DeviceCode& code,
                           const DeviceWait& wait) {
  const std::string body =
      form_body({{"client_id", client_id}, {"device_code", code.device_code}, {"grant_type", kGrantType}});
  int interval = code.interval_seconds;
  for (int waited = 0; waited <= code.expires_in_seconds && !wait.cancelled(); waited += interval) {
    wait.sleep(interval);
    const TokenAnswer answer = parse_token_answer(web.post(kAccessTokenUrl, body, ""));
    if (!keep_waiting(answer)) return answer;
    if (answer.state == TokenState::SlowDown) interval += kSlowDownSeconds;
  }
  return {TokenState::Expired, ""};
}

std::string gh_token() {
  const std::filesystem::path gh = agent::find_program(kGhProgram);
  if (gh.empty()) return "";
  const GitResult result = run_program(gh, {"auth", "token", "--hostname", kGitHubHost});
  if (!result.ok()) return "";
  const std::size_t end = result.output.find_last_not_of(kSpaces);
  return end == std::string::npos ? "" : result.output.substr(0, end + 1);
}

std::optional<GitHubUser> signed_in_user(WebClient& web, const std::string& token) {
  const WebAnswer answer = web.get(std::string(kApiUrl) + "/user", token);
  const Json json = json_of(answer);
  if (answer.status != kOk || !json.is_object()) return std::nullopt;
  const auto id = json.find("id");
  GitHubUser user{text_at(json, "login"), id != json.end() && id->is_number_integer() ? id->get<long long>() : 0};
  if (user.login.empty()) return std::nullopt;
  return user;
}

NewRepository create_repository(WebClient& web, const std::string& token, const std::string& name, bool is_private) {
  const Json body{{"name", name}, {"private", is_private}};
  const WebAnswer answer = web.post(std::string(kApiUrl) + "/user/repos", body.dump(), token);
  if (answer.status != kCreated) return {"", "", creation_error(answer, name), answer.status == kNameTaken};
  return repository_of(answer);
}

NewRepository existing_repository(WebClient& web, const std::string& token, const std::string& login,
                                  const std::string& name) {
  const WebAnswer answer = web.get(std::string(kApiUrl) + "/repos/" + login + "/" + name, token);
  if (answer.status != kOk) return {"", "", creation_error(answer, name), false};
  return repository_of(answer);
}

std::string repository_name(const std::string& folder_name) {
  std::string name;
  for (const unsigned char letter : folder_name) name += repository_letter(letter) ? static_cast<char>(letter) : '-';
  return name.empty() ? kFallbackRepository : name;
}

std::string form_body(const FormFields& fields) {
  std::string body;
  for (const auto& [key, value] : fields) {
    if (!body.empty()) body += '&';
    body += escaped(key) + "=" + escaped(value);
  }
  return body;
}

std::string credential_input(const std::string& login, const std::string& token) {
  return std::string("protocol=https\nhost=") + kGitHubHost + "\nusername=" + login + "\npassword=" + token + "\n\n";
}

}  // namespace redgem::vcs
