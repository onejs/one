#ifndef PEACH_TRANSITION_TYPES_H_
#define PEACH_TRANSITION_TYPES_H_

#include <stdint.h>

#include <optional>
#include <vector>

// the shapes screen-transition-math.ts passes between its definitions. an optional field is
// a typescript key that may be absent; `S` is the scalar of the math evaluating it.
namespace peach_transition {

// capabilities.ts screenTransitionAnimations, in order; Unset is an absent animation
enum class Animation : uint8_t {
  Slide,
  CrossFade,
  SimplePush,
  SimplePushFromLeft,
  AndroidDefault,
  SlideFromLeft,
  SlideFromRight,
  AndroidIosFromLeft,
  AndroidIosFromRight,
  SlideFromBottom,
  SheetCover,
  ModalCover,
  AndroidSlideFromBottom,
  Fade,
  ModalFade,
  ModalFlip,
  AndroidFade,
  FadeFromBottom,
  AndroidFadeFromBottom,
  Zoom,
  None,
  Unset,
};

enum class Role : uint8_t { Incoming, Behind };
enum class Phase : uint8_t { Idle, Presenting, Dismissing, SwipingBack };

template <class S>
struct Radii {
  S topLeft, topRight, bottomRight, bottomLeft;
};

struct Rect {
  double x = 0, y = 0, width = 0, height = 0;
};

struct ZoomSourceRect {
  double x = 0, y = 0, width = 0, height = 0;
  std::optional<double> cornerRadius;
  std::optional<Rect> alignment;
};

template <class S>
struct ZoomInteraction {
  double touchX = 0, touchY = 0;
  S anchorX, anchorY, contentScale, boundsProgress, sourceOpacity, behindProgress;
};

struct ZoomRelease {
  bool commit = false;
  ZoomInteraction<double> from;
  struct {
    double x = 0, y = 0, contentScale = 0, boundsProgress = 0;
  } velocity;
  double durationMs = 0;
  struct {
    double omega = 0, zeta = 0;
  } scaleSpring;
  // the interactive drag at the lift, which the bar titles carry through a committed release
  double drag = 0;
  bool edge = false;
};

enum class SwipeAxis : uint8_t { Horizontal, Vertical };
enum class SwipeEdge : uint8_t { Left, Right, Both };
struct RnsCustomSwipe {
  SwipeAxis axis = SwipeAxis::Horizontal;
  double sign = 1;
  SwipeEdge edge = SwipeEdge::Left;
  bool rtl = false;
  std::optional<double> stackTag;
  double durationMs = 0;
};

struct SheetStack {
  double restTop = 0;
  double depth = 0;
  struct Presenter {
    double top = 0, cornerRadius = 0;
  };
  std::optional<Presenter> presenter;
};

struct StateParameters {
  std::optional<bool> rtl;
  // a null custom swipe is absent
  std::optional<RnsCustomSwipe> customSwipe;
  Animation animation = Animation::Unset;
  Role role = Role::Incoming;
  double screenWidth = 0;
  std::optional<double> screenHeight;
  std::optional<bool> keepsPreviousVisible;
  std::optional<bool> behindDimEnabled;
  std::optional<bool> parentKeepsHeader;
  std::optional<bool> largeTitleScrollAttached;
  Phase phase = Phase::Idle;
  std::optional<bool> isPushPresentation;
  std::optional<Radii<double>> pushCornerRadii;
  std::optional<double> sheetRestTop;
  std::optional<bool> sheetOpeningScale;
  std::optional<SheetStack> sheetStack;
  std::optional<Radii<double>> sheetCornerRadii;
  std::optional<double> sheetDimAlpha;
  std::optional<ZoomSourceRect> zoomSourceRect;
  std::optional<Rect> zoomTargetRect;
  std::optional<ZoomInteraction<double>> zoomInteraction;
  std::optional<ZoomRelease> zoomRelease;
  std::optional<double> durationMs;
};

template <class S>
struct StateInput : StateParameters {
  std::optional<ZoomInteraction<S>> drivenZoom;
  S p;
  S d;
  std::optional<S> zoomReleaseMs;
  std::optional<bool> zoomClockHeld;
  bool zoomUsesProducerClock = false;
  std::optional<S> handoff01;
  std::optional<S> barItemsMs;
  std::optional<S> barItemsPresentationMs;
};

template <class S>
struct ZoomClip {
  S insetX, insetY;
  S contentX, contentY, contentScale;
  Radii<S> innerRadii;
  struct {
    S x, y, width, height;
  } rect;
  Radii<S> radii;
  struct {
    S x, y, width, height;
  } snapshot;
  struct {
    S translateX, translateY, scaleX, scaleY;
    Radii<S> radii;
  } caster;
};

template <class S>
struct SharedBar {
  S titleOpacity;
  bool incomingBar = false;
  bool lifted = false;
};

template <class S>
struct Fade {
  S opacity, blurPx;
};

template <class S>
struct BackGlyphState {
  S opacity, blurPx, scale;
};

// ScreenTransitionState, which ScreenSlideState and ScreenZoomState narrow: one struct, their
// fields absent where a narrower state leaves them out
template <class S>
struct State {
  S translateX, translateY, scaleX, scaleY, opacity;
  std::optional<Radii<S>> cornerRadii;
  S headerOpacity, transitionShadowOpacity, behindDimOpacity, sourceContentOpacity;
  std::optional<S> labelOpacity, labelBlurPx, backOpacity, backBlurPx, barItemsElapsedMs;
  std::optional<bool> barBackReveal, barBackgroundLeaving, largeTitleLifted;
  std::optional<S> sheetDimOpacity;
  std::optional<bool> barCapsuleFlat;
  std::optional<SharedBar<S>> sharedBar;
  std::optional<ZoomClip<S>> zoomClip;
  std::optional<S> zoomTimedProgress;
  std::optional<S> zoomDestinationBodyOpacity;
  std::optional<std::vector<S>> projectiveMatrix;
  std::optional<S> brightness;
  std::optional<bool> barLaidOut;
  std::optional<Fade<S>> aloneCapsule;
  std::optional<BackGlyphState<S>> backGlyph;
};

template <class S>
struct GlyphPose {
  S translateX, translateY, scaleX, scaleY, opacity, blurPx;
};

struct CapsuleBox {
  double x = 0, y = 0, width = 0, height = 0;
  struct Point {
    double x = 0, y = 0;
  };
  std::vector<Point> glyphs;
};

template <class S>
struct BarItemClock {
  double fromDrag = 0;
  S elapsedMs;
  std::optional<bool> timed;
  std::optional<S> presentationMs;
  std::optional<S> pulsePresentationMs;
  std::optional<bool> laidOut, flat, reveal;
};

// ScreenTransitionItem
struct BarBackground {
  int32_t tag = 0;
  bool opaque = false;
};
struct HeaderHost {
  int32_t tag = 0;
  double restZ = 0, liftedZ = 0;
};
struct TitleClip {
  int32_t clipTag = 0, contentTag = 0;
};
struct HeaderCapsule {
  int32_t tag = 0, glassTag = 0;
  bool alone = false;
  std::vector<int32_t> labelTags;
};
struct CapsuleTags {
  int32_t hostTag = 0, glassTag = 0;
  std::vector<int32_t> glyphTags;
};
struct CapsuleMorphSpec {
  bool leading = true;
  bool systemBack = false;
  bool swap = false;
  // leading
  int32_t hostTag = 0, glassTag = 0;
  std::vector<int32_t> glyphTags;
  int32_t partnerGlassTag = 0;
  std::vector<int32_t> partnerGlyphTags;
  // trailing
  std::vector<CapsuleTags> capsules, partnerCapsules;
};
struct SheetBackdrop {
  int32_t tag = 0;
  double fullDimAlpha = 0;
};

struct Item {
  Role role = Role::Incoming;
  int32_t wrapperTag = 0;
  std::optional<int32_t> headerTag;
  std::vector<int32_t> headerTitleTags;
  std::optional<HeaderHost> headerHost;
  std::optional<int32_t> largeTitleTag;
  std::optional<bool> largeTitleScrollAttached;
  std::optional<BarBackground> barBackground, partnerBarBackground;
  std::optional<bool> pushOneBar;
  std::optional<TitleClip> titleClip;
  std::vector<int32_t> headerLabelTags;
  std::vector<HeaderCapsule> headerCapsules;
  std::vector<int32_t> headerHeldLabelTags;
  std::optional<int32_t> backButtonTag, backGlassTag, backGlyphsTag;
  std::vector<CapsuleMorphSpec> capsuleMorphs;
  std::optional<int32_t> shadowTag, zoomClipTag, zoomContentTag;
  std::optional<bool> keepsPreviousVisible, behindDimEnabled, parentKeepsHeader, isPushPresentation,
      formSheetTravel;
  std::optional<double> pushCornerRadius, sheetRestTop;
  std::optional<bool> sheetOpeningScale;
  std::optional<SheetStack> sheetStack;
  std::optional<Radii<double>> sheetCornerRadii;
  std::optional<SheetBackdrop> sheetBackdrop;
  std::optional<ZoomSourceRect> zoomSourceRect;
  std::optional<Rect> zoomTargetRect;
  std::optional<ZoomRelease> zoomRelease;
};

// ScreenTransitionDriveDescriptor: a timed push or pop, or an interactive completion
struct Descriptor {
  bool timed = true;
  Animation animation = Animation::Unset;
  double screenWidth = 0, screenHeight = 0;
  double durationMs = 0;
  // timed
  Phase phase = Phase::Presenting;
  bool rtl = false;
  double fromProgress = 0, toProgress = 1;
  // interactive
  std::optional<RnsCustomSwipe> customSwipe;
  double fromDrag = 0, toDrag = 0, velocity = 0, cardMs = 0;
  std::vector<Item> items;
};

// a mirror node's layout as the projection reads it: its box and its absolute layout position
struct NodeFacts {
  double x = 0, y = 0, width = 0, height = 0;
  double absoluteX = 0, absoluteY = 0;
};
// the mirror the projection reads; null for a node it does not hold
class NodeSource {
 public:
  virtual const NodeFacts* node(int32_t tag) = 0;
  virtual const NodeFacts* absolute(int32_t tag) { return node(tag); }

 protected:
  ~NodeSource() = default;
};

// one evaluated capsule presentation
template <class S>
struct CapsuleRect {
  S x, y, width, height;
};
template <class S>
struct CapsuleFrame {
  int32_t hostTag = 0, glassTag = 0;
  CapsuleRect<S> rect;
  // rect.merge, present when spacing is
  std::optional<double> mergeSpacing;
  std::vector<CapsuleRect<S>> mergeMembers;
  struct Clip {
    int32_t tag;
    S shift;
  };
  std::optional<Clip> clip;
  std::vector<int32_t> projectedGlyphs;
  struct Glyph {
    int32_t tag;
    GlyphPose<S> pose;
  };
  std::vector<Glyph> glyphs;
  struct NeighbourGlass {
    int32_t tag;
    std::optional<CapsuleRect<S>> rect;
  };
  std::vector<NeighbourGlass> neighbourGlass;
};

// a value typescript passes as `T | null | undefined`
template <class S>
struct Tristate {
  enum Kind : uint8_t { Undefined, Null, Value } kind = Undefined;
  S value;
};

}  // namespace peach_transition

#endif  // PEACH_TRANSITION_TYPES_H_
