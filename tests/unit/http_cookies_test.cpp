// The cookies one web request carries through its redirects: what a redirect's Set-Cookie may
// set, and where it then travels.

#include <doctest/doctest.h>

#include <string>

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
  RedirectCookies cookies;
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
  RedirectCookies cookies;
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
  RedirectCookies cookies;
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
