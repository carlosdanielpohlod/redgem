#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// What a game asks of the web (HTTP in Ruby), and what comes back.
namespace redgem::net {

// What one game may ask of the web: an answer's size (its status line and headers apart), the
// requests on their way at once, and how long one may take unless told otherwise (and at most).
inline constexpr std::size_t kMaxHttpBodyBytes = 8 * 1024 * 1024;
// How large a compressed (gzip or deflate) answer may grow once decompressed: the same as an
// answer's size, so a small body that inflates to gigabytes (a decompression bomb) is refused.
inline constexpr std::size_t kMaxHttpDecodedBodyBytes = kMaxHttpBodyBytes;
inline constexpr std::size_t kMaxHttpHeadBytes = 64 * 1024;
inline constexpr std::size_t kMaxHttpRequestsInFlight = 16;
inline constexpr float kDefaultHttpTimeoutSeconds = 15.0f;
inline constexpr float kLongestHttpTimeoutSeconds = 120.0f;
// How many redirects one request follows unless it says otherwise, and the most it may say:
// one more answer redirecting past that is an error.
inline constexpr int kDefaultHttpRedirects = 10;
inline constexpr int kMostHttpRedirects = 50;
// What a request may carry besides its body: headers, and how long each value may be.
inline constexpr std::size_t kMaxHttpRequestHeaders = 64;
inline constexpr std::size_t kMaxHttpHeaderValueBytes = 8 * 1024;

// Names and values, in the order they were given (an answer's names are in lower case).
using HttpHeaders = std::vector<std::pair<std::string, std::string>>;

class CookieJar;  // http_cookies.hpp

struct HttpRequest {
  std::string method;  // GET, POST, PUT, PATCH or DELETE
  std::string url;
  HttpHeaders headers;
  std::string body;
  float timeout_seconds = kDefaultHttpTimeoutSeconds;
  // How many redirects are followed (see http_redirect.hpp); 0 gives the redirect itself as
  // the answer, as redirects: false does in Ruby.
  int max_redirects = kDefaultHttpRedirects;
  // Whether it goes with the client's cookie jar: the cookies it holds for where the request goes
  // travel with it, and the cookies the answers set are kept in it (see HttpClient).
  bool keep_cookies = false;
  // The jar as it was when the request was sent (the client's copy: its thread reads this one).
  std::shared_ptr<const CookieJar> jar{};
};

// A Set-Cookie header an answer carried, as it came, and the address of the answer.
struct SetCookie {
  std::string header;
  std::string url;
};

struct HttpResponse {
  int status = 0;  // 0 when no answer came: `error` says why
  HttpHeaders headers;
  std::string body;  // decompressed, when the server sent it with gzip or deflate
  std::string error;
  // The address the answer came from once redirects were followed (when none came, the last one
  // tried).
  std::string url;
  // Each Set-Cookie the answer carried, as it came (its attributes and all), in order, a
  // redirect's own before the answer it led to. Apart from `headers`, which joins a repeated
  // header's values: joined, where one cookie ends and the next begins is lost (an Expires date
  // holds a comma of its own).
  std::vector<SetCookie> set_cookies;

  static HttpResponse failure(std::string why) {
    HttpResponse response;
    response.error = std::move(why);
    return response;
  }
};

// Why a request cannot go out as it is (its method, its headers, its body, its timeout or how
// many redirects it follows); empty
// when it can. Its URL is checked apart (parse_url).
std::string request_problem(const HttpRequest& request);

}  // namespace redgem::net
