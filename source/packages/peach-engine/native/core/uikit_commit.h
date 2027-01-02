#ifndef PEACH_UIKIT_COMMIT_H_
#define PEACH_UIKIT_COMMIT_H_

#include "peach_core.h"
#include <cstddef>
#include <memory>
#include <optional>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach_pixel_surface { struct Entry; }

namespace peach_uikit {
inline uint64_t readinessRevision = 0;
// a display frame stepped for playback alone (display links, forever-repeating
// animations), whose commits do not hold readiness
inline bool playbackFrame = false;
bool isPlaybackMovedNode(peach_node node);
void forgetPlaybackMovedNode(peach_node node);

// little-endian version, flags, record count, then 8-byte aligned records
// with a kind, payload size and generation-checked node handle
inline constexpr uint16_t kVersion = 1;
// a packet holding only the changes of a re-arming timer's playback, which
// readiness does not wait on, as a playback frame's
inline constexpr uint16_t kPlaybackPacket = 1;
inline constexpr uint32_t kHeaderBytes = 8;
inline constexpr uint32_t kMaxBytes = 64 * 1024 * 1024;
inline constexpr uint64_t kGuestNode = uint64_t{1} << 63;
inline constexpr uint32_t kHostedRootCreate = uint32_t{1} << 31;
inline constexpr uint32_t kDetachedRootCreate = uint32_t{1} << 30;
// the kUIKitCommit hot op's scope operations, shared by the core and every host
namespace scope_op {
enum Code : uint8_t {
  open, bind, unbind, close, commit, setInput, bindInput, hasInput,
  scrollFramePending, stepScrollFrame, setScrollSlots, publishPointerScroll,
  resolveGuest, bindText = 14, measureHosted, setDisplayFrame,
  setDisplayDemand, attachPixelSurface, detachPixelSurface, setScrollArena = 21, setPropsBank,
};
}
peach_status rasterReadback(uint32_t scope, std::span<uint8_t> packet);
peach_status measureParagraph(uint32_t scope, uint64_t reference, double width, uint32_t lines,
                              double (&size)[2]);

enum class Field : uint32_t {
  frame = 1, style, text, scroll, clearFrame, create, insert, release, reset, layer, contents,
  transform = 12, mask, shadowPath, recognizer, control, animation, accessibility, interactiveGlass, eventSlot, symbol,
  splitView = 24, path, sizeEvent,
  textFocus = 28, longPressSlot,
  canvas = 40, canvasImage = 41,
  chartPlot = 45, chartMarks = 46, chartAxes = 47, chartLegend = 48, chartAccessibility = 49,
  lazyObservations = 50,
  layoutReadback = 55,
  lifecycle = 60,
  presence = 65,
  metalEffect = 70, materialEffect = 71, maskComposition = 72, textTraits = 73, geometryEffect = 74,
  frameworkHost = 75, portalHost, overAppPortal,
  hostMetadata = 80, inputTarget = 81, touchCancellation = 86, touchClaim = 87, keyboardOffset = 88,
  bitmap = 82, bitmapRelease = 83, bitmapContents = 84, onePlacement = 85,
  layerAnimation = 90, layerAnimationRemove = 91, layerModel = 93, geometryReader = 94,
};

struct Layer {
  double opacity, shadowOpacity, z;
  uint32_t clipsToBounds, reserved;
};

// variable tails are inline, with offsets measured from the start of their own record
struct Transform { double rows[4][4]; };
struct Mask { uint64_t node; };
struct Recognizer { uint64_t identity; }; // followed by recognizerRecord bytes
struct Control { uint32_t kind, fieldCount; }; // doubles, then utf-8 text
enum class AnimationCurve : uint32_t { cubicBezier, spring, fluidSpring, circularIn, circularOut, circularInOut };
struct Animation {
  uint32_t styleField;
  AnimationCurve curve;
  double delaySeconds, durationSeconds;
  double parameters[4]; // x1,y1,x2,y2 or mass,stiffness,damping,initial velocity (playback speed for fluid, 0 = 1x)
};
struct RepeatAnimation {
  Animation base;
  double outerDelaySeconds = 0;  // runs once before leg 0; base.delaySeconds runs before each forward leg
  double repeatCount = 1;        // 1 = single leg, finite > 1 = leg count incl. return legs, INFINITY = forever
  uint32_t autoreverses = 0;     // 1 = odd legs reverse with zero per-leg delay
  uint32_t reserved = 0;
};
struct EventSlot { uint32_t root, handler; };
struct PressEvents { EventSlot action; uint32_t pressIn, pressOut, repeats, tap; };
struct LongPressSlot { EventSlot event; double delayMs, maximumDistance; };
enum class InputTargetKind : uint32_t { clear, touch, scroll, hitTest };
struct InputTarget { uint32_t root; InputTargetKind kind; };
enum class OnePlacementRole : uint32_t { hostView = 1, contentView };
struct OnePlacement {
  OnePlacementRole role;
  uint32_t reserved;
  peach_node oneNode, hostContentNode;
};
static_assert(sizeof(OnePlacement) == 24);
static_assert(sizeof(InputTarget) == 8);
// the process surface a later contents record names by image id
struct Bitmap { uint32_t id, format, slot, revision; };
struct BitmapRelease { uint32_t id, reserved; };
enum class ContentsMode : uint32_t {
  stretch, nineSlice, tile, sourceRect, sourceRectNearest,
  stretchNearestMagnification, nineSliceNearestMagnification, tiledSourceRect,
  stretchNearestMinification, nineSliceNearestMinification, stretchNearest, nineSliceNearest,
  stretchTrilinear, nineSliceTrilinear, stretchTrilinearNearest, nineSliceTrilinearNearest,
  liveWithAlpha,
};
// an image node's layer contents drawn into its frame; bitmap 0 with a
// nonempty UTF-8 live image URI appended selects a shared frame instead.
struct BitmapContents {
  uint32_t bitmap;
  ContentsMode mode;
  double scale;
  double slice[4]; // tile insets in points (left, top, right, bottom), otherwise a unit rect
  double tint[4];
  double multiplier[4];
};
static_assert(sizeof(Transform) == 128 && sizeof(Mask) == 8 && sizeof(Recognizer) == 8);
static_assert(sizeof(Control) == 8 && sizeof(Animation) == 56 && sizeof(RepeatAnimation) == 80 && sizeof(EventSlot) == 8);
static_assert(sizeof(PressEvents) == 24 && sizeof(LongPressSlot) == 24);
static_assert(sizeof(Bitmap) == 16 && sizeof(BitmapRelease) == 8 && sizeof(BitmapContents) == 112);

struct TouchSample {
  uint32_t id;
  uint32_t device = 0; // low two bits: 0 direct, 2 mouse, 3 pen. upper bits: pressed mouse buttons.
  double x, y;
};

struct PanSample {
  uint32_t pointer;
  uint32_t reserved = 0;
  double x = 0, y = 0;
};

enum class Input : uint32_t {
  touch, pan, beginDrag, scroll, endDrag, rest, zoom, editor, momentumBegin, scrollToTop, action,
  scrollPhaseChange, accessibilityEnabled, devicePose, keyboardPresentation = 14,
  flushTouchMoves = 17, geometryChanges, scrollTarget, hitTest, clipboard = 21, wheel, observeTouch,
};
static_assert(static_cast<uint32_t>(Input::action) == 10);
static_assert(static_cast<uint32_t>(Input::accessibilityEnabled) == 12);
static_assert(static_cast<uint32_t>(Input::devicePose) == 13);
static_assert(static_cast<uint32_t>(Input::keyboardPresentation) == 14);
static_assert(static_cast<uint32_t>(Input::flushTouchMoves) == 17);
static_assert(static_cast<uint32_t>(Input::clipboard) == 21);
static_assert(static_cast<uint32_t>(Input::wheel) == 22);
static_assert(static_cast<uint32_t>(Input::observeTouch) == 23);
inline constexpr uint32_t kBatchTouchMovePhase = (1u << 31) | 1u;
inline constexpr uint32_t kAccessibilityLabelsOnly = 1;
inline constexpr uint32_t kBatchScrollMovePhase = 1u << 31;
inline constexpr uint32_t kFrameScrollDeferPhase = 1u << 30;
inline constexpr uint32_t kSystemGesturePossiblePhaseBit = 1u << 30;
// not a phase of the finger: a scroll view around the touched view began to drag with it
inline constexpr uint32_t kScrollTookTouchPhase = 4;
inline constexpr uint32_t kTouchCapabilitiesQuery = 1;
inline constexpr int32_t kTouchCapabilitiesWithSystemGesture = 2;
inline constexpr int32_t kTouchCapabilitiesWithFrameScrollDefer = 3;
inline constexpr int32_t kTouchCapabilitiesWithDevice = 4;
inline constexpr int32_t kTouchCapabilitiesWithWheel = 5;
inline constexpr int32_t kTouchCapabilitiesWithObserver = 6;

struct InputHeader {
  uint32_t version, operation, root, phase;
  uint64_t handle;
};
static_assert(sizeof(InputHeader) == 24);

enum class KeyboardPhase : uint32_t {
  willShow, didShow, willChangeFrame, didChangeFrame, willHide, didHide,
};
struct KeyboardPresentation {
  peach_rect begin, end;
  double durationSeconds, ageSeconds;
};
static_assert(sizeof(KeyboardPresentation) == 80);
// clear and revert use replace's response. revert undoes, or redoes when its range ends at 1.
enum class EditorInput : uint32_t { replace, read, select, focus, blur, submit, clear, revert };
// fourth word of a guest editor replacement, read by SwiftNativeTextInput.
enum class EditorEdit : uint32_t { replace, mark, commit, key, paste };
bool ownsEditor(peach_node node);
// an editor that keeps its text on one line, as its control record says
bool ownsLineEditor(peach_node node);
void setClipboardText(peach_node node, std::string_view utf8);

// the views around an input root that could take its touch, nearest first
using InputParents = std::shared_ptr<const std::vector<peach_node>>;
peach_node inputRoot(int hitSlot, InputParents* parents = nullptr);
// a touch outlives the view it landed in, such as a row that scrolls away and is reused
peach_node liveInputRoot(peach_node root, const InputParents& parents);
uint32_t inputScope(peach_node node);
bool receivesInput(peach_node node);
// has apps read the labels they left unread while drawing. a client connects; an inspection only reads, from apps that drew since the last read.
// true when an app had something unread
bool enableAccessibility(bool connect = true);
InputTargetKind inputTargetKind(peach_node node);
bool ownsNode(peach_node node);
bool hasAction(peach_node node);
bool hasPressEvents(peach_node node);
// holding the node repeats its action
bool repeatsPress(peach_node node);
// a control's action rather than a tap gesture's
bool isPress(peach_node node);
// the pointer's held press on a linked app came round again
void repeatSharedPress(uint32_t pointer);
bool activate(peach_node node);
bool setPressed(peach_node node, bool pressed);
std::optional<bool> activateNamed(peach_node node, std::string_view name);
const LongPressSlot* longPress(peach_node node);
bool activateLongPress(peach_node node);
bool dispatchAction(uint32_t scope, EventSlot event, peach_node node, std::string_view payload = {},
                    Input operation = Input::action);
bool scrollFramePending();
bool scrollMotionPending();
int displayFrameDemand();
int displayFrameDemand(uint32_t scope);
uint64_t displayFrameStep(uint32_t scope);
int stepDisplayFrames(bool idle = false);
int stepDisplayFramesForContainerFlush();
bool inFrame();
class FrameScope {
 public:
  FrameScope();
  ~FrameScope();
  FrameScope(const FrameScope&) = delete;
  FrameScope& operator=(const FrameScope&) = delete;
 private:
  bool previous_;
};
bool inScrollFrame();
bool takeSceneScrollRepaint();
std::optional<double> zoomElapsedMs();
int stepScrollFrame(double input, double animation, double epoch, uint32_t layoutRevision);
int publishPointerScroll(uint32_t layoutRevision);
void flushDeferredSceneScroll();
class ScrollLayoutScope {
 public:
  explicit ScrollLayoutScope(uint32_t revision);
  ~ScrollLayoutScope();
 private:
  uint32_t previous_;
};
void setScrollSlots(uint32_t writerSlot, uint32_t readerSlot = 0, uint32_t layoutRevisionSlot = 0);
// the worklet slots this core gives the scroll views it publishes, [base, end)
void setScrollArena(uint32_t base, uint32_t end);
int32_t input(peach_node node, Input operation, uint32_t phase, std::span<std::byte> payload,
              bool permitBatch = false);
void touch(peach_node node, uint32_t phase, double timestamp, std::span<const TouchSample> samples,
           peach_node* hitControl = nullptr, bool permitBatch = true);
// a gesture can remove its hit view while the final event still belongs to its root.
struct WheelInput {
  uint32_t scope = 0, root = 0;
  uint64_t reference = 0;
  enum Result { ignored, admitted, consumed };
  bool bind(peach_node receiver);
  Result send(peach_node receiver, peach_node scroll, uint32_t phase, double timeMs,
              double x = 0, double y = 0, double dx = 0, double dy = 0, bool discrete = false);
};
// a touch another control owns, shown to the app whose content is under it. false once nobody there looks.
// a button, menu or tap gesture under the finger marks the first contact as pressed.
inline constexpr uint32_t kObservedPressPhaseBit = 1u << 8;
uint32_t scopeAround(peach_node hit);
bool observeTouch(uint32_t scope, uint32_t phase, double timestamp, std::span<const TouchSample> samples);
bool deferTouchMoves(bool defer);
void flushDeferredTouchMoves();
bool flushTouchMovesBeforeHit();
constexpr uint32_t kProfileBitmapCopies = 1 << 8;
#ifdef PEACH_GUEST
using SharedInput = int32_t (*)(void*, int32_t);
peach_status openSharedScene(uint64_t process, peach_pixel_surface::Entry* surfaces, uint32_t capacity,
                            std::span<uint8_t> ring, const peach_device& device,
                            SharedInput input, uint32_t& scope);
struct SharedScenePublication {
  peach_status status;
  uint32_t transaction = 0, length = 0;
  bool full = false;
};
SharedScenePublication publishSharedScene(uint32_t scope, uint32_t surface, uint32_t generation,
                                         peach_node root, uint32_t flags);
void closeSharedScene(uint32_t scope);
void requestSharedWake();
#endif
peach_status commit(uint32_t scope, const uint8_t* bytes, uint32_t size,
                    uint32_t* bitmapBytesCopied = nullptr);
struct Packet;
peach_status begin(uint32_t scope, peach_txn** out, Packet* packet = nullptr);
void publish(Packet& packet);
peach_node resolve(uint32_t scope, uint64_t reference);
peach_status create(peach_txn* txn, uint64_t reference, uint32_t kind);
peach_status stagePortalHost(peach_txn*, peach_node, std::string name);
peach_status setPortalTarget(peach_core*, peach_surface, peach_node, std::string name);
peach_status stageOverAppPortal(peach_txn*, peach_node, bool presents);
peach_status release(peach_txn* txn, std::span<const peach_node> nodes);
peach_status reset(peach_txn* txn);
peach_status stageFrame(peach_txn* txn, peach_node node, const peach_rect& frame, bool clear,
                        std::optional<bool> hidden = std::nullopt);
peach_status stageScroll(peach_txn* txn, peach_node node, const uint8_t* data, size_t size);
peach_status stageLayer(peach_txn* txn, peach_node node, const Layer& layer);
peach_status stageContents(peach_txn* txn, peach_node node, peach_node source);
std::vector<uint8_t> bitmapContentsRecord(std::string_view key, const BitmapContents& contents);
peach_status stageEventSlot(peach_txn* txn, peach_node node, PressEvents events);
peach_status stageLongPressSlot(peach_txn* txn, peach_node node, LongPressSlot gesture);
peach_status stageInputTarget(peach_txn* txn, peach_node node, InputTarget target);
peach_status stageSizeEvent(peach_txn* txn, peach_node node, EventSlot event);
bool sizeChanged(peach_node node, double width, double height);
void deliverSizeEvents(std::span<const peach_node> nodes);
peach_status stageTextInput(peach_txn* txn, peach_node node, uint32_t fieldCount,
                           std::span<const uint8_t> record);
peach_status stagePath(peach_txn* txn, peach_node node, std::span<const uint8_t> payload);
void presentPath(int slot, std::span<const uint8_t> payload);
peach_status stageSplitView(peach_txn* txn, peach_node host, std::span<const uint8_t> payload);
void finish(uint32_t scope = 0);
void requestTextFocus(peach_node node, bool focused);
void requestKeyboardSuppressionSync(peach_node node);
void drainTextFocus();
void drainIncomingTextFocus();
bool activeTextEnvironment(double& fontManager, int& flags);
}

#endif
