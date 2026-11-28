#include "editor/voice/http_chunk_fetcher.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "net/http/http_client.hpp"

namespace redgem::voice {
namespace {

constexpr const char* kRangeHeader = "Range";
constexpr const char* kContentRange = "content-range";  // (an answer's header names are in lower case)
// The parts are compressed already: they come as they are, so that their lengths are the file's.
constexpr const char* kAcceptEncoding = "Accept-Encoding";
constexpr const char* kAsTheyAre = "identity";

std::string header(const net::HttpHeaders& headers, const std::string& name) {
  const auto found = std::find_if(headers.begin(), headers.end(), [&](const auto& pair) { return pair.first == name; });
  return found == headers.end() ? "" : found->second;
}

FetchedChunk chunk_of(net::HttpResponse response) {
  FetchedChunk chunk;
  chunk.status = response.status;
  chunk.content_range = header(response.headers, kContentRange);
  chunk.bytes = std::move(response.body);
  chunk.error = std::move(response.error);
  return chunk;
}

class HttpChunkFetcher final : public ChunkFetcher {
 public:
  bool fetch(const std::string& url, const ByteRange& range, std::string& error) override {
    net::HttpRequest request;
    request.method = "GET";
    request.url = url;
    request.headers = {{kRangeHeader, range_header(range)}, {kAcceptEncoding, kAsTheyAre}};
    request.timeout_seconds = net::kLongestHttpTimeoutSeconds;
    return client_.start(std::move(request), error) != 0;
  }

  std::optional<FetchedChunk> poll() override {
    std::vector<net::HttpResult> results = client_.poll();
    if (results.empty()) return std::nullopt;
    return chunk_of(std::move(results.front().response));
  }

 private:
  net::HttpClient client_;
};

}  // namespace

std::unique_ptr<ChunkFetcher> http_chunk_fetcher() { return std::make_unique<HttpChunkFetcher>(); }

}  // namespace redgem::voice
