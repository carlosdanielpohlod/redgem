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

// How a publish signs in and tells how it goes.
struct PublishHooks {
  // The token to sign in with; empty when the user did not sign in (or cancelled).
  std::function<std::string()> sign_in;
  // The step it begins ("editor.vcs.step_...", a key of the editor's texts).
  std::function<void(const char* step)> say;
};

ActionResult publish(GitRunner& git, WebClient& web, const std::filesystem::path& folder,
                     const PublishRequest& request, const PublishHooks& hooks);

// The editor's sign-in: GitHub's device flow when an OAuth app is set up (kGitHubOAuthClientId),
// showing its code with `show`; else the gh CLI's login. Empty when neither gives a token.
std::string sign_in(WebClient& web, const std::function<void(const DeviceCode&)>& show, const DeviceWait& wait);

// The credential helper git keeps sign-ins with when the user set none: the system's own store
// (the Credential Manager on Windows, the keychain on the Mac, ~/.git-credentials elsewhere).
const char* default_credential_helper();

}  // namespace redgem::vcs
