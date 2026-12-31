#ifndef PEACH_SCENE_TABLE_H_
#define PEACH_SCENE_TABLE_H_

#include <array>
#include <optional>
#include <stdint.h>
#include <string_view>

// keep these lane and flag values in sync with src/engine/scene-table.ts.
namespace peach_scene {

constexpr int kI32Stride = 10;
constexpr int kF64Stride = 100;
constexpr int kF32Stride = 20;
constexpr int kMaxTransformOps = 6;
constexpr int kPreserveTransform = 1;
constexpr int kPreserveOpacity = 2;
constexpr int kPreserveShadowOpacity = 4;
constexpr int kPreserveZ = 8;
constexpr int kStyleMatrixPending = 8;
constexpr int kOpTranslate = 1;
constexpr int kOpScale = 2;
constexpr int kPctA = 1;
constexpr int kPctB = 2;

constexpr int kParent = 0;
constexpr int kFlags = 1;
constexpr int kOpCount = 2;
constexpr int kTag = 3;
// the parent's first child and the next sibling in child order, -1 at the end
constexpr int kFirstChild = 4;
constexpr int kNextSibling = 5;
// the paint walk's classification: a kind below and its paint bits
constexpr int kPaintKind = 6;
constexpr int kPaintBits = 7;
constexpr int kTextRole = 8;
constexpr int kOverflowClipAxis = 9;
constexpr int kTextSpan = 1;
constexpr int kTextFragment = 2;
constexpr int kTextAttachment = 3;

constexpr int kPortalView = 1;
constexpr int kPresentationLayerTransform = 2;
constexpr int kTransformUnbounded = 4;
constexpr int kOverflowClip = 8;
constexpr int kTransform = 16;
constexpr int kPresentedBox = 32;
constexpr int kPresentationStyle = 64;
constexpr int kZDynamic = 128;
constexpr int kTransformStyle = 256;
constexpr int kMaskSlot = 512;
// a ScrollView sticky header wrapper, pinned to its scroll view's offset
constexpr int kStickyHeader = 1024;
// a scroll view that is not horizontal, whose sticky headers pin vertically
constexpr int kVerticalScroll = 2048;
// a text, which its parent text's paragraph shapes when it has one
constexpr int kTextNode = 4096;
// TypeScript's own-paint escape fact and layout-sized authored matrix
constexpr int kPaintEscapes = 8192;
constexpr int kLayoutTransform = 16384;
constexpr int kElevationShadow = 32768;
constexpr int kLiveExtentStyle = 65536;
constexpr int kExtentClip = 131072;
constexpr int kExtentTransform = 262144;
// an image node, and a node whose effects reach past its box (shadows,
// filters, glass, outline), whose outsets the walk adds around a moved host
constexpr int kImageNode = 524288;
constexpr int kDamageOutsets = 1048576;
// a node fabric mounts into a stacking host above its parent because the
// views between them flatten (view-flattening.ts), and that host, whose
// children and hoisted members javascript orders together
constexpr int kHoisted = 2097152;
constexpr int kHoistHost = 4194304;
// a vertical scroll view with invertStickyHeaders, whose sticky headers pin to
// its viewport bottom
constexpr int kStickyInverted = 8388608;
// on a sticky header: a section header, which pins below the bar and leaves with its stack. alone: a view that
// holds one, whose rows record apart from it
constexpr int kStickySection = kStickyInverted;
// how much of a plain list's header, its gap above the title, goes under the bar as it pins (RAN, iOS 27.0)
constexpr double kListHeaderGap = 67.0 / 3;
// kStickyHidden of a section footer: this, plus how far above the scroll view's bottom edge it rests
constexpr double kStickyFooter = 1 << 20;
// kStickyHidden of a section header or footer that does not pin, where its section's other one stops (RAN, iOS 27.0)
constexpr double kStickyStill = 1 << 21;
// added to it in a stack that runs across, whose headers and footers pin at the sides (RAN, iOS 27.0)
constexpr double kStickyAcross = 1 << 22;
// project a source subtree after the ordinary window paint, retaining its
// presentation transform and ancestor alpha without inheriting their clips.
constexpr int kSourceLayerProjection = 1073741824;
// a liquid glass material, which a moved subtree's damage reads off its
// ancestors, and a node javascript keeps a paint boundary for, whose
// recording a moved descendant invalidates
constexpr int kLiquidGlassStyle = 16777216;
constexpr int kDisplayContents = 33554432;
constexpr int kJsBoundary = 67108864;
// a child its parent's javascript boundary recorded as a live or layer chunk,
// whose movement leaves that recording valid
constexpr int kLiveChunk = 134217728;
// a javascript boundary that needs recording, whose moved descendants
// invalidate nothing more
constexpr int kJsBoundaryDirty = 268435456;
// a portal host with a name, which a moved subtree's damage covers whole
constexpr int kPortalHost = 536870912;
constexpr int kSwiftUIOpacity = INT32_MIN;

// a live image javascript draws itself; a plain box the walk paints itself;
// a subtree that paints nothing (display none, suspense-hidden or opacity 0);
// a layer host whose own paint is a plain box, whose composite the walk
// replays while javascript's last composite of it holds; a text, an image or
// an svg root whose box is plain, drawn from the leaf record javascript last
// published; a masked view whose box is plain, its content children in a
// layer and its mask slot child over them in a DstIn layer
constexpr int kKindJs = 1;
constexpr int kKindBox = 3;
constexpr int kKindSkip = 4;
constexpr int kKindHost = 5;
constexpr int kKindText = 6;
constexpr int kKindImage = 7;
constexpr int kKindPicture = 8;
constexpr int kKindMaskedView = 9;

constexpr int kPaintFill = 1;
constexpr int kPaintAntialias = 2;
constexpr int kPaintBorder = 4;
constexpr int kPaintBorderUniform = 8;
constexpr int kPaintBorderStyleShift = 4;
constexpr int kPaintBorderStyleMask = 3;
constexpr int kPaintClip = 64;
// opacity eligibility, applied only when the live kOpacity lane is below 1
constexpr int kPaintFold = 128;
constexpr int kPaintLayer = 256;
// the box casts the shadows in its shadow record: outer ones before its fill,
// inset ones after its border
constexpr int kPaintShadow = 512;
// a blend or isolation layer opens around the node, before its transform, in
// the blend mode below; with kPaintFillBlend the fill draws in that mode
// instead, and no layer opens
constexpr int kPaintBlendLayer = 1024;
constexpr int kPaintFillBlend = 2048;
constexpr int kPaintBlendShift = 12;
constexpr int kPaintBlendMask = 31;
// past skia's blend modes: the box blends with a runtime blender record
// or the source-linear backdrop color matrix
constexpr int kPaintBlendRuntime = 30;
constexpr int kPaintBlendMatrix = 31;
// the box's background is the gradient in its gradient record, painted where
// its fill would be
constexpr int kPaintGradient = 131072;
// the box's background is liquid glass, which javascript draws where its
// gradient or fill would be, and whose adaptive foreground inks its leaves
constexpr int kPaintGlass = 262144;
// the box strokes the css outline in its outline record after its inset
// shadows, before its clip
constexpr int kPaintOutline = 524288;
// the ios box bits, each described in scene-table.ts
constexpr int kPaintClipBorderBox = 1048576;
constexpr int kPaintBorderOver = 2097152;
constexpr int kPaintBorderImage = 4194304;
constexpr int kPaintCaRounded = 8388608;
constexpr int kPaintBorderClipsContent = 16777216;
// the box has a css mix-blend-mode: a boundary recording that holds it keeps
// out of the texture flatten
constexpr int kPaintMixBlend = 33554432;
// a masked view whose content samples the backdrop, so its content layer is
// half-float, and one whose content also filters the layer it draws in, so the
// layer starts from what is beneath
constexpr int kPaintMaskSamplesBackdrop = 67108864;
constexpr int kPaintMaskSeedsBackdrop = 134217728;
// the classification reads the node's size only through its corners'
// circularity, so a layout resize that keeps it keeps the classification
constexpr int kPaintSizeFree = 268435456;
// expo-blur's material samples and blurs the backdrop beneath the box
// (drawUIMaterialRect), from the record walk.cpp keeps by slot
constexpr int kPaintMaterial = 536870912;
// a masked view with a uikit maskView, under which liquid glass paints flat
constexpr int kPaintViewMask = 1073741824;
// a swiftui leaf snaps both frame edges after the ordinary hairline snap
constexpr int kPaintSwiftUIFrame = INT32_MIN;

enum OverflowClipAxis { ClipBoth, ClipX, ClipY };
enum OverflowClipMode : uint8_t { DerivedClip, ClipPaddingBox, ClipBorderBox };
enum class OverflowClipBox : uint8_t { Padding, Border, Content };

struct OverflowClipStyle {
    double margin = 0;
    OverflowClipBox box = OverflowClipBox::Padding;
    bool containsPaint = false;
    bool operator==(const OverflowClipStyle&) const = default;
};

OverflowClipStyle overflowClipStyle(int slot);
bool hasAnyOverflowClipStyle();
void setOverflowClipStyle(int slot, OverflowClipStyle style);
void clearOverflowClipStyles();
std::array<double, 4> overflowClipInsets(int slot, const double* border, bool borderBox);
std::optional<std::array<double, 4>> customOverflowClipInsets(int slot, const double* border);
bool adoptOverflowClipInsets(int slot, std::optional<std::array<double, 4>> insets);

struct ScreenPoint { double x, y; };

constexpr int kX = 0;
constexpr int kY = 1;
constexpr int kWidth = 2;
constexpr int kHeight = 3;
constexpr int kScrollX = 4;
constexpr int kScrollY = 5;
constexpr int kTranslateX = 6;
constexpr int kTranslateY = 7;
constexpr int kOriginX = 8;
constexpr int kOriginY = 9;
constexpr int kOriginModeX = 10;
constexpr int kOriginModeY = 11;
constexpr int kTransformOps = 12;
constexpr int kTransformOpStride = 4;
constexpr int kOpacity = 36;
// uikit skips a view below 0.01 alpha; CALayer.opacity is a Float, so an alpha
// of 0.01 reaches the table as 0.01f and still counts as shown
inline bool belowShownOpacity(double opacity) { return static_cast<float>(opacity) < 0.01f; }
constexpr int kZIndex = 37;
// paint classification generations: a change that can reclassify the node
// itself, and the newest such change anywhere in its subtree
constexpr int kSelfGen = 38;
constexpr int kSubGen = 39;
// the node's local transform, a row-major planar SkMatrix at the box origin;
// paint concats T(x, y) * L * T(-x, -y) at the painted box origin
constexpr int kMatrix = 40;
// the box paint draws at when it differs from layout, read only with
// kPresentedBox; geometry queries keep the layout lanes
constexpr int kPresentedX = 49;
constexpr int kPresentedY = 50;
constexpr int kPresentedWidth = 51;
constexpr int kPresentedHeight = 52;
// the generation the kind lanes were classified at, -1 before the first
constexpr int kKindStamp = 53;
// isPaintBoundedByLayout's memo: the layout version it answered at and the
// answer, 1 or 0
constexpr int kBoundedVersion = 54;
constexpr int kBounded = 55;
// a box's corner radii (tl, tr, br, bl), its border and clip's
// continuous-corner shape (-1 plain) and its border widths (top, right,
// bottom, left)
constexpr int kRadii = 56;
constexpr int kShape = 60;
constexpr int kBorderWidths = 61;
// a generation that changes with any position, size, scroll offset or matrix
// at the node or under it: javascript writes positive ones, the native
// animation driver negative ones
constexpr int kBoundsGen = 65;
// a box's fill and gradient continuous-corner shape, which react native
// curves apart from the border and clip's kShape
constexpr int kFillShape = 66;
// a zoomed scroll view's scale about its scrolled content origin, 0 when it
// does not zoom
constexpr int kZoomScale = 67;
// a sticky header's stickyHeaderHiddenOnScroll offset, advanced by the core
// on each scroll write
constexpr int kStickyHidden = 68;
// last equality check of a view admission, independent of leaf freshness
constexpr int kPaintInputStamp = 69;
// javascript's motion threshold, settle hold and capture spacing multiplier
constexpr int kGlassMotionSpeed = 70;
constexpr int kGlassMotionHoldMs = 71;
constexpr int kGlassMotionDivisor = 72;
// authored presentation inputs, separate from resolved paint parameters
constexpr int kMotionRadii = 73;
constexpr int kMotionWidths = 78;
constexpr int kMotionColors = 83;
constexpr int kMotionOffsetX = 88;
constexpr int kMotionOffsetY = 89;
constexpr int kMotionWidth = 90;
constexpr int kMotionHeight = 91;
constexpr int kMotionTargetX = 92;
constexpr int kMotionTargetY = 93;
constexpr int kMotionTargetWidth = 94;
constexpr int kMotionTargetHeight = 95;
constexpr int kMotionFill = 96;
constexpr int kMotionZ = 97;
// an animated filter: blur(npx)'s sigma, which javascript's paint reads
constexpr int kMotionFilterBlur = 98;
// the share of each css box shadow's alpha that paints, 1 when unset
constexpr int kShadowOpacity = 99;
// admission freshness only; leaf records retain their own content generations
inline double paintClassificationStamp(const double* d) {
    return d[kKindStamp] < d[kPaintInputStamp] ? d[kPaintInputStamp] : d[kKindStamp];
}
// resolved at the layout origin, independently of the presented box
constexpr int kLayoutMatrixStride = 9;

// f32 lanes: a box's fill rgba, then its border colors top, right, bottom and
// left
constexpr int kFill = 0;
constexpr int kBorderColors = 4;

// the table's four regions in this module's memory, published by the owner
// on migration and growth
extern const int32_t* scene_integers;
extern const double* scene_doubles;
extern const float* scene_floats;
extern uint64_t parentWriteRevision;
double* layoutMatrix(int slot, bool create);

// a size-free classification reads the size only through its corners'
// circularity (radiiCircular, which every squircle shape, core animation
// rounding and border decision reads): a resize that keeps it keeps the
// classification
bool resizeKeepsClassification(int slot, double fromWidth, double fromHeight, double toWidth,
                               double toHeight);
// an ordinary yoga frame, with the same bounds/paint generations as the
// javascript setter. observer-owned transforms and leaves stay with javascript.
void commitLayout(int slot, const double* frame, double retainedArea, double& paintGen,
                  double& boundsGen);
// the byte length of the text a slot holds, 0 without
uint32_t textSize(int slot);
std::string_view text(int slot);

}  // namespace peach_scene

#endif  // PEACH_SCENE_TABLE_H_
