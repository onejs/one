// css inline formatting contexts (css 2 9.4.2, 10.8, 16.6)
#pragma once

#include "../core/style/peach_core_closure_fields.h"

#include "block_layout.h"
#include "inline_alignment.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontArguments.h"
#include "include/core/SkPoint.h"
#include "include/core/SkString.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace skia::textlayout {
class FontCollection;
}

namespace peach_inline {

enum WhiteSpace : uint8_t {
  kNormal = PEACH_ENUM_whiteSpace_normal,
  kPre = PEACH_ENUM_whiteSpace_pre,
  kNowrap = PEACH_ENUM_whiteSpace_nowrap,
  kPreWrap = PEACH_ENUM_whiteSpace_pre_wrap,
  kPreLine = PEACH_ENUM_whiteSpace_pre_line,
  kBreakSpaces = PEACH_ENUM_whiteSpace_break_spaces,
  kPreLineNowrap = PEACH_ENUM_whiteSpace_preserve_breaks_nowrap,
  kBreakSpacesNowrap = PEACH_ENUM_whiteSpace_break_spaces_nowrap,
};
enum Align : uint8_t { kStart, kCenter, kEnd, kAuto, kJustify, kLeft, kRight };
enum class Wrap : uint8_t { autoWrap, balance, pretty };
enum class Hyphens : uint8_t { manual, none };

// a face's families in fallback order, shared because every run copies its face
class FontFamilies {
 public:
  FontFamilies() = default;
  FontFamilies(std::vector<SkString> names)
      : names_(std::make_shared<const std::vector<SkString>>(std::move(names))) {}
  const std::vector<SkString>& operator*() const {
    static const std::vector<SkString> none;
    return names_ ? *names_ : none;
  }
  bool operator==(const FontFamilies& other) const { return names_ == other.names_ || **this == *other; }

 private:
  std::shared_ptr<const std::vector<SkString>> names_;
};

struct Face {
  double fontSize = 14;
  double weight = 400;
  bool italic = false;
  uint8_t textTransform = 0;
  uint32_t fontVariant = 0;
  // NaN for normal, the font's own line spacing
  double lineHeight = NAN;
  double letterSpacing = 0;
  double wordSpacing = 0;
  peach_block::Length textIndent{0, peach_block::kPoint};
  VerticalAlign verticalAlign = VerticalAlign::baseline;
  double verticalOffset = 0;
  uint8_t whiteSpace = kNormal;
  uint8_t align = kStart;
  uint8_t alignLast = kAuto;
  bool clips = false;
  bool ellipsizes = false;
  bool leadingAbove = false;
  double deviceScale = 1;
  Wrap wrapStyle = Wrap::autoWrap;
  Hyphens hyphens = Hyphens::manual;
  uint8_t wordBreak = PEACH_ENUM_wordBreak_normal, overflowWrap = PEACH_ENUM_overflowWrap_normal;
  uint32_t lineClamp = 0;
  std::vector<SkFontArguments::VariationPosition::Coordinate> variations;
  FontFamilies families;
  // the weight and built-in tracking of an iOS system font, 0 for any other face
  int systemWeight = 0;
  double systemTracking = 0;
};

// the part of a text, up to the byte `end`, that draws in one face: its own when `family` is empty
struct FaceRun {
  size_t end;
  std::string_view family;
  double scale = 1, tracking = 0;
};

using FaceKey = std::array<uint64_t, 14>;

class Source {
 public:
  virtual ~Source() = default;
  virtual bool text(int32_t node) = 0;
  virtual bool rightToLeft(int32_t node) = 0;
  virtual std::string_view utf8(int32_t node) = 0;
  virtual size_t textStart(int32_t) { return 0; }
  virtual uint64_t revision(int32_t node) = 0;
  virtual Face face(int32_t node) = 0;
  // empty unless part of the text draws in an outline face that follows the font's weight
  virtual std::vector<FaceRun> faceRuns(const Face&, std::string_view) { return {}; }
  virtual std::optional<FaceKey> faceKey(int32_t) { return {}; }
  // null until the host has a font
  virtual skia::textlayout::FontCollection* fonts() = 0;
  virtual uint64_t fontGeneration() { return 0; }
};

struct EllipsizedLine {
  std::string text;
  double edge;
  bool rtl;
  uint32_t sourceEnd;  // where the text the ellipsis hides starts
};

// glyphs of one font in a text node's fragments, at positions in its rect
struct Glyphs {
  SkFont font;
  std::vector<SkGlyphID> ids;
  std::vector<SkPoint> positions;
  float baseline = 0;
  std::vector<uint32_t> sourceOffsets;
  std::shared_ptr<const EllipsizedLine> ellipsizedLine;
};

struct CapturedLine {
  std::string text;
  peach_block::InlineRect frame;
  double baseline;
};

class Engine : public peach_block::InlineEngine {
 public:
  // the glyphs the last layout of a text node's context placed, empty for a
  // node it has not laid out
  virtual const std::vector<Glyphs>& glyphs(int32_t node) const = 0;
  virtual std::vector<CapturedLine> captureLines(
      int32_t node, std::span<const peach_block::InlineRect> fragments) const = 0;
  virtual uint64_t glyphGeneration(int32_t node) const = 0;
  virtual void purgeCache() = 0;
};

std::unique_ptr<Engine> make(Source& source);

}  // namespace peach_inline
