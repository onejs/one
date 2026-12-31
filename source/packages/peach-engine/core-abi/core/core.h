#pragma once

// the core's state shared with the painter a link selects: the closure's Skia
// painter (closure/painter.cpp) or the light web's Skia-free presenter. the
// core owns handles, transactions, layout, input, events and motion; the
// painter owns everything that draws.
#include "../peach_core_closure.h"
#include "../peach_core_leaf.h"
#include "../peach_core_css.h"
#include "../peach_core_focus.h"
#include "../peach_core_list.h"
#include "../peach_core_value.h"
#include "../../native/core/dom/route.h"
#include "../../native/core/txn.h"
#include "../../native/core/list/list.h"
#include "../../native/core/peach_core_text.h"
#include "../../native/core/peach_core_gesture.h"
#include "css.h"
#include "../../native/core/dom/focus.h"
#include "../../native/core/dom/accessibility.h"
#include "../../native/core/value/values.h"
#include "../../native/core/dom/selection.h"
#include "../../native/text/utf8.h"
#include "../../native/core/input/pointer_arena.h"
#include "../../native/core/input/nested_scroll.h"
#include "../../native/core/input/recognizers.h"
#include "../../native/core/resources.h"
#include "../../native/core/input/responder.h"
#ifndef __EMSCRIPTEN__
#include "../../native/core/input/world_target.h"
#endif
#include "../../native/animation/kernel.h"
#include "../../native/layout/layout.h"

#include <map>
#include <memory>
#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <vector>

namespace peach_core_impl {
enum PayloadType : uint32_t { kPayloadStyle = 1, kPayloadText, kPayloadObserve, kPayloadScroll, kPayloadImage, kPayloadRecognizer, kPayloadParagraph, kPayloadList, kPayloadListBind, kPayloadPolyline, kPayloadAccessibility, kPayloadVector, kPayloadCssElement, kPayloadCssSheet, kPayloadFocus, kPayloadInteraction, kPayloadDomListen, kPayloadActivityVisibility, kPayloadTextLink };
struct ScrollContentPadding {
  std::array<float, 4> edges{};
  bool rtl = false;
};
struct CssSnapArea {
  double start[2], end[2];
  uint8_t align[2];
  bool stop;
};
struct CssScroll {
  int32_t slot;
  std::array<double, 2> content{};
  double savedX = 0, savedY = 0;
  uint8_t userAxes = 0, programAxes = 0;
  bool offsetDirty = false;
  bool hostMoving = false;
  bool overflowDirty = false;
  bool snapAreasValid = false;
  std::vector<CssSnapArea> snapAreas;
  std::array<double, 2> wheelStart{};
  double wheelEnd = 0;
};
struct CssSticky {
  int32_t slot, depth = 0, scroll = -1, containing = -1;
  std::array<float, 4> inset;
  std::array<uint8_t, 4> units;
};
struct ScrollAnchor {
  peach_node content;
  uint32_t minIndex;
  double autoscrollToTopThreshold;
  peach_node child = 0;
  double origin = 0;
};
struct LayoutScrollAnchor {
  peach_node node;
  double origin;
  uint64_t style;
  bool horizontal;
};
enum class CssTextPaint : uint8_t { None, Tint, Face, Decoration };
enum class CssInterfaceStyle : uint8_t { Inherit, Light, Dark, SystemLight, SystemDark };
// rare per-node data kept out-of-line so plain nodes stay compact
struct ColdRare {
  std::vector<uint8_t> vector;
  uint64_t vectorRevision = 0;
  std::vector<uint8_t> accessibility;
  uint64_t accessibilityRevision = 0;
  std::vector<peach_style_entry> authoredStyle;
  std::vector<Motion> motions;
};
// per-node data the scene lanes do not hold
struct Cold {
  uint32_t observe = 0;
  // peach_core_focus.h record
  uint32_t focusFlags = 0;
  int32_t tabIndex = 0;
  double fontSize = 14;
  float color[4] = {0, 0, 0, 1};
  std::string text;
  uint64_t inlineTextRevision = 0;
  uint64_t inlineInkRevision = 0;
  CssTextPaint cssTextPaint = CssTextPaint::None;
  std::unique_ptr<ColdRare> rare;
  double localPaintRevision = 0;
  bool hasTransform = false;
  peach_layout::InlineTransformChildren inlineTransformChildren{};
  bool listRow = false;
  const peach_core_style::Authored* layoutStyle = &peach_core_style::kDefaultLayout;
  const peach_core_style::Authored& layout() const { return *layoutStyle; }
  bool layoutDirty = false;
  bool textDirty = false;
  uint8_t userSelect = 0;
  CssInterfaceStyle cssInterfaceStyle = CssInterfaceStyle::Inherit;
  bool paintDirty = false;
  bool textAttachmentClipped = false;
  bool contentsHidden = false;
  bool hiddenByParent = false;
#if defined(__APPLE__)
  bool activityHidden = false;
#endif
  // its text or face changed since the last commit
  bool inlineDirty = false;

  ColdRare& ensureRare() {
    if (!rare) rare = std::make_unique<ColdRare>();
    return *rare;
  }
  const std::vector<uint8_t>& vector() const {
    static const std::vector<uint8_t> kEmpty;
    return rare ? rare->vector : kEmpty;
  }
  uint64_t vectorRevision() const { return rare ? rare->vectorRevision : 0; }
  const std::vector<uint8_t>& accessibility() const {
    static const std::vector<uint8_t> kEmpty;
    return rare ? rare->accessibility : kEmpty;
  }
  uint64_t accessibilityRevision() const { return rare ? rare->accessibilityRevision : 0; }
  const std::vector<peach_style_entry>& authoredStyle() const {
    static const std::vector<peach_style_entry> kEmpty;
    return rare ? rare->authoredStyle : kEmpty;
  }
  const std::vector<Motion>& motions() const {
    static const std::vector<Motion> kEmpty;
    return rare ? rare->motions : kEmpty;
  }
  bool hasMotions() const { return rare && !rare->motions.empty(); }
};
struct Painter;
// the resources extension (native/core/resources.h)
using Resource = peach::resources::Resource;
using ImageDraw = peach::resources::ImageDraw;
using Resources = peach::resources::Store;
struct Intersections;
struct ResizeTargets;
struct PaintStyles;
struct TransformStyles;
struct CssStyle;
struct BorderStyles;
struct ShadowStyles;
struct TextStyles;
struct OutlineStyles;
struct TextModel;
struct VisualStyles;
// the list extension (native/core/list/list.h)
using Lists = peach::list::Lists;
struct LayerStream;
struct Polylines;
struct Values;
struct LayoutBatch {
  bool required = false;
};
enum class CorePhase : uint8_t { Css = 1, Layout = 2 };
using CorePhaseCallback = void (*)(void* user, CorePhase phase, bool begin);
}  // namespace peach_core_impl

struct peach_txn {
  peach_core* core;
  peach_surface surface;
  peach_core_scene::Txn txn;
  peach_node root = 0;
  bool transformUpdate = false;
  bool transformStyleChanged = false;
  bool requiresLayout = false;
  bool textRestyle = false;
  bool deferLayout = false;
  std::vector<peach_node> retiringBranches;
  peach::recognizers::TxnState recognizers;
  std::vector<std::pair<peach_node, uint32_t>> valueOverrides;
  std::unordered_map<peach_node, std::vector<peach_style_entry>> styleSnapshots;
#ifndef PEACH_NO_CSS_CASCADE
  peach_core_impl::CssElementBatch cssElements;
#endif
};

namespace peach_core_impl {
struct StaticTemplate {
  struct Node {
    uint32_t parent, css, cssLength, textLength;
  };
  std::vector<Node> nodes;
  std::vector<uint8_t> bytes;
};

struct Surface {
  TextSelection selection;
  std::unordered_map<uint32_t, StaticTemplate> templates;
  struct HeldWheel {
    uint32_t id;
    double x, y, dx, dy, time;
  };
  peach_device device{};
  // whether content overlays the keyboard, as navigator.virtualKeyboard.overlaysContent asks
  bool keyboardOverlaysContent = false;
  // the root element's color-scheme, which the window behind the page takes too
  CssInterfaceStyle pageStyle = CssInterfaceStyle::Inherit;
  std::array<double, 4> titlebarArea{};
  peach_surface surface = 0;
  peach_node container = 0;
  peach_node root = 0;
  peach_txn* transaction = nullptr;
  peach_core_scene::PayloadStorage transactionPayloads;
  std::optional<LayoutBatch> layoutBatch;
  uint64_t transactionGeneration = 0;
  uint64_t mountAppearanceGeneration = 0;
#if defined(__ANDROID__)
  double nativeScrollGeneration = 0;
#endif
  std::vector<int32_t> nativeScrollNodes;
#if defined(__APPLE__)
  uint32_t hiddenActivityRoots = 0;
  CssClassStrings residentCssClasses;
#endif
  std::vector<int32_t> layoutDirty;
  std::vector<int32_t> transformReparented;
  std::vector<int32_t> textDirty;
  std::vector<peach_node> detachedText;
  std::vector<int32_t> paintDirty;
  std::vector<peach_layout::NativeFrame> layoutFrames;
  // unconditional: host translation units built without PEACH_CORE_GPU share this layout
  struct BackingWrites {
    std::vector<int32_t> slots;
    uint64_t topology = 0;
    size_t paints = 0, scrolls = 0;
    bool recording = false;
  } backingWrites;
  std::set<int32_t> textNodes;
  std::unordered_set<int32_t> recycledImages;
  std::vector<int32_t> cssTextPaint;
  bool drawnEffects = false; // a mounted android scroller holds an effect its views cannot draw
#if defined(__ANDROID__)
  // by slot, what changed since the android mount last read the tree
  std::vector<uint8_t> mountChanges;
  std::vector<int32_t> mountChangedSlots;
#endif
  std::unordered_map<int32_t, peach_core_impl::ScrollAnchor> scrollAnchors;
  std::unordered_map<int32_t, peach_core_impl::LayoutScrollAnchor> layoutScrollAnchors;
  bool captureAnchorsFromFrames = false;
  std::unordered_map<int32_t, double> scrollShifts, scrollKeyboardInsets;
  std::vector<peach_core_impl::CssScroll> cssScrolls;
  struct CssContentExtentCache {
    double left = 0, top = 0, right = 0, bottom = 0;
    double boundsGen = -1, subGen = -1;
    int32_t tag = -1;
    uint8_t key = 0;
  };
  std::vector<CssContentExtentCache> cssContentExtents;
  // a native leaf changed size outside a transaction; the next frame or layout read lays out once
  bool leafLayoutPending = false;
  bool commitLayoutPending = false;
  bool cssTransformOverflowDirty = false;
  bool cssPositionProjectionDirty = false;
  bool intersectionsDirty = true;
  double cssWheelDeadline = std::numeric_limits<double>::infinity();
  struct CssPress {
    uint32_t pointer;
    peach_node hit;
    peach_node target;
    uint8_t delay;
    double releaseAt = std::numeric_limits<double>::infinity();
  };
  std::vector<CssPress> cssPressPending;
  uint32_t cssPressOwner = 0;
  std::vector<peach_core_impl::CssSticky> cssSticky;
  std::vector<int32_t> cssPositionNodes;
  std::vector<uint32_t> cssPositionNodeIndex;
  std::vector<int32_t> cssProjectedNodes;
  std::vector<uint32_t> cssProjectedNodeIndex;
  // refreshCssPositionProjection's per-slot ancestor facts, cleared for visited slots each refresh
  std::vector<uint8_t> cssProjectionFacts;
  std::vector<int32_t> cssProjectionTouched;
  std::vector<int32_t> cssProjectionPath;
  // subtrees whose positioned boxes re-project at the next refresh, short of a full walk
  std::vector<int32_t> cssProjectionRoots, cssProjectionRootsTaken;
  std::vector<uint8_t> cssProjectionScope;
  struct CssProjectionAncestors {
    int containing = -1;
    std::array<int, 2> host{-1, -1}, absoluteHost{-1, -1};
    bool hidden = false;
  };
  std::vector<uint32_t> cssProjectionAncestorIndex;
  std::vector<CssProjectionAncestors> cssProjectionAncestors;
  std::vector<uint32_t> cssProjectionCounts;
  peach_core_impl::CssStyle* cssStyle = nullptr;
  double time = 0;
  std::unique_ptr<peach::input::PointerArena> input;
  // the node under the hovering pointer, from its last hover
  peach_node hoverTarget = 0;
  peach::input::NestedScrolling nested;
  peach::recognizers::Table recognizers;
  peach::input::Responder responder;
  peach_core_impl::Focus focus;
  peach_core_impl::AccessibilityIndex accessibilityIndex;
  bool hostScroll = false;
  bool hostCssScroll = false;
  std::function<void(peach_node, double, double)> requestScroll;
  std::unordered_set<int32_t> inputPagers;
  void* inputPageHost = nullptr;
  bool (*readInputPage)(void*, peach_node, double&, double&) = nullptr;
#ifndef __EMSCRIPTEN__
  std::unordered_map<peach_node, std::shared_ptr<peach::hit::WorldTarget>> worlds;
  std::unordered_map<uint32_t, peach_node> worldPointers;
#endif
  size_t wheelObservers = 0;
  std::vector<HeldWheel> heldWheels;
  uint32_t nextHeldWheel = 0;
  peach_core_impl::LayerStream* layerStream = nullptr;
  peach_core_impl::Lists* lists = nullptr;
  peach_core_impl::Intersections* intersections = nullptr;
  peach_core_impl::ResizeTargets* resizeTargets = nullptr;
  std::set<uint32_t> dirtyValues;
  std::array<peach_value, 14> platformValues{};
  size_t pendingEvents = 0;
};
}

struct peach_core {
  peach_surface nextSurface = 1;
  peach_core_impl::Surface detached;
  std::map<peach_surface, std::unique_ptr<peach_core_impl::Surface>> surfaces;
  peach_core_impl::Surface* active = &detached;
  peach_host_services services{};
  peach_app_state appState = PEACH_APP_ACTIVE;
  uint64_t topologyRevision = 0;
  // of every node's accessibility record
  uint64_t accessibilityRevision = 0;
  std::unique_ptr<peach_core_scene::Table> table;
  peach_core_style::LayoutPool layoutStyles;
  std::vector<peach_core_impl::Cold> cold;
  std::unordered_map<peach_node, std::string> textLinks;
  peach_core_impl::DomTextFields domText;
  peach_core_impl::DomListens domListen;
  std::unordered_map<int32_t, peach_core_impl::ScrollContentPadding> scrollContentPadding;
  peach_core_impl::CssState css;
  // data-one-id and data-one-ignore by slot (peach_core_accessibility.h)
  peach_core_impl::InteractionTags interactionTags;
  std::vector<peach_event> events;
  peach_core_impl::Resources* resources = nullptr;
  peach_core_impl::PaintStyles* paintStyles = nullptr;
  peach_core_impl::TransformStyles* transformStyles = nullptr;
  // the keyboard frame as x, y, width and height, empty while hidden
  std::array<double, 4> keyboard{};
  peach_core_impl::BorderStyles* borderStyles = nullptr;
  peach_core_impl::ShadowStyles* shadowStyles = nullptr;
  peach_core_impl::TextStyles* textStyles = nullptr;
  peach_core_impl::TextModel* textModel = nullptr;
  peach_leaf_measurer leafMeasurer{};
  peach_core_impl::OutlineStyles* outlineStyles = nullptr;
  peach_core_impl::VisualStyles* visualStyles = nullptr;
  size_t eventHead = 0;
  peach_core_impl::Painter* painter = nullptr;
  double paintGen = 1, boundsGen = 1;
  peach_nested_scroll_handler nestedHandler = nullptr;
  void* nestedUser = nullptr;
  peach::recognizers::CoreState recognizers;
  // asked when geometry is read: where uikit placed a node a native container hosts (DomTree::hostPlacement)
  std::function<bool(peach_node, double&, double&)> hostPlacement;
  peach_motion_presenter motionPresenter = nullptr;
  void* motionPresenterUser = nullptr;
  peach_property_motion_presenter propertyMotionPresenter = nullptr;
  void* propertyMotionPresenterUser = nullptr;
  peach_core_impl::Polylines* polylines = nullptr;
  peach_core_impl::Values* values = nullptr;
  std::unordered_map<peach_value, uint32_t> jsObservedValues;
  bool jsObservedValuesChanged = false;
  peach_core_impl::CorePhaseCallback phaseObserver = nullptr;
  void* phaseObserverUser = nullptr;
  const char* error = "";
  // the text of an error the core composed, which error points into
  std::string errorText;
};

namespace peach_core_impl {
inline void setCorePhaseObserver(peach_core* core, CorePhaseCallback callback, void* user) {
  if (!core) return;
  core->phaseObserver = callback;
  core->phaseObserverUser = user;
}
struct CorePhaseScope {
  peach_core* core;
  CorePhase phase;
  CorePhaseScope(peach_core* core, CorePhase phase) : core(core), phase(phase) {
    if (core && core->phaseObserver) core->phaseObserver(core->phaseObserverUser, phase, true);
  }
  ~CorePhaseScope() {
    if (core && core->phaseObserver) core->phaseObserver(core->phaseObserverUser, phase, false);
  }
};
void queueCssTextPaint(peach_core* core, int slot, CssTextPaint paint);
peach_status fail(peach_core* core, peach_status status, const char* message);
int slotOf(peach_core* core, peach_node handle);
peach_status hoverInput(peach_core*, peach_surface, peach_hover_phase, uint32_t pointer,
    double x, double y, double time, std::optional<peach_node> target);
peach_wheel_result wheelInput(peach_core*, peach_surface, peach_node subtree,
    double x, double y, double dx, double dy, double time, uint32_t* held);
peach_node scrollAt(peach_core*, peach_surface, peach_node subtree, double x, double y,
    uint32_t horizontal, double* offset, double* viewport, double* extent);
// whether scrolling the box moves the slot, itself included
bool scrollsWith(peach_core*, int box, int slot);
peach_surface nodeSurface(peach_core* core, peach_node handle);
// normalized rgba in unit 0
bool validColor(const peach_closure_style_entry& entry);
void event(peach_core* core, const peach_event& value);
// checks the intersection observer registrations; true when one queued an event
bool intersectionsUpdate(peach_core* core);
void resizeTargetsUpdate(peach_core* core);
void resizeTargetObserve(peach_core* core, peach_node node, bool observe);
void resizeTargetsDestroy(peach_core* core);
void intersectionsDestroy(peach_core* core);
bool domTextSize(peach_core* core, int slot, double width, double* out);
peach_rect projectNodeBox(peach_core* core, int slot, peach_rect box);
bool live(peach_core* core, int slot);
// the element a ::before, ::after or other generated box belongs to; any other slot is its own.
int originSlot(peach_core* core, int slot);
// css direction inherits: the nearest ancestor that sets it decides
bool rightToLeft(peach_core* core, int slot);
uint64_t livenessRevision(peach_core* core);
int capacity(peach_core* core);
int surfaceSlot(peach_core* core, peach_node handle);
bool surfaceOwns(const peach_core* core, int slot);
size_t drainSurfaceEvents(peach_core* core, peach_surface id, peach_event* out, size_t cap);
int domPointerTarget(peach_core*, int slot);
bool domHearsMotion(peach_core*, int slot);
class SurfaceScope {
 public:
  SurfaceScope(peach_core* core, peach_surface id);
  SurfaceScope(peach_core* core, peach_node node);
  ~SurfaceScope();
  explicit operator bool() const { return surface_ != nullptr; }
  SurfaceScope(const SurfaceScope&) = delete;
  SurfaceScope& operator=(const SurfaceScope&) = delete;

 private:
  peach_core* core_;
  peach_surface previous_;
  Surface* surface_;
};
struct HitStyle {
  peach::input::HitStyle input;
  uint32_t mount;
};
HitStyle hitStyle(peach_core* core, int slot);
bool inputPagerPage(peach_core* core, int slot);
bool inputPageOffset(peach_core* core, int slot, double& x, double& y);
void nestedRetire(peach_core* core, peach_node node);
peach_status inputNestedScroll(void* user, int slot, const peach_nested_scroll_event& request,
                              peach_nested_scroll_result& result);
peach_status advance(peach_core* core, double time);
inline double motionTime(const peach_core* core, double time) {
  const auto& services = core->services;
  return services.motion_ms ? services.motion_ms(services.user, time) : time;
}
enum class PaintChange { Content, Transform };
void paintChanged(peach_core* core, int slot, PaintChange change = PaintChange::Content);
void markTextDirty(peach_core* core, int slot);
void markLayoutPaint(peach_core* core, int slot);
// lays out and paints after applied changes; failures report per node, never as a status
void relayout(peach_core* core);
void relayoutAfterFontChange(peach_core* core);
inline void settleLayout(peach_core* core) {
  ++core->css.seen;
  const auto& surface = *core->active;
  if ((surface.commitLayoutPending || surface.leafLayoutPending) &&
      !surface.transaction && !surface.layoutBatch) relayout(core);
}
// consecutive batches lay out once, at the next frame or layout read
void finishLayoutBatch(peach_core* core);
// a scroll node's offset moved, by the core's gesture or the host's scroll
// view; velocity in points per second
void scrolled(peach_core* core, int slot, double x, double y, double vx, double vy, double time,
              peach_scroll_source source, bool native = false, peach_event* deferredMove = nullptr,
              const std::array<double, 2>* reportedOffset = nullptr);
void reportScrollMove(peach_core* core, int slot, double x, double y, double vx, double vy,
                      double time, peach_scroll_source source, peach_event* deferredMove);
CssScroll* cssScrollFor(peach_core* core, int slot);
uint8_t cssSnapAxes(peach_core* core, const CssScroll& scroll);
double cssSnapOffset(peach_core* core, int slot, int axis, double goal, double cross, double start);
void cssSnapWheel(peach_core* core, CssScroll& scroll, double x, double y, double time);
void cssSettleWheels(peach_core* core, double time);
void cssPositionRetire(peach_core* core, int slot);
bool isScrollContainer(peach_core* core, int slot);
struct UserScroll {
  int axes;
  CssScroll* css;
};
UserScroll userScroll(peach_core* core, int slot, bool includeHostViews = false);
// a scroll key's default: the first container from slot outward that can move
// along axis (0 x, 1 y) takes the whole step
bool keyScroll(peach_core* core, int slot, int axis, ScrollStep step, double sign);
// scrolls each container around slot to show its border box, as chromium
// reveals a node that script or a key focused
void revealNode(peach_core* core, int slot);
double scrollContentExtent(peach_core* core, int slot, bool horizontal);
void cssScrollStyleChanged(peach_core* core, int slot);
void cssScrollAndPositionLayoutChanged(peach_core* core, bool containerMoved,
                                       const std::unordered_set<int>* affected);
void takeCssStickyStyle(peach_core* core, int slot);
void cssPositionStyleChanged(peach_core* core, int slot);
void cssProjectedScrollChanged(peach_core* core, int scroll);
void painterStackingParent(int slot, int previous, int parent);
int layerParent(peach_core* core, int slot);
void refreshCssStickyLayout(peach_core* core);
void positionCssSticky(peach_core* core, int changedScroll = -1);
void shiftScroll(peach_core* core, int slot, bool horizontal, double delta, double velocity);
// a scroll by the page's own code
void programScroll(peach_core* core, int slot, double x, double y, bool allowOverflow);
void captureScrollAnchors(peach_core* core, const peach_core_scene::Txn* txn = nullptr);
void captureScrollAnchors(peach_core*, std::span<const peach_layout::NativeFrame>,
                          std::unordered_set<int>& visited);
// focus/focus.cpp
void focusApply(peach_core* core, int slot, uint32_t flags, int32_t tabIndex);
void focusRetire(peach_core* core, int slot);
void focusClear(peach_core* core);
bool takeImageReset(peach_core* core, peach_node node);
void focusCommitted(peach_core* core);
void focusPointers(peach_core* core, peach_pointer_phase phase, std::span<const peach_pointer_point> points,
    int hit, double time, size_t queued);
void restoreScrollAnchors(peach_core* core);
// shared list engine host wrappers (native/core/list/list.h)
Lists* listsCreate();
void listsDestroy(Lists* lists);
void listApply(peach_core* core, int slot, const peach::ListRecord& record);
void listBind(peach_core* core, int slot, uint32_t index);
void listTransition(peach_core* core, int slot, uint32_t flags, const uint8_t* bytes, size_t length);
void listRetire(peach_core* core, int slot);
bool listsPlace(peach_core* core);
bool listsMeasured(peach_core* core);
bool listsScrolled(peach_core* core, int scroll, double vx, double vy, bool nativeViewport,
                   peach_scroll_source source);
void listsPresent(peach_core* core);
void listsScrollPhase(peach_core* core, int scroll, peach_scroll_phase phase, double vx = 0, double vy = 0);
peach::list::Presentation listPresentation(peach_core* core, int slot);
bool listsPending(peach_core* core);
double listNextTrim(peach_core* core);
bool listPinned(peach_core* core, int slot);
void listsFrame(peach_core* core);
peach_status readListItem(peach_core* core, peach_node list, peach::list::ItemTarget& target,
                          peach_list_item_record* out);

// the painter a link supplies
Painter* painterCreate(peach_core* core);
std::span<const int32_t> painterChildOrder(peach_core* core, int slot, std::vector<int32_t>& scratch);
void painterDestroy(Painter* painter);
void painterPurgeTextCaches(peach_core* core);
uint32_t painterExtension(const char* name);
void painterUseDevice(const peach_device& device);
// a new device, before the core adopts it; a failure leaves the surface as it was
peach_status painterDevice(peach_core* core, const peach_device& device);
void painterSurfaceDestroyed(peach_core* core);
void painterRetire(peach_core* core, int slot);
class PainterStyleQueue;
void painterStyle(peach_core* core, int slot, const peach_style_entry& entry, size_t count,
                  PainterStyleQueue* pending = nullptr);
// whether a pending painter batch only queues the field, with no painter write of its own
bool painterStyleQueues(uint32_t field);
void queuePainterStyle(PainterStyleQueue&, const peach_style_entry&, size_t count);
void flushPainterStyles(int slot, PainterStyleQueue&);
bool painterClipContains(int slot, const double* lanes, double x, double y);
void painterStyleLayout(peach_core* core, int slot);
void painterTransformChanged(peach_core* core, int slot);
// a root Text's record after it updated; the painter rebuilds what changed
void painterPrepareText(peach_core* core, int slot);
// a text style names a font family list; the painter may prepare its faces before layout
void painterFontFamily(peach_core* core, uint32_t family);
#if defined(__ANDROID__)
void painterSetDrawnText(peach_core* core, int slot, bool drawn);
#endif
// a text node's frame after layout
void painterText(peach_core* core, int slot, const peach_rect& frame, bool tintOnly = false);
// the utf-8 offset of the character under a point in a root Text's content box
bool painterTextHit(peach_core* core, int slot, double x, double y, size_t* offset);
bool painterInlineCaret(peach_core* core, int slot, double x, double y, size_t* offset);
// the rects a utf-8 byte range occupies in a root Text's content box, in reading
// order: writes up to cap and returns the total
size_t painterTextRects(peach_core* core, int slot, size_t start, size_t end, peach_rect* out, size_t cap);
// a box node's frame after layout
void painterBox(peach_core* core, int slot);
void painterLayoutTextClips(peach_core* core);
void painterBackgroundScroll(int slot, const std::array<double, 2>& extent);
void painterFixedBackgroundsMoved(peach_core* core, int scroll);
bool painterGradientValid(const peach_style_entry& entry, size_t span);
void painterGradient(peach_core* core, int slot, const peach_style_entry& entry, size_t span);
void painterGradientPaint(peach_core* core, int slot, std::vector<double>& paint);
void painterBackgroundTextPaint(peach_core* core, int slot, std::vector<double>& paint);
bool painterInlineFillClip(peach_core* core, int slot, std::vector<double>& paint);
bool painterInlineBorder(peach_core* core, int slot, std::vector<double>& paint);
bool painterBorderImagePaint(peach_core* core, int slot, std::vector<double>& paint);
#if defined(__APPLE__) || defined(__ANDROID__)
void painterLayerMasks(peach_core* core, int slot, std::vector<double>& paint);
#endif
bool painterFilterFill(peach_core* core, int slot, std::vector<double>& paint);
// an image node's resource, style, box or fade changed
void painterImage(peach_core* core, int slot);
// the host decoded a loading resource; rgba holds width * height
// unpremultiplied pixels when the painter rasters them itself
using ReadImagePixels = std::function<void(uint8_t*, size_t)>;
peach_status resourceDecoded(peach_core* core, peach_resource id, uint32_t width, uint32_t height,
    ReadImagePixels read);
peach_status painterDecoded(peach_core* core, const Resource& resource, const uint8_t* rgba,
    size_t len, ReadImagePixels read);
peach_status painterEncoded(peach_core* core, Resource& resource, const uint8_t* bytes, size_t len);
void painterResourceSettled(peach_core* core, peach_resource id);
void painterDropped(peach_core* core, peach_resource id);
bool painterCssFonts(peach_core*, std::span<const CssFontSource>);
std::optional<double> painterCssFontMetric(peach_core*, std::string_view family, double size,
    int weight, bool italic, CssFontMetric);
bool painterViewTransitionActive(const peach_core*);
// whether every live node can paint (text needs a font)
bool painterReady(peach_core* core);
// whether the painter moves host scroll content as a retained layer, as a native scroll view does
bool painterCompositesScroll(peach_core* core);
#if defined(PEACH_CORE_GPU)
void painterScrollMoved(peach_core* core, int slot);
#endif
peach_status painterFrame(peach_core* core, double time);

Resources* resourcesCreate();
void resourcesDestroy(Resources* resources);
Resource* resourceOf(peach_core* core, peach_resource id);
bool loadResource(peach_core* core, Resource& resource);
void showImage(peach_core* core, int slot, peach_resource image);
void imageRetire(peach_core* core, int slot);
peach_resource imageShown(peach_core* core, int slot);
bool imageStyleValid(const peach_closure_style_entry& entry);
bool imageStyle(peach_core* core, int slot, const peach_closure_style_entry& entry);
bool imageDraw(peach_core* core, int slot, ImageDraw& out);
bool imagePixelated(peach_core* core, peach_node node);
void imagesFrame(peach_core* core);
bool imagesAnimating(peach_core* core);

void recognizerApply(peach_core* core, int slot, uint32_t change);
void recognizersRetire(peach_core* core, int slot);
void recognizersReset(peach_core* core);
void recognizersCommitted(peach_core* core, peach_txn* txn);
void recognizersAbandoned(peach_txn* txn);
// commits a streaming commit's staged subtrees detached, holding back restyle and layout
bool txnCommitDetached(peach_txn* txn);
void recognizerEvent(void* user, int slot, const peach::input::gesture::Event& gesture);
void recognizerPointers(void* user, int tag, peach_pointer_phase phase,
                        const peach_pointer_point* points, size_t count, double time,
                        bool content_touch);
}  // namespace peach_core_impl
