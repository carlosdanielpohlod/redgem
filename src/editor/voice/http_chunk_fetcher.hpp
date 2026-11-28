#pragma once

// The parts of a model's download, fetched with the engine's own web client (HTTPS through Mbed
// TLS, checked against the system's authorities), one HTTP Range request at a time.

#include <memory>

#include "editor/voice/model_download.hpp"

namespace redgem::voice {

std::unique_ptr<ChunkFetcher> http_chunk_fetcher();

}  // namespace redgem::voice
