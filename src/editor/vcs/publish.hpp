#pragma once

// Publish: the game's repository put on GitHub. Signs in, makes the repository there (private
// unless asked), keeps the sign-in with git's own credential helper (never in the game's folder,
// never in a log, never in the remote's address), sets the remote and pushes, LFS files and all.

#include <filesystem>
#include <functional>
#include <string>

#include "editor/vcs/git_runner.hpp"
#include "editor/vcs/github.hpp"
#include "editor/vcs/repo_actions.hpp"

namespace redgem::vcs {

struct PublishRequest {
  std::string name;  // the repository's on GitHub
  bool is_private = true;
};

// Where a program is (agent::find_program), and whether a file is there: the machine's, or a test's.
using FindProgram = std::function<std::filesystem::path(const std::string& program)>;
using FileExists = std::function<bool(const std::filesystem::path& file)>;

// How a publish signs in and tells how it goes.
struct PublishHooks {
  // The token to sign in with; empty when the user did not sign in (or cancelled).
  std::function<std::string()> sign_in;
  // The step it begins ("editor.vcs.step_...", a key of the editor's texts).
  std::function<void(const char* step)> say;
  // Where the credential helpers are looked for.
  FindProgram find;
  FileExists exists;
};

// Publishes the game. Once published, it signs in again and pushes (Sign in to GitHub): for a
// cached sign-in that timed out.
ActionResult publish(GitRunner& git, WebClient& web, const std::filesystem::path& folder, const PublishRequest& request,
                     const PublishHooks& hooks);

// The editor's sign-in: GitHub's device flow when an OAuth app is set up (kGitHubOAuthClientId),
// showing its code with `show`; else the gh CLI's login. Empty when neither gives a token.
std::string sign_in(WebClient& web, const std::function<void(const DeviceCode&)>& show, const DeviceWait& wait);

// How long a sign-in kept in memory lasts, on Linux without libsecret.
inline constexpr int kCachedSignInHours = 8;
inline constexpr int kSecondsPerHour = 3600;

// The credential helper git keeps the sign-in with when the user set none. Never one that writes
// it as plain text (git's `store`).
struct CredentialHelper {
  std::string name;     // as credential.helper takes it
  bool lasting = true;  // kept when the computer restarts; else in memory for kCachedSignInHours
};
// This system's: the Credential Manager on Windows, the keychain on the Mac, and elsewhere
// linux_credential_helper.
CredentialHelper credential_helper(bool libsecret_installed);
// The desktop's keyring through libsecret when it is installed, else git's memory cache.
CredentialHelper linux_credential_helper(bool libsecret_installed);
// Whether git-credential-libsecret is on this machine: where `find` finds programs, or in git's
// own folder of programs (`git --exec-path`).
bool libsecret_installed(GitRunner& git, const FindProgram& find, const FileExists& exists);

}  // namespace redgem::vcs
