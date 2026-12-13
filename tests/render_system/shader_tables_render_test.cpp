// The tables the lit shaders index in loops (the soft shadows' disc, the water's waves) hold their
// numbers once a program links: set by the engine, not left to the uniforms' initializers, which
// some drivers leave at zero.

#include <doctest/doctest.h>
#include <raylib.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render/gl_extras.hpp"
#include "render/shader_programs.hpp"
#include "render/shaders/lit_fragment.hpp"
#include "render/shaders/lit_vertex.hpp"
#include "render/shaders/shader_tables.hpp"
#include "render_system/render_stage.hpp"

using namespace redgem;

namespace {

constexpr int kStageSide = 64;  // pixels: only for a context to link in

// Every lit feature that declares a table: the soft shadows and the water.
shaders::LitFeatures with_every_table() {
  shaders::LitFeatures features;
  features.soft_shadows = true;
  features.water = true;
  return features;
}

}  // namespace

TEST_CASE("the lit shader holds each table's numbers once it links, whatever its initializers") {
  test::RenderStage stage(kStageSide, kStageSide);
  const Shader lit = render_detail::compile_shader(shaders::lit_vertex().c_str(),
                                                   shaders::lit_fragment(with_every_table()).c_str(), "lit");
  for (const shaders::ShaderTable& table : shaders::kShaderTables) {
    CAPTURE(std::string(table.name));
    const std::vector<float> held = render_detail::uniform_floats(lit.id, table.name, table.count, table.components);
    const std::size_t floats = static_cast<std::size_t>(table.count) * static_cast<std::size_t>(table.components);
    REQUIRE(held.size() == floats);
    for (std::size_t i = 0; i < floats; ++i) CHECK(held[i] == doctest::Approx(table.values[i]));
  }
  UnloadShader(lit);
}
