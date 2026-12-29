#include "../layout/inline_paragraph.h"
#include "../jobs.h"

#include "include/core/SkTypeface.h"
#include "include/ports/SkCFObject.h"
#include "include/ports/SkTypeface_mac.h"
#include "include/private/SkTArray.h"
#include "src/core/SkBitmaskEnum.h"
#include "src/core/SkLRUCache.h"

#include <CoreText/CoreText.h>

#include <hb.h>
#include <hb-ot.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <array>
#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <mutex>
#include <span>
#include <tuple>
#include <thread>
#include <unordered_map>
#include <variant>

namespace peach_inline {
namespace {

using namespace skia::textlayout;

struct Attachment {
  size_t index;
  PlaceholderStyle style;
};

using OpenTypeFont = std::shared_ptr<hb_font_t>;

struct ResolvedFont {
  sk_cfp<CTFontRef> text;
  OpenTypeFont openType;
};

OpenTypeFont openTypeFont(CTFontRef font) {
  if (!font || (CTFontGetSymbolicTraits(font) & (kCTFontTraitUIOptimized | kCTFontTraitColorGlyphs)))
    return {};
  const auto matrix = CTFontGetMatrix(font);
  if (!CGAffineTransformIsIdentity(matrix)) return {};
  const sk_cfp<CFTypeRef> features(CTFontCopyAttribute(font, kCTFontFeatureSettingsAttribute));
  if (features && (CFGetTypeID(features.get()) != CFArrayGetTypeID() ||
      CFArrayGetCount(static_cast<CFArrayRef>(features.get())))) return {};
  const auto table = [](CTFontRef font, hb_tag_t tag) {
    return sk_cfp<CFDataRef>(CTFontCopyTable(font, tag, kCTFontTableOptionNoOptions));
  };
  if (!table(font, HB_TAG('g','l','y','f'))) return {};
  for (const auto tag : {HB_TAG('m','o','r','x'), HB_TAG('m','o','r','t'),
                          HB_TAG('k','e','r','x'), HB_TAG('t','r','a','k')}) {
    if (table(font, tag)) return {};
  }
  // harfbuzz shapes a variable font at its default instance, so any other instance stays with core text
  if (table(font, HB_TAG('f','v','a','r'))) {
    const sk_cfp<CFArrayRef> axes(CTFontCopyVariationAxes(font));
    const sk_cfp<CFDictionaryRef> variation(CTFontCopyVariation(font));
    if (!axes) return {};
    if (variation) {
      for (CFIndex i = 0; i < CFArrayGetCount(axes.get()); ++i) {
        const auto axis = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(axes.get(), i));
        const auto identifier = CFDictionaryGetValue(axis, kCTFontVariationAxisIdentifierKey);
        const auto fallback = static_cast<CFNumberRef>(CFDictionaryGetValue(axis, kCTFontVariationAxisDefaultValueKey));
        const auto value = static_cast<CFNumberRef>(CFDictionaryGetValue(variation.get(), identifier));
        double expected = 0, actual = 0;
        if (!fallback || !CFNumberGetValue(fallback, kCFNumberDoubleType, &expected)) return {};
        if (value && (!CFNumberGetValue(value, kCFNumberDoubleType, &actual) || actual != expected)) return {};
      }
    }
  }

  const auto getTable = [](hb_face_t*, hb_tag_t tag, void* data) {
    const auto font = static_cast<CTFontRef>(data);
    const auto bytes = CTFontCopyTable(font, tag, kCTFontTableOptionNoOptions);
    if (!bytes) return hb_blob_get_empty();
    return hb_blob_create(reinterpret_cast<const char*>(CFDataGetBytePtr(bytes)),
        static_cast<unsigned>(CFDataGetLength(bytes)), HB_MEMORY_MODE_READONLY,
        const_cast<void*>(static_cast<const void*>(bytes)), [](void* data) { CFRelease(data); });
  };
  auto face = std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)>(
      hb_face_create_for_tables(getTable, const_cast<void*>(CFRetain(font)), [](void* data) { CFRelease(data); }),
      hb_face_destroy);
  if (!hb_face_get_glyph_count(face.get()) || !hb_face_get_upem(face.get())) return {};
  OpenTypeFont shaped(hb_font_create(face.get()), hb_font_destroy);
  hb_ot_font_set_funcs(shaped.get());
  const auto units = hb_face_get_upem(face.get());
  const bool binary = std::has_single_bit(units);
  if (!binary && !(CTFontGetSymbolicTraits(font) & kCTFontMonoSpaceTrait)) return {};
  hb_font_set_scale(shaped.get(), units, units);
  std::array<UniChar, 95> chars;
  std::array<CGGlyph, 95> glyphs;
  std::array<CGSize, 95> widths;
  for (size_t i=0;i<chars.size();++i) chars[i]=static_cast<UniChar>(i+' ');
  if (!CTFontGetGlyphsForCharacters(font, chars.data(), glyphs.data(), chars.size())) return {};
  CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, glyphs.data(), widths.data(), widths.size());
  const double scale = CTFontGetSize(font) / units;
  for (size_t i=0;i<chars.size();++i) {
    hb_codepoint_t glyph;
    if (!hb_font_get_nominal_glyph(shaped.get(), chars[i], &glyph) || glyph != glyphs[i]) return {};
    const double advance = hb_font_get_glyph_h_advance(shaped.get(), glyph) * scale;
    if (static_cast<SkScalar>(advance) != static_cast<SkScalar>(widths[i].width) ||
        (!binary && (advance != widths[i].width || advance != widths[0].width ||
            advance != static_cast<SkScalar>(advance) || advance * units !=
                hb_font_get_glyph_h_advance(shaped.get(), glyph) * CTFontGetSize(font)))) return {};
  }
  hb_face_make_immutable(face.get());
  hb_font_make_immutable(shaped.get());
  return shaped;
}

struct StyledText {
  std::string text;
  sk_cfp<CTFontRef> font;
  double letter;
  double word;
  bool noWrap;
  uint8_t wordBreak = 0;
  uint8_t overflowWrap = 0;
  OpenTypeFont openType;
  bool operator==(const StyledText& other) const {
    return text == other.text && font.get() == other.font.get() && letter == other.letter &&
        word == other.word && noWrap == other.noWrap && wordBreak == other.wordBreak &&
        overflowWrap == other.overflowWrap;
  }
};
using InlineToken = std::variant<StyledText, PlaceholderStyle>;

auto placeholderKey(const PlaceholderStyle& style) {
  return std::tie(style.fWidth, style.fHeight, style.fBaselineOffset, style.fAlignment,
                  style.fBaseline, style.fGlued);
}

struct ShapeKey {
  CTFontRef marker;
  CTParagraphStyleRef direction;
  bool justify;
  std::vector<InlineToken> tokens;
};

sk_cfp<CFNumberRef> number(double value) {
  return sk_cfp<CFNumberRef>(CFNumberCreate(nullptr, kCFNumberDoubleType, &value));
}

sk_cfp<CFStringRef> string(std::string_view utf8) {
  return sk_cfp<CFStringRef>(CFStringCreateWithBytes(nullptr,
      reinterpret_cast<const UInt8*>(utf8.data()), utf8.size(), kCFStringEncodingUTF8, false));
}

bool sameFont(const TextStyle& left, const TextStyle& right) {
  return left.getFontSize() == right.getFontSize() && left.getFontStyle() == right.getFontStyle() &&
      left.getFontFamilies() == right.getFontFamilies() &&
      left.getFontArguments() == right.getFontArguments() && left.getFontFeatures() == right.getFontFeatures();
}

// a screen cycles through more resolved fonts (sizes, weights, mono, features) than a
// small ring holds, and a round-robin ring that small then misses on every paragraph
constexpr size_t kRecentFonts = 64;
struct RecentFonts {
  struct Entry {
    CGFloat size = 0;
    SkFontStyle style;
    std::vector<SkString> families;
    std::optional<FontArguments> args;
    std::vector<FontFeature> features;
    sk_cfp<CTFontRef> font;
  };
  struct CachedTypeface {
    sk_cfp<CTFontRef> font;
    sk_sp<SkTypeface> typeface;
  };
  struct CachedEllipsis {
    sk_cfp<CTFontRef> font;
    sk_cfp<CFMutableAttributedStringRef> attributed;
    sk_cfp<CTLineRef> line;
    double width = 0;
  };
  std::array<Entry, kRecentFonts> resolved;
  std::array<CachedTypeface, kRecentFonts> typefaces;
  std::array<CachedEllipsis, kRecentFonts> ellipses;
  size_t nextFont = 0, nextTypeface = 0, nextEllipsis = 0;
  sk_sp<FontCollection> collection;
};

// dispatch workers can be idle during a purge. only active calls hold a second reference.
struct FontSlot;
struct FontCacheTable {
  std::mutex mutex;
  std::unordered_map<FontSlot*, std::shared_ptr<RecentFonts>> slots;
};

FontCacheTable& fontCacheTable() {
  // dispatch threads can exit after static destruction.
  static auto* const table = new FontCacheTable;
  return *table;
}

struct FontSlot {
  std::weak_ptr<RecentFonts> recent;
  ~FontSlot() {
    const auto held = recent.lock();
    if (!held) return;
    auto& table = fontCacheTable();
    std::lock_guard lock(table.mutex);
    table.slots.erase(this);
  }
};

std::shared_ptr<RecentFonts> recentFonts() {
  thread_local FontSlot slot;
  if (auto fonts = slot.recent.lock()) return fonts;
  // a parked worker's weak reference must not pin the arrays after a purge.
  auto fonts = std::shared_ptr<RecentFonts>(new RecentFonts());
  slot.recent = fonts;
  auto& table = fontCacheTable();
  std::lock_guard lock(table.mutex);
  table.slots[&slot] = fonts;
  return fonts;
}

sk_cfp<CTFontRef> fontFor(const TextStyle& style, FontCollection& fonts) {
  const CGFloat size = std::max(0.01, static_cast<double>(style.getFontSize()));
  auto fontFeatures = style.getFontFeatures();
  const auto cache = recentFonts();
  auto& recent = cache->resolved;
  auto& next = cache->nextFont;
  auto& collection = cache->collection;
  if (collection.get() != &fonts) {
    recent = {};
    collection = sk_ref_sp(&fonts);
  }
  for (const auto& entry : recent) {
    if (entry.font && entry.size == size && entry.style == style.getFontStyle() &&
        entry.families == style.getFontFamilies() && entry.args == style.getFontArguments() &&
        entry.features == fontFeatures)
      return entry.font;
  }
  const auto faces = fonts.findTypefaces(style.getFontFamilies(), style.getFontStyle(), style.getFontArguments());
  auto attrs = sk_cfp<CFMutableDictionaryRef>(CFDictionaryCreateMutable(nullptr, 0,
      &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
  auto cascade = sk_cfp<CFMutableArrayRef>(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));
  CTFontRef primary = nullptr;
  for (const auto& typeface : faces) {
    CTFontRef face = SkTypeface_GetCTFontRef(typeface.get());
    if (!face) continue;
    if (!primary) primary = face;
    else {
      auto descriptor = sk_cfp<CTFontDescriptorRef>(CTFontCopyFontDescriptor(face));
      CFArrayAppendValue(cascade.get(), descriptor.get());
    }
  }
  if (CFArrayGetCount(cascade.get()))
    CFDictionarySetValue(attrs.get(), kCTFontCascadeListAttribute, cascade.get());
  auto features = sk_cfp<CFMutableArrayRef>(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));
  for (const auto& feature : fontFeatures) {
    const auto tag = string(feature.fName.c_str());
    const auto value = number(feature.fValue);
    const void* keys[] = {kCTFontOpenTypeFeatureTag, kCTFontOpenTypeFeatureValue};
    const void* values[] = {tag.get(), value.get()};
    auto setting = sk_cfp<CFDictionaryRef>(CFDictionaryCreate(nullptr, keys, values, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    CFArrayAppendValue(features.get(), setting.get());
  }
  if (CFArrayGetCount(features.get()))
    CFDictionarySetValue(attrs.get(), kCTFontFeatureSettingsAttribute, features.get());
  auto descriptor = sk_cfp<CTFontDescriptorRef>(CTFontDescriptorCreateWithAttributes(attrs.get()));
  auto font = sk_cfp<CTFontRef>(primary
      ? CTFontCreateCopyWithAttributes(primary, size, nullptr, descriptor.get())
      : CTFontCreateWithFontDescriptor(descriptor.get(), size, nullptr));
  recent[next] = {size, style.getFontStyle(), style.getFontFamilies(), style.getFontArguments(),
      std::move(fontFeatures), font};
  next = (next + 1) % recent.size();
  return font;
}

sk_cfp<CTParagraphStyleRef> direction(bool rtl) {
  const auto make = [](CTWritingDirection base) {
    const CTParagraphStyleSetting setting{kCTParagraphStyleSpecifierBaseWritingDirection, sizeof(base), &base};
    return sk_cfp<CTParagraphStyleRef>(CTParagraphStyleCreate(&setting, 1));
  };
  static const auto left = make(kCTWritingDirectionLeftToRight);
  static const auto right = make(kCTWritingDirectionRightToLeft);
  return rtl ? right : left;
}

CFStringRef markerAttribute() { return CFSTR("PeachInlineEllipsis"); }

double lineWidth(CTLineRef line) {
  return CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr);
}

struct Cluster {
  size_t start, end;
  double left, right;
};

struct RunInk {
  sk_cfp<CTFontRef> font;
  std::vector<SkGlyphID> glyphs;
  std::vector<SkPoint> positions;
  std::vector<uint32_t> offsets;
};

struct Run {
  TextDirection direction;
  bool ordered = false;
  std::vector<Cluster> clusters;
};

std::span<const CFIndex> stringIndices(CTRunRef run, std::vector<CFIndex>& buffer) {
  const auto count = size_t(CTRunGetGlyphCount(run));
  if (count == 0) return {};
  if (const auto* indices = CTRunGetStringIndicesPtr(run)) return {indices, count};
  buffer.resize(count);
  CTRunGetStringIndices(run, CFRangeMake(0, 0), buffer.data());
  return buffer;
}

Run readRun(CTRunRef ref, size_t indexBase) {
  const bool rtl = CTRunGetStatus(ref) & kCTRunStatusRightToLeft;
  Run run{rtl ? TextDirection::kRtl : TextDirection::kLtr};
  std::vector<CFIndex> copiedIndices;
  const auto indices = stringIndices(ref, copiedIndices);
  if (indices.empty()) return run;
  const auto attrs = CTRunGetAttributes(ref);
  const bool attachment = CFDictionaryContainsKey(attrs, kCTRunDelegateAttributeName);
  const CFRange range = CTRunGetStringRange(ref);
  const CFIndex rangeEnd = range.location + range.length;
  auto* positions = CTRunGetPositionsPtr(ref);
  std::vector<CGPoint> copiedPositions;
  if (!positions) {
    copiedPositions.resize(indices.size());
    CTRunGetPositions(ref, CFRangeMake(0, 0), copiedPositions.data());
    positions = copiedPositions.data();
  }
  auto* advances = CTRunGetAdvancesPtr(ref);
  std::vector<CGSize> copiedAdvances;
  if (!advances) {
    copiedAdvances.resize(indices.size());
    CTRunGetAdvances(ref, CFRangeMake(0, 0), copiedAdvances.data());
    advances = copiedAdvances.data();
  }
  const bool ascending = rangeEnd >= indices.back() && std::ranges::is_sorted(indices);
  run.ordered = ascending;
  std::vector<CFIndex> boundaries;
  if (!ascending) {
    boundaries.assign(indices.begin(), indices.end());
    boundaries.push_back(rangeEnd);
    std::ranges::sort(boundaries);
  }
  run.clusters.reserve(indices.size());
  for (size_t i = 0; i < indices.size();) {
    const CFIndex start = indices[i];
    const double left = positions[i].x;
    double right = left;
    do {
      right = std::max(right, positions[i].x + advances[i].width);
      ++i;
    } while (i < indices.size() && indices[i] == start);
    CFIndex end = i < indices.size() ? indices[i] : rangeEnd;
    if (!ascending) {
      const auto next = std::upper_bound(boundaries.begin(), boundaries.end(), start);
      if (next == boundaries.end()) break;
      end = *next;
    }
    if (end == start) break;
    // negative inline margins have a signed advance
    const double edge = attachment ? left + advances[i - 1].width : right;
    run.clusters.push_back({indexBase + start, indexBase + end, left, edge});
  }
  return run;
}

SkFont paintFont(RecentFonts& cache, CTFontRef font) {
  auto& recent = cache.typefaces;
  auto& next = cache.nextTypeface;
  const auto cached = std::ranges::find_if(recent, [font](const auto& entry) {
    return entry.font.get() == font;
  });
  auto typeface = cached != recent.end() ? cached->typeface : SkMakeTypefaceFromCTFont(font);
  if (cached == recent.end()) {
    recent[next] = {sk_ret_cfp(font), typeface};
    next = (next + 1) % recent.size();
  }
  SkFont result(std::move(typeface), CTFontGetSize(font));
  result.setSubpixel(true);
  result.setHinting(SkFontHinting::kNone);
  return result;
}

RunInk readRunInk(CTRunRef ref, std::span<const CFIndex> indices, size_t indexBase,
                  const std::vector<uint32_t>& bytes) {
  RunInk ink;
  const auto attrs = CTRunGetAttributes(ref);
  ink.font = sk_ret_cfp(static_cast<CTFontRef>(CFDictionaryGetValue(attrs, kCTFontAttributeName)));
  if (indices.empty() || !ink.font || CFDictionaryContainsKey(attrs, kCTRunDelegateAttributeName)) return ink;
  ink.glyphs.resize(indices.size());
  CTRunGetGlyphs(ref, CFRangeMake(0, 0), ink.glyphs.data());
  const auto* positions = CTRunGetPositionsPtr(ref);
  std::vector<CGPoint> copiedPositions;
  if (!positions) {
    copiedPositions.resize(indices.size());
    CTRunGetPositions(ref, CFRangeMake(0, 0), copiedPositions.data());
    positions = copiedPositions.data();
  }
  ink.positions.reserve(indices.size());
  ink.offsets.reserve(indices.size() + 1);
  for (size_t i = 0; i < indices.size(); ++i) {
    ink.positions.push_back(SkPoint::Make(positions[i].x, -positions[i].y));
    ink.offsets.push_back(bytes.empty() ? 0 : bytes[indexBase + indices[i]]);
  }
  const CFRange range = CTRunGetStringRange(ref);
  ink.offsets.push_back(bytes.empty() ? 0 : bytes[indexBase + range.location + range.length]);
  return ink;
}

struct Line {
  LineMetrics metrics;
  sk_cfp<CTLineRef> ref;
  size_t indexBase = 0;
  std::shared_ptr<const std::vector<Run>> runs;
  std::shared_ptr<const std::vector<RunInk>> ink;
  bool advanceSlice = false;
};

struct WidthLayout {
  SkScalar width, longest;
  std::shared_ptr<std::vector<Line>> lines;
};

struct RecentWidths {
  std::array<std::optional<WidthLayout>, 2> values;
  size_t next = 0;
};

struct AsciiShape {
  struct Run {
    size_t start, end;
    sk_cfp<CTFontRef> font;
  };
  skia_private::STArray<1, Run> runs;
  std::vector<SkGlyphID> glyphs;
  std::vector<double> origins, edges;
  std::vector<size_t> trimmedBreaks;
};

struct PreparedText {
  sk_cfp<CFAttributedStringRef> attributed;

  std::u16string text;
  std::vector<uint32_t> bytes;
  std::vector<Attachment> attachments;
  skia_private::TArray<SkUnicode::CodeUnitFlags, true> flags;
  std::vector<size_t> breaks, hardBreaks;
  bool hasEmergencyBreak = false;
  bool hasMinContentBreak = false;
  bool hasIntraWordBreak = false;
  std::optional<AsciiShape> ascii;
};

class CoreTextInlineParagraph final : public InlineParagraph {
 public:
  CoreTextInlineParagraph(std::vector<InlineToken> tokens, sk_cfp<CTFontRef> markerFont,
      sk_cfp<CTParagraphStyleRef> direction, sk_sp<SkUnicode> unicode, bool justify)
      : markerFont_(std::move(markerFont)), direction_(std::move(direction)), justify_(justify),
        tokens_(std::move(tokens)), unicode_(std::move(unicode)) {}

  void prepareLayout() {
    std::unique_ptr<SkBreakIterator> iterator;
    prepareLayout(tokens_, iterator);
  }

  void prepareLayout(std::span<const InlineToken> tokens, std::unique_ptr<SkBreakIterator>& iterator) {
    if (prepared_) return;
    auto prepared = std::make_shared<PreparedText>();
    const auto asciiText = [](const StyledText& run) {
      return run.letter == 0 && run.word == 0 && !run.text.empty() &&
          std::ranges::all_of(run.text, [](unsigned char c) { return c >= ' ' && c <= '~'; });
    };
    const bool shapeAsciiRuns = !tokens.empty() && !justify_ &&
        direction_.get() == direction(false).get() &&
        std::ranges::all_of(tokens, [&](const auto& token) {
          const auto* run = std::get_if<StyledText>(&token);
          if (run) return asciiText(*run);
          const auto& gap = std::get<PlaceholderStyle>(token);
          return gap.fGlued && gap.fHeight == 0 && gap.fBaselineOffset == 0 &&
              std::isfinite(gap.fWidth) && gap.fWidth >= 0;
        });
    const sk_cfp<CFMutableAttributedStringRef> attributed(CFAttributedStringCreateMutable(nullptr, 0));
    std::vector<bool> noWrap{false};
    struct WrapRange {
      size_t start, end;
      uint8_t wordBreak, overflowWrap;
    };
    std::vector<WrapRange> wrapRanges;
    size_t bytes = 0;
    for (const auto& token : tokens)
      std::visit([&](const auto& item) {
        const size_t start = prepared->text.size();
        append(*prepared, attributed.get(), item, bytes, noWrap);
        if constexpr (std::is_same_v<std::decay_t<decltype(item)>, StyledText>) {
          if (!item.noWrap && (item.wordBreak || item.overflowWrap) && prepared->text.size() > start)
            wrapRanges.push_back({start, prepared->text.size(), item.wordBreak, item.overflowWrap});
        }
      }, token);
    prepared->bytes.push_back(bytes);
    CFAttributedStringSetAttribute(attributed.get(), CFRangeMake(0, prepared->text.size()),
                                  kCTParagraphStyleAttributeName, direction_.get());
    prepared->attributed.reset(CFAttributedStringCreateCopy(nullptr, attributed.get()));
    const auto prepareAscii = [&](bool allowed) {
      if (!allowed) return;
      prepared->ascii = shapeOpenTypeAscii(*prepared, tokens);
      if (!prepared->ascii && prepared->attachments.empty() && prepared->breaks.size() > 1) {
        typesetter_.reset(CTTypesetterCreateWithAttributedString(prepared->attributed.get()));
        prepared->ascii = shapeAscii(*prepared, typesetter_.get());
      }
    };
    const auto& text = prepared->text;
    auto& flags = prepared->flags;
    auto& breaks = prepared->breaks;
    auto& hardBreaks = prepared->hardBreaks;
    flags.push_back_n(text.size() + 1, SkUnicode::kNoCodeUnitFlag);
    const bool slice = shapeAsciiRuns && text.front() != u' ' && text.back() != u' ';
    const bool simpleAscii = slice && tokens.size() == 1 && std::ranges::all_of(text, [](char16_t c) {
      return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') ||
          (c >= u'0' && c <= u'9') || c == u' ';
    });
    if (simpleAscii) {
      const auto& run = std::get<StyledText>(tokens.front());
      const uint8_t wordBreak = run.noWrap ? 0 : run.wordBreak;
      const uint8_t overflowWrap = run.noWrap ? 0 : run.overflowWrap;
      if (wordBreak == 1 || overflowWrap) {
        for (size_t i = 0; i <= text.size(); ++i) flags[i] |= SkUnicode::kGraphemeStart;
        if (wordBreak == 1) prepared->hasIntraWordBreak = true;
        if (overflowWrap) {
          prepared->hasEmergencyBreak = true;
          for (size_t i = 0; i < text.size(); ++i) flags[i] |= SkUnicode::kCssEmergencyBreak;
        }
        if (overflowWrap == 2 && text.size() > 1) {
          prepared->hasMinContentBreak = true;
          for (size_t i = 1; i < text.size(); ++i)
            if (text[i] != u' ') flags[i] |= SkUnicode::kCssMinContentBreak;
        }
      }
      for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == u' ') {
          flags[i] |= SkUnicode::kPartOfWhiteSpaceBreak;
          if (i + 1 < text.size() && text[i + 1] != u' ' && !noWrap[i + 1]) {
            flags[i + 1] |= SkUnicode::kSoftLineBreakBefore;
            breaks.push_back(i + 1);
          }
        } else if (wordBreak == 1 && i > 0 && text[i - 1] != u' ' && !noWrap[i]) {
          flags[i] |= SkUnicode::kSoftLineBreakBefore;
          breaks.push_back(i);
        }
      }
      breaks.push_back(text.size());
      prepareAscii(wordBreak != 1);
      std::vector<InlineToken>().swap(tokens_);
      prepared_ = std::move(prepared);
      unicode_.reset();
      return;
    }
    auto& unicode = *unicode_;
    unicode.forEachCodepoint(text.data(), text.size(), [&](SkUnichar codepoint, int32_t start, int32_t end) {
      if (unicode.isWhitespace(codepoint))
        for (int32_t i = start; i < end; ++i) flags[i] = SkUnicode::kPartOfWhiteSpaceBreak;
    });
    if (!iterator) iterator = unicode.makeBreakIterator(SkUnicode::BreakType::kLines);
    if (iterator && iterator->setText(text.data(), text.size())) {
      for (auto pos = iterator->first(); !iterator->isDone(); pos = iterator->next()) {
        if (pos > 0 && iterator->status() == static_cast<int>(SkUnicode::LineBreakType::kHardLineBreak))
          flags[pos - 1] = SkUnicode::kHardLineBreakBefore;
        else flags[pos] |= SkUnicode::kSoftLineBreakBefore;
      }
      // icu borrows the text buffer.
      iterator->setText(u"", 0);
    }
    if (!wrapRanges.empty()) {
      if (shapeAsciiRuns && prepared->attachments.empty()) {
        for (size_t i = 0; i <= text.size(); ++i) flags[i] |= SkUnicode::kGraphemeStart;
      } else if (auto grapheme = unicode.makeBreakIterator(SkUnicode::BreakType::kGraphemes);
                 grapheme && grapheme->setText(text.data(), text.size())) {
        for (auto pos = grapheme->first(); !grapheme->isDone(); pos = grapheme->next()) {
          if (pos >= 0 && static_cast<size_t>(pos) <= text.size())
            flags[pos] |= SkUnicode::kGraphemeStart;
        }
        grapheme->setText(u"", 0);
      }
      const auto nextCodepoint = [&](size_t& pos) -> SkUnichar {
        const char16_t lead = text[pos++];
        if (lead >= 0xD800 && lead <= 0xDBFF && pos < text.size()) {
          const char16_t trail = text[pos];
          if (trail >= 0xDC00 && trail <= 0xDFFF) {
            ++pos;
            return 0x10000 + ((static_cast<SkUnichar>(lead - 0xD800) << 10) |
                              static_cast<SkUnichar>(trail - 0xDC00));
          }
        }
        return lead;
      };
      const auto eastAsian = [&](SkUnichar c) {
        return unicode.isIdeographic(c) || (c >= 0x3041 && c <= 0x30fa) ||
            (c >= 0x1100 && c <= 0x11ff) || (c >= 0xac00 && c <= 0xd7a3) ||
            (c >= 0xff66 && c <= 0xff9f);
      };
      for (const auto& range : wrapRanges) {
        size_t current = range.start;
        while (current < range.end) {
          if (range.overflowWrap) {
            flags[current] |= SkUnicode::kCssEmergencyBreak;
            prepared->hasEmergencyBreak = true;
          }
          const SkUnichar previous = nextCodepoint(current);
          if (current >= text.size()) break;
          if (!SkUnicode::hasGraphemeStartFlag(flags[current])) continue;
          const bool skipBreak = SkUnicode::hasPartOfWhiteSpaceBreakFlag(flags[current]) ||
              SkUnicode::hasHardLineBreakFlag(flags[current]);
          if (range.wordBreak == 1 && !skipBreak) {
            flags[current] |= SkUnicode::kSoftLineBreakBefore;
            prepared->hasIntraWordBreak = true;
          }
          if (range.wordBreak == 2) {
            size_t peek = current;
            if (eastAsian(previous) && eastAsian(nextCodepoint(peek)))
              flags[current] = static_cast<SkUnicode::CodeUnitFlags>(
                  flags[current] & ~SkUnicode::kSoftLineBreakBefore);
          }
          if (range.overflowWrap == 2 && !skipBreak) {
            flags[current] |= SkUnicode::kCssMinContentBreak;
            prepared->hasMinContentBreak = true;
          }
        }
      }
    }
    for (size_t i = 1; i <= text.size(); ++i) {
      if (SkUnicode::hasHardLineBreakFlag(flags[i - 1])) hardBreaks.push_back(i);
      else if (SkUnicode::hasSoftLineBreakFlag(flags[i]) && !noWrap[i]) breaks.push_back(i);
    }
    for (const auto& attachment : prepared->attachments) {
      if (attachment.style.fGlued) continue;
      breaks.push_back(attachment.index);
      breaks.push_back(attachment.index + 1);
    }
    breaks.insert(breaks.end(), hardBreaks.begin(), hardBreaks.end());
    breaks.push_back(text.size());
    std::ranges::sort(breaks);
    breaks.erase(std::unique(breaks.begin(), breaks.end()), breaks.end());
    prepareAscii(slice && hardBreaks.empty() &&
        std::ranges::all_of(breaks, [&](size_t end) { return end == text.size() || text[end - 1] == u' '; }));
    std::vector<InlineToken>().swap(tokens_);
    prepared_ = std::move(prepared);
    unicode_.reset();
  }

  std::unique_ptr<InlineParagraph> copyForLayout() override {
    prepareLayout();
    return std::unique_ptr<InlineParagraph>(new CoreTextInlineParagraph(*this));
  }

  void detachLayoutForWorker(bool keepLayoutCache = false) override {
    const auto detach = [&](const std::shared_ptr<std::vector<Line>>& lines) {
      if (!lines) return;
      for (auto& line : *lines) {
        runs(line);
        lineInk(line);
        line.ref.reset();
      }
    };
    detach(lines_);
    if (preparedWidth_) detach(preparedWidth_->lines);
    if (!keepLayoutCache) {
      widths_.reset();
      typesetter_.reset();
    }
  }

  size_t preparationHash() const {
    size_t hash = std::hash<CTFontRef>{}(markerFont_.get());
    const auto mix = [&](size_t lane) { hash ^= lane + size_t{0x9e3779b9} + (hash << 6) + (hash >> 2); };
    mix(std::hash<CTParagraphStyleRef>{}(direction_.get()));
    mix(justify_);
    for (const auto& token : tokens_) {
      mix(token.index());
      if (const auto* run = std::get_if<StyledText>(&token)) {
        mix(std::hash<std::string>{}(run->text));
        mix(std::hash<CTFontRef>{}(run->font.get()));
        mix(std::hash<double>{}(run->letter));
        mix(std::hash<double>{}(run->word));
        mix(run->noWrap);
        mix(run->wordBreak);
        mix(run->overflowWrap);
      } else {
        std::apply([&](auto... part) { (mix(std::hash<decltype(part)>{}(part)), ...); },
                   placeholderKey(std::get<PlaceholderStyle>(token)));
      }
    }
    return hash;
  }

  bool samePreparation(const ShapeKey& key) const {
    return samePreparation(key.marker, key.direction, key.justify, key.tokens);
  }

  ShapeKey takePreparationKey() {
    return {markerFont_.get(), direction_.get(), justify_, std::move(tokens_)};
  }

  bool samePreparation(CTFontRef marker, CTParagraphStyleRef direction, bool justify,
                       const std::vector<InlineToken>& tokens) const {
    if (markerFont_.get() != marker || direction_.get() != direction ||
        justify_ != justify || tokens_.size() != tokens.size()) return false;
    return std::ranges::equal(tokens_, tokens, [](const InlineToken& a, const InlineToken& b) {
      if (a.index() != b.index()) return false;
      if (const auto* run = std::get_if<StyledText>(&a)) return *run == std::get<StyledText>(b);
      return placeholderKey(std::get<PlaceholderStyle>(a)) == placeholderKey(std::get<PlaceholderStyle>(b));
    });
  }

  void takePreparation(const CoreTextInlineParagraph& other) {
    prepared_ = other.prepared_;
    typesetter_ = other.typesetter_;
    lines_ = other.lines_;
    longest_ = other.longest_;
    minimum_ = other.minimum_;
    maximum_ = other.maximum_;
    unwrapped_ = other.unwrapped_;
    preparedWidth_ = other.preparedWidth_;
    widths_ = other.widths_;
    emergencySegmentEnd_ = 0;
    std::vector<InlineToken>().swap(tokens_);
    unicode_.reset();
  }

  void prepareWidth(SkScalar width) {
    layout(width, nullptr);
    prepareLineInk();
    preparedWidth_ = WidthLayout{width, longest_, lines_};
  }

  void prepareLineInk() {
    for (auto& line : *lines_) lineInk(line);
  }

  void shareWidths() { widths_ = std::make_shared<RecentWidths>(); }

  void layout(SkScalar width, InlineConstraints* constraints) override {
    prepareLayout();
    if (!constraints) {
      if (preparedWidth_ && preparedWidth_->width == width) {
        useWidth(*preparedWidth_);
        return;
      }
      if (widths_) {
        for (const auto& entry : widths_->values) {
          if (!entry || entry->width != width) continue;
          useWidth(*entry);
          return;
        }
      }
    }
    if (!constraints && unwrapped_) {
      // an unbreakable paragraph keeps its line even when it overflows.
      const bool unbreakable = prepared_->breaks.size() == 1 && !prepared_->hasEmergencyBreak;
      if (unbreakable || (width >= *maximum_ &&
          (width >= 1e9 || (prepared_->ascii && comfortablyFits(*maximum_, width)) ||
          std::ranges::all_of(*lines_, [&](const Line& line) {
            if (line.metrics.fWidth > width) return false;
            const auto start = line.metrics.fStartIndex;
            const auto count = CTTypesetterSuggestLineBreak(typesetter(), start, width);
            return start + count >= line.metrics.fEndIncludingNewline;
          })))) {
        saveWidth(width);
        return;
      }
    }
    unwrapped_ = false;
    lines_ = std::make_shared<std::vector<Line>>();
    auto& lines = *lines_;
    longest_ = 0;
    auto hard = prepared_->hardBreaks.begin();
    for (size_t start = 0; start < prepared_->text.size();) {
      const size_t limit = hard == prepared_->hardBreaks.end() ? prepared_->text.size() : *hard;
      Line line;
      if (!constraints) {
        line = prepared_->ascii ? fitAscii(start, width, *prepared_->ascii) : fit(start, limit, width);
      } else {
        SkScalar room = constraints->width(prepared_->bytes[start], prepared_->bytes[start], 0);
        for (;;) {
          constraints->startLine(prepared_->bytes[start]);
          line = fit(start, limit, room);
          while (constraints->nextFloat() < prepared_->bytes[line.metrics.fEndIncludingNewline]) {
            const auto byte = constraints->nextFloat();
            const size_t at = std::lower_bound(prepared_->bytes.begin() + start, prepared_->bytes.end(), byte)
                - prepared_->bytes.begin();
            const auto prefix = at == start ? Line{} : makeLine(start, at, false);
            const auto trailing = prefix.ref ? lineWidth(prefix.ref.get()) - prefix.metrics.fWidth : 0;
            room = constraints->advance(prepared_->bytes[start], byte, prefix.metrics.fWidth + trailing, trailing);
            line = fit(start, limit, room);
          }
          const size_t end = line.metrics.fEndIncludingNewline;
          const SkScalar next = constraints->width(prepared_->bytes[start], prepared_->bytes[end], line.metrics.fWidth);
          if (room == next && !constraints->needsRetry()) {
            constraints->commit(prepared_->bytes[start], prepared_->bytes[end]);
            break;
          }
          room = next;
        }
      }
      start = line.metrics.fEndIncludingNewline;
      if (start == limit && hard != prepared_->hardBreaks.end()) ++hard;
      line.metrics.fLineNumber = lines.size();
      longest_ = std::max(longest_, static_cast<SkScalar>(line.metrics.fWidth));
      lines.push_back(std::move(line));
    }
    if (!constraints && width >= 1e9) {
      maximum_ = 0;
      if (prepared_->ascii) {
        *maximum_ = prepared_->ascii->origins.back();
      } else {
        for (const auto& line : lines)
          if (line.ref) *maximum_ = std::max(*maximum_, lineWidth(line.ref.get()));
      }
      unwrapped_ = !justify_;
    }
    if (!constraints) saveWidth(width);
    if (!justify_ && (!constraints || !constraints->justifyLastLine())) return;
    std::vector<double> widths(lines.size(), width);
    if (constraints)
      for (size_t i = 0; i < lines.size(); ++i) widths[i] = constraints->formattedWidth(i);
    for (size_t i = 0; i < lines.size(); ++i) {
      auto& line = lines[i];
      const bool last = line.metrics.fHardBreak || i + 1 == lines.size();
      if (!line.ref || !(last ? constraints && constraints->justifyLastLine() : justify_) ||
          widths[i] <= line.metrics.fWidth)
        continue;
      auto justified = sk_cfp<CTLineRef>(CTLineCreateJustifiedLine(line.ref.get(), 1, widths[i]));
      if (!justified) continue;
      line.ref = std::move(justified);
      line.runs.reset();
      line.ink.reset();
    }
  }

  size_t lineNumber() override { return lines_ ? lines_->size() : 0; }
  SkScalar getLongestLine() override { return longest_; }
  SkScalar getMinIntrinsicWidth() override {
    prepareLayout();
    if (prepared_->breaks.size() == 1 && !prepared_->hasMinContentBreak) return getMaxIntrinsicWidth();
    if (!minimum_) {
      minimum_ = 0;
      if (prepared_->hasMinContentBreak) {
        if (const auto& ascii = prepared_->ascii) {
          size_t start = 0;
          for (size_t i = 0; i < prepared_->breaks.size(); ++i) {
            const size_t trimmed = ascii->trimmedBreaks[i];
            size_t segStart = start;
            for (size_t pos = start; pos < trimmed; ++pos) {
              const size_t next = pos + 1;
              if (next == trimmed || (prepared_->flags[next] & SkUnicode::kCssMinContentBreak)) {
                *minimum_ = std::max(*minimum_, ascii->edges[pos] - ascii->origins[segStart]);
                segStart = next;
              }
            }
            start = prepared_->breaks[i];
          }
          return *minimum_;
        }
        size_t start = 0;
        const auto& flags = prepared_->flags;
        for (const size_t end : prepared_->breaks) {
          if (end > start) {
            auto word = makeLine(start, end);
            const size_t trimmed = word.metrics.fEndExcludingWhitespaces;
            bool splitInside = false;
            for (size_t i = start + 1; i < trimmed; ++i) {
              if (flags[i] & SkUnicode::kCssMinContentBreak) {
                splitInside = true;
                break;
              }
            }
            if (!splitInside) {
              *minimum_ = std::max(*minimum_, word.metrics.fWidth);
            } else {
              const auto& wordRuns = runs(word);
              std::vector<Cluster> clusters;
              bool needsSort = wordRuns.size() > 1;
              for (const auto& run : wordRuns) {
                if (!run.ordered) needsSort = true;
                clusters.insert(clusters.end(), run.clusters.begin(), run.clusters.end());
              }
              if (needsSort)
                std::ranges::sort(clusters, [](const Cluster& a, const Cluster& b) { return a.start < b.start; });
              double width = 0;
              for (const auto& cluster : clusters) {
                if (cluster.start >= trimmed) break;
                width += cluster.right - cluster.left;
                if (cluster.end >= trimmed || (flags[cluster.end] & SkUnicode::kCssMinContentBreak)) {
                  *minimum_ = std::max(*minimum_, width);
                  width = 0;
                }
              }
              *minimum_ = std::max(*minimum_, width);
            }
          }
          start = end;
        }
        return *minimum_;
      }
      if (const auto& ascii = prepared_->ascii) {
        size_t start = 0;
        for (size_t i = 0; i < prepared_->breaks.size(); ++i) {
          *minimum_ = std::max(*minimum_, ascii->origins[ascii->trimmedBreaks[i]] - ascii->origins[start]);
          start = prepared_->breaks[i];
        }
        return *minimum_;
      }
      size_t start = 0;
      for (const size_t end : prepared_->breaks) {
        if (end > start) *minimum_ = std::max(*minimum_, makeLine(start, end).metrics.fWidth);
        start = end;
      }
    }
    return *minimum_;
  }
  SkScalar getMaxIntrinsicWidth() override {
    prepareLayout();
    if (const auto& ascii = prepared_->ascii) return ascii->origins.back();
    if (!maximum_) {
      maximum_ = 0;
      size_t start = 0;
      while (start < prepared_->text.size()) {
        const auto hard = std::upper_bound(prepared_->hardBreaks.begin(), prepared_->hardBreaks.end(), start);
        const auto end = hard == prepared_->hardBreaks.end() ? prepared_->text.size() : *hard;
        const auto line = makeLine(start, end);
        if (line.ref) *maximum_ = std::max(*maximum_, lineWidth(line.ref.get()));
        start = end;
      }
    }
    return *maximum_;
  }

  void getLineMetrics(std::vector<LineMetrics>& metrics) override {
    metrics.clear();
    if (!lines_) return;
    metrics.reserve(lines_->size());
    for (const auto& line : *lines_) metrics.push_back(line.metrics);
  }

  RangeBoxes getRectsForRange(unsigned start, unsigned end) override {
    RangeBoxes rects;
    if (!lines_) return rects;
    auto line = std::upper_bound(lines_->begin(), lines_->end(), start, [](size_t index, const Line& line) {
      return index < line.metrics.fEndIncludingNewline;
    });
    for (; line != lines_->end() && line->metrics.fStartIndex < end; ++line) {
      if (line->advanceSlice) {
        const auto& ascii = *prepared_->ascii;
        const double origin = ascii.origins[line->metrics.fStartIndex];
        for (const auto& run : ascii.runs) {
          const size_t begin = std::max<size_t>({start, line->metrics.fStartIndex, run.start});
          const size_t limit = std::min<size_t>({end, line->metrics.fEndIndex, run.end});
          if (begin < limit)
            rects.emplace_back(SkRect::MakeLTRB(ascii.origins[begin] - origin, 0,
                ascii.edges[limit - 1] - origin, 0), TextDirection::kLtr);
        }
        continue;
      }
      for (const auto& run : runs(*line)) {
        double left = INFINITY, right = -INFINITY;
        auto cluster = run.clusters.begin();
        if (run.ordered && run.clusters.size() > 16)
          cluster = std::upper_bound(cluster, run.clusters.end(), start,
              [](size_t at, const Cluster& glyph) { return at < glyph.end; });
        for (; cluster != run.clusters.end(); ++cluster) {
          if (cluster->start >= end) {
            if (run.ordered) break;
            continue;
          }
          if (cluster->end <= start) continue;
          if (!std::isfinite(left)) left = cluster->left;
          right = cluster->right;
        }
        if (std::isfinite(left))
          rects.emplace_back(SkRect::MakeLTRB(left, 0, right, 0), run.direction);
      }
    }
    return rects;
  }

  std::vector<TextBox> getRectsForPlaceholders() override {
    std::vector<TextBox> rects;
    if (!prepared_) return rects;
    rects.reserve(prepared_->attachments.size());
    for (const auto& attachment : prepared_->attachments) {
      auto bounds = getRectsForRange(attachment.index, attachment.index + 1);
      rects.push_back(bounds.empty() ? TextBox(SkRect::MakeEmpty(), TextDirection::kLtr) : bounds.front());
    }
    return rects;
  }

  void visit(const Paragraph::Visitor& visitor) override {
    if (!lines_) return;
    const auto cache = recentFonts();
    for (size_t index = 0; index < lines_->size(); ++index) {
      auto& line = (*lines_)[index];
      if (line.advanceSlice) {
        const auto& ascii = *prepared_->ascii;
        const auto start = line.metrics.fStartIndex;
        const auto end = line.metrics.fEndIndex;
        skia_private::STArray<64, SkPoint> positions;
        positions.reserve(end - start);
        for (size_t i = start; i < end; ++i)
          positions.push_back(SkPoint::Make(ascii.origins[i] - ascii.origins[start], 0));
        for (const auto& run : ascii.runs) {
          const size_t begin = std::max(start, run.start), limit = std::min(end, run.end);
          if (begin >= limit || !run.font) continue;
          const Paragraph::VisitorInfo info{paintFont(*cache, run.font.get()), SkPoint::Make(0, 0), 0,
              static_cast<int>(limit - begin), ascii.glyphs.data() + begin, positions.data() + (begin - start),
              prepared_->bytes.data() + begin, 0};
          visitor(static_cast<int>(index), &info);
        }
        continue;
      }
      for (const auto& ink : lineInk(line)) {
        if (ink.glyphs.empty()) continue;
        const Paragraph::VisitorInfo info{paintFont(*cache, ink.font.get()), SkPoint::Make(0, 0), 0,
            static_cast<int>(ink.glyphs.size()), ink.glyphs.data(), ink.positions.data(), ink.offsets.data(), 0};
        visitor(static_cast<int>(index), &info);
      }
    }
  }

  std::optional<TruncatedLine> truncate(size_t index, size_t end, double width, bool visualOrder) override {
    TruncatedLine out;
    const auto start = (*lines_)[index].metrics.fStartIndex;
    const auto content = CFRangeMake(start, end - start);
    const auto cache = recentFonts();
    auto& recentEllipses = cache->ellipses;
    auto& nextEllipsis = cache->nextEllipsis;
    CTFontRef font = markerFont_.get();
    auto cached = std::ranges::find_if(recentEllipses, [font](const auto& entry) {
      return entry.attributed && entry.font.get() == font;
    });
    if (cached == recentEllipses.end()) {
      auto token = sk_cfp<CFMutableAttributedStringRef>(CFAttributedStringCreateMutable(nullptr, 0));
      CFAttributedStringReplaceString(token.get(), CFRangeMake(0, 0), CFSTR("\u2026"));
      CFAttributedStringSetAttribute(token.get(), CFRangeMake(0, 1), kCTFontAttributeName, font);
      CFAttributedStringSetAttribute(token.get(), CFRangeMake(0, 1), markerAttribute(), kCFBooleanTrue);
      auto tokenLine = sk_cfp<CTLineRef>(CTLineCreateWithAttributedString(token.get()));
      const double tokenWidth = lineWidth(tokenLine.get());
      cached = recentEllipses.begin() + nextEllipsis;
      nextEllipsis = (nextEllipsis + 1) % recentEllipses.size();
      *cached = {markerFont_, std::move(token), std::move(tokenLine), tokenWidth};
    }
    out.markerWidth = cached->width;
    if (out.markerWidth > width) return out;

    // core text shortens the logical string. bidi lines need the marker alone so
    // the shared layout can clip clusters at the visual end of the line.
    auto cut = cached->line;
    if (!visualOrder) {
      const auto piece = sk_cfp<CFAttributedStringRef>(
          CFAttributedStringCreateWithSubstring(nullptr, prepared_->attributed.get(), content));
      auto source = sk_cfp<CFMutableAttributedStringRef>(CFAttributedStringCreateMutableCopy(nullptr, 0, piece.get()));
      CFAttributedStringReplaceAttributedString(source.get(), CFRangeMake(content.length, 0), cached->attributed.get());
      CFAttributedStringSetAttribute(source.get(), CFRangeMake(0, content.length + 1),
                                    kCTParagraphStyleAttributeName, direction_.get());
      const auto full = sk_cfp<CTLineRef>(CTLineCreateWithAttributedString(source.get()));
      cut.reset(CTLineCreateTruncatedLine(full.get(), width, kCTLineTruncationEnd, cached->line.get()));
      if (!cut) return out;
    }
    const auto glyphRuns = CTLineGetGlyphRuns(cut.get());
    double markerOrigin = INFINITY;
    std::vector<CFIndex> copiedIndices;
    for (CFIndex i = 0; i < CFArrayGetCount(glyphRuns); ++i) {
      const auto run = static_cast<CTRunRef>(CFArrayGetValueAtIndex(glyphRuns, i));
      const auto indices = stringIndices(run, copiedIndices);
      if (indices.empty()) continue;
      if (CFDictionaryContainsKey(CTRunGetAttributes(run), markerAttribute())) {
        auto glyphs = readRunInk(run, indices, 0, {});
        if (glyphs.positions.empty()) continue;
        markerOrigin = std::min(markerOrigin, static_cast<double>(glyphs.positions.front().x()));
        out.marker.push_back({paintFont(*cache, glyphs.font.get()), std::move(glyphs.glyphs), std::move(glyphs.positions), 0, {}});
      } else {
        for (const auto offset : indices) out.retained.push_back(prepared_->bytes[start + offset]);
      }
    }
    for (auto& run : out.marker)
      for (auto& point : run.positions) point.fX -= markerOrigin;
    std::ranges::sort(out.retained);
    return out;
  }

 private:
  void append(PreparedText& prepared, CFMutableAttributedStringRef attributed, const StyledText& run, size_t& bytes,
              std::vector<bool>& noWrap) {
    const auto value = string(run.text);
    const size_t start = prepared.text.size();
    const size_t length = CFStringGetLength(value.get());
    const CFRange range = CFRangeMake(start, length);
    prepared.text.resize(start + length);
    CFStringGetCharacters(value.get(), CFRangeMake(0, length),
                         reinterpret_cast<UniChar*>(prepared.text.data() + start));
    for (size_t i = 0; i < run.text.size(); ++i) {
      const auto lead = static_cast<unsigned char>(run.text[i]);
      if ((lead & 0xc0) == 0x80) continue;
      prepared.bytes.push_back(bytes + i);
      if (lead >= 0xf0) prepared.bytes.push_back(bytes + i);
    }
    bytes += run.text.size();
    noWrap.resize(start + length + 1, run.noWrap);
    CFAttributedStringReplaceString(attributed, CFRangeMake(start, 0), value.get());
    CFAttributedStringSetAttributes(attributed, range, nullptr, true);
    CFAttributedStringSetAttribute(attributed, range, kCTFontAttributeName, run.font.get());
    if (run.letter != 0) {
      const auto tracking = number(run.letter);
      CFAttributedStringSetAttribute(attributed, range, kCTTrackingAttributeName, tracking.get());
    }
    if (run.word != 0) {
      const auto tracking = number(run.letter + run.word);
      for (size_t i = start; i < prepared.text.size(); ++i)
        if (prepared.text[i] == u' ' || prepared.text[i] == u'\u00a0')
          CFAttributedStringSetAttribute(attributed, CFRangeMake(i, 1), kCTTrackingAttributeName, tracking.get());
    }
  }

  void append(PreparedText& prepared, CFMutableAttributedStringRef attributed, const PlaceholderStyle& style, size_t& bytes,
              std::vector<bool>& noWrap) {
    const size_t index = prepared.text.size();
    prepared.attachments.push_back({index, style});
    prepared.text += style.fGlued ? u'\u034f' : u'\ufffc';
    noWrap.push_back(false);
    prepared.bytes.push_back(bytes);
    bytes += style.fGlued ? 2 : 3;
    const CTRunDelegateCallbacks callbacks{
        kCTRunDelegateVersion1,
        [](void* ptr) { delete static_cast<PlaceholderStyle*>(ptr); },
        [](void* ptr) -> CGFloat { return static_cast<PlaceholderStyle*>(ptr)->fBaselineOffset; },
        [](void* ptr) -> CGFloat {
          const auto& style = *static_cast<PlaceholderStyle*>(ptr);
          return style.fHeight - style.fBaselineOffset;
        },
        [](void* ptr) -> CGFloat { return static_cast<PlaceholderStyle*>(ptr)->fWidth; }};
    const auto delegate = sk_cfp<CTRunDelegateRef>(CTRunDelegateCreate(&callbacks, new PlaceholderStyle(style)));
    CFAttributedStringReplaceString(attributed, CFRangeMake(index, 0), CFSTR("\ufffc"));
    CFAttributedStringSetAttributes(attributed, CFRangeMake(index, 1), nullptr, true);
    CFAttributedStringSetAttribute(attributed, CFRangeMake(index, 1), kCTRunDelegateAttributeName, delegate.get());
  }

  // core text inputs are immutable here; line placement belongs to each copy.
  CoreTextInlineParagraph(const CoreTextInlineParagraph& source)
      : markerFont_(source.markerFont_), direction_(source.direction_), justify_(source.justify_),
        prepared_(source.prepared_), typesetter_(source.typesetter_), minimum_(source.minimum_), maximum_(source.maximum_),
        preparedWidth_(source.preparedWidth_), widths_(source.widths_) {}

  void useWidth(const WidthLayout& width) {
    longest_ = width.longest;
    lines_ = width.lines;
    unwrapped_ = false;
  }

  void saveWidth(SkScalar width) {
    if (!widths_ || width >= 1e9) return;
    widths_->values[widths_->next] = WidthLayout{width, longest_, lines_};
    widths_->next = (widths_->next + 1) % widths_->values.size();
  }

  static std::optional<AsciiShape> shapeOpenTypeAscii(const PreparedText& prepared,
                                                        std::span<const InlineToken> tokens) {
    for (const auto& token : tokens) {
      const auto* run = std::get_if<StyledText>(&token);
      if (run && !run->openType) return {};
    }
    AsciiShape shape;
    const size_t size = prepared.text.size();
    shape.glyphs.reserve(size);
    shape.origins.reserve(size + 1);
    shape.edges.reserve(size);
    const auto buffer = std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)>(
        hb_buffer_create(), hb_buffer_destroy);
    double x = 0;
    for (size_t first = 0, offset = 0; first < tokens.size();) {
      if (const auto* gap = std::get_if<PlaceholderStyle>(&tokens[first])) {
        shape.runs.push_back({offset, offset + 1, {}});
        shape.glyphs.push_back(0);
        shape.origins.push_back(x);
        x += gap->fWidth;
        shape.edges.push_back(x);
        ++offset;
        ++first;
        continue;
      }
      const auto& span = std::get<StyledText>(tokens[first]);
      const auto font = span.openType.get();
      size_t length = span.text.size();
      size_t last = first + 1;
      for (; last < tokens.size(); ++last) {
        const auto* next = std::get_if<StyledText>(&tokens[last]);
        if (!next || next->font.get() != span.font.get()) break;
        length += next->text.size();
      }
      if (!length || length > size - offset || length > INT_MAX) return {};
      hb_buffer_clear_contents(buffer.get());
      hb_buffer_add_utf16(buffer.get(), reinterpret_cast<const uint16_t*>(prepared.text.data() + offset),
          static_cast<int>(length), 0, static_cast<int>(length));
      hb_buffer_set_direction(buffer.get(), HB_DIRECTION_LTR);
      hb_buffer_set_script(buffer.get(), HB_SCRIPT_LATIN);
      hb_buffer_set_language(buffer.get(), hb_language_from_string("und", -1));
      hb_shape(font, buffer.get(), nullptr, 0);
      unsigned count = 0;
      const auto* glyphs = hb_buffer_get_glyph_infos(buffer.get(), &count);
      if (count != length) return {};
      const auto* positions = hb_buffer_get_glyph_positions(buffer.get(), nullptr);
      const auto units = hb_face_get_upem(hb_font_get_face(font));
      const bool binary = std::has_single_bit(units);
      if (!binary && size > 4096) return {};
      const double scale = CTFontGetSize(span.font.get()) / units;
      for (size_t i = 0; i < length; ++i) {
        const size_t index = offset + i;
        const auto& glyph = glyphs[i];
        const auto& position = positions[i];
        hb_codepoint_t nominal;
        if (glyph.cluster != i || position.x_offset || position.y_offset || position.y_advance ||
            position.x_advance < 0 || glyph.codepoint > UINT16_MAX ||
            !hb_font_get_nominal_glyph(font, prepared.text[index], &nominal) || glyph.codepoint != nominal)
          return {};
        if ((!binary || (index + 1 < size && (prepared.text[index] == u' ' || prepared.text[index + 1] == u' '))) &&
            position.x_advance != hb_font_get_glyph_h_advance(font, glyph.codepoint))
          return {};
        shape.glyphs.push_back(static_cast<SkGlyphID>(glyph.codepoint));
        shape.origins.push_back(x);
        x += scale * position.x_advance;
        shape.edges.push_back(x);
      }
      shape.runs.push_back({offset, offset + length, span.font});
      offset += length;
      first = last;
    }
    if (shape.glyphs.size() != size) return {};
    shape.origins.push_back(x);
    for (size_t end : prepared.breaks) {
      while (end > 0 && prepared.text[end - 1] == u' ') --end;
      shape.trimmedBreaks.push_back(end);
    }
    return shape;
  }

  static std::optional<AsciiShape> shapeAscii(const PreparedText& prepared, CTTypesetterRef typesetter) {
    AsciiShape shape;
    const auto size = prepared.text.size();
    const sk_cfp<CTLineRef> line(CTTypesetterCreateLine(typesetter, CFRangeMake(0, size)));
    const auto runs = CTLineGetGlyphRuns(line.get());
    shape.glyphs.resize(size);
    std::vector<CGGlyph> nominalGlyphs(size);
    std::vector<CGPoint> positions(size);
    std::vector<CGSize> advances(size), nominal(size);
    std::vector<CFIndex> copiedIndices;
    size_t start = 0;
    for (CFIndex i = 0; i < CFArrayGetCount(runs); ++i) {
      const auto run = static_cast<CTRunRef>(CFArrayGetValueAtIndex(runs, i));
      const auto range = CTRunGetStringRange(run);
      const auto count = size_t(CTRunGetGlyphCount(run));
      if (CTRunGetStatus(run) & (kCTRunStatusRightToLeft | kCTRunStatusNonMonotonic) ||
          range.location != CFIndex(start) || range.length != CFIndex(count) || !count ||
          count > size - start) return {};
      const auto indices = stringIndices(run, copiedIndices);
      for (size_t index = 0; index < count; ++index)
        if (indices[index] != CFIndex(start + index)) return {};
      const auto attrs = CTRunGetAttributes(run);
      const auto font = static_cast<CTFontRef>(CFDictionaryGetValue(attrs, kCTFontAttributeName));
      CFRange requestedRun;
      const auto requested = CFAttributedStringGetAttribute(prepared.attributed.get(),
          range.location, kCTFontAttributeName, &requestedRun);
      if (!font || !requested || !CFEqual(font, requested) ||
          requestedRun.location + requestedRun.length < range.location + range.length) return {};
      CTRunGetGlyphs(run, CFRangeMake(0, 0), shape.glyphs.data() + start);
      if (!CTFontGetGlyphsForCharacters(font, reinterpret_cast<const UniChar*>(prepared.text.data()) + start,
                                       nominalGlyphs.data() + start, count) ||
          !std::equal(nominalGlyphs.data() + start, nominalGlyphs.data() + start + count,
                      shape.glyphs.data() + start)) return {};
      CTRunGetPositions(run, CFRangeMake(0, 0), positions.data() + start);
      CTRunGetAdvances(run, CFRangeMake(0, 0), advances.data() + start);
      CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, shape.glyphs.data() + start,
                                nominal.data() + start, count);
      shape.runs.push_back({start, start + count, sk_ret_cfp(font)});
      start += count;
    }
    if (start != size) return {};
    shape.origins.reserve(size + 1);
    shape.edges.reserve(size);
    if (positions.front().x != 0) return {};
    for (size_t i = 0; i < size; ++i) {
      const auto [x, y] = positions[i];
      const auto advance = advances[i].width;
      if (!std::isfinite(x) || !std::isfinite(advance) || y != 0 || advance < 0 ||
          (i > 0 && x < positions[i - 1].x)) return {};
      if (i + 1 < size && (prepared.text[i] == u' ' || prepared.text[i + 1] == u' ') &&
          (std::abs(positions[i + 1].x - x - nominal[i].width) > 1e-6 ||
           std::abs(advance - nominal[i].width) > 1e-6)) return {};
      shape.origins.push_back(x);
      shape.edges.push_back(x + advance);
    }
    const double width = lineWidth(line.get());
    if (!std::isfinite(width) || width < shape.origins.back()) return {};
    shape.origins.push_back(width);
    for (const auto end : prepared.breaks) {
      size_t trimmed = end;
      while (trimmed > 0 && prepared.text[trimmed - 1] == u' ') --trimmed;
      shape.trimmedBreaks.push_back(trimmed);
    }
    return shape;
  }

  static double boundaryTolerance(double width) {
    return std::max(1e-6, std::abs(width) * 8 * std::numeric_limits<SkScalar>::epsilon());
  }

  static bool comfortablyFits(double advance, double width) {
    return advance < width - boundaryTolerance(width);
  }

  Line fitAscii(size_t start, double width, const AsciiShape& shape) {
    if (start > 0 && prepared_->text[start - 1] != u' ')
      return fit(start, prepared_->text.size(), width);
    const auto& breaks = prepared_->breaks;
    const auto first = std::upper_bound(breaks.begin(), breaks.end(), start);
    const auto advance = [&](size_t end) { return shape.origins[end] - shape.origins[start]; };
    const auto trimmedFirst = shape.trimmedBreaks.begin() + (first - breaks.begin());
    auto after = shape.trimmedBreaks.end();
    if (width < 1e9) {
      after = std::upper_bound(trimmedFirst, after, width,
          [&](double room, size_t end) { return room < advance(end); });
      // preserve core text's rounding at line-break thresholds.
      const auto atBoundary = [&](size_t end) {
        return std::abs(advance(end) - width) <= boundaryTolerance(width);
      };
      if ((after != shape.trimmedBreaks.end() && atBoundary(*after)) ||
          (after != trimmedFirst && atBoundary(*(after - 1))))
        return fit(start, prepared_->text.size(), width);
      if (after == trimmedFirst && prepared_->hasEmergencyBreak && advance(*trimmedFirst) > width)
        return fit(start, prepared_->text.size(), width);
    }
    const auto best = after == trimmedFirst ? after : after - 1;
    const auto end = breaks[best - shape.trimmedBreaks.begin()];
    Line line;
    line.metrics = LineMetrics(start, end, *best, end, false);
    line.metrics.fWidth = advance(*best);
    line.advanceSlice = true;
    return line;
  }

  size_t trim(size_t start, size_t end) const {
    while (end > start && SkUnicode::hasPartOfWhiteSpaceBreakFlag(prepared_->flags[end - 1])) --end;
    return end;
  }

  Line makeLine(size_t start, size_t end, bool discretionary = true) {
    prepareLayout();
    const bool hard = SkUnicode::hasHardLineBreakFlag(prepared_->flags[end - 1]);
    size_t content = end;
    if (hard) {
      --content;
      if (content > start && prepared_->text[content] == u'\n' && prepared_->text[content - 1] == u'\r') --content;
    }
    const size_t trimmed = trim(start, content);
    Line line;
    line.metrics = LineMetrics(start, content, trimmed, end, hard);
    if (start == content) return line;
    if (discretionary && end < prepared_->text.size() && trimmed == end && prepared_->text[end - 1] == u'\u00ad') {
      // core text leaves a discretionary hyphen invisible in an explicit line
      const auto piece = sk_cfp<CFAttributedStringRef>(CFAttributedStringCreateWithSubstring(
          nullptr, prepared_->attributed.get(), CFRangeMake(start, content - start)));
      auto copy = sk_cfp<CFMutableAttributedStringRef>(CFAttributedStringCreateMutableCopy(nullptr, 0, piece.get()));
      CFAttributedStringReplaceString(copy.get(), CFRangeMake(content - start - 1, 1), CFSTR("\u2010"));
      line.ref.reset(CTLineCreateWithAttributedString(copy.get()));
      line.indexBase = start;
    } else {
      line.ref.reset(CTTypesetterCreateLine(typesetter(), CFRangeMake(start, content - start)));
    }
    double trailing = 0;
    if (trimmed < content) trailing = CTLineGetTrailingWhitespaceWidth(line.ref.get());
    line.metrics.fWidth = std::max(0.0, lineWidth(line.ref.get()) - trailing);
    return line;
  }

  size_t nextGrapheme(size_t index, size_t limit) const {
    if (index >= limit) return limit;
    ++index;
    while (index < limit && !SkUnicode::hasGraphemeStartFlag(prepared_->flags[index])) ++index;
    return index;
  }

  size_t prevGrapheme(size_t index, size_t start) const {
    if (index <= start) return start;
    --index;
    while (index > start && !SkUnicode::hasGraphemeStartFlag(prepared_->flags[index])) --index;
    return index;
  }

  Line fitEmergency(size_t start, size_t segmentEnd, double width, std::optional<Line> full = std::nullopt) {
    const auto fullLine = [&]() -> Line {
      if (full) return std::move(*full);
      return makeLine(start, segmentEnd);
    };
    size_t contentEnd;
    if (emergencySegmentEnd_ == segmentEnd) {
      contentEnd = std::max(start, emergencyContentEnd_);
    } else {
      const bool hard = SkUnicode::hasHardLineBreakFlag(prepared_->flags[segmentEnd - 1]);
      contentEnd = segmentEnd;
      if (hard) {
        --contentEnd;
        if (contentEnd > 0 && prepared_->text[contentEnd] == u'\n' &&
            prepared_->text[contentEnd - 1] == u'\r')
          --contentEnd;
      }
      contentEnd = trim(0, contentEnd);
      emergencySegmentEnd_ = segmentEnd;
      emergencyContentEnd_ = contentEnd;
      contentEnd = std::max(start, contentEnd);
    }
    const size_t firstEnd = nextGrapheme(start, contentEnd);
    if (firstEnd >= contentEnd) return fullLine();

    const size_t raw = width > 0
        ? static_cast<size_t>(std::max<CFIndex>(0, CTTypesetterSuggestClusterBreak(typesetter(), start, width)))
        : 0;
    if (start + raw >= contentEnd) {
      if (!full) full = makeLine(start, segmentEnd);
      if (full->metrics.fWidth <= width) return std::move(*full);
    }
    size_t cut = std::min(contentEnd, start + raw);
    if (cut < contentEnd && !SkUnicode::hasGraphemeStartFlag(prepared_->flags[cut]))
      cut = prevGrapheme(cut, start);
    if (cut <= start) cut = firstEnd;
    if (cut >= contentEnd) cut = prevGrapheme(contentEnd, start);

    auto line = makeLine(start, cut);
    if (line.metrics.fWidth > width) {
      while (cut > firstEnd && line.metrics.fWidth > width) {
        cut = prevGrapheme(cut, start);
        line = makeLine(start, cut);
      }
      if (line.metrics.fWidth > width) {
        return (prepared_->flags[start] & SkUnicode::kCssEmergencyBreak) ? std::move(line) : fullLine();
      }
    } else {
      for (;;) {
        const size_t next = nextGrapheme(cut, contentEnd);
        if (next >= contentEnd) {
          if (!full) full = makeLine(start, segmentEnd);
          if (full->metrics.fWidth <= width) return std::move(*full);
          break;
        }
        auto wider = makeLine(start, next);
        if (wider.metrics.fWidth > width) break;
        cut = next;
        line = std::move(wider);
      }
    }
    if (!(prepared_->flags[cut] & SkUnicode::kCssEmergencyBreak)) return fullLine();
    return line;
  }

  Line fit(size_t start, size_t limit, double width) {
    if (width >= 1e9) return makeLine(start, limit);
    const auto first = std::upper_bound(prepared_->breaks.begin(), prepared_->breaks.end(), start);
    if (*first == limit) {
      if (prepared_->hasEmergencyBreak) return fitEmergency(start, limit, width);
      return makeLine(start, limit);
    }
    const size_t lineCount = static_cast<size_t>(
        std::max<CFIndex>(0, CTTypesetterSuggestLineBreak(typesetter(), start, width)));
    const size_t count = prepared_->hasIntraWordBreak
        ? std::max(lineCount, static_cast<size_t>(
              std::max<CFIndex>(0, CTTypesetterSuggestClusterBreak(typesetter(), start, width))))
        : lineCount;
    const size_t suggestion = start + count;
    const auto after = std::upper_bound(first, prepared_->breaks.end(), std::min(limit, suggestion));
    // core text may split an overlong word at a glyph cluster. css keeps that word intact.
    auto candidate = first == after ? first : after - 1;
    if (first == after && prepared_->hasEmergencyBreak)
      return fitEmergency(start, *first, width);
    auto line = makeLine(start, *candidate);
    while (candidate != first && line.metrics.fWidth > width)
      line = makeLine(start, *--candidate);
    if (prepared_->hasIntraWordBreak && line.metrics.fWidth <= width) {
      while (candidate + 1 != prepared_->breaks.end() && *(candidate + 1) <= limit) {
        auto wider = makeLine(start, *(candidate + 1));
        if (wider.metrics.fWidth > width) break;
        ++candidate;
        line = std::move(wider);
      }
    }
    if (candidate == first && line.metrics.fWidth > width && prepared_->hasEmergencyBreak)
      return fitEmergency(start, *first, width, std::move(line));
    return line;
  }

  const std::vector<Run>& runs(Line& line) {
    if (line.runs) return *line.runs;
    auto result = std::make_shared<std::vector<Run>>();
    if (line.ref) {
      const auto all = CTLineGetGlyphRuns(line.ref.get());
      result->reserve(CFArrayGetCount(all));
      for (CFIndex i = 0; i < CFArrayGetCount(all); ++i) {
        const auto ref = static_cast<CTRunRef>(CFArrayGetValueAtIndex(all, i));
        result->push_back(readRun(ref, line.indexBase));
      }
    }
    line.runs = std::move(result);
    return *line.runs;
  }

  const std::vector<RunInk>& lineInk(Line& line) {
    if (line.ink) return *line.ink;
    auto result = std::make_shared<std::vector<RunInk>>();
    if (line.ref) {
      const auto runs = CTLineGetGlyphRuns(line.ref.get());
      result->reserve(CFArrayGetCount(runs));
      std::vector<CFIndex> copiedIndices;
      for (CFIndex index = 0; index < CFArrayGetCount(runs); ++index) {
        const auto run = static_cast<CTRunRef>(CFArrayGetValueAtIndex(runs, index));
        result->push_back(readRunInk(run, stringIndices(run, copiedIndices), line.indexBase, prepared_->bytes));
      }
    }
    line.ink = std::move(result);
    return *line.ink;
  }

  sk_cfp<CTFontRef> markerFont_;
  sk_cfp<CTParagraphStyleRef> direction_;
  bool justify_;
  std::vector<InlineToken> tokens_;
  sk_sp<SkUnicode> unicode_;
  CTTypesetterRef typesetter() {
    if (!typesetter_) typesetter_.reset(CTTypesetterCreateWithAttributedString(prepared_->attributed.get()));
    return typesetter_.get();
  }

  std::shared_ptr<const PreparedText> prepared_;
  sk_cfp<CTTypesetterRef> typesetter_;
  std::shared_ptr<std::vector<Line>> lines_;
  SkScalar longest_ = 0;
  std::optional<double> minimum_, maximum_;
  bool unwrapped_ = false;
  std::optional<WidthLayout> preparedWidth_;
  std::shared_ptr<RecentWidths> widths_;
  size_t emergencySegmentEnd_ = 0, emergencyContentEnd_ = 0;
};

class CoreTextInlineBuilder final : public InlineParagraphBuilder {
  using ResolveFont = ResolvedFont (*)(const void*, const TextStyle&);
  ResolvedFont resolve(const TextStyle& style) const {
    return resolveFont_ ? resolveFont_(fontsContext_, style) : ResolvedFont{fontFor(style, *fonts_), {}};
  }
 public:
  CoreTextInlineBuilder(const ParagraphStyle& style, sk_sp<FontCollection> fonts, sk_sp<SkUnicode> unicode,
                        const void* fontsContext = nullptr, ResolveFont resolveFont = nullptr)
      : fonts_(std::move(fonts)), fontsContext_(fontsContext), resolveFont_(resolveFont),
        unicode_(std::move(unicode)), justify_(style.getTextAlign() == TextAlign::kJustify),
        direction_(direction(style.getTextDirection() == TextDirection::kRtl)), markerStyle_(style.getTextStyle()),
        markerFont_(resolve(markerStyle_)) {}

  void addText(const TextStyle& style, std::string utf8) override {
    const bool usesMarkerFont = sameFont(style, markerStyle_);
    auto font = usesMarkerFont ? markerFont_ : resolve(style);
    tokens_.emplace_back(StyledText{std::move(utf8), std::move(font.text), style.getLetterSpacing(),
        style.getWordSpacing(), style.noSoftWrap(), style.cssWordBreak(), style.cssOverflowWrap(),
        std::move(font.openType)});
  }

  void addPlaceholder(const PlaceholderStyle& style) override { tokens_.emplace_back(style); }

  std::unique_ptr<InlineParagraph> build() override {
    return std::make_unique<CoreTextInlineParagraph>(std::move(tokens_), std::move(markerFont_.text),
        std::move(direction_), std::move(unicode_), justify_);
  }

 private:
  sk_sp<FontCollection> fonts_;
  const void* fontsContext_;
  ResolveFont resolveFont_;
  sk_sp<SkUnicode> unicode_;
  bool justify_;
  sk_cfp<CTParagraphStyleRef> direction_;
  TextStyle markerStyle_;
  ResolvedFont markerFont_;
  std::vector<InlineToken> tokens_;
};

}  // namespace

std::unique_ptr<InlineParagraphBuilder> makeCoreTextParagraph(
    const ParagraphStyle& style, sk_sp<FontCollection> fonts, sk_sp<SkUnicode> unicode) {
  return std::make_unique<CoreTextInlineBuilder>(style, std::move(fonts), std::move(unicode));
}

struct CoreTextResolvedFonts::Entry {
  TextStyle style;
  ResolvedFont font;
};

CoreTextResolvedFonts::CoreTextResolvedFonts() = default;
CoreTextResolvedFonts::~CoreTextResolvedFonts() = default;

void CoreTextResolvedFonts::resolve(const TextStyle& style, FontCollection& fonts) {
  if (std::ranges::none_of(entries_, [&](const auto& entry) { return sameFont(entry.style, style); })) {
    auto face = fontFor(style, fonts);
    auto shaping = openTypeFont(face.get());
    entries_.push_back({style, {std::move(face), std::move(shaping)}});
  }
}

std::unique_ptr<InlineParagraphBuilder> CoreTextResolvedFonts::builder(
    const ParagraphStyle& style, sk_sp<SkUnicode> unicode) const {
  const auto lookup = [](const void* data, const TextStyle& style) {
    const auto& entries = *static_cast<const std::vector<Entry>*>(data);
    const auto entry = std::ranges::find_if(entries, [&](const auto& candidate) {
      return sameFont(candidate.style, style);
    });
    SkASSERT_RELEASE(entry != entries.end());
    return entry->font;
  };
  return std::make_unique<CoreTextInlineBuilder>(style, nullptr, std::move(unicode), &entries_, lookup);
}

struct CoreTextShapeCache::Entries {
  struct Cached {
    ShapeKey key;
    std::unique_ptr<InlineParagraph> paragraph;
  };
  SkLRUCache<size_t, Cached> shapes{1024};
  uint64_t fontGeneration = 0;

  void synchronize(uint64_t generation) {
    if (generation == fontGeneration) return;
    shapes.reset();
    fontGeneration = generation;
  }
};

CoreTextShapeCache::CoreTextShapeCache() = default;
CoreTextShapeCache::~CoreTextShapeCache() = default;

void CoreTextShapeCache::clear() {
  if (entries_) entries_->shapes.reset();
  auto& table = fontCacheTable();
  decltype(table.slots) retired;
  std::lock_guard lock(table.mutex);
  retired.swap(table.slots);
}

void CoreTextShapeCache::reuse(InlineParagraph& base, uint64_t fontGeneration) {
  if (!entries_) return;
  entries_->synchronize(fontGeneration);
  auto& paragraph = static_cast<CoreTextInlineParagraph&>(base);
  const auto* cached = entries_->shapes.find(paragraph.preparationHash());
  if (cached && paragraph.samePreparation(cached->key))
    paragraph.takePreparation(static_cast<const CoreTextInlineParagraph&>(*cached->paragraph));
}

void CoreTextShapeCache::prepare(size_t capacity, uint64_t fontGeneration,
                                 const std::function<bool(CoreTextPreparation&)>& next, bool independent,
                                 const std::function<void()>& ownerWork) {
  struct Shape {
    CoreTextInlineParagraph* paragraph;
    bool unwrapped;
    std::optional<SkScalar> width;
    std::vector<CoreTextPreparation> same;
    size_t hash;
    ShapeKey key;
    size_t workerGroup;
  };
  static const auto prepare = [](CoreTextInlineParagraph& paragraph, bool unwrapped, std::optional<SkScalar> width) {
    if (unwrapped) {
      paragraph.layout(1e9, nullptr);
      paragraph.getMinIntrinsicWidth();
      paragraph.prepareLineInk();
    } else {
      paragraph.getMaxIntrinsicWidth();
      if (width) paragraph.prepareWidth(*width);
    }
  };
  using Work = std::span<const Shape>;
  const auto run = [](const void* input) {
    // release the icu iterator before the job completes.
    std::unique_ptr<SkBreakIterator> iterator;
    for (const auto& shape : *static_cast<const Work*>(input)) {
      shape.paragraph->prepareLayout(shape.key.tokens, iterator);
      shape.paragraph->shareWidths();
      prepare(*shape.paragraph, shape.unwrapped, shape.width);
    }
  };
  if (!entries_) entries_ = std::make_unique<Entries>();
  entries_->synchronize(fontGeneration);
  std::vector<Shape> shapes;
  // the producer supplies at most capacity inputs, so dispatched ranges stay stable.
  shapes.reserve(capacity);
  std::unordered_multimap<size_t, size_t> seen;
  seen.reserve(capacity);
  std::deque<Work> chunks;
  peach_jobs::TaskGroup jobs;
  const size_t grain = std::clamp<size_t>(capacity / 8, 4, 32);
  for (CoreTextPreparation entry; next(entry);) {
    auto* paragraph = static_cast<CoreTextInlineParagraph*>(entry.paragraph);
    const auto hash = paragraph->preparationHash();
    const auto [first, end] = seen.equal_range(hash);
    const auto match = std::find_if(first, end, [&](const auto& index) {
      return paragraph->samePreparation(shapes[index.second].key);
    });
    if (match != end) {
      shapes[match->second].same.push_back(entry);
      continue;
    }
    seen.emplace(hash, shapes.size());
    shapes.push_back({paragraph, entry.unwrapped, entry.width, {}, hash,
                      paragraph->takePreparationKey(), entry.workerGroup});
    if (!ownerWork && shapes.size() % grain == 0) {
      chunks.emplace_back(shapes.data() + shapes.size() - grain, grain);
      jobs.run(&chunks.back(), run);
    }
  }
  if (ownerWork) {
    // every other core shapes while the owner does its own work, then the owner joins them
    const auto lanes = static_cast<size_t>(std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1));
    struct Drain {
      const std::vector<Shape>& shapes;
      size_t grain;
      void (*run)(const void*);
      mutable std::atomic<size_t> index{0};
    } work{shapes, grain, run};
    const auto drain = [](const void* input) {
      const auto& work = *static_cast<const Drain*>(input);
      for (size_t first = work.index.fetch_add(work.grain, std::memory_order_relaxed); first < work.shapes.size();
           first = work.index.fetch_add(work.grain, std::memory_order_relaxed)) {
        const Work chunk(work.shapes.data() + first, std::min(work.grain, work.shapes.size() - first));
        work.run(&chunk);
      }
    };
    for (size_t lane = 0; lane < lanes; ++lane) jobs.run(&work, drain);
    ownerWork();
    drain(&work);
    jobs.wait();
  } else {
    const auto tail = Work(shapes).last(shapes.size() % grain);
    run(&tail);
    jobs.wait();
  }
  peach_jobs::parallel_for(shapes.size(), 16, [&](size_t first, size_t last) {
    for (size_t i = first; i < last; ++i) {
      const auto& shape = shapes[i];
      for (const auto& request : shape.same) {
        auto& paragraph = static_cast<CoreTextInlineParagraph&>(*request.paragraph);
        paragraph.takePreparation(*shape.paragraph);
        if (request.unwrapped != shape.unwrapped || request.width != shape.width)
          prepare(paragraph, request.unwrapped, request.width);
      }
      if (independent) {
        shape.paragraph->detachLayoutForWorker(true);
        for (const auto& request : shape.same)
          request.paragraph->detachLayoutForWorker(request.workerGroup == shape.workerGroup);
      }
    }
  });
  for (auto& shape : shapes) {
    auto saved = shape.paragraph->copyForLayout();
    static_cast<CoreTextInlineParagraph&>(*saved).takePreparation(*shape.paragraph);
    if (independent) saved->detachLayoutForWorker();
    entries_->shapes.insert_or_update(shape.hash,
        Entries::Cached{std::move(shape.key), std::move(saved)});
  }
}

}  // namespace peach_inline
