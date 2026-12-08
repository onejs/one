#ifndef PEACH_PAINT_INPUTS_H_
#define PEACH_PAINT_INPUTS_H_

#include <cstdint>
#include "paint_values.h"

namespace peach_paint {

// matches StyleFamily in native-style-store.ts
enum SampleFamily : uint32_t {
  kSampleVisual = 1,
  kSampleBorder = 2,
  kSampleShadow = 4,
  kSampleText = 8,
  kSampleBackdrop = 16,
  kSampleEffect = 32,
  kSampleTransform = 64,
  kSampleAll = 127,
};

// reads the committed style store and live animated scalars for `slot` and
// stages the requested derived style families directly in C++.
void samplePaintInputs(int slot, uint32_t families);

// resolves only transform and transformOrigin (including live/animated scalars)
// and stages them into peach_style_store through the native sampled path.
bool sampleTransformInput(int slot);

// refreshes live paint style inputs for `slot`; bit 0 = attributed paragraph,
// bit 1 = captured webview frame.
int samplePaintNodeInputs(int slot);

// reads the requested glass input fields (bits 0..4) directly from the slot's
// style store with live animated scalars resolved.
PaintValue samplePaintGlassInput(int slot, int fields);

}  // namespace peach_paint

extern "C" {
void peach_paint_sample_inputs(int slot, uint32_t families);
int peach_paint_sample_node_inputs(int slot);
}

#endif  // PEACH_PAINT_INPUTS_H_
