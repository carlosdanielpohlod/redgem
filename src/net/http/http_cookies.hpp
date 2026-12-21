#pragma once

#include <cstddef>
#include <ctime>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "net/http/http_request.hpp"
#include "net/http/http_url.hpp"

// Cookies kept as a browser keeps them: those one request carries through its redirects (a login
// that answers with a redirect and a Set-Cookie, the usual shape of signing in, reaches the page
// it sends the request to signed in), and the game's cookie jar between requests (HTTP's
// keep_cookies:, see http_client.hpp). What an answer sets also comes back to the game as
// response.set_cookies, for a game that keeps and sends cookies itself (cookies:).
namespace redgem::net {

// The most cookies a jar holds (one redirect chain's, or the game's: past it, the oldest gives way
// to a new one), and the longest one (its name and value: a longer one is not kept).
inline constexpr std::size_t kMostCookies = 64;
inline constexpr std::size_t kLongestCookie = 4096;

class CookieJar {
 public:
  // One Set-Cookie header read: the cookie it sets, and whether it is already over (which
  // takes the cookie of its name, domain and path away).
  struct Offered {
    std::string name;
    std::string value;
    std::string domain;
    std::string path;
    bool host_only = true;
    bool secure = false;
    bool over = false;
    std::optional<std::time_t> expires;  // when it is over (Max-Age or Expires); none: never, here
  };
  // Takes the Set-Cookie headers of an answer that came from `from`. A cookie is kept for the
  // machine that set it alone, unless its Domain names that machine or one above it (never a
  // single label, as "com"); its Path, or the folder of the address it came from; and a Secure
  // cookie only from https (or this machine). One already past its Max-Age or Expires takes the
  // cookie of its name, domain and path away instead of being kept. Times are `now`'s.
  void take(const HttpResponse& answer, const Url& from, std::time_t now = std::time(nullptr));
  // One Set-Cookie header, as take reads each.
  void take_header(const std::string& set_cookie, const Url& from, std::time_t now = std::time(nullptr));
  // Puts the cookies that belong at `to` (its machine, its path, https for a Secure one, and not
  // over by `now`) into the request's Cookie header, beside the cookies the game itself sent: one
  // the jar holds replaces the game's of the same name, as the newer of the two. The header stays
  // within kMaxHttpHeaderValueBytes: the least particular cookies past it stay behind.
  void apply(HttpRequest& request, const Url& to, std::time_t now = std::time(nullptr)) const;
  // The cookies that would go to `to` by `now`, name and value, in the order they would go.
  std::vector<std::pair<std::string, std::string>> going(const Url& to, std::time_t now = std::time(nullptr)) const;
  void clear() { cookies_.clear(); }

 private:
  struct Cookie {
    std::string name;
    std::string value;
    std::string domain;  // in lower case
    std::string path;
    bool host_only = true;  // set without Domain: that machine alone, no subdomain of it
    bool secure = false;
    std::optional<std::time_t> expires;
  };
  void keep(const std::optional<Offered>& offered, std::time_t now);
  std::vector<const Cookie*> going_to(const Url& to, std::time_t now) const;
  static void add_fitting(const std::vector<const Cookie*>& going, std::vector<std::string>& pairs);
  std::vector<Cookie> cookies_;  // in the order they were first set
};

}  // namespace redgem::net
