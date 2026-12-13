// What the lit shader costs every surface it draws. It is one shader for all of them, so work that
// only a falling sheet or a pool needs still sets how much fast memory each pixel of a wall or a
// tree holds on to. Past what the card has, the compiler moves its tables to slow memory that every
// pixel fills in first: a pool's depth read once did that, and a forest's surfaces took 4 to 6
// times as long. Each lit shader with water must keep (nearly) all of its work in fast memory.
// The air starting away from the eye (Environment fog_start or fog_ramp) must cost little more of
// it: each shader with a start keeps to about what the same shader without one uses (one once
// tipped every sky lighting table into slow memory and made the frame 4 times slower). Only
// NVIDIA's driver shows what it compiled; on others the test says so and checks nothing.
#include <doctest/doctest.h>
#include <raylib.h>
#include <rlgl.h>

#include <cstddef>
#include <string>

#include "external/glad.h"
#include "render/shader_programs.hpp"
#include "render/shaders/lit_fragment.hpp"
#include "render/shaders/lit_vertex.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;
using redgem::test::RenderStage;

namespace {

// Entries of slow memory a lit shader's pixels may use (it had 40 before the spill, 454 with it).
constexpr long kMostSlowMemory = 64;
constexpr int kOtherFeatures = 5;  // sky picture, soft shadows, clearcoat, terrain, atmosphere
constexpr long kNotShown = -1;     // the driver does not show what it compiled
constexpr long kStartMargin = 8;   // entries a start may add (a small local table; the spill added 414)
constexpr const char* kFragmentProgram = "!!NVfp";
constexpr const char* kSlowMemory = "TEMP lmem0[";

shaders::LitFeatures water_features(int bits, bool air_start) {
  shaders::LitFeatures features;
  features.sky_picture = (bits & 1) != 0;
  features.soft_shadows = (bits & 2) != 0;
  features.clearcoat = (bits & 4) != 0;
  features.terrain = (bits & 8) != 0;
  features.atmosphere = (bits & 16) != 0;
  features.air_start = air_start;
  features.water = true;
  return features;
}

// What the driver made of a program (NVIDIA's holds its assembly as text).
std::string program_binary(unsigned program) {
  GLint length = 0;
  glGetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
  std::string data(static_cast<std::size_t>(length), '\0');
  GLenum format = 0;
  glGetProgramBinary(program, length, nullptr, &format, data.data());
  return data;
}

// The entries of slow memory the fragment program declares (0 for none); -1 when the binary is not
// NVIDIA's assembly.
long fragment_slow_memory(const std::string& binary) {
  const std::size_t fragment = binary.find(kFragmentProgram);
  if (fragment == std::string::npos) return kNotShown;
  const std::size_t end = binary.find("END", fragment);
  const std::size_t slow = binary.find(kSlowMemory, fragment);
  if (slow == std::string::npos || slow > end) return 0;
  return std::stol(binary.substr(slow + std::char_traits<char>::length(kSlowMemory)));
}

// The slow memory of the lit shader with these features.
long lit_slow_memory(const shaders::LitFeatures& features) {
  const Shader lit =
      render_detail::compile_shader(shaders::lit_vertex().c_str(), shaders::lit_fragment(features).c_str(), "lit");
  REQUIRE(lit.id != rlGetShaderIdDefault());  // it compiled, so it is the lit shader that is measured
  const long slow = fragment_slow_memory(program_binary(lit.id));
  UnloadShader(lit);
  return slow;
}

}  // namespace

TEST_CASE("every lit shader with water keeps its pixels' work in fast memory, a fog start's too") {
  RenderStage stage;  // (a window to compile in)
  for (int bits = 0; bits < (1 << kOtherFeatures); ++bits) {
    CAPTURE(bits);
    const long from_eye = lit_slow_memory(water_features(bits, false));
    if (from_eye == kNotShown) {
      MESSAGE("this driver does not show what it compiled: nothing checked");
      return;
    }
    const long started = lit_slow_memory(water_features(bits, true));
    CHECK(from_eye <= kMostSlowMemory);
    CHECK(started <= kMostSlowMemory);
    CHECK(started <= from_eye + kStartMargin);
  }
}
