#ifndef PEACH_SHELL_HOT_OPS_H_
#define PEACH_SHELL_HOT_OPS_H_
#include <cmath>
#include <cstdint>
#include "../fatal.h"

// per-frame shell operations: one wasm export, `_peachHot(op, a, b, c, d)`, taking an op code
// and plain numbers, so a call costs no string or handle conversion (specs/peach/core-abi.md).
// setup and object-graph operations stay on `_peachShellRuntime`, which registers per-registry
// state once; a hot op names that registry by number. a header that owns an op registers its
// handler at static init (`inline const bool x = hot::add(...)`), so a port adds an op here and
// in src/render-worker/native-hot-ops.ts without touching the entry. a handler that has more
// than four inputs or more than one result exchanges them through the shared buffer, whose
// address `kBuffer` returns.
namespace peach::shell::hot {
enum Op : int {
  kBuffer = 0,
  kScrollStep = 1,
  kScrollDrag = 2,
  kAuxPointer = 3,
  kNodeAuthorPacket = 4,
  kSceneClientPacket = 5,
  kSheetSettleStep = 7,
  kSurfacePaint = 8,
  kRealizationCount = 9,
  kLayerPromotion = 10,
  kPromotedLayers = 11,
  kTextInput = 12,
  kScrollHandoff = 13,
  kControlPan = 14,
  kScreenTenantSample = 15,
  kScrollPlan = 16,
  kScrollAdopt = 17,
  kScrollRelease = 18,
  kScrollRow = 19,
  kScrollCreate = 20,
  kScrollBegin = 21,
  kScrollShift = 22,
  kScrollClaim = 23,
  kScrollRebase = 24,
  kScrollEnd = 25,
  kScrollDrop = 26,
  kScrollRemove = 27,
  kScrollIncludesNode = 28,
  kScrollDragSample = 29,
  kScrollDragLayers = 30,
  kTagsReserve = 32,
  kTagsReceive = 33,
  kSurfaceProgramEnd = 39,
  kLifecycleRecord = 40,
  kLifecycleRead = 41,
  kTransitionFraction = 42,
  kTransitionCardTarget = 43,
  kTransitionStart = 44,
  kAnimationProfile = 47,
  kSteppedLayers = 50,
  kLayoutEdges = 51,
  kLayoutAdopt = 52,
  kLayoutAdoptPolicy = 53,
  kLayoutHook = 54,
  kRetainedLayoutPresentation = 55,
  kDrivenStyleRetirements = 61,
  kKeyboardSubscriber = 62,
  kTagsBeginFrame = 64,
  kTransitionRetainedRefusal = 66,
  kTransitionFrameBlocker = 67,
  kScrollDragEligibility = 68,
  kTransitionProgressEvent = 69,
  kTransitionReceiptEvent = 70,
  kPresentationInkPast = 71,
  kAnimatedTiming = 96,
  kAnimatedDecay = 97,
  kSystemAnimationEnd = 98,
  kPaintsAbove = 100,
  kPanResponder = 106,
  kNavigationRetainedHeaders = 101,
  kFrameClientPaint = 103,
  kGradientStyle = 104,
  kDriverTiming = 105,
  kVisibleAnimation = 107,
  kSpringSampler = 108,
  kAnimationCurve = 109,
  kAnimatedStyleWriter = 110,
  kEngineSystemAnimation = 114,
  kEngineAnimationScalar = 115,
  kEngineInterpolation = 116,
  kPresentationLoopVisibility = 117,
  kPresentationFrameRecord = 120,
  kPresentationChannels = 122,
  kCompositorClock = 118,
  kTailRecords = 119,
  kAnimationPacket = 123,
  kTreePublication = 124,
  kPresentationProps = 128,
  kWindowRotation = 130,
  kPortalPlan = 131,
  kTapQuery = 132,
  kEngineExpression = 133,
  kEngineExpressionNode = 134,
  kInterpolationParent = 135,
  kUIKitCommit = 136,
  kInputRing = 138,
  kShellChrome = 139,
  kShellGesture = 140,
  kMirrorMapper = 141,
  kScrollPresRevision = 142,
  kAppContent = 143,
  kBindFollowBanks = 144,
  kHeadlessInput = 145,
  kOneContainerHost = 146,
  kOneWorld = 147,
  kUiScene = 148,
  kOneCssClassTextStyle = 149,
  kOpCount = kOneCssClassTextStyle + 1,
};
using Handler = double (*)(double a, double b, double c, double d);
inline Handler* handlers() {
  static Handler table[kOpCount] = {};
  return table;
}
#ifdef PEACH_CORE_ABI
constexpr bool add(Op, Handler) { return false; }
#else
inline bool add(Op op, Handler handler) {
#ifdef PEACH_GUEST
  // guest calls enter through the sdk. keep only operations called by native code.
  switch (op) {
    case kLayerPromotion:
    case kScrollDragSample:
    case kScrollDragLayers:
    case kScrollDragEligibility:
    case kSteppedLayers:
    case kAnimatedStyleWriter:
      break;
    default:
      return true;
  }
#endif
  auto& entry = handlers()[op];
  if (entry && entry != handler) peach_fatal("duplicate shell hot operation");
  entry = handler;
  return true;
}
#endif
constexpr int kBufferCapacity = 4096;
inline double* buffer() {
  static double values[kBufferCapacity];
  return values;
}
inline double run(int op, double a, double b, double c, double d) {
  if (op == kBuffer) return static_cast<double>(reinterpret_cast<std::uintptr_t>(buffer()));
  const Handler handler = op > 0 && op < kOpCount ? handlers()[op] : nullptr;
  return handler ? handler(a, b, c, d) : NAN;
}
}
#endif
