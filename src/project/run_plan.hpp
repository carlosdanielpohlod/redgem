#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "project/run_input.hpp"
#include "project/tool_line.hpp"

namespace redgem::tools {

inline constexpr const char* kSeedOption = "--seed";
inline constexpr const char* kInputOption = "--input";
inline constexpr const char* kAssertOption = "--assert";
inline constexpr const char* kUntilOption = "--until";
inline constexpr const char* kPrintOption = "--print";
inline constexpr const char* kEveryOption = "--every";
// Times the frames and samples the scripts (see run_profile.hpp).
inline constexpr const char* kProfileOption = "--profile";

inline constexpr long long kDefaultPrintEvery = 60;

struct RunPlan {
  std::uint32_t seed = 0;
  std::vector<RunInput> input;
  std::optional<std::string> assertion{};
  std::optional<std::string> until{};
  std::optional<std::string> print{};
  long long every = kDefaultPrintEvery;
  bool profile = false;  // --profile (see run_profile.hpp)
};

// Fully validates a plan before a game is created or any script is run.
std::variant<RunPlan, std::string> read_run_plan(const ToolLine& line, long long frames);
// The events of an --input file for a game of `frames` frames, in frame order; what is wrong with
// them otherwise.
std::variant<std::vector<RunInput>, std::string> read_input_plan(const std::filesystem::path& file, long long frames);

struct RunOutcome {
  long long frames = 0;
  bool failed = false;
  std::string output;
  std::string problem;
};

}  // namespace redgem::tools
