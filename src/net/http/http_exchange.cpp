#include "net/http/http_exchange.hpp"

#include <optional>
#include <vector>

#include "net/http/http_cookies.hpp"
#include "net/http/http_encoding.hpp"
#include "net/http/http_message.hpp"
#include "net/http/http_redirect.hpp"
#include "net/http/http_response_parser.hpp"
#include "net/http/http_stream.hpp"
#include "net/private_address.hpp"

namespace redgem::net {

namespace {

bool waits(Flow flow) { return flow == Flow::WantRead || flow == Flow::WantWrite; }

constexpr const char* kSetCookieHeader = "set-cookie";  // an answer's names are in lower case

// The Set-Cookie headers of `response`, which came from `from`, kept after the ones already kept:
// a redirect's cookies are the game's to keep too. (Within the chain they also travel on, as
// http_cookies.hpp says.)
void keep_set_cookies(const HttpResponse& response, const Url& from, std::vector<SetCookie>& kept) {
  for (const auto& [name, value] : response.headers) {
    if (name == kSetCookieHeader) kept.push_back({value, url_text(from)});
  }
}

// A connection to the machine at `url`, made; invalid, with `error`, when none could be.
Socket connect(const Url& url, const Patience& patience, std::string& error) {
  Socket socket = Socket::connect_to(url.host, url.port, error);
  while (socket.valid()) {
    const IoStatus status = socket.connect_status();
    if (status == IoStatus::Ok) return socket;
    if (status == IoStatus::Closed) {
      error = "cannot connect to " + url.authority();
    } else if (!patience.wait(socket, true)) {
      error = patience.why();
    }
    if (!error.empty()) socket.close();
  }
  return socket;
}

std::string metadata_refusal(const std::string& address) {
  return "no request goes to a cloud's metadata address (" + address + ")";
}

std::unique_ptr<HttpStream> open_stream(Socket socket, const Url& url, const std::shared_ptr<const TrustStore>& trust,
                                        std::string& error) {
  // (Told apart by where the name led, as below: a name of the game's choosing can lead there too.)
  if (is_cloud_metadata_address(socket.peer_address())) {
    error = metadata_refusal(socket.peer_address());
    return nullptr;
  }
  if (url.secure) return secure_stream(std::move(socket), url.host, trust ? trust : TrustStore::system(), error);
  // (Plain text only where nobody on the internet can read it: told apart by where the name led.)
  if (is_private_address(socket.peer_address())) return plain_stream(std::move(socket));
  error = "http:// only reaches this machine and its local network: use https://";
  return nullptr;
}

// One step: sending what is left of the request, or once it all went, reading the answer.
Flow step(HttpStream& stream, std::vector<std::uint8_t>& outgoing, HttpResponseParser& parser) {
  if (!outgoing.empty()) return stream.send(outgoing);
  std::vector<std::uint8_t> arrived;
  const Flow flow = stream.receive(arrived);
  parser.feed(reinterpret_cast<const char*>(arrived.data()), arrived.size());
  if (flow == Flow::Ended) parser.end_of_stream();
  if (flow == Flow::Cut) parser.cut_off();
  return flow;
}

// Whether the connection ended (cleanly or not) before the whole request went: nothing more can
// go, nor come.
bool ended(Flow flow) { return flow == Flow::Ended || flow == Flow::Cut; }

// One turn of the exchange: the step taken, and the request's failure when that step ended it.
std::optional<HttpResponse> turn(HttpStream& stream, std::vector<std::uint8_t>& outgoing, HttpResponseParser& parser,
                                 const Patience& patience) {
  const bool sending = !outgoing.empty();
  const Flow flow = step(stream, outgoing, parser);
  if (flow == Flow::Failed) return HttpResponse::failure(stream.error());
  if (sending && ended(flow)) return HttpResponse::failure("the connection ended before the request was sent");
  const bool can_go_on = !waits(flow) || patience.wait(stream.socket(), flow == Flow::WantWrite);
  if (!can_go_on) return HttpResponse::failure(patience.why());
  return std::nullopt;
}

HttpResponse converse(HttpStream& stream, const std::string& request, const Patience& patience) {
  std::vector<std::uint8_t> outgoing(request.begin(), request.end());
  HttpResponseParser parser;
  // (The time and the game ending are looked at on every turn: no flow keeps the loop going past them.)
  while (parser.state() == HttpResponseParser::State::Reading) {
    if (patience.over()) return HttpResponse::failure(patience.why());
    if (auto failed = turn(stream, outgoing, parser, patience)) return std::move(*failed);
  }
  return parser.take();
}

// One request to one address, a redirect in its answer not followed. Every address a request is
// sent to goes through here, its checks and all: a redirect cannot lead around them.
HttpResponse exchange_once(const HttpRequest& request, const Url& url, const std::shared_ptr<const TrustStore>& trust,
                           const Patience& patience) {
  // (An address written in numbers is refused before connecting; one a name leads to, once connected.)
  if (is_cloud_metadata_address(url.host)) return HttpResponse::failure(metadata_refusal(url.host));
  std::string error;
  Socket socket = connect(url, patience, error);
  if (!socket.valid()) return HttpResponse::failure(error);
  std::unique_ptr<HttpStream> stream = open_stream(std::move(socket), url, trust, error);
  if (!stream) return HttpResponse::failure(error);
  return converse(*stream, request_text(request, url), patience);
}

// Follows one more redirect, unless as many as the request follows were already.
bool redirect_again(int redirects, HttpRequest& request, Url& url, const HttpResponse& answer, std::string& error) {
  if (redirects < request.max_redirects) return follow_redirect(request, url, answer, error);
  error = "the answer redirected more than " + std::to_string(request.max_redirects) + " times";
  return false;
}

// Whether the request goes on to where its answer sends it: one that follows none gets the
// redirect itself as its answer.
bool goes_on(const HttpRequest& request, const HttpResponse& response) {
  return request.max_redirects > 0 && is_followed_redirect(response);
}

// The answer as the game gets it: where it came from, and its body decompressed. A body that
// cannot be is the answer's error, its status and headers kept (and its body dropped).
HttpResponse finished(HttpResponse response, const Url& url) {
  response.url = url_text(url);
  if (!response.error.empty()) return response;
  response.error = decode_body(response);
  if (!response.error.empty()) response.body.clear();
  return response;
}

// The answer as the game gets it, carrying every Set-Cookie the way there gave it.
HttpResponse with_set_cookies(HttpResponse response, std::vector<SetCookie> set_cookies, const Url& url) {
  response.set_cookies = std::move(set_cookies);
  return finished(std::move(response), url);
}

// A request on its way through its redirects: where it goes next, and the cookies gathered.
struct Chain {
  HttpRequest next;
  Url at;
  std::vector<SetCookie> set_cookies;
  CookieJar cookies;  // the jar it went with, and what this chain's answers set, for where it goes
};

// The request as it goes to where the chain is: with the jar's cookies that belong there (made
// for each hop, so none follows a redirect to where its Path or Domain does not reach).
HttpRequest with_jar(const Chain& chain) {
  HttpRequest sent = chain.next;
  chain.cookies.apply(sent, chain.at);
  return sent;
}

// One hop of the chain: the answer when the chain ends there, nothing when it goes on to where
// the answer sends the request.
std::optional<HttpResponse> hop(Chain& chain, const std::shared_ptr<const TrustStore>& trust, const Patience& patience,
                                int redirects) {
  HttpResponse response = exchange_once(with_jar(chain), chain.at, trust, patience);
  keep_set_cookies(response, chain.at, chain.set_cookies);
  if (!goes_on(chain.next, response)) {
    return with_set_cookies(std::move(response), std::move(chain.set_cookies), chain.at);
  }
  chain.cookies.take(response, chain.at);
  std::string error;
  if (!redirect_again(redirects, chain.next, chain.at, response, error)) {
    return with_set_cookies(HttpResponse::failure(error), std::move(chain.set_cookies), chain.at);
  }
  return std::nullopt;
}

}  // namespace

HttpResponse exchange(const HttpRequest& request, const Url& url, const std::shared_ptr<const TrustStore>& trust,
                      const HttpCancel& cancel, const Clock& clock) {
  // (The timeout is the whole request's, its redirects and all.)
  const Patience patience(request.timeout_seconds, cancel, clock);
  Chain chain{request, url, {}, request.jar ? *request.jar : CookieJar{}};
  for (int redirects = 0;; ++redirects) {
    if (auto answer = hop(chain, trust, patience, redirects)) return std::move(*answer);
  }
}

}  // namespace redgem::net
