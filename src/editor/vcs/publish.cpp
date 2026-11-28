#include "editor/vcs/publish.hpp"

#include <optional>
#include <string>

#include "core/translations.hpp"

namespace redgem::vcs {
namespace {

#ifdef _WIN32
constexpr const char* kSystemHelper = "manager";
#elif defined(__APPLE__)
constexpr const char* kSystemHelper = "osxkeychain";
#else
constexpr const char* kSystemHelper = "store";
#endif
constexpr const char* kGitHubUrl = "https://github.com";
constexpr const char* kNoReplyHost = "@users.noreply.github.com";

ActionResult failed(const GitResult& result, const char* otherwise) {
  return {result.errors.empty() ? std::string(tr(otherwise)) : result.errors};
}

// (Helpers set for github.com alone count, as `gh auth setup-git` sets one.)
bool has_credential_helper(GitRunner& git) {
  return git.run({"config", "--get-urlmatch", "credential.helper", kGitHubUrl}).ok();
}

// Why no token came: without an OAuth app, the gh CLI's login is the only way in.
std::string sign_in_problem() {
  const std::string client_id = kGitHubOAuthClientId;
  return tr(client_id.empty() ? "editor.vcs.sign_in_needs_gh" : "editor.vcs.sign_in_failed");
}

// Keeps the sign-in where git keeps sign-ins: what is written goes to the helper alone.
ActionResult keep_credentials(GitRunner& git, const GitHubUser& user, const std::string& token) {
  if (!has_credential_helper(git)) {
    const GitResult set = git.run({"config", "credential.helper", default_credential_helper()});
    if (!set.ok()) return failed(set, "editor.vcs.credentials_failed");
  }
  const GitResult kept = git.run({"credential", "approve"}, credential_input(user.login, token));
  return kept.ok() ? ActionResult{} : ActionResult{tr("editor.vcs.credentials_failed")};
}

// Versions saved from here on name the GitHub account, with its private address.
void name_the_account(GitRunner& git, const GitHubUser& user) {
  git.run({"config", "user.name", user.login});
  git.run({"config", "user.email", std::to_string(user.id) + "+" + user.login + kNoReplyHost});
}

ActionResult add_remote(GitRunner& git, const std::string& url) {
  const GitResult added = git.run({"remote", "add", kRemoteName, url});
  return added.ok() ? ActionResult{} : failed(added, "editor.vcs.git_failed");
}

// The repository made on GitHub; the account's own of that name when an earlier Publish made it
// and failed after (its versions then decide: a push never overwrites them).
NewRepository repository_for(WebClient& web, const std::string& token, const GitHubUser& user,
                             const PublishRequest& request) {
  NewRepository made = create_repository(web, token, request.name, request.is_private);
  if (!made.name_taken) return made;
  NewRepository found = existing_repository(web, token, user.login, request.name);
  return found.error.empty() ? found : made;
}

// The repository made on GitHub, the sign-in kept and the remote set (last: with the remote set, a
// Publish is over, and the next one only pushes).
ActionResult connect(GitRunner& git, WebClient& web, const PublishRequest& request, const PublishHooks& hooks,
                     const std::string& token) {
  const std::optional<GitHubUser> user = signed_in_user(web, token);
  if (!user) return {sign_in_problem()};
  hooks.say("editor.vcs.step_create");
  const NewRepository made = repository_for(web, token, *user, request);
  if (!made.error.empty()) return {made.error};
  ActionResult kept = keep_credentials(git, *user, token);
  if (!kept.ok()) return kept;
  name_the_account(git, *user);
  return add_remote(git, made.clone_url);
}

}  // namespace

const char* default_credential_helper() { return kSystemHelper; }

ActionResult publish(GitRunner& git, WebClient& web, const std::filesystem::path& folder, const PublishRequest& request,
                     const PublishHooks& hooks) {
  hooks.say("editor.vcs.step_set_up");
  ActionResult ready = set_up(git, folder);
  if (!ready.ok()) return ready;
  if (!has_remote(git)) {
    hooks.say("editor.vcs.step_sign_in");
    const std::string token = hooks.sign_in();
    if (token.empty()) return {sign_in_problem()};
    const ActionResult connected = connect(git, web, request, hooks, token);
    if (!connected.ok()) return connected;
  }
  hooks.say("editor.vcs.step_push");
  return push(git);
}

std::string sign_in(WebClient& web, const std::function<void(const DeviceCode&)>& show, const DeviceWait& wait) {
  const std::string client_id = kGitHubOAuthClientId;
  if (client_id.empty()) return gh_token();
  const std::optional<DeviceCode> code = request_device_code(web, client_id);
  if (!code) return gh_token();
  show(*code);
  const TokenAnswer answer = wait_for_token(web, client_id, *code, wait);
  return answer.state == TokenState::Granted ? answer.token : "";
}

}  // namespace redgem::vcs
