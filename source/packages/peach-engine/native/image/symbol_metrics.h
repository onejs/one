#ifndef PEACH_IMAGE_SYMBOL_METRICS_H_
#define PEACH_IMAGE_SYMBOL_METRICS_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// how a symbol UIImage packs, aligns and places at a point size and display
// scale. the catalog supplies each drawing's unrounded coreui metrics; every
// rounding below is uikit's, in the order it rounds

namespace peach_symbol_metrics {

// a drawing's catalog metrics: reference and base point sizes, the unrounded
// baseline offset and cap height at the base point size, the reference canvas
// size and the unrounded content bearings left, top, right, bottom
struct Drawing {
  double referencePointSize, basePointSize, baselineOffset, capHeight, canvasWidth,
      canvasHeight, insets[4];
};

// the packed cgimage in device pixels: its glyph scale, padding, size, and the
// baseline above its bottom and cap height, each rounded at the display scale
struct Packed {
  double glyphScale, insets[4], width, height, baseline, capHeight;
};
Packed pack(const Drawing& drawing, double pointSize, double scale);

// swiftui converts the canvas and each inset to points before adding them.
inline double packedExtentInPoints(double extent, double start, double end, double scale) {
  return (extent - start - end) / scale + start / scale + end / scale;
}

// a UIImage in points: size, alignment rect insets and the baseline above the
// bottom
struct Image {
  double width, height, top, left, bottom, right, baseline;
};
// a system symbol: the alignment rect runs from sf pro's rounded ascender to its
// rounded descender, widened by any negative bearing
Image systemImage(const Drawing& drawing, double pointSize, double scale);
std::optional<Image> systemCatalogImage(std::string_view name, unsigned symbolScale,
                                        unsigned weight, double pointSize, double scale);
// an app catalog symbol from its ink box and template layout. RAN iOS 27
// (uikit-custom-symbol, three glyphs at 10 to 64pt, 46 of 54 exact and the rest
// a pixel off at rounding edges): the ink snaps outward to pixels and each side
// bearing to the nearest pixel; 140/2048 of the point size pads the ink above
// and below, and the baseline sits that pad plus the ink's descent up
Image customImage(const double box[4], const double bearings[2], double descent,
                  double pointSize, double scale);

// where a symbol image view draws its packed image, in its root's viewBox units
enum class Fit { centered = 0, content = 1, bitmap = 2 };
struct Rect {
  Packed packed;
  double units, left, top, width, height;
  // the same rect without the UIImage padding
  double contentLeft, contentTop, contentWidth, contentHeight;
  // the glyph widened to fill its pixel-ceiled canvas, as uikit draws a symbol bitmap
  double stretchX = 1;
};
// centered packs the image in its measured box; content fits swiftui's
// continuous content canvas; bitmap fits uikit's pixel-ceiled cgimage
Rect imageRect(const Drawing& drawing, double pointSize, double scale, const double box[4],
               Fit fit);

// the rect's drawn origin under the root's viewBox transform (translate x, y,
// scale x, y). a control's resolved origin draws as given; a fitted image keeps
// its continuous origin; otherwise uikit rounds the bitmap origin to the
// nearest device pixel (_UIRoundToScale)
void drawOrigin(const Rect& rect, Fit fit, const double root[4], const double* origin,
                double scale, double out[2]);

// uikit centers a pixel-ceiled control glyph bitmap in its image box, its
// outline hugging the bitmap's left and bottom. the glyph is width by height
// device pixels; out is the outline's offset in points
void controlImageOffset(double width, double height, double scale, double out[2]);

// whether uikit draws an app symbol at its regular-medium glyph instead of the
// requested variant. RAN iOS 27: a set with only that glyph draws it at large
// regular (uikit-custom-symbol) and at a toolbar's large medium (NetNewsWire
// timeline, 17x25.33pt of ink, the 17pt regular-medium glyph). scale counts
// small, medium, large and weight ultraLight to black, both from 0
bool uikitDrawsDefaultVariant(int scale, int weight, bool singleGlyph);

// binary SF Symbol metrics table (packages/peachsim/src/sfSymbolMetricsContract.ts)
// plus app-registered custom symbol metrics, loaded once into native memory so
// every symbol size/alignment query answers natively without entering JS
class MetricsTable {
 public:
  bool load(const uint8_t* bytes, size_t byteLength);
  bool ready() const { return rowCount_ > 0; }
  void clearCustomSymbols();
  void registerCustomSymbol(std::string_view name, unsigned scaleIndex, unsigned weightIndex,
                            uint8_t partialKind, const double box[4], const double bearings[2],
                            double descent);
  bool lookupDrawing(std::string_view name, unsigned symbolScale, unsigned weight,
                     Drawing& out) const;
  // returns 1 when found, 0 when absent, -1 malformed scale/weight, -2 unmeasured custom variant
  int lookupImage(std::string_view name, unsigned symbolScale, unsigned weight, double pointSize,
                  double displayScale, Image& out) const;
  bool lookupSystemImage(std::string_view name, unsigned symbolScale, unsigned weight,
                         double pointSize, double displayScale, Image& out) const;

 private:
  struct CustomVariant {
    double box[4]{};
    double bearings[2]{};
    double descent = 0;
    bool present = false;
  };
  struct CustomSymbol {
    std::array<CustomVariant, 27> variants{};
    uint8_t partialKind = 0;  // 0 none/full, 1 single, 2 three
  };
  int32_t lookupRow(std::string_view name) const;
  std::vector<uint8_t> bytes_;
  std::vector<uint32_t> nameOffsets_;
  mutable std::unordered_map<std::string_view, int32_t> rowCache_;
  std::unordered_map<std::string, CustomSymbol> customSymbols_;
  uint32_t nameCount_ = 0;
  uint32_t rowCount_ = 0;
  size_t constantsOffset_ = 0;
  size_t indicesOffset_ = 0;
  size_t columnsOffset_ = 0;
};

}  // namespace peach_symbol_metrics

#endif
