#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "net/http/http_request.hpp"
#include "net/http/http_url.hpp"

// The cookies one request carries through its redirects, and no further: a login that answers
// with a redirect and a Set-Cookie (the usual shape of signing in) reaches the page it sends the
// request to signed in, as a browser would. There is still no cookie jar between requests: what
// an answer sets comes back to the game as response.set_cookies, and the game keeps and sends
// what it wants itself (cookies:).
namespace redgem::net {

// The most cookies one redirect chain carries, and the longest one (its name and value): a
// server setting more is not followed past them.
inline constexpr std::size_t kMostRedirectCookies = 64;
inline constexpr std::size_t kLongestRedirectCookie = 4096;

class RedirectCookies {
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
  };
  // Takes the Set-Cookie headers of an answer that came from `from`. A cookie is kept for the
  // machine that set it alone, unless its Domain names that machine or one above it (never a
  // single label, as "com"); its Path, or the folder of the address it came from; and a Secure
  // cookie only from https (or this machine). One already past its Max-Age or Expires takes the
  // cookie of its name, domain and path away instead of being kept.
  void take(const HttpResponse& answer, const Url& from);
  // Puts the cookies that belong at `to` (its machine, its path, https for a Secure one) into
  // the request's Cookie header, beside the cookies the game itself sent: one the chain set
  // replaces the game's of the same name, as the newer of the two.
  void apply(HttpRequest& request, const Url& to) const;

 private:
  struct Cookie {
    std::string name;
    std::string value;
    std::string domain;  // in lower case
    std::string path;
    bool host_only = true;  // set without Domain: that machine alone, no subdomain of it
    bool secure = false;
  };
  void keep(const std::optional<Offered>& offered);
  std::vector<const Cookie*> going_to(const Url& to) const;
  std::vector<Cookie> cookies_;  // in the order they were first set
};

}  // namespace redgem::net
