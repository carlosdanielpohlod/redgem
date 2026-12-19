#include "server/status_request.hpp"

namespace redgem::server {

namespace {

constexpr const char* kHeadEnd = "\r\n\r\n";
constexpr const char* kBareHeadEnd = "\n\n";  // (a request typed by hand may end its lines so)
constexpr const char* kGet = "GET ";
constexpr const char* kHead = "HEAD ";
constexpr const char* kEmptyLines = "\r\n";  // (a request may follow empty lines: they are skipped)
constexpr const char* kOk = "HTTP/1.1 200 OK\r\n";
constexpr const char* kNotAllowed = "HTTP/1.1 405 Method Not Allowed\r\nAllow: GET\r\n";
constexpr const char* kJsonType = "Content-Type: application/json\r\n";
constexpr const char* kMetricsType = "Content-Type: text/plain; version=0.0.4; charset=utf-8\r\n";
constexpr const char* kMetricsPath = "/metrics";  // what a Prometheus server scrapes
constexpr char kSpace = ' ';
constexpr char kQueryStart = '?';
constexpr const char* kLength = "Content-Length: ";
// Every answer is the last on its connection, and is about now: nothing keeps it.
constexpr const char* kClosingHeaders = "Cache-Control: no-store\r\nConnection: close\r\n";
constexpr const char* kLineEnd = "\r\n";

bool contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

bool head_arrived(const std::string& received) {
  return contains(received, kHeadEnd) || contains(received, kBareHeadEnd);
}

// Whether a connection asks for nothing: it is still there, and said nothing for long enough.
// (One that hung up having said nothing, a check that the port is open, is not answered.)
bool asks_nothing(const std::string& received, float waited, bool hung_up) {
  return received.empty() && !hung_up && waited >= kPlainAnswerAfterSeconds;
}

// Whether a request that is not whole never will be in time.
bool gave_up(float waited, bool hung_up) { return hung_up || waited >= kStatusRequestSeconds; }

// The request with the empty lines before it skipped.
std::string request_line_onwards(const std::string& request) {
  const std::size_t start = request.find_first_not_of(kEmptyLines);
  return start == std::string::npos ? std::string() : request.substr(start);
}

bool starts_with(const std::string& text, const char* start) { return text.rfind(start, 0) == 0; }

// The path a request line asks for ("/metrics" of "GET /metrics?x=1 HTTP/1.1"), without its
// query; empty when the line holds none.
std::string asked_path(const std::string& request_line) {
  const std::size_t start = request_line.find(kSpace);
  if (start == std::string::npos) return {};
  const std::size_t end = request_line.find(kSpace, start + 1);
  std::string path = request_line.substr(start + 1, end - start - 1);
  return path.substr(0, path.find(kQueryStart));
}

std::string answer(const std::string& status_and_headers, const std::string& body) {
  return status_and_headers + kLength + std::to_string(body.size()) + kLineEnd + kClosingHeaders + kLineEnd + body;
}

// An answer's status line and headers, its body (at its end) left out.
std::string without_body(const std::string& whole, const std::string& body) {
  return whole.substr(0, whole.size() - body.size());
}

}  // namespace

StatusReply status_reply(const std::string& received, float waited, bool hung_up) {
  if (received.size() > kMostStatusRequestBytes) return StatusReply::Drop;
  if (waited >= kStatusRequestSeconds) return StatusReply::Drop;  // (even a head that just got here)
  if (head_arrived(received)) return StatusReply::Http;
  if (asks_nothing(received, waited, hung_up)) return StatusReply::Plain;
  if (gave_up(waited, hung_up)) return StatusReply::Drop;
  return StatusReply::Wait;
}

std::string http_status_answer(const std::string& request, const std::string& document,
                               const std::string& metrics) {
  const std::string asked = request_line_onwards(request);
  const bool for_metrics = asked_path(asked) == kMetricsPath;
  const std::string& body = for_metrics ? metrics : document;
  const std::string ok = std::string(kOk) + (for_metrics ? kMetricsType : kJsonType);
  if (starts_with(asked, kGet)) return answer(ok, body);
  // (HEAD: what GET would answer, without the document.)
  if (starts_with(asked, kHead)) return without_body(answer(ok, body), body);
  return answer(kNotAllowed, {});
}

std::string plain_status_answer(const std::string& document) { return document + "\n"; }

}  // namespace redgem::server
