#ifndef PEACH_COMPOSITE_GLASS_INPUT_H_
#define PEACH_COMPOSITE_GLASS_INPUT_H_

#include <array>

// the uikit glass material's packed input, as native/paint/glass_program.h writes it and both the
// walk's skia material (native/paint/glass_material.h) and the render thread's glass program
// (glass_program.h) draw it: the capture's origin in the backdrop image, its texel size in device
// pixels and tap offset, its size in texels; the material's rect and the layers' rect in canvas
// points; whether a tint layer draws; the uniform counts of the material (after its level rects
// and count), the tint shader and blender and the highlight shader and blender; then those
// uniforms in that order, the outer warp's and the interaction glow's
namespace peach_glass_input {

inline bool hasDistinctCorners(const double* v) {
    return v[15] != v[16] || v[16] != v[17] || v[17] != v[18];
}

// adaptive foreground lanes in the uikit material operation, outside the tint matrix
constexpr std::array kUIKitInkFields = {19, 20, 35, 36, 37, 38};
constexpr int kUIKitHasInk = 39;
constexpr int kUIKitCoveredFlattening = 50;
constexpr int kUIKitDisableShadow = 51;

constexpr int kInCapture = 0;
constexpr int kInLevel0Size = 4;
constexpr int kInMaterialRect = 6;
constexpr int kInLayerRect = 10;
constexpr int kInTint = 14;
constexpr int kInCounts = 15;
constexpr int kInOuterCount = 20;
constexpr int kInValues = 21;
constexpr int kInCapacity = 1024;
// whether the shape rounds each corner by its own radius: su then ends in the four radii
constexpr int kInShapeCorners = 1015;
constexpr int kInFieldGaussian = 1016;
constexpr int kInGrouped = 1017;
constexpr int kInGlowCount = 1018;
constexpr int kInShapeArrow = 1019;
constexpr int kInMotionSlot = 1020;
constexpr int kInMotionId = 1021;
constexpr int kInMotionTime = 1022;
constexpr int kInRenderDpr = 1023;

// pyramid levels the material samples
constexpr int kMaxLevels = 12;

// the levels a lookup of blur radius up to `radiusBound` reaches: lodOf's level and the one it
// blends toward
inline int sampledDepthFor(double radiusBound) {
    if (!(radiusBound > 0)) return 1;
    // outward allowance for the float sum/product and lod rounding.
    radiusBound *= 1 + 16 * 1.1920928955078125e-7;
    int depth = 2;
    for (double radius = 2; radius <= radiusBound && depth < kMaxLevels; radius *= 2) depth++;
    return depth;
}

}  // namespace peach_glass_input

#endif  // PEACH_COMPOSITE_GLASS_INPUT_H_
