#pragma once

#include "node_table.h"
#include "peach_core.h"
#include "peach_core_dom_text.h"
#include "peach_core_gesture.h"
#include "input/gesture_arena.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

class SkCanvas;
class SkPicture;
template <typename T> class sk_sp;

namespace skia::textlayout {
class Paragraph;
}

namespace peach_text {
class AttributedParagraph;
}

namespace peach_uikit { struct OnePlacement; }
namespace peach_inline { struct CapturedLine; }
namespace peach::frame { enum class ProducerWake; }

namespace peach_text_input {
struct TextField;
}

namespace peach::one {

// a leaf's content drawn by its native owner at the leaf's box origin; null clears it
void publishPicture(int slot, const sk_sp<SkPicture>& picture, bool iosInlineText = false);
bool isOneCore(const peach_core* target);
peach_core* coreHandle();
bool isOneTxn(const peach_txn* txn);
bool isOneSlot(int slot);
// the style record a One view last committed, or null when One does not own the slot
const std::vector<peach_style_entry>* authoredStyle(int slot);
// the inspector's style edits held over a One view, or null when it holds none
const std::vector<peach_style_entry>* styleOverride(int slot);
// a One text node is a DOM text node: the element it sits in holds the style it paints with
int styledElement(int slot);
// lays an inspector's style edit over a One view's own style, kept across the app's later
// commits; a text node keeps its color and type and its element takes the rest. a cleared
// field goes back to the app's value. false when no One view has the tag
bool setStyleOverride(int tag, std::span<const peach_style_entry> set, std::span<const uint32_t> cleared);
// the url of the image a One view shows, or empty
std::string_view imageUrl(int slot);
bool imageLoading(int slot);
std::optional<std::string_view> linkHref(int slot);
// the color a One text leaf paints with, inherited through its document parents
bool textColor(int slot, float out[4]);
// the font size a One text leaf paints with, inherited through its document parents
double textFontSize(int slot);
std::vector<peach_inline::CapturedLine> captureInlineTextLines(int slot, uint8_t& decoration);
bool isMeasuredLeaf(int slot);
// the element whose children a native container's content view holds, or -1
int adoptedOwner(int view);
bool hasAdoptingView(int slot);
int adoptingView(int slot);
int adoptedLayoutOwner(int view);
int adopteeLayoutOwner(int slot);
bool adoptedUsesIntrinsicHeight(int slot);
bool hasSurface(peach_surface surface);
bool surfaceInTransaction(peach_surface surface);
bool cssAnimationActive(peach_surface surface);
int surfaceContainerSlot(peach_surface surface);
int documentParent(int slot);
int documentFirstChild(int slot);
uint64_t cssGeneration();
uint8_t cssInterfaceStyle(int slot);
void markLayoutDirtyForContainer(int slot, int dirtyMask);
void requestFrameForSurface(peach_surface surface);
uint32_t scopeForSurface(peach_surface surface);
bool surfaceDevice(peach_surface surface, peach_device* out);
peach_surface surfaceForNode(peach_node node);
bool inTransaction(peach_surface surface);
bool nodeRelativeRect(peach_node node, peach_node ancestor, peach_rect* out);
bool nodeClientRect(peach_node node, peach_rect* out, bool ignorePresentation = false);
// [localX, localY, pageWidth, pageHeight, pageX, pageY]
bool nodeGeometry(peach_node node, double out[6]);
peach_node findGestureScroll(peach_surface surface, peach_recognizer handle, int axis);
peach_node documentParent(peach_node node);
void flushValues(peach_surface surface);
struct KeyboardMotion {
  peach_rect from, to;
  double progress, transition, time;
};
peach_status updateKeyboardFrame(peach_core*, const peach_rect*, double progress,
                                 const KeyboardMotion* motion, bool external = false);
void markLayoutDirty(peach_node node);
void invalidateLazyFontSlot(int slot);
void requestFrame(peach_surface surface);
void notifyHost();
void clearHostNotifyPending();
// whether a host owner received the request
bool notifyNeedContainerHost(peach_surface surface);
// metrics order: [insetTop, insetRight, insetBottom, insetLeft, frameX, frameY, frameWidth, frameHeight]
peach_status updateSafeArea(peach_node node, const double metrics[8], bool bindSize);

void onAdoptSlot(int slot, peach_node node, peach_node_kind kind);
void onRetireSlot(int slot, peach_node node, bool live);
// drops an adoption the retired slot owned or adopted
void forgetAdoption(int slot);
bool hasAnyAdoption();
peach_status stageUIKitPlacement(peach_txn* txn, uint32_t scope, peach_node view,
                                const peach_uikit::OnePlacement* placement);
void finishUIKitPlacements(bool committed);
void onChildren(int slot, const int32_t* children, size_t count);
void onGuestScopeClosed(peach_surface surface);
// where an insert of a One node under `parent` lands: the host view adopting parent's children, else parent
int adoptedParent(int parent, int child, bool oneTxn);
void onSceneReset();

bool encodeLayout(int slot, bool suppressMinHeight, float* values, uint8_t* units, uint8_t* enums,
                  uint32_t flags);
// a DOM element a system control draws holds that control's view in its own box
void setNativeControl(int slot, bool native);
// a field a platform text view draws shows that view's placeholder, not a generated ::placeholder box
void setPlatformField(int slot, bool attached);
void onLayoutApplied(int slot, bool wasBlock, bool nowBlock, bool inlineBox);
bool isPositionedOverlay(int slot);
bool listOverflowAnchor(int slot);
double listProgress(int slot, uint64_t value);
bool beforeLayout();
bool afterLayoutPass();
bool hasDirtyMeasuredHost();
bool layoutMeasuredHosts();
bool finishLayoutPass(std::span<const peach_node> frames);

void setError(const char* message);
size_t lastError(char* buffer, size_t cap);
bool readImageSize(peach_node node, double& width, double& height);
size_t drainEvents(peach_event* out, size_t cap);
size_t pendingEvents();
void pushEvent(const peach_event& event);
// an app producer about to step the anchored surfaces can service their web wake itself
class PendingFrameStep {
 public:
  explicit PendingFrameStep(frame::ProducerWake wake);
  ~PendingFrameStep();
  PendingFrameStep(const PendingFrameStep&) = delete;
  PendingFrameStep& operator=(const PendingFrameStep&) = delete;

 private:
  std::optional<frame::ProducerWake> previous_;
};

bool framePending();
int stepFrames(double time);

peach_status setDevice(peach_surface surface, const peach_device* device);
void destroySurface(peach_surface surface);

peach_status beginTxn(peach_surface surface, peach_txn** out);
peach_status commitTxn(peach_txn* txn);
void abandonTxn(peach_txn* txn);
peach_status setStyle(peach_txn* txn, peach_node node, const uint8_t* record, size_t len,
                      bool replace);
peach_status setText(peach_txn* txn, peach_node node, const char* utf8, size_t len);
void applyPayload(peach_txn* txn, int slot, const peach_core_scene::Payload& payload,
                  const uint8_t* bytes);

peach_surface inputSurfaceForHit(int slot);
enum class SlotInteraction : uint8_t { none, rawTouch, tap, textInput };
SlotInteraction slotInteraction(int slot);
// whether the hit slot or a parent of it acts on a pointer
bool takesPointer(int slot);
bool selectsRow(int slot);
constexpr uint32_t inputPointerFromAux(uint32_t pointer) { return pointer + 1; }
bool hasActiveInputDrag(peach_surface surface, uint32_t pointer);
bool inputOwnsPan(peach_surface surface, uint32_t pointer, uint8_t direction);
bool trackPendingInputBackPans(peach_surface surface, uint32_t pointer, bool leftward, std::vector<int>& tags);
bool inputPansFailed(peach_surface surface, std::span<const int> tags);
peach_node focusedTextControl();
bool inputTextControlKey(std::string_view key, uint32_t modifiers);
bool keyboardTextField(int slot, peach_text_input::TextField& field);
bool hasTextControlSelection(peach_node node);
std::optional<std::u16string> copyTextControlSelection(peach_node node);
bool editTextControlSelection(peach_node node, std::u16string text, bool paste);
bool replaceTextControlRange(peach_node node, uint32_t start, uint32_t end, std::u16string text);
// one step of an input method's composition over a range of the focused field
bool composeTextControl(peach_node node, peach_dom_edit_kind phase, uint32_t start, uint32_t end,
                        const std::u16string& text);
void queueTextFade(peach_surface surface, peach_node node, size_t start);
bool hasTextSelection(int slot);
void paintTextSelection(int slot, SkCanvas* canvas, double originX, double originY,
                        skia::textlayout::Paragraph* paragraph,
                        peach_text::AttributedParagraph* attributed);
struct PointerHit {
  uint32_t pointer;
  int slot;
  std::optional<uint32_t> companion = std::nullopt;
  peach::input::gesture::Source source = peach::input::gesture::Source::kTouch;
};
peach_status inputPointers(peach_surface surface, peach_pointer_phase phase,
                           const peach_pointer_point* points, size_t count, double timeMs,
                           std::optional<PointerHit> hit = std::nullopt);
peach_wheel_result inputWheel(peach_surface surface, double x, double y, double dx, double dy,
                              double timeMs, uint32_t wheelMode = 0);
peach_status inputHover(peach_surface surface, peach_hover_phase phase, uint32_t pointer, double x,
                        double y, double timeMs, std::optional<int> hit = std::nullopt);

}  // namespace peach::one
