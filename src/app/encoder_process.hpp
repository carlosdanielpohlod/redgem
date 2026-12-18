#pragma once

// The video encoder: a program of its own, started with its arguments as they are (through no
// shell, except on Windows, where each is quoted) and fed through a pipe on its standard input.

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/clock.hpp"

namespace redgem {

struct EncoderProcess {
  std::FILE* input = nullptr;  // null: it could not be started
  long long id = 0;            // the process, where the system names it
};

// Starts `arguments` (the program first) reading from a pipe.
EncoderProcess start_process(const std::vector<std::string>& arguments);
// Closes its input and waits for it to end. True when it ended well.
bool finish_process(EncoderProcess& process);
// Whether `arguments` start and end well (what they print is thrown away).
bool runs(const std::vector<std::string>& arguments);

// How a program run to its end ended.
struct ProcessEnd {
  bool started = false;
  bool exited = false;     // it ended by itself (false: a signal, such as a crash, ended it)
  int code = 0;            // its exit code when it exited; the signal's number otherwise
  bool timed_out = false;  // it ran past its time limit, and was killed (see run_within)
};
// Runs `arguments` to their end with nothing on standard input and what they print, output and
// errors alike, written to `output`. A crash of the program is its own, not its caller's.
ProcessEnd run_to_end(const std::vector<std::string>& arguments, const std::filesystem::path& output);
// The same with its errors written to `errors`, apart from its output (output that is a file's
// bytes, which a warning must not get into).
ProcessEnd run_to_end(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      const std::filesystem::path& errors);
// The first run_to_end, for at most `limit`: past it the program is killed (by its process id;
// on Windows, with what it started), and timed_out says so. What it wrote until then is kept.
// The limit is kept on `clock` (a test's, in tests); on Windows, on the system's own wait.
ProcessEnd run_within(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      std::chrono::milliseconds limit, Clock& clock = steady_clock());
// The same with its errors apart from its output: written to `errors`, or thrown away when
// there is none (a program that logs without end then fills no file while it runs out its limit).
ProcessEnd run_within(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      const std::optional<std::filesystem::path>& errors, std::chrono::milliseconds limit,
                      Clock& clock = steady_clock());

}  // namespace redgem
