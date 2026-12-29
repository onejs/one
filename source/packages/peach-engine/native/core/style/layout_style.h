#ifndef PEACH_CORE_STYLE_LAYOUT_STYLE_H_
#define PEACH_CORE_STYLE_LAYOUT_STYLE_H_

#include <stddef.h>
#include <stdint.h>

#include "../../layout/swift_spacing.h"

#include <cmath>

#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

struct peach_style_entry;
namespace peach_paint { struct PaintStyleFacts; }

namespace peach_style_store {

struct DerivedStyleRecords;

// the authored layout facts native layout policy reads
// (src/engine/native-layout-style.ts): width, height and their bounds,
// flexBasis, flex and flexGrow, the margins and vertical paddings, gap,
// rowGap, flexDirection, position, alignSelf, alignItems, the platform frame
// flags and the swiftui layout `_swift`
bool stageLayoutStyle(int slot, const peach_paint::PaintStyleFacts& style,
                      std::span<const uint32_t> names);
bool layoutStyleOwns(uint32_t field);
bool layoutStyleValid(const peach_style_entry* entry, size_t length);
void layoutStyleSet(int slot, DerivedStyleRecords* styles, const peach_style_entry* entry, size_t length);

// an authored length: whether it is absent, a plain number, a string ending in
// %, or set to anything else (another string, an animated value). flex and
// flexGrow hold the number their animated value reads at the style write
struct LayoutLength {
  enum Kind { kAbsent = 0, kNumber = 1, kOther = 2, kPercentText = 3 };
  int kind = kAbsent;
  double value = 0;
  bool number() const { return kind == kNumber; }
};
LayoutLength layoutStyleLength(int slot, uint32_t field);
// the schema ordinal of flexDirection or position, or alignSelf's or
// alignItems' Alignment, -1 absent (alignment: undefined or null)
enum Alignment { kAlignAuto = 0, kAlignStretch = 1, kAlignFalsy = 2, kAlignOther = 3 };
int layoutStyleEnum(int slot, uint32_t field);
enum LayoutPolicy { kStretchText = 1, kSuppressScrollMinHeight = 2, kPropagateFill = 4 };
int layoutPolicy(int slot, int requested);
struct AdoptionFact {
  uint32_t field;
  int kind;
  double number;
  uint32_t text;
  bool liveNumber;
  double live;
  uint32_t family;
};
enum AdoptionFamily { kMarginFact = 1, kPaddingFact = 2, kBorderFact = 4, kMinFact = 8, kMaxFact = 16, kLayoutFact = 32, kDrivenFact = 64 };
const std::vector<AdoptionFact>& layoutAdoptionStyle(int slot);
void layoutStyleEdges(int slot, bool margin, bool rootIsRtl, double* out);
// whether the flag is authored true
bool layoutStyleFlag(int slot, uint32_t field);
int layoutFrameClass(int slot);
int layoutFrameRules(int slot);

struct SwiftMatch {
  std::string key;
  double x = 0.5, y = 0.5, progress = 1;
  bool source = true, position = true, size = true;
  bool operator==(const SwiftMatch&) const = default;
};

// a node's swiftui layout: its kind (0 leaves it to yoga), the parameter row
// entries it sets (native/layout/swift_layout.h Param), whether it is a host
// row, and its lazy grid tracks, seven values each, unless one has an alignment
// the grid does not lay out, which badAlignment names
struct SwiftStyle {
  std::shared_ptr<SwiftMatch> match;
  bool present = false;
  int kind = 0;
  std::vector<std::pair<uint8_t, float>> params;
  double frameWidth = NAN;
  double frameHeight = NAN;
  peach_swift::Padding padding;
  peach_swift::TextSpacing textSpacing;
  bool hostRow = false;
  bool tracks = false;
  bool badTrack = false;
  std::string badAlignment;
  std::vector<double> trackRows;
};
const SwiftStyle& layoutSwiftStyle(int slot);
SwiftStyle detachedSwiftStyle(std::span<const peach_style_entry> entries);

void retireLayoutSlot(int slot);
bool hasAnyLayoutSlot();
bool hasAnyAuthoredDirection();

}  // namespace peach_style_store

#endif
