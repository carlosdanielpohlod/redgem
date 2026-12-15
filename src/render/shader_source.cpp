#include "render/shader_source.hpp"

#include <iomanip>
#include <locale>
#include <sstream>

#include "render/gpu_profile.hpp"
#include "render/shaders/shader_tables.hpp"
#include "render/shaders/uniforms.hpp"
#include "render/texel_rows.hpp"

namespace redgem::shaders {
namespace {

constexpr const char* kDefine = "\n#define ";
constexpr const char* kNameValueSeparator = " ";

std::string define(const char* name, int value) {
  return std::string(kDefine) + name + kNameValueSeparator + std::to_string(value);
}

constexpr const char* kTableMarkClose = ")";
constexpr int kNumberDigits = 9;  // enough for a float to come back as it was
#if defined(GRAPHICS_API_OPENGL_ES3)
constexpr bool kTablesAsConstants = true;
#else
constexpr bool kTablesAsConstants = false;
#endif

// (In the classic locale: a game's own, with a decimal comma, would write a number GLSL cannot read.)
std::string number(float value) {
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << std::setprecision(kNumberDigits) << value;
  std::string written = text.str();
  if (written.find_first_of(".e") == std::string::npos) written += ".0";
  return written;
}

std::string entry(const ShaderTable& table, int index) {
  std::string text = table.components == kScalar ? std::string() : std::string(table.type) + "(";
  for (int c = 0; c < table.components; ++c) {
    if (c > 0) text += ", ";
    text += number(table.values[index * table.components + c]);
  }
  return table.components == kScalar ? text : text + ")";
}

std::string declaration(const ShaderTable& table, bool constants) {
  const std::string sized = std::string(table.type) + " " + table.name + "[" + std::to_string(table.count) + "]";
  if (!constants) return "uniform " + sized + ";";
  std::string text = "const " + sized + " = " + table.type + "[" + std::to_string(table.count) + "](";
  for (int i = 0; i < table.count; ++i) text += (i > 0 ? ", " : "") + entry(table, i);
  return text + ");";
}

const ShaderTable* table_named(const std::string& name) {
  for (const ShaderTable& table : kShaderTables) {
    if (name == table.name) return &table;
  }
  return nullptr;
}

// The mark at `at` replaced by its table's declaration; where to look for the next one (past an
// unknown mark, left for the compiler to refuse; nowhere past one never closed).
std::size_t expand_table(std::string& source, std::size_t at, bool constants) {
  const std::size_t name_at = at + std::string(kTableMarkOpen).size();
  const std::size_t close = source.find(kTableMarkClose, name_at);
  if (close == std::string::npos) return std::string::npos;
  const ShaderTable* table = table_named(source.substr(name_at, close - name_at));
  if (table == nullptr) return close;
  const std::string declared = declaration(*table, constants);
  source.replace(at, close + 1 - at, declared);
  return at + declared.size();
}

}  // namespace

std::string with_tables(std::string source, bool constants) {
  std::size_t at = 0;
  while ((at = source.find(kTableMarkOpen, at)) != std::string::npos) at = expand_table(source, at, constants);
  return source;
}

std::string with_header(const std::string& source, const std::string& header, int texels_per_row,
                        int max_point_lights) {
  const std::size_t version = source.find(kDesktopVersionLine);
  if (version == std::string::npos) return source;
  const std::string limits = define(kTexelRowName, texels_per_row) + define(kPointLightLimitName, max_point_lights);
  return header + limits + source.substr(version + std::string(kDesktopVersionLine).size());
}

std::string for_this_gpu(const char* source) {
  return with_tables(with_header(source, gpu_profile::kShaderHeader, render_math::kTexelsPerRow, kMaxPointLights),
                     kTablesAsConstants);
}

}  // namespace redgem::shaders
