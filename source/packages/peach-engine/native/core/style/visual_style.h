#ifndef PEACH_CORE_STYLE_VISUAL_STYLE_H_
#define PEACH_CORE_STYLE_VISUAL_STYLE_H_

#include "peach_core_closure_fields.h"
#include "style_fields.h"

#include <stddef.h>
#include <stdint.h>
#include <iterator>
#include <string_view>

struct peach_style_entry;
namespace peach_paint { struct PaintStyleFacts; }

namespace peach_style_store {

struct DerivedStyleRecords;

inline constexpr uint32_t kBoxDecorationBreak = field("boxDecorationBreak");
inline constexpr const char* kDecorationBreakNames[] = {"slice", "clone"};
inline constexpr int kDecorationClone = 1;
inline constexpr int kObjectFitNone = 4;
inline constexpr int kUIKitBlendSourceAtop = PEACH_ENUM_mixBlendMode_COUNT;
inline constexpr std::string_view kUIKitBlendNames[] = {
    "source-atop", "clear", "copy", "source-in", "source-out",
    "destination-over", "destination-in", "destination-atop", "xor"};
inline constexpr int kUIKitBlendCount = kUIKitBlendSourceAtop + std::size(kUIKitBlendNames);

inline int resizeModeForObjectFit(int objectFit, int noneMode) {
  constexpr int modes[] = {1, 0, 2, 1};
  return objectFit >= 0 && objectFit < kObjectFitNone ? modes[objectFit] : noneMode;
}

// boxSizing, objectFit, resizeMode, pointerEvents, mixBlendMode, isolation,
// backfaceVisibility, userInterfaceStyle, the outline fields, and color, which
// an outline without its own color takes
bool visualStyleOwns(uint32_t field);
int visualStyleOrdinal(uint32_t field, std::string_view value);
bool stageVisualStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags = 0);
bool visualStyleValid(const peach_style_entry& entry);
void visualStyleSet(DerivedStyleRecords* styles, const peach_style_entry& entry);
// the slot's own color in a scheme; false when it sets none
bool visualColor(int slot, bool dark, float rgba[4]);
const float* visualTintColor(int slot, bool dark);
int visualPointerEvents(int slot);
int visualObjectFit(int slot);
int visualObjectFitMode(int slot);
bool visualPixelatedImages(int slot);
bool clonesDecoration(int slot);
int visualBoxSizing(int slot);
int visualResizeMode(int slot);
int visualDisplay(int slot);
#ifdef PEACH_NO_CSS_CASCADE
inline constexpr int visualVisibility(int) { return 0; }
#else
int visualVisibility(int slot);
#endif
// 0 inherits, 1 pins light, 2 pins dark
int visualInterfaceStyle(int slot);

struct DamageOutsets;
void visualDamageOutsets(int slot, DamageOutsets& outsets);

}  // namespace peach_style_store

#endif
