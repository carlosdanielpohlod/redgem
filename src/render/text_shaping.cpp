#include "render/text_shaping.hpp"

#include <hb-ot.h>
#include <hb.h>

#include <type_traits>
#include <utility>

namespace redgem {
namespace {

constexpr unsigned kFirstTagShift = 24;  // a script tag is four letters, one to a byte
constexpr unsigned kSecondTagShift = 16;
constexpr unsigned kThirdTagShift = 8;
constexpr std::uint32_t script_tag(char a, char b, char c, char d) {
  return (static_cast<std::uint32_t>(static_cast<unsigned char>(a)) << kFirstTagShift) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << kSecondTagShift) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << kThirdTagShift) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(d));
}
// Scripts whose letters neither join nor combine, so space between them harms nothing.
constexpr std::uint32_t kSpacedScripts[] = {
    script_tag('L', 'a', 't', 'n'), script_tag('G', 'r', 'e', 'k'), script_tag('C', 'y', 'r', 'l'),
    script_tag('A', 'r', 'm', 'n'), script_tag('G', 'e', 'o', 'r'), script_tag('H', 'e', 'b', 'r'),
    script_tag('E', 't', 'h', 'i'), script_tag('C', 'h', 'e', 'r'), script_tag('O', 'g', 'a', 'm'),
    script_tag('R', 'u', 'n', 'r'), script_tag('H', 'a', 'n', 'i'), script_tag('H', 'i', 'r', 'a'),
    script_tag('K', 'a', 'n', 'a'), script_tag('H', 'a', 'n', 'g'), script_tag('B', 'o', 'p', 'o'),
    script_tag('Y', 'i', 'i', 'i'), script_tag('Z', 's', 'y', 'e'),
};

template <typename Ref, void (*Release)(Ref)>
struct Releaser {
  void operator()(Ref ref) const { Release(ref); }
};
template <typename Ref, void (*Release)(Ref)>
using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Releaser<Ref, Release>>;
using Blob = Owned<hb_blob_t*, hb_blob_destroy>;
using Face = Owned<hb_face_t*, hb_face_destroy>;
using Font = Owned<hb_font_t*, hb_font_destroy>;
using Buffer = Owned<hb_buffer_t*, hb_buffer_destroy>;

bool has_glyphs(hb_face_t* face) { return face != nullptr && hb_face_get_glyph_count(face) != 0; }

}  // namespace

struct ShapingFace::Impl {
  Blob blob;
  Face face;
  Font font;
  float upem = 1.0f;  // the face's units to an em: advances come back in those, and are divided by it
};

// A face and a font reading its tables directly (no FreeType: glyphs are rasterized apart).
std::unique_ptr<ShapingFace::Impl> ShapingFace::make_impl(const std::uint8_t* data, std::size_t size) {
  if (data == nullptr || size == 0) return nullptr;
  auto impl = std::make_unique<ShapingFace::Impl>();
  impl->blob.reset(hb_blob_create(reinterpret_cast<const char*>(data), static_cast<unsigned>(size),
                                  HB_MEMORY_MODE_READONLY, nullptr, nullptr));
  impl->face.reset(hb_face_create(impl->blob.get(), 0));
  if (!has_glyphs(impl->face.get())) return nullptr;
  impl->font.reset(hb_font_create(impl->face.get()));
  hb_ot_font_set_funcs(impl->font.get());
  impl->upem = static_cast<float>(hb_face_get_upem(impl->face.get()));
  const int scale = static_cast<int>(impl->upem);
  hb_font_set_scale(impl->font.get(), scale, scale);
  return impl;
}

namespace {

void set_run(Buffer& buffer, bool right_to_left, std::uint32_t script) {
  hb_buffer_set_direction(buffer.get(), right_to_left ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
  if (script_is_common(script)) {
    hb_buffer_guess_segment_properties(buffer.get());  // the direction set above is kept
  } else {
    hb_buffer_set_script(buffer.get(), static_cast<hb_script_t>(script));
  }
}

ShapedGlyph shaped_glyph(const hb_glyph_info_t& info, const hb_glyph_position_t& position, float upem) {
  ShapedGlyph glyph;
  glyph.glyph = info.codepoint;
  glyph.x_advance = static_cast<float>(position.x_advance) / upem;
  glyph.y_advance = static_cast<float>(position.y_advance) / upem;
  glyph.x_offset = static_cast<float>(position.x_offset) / upem;
  glyph.y_offset = static_cast<float>(position.y_offset) / upem;
  glyph.cluster = info.cluster;
  return glyph;
}

std::vector<ShapedGlyph> glyphs_of(Buffer& buffer, float upem) {
  unsigned count = 0;
  const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer.get(), &count);
  const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer.get(), &count);
  std::vector<ShapedGlyph> glyphs;
  glyphs.reserve(count);
  for (unsigned i = 0; i < count; ++i) glyphs.push_back(shaped_glyph(infos[i], positions[i], upem));
  return glyphs;
}

}  // namespace

std::uint32_t script_of(int codepoint) {
  return static_cast<std::uint32_t>(
      hb_unicode_script(hb_unicode_funcs_get_default(), static_cast<hb_codepoint_t>(codepoint)));
}

bool script_is_common(std::uint32_t script) {
  return script == static_cast<std::uint32_t>(HB_SCRIPT_COMMON) ||
         script == static_cast<std::uint32_t>(HB_SCRIPT_INHERITED) ||
         script == static_cast<std::uint32_t>(HB_SCRIPT_UNKNOWN);
}

bool script_takes_letter_spacing(std::uint32_t script) {
  if (script_is_common(script)) return true;
  for (const std::uint32_t spaced : kSpacedScripts) {
    if (script == spaced) return true;
  }
  return false;
}

ShapingFace::ShapingFace(const std::uint8_t* data, std::size_t size) : impl_(make_impl(data, size)) {}
ShapingFace::~ShapingFace() = default;

bool ShapingFace::usable() const { return impl_ != nullptr; }

std::uint32_t ShapingFace::glyph_for(int codepoint) const {
  if (!usable()) return 0;
  hb_codepoint_t glyph = 0;
  hb_font_get_nominal_glyph(impl_->font.get(), static_cast<hb_codepoint_t>(codepoint), &glyph);
  return glyph;
}

std::vector<ShapedGlyph> ShapingFace::shape(const std::string& text, bool right_to_left, std::uint32_t script) const {
  if (!usable() || text.empty()) return {};
  Buffer buffer(hb_buffer_create());
  const int length = static_cast<int>(text.size());
  hb_buffer_add_utf8(buffer.get(), text.data(), length, 0, length);
  // A cluster per letter, not per grapheme: a vowel sign keeps its own place in the text, even
  // when it is drawn before the letter it follows.
  hb_buffer_set_cluster_level(buffer.get(), HB_BUFFER_CLUSTER_LEVEL_CHARACTERS);
  set_run(buffer, right_to_left, script);
  hb_shape(impl_->font.get(), buffer.get(), nullptr, 0);
  return glyphs_of(buffer, impl_->upem);
}

}  // namespace redgem
