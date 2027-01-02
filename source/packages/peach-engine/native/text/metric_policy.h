#pragma once

// the text metric policy: how each platform's text stack turns a laid-out
// paragraph and a font size into the box, line height and pixel grid its host
// reports. every rule here is what that stack does on device; the engine's
// measure, paint and selection paths read these and keep no copy.

#include <algorithm>
#include <cmath>
#include <limits>

namespace peach_text {

// how a measured text box width reaches its pixel grid. the values are the
// recipe's width policy lanes, mirrored by src/engine/native-layout.ts.
enum class WidthPolicy : int {
  // a uikit label's used rect, pixel ceiled
  kCeil = 0,
  // fabric's text layout manager keeps the offered width once a line soft-wraps
  kFabric = 1,
  // paper and swiftui wrap to their widest line, trailing whitespace included
  kWidestLine = 2,
  // android widths are whole physical pixels
  kAndroid = 3,
  // react native reports the width assigned to its android text layout
  kAndroidLayoutWidth = 4,
};

enum class HeightPolicy : int {
  // the raw box plus the renderer's epsilon, pixel ceiled
  kCeil = 0,
  // android's paint line boxes are whole physical pixels, rounded
  kAndroidSystem = 1,
  // android text in an app face keeps its raw arithmetic
  kRaw = 2,
};

// Math.round: the nearer integer, the positive neighbour at ties
inline double jsRound(double value) {
  const double lower = std::floor(value);
  return value - lower < 0.5 ? lower : lower + 1;
}

// android ceils dp-to-px products to whole pixels. absorb the float error a
// multiply can leave just above an exact pixel so it does not gain a pixel.
inline double ceilPhysicalPixels(double pixels) {
  return std::ceil(pixels - std::numeric_limits<double>::epsilon() * std::max(1.0, std::abs(pixels)));
}

// android layout widths are integer physical pixels, not integer dp. skparagraph
// returns float32 dp: recognize the exact round trip of a whole pixel before
// ceiling so 213px -> 81.1428604dp cannot become 214px.
inline double roundWidth(double raw, double pixel, double epsilon, WidthPolicy policy) {
  if (policy == WidthPolicy::kAndroid || policy == WidthPolicy::kAndroidLayoutWidth) {
    const double physical = raw / pixel;
    const double nearest = jsRound(physical);
    return (raw == static_cast<double>(static_cast<float>(nearest * pixel)) ? nearest
        : std::ceil(physical)) * pixel;
  }
  return std::ceil((raw + epsilon) / pixel) * pixel;
}

// skparagraph adds float strut halves. an exact height can come back one ulp taller.
inline double swiftTextHeight(double height) {
  return std::nextafter(static_cast<float>(height), 0.0f);
}

// swiftui fits glyphs to the fractional proposal, then reports the box in whole pixels.
// a proposal of whole pixels less a float32 width lands just above them and gains none.
inline double swiftTextWidth(double measured, double proposal, double scale) {
  if (measured <= proposal) return measured;
  return std::min(measured, roundWidth(proposal, 1 / scale, -1e-4, WidthPolicy::kCeil));
}

// fabric rounds the raw textkit box after adding its native 0.001pt epsilon.
// yoga then rounds text node positions and containing views to the pixel grid.
inline double roundHeight(double raw, double pixel, double epsilon, HeightPolicy policy) {
  switch (policy) {
    case HeightPolicy::kAndroidSystem: return jsRound(raw / pixel) * pixel;
    case HeightPolicy::kRaw: return raw;
    case HeightPolicy::kCeil: break;
  }
  return std::ceil((raw + epsilon) / pixel) * pixel;
}

// paper's RCTTextShadowView ceils its measured size to the display grid within
// the proposal, then yoga sees it with the 0.001pt slack RCTCeilPixelValue adds
inline double paperExtent(double measured, double scale, double limit) {
  return std::min(std::ceil(measured * scale) / scale, limit) + 0.001;
}

// ParagraphShadowNode::getContentWithMeasuredAttachments adds 0.01pt before
// ceiling every nonzero fabric attachment to the display grid
inline double fabricAttachmentExtent(double extent, double scale) {
  return ceilPhysicalPixels((extent + 0.01) * scale) / scale;
}

enum class AndroidTextSize : int {
  // react native text attributes ceil the effective size to whole pixels
  kTextAttributes = 0,
  // compose and TextView.setTextSize keep fractional pixels
  kFractional = 1,
  // a text appearance reads a rounded dimension
  kDimension = 2,
};

inline double androidFontSize(double fontSize, double ratio, AndroidTextSize size, double scale) {
  const double scaled = fontSize * ratio;
  if (size == AndroidTextSize::kFractional) return scaled;
  const double pixels = scaled * scale;
  return (size == AndroidTextSize::kDimension ? std::floor(pixels + 0.5)
      : ceilPhysicalPixels(pixels)) / scale;
}

// react native 0.83 fabric's ios text layout manager clamps every scaled
// attributed-string font run to these shared bounds before testing the fit.
// see RCTTextLayoutManager.mm and NSTextStorage+FontScaling.m.
inline double iosFittedFontSize(double fontSize, double ratio) {
  return std::max(4.0, std::min(fontSize * ratio, 96.0));
}

// an explicit android line height is a whole number of physical pixels
inline double androidLineHeight(double lineHeight, double scale) {
  return ceilPhysicalPixels(lineHeight * scale) / scale;
}

struct AndroidLineMetrics {
  double ascent;
  double descent;
  double height;
  double paddingTop;
  double paddingBottom;
};

// paint metrics are in physical pixels. StaticLayout uses the outer bounds
// for the first and last lines unless an explicit line-height span sets them.
inline AndroidLineMetrics androidLineMetrics(double ascent, double descent, double top,
    double bottom, double pixel, double lineHeight, bool includeFontPadding) {
  ascent = -jsRound(-ascent);
  descent = jsRound(descent);
  double paddingTop = 0;
  double paddingBottom = 0;
  if (!std::isnan(lineHeight)) {
    const double leading = ceilPhysicalPixels(lineHeight / pixel) - ascent - descent;
    ascent += std::ceil(leading / 2);
    descent += std::floor(leading / 2);
  } else if (includeFontPadding) {
    paddingTop = std::ceil(top) - ascent;
    paddingBottom = std::ceil(bottom) - descent;
  }
  return {ascent * pixel, descent * pixel, (ascent + descent) * pixel, paddingTop * pixel,
      paddingBottom * pixel};
}

// api 37 roboto hhea ascent/descent and head bounding box
inline AndroidLineMetrics androidSystemMetrics(double fontPixels, double pixel,
    double lineHeight, bool includeFontPadding) {
  return androidLineMetrics((fontPixels * 1900) / 2048, (fontPixels * 500) / 2048,
      (fontPixels * 2163) / 2048, (fontPixels * 555) / 2048, pixel, lineHeight,
      includeFontPadding);
}

// ios system text without an explicit line height: the extra height per wrapped
// line, and the trim taken from the whole paragraph
inline double iosSystemLineHeightAdjustment(double fontSize) {
  return fontSize <= 14 ? 2 : 0;
}

inline double iosSystemMeasuredHeightTrim(double fontSize, double pixel) {
  return fontSize > 20 && fontSize <= 28 ? pixel * 2 : 0;
}

// UIFont.systemFont(ofSize:weight:).lineHeight is SF Pro's own hhea box,
// ascender 1950 plus descender 494 over 2048 units with no line gap, at every
// size and weight: RAN on the iOS 27.0 simulator from 11 to 36pt and weights
// 400 to 900, where TextKit's used rect for one line equals it exactly
inline double iosSystemLineHeight(double fontSize) {
  return fontSize * ((1950.0 + 494.0) / 2048.0);
}

// UIFont.lineHeight excludes the face's leading. coretext scales each metric by
// pointSize / unitsPerEm before subtracting, and textkit keeps the double it
// gets: a 24pt face of 1000 units with ascender 850 and descender -150 is
// 24.000000000000004 tall (ios 27, iphone 16), which the pixel-grid ceiling then
// turns into 24.33.
inline double iosNaturalLineHeight(double ascender, double descender, double unitsPerEm,
    double fontSize) {
  const double scale = fontSize / unitsPerEm;
  return ascender * scale - descender * scale;
}

// sf pro's hhea box in font units: the system face's metrics before its bytes load
constexpr double kSystemAscender = 1950;
constexpr double kSystemDescender = -494;
constexpr double kSystemUnitsPerEm = 2048;

struct EmojiMetrics {
  double ascent;
  double descent;
};

// coretext's two color-emoji cascades have different vertical metrics. the
// named face changes ascent at 16 and 24pt; both faces have zero leading.
inline EmojiMetrics iosEmojiMetrics(double fontSize, bool systemFont) {
  if (systemFont) return {fontSize * 0.9525, fontSize * 0.24125};
  const double ascent = fontSize <= 16  ? fontSize * 1.25
                        : fontSize < 24 ? 12 + fontSize / 2
                                        : fontSize + 0.0001;
  return {ascent, ascent * 0.3125};
}

// react native disables textkit font leading; UIFont.lineHeight is the
// ascender minus the descender, leading a separate font metric. returns how far
// the paragraph's first baseline moves from where skia laid it.
inline double customFontBaselineOffset(double ascenderUnits, double descenderUnits,
    double unitsPerEm, double fontSize, bool hasLineHeight, double lineHeight,
    double skiaBaseline, double runAscenderRise) {
  const double scale = fontSize / unitsPerEm;
  const double ascender = ascenderUnits * scale;
  const double descender = descenderUnits * scale;
  const double target = hasLineHeight && lineHeight > 0
                            ? (lineHeight + ascender + descender) / 2
                            : ascender + (std::isnan(runAscenderRise) ? 0 : runAscenderRise);
  return target - skiaBaseline;
}

// mirrored by IOS_BASELINE in src/engine/text-metric-policy.ts; NaN is absent
enum IosBaselineFlag : unsigned {
  kUikitLabel = 1u << 0,
  kSwiftUIText = 1u << 1,
  kCoreTextLine = 1u << 2,
  kUikitLabelCenteredShrink = 1u << 4,
  kTextKitLeadingAbove = 1u << 5,
  kExplicitLineHeight = 1u << 6,
  kFirstLineHasEmoji = 1u << 7,
  kSystemFont = 1u << 8,
  kMinimumScaleFactor = 1u << 9,
  kStyleLineAscent = 1u << 10,
  kStyleLineHeight = 1u << 11,
};

struct IosBaselineInputs {
  double flags;
  double fontSize;
  double firstLineBaseline;
  double lineCount;
  double firstLineAscender;
  double paragraphLeading;
  double paragraphLineHeight;
  double firstFragmentY;
  double textFontScale;
  double contentHeight;
  double deviceScale;
  double styleLineAscent;
  double styleLineHeight;
  double ascender;
  double descender;
  double unitsPerEm;
  double styleAscender;
  double styleDescender;
  double styleUnitsPerEm;
  double naturalLineHeight;
  double paragraphGaps;
  // how far a label's images reach over the first line's ascent, and how much
  // they grow all of its lines
  double attachmentRise;
  double attachmentGrowth;
  // from a label's first baseline to its last
  double lineSpread;
};

inline bool hasFlag(const IosBaselineInputs& input, IosBaselineFlag flag) {
  return (static_cast<unsigned>(input.flags) & flag) != 0;
}

// a lineHeight below the font's natural height compresses the strut: textkit
// leaves the descender at the box bottom
inline double iosCompressedTextKitBaseline(const IosBaselineInputs& input) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double lineHeight = input.paragraphLineHeight;
  if (hasFlag(input, kSwiftUIText) || hasFlag(input, kUikitLabel) ||
      hasFlag(input, kCoreTextLine) || !hasFlag(input, kStyleLineHeight) ||
      std::isnan(lineHeight) || lineHeight <= 0)
    return nan;
  const bool system = hasFlag(input, kSystemFont);
  if (!system && std::isnan(input.styleUnitsPerEm)) return nan;
  const double scale = input.fontSize / (system ? kSystemUnitsPerEm : input.styleUnitsPerEm);
  const double ascender = system ? kSystemAscender : input.styleAscender;
  const double descender = system ? kSystemDescender : input.styleDescender;
  const bool emoji = hasFlag(input, kFirstLineHasEmoji);
  const EmojiMetrics emojiMetrics = emoji ? iosEmojiMetrics(input.fontSize, system) : EmojiMetrics{0, 0};
  const double ascent = std::max(ascender * scale, emojiMetrics.ascent);
  const double descent = std::max(-descender * scale, emojiMetrics.descent);
  if (lineHeight >= ascent + descent) return nan;
  return lineHeight - descent;
}

// uitextfield centers its font's natural-height line box in the content rect,
// snapped to the device pixel, and puts the whole of any lineHeight above or
// below that over the glyphs: the first baseline from the content top (ios 27
// oracle, iphone 16, TextFieldLineCase)
inline double iosFieldLineBaseline(double fontSize, double lineHeight, double contentHeight,
                                   double deviceScale) {
  const double scale = fontSize / kSystemUnitsPerEm;
  const double natural = (kSystemAscender - kSystemDescender) * scale;
  const double top = std::round((contentHeight - natural) / 2 * deviceScale);
  return std::round(top + (lineHeight + kSystemDescender * scale) * deviceScale) / deviceScale;
}

// the ios paint offset that moves a laid-out paragraph's first baseline to
// where the platform draws it, or NaN when the paragraph keeps its own
inline double iosParagraphBaselineOffset(const IosBaselineInputs& input) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double fontSize = input.fontSize;
  const double firstLineBaseline = input.firstLineBaseline;
  const double leading = input.paragraphLeading;
  const double deviceScale = input.deviceScale;
  const double lineHeight = input.paragraphLineHeight;
  const bool hasMetrics = !std::isnan(input.unitsPerEm);
  const bool system = hasFlag(input, kSystemFont);
  const bool uikitLabel = hasFlag(input, kUikitLabel);
  const bool lines = input.lineCount > 0;
  double offset = nan;
  const double lineAscent = hasFlag(input, kStyleLineAscent) ? input.styleLineAscent
                            : uikitLabel && hasMetrics ? (input.ascender * fontSize) / input.unitsPerEm
                                                       : nan;
  const double compressedBaseline = iosCompressedTextKitBaseline(input);
  if (!std::isnan(lineAscent) && lines) {
    // a named style's first baseline sits its font's ascender below the line
    // top, snapped to the device pixel (ios 27 oracle, iphone 17 pro), not
    // centered in the line height. skia's strut reports a wrapped line one's
    // baseline half its positive leading below the glyphs it draws, so that
    // half is added back. a compressed strut includes its negative half
    // leading in the reported baseline.
    const double fittedAscent = (!std::isnan(input.textFontScale) && hasFlag(input, kMinimumScaleFactor)
                                     ? lineAscent * input.textFontScale
                                     : lineAscent) + input.attachmentRise;
    const double naturalLineHeight = uikitLabel ? input.naturalLineHeight : nan;
    const double labelLineHeight =
        std::isnan(naturalLineHeight) ? nan
        : hasFlag(input, kExplicitLineHeight) && !std::isnan(lineHeight) && lineHeight > 0
            ? std::min(naturalLineHeight, lineHeight)
            : naturalLineHeight;
    const double naturalLabelHeight =
        std::isnan(labelLineHeight) ? nan
                                    : labelLineHeight * input.lineCount + leading * (input.lineCount - 1) +
                                          input.paragraphGaps + input.attachmentGrowth;
    const double clippedAscent = !std::isnan(naturalLineHeight) && !std::isnan(labelLineHeight)
                                     ? naturalLineHeight - labelLineHeight
                                     : 0;
    const bool centeredShrink = hasFlag(input, kUikitLabelCenteredShrink);
    const double labelLeading =
        std::isnan(naturalLabelHeight) ? 0
        : centeredShrink
            // a shrunk multi-line label draws from the top of its ceil-snapped rect
            ? (input.lineCount > 1
                   ? 0
                   : std::ceil(((input.contentHeight - naturalLabelHeight) / 2) * deviceScale - 1e-6) /
                         deviceScale)
            : jsRound(((input.contentHeight - naturalLabelHeight) / 2) * deviceScale) / deviceScale;
    // a label's last line stands on the nearest pixel, and each line above it on
    // the pixel its distance reaches, which the painter's ceiling gives (ios 27,
    // CR-da2bbfa7). paragraph gaps and set line heights are unmeasured there.
    const double spread =
        centeredShrink || input.paragraphGaps != 0 || hasFlag(input, kExplicitLineHeight)
            ? 0 : input.lineSpread;
    offset = labelLeading +
             (centeredShrink ? std::ceil((fittedAscent - clippedAscent) * deviceScale - 1e-6) / deviceScale
                             : jsRound((fittedAscent - clippedAscent + spread) * deviceScale) / deviceScale) -
             spread - firstLineBaseline + std::max(0.0, leading) / 2;
  } else if (!std::isnan(compressedBaseline) && lines) {
    offset = compressedBaseline - firstLineBaseline;
  } else if (hasFlag(input, kFirstLineHasEmoji) && !hasFlag(input, kExplicitLineHeight) &&
             !hasFlag(input, kSwiftUIText) && !uikitLabel && !hasFlag(input, kCoreTextLine) && lines) {
    // textkit's natural baseline includes the fallback's ascent. even the
    // system cascade's small difference crosses device-pixel ceil boundaries.
    if (system || hasMetrics) {
      const double ascender = system ? kSystemAscender : input.ascender;
      const double unitsPerEm = system ? kSystemUnitsPerEm : input.unitsPerEm;
      offset = std::max((ascender * fontSize) / unitsPerEm, iosEmojiMetrics(fontSize, system).ascent) -
               firstLineBaseline;
    }
  } else if (hasFlag(input, kSwiftUIText) && lines) {
    // swiftui snaps the first local baseline, its font's ascent, before view
    // transforms, and ceilings each later line from it: the strut reports line
    // one a whole positive leading below that ascent and paints it half a
    // leading above the report (ios 27 oracle, iphone 17 pro: a 17pt custom
    // size under lineSpacing(1.2) wraps 65, 129 and 194 device pixels below
    // its first baseline).
    const double leadingAbove = std::max(0.0, leading);
    // FreeType can select OS/2 typo metrics even when Core Text uses hhea.
    const double ascent = hasMetrics && !system && !hasFlag(input, kExplicitLineHeight) &&
                          !std::isnan(input.firstLineAscender)
        ? input.ascender * fontSize / input.unitsPerEm + input.firstLineAscender
        : firstLineBaseline - leadingAbove;
    offset = jsRound(ascent * deviceScale) / deviceScale - firstLineBaseline +
             leadingAbove / 2 - std::min(0.0, leading) / 2;
  } else if (hasMetrics && lines) {
    offset = customFontBaselineOffset(input.ascender, input.descender, input.unitsPerEm, fontSize,
        hasFlag(input, kStyleLineHeight), input.styleLineHeight,
        firstLineBaseline - input.firstFragmentY, input.firstLineAscender);
  }
  if (hasFlag(input, kTextKitLeadingAbove) && !hasFlag(input, kStyleLineAscent) &&
      hasFlag(input, kExplicitLineHeight) && !std::isnan(lineHeight)) {
    // uitextview and its placeholder leave the extra line height above the
    // glyphs, unless the style pins the first baseline itself; react native
    // text paragraphs center it. each line keeps its own run height, so a
    // taller later run adds nothing above line one.
    const double naturalLineHeight = input.naturalLineHeight;
    const bool labelMetrics = hasMetrics || system;
    if (!std::isnan(naturalLineHeight) && lineHeight > naturalLineHeight) {
      const double extra = lineHeight - naturalLineHeight;
      // the placeholder uilabel puts the whole excess over the font's
      // pixel-ceiled natural line above its rounded ascender (ios 27.1: 14pt
      // in a 20pt line draws at 16 1/3pt, a device pixel above the value)
      const double ascender = hasMetrics ? input.ascender : kSystemAscender;
      const double unitsPerEm = hasMetrics ? input.unitsPerEm : kSystemUnitsPerEm;
      offset = uikitLabel && labelMetrics && lines
                   ? lineHeight - std::ceil(naturalLineHeight * deviceScale - 1e-6) / deviceScale +
                         jsRound(((ascender * fontSize) / unitsPerEm) * deviceScale) / deviceScale -
                         firstLineBaseline + std::max(0.0, leading) / 2
                   : (std::isnan(offset) ? -leading / 2 : offset) + extra / 2;
    }
  } else if (system && lines && hasFlag(input, kExplicitLineHeight) && !uikitLabel &&
           !hasFlag(input, kSwiftUIText) && !hasFlag(input, kCoreTextLine) &&
           !hasFlag(input, kStyleLineAscent) &&
           lineHeight > input.naturalLineHeight) {
    if (input.naturalLineHeight == iosSystemLineHeight(fontSize)) {
      return customFontBaselineOffset(kSystemAscender, kSystemDescender, kSystemUnitsPerEm,
          fontSize, true, lineHeight, firstLineBaseline - input.firstFragmentY,
          input.firstLineAscender) + std::max(0.0, leading) / 2;
    }
    // a taller participating face sets the line's natural height.
    const double extra = lineHeight - input.naturalLineHeight;
    offset = (std::isnan(offset) ? -leading / 2 : offset) - extra / 2;
  }
  return offset;
}

struct TextGuides {
  double firstTextLineCenter;
  double firstTextBaseline;
  double lastTextBaseline;
};

// the input baselines are the measured paragraph's, which spaces lines without
// a strut leading; the paint paragraph's strut reports line one's baseline a
// whole positive leading lower and draws its glyphs half of it above that
inline TextGuides iosTextGuides(const IosBaselineInputs& input, double capHeight, double lastLineBaseline) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  if (input.lineCount == 0) return {nan, nan, nan};
  const double strutLeading = std::max(0.0, input.paragraphLeading);
  IosBaselineInputs painted = input;
  painted.firstLineBaseline = input.firstLineBaseline + strutLeading;
  const double offset = iosParagraphBaselineOffset(painted);
  const double center = (std::isnan(offset) ? -input.paragraphLeading / 2 : offset) +
                        input.firstLineBaseline + strutLeading / 2 - capHeight / 2;
  const double firstTextBaseline = center + capHeight / 2;
  const double last = firstTextBaseline + lastLineBaseline - input.firstLineBaseline;
  return {center, firstTextBaseline, hasFlag(input, kSwiftUIText)
      ? std::ceil(last * input.deviceScale - 1e-6) / input.deviceScale : last};
}

}  // namespace peach_text
