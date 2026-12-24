#include "render/bidi_text.hpp"

#include <SheenBidi/SheenBidi.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <type_traits>
#include <vector>

namespace redgem {
namespace {

constexpr unsigned char kFirstNonAscii = 0x80;           // below it no letter is right-to-left
constexpr std::size_t kOrderedChunkBytes = 64u * 1024u;  // a text is ordered a chunk at a time
constexpr unsigned char kFirstParagraphControl = 0x1c;   // the file, group and record separators
constexpr unsigned char kLastParagraphControl = 0x1e;    // end a paragraph, as a line break does
constexpr unsigned char kCrLf[] = {'\r', '\n'};          // one separator, not two
constexpr unsigned char kNelUtf8[] = {0xc2, 0x85};       // U+0085, next line
constexpr unsigned char kPsUtf8[] = {0xe2, 0x80, 0xa9};  // U+2029, paragraph separator
constexpr SBLevel kRightToLeftBit = 1;                   // odd embedding levels run right to left
constexpr SBCodepoint kNoMirror = 0;
constexpr SBCodepoint kZeroWidthJoiner = 0x200d;  // joins emoji into one picture (a family)
constexpr SBCodepoint kFirstSkinTone = 0x1f3fb;   // emoji modifiers, which tint the emoji before them
constexpr SBCodepoint kLastSkinTone = 0x1f3ff;
constexpr SBCodepoint kFirstRegional = 0x1f1e6;  // regional indicators: two of them make a flag
constexpr SBCodepoint kLastRegional = 0x1f1ff;
// Codepoints from each limit up take one more UTF-8 byte.
constexpr SBCodepoint kLengthLimits[] = {0x80, 0x800, 0x10000};
constexpr unsigned kContinuationBits = 6;
constexpr SBCodepoint kContinuationMark = 0x80;
constexpr SBCodepoint kContinuationMask = 0x3f;
constexpr SBCodepoint kLeadBytes[] = {0x00, 0xc0, 0xe0, 0xf0};  // by the count of trailing bytes

template <typename Ref, void (*Release)(Ref)>
struct Releaser {
  void operator()(Ref ref) const { Release(ref); }
};
template <typename Ref, void (*Release)(Ref)>
using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Releaser<Ref, Release>>;
using Algorithm = Owned<SBAlgorithmRef, SBAlgorithmRelease>;
using Paragraph = Owned<SBParagraphRef, SBParagraphRelease>;
using Line = Owned<SBLineRef, SBLineRelease>;

// A letter and the marks after it (or one emoji picture), as bytes [begin, end) of the text; kept
// whole when a right-to-left run is reversed.
struct Cluster {
  SBUInteger begin = 0;
  SBUInteger end = 0;
  bool joining = false;    // it ends in a zero width joiner: the next codepoint belongs to it
  bool half_flag = false;  // it is one regional indicator: a second one completes the flag
};

bool plain_ascii(const std::string& text) {
  return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < kFirstNonAscii; });
}
bool right_to_left(const SBRun& run) { return (run.level & kRightToLeftBit) != 0; }
bool is_mark(SBCodepoint codepoint) { return SBGeneralCategoryIsMark(SBCodepointGetGeneralCategory(codepoint)); }
bool in_range(SBCodepoint codepoint, SBCodepoint first, SBCodepoint last) {
  return codepoint >= first && codepoint <= last;
}
bool is_regional(SBCodepoint codepoint) { return in_range(codepoint, kFirstRegional, kLastRegional); }
bool continues_letter(SBCodepoint codepoint) {
  return is_mark(codepoint) || codepoint == kZeroWidthJoiner || in_range(codepoint, kFirstSkinTone, kLastSkinTone);
}
bool completes(const Cluster& last, SBCodepoint codepoint) {
  return last.joining || (last.half_flag && is_regional(codepoint));
}
bool attaches(const std::vector<Cluster>& clusters, SBCodepoint codepoint) {
  return !clusters.empty() && (continues_letter(codepoint) || completes(clusters.back(), codepoint));
}
void note_end(Cluster& cluster, SBCodepoint codepoint, bool started) {
  cluster.joining = codepoint == kZeroWidthJoiner;
  cluster.half_flag = started && is_regional(codepoint);
}
bool empty_paragraph(const Paragraph& paragraph) { return !paragraph || SBParagraphGetLength(paragraph.get()) == 0; }
SBCodepoint next_codepoint(const std::string& text, SBUInteger& index) {
  return SBCodepointDecodeNextFromUTF8(reinterpret_cast<const SBUInt8*>(text.data()), text.size(), &index);
}

unsigned trailing_bytes(SBCodepoint codepoint) {
  return static_cast<unsigned>(std::count_if(std::begin(kLengthLimits), std::end(kLengthLimits),
                                             [codepoint](SBCodepoint limit) { return codepoint >= limit; }));
}
void append_utf8(std::string& out, SBCodepoint codepoint) {
  const unsigned trailing = trailing_bytes(codepoint);
  out += static_cast<char>(kLeadBytes[trailing] | (codepoint >> (kContinuationBits * trailing)));
  for (unsigned i = trailing; i-- > 0;)
    out += static_cast<char>(kContinuationMark | ((codepoint >> (kContinuationBits * i)) & kContinuationMask));
}

std::vector<Cluster> clusters_of(const std::string& text, const SBRun& run) {
  std::vector<Cluster> clusters;
  SBUInteger index = run.offset;
  while (index < run.offset + run.length) {
    const SBUInteger start = index;
    const SBCodepoint codepoint = next_codepoint(text, index);
    const bool started = !attaches(clusters, codepoint);
    if (started)
      clusters.push_back({start, index, false, false});
    else
      clusters.back().end = index;
    note_end(clusters.back(), codepoint, started);
  }
  return clusters;
}

// The cluster with its letter mirrored when it has a mirror image ("(" for ")").
void append_mirrored(std::string& out, const std::string& text, const Cluster& cluster) {
  SBUInteger index = cluster.begin;
  const SBCodepoint mirror = SBCodepointGetMirror(next_codepoint(text, index));
  if (mirror == kNoMirror)
    out.append(text, cluster.begin, index - cluster.begin);
  else
    append_utf8(out, mirror);
  out.append(text, index, cluster.end - index);
}

void append_run(std::string& out, const std::string& text, const SBRun& run) {
  if (!right_to_left(run)) {
    out.append(text, run.offset, run.length);
    return;
  }
  const std::vector<Cluster> clusters = clusters_of(text, run);
  for (auto cluster = clusters.rbegin(); cluster != clusters.rend(); ++cluster) append_mirrored(out, text, *cluster);
}

// One line's letters, its paragraph separator (a line break) left where it is.
void append_line(std::string& out, const std::string& text, SBParagraphRef paragraph, SBUInteger length) {
  const SBUInteger offset = SBParagraphGetOffset(paragraph);
  const Line line(SBParagraphCreateLine(paragraph, offset, length));
  if (!line) {
    out.append(text, offset, length);
    return;
  }
  const SBRun* runs = SBLineGetRunsPtr(line.get());
  for (SBUInteger i = 0; i < SBLineGetRunCount(line.get()); ++i) append_run(out, text, runs[i]);
}

// Orders the paragraph starting at `offset`; returns how many bytes it took, 0 when it could not.
SBUInteger append_paragraph(std::string& out, const std::string& text, SBAlgorithmRef algorithm, SBUInteger offset) {
  SBUInteger length = 0;
  SBUInteger separator = 0;
  SBAlgorithmGetParagraphBoundary(algorithm, offset, text.size() - offset, &length, &separator);
  const Paragraph paragraph(SBAlgorithmCreateParagraph(algorithm, offset, length, SBLevelDefaultLTR));
  if (empty_paragraph(paragraph)) return 0;
  append_line(out, text, paragraph.get(), length - separator);
  out.append(text, offset + length - separator, separator);
  return length;
}

// A run's letters as written, mirrored where they have a mirror image: shaping puts them in
// drawing order, so the run itself is not reversed here.
std::string run_text(const std::string& text, const SBRun& run) {
  if (!right_to_left(run)) return text.substr(run.offset, run.length);
  std::string out;
  SBUInteger index = run.offset;
  while (index < run.offset + run.length) {
    const SBUInteger start = index;
    const SBCodepoint mirror = SBCodepointGetMirror(next_codepoint(text, index));
    if (mirror == kNoMirror)
      out.append(text, start, index - start);
    else
      append_utf8(out, mirror);
  }
  return out;
}

// One line's runs, in drawing order.
void append_line_runs(std::vector<VisualRun>& runs, const std::string& text, SBParagraphRef paragraph,
                      SBUInteger length) {
  if (length == 0) return;
  const SBUInteger offset = SBParagraphGetOffset(paragraph);
  const Line line(SBParagraphCreateLine(paragraph, offset, length));
  if (!line) {
    runs.push_back({text.substr(offset, length), false});
    return;
  }
  const SBRun* line_runs = SBLineGetRunsPtr(line.get());
  for (SBUInteger i = 0; i < SBLineGetRunCount(line.get()); ++i)
    runs.push_back({run_text(text, line_runs[i]), right_to_left(line_runs[i])});
}

// The runs of the paragraph starting at `offset`; returns how many bytes it took, 0 when it could not.
SBUInteger append_paragraph_runs(std::vector<VisualRun>& runs, const std::string& text, SBAlgorithmRef algorithm,
                                 SBUInteger offset) {
  SBUInteger length = 0;
  SBUInteger separator = 0;
  SBAlgorithmGetParagraphBoundary(algorithm, offset, text.size() - offset, &length, &separator);
  const Paragraph paragraph(SBAlgorithmCreateParagraph(algorithm, offset, length, SBLevelDefaultLTR));
  if (empty_paragraph(paragraph)) return 0;
  append_line_runs(runs, text, paragraph.get(), length - separator);
  if (separator != 0) runs.push_back({text.substr(offset + length - separator, separator), false});
  return length;
}

// A text that needs no ordering (plain ASCII), cut at its line breaks.
std::vector<VisualRun> plain_runs(const std::string& text) {
  std::vector<VisualRun> runs;
  std::size_t start = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '\n') continue;
    if (i > start) runs.push_back({text.substr(start, i - start), false});
    runs.push_back({"\n", false});
    start = i + 1;
  }
  if (start < text.size()) runs.push_back({text.substr(start), false});
  return runs;
}

bool byte_at(const std::string& text, std::size_t index, unsigned char byte) {
  return index < text.size() && static_cast<unsigned char>(text[index]) == byte;
}

// How many bytes the separator at `index` takes when the text has exactly those bytes there.
template <std::size_t Count>
std::size_t separator_match(const std::string& text, std::size_t index, const unsigned char (&bytes)[Count]) {
  for (std::size_t i = 0; i < Count; ++i)
    if (!byte_at(text, index + i, bytes[i])) return 0;
  return Count;
}

// How many bytes the paragraph separator at `index` takes, 0 when there is none: the
// characters the bidirectional algorithm ends a paragraph at, a line break and its kin. Their
// bytes never occur inside another character, so a text can be scanned for them byte by byte.
std::size_t separator_bytes(const std::string& text, std::size_t index) {
  const unsigned char lead = static_cast<unsigned char>(text[index]);
  if (lead == '\r') return byte_at(text, index + 1, '\n') ? separator_match(text, index, kCrLf) : 1;
  if (lead == '\n' || (lead >= kFirstParagraphControl && lead <= kLastParagraphControl)) return 1;
  if (lead == kNelUtf8[0]) return separator_match(text, index, kNelUtf8);
  if (lead == kPsUtf8[0]) return separator_match(text, index, kPsUtf8);
  return 0;
}

// Just past the first paragraph separator at or after `from`, or the end of the text.
std::size_t paragraph_end(const std::string& text, std::size_t from) {
  for (std::size_t i = from; i < text.size(); ++i) {
    const std::size_t separator = separator_bytes(text, i);
    if (separator != 0) return i + separator;
  }
  return text.size();
}

// The end of the chunk starting at `start`: about kOrderedChunkBytes on, cut just after a
// paragraph separator so no paragraph is ever split between chunks (each is ordered on its
// own, so a cut there changes nothing). A paragraph longer than a chunk is one chunk.
std::size_t chunk_end(const std::string& text, std::size_t start) {
  if (text.size() - start <= kOrderedChunkBytes) return text.size();
  const std::size_t limit = start + kOrderedChunkBytes;
  std::size_t cut = 0;
  for (std::size_t i = start; i < limit; ++i) {
    const std::size_t separator = separator_bytes(text, i);
    if (separator != 0) cut = i + separator;
  }
  return cut != 0 ? cut : paragraph_end(text, limit);
}

// One chunk's letters in drawing order; false when they could not be ordered.
bool append_ordered(std::string& out, const std::string& chunk) {
  const SBCodepointSequence sequence{SBStringEncodingUTF8, chunk.data(), chunk.size()};
  const Algorithm algorithm(SBAlgorithmCreate(&sequence));
  if (!algorithm) return false;
  for (SBUInteger offset = 0; offset < chunk.size();) {
    const SBUInteger taken = append_paragraph(out, chunk, algorithm.get(), offset);
    if (taken == 0) return false;
    offset += taken;
  }
  return true;
}

// One chunk's runs, in drawing order; false when they could not be ordered.
bool append_ordered_runs(std::vector<VisualRun>& runs, const std::string& chunk) {
  const SBCodepointSequence sequence{SBStringEncodingUTF8, chunk.data(), chunk.size()};
  const Algorithm algorithm(SBAlgorithmCreate(&sequence));
  if (!algorithm) return false;
  for (SBUInteger offset = 0; offset < chunk.size();) {
    const SBUInteger taken = append_paragraph_runs(runs, chunk, algorithm.get(), offset);
    if (taken == 0) return false;
    offset += taken;
  }
  return true;
}

}  // namespace

std::string visual_order(const std::string& text) {
  if (plain_ascii(text)) return text;
  std::string out;
  out.reserve(text.size());
  for (std::size_t start = 0; start < text.size();) {
    const std::size_t end = chunk_end(text, start);
    if (!append_ordered(out, text.substr(start, end - start))) return text;
    start = end;
  }
  return out;
}

std::vector<VisualRun> visual_runs(const std::string& text) {
  if (plain_ascii(text)) return plain_runs(text);
  std::vector<VisualRun> runs;
  for (std::size_t start = 0; start < text.size();) {
    const std::size_t end = chunk_end(text, start);
    if (!append_ordered_runs(runs, text.substr(start, end - start))) return plain_runs(text);
    start = end;
  }
  return runs;
}

}  // namespace redgem
