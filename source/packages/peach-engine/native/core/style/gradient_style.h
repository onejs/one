#ifndef PEACH_CORE_STYLE_GRADIENT_STYLE_H_
#define PEACH_CORE_STYLE_GRADIENT_STYLE_H_

#include "style_fields.h"
#include "image_intrinsic_size.h"

#include <stddef.h>
#include <stdint.h>
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

struct peach_style_entry;
enum class SkBlendMode;
namespace peach_gradient { struct Background; struct Mask; }
namespace peach_paint { struct PaintStyleFacts; struct PaintValue; }

namespace peach_style_store {

struct GradientPaint;
inline thread_local uint64_t perceptualRamps = 0;
std::array<double, 4> gradientLinearPoints(const GradientPaint& style, double width, double height);
std::array<double, 4> gradientRadialGeometry(const GradientPaint& style, double width, double height);
bool gradientUsesTileStops(int slot, size_t layer);
GradientPaint gradientPaintForTile(int slot, bool dark, size_t layer, double width, double height, bool mask = false);
GradientPaint gradientImagePaint(std::string_view css, double width, double height);
std::optional<SkBlendMode> backgroundBlendMode(std::string_view keyword);
std::span<const SkBlendMode> backgroundBlendModes(int slot);
struct BackgroundPositionComponent {
  double points = 0, percent = 0, negativePercent = 0;
  bool operator==(const BackgroundPositionComponent&) const = default;
};
std::optional<BackgroundPositionComponent> parseBackgroundPositionComponent(std::string_view);
enum class MaskMode : uint8_t { MatchSource, Luminance, Alpha };
struct GradientMaskOptions {
  uint8_t origin = 0, clip = 0;
  MaskMode mode = MaskMode::MatchSource;
  uint8_t composite = 0;
};
size_t gradientMaskCount(int slot);
GradientMaskOptions gradientMaskOptions(int slot, size_t layer);
std::string_view gradientMaskImageUrl(int slot, size_t layer);
std::shared_ptr<peach_gradient::Mask>& gradientMaskPainter(int slot);

enum GradientLayerType {
  kGradLinear = 0,
  kGradRadial = 1,
  kGradSweep = 2,
  kGradMesh = 3,
};

enum GradientInterpolation {
  kGradInterpDefault = 0,
  kGradInterpOklab = 1,
  kGradInterpUnpremultiplied = 2,
  kGradInterpSwiftUIPerceptual = 3,
  kGradInterpGenericRGB = 4,
};

enum GradientCornerCode {
  kGradCornerNone = 0,
  kGradCornerTopLeft = 1,
  kGradCornerTopRight = 2,
  kGradCornerBottomRight = 3,
  kGradCornerBottomLeft = 4,
};

enum GradientLengthUnit {
  kGradUnitPx = 0,
  kGradUnitFraction = 1,
  kGradUnitPxFromEnd = 2,
};

inline double gradientCenterOffset(double value, int unit, double side) {
  if (unit == kGradUnitFraction) return value * side;
  if (unit == kGradUnitPxFromEnd) return side - value;
  return value;
}

enum RadialSizeKeyword {
  kRadialSizeNone = 0,
  kRadialClosestSide = 1,
  kRadialClosestCorner = 2,
  kRadialFarthestSide = 3,
  kRadialFarthestCorner = 4,
};

enum BgSizeKind {
  kBgSizeLength = 0,
  kBgSizeCover = 1,
  kBgSizeContain = 2,
};

enum BgRepeatKind {
  kBgRepeatRepeat = 0,
  kBgRepeatSpace = 1,
  kBgRepeatRound = 2,
  kBgRepeatNoRepeat = 3,
};

// experimental_backgroundImage, size, position and repeat: unset or the authored
// value as style_value.h float64s. core clients also send css text and lists
// of gradient strings, with text pairs for light and dark appearances
bool gradientHasAuthor(int slot);
bool gradientNeedsAuthor(int slot, int traits);
void gradientInvalidate(int slot);
void gradientDidAuthor(int slot, int traits, bool live);
int stageGradientStyle(int slot, const peach_paint::PaintStyleFacts& style, bool initial);
void appendGenericRGBGradient(std::vector<peach_style_entry>& entries,
                              const std::array<double, 4>& top, const std::array<double, 4>& bottom);
void appendAuthoredGradient(std::vector<peach_style_entry>& entries,
                            const peach_paint::PaintValue& source);
struct LinearGradientModel {
  double startX = 0, startY = 0, endX = 1, endY = 0;
  uint32_t count = 0;
  std::array<double, 16> locations{};
  std::array<float, 16 * 4> rgba{};
  bool operator==(const LinearGradientModel&) const = default;
};
std::optional<LinearGradientModel> parseLinearGradientModel(const peach_style_entry* entry, size_t count);
void appendLinearGradientStyle(std::vector<peach_style_entry>& entries,
                               const LinearGradientModel& model, const double* locations);
void presentLinearGradientLocations(int slot, const LinearGradientModel& model, const double* locations);
void retireGradientPresentation(int slot);
bool gradientStyleOwns(uint32_t field);
bool gradientStyleValid(const peach_style_entry* entry, size_t count);
void gradientStyleSet(int slot, const peach_style_entry* entry, size_t count);

void ensureGradientCapacity(size_t capacity);
void retireGradientSlot(int slot);

size_t gradientLayerCount(int slot);
std::string_view backgroundImageUrl(int slot, size_t layer);
uint64_t gradientRevision(int slot);
std::shared_ptr<peach_gradient::Background>& gradientPainter(int slot);
struct BackgroundImageBytes {
  std::span<const uint8_t> data;
  bool encoded = false;
  // set when the data is a drawn svg
  const ImageIntrinsicSize* svg = nullptr;
};
void publishBackgroundImages(int slot, std::span<const BackgroundImageBytes> images);
bool hasAnyBackgroundImages();
uint64_t backgroundImagesRevision(int slot);
std::span<const uint8_t> backgroundImagesBytes(int slot);
bool validBackgroundImages(std::span<const uint8_t> bytes);
void adoptBackgroundImages(int slot, std::span<const uint8_t> bytes);
bool gradientUsesPositionedBackground(int slot);
enum class BackgroundBox : uint8_t { Border, Padding, Content, Text, BorderArea, BorderAreaText };
inline bool backgroundClipsText(BackgroundBox box) {
  return box == BackgroundBox::Text || box == BackgroundBox::BorderAreaText;
}
inline bool backgroundClipsBorderArea(BackgroundBox box) {
  return box == BackgroundBox::BorderArea || box == BackgroundBox::BorderAreaText;
}
bool gradientHasBackgroundBoxes(int slot);
bool backgroundHasTextClip(int slot);
bool backgroundHasBorderAreaClip(int slot);
bool gradientNeedsContentInsets(int slot);
BackgroundBox backgroundClip(int slot, int layer = -1);
bool backgroundHasLocalAttachment(int slot);
std::span<const int> fixedBackgroundSlots();
bool backgroundSetScrollExtent(int slot, const std::array<double, 2>& extent);
struct BackgroundCanvas {
  double x, y, width, height;
  std::array<double, 4> border, content;
  bool operator==(const BackgroundCanvas&) const = default;
};
bool backgroundSetCanvas(int slot, std::optional<BackgroundCanvas>);
struct BackgroundScroll {
  double width = 0, height = 0, left = 0, top = 0;
  bool active() const { return width > 0 && height > 0; }
};
BackgroundScroll backgroundScroll(int slot, double width, double height, const double* offset);
struct BackgroundViewport {
  double left = 0, top = 0, width = 0, height = 0;
};
BackgroundViewport fixedBackgroundViewport(int slot, double width, double height);
const double* backgroundLayerClip(int slot, int layer, double width, double height,
                                  const double* border, const double* content,
                                  const BackgroundScroll& scroll, double* adjusted);
inline const double* backgroundBoxInsets(BackgroundBox box, const double* border,
                                         const double* content) {
  static constexpr double outer[4]{};
  return box == BackgroundBox::Content ? content : box == BackgroundBox::Padding ? border : outer;
}
inline std::array<double, 4> relativeBackgroundInsets(const double* insets, double width, double height) {
  return {insets[0] / height, insets[1] / width, insets[2] / height, insets[3] / width};
}
struct GradientTilePlan {
  double tileW = 0, tileH = 0, firstX = 0;
  int countX = 0;
  double stepX = 0, firstY = 0;
  int countY = 0;
  double stepY = 0;
};
bool gradientTilePlan(int slot, size_t layer, double x, double y, double w, double h,
                      double borderL, double borderT, double borderR, double borderB,
                      GradientTilePlan& out, bool mask = false,
                      double imageWidth = 0, double imageHeight = 0,
                      const ImageIntrinsicSize* vector = nullptr);
bool backgroundTilePlan(int slot, size_t layer, double x, double y, double w, double h,
                        const double* border, const double* content, GradientTilePlan& out,
                        double imageWidth = 0, double imageHeight = 0,
                        const BackgroundScroll& scroll = {}, const ImageIntrinsicSize* vector = nullptr,
                        const BackgroundViewport& viewport = {});

}  // namespace peach_style_store

#endif  // PEACH_CORE_STYLE_GRADIENT_STYLE_H_
