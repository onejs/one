#pragma once
#include "../peach_core_scroll.h"
#include "scroll_physics.h"
#include "scroll_sticky.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace peach_swift {
struct Insets;
struct Padding;
}

namespace peach::scroll {
constexpr uint32_t kScrollOffsetDispositionMask = 3;
constexpr uint32_t kScrollFlashRevisionMask = 0xffff0000u;
constexpr uint32_t kScrollReservedTitle = 1u << 15;
// the scroll declares a soft top edge effect, which a bar observing it draws
constexpr uint32_t kScrollSoftTopEdge = 1u << 2;
// the scroll hides its top edge effect, so a bar over it draws none
constexpr uint32_t kScrollHiddenTopEdge = 1u << 3;
// the offset command aligns a swiftui list row
constexpr uint32_t kScrollListRow = 1u << 4;
// scrollsToTop is off, so a status bar tap passes the scroll by
constexpr uint32_t kScrollIgnoresStatusBar = 1u << 5;
// the scroll declares a hard top edge effect, which a bar draws even without a title
constexpr uint32_t kScrollHardTopEdge = 1u << 6;
constexpr uint32_t kScrollImmediateTouches = 1u << 8;
constexpr uint32_t kScrollBlockDiscreteWheel = 1u << 9;
constexpr uint32_t kScrollBlockContinuousWheel = 1u << 10;
constexpr uint32_t kScrollIndicatorMask =
    PEACH_SCROLL_NO_HORIZONTAL_INDICATOR | PEACH_SCROLL_NO_VERTICAL_INDICATOR;
enum KeyboardDismissMode : uint32_t {
  kDismissKeyboardNone = 0, kDismissKeyboardOnDrag = 8192, kDismissKeyboardInteractively = 16384,
};
constexpr uint32_t kScrollKeyboardDismissMask = kDismissKeyboardOnDrag | kDismissKeyboardInteractively;

enum ScrollConfigWord : size_t {
  kScrollRecordOptions = 3,
  kScrollBounce = 6,
  kScrollRefreshDecoration = 18,
  kScrollRefreshHasTitle = 20,
  kScrollJsHostFlags = 21,
  // a uikit scroll view's: the vertical offset its scene placed the content for. a web view holds its
  // page still against the offset, so the offset is drawn only with the scene that answers it
  kScrollSceneOffset = 31,
  kScrollInsetTop = 34,
  kScrollAutomaticTop = 38,
  kScrollSnapAlignment = 46,
  kScrollHasCollapseBand = 51,
  kScrollCollapseStart = 52,
  // without a collapse band, the offset command opens a swiftui page at its bottom anchor
  kScrollOpensAtEnd = kScrollCollapseStart,
  kScrollCollapseEnd = 53,
  kScrollSnapCount = 54,
  kScrollRefreshBaseTopInset = 55,
  kScrollRefreshProgressViewOffset = 56,
  kScrollConfigWords = 57,
};
enum ControllerReportedLane {
  kControllerDragging = 1, kControllerAnimating = 2, kControllerIndicatorless = 28,
};
enum WorkerScrollLane {
  kWorkerDragging = 43, kWorkerMomentum, kContentShiftX, kContentShiftY,
  kShellHandoffActive, kCaughtByTouchAt,
};
struct ControllerState {
  // controller values, transport address, worker flags and cumulative content shift
  double lanes[kCaughtByTouchAt + 1] = {};
  bool moved = false;
};
struct SceneDragCandidate {
  DragCandidate drag;
  double offset_y = 0, inset_top = 0;
};
SceneDragCandidate sceneDragCandidate(peach_node node, int platform);
uint32_t keyboardDismissMode(peach_node node);
ControllerState* controllerStateAt(int slot);
// the worklet slot block the published scroll view at `slot` moves through,
// binding one on first publish, and the offset it held when bound: while bound
// its scene records carry that offset, so they change only when the binding does
struct SlotBinding {
  int base;
  double x, y;
};
std::optional<SlotBinding> publishedSlotBinding(int slot);
// an import changed which imported scroll view moves through which slot block
inline bool importedSlotBasesChanged = false;
ControllerState* const* controllerStateAddresses(size_t capacity);
void configureController(int slot, const double* values, size_t count);
void setNavigationInsets(peach_node node, double top, double bottom, bool reservedTitle = false,
                         double largeTitleHeight = 0);
// the height a folded large title gives back when the reader returns to the top, 0 while it is open
void setFoldedTitle(peach_node node, double height);
// how much of it is still closed as its reader comes back, nullopt when nobody is
struct TitleReturn { std::optional<double> closed; };
TitleReturn titleReturn(peach_node node);
// the content is no taller than the room it has
bool fitsViewport(peach_node node);
void setLargeTitle(peach_node node, double height, double topGap, double barInset, double opensPast = 0,
                   double searchRow = 0, double keptRow = 0);
void setControllerBottomInset(peach_node node, double bottom);
bool stageSwiftLayoutInsets(int slot, peach_swift::Insets insets);
bool swiftLayoutInsetsChanged(const SceneController& controller);
// the insets a scroll view's content rests inside, from the layout being placed
peach_swift::Padding swiftContentInsets(int slot);
enum class ScrollCommandSource { scene, uikitOffset, uikitShift, endSeek };
bool runControllerCommand(int slot, const peach_scroll_command& command,
                          ScrollCommandSource source = ScrollCommandSource::scene,
                          std::optional<uint32_t> revision = std::nullopt);
bool scrollToTopFromStatusBar(int slot);
bool scrollToTopFromTab(int slot);
void shiftController(int slot, bool horizontal, double delta);
void scrollMountedReactView(peach_node node, double x, double y, bool animated, bool stopsMotion);
void commitReactScrollProps(peach_node node, double automaticInsetShift = 0);
bool hasReactScrollAnchors();
void captureScrollAnchorBeforeMutation(peach_node node);
bool syncControllerMetrics(int slot, bool clamp = false);
bool syncLayoutScrollNode(int slot, bool clip);
Range controllerRange(int slot, bool horizontal, double extentDelta = 0);
// the offset in a scroll view's bound slots: UIScrollView.contentOffset as the
// worker driving the view wrote it (a react native app's ui worker), ahead of
// the copy its scroll events bring this one; false when it has no slots
bool slotOffset(int slot, double& x, double& y);
enum class ScrollPhase : uint32_t;
// the phase a controlled scroll view's mirror reports, or nothing without a controller
std::optional<ScrollPhase> mirrorPhase(int slot);
// whether a finger is down on the slot's own scroll controller
bool scrollTouched(int slot);
enum class PointerScroll { wheel_delta, wheel_offset, wheel_end, pinch_begin, pinch_move, pinch_end };
void samplePointerScroll(peach_node node, PointerScroll sample, double a = 0, double b = 0,
                         double c = 0, double d = 0);
struct PointerGroup {
  std::u16string identity;
  std::vector<double> contacts;
};
enum class WorkerPointerScroll { down, move, up, cancel };
bool deferPointerScrollDelivery(bool defer);
// tells the app where a finger's last moves scrolled, when the display frame has yet to
void deliverHeldPointerScroll(peach_node node);
bool nativeWheelPhase(int slot, bool ended);
struct ScrollPanTransfer {
  double adjusted_delta = NAN, sheet_scale = NAN, origin_time = NAN;
  std::optional<VelocitySample> previous;
};
bool workerPointerScroll(peach_node node, WorkerPointerScroll phase, double pointer,
                         double time, double x = 0, double y = 0, const PointerGroup* group = nullptr,
                         bool notify = false, bool handoff = false, double coefficient = 0.55,
                         const ScrollPanTransfer& transfer = {}, double animationEpoch = NAN);
bool relayMountedScroll(peach_node node, WorkerPointerScroll phase, double pointer, double time,
                        double x, double y, bool handoff, const ScrollPanTransfer& transfer, double epoch);
bool uikitPanTracks(peach_node node, int pointer);
bool uikitPanWaits(peach_node node);
std::vector<double> pointerWheelTarget(peach_node node);
std::array<double, 2> pointerWheelShift(peach_node node);
bool applyShellSample(peach_node node, double x, double y, std::span<const double> packet);
bool hasJsScrollCallback(peach_node node, int event);
bool hasWorkletScrollDispatcher();
const ControllerAnchor* visibleAnchor(peach_node node);
void setVisibleAnchor(peach_node node, const ControllerAnchor* anchor, bool fromMutation);
peach_node scrollContentNode(peach_node scroll);
peach_node scroll_ancestor(peach_node node, bool local);
peach_node setKeyboardScrollInset(peach_node previous, peach_node editor, double keyboardTop);
void revealKeyboardEditor(peach_node editor, double keyboardTop);
// a model layout reserves the keyboard's final place, so the page's own scroll finds where it will rest.
// ending it leaves the presented offset where it was. returns the scroll view it holds
peach_node beginKeyboardModel(peach_node scroll, peach_node editor, double finalTop);
void endKeyboardModel(peach_node scroll);
// how far the keyboard's slide takes a scroll view's content, nullopt when it has to be laid out on the way
std::optional<double> keyboardTravel(peach_node scroll);
void updateReactKeyboardScroll(int rootSlot, peach_node editor, double keyboardTop, bool settled);
std::optional<std::array<double, 4>> reactKeyboardScrollInsets(peach_node scroll, bool client);
// uikit's adjustedContentInset as the controller resolved it: top, left, bottom, right
std::array<double, 4> adjustedScrollInsets(peach_node scroll);
double pinnedHeaderTop(peach_node scroll);
double pinnedFooterBottom(peach_node scroll);
std::optional<std::pair<double, double>> pinnedSides(peach_node scroll);
double refreshBand(peach_node scroll);
// the part of a scroll view's frame that reaches under bars and the window's edges: top, bottom
std::array<double, 2> unsafeScrollInsets(peach_node scroll);
// the insets swiftui reads: a closed large title no longer counts
std::array<double, 4> reportedScrollInsets(peach_node scroll);
std::vector<ControllerAnchor> mountedAnchorFrames(peach_node scroll);
std::optional<edge_effect::State> readEdgeEffect(const double* data);
bool gestureScrollMatches(int slot, int axis);
bool isGestureScrollActive(int slot);
bool readGestureScrollOffset(int slot, double& x, double& y);
bool setGestureScrollHold(int slot, bool holdX, double x, bool holdY, double y);
void releaseGestureScrollHold(int slot);
const edge_effect::State* edgeEffect(peach_node node);
bool applyEdgeEffect(peach_node node, const double* record);
void setEdgeEffect(peach_node node, const edge_effect::State* edge);
}
