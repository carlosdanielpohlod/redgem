// The cookies one web request carries through its redirects, and the game's cookie jar between
// requests: what a Set-Cookie may set, where it then travels, and for how long.

#include <doctest/doctest.h>

#include <ctime>
#include <string>
#include <vector>

#include "core/string_helpers.hpp"
#include "net/http/http_cookies.hpp"
#include "net/http/http_message.hpp"

using namespace redgem::net;

namespace {

Url at(const std::string& host, const std::string& target = "/", bool secure = true) {
  Url url;
  url.secure = secure;
  url.host = host;
  url.port = secure ? 443 : 80;
  url.target = target;
  return url;
}

std::string cookie_header(const HttpRequest& request) {
  for (const auto& [name, value] : request.headers) {
    if (redgem::lowered(name) == "cookie") return value;
  }
  return {};
}

// The Cookie header a request to `to` carries after `set` was set at `from`.
std::string carried(const std::string& set, const Url& from, const Url& to) {
  CookieJar cookies;
  HttpResponse answer;
  answer.headers = {{"set-cookie", set}};
  cookies.take(answer, from);
  HttpRequest request;
  cookies.apply(request, to);
  return cookie_header(request);
}

}  // namespace

TEST_CASE("a cookie a redirect sets travels to where it sends the request, for that machine alone") {
  CHECK(carried("session=7; Path=/", at("example.com", "/login"), at("example.com", "/home")) == "session=7");
  CHECK(carried("session=7; Path=/", at("example.com", "/login"), at("other.example.com", "/home")).empty());
  CHECK(carried("session=7; Path=/", at("example.com", "/login"), at("example.org", "/home")).empty());
  // No Path: the folder of the address it came from, and under it.
  CHECK(carried("session=7", at("example.com", "/account/login"), at("example.com", "/account/home")) == "session=7");
  CHECK(carried("session=7", at("example.com", "/account/login"), at("example.com", "/elsewhere")).empty());
  CHECK(carried("session=7; Path=/account", at("example.com", "/login"), at("example.com", "/accountant")).empty());
}

TEST_CASE("a Domain cookie travels to subdomains, and no machine sets one for another") {
  const Url from = at("www.example.com", "/login");
  CHECK(carried("session=7; Domain=example.com; Path=/", from, at("api.example.com", "/")) == "session=7");
  CHECK(carried("session=7; Domain=.example.com; Path=/", from, at("example.com", "/")) == "session=7");
  CHECK(carried("session=7; Domain=other.com; Path=/", from, at("other.com", "/")).empty());
  CHECK(carried("session=7; Domain=com; Path=/", from, at("example.com", "/")).empty());
  CHECK(carried("session=7; Domain=api.example.com; Path=/", from, at("api.example.com", "/")).empty());
}

TEST_CASE("a Secure cookie travels only over https, and plain http cannot plant one") {
  CHECK(carried("session=7; Secure; Path=/", at("example.com", "/login"), at("example.com", "/", false)).empty());
  CHECK(carried("session=7; Secure; Path=/", at("example.com", "/login", false), at("example.com", "/")).empty());
  CHECK(carried("session=7; Secure; Path=/", at("127.0.0.1", "/login", false), at("127.0.0.1", "/", false)) ==
        "session=7");
}

TEST_CASE("a cookie already over is not kept, and takes the one of its name away") {
  CHECK(carried("session=7; Max-Age=0; Path=/", at("example.com"), at("example.com")).empty());
  CHECK(carried("session=7; Expires=Thu, 01 Jan 1970 00:00:00 GMT; Path=/", at("example.com"), at("example.com"))
            .empty());
  CookieJar cookies;
  HttpResponse first;
  first.headers = {{"set-cookie", "session=7; Path=/"}};
  cookies.take(first, at("example.com", "/login"));
  HttpResponse second;
  second.headers = {{"set-cookie", "session=; Max-Age=0; Path=/"}};
  cookies.take(second, at("example.com", "/logout"));
  HttpRequest request;
  cookies.apply(request, at("example.com", "/home"));
  CHECK(cookie_header(request).empty());
}

TEST_CASE("the chain's cookie replaces the game's of the same name, and the rest stay") {
  CookieJar cookies;
  HttpResponse answer;
  answer.headers = {{"set-cookie", "session=new; Path=/"}, {"set-cookie", "theme=dark; Path=/"}};
  cookies.take(answer, at("example.com", "/login"));
  HttpRequest request;
  request.headers = {{"Cookie", "session=old; lang=en"}};
  cookies.apply(request, at("example.com", "/home"));
  CHECK(cookie_header(request) == "lang=en; session=new; theme=dark");
}

TEST_CASE("a malformed Set-Cookie sets nothing") {
  CHECK(carried("no-equals; Path=/", at("example.com"), at("example.com")).empty());
  CHECK(carried("bad name=7; Path=/", at("example.com"), at("example.com")).empty());
  CHECK(carried("session=7; Path=/", at("example.com"), at("example.com")) == "session=7");
}

namespace {

constexpr std::time_t kNow = 1800000000;  // a moment the tests set cookies at
constexpr std::time_t kMinute = 60;

std::vector<std::string> names_going(const CookieJar& jar, std::time_t now) {
  std::vector<std::string> names;
  for (const auto& [name, value] : jar.going(at("example.com"), now)) names.push_back(name);
  return names;
}

}  // namespace

TEST_CASE("the jar lets a cookie go once its Max-Age or its Expires is past, Max-Age first") {
  CookieJar jar;
  jar.take_header("session=7; Max-Age=60; Path=/", at("example.com"), kNow);
  jar.take_header("theme=dark; Expires=Thu, 01 Jan 2099 00:00:00 GMT; Path=/", at("example.com"), kNow);
  jar.take_header("lang=en; Path=/", at("example.com"), kNow);
  jar.take_header("seen=1; Max-Age=60; Expires=Thu, 01 Jan 1970 00:00:00 GMT; Path=/", at("example.com"), kNow);
  CHECK(names_going(jar, kNow + kMinute / 2) == std::vector<std::string>{"session", "theme", "lang", "seen"});
  CHECK(names_going(jar, kNow + kMinute + 1) == std::vector<std::string>{"theme", "lang"});
  jar.clear();
  CHECK(jar.going(at("example.com"), kNow).empty());
}

void fill(CookieJar& jar, const std::string& lifetime) {
  for (std::size_t made = 0; made < kMostCookies; ++made) {
    jar.take_header("c" + std::to_string(made) + "=1; Path=/" + lifetime, at("example.com"), kNow);
  }
}

TEST_CASE("a full jar lets its oldest cookie go for a new one, any cookie already over first") {
  CookieJar jar;
  fill(jar, "");
  jar.take_header("late=1; Path=/", at("example.com"), kNow);
  const std::vector<std::string> names = names_going(jar, kNow);
  CHECK(names.size() == kMostCookies);
  CHECK(names.front() == "c1");
  CHECK(names.back() == "late");

  CookieJar lasting;
  fill(lasting, "; Max-Age=60");
  lasting.take_header("c0=1; Path=/", at("example.com"), kNow);  // (lasts: the rest are over by later)
  lasting.take_header("later=1; Path=/", at("example.com"), kNow + kMinute + 1);
  CHECK(names_going(lasting, kNow + kMinute + 1) == std::vector<std::string>{"c0", "later"});
}

TEST_CASE("an age past what a time can say keeps the cookie, and replaces its namesake") {
  CookieJar jar;
  jar.take_header("session=1; Path=/", at("example.com"), kNow);
  jar.take_header("session=2; Max-Age=9223372036854775807; Path=/", at("example.com"), kNow);
  CHECK(jar.going(at("example.com"), kNow) == std::vector<std::pair<std::string, std::string>>{{"session", "2"}});
}

TEST_CASE("the jar's Cookie header stays within a header's size, the most particular cookies in it") {
  constexpr std::size_t kLargeValue = 4000;
  const std::string large(kLargeValue, 'v');
  CookieJar jar;
  jar.take_header("wide=" + large + "; Path=/", at("example.com"), kNow);
  jar.take_header("middle=" + large + "; Path=/a", at("example.com"), kNow);
  jar.take_header("narrow=" + large + "; Path=/a/b", at("example.com"), kNow);
  HttpRequest request;
  jar.apply(request, at("example.com", "/a/b/c"), kNow);
  const std::string header = cookie_header(request);
  CHECK(header.size() <= kMaxHttpHeaderValueBytes);
  CHECK(header.rfind("narrow=", 0) == 0);
  CHECK(header.find("; middle=") != std::string::npos);
  CHECK(header.find("wide=") == std::string::npos);
}
