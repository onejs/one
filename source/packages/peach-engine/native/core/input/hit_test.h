#ifndef PEACH_CORE_INPUT_HIT_TEST_H_
#define PEACH_CORE_INPUT_HIT_TEST_H_

#include "../peach_core.h"
#include <stddef.h>
#include <stdint.h>

#include <cmath>

#include <string>
#include <vector>

namespace peach_paint { struct PaintValue; }

// react native hit testing over the scene lanes (engine/hit-test.ts): the
// deepest view under a point, topmost first, as RCTViewComponentView and
// android's ViewGroup resolve it. each slot's hit record holds the props and
// style keys the lanes do not, which the tenant publishes when they change.
namespace peach::hit {

// the pointerEvents prop, used only when the native style leaves it unset
constexpr uint32_t kPointerAuto = 0;
constexpr uint32_t kPointerNone = 1;
constexpr uint32_t kPointerBoxNone = 2;
constexpr uint32_t kPointerBoxOnly = 3;
constexpr uint32_t kPointerMask = 3;

constexpr uint32_t kHidden = 1u << 2;
// css pointer-events:none permits descendants whose own css overrides it.
constexpr uint32_t kCssPointerNone = 1u << 3;
constexpr uint32_t kUIKitHitTest = 1u << 4;
// a press, responder, raw touch or gesture handler prop (hasResponderProps)
constexpr uint32_t kResponder = 1u << 5;
// a display: contents wrapper that claims the hit for its children
constexpr uint32_t kContentsPressable = 1u << 6;
constexpr uint32_t kMaxEdgesExclusive = 1u << 7;
constexpr uint32_t kScrollView = 1u << 9;
constexpr uint32_t kRoot = 1u << 10;
constexpr uint32_t kView = 1u << 11;
constexpr uint32_t kText = 1u << 12;
constexpr uint32_t kPortalView = 1u << 13;
// drawn only where a native owner mounts it
constexpr uint32_t kDrawnByParent = 1u << 14;
// an svg shape, whose fill or stroke native svg tests
constexpr uint32_t kSvgShape = 1u << 15;
// a text react native renders as an ios inline run when its parent is a text
// (isIOSReactNativeText without the personality), and a text whose children are
// a text input's
constexpr uint32_t kIOSInlineText = 1u << 16;
constexpr uint32_t kTextInputHost = 1u << 17;
// swiftui's drawn-region hit rule (swiftUIGapTakesNoTouch)
constexpr uint32_t kHitDrawnOnly = 1u << 18;
constexpr uint32_t kDrawsFill = 1u << 19;
constexpr uint32_t kSwiftUILayout = 1u << 20;
constexpr uint32_t kSwiftUIFrame = 1u << 21;
constexpr uint32_t kPaintedBox = 1u << 22;
// a sticky header wrapper
constexpr uint32_t kSticky = 1u << 23;
// contentShape: the kind in three bits; a path's svg data is in the record
constexpr uint32_t kShapeShift = 24;
constexpr uint32_t kShapeMask = 7;
constexpr uint32_t kShapeNone = 0;
constexpr uint32_t kShapeCircle = 1;
constexpr uint32_t kShapeRect = 2;
constexpr uint32_t kShapeEllipse = 3;
constexpr uint32_t kShapeCapsule = 4;
constexpr uint32_t kShapePath = 5;
constexpr uint32_t kShapeStroke = 6;
constexpr uint32_t kShapeEllipseStroke = 7;
// a transform reading an animated value, which the lanes hold at its model
constexpr uint32_t kAnimatedTransform = 1u << 27;
constexpr uint32_t kMenuScrollPassthrough = 1u << 28;
constexpr uint32_t kMenuRoot = 1u << 29;
constexpr uint32_t kResponderMove = 1u << 30;
constexpr uint32_t kSwiftUITapTarget = 1u << 31;

// the engine's pan props and the press and scroll props a touch's gesture is
// resolved over (gesture_target)
constexpr uint32_t kGesturePan = 1;
constexpr uint32_t kGestureYieldsToScroll = 1u << 1;
// _deferPanToPressableStart, and its 'until-drag' form
constexpr uint32_t kGestureDefersToPress = 1u << 2;
constexpr uint32_t kGestureDefersUntilDrag = 1u << 3;
constexpr uint32_t kGesturePressable = 1u << 4;
constexpr uint32_t kGestureBeginsOnTouchDown = 1u << 5;
constexpr uint32_t kGestureDelaysContentTouches = 1u << 6;
constexpr uint32_t kGestureControl = 1u << 7;
constexpr uint32_t kGestureHorizontal = 1u << 8;
// _panYieldsToScroll 'at-rest', _deferredPanAxis 'x' and 'y', and a switch
constexpr uint32_t kGestureYieldsAtRest = 1u << 9;
constexpr uint32_t kGestureDeferredX = 1u << 10;
constexpr uint32_t kGestureDeferredY = 1u << 11;
constexpr uint32_t kGestureSwitch = 1u << 12;
constexpr uint32_t kGestureControlTrack = 1u << 13;
constexpr uint32_t kGestureControlProxy = 1u << 14;
constexpr uint32_t kGestureControlShield = 1u << 15;
constexpr uint32_t kGestureNativeControlPan = 1u << 16;
constexpr uint32_t kGestureMenuPrepare = 1u << 17;
constexpr uint32_t kGestureMenuItem = 1u << 18;
constexpr uint32_t kGestureTabBarPan = 1u << 19;
constexpr uint32_t kGestureBothAxes = 1u << 20;

// the press, long press and touch handler props a touch's targets are found
// over (pointer_targets): a press candidate's priority in the low three bits
// (gesture-recognizer's order: press or long press 4, a pressable responder
// host 3, press in or out 2, a responder release fallback 1)
constexpr uint32_t kPressPriorityMask = 7;
constexpr uint32_t kPressLongPress = 1u << 3;
constexpr uint32_t kPressSelectableText = 1u << 4;
constexpr uint32_t kPressMenuPrimaryAction = 1u << 5;
constexpr uint32_t kPressSwipeUp = 1u << 6;
// a nativeWindow portal view, where a touch handler path ends
constexpr uint32_t kPressNativeWindow = 1u << 7;
// the pan, axis and scroll props the screen pop guards read: an onPanMove or a
// native control pan, a pan on the x axis, scrollEnabled false, and a
// UIScrollView host
constexpr uint32_t kPressPan = 1u << 8;
constexpr uint32_t kPressPanAxisX = 1u << 9;
constexpr uint32_t kPressScrollDisabled = 1u << 10;
constexpr uint32_t kPressUIKitScroll = 1u << 11;
// onTouchStart, onTouchMove, onTouchEnd and onTouchCancel, each or its capture
// form, in four bits from kPressTouchShift
constexpr uint32_t kPressTouchShift = 12;
constexpr uint32_t kPressTouchPhases = 15;
constexpr uint32_t kPressPanAxisY = 1u << 16;
constexpr uint32_t kPressTapGestureHandler = 1u << 17;
constexpr uint32_t kPressTapRuntimeAction = 1u << 18;
constexpr uint32_t kPressUIKitPanHosted = 1u << 19;
constexpr uint32_t kPressUIKitRawTouch = 1u << 20;
// a scroll view's bounces={false}, which a pan above it reads to tell whether it can take the drag
constexpr uint32_t kPressBouncesDisabled = 1u << 21;

struct Record {
  uint32_t flags = 0;
  uint32_t gesture = 0;
  uint32_t press = 0;
  uint8_t touchListeners = 0;
  uint8_t localTouchPhases = 0;  // receiving shell observers, outside the packet
  uint8_t responderNegotiation = 0;  // start and move, in responder phase order
  uint8_t scrollCallbacks = 0;  // onScroll..onScrollToTop in ControllerEvent order
  // hitSlop top, right, bottom, left, then the numeric padding left, right,
  // top and bottom swiftui's drawn-region rule reads
  double slop[4] = {0, 0, 0, 0};
  double padding[4] = {0, 0, 0, 0};
  // a text's border plus padding, left and top, before its paragraph
  double textInset[2] = {0, 0};
  // the zoomScale prop, which a scroll view shows until its runtime sets one
  double zoom = 1;
  // the host instance's view tag, a mirror's being its source node's
  double viewTag = NAN;
  std::string path;
};

void set(int slot, Record record);
void capture_props(peach_node node, const peach_paint::PaintValue& props);
void mark_dirty(peach_node node);
std::vector<peach_node> dirty_nodes();
void flush();
const Record& get(int slot);
void setLocalTouchPhases(peach_node node, uint32_t phases);
struct PointerEligibility { bool receiver; bool blockedByBoxOnly; };
PointerEligibility pointer_eligibility(int slot);

// what a hit test reads beyond the lanes and records: the paint walk's own
// order and placement, and each shape's own geometry
struct Host {
  // children in paint order, back to front: a stacking host's children and
  // hoisted members, then zIndex, then tree order
  virtual const std::vector<int32_t>& paintOrder(int parent) = 0;
  virtual const std::vector<int32_t>* hostedPortals(int host) = 0;
  // a hoisted member's parent origin below its stacking host's child origin
  virtual void entryOrigin(int host, int child, double& x, double& y) = 0;
  virtual double stickyTranslateY(int slot) = 0;
  // the local transform on screen at the layout box, where the matrix lane
  // holds an animation's end or a presented box's size; false for none
  virtual bool presentedMatrix(int slot, double out[9]) = 0;
  virtual bool svgContains(int slot, double x, double y, double originX, double originY) = 0;
  virtual bool shapeContains(int slot, double x, double y, double boxX, double boxY) = 0;
  // the inline text run under a point in a text whose box is at (boxX, boxY),
  // or -1; writes the point in the run's box
  virtual int inlineText(int slot, double x, double y, double boxX, double boxY, double& outX,
                         double& outY) = 0;
  // a scroll view with no area whose content still has some does not clip
  virtual bool degenerateClip(int slot) = 0;
  virtual double contentWidth(int slot) = 0;
  // the zoom scale the scroll view's runtime set, false while it set none
  virtual bool zoomScale(int slot, double& zoom) = 0;
  virtual void absoluteOrigin(int slot, double& x, double& y) = 0;
  virtual ~Host() = default;
};

struct Query {
  double x = 0, y = 0;
  // the portal root the walk starts at, which alone among portal views it
  // enters, and the hosted portal it is inside, which keeps its host's origin
  int portalRoot = -1;
  int hostedRoot = -1;
  int exclude = -1;
  // the personality's minimumHitOpacity, 0 to test visibility alone; a
  // textkit inline text run has no view of its own
  double minimumOpacity = 0;
  bool textKit = false;
  // some animated value is presented away from its model
  bool presenting = false;
  // a latched native window's root, -1 for the whole tree
  int window = -1;
};

struct Result {
  int slot = -1;
  double x = 0, y = 0;
};

Result test(Host& host, int root, const Query& query);

// why a touch at the query's point reaches `target` or not, given the slot the
// walk returned for it: the cause and the view it names
enum Miss : int {
  kReached = 0,         // the hit is the target or inside it (the hit)
  kMissCovered = 1,     // another view takes the touch (that view)
  kMissNotLaidOut = 2,  // the target has no area (the target)
  kMissOutside = 3,     // the point is outside the target's box (the target)
  kMissHidden = 4,      // hidden, display none or below the touch opacity (that view)
  kMissPointerEvents = 5,  // its pointerEvents or an ancestor's refuses touches (that view)
  kMissClipped = 6,     // an ancestor clips the point away (the ancestor)
  kMissNothing = 7,     // nothing under the point takes a touch (the target)
  kMissDisabled = 8,    // the touch reaches a disabled control (the control)
};
struct Explanation {
  Miss miss = kReached;
  int slot = -1;
};
Explanation explain(Host& host, const Query& query, int hit, int target);
// in_parent keeps the point in the space slot is laid out in, before its own transform
Result local_point(Host& host, int slot, double x, double y, bool in_parent = false);
// local_point for the live touch, whose view a native container may have composed away from its
// box in this scene: `shift` is how far, in the view's space
void compose_touch(double shift_x, double shift_y);
Result touch_point(Host& host, int slot, double x, double y);
// (x, y) in the react view whose touch handler reports slot's touches, or on the window
Result page_point(int slot, double x, double y);
int menu_scroll_exclusion(int slot);

enum GestureKind { kNoGesture = 0, kPanGesture = 1, kDeferredPan = 2, kScrollGesture = 3 };
struct GestureTarget {
  int kind = kNoGesture;
  int slot = -1;
};
// the gesture a touch on `slot` belongs to, walking up to a portal view: the
// nearest pan wins over scroll views below it, a pan yielding to a vertical
// scroll view below it or deferring to a pressable below it decides at drag
// start, and with no pan the nearest scroll view takes it
GestureTarget gesture_target(int slot);
// UIScrollView.delaysContentTouches: the innermost scroll view above `slot`
// that holds its touch back from content because it or an ancestor scroll view
// delays, -1 when nothing holds it. a view beginning on touch down (UISlider's
// thumb) is never held
int content_touch_holder(int slot);
// a held touch's gesture: the delay holds touches from content views, not
// their recognizers, so a pan below the holder that is not a control owns it
// from the down; anything else resolves from the holder
GestureTarget held_gesture_target(int content, int holder);

// what a touch landing on `slot` presses, each walking up to a portal view:
// the nearest press of priority 2 or more, else the nearest lower one; the
// native menu primary action; that, else the long press, else the selectable
// text that holds it; the touch phases handlers on its path take; and the
// nearest swipe up handler, which crosses portal views
struct PointerTargets {
  int pressable = -1;
  int menu = -1;
  int long_press = -1;
  // the touch phases a handler on the path takes, in kPressTouchPhases order
  uint32_t touch_phases = 0;
  int swipe = -1;
};
PointerTargets pointer_targets(int slot);
// the touch phases handlers on the path from `slot` up to a native window take
uint32_t touch_phases(int slot);
bool has_uikit_raw_touch(int slot);

// whether a UIControl that owns a pan sits on `slot` or above it
bool owns_control_pan(int slot);
// why an interactive pop from the edge yields to the touch on `slot`: none,
// the touch is outside the top screen (whose view tags are `tags`), a
// horizontal control pan holds it, or a horizontally scrollable scroll view
// below a portal view does
enum PopGuard : int { kPopAllowed, kPopOutsideScreen, kPopHorizontalControl, kPopHorizontalScroll };
PopGuard content_pop_guard(Host& host, int slot, const double* tags, size_t count);
PopGuard content_pop_guard(Host& host, int slot, int screen);
// ios 27 reports a touch this close to the side of the screen as an edge touch,
// and only those pop over a horizontally scrolling view.
inline constexpr double kScreenEdge = 5;

// the scroll views a scroll runtime is bound to, in the order they bound; a
// retired slot unbinds
void bind_scroll(int slot, bool bound);
bool has_any_bound_scroll();
const std::vector<int>& scroll_bindings();
void restore_scroll_bindings(std::vector<int> slots);
// AuxPointer::scroll_query's record for a touch on `slot` at x, y, tokens being
// slots: the scroll views from `slot` up to a portal view with their view tags,
// the scroll mirrors under the point as node and parent id pairs (NaN for no
// parent), then, with `bindings`, each bound scroll view's tag, rect and path
// up to a portal view
std::vector<double> scroll_query_record(Host& host, int slot, double x, double y,
                                        const std::vector<double>& mirrors, bool bindings);
// of scroll view slots, the one a down binds at once when it is the only
// scrollable one, and the one a wheel of dx, dy drives: the first scrollable
// one along the wheel's axis, else the first scrollable one; -1 for none
// appends the view tags from `slot` up to and including a portal view, the
// path a gesture seam feeds
void view_tag_path(int slot, std::vector<double>& out);
// the first scroll view from `root` down, in child order, whose view tag is
// `tag`; -1 for none
int find_scroll(int root, double tag);
int menu_item(int slot);
struct ScrollPicks { int sole = -1, wheel = -1; };
ScrollPicks scroll_picks(const double* slots, size_t count, double dx, double dy);

// the vertical scroll view a deferred pan yielding to scroll is weighed
// against: present and scrollable, the one the drag already scrolls, and
// whether every scroll view under the touch rested at its top since the down
enum DeferredScroll : int {
  kDeferredScroll = 1,
  kDeferredScrolling = 2,
  kDeferredRestedAtTop = 4,
  kDeferredDirectionalLock = 8,
};
// whether deferred pan `pan` starts on a drag of dx, dy from the down, dy
// having moved step_dy since the last move: NAN while it waits, else the
// shift its motion origin takes. a pan yielding to a scroll view below it
// takes only the pull past that view's top, from offset_y down to floor
double deferred_pan_start(int pan, int scroll, double dx, double dy, double step_dy, double offset_y,
                          double floor);
// whether an axis-locked pan (lock 1 for x, 2 for y) hands a drag of dx, dy
// to the scroll view under it, which a control pan `pan` (or -1) may keep
bool releases_axis_lock(int pan, int lock, double dx, double dy);

// the tree whose windows include `window`, or -1
int window_tree(int window);
int window_slot(int root, double tag);

// whether a presented keyboard window covers the point, which takes the touch
// before the keyboard under it
bool keyboard_window_at(int root, double x, double y);

// a surface's hit: from `root`, or only inside the latched window
// `query.window` when it is set. a separate native window takes even its
// transparent space: keyboard windows first, then app windows, the latest
// presented first, each through its portals; then the tree's app portals
// topmost first, then the tree itself
Result surface(Host& host, int root, const Query& query);
// the tree's app portals topmost first, then the tree: a document's own hit, with the content
// its controllers present over the app
Result document(Host& host, int root, const Query& query);

// the browser engine's host over the paint walk and javascript's shapes
Host& wasm_host();
// whether a record is out of hit testing: hidden, or drawn by a native owner that has not mounted it
bool hiddenRecord(int slot, uint32_t flags);

struct ControllerHitHooks {
  bool (*handlesContextPress)(peach_node) = nullptr;
  bool (*handlesTap)(peach_node) = nullptr;
  bool (*tabOwnsRow)(peach_node, peach_node) = nullptr;
};
ControllerHitHooks& controller_hit_hooks();

}  // namespace peach::hit

#endif  // PEACH_CORE_INPUT_HIT_TEST_H_
