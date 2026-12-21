#include "net/http/http_client.hpp"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <system_error>
#include <thread>

#include "core/wait_length.hpp"
#include "core/engine_thread.hpp"
#include "core/log.hpp"
#include "net/http/http_exchange.hpp"
#include "net/http/http_stream.hpp"

namespace redgem::net {

namespace {

constexpr double kMillisecondsPerSecond = 1000.0;
// How often a client that goes looks at its clock while it waits for a request's thread: the
// thread's end wakes it at once, this is only for the clock (which may be a test's).
constexpr std::chrono::milliseconds kShutdownLook{10};

}  // namespace

struct HttpClient::Ends {
  std::mutex mutex;
  std::condition_variable one_ended;
  int count = 0;  // (under mutex)

  void add_one() {
    {
      const std::lock_guard<std::mutex> lock(mutex);
      ++count;
    }
    one_ended.notify_all();
  }
};

struct HttpClient::Job {
  int id = 0;
  HttpCancel cancel;
  HttpResponse response;  // written by the thread before it finished, read by poll after
  std::thread thread;     // joined by the client (or, still busy past kHttpShutdownWait, left behind)

  // Carries the request out on a thread of its own, which holds the job too (throws
  // std::system_error when the system has no thread left).
  static void start(const std::shared_ptr<Job>& job, HttpRequest request, Url url, const HttpClient& client) {
    job->thread = std::thread([job, request = std::move(request), url = std::move(url), trust = client.trust_,
                               clock = client.clock_, ends = client.ends_] {
      run_engine_thread([&] { job->response = exchange(request, url, trust, job->cancel, *clock); });
      job->finish();
      ends->add_one();
    });
  }

  // The thread's last word: its work is over, and joining it takes a moment (what it holds is let go).
  void finish() {
    const std::lock_guard<std::mutex> lock(mutex_);
    finished_ = true;
    ended_.notify_all();
  }
  bool finished() {
    const std::lock_guard<std::mutex> lock(mutex_);
    return finished_;
  }

  // Joins the thread once it ended, by `deadline` on `clock` at most: false when it had not, and
  // is left behind.
  bool end_by(const Clock& clock, double deadline) {
    const bool ended = ended_by(clock, deadline);
    if (ended) {
      thread.join();
    } else {
      thread.detach();
    }
    return ended;
  }

 private:
  bool ended_by(const Clock& clock, double deadline) {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!finished_ && clock.now() < deadline) ended_.wait_for(lock, kShutdownLook);
    return finished_;
  }

  std::mutex mutex_;
  std::condition_variable ended_;
  bool finished_ = false;  // (under mutex_)
};

namespace {

// The program's steady clock, shared by nobody: it lasts as long as the program.
std::shared_ptr<const Clock> shared_steady_clock() { return {std::shared_ptr<const Clock>(), &steady_clock()}; }

}  // namespace

HttpClient::HttpClient(std::shared_ptr<const TrustStore> trust, std::shared_ptr<const Clock> clock)
    : trust_(std::move(trust)),
      clock_(clock ? std::move(clock) : shared_steady_clock()),
      ends_(std::make_shared<Ends>()) {}

HttpClient::~HttpClient() {
  // Every request is given up first: their threads end together, not one after the other.
  for (const auto& job : jobs_) job->cancel.cancel();
  const double deadline = clock_->now() + static_cast<double>(kHttpShutdownWait.count()) / kMillisecondsPerSecond;
  std::size_t left_behind = 0;
  for (const auto& job : jobs_) {
    if (!job->end_by(*clock_, deadline)) ++left_behind;
  }
  if (left_behind > 0) {
    log::warning(std::to_string(left_behind) + " web request(s) still busy " +
                 std::to_string(kHttpShutdownWait.count()) + " ms after the game ended (looking a name up, most " +
                 "likely) were left behind");
  }
}

int HttpClient::start(HttpRequest request, std::string& error) {
  error = request_problem(request);
  std::optional<Url> url = error.empty() ? parse_url(request.url, error) : std::nullopt;
  if (!url) return 0;
  const int id = next_id_++;
  if (request.keep_cookies) lend_jar(id, request);
  if (jobs_.size() < kMaxHttpRequestsInFlight) {
    launch(id, std::move(request), std::move(*url));
  } else {
    refused_.push_back({id, HttpResponse::failure("too many requests on their way at once (at most " +
                                                  std::to_string(kMaxHttpRequestsInFlight) + ")")});
  }
  return id;
}

// The jar as it is now goes with request `id`; what its answers set comes back to the jar.
void HttpClient::lend_jar(int id, HttpRequest& request) {
  request.jar = std::make_shared<const CookieJar>(jar_);
  keeping_cookies_.push_back(id);
}

bool HttpClient::wait(float seconds) const {
  if (!refused_.empty()) return true;
  std::unique_lock<std::mutex> lock(ends_->mutex);
  return ends_->one_ended.wait_for(lock, wait_length(seconds), [this] { return ends_->count > collected_; });
}

void HttpClient::launch(int id, HttpRequest request, Url url) {
  auto job = std::make_shared<Job>();
  job->id = id;
  try {
    Job::start(job, std::move(request), std::move(url), *this);
    jobs_.push_back(std::move(job));
  } catch (const std::system_error&) {
    refused_.push_back({id, HttpResponse::failure("the system has no thread left to send the request on")});
  }
}

std::vector<HttpResult> HttpClient::poll() {
  std::vector<HttpResult> results;
  results.swap(refused_);
  // (Each job is looked at once: one that ends meanwhile is collected at the next poll.)
  std::vector<std::shared_ptr<Job>> still_out;
  for (auto& job : jobs_) {
    if (job->finished()) {
      collect(*job, results);
    } else {
      still_out.push_back(std::move(job));
    }
  }
  jobs_.swap(still_out);
  keep_cookies_of(results);
  return results;
}

// The cookies the answers of requests that keep cookies set, into the jar (the order they came).
void HttpClient::keep_cookies_of(const std::vector<HttpResult>& results) {
  for (const HttpResult& result : results) {
    const auto keeping = std::find(keeping_cookies_.begin(), keeping_cookies_.end(), result.id);
    if (keeping == keeping_cookies_.end()) continue;
    keeping_cookies_.erase(keeping);
    for (const SetCookie& cookie : result.response.set_cookies) {
      std::string error;
      if (const auto from = parse_url(cookie.url, error)) jar_.take_header(cookie.header, *from);
    }
  }
}

std::vector<std::pair<std::string, std::string>> HttpClient::cookies_for(const std::string& url) const {
  std::string error;
  const std::optional<Url> to = parse_url(url, error);
  return to ? jar_.going(*to) : std::vector<std::pair<std::string, std::string>>{};
}

// A finished job's answer.
void HttpClient::collect(Job& job, std::vector<HttpResult>& results) {
  ++collected_;
  results.push_back({job.id, std::move(job.response)});
  job.thread.join();  // (its work is over: it is ending, in a moment)
}

}  // namespace redgem::net
