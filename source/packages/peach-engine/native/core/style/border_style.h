#ifndef PEACH_CORE_STYLE_BORDER_STYLE_H_
#define PEACH_CORE_STYLE_BORDER_STYLE_H_

#include <stddef.h>

#include <stdint.h>
#include <array>
#include <optional>
#include <span>

struct peach_style_entry;
namespace peach_paint { struct PaintStyleFacts; }

namespace peach_style_store {

struct DerivedStyleRecords;

enum BorderOutputIndex {
  kOutRadiusTL = 0,
  kOutRadiusTR = 1,
  kOutRadiusBR = 2,
  kOutRadiusBL = 3,
  kOutWidthTop = 4,
  kOutWidthRight = 5,
  kOutWidthBottom = 6,
  kOutWidthLeft = 7,
  kOutYogaAll = 8,
  kOutYogaTop = 9,
  kOutYogaRight = 10,
  kOutYogaBottom = 11,
  kOutYogaLeft = 12,
  kOutStrokeCode = 13,
  kOutUniformColor = 14,
  kOutHasVisibleBorder = 15,
  kOutContinuousCorners = 16,
  kOutSquircle = 17,
  kOutSmoothing = 18,
  kOutHasNonZeroRadius = 19,
  kOutColorTopR = 20,
  kOutColorRightR = 24,
  kOutColorBottomR = 28,
  kOutColorLeftR = 32,
  kOutTopRawAlphaByte = 36,
  kOutIsUniformWidth = 37,
  kOutRawBorderRadius = 38,
  kOutBgAlphaByte = 39,
  kOutShadowPathState = 40,
};

// the border widths, radii, colors, borderStyle and borderCurve, plus the
// writingDirection that places start and end, the backgroundColor whose alpha
// decides a continuous shadow's path, and _squircle, _squircleSmoothing and
// _coreAnimationShadowPath
bool borderStyleOwns(uint32_t field);
bool borderStyleValid(const peach_style_entry* entries, size_t count);
void borderStyleSet(DerivedStyleRecords* styles, const peach_style_entry& entry);
// resolves the slot's edges, corners and side colors after its entries
void borderStyleResolve(DerivedStyleRecords* styles);
void presentBorderCorners(int slot, std::span<const peach_style_entry> entries);
void retireBorderPresentation(int slot);
bool stageBorderStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags = 0);
void yogaBorderWidths(int slot, double widths[5]);

struct CornerRadius {
  double width = 0, height = 0;
};
using CornerRadii = std::array<CornerRadius, 4>;
using CornerCurvatures = std::array<float, 4>;
std::optional<CornerRadii> cssCornerRadii(int slot, double width, double height, bool allowScalar);
bool cssHasCornerGeometry(int slot);
const CornerCurvatures* cssCornerCurvatures(int slot);


}  // namespace peach_style_store

#endif
