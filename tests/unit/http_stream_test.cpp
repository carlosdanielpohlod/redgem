// A web request's stream on its own (net/http/http_stream, http_tls): plain and through TLS,
// driven by hand as http_exchange drives it, against the tests' own server on this machine with
// a certificate made for the test. No request is made and nothing leaves this machine: what is
// checked is the stream's own contract — partial sends, what arrives, and how an end is told
// from a cut and from a failure.

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "integration/http_test_server.hpp"
#include "net/http/http_stream.hpp"
#include "net/http/http_trust.hpp"
#include "net/socket/socket.hpp"

using namespace redgem;
using redgem::test::http_answer;
using redgem::test::HttpTestServer;

namespace {

constexpr int kMostRounds = 2000;       // of waiting for loopback, a bound, never a measure
constexpr float kRoundSeconds = 0.005f; // one wait of a round
constexpr const char* kLocalhost = "localhost";
constexpr const char* kRequest = "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";

std::vector<std::uint8_t> request_bytes() {
  const std::string request = kRequest;
  return {request.begin(), request.end()};
}

// The port a test server's url names.
std::uint16_t port_of(const HttpTestServer& server) {
  const std::string url = server.url("/");
  const std::size_t colon = url.rfind(':');
  return static_cast<std::uint16_t>(std::stoul(url.substr(colon + 1)));
}

// A socket connected to the server, the connection settled.
net::Socket connected_to(const HttpTestServer& server) {
  std::string error;
  net::Socket socket = net::Socket::connect_to(kLocalhost, port_of(server), error);
  REQUIRE_MESSAGE(socket.valid(), error);
  net::IoStatus status = net::IoStatus::WouldBlock;
  for (int round = 0; round < kMostRounds && status == net::IoStatus::WouldBlock; ++round) {
    status = socket.connect_status();
    if (status == net::IoStatus::WouldBlock) net::Socket::wait({{&socket, true}}, kRoundSeconds);
  }
  REQUIRE(status == net::IoStatus::Ok);
  return socket;
}

// Sends `outgoing` whole through the stream, waiting as its contract asks; the flow it ended on
// when it could not (Ended, Cut or Failed), or Moved once all of it went.
net::Flow send_whole(net::HttpStream& stream, std::vector<std::uint8_t> outgoing) {
  for (int round = 0; round < kMostRounds && !outgoing.empty(); ++round) {
    const net::Flow flow = stream.send(outgoing);
    if (flow == net::Flow::WantRead || flow == net::Flow::WantWrite) {
      net::Socket::wait({{&stream.socket(), flow == net::Flow::WantWrite}}, kRoundSeconds);
    } else if (flow != net::Flow::Moved) {
      return flow;
    }
  }
  REQUIRE(outgoing.empty());
  return net::Flow::Moved;
}

// Everything the stream gives until it ends, and the flow that ended it.
std::pair<std::string, net::Flow> read_to_end(net::HttpStream& stream) {
  std::string arrived;
  for (int round = 0; round < kMostRounds; ++round) {
    std::vector<std::uint8_t> chunk;
    const net::Flow flow = stream.receive(chunk);
    arrived.append(chunk.begin(), chunk.end());
    if (flow == net::Flow::WantRead || flow == net::Flow::WantWrite) {
      net::Socket::wait({{&stream.socket(), flow == net::Flow::WantWrite}}, kRoundSeconds);
    } else if (flow != net::Flow::Moved) {
      return {arrived, flow};
    }
  }
  FAIL("the stream never ended");
  return {arrived, net::Flow::Failed};
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A TLS stream to the server, trusting only `trust`.
std::unique_ptr<net::HttpStream> secure_to(const HttpTestServer& server,
                                           std::shared_ptr<const net::TrustStore> trust) {
  std::string error;
  auto stream = net::secure_stream(connected_to(server), kLocalhost, std::move(trust), error);
  REQUIRE_MESSAGE(stream != nullptr, error);
  return stream;
}

}  // namespace

TEST_CASE("a plain stream sends in pieces, gives what arrived, and ends when the server does") {
  HttpTestServer server(HttpTestServer::Kind::Plain, http_answer("200 OK", "plain answer"));
  auto stream = net::plain_stream(connected_to(server));
  // Nothing has arrived and the server waits for a request: receiving would block, and what was
  // already in the buffer is not mistaken for an arrival.
  std::vector<std::uint8_t> already = {'x'};
  CHECK(stream->receive(already) == net::Flow::WantRead);
  CHECK(already.size() == 1);
  // The request goes out in two pieces, as a partial send leaves it.
  const std::string request = kRequest;
  REQUIRE(send_whole(*stream, {request.begin(), request.begin() + 10}) == net::Flow::Moved);
  REQUIRE(send_whole(*stream, {request.begin() + 10, request.end()}) == net::Flow::Moved);
  const auto [answer, ended] = read_to_end(*stream);
  CHECK(ended == net::Flow::Ended);
  CHECK(contains(answer, "200 OK"));
  CHECK(contains(answer, "plain answer"));
  CHECK(server.last_request() == request);
}

TEST_CASE("a TLS stream speaks only to a server whose certificate is trusted and names it") {
  HttpTestServer server(HttpTestServer::Kind::Secure, http_answer("200 OK", "secret answer"));
  server.say_goodbye();
  auto stream = secure_to(server, net::TrustStore::from_pem(server.certificate_pem()));
  REQUIRE(send_whole(*stream, request_bytes()) == net::Flow::Moved);
  const auto [answer, ended] = read_to_end(*stream);
  // The server said goodbye (close_notify): the end is its own, told as Ended, not Cut.
  CHECK(ended == net::Flow::Ended);
  CHECK(contains(answer, "secret answer"));
  CHECK(server.requests() == 1);
}

TEST_CASE("a TLS stream cut without the server's goodbye is Cut, not Ended") {
  HttpTestServer server(HttpTestServer::Kind::Secure, http_answer("200 OK", "cut answer"));
  auto stream = secure_to(server, net::TrustStore::from_pem(server.certificate_pem()));
  REQUIRE(send_whole(*stream, request_bytes()) == net::Flow::Moved);
  const auto [answer, ended] = read_to_end(*stream);
  CHECK(ended == net::Flow::Cut);
  CHECK(contains(answer, "cut answer"));  // what arrived before the cut is still given
}

TEST_CASE("a TLS stream to a certificate nobody trusts fails, and nothing is sent") {
  HttpTestServer server(HttpTestServer::Kind::Secure, http_answer("200 OK", "never"));
  HttpTestServer other(HttpTestServer::Kind::Secure, http_answer("200 OK", "never"));
  // Only the other server's certificate is trusted: this one's is not vouched for.
  auto stream = secure_to(server, net::TrustStore::from_pem(other.certificate_pem()));
  const net::Flow flow = send_whole(*stream, request_bytes());
  CHECK(flow == net::Flow::Failed);
  CHECK(contains(stream->error(), "certificate"));
  CHECK(server.requests() == 0);
}

TEST_CASE("a TLS stream to a trusted certificate naming another machine fails the same way") {
  HttpTestServer server(HttpTestServer::Kind::Secure, http_answer("200 OK", "never"), "other.example");
  auto stream = secure_to(server, net::TrustStore::from_pem(server.certificate_pem()));
  const net::Flow flow = send_whole(*stream, request_bytes());
  CHECK(flow == net::Flow::Failed);
  CHECK(contains(stream->error(), "certificate"));
  CHECK(server.requests() == 0);
}

TEST_CASE("a secure stream cannot even start with nothing trusted") {
  HttpTestServer server(HttpTestServer::Kind::Secure, http_answer("200 OK", "never"));
  std::string error;
  const auto stream =
      net::secure_stream(connected_to(server), kLocalhost, net::TrustStore::from_pem(""), error);
  CHECK(stream == nullptr);
  CHECK(contains(error, "no trusted certificates"));
}
