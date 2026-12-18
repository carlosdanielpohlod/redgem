#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net/socket/socket.hpp"

namespace redgem::test {

// The most a test waits for the server's thread to hear something: a bound for a client that never
// came, never a measure (how long a request takes is the computer's).
inline constexpr float kTestServerPatience = 10.0f;

// A web server on this machine for the tests of HTTP, on a thread of its own: plain, or TLS with a
// certificate made for the test, which nothing trusts but the clients the test hands it to
// (certificate_pem). The certificate names `certificate_name` ("localhost", as url() reaches it,
// unless a test wants a name that does not match). It answers every request with the same bytes
// (or with answers in turn), or keeps quiet. Nothing it does reaches beyond this machine.
class HttpTestServer {
 public:
  enum class Kind { Plain, Secure };

  HttpTestServer(Kind kind, std::string answer, std::string certificate_name = "localhost");
  ~HttpTestServer();
  HttpTestServer(const HttpTestServer&) = delete;
  HttpTestServer& operator=(const HttpTestServer&) = delete;

  // Set before any request: the answers to the requests in turn, the last one to all after it.
  void answer_in_turn(std::vector<std::string> answers);
  // Set before any request: it reads requests and never answers them.
  void keep_quiet() { quiet_ = true; }
  // Set before any request: over TLS it ends each answer with close_notify, the goodbye that says
  // the connection's end is the server's own (without it, the end could be anyone cutting it).
  void say_goodbye() { goodbye_ = true; }
  // Set before any request: it hangs up on every connection at once, before a word of TLS.
  void hang_up_at_once() { hang_up_ = true; }
  // https://localhost:<port><path>, or http://127.0.0.1:<port><path>.
  std::string url(const std::string& path) const;
  const std::string& certificate_pem() const { return certificate_pem_; }
  // The last request it read whole, as its bytes arrived.
  std::string last_request() const;
  int requests() const { return requests_.load(); }
  // Whether a client hung up while it was being kept waiting (it gave its request up).
  bool saw_hang_up() const { return hang_ups_.load() > 0; }
  // Sleeps until it read `count` requests whole, kTestServerPatience at most: whether it did.
  bool wait_for_requests(int count) const;
  // Sleeps until a client it kept waiting hung up, kTestServerPatience at most: whether one did.
  bool wait_for_hang_up() const;

 private:
  struct Tls;  // the server's certificate and key

  void serve();
  void serve_one(net::Socket socket);
  void note_hang_up();
  // What the request numbered `index` (from 0) is answered with.
  std::string answer_to(int index) const;
  bool stopping() const { return stop_.load(); }

  Kind kind_;
  std::vector<std::string> answers_;  // (under mutex_)
  std::string certificate_pem_;
  std::unique_ptr<Tls> tls_;
  net::Socket listener_;
  std::uint16_t port_ = 0;
  std::atomic<bool> quiet_{false};
  std::atomic<bool> goodbye_{false};
  std::atomic<bool> hang_up_{false};
  std::atomic<bool> stop_{false};
  std::atomic<int> requests_{0};
  std::atomic<int> hang_ups_{0};
  mutable std::mutex mutex_;
  mutable std::condition_variable heard_;  // told when requests_ or hang_ups_ grows (under mutex_)
  std::string last_request_;
  std::thread thread_;
};

// An answer with that status line and body (and its length).
std::string http_answer(const std::string& status, const std::string& body,
                        const std::string& extra_headers = "Content-Type: application/json\r\n");

}  // namespace redgem::test
