#ifndef PEACH_CORE_STYLE_BACKDROP_STYLE_H_
#define PEACH_CORE_STYLE_BACKDROP_STYLE_H_

#include <stddef.h>
#include <stdint.h>
#include <array>

struct peach_style_entry;
namespace peach_paint { struct PaintStyleFacts; }

namespace peach_style_store {

constexpr double kQuarterBackdropResolution = 0.25;
constexpr double kAdaptivePlusVibrancy = 4;

struct BackdropRecord {
  double sigma = 0;
  bool quarterResolution = false;
  bool filter = false, variableMaterial = false, matrix = false, plus = false;
  int legacy = 0, plusColors = 0, warp = 0;
  bool warpReadsBackdrop() const { return warp == 2; }
  std::array<double, 16> vibrancyColors = {};
  std::array<float, 7> plusUniforms(bool dark) const {
    const int i = dark ? 4 : 0;
    const auto& c = vibrancyColors;
    // the glass grabber changes polarity between gray 125 and 126 in both appearances.
    const bool darker = !(plusColors & 2) || (plusColors == 3 && !dark);
    const float split = plusColors == kAdaptivePlusVibrancy ? 125.5f / 255 : darker ? -1.f : 2.f;
    return {static_cast<float>(c[i]), static_cast<float>(c[i + 1]), static_cast<float>(c[i + 2]),
            static_cast<float>(c[i + 8]), static_cast<float>(c[i + 9]), static_cast<float>(c[i + 10]),
            split};
  }
  // a CAColorMatrix's r, g and b rows (four weights and a bias each); the
  // blender keeps the backdrop's alpha, so a style's alpha row is not read
  std::array<double, 15> colorMatrix = {};
  std::array<double, 4> matrixCoverage = {0, 0, 0, 1};
};
const BackdropRecord& backdropRecord(int slot);
bool backdropStyleReads(int backdropSlot, int effectSlot, int flags);

bool backdropStyleOwns(uint32_t field);
bool backdropStyleValid(const peach_style_entry& entry);
void backdropStyleSet(int slot, const peach_style_entry& entry);
uint32_t stageBackdropStyle(int slot, const peach_paint::PaintStyleFacts& style, bool initial = false);
void ensureBackdropCapacity(size_t capacity);
void retireBackdropSlot(int slot);
void backdropTopologyChanged();
// a paint style that gained or lost its backdrop filter
void backdropPaintChanged(int slot);
bool backdropSubtreeReads(int slot);
// the backdropFilter blur sigma, 0 without one
double backdropSigma(int slot);
bool backdropFilterPresent(int slot);

}  // namespace peach_style_store

#endif
