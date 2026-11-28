#include "editor/vcs/publish.hpp"

#include <optional>
#include <string>

#include "core/translations.hpp"

namespace redgem::vcs {
namespace {

#ifdef _WIN32
constexpr const char* kWindowsHelper = "manager";
#elif defined(__APPLE__)
constexpr const char* kMacHelper = "osxkeychain";
#endif
constexpr const char* kLibsecretHelper = "libsecret";
constexpr const char* kLibsecretProgram = "git-credential-libsecret";
constexpr const char* kCacheHelper = "cache --timeout=";
constexpr const char* kLineEnds = "\r\n";
constexpr const char* kGitHubUrl = "https://github.com";
constexpr const char* kNoReplyHost = "@users.noreply.github.com";

ActionResult failed(const GitResult& result, const char* otherwise) {
  return {result.errors.empty() ? std::string(tr(otherwise)) : result.errors};
}

// Whether the user set a helper git keeps github.com's sign-ins with. (Helpers set for github.com
// alone count, as `gh auth setup-git` sets one; the memory cache the editor sets does not, so that
// a libsecret installed since takes its place.)
bool has_credential_helper(GitRunner& git) {
  const GitResult helper = git.run({"config", "--get-urlmatch", "credential.helper", kGitHubUrl});
  return helper.ok() && helper.output.rfind(kCacheHelper, 0) != 0;
}

// Why no token came: without an OAuth app, the gh CLI's login is the only way in.
std::string sign_in_problem() {
  const std::string client_id = kGitHubOAuthClientId;
  return tr(client_id.empty() ? "editor.vcs.sign_in_needs_gh" : "editor.vcs.sign_in_failed");
}

// Sets this system's helper in the repository, when the user set none; a note for the user when
// the sign-in it keeps does not last.
ActionResult choose_helper(GitRunner& git, const PublishHooks& hooks) {
  if (has_credential_helper(git)) return {};
  const CredentialHelper helper = credential_helper(libsecret_installed(git, hooks.find, hooks.exists));
  const GitResult set = git.run({"config", "credential.helper", helper.name});
  if (!set.ok()) return failed(set, "editor.vcs.credentials_failed");
  if (helper.lasting) return {};
  return {"", tr("editor.vcs.sign_in_cached", {{"hours", std::to_string(kCachedSignInHours)}})};
}

// Keeps the sign-in where git keeps sign-ins: what is written goes to the helper alone.
ActionResult keep_credentials(GitRunner& git, const PublishHooks& hooks, const GitHubUser& user,
                              const std::string& token) {
  ActionResult chosen = choose_helper(git, hooks);
  if (!chosen.ok()) return chosen;
  const GitResult kept = git.run({"credential", "approve"}, credential_input(user.login, token));
  return kept.ok() ? chosen : ActionResult{tr("editor.vcs.credentials_failed")};
}

// Signs in and keeps the sign-in again, for a repository already published.
ActionResult sign_in_again(GitRunner& git, WebClient& web, const PublishHooks& hooks) {
  hooks.say("editor.vcs.step_sign_in");
  const std::string token = hooks.sign_in();
  if (token.empty()) return {sign_in_problem()};
  const std::optional<GitHubUser> user = signed_in_user(web, token);
  if (!user) return {sign_in_problem()};
  return keep_credentials(git, hooks, *user, token);
}

// A published repository signed in to again (a cached sign-in timed out, libsecret came), then
// pushed.
ActionResult push_again(GitRunner& git, WebClient& web, const PublishHooks& hooks) {
  ActionResult signed_in = sign_in_again(git, web, hooks);
  if (!signed_in.ok()) return signed_in;
  hooks.say("editor.vcs.step_push");
  ActionResult pushed = push(git);
  if (pushed.ok()) pushed.note = signed_in.note;
  return pushed;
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
  ActionResult kept = keep_credentials(git, hooks, *user, token);
  if (!kept.ok()) return kept;
  name_the_account(git, *user);
  ActionResult added = add_remote(git, made.clone_url);
  if (added.ok()) added.note = kept.note;
  return added;
}

// A first Publish: signed in, the repository made, then pushed.
ActionResult first_publish(GitRunner& git, WebClient& web, const PublishRequest& request, const PublishHooks& hooks) {
  hooks.say("editor.vcs.step_sign_in");
  const std::string token = hooks.sign_in();
  if (token.empty()) return {sign_in_problem()};
  ActionResult connected = connect(git, web, request, hooks, token);
  if (!connected.ok()) return connected;
  hooks.say("editor.vcs.step_push");
  ActionResult pushed = push(git);
  if (pushed.ok()) pushed.note = connected.note;
  return pushed;
}

std::string first_line(const std::string& text) { return text.substr(0, text.find_first_of(kLineEnds)); }

}  // namespace

CredentialHelper linux_credential_helper(bool libsecret_installed) {
  if (libsecret_installed) return {kLibsecretHelper, true};
  return {kCacheHelper + std::to_string(kCachedSignInHours * kSecondsPerHour), false};
}

CredentialHelper credential_helper(bool libsecret_installed) {
#ifdef _WIN32
  static_cast<void>(libsecret_installed);
  return {kWindowsHelper, true};
#elif defined(__APPLE__)
  static_cast<void>(libsecret_installed);
  return {kMacHelper, true};
#else
  return linux_credential_helper(libsecret_installed);
#endif
}

bool libsecret_installed(GitRunner& git, const FindProgram& find, const FileExists& exists) {
  if (!find(kLibsecretProgram).empty()) return true;
  const std::string programs = first_line(git.run({"--exec-path"}).output);
  return !programs.empty() && exists(std::filesystem::path(programs) / kLibsecretProgram);
}

ActionResult publish(GitRunner& git, WebClient& web, const std::filesystem::path& folder, const PublishRequest& request,
                     const PublishHooks& hooks) {
  hooks.say("editor.vcs.step_set_up");
  ActionResult ready = set_up(git, folder);
  if (!ready.ok()) return ready;
  return has_remote(git) ? push_again(git, web, hooks) : first_publish(git, web, request, hooks);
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
