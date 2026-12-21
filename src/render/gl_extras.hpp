#pragma once

// The few graphics calls raylib's rlgl does not offer, the same on desktop OpenGL 3.3 and on
// OpenGL ES 3 (whose headers this part alone includes): a picture drawn with several samples per
// pixel, depth textures of the same format as its depth, a picture's colors copied, alpha to
// coverage, the winding of front faces, cube maps filtered across their faces' seams, and timer
// queries.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace redgem::render_detail {

// A framebuffer of several samples per pixel: color (half floats, as the scene's picture) and
// depth, as render buffers. Its framebuffer is 0 when the graphics card cannot make it (its size
// and samples still say what was asked). With motion, it also has a second color (where each
// pixel moved from, half floats) and its depth and that color are textures a shader reads sample
// by sample (see has_multisample_textures).
struct Multisampled {
  unsigned int framebuffer = 0;
  unsigned int color = 0;
  unsigned int depth = 0;
  int width = 0;
  int height = 0;
  int samples = 0;
  unsigned int motion = 0;
  bool motion_asked = false;
};
Multisampled load_multisampled(int width, int height, int samples, bool with_motion = false);
// Whether the card has textures of several samples a pixel a shader reads (desktop OpenGL; not
// OpenGL ES 3.0).
bool has_multisample_textures();
// Waits until the graphics card has done all it was sent (what the driver holds for it, freed).
void finish_card_work();
// How many colors of the bound framebuffer are drawn into: the first, or the first two.
void draw_colors(int count);
inline constexpr int kOneColor = 1;
inline constexpr int kWithMotion = 2;
// Sets every texel of the bound framebuffer's second color to `rgba`.
void clear_second_color(const float* rgba);
// Makes `texture` the second color of `framebuffer` (0: takes it away).
void attach_second_color(unsigned int framebuffer, unsigned int texture);
// Binds a texture of several samples a pixel to `slot` (0: unbinds it).
void bind_samples(int slot, unsigned int texture);
// Draws one triangle over the whole bound framebuffer (its vertex shader places it), with the
// depth it writes always kept.
void draw_over_whole_target();
void release(Multisampled& target);
// Averages its samples into the color and depth of `framebuffer` (of the same size, its depth a
// depth_texture). False when the graphics card would not.
bool resolve(const Multisampled& target, unsigned int framebuffer);

// What drawing off to the side (an impostor's bake) changes and puts back: the framebuffer bound,
// the viewport, whether depth is tested and written, colors written and blended, and back faces culled.
inline constexpr std::size_t kViewportNumbers = 4;  // x, y, width, height
struct DrawState {
  int framebuffer = 0;
  std::array<int, kViewportNumbers> viewport{};
  bool depth_test = false;
  bool depth_write = true;
  bool color_write = true;  // all four channels; none otherwise
  bool blend = false;
  bool cull = false;
};
DrawState current_draw_state();
// Draws into every channel and depth (from what `current_draw_state` saved, they are put back).
void write_everything();
void restore_draw_state(const DrawState& state);

// A depth texture of 24 bits, as a Multisampled's depth is: depth is only copied between the two
// when their formats are the same.
unsigned int depth_texture(int width, int height);
// Makes a depth texture read through a shadow sampler: each read compares a depth with the
// texture's, the four texels round it filtered (a shadow's edge a texel wide, at the cost of one).
void compare_on_read(unsigned int depth);

// What of a framebuffer is copied.
enum class Buffer { Color, Depth };
// Copies `which` of framebuffer `from` into `to`, both `width` x `height`, texel for texel (no
// filtering: float texels come out the same; several samples a pixel are resolved). The
// framebuffers stay bound.
void copy_buffer(unsigned int from, unsigned int to, int width, int height, Buffer which);
// A picture's size in pixels.
struct PictureSides {
  int width = 0;
  int height = 0;
};
// Copies the depth of framebuffer `from`, `from_sides`, over the whole of `to`, `to_sides`: each
// pixel takes the nearest texel's (depth is never blended). The framebuffers stay bound.
void stretch_depth(unsigned int from, unsigned int to, PictureSides from_sides, PictureSides to_sides);
// The sides of what is drawn into now, as the viewport covers it (the HUD's: the whole target, in
// its own pixels, the window's too on a high-density screen).
PictureSides drawn_sides();
// Reads a texture with smaller copies `levels` levels sharper (negative) or blurrier than the
// pixels it covers pick: a 2D texture, or an array of them. (OpenGL ES has no such bias: there the
// texture is read as it is.)
void bias_texture_levels(unsigned int texture, float levels);
// Reads a 2D texture's smaller copies no further than `deepest` (0: the picture itself), however
// small it is drawn.
void limit_texture_levels(unsigned int texture, int deepest);
void bias_array_levels(unsigned int texture, float levels);
// A square of depth `size` texels across, from one framebuffer's corner `x`, `y` to another's.
struct DepthSquare {
  unsigned int framebuffer = 0;
  int x = 0;
  int y = 0;
};
void copy_depth_square(const DepthSquare& from, const DepthSquare& to, int size);

// While on, a fragment's alpha says how many of its pixel's samples it covers.
void set_alpha_to_coverage(bool on);
// While off, nothing is drawn into the colors (each target's), only into the depth.
void set_color_writes(bool on);
// While on, a fragment is drawn only where its depth is the one already drawn there, and the depth
// stays as it is; off, as everything else draws: where it is as near or nearer, writing its depth.
void set_on_drawn_depth(bool on);
// Which way round a triangle's corners go when it faces the viewer: counter-clockwise as glTF
// says, or clockwise for a mirrored copy (its placement turned its triangles the other way).
void set_clockwise_front_faces(bool clockwise);
// Whether what is drawn from now on is drawn a little nearer than its depth says, so it wins over
// a surface it lies on (a decal on a wall).
void set_polygon_offset(bool on);
// Squeezes the depths drawn from now on into [nearest, farthest] of the depth buffer (0 to 1 is
// the whole of it, as everything is drawn but the view model).
void set_depth_range(float nearest, float farthest);
// The most pixels a side of a texture or a render buffer may have on the card: of a picture drawn
// off screen.
int largest_target_side();
// The most times the card filters a texture along a slant (anisotropic filtering): 0 where it does
// not.
float largest_anisotropy();

// The color of a framebuffer of float texels, `width` x `height`, as four floats a texel (red,
// green, blue, alpha), rows bottom first. Waits for the card to finish drawing it.
std::vector<float> read_float_pixels(unsigned int framebuffer, int width, int height);

// The same texels read back without waiting: the card copies them into a buffer of its own while
// the frames go on, and they are taken once it says it is done.
struct FloatReadback {
  unsigned int buffer = 0;  // 0: none on its way
  void* fence = nullptr;    // signaled once the copy is done
  int width = 0;
  int height = 0;
};
FloatReadback start_float_readback(unsigned int framebuffer, int width, int height);
bool readback_done(const FloatReadback& readback);
// The texels, as read_float_pixels gives them (none when the card would not give them); the
// readback is released.
std::vector<float> finish_float_readback(FloatReadback& readback);
void release(FloatReadback& readback);

// Cube maps filtered across the seams between their faces (always so on OpenGL ES 3).
void filter_cube_maps_across_seams();

// A mark in the graphics card's queue of work (a sync object): waited for, it says the card has
// done everything sent before it. Core in desktop OpenGL 3.3 and OpenGL ES 3.
using CardFence = void*;
CardFence insert_card_fence();
// Waits until the card has passed the mark, or (stuck) up to ten seconds, with a warning.
void wait_card_fence(CardFence fence);
void release_card_fence(CardFence fence);

// Lets go of the errors earlier calls left, so that the next check is of a call's own. (An
// out-of-memory error among them is still remembered: see card_ran_out_of_memory.)
void forget_errors();
// Whether the calls since forget_errors left no error. (An error found here is the caller's to
// cope with: out of memory or not, it is not remembered.)
bool no_new_error();
// Whether the card has reported running out of memory since the program started.
bool card_ran_out_of_memory();

// The card's memory as its driver tells it, in kilobytes (0: not told). NVIDIA's drivers tell
// both (NVX_gpu_memory_info), AMD's the free part (ATI_meminfo), the others nothing.
struct CardMemoryKilobytes {
  long long total = 0;
  long long free = 0;
};
CardMemoryKilobytes card_memory_kilobytes();

// What the driver calls the card (GL_RENDERER) and the version of the context it made: OpenGL,
// or OpenGL ES (mobile). Empty and 0 where it tells nothing.
struct DeviceDescription {
  std::string renderer;
  int major = 0;
  int minor = 0;
  bool mobile = false;
  std::vector<std::string> extensions;  // GL_EXTENSIONS, by name
};
DeviceDescription device_description();

// Queries of how long the graphics card took over what was sent between a begin and an end
// (GL_TIME_ELAPSED, core in desktop OpenGL 3.3). OpenGL ES 3 has them only as an extension, which
// is not looked for: there, and wherever the driver lacks them, has_timer_queries is false and the
// rest do nothing. One query runs at a time.
bool has_timer_queries();
unsigned int make_timer_query();
void release_timer_query(unsigned int query);
void begin_timer(unsigned int query);
void end_timer();
// Whether the card has the answer yet: asked without waiting for it.
bool timer_ready(unsigned int query);
// The answer, in nanoseconds: only once timer_ready says so (else it would wait for the card).
std::uint64_t timer_nanoseconds(unsigned int query);

// What a linked program holds in the uniform array `name`: `count` entries of `components` floats
// each, in order (zeros for an entry it does not have).
std::vector<float> uniform_floats(unsigned int program, const std::string& name, int count, int components);

}  // namespace redgem::render_detail
