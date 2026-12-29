#ifndef PEACH_COMPOSITE_LAYER_TYPES_H_
#define PEACH_COMPOSITE_LAYER_TYPES_H_

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "../animation/kernel.h"
#include "material_fields.h"

namespace peach_composite {

// a commit table: the epoch ms after which nothing its kernel drives moves, the kernel's words
// (kernel.h), then its layers, in device pixels. each layer is kLayerFields doubles followed by its
// bindings, kBindingFields each: a field the kernel drives and the instruction whose value drives
// it.
enum LayerField : int {
  kKind = 0,        // a LayerKind
  kTexture = 1,     // the backing's id
  kOpacity = 2,
  kTranslateX = 3,  // applied after the base matrix, in surface pixels
  kTranslateY = 4,
  kScale = 5,       // about the anchor
  kAnchorX = 6,     // in layer pixels
  kAnchorY = 7,
  kMatrix = 8,      // 16: layer pixels to surface pixels, column major
  kSource = 24,     // 4: the backing's sampled rectangle, in texels
  kWidth = 28,      // the layer's size in layer pixels
  kHeight = 29,
  kRadius = 30,     // its top left corner radius in layer pixels
  kContinuous = 31, // 1 for core animation's continuous corners, 0 for circular
  kShadowSigma = 32,
  kShadowX = 33,
  kShadowY = 34,
  kShadowColor = 35,  // 4: premultiplied rgba, 0 to 1
  kCornerRadii = 39,  // 3: its top right, bottom right and bottom left corner radii
  kRecolor = 42,      // 12: a recoloring group's own parameters, beside the shape it covers
  kBindingCount = 54,
  kLayerFields = 55,
};
// what a layer draws: its backing under its shape and shadow, a material whose fields and
// programs the material's own header defines, or a group: the rows up to its matching end drawn
// into an offscreen of its size, composited through its effect under its matrix and opacity
enum LayerKind : int {
  kBackingLayer = 0,
  kMaterialLayer = 1,
  kGroupLayer = 2,
  kGroupEnd = 3,
};
enum PaintKind : int {
  kPaintFillItem = 1,
  kPaintBorderItem = 2,
  kPaintShadowItem = 3,
  kPaintTextItem = 4,
  kPaintImageItem = 5,
  // rgba, width, cap, join, miter limit, trim start/end, point count, then xy pairs;
  // 11 + 2n doubles, an open path in layer pixels, with path-length trims in [0,1].
  kPaintPolylineItem = 6,
  kPaintBoxShadowItem = 7,
  // normalized endpoints, stop count and stops, optional radial flag and optional tile rect, counts and steps
  kPaintGradientItem = 8,
  kPaintOutlineItem = 9,
  kPaintHideBackfaceItem = 10,
  kPaintClipPathItem = 11,
  kPaintGradientMaskItem = 12,
  kPaintFilterFillItem = 13,
  kPaintBackdropItem = 14,
  // image resource, normalized tile geometry, then optional clip insets
  kPaintBackgroundImageItem = 15,
  // composite, clip rectangle, luminance flag, image resource, then normalized tiles
  kPaintImageMaskItem = 16,
  kPaintFilterImageItem = 17,
  kPaintBackgroundTextClipItem = 18,
  kPaintCssBorderImageItem = 19,
  kPaintRasterMaskItem = 20,
  kPaintPreserveDepthItem = 21,
  kPaintCornerRadiiItem = 22,
  kPaintBorderAreaMaskItem = 23,
  kPaintGeneratedBorderImageItem = 24,
  kPaintBlendedBackgroundItem = 25,
  kPaintGlyphClipped = 1 << 8,
  kPaintBorderAreaClipped = 1 << 9,
  kPaintNearest = 1 << 10,
};
constexpr int kPaintBackgroundClips = kPaintGlyphClipped | kPaintBorderAreaClipped;
// skia's blend mode belongs to the image or gradient even when earlier layers are still loading
constexpr int kPaintBlendShift = 11;
constexpr int kPaintBlendMask = 31 << kPaintBlendShift;
constexpr int kPaintKindMask = ~(kPaintBackgroundClips | kPaintNearest | kPaintBlendMask);

enum ClipPathVerb : int { kClipMove, kClipLine, kClipQuad, kClipCubic, kClipClose };
constexpr int kClipCoordinates[] = {2, 2, 4, 6, 0};

enum GradientPaintShape : int { kGradientRadial = 1, kGradientConic };

constexpr size_t kBorderImageHeader = 6;
constexpr size_t kBorderImagePiece = 16;

// optional non-linear shape, tile geometry, then clip insets
struct GradientPaintGeometry {
    size_t start;
    size_t extra;
    bool shaped() const { return extra & 1; }
    bool clipped() const { return extra & 4; }
    bool tiled() const { return extra & 8; }
    size_t size() const { return shaped() + (clipped() ? 4 : 0) + (tiled() ? 8 : 0); }
    const double* tile(const double* values) const { return values + start + shaped(); }
    const double* clip(const double* values) const { return values + start + size() - 4; }
};

// a group's effect, in its kTexture field. a blur's or displacement's own parameters start at
// kEffectParams and a recoloring group's at kRecolor, defined beside the effect's program
enum GroupEffect : int {
  kPlainGroup = 0,
  kBlurGroup = 1,
  kDisplacementGroup = 2,
  // what is drawn under the group recolored through a core animation color matrix where the group's
  // rows cover it (backdrop-color-matrix.ts): its r, g and b rows, three coefficients and a bias
  // each, at kRecolor, and its coverage weights at kEffectParams; alpha passes through
  kColorMatrixGroup = 3,
  // uikit vibrancy for monochrome chrome (backdrop_style.h plusUniforms): what is under the group,
  // where its rows cover it, plus-darker with one colour or plus-lighter with another. the darker
  // colour, the lighter colour, then the split, at kRecolor; -1 is all darker, 2 all lighter
  kPlusVibrancyGroup = 4,
  // a masked view (canvaskit-renderer.ts drawMaskedViewChildren): its first row is a backing whose
  // alpha keeps the rest of its rows where it covers them, as a dst-in layer does
  kMaskGroup = 5,
  // a uikit blur material (blur.ts drawUIMaterialRect): what is under the group through the
  // material's recipe at kRecolor (its luminance curve, the curve's amount, saturation, brightness,
  // then a tint), blurred by the sigma at kEffectParams, after the recipe unless it tints
  kUIMaterialGroup = 6,
  kSurfaceGroup = 7,  // app pixels composed before their surface transform
  kBackdropFilterGroup = 8,  // cabackdroplayer cropped blur and/or color matrix
  // excludes a continuous-corner rounded rect in layer pixels: x, y, w, h at kEffectParams,
  // corner radii tl, tr, br, bl at kRecolor
  kClipDifferenceGroup = 9,
};
inline bool recolors(double effect) { return effect == kColorMatrixGroup || effect == kPlusVibrancyGroup; }
// a group that starts as what is under it, which its rows or its effect then read
inline bool seeds(double effect) {
  return effect == kPlainGroup || effect == kMaskGroup || effect == kUIMaterialGroup ||
         effect == kClipDifferenceGroup;
}
constexpr int kEffectParams = 24;
constexpr int kSurfaceBackdrop = kEffectParams + 1;
enum SurfaceBackdrop { kNoBackdrop, kSharedHome, kCoveredHome };
constexpr int kBindingFields = 2;

struct Binding {
  int field = 0;
  int value = 0;
};

struct Layer {
  double fields[kLayerFields] = {};
  std::vector<Binding> bindings;
};

struct Commit {
  peach_kernel_ir::Kernel kernel;
  double endEpochMs = 0;
  std::vector<Layer> layers;
};

// a displacement group's own fields (_sdfDisplacement), in layer pixels relative to the layer's
// origin around the group's kWidth and kHeight at 28 and 29: in points times the dpr, the warp's
// arithmetic matches the walk's in points exactly for a power of two dpr
enum DisplacementField : int {
  kDisplacementFirst = 24,  // 4
  kDisplacementFirstRadius = 30,
  kDisplacementSecond = 31,  // 4
  kDisplacementSecondRadius = 35,
  kDisplacementGaussian = 36,
  kDisplacementHeight = 37,
  kDisplacementAmount = 38,
};

// frame_program.h kTexture, a material layer's own id, and kWidth and kHeight, its size in layer pixels
constexpr int kMaterialId = 1;
constexpr int kMaterialWidth = 28;
constexpr int kMaterialHeight = 29;

// a backing whose alpha is inked with the UIKit material's adaptive foreground
constexpr int kInkMaterial = kRecolor;
constexpr int kInkPoint = kRecolor + 1;
// interior strip edges of a striped backing (bit 0 left, 1 right, 2 top, 3 bottom)
constexpr int kBackingSeam = kRecolor + 3;

// a published uikit glass: the op's input block as liquid-glass.ts drawLiquidGlass writes it, and
// layer pixels per point
constexpr int kUIKitValues = 122;
struct GlassMaterial {
    std::array<double, kUIKitValues> values{};
    double dpr = 1;
    // a variable blur's values (VariableBlurValue), empty for a uikit glass
    std::vector<double> variable;
    // a backdrop group's capture (_backdropGroupCapture): what is drawn under it, which the
    // variable blurs naming its layer sample
    bool capture = false;
};
using GlassMaterials = std::map<uint32_t, std::shared_ptr<const GlassMaterial>>;

// a * b, column major
inline void multiply(const double* a, const double* b, double* out) {
  double r[16];
  for (int c = 0; c < 4; c++)
    for (int row = 0; row < 4; row++) {
      double s = 0;
      for (int k = 0; k < 4; k++) s += a[k * 4 + row] * b[c * 4 + k];
      r[c * 4 + row] = s;
    }
  std::memcpy(out, r, sizeof(r));
}

}  // namespace peach_composite

#endif  // PEACH_COMPOSITE_LAYER_TYPES_H_
