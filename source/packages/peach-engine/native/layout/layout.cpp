#include "../text/paragraph_dimensions.h"
#include "../text/text_measure.h"
#ifndef PEACH_NO_CSS_CASCADE
#include "../core/style/cascade/value_math.h"
#include "authored_layout.h"
#endif
// the engine's layout node store: one Yoga node per laid-out SootSimNode,
// addressed by slot. the engine writes a node's full effective Yoga style into
// one record (the style, with the engine's React Native wrapper rules already
// folded in) and applies it with one call; Yoga's own setters skip unchanged
// values, so an applied record dirties exactly what changed. structure edits,
// calculation and readback run here, so a layout pass crosses into wasm a few
// times per changed node instead of once per style property and per result.
//
// the record, unit, kind and readback layouts are mirrored by
// src/engine/native-layout.ts; change both in one commit.

#include "../jobs.h"
#include "../core/hot_ops.h"
#include "../core/host_import.h"
#include <emscripten/emscripten.h>
#include <yoga/Yoga.h>
#include <yoga/algorithm/Align.h>
#include <yoga/algorithm/Baseline.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/algorithm/PixelGrid.h>
#include <yoga/node/Node.h>
#include "modules/skparagraph/include/Paragraph.h"

#include "layout.h"
#include "../core/tenant_counters.h"
#include "atomic_flex.h"
#include "layout_tree.h"
#include "../core/input/text_input_runtime.h"
#include "../core/style/slot_records.h"
#include "../core/style/text_style.h"
#include "../core/style/visual_style.h"
#include "../core/style/peach_core_closure_fields.h"
#include "../core/txn.h"
#include "../paint/paint_facts.h"
#include "style_record.h"
#include "block_layout.h"
#include "grid_layout.h"
#include "style_record.h"
#include "../core/node_table.h"
#include "../core/txn.h"
#include "../paint/paint_facts.h"
#include "../core/style/layout_style.h"
#ifndef PEACH_NO_INLINE_LAYOUT
#include "../core/style/border_style.h"
#endif
#include "../core/style/style_entries.h"
#include "../core/scene_slots.h"
#include "../core/one_surface.h"
#include "layout_hooks.h"
#include "../core/style/transform_style.h"
#include "../core/node_record_columns.h"
#include "swift_layout.h"
#ifndef PEACH_NO_SWIFT_LAYOUT
#include "../core/input/scroll_scene.h"
#include "../core/one_safe_area.h"
#include "../core/swift_edge_readbacks.h"
#include "../core/swift_edge_animation.h"
#include "../text/text_host_wasm.h"
#endif
#include "../fatal.h"
#include "../scene_table.h"
#include "../text/metric_policy.h"
#include "../text/text_measure.h"

namespace peach_swift_height {
double fittedYogaHeight(peach_node node, double pixel);
}

extern "C" uint32_t peach_scene_text_children(int slot);
extern "C" const double* peach_scene_absolute_position(int, int, int);
extern "C" int peach_scene_dirty(int slot, int kind, int geometry);

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace facebook::yoga {
// scoped solves share the generation sequence of document solves.
extern std::atomic<uint32_t> gCurrentGenerationCount;
}

#ifdef PEACH_STANDALONE_CORE
extern "C" int peach_layout_run_client(int, int, double, int, double, int) { return 1; }
#else
extern "C" int peach_layout_run_client(int op, int slot, double width, int widthMode, double height, int heightMode);
extern "C" void peach_layout_text_lines_drain();
#endif

namespace {

// record values. lengths first, one unit byte each; then plain numbers.
constexpr int kWidth = 0;
constexpr int kHeight = 1;
constexpr int kMinWidth = 2;
constexpr int kMinHeight = 3;
constexpr int kMaxWidth = 4;
constexpr int kMaxHeight = 5;
constexpr int kFlexBasis = 6;
constexpr int kPadding = 7;    // + YGEdge
constexpr int kMargin = 16;    // + YGEdge
constexpr int kPosition = 25;  // + YGEdge
constexpr int kGap = 34;       // + YGGutter
constexpr int kLengthCount = 37;
constexpr int kFlex = 37;
constexpr int kFlexGrow = 38;
constexpr int kFlexShrink = 39;
constexpr int kAspectRatio = 40;
constexpr int kBorder = 41;  // + YGEdge
constexpr int kValueCount = 50;

// enum bytes, each holding the Yoga enum value
constexpr int kDirection = 0;
constexpr int kFlexDirection = 1;
constexpr int kJustifyContent = 2;
constexpr int kAlignContent = 3;
constexpr int kAlignItems = 4;
constexpr int kAlignSelf = 5;
constexpr int kPositionType = 6;
constexpr int kFlexWrap = 7;
constexpr int kOverflow = 8;
constexpr int kDisplay = peach_layout_style::kRecordDisplay;
static_assert(YGDisplayNone == peach_layout_style::kRecordDisplayNone);
constexpr int kKind = 10;
constexpr int kTextRounding = 11;
constexpr int kBoxSizing = 12;
constexpr int kFloat = 13;
constexpr int kClear = 14;
constexpr int kEnumCount = 15;
// a display beside yoga's: a css block container, which yoga sees as flex
constexpr uint8_t kDisplayBlock = 3;
constexpr uint8_t kDisplayFlowRoot = 4;
constexpr uint8_t kDisplayInline = 5;
constexpr uint8_t kDisplayInlineBlock = 6;

// a length's unit. undefined is Yoga's own unset value (a NaN point).
constexpr uint8_t kUnitUndefined = 0;
constexpr uint8_t kUnitPoint = 1;
constexpr uint8_t kUnitPercent = 2;
constexpr uint8_t kUnitAuto = 3;
std::unordered_map<int32_t, facebook::yoga::StyleValuePool::Calculations> gCssLengthCalculations;

// node kinds the readback treats specially
constexpr uint8_t kKindPortal = 1;

// per-slot flags
constexpr uint8_t kFresh = 1;
constexpr uint8_t kForced = 2;
constexpr uint8_t kPortal = 4;
constexpr uint8_t kPendingReadback = 8;
constexpr uint8_t kWantedChild = 16;
constexpr uint8_t kCssLayout = 32;
constexpr uint8_t kFixedPosition = 64;
constexpr uint8_t kInlineFlex = 128;
constexpr size_t kColdBatchMinNodes = 128;
constexpr size_t kColdInlineMinNodes = 32;
constexpr size_t kColdInlineMinBlocks = 16;

using peach_layout::kOpWrite;
using peach_layout::kOpPortal;
using peach_layout::kOpExit;
using peach_layout::kOpCommitted;
constexpr int kObserveWrite = 1;
constexpr int kObserveExit = 2;
// the transform is the only reason javascript observes the frame. a bounded
// transform on a natively presented node re-resolves its matrices in the
// native commit, so its frame stays native too
constexpr int kObserveTransform = 4;

struct Binding {
  uint64_t node = 0;
  int32_t tag = -1;
  int observers = kObserveWrite | kObserveExit;
  // the placement rules its frame takes (layout_frame.cpp)
  int rules = 0;
  uint32_t preciseOrigin = 0;
  double scale = 1;
  // the device point scale the node was bound with
  double point = 1;
  bool hasFrame = false;
  bool filled = false;
  bool fillsChildren = false;
  bool retainFrame = false;
  bool snapIntrinsicHeight = false;
  float scaleBeforeAbsoluteFrame = -1;
  // the frame the running readback gives the node
  uint32_t stamp = 0;
  double pending[4];
  // a list section's unrounded top and a list cell's pitch
  double memo[2] = {NAN, NAN};
};
constexpr int kRuleSection = 1;
constexpr int kRuleSnapped = 32;
uint32_t gReadbackStamp = 1;
bool gReadingBack = false;
peach_layout::FrameRules gFrameRules = nullptr;
struct Commit {
  int32_t slot;
  int32_t tag;
  double frame[4];
};
std::vector<Binding> gBindings;
std::vector<Commit> gCommits;
size_t gCssNodeCount = 0;
double gCommitResult[3];

// Math.round chooses the positive neighbour at ties, including negative ones.
// yoga stores coordinates as float32, which can put a half-pixel tie just below
// 0.5 (e.g. 53/6 pt at 3x -> 26.499999 px); a binding with scale 0 keeps the
// raw fractional frame.
double roundFrame(double value, double scale) {
  if (scale == 0) return value;
  const double scaled = value * scale;
  const double lower = std::floor(scaled);
  const double fraction = scaled - lower;
  const bool floatTie = fraction >= 0.5 - 1.0 / 1024 && fraction < 0.5 &&
      value == static_cast<float>((lower + 0.5) / scale);
  const double rounded = fraction < 0.5 && !floatTie ? lower : lower + 1;
  return (rounded == 0 && scaled < 0 ? -0.0 : rounded) / scale;
}

// whether javascript must apply the frame itself
bool observesFrame(int32_t slot, const Binding& binding) {
  if (binding.observers & kObserveWrite) return true;
  if (!(binding.observers & kObserveTransform)) return false;
  using namespace peach_scene;
  if (scene_integers[slot * kI32Stride + kTag] != binding.tag)
    return true;
  const int32_t flags = scene_integers[slot * kI32Stride + kFlags];
  return !(flags & kPresentationStyle) || !(flags & kTransformStyle) ||
      (flags & kTransformUnbounded);
}

// the binding lays its own frame over the authored style (yoga-layout.ts
// syncStyleRecord): kind bits in the low byte of its flags, then the fixed
// size and the layout hook's placement edges where their flag is set. apply
// consumes it, so a record encoded without one lays nothing over its style
constexpr uint32_t kBindStretchWidth = 1 << 8;
constexpr uint32_t kBindPortalFrame = 1 << 9;
constexpr uint32_t kBindFilled = 1 << 10;
constexpr uint32_t kBindScroll = 1 << 11;
constexpr uint32_t kBindSized = 1 << 12;
constexpr uint32_t kBindPlaced = 1 << 13;  // << left, right, top, width, height
constexpr uint32_t kBindRetainFrame = peach_core_scene::HookPlacement::kRetainFrame * kBindPlaced;
constexpr uint32_t kBindAbsoluteFrame = peach_core_scene::HookPlacement::kAbsoluteFrame * kBindPlaced;
enum BindLane { kBindFlags, kBindWidth, kBindHeight, kBindPlacement, kBindLanes = 8 };

struct Record {
  float values[kValueCount];
  uint8_t units[kLengthCount];
  uint8_t enums[kEnumCount];
  double symbolGuides[2];
  double binding[kBindLanes];
};
static_assert(offsetof(Record, symbolGuides) == 256);
static_assert(offsetof(Record, binding) == 272);

using peach_layout::Readback;

Record gRecord;
struct FixedSize { float width = NAN, height = NAN; };
std::vector<FixedSize> gFixedSizes;
std::vector<int8_t> gCssScrollAxes;
constexpr int kSplitDepth = 40;
uint64_t gSplitShape = 1;
// a nonnegative height is exact, otherwise -height - 1 is the depth reached so far.
std::vector<int8_t> gSplitSubtreeHeights;
uint64_t gNextInlineRevision = 0;
std::vector<uint64_t> gInlineRevisions;
struct Split { int32_t slot; int depth; };
struct SplitPlan { uint64_t shape = 0; std::vector<Split> picks; };
std::unordered_map<int32_t, SplitPlan> gSplitPlans;

FixedSize fixedRecordSize() {
  const auto& r = gRecord;
  if (r.units[kWidth] != kUnitPoint || r.units[kHeight] != kUnitPoint ||
      !std::isfinite(static_cast<double>(r.values[kWidth]) + r.values[kHeight])) return {};
  for (const int field : {kFlex, kFlexGrow, kFlexShrink})
    if (r.values[field] != 0 && !std::isnan(r.values[field])) return {};
  if (r.units[kFlexBasis] != kUnitAuto &&
      !(r.units[kFlexBasis] == kUnitPoint && std::isnan(r.values[kFlexBasis]))) return {};
  if (std::isfinite(r.values[kAspectRatio])) return {};
  for (int field = kMinWidth; field <= kPadding + YGEdgeAll; ++field)
    if (field != kFlexBasis && r.units[field] > kUnitPoint) return {};
  if (r.enums[kDisplay] == YGDisplayNone || r.enums[kDisplay] == YGDisplayContents) return {};
  return {r.values[kWidth], r.values[kHeight]};
}
float gScratch[4];
std::vector<YGNodeRef> gNodes;
unsigned gYogaNodeCount = 0;
unsigned gFreshYogaNodeCount = 0;

// a node that draws by direction (an auto-mirrored glyph, a flippable symbol)
// paints in the direction yoga resolved for it: its own direction style, else
// its owner's, down from the root's. returns 1 when that flips its paint
int32_t syncDirection(int32_t slot) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  using namespace peach_paint;
  const PaintValue& directional = nodeProps(slot).get("peachDirectional");
  if (directional.kind != kBoolean || directional.number == 0 ||
      static_cast<size_t>(slot) >= paintNodeFacts.size()) return 0;
  const bool rtl = YGNodeLayoutGetDirection(gNodes[slot]) == YGDirectionRTL;
  uint32_t& flags = paintNodeFacts[slot].flags;
  if (((flags & kNodeRtl) != 0) == rtl) return 0;
  flags ^= kNodeRtl;
  return 1;
#else
  return 0;
#endif
}
constexpr int kMeasureText = 1;
constexpr int kMeasurePaper = 2;
constexpr int kMeasureZeroProposal = 4;
constexpr int kMeasureStretch = 8;
constexpr int kMeasureLineEvents = 16;
constexpr int kMeasureHeightProposal = 32;
constexpr int kMeasureWidestLine = 128;
constexpr double kUnbounded = 9007199254740991.0;
// a measure mode beside yoga's: swiftui text keeps only the lines that fit the height
constexpr int32_t kMeasureModeLines = 3;
using TextRecipe = peach_text::ParagraphDimensionPolicy;
struct TextMeasure {
  int policy = 0;
  double scale = 1;
  double maxWidth = NAN;
  double maxHeight = NAN;
  double width = 0;
  double height = 0;
  uint32_t revision = 0;
  bool cached = false;
  int widthMode = YGMeasureModeUndefined;
  int heightMode = YGMeasureModeUndefined;
  std::array<double, 2> baselines = {NAN, NAN};
  double firstLineAscender = NAN;
  // the text's size with no width bound, at fitRevision
  double fitWidth = NAN;
  double fitHeight = 0;
  uint32_t fitRevision = 0;
};
peach_layout::HostMeasure gHostMeasure = nullptr;
void* gHostMeasureUser = nullptr;
bool gHostMeasureFailed = false;
#ifndef PEACH_NO_SWIFT_LAYOUT
bool gSynchronousClientMeasure = false;
bool gSyncClientMeasureFailed = false;
#endif
std::vector<TextMeasure> gTextMeasures;
struct HostMeasurement {
  double width, height;
  int widthMode, heightMode;
  double measuredWidth, measuredHeight;
  std::array<double, 2> baselines;
  double firstLineAscender;
};
struct HostMeasureAlternates {
  uint32_t revision = 0;
  uint8_t count = 0;
  uint8_t next = 0;
  std::array<HostMeasurement, 3> entries;
};
// the primary entry also holds the most recently requested baselines.
std::unordered_map<int32_t, HostMeasureAlternates> gHostMeasureAlternates;
std::unordered_map<int32_t, std::shared_ptr<skia::textlayout::Paragraph>> gTextParagraphs;
std::unordered_map<int32_t, TextRecipe> gTextRecipes;
std::unordered_map<int32_t, std::function<std::shared_ptr<skia::textlayout::Paragraph>()>> gTextBuilders;
struct TextMetadata {
  uint32_t revision;
  double height;
};
std::unordered_map<int32_t, TextMetadata> gTextMetadata;
struct SuppliedMeasure {
  double width;
  int32_t widthMode;
  float height;
  int32_t heightMode;
  double measuredWidth;
  double measuredHeight;
  bool cacheable;
#ifndef PEACH_NO_SWIFT_LAYOUT
  peach_swift::Baselines baselines;
  double firstLineCenter;
#endif
};

// a pass looks answers up by slot, and a pass over a large tree holds thousands
std::unordered_map<int32_t, std::vector<SuppliedMeasure>> gSuppliedMeasures;
std::vector<double> gMeasureRequests;
struct SwiftTextPlacement {
  double width;
  int32_t widthMode;
  double height;
  int32_t heightMode;
  double placedWidth;
  double placedHeight;
};
using SwiftTextPlacements = std::unordered_map<int32_t, SwiftTextPlacement>;
SwiftTextPlacements* gSwiftTextPlacements = nullptr;
bool* gClientTextPublish = nullptr;
// each slot's offsets into gMeasureRequests
std::unordered_map<int32_t, std::vector<size_t>> gRequestedMeasures;

static void clearMeasureRequests() {
  gMeasureRequests.clear();
  gRequestedMeasures.clear();
}

static bool matchValue(double a, double b) {
  return a == b || (std::isnan(a) && std::isnan(b));
}

static const SuppliedMeasure* findExactMeasure(int32_t slot, double width, int32_t widthMode, float height, int32_t heightMode) {
  const auto found = gSuppliedMeasures.find(slot);
  if (found == gSuppliedMeasures.end()) return nullptr;
  for (const auto& item : found->second) {
    if (matchValue(item.width, width) &&
        item.widthMode == widthMode &&
        matchValue(item.height, height) &&
        item.heightMode == heightMode) {
      return &item;
    }
  }
  return nullptr;
}

// swiftui stacks probe a text at many heights. a height bound only cuts lines,
// so a text that fits a bound unbounded measures the same under it: such texts
// ask javascript once without a bound and again only for a bound they overflow
static bool boundsOnlyCutLines(int32_t slot, int32_t heightMode) {
  if (heightMode == kMeasureModeLines || heightMode == YGMeasureModeUndefined || slot < 0 ||
      static_cast<size_t>(slot) >= gTextMeasures.size()) return false;
  const int policy = gTextMeasures[slot].policy;
  return (policy & kMeasureText) && !(policy & (kMeasureHeightProposal | peach_layout::kMeasureHost));
}

static const SuppliedMeasure* findSuppliedMeasure(int32_t slot, double width, int32_t widthMode, float height, int32_t heightMode) {
  if (const SuppliedMeasure* exact = findExactMeasure(slot, width, widthMode, height, heightMode)) return exact;
  if (!boundsOnlyCutLines(slot, heightMode)) return nullptr;
  const SuppliedMeasure* unbounded = findExactMeasure(slot, width, widthMode, NAN, YGMeasureModeUndefined);
  return unbounded && unbounded->measuredHeight <= static_cast<double>(height) + 1e-3 ? unbounded : nullptr;
}

static void requestMeasure(int32_t slot, double width, int32_t widthMode, float height, int32_t heightMode) {
  if (boundsOnlyCutLines(slot, heightMode) && !findExactMeasure(slot, width, widthMode, NAN, YGMeasureModeUndefined)) {
    height = NAN;
    heightMode = YGMeasureModeUndefined;
  }
  const double dSlot = static_cast<double>(slot);
  const double dWidthMode = static_cast<double>(widthMode);
  const double dHeight = static_cast<double>(height);
  const double dHeightMode = static_cast<double>(heightMode);
  auto& requested = gRequestedMeasures[slot];
  for (const size_t i : requested) {
    if (matchValue(gMeasureRequests[i + 1], width) &&
        gMeasureRequests[i + 2] == dWidthMode &&
        matchValue(gMeasureRequests[i + 3], dHeight) &&
        gMeasureRequests[i + 4] == dHeightMode) {
      return;
    }
  }
  requested.push_back(gMeasureRequests.size());
  gMeasureRequests.push_back(dSlot);
  gMeasureRequests.push_back(width);
  gMeasureRequests.push_back(dWidthMode);
  gMeasureRequests.push_back(dHeight);
  gMeasureRequests.push_back(dHeightMode);
}
std::vector<uint8_t> gFlags;
std::vector<uint8_t> gLayoutSampledStyle;
std::unordered_set<int32_t> gPortals;
std::unordered_set<int32_t> gTransitionRoots;
// children a split set aside for its parent's calculate, by split slot
std::unordered_map<int32_t, std::vector<facebook::yoga::Node*>> gSplitChildren;
std::vector<int32_t> gFreedNodes;
std::vector<int32_t> gChildrenInput;
std::vector<int32_t> gRemovedChildren;
std::vector<facebook::yoga::Node*> gDesiredChildren, gAddedChildren;

struct AlignmentGuide {
  int axis;
  double value;
  double fraction;
  double scale;
  float margin = NAN;
  bool pending = true;
};
std::unordered_map<int32_t, AlignmentGuide> gAlignmentGuides;
std::unordered_set<YGNodeRef> gAlignmentOwners;

struct VerticalGuide {
  uint8_t flags = 0;
  double symbol[2] = {NAN, NAN};
  double text[3] = {NAN, NAN, NAN};
  double offset = 0;
  double margin = 0;
  YGValue top = {YGUndefined, YGUnitUndefined};
};
std::vector<VerticalGuide> gVerticalGuides;
std::vector<int32_t> gVerticalRows;
std::unordered_set<int32_t> gGuideOffsets;

int32_t slotOf(YGNodeConstRef node);
void forceSubtree(YGNodeRef root, const std::unordered_set<int32_t>* changedTrees = nullptr);

bool inFlowGuide(YGNodeRef node) {
  return YGNodeStyleGetDisplay(node) != YGDisplayNone &&
      YGNodeStyleGetPositionType(node) != YGPositionTypeAbsolute;
}

struct TextGuide { double value = 0; int kind = 0; };

TextGuide explicitTextGuide(YGNodeRef node, int kind) {
  const int32_t slot = slotOf(node);
  const VerticalGuide& guide = gVerticalGuides[slot];
  if (kind == 2 && (guide.flags & 32)) return {0, 1};
  if (guide.flags & 64) {
    const double value = guide.symbol[kind == 1 ? 0 : 1];
    return {value, std::isnan(value) ? 2 : 1};
  }
  if (guide.flags & 128) {
    const double value = guide.text[kind - 1];
    return {value, std::isnan(value) ? 0 : 1};
  }
  TextGuide found;
  for (size_t index = 0; index < YGNodeGetChildCount(node); ++index) {
    YGNodeRef child = YGNodeGetChild(node, index);
    if (!inFlowGuide(child)) continue;
    const TextGuide childGuide = explicitTextGuide(child, kind);
    if (childGuide.kind == 2) return childGuide;
    if (!childGuide.kind) continue;
    const double at = roundFrame(YGNodeLayoutGetTop(child), gBindings[slotOf(child)].scale) + childGuide.value;
    if (!found.kind) found = {at, 1};
    else found.value = kind == 3 ? std::max(found.value, at) : std::min(found.value, at);
  }
  return found;
}

void restoreGuideMargin(YGNodeRef node, const VerticalGuide& guide) {
  if (guide.top.unit == YGUnitPercent) YGNodeStyleSetMarginPercent(node, YGEdgeTop, guide.top.value);
  else if (guide.top.unit == YGUnitAuto) YGNodeStyleSetMarginAuto(node, YGEdgeTop);
  else YGNodeStyleSetMargin(node, YGEdgeTop, guide.top.value);
}

bool alignVerticalGuides(YGNodeRef root) {
  bool moved = false;
  for (auto entry = gGuideOffsets.begin(); entry != gGuideOffsets.end();) {
    const int32_t slot = *entry;
    VerticalGuide& guide = gVerticalGuides[slot];
    YGNodeRef node = gNodes[slot];
    YGNodeRef owner = YGNodeGetOwner(node);
    if (owner && ((gVerticalGuides[slotOf(owner)].flags >> 3) & 3) && inFlowGuide(node)) {
      ++entry;
      continue;
    }
    guide.offset = 0;
    restoreGuideMargin(node, guide);
    forceSubtree(node);
    entry = gGuideOffsets.erase(entry);
    moved = true;
  }
  for (const int32_t slot : gVerticalRows) {
    YGNodeRef row = gNodes[slot];
    bool inRoot = false;
    for (YGNodeRef at = row; at; at = YGNodeGetOwner(at)) {
      if (at == root) { inRoot = true; break; }
    }
    if (!inRoot) continue;
    const int kind = (gVerticalGuides[slot].flags >> 3) & 3;
    bool boxCentered = false;
    const size_t count = YGNodeGetChildCount(row);
    for (size_t index = 0; index < count; ++index) {
      YGNodeRef child = YGNodeGetChild(row, index);
      if (inFlowGuide(child) && explicitTextGuide(child, kind).kind == 2) boxCentered = true;
    }
    const auto childGuide = [&](YGNodeRef child) {
      const TextGuide guide = explicitTextGuide(child, kind);
      if (guide.kind == 1 && !boxCentered) return guide.value;
      const double height = roundFrame(YGNodeLayoutGetHeight(child), gBindings[slotOf(child)].scale);
      return kind == 1 || boxCentered ? height / 2 : height;
    };
    double line = -INFINITY;
    for (size_t index = 0; index < count; ++index) {
      YGNodeRef child = YGNodeGetChild(row, index);
      if (inFlowGuide(child)) line = std::max(line, childGuide(child));
    }
    for (size_t index = 0; index < count; ++index) {
      YGNodeRef child = YGNodeGetChild(row, index);
      if (!inFlowGuide(child)) continue;
      VerticalGuide& guide = gVerticalGuides[slotOf(child)];
      const double offset = line - childGuide(child);
      if (std::abs(offset - guide.offset) < 1e-6) continue;
      guide.offset = offset;
      if (offset) gGuideOffsets.insert(slotOf(child));
      else gGuideOffsets.erase(slotOf(child));
      if (offset) YGNodeStyleSetMargin(child, YGEdgeTop, static_cast<float>(guide.margin + offset));
      else restoreGuideMargin(child, guide);
      forceSubtree(child);
      moved = true;
    }
  }
  return moved;
}

// a view centered between its leading and trailing peers, by node handle, so
// the placement outlives its layout node and ends with the view
struct CenteredPlacement {
  uint64_t owner;
  peach_scene_centered_record inputs;
  float left = NAN;
  float fittedWidth = NAN;
};
std::unordered_map<int32_t, CenteredPlacement> gCenteredPlacements;

struct AvoidanceOverride {
  uint64_t node = 0;
  int behavior = -1;
  double bottom = 0;
  double initialHeight = 0;
  bool hasOrig = false;
  YGValue origHeight{};
  float origFlex = NAN;
  YGValue origPositionBottom{};
  YGValue origPaddingBottom{};
};
std::unordered_map<int32_t, AvoidanceOverride> gAvoidanceOverrides;
bool gAvoidanceLayoutDirty = false;

void captureAvoidanceOriginal(YGNodeRef node, AvoidanceOverride& ov) {
  ov.hasOrig = true;
  if (ov.behavior == 0) {
    ov.origHeight = YGNodeStyleGetHeight(node);
    ov.origFlex = YGNodeStyleGetFlex(node);
  } else if (ov.behavior == 1) {
    ov.origPositionBottom = YGNodeStyleGetPosition(node, YGEdgeBottom);
  } else if (ov.behavior == 2) {
    ov.origPaddingBottom = YGNodeStyleGetPadding(node, YGEdgeBottom);
  }
}

void applyAvoidanceOverride(YGNodeRef node, const AvoidanceOverride& ov) {
  if (ov.behavior == 2) {
    YGNodeStyleSetPadding(node, YGEdgeBottom, static_cast<float>(ov.bottom));
  } else if (ov.behavior == 0 && ov.bottom > 0 && ov.initialHeight > 0) {
    YGNodeStyleSetHeight(node, static_cast<float>(std::max(0.0, ov.initialHeight - ov.bottom)));
    YGNodeStyleSetFlex(node, 0.0f);
  } else if (ov.behavior == 1) {
    YGNodeStyleSetPosition(node, YGEdgeBottom, static_cast<float>(ov.bottom));
  }
}

void restoreAvoidanceOriginal(YGNodeRef node, const AvoidanceOverride& ov) {
  if (!ov.hasOrig) return;
  if (ov.behavior == 0) {
    switch (ov.origHeight.unit) {
      case YGUnitPoint: YGNodeStyleSetHeight(node, ov.origHeight.value); break;
      case YGUnitPercent: YGNodeStyleSetHeightPercent(node, ov.origHeight.value); break;
      case YGUnitAuto: YGNodeStyleSetHeightAuto(node); break;
      default: YGNodeStyleSetHeight(node, NAN); break;
    }
    YGNodeStyleSetFlex(node, ov.origFlex);
  } else if (ov.behavior == 1) {
    if (ov.origPositionBottom.unit == YGUnitPercent)
      YGNodeStyleSetPositionPercent(node, YGEdgeBottom, ov.origPositionBottom.value);
    else if (ov.origPositionBottom.unit == YGUnitPoint)
      YGNodeStyleSetPosition(node, YGEdgeBottom, ov.origPositionBottom.value);
    else
      YGNodeStyleSetPosition(node, YGEdgeBottom, NAN);
  } else if (ov.behavior == 2) {
    if (ov.origPaddingBottom.unit == YGUnitPercent)
      YGNodeStyleSetPaddingPercent(node, YGEdgeBottom, ov.origPaddingBottom.value);
    else if (ov.origPaddingBottom.unit == YGUnitPoint)
      YGNodeStyleSetPadding(node, YGEdgeBottom, ov.origPaddingBottom.value);
    else
      YGNodeStyleSetPadding(node, YGEdgeBottom, NAN);
  }
}

bool clearAvoidanceAt(int32_t targetSlot, uint64_t expectedNode) {
  const auto found = gAvoidanceOverrides.find(targetSlot);
  if (found == gAvoidanceOverrides.end()) return false;
  if (expectedNode != 0 && found->second.node != expectedNode) return false;
  const bool live = peach_core_txn::sceneNodeTable()->resolve(found->second.node) == targetSlot;
  if (live && targetSlot >= 0 && targetSlot < static_cast<int32_t>(gNodes.size()) && gNodes[targetSlot]) {
    restoreAvoidanceOriginal(gNodes[targetSlot], found->second);
    facebook::yoga::resolveRef(gNodes[targetSlot])->markDirtyAndPropagate();
    gAvoidanceLayoutDirty = true;
  }
  gAvoidanceOverrides.erase(found);
  return live;
}

CenteredPlacement* centeredAt(int32_t slot) {
  if (gCenteredPlacements.empty()) return nullptr;
  const auto found = gCenteredPlacements.find(slot);
  if (found == gCenteredPlacements.end()) return nullptr;
  if (peach_core_txn::sceneNodeTable()->resolve(found->second.owner) == slot) return &found->second;
  gCenteredPlacements.erase(found);
  return nullptr;
}

// a fractional frame keeps its width off the pixel grid
double placementWidth(int32_t slot) {
  const float width = YGNodeLayoutGetWidth(gNodes[slot]);
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (peach_style_store::layoutFrameClass(slot) & 1) return width;
#endif
  return roundFrame(width, gBindings[slot].point);
}

double placementPeerWidth(uint64_t handle) {
  if (!handle) return 0;
  const int32_t slot = peach_core_txn::sceneNodeTable()->resolve(handle);
  if (slot < 0 || slot >= static_cast<int32_t>(gNodes.size()) || !gNodes[slot]) return 0;
  return placementWidth(slot);
}

void applyCenteredPlacement(YGNodeRef node, const CenteredPlacement& placement) {
  if (std::isnan(placement.left)) return;
  YGNodeStyleSetPosition(node, YGEdgeLeft, placement.left);
  YGNodeStyleSetWidth(node, placement.fittedWidth);
}

bool placeCentered(YGNodeRef root) {
  bool moved = false;
  for (auto entry = gCenteredPlacements.begin(); entry != gCenteredPlacements.end();) {
    const int32_t slot = entry->first;
    CenteredPlacement& placement = entry->second;
    if (peach_core_txn::sceneNodeTable()->resolve(placement.owner) != slot) {
      entry = gCenteredPlacements.erase(entry);
      continue;
    }
    ++entry;
    YGNodeRef node = slot < static_cast<int32_t>(gNodes.size()) ? gNodes[slot] : nullptr;
    YGNodeRef owner = node ? YGNodeGetOwner(node) : nullptr;
    if (!owner) continue;
    bool inRoot = false;
    for (YGNodeRef at = owner; at; at = YGNodeGetOwner(at)) {
      if (at == root) { inRoot = true; break; }
    }
    if (!inRoot) continue;
    const double width = placementWidth(slotOf(owner));
    const auto& inputs = placement.inputs;
    const double leading = placementPeerWidth(inputs.leading);
    const double trailing = placementPeerWidth(inputs.trailing);
    const bool centered = (width - inputs.width) / 2 >= inputs.margin + leading &&
        (width + inputs.width) / 2 <= width - inputs.margin - trailing;
    const double resolvedLeft = centered ? (width - inputs.width) / 2 :
        inputs.margin + (leading > 0 ? leading + inputs.gap : 0);
    const float left = static_cast<float>(resolvedLeft);
    const float fittedWidth = static_cast<float>(std::max(0.0,
        std::min(inputs.width, width - resolvedLeft - inputs.margin)));
    if (placement.left == left && placement.fittedWidth == fittedWidth) continue;
    placement.left = left;
    placement.fittedWidth = fittedWidth;
    forceSubtree(node);
    applyCenteredPlacement(node, placement);
    moved = true;
  }
  return moved;
}

double alignmentValue(YGNodeRef node, const AlignmentGuide& guide) {
  if (!std::isnan(guide.value)) return guide.value;
  const float extent = guide.axis == 1 ? YGNodeLayoutGetWidth(node) : YGNodeLayoutGetHeight(node);
  return (guide.scale == 0 ? extent : roundFrame(extent, guide.scale)) * guide.fraction;
}

bool alignGuides(YGNodeRef root) {
  if (gAlignmentGuides.empty()) return false;
  gAlignmentOwners.clear();
  for (const auto& [slot, guide] : gAlignmentGuides) {
    YGNodeRef owner = YGNodeGetOwner(gNodes[slot]);
    if (!owner) continue;
    for (YGNodeRef at = owner; at; at = YGNodeGetOwner(at)) {
      if (at != root) continue;
      gAlignmentOwners.insert(owner);
      break;
    }
  }
  bool moved = false;
  for (YGNodeRef owner : gAlignmentOwners) {
    for (const int axis : {1, 2}) {
      double line = -INFINITY;
      bool pending = false;
      const size_t count = YGNodeGetChildCount(owner);
      for (size_t index = 0; index < count; ++index) {
        YGNodeRef child = YGNodeGetChild(owner, index);
        const auto guide = gAlignmentGuides.find(slotOf(child));
        if (guide != gAlignmentGuides.end() && guide->second.axis == axis) {
          line = std::max(line, alignmentValue(child, guide->second));
          pending = pending || guide->second.pending;
        }
      }
      for (size_t index = 0; index < count; ++index) {
        YGNodeRef child = YGNodeGetChild(owner, index);
        const auto found = gAlignmentGuides.find(slotOf(child));
        if (found == gAlignmentGuides.end() || found->second.axis != axis) continue;
        AlignmentGuide& guide = found->second;
        guide.pending = false;
        const float margin = static_cast<float>(line - alignmentValue(child, guide));
        if (pending || guide.margin != margin) forceSubtree(child);
        if (guide.margin == margin) continue;
        guide.margin = margin;
        YGNodeStyleSetMargin(child, axis == 1 ? YGEdgeStart : YGEdgeTop, margin);
        moved = true;
      }
    }
  }
  return moved;
}

constexpr uint8_t kDirtyStyle = 1;
constexpr uint8_t kDirtyChildren = 2;
constexpr uint8_t kDirtyMeasure = 4;
constexpr uint8_t kDirtyTextHost = 8;
struct DirtyRecord { int32_t slot; int32_t mask; };
std::vector<uint8_t> gDirtyFlags;
std::vector<std::array<int32_t, 3>> gDirtyNext;
std::vector<std::array<int32_t, 3>> gDirtyPrevious;
std::array<int32_t, 3> gDirtyHead = {-1, -1, -1};
std::array<int32_t, 3> gDirtyTail = {-1, -1, -1};
std::vector<int32_t> gDirtyPropagation;
std::vector<int32_t> gDirtyHosts;
std::vector<DirtyRecord> gDirtyRecords;
std::vector<int32_t> gDirtyPath;
std::vector<uint32_t> gDirtyMemberEpoch;
std::vector<uint8_t> gDirtyMember;
std::vector<uint32_t> gDirtyHostEpoch;
std::vector<uint32_t> gScopeWalkEpoch;
std::vector<uint32_t> gScopeSeenEpoch;
std::vector<int32_t> gScopeInput;
std::vector<int32_t> gScopeRows;
uint32_t gDirtyEpoch = 0;
uint32_t gScopeEpoch = 0;

std::array<std::vector<std::pair<float, YGConfigRef>>, 2> gConfigs;
std::vector<peach_layout::Readback> gReadback;
// a native frame's readback javascript finishes: its layout skips the
// calculation and readback and applies these records and commits
bool gReadbackHeld = false;
int32_t gReadbackRoot = -1;

struct Frame {
  YGNodeRef node;
  uint32_t next;
  bool hidden;
  bool wrote;
  bool inserted = false;
  // how far this pass moved the node's origin, summed over the layerless swiftui stacks above it
  double dx = 0, dy = 0;
};
std::vector<Frame> gWalk;

int32_t slotOf(YGNodeConstRef node) {
  return static_cast<int32_t>(reinterpret_cast<intptr_t>(facebook::yoga::resolveRef(node)->getContext()));
}

void invalidateSplitHeight(YGNodeRef node) {
  for (auto at = node; at; at = YGNodeGetOwner(at)) {
    auto& height = gSplitSubtreeHeights[slotOf(at)];
    if (height == -1) break;
    height = -1;
  }
}

std::unordered_map<int32_t, int32_t> gDirtyBoundaries;

bool supportsScopedYoga(bool textOnly = false);
bool canRetainBlockSize(YGNodeConstRef node);
bool canScopeTextBlock(YGNodeConstRef node);

bool isScopedBoundary(YGNodeRef node, bool textOnly) {
  using namespace facebook::yoga;
  const int32_t slot = slotOf(node);
  if (gFlags[slot] & (kPortal | kFixedPosition)) return false;
  const auto* yoga = resolveRef(node);
  const auto& style = yoga->style();
  const auto& layout = yoga->getLayout();
  const auto& proposal = layout.cachedLayout;
  if (style.display() != Display::Flex || style.positionType() == PositionType::Static ||
      proposal.widthSizingMode != SizingMode::StretchFit || proposal.heightSizingMode != SizingMode::StretchFit ||
      !std::isfinite(proposal.availableWidth) || !std::isfinite(proposal.availableHeight)) return false;
  if (style.positionType() == PositionType::Absolute && layout.absoluteProposal.valid && textOnly) return true;
  if (std::isnan(gFixedSizes[slot].width) || (gFlags[slot] & kCssLayout) ||
      style.overflow() == Overflow::Visible || yoga->hasMeasureFunc() ||
      yoga->resolveFlexGrow() != 0 || yoga->resolveFlexShrink() != 0 ||
      !style.dimension(Dimension::Width).isPoints() || !style.dimension(Dimension::Height).isPoints()) return false;
  for (const auto axis : {Dimension::Width, Dimension::Height})
    if (style.minDimension(axis).isPercent() || style.maxDimension(axis).isPercent()) return false;
  for (int edge = YGEdgeLeft; edge <= YGEdgeAll; ++edge) {
    if (style.padding(static_cast<Edge>(edge)).isPercent() ||
        style.margin(static_cast<Edge>(edge)).isPercent()) return false;
  }
  return true;
}

template <typename Mutation>
void mutateInsideBoundary(YGNodeRef node, Mutation mutate, bool changesChildren = false, bool textOnly = false) {
  using namespace facebook::yoga;
  auto* changed = resolveRef(node);
  if (changed->isDirty() || !supportsScopedYoga(textOnly)) {
    mutate();
    return;
  }
  Node* boundary = nullptr;
  Node* textBlock = nullptr;
  bool localText = false;
  Node* at = changesChildren ? changed : changed->getOwner();
  if (!at || (!changesChildren && changed->style().alignSelf() == Align::Baseline)) {
    mutate();
    return;
  }
  for (auto* owner = at->getOwner(); owner; at = owner, owner = at->getOwner()) {
    if (at->isDirty() || at->style().display() == Display::None) {
      boundary = nullptr;
      break;
    }
    if (textOnly && boundary && boundary->getLayout().absoluteProposal.valid) continue;
    if (at->style().positionType() != PositionType::Absolute &&
        (at->style().alignSelf() == Align::Baseline || owner->style().alignItems() == Align::Baseline)) {
      boundary = nullptr;
      break;
    }
    if (at->externalLayout() && !localText) boundary = nullptr;
    if (!textBlock && textOnly && canRetainBlockSize(at)) {
      textBlock = at;
      localText = canScopeTextBlock(at);
      if (localText) boundary = at;
    }
    if (!boundary && isScopedBoundary(at, textOnly)) boundary = at;
  }
  if (!boundary || at->isDirty() || (!textOnly && !at->roundedOrigin().fixed) ||
      !std::isfinite(boundary->roundedOrigin().left) ||
      !std::isfinite(boundary->roundedOrigin().top)) {
    mutate();
    return;
  }
  // leave the boundary clean to let a later change to its outer style dirty its owners.
  auto* owner = boundary->getOwner();
  const auto basis = boundary->getLayout().computedFlexBasis;
  boundary->setOwner(nullptr);
  mutate();
  boundary->setOwner(owner);
  if (boundary->isDirty()) {
    boundary->setDirty(false);
    boundary->setLayoutComputedFlexBasis(basis);
    const int32_t slot = slotOf(boundary);
    const int32_t block = textBlock ? slotOf(textBlock) : -1;
    auto [pending, inserted] = gDirtyBoundaries.try_emplace(slot, block);
    if (!inserted && pending->second != block) pending->second = -1;
  }
}

YGConfigRef configFor(float pointScaleFactor, bool css = false) {
  auto& configs = gConfigs[css];
  for (auto& [scale, config] : configs) {
    if (scale == pointScaleFactor) return config;
  }
  YGConfigRef config = YGConfigNew();
  // react native runs Yoga with every legacy erratum on
  YGConfigSetErrata(config, css ? YGErrataNone : YGErrataAll);
  YGConfigSetPointScaleFactor(config, pointScaleFactor);
  if (css) {
    facebook::yoga::resolveRef(config)->setFlexItemOrder([](const facebook::yoga::Node* node) {
      return peach_layout::flexItemOrder(slotOf(node));
    });
  }
  configs.emplace_back(pointScaleFactor, config);
  return config;
}

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
thread_local YGNodeRef gCardRoot = nullptr;
thread_local bool gCardReadback = false;
thread_local bool gCardHostMiss = false;
bool gColdCardNeedsOwner = false;
bool gCanMeasureColdCards = false;
#endif

static const SuppliedMeasure* resolveMeasure(int32_t slot, double width, int32_t widthMode,
                                             float height, int32_t heightMode) {
  if (const SuppliedMeasure* supplied =
          findSuppliedMeasure(slot, width, widthMode, height, heightMode))
    return supplied;
#ifndef PEACH_NO_SWIFT_LAYOUT
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  const bool inCardBatch = gCardRoot != nullptr;
#else
  constexpr bool inCardBatch = false;
#endif
  if (gSynchronousClientMeasure && !gSyncClientMeasureFailed && !inCardBatch &&
      peach_scene_text_children(slot) == 0) {
    if (boundsOnlyCutLines(slot, heightMode) &&
        !findExactMeasure(slot, width, widthMode, NAN, YGMeasureModeUndefined)) {
      if (!peach_layout_run_client(0, slot, width, widthMode, NAN, YGMeasureModeUndefined)) {
        gSyncClientMeasureFailed = true;
        return nullptr;
      }
      if (const SuppliedMeasure* unbounded =
              findSuppliedMeasure(slot, width, widthMode, height, heightMode))
        return unbounded;
    }
    if (!peach_layout_run_client(0, slot, width, widthMode, height, heightMode)) {
      gSyncClientMeasureFailed = true;
      return nullptr;
    }
    if (const SuppliedMeasure* measured =
            findSuppliedMeasure(slot, width, widthMode, height, heightMode))
      return measured;
  }
#endif
  requestMeasure(slot, width, widthMode, height, heightMode);
  return nullptr;
}

// forced reads can sit below a yoga-cached ancestor. keep the path to them
// marked so readback can skip every other unchanged branch.
void markReadbackPath(YGNodeRef node) {
  while (node) {
    const int32_t slot = slotOf(node);
    if (gFlags[slot] & kPendingReadback) break;
    gFlags[slot] |= kPendingReadback;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (node == gCardRoot) {
      gCardReadback = true;
      return;
    }
#endif
    node = YGNodeGetOwner(node);
  }
}

// a structural call with a slot that holds no node, or an index past the
// children, would read or write outside the store and corrupt the heap
// silently or trap with a bare out of bounds access. every entry point checks
// its operands and records a failure for TypeScript to throw RangeError.
char gFailure[320];
bool gHasFailure = false;

void peach_layout_fail() {
  gHasFailure = true;
}

YGNodeRef nodeAt(int32_t slot, const char* op) {
  const size_t size = gNodes.size();
  if (slot < 0 || static_cast<size_t>(slot) >= size || !gNodes[slot]) {
    snprintf(gFailure, sizeof gFailure, "%s got slot %d, which holds no node (%zu slots)", op, slot, size);
    peach_layout_fail();
    return nullptr;
  }
  return gNodes[slot];
}

void ensureBookkeeping(int32_t slot) {
  if (static_cast<size_t>(slot) < gDirtyFlags.size()) return;
  const size_t count = static_cast<size_t>(slot) + 1;
  gDirtyFlags.resize(count, 0);
  gDirtyNext.resize(count, {-1, -1, -1});
  gDirtyPrevious.resize(count, {-1, -1, -1});
  gDirtyMemberEpoch.resize(count, 0);
  gDirtyMember.resize(count, 0);
  gDirtyHostEpoch.resize(count, 0);
  gScopeWalkEpoch.resize(count, 0);
  gScopeSeenEpoch.resize(count, 0);
}

void markDirty(int32_t slot, uint8_t mask) {
  if (slot < 0) return;
  ensureBookkeeping(slot);
  for (int kind = 0; kind < 3; ++kind) {
    const uint8_t bit = 1 << kind;
    if (!(mask & bit) || (gDirtyFlags[slot] & bit)) continue;
    const int32_t previous = gDirtyTail[kind];
    gDirtyPrevious[slot][kind] = previous;
    if (previous < 0) gDirtyHead[kind] = slot;
    else gDirtyNext[previous][kind] = slot;
    gDirtyTail[kind] = slot;
    gDirtyFlags[slot] |= bit;
  }
}

void clearDirty(int32_t slot) {
  if (slot < 0 || static_cast<size_t>(slot) >= gDirtyFlags.size()) return;
  for (int kind = 0; kind < 3; ++kind) {
    if (!(gDirtyFlags[slot] & (1 << kind))) continue;
    const int32_t previous = gDirtyPrevious[slot][kind];
    const int32_t next = gDirtyNext[slot][kind];
    if (previous < 0) gDirtyHead[kind] = next;
    else gDirtyNext[previous][kind] = next;
    if (next < 0) gDirtyTail[kind] = previous;
    else gDirtyPrevious[next][kind] = previous;
    gDirtyNext[slot][kind] = -1;
    gDirtyPrevious[slot][kind] = -1;
  }
  gDirtyFlags[slot] = 0;
}

int32_t sceneParent(int32_t slot) {
  return peach_scene::scene_integers[slot * peach_scene::kI32Stride + peach_scene::kParent];
}

// a dirty node belongs to the nearest root above it by layout parent, which may
// be nested under imported or self-framed nodes. react content a native container
// holds keeps its react layout parent, so that container's root leaves its marks.
// a held node whose owner was just freed is no root: the tree above takes it back
// in the same sync, with the marks under it
bool inDirtyRoot(int32_t slot, int32_t root, bool (*laysOut)(int32_t), int32_t (*layoutParent)(int32_t)) {
  gDirtyPath.clear();
  int32_t at = slot;
  bool member = false;
  while (at >= 0) {
    if (at == root) { member = true; break; }
    ensureBookkeeping(at);
    if (gDirtyMemberEpoch[at] == gDirtyEpoch) { member = gDirtyMember[at]; break; }
    gDirtyPath.push_back(at);
    if (laysOut(at)) break;
    at = layoutParent(at);
  }
  for (const int32_t node : gDirtyPath) {
    gDirtyMemberEpoch[node] = gDirtyEpoch;
    gDirtyMember[node] = member;
  }
  return member;
}

// yoga omits a self-framed UIKit view, yet a tree above it still owns the
// view's membership, so only a node under no held node has nothing to resync it
bool underLayoutTree(int32_t slot) {
  for (int32_t at = sceneParent(slot); at >= 0; at = sceneParent(at))
    if (static_cast<size_t>(at) < gNodes.size() && gNodes[at]) return true;
  return false;
}

struct TextLineRecord {
  int32_t slot;
  float height;
};
std::vector<TextLineRecord> gTextLineRecords;

void recordTextLine(int32_t slot, double height) {
  gTextLineRecords.push_back({slot, static_cast<float>(height)});
}

void flushTextMetadata() {
  if (gTextMetadata.empty()) return;
  auto pending = std::move(gTextMetadata);
  gTextMetadata.clear();
  for (const auto& [slot, metadata] : pending) {
    if (gNodes[slot] && gTextMeasures[slot].revision == metadata.revision)
      recordTextLine(slot, metadata.height);
  }
}


bool measureParagraph(int32_t slot, double width, double& measuredWidth, double& measuredHeight) {
#ifdef PEACH_NO_INLINE_LAYOUT
  return false;
#else
  const auto recipe = gTextRecipes.find(slot);
  const auto retained = gTextParagraphs.find(slot);
  if (recipe == gTextRecipes.end() || retained == gTextParagraphs.end()) return false;
  retained->second->layout(static_cast<float>(width));
  double result[4];
  peach_text::measureParagraphDimensions(*retained->second, width, recipe->second, result);
  measuredWidth = result[0];
  measuredHeight = result[1];
  gTextMetadata[slot] = {gTextMeasures[slot].revision, measuredHeight};
  return true;
#endif
}

bool hostSize(int32_t slot, double width, YGMeasureMode widthMode, float height,
    YGMeasureMode heightMode, double& measuredWidth, double& measuredHeight) {
  const TextMeasure& policy = gTextMeasures[slot];
  if (policy.cached && matchValue(policy.maxWidth, width) &&
      policy.widthMode == widthMode && matchValue(policy.maxHeight, height) &&
      policy.heightMode == heightMode) {
    measuredWidth = policy.width;
    measuredHeight = policy.height;
    return true;
  }
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (gCardRoot) {
    gCardHostMiss = true;
    measuredWidth = measuredHeight = 0;
    return false;
  }
#endif
  const HostMeasurement previous{policy.maxWidth, policy.maxHeight, policy.widthMode, policy.heightMode,
      policy.width, policy.height, policy.baselines, policy.firstLineAscender};
  const auto use = [&](const HostMeasurement& entry) {
    auto& record = gTextMeasures[slot];
    record.maxWidth = entry.width;
    record.maxHeight = entry.height;
    record.widthMode = entry.widthMode;
    record.heightMode = entry.heightMode;
    measuredWidth = record.width = entry.measuredWidth;
    measuredHeight = record.height = entry.measuredHeight;
    record.baselines = entry.baselines;
    record.firstLineAscender = entry.firstLineAscender;
    record.cached = true;
  };
  const uint32_t revision = policy.revision;
  const auto found = gHostMeasureAlternates.find(slot);
  if (policy.cached && found != gHostMeasureAlternates.end() && found->second.revision == revision) {
    auto& cache = found->second;
    for (uint8_t i = 0; i < cache.count; ++i) {
      auto& entry = cache.entries[i];
      if (entry.widthMode == widthMode && entry.heightMode == heightMode &&
          matchValue(entry.width, width) && matchValue(entry.height, height)) {
        use(entry);
        entry = previous;
        return true;
      }
    }
  }
  const bool hadPrevious = policy.cached;
  const bool needsAscender = policy.policy & kMeasureText;
  measuredWidth = measuredHeight = 0;
  if (gHostMeasureFailed) return false;
  double result[peach_layout::kHostMeasureResultCount];
  std::fill(std::begin(result), std::end(result), NAN);
  const int status = gHostMeasure ? gHostMeasure(gHostMeasureUser, slot, width, widthMode,
      height, heightMode, result) : -1;
  if (status || !std::isfinite(result[0]) || result[0] < 0 ||
      !std::isfinite(result[1]) || result[1] < 0 || std::isinf(result[2]) ||
      std::isinf(result[3]) ||
      (needsAscender && !std::isfinite(result[peach_layout::kHostFirstLineAscender]))) {
    snprintf(gFailure, sizeof gFailure, "host measure failed for slot %d (status %d)",
        slot, status);
    peach_layout_fail();
    gHostMeasureFailed = true;
    return false;
  }
  measuredWidth = result[0];
  measuredHeight = result[1];
  if (gTextMeasures[slot].revision == revision) {
    if (hadPrevious) {
      auto& cache = gHostMeasureAlternates[slot];
      if (cache.revision != revision) {
        cache.revision = revision;
        cache.count = cache.next = 0;
      }
      cache.entries[cache.next] = previous;
      cache.next = (cache.next + 1) % cache.entries.size();
      if (cache.count < cache.entries.size()) ++cache.count;
    }
    use({width, height, widthMode, heightMode, measuredWidth, measuredHeight,
         {result[peach_layout::kHostFirstBaseline], result[peach_layout::kHostLastBaseline]},
         result[peach_layout::kHostFirstLineAscender]});
  }
  return true;
}

float hostBaseline(YGNodeConstRef node, float width, float height) {
  const int32_t slot = slotOf(node);
  double measuredWidth, measuredHeight;
  // fabric measures paragraph lines at the full yoga border size
  return hostSize(slot, width, YGMeasureModeExactly, height, YGMeasureModeExactly,
                  measuredWidth, measuredHeight)
      ? static_cast<float>(gTextMeasures[slot].firstLineAscender) : 0;
}

bool failedHostMeasure() {
  if (!gHostMeasureFailed) return false;
  gHostMeasureAlternates.clear();
  for (size_t slot = 0; slot < gNodes.size(); ++slot) {
    if (gNodes[slot] && (gTextMeasures[slot].policy & peach_layout::kMeasureHost)) {
      gTextMeasures[slot].cached = false;
      YGNodeMarkDirty(gNodes[slot]);
    }
  }
  return true;
}

// a text leaf's size at a width, from its retained paragraph or javascript,
// cached on the slot for that width and height bound. returns false when
// javascript's answer must not be cached or adjusted
bool textSize(int32_t slot, double maxWidth, YGMeasureMode widthMode, float height,
    YGMeasureMode heightMode, double& measuredWidth, double& measuredHeight) {
  const TextMeasure policy = gTextMeasures[slot];
  if (policy.policy & peach_layout::kMeasureHost)
    return hostSize(slot, maxWidth, widthMode, height, heightMode, measuredWidth, measuredHeight);
  const double maxHeight = (policy.policy & kMeasureHeightProposal) &&
      heightMode != YGMeasureModeUndefined && std::isfinite(height)
      ? std::max(0.0, static_cast<double>(height)) : INFINITY;
  measuredWidth = policy.width;
  measuredHeight = policy.height;
  // a widest-line text that fits a size unbounded lays out the same there; the
  // margin covers a scale fit's pixel rounding of the height it compares
  const bool fitsUnbounded = (policy.policy & kMeasureWidestLine) &&
      !(policy.policy & kMeasureLineEvents) && maxHeight >= policy.fitHeight + 0.5 &&
      static_cast<int32_t>(heightMode) != kMeasureModeLines && policy.fitRevision == policy.revision &&
      !std::isnan(policy.fitWidth) && maxWidth >= policy.fitWidth;
  if (!policy.cached || policy.maxWidth != maxWidth || policy.maxHeight != maxHeight) {
    gTextMeasures[slot].cached = false;
    if (fitsUnbounded) {
      measuredWidth = policy.fitWidth;
      measuredHeight = policy.fitHeight;
    } else if (!measureParagraph(slot, maxWidth, measuredWidth, measuredHeight)) {
      gTextMetadata.erase(slot);
      const SuppliedMeasure* supplied = resolveMeasure(
          slot, maxWidth, static_cast<int32_t>(widthMode), height, static_cast<int32_t>(heightMode));
      if (!supplied) {
        measuredWidth = 0;
        measuredHeight = 0;
        return false;
      }
      measuredWidth = supplied->measuredWidth;
      measuredHeight = supplied->measuredHeight;
      if (!supplied->cacheable) return false;
      if (maxWidth >= kUnbounded && supplied->heightMode == YGMeasureModeUndefined &&
          gTextMeasures[slot].revision == policy.revision) {
        gTextMeasures[slot].fitWidth = measuredWidth;
        gTextMeasures[slot].fitHeight = measuredHeight;
        gTextMeasures[slot].fitRevision = policy.revision;
      }
    }
    auto& record = gTextMeasures[slot];
    if (record.revision == policy.revision) {
      record.maxWidth = maxWidth;
      record.maxHeight = maxHeight;
      record.width = measuredWidth;
      record.height = measuredHeight;
      record.cached = true;
    }
  } else if (policy.policy & kMeasureLineEvents) {
    recordTextLine(slot, NAN);
  }
  return true;
}

YGSize measure(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  const int32_t slot = slotOf(node);
  const TextMeasure policy = gTextMeasures[slot];
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (gCardRoot && !(policy.policy & peach_layout::kMeasureHost)) {
    gCardHostMiss = true;
    return {};
  }
#endif
  if (!(policy.policy & (kMeasureText | peach_layout::kMeasureHost))) {
    const SuppliedMeasure* supplied = resolveMeasure(
        slot, width, static_cast<int32_t>(widthMode), height, static_cast<int32_t>(heightMode));
    if (supplied) {
      return {static_cast<float>(supplied->measuredWidth), static_cast<float>(supplied->measuredHeight)};
    }
    return {0.0f, 0.0f};
  }
  const double maxWidth =
      policy.policy & peach_layout::kMeasureHost ? width :
      widthMode == YGMeasureModeExactly && width <= 0 && (policy.policy & kMeasureZeroProposal)
      ? 0 : widthMode == YGMeasureModeUndefined || width <= 0 ? kUnbounded : width;
  double measuredWidth;
  double measuredHeight;
  if (!textSize(slot, maxWidth, widthMode, height, heightMode, measuredWidth, measuredHeight))
    return {static_cast<float>(measuredWidth), static_cast<float>(measuredHeight)};
  if (widthMode != YGMeasureModeUndefined && std::isfinite(width) && width > 0 &&
      (policy.policy & kMeasureStretch) && !(policy.policy & peach_layout::kMeasureHost)) measuredWidth = width;
  if ((policy.policy & kMeasurePaper) && !(policy.policy & peach_layout::kMeasureHost)) {
    measuredWidth = peach_text::paperExtent(measuredWidth, policy.scale,
        widthMode == YGMeasureModeUndefined ? INFINITY : static_cast<double>(width));
    measuredHeight = peach_text::paperExtent(measuredHeight, policy.scale,
        heightMode == YGMeasureModeUndefined ? INFINITY : static_cast<double>(height));
  } else if (heightMode == YGMeasureModeExactly) {
    measuredHeight = std::max(0.0, static_cast<double>(height));
  } else if (heightMode == YGMeasureModeAtMost && std::isfinite(height)) {
    measuredHeight = std::min(measuredHeight, std::max(0.0, static_cast<double>(height)));
  }
  return {static_cast<float>(measuredWidth), static_cast<float>(measuredHeight)};
}

YGSize measureClampedTextMinContent(YGNodeConstRef node, float width, YGMeasureMode widthMode,
                                    float height, YGMeasureMode heightMode) {
  if (widthMode == YGMeasureModeAtMost && width == 0) return {};
  return measure(node, width, widthMode, height, heightMode);
}

float pointValue(int index) {
  return gRecord.units[index] == kUnitUndefined ? NAN : gRecord.values[index];
}

struct AbsolutePlacement {
  peach_block::AbsoluteInputs inputs;
  YGNodeRef parent;
  std::array<float, 4> frame;
  bool rtl;
  bool insetMoved = false;
  bool hasAtomicSize = false;
  bool atomicUsesCbHeight = false;
  double atomicBorderWidth = NAN;
  double atomicOwnHeight = NAN;
  double atomicCbWidth = NAN;
  double atomicCbHeight = NAN;
  double atomicBorderHeight = NAN;
};
std::unordered_map<int32_t, AbsolutePlacement> gAbsolutePlacements;

void applyRecord(YGNodeRef n) {
  const Record& r = gRecord;
  const uint8_t* u = r.units;
  const float* v = r.values;

  using namespace facebook::yoga;
  auto* node = resolveRef(n);
  auto& style = node->style();
  const auto nextNodeType = (YGNodeHasMeasureFunc(n) || r.enums[kTextRounding])
      ? NodeType::Text : NodeType::Default;
  if (node->getNodeType() != nextNodeType) node->setNodeType(nextNodeType);

  bool dirty = false;
  bool movedAbsoluteInset = false;
  const bool wasAbsolute = style.positionType() == PositionType::Absolute;
  const auto update = [&]<typename Value>(Value current, Value next, auto set) {
    if (current == next) return;
    set(next);
    dirty = true;
  };
  update(style.direction(), scopedEnum(static_cast<YGDirection>(r.enums[kDirection])),
         [&](auto value) { style.setDirection(value); });
  update(style.flexDirection(), scopedEnum(static_cast<YGFlexDirection>(r.enums[kFlexDirection])),
         [&](auto value) { style.setFlexDirection(value); });
  update(style.justifyContent(), scopedEnum(static_cast<YGJustify>(r.enums[kJustifyContent])),
         [&](auto value) { style.setJustifyContent(value); });
  update(style.alignContent(), scopedEnum(static_cast<YGAlign>(r.enums[kAlignContent])),
         [&](auto value) { style.setAlignContent(value); });
  update(style.alignItems(), scopedEnum(static_cast<YGAlign>(r.enums[kAlignItems])),
         [&](auto value) { style.setAlignItems(value); });
  update(style.alignSelf(), scopedEnum(static_cast<YGAlign>(r.enums[kAlignSelf])),
         [&](auto value) { style.setAlignSelf(value); });
  update(style.positionType(), scopedEnum(static_cast<YGPositionType>(r.enums[kPositionType])),
         [&](auto value) { style.setPositionType(value); });
  update(style.flexWrap(), scopedEnum(static_cast<YGWrap>(r.enums[kFlexWrap])),
         [&](auto value) { style.setFlexWrap(value); });
  update(style.overflow(), scopedEnum(static_cast<YGOverflow>(r.enums[kOverflow])),
         [&](auto value) { style.setOverflow(value); });
  const auto nextDisplay = r.enums[kDisplay] >= kDisplayBlock
      ? YGDisplayFlex : static_cast<YGDisplay>(r.enums[kDisplay]);
  update(style.display(), scopedEnum(nextDisplay),
         [&](auto value) { style.setDisplay(value); });
  update(style.boxSizing(), scopedEnum(static_cast<YGBoxSizing>(r.enums[kBoxSizing])),
         [&](auto value) { style.setBoxSizing(value); });
  update(style.flex(), FloatOptional{v[kFlex]}, [&](auto value) { style.setFlex(value); });
  update(style.flexGrow(), FloatOptional{v[kFlexGrow]}, [&](auto value) { style.setFlexGrow(value); });
  update(style.flexShrink(), FloatOptional{v[kFlexShrink]}, [&](auto value) { style.setFlexShrink(value); });
  update(style.aspectRatio(), FloatOptional{v[kAspectRatio]}, [&](auto value) { style.setAspectRatio(value); });

  if (gCssLengthCalculations.empty()) {
    dirty |= style.setLengthCalculations(nullptr);
  } else {
    const auto found = gCssLengthCalculations.find(slotOf(node));
    dirty |= style.setLengthCalculations(found == gCssLengthCalculations.end() ? nullptr : found->second);
  }
  const auto size = [&](int index) {
    switch (u[index]) {
      case kUnitAuto: return StyleSizeLength::ofAuto();
      case kUnitPercent: return StyleSizeLength::percent(v[index]);
      case YGUnitCalculated: return StyleSizeLength::calculated(v[index], style.lengthCalculation(v[index]));
      case YGUnitMinContent: return StyleSizeLength::ofMinContent();
      case YGUnitMaxContent: return StyleSizeLength::ofMaxContent();
      case YGUnitFitContent: return StyleSizeLength::ofFitContent();
      default: return StyleSizeLength::points(pointValue(index));
    }
  };
  const auto length = [&](int index) {
    switch (u[index]) {
      case kUnitAuto: return StyleLength::ofAuto();
      case kUnitPercent: return StyleLength::percent(v[index]);
      case YGUnitCalculated: return StyleLength::calculated(v[index], style.lengthCalculation(v[index]));
      default: return StyleLength::points(pointValue(index));
    }
  };
  update(style.flexBasis(), size(kFlexBasis), [&](auto value) { style.setFlexBasis(value); });
  for (auto axis : {Dimension::Width, Dimension::Height}) {
    const auto offset = static_cast<int>(axis);
    update(style.dimension(axis), size(kWidth + offset), [&](auto value) { style.setDimension(axis, value); });
    update(style.minDimension(axis), size(kMinWidth + offset), [&](auto value) { style.setMinDimension(axis, value); });
    update(style.maxDimension(axis), size(kMaxWidth + offset), [&](auto value) { style.setMaxDimension(axis, value); });
  }
  const auto isAutoOrUndef = [](const StyleLength& value) {
    return value.isUndefined() || value.isAuto();
  };
  const auto isUnitAutoOrUndef = [&](int index) {
    return u[index] == kUnitUndefined || u[index] == kUnitAuto;
  };
  for (int e = 0; e <= YGEdgeAll; ++e) {
    const auto edge = static_cast<Edge>(e);
    update(style.padding(edge), length(kPadding + e), [&](auto value) { style.setPadding(edge, value); });
    update(style.margin(edge), length(kMargin + e), [&](auto value) { style.setMargin(edge, value); });
    const auto nextPos = length(kPosition + e);
    if (style.position(edge) != nextPos) {
      // only top without bottom keeps available width and inner layout unchanged
      const bool pureTop = e == YGEdgeTop && wasAbsolute &&
          style.positionType() == PositionType::Absolute &&
          u[kPosition + YGEdgeTop] == kUnitPoint && style.position(Edge::Top).isPoints() &&
          isAutoOrUndef(style.position(Edge::Bottom)) &&
          isUnitAutoOrUndef(kPosition + YGEdgeBottom) &&
          isUnitAutoOrUndef(kPosition + YGEdgeVertical) &&
          isUnitAutoOrUndef(kPosition + YGEdgeAll);
      style.setPosition(edge, nextPos);
      if (pureTop) movedAbsoluteInset = true;
      else dirty = true;
    }
    update(style.border(edge), StyleLength::points(v[kBorder + e]),
           [&](auto value) { style.setBorder(edge, value); });
  }
  for (int g = 0; g <= YGGutterAll; ++g) {
    const auto gutter = static_cast<Gutter>(g);
    update(style.gap(gutter), length(kGap + g), [&](auto value) { style.setGap(gutter, value); });
  }
  if (dirty) {
    node->markDirtyAndPropagate();
  } else if (movedAbsoluteInset) {
    const auto prior = gAbsolutePlacements.find(slotOf(node));
    if (prior != gAbsolutePlacements.end() && !node->isDirty()) {
      prior->second.insetMoved = true;
      if (auto* owner = node->getOwner()) owner->markDirtyAndPropagate();
    } else if (!node->isDirty() && node->getLayout().absoluteProposal.valid && node->getOwner()) {
      node->getOwner()->markDirtyAndPropagate();
    } else {
      node->markDirtyAndPropagate();
    }
  }
}

void clearReadbackFlags(int32_t slot, YGNodeRef node) {
  if (gFlags[slot] & kFresh) --gFreshYogaNodeCount;
  gFlags[slot] &= static_cast<uint8_t>(~(kFresh | kForced));
  YGNodeSetHasNewLayout(node, false);
}

struct BlockPlacement {
  peach_block::BlockChildInputs inputs;
  peach_block::BlockChildResult result;
  YGNodeRef parent;
};
std::unordered_map<int32_t, BlockPlacement> gBlockPlacements;
std::unordered_set<int32_t> gContainingBlockRoots;

bool sameBlockChildInputs(const peach_block::BlockChildInputs& a,
                          const peach_block::BlockChildInputs& b) {
  return matchValue(a.cbWidth, b.cbWidth) &&
      matchValue(a.cbHeight, b.cbHeight) &&
      matchValue(a.available, b.available) &&
      a.rtl == b.rtl &&
      a.needsFirstBaseline == b.needsFirstBaseline &&
      a.needsLastBaseline == b.needsLastBaseline;
}

void eraseBlockPlacementsUp(YGNodeRef node) {
  if (gBlockPlacements.empty()) return;
  for (YGNodeRef at = node; at; at = YGNodeGetOwner(at))
    gBlockPlacements.erase(slotOf(at));
}

bool subtreeContainsAny(YGNodeRef root, const std::unordered_set<int32_t>& slots) {
  for (const int32_t member : slots) {
    for (YGNodeRef at = gNodes[member]; at; at = YGNodeGetOwner(at))
      if (at == root) return true;
  }
  return false;
}

bool canSkipForcedFlexChild(YGNodeRef owner, YGNodeRef child);

void forceSubtree(YGNodeRef root, const std::unordered_set<int32_t>* changedTrees) {
  markReadbackPath(root);
  gWalk.clear();
  gWalk.push_back({root, 0, false, false});
  while (!gWalk.empty()) {
    YGNodeRef node = gWalk.back().node;
    gWalk.pop_back();
    gFlags[slotOf(node)] |= kForced | kPendingReadback;
    const size_t count = YGNodeGetChildCount(node);
    for (size_t i = 0; i < count; i++) {
      auto child = YGNodeGetChild(node, i);
      const int32_t slot = slotOf(child);
      if (changedTrees && changedTrees->contains(slot)) continue;
      // a sibling edit leaves a clean absolute, block or flex child under the same owner.
      if (changedTrees && node == root && !(gFlags[slot] & kPendingReadback) && !YGNodeIsDirty(child)) {
        if (YGNodeStyleGetPositionType(child) == YGPositionTypeAbsolute) {
          const auto prior = gAbsolutePlacements.find(slot);
          if (prior != gAbsolutePlacements.end() && prior->second.parent == node) continue;
        } else {
          const auto blockPrior = gBlockPlacements.find(slot);
          if (blockPrior != gBlockPlacements.end() && blockPrior->second.parent == node) continue;
          if (canSkipForcedFlexChild(node, child)) continue;
        }
      }
      gWalk.push_back({child, 0, false, false});
    }
  }
}

// layout roots answer yoga as measured leaves and place their own children.
// css roots keep their logical children attached and queue placement from yoga.
// swiftui roots have device and keyboard inputs and register before the pass.
enum RootKind : uint8_t { kRootSwift, kRootBlock, kRootFlexText };
struct HiddenRoot {
  int32_t slot;
  YGNodeType type;
  size_t contentsChildrenCount = 0;
  std::vector<facebook::yoga::Node*> children;
};
std::vector<HiddenRoot> gHidden;
std::vector<int32_t> gHiddenIndex;

struct RootTask {
  int32_t slot;
  int32_t depth;
  RootKind kind;
};
std::vector<RootTask> gRootTasks;
std::vector<uint8_t> gBlockQueued;
constexpr auto deeperRootFirst = [](const RootTask& a, const RootTask& b) {
  return a.depth > b.depth;
};
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
thread_local std::vector<RootTask>* gCardQueuedRoots = nullptr;
#endif
void queueRoot(int32_t slot, int32_t depth, RootKind kind) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (gCardQueuedRoots) {
    gCardQueuedRoots->push_back({slot, depth, kind});
    return;
  }
#endif
  gRootTasks.push_back({slot, depth, kind});
  std::push_heap(gRootTasks.begin(), gRootTasks.end(), deeperRootFirst);
}
void updateBlockDelegate(int32_t slot);

std::vector<int32_t> gDirtyFlexTextContainers;
std::vector<uint8_t> gFlexTextQueued;
std::unordered_set<int32_t> gFlexTextContainers;
void markFlexTextContainerDirty(int32_t slot);
void resetFlexTextSlot(int32_t slot);
void syncDirtyFlexTextContainers();
void placeFlexText(int32_t slot);

// the size each root last placed its subtree at, by slot
struct RootPlacement {
  float width = NAN;
  float height = NAN;
  bool unboundedHeight = false;
  enum FrameKind : uint8_t { Unset, ContainingBlock, FlexRun } frameKind = Unset;
  uint32_t generation = 0;
  double keyboardInset = 0;
  float left = 0, top = 0;
  std::array<float, 4> frame{};
};
std::vector<RootPlacement> gPlaced;
// the block root a yoga measure is laying out: a measure lays its atomic boxes out at
// probe sizes, so that root places its contents again whatever its bounds
thread_local int32_t gMeasuringRoot = -1;
struct MeasuringRoot {
  int32_t previous;
  explicit MeasuringRoot(int32_t slot) : previous(std::exchange(gMeasuringRoot, slot)) {}
  ~MeasuringRoot() { gMeasuringRoot = previous; }
};
// block roots are the css boxes that cross from their owner into block layout.
std::vector<uint8_t> gBlock;
constexpr uint8_t kFloatSideMask = 7;
constexpr uint8_t kClearSideShift = 3;
constexpr uint8_t kFloatAndClearMask = 63;
constexpr uint8_t kInlineStaticPosition = 64;
constexpr uint8_t kInlineElided = 128;
std::vector<uint8_t> gFlowFlags;
struct LayoutRoots {
  int32_t count = 0;
  bool block = false;
};
std::vector<LayoutRoots> gLayoutRoots;
int32_t gBlockRootCount = 0;

void changeLayoutRoots(YGNodeRef node, int32_t change) {
  if (!change) return;
  for (; node; node = YGNodeGetOwner(node)) {
    gLayoutRoots[slotOf(node)].count += change;
    if (YGNodeStyleGetDisplay(node) == YGDisplayNone) break;
  }
}

void moveLayoutRoots(YGNodeRef node, YGNodeRef previousOwner, YGNodeRef nextOwner) {
  if (nextOwner) facebook::yoga::resolveRef(nextOwner)->invalidateDisplayNoneLayout();
  if (previousOwner == nextOwner || YGNodeStyleGetDisplay(node) == YGDisplayNone) return;
  const int32_t count = gLayoutRoots[slotOf(node)].count;
  changeLayoutRoots(previousOwner, -count);
  changeLayoutRoots(nextOwner, count);
}

YGNodeRef blockFlowOwner(YGNodeRef node) {
  auto* owner = YGNodeGetOwner(node);
  while (owner && YGNodeStyleGetDisplay(owner) == YGDisplayContents) owner = YGNodeGetOwner(owner);
  return owner;
}

void updateBlockRoots(int32_t slot, bool includeChildren = false) {
  auto* node = gNodes[slot];
  const auto* owner = gBlock[slot] ? blockFlowOwner(node) : nullptr;
  const bool block = gBlock[slot] && (!owner || !gBlock[slotOf(owner)]);
  if (std::exchange(gLayoutRoots[slot].block, block) != block) {
    gBlockRootCount += block ? 1 : -1;
    updateBlockDelegate(slot);
  }
  if (includeChildren || YGNodeStyleGetDisplay(node) == YGDisplayContents) {
    auto* yoga = facebook::yoga::resolveRef(node);
    for (auto* child : yoga->getChildren())
      if (child->getOwner() == yoga) updateBlockRoots(slotOf(child));
  }
}
struct FixedAnchor {
  peach_block::InlinePoint offset;
  bool right = false;
  bool valid = false;
};
std::unordered_map<int32_t, FixedAnchor> gViewportFixed;
std::array<float, 4> absoluteFrame(YGNodeRef node) {
  return {YGNodeLayoutGetLeft(node), YGNodeLayoutGetTop(node),
          YGNodeLayoutGetWidth(node), YGNodeLayoutGetHeight(node)};
}
peach_block::InlineEngine* gInlineEngine = nullptr;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
thread_local peach_block::InlineEngine* gCardInlineEngine = nullptr;
#endif
peach_block::InlineEngine* activeInlineEngine() {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (gCardInlineEngine) return gCardInlineEngine;
#endif
  return gInlineEngine;
}
// each inline box's border box per line from its last placement
struct PlacedInline {
  std::vector<peach_block::InlineRect> rects;
  uint64_t inkRevision = 0;
};
std::unordered_map<int32_t, PlacedInline> gInlineFragments;
struct PreciseLayoutOrigin {
  int32_t slot;
  int32_t swiftParent;
  double x, y, textOffsetY;
};
std::vector<PreciseLayoutOrigin> gPreciseLayoutOrigins;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
struct CardPlacementWrites {
  std::unordered_map<int32_t, PlacedInline> fragments;
  std::unordered_map<int32_t, std::optional<PreciseLayoutOrigin>> preciseOrigins;
  std::unordered_map<int32_t, std::optional<std::vector<peach_block::CollapsedBorder>>> borders;
};
thread_local CardPlacementWrites* gCardPlacementWrites = nullptr;

constexpr size_t kCardGroupSize = 24;
struct ColdCardBatch {
  std::vector<facebook::yoga::Node*> roots;
  std::unique_ptr<peach_block::FrozenInlineLayout> inlineLayout;
  std::vector<std::unique_ptr<peach_block::InlineEngine>> workers;
};
std::optional<ColdCardBatch> gColdCardBatch;
struct ColdCardColumn { double width; bool rtl; YGAlign alignment; };
std::unordered_map<int32_t, ColdCardColumn> gCardColdColumns;
#endif

PlacedInline& inlinePlacement(int32_t slot) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (gCardPlacementWrites) return gCardPlacementWrites->fragments[slot];
#endif
  return gInlineFragments[slot];
}

[[gnu::noinline]] void dropPreciseLayoutOrigin(int32_t slot) {
  const uint32_t index = gBindings[slot].preciseOrigin;
  const auto last = gPreciseLayoutOrigins.back();
  gPreciseLayoutOrigins[index - 1] = last;
  gBindings[last.slot].preciseOrigin = index;
  gPreciseLayoutOrigins.pop_back();
  gBindings[slot].preciseOrigin = 0;
}

[[gnu::noinline]] void setPreciseLayoutOrigin(PreciseLayoutOrigin origin) {
  auto& index = gBindings[origin.slot].preciseOrigin;
  if (index) {
    gPreciseLayoutOrigins[index - 1] = origin;
  } else {
    gPreciseLayoutOrigins.push_back(origin);
    index = static_cast<uint32_t>(gPreciseLayoutOrigins.size());
  }
}

const std::vector<facebook::yoga::Node*>& sourceChildren(int32_t slot) {
  if (static_cast<size_t>(slot) < gHiddenIndex.size() && gHiddenIndex[slot] >= 0)
    return gHidden[gHiddenIndex[slot]].children;
  return facebook::yoga::resolveRef(gNodes[slot])->getChildren();
}

void writeFrame(YGNodeRef ref, double x, double y, double width, double height,
                bool preserveOrigin = false, double textOffsetY = 0) {
  facebook::yoga::Node* node = facebook::yoga::resolveRef(ref);
  node->invalidateDisplayNoneLayout();
  using facebook::yoga::Dimension;
  using facebook::yoga::PhysicalEdge;
  const auto& layout = node->getLayout();
  const float fx = static_cast<float>(x), fy = static_cast<float>(y);
  const float fw = static_cast<float>(width), fh = static_cast<float>(height);
  const bool precise = preserveOrigin ? (x != fx || y != fy || textOffsetY != 0) :
      (std::abs(x - fx) >= 1.0 / 64 || std::abs(y - fy) >= 1.0 / 64);
  const int32_t slot = slotOf(node);
  const auto* owner = preserveOrigin ? YGNodeGetOwner(ref) : nullptr;
  const PreciseLayoutOrigin origin{slot, owner ? slotOf(owner) : -1, x, y, textOffsetY};
  bool hadPrecise = !gPreciseLayoutOrigins.empty() && gBindings[slot].preciseOrigin;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (gCardPlacementWrites) {
    auto& origins = gCardPlacementWrites->preciseOrigins;
    const auto previous = origins.find(slot);
    if (previous != origins.end()) hadPrecise = previous->second.has_value();
    if (precise || hadPrecise)
      origins.insert_or_assign(slot, precise ? std::optional(origin) : std::nullopt);
  } else
#endif
    if (precise) setPreciseLayoutOrigin(origin);
    else if (hadPrecise) dropPreciseLayoutOrigin(slot);
  if (!precise && !hadPrecise &&
      layout.position(PhysicalEdge::Left) == fx && layout.position(PhysicalEdge::Top) == fy &&
      layout.dimension(Dimension::Width) == fw && layout.dimension(Dimension::Height) == fh) {
    return;
  }
  node->setLayoutPosition(fx, PhysicalEdge::Left);
  node->setLayoutPosition(fy, PhysicalEdge::Top);
  node->setLayoutDimension(fw, Dimension::Width);
  node->setLayoutDimension(fh, Dimension::Height);
  node->setHasNewLayout(true);
  markReadbackPath(ref);
}

float yogaLength(double value) {
  return std::isnan(value) || std::isinf(value) ? YGUndefined : static_cast<float>(value);
}

// a frame that passed through yoga's floats can lose a millionth of a point, which
// must not cost a text the line it was sized for
float textHeightLimit(double height) { return yogaLength(height + 0.001); }

void clearDirtySubtree(const std::vector<facebook::yoga::Node*>& children) {
  for (facebook::yoga::Node* child : children) {
    if (!child->isDirty()) continue;
    if (!child->externalLayout() && child->style().display() != facebook::yoga::Display::None) {
      child->setDirty(false);
      clearDirtySubtree(child->getChildren());
    }
  }
}

#ifndef PEACH_NO_SWIFT_LAYOUT
// what a node's style record was last encoded from (peach_layout_bind)
struct EncodedInputs {
  bool encoded = false;
  // bound for an encode the next apply completes
  bool staged = false;
  // the last apply gave the node a swiftui layout or symbol baselines
  bool swift = false;
  bool hosted = false;
  int suppressMinHeight = 0;
  int baselines = 0;
  double styleEpoch = NAN;
  double scale = 1;
  double binding[kBindLanes] = {};
  // the first and last baselines and the first line center
  double symbol[3] = {NAN, NAN, NAN};
  double drawnBaseline = NAN;
};
struct SwiftNode {
  EncodedInputs inputs;
  uint8_t kind = peach_swift::kNone;
  float params[peach_swift::kParamCount];
  peach_swift::Size frame{NAN, NAN};
  peach_swift::Padding padding;
  peach_swift::TextSpacing textSpacing;
  peach_swift::Cache cache;
  std::vector<peach_swift::GridTrack> tracks;
  int32_t trackCount = 0;
  int32_t selection = -1;
  peach_swift::AbsolutePlacement absolute;
  SwiftNode() { peach_swift::defaultParams(params); }
};
struct SwiftTable {
  peach_style_store::SlotRecords<SwiftNode> records;
  static const SwiftNode& empty() {
    static const SwiftNode kEmpty{};
    return kEmpty;
  }
  size_t size() const { return records.size(); }
  void resize(size_t count) { records.resize(count); }
  void erase(int32_t slot) {
    if (slot >= 0) records.reset(static_cast<size_t>(slot));
  }
  const SwiftNode* find(int32_t slot) const {
    return slot >= 0 ? records.find(static_cast<size_t>(slot)) : nullptr;
  }
  SwiftNode* find(int32_t slot) {
    return slot >= 0 ? records.find(static_cast<size_t>(slot)) : nullptr;
  }
  const SwiftNode& read(int32_t slot) const {
    const auto* node = find(slot);
    return node ? *node : empty();
  }
  SwiftNode& write(int32_t slot) { return records.write(static_cast<size_t>(slot)); }
};
SwiftTable gSwift;
float gSwiftInput[peach_swift::kParamCount];
std::vector<peach_swift::GridTrack> gSwiftTracksInput;
std::unordered_set<int32_t> gSwiftNodes;
std::unordered_map<int32_t, peach_style_store::SwiftMatch> gSwiftMatches;
struct MatchFrame {
  double x = 0, y = 0, width = 0, height = 0;
};
struct MatchSource {
  int32_t slot;
  MatchFrame start, presented;
};
using MatchSources = std::unordered_map<std::string, MatchSource>;
std::unordered_map<int32_t, MatchSources> gMatchSources;
struct MatchFollower {
  std::string key;
  MatchFrame start, presented;
  bool flying = false;
};
std::unordered_map<int32_t, MatchFollower> gMatchFollowers;
// the matched views each departing view still moves, by the departing view's slot
std::unordered_map<int32_t, std::vector<int32_t>> gDepartingMatches;
// a leaving view rides the animated sizes and paddings already running when it was removed. it
// holds still in its host when its stack jumps, recenters or starts moving later (RAN iOS 27.0)
using Move = std::array<double, 2>;
// a place in one of the stacks around a leaving view: at rest, and as last drawn
struct Departure {
  int32_t slot;
  Move rest{NAN, NAN}, drawn{NAN, NAN}, ahead{NAN, NAN};
};
// the leaving views, each with its places from the inside out
std::unordered_map<int32_t, std::vector<Departure>> gDepartures;
// views with an animated dimension on them, and on or inside them, by the oldest one's commit
std::unordered_map<int32_t, uint64_t> gAnimated, gMovers;

Move contentOrigin(int32_t slot) {
  using namespace peach_swift;
  const auto& node = gSwift.read(slot);
  const auto axis = [](float outer, float align, float before, float after) {
    before = std::isnan(before) ? 0 : before;
    after = std::isnan(after) ? 0 : after;
    if (std::isnan(outer)) return double(before);
    return before + double(outer - before - after) * (align >= 0 ? align : 0.5);
  };
  return {axis(node.frame.width, node.params[kFrameAlignX], node.padding.leading, node.padding.trailing),
          axis(node.frame.height, node.params[kFrameAlignY], node.padding.top, node.padding.bottom)};
}

// swiftui stacks draw no layer of their own, so moving one moves its children within the host
bool layerlessSwift(int32_t slot) {
  using namespace peach_swift;
  const uint8_t kind = gSwift.read(slot).kind;
  return kind == kHStack || kind == kVStack || kind == kZStack || kind == kGrid || kind == kGridRow ||
      kind == kViewThatFits || kind == kFitCandidate || kind == kCustom || kind == kGeometryReader;
}
struct SwiftRootInsets {
  peach_swift::Insets insets{};
  peach_swift::Insets band{};
  bool operator==(const SwiftRootInsets&) const = default;
};
std::unordered_map<int32_t, SwiftRootInsets> gSwiftRootInsets;

YGNodeRef rowOwner(YGNodeRef node) {
  YGNodeRef owner = YGNodeGetOwner(node);
  while (owner && YGNodeStyleGetDisplay(owner) == YGDisplayContents) owner = YGNodeGetOwner(owner);
  const auto* state = owner ? gSwift.find(slotOf(owner)) : nullptr;
  return state && state->kind == peach_swift::kHost &&
      state->params[peach_swift::kHostRowScale] > 0 ? owner : nullptr;
}

// whether a leaf takes its proposal's width, which the kit's flex emulation of
// a swiftui view asks for with a percentage width, a full-width floor, or
// by stretching across a parent that is not a row
bool fillsWidth(YGNodeRef node) {
  if (YGNodeStyleGetWidth(node).unit == YGUnitPercent) return true;
  const YGValue minimum = YGNodeStyleGetMinWidth(node);
  if (minimum.unit == YGUnitPercent && minimum.value == 100) return true;
  if (YGNodeStyleGetAlignSelf(node) != YGAlignStretch) return false;
  for (YGNodeRef parent = YGNodeGetOwner(node); parent != nullptr; parent = YGNodeGetOwner(parent)) {
    const uint8_t kind = gSwift.read(slotOf(parent)).kind;
    if (kind != peach_swift::kZStack)
      return kind != peach_swift::kHStack && kind != peach_swift::kGridRow;
  }
  return true;
}

// whether an auto-height wrapper passes the proposal to a child that fills it
// by percentage, as a width-only swiftui frame does for a shape
bool contentFillsHeight(YGNodeRef node) {
  const YGUnit unit = YGNodeStyleGetHeight(node).unit;
  if ((unit != YGUnitAuto && unit != YGUnitUndefined) || YGNodeHasMeasureFunc(node)) return false;
  for (size_t index = 0; index < YGNodeGetChildCount(node); ++index) {
    YGNodeRef child = YGNodeGetChild(node, index);
    if (YGNodeStyleGetDisplay(child) == YGDisplayNone ||
        YGNodeStyleGetPositionType(child) == YGPositionTypeAbsolute) continue;
    if (YGNodeStyleGetHeight(child).unit == YGUnitPercent || contentFillsHeight(child)) return true;
  }
  return false;
}

// whether a leaf takes its proposal's height: a percentage height, the kit's
// flex greed, a stretch across a row, or content that fills by percentage
bool fillsHeight(YGNodeRef node) {
  if (YGNodeStyleGetHeight(node).unit == YGUnitPercent || contentFillsHeight(node)) return true;
  if (facebook::yoga::resolveRef(node)->resolveFlexGrow() > 0) return true;
  if (YGNodeStyleGetAlignSelf(node) != YGAlignStretch) return false;
  for (YGNodeRef parent = YGNodeGetOwner(node); parent != nullptr; parent = YGNodeGetOwner(parent)) {
    const uint8_t kind = gSwift.read(slotOf(parent)).kind;
    if (kind != peach_swift::kZStack)
      return kind == peach_swift::kHStack || kind == peach_swift::kGridRow;
  }
  return true;
}

// a react native subtree inside swiftui answers a proposal with its own yoga
// size, as One's slot does: its content size, or the proposal when that is
// smaller or the subtree fills it. yoga lays a root out at exactly the height
// it is given, so a hugging subtree gets the proposed height only to clip.
double wholePixels(int32_t slot, float length) {
  return peach_swift::pixelLength(length, gBindings[slot].point);
}

peach_swift::Size nestedYoga(YGNodeRef node, peach_swift::Proposal proposal) {
  const bool fills = !std::isnan(proposal.width) && fillsWidth(node);
  const bool bounded = std::isfinite(proposal.height);
  float width = fills ? yogaLength(proposal.width) : YGUndefined;
  float height = bounded && fillsHeight(node) ? yogaLength(proposal.height) : YGUndefined;
  YGNodeCalculateLayout(node, width, height, YGDirectionLTR);
  if (!fills && std::isfinite(proposal.width) && YGNodeLayoutGetWidth(node) > proposal.width) {
    width = static_cast<float>(proposal.width);
    YGNodeCalculateLayout(node, width, height, YGDirectionLTR);
  }
  if (bounded && std::isnan(height) && YGNodeLayoutGetHeight(node) > proposal.height) {
    height = static_cast<float>(proposal.height);
    YGNodeCalculateLayout(node, width, height, YGDirectionLTR);
  }
  if (fills && std::isinf(proposal.width)) return {INFINITY, wholePixels(slotOf(node), YGNodeLayoutGetHeight(node))};
  const double laidWidth = wholePixels(slotOf(node), YGNodeLayoutGetWidth(node));
  // yoga applies an aspect ratio only to a child, so a root takes the height
  // its ratio gives at its width. a root capped at a share of its proposal's
  // height is the ratio rect that fits inside the proposal, as
  // .aspectRatio(contentMode: .fit) answers a size
  const float ratio = YGNodeStyleGetAspectRatio(node);
  if (ratio > 0 && YGNodeStyleGetHeight(node).unit == YGUnitAuto) {
    const YGValue cap = YGNodeStyleGetMaxHeight(node);
    const double ratioWidth = bounded && cap.unit == YGUnitPercent
        ? std::min(laidWidth, proposal.height * cap.value / 100 * ratio)
        : laidWidth;
    YGNodeCalculateLayout(node, static_cast<float>(ratioWidth),
                          static_cast<float>(ratioWidth / ratio), YGDirectionLTR);
    return {ratioWidth, wholePixels(slotOf(node), YGNodeLayoutGetHeight(node))};
  }
  return {laidWidth, wholePixels(slotOf(node), YGNodeLayoutGetHeight(node))};
}

peach_swift::Size swiftText(int32_t slot, peach_swift::Proposal proposal,
                            int32_t* usedHeightMode = nullptr) {
  const bool bounded = std::isfinite(proposal.width);
  double width = 0;
  double height = 0;
  const double maxWidth = bounded ? std::max(proposal.width, 0.0) : kUnbounded;
  const YGMeasureMode widthMode = bounded ? YGMeasureModeAtMost : YGMeasureModeUndefined;
  int32_t heightMode =
      std::isfinite(proposal.height) ? YGMeasureModeAtMost : YGMeasureModeUndefined;
  textSize(slot, maxWidth, widthMode, yogaLength(proposal.height),
           static_cast<YGMeasureMode>(heightMode), width, height);
  // a Text proposed less height than its lines keeps the lines that fit
  const float limit = textHeightLimit(proposal.height);
  if (std::isfinite(proposal.height) && static_cast<float>(height) > limit) {
    heightMode = kMeasureModeLines;
    const SuppliedMeasure* supplied =
        resolveMeasure(slot, maxWidth, widthMode, limit, kMeasureModeLines);
    if (!supplied) {
      if (usedHeightMode) *usedHeightMode = heightMode;
      return {0, 0};
    }
    width = supplied->measuredWidth;
    height = supplied->measuredHeight;
  }
  if (usedHeightMode) *usedHeightMode = heightMode;
  return {peach_text::swiftTextWidth(width, maxWidth, gTextMeasures[slot].scale), height};
}

bool isText(int32_t slot) {
  return YGNodeHasMeasureFunc(gNodes[slot]) && (gTextMeasures[slot].policy & kMeasureText);
}

class YogaSwiftTree final : public peach_swift::Tree {
 public:
  ~YogaSwiftTree() override {
    if (rowRoot_) YGNodeFree(rowRoot_);
    if (absoluteRoot_) YGNodeFree(absoluteRoot_);
  }
  peach_swift::ListWindow listWindow(int32_t slot) override {
    peach_device device = peach_core_scene::sceneDevice();
    bool inOpenDuoSheet = false, calendarInOneHost = false;
#ifndef PEACH_CORE_ABI
    const auto* table = peach_core_txn::sceneNodeTable();
    const auto handle = table->handle(slot);
    const auto surface = peach::one::surfaceForNode(handle);
    if (surface) peach::one::surfaceDevice(surface, &device);
    auto fn = peach_layout::controllerHooks().nativeSheetIsOpenDuoFor;
    inOpenDuoSheet = fn && fn(handle);
    if (gSwift.read(slot).kind == peach_swift::kMultiDatePicker) {
      auto& scene = peach_core_scene::sceneSlots();
      for (int parent = slot; parent >= 0 && !calendarInOneHost; parent = scene.integers(parent)[peach_scene::kParent])
        calendarInOneHost = peach::one::isMeasuredLeaf(parent);
    }
#endif
    return {device.width, device.scale, device.safe_left, device.safe_right, inOpenDuoSheet, device.duo_pose,
            calendarInOneHost};
  }
  uint8_t kind(int32_t slot) override {
    const uint8_t kind = gSwift.read(slot).kind;
    return kind == peach_swift::kNone ? peach_swift::kLeaf : kind;
  }
  const float* params(int32_t slot) override { return gSwift.read(slot).params; }
  peach_swift::Size fixedFrame(int32_t slot) override { return gSwift.read(slot).frame; }
  const peach_swift::Padding& padding(int32_t slot) override { return gSwift.read(slot).padding; }
  void setTopPadding(int32_t slot, double top) override {
    if (gSwift.read(slot).padding.top != float(top)) gSwift.write(slot).padding.top = float(top);
  }
  const peach_swift::GridTrack* gridTracks(int32_t slot, int32_t& count) override {
    const auto& tracks = gSwift.read(slot).tracks;
    count = static_cast<int32_t>(tracks.size());
    return tracks.data();
  }
  void gridTrackCount(int32_t slot, int32_t count) override { gSwift.write(slot).trackCount = count; }
  // the candidates swiftui leaves out stay mounted for measuring but never draw or take a touch
  void selectChild(int32_t slot, int32_t index) override {
    gSwift.write(slot).selection = index;
    for (int32_t at = 0, candidate = 0, count = childCount(slot); at < count; ++at) {
      const int32_t node = child(slot, at);
      if (kind(node) == peach_swift::kBackground) continue;
      const bool hidden = candidate++ != index;
      if (static_cast<size_t>(node) >= peach_paint::paintNodeFacts.size()) continue;
      uint32_t& flags = peach_paint::paintNodeFacts[node].flags;
      if (((flags & peach_paint::kNodeHidden) != 0) == hidden) continue;
      flags ^= peach_paint::kNodeHidden;
      peach_scene_dirty(node, 1, 1);
    }
  }
  double gridAvailable(int32_t slot, bool horizontal, double available, bool placing) override {
    const YGNodeRef owner = YGNodeGetOwner(gNodes[slot]);
    // a swift layout parent has already inset its proposal.
    if (!owner || gSwift.read(slotOf(owner)).kind != peach_swift::kNone) return available;
    if (placing) return horizontal ? YGNodeLayoutGetHeight(owner) : YGNodeLayoutGetWidth(owner);
    const YGEdge a = horizontal ? YGEdgeTop : YGEdgeLeft;
    const YGEdge b = horizontal ? YGEdgeBottom : YGEdgeRight;
    return available + YGNodeLayoutGetPadding(owner, a) + YGNodeLayoutGetPadding(owner, b) +
           YGNodeLayoutGetBorder(owner, a) + YGNodeLayoutGetBorder(owner, b);
  }
  int32_t childCount(int32_t slot) override { return static_cast<int32_t>(lists(slot).flow.size()); }
  int32_t child(int32_t slot, int32_t index) override { return lists(slot).flow[index]; }
  peach_swift::Size measureLeaf(int32_t slot, peach_swift::Proposal proposal) override {
    YGNodeRef node = gNodes[slot];
    const float spaceKind = gSwift.read(slot).params[peach_swift::kSpaceKind];
    if (isText(slot) && spaceKind == 1)
      return swiftText(slot, proposal);
    // fixed symbol frames keep double precision through swiftui layout so list
    // rows ceil to the same device pixel as iOS
    if (spaceKind == 2 && !rowOwner(node)) {
      const auto& facts = peach_paint::styleFacts(slot);
      const auto* width = facts.key(peach_paint::paintField("sfSymbolWidth"));
      const auto* height = facts.key(peach_paint::paintField("sfSymbolHeight"));
      if (width && height && width->value.kind == peach_paint::kNumber &&
          height->value.kind == peach_paint::kNumber)
        return {width->value.number, height->value.number};
    }
    return rowOwner(node) ? rowYoga(node, proposal) : nestedYoga(node, proposal);
  }
  peach_swift::Size measureCustom(int32_t slot, peach_swift::Proposal proposal) override {
    return peach_swift_readbacks::customLayout(*this, slot, proposal, nullptr);
  }
  void placeCustom(int32_t slot, double x, double y, peach_swift::Size size,
                   peach_swift::Proposal proposal, peach_swift::CustomPlacementSink output) override {
    const peach_rect bounds{x, y, size.width, size.height};
    peach_swift_readbacks::customLayout(*this, slot, proposal, &bounds, output);
  }
  const SuppliedMeasure* suppliedText(int32_t slot, peach_swift::Proposal proposal) {
    const bool bounded = std::isfinite(proposal.width);
    const double width = bounded ? std::max(0.0, proposal.width) : kUnbounded;
    const int widthMode = bounded ? YGMeasureModeAtMost : YGMeasureModeUndefined;
    const float height = textHeightLimit(proposal.height);
    const int heightMode = std::isfinite(proposal.height) ? YGMeasureModeAtMost : YGMeasureModeUndefined;
    const SuppliedMeasure* supplied = resolveMeasure(slot, width, widthMode, height, heightMode);
    if (supplied && std::isfinite(proposal.height) && static_cast<float>(supplied->measuredHeight) > height)
      return resolveMeasure(slot, width, widthMode, height, kMeasureModeLines);
    return supplied;
  }
  double firstLineCenter(int32_t slot, peach_swift::Proposal proposal) override {
    if (!isText(slot)) {
      const auto* center = peach_paint::styleFacts(slot).key(peach_paint::paintField("sfSymbolFirstTextLineCenter"));
      return center && center->value.kind == peach_paint::kNumber ? center->value.number : NAN;
    }
    if (gTextMeasures[slot].policy & peach_layout::kMeasureHost) {
      swiftText(slot, proposal);
      auto* table = peach_core_txn::sceneNodeTable();
      const auto* record = table->record(table->handle(slot));
      return record && record->layoutText ? record->layoutText->guides[0] : NAN;
    }
    const auto* supplied = suppliedText(slot, proposal);
    return supplied ? supplied->firstLineCenter : NAN;
  }
  peach_swift::Baselines textBaselines(int32_t slot, peach_swift::Proposal proposal) override {
    if (isText(slot)) {
      if (gTextMeasures[slot].policy & peach_layout::kMeasureHost) {
        swiftText(slot, proposal);
        const auto& guides = gTextMeasures[slot].baselines;
        return {guides[0], guides[1]};
      }
      const auto* supplied = suppliedText(slot, proposal);
      return supplied ? supplied->baselines : peach_swift::Baselines{};
    }
    peach_swift::Baselines result;
    if (const auto* symbol = peach_paint::styleFacts(slot).key(peach_paint::paintField("sfSymbolBaseline"));
        symbol && symbol->value.kind == peach_paint::kNumber)
      result = {symbol->value.number, symbol->value.number};
    for (auto* child : sourceChildren(slot)) {
      if (YGNodeStyleGetDisplay(child) == YGDisplayNone ||
          YGNodeStyleGetPositionType(child) == YGPositionTypeAbsolute) continue;
      const auto guides = textBaselines(slotOf(child),
          {YGNodeLayoutGetWidth(child), YGNodeLayoutGetHeight(child)});
      const double y = YGNodeLayoutGetTop(child);
      if (!std::isnan(guides.first)) result.first = std::isnan(result.first)
          ? y + guides.first : std::min(result.first, y + guides.first);
      if (!std::isnan(guides.last)) result.last = std::isnan(result.last)
          ? y + guides.last : std::max(result.last, y + guides.last);
    }
    if (rowOwner(gNodes[slot])) {
      const double top = YGNodeLayoutGetTop(gNodes[slot]);
      if (!std::isnan(result.first)) result.first += top;
      if (!std::isnan(result.last)) result.last += top;
    }
    return result;
  }
  peach_swift::TextSpacing hostTextSpacing(int32_t slot, bool bottom) override {
    const auto& spacing = gSwift.read(slot).textSpacing;
    if (gSwift.read(slot).params[peach_swift::kSpaceKind] == 2) {
      const auto& facts = peach_paint::styleFacts(slot);
      const auto* baseline = facts.key(peach_paint::paintField("sfSymbolBaseline"));
      const auto* height = facts.key(peach_paint::paintField("sfSymbolHeight"));
      if (!baseline || !height || baseline->value.kind != peach_paint::kNumber ||
          height->value.kind != peach_paint::kNumber)
        return {};
      const double below = height->value.number - baseline->value.number;
      return {spacing.top + below, spacing.bottom + below};
    }
    if (!std::isnan(bottom ? spacing.bottom : spacing.top)) return spacing;
    const auto hasPad = [](YGNodeRef node, YGEdge edge) {
      const YGValue v = YGNodeStyleGetPadding(node, edge);
      return (v.unit == YGUnitPoint || v.unit == YGUnitPercent) && v.value > 0;
    };
    const YGEdge edge = bottom ? YGEdgeBottom : YGEdgeTop;
    int32_t cur = slot;
    for (int depth = 0; depth < 8; ++depth) {
      YGNodeRef node = gNodes[cur];
      if (!node || hasPad(node, edge) || hasPad(node, YGEdgeVertical) || hasPad(node, YGEdgeAll))
        return {};
      const YGValue h = YGNodeStyleGetHeight(node);
      if (h.unit == YGUnitPoint || h.unit == YGUnitPercent) return {};
      if (isText(cur)) {
        swiftText(cur, {NAN, NAN});
        auto* table = peach_core_txn::sceneNodeTable();
        const auto* record = table ? table->record(table->handle(cur)) : nullptr;
        if (!record || !record->layoutText) return {};
        const auto& s = record->layoutText->spacing;
        return {s[0], s[1], s[2]};
      }
      int32_t only = -1;
      for (auto* child : sourceChildren(cur)) {
        if (YGNodeStyleGetDisplay(child) == YGDisplayNone ||
            YGNodeStyleGetPositionType(child) == YGPositionTypeAbsolute) continue;
        if (only >= 0) return {};
        only = slotOf(child);
      }
      if (only < 0) return {};
      cur = only;
    }
    return {};
  }
  peach_swift::Cache& cache(int32_t slot) override { return gSwift.write(slot).cache; }
  double placementScale(int32_t slot) override {
    return gBindings[slot].rules ? 0 : gBindings[slot].scale;
  }
  double drawingScale(int32_t slot) override {
    return !gBindings[slot].rules && kind(slot) == peach_swift::kLeaf && isText(slot) &&
        params(slot)[peach_swift::kSpaceKind] == 1 ? gBindings[slot].point : 0;
  }
  peach_swift::Padding scrollInsets(int32_t slot) override { return peach::scroll::swiftContentInsets(slot); }
  static peach_swift::AbsolutePlacement absolutePlacement(
      int32_t host, peach_swift::Size bounds, const facebook::yoga::Node* child) {
    const auto top = child->style().position(facebook::yoga::Edge::Top);
    return {host, top.value().unwrapOrDefault(0), bounds};
  }
  bool canSkipCleanPlacement(int32_t slot) override {
    // perf: allow clean SwiftUI subtree placement skipping during apply=1 passes unless a descendant
    // needs kClientPublishFittedText; previously gSwiftTextPlacements disabled all clean-placement caching.
    const auto& state = gSwift.read(slot);
    if (gSwiftTextPlacements && state.cache.hasClientTextPublish) return false;
    auto* node = facebook::yoga::resolveRef(gNodes[slot]);
    if (!node || node->isDirty() || node->getLayout().zeroedForDisplayNone) return false;
    const auto& absChildren = lists(slot).absolute;
    if (absChildren.empty()) return true;
    const auto& placed = state.cache.placed;
    if (!placed.valid) return false;
    for (const int32_t absolute : absChildren) {
      auto* abs = facebook::yoga::resolveRef(gNodes[absolute]);
      const auto& absState = gSwift.read(absolute);
      if (!abs || abs->isDirty() || abs->getLayout().zeroedForDisplayNone ||
          (gSwiftTextPlacements && absState.cache.hasClientTextPublish) ||
          absState.absolute != absolutePlacement(slot, placed.size, abs)) {
        return false;
      }
    }
    return true;
  }
  void place(int32_t slot, double x, double y, peach_swift::Size size,
             peach_swift::Proposal proposal, peach_swift::Insets insets) {
    place(slot, x, y, size, proposal, insets, 0, {0, 0, size.width, size.height});
  }
  void place(int32_t slot, double x, double y, peach_swift::Size size,
             peach_swift::Proposal proposal, peach_swift::Insets insets, double textOffsetY,
             const peach_swift::LayoutGeometry& layout) override {
    if (tracksGeometrySafeArea_) peach_swift_readbacks::geometryLayoutChanged(slot, layout, insets);
    YGNodeRef node = gNodes[slot];
    if (kind(slot) == peach_swift::kScroll &&
        peach::scroll::stageSwiftLayoutInsets(slot, insets)) {
      YGNodeSetHasNewLayout(node, true);
      markReadbackPath(node);
    }
    const bool swiftTextLeaf = kind(slot) == peach_swift::kLeaf && isText(slot) &&
        params(slot)[peach_swift::kSpaceKind] == 1;
    if (kind(slot) == peach_swift::kLeaf && !swiftTextLeaf && rowOwner(node)) {
      rowYoga(node, {size.width, size.height});
      writeFrame(node, x + YGNodeLayoutGetLeft(node), y + YGNodeLayoutGetTop(node),
                 YGNodeLayoutGetWidth(node), YGNodeLayoutGetHeight(node));
      return;
    }
    if (peach_swift::hostLaysOutChildren(kind(slot))) {
      const auto sameNum = [](double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); };
      auto& leafCache = gSwift.write(slot).cache;
      auto& placed = leafCache.placed;
      if (canSkipCleanPlacement(slot) && placed.valid && placed.rightToLeft == layout.rightToLeft &&
          sameNum(placed.size.width, size.width) && sameNum(placed.size.height, size.height) &&
          sameNum(placed.proposal.width, proposal.width) && sameNum(placed.proposal.height, proposal.height)) {
        if (leafCache.hasClientTextPublish) {
          this->clientTextPublish = true;
          if (gClientTextPublish) *gClientTextPublish = true;
        }
        writeFrame(node, x, y, size.width, size.height, swiftTextLeaf, textOffsetY);
        return;
      }
      bool leafTextPublish = false;
      // a leaf ends laid out at the proposal it was placed with
      if (swiftTextLeaf) {
        int32_t heightMode = YGMeasureModeUndefined;
        swiftText(slot, proposal, &heightMode);
        const int policy = gTextMeasures[slot].policy;
        if ((policy & kMeasureHeightProposal) &&
            !(policy & peach_layout::kMeasureHost) && size.width > 0 && size.height > 0) {
          leafTextPublish = true;
          if (gSwiftTextPlacements) {
            const bool bounded = std::isfinite(proposal.width);
            const bool boundedHeight =
                heightMode != YGMeasureModeUndefined && std::isfinite(proposal.height);
            gSwiftTextPlacements->insert_or_assign(slot, SwiftTextPlacement{
                bounded ? std::max(0.0, proposal.width) : kUnbounded,
                bounded ? YGMeasureModeAtMost : YGMeasureModeUndefined,
                boundedHeight ? std::max(0.0, proposal.height) : NAN,
                heightMode,
                size.width, size.height});
          }
        }
      } else {
        auto* prevPublish = std::exchange(gClientTextPublish, &leafTextPublish);
        YGNodeCalculateLayout(node, static_cast<float>(size.width), static_cast<float>(size.height),
                              layout.rightToLeft ? YGDirectionRTL : YGDirectionLTR);
        gClientTextPublish = prevPublish;
      }
      auto& leafCacheAfter = gSwift.write(slot).cache;
      leafCacheAfter.hasClientTextPublish = leafTextPublish;
      if (leafTextPublish) {
        this->clientTextPublish = true;
        if (gClientTextPublish) *gClientTextPublish = true;
      }
      if (gMeasureRequests.empty())
        leafCacheAfter.placed = {.valid = true, .size = size, .proposal = proposal, .rightToLeft = layout.rightToLeft, .x = x, .y = y};
    }
    writeFrame(node, x, y, size.width, size.height, swiftTextLeaf, textOffsetY);
    for (const int32_t absolute : lists(slot).absolute) {
      YGNodeRef absNode = gNodes[absolute];
      auto* child = facebook::yoga::resolveRef(absNode);
      auto& absState = gSwift.write(absolute);
      const auto placement = absolutePlacement(slot, size, child);
      if ((!gSwiftTextPlacements || !absState.cache.hasClientTextPublish) && !child->isDirty() &&
          !child->getLayout().zeroedForDisplayNone &&
          absState.absolute == placement) {
        if (absState.cache.hasClientTextPublish) {
          this->clientTextPublish = true;
          if (gClientTextPublish) *gClientTextPublish = true;
        }
        continue;
      }
      if (!absoluteRoot_) absoluteRoot_ = YGNodeNewWithConfig(YGNodeGetConfig(absNode));
      const YGNodeRef owner = YGNodeGetOwner(absNode);
      auto* root = facebook::yoga::resolveRef(absoluteRoot_);
      root->setChildren({child});
      child->setOwner(root);
      root->setDirty(true);
      bool absTextPublish = false;
      auto* prevPublish = std::exchange(gClientTextPublish, &absTextPublish);
      YGNodeCalculateLayout(absoluteRoot_, static_cast<float>(size.width),
                            static_cast<float>(size.height), layout.rightToLeft ? YGDirectionRTL : YGDirectionLTR);
      gClientTextPublish = prevPublish;
      auto& absStateAfter = gSwift.write(absolute);
      absStateAfter.cache.hasClientTextPublish = absTextPublish;
      if (absTextPublish) {
        this->clientTextPublish = true;
        if (gClientTextPublish) *gClientTextPublish = true;
      }
      writeFrame(absNode, YGNodeLayoutGetLeft(absNode), YGNodeLayoutGetTop(absNode),
                 YGNodeLayoutGetWidth(absNode), YGNodeLayoutGetHeight(absNode));
      if (gMeasureRequests.empty()) absStateAfter.absolute = placement;
      child->setOwner(facebook::yoga::resolveRef(owner));
      root->setChildren({});
    }
  }

 private:
  const bool tracksGeometrySafeArea_ = peach_swift_readbacks::tracksGeometrySafeArea();
  YGNodeRef rowRoot_ = nullptr;
  YGNodeRef absoluteRoot_ = nullptr;

  // a list cell's react native slot keeps its yoga parent so stretch,
  // margins, alignment and aspect ratio resolve as they do in a normal row
  peach_swift::Size rowYoga(YGNodeRef node, peach_swift::Proposal proposal) {
    if (!rowRoot_) rowRoot_ = YGNodeNewWithConfig(YGNodeGetConfig(node));
    const YGNodeRef owner = YGNodeGetOwner(node);
    const YGNodeRef row = rowOwner(node);
    YGNodeStyleSetAlignItems(rowRoot_, YGNodeStyleGetAlignItems(row));
    YGNodeStyleSetJustifyContent(rowRoot_, YGNodeStyleGetJustifyContent(row));
    auto* root = facebook::yoga::resolveRef(rowRoot_);
    auto* child = facebook::yoga::resolveRef(node);
    const float height = std::isfinite(proposal.height) && fillsHeight(node) ? yogaLength(proposal.height) : YGUndefined;
    root->setChildren({child});
    child->setOwner(root);
    root->setDirty(true);
    YGNodeCalculateLayout(rowRoot_, yogaLength(proposal.width), height, YGDirectionLTR);
    const double scale = gSwift.read(slotOf(row)).params[peach_swift::kHostRowScale];
    const double pixel = 1 / scale;
    const double fitted = peach_swift_height::fittedYogaHeight(
        peach_core_txn::sceneNodeTable()->handle(slotOf(node)), pixel) +
        YGNodeLayoutGetMargin(node, YGEdgeTop) + YGNodeLayoutGetMargin(node, YGEdgeBottom);
    const double laid = YGNodeLayoutGetHeight(rowRoot_);
    const peach_swift::Size size = {YGNodeLayoutGetWidth(rowRoot_),
        !std::isfinite(height) && std::abs(fitted - laid) < pixel / 2 ? fitted : laid};
    child->setOwner(facebook::yoga::resolveRef(owner));
    root->setChildren({});
    return size;
  }

  struct Lists {
    std::vector<int32_t> flow;
    std::vector<int32_t> absolute;
  };
  std::unordered_map<int32_t, Lists> lists_;

  // display contents passes its children through with a zero frame of its
  // own; hidden children keep yoga's zero
  void collect(const std::vector<facebook::yoga::Node*>& children, Lists& out) {
    for (facebook::yoga::Node* child : children) {
      const int32_t slot = slotOf(child);
      const YGDisplay display = YGNodeStyleGetDisplay(child);
      if (display == YGDisplayNone) {
        writeFrame(child, 0, 0, 0, 0);
      } else if (display == YGDisplayContents) {
        writeFrame(child, 0, 0, 0, 0);
        collect(child->getChildren(), out);
      } else if (YGNodeStyleGetPositionType(child) == YGPositionTypeAbsolute) {
        out.absolute.push_back(slot);
      } else {
        out.flow.push_back(slot);
      }
    }
  }

  Lists& lists(int32_t slot) {
    const auto found = lists_.find(slot);
    if (found != lists_.end()) return found->second;
    Lists& out = lists_[slot];
    // a leaf or a shape lays out its own children with yoga
    if (!peach_swift::hostLaysOutChildren(kind(slot))) collect(sourceChildren(slot), out);
    return out;
  }
};

// a follower keeps its slot in the parent stack. only the child inside the
// modifier takes the shared proposal and moves to the source's anchor. a view
// that is leaving follows the view that replaced it.
void placeMatchedChildren(YogaSwiftTree& tree, YGNodeRef root, int32_t rootSlot) {
  const auto departing = [root](int32_t slot) {
    int32_t found = -1;
    for (auto node = gNodes[slot]; node && node != root; node = YGNodeGetOwner(node))
      if (gBindings[slotOf(node)].retainFrame) found = slotOf(node);
    return found;
  };
  const bool presenting = !gTransitionRoots.empty() && peach_swift_animation::presentsLayout();
  const auto frame = [root, presenting](int32_t slot, MatchFrame& out, int32_t retained = -1) {
    auto node = gNodes[slot];
    out.width = YGNodeLayoutGetWidth(node);
    out.height = YGNodeLayoutGetHeight(node);
    if (retained >= 0) {
      const auto* own = peach_scene::scene_doubles + slot * peach_scene::kF64Stride;
      out.width = own[2];
      out.height = own[3];
    }
    // a departing view keeps its published place in the host, and an inserted one is already at its
    // destination there while the stacks around them move
    int32_t still = retained;
    for (auto at = node; presenting && still < 0 && at && at != root; at = YGNodeGetOwner(at))
      if (gTransitionRoots.contains(slotOf(at))) still = slotOf(at);
    for (bool below = true; still >= 0 && node && node != root; node = YGNodeGetOwner(node)) {
      const int32_t at = slotOf(node);
      if (!below && !layerlessSwift(at)) break;
      if (at == still) below = false;
      const auto* published = peach_scene::scene_doubles + at * peach_scene::kF64Stride;
      const bool laidOut = below && retained < 0;
      out.x += laidOut ? YGNodeLayoutGetLeft(node) : published[0];
      out.y += laidOut ? YGNodeLayoutGetTop(node) : published[1];
    }
    for (; node && node != root; node = YGNodeGetOwner(node)) {
      out.x += YGNodeLayoutGetLeft(node);
      out.y += YGNodeLayoutGetTop(node);
    }
    return node == root;
  };
  auto& prior = gMatchSources[rootSlot];
  MatchSources sources;
  for (const auto& [slot, match] : gSwiftMatches) {
    MatchFrame target;
    if (!match.source || !frame(slot, target)) continue;
    target.x += target.width * match.x;
    target.y += target.height * match.y;
    auto& source = sources.try_emplace(match.key, MatchSource{slot, target, target}).first->second;
    const auto previous = prior.find(match.key);
    if (previous == prior.end() || match.progress == 1) continue;
    const auto& before = previous->second;
    source.start = before.slot == slot ? before.start : before.presented;
    if (match.position) {
      source.presented.x = std::lerp(source.start.x, target.x, match.progress);
      source.presented.y = std::lerp(source.start.y, target.y, match.progress);
    }
    if (match.size) {
      source.presented.width = std::lerp(source.start.width, target.width, match.progress);
      source.presented.height = std::lerp(source.start.height, target.height, match.progress);
    }
  }
  prior = std::move(sources);
  for (const auto& [slot, match] : gSwiftMatches) {
    const auto found = prior.find(match.key);
    if (found == prior.end()) continue;
    MatchFrame own;
    const int32_t retained = departing(slot);
    if (!frame(slot, own, retained) || tree.childCount(slot) != 1) continue;
    MatchFrame source = found->second.presented;
    // a follower given another key flies there from where it was drawn. geometry readers see where it lands
    if (!match.source && !peach_swift_animation::readsModelLayout()) {
      auto& follower = gMatchFollowers.try_emplace(slot, MatchFollower{match.key, source, source}).first->second;
      if (follower.key != match.key) {
        follower.key = match.key;
        follower.start = follower.presented;
        follower.flying = true;
      }
      if (match.progress == 1) follower.flying = false;
      if (follower.flying) {
        source.x = std::lerp(follower.start.x, source.x, match.progress);
        source.y = std::lerp(follower.start.y, source.y, match.progress);
        source.width = std::lerp(follower.start.width, source.width, match.progress);
        source.height = std::lerp(follower.start.height, source.height, match.progress);
      }
      follower.presented = source;
    }
    peach_swift::Size size = match.size ? peach_swift::Size{source.width, source.height}
                                       : peach_swift::Size{own.width, own.height};
    const double x = match.position ? source.x - own.x - size.width * match.x : 0;
    const double y = match.position ? source.y - own.y - size.height * match.y : 0;
    const auto child = tree.child(slot, 0);
    const peach_swift::Proposal proposal{size.width, size.height};
    // the match borrows the source's frame but stays in its own list and container.
    const auto& context = tree.cache(slot);
    tree.container = context.container;
    tree.listMargins = context.listMargins;
    tree.place(child, x, y, size, proposal, {});
    if (!peach_swift::hostLaysOutChildren(tree.kind(child)))
      peach_swift::placeChildren(tree, child, size, proposal);
    if (retained >= 0) {
      gDepartingMatches[retained].push_back(child);
      forceSubtree(gNodes[child]);
    }
  }
}

double yogaProposal(float length, YGMeasureMode mode) {
  return mode == YGMeasureModeUndefined ? NAN : length;
}

bool hasMatchedRNContentHeight(int32_t slot) {
  using peach_style_store::field;
  using peach_style_store::layoutStyleFlag;
  for (auto* child : sourceChildren(slot)) {
    const auto childSlot = slotOf(child);
    if (YGNodeStyleGetDisplay(child) == YGDisplayNone ||
        YGNodeStyleGetPositionType(child) == YGPositionTypeAbsolute ||
        gSwift.read(childSlot).kind == peach_swift::kHost)
      continue;
    if (layoutStyleFlag(childSlot, field("_swiftUIRNHostMatchesVertical")) ||
        hasMatchedRNContentHeight(childSlot))
      return true;
  }
  return false;
}

YGSize swiftMeasure(int32_t slot, float width, YGMeasureMode widthMode, float height,
                    YGMeasureMode heightMode) {
  YogaSwiftTree tree;
  // a size-matched rn host is a yoga-measured child of the expo shadow tree
  const auto& swift = gSwift.read(slot);
  if (swift.kind == peach_swift::kHost) {
    const float matching = swift.params[peach_swift::kHostMatchContents];
    const bool one = std::isnan(matching);
    const int axes = one ? 0 : static_cast<int>(matching);
    const double hostWidth = widthMode == YGMeasureModeUndefined ? 0 : width;
    peach_swift::Size size = peach_swift::sizeThatFits(tree, slot,
        {axes & 1 ? NAN : hostWidth,
         one || (axes & 2) ? NAN : yogaProposal(height, heightMode)});
    const double rowScale = swift.params[peach_swift::kHostRowScale];
    if (rowScale > 0) {
      const double pixel = 1 / rowScale;
      size.height = pixel * std::ceil(size.height / pixel);
    }
    const double hostHeight = heightMode == YGMeasureModeExactly ? height
        : one || (axes & 2) || hasMatchedRNContentHeight(slot) ? size.height : 0;
    return {static_cast<float>(widthMode == YGMeasureModeExactly ? width
                               : axes & 1 ? size.width : hostWidth),
            static_cast<float>(hostHeight)};
  }
  const peach_swift::Size size = peach_swift::sizeThatFits(
      tree, slot, {yogaProposal(width, widthMode), yogaProposal(height, heightMode)});
  return {static_cast<float>(widthMode == YGMeasureModeExactly ? width : size.width),
          static_cast<float>(heightMode == YGMeasureModeExactly ? height : size.height)};
}

void clearSwiftCaches(const std::vector<facebook::yoga::Node*>& children) {
  for (facebook::yoga::Node* child : children) {
    if (!child->isDirty() && !child->getLayout().zeroedForDisplayNone) continue;
    uint8_t kind = peach_swift::kNone;
    if (auto* state = gSwift.find(slotOf(child))) {
      state->cache.clear();
      state->absolute = {};
      kind = state->kind;
    }
    if (!peach_swift::hostLaysOutChildren(kind)) {
      clearSwiftCaches(child->getChildren());
    }
  }
}

#endif

peach_block::Length blockLength(YGValue value, const facebook::yoga::Style& style) {
  switch (value.unit) {
    case YGUnitPoint: return {value.value, peach_block::kPoint};
    case YGUnitPercent: return {value.value, peach_block::kPercent};
    case YGUnitAuto: return {NAN, peach_block::kAuto};
    case YGUnitMinContent: return {NAN, peach_block::kMinContent};
    case YGUnitMaxContent: return {NAN, peach_block::kMaxContent};
    case YGUnitFitContent: return {NAN, peach_block::kFitContent};
    case YGUnitCalculated: return {value.value, peach_block::kCalculated, style.lengthCalculation(value.value)};
    default: return {};
  }
}

// an edge in yoga's precedence, by peach_block::Side
constexpr YGEdge kEdgeChains[4][4] = {
    {YGEdgeTop, YGEdgeVertical, YGEdgeAll, YGEdgeAll},
    {YGEdgeEnd, YGEdgeRight, YGEdgeHorizontal, YGEdgeAll},
    {YGEdgeBottom, YGEdgeVertical, YGEdgeAll, YGEdgeAll},
    {YGEdgeStart, YGEdgeLeft, YGEdgeHorizontal, YGEdgeAll},
};
YGEdge edgeInDirection(YGEdge edge, bool rtl) {
  if (rtl && edge == YGEdgeStart) return YGEdgeEnd;
  if (rtl && edge == YGEdgeEnd) return YGEdgeStart;
  return edge;
}
YGValue edgeValue(YGValue (*get)(YGNodeConstRef, YGEdge), YGNodeConstRef node, int side, bool rtl) {
  for (const YGEdge edge : kEdgeChains[side]) {
    const YGValue value = get(node, edgeInDirection(edge, rtl));
    if (value.unit != YGUnitUndefined) return value;
  }
  return {NAN, YGUnitUndefined};
}
float borderValue(YGNodeConstRef node, int side, bool rtl) {
  for (const YGEdge edge : kEdgeChains[side]) {
    const float value = YGNodeStyleGetBorder(node, edgeInDirection(edge, rtl));
    if (!std::isnan(value)) return value;
  }
  return 0;
}

// a css block container's tree over the yoga store: a block node's children
// are its boxes, and any other node is an atomic box yoga lays out at the
// width the block algorithm gives it. frames are written only when placing
struct Replaced {
  peach_block::Size size{};
  peach_block::IntrinsicSize defaults{};
  peach_block::InlineRect content;
  double fallbackRatio = 0;

  peach_block::IntrinsicSize intrinsic() const {
    if (defaults.ratio > 0) return defaults;
    return size.width > 0 && size.height > 0
        ? peach_block::IntrinsicSize{size, size.width / size.height} : defaults;
  }
};
std::unordered_map<int32_t, Replaced> gReplacedSizes;
std::unordered_map<int32_t, peach_block::TableStyle> gTableStyles;
struct FloatShapeStyle {
  std::optional<peach_block::FloatShape> shape;
  peach_block::Length margin{0, peach_block::kPoint};
};
std::unordered_map<int32_t, FloatShapeStyle> gFloatShapes;
std::unordered_map<int32_t, peach_block::InitialLetter> gInitialLetters;
std::unordered_map<int32_t, size_t> gInitialLetterTextStarts;
std::unordered_map<int32_t, std::vector<peach_block::CollapsedBorder>> gCollapsedTableBorders;

bool gridDisplay(uint8_t display) {
  return display == peach_grid::kDisplayGrid || display == peach_grid::kDisplayInlineGrid;
}

peach_block::TableRole tableRole(uint8_t display) {
  constexpr auto first = peach_layout_style::kEnum_display_table;
  return display < first || display > peach_layout_style::kEnum_display_table_caption
      ? peach_block::kNotTable
      : static_cast<peach_block::TableRole>(display - first + peach_block::kTable);
}
std::unordered_map<int32_t, peach_block::Size> gContainedContent;
std::unordered_map<int32_t, std::array<double, 4>> gContentInsetObservers;
std::unordered_map<int32_t, std::array<double, 4>> gMarginBoxObservers;
std::unordered_set<int32_t> gOutsideMarkers;
std::unordered_set<int32_t> gSingleLinePlaceholders;
std::unordered_set<int32_t> gCenteredContents;
std::unordered_set<int32_t> gUnseenContents;
std::unordered_set<int32_t> gLegends;
std::unordered_map<int32_t, float> gFieldsets;
uint32_t gBlockStamp = 0;
uint32_t gActiveBlockStyleStamp = 0;
void releaseLargeBlockCache();
struct BlockStyleScope {
  BlockStyleScope() : previous(std::exchange(gActiveBlockStyleStamp, ++gBlockStamp)) {}
  ~BlockStyleScope() {
    gActiveBlockStyleStamp = previous;
    if (!previous) releaseLargeBlockCache();
  }
  uint32_t previous;
};
uint64_t gBlockPass = 0;

struct BlockWidths {
  peach_block::WidthConstraint space;
  double min, max;
};

struct BlockMeasure {
  double width, height;
  std::array<double, 4> inset;
  bool hasBaseline;
  double content, baseline;
};

struct GridMeasure {
  peach_grid::Request request;
  peach_block::Size containing;
  peach_block::Size size;
  bool widthOnly;
  bool rawContent;
};

struct BlockCache {
  peach_block::Style style;
  uint32_t styleStamp = 0;
  uint64_t pass = 0;
  std::vector<BlockWidths> widths;
  std::vector<BlockMeasure> sizes;
  std::vector<GridMeasure> grid;
  size_t nextWidth = 0, nextSize = 0, nextGrid = 0;
};
std::vector<std::unique_ptr<BlockCache>> gBlockCache;
std::atomic<uint32_t> gBlockCacheCount{0};

void releaseLargeBlockCache() {
  if (gBlockCacheCount.load(std::memory_order_relaxed) <= 256) return;
  for (auto& entry : gBlockCache) entry.reset();
  gBlockCacheCount.store(0, std::memory_order_relaxed);
}

struct BlockLeafProbe {
  float width, height;
  YGMeasureMode widthMode, heightMode;
  YGSize size;
  bool widthOnly;
};
struct BlockLeafMetrics {
  std::vector<BlockLeafProbe> probes;
  bool baseline = false;
  bool full = false;
};
std::unordered_map<int32_t, BlockLeafMetrics> gBlockLeafMetrics;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
thread_local std::unordered_map<int32_t, BlockLeafMetrics>* gCardLeafMetrics = nullptr;
#endif
BlockLeafMetrics& retainedBlockMetrics(int32_t slot) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (gCardLeafMetrics) {
    auto [found, added] = gCardLeafMetrics->try_emplace(slot);
    if (added) {
      const auto before = gBlockLeafMetrics.find(slot);
      if (before != gBlockLeafMetrics.end()) found->second = before->second;
    }
    return found->second;
  }
#endif
  return gBlockLeafMetrics[slot];
}

bool canRetainBlockSize(YGNodeConstRef ref) {
  using namespace facebook::yoga;
  const auto* node = resolveRef(ref);
  if (!node->externalLayout() || gBlock[slotOf(node)] != kDisplayBlock || node->isReferenceBaseline())
    return false;
  if (node->style().overflow() == Overflow::Hidden) return true;
  const auto* owner = node->getOwner();
  if (!owner || gBlock[slotOf(owner)] || owner->style().display() != Display::Flex ||
      node->style().overflow() != Overflow::Visible) return false;
  const auto& style = node->style();
  const auto width = style.dimension(Dimension::Width);
  if (width.isPoints()) return true;
  const auto& flex = owner->style();
  return (width.isAuto() || width.isUndefined()) && isColumn(flex.flexDirection()) &&
      flex.flexWrap() == Wrap::NoWrap && resolveChildAlignment(owner, node) == Align::Stretch &&
      !style.flexStartMarginIsAuto(FlexDirection::Row, Direction::LTR) &&
      !style.flexEndMarginIsAuto(FlexDirection::Row, Direction::LTR);
}

bool canScopeTextBlock(YGNodeConstRef ref) {
  using namespace facebook::yoga;
  const auto* node = resolveRef(ref);
  const auto* owner = node->getOwner();
  const auto slot = slotOf(node);
  const auto found = gBlockLeafMetrics.find(slot);
  return owner && !gBlock[slotOf(owner)] && owner->style().display() == Display::Flex &&
      canRetainBlockSize(node) && found != gBlockLeafMetrics.end() &&
      !found->second.baseline && !found->second.full;
}

BlockCache& blockCache(int32_t slot) {
  auto& entry = gBlockCache[slot];
  if (!entry) {
    entry = std::make_unique<BlockCache>();
    gBlockCacheCount.fetch_add(1, std::memory_order_relaxed);
  }
  if (entry->pass != gBlockPass) {
    entry->pass = gBlockPass;
    entry->widths.clear();
    entry->sizes.clear();
    entry->grid.clear();
    entry->nextWidth = entry->nextSize = entry->nextGrid = 0;
  }
  return *entry;
}

struct BlockStyleOverride {
  explicit BlockStyleOverride(int32_t slot) : stamp(blockCache(slot).styleStamp) { stamp = 0; }
  ~BlockStyleOverride() { stamp = 0; }
  uint32_t& stamp;
};

template <class Measurement>
void saveBlockMeasurement(std::vector<Measurement>& cache, size_t& next, const Measurement& entry) {
  constexpr size_t capacity = 4;
  if (cache.size() < capacity) cache.push_back(entry);
  else cache[next] = entry;
  next = (next + 1) % capacity;
}

YGSize measureReplacedMin(YGNodeConstRef node, float width, YGMeasureMode widthMode,
                          float height, YGMeasureMode heightMode) {
  const auto& replaced = gReplacedSizes.at(slotOf(node));
  const auto [size, naturalRatio] = replaced.intrinsic();
  // a definite size on one axis transfers through the used aspect ratio (css sizing §5.1)
  const float authored = YGNodeStyleGetAspectRatio(node);
  const double ratio = std::isfinite(authored) && authored > 0 ? authored
      : naturalRatio > 0 ? naturalRatio : replaced.fallbackRatio;
  if (ratio > 0 && widthMode == YGMeasureModeExactly) return {width, static_cast<float>(width / ratio)};
  if (ratio > 0 && heightMode == YGMeasureModeExactly) return {static_cast<float>(height * ratio), height};
  return {static_cast<float>(size.width), static_cast<float>(size.height)};
}

YGSize measureReplaced(YGNodeConstRef node, float width, YGMeasureMode widthMode,
                       float height, YGMeasureMode heightMode) {
  const auto& replaced = gReplacedSizes.at(slotOf(node));
  const auto [size, naturalRatio] = replaced.intrinsic();
  const double ratio = naturalRatio > 0 ? naturalRatio : replaced.fallbackRatio;
  double usedWidth = size.width, usedHeight = size.height;
  if (widthMode == YGMeasureModeExactly) {
    usedWidth = width;
    if (ratio > 0) usedHeight = usedWidth / ratio;
  } else if (heightMode == YGMeasureModeExactly) {
    usedHeight = height;
    if (ratio > 0) usedWidth = usedHeight * ratio;
  } else if (ratio > 0 && size.width > 0 && size.height > 0) {
    const double scale = std::min(widthMode == YGMeasureModeAtMost ? width / size.width : 1,
                                 heightMode == YGMeasureModeAtMost ? height / size.height : 1);
    usedWidth *= std::min(1.0, scale);
    usedHeight *= std::min(1.0, scale);
  }
  if (widthMode == YGMeasureModeAtMost) usedWidth = std::min(usedWidth, double(width));
  if (heightMode == YGMeasureModeAtMost) usedHeight = std::min(usedHeight, double(height));
  return {static_cast<float>(usedWidth), static_cast<float>(usedHeight)};
}

class YogaBlockTree final : public peach_block::Tree, public peach_grid::Tree {
 public:
  explicit YogaBlockTree(bool placing) : placing_(placing), stamp_(gActiveBlockStyleStamp ? gActiveBlockStyleStamp : ++gBlockStamp) {}
  bool placing() const override { return placing_; }
  bool skipInMeasure(int32_t slot) const override {
    if (placing_) return false;
    const YGNodeRef node = gNodes[slot];
    return YGNodeStyleGetPositionType(node) == YGPositionTypeAbsolute &&
        YGNodeStyleGetDisplay(node) != YGDisplayContents;
  }
  bool rightToLeft(int32_t slot) override { return peach_layout::rightToLeft(slot); }
  int32_t childCount(int32_t slot) override {
    return static_cast<int32_t>(sourceChildren(slot).size());
  }
  int32_t child(int32_t slot, int32_t index) override {
    return slotOf(sourceChildren(slot)[index]);
  }
  const peach_block::Style& style(int32_t slot) override {
    auto& cache = blockCache(slot);
    auto& s = cache.style;
    if (cache.styleStamp == stamp_) return s;
    cache.styleStamp = stamp_;
    YGNodeRef node = gNodes[slot];
    const YGDisplay display = YGNodeStyleGetDisplay(node);
    // without an inline engine, inline boxes lay out as blocks
    const uint8_t block = gBlock[slot];
    s.recordContentBox = !gContentInsetObservers.empty() && gContentInsetObservers.contains(slot);
    s.recordMarginBox = !gMarginBoxObservers.empty() && gMarginBoxObservers.contains(slot);
    s.outsideMarker = !gOutsideMarkers.empty() && gOutsideMarkers.contains(slot);
    s.inlineStaticPosition = gFlowFlags[slot] & kInlineStaticPosition;
    s.collapseVisibility = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_collapse;
    s.singleLinePlaceholder = !gSingleLinePlaceholders.empty() && gSingleLinePlaceholders.contains(slot);
    s.centersContent = !gCenteredContents.empty() && gCenteredContents.contains(slot);
    s.unseenContent = !gUnseenContents.empty() && gUnseenContents.contains(slot);
    const auto role = tableRole(block);
    const bool hostLeaf = (gTextMeasures[slot].policy & (kMeasureText | peach_layout::kMeasureHost)) ==
        peach_layout::kMeasureHost;
    s.inlineAtomic = block == peach_grid::kDisplayInlineGrid || (gFlags[slot] & kInlineFlex) ||
        (hostLeaf && (block == kDisplayInline || block == kDisplayInlineBlock));
    s.display = display == YGDisplayNone ? peach_block::kNone
        : display == YGDisplayContents ? peach_block::kContents
        : activeInlineEngine() && activeInlineEngine()->text(slot) ? peach_block::kText
        : activeInlineEngine() && block == kDisplayInline && !hostLeaf ? peach_block::kInline
        : activeInlineEngine() && (block == kDisplayInlineBlock || role == peach_block::kInlineTable || s.inlineAtomic) ? peach_block::kInlineBlock
        : hostLeaf || gridDisplay(block) ? peach_block::kAtomic
        : block ? peach_block::kBlock : peach_block::kAtomic;
    const YGPositionType position = YGNodeStyleGetPositionType(node);
    s.position = position == YGPositionTypeAbsolute ? peach_block::kAbsolute
        : position == YGPositionTypeStatic ? peach_block::kStatic : peach_block::kRelative;
    s.floatSide = gFlowFlags[slot] & kFloatSideMask;
    s.clear = (gFlowFlags[slot] & kFloatAndClearMask) >> kClearSideShift;
    const auto shape = s.floatSide && !gFloatShapes.empty() ? gFloatShapes.find(slot) : gFloatShapes.end();
    if (const auto initial = gInitialLetters.find(slot); initial != gInitialLetters.end())
      s.initialLetter = initial->second;
    s.shape = shape != gFloatShapes.end() && shape->second.shape ? &*shape->second.shape : nullptr;
    s.shapeMargin = shape != gFloatShapes.end() ? shape->second.margin : peach_block::Length{0, peach_block::kPoint};
    const auto replaced = gReplacedSizes.find(slot);
    s.replaced = replaced != gReplacedSizes.end();
    s.replacedFallbackRatio = s.replaced ? replaced->second.fallbackRatio : 0;
    const auto* yoga = facebook::yoga::resolveRef(node);
    const bool containsSize = s.replaced || s.display == peach_block::kBlock ||
        s.display == peach_block::kInlineBlock || s.display == peach_block::kAtomic;
    s.sizeContainment = containsSize ? yoga->sizeContainment() : 0;
    s.formControl = containsSize && yoga->hasIntrinsicSize();
    using facebook::yoga::Dimension;
    s.containedSize = containsSize ? peach_block::Size{yoga->containedSize(Dimension::Width).unwrap(),
        yoga->containedSize(Dimension::Height).unwrap()} : peach_block::Size{NAN, NAN};
    s.fixed = gFlags[slot] & kFixedPosition;
    s.fixedContainingBlock = YGNodeGetAlwaysFormsContainingBlock(node);
    s.contentBox = YGNodeStyleGetBoxSizing(node) == YGBoxSizingContentBox;
    s.clips = YGNodeStyleGetOverflow(node) != YGOverflowVisible;
    if (role != peach_block::kNotTable) {
      using namespace peach_scene;
      const auto table = gTableStyles.find(slot);
      s.table = table == gTableStyles.end() ? peach_block::TableStyle{} : table->second;
      s.table.borderStroke = (scene_integers[slot * kI32Stride + kPaintBits] >>
          kPaintBorderStyleShift) & kPaintBorderStyleMask;
      if (role == peach_block::kCell && activeInlineEngine())
        s.table.align = activeInlineEngine()->cellAlignment(slot);
    }
    s.table.role = role;
    s.independent = s.clips || s.formControl || s.centersContent || block == kDisplayFlowRoot || block == kDisplayInlineBlock ||
        role == peach_block::kTable || role >= peach_block::kCell;
    s.aspectRatio = YGNodeStyleGetAspectRatio(node);
    s.width = blockLength(YGNodeStyleGetWidth(node), yoga->style());
    s.height = blockLength(YGNodeStyleGetHeight(node), yoga->style());
    s.minWidth = blockLength(YGNodeStyleGetMinWidth(node), yoga->style());
    s.minHeight = blockLength(YGNodeStyleGetMinHeight(node), yoga->style());
    s.maxWidth = blockLength(YGNodeStyleGetMaxWidth(node), yoga->style());
    s.maxHeight = blockLength(YGNodeStyleGetMaxHeight(node), yoga->style());
    const bool rtl = rightToLeft(slot);
    for (int side = 0; side < 4; ++side) {
      s.margin[side] = blockLength(edgeValue(YGNodeStyleGetMargin, node, side, rtl), yoga->style());
      s.padding[side] = blockLength(edgeValue(YGNodeStyleGetPadding, node, side, rtl), yoga->style());
      s.inset[side] = blockLength(edgeValue(YGNodeStyleGetPosition, node, side, rtl), yoga->style());
      s.border[side] = borderValue(node, side, rtl);
    }
    return s;
  }
  bool paintsInlineBox(int32_t slot) override {
    return peach_layout::inlineBoxPainted(slot);
  }
#ifndef PEACH_NO_INLINE_LAYOUT
  void cornerRadii(int32_t slot, double width, double height, double rx[4], double ry[4]) override {
    const auto radii = peach_style_store::cssCornerRadii(slot, width, height, true);
    const double* scalar = peach_scene::scene_doubles + slot * peach_scene::kF64Stride + peach_scene::kRadii;
    double scale = 1;
    if (!radii) {
      // uniform radii the style store leaves scalar still fit the box
      const auto fit = [&](double span, double sum) { if (sum > span) scale = std::min(scale, span / sum); };
      fit(width, scalar[0] + scalar[1]);
      fit(width, scalar[3] + scalar[2]);
      fit(height, scalar[0] + scalar[3]);
      fit(height, scalar[1] + scalar[2]);
    }
    for (int corner = 0; corner < 4; ++corner) {
      rx[corner] = radii ? (*radii)[corner].width : scalar[corner] * scale;
      ry[corner] = radii ? (*radii)[corner].height : scalar[corner] * scale;
    }
  }
#endif
  void collapsedBorders(int32_t slot, std::vector<peach_block::CollapsedBorder> borders,
                        bool hasGrid) override {
    if (!placing_) return;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (gCardPlacementWrites) {
      gCardPlacementWrites->borders.insert_or_assign(slot,
          hasGrid ? std::optional(std::move(borders)) : std::nullopt);
      return;
    }
#endif
    if (hasGrid) gCollapsedTableBorders[slot] = std::move(borders);
    else gCollapsedTableBorders.erase(slot);
  }
  peach_block::Size layoutAtomic(int32_t slot, double borderWidth, double containingWidth,
                                 double containingHeight, double borderHeight,
                                 double* firstBaseline) override {
    if (firstBaseline) *firstBaseline = NAN;
    probed();
    if (!placing_) eraseBlockPlacementsUp(gNodes[slot]);
    if (gridDisplay(gBlock[slot])) {
      using peach_grid::SizeKind;
      const auto axis = [](double size) -> peach_grid::AxisSize {
        return std::isfinite(size) ? peach_grid::AxisSize{SizeKind::Exact, size}
                                   : peach_grid::AxisSize{SizeKind::MaxContent};
      };
      return layoutGridItem(slot, {axis(borderWidth), axis(borderHeight)},
                            {containingWidth, containingHeight}, placing_, nullptr, firstBaseline);
    }
    YGNodeRef node = gNodes[slot];
    const BlockStyleOverride scopedStyle(slot);
    const auto size = peach_layout::layoutAtomicFlex(facebook::yoga::resolveRef(node), borderWidth,
                                                    containingWidth, containingHeight, borderHeight);
    if (firstBaseline) *firstBaseline = facebook::yoga::calculateBaseline(facebook::yoga::resolveRef(node));
    if (placing_ && YGNodeGetHasNewLayout(node)) markReadbackPath(node);
    return size;
  }
  bool holdsOuterAbsolutes(int32_t slot) override {
    if (!gridDisplay(gBlock[slot]))
      return facebook::yoga::resolveRef(gNodes[slot])->getLayout().holdsOuterAbsolutes();
    const auto& children = sourceChildren(slot);
    return std::any_of(children.begin(), children.end(), [&](const auto* child) {
      const int32_t item = slotOf(child);
      return YGNodeStyleGetDisplay(child) == YGDisplayContents ? holdsOuterAbsolutes(item)
          : waitsForContainingBlock(item) || passesOuterAbsolutes(item);
    });
  }
  // the boxes a grid holds have the frames it gave them, which are their static positions
  void layoutGridOuterAbsolutes(int32_t slot, const peach_block::InlineRect& containing, bool own) {
    for (auto* child : sourceChildren(slot)) {
      const int32_t item = slotOf(child);
      if (YGNodeStyleGetDisplay(child) == YGDisplayContents) {
        layoutGridOuterAbsolutes(item, containing, own);
        continue;
      }
      const double left = YGNodeLayoutGetLeft(child), top = YGNodeLayoutGetTop(child);
      if (own && waitsForContainingBlock(item)) {
        const bool right = rightToLeft(slot);
        const auto margin = [&](YGEdge edge) { return YGNodeLayoutGetMargin(child, edge); };
        const double x = right ? left + YGNodeLayoutGetWidth(child) + margin(YGEdgeRight) : left - margin(YGEdgeLeft);
        peach_block::layoutPositioned(*this, item, containing, {x, top - margin(YGEdgeTop)}, {}, right, right);
      } else if (passesOuterAbsolutes(item)) {
        layoutOuterAbsolutes(item, {containing.x - left, containing.y - top, containing.width, containing.height});
      }
    }
  }
  void layoutOuterAbsolutes(int32_t slot, const peach_block::InlineRect& containing) override {
    if (gridDisplay(gBlock[slot])) return layoutGridOuterAbsolutes(slot, containing, true);
    const auto node = gNodes[slot];
    facebook::yoga::layoutOuterAbsolutes(facebook::yoga::resolveRef(node), static_cast<float>(containing.x),
        static_cast<float>(containing.y), static_cast<float>(containing.width), static_cast<float>(containing.height));
    if (YGNodeGetHasNewLayout(node)) markReadbackPath(node);
  }
  peach_block::IntrinsicSize intrinsicSize(int32_t slot) override { return gReplacedSizes.at(slot).intrinsic(); }
  double contentWidth(int32_t slot, peach_block::Size containing, peach_block::Unit keyword) override {
    using peach_grid::SizeKind;
    probed();
    eraseBlockPlacementsUp(gNodes[slot]);
    const peach_grid::AxisSize width{keyword == peach_block::kMinContent ? SizeKind::MinContent : SizeKind::MaxContent};
    return cachedGridMeasure(slot, {{width, {SizeKind::MaxContent}}}, containing, true, true).width;
  }
  bool measuredWidths(int32_t slot, peach_block::WidthConstraint space, double& min,
                      double& max) override {
    for (const auto& measurement : blockCache(slot).widths) {
      const auto& previous = measurement.space;
      if (!matchValue(space.containingWidth, previous.containingWidth) ||
          !matchValue(space.containingHeight, previous.containingHeight) ||
          !matchValue(space.height, previous.height)) continue;
      min = measurement.min;
      max = measurement.max;
      return true;
    }
    return false;
  }
  void rememberWidths(int32_t slot, peach_block::WidthConstraint space, double min,
                      double max) override {
    if (!gMeasureRequests.empty() || gHostMeasureFailed) return;
    auto& cache = blockCache(slot);
    saveBlockMeasurement(cache.widths, cache.nextWidth, {space, min, max});
  }
  double measureContents(int32_t slot, double width, double height, const double (&inset)[4],
                         double* firstBaseline = nullptr) {
    auto& cache = blockCache(slot);
    const std::array<double, 4> edges{inset[0], inset[1], inset[2], inset[3]};
    for (const auto& measurement : cache.sizes) {
      if (!matchValue(width, measurement.width) || !matchValue(height, measurement.height) ||
          edges != measurement.inset || (firstBaseline && !measurement.hasBaseline)) continue;
      if (firstBaseline) *firstBaseline = measurement.baseline;
      return measurement.content;
    }
    const double content = peach_block::layoutContents(*this, slot, width, height, inset, NAN,
                                                       firstBaseline);
    if (gMeasureRequests.empty() && !gHostMeasureFailed)
      saveBlockMeasurement(cache.sizes, cache.nextSize,
          {width, height, edges, firstBaseline != nullptr, content, firstBaseline ? *firstBaseline : NAN});
    return content;
  }
  void place(int32_t slot, double x, double y, double width, double height,
             const peach_block::InlineRect* content) override {
    if (!placing_) return;
    writeFrame(gNodes[slot], x, y, width, height);
    if (content) {
      if (auto replaced = gReplacedSizes.find(slot); replaced != gReplacedSizes.end())
        replaced->second.content = *content;
      if (facebook::yoga::resolveRef(gNodes[slot])->sizeContainment())
        gContainedContent[slot] = {content->width, content->height};
      if (const auto observed = gContentInsetObservers.find(slot); observed != gContentInsetObservers.end())
        observed->second = {content->y, width - content->x - content->width,
                            height - content->y - content->height, content->x};
    }
  }
  void marginBox(int32_t slot, double top, double right, double bottom, double left) override {
    if (placing_) gMarginBoxObservers.at(slot) = {top, right, bottom, left};
  }
  void padding(int32_t slot, const std::array<double, 4>& used) override {
    if (!placing_) return;
    auto* node = facebook::yoga::resolveRef(gNodes[slot]);
    using facebook::yoga::PhysicalEdge;
    const PhysicalEdge edges[] = {PhysicalEdge::Top, PhysicalEdge::Right, PhysicalEdge::Bottom, PhysicalEdge::Left};
    const auto& border = style(slot).border;
    for (int edge = 0; edge < 4; ++edge) {
      node->setLayoutPadding(static_cast<float>(used[edge]), edges[edge]);
      node->setLayoutBorder(static_cast<float>(border[edge]), edges[edge]);
    }
  }
  peach_block::InlineEngine* inlineEngine() override { return activeInlineEngine(); }
  bool absolutePlacementRetained(int32_t slot, const peach_block::AbsoluteInputs& inputs) override {
    const auto previous = gAbsolutePlacements.find(slot);
    if (previous == gAbsolutePlacements.end()) return false;
    const auto node = gNodes[slot];
    const uint8_t dirtyFlags = kFresh | kForced | (peach_layout::isCssFlexContainer(slot) ? kPendingReadback : 0);
    if (retainsAbsolutePlacement(slot) &&
        !(gFlags[slot] & dirtyFlags) && !YGNodeIsDirty(node) &&
        previous->second.parent == YGNodeGetOwner(node) &&
        previous->second.frame == absoluteFrame(node) &&
        previous->second.rtl == rightToLeft(slot)) {
      if (!previous->second.insetMoved && previous->second.inputs == inputs) return true;
      return false;
    }
    // a measure pass can replace the glyph layout without writing frames
    gAbsolutePlacements.erase(previous);
    return false;
  }
  bool absoluteAtomicSizeRetained(int32_t slot, double borderWidth, double ownHeight,
                                  double cbWidth, bool usesCbHeight, double cbHeight,
                                  double& borderHeight) override {
    const auto previous = gAbsolutePlacements.find(slot);
    if (previous == gAbsolutePlacements.end() || !previous->second.hasAtomicSize) return false;
    const auto node = gNodes[slot];
    const uint8_t dirtyFlags = kFresh | kForced | (peach_layout::isCssFlexContainer(slot) ? kPendingReadback : 0);
    if (retainsAbsolutePlacement(slot) &&
        !(gFlags[slot] & dirtyFlags) && !YGNodeIsDirty(node) &&
        previous->second.parent == YGNodeGetOwner(node) &&
        previous->second.frame == absoluteFrame(node) &&
        previous->second.rtl == rightToLeft(slot) &&
        matchValue(previous->second.atomicBorderWidth, borderWidth) &&
        matchValue(previous->second.atomicOwnHeight, ownHeight) &&
        matchValue(previous->second.atomicCbWidth, cbWidth) &&
        previous->second.atomicUsesCbHeight == usesCbHeight &&
        (!usesCbHeight || matchValue(previous->second.atomicCbHeight, cbHeight))) {
      borderHeight = previous->second.atomicBorderHeight;
      return true;
    }
    return false;
  }
  void rememberAbsoluteAtomicSize(int32_t slot, double borderWidth, double ownHeight,
                                  double cbWidth, bool usesCbHeight, double cbHeight,
                                  double borderHeight) override {
    if (!placing_) return;
    const auto node = gNodes[slot];
    if (!retainsAbsolutePlacement(slot) || !YGNodeGetChildCount(node) ||
        !gMeasureRequests.empty() || gHostMeasureFailed) return;
    auto& entry = gAbsolutePlacements[slot];
    entry.hasAtomicSize = true;
    entry.atomicUsesCbHeight = usesCbHeight;
    entry.atomicBorderWidth = borderWidth;
    entry.atomicOwnHeight = ownHeight;
    entry.atomicCbWidth = cbWidth;
    entry.atomicCbHeight = usesCbHeight ? cbHeight : 0.0;
    entry.atomicBorderHeight = borderHeight;
  }
  void rememberAbsolutePlacement(int32_t slot, const peach_block::AbsoluteInputs& inputs) override {
    if (!placing_) return;
    const auto node = gNodes[slot];
    if (retainsAbsolutePlacement(slot) && (YGNodeGetChildCount(node) || gReplacedSizes.contains(slot)) &&
        gMeasureRequests.empty() && !gHostMeasureFailed) {
      auto& entry = gAbsolutePlacements[slot];
      entry.inputs = inputs;
      entry.parent = YGNodeGetOwner(node);
      entry.frame = absoluteFrame(node);
      entry.rtl = rightToLeft(slot);
      entry.insetMoved = false;
    }
  }
  bool blockChildRetained(int32_t slot, const peach_block::BlockChildInputs& inputs,
                          peach_block::BlockChildResult& out) override {
    const auto node = gNodes[slot];
    if (gBlockPlacements.empty() || !YGNodeGetChildCount(node)) return false;
    const auto previous = gBlockPlacements.find(slot);
    if (previous == gBlockPlacements.end()) return false;
    const uint8_t dirtyFlags = kFresh | kForced | kPendingReadback;
    if (retainsBlockChild(slot) &&
        !(gFlags[slot] & dirtyFlags) && !YGNodeIsDirty(node) &&
        previous->second.parent == YGNodeGetOwner(node) &&
        sameBlockChildInputs(previous->second.inputs, inputs)) {
      out = previous->second.result;
      return true;
    }
    // a measure miss can overwrite glyph or yoga state without placing frames
    gBlockPlacements.erase(previous);
    return false;
  }
  void rememberBlockChild(int32_t slot, const peach_block::BlockChildInputs& inputs,
                          const peach_block::BlockChildResult& result) override {
    if (!placing_) return;
    const auto node = gNodes[slot];
    if (YGNodeGetChildCount(node) && retainsBlockChild(slot) &&
        gMeasureRequests.empty() && !gHostMeasureFailed) {
      gBlockPlacements.insert_or_assign(slot, BlockPlacement{inputs, result, YGNodeGetOwner(node)});
    }
  }
  void positionedAnchor(int32_t slot, peach_block::InlinePoint offset, bool right) override {
    if (placing_) gViewportFixed.at(slot) = {offset, right, true};
  }
  void fragments(int32_t slot, std::vector<peach_block::InlineRect> rects, uint64_t inkRevision) override {
    if constexpr (peach_block::kInlineLayout)
      if (placing_) {
        auto& placed = inlinePlacement(slot);
        if (inkRevision && placed.inkRevision == inkRevision && placed.rects == rects) return;
        placed = {std::move(rects), inkRevision};
        gFlags[slot] |= kForced;
        markReadbackPath(gNodes[slot]);
      }
  }
  void elideInline(int32_t slot, bool elided) override {
    if (placing_ && elided != bool(gFlowFlags[slot] & kInlineElided)) {
      gFlowFlags[slot] ^= kInlineElided;
      gFlags[slot] |= kForced;
      markReadbackPath(gNodes[slot]);
    }
  }

  const peach_block::Style& box(int32_t slot) override { return style(slot); }
  void clearFrame(int32_t slot) override { place(slot, 0, 0, 0, 0, nullptr); }
  const peach_grid::Style* container(int32_t slot) override {
    if (!gridDisplay(gBlock[slot]) || facebook::yoga::resolveRef(gNodes[slot])->sizeContainment())
      return nullptr;
    return peach_grid::styles(slot).container;
  }
  const peach_grid::ItemStyle& item(int32_t slot) override {
    static const peach_grid::ItemStyle initial;
    const auto* authored = peach_grid::styles(slot).item;
    return authored ? *authored : initial;
  }
  bool anonymousText(int32_t container, const std::vector<int32_t>& runs) override {
    GridText text{container};
    text.items.reserve(runs.size());
    const bool rtl = rightToLeft(container);
    for (int32_t run : runs)
      text.items.push_back({peach_block::InlineItem::kRun, false,
          peach_block::physicalFloatSide(style(run).clear, rtl), run});
    activeInlineEngine()->widths(container, text.items, true, text.min, text.max);
    if (!text.max) return false;
    gridText_.insert_or_assign(runs.front(), std::move(text));
    return true;
  }

  peach_block::Size gridContents(int32_t slot, peach_grid::Request request, const double inset[4], bool placing,
                                 const peach_grid::InheritedTracks* inherited = nullptr,
                                 const std::array<peach_grid::RepeatSize, 2>& repeatSizes = {},
                                 double* firstBaseline = nullptr, peach_grid::RowLimits rowLimits = {},
                                 bool widthOnly = false) {
    static const peach_grid::Style initial;
    const auto contained = style(slot).containedSize;
    if (!std::isnan(contained.width) && request[0].kind != peach_grid::SizeKind::Exact)
      request[0] = {peach_grid::SizeKind::Exact, contained.width};
    if (!std::isnan(contained.height) && request[1].kind != peach_grid::SizeKind::Exact)
      request[1] = {peach_grid::SizeKind::Exact, std::max(rowLimits.min, std::min(rowLimits.max, contained.height))};
    const auto* authored = peach_grid::styles(slot).container;
    const auto size = peach_grid::layout(*this, slot, authored ? *authored : initial, request, inset, placing, inherited,
                                         repeatSizes, firstBaseline, rowLimits, widthOnly);
    const auto& box = style(slot);
    if (placing && (box.position != peach_block::kStatic || box.fixedContainingBlock)) {
      const float* border = box.border;
      layoutGridOuterAbsolutes(slot, {border[peach_block::kLeft], border[peach_block::kTop],
          size.width + inset[peach_block::kLeft] + inset[peach_block::kRight] -
              border[peach_block::kLeft] - border[peach_block::kRight],
          size.height + inset[peach_block::kTop] + inset[peach_block::kBottom] -
              border[peach_block::kTop] - border[peach_block::kBottom]}, false);
    }
    return size;
  }

  peach_block::Size cachedGridMeasure(int32_t slot, peach_grid::Request request, peach_block::Size containing,
                                      bool widthOnly, bool rawContent) {
    auto& cache = blockCache(slot);
    for (const auto& previous : cache.grid) {
      if (previous.rawContent == rawContent &&
          (!previous.widthOnly || widthOnly) &&
          previous.request[0].kind == request[0].kind &&
          previous.request[1].kind == request[1].kind &&
          matchValue(previous.request[0].value, request[0].value) &&
          matchValue(previous.request[1].value, request[1].value) &&
          matchValue(previous.containing.width, containing.width) &&
          matchValue(previous.containing.height, containing.height)) return previous.size;
    }
    const auto size = layoutGridItem(slot, request, containing, false, nullptr, nullptr, widthOnly, rawContent);
    if (gMeasureRequests.empty() && !gHostMeasureFailed)
      saveBlockMeasurement(cache.grid, cache.nextGrid, {request, containing, size, widthOnly, rawContent});
    return size;
  }

  peach_block::Size measure(int32_t slot, peach_grid::Request request, peach_block::Size containing,
                            const peach_grid::InheritedTracks* inherited, bool widthOnly) override {
    const auto& box = style(slot);
    if (box.display == peach_block::kText) {
      if (widthOnly) request[1] = {peach_grid::SizeKind::Exact, 0};
      return layoutGridText(slot, request);
    }
    if (inherited) return layoutGridItem(slot, request, containing, false, inherited);
    widthOnly &= !box.replaced;
    return cachedGridMeasure(slot, request, containing, widthOnly, false);
  }
  bool sameIntrinsicWidths(int32_t slot) override {
    const auto& box = style(slot);
    return !gridDisplay(gBlock[slot]) && box.usesAtomicLayout() && !box.replaced &&
        peach_layout::hasOneContentWidth(facebook::yoga::resolveRef(gNodes[slot]));
  }
  double firstBaseline(int32_t slot, peach_grid::Request request, peach_block::Size containing,
                       const peach_grid::InheritedTracks* inherited) override {
    double baseline = NAN;
    if (style(slot).display == peach_block::kText)
      layoutGridText(slot, request, nullptr, &baseline);
    else
      layoutGridItem(slot, request, containing, false, inherited, &baseline);
    return baseline;
  }
  void place(int32_t slot, peach_grid::Request request, peach_block::Size containing, double x, double y,
             const peach_grid::InheritedTracks* inherited) override {
    const auto& box = style(slot);
    if (box.fixed) gViewportFixed.at(slot).valid = false;
    if (box.display == peach_block::kText) {
      const peach_block::InlinePoint origin{x, y};
      layoutGridText(slot, request, &origin);
      return;
    }
    if (!childCount(slot) && !box.replaced && !box.sizeContainment &&
        !gridDisplay(gBlock[slot])) {
      padding(slot, gridPadding(box, containing.width));
      writeFrame(gNodes[slot], x, y, request[0].value, request[1].value);
      return;
    }
    const auto size = layoutGridItem(slot, request, containing, true, inherited);
    writeFrame(gNodes[slot], x, y, size.width, size.height);
  }

 private:
  bool waitsForContainingBlock(int32_t slot) {
    return YGNodeStyleGetPositionType(gNodes[slot]) == YGPositionTypeAbsolute &&
        YGNodeStyleGetDisplay(gNodes[slot]) != YGDisplayNone && !(gFlags[slot] & kFixedPosition);
  }
  bool passesOuterAbsolutes(int32_t slot) {
    const auto node = gNodes[slot];
    return YGNodeStyleGetPositionType(node) == YGPositionTypeStatic && !YGNodeGetAlwaysFormsContainingBlock(node) &&
        YGNodeStyleGetDisplay(node) != YGDisplayNone &&
        (gridDisplay(gBlock[slot]) || peach_layout::isCssFlexContainer(slot)) && holdsOuterAbsolutes(slot);
  }
  bool retainsAbsolutePlacement(int32_t slot) const {
#ifndef PEACH_NO_SWIFT_LAYOUT
    if (gLayoutRoots[slot].count) return false;
#endif
    const auto node = gNodes[slot];
    if (!gPortals.empty() && subtreeContainsAny(node, gPortals)) return false;
    return placing_ && (gFlags[slot] & kCssLayout) &&
        (gBlock[slot] == kDisplayBlock || gReplacedSizes.contains(slot) ||
         (peach_layout::isCssFlexContainer(slot) && !YGNodeHasMeasureFunc(node))) &&
        gViewportFixed.empty();
  }
  bool retainsBlockChild(int32_t slot) const {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (gCardRoot) return false;
#endif
#ifndef PEACH_NO_SWIFT_LAYOUT
    if (gLayoutRoots[slot].count) return false;
#endif
    const auto node = gNodes[slot];
    const auto* yoga = facebook::yoga::resolveRef(node);
    if (!(gFlags[slot] & kCssLayout) || yoga->hasOwnMeasureFunc() || yoga->externalLayout())
      return false;
    if (!gPortals.empty() && subtreeContainsAny(node, gPortals)) return false;
    if (!gContainingBlockRoots.empty() &&
        YGNodeStyleGetPositionType(node) == YGPositionTypeStatic &&
        !YGNodeGetAlwaysFormsContainingBlock(node) &&
        subtreeContainsAny(node, gContainingBlockRoots)) return false;
    return gBlock[slot] == kDisplayBlock || gBlock[slot] == kDisplayFlowRoot ||
        peach_layout::isCssFlexContainer(slot) || gridDisplay(gBlock[slot]);
  }

  static std::array<double, 4> gridPadding(const peach_block::Style& box, double width) {
    std::array<double, 4> result{};
    for (int side = 0; side < 4; ++side) {
      const auto padding = box.padding[side];
      if (padding.unit == peach_block::kPoint) result[side] = padding.value;
      else if (padding.relative() && std::isfinite(width))
        result[side] = std::floor(padding.resolve(width) * 64) / 64;
    }
    return result;
  }

  struct GridText {
    int32_t container;
    std::vector<peach_block::InlineItem> items;
    double min = 0, max = 0;
  };
  std::unordered_map<int32_t, GridText> gridText_;

  peach_block::Size layoutGridText(int32_t slot, const peach_grid::Request& request,
                                  const peach_block::InlinePoint* origin = nullptr, double* firstBaseline = nullptr) {
    using peach_grid::SizeKind;
    const auto& text = gridText_.at(slot);
    double width = request[0].value, height = request[1].value;
    switch (request[0].kind) {
      case SizeKind::MinContent: width = text.min; break;
      case SizeKind::MaxContent: width = text.max; break;
      case SizeKind::FitContent: width = std::clamp(width, text.min, text.max); break;
      case SizeKind::Exact: break;
    }
    if (origin || firstBaseline || request[1].kind != SizeKind::Exact) {
      peach_block::InlineLines lines;
      activeInlineEngine()->layout(text.container, text.items, width, true,
          origin ? peach_block::InlineLayout::Place : peach_block::InlineLayout::Measure, lines, {});
      if (firstBaseline) *firstBaseline = lines.firstBaseline;
      if (request[1].kind != SizeKind::Exact) height = lines.height;
      if (origin) {
        for (size_t i = 0; i < text.items.size(); ++i) {
          const auto node = text.items[i].node;
          const auto& rect = lines.rects[i];
          const bool visible = !std::isnan(rect.width);
          writeFrame(gNodes[node], origin->x + rect.x, origin->y + rect.y,
                     visible ? rect.width : 0, rect.height);
          for (auto& piece : lines.fragments[i]) {
            piece.x -= rect.x;
            piece.y -= rect.y;
          }
          fragments(node, std::move(lines.fragments[i]), lines.inkRevision);
        }
      }
    }
    return {width, height};
  }

  peach_block::Size layoutGridItem(int32_t slot, peach_grid::Request request, peach_block::Size containing, bool placing,
                                  const peach_grid::InheritedTracks* inherited = nullptr,
                                  double* firstBaseline = nullptr, bool widthOnly = false,
                                  bool contentWidth = false) {
    using peach_grid::SizeKind;
    const auto& box = style(slot);
    const auto usedPadding = gridPadding(box, containing.width);
    if (placing) padding(slot, usedPadding);
    double inset[4];
    for (int side = 0; side < 4; ++side) inset[side] = box.border[side] + usedPadding[side];
    const double edges[] = {inset[peach_block::kLeft] + inset[peach_block::kRight],
                            inset[peach_block::kTop] + inset[peach_block::kBottom]};
    for (int axis = 0; axis < 2; ++axis) {
      if (request[axis].kind == SizeKind::Exact || (contentWidth && axis == 0)) continue;
      const auto preferred = axis == 0 ? box.width : box.height;
      const double basis = axis == 0 ? containing.width : containing.height;
      const double points = preferred.resolve(basis);
      if (std::isfinite(points)) request[axis] = {SizeKind::Exact, std::max(edges[axis], points + (box.contentBox ? edges[axis] : 0))};
    }
    const bool grid = gridDisplay(gBlock[slot]);
    const double ratio = box.aspectRatio;
    bool ratioHeightMinimum = false;
    if (ratio > 0 && (request[0].kind == SizeKind::Exact) != (request[1].kind == SizeKind::Exact)) {
      const auto to = request[0].kind == SizeKind::Exact ? peach_grid::kRow : peach_grid::kColumn;
      const int from = 1 - to;
      const double preferred = peach_grid::sizeFromAspectRatio(box, to, request[from].value, edges[from], edges[to]);
      request[to] = {SizeKind::Exact, std::max(edges[to], preferred)};
      ratioHeightMinimum = grid && to == peach_grid::kRow && !box.clips &&
          (box.minHeight.unit == peach_block::kUnset || box.minHeight.unit == peach_block::kAuto);
    }
    if (!placing && !firstBaseline && !ratioHeightMinimum &&
        request[0].kind == SizeKind::Exact && request[1].kind == SizeKind::Exact)
      return {request[0].value, request[1].value};
    const auto limit = [&](int axis, peach_block::Length length, double otherwise) {
      if (contentWidth && axis == 0) return otherwise;
      const double basis = axis == 0 ? containing.width : containing.height;
      const double value = length.resolve(basis);
      return std::isfinite(value) ? std::max(0.0, value - (box.contentBox ? 0 : edges[axis])) : otherwise;
    };
    const auto constrain = [&](int axis, double value) {
      const double min = limit(axis, axis == 0 ? box.minWidth : box.minHeight, 0);
      const double max = limit(axis, axis == 0 ? box.maxWidth : box.maxHeight, INFINITY);
      return std::max(min, std::min(max, value));
    };
    if (!grid && box.usesAtomicLayout() && !box.replaced) {
      probed();
      YGNodeRef node = gNodes[slot];
      auto* yoga = facebook::yoga::resolveRef(node);
      if (request[0].kind != SizeKind::Exact) {
        const double definiteHeight = request[1].kind == SizeKind::Exact
            ? constrain(1, request[1].value - edges[1]) + edges[1]
            : NAN;
        const auto width = [&](bool least) {
          return peach_layout::flexContentWidth(yoga, least, containing.width, definiteHeight);
        };
        double used = width(request[0].kind == SizeKind::MinContent);
        if (request[0].kind == SizeKind::FitContent && used > request[0].value)
          used = std::max(width(true), request[0].value);
        request[0] = {SizeKind::Exact, constrain(0, used - edges[0]) + edges[0]};
      }
      if (widthOnly) return {request[0].value, 0};
      using facebook::yoga::Dimension;
      const auto width = yoga->style().dimension(Dimension::Width);
      const auto height = yoga->style().dimension(Dimension::Height);
      const BlockStyleOverride scopedStyle(slot);
      for (int axis = 0; axis < 2; ++axis) {
        if (request[axis].kind != SizeKind::Exact) continue;
        yoga->style().setDimension(axis == 0 ? Dimension::Width : Dimension::Height,
            facebook::yoga::StyleSizeLength::points(static_cast<float>(
                std::max(0.0, request[axis].value - (box.contentBox ? edges[axis] : 0)))));
      }
      yoga->setDirty(true);
      YGNodeCalculateLayout(node, yogaLength(containing.width),
          request[1].kind == SizeKind::Exact ? yogaLength(containing.height) : YGUndefined,
          YGDirectionLTR);
      yoga->style().setDimension(Dimension::Width, width);
      yoga->style().setDimension(Dimension::Height, height);
      if (firstBaseline) *firstBaseline = facebook::yoga::calculateBaseline(yoga);
      if (placing && YGNodeGetHasNewLayout(node)) markReadbackPath(node);
      if (placing && box.sizeContainment)
        gContainedContent[slot] = {YGNodeLayoutGetWidth(node) - edges[0],
                                  YGNodeLayoutGetHeight(node) - edges[1]};
      return {YGNodeLayoutGetWidth(node), YGNodeLayoutGetHeight(node)};
    }
    for (int axis = 0; axis < 2; ++axis)
      request[axis].value = std::max(0.0, request[axis].value - edges[axis]);
    peach_block::Size size{request[0].value, request[1].value};
    if (grid) {
      double min = limit(1, box.minHeight, 0);
      const double max = limit(1, box.maxHeight, INFINITY);
      const double minWidth = limit(0, box.minWidth, 0), maxWidth = limit(0, box.maxWidth, INFINITY);
      const bool sharesRows = inherited && inherited->axes[peach_grid::kRow].span;
      if (ratioHeightMinimum && !sharesRows) {
        const auto intrinsic = gridContents(slot, {request[0], {SizeKind::MinContent}}, inset, false, inherited);
        min = std::min(max, intrinsic.height);
      }
      const bool bounded = !sharesRows && (min > 0 || std::isfinite(max));
      const bool exact = request[1].kind == SizeKind::Exact;
      std::array<peach_grid::RepeatSize, 2> repeats{};
      const auto repeatSize = [&](peach_grid::Axis axis, double lower, double upper,
                                  double crossLower, double crossUpper) {
        if (request[axis].kind == SizeKind::Exact || (inherited && inherited->axes[axis].span))
          return peach_grid::RepeatSize{};
        if (ratio > 0) {
          const auto transfer = [&](double value) {
            const double source = value + (box.contentBox ? 0 : edges[1 - axis]);
            const double target = axis == peach_grid::kColumn ? source * ratio : source / ratio;
            return std::max(0.0, target - (box.contentBox ? 0 : edges[axis]));
          };
          if (crossLower > 0) lower = std::max(lower, std::min(upper, transfer(crossLower)));
          if (std::isfinite(crossUpper)) upper = std::min(upper, std::max(lower, transfer(crossUpper)));
        }
        if (std::isfinite(upper)) return peach_grid::RepeatSize{std::max(lower, upper)};
        return lower > 0 ? peach_grid::RepeatSize{lower, true} : peach_grid::RepeatSize{};
      };
      repeats[peach_grid::kColumn] = repeatSize(peach_grid::kColumn, minWidth, maxWidth, min, max);
      repeats[peach_grid::kRow] = repeatSize(peach_grid::kRow, min, max, minWidth, maxWidth);
      if (exact && bounded) request[1].value = std::max(min, std::min(max, request[1].value));
      const bool sharesColumns = inherited && inherited->axes[peach_grid::kColumn].span;
      if (request[0].kind != SizeKind::Exact && !sharesColumns && (minWidth > 0 || std::isfinite(maxWidth))) {
        const auto content = gridContents(slot, request, inset, false, inherited, repeats, nullptr, {}, true);
        request[0] = {SizeKind::Exact, constrain(0, content.width)};
        repeats[peach_grid::kColumn] = {};
      }
      size = gridContents(slot, request, inset, placing, inherited, repeats, firstBaseline,
                          bounded && !exact ? peach_grid::RowLimits{min, max} : peach_grid::RowLimits{}, widthOnly);
    } else if (box.replaced) {
      const bool widthExact = request[0].kind == SizeKind::Exact;
      const bool heightExact = request[1].kind == SizeKind::Exact;
      if (!widthExact || !heightExact) {
        const auto intrinsic = intrinsicSize(slot);
        const auto replaced = peach_block::resolveReplacedSize(intrinsic,
            {widthExact ? size.width : NAN, heightExact ? size.height : NAN},
            {limit(0, box.minWidth, 0), limit(1, box.minHeight, 0)},
            {limit(0, box.maxWidth, INFINITY), limit(1, box.maxHeight, INFINITY)},
            intrinsic.ratio > 0 ? 0 : box.replacedFallbackRatio);
        if (!widthExact) size.width = std::trunc(replaced.width * 64) / 64;
        if (!heightExact) size.height = std::trunc(replaced.height * 64) / 64;
      }
      if (placing) gReplacedSizes.at(slot).content = {inset[peach_block::kLeft], inset[peach_block::kTop], size.width, size.height};
    } else {
      if (request[0].kind != SizeKind::Exact) {
        double min, max;
        peach_block::contentWidths(*this, slot, min, max);
        size.width = constrain(0, request[0].kind == SizeKind::MinContent ? min
            : request[0].kind == SizeKind::MaxContent ? max : std::min(std::max(min, request[0].value), max));
      }
      if (widthOnly) return {size.width + edges[0], 0};
      if (request[1].kind != SizeKind::Exact)
        size.height = std::isnan(box.containedSize.height) ? 0 : box.containedSize.height;
      if ((placing || firstBaseline || request[1].kind != SizeKind::Exact) && childCount(slot)) {
        YogaBlockTree subtree(placing);
        const double height = request[1].kind == SizeKind::Exact ? size.height : NAN;
        const double content = placing
            ? peach_block::layoutContents(subtree, slot, size.width, height, inset, NAN, firstBaseline)
            : subtree.measureContents(slot, size.width, height, inset, firstBaseline);
        if (request[1].kind != SizeKind::Exact) size.height = content;
      }
      if (request[1].kind != SizeKind::Exact) size.height = constrain(1, size.height);
    }
    if (placing && box.sizeContainment) gContainedContent[slot] = size;
    const peach_block::Size borderSize{size.width + edges[0], size.height + edges[1]};
    if (firstBaseline && box.clips)
      *firstBaseline = std::clamp(*firstBaseline, 0.0, borderSize.height);
    return borderSize;
  }

  void probed() const {
    if (!placing_ && gMeasuringRoot >= 0) gPlaced[gMeasuringRoot] = {};
  }

  bool placing_;
  uint32_t stamp_;
};

bool isEmptyBlockLeaf(int32_t slot) {
  const uint8_t block = gBlock[slot];
  if (block != kDisplayBlock && block != kDisplayFlowRoot && block != kDisplayInlineBlock)
    return false;
  if (!sourceChildren(slot).empty()) return false;
  const auto* yoga = facebook::yoga::resolveRef(gNodes[slot]);
  return !yoga->sizeContainment() && !yoga->hasIntrinsicSize();
}

// a block root answers yoga with its content laid out at the width yoga
// gives, or its shrink-to-fit width inside a bound (css 2 10.3.5)
YGSize blockMeasure(int32_t slot, float width, YGMeasureMode widthMode, float height,
                    YGMeasureMode heightMode, bool widthOnly) {
  if (isEmptyBlockLeaf(slot)) {
    return {widthMode == YGMeasureModeExactly ? width : 0.0f,
            widthOnly ? 0.0f : (heightMode == YGMeasureModeExactly ? height : 0.0f)};
  }
  const MeasuringRoot measuring(slot);
  YogaBlockTree tree(false);
  const double inset[4] = {0, 0, 0, 0};
  if (gridDisplay(gBlock[slot])) {
    using peach_grid::AxisSize;
    using peach_grid::SizeKind;
    const auto request = [](float size, YGMeasureMode mode) -> AxisSize {
      if (mode == YGMeasureModeExactly) return {SizeKind::Exact, size};
      if (mode == YGMeasureModeAtMost) return {SizeKind::FitContent, size};
      return {SizeKind::MaxContent};
    };
    const auto size = tree.gridContents(slot, {request(width, widthMode), request(height, heightMode)}, inset, false,
                                        nullptr, {}, nullptr, {}, widthOnly);
    return {static_cast<float>(size.width), static_cast<float>(size.height)};
  }
  double used = width;
  if (widthMode != YGMeasureModeExactly) {
    double min, max;
    peach_block::contentWidths(tree, slot, min, max,
                              heightMode == YGMeasureModeExactly ? height : NAN);
    used = widthMode == YGMeasureModeAtMost ? std::min(std::max(min, static_cast<double>(width)), max)
                                            : max;
  }
  if (widthOnly) return {static_cast<float>(used), 0};
  const bool exact = heightMode == YGMeasureModeExactly;
  const double content = tree.measureContents(slot, used, exact ? height : NAN, inset);
  return {static_cast<float>(used), static_cast<float>(exact ? height : content)};
}

void blockInsets(YGNodeConstRef node, double (&inset)[4]) {
  constexpr YGEdge kSides[4] = {YGEdgeTop, YGEdgeRight, YGEdgeBottom, YGEdgeLeft};
  for (int side = 0; side < 4; ++side)
    inset[side] = YGNodeLayoutGetPadding(node, kSides[side]) + YGNodeLayoutGetBorder(node, kSides[side]);
}

float blockBaseline(YGNodeConstRef node, float width, float height) {
  const int32_t slot = slotOf(node);
  if (isEmptyBlockLeaf(slot) || gUnseenContents.contains(slot)) return height;
  if (canRetainBlockSize(node)) retainedBlockMetrics(slot).baseline = true;
  const MeasuringRoot measuring(slot);
  double inset[4];
  double baseline = NAN;
  blockInsets(node, inset);
  YogaBlockTree tree(false);
  const double contentWidth = width - inset[peach_block::kLeft] - inset[peach_block::kRight];
  const double contentHeight = height - inset[peach_block::kTop] - inset[peach_block::kBottom];
  if (gridDisplay(gBlock[slot])) {
    using peach_grid::SizeKind;
    tree.gridContents(slot, {{{SizeKind::Exact, contentWidth}, {SizeKind::Exact, contentHeight}}},
                      inset, false, nullptr, {}, &baseline);
    if (YGNodeStyleGetOverflow(node) != YGOverflowVisible)
      baseline = std::clamp(baseline, 0.0, static_cast<double>(height));
  } else {
    tree.measureContents(slot, contentWidth, contentHeight, inset, &baseline);
  }
  return std::isnan(baseline) ? height : static_cast<float>(baseline);
}

bool ancestorContainingBlock(YGNodeRef node, double& ox, double& oy, YGNodeRef& cb) {
  const int32_t slot = slotOf(node);
  if (!(gFlags[slot] & kCssLayout) || !YGNodeGetOwner(node) ||
      YGNodeStyleGetPositionType(node) != YGPositionTypeStatic ||
      YGNodeGetAlwaysFormsContainingBlock(node))
    return false;
  ox = oy = 0;
  cb = nullptr;
  for (YGNodeRef at = node;; at = YGNodeGetOwner(at)) {
    YGNodeRef parent = YGNodeGetOwner(at);
    if (!parent) {
      cb = at;
      break;
    }
    if (YGNodeStyleGetDisplay(at) != YGDisplayContents) {
      ox += YGNodeLayoutGetLeft(at);
      oy += YGNodeLayoutGetTop(at);
    }
    if (YGNodeStyleGetDisplay(parent) == YGDisplayContents) continue;
    if (YGNodeStyleGetPositionType(parent) != YGPositionTypeStatic ||
        YGNodeGetAlwaysFormsContainingBlock(parent) || !YGNodeGetOwner(parent)) {
      cb = parent;
      break;
    }
  }
  return cb && cb != node;
}

void placeBlock(int32_t slot, float width, float height) {
  YGNodeRef node = gNodes[slot];
  const YGNodeRef owner = YGNodeGetOwner(node);
  const auto heightUnit = YGNodeStyleGetHeight(node).unit;
  // the surface's block root uses an auto body height for in-flow content
  const bool autoBody = owner && !YGNodeGetOwner(owner) &&
      facebook::yoga::resolveRef(node)->sizeContainment() != 2 &&
      (heightUnit == YGUnitAuto || heightUnit == YGUnitUndefined);
  double inset[4];
  blockInsets(node, inset);
  YogaBlockTree tree(true);
  const double contentWidth = width - inset[peach_block::kLeft] - inset[peach_block::kRight];
  const double contentHeight = height - inset[peach_block::kTop] - inset[peach_block::kBottom];
  if (gridDisplay(gBlock[slot])) {
    using peach_grid::SizeKind;
    tree.gridContents(slot, {{{SizeKind::Exact, contentWidth}, {SizeKind::Exact, contentHeight}}}, inset, true);
  }
  peach_block::ContainingBlock ancestorCb{};
  peach_block::ContainingBlock* containing = nullptr;
  double ox = 0, oy = 0;
  YGNodeRef cb = nullptr;
  if (ancestorContainingBlock(node, ox, oy, cb)) {
    const float* border = tree.style(slotOf(cb)).border;
    ancestorCb.box = {
        border[peach_block::kLeft],
        border[peach_block::kTop],
        YGNodeLayoutGetWidth(cb) - border[peach_block::kLeft] - border[peach_block::kRight],
        YGNodeLayoutGetHeight(cb) - border[peach_block::kTop] - border[peach_block::kBottom],
    };
    ancestorCb.rootOrigin = {ox, oy};
    ancestorCb.rtl = tree.rightToLeft(slotOf(cb));
    containing = &ancestorCb;
  }
  if (!gridDisplay(gBlock[slot])) {
    peach_block::layoutContents(tree, slot, contentWidth, autoBody ? NAN : contentHeight, inset,
                                contentHeight, nullptr, containing);
  } else if (containing && tree.holdsOuterAbsolutes(slot)) {
    const auto& box = ancestorCb.box;
    tree.layoutOuterAbsolutes(slot, {box.x - ox, box.y - oy, box.width, box.height});
    ancestorCb.used = true;
  }
  auto& placed = gPlaced[slot];
  placed.frameKind = containing && containing->used ? RootPlacement::ContainingBlock : RootPlacement::Unset;
  if (placed.frameKind == RootPlacement::ContainingBlock) {
    gContainingBlockRoots.insert(slot);
    placed.frame = {static_cast<float>(ox), static_cast<float>(oy),
                    YGNodeLayoutGetWidth(cb), YGNodeLayoutGetHeight(cb)};
  } else {
    gContainingBlockRoots.erase(slot);
  }
}

void collectColdInlineBlocks(YGNodeRef root, double width, bool stretch, bool rtl,
                             std::vector<peach_block::ColdInlineBlock>& textBlocks, bool deferColumn) {
  const auto resolveWidth = [](YGValue size, double base, double otherwise) {
    if (size.unit == YGUnitPoint) return static_cast<double>(size.value);
    if (size.unit == YGUnitPercent) return base * size.value / 100;
    return otherwise;
  };
  const auto visit = [&](auto&& recurse, YGNodeRef node, double parentWidth, bool stretch, bool rtl) -> void {
    const int32_t slot = slotOf(node);
    if (!(gFlags[slot] & (kFresh | kPendingReadback))) return;
    const auto yogaDisplay = YGNodeStyleGetDisplay(node);
    if (yogaDisplay == YGDisplayNone) return;
    const auto ownDirection = YGNodeStyleGetDirection(node);
    if (ownDirection != YGDirectionInherit) rtl = ownDirection == YGDirectionRTL;
    if (yogaDisplay == YGDisplayContents) {
      for (auto* child : sourceChildren(slot)) recurse(recurse, child, parentWidth, stretch, rtl);
      return;
    }
    using namespace peach_block;
    double offered = NAN;
    if (stretch && std::isfinite(parentWidth)) {
      const auto left = edgeValue(YGNodeStyleGetMargin, node, kLeft, rtl);
      const auto right = edgeValue(YGNodeStyleGetMargin, node, kRight, rtl);
      if (left.unit != YGUnitAuto && right.unit != YGUnitAuto)
        offered = parentWidth - resolveWidth(left, parentWidth, 0) - resolveWidth(right, parentWidth, 0);
    }
    const auto authored = YGNodeStyleGetWidth(node);
    double content = resolveWidth(authored, parentWidth, offered);
    if (std::isfinite(content) && (YGNodeStyleGetBoxSizing(node) == YGBoxSizingBorderBox ||
        (authored.unit != YGUnitPoint && authored.unit != YGUnitPercent))) {
      for (const auto side : {kLeft, kRight})
        content -= borderValue(node, side, rtl) +
            resolveWidth(edgeValue(YGNodeStyleGetPadding, node, side, rtl), parentWidth, 0);
    }
    const auto display = gBlock[slot];
    const bool block = display == kDisplayBlock || display == kDisplayFlowRoot || display == kDisplayInlineBlock;
    if ((gFlags[slot] & kFresh) && (block || tableRole(display) == kCell))
      textBlocks.push_back({slot, content});
    const auto axis = YGNodeStyleGetFlexDirection(node);
    const bool column = !gridDisplay(display) && (axis == YGFlexDirectionColumn || axis == YGFlexDirectionColumnReverse);
    const auto align = YGNodeStyleGetAlignItems(node);
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (deferColumn && (gFlags[slot] & kFresh) && column && authored.unit == YGUnitPoint &&
        YGNodeStyleGetOverflow(node) == YGOverflowScroll &&
        YGNodeStyleGetFlexWrap(node) == YGWrapNoWrap && YGNodeGetChildCount(node) >= kColdBatchMinNodes) {
      gCardColdColumns.emplace(slot, ColdCardColumn{content, rtl, align});
      return;
    }
#endif
    for (auto* child : sourceChildren(slot)) {
      const auto self = YGNodeStyleGetAlignSelf(child);
      const bool childStretch = (block || (column && (self == YGAlignStretch ||
          (self == YGAlignAuto && align == YGAlignStretch)))) &&
          YGNodeStyleGetPositionType(child) != YGPositionTypeAbsolute &&
          !(gFlowFlags[slotOf(child)] & kFloatSideMask);
      recurse(recurse, child, content, childStretch, rtl);
    }
  };
  visit(visit, root, width, stretch, rtl);
}

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
void solveColdCardChildren(const facebook::yoga::Node& parent,
                           const std::vector<facebook::yoga::Node*>& children,
                           const std::vector<std::unique_ptr<peach_block::InlineEngine>>& workers,
                           const void* data, facebook::yoga::FlexBasisChildWork solve) {
  struct Result {
    std::vector<RootTask> roots;
    std::unordered_map<int32_t, BlockLeafMetrics> metrics;
    bool readback = false;
    bool missedHost = false;
  };
  std::vector<Result> results(children.size());
  peach_jobs::parallel_for(workers.size(), 1, [&](size_t first, size_t last) {
    for (size_t group = first; group < last; ++group) {
      gCardInlineEngine = workers[group].get();
      const auto begin = group * kCardGroupSize;
      const auto end = std::min(children.size(), begin + kCardGroupSize);
      for (size_t i = begin; i < end; ++i) {
        auto& result = results[i];
        gCardRoot = children[i];
        facebook::yoga::setLayoutLeaseRoot(children[i]);
        gCardQueuedRoots = &result.roots;
        gCardLeafMetrics = &result.metrics;
        gCardReadback = false;
        gCardHostMiss = false;
        solve(data, i);
        result.readback = gCardReadback;
        result.missedHost = gCardHostMiss;
      }
      facebook::yoga::setLayoutLeaseRoot(nullptr);
      gCardRoot = nullptr;
      gCardQueuedRoots = nullptr;
      gCardLeafMetrics = nullptr;
      gCardInlineEngine = nullptr;
    }
  });
  auto* owner = const_cast<facebook::yoga::Node*>(&parent);
  for (auto* node = owner; node; node = node->getOwner()) node->roundedOrigin().fixed = false;
  for (auto& result : results) {
    gColdCardNeedsOwner |= result.missedHost;
    if (result.readback) markReadbackPath(owner);
    for (const auto& task : result.roots) queueRoot(task.slot, task.depth, task.kind);
    for (auto& [slot, metrics] : result.metrics)
      gBlockLeafMetrics.insert_or_assign(slot, std::move(metrics));
  }
}

bool tryParallelFlexBasis(const facebook::yoga::Node& parent,
                          const std::vector<facebook::yoga::Node*>& children,
                          const void* data, facebook::yoga::FlexBasisChildWork work) {
  if (children.size() < kColdBatchMinNodes || gCardRoot || gColdCardBatch) return false;
  if (!gCanMeasureColdCards || !gActiveBlockStyleStamp || !gInlineEngine ||
      !(gFlags[slotOf(&parent)] & kFresh) || !gMeasureRequests.empty() || gHostMeasureFailed)
    return false;

  const auto column = gCardColdColumns.find(slotOf(&parent));
  if (column == gCardColdColumns.end()) return false;
  const auto input = column->second;
  std::vector<int32_t> nodes;
  std::vector<int32_t> hostLeaves;
  const size_t groupCount = (children.size() + kCardGroupSize - 1) / kCardGroupSize;

  const auto collect = [&](auto&& visit, facebook::yoga::Node* node) -> bool {
    const auto slot = slotOf(node);
#ifndef PEACH_NO_SWIFT_LAYOUT
    if (gLayoutRoots[slot].count) return false;
#endif
    if (!(gFlags[slot] & kFresh) || gFlags[slot] & (kPortal | kFixedPosition) ||
        gInitialLetters.contains(slot) ||
        node->style().positionType() == facebook::yoga::PositionType::Absolute ||
        node->getDirtiedFunc() || node->sizeContainment()) return false;
    const bool replaced = gReplacedSizes.contains(slot);
    const bool inlineText = gInlineEngine->text(slot) && peach_layout::inBlockFlow(slot);
    if (node->hasOwnMeasureFunc() && !replaced && !inlineText) {
      const auto* owner = node->getOwner();
      if (!owner || owner->getChildCount() != 1 ||
          !(gTextMeasures[slot].policy & peach_layout::kMeasureHost) ||
          !owner->style().dimension(facebook::yoga::Dimension::Width).isPoints() ||
          !owner->style().dimension(facebook::yoga::Dimension::Height).isPoints()) return false;
      hostLeaves.push_back(slot);
    } else if (!node->externalLayout() && !replaced && !inlineText &&
        (node->hasMinContentMeasureFunc() || node->hasBaselineFunc())) return false;
    nodes.push_back(slot);
    for (auto* child : sourceChildren(slot)) {
      if (child->getOwner() != node) return false;
      if (!visit(visit, child)) return false;
    }
    return true;
  };
  for (auto* child : children) {
    if (child->getOwner() != &parent || !(gFlags[slotOf(child)] & kFresh)) return false;
    // a direct text run shares its containing column and can span siblings.
    if (gInlineEngine->text(slotOf(child)) || !collect(collect, child)) return false;
  }
  bool hostReady = true;
  const auto prepareHost = [&] {
    for (const auto slot : hostLeaves) {
      double width, height;
      const auto owner = YGNodeGetOwner(gNodes[slot]);
      const bool clamped = gTextMeasures[slot].policy & peach_layout::kMeasureHostClampedWidth;
      if ((!clamped && !hostSize(slot, 0, YGMeasureModeAtMost, NAN, YGMeasureModeUndefined, width, height)) ||
          !hostSize(slot, YGNodeStyleGetWidth(owner).value, YGMeasureModeAtMost,
              YGNodeStyleGetHeight(owner).value, YGMeasureModeAtMost, width, height)) {
        hostReady = false;
        break;
      }
    }
  };
  auto frozen = gInlineEngine->freezeForLayout(nodes);
  if (!frozen) return false;

  std::vector<std::unique_ptr<peach_block::InlineEngine>> workers(groupCount);
  peach_jobs::parallel_for(groupCount, 1, [&](size_t first, size_t last) {
    for (size_t batch = first; batch < last; ++batch) {
      workers[batch] = frozen->makeWorker();
      gCardInlineEngine = workers[batch].get();
      const auto begin = batch * kCardGroupSize;
      const auto end = std::min(children.size(), begin + kCardGroupSize);
      YogaBlockTree tree(false);
      std::vector<peach_block::ColdInlineBlock> textBlocks;
      for (size_t i = begin; i < end; ++i) {
        const auto* child = children[i];
        const auto self = YGNodeStyleGetAlignSelf(child);
        const bool stretch = self == YGAlignStretch || (self == YGAlignAuto && input.alignment == YGAlignStretch);
        collectColdInlineBlocks(children[i], input.width, stretch, input.rtl, textBlocks, false);
      }
      frozen->buildWorkerInputs(*workers[batch], tree, textBlocks);
      gCardInlineEngine = nullptr;
    }
  });
  if (hostLeaves.empty()) frozen->shapeWorkerInputs(workers, {});
  else frozen->shapeWorkerInputs(workers, prepareHost);
  if (!hostReady) return false;
  solveColdCardChildren(parent, children, workers, data, work);
  gColdCardBatch.emplace(ColdCardBatch{children, std::move(frozen), std::move(workers)});
  return true;
}
#endif

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
bool tryParallelFlexTail(const facebook::yoga::Node& parent,
                         const std::vector<facebook::yoga::Node*>& children,
                         const void* data, facebook::yoga::FlexBasisChildWork work) {
  if (gCardRoot || !gColdCardBatch || gColdCardNeedsOwner) return false;
  auto& [roots, source, workers] = *gColdCardBatch;
  if (roots.empty() || roots.front()->getOwner() != &parent || children != roots) return false;
  solveColdCardChildren(parent, children, workers, data, work);
  return true;
}
#endif

void hideSwiftRoots(YGNodeRef root, bool keepRoot = false);
void placeRoots();

void placeViewportFixed(YGNodeRef root, float width, float height) {
  struct Item {
    int32_t slot;
    YGNodeRef containing;
    int depth;
  };
  std::vector<Item> items;
  for (const auto& entry : gViewportFixed) {
    const int32_t slot = entry.first;
    YGNodeRef containing = nullptr;
    int depth = 0;
    for (YGNodeRef at = gNodes[slot]; at; at = YGNodeGetOwner(at), ++depth) {
      const YGDisplay display = YGNodeStyleGetDisplay(at);
      if (display == YGDisplayNone || (at == gNodes[slot] && display == YGDisplayContents)) break;
      if (at == root) {
        if (depth) items.push_back({slot, containing, depth});
        break;
      }
      if (!depth || containing || display == YGDisplayContents) continue;
      if (peach_layout::formsFixedContainingBlock(slotOf(at))) containing = at;
    }
  }
  std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.depth < b.depth; });
  YogaBlockTree tree(true);
  for (const Item& item : items) {
    YGNodeRef node = gNodes[item.slot];
    YGNodeRef parent = YGNodeGetOwner(node);
    if (item.containing && gridDisplay(gBlock[slotOf(item.containing)])) {
      YGNodeRef gridParent = parent;
      while (YGNodeStyleGetDisplay(gridParent) == YGDisplayContents)
        gridParent = YGNodeGetOwner(gridParent);
      if (gridParent == item.containing) continue;
    }
    YGNodeRef block = item.containing ? item.containing : root;
    peach_block::InlinePoint parentOrigin;
    for (YGNodeRef at = parent; at != block; at = YGNodeGetOwner(at)) {
      parentOrigin.x += YGNodeLayoutGetLeft(at);
      parentOrigin.y += YGNodeLayoutGetTop(at);
    }
    peach_block::InlineRect containing{0, 0, width, height};
    if (item.containing) {
      const float* border = tree.style(slotOf(block)).border;
      containing.x = border[peach_block::kLeft];
      containing.y = border[peach_block::kTop];
      containing.width = YGNodeLayoutGetWidth(block) - containing.x - border[peach_block::kRight];
      containing.height = YGNodeLayoutGetHeight(block) - containing.y - border[peach_block::kBottom];
    }
    FixedAnchor anchor = gViewportFixed.at(item.slot);
    if (!anchor.valid || !peach_layout::inBlockFlow(item.slot)) {
      anchor.right = tree.rightToLeft(slotOf(parent));
      anchor.offset = {YGNodeLayoutGetLeft(node) + (anchor.right
          ? YGNodeLayoutGetWidth(node) + YGNodeLayoutGetMargin(node, YGEdgeRight)
          : -YGNodeLayoutGetMargin(node, YGEdgeLeft)),
          YGNodeLayoutGetTop(node) - YGNodeLayoutGetMargin(node, YGEdgeTop)};
    }
    const peach_block::InlinePoint staticPosition{parentOrigin.x + anchor.offset.x,
                                                  parentOrigin.y + anchor.offset.y};
    // a fixed box's nested flex containers measure their block children through
    // the block engine, whether or not the fixed box is itself a flex container
    hideSwiftRoots(node, true);
    auto* yoga = facebook::yoga::resolveRef(node);
    const auto* delegate = yoga->externalLayout();
    yoga->setExternalLayout(nullptr);
    peach_block::layoutPositioned(tree, item.slot, containing, staticPosition, parentOrigin,
                                 tree.rightToLeft(slotOf(block)), anchor.right);
    yoga->setExternalLayout(delegate);
    placeRoots();
  }
}

YGSize rootMeasure(YGNodeConstRef node, float width, YGMeasureMode widthMode, float height,
                   YGMeasureMode heightMode) {
  const int32_t slot = slotOf(node);
#ifndef PEACH_NO_SWIFT_LAYOUT
  return swiftMeasure(slot, width, widthMode, height, heightMode);
#else
  return {0, 0};
#endif
}

void restoreRoots() {
  for (HiddenRoot& hidden : gHidden) {
    YGNodeRef node = gNodes[hidden.slot];
    YGNodeSetMeasureFunc(node, nullptr);
    YGNodeSetNodeType(node, hidden.type);
    facebook::yoga::resolveRef(node)->swapChildren(hidden.children, hidden.contentsChildrenCount);
    gHiddenIndex[hidden.slot] = -1;
  }
  gHidden.clear();
}


void invalidateBlockRoot(facebook::yoga::Node* node) {
  const int32_t slot = slotOf(node);
  gPlaced[slot] = {};
  gContainingBlockRoots.erase(slot);
  eraseBlockPlacementsUp(node);
}

bool blockPlacementCurrent(YGNodeRef node, const RootPlacement& placed) {
  if (YGNodeLayoutGetWidth(node) != placed.width || YGNodeLayoutGetHeight(node) != placed.height)
    return false;
  if (placed.frameKind != RootPlacement::ContainingBlock) return true;
  double ox = 0, oy = 0;
  YGNodeRef cb = nullptr;
  if (!ancestorContainingBlock(node, ox, oy, cb)) return false;
  return placed.frame == std::array<float, 4>{static_cast<float>(ox), static_cast<float>(oy),
                                               YGNodeLayoutGetWidth(cb), YGNodeLayoutGetHeight(cb)};
}

void queueBlockRoot(facebook::yoga::Node* node) {
  const int32_t slot = slotOf(node);
  if (isEmptyBlockLeaf(slot)) {
    gPlaced[slot] = {YGNodeLayoutGetWidth(node), YGNodeLayoutGetHeight(node)};
    gContainingBlockRoots.erase(slot);
    return;
  }
  const auto& placed = gPlaced[slot];
  if (gBlockQueued[slot] || blockPlacementCurrent(node, placed)) return;
  gBlockQueued[slot] = true;
  int32_t depth = 0;
  for (auto* at = node->getOwner(); at; at = at->getOwner()) ++depth;
  queueRoot(slot, depth, kRootBlock);
}

const facebook::yoga::Node::ExternalLayout* flexTextExternalLayout();

bool hasFlexTextChild(YGNodeRef parent) {
  const auto* external = flexTextExternalLayout();
  for (auto* child : facebook::yoga::resolveRef(parent)->getChildren()) {
    const auto display = YGNodeStyleGetDisplay(child);
    if (display == YGDisplayNone) continue;
    if (display == YGDisplayContents ? hasFlexTextChild(child)
                                     : (child->isOmittedFromLayout() || child->externalLayout() == external))
      return true;
  }
  return false;
}

void pushDirtyFlexTextContainer(int32_t container) {
  if (container < 0 || static_cast<size_t>(container) >= gFlexTextQueued.size() || gFlexTextQueued[container]) return;
  gFlexTextQueued[container] = 1;
  gDirtyFlexTextContainers.push_back(container);
}

void noteFlexTextContainerFor(YGNodeRef node) {
  auto* at = node;
  while (at && YGNodeStyleGetDisplay(at) == YGDisplayContents) at = YGNodeGetOwner(at);
  if (at) gFlexTextContainers.insert(slotOf(at));
}

bool nodeHasFlexTextState(YGNodeRef node) {
  const auto display = YGNodeStyleGetDisplay(node);
  if (display == YGDisplayNone) return false;
  if (display == YGDisplayContents) return hasFlexTextChild(node);
  const auto* yoga = facebook::yoga::resolveRef(node);
  return yoga->isOmittedFromLayout() || yoga->externalLayout() == flexTextExternalLayout();
}

bool canSkipForcedFlexChild(YGNodeRef owner, YGNodeRef child) {
  const int32_t ownerSlot = slotOf(owner);
  const int32_t childSlot = slotOf(child);
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (gSwift.read(ownerSlot).kind != peach_swift::kNone || gLayoutRoots[childSlot].count)
    return false;
#endif
  if (!(gFlags[ownerSlot] & kCssLayout) || !(gFlags[childSlot] & kCssLayout)) return false;
  if (gBlock[ownerSlot] || !peach_layout::isCssFlexContainer(ownerSlot)) return false;
  if (!gBindings[childSlot].hasFrame) return false;
  const auto display = YGNodeStyleGetDisplay(child);
  if (display == YGDisplayContents || display == YGDisplayNone) return false;
  return !nodeHasFlexTextState(child);
}

void collectFlexTextRunWalk(YGNodeRef parent, int32_t rep, std::vector<peach_block::InlineItem>& items,
                            bool& found, bool& done) {
  for (auto* child : facebook::yoga::resolveRef(parent)->getChildren()) {
    if (done) return;
    const auto display = YGNodeStyleGetDisplay(child);
    if (display == YGDisplayNone) continue;
    if (display == YGDisplayContents) {
      collectFlexTextRunWalk(child, rep, items, found, done);
      continue;
    }
    const int32_t childSlot = slotOf(child);
    if (!found) {
      if (childSlot == rep) {
        found = true;
        items.push_back({peach_block::InlineItem::kRun, false, 0, childSlot});
      }
    } else if (activeInlineEngine()->text(childSlot)) {
      items.push_back({peach_block::InlineItem::kRun, false, 0, childSlot});
    } else {
      done = true;
    }
  }
}

thread_local std::vector<peach_block::InlineItem> gFlexTextItems;

bool collectFlexTextRun(int32_t rep, int32_t& container) {
  gFlexTextItems.clear();
  if (!activeInlineEngine() || !peach_layout::holdsNode(rep)) return false;
  auto* owner = blockFlowOwner(gNodes[rep]);
  if (!owner) return false;
  container = slotOf(owner);
  bool found = false, done = false;
  collectFlexTextRunWalk(owner, rep, gFlexTextItems, found, done);
  return !gFlexTextItems.empty();
}

void queueFlexText(facebook::yoga::Node* node) {
  const int32_t slot = slotOf(node);
  const auto& placed = gPlaced[slot];
  if (gBlockQueued[slot] ||
      (placed.generation == node->getLayout().generationCount &&
       placed.width == YGNodeLayoutGetWidth(node) &&
       placed.left == YGNodeLayoutGetLeft(node) && placed.top == YGNodeLayoutGetTop(node))) return;
  gBlockQueued[slot] = true;
  int32_t depth = 0;
  for (auto* at = node->getOwner(); at; at = at->getOwner()) ++depth;
  queueRoot(slot, depth, kRootFlexText);
}

YGSize measureFlexText(YGNodeConstRef node, float width, YGMeasureMode widthMode,
                       float height, YGMeasureMode heightMode, bool widthOnly) {
  int32_t container = -1;
  if (!collectFlexTextRun(slotOf(node), container)) return {0, 0};
  double min = 0, max = 0;
  activeInlineEngine()->widths(container, gFlexTextItems, true, min, max);
  double used = width;
  if (widthMode != YGMeasureModeExactly) {
    used = widthMode == YGMeasureModeAtMost
        ? std::min(std::max(min, static_cast<double>(width)), max)
        : max;
  }
  if (widthOnly) return {static_cast<float>(used), 0};
  peach_block::InlineLines lines;
  activeInlineEngine()->layout(container, gFlexTextItems, used, true,
      peach_block::InlineLayout::Measure, lines, {});
  return {static_cast<float>(used),
          static_cast<float>(heightMode == YGMeasureModeExactly ? height : lines.height)};
}

float flexTextBaseline(YGNodeConstRef node, float width, float height) {
  int32_t container = -1;
  if (!collectFlexTextRun(slotOf(node), container)) return height;
  peach_block::InlineLines lines;
  activeInlineEngine()->layout(container, gFlexTextItems, width, true,
      peach_block::InlineLayout::Measure, lines, {});
  return std::isnan(lines.firstBaseline) ? height : static_cast<float>(lines.firstBaseline);
}

const facebook::yoga::Node::ExternalLayout* flexTextExternalLayout() {
  using Node = facebook::yoga::Node;
  static constexpr YGMeasureFunc measure = [](YGNodeConstRef node, float width, YGMeasureMode widthMode,
                                              float height, YGMeasureMode heightMode) {
    return measureFlexText(node, width, widthMode, height, heightMode, false);
  };
  static constexpr YGMinContentMeasureFunc minContent = [](YGNodeConstRef node, float width,
      YGMeasureMode widthMode, float height, YGMeasureMode heightMode) {
    return measureFlexText(node, width, widthMode, height, heightMode, widthMode == YGMeasureModeAtMost);
  };
  static constexpr Node::ExternalLayout kFlexText{measure, minContent, flexTextBaseline,
      invalidateBlockRoot, queueFlexText, true};
  return &kFlexText;
}

std::array<float, 4> computedFrame(int32_t slot, YGNodeRef node) {
  if (gPlaced[slot].frameKind == RootPlacement::FlexRun) return gPlaced[slot].frame;
  return absoluteFrame(node);
}

void placeFlexText(int32_t slot) {
  gBlockQueued[slot] = false;
  int32_t container = -1;
  if (!collectFlexTextRun(slot, container)) return;
  auto* node = facebook::yoga::resolveRef(gNodes[slot]);
  auto& placed = gPlaced[slot];
  placed.width = YGNodeLayoutGetWidth(node);
  placed.left = YGNodeLayoutGetLeft(node);
  placed.top = YGNodeLayoutGetTop(node);
  placed.generation = node->getLayout().generationCount;
  peach_block::InlineLines lines;
  activeInlineEngine()->layout(container, gFlexTextItems, placed.width, true,
      peach_block::InlineLayout::Place, lines, {});
  for (size_t i = 0; i < gFlexTextItems.size(); ++i) {
    const int32_t member = gFlexTextItems[i].node;
    if (!peach_layout::holdsNode(member)) continue;
    const auto& rect = lines.rects[i];
    const bool visible = !std::isnan(rect.width);
    const double x = placed.left + rect.x, y = placed.top + rect.y;
    const double width = visible ? rect.width : 0;
    // yoga reuses the first node's box for the whole flex item on cached passes.
    if (member == slot) {
      placed.frameKind = RootPlacement::FlexRun;
      placed.frame = {static_cast<float>(x), static_cast<float>(y),
                      static_cast<float>(width), static_cast<float>(rect.height)};
    } else {
      writeFrame(gNodes[member], x, y, width, rect.height);
    }
    for (auto& piece : lines.fragments[i]) {
      piece.x -= rect.x;
      piece.y -= rect.y;
    }
    if constexpr (peach_block::kInlineLayout) {
      auto& frag = inlinePlacement(member);
      if (!lines.inkRevision || frag.inkRevision != lines.inkRevision || frag.rects != lines.fragments[i])
        frag = {std::move(lines.fragments[i]), lines.inkRevision};
    }
    bool isElided = false;
    for (size_t e : lines.elided)
      if (e == i) { isElided = true; break; }
    if (isElided != bool(gFlowFlags[member] & kInlineElided)) gFlowFlags[member] ^= kInlineElided;
    gFlags[member] |= kForced;
    markReadbackPath(gNodes[member]);
  }
}

bool setFlexTextState(int32_t slot, bool omitted, const facebook::yoga::Node::ExternalLayout* external) {
  if (!peach_layout::holdsNode(slot)) return false;
  auto* yoga = facebook::yoga::resolveRef(gNodes[slot]);
  bool changed = false;
  if (yoga->isOmittedFromLayout() != omitted) {
    yoga->setOmittedFromLayout(omitted);
    changed = true;
  }
  if (yoga->externalLayout() != external && (external || yoga->externalLayout() == flexTextExternalLayout())) {
    yoga->setExternalLayout(external);
    gPlaced[slot] = {};
    changed = true;
  }
  if (changed) yoga->markDirtyAndPropagate();
  if (yoga->isOmittedFromLayout() || yoga->externalLayout() == flexTextExternalLayout()) {
    if (auto* flow = blockFlowOwner(gNodes[slot])) gFlexTextContainers.insert(slotOf(flow));
  }
  return changed;
}

void resetFlexTextSlot(int32_t slot) {
  setFlexTextState(slot, false, nullptr);
}

void resetFlexTextChildren(YGNodeRef parent) {
  for (auto* child : facebook::yoga::resolveRef(parent)->getChildren()) {
    if (YGNodeStyleGetDisplay(child) == YGDisplayContents) resetFlexTextChildren(child);
    else resetFlexTextSlot(slotOf(child));
  }
}

void markFlexTextContainerDirty(int32_t slot) {
  if (!peach_layout::holdsNode(slot)) return;
  auto* at = gNodes[slot];
  while (at && YGNodeStyleGetDisplay(at) == YGDisplayContents) at = YGNodeGetOwner(at);
  if (!at) return;
  const int32_t container = slotOf(at);
  if (peach_layout::isCssFlexContainer(container) || gFlexTextContainers.contains(container))
    pushDirtyFlexTextContainer(container);
}

void collectFlexTextMembers(YGNodeRef parent, std::vector<int32_t>& members,
                            std::vector<int32_t>& runEnds, size_t& runStart) {
  for (auto* child : facebook::yoga::resolveRef(parent)->getChildren()) {
    const auto display = YGNodeStyleGetDisplay(child);
    if (display == YGDisplayNone) continue;
    if (display == YGDisplayContents) {
      collectFlexTextMembers(child, members, runEnds, runStart);
    } else if (gInlineEngine->text(slotOf(child))) {
      members.push_back(slotOf(child));
    } else {
      resetFlexTextSlot(slotOf(child));
      if (members.size() != runStart) {
        runEnds.push_back(static_cast<int32_t>(members.size()));
        runStart = members.size();
      }
    }
  }
}

void syncFlexTextContainer(int32_t container) {
  if (!peach_layout::holdsNode(container) || !gInlineEngine) return;
  if (!peach_layout::isCssFlexContainer(container)) {
    resetFlexTextChildren(gNodes[container]);
    gFlexTextContainers.erase(container);
    return;
  }
  std::vector<int32_t> members;
  std::vector<int32_t> runEnds;
  size_t runStart = 0;
  collectFlexTextMembers(gNodes[container], members, runEnds, runStart);
  if (members.size() != runStart) runEnds.push_back(static_cast<int32_t>(members.size()));

  bool containerDirty = false;
  const auto* external = flexTextExternalLayout();
  size_t start = 0;
  for (int32_t end : runEnds) {
    const size_t stop = static_cast<size_t>(end);
    gFlexTextItems.clear();
    for (size_t idx = start; idx < stop; ++idx)
      gFlexTextItems.push_back({peach_block::InlineItem::kRun, false, 0, members[idx]});
    double min = 0, max = 0;
    activeInlineEngine()->widths(container, gFlexTextItems, true, min, max);
    if (!max) {
      for (size_t idx = start; idx < stop; ++idx) {
        const int32_t member = members[idx];
        containerDirty |= setFlexTextState(member, true, nullptr);
        writeFrame(gNodes[member], 0, 0, 0, 0);
        if constexpr (peach_block::kInlineLayout) gInlineFragments.erase(member);
        gFlags[member] |= kForced;
        markReadbackPath(gNodes[member]);
      }
    } else {
      const int32_t rep = members[start];
      containerDirty |= setFlexTextState(rep, false, external);
      gPlaced[rep] = {};
      facebook::yoga::resolveRef(gNodes[rep])->markDirtyAndPropagate();
      for (size_t idx = start + 1; idx < stop; ++idx)
        containerDirty |= setFlexTextState(members[idx], true, nullptr);
    }
    start = stop;
  }
  if (runEnds.empty()) gFlexTextContainers.erase(container);
  if (containerDirty) facebook::yoga::resolveRef(gNodes[container])->markDirtyAndPropagate();
}

void syncDirtyFlexTextContainers() {
  if (gDirtyFlexTextContainers.empty()) return;
  std::vector<int32_t> pending;
  pending.swap(gDirtyFlexTextContainers);
  for (int32_t container : pending) {
    if (container < 0 || static_cast<size_t>(container) >= gFlexTextQueued.size() || !gFlexTextQueued[container])
      continue;
    gFlexTextQueued[container] = 0;
    syncFlexTextContainer(container);
  }
}

YGSize measureBlockNode(YGNodeConstRef node, float width, YGMeasureMode widthMode,
                        float height, YGMeasureMode heightMode, bool widthOnly) {
  const int32_t slot = slotOf(node);
  const auto size = blockMeasure(slot, width, widthMode, height, heightMode, widthOnly);
  if (canRetainBlockSize(node)) {
    auto& metrics = retainedBlockMetrics(slot);
    const auto same = [&](const BlockLeafProbe& probe) {
      return probe.widthMode == widthMode && probe.heightMode == heightMode && probe.widthOnly == widthOnly &&
          (widthMode == YGMeasureModeUndefined || probe.width == width) &&
          (heightMode == YGMeasureModeUndefined || probe.height == height);
    };
    const auto found = std::find_if(metrics.probes.begin(), metrics.probes.end(), same);
    if (found != metrics.probes.end()) found->size = size;
    else if (metrics.probes.size() < 8) metrics.probes.push_back({width, height, widthMode, heightMode, size, widthOnly});
    else metrics.full = true;
  }
  return size;
}

// whether a block's content is as wide whatever its height: text, and boxes that state their width in pixels
bool isOneWidthAtAnyHeight(YGNodeConstRef node) {
  const int32_t slot = slotOf(node);
  const uint8_t block = gBlock[slot];
  if (block != kDisplayBlock && block != kDisplayFlowRoot && block != kDisplayInlineBlock) return false;
  YogaBlockTree tree(false);
  const auto& children = sourceChildren(slot);
  return std::all_of(children.begin(), children.end(), [&](const facebook::yoga::Node* child) {
    const auto& style = tree.style(slotOf(child));
    return style.display == peach_block::kText ||
        (style.width.unit == peach_block::kPoint && !style.replaced &&
         !style.minWidth.intrinsic() && !style.maxWidth.intrinsic());
  });
}

void updateBlockDelegate(int32_t slot) {
  using Node = facebook::yoga::Node;
  static constexpr YGMeasureFunc measure = [](YGNodeConstRef node, float width, YGMeasureMode widthMode,
                                               float height, YGMeasureMode heightMode) {
    return measureBlockNode(node, width, widthMode, height, heightMode, false);
  };
  static constexpr YGMinContentMeasureFunc minContent = [](YGNodeConstRef node, float width,
      YGMeasureMode widthMode, float height, YGMeasureMode heightMode) {
    return measureBlockNode(node, width, widthMode, height, heightMode, widthMode == YGMeasureModeAtMost);
  };
  static constexpr auto maxContentWidth = [](YGNodeConstRef node, float height) {
    return measureBlockNode(node, YGUndefined, YGMeasureModeUndefined, height,
        YGFloatIsUndefined(height) ? YGMeasureModeUndefined : YGMeasureModeExactly, true).width;
  };
  static constexpr Node::ExternalLayout block{measure, minContent, nullptr, invalidateBlockRoot, queueBlockRoot,
      false, maxContentWidth, isOneWidthAtAnyHeight};
  static constexpr Node::ExternalLayout cssBlock{measure, minContent, blockBaseline, invalidateBlockRoot,
      queueBlockRoot, false, maxContentWidth, isOneWidthAtAnyHeight};
  auto* node = facebook::yoga::resolveRef(gNodes[slot]);
  const auto policy = gTextMeasures[slot].policy;
  const bool css = gFlags[slot] & kCssLayout;
  bool enabled = gLayoutRoots[slot].block &&
      (policy & (kMeasureText | peach_layout::kMeasureHost)) != peach_layout::kMeasureHost &&
      !((policy & kMeasureText) && node->hasOwnMeasureFunc() &&
        (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeTextInput)) &&
      !(css && gReplacedSizes.contains(slot));
#ifndef PEACH_NO_SWIFT_LAYOUT
  enabled = enabled && gSwift.read(slot).kind == peach_swift::kNone;
#endif
  const auto* next = enabled ? (css ? &cssBlock : &block) : nullptr;
  if (node->externalLayout() != next) {
    gBlockLeafMetrics.erase(slot);
    node->setExternalLayout(next);
    gPlaced[slot] = {};
    node->markDirtyAndPropagate();
  }
}

void hideSwiftRoots(YGNodeRef root, bool keepRoot) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  struct Frame {
    YGNodeRef node;
    int32_t depth;
  };
  static std::vector<Frame> stack;
  stack.push_back({root, 0});
  while (!stack.empty()) {
    const auto [node, depth] = stack.back();
    stack.pop_back();
    const int32_t slot = slotOf(node);
    if (!gLayoutRoots[slot].count || YGNodeStyleGetDisplay(node) == YGDisplayNone) continue;
    const auto* owner = YGNodeGetOwner(node);
    auto* state = gSwift.find(slot);
    const uint8_t ownerKind = owner ? gSwift.read(slotOf(owner)).kind : peach_swift::kNone;
    if ((depth || !keepRoot) && state && state->kind != peach_swift::kNone &&
        (ownerKind == peach_swift::kNone || peach_swift::hostLaysOutChildren(ownerKind))) {
      auto* yoga = facebook::yoga::resolveRef(node);
      if (yoga->isDirty() || yoga->getLayout().zeroedForDisplayNone) {
        state->cache.clear();
        if (!peach_swift::hostLaysOutChildren(state->kind)) clearSwiftCaches(yoga->getChildren());
        gPlaced[slot] = {};
      }
      gHiddenIndex[slot] = static_cast<int32_t>(gHidden.size());
      auto& hidden = gHidden.emplace_back(HiddenRoot{slot, YGNodeGetNodeType(node)});
      yoga->swapChildren(hidden.children, hidden.contentsChildrenCount);
      YGNodeSetMeasureFunc(node, rootMeasure);
      YGNodeSetNodeType(node, YGNodeTypeDefault);
      queueRoot(slot, depth, kRootSwift);
    }
    for (auto* child : sourceChildren(slot))
      if (gLayoutRoots[slotOf(child)].count) stack.push_back({child, depth + 1});
  }
#endif
}

#ifndef PEACH_NO_SWIFT_LAYOUT
// the device safe area still ahead of a swiftui root on each side, which its
// views that ignore the safe area grow into
peach_swift::Insets swiftRootInsets(int32_t slot) {
  const peach_node node = peach_core_txn::sceneNodeTable()->handle(slot);
  peach_device device{};
  if (!peach::one::surfaceDevice(peach::one::surfaceForNode(node), &device)) return {};
  double page[6];
  if (!peach::one::nodeGeometry(node, page)) return {device.safe_top, device.safe_left, device.safe_bottom, device.safe_right};
  const auto inherit = [](double inset, double distance) { return std::max(0.0, inset - std::max(0.0, distance)); };
  return {inherit(device.safe_top, page[5]), inherit(device.safe_left, page[4]),
          inherit(device.safe_bottom, device.height - page[5] - page[3]),
          inherit(device.safe_right, device.width - page[4] - page[2])};
}

int32_t swiftWindowRoot(int32_t slot) {
  // a hosted scene keeps its window under a stable, full-size zstack.
  if (gSwift.read(slot).kind == peach_swift::kZStack) {
    const auto& children = sourceChildren(slot);
    if (children.size() == 1) slot = slotOf(children.front());
  }
  return gSwift.read(slot).kind == peach_swift::kWindowRoot ? slot : -1;
}

bool isSwiftKeyboardRoot(int32_t slot) {
  if (slot < 0 || slot >= int32_t(gSwift.size())) return false;
  const auto& swift = gSwift.read(slot);
  const auto kind = swift.kind;
  if (kind != peach_swift::kHost && swiftWindowRoot(slot) < 0 &&
      kind != peach_swift::kUIKitHosting && swift.params[peach_swift::kBoundsProposal] != 1)
    return false;
  YGNodeRef node = gNodes[slot];
  YGNodeRef owner = node ? YGNodeGetOwner(node) : nullptr;
  return !owner || gSwift.read(slotOf(owner)).kind == 0;
}

bool ignoresKeyboard(int32_t slot) {
  const auto ignored = gSwift.read(slot).params[peach_swift::kIgnoresSafeAreaRegions];
  return std::isfinite(ignored) && (static_cast<int>(ignored) & 2);
}

double swiftKeyboardInset(int32_t slot, double height, double resting) {
  if (height <= 0 || !isSwiftKeyboardRoot(slot)) return 0;
  auto fn = peach_layout::controllerHooks().swiftKeyboardInset;
  if (!fn) return 0;
  if (gSwift.read(slot).kind == peach_swift::kUIKitHosting) {
    // a hosting controller owns its safe area even when a sibling contains the editor.
    const float bottom = gSwift.read(slot).padding.bottom;
    return ignoresKeyboard(slot) ? 0 : fn(slot, height, nullptr, std::isfinite(bottom) ? bottom : 0);
  }
  return fn(slot, height, isSwiftKeyboardRoot, resting);
}

peach_swift::Insets windowRootInsets(YGNodeRef node, double width, double height) {
  peach_device device = peach_core_scene::sceneDevice();
#ifndef PEACH_CORE_ABI
  const auto* table = peach_core_txn::sceneNodeTable();
  const auto surface = peach::one::surfaceForNode(table->handle(slotOf(node)));
  if (surface) peach::one::surfaceDevice(surface, &device);
#endif
  double x = 0, y = 0;
  for (auto* at = node; at; at = YGNodeGetOwner(at)) {
    x += YGNodeLayoutGetLeft(at);
    y += YGNodeLayoutGetTop(at);
  }
  return {std::clamp(device.safe_top - y, 0.0, height),
          std::clamp(device.safe_left - x, 0.0, width),
          std::clamp(y + height - (device.height - device.safe_bottom), 0.0, height),
          std::clamp(x + width - (device.width - device.safe_right), 0.0, width)};
}
#endif

void placeBlockRoot(int32_t slot) {
  const auto node = gNodes[slot];
  gBlockQueued[slot] = false;
  auto& placed = gPlaced[slot];
  if (blockPlacementCurrent(node, placed)) return;
  placed = {YGNodeLayoutGetWidth(node), YGNodeLayoutGetHeight(node)};
  placeBlock(slot, placed.width, placed.height);
  clearDirtySubtree(sourceChildren(slot));
}

void placeCssRoot(const RootTask& task) {
  if (task.kind == kRootFlexText) placeFlexText(task.slot);
  else placeBlockRoot(task.slot);
}

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
bool placeColdCardRoots() {
  if (!gColdCardBatch || gColdCardNeedsOwner || gRootTasks.size() < 128) return false;
  auto& [roots, inlineLayout, workers] = *gColdCardBatch;
  struct Work {
    std::vector<RootTask> tasks;
    std::unordered_map<int32_t, BlockLeafMetrics> leafMetrics;
    CardPlacementWrites writes;
    bool readback = false;
    bool hostMiss = false;
  };
  std::vector<Work> work(roots.size());
  std::unordered_map<YGNodeRef, size_t> rootIndex;
  rootIndex.reserve(roots.size());
  for (size_t i = 0; i < roots.size(); ++i) rootIndex.emplace(roots[i], i);
  for (auto task : gRootTasks) {
    if (task.kind != kRootBlock) return false;
    auto entry = rootIndex.end();
    for (auto* node = gNodes[task.slot]; node && entry == rootIndex.end(); node = YGNodeGetOwner(node))
      entry = rootIndex.find(node);
    if (entry == rootIndex.end()) return false;
    work[entry->second].tasks.push_back(task);
  }
  gRootTasks.clear();
  peach_jobs::parallel_for(workers.size(), 1, [&](size_t first, size_t last) {
    for (size_t batch = first; batch < last; ++batch) {
      gCardInlineEngine = workers[batch].get();
      const auto begin = batch * kCardGroupSize;
      const auto end = std::min(roots.size(), begin + kCardGroupSize);
      for (size_t i = begin; i < end; ++i) {
        auto& item = work[i];
        if (item.tasks.empty()) continue;
        gCardRoot = roots[i];
        facebook::yoga::setLayoutLeaseRoot(roots[i]);
        gCardReadback = false;
        gCardQueuedRoots = &item.tasks;
        gCardLeafMetrics = &item.leafMetrics;
        gCardPlacementWrites = &item.writes;
        gCardHostMiss = false;
        std::make_heap(item.tasks.begin(), item.tasks.end(), deeperRootFirst);
        while (!item.tasks.empty()) {
          std::pop_heap(item.tasks.begin(), item.tasks.end(), deeperRootFirst);
          const auto task = item.tasks.back();
          item.tasks.pop_back();
          const auto before = item.tasks.size();
          placeCssRoot(task);
          if (item.tasks.size() != before)
            std::make_heap(item.tasks.begin(), item.tasks.end(), deeperRootFirst);
        }
        item.readback = gCardReadback;
        item.hostMiss = gCardHostMiss;
      }
      facebook::yoga::setLayoutLeaseRoot(nullptr);
      gCardRoot = nullptr;
      gCardQueuedRoots = nullptr;
      gCardReadback = false;
      gCardLeafMetrics = nullptr;
      gCardPlacementWrites = nullptr;
      gCardInlineEngine = nullptr;
      workers[batch].reset();
    }
  });
  for (auto* at = roots.front()->getOwner(); at; at = at->getOwner())
    at->roundedOrigin().fixed = false;
  for (size_t i = 0; i < roots.size(); ++i) {
    auto& item = work[i];
    gColdCardNeedsOwner |= item.hostMiss;
    if (item.readback) markReadbackPath(YGNodeGetOwner(roots[i]));
    for (auto& [slot, metadata] : item.leafMetrics)
      gBlockLeafMetrics.insert_or_assign(slot, std::move(metadata));
    for (auto& [slot, fragments] : item.writes.fragments)
      gInlineFragments.insert_or_assign(slot, std::move(fragments));
    for (auto& [slot, borders] : item.writes.borders) {
      if (borders) gCollapsedTableBorders.insert_or_assign(slot, std::move(*borders));
      else gCollapsedTableBorders.erase(slot);
    }
    for (const auto& [slot, origin] : item.writes.preciseOrigins) {
      if (origin) setPreciseLayoutOrigin(*origin);
      else if (gBindings[slot].preciseOrigin) dropPreciseLayoutOrigin(slot);
    }
  }
  return true;
}
#endif

// places each hidden root's subtree in the frame yoga gave the root, outer
// roots first since placing them lays out the leaves inner roots sit in, then
// puts the children back
void placeRoots() {
#ifndef PEACH_NO_SWIFT_LAYOUT
  std::vector<int32_t> shapes;
#endif
  while (!gRootTasks.empty()) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (placeColdCardRoots()) continue;
#endif
    std::pop_heap(gRootTasks.begin(), gRootTasks.end(), deeperRootFirst);
    const auto task = gRootTasks.back();
    gRootTasks.pop_back();
    if (task.kind != kRootSwift) {
      placeCssRoot(task);
      continue;
    }
#ifndef PEACH_NO_SWIFT_LAYOUT
    const int32_t slot = task.slot;
    YGNodeRef node = gNodes[slot];
    const auto& children = sourceChildren(slot);
    const float width = YGNodeLayoutGetWidth(node);
    const float height = YGNodeLayoutGetHeight(node);
    bool unboundedHeight = false;
    if (YGNodeStyleGetPositionType(node) != YGPositionTypeAbsolute &&
        facebook::yoga::resolveRef(node)->getLayout().cachedLayout.heightSizingMode ==
            facebook::yoga::SizingMode::MaxContent) {
      for (YGNodeRef owner = YGNodeGetOwner(node); owner; owner = YGNodeGetOwner(owner)) {
        if (YGNodeStyleGetOverflow(owner) == YGOverflowScroll) {
          unboundedHeight = true;
          break;
        }
        // an absolute layer receives the height of its own containing block.
        if (YGNodeStyleGetPositionType(owner) == YGPositionTypeAbsolute) break;
      }
    }
    RootPlacement& placed = gPlaced[slot];
    bool dirty = std::isnan(placed.width);
    const int32_t window = swiftWindowRoot(slot);
    const bool windowRoot = window >= 0;
    const auto [reserved, navBand] =
        peach::one_safe_area::navigationBodyBand(peach_core_scene::sceneSlots().handle(slot));
    const auto insets = windowRoot ? windowRootInsets(node, width, height)
        : peach_swift::Insets{reserved[0], reserved[2], reserved[1], reserved[3]};
    const auto safeBand = windowRoot ? insets
        : peach_swift::Insets{navBand[0], navBand[2], navBand[1], navBand[3]};
    const double keyboardInset = swiftKeyboardInset(slot, height, insets.bottom);
    const SwiftRootInsets nextRoot{insets, safeBand};
    if (windowRoot || nextRoot != SwiftRootInsets{}) {
      auto [previous, inserted] = gSwiftRootInsets.try_emplace(slot, nextRoot);
      dirty = dirty || inserted || previous->second != nextRoot;
      previous->second = nextRoot;
    } else {
      dirty |= gSwiftRootInsets.erase(slot) > 0;
    }
    for (facebook::yoga::Node* child : children) dirty = dirty || child->isDirty();
    if (!dirty && placed.width == width && placed.height == height &&
        placed.unboundedHeight == unboundedHeight && placed.keyboardInset == keyboardInset) continue;
    placed = {.width = width, .height = height, .unboundedHeight = unboundedHeight,
              .keyboardInset = keyboardInset};
    {
      if (peach_swift::hostLaysOutChildren(gSwift.read(slot).kind)) {
        shapes.push_back(slot);
        continue;
      }
      YogaSwiftTree tree;
      const float direction = tree.params(slot)[peach_swift::kRightToLeft];
      tree.rightToLeft = std::isnan(direction) ? peach_layout::rightToLeft(slot) : direction == 1;
      auto rootInsets = windowRoot ? insets : swiftRootInsets(slot);
      // a uikit presentation keeps its size under the keyboard; hosting views in it still see the overlap.
      // a hosting root takes the overlap itself, against its own safe area.
      const bool hosting = gSwift.read(slot).kind == peach_swift::kUIKitHosting;
      const double consumed = !windowRoot && (hosting || ignoresKeyboard(slot)) ? 0 : keyboardInset;
      if (consumed > 0 && !windowRoot) rootInsets.bottom = 0;
      // a navigation page ends above the window's edge, which its scroll view still reaches under the keyboard.
      rootInsets.keyboardBottom = consumed > 0 && !windowRoot ? consumed + insets.bottom : consumed;
      const double availableHeight = height - consumed;
      const peach_swift::Proposal proposal{width, unboundedHeight ? NAN : availableHeight};
      tree.place(slot, YGNodeLayoutGetLeft(node), YGNodeLayoutGetTop(node),
                 {width, height}, {width, unboundedHeight ? NAN : height}, rootInsets, 0,
                 {0, 0, width, height, tree.rightToLeft});
      if (windowRoot) {
        if (window != slot)
          tree.place(window, 0, 0, {width, height}, proposal, rootInsets, 0, {0, 0, width, height, tree.rightToLeft});
        peach_swift::placeWindowRoot(tree, window, {width, height}, rootInsets);
      } else {
        auto bleed = insets;
        auto band = safeBand;
        bleed.keyboardBottom = band.keyboardBottom = keyboardInset - consumed;
        const peach_swift::ContainerScope container(tree, {proposal.width, proposal.height});
        peach_swift::placeChildren(tree, slot, {width, availableHeight}, proposal, rootInsets, bleed, band);
      }
      if (!gSwiftMatches.empty()) placeMatchedChildren(tree, node, slot);
      else if (!gMatchSources.empty()) gMatchSources.erase(slot);
    }
    clearDirtySubtree(children);
#endif
  }
  restoreRoots();
#ifndef PEACH_NO_SWIFT_LAYOUT
  // a shape root lays out what it paints in the frame yoga gave it
  for (const int32_t slot : shapes) {
    YGNodeRef node = gNodes[slot];
    const float left = YGNodeLayoutGetLeft(node), top = YGNodeLayoutGetTop(node);
    const float width = YGNodeLayoutGetWidth(node), height = YGNodeLayoutGetHeight(node);
    // yoga cached the root as the childless leaf it measured
    facebook::yoga::resolveRef(node)->setDirty(true);
    YGNodeCalculateLayout(node, width, height, peach_layout::rightToLeft(slot) ? YGDirectionRTL : YGDirectionLTR);
    writeFrame(node, left, top, width, height);
  }
  if (!gRootTasks.empty()) placeRoots();
#endif
}

bool supportsScopedYoga(bool textOnly) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (!gSwiftNodes.empty()) return false;
#endif
  return (textOnly || (!gCssNodeCount && gBlockRootCount == 0 && gPortals.empty())) &&
      gViewportFixed.empty() && gPreciseLayoutOrigins.empty() &&
      gAlignmentGuides.empty() && gVerticalRows.empty() && gCenteredPlacements.empty() &&
      gAvoidanceOverrides.empty();
}

bool placeTextBlockWithinCachedSize(int32_t slot, facebook::yoga::Node* boundary) {
  using namespace facebook::yoga;
  const auto found = gBlockLeafMetrics.find(slot);
  if (!gNodes[slot] || found == gBlockLeafMetrics.end() || found->second.baseline || found->second.full ||
      !canRetainBlockSize(gNodes[slot])) return false;
  const auto rect = gPlaced[slot];
  if (!std::isfinite(rect.width) || !std::isfinite(rect.height)) return false;
  auto* block = resolveRef(gNodes[slot]);
  for (auto* child = block; child != boundary;) {
    auto* owner = child->getOwner();
    if (!owner || owner->style().alignItems() == Align::Baseline ||
        child->style().alignSelf() == Align::Baseline) return false;
    for (auto* sibling : owner->getChildren())
      if (sibling != child && sibling->style().display() != Display::None && sibling->isDirty()) return false;
    child = owner;
  }
  const auto& children = sourceChildren(slot);
  if (children.empty() || !gInlineEngine || !std::all_of(children.begin(), children.end(),
      [&](const auto* child) { return gInlineEngine->text(slotOf(child)); })) return false;
  const auto containsText = [&] {
    if (block->style().overflow() == Overflow::Hidden) return true;
    return std::all_of(children.begin(), children.end(), [&](const auto* text) {
      const float x = YGNodeLayoutGetLeft(text), y = YGNodeLayoutGetTop(text);
      return x >= 0 && y >= 0 && x + YGNodeLayoutGetWidth(text) <= rect.width &&
          y + YGNodeLayoutGetHeight(text) <= rect.height;
    });
  };
  if (!containsText()) return false;
  for (const auto& probe : found->second.probes) {
    const auto size = blockMeasure(slot, probe.width, probe.widthMode, probe.height, probe.heightMode, probe.widthOnly);
    if (size.width != probe.size.width || size.height != probe.size.height ||
        !gMeasureRequests.empty() || gHostMeasureFailed) return false;
  }
  placeBlock(slot, rect.width, rect.height);
  gPlaced[slot] = rect;
  if (!containsText() || !gMeasureRequests.empty() || gHostMeasureFailed) return false;
  clearDirtySubtree(sourceChildren(slot));
  for (auto* at = block; at != boundary; at = at->getOwner()) at->setDirty(false);
  return true;
}

bool calculateDirtyBoundaries(YGNodeRef root, YGDirection direction) {
  if (gDirtyBoundaries.empty()) return false;
  using namespace facebook::yoga;
  auto* yogaRoot = resolveRef(root);
  bool scoped = !yogaRoot->getOwner() && !yogaRoot->isDirty() &&
      yogaRoot->getLayout().lastOwnerDirection == static_cast<Direction>(direction) && supportsScopedYoga(true);
  struct Boundary {
    Node* node;
    int32_t textBlock;
    bool placedText = false;
  };
  std::vector<Boundary> boundaries;
  for (const auto& [slot, textBlock] : gDirtyBoundaries) {
    auto* boundary = resolveRef(gNodes[slot]);
    auto* at = boundary;
    bool cleanPath = true;
    while (at && at != yogaRoot) {
      at = at->getOwner();
      if (at && (at->isDirty() || gDirtyBoundaries.contains(slotOf(at)))) cleanPath = false;
    }
    if (!at) continue;
    boundaries.push_back({boundary, textBlock});
    scoped = scoped && cleanPath && boundary != yogaRoot && !boundary->isDirty() &&
        (slot == textBlock ? canScopeTextBlock(boundary) : isScopedBoundary(boundary, true));
  }
  if (boundaries.empty()) return false;
  for (const auto& boundary : boundaries) gDirtyBoundaries.erase(slotOf(boundary.node));
  if (scoped) {
    // replay the final yoga proposal and keep parent-owned placement.
    LayoutData data{};
    const auto generation = gCurrentGenerationCount.fetch_add(1, std::memory_order_relaxed) + 1;
    for (auto& pending : boundaries) {
      auto* boundary = pending.node;
      if (pending.textBlock >= 0 && placeTextBlockWithinCachedSize(pending.textBlock, boundary)) {
        pending.placedText = true;
        continue;
      }
      if (slotOf(boundary) == pending.textBlock) {
        scoped = false;
        break;
      }
      const auto& layout = boundary->getLayout();
      const auto proposal = layout.cachedLayout;
      const auto absolute = layout.absoluteProposal;
      const float ownerWidth = layout.layoutOwnerWidth, ownerHeight = layout.layoutOwnerHeight;
      const bool overflow = layout.hadOverflow();
      boundary->setDirty(true);
      if (absolute.valid && absolute.measuresSize) {
        calculateLayoutInternal(boundary, absolute.width, absolute.height, layout.lastOwnerDirection,
            absolute.widthMode, absolute.heightMode, ownerWidth, ownerHeight,
            false, LayoutPassReason::kAbsMeasureChild, data, 1, generation);
        if (layout.measuredDimension(Dimension::Width) != proposal.computedWidth ||
            layout.measuredDimension(Dimension::Height) != proposal.computedHeight) {
          scoped = false;
          break;
        }
      }
      calculateLayoutInternal(boundary, proposal.availableWidth, proposal.availableHeight,
          layout.lastOwnerDirection, proposal.widthSizingMode, proposal.heightSizingMode,
          ownerWidth, ownerHeight, true,
          absolute.valid ? LayoutPassReason::kAbsLayout : LayoutPassReason::kFlexLayout, data, 1, generation);
      boundary->getLayout().absoluteProposal = absolute;
      if (layout.hadOverflow() != overflow || layout.cachedLayout.computedWidth != proposal.computedWidth ||
          layout.cachedLayout.computedHeight != proposal.computedHeight || !gMeasureRequests.empty() ||
          gHostMeasureFailed) {
        scoped = false;
        break;
      }
    }
  }
  for (const auto& pending : boundaries) {
    auto* boundary = pending.node;
    if (scoped) {
      if (pending.placedText) continue;
      const auto origin = boundary->roundedOrigin();
      roundLayoutResultsToPixelGrid(boundary, origin.left, origin.top);
      if (!boundary->roundedOrigin().fixed)
        for (auto* at = boundary->getOwner(); at; at = at->getOwner()) at->roundedOrigin().fixed = false;
      markReadbackPath(boundary);
    } else {
      // a failed scoped pass leaves the boundary dirty, and yoga propagates only from a clean node.
      boundary->setDirty(false);
      boundary->markDirtyAndPropagate();
    }
  }
  return scoped;
}

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
void invalidateColdCardAttempt(YGNodeRef column, YGNodeRef root) {
  for (auto* node = facebook::yoga::resolveRef(column)->getOwner(); node; node = node->getOwner()) {
    const auto slot = slotOf(node);
    node->setDirty(true);
    node->getLayout().generationCount = 0;
    node->setLayoutComputedFlexBasis({});
    node->roundedOrigin().fixed = false;
    gPlaced[slot] = {};
    gBlockCache[slot].reset();
    gBlockLeafMetrics.erase(slot);
    if (node == facebook::yoga::resolveRef(root)) break;
  }
  std::vector<YGNodeRef> pending{column};
  while (!pending.empty()) {
    const auto ref = pending.back();
    pending.pop_back();
    auto* node = facebook::yoga::resolveRef(ref);
    const auto slot = slotOf(node);
    node->resetLayout();
    node->roundedOrigin() = {};
    node->setDirty(true);
    node->setHasNewLayout(true);
    gFlags[slot] |= kForced | kPendingReadback;
    gPlaced[slot] = {};
    gBlockQueued[slot] = false;
    gBlockCache[slot].reset();
    gBlockLeafMetrics.erase(slot);
    gInlineFragments.erase(slot);
    gCollapsedTableBorders.erase(slot);
    gContainedContent.erase(slot);
    gAbsolutePlacements.erase(slot);
    gBlockPlacements.erase(slot);
    gContainingBlockRoots.erase(slot);
    if (auto found = gReplacedSizes.find(slot); found != gReplacedSizes.end())
      found->second.content = {};
    if (gBindings[slot].preciseOrigin) dropPreciseLayoutOrigin(slot);
    if (gInlineEngine) gInlineEngine->retire(slot);
    for (auto* child : node->getChildren()) pending.push_back(child);
  }
}
#endif

void calculateWithRoots(YGNodeRef root, float width, float height, YGDirection direction,
                        bool allowColdCards = true) {
  ++gBlockPass;
  const BlockStyleScope styles;
  syncDirtyFlexTextContainers();
  if (calculateDirtyBoundaries(root, direction)) {
    if (!gRootTasks.empty()) placeRoots();
    if (!gMeasureRequests.empty() || gHostMeasureFailed)
      facebook::yoga::invalidateContentMeasurements();
    return;
  }
  for (size_t index = 0; index < gPreciseLayoutOrigins.size();) {
    const auto& origin = gPreciseLayoutOrigins[index];
    const auto slot = origin.slot;
    const auto node = gNodes[slot];
#ifndef PEACH_NO_SWIFT_LAYOUT
    if (origin.swiftParent >= 0 && YGNodeStyleGetPositionType(node) != YGPositionTypeAbsolute) {
      const auto parent = YGNodeGetOwner(node);
      if (parent && slotOf(parent) == origin.swiftParent) {
        const auto kind = gSwift.read(origin.swiftParent).kind;
        // yoga cannot rewrite children placed by a retained swift layout.
        if (kind != peach_swift::kNone && !peach_swift::hostLaysOutChildren(kind)) {
          ++index;
          continue;
        }
      }
    }
#endif
    auto owner = node;
    while (owner && owner != root) owner = YGNodeGetOwner(owner);
    if (owner) {
      gFlags[slot] |= kForced;
      markReadbackPath(node);
      dropPreciseLayoutOrigin(slot);
    } else {
      ++index;
    }
  }
  hideSwiftRoots(root);
  bool preparedInline = false;
  if (gFreshYogaNodeCount >= kColdInlineMinNodes && gInlineEngine && gInlineEngine->batchesColdLayout()) {
    std::vector<peach_block::ColdInlineBlock> textBlocks;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    gCardColdColumns.clear();
#endif
    collectColdInlineBlocks(root, width, true, direction == YGDirectionRTL, textBlocks,
                            allowColdCards && gFreshYogaNodeCount >= kColdBatchMinNodes);
    if (textBlocks.size() >= kColdInlineMinBlocks) {
      YogaBlockTree tree(false);
      gInlineEngine->prepareColdLayout(tree, textBlocks);
      preparedInline = true;
    }
  }
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  const auto previousCardBatch = std::exchange(gCanMeasureColdCards, !gCardColdColumns.empty());
  const auto previousHostMiss = std::exchange(gColdCardNeedsOwner, false);
  facebook::yoga::setFlexBasisBatch(tryParallelFlexBasis);
  facebook::yoga::setFlexTailBatch(tryParallelFlexTail);
#endif
  YGNodeCalculateLayout(root, width, height, direction);
  if (!gRootTasks.empty()) placeRoots();
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  gCanMeasureColdCards = previousCardBatch;
  const auto rejectedColumn = gColdCardNeedsOwner ? gColdCardBatch->roots.front()->getOwner() : nullptr;
  gColdCardBatch.reset();
  gCardColdColumns.clear();
#endif
  if (preparedInline) gInlineEngine->finishColdLayout();
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  if (std::exchange(gColdCardNeedsOwner, previousHostMiss)) {
    // no speculative geometry has reached readback yet.
    invalidateColdCardAttempt(rejectedColumn, root);
    calculateWithRoots(root, width, height, direction, false);
    return;
  }
#endif
  if (!gMeasureRequests.empty() || gHostMeasureFailed)
    facebook::yoga::invalidateContentMeasurements();
}

// a fieldset lays out its other children in the space below the rendered legend.
// keep the legend in the document tree and out of the flex, grid or block child list.
struct RenderedLegend {
  using Dimension = facebook::yoga::Dimension;
  using Length = facebook::yoga::StyleSizeLength;
  facebook::yoga::Node *field, *legend;
  size_t index;
  float& extra;
  const float top = borderValue(field, peach_block::kTop, false);
  const facebook::yoga::StyleLength border = field->style().border(facebook::yoga::Edge::Top);
  const Length height = field->style().dimension(Dimension::Height);
  const Length minHeight = field->style().minDimension(Dimension::Height);
  const Length maxHeight = field->style().maxDimension(Dimension::Height);
  const Length minWidth = field->style().minDimension(Dimension::Width);

  void reserve(float amount) const {
    using namespace facebook::yoga;
    auto& style = field->style();
    style.setBorder(Edge::Top, amount > 0 ? StyleLength::points(top + amount) : border);
    if (style.boxSizing() != BoxSizing::ContentBox) return;
    const auto remaining = [amount](Length size) {
      return Length::points(std::max(0.0f, size.value().unwrap() - amount));
    };
    if (height.isPoints()) style.setDimension(Dimension::Height, remaining(height));
    if (minHeight.isPoints()) style.setMinDimension(Dimension::Height, remaining(minHeight));
    if (maxHeight.isPoints()) style.setMaxDimension(Dimension::Height, remaining(maxHeight));
  }

  bool place(YogaBlockTree& tree) const {
    using namespace peach_block;
    using peach_grid::SizeKind;
    double inset[4];
    blockInsets(field, inset);
    const double edges = inset[kLeft] + inset[kRight];
    const double width = std::max(0.0, YGNodeLayoutGetWidth(field) - edges);
    const int slot = slotOf(legend);
    const auto& style = tree.style(slot);
    const auto margin = [&](int side) {
      const double value = style.margin[side].resolve(width);
      return std::isfinite(value) ? value : 0;
    };
    const double room = std::max(0.0, width - margin(kLeft) - margin(kRight));
    const Size containing{width, NAN};
    const auto size = tree.measure(slot, {{{SizeKind::FitContent, room}, {SizeKind::MaxContent}}},
                                   containing, nullptr, false);
    const bool autoLeft = style.margin[kLeft].unit == kAuto;
    const bool autoRight = style.margin[kRight].unit == kAuto;
    const double free = room - size.width;
    const bool rtl = tree.rightToLeft(slotOf(field));
    double dx = 0, dy = 0;
    relativeOffset(style, width, NAN, rtl, dx, dy);
    double x = inset[kLeft] + margin(kLeft) + dx;
    if (free > 0 && (autoLeft || autoRight)) {
      if (autoLeft) x += autoRight ? free / 2 : free;
    } else if (rtl) x += free;
    const double y = std::max(0.0, (top - size.height) / 2) + dy;
    tree.place(slot, {{{SizeKind::Exact, size.width}, {SizeKind::Exact, size.height}}}, containing, x, y, nullptr);
    legend->setDirty(false);

    const float next = std::max(0.0, size.height + margin(kBottom) - top);
    bool wider = false;
    if (free < 0 && minWidth.isMinContent()) {
      const auto minimum = tree.measure(slot, {{{SizeKind::MinContent}, {SizeKind::MaxContent}}},
                                        {NAN, NAN}, nullptr, true);
      if (minimum.width > room) {
        const double required = minimum.width + margin(kLeft) + margin(kRight);
        const bool content = field->style().boxSizing() == facebook::yoga::BoxSizing::ContentBox;
        field->style().setMinDimension(Dimension::Width, Length::points(required + (content ? 0 : edges)));
        wider = true;
      }
    }
    if (!wider && extra == next) return false;
    reserve(extra = next);
    field->markDirtyAndPropagate();
    return true;
  }
};

void calculateWithFieldsets(YGNodeRef root, float width, float height, YGDirection direction) {
  if (gFieldsets.empty() || gLegends.empty()) return calculateWithRoots(root, width, height, direction);
  using namespace facebook::yoga;
  std::vector<RenderedLegend> legends;
  for (auto& [slot, extra] : gFieldsets) {
    if (!peach_layout::holdsNode(slot)) continue;
    auto* field = resolveRef(gNodes[slot]);
    auto* ancestor = field;
    while (ancestor && ancestor != root && ancestor->style().display() != Display::None)
      ancestor = ancestor->getOwner();
    if (ancestor != root || field->style().display() != Display::Flex) continue;
    for (size_t i = 0; i < field->getChildCount(); ++i) {
      auto* child = field->getChild(i);
      const int item = slotOf(child);
      if (!gLegends.contains(item) || child->style().display() != Display::Flex ||
          child->style().positionType() == PositionType::Absolute || (gFlowFlags[item] & kFloatSideMask)) continue;
      auto& entry = legends.emplace_back(field, child, i, extra);
      field->removeChild(i);
      entry.reserve(extra);
      break;
    }
  }
  calculateWithRoots(root, width, height, direction);
  if (legends.empty()) return;
  bool changed = false;
  YogaBlockTree tree(true);
  for (const auto& entry : legends) changed |= entry.place(tree);
  if (!gRootTasks.empty()) placeRoots();
  if (changed) calculateWithRoots(root, width, height, direction);
  for (const auto& entry : legends) {
    entry.reserve(0);
    entry.field->style().setMinDimension(Dimension::Width, entry.minWidth);
    entry.field->setLayoutBorder(entry.top, PhysicalEdge::Top);
    entry.field->insertChild(entry.legend, entry.index);
  }
}

}  // namespace

namespace peach_layout {
bool windowDeviceChanged(const peach_device& previous, const peach_device& next) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (previous.width == next.width && previous.height == next.height &&
      previous.safe_top == next.safe_top && previous.safe_left == next.safe_left &&
      previous.safe_bottom == next.safe_bottom && previous.safe_right == next.safe_right) return false;
  for (const auto& [slot, insets] : gSwiftRootInsets)
    facebook::yoga::resolveRef(gNodes[slot])->markDirtyAndPropagate();
  return !gSwiftRootInsets.empty();
#else
  return false;
#endif
}

void forceReadbackTrees(const std::unordered_set<int32_t>& roots) {
  for (const int32_t slot : roots)
    forceSubtree(gNodes[slot], &roots);
}

bool hasInlineAttachments(int32_t slot) {
  return (peach_scene_text_children(slot) & 2) != 0;
}

bool hasAuthoredMeasureText(int32_t slot) {
  using namespace peach_paint;
  auto* table = peach_core_txn::sceneNodeTable();
  const auto* record = table ? table->record(table->handle(slot)) : nullptr;
  if (!record) return false;
  if (nodeFacts(slot).kind != paintField("text"))
    return record->children.empty() && (peach_scene::textSize(slot) != 0 ||
        ((nodeFacts(slot).flags & kNodeTextInput) &&
         peach_core_scene::sceneDevice().personality == PEACH_PERSONALITY_IOS &&
         table->placeholderChild(slot) < 0));
  if (!peach_core_scene::collectedSceneText(slot).empty()) return true;
  const int parent = table->resolve(record->parent);
  return parent >= 0 && (nodeProps(parent).get("_isTextInput").truthy() ||
                         nodeProps(parent).get("__onChangeText").truthy());
}

bool hasMeasureContent(int32_t slot, bool ios) {
  using namespace peach_paint;
  if (hasAuthoredMeasureText(slot)) return true;
  if (nodeFacts(slot).kind != paintField("text")) return false;
  return hasInlineAttachments(slot) || (ios &&
       (!peach_style_store::layoutStyleFlag(slot, paintField("_uikitLabel")) ||
         peach_style_store::layoutStyleFlag(slot, paintField("_swiftUIText"))));
}

void retireCenteredPlacement(int slot) {
  if (!gCenteredPlacements.empty()) gCenteredPlacements.erase(slot);
}

bool hasAnyCenteredPlacement() { return !gCenteredPlacements.empty(); }

const peach_scene_centered_record* centeredPlacement(int slot) {
  const auto* centered = centeredAt(slot);
  return centered ? &centered->inputs : nullptr;
}

void snapshotCenteredPlacements(peach_core_scene::SnapshotWriter& out) {
  out.value(static_cast<uint32_t>(gCenteredPlacements.size()));
  for (const auto& [slot, center] : gCenteredPlacements) {
    out.value(slot);
    out.value(center);
  }
}

void restoreCenteredPlacements(peach_core_scene::SnapshotReader& in) {
  gCenteredPlacements.clear();
  for (uint32_t i = 0, n = in.value<uint32_t>(); i < n; ++i) {
    const auto slot = in.value<int32_t>();
    gCenteredPlacements.emplace(slot, in.value<CenteredPlacement>());
  }
}

void setNaturalHeightRoot(int32_t slot) {
  facebook::yoga::setNaturalHeightRoot(
      slot >= 0 ? facebook::yoga::resolveRef(gNodes[slot]) : nullptr);
}

const std::function<float(float)>* cssLengthCalculation(int32_t slot, float key) {
  if (const auto at = gCssLengthCalculations.find(slot); at != gCssLengthCalculations.end())
    for (const auto& [field, calculation] : *at->second)
      if (field == key) return &calculation;
  return nullptr;
}

void takeCssStickyInsets(float* offsets, uint8_t* units) {
  constexpr YGEdge edges[] = {YGEdgeLeft, YGEdgeTop, YGEdgeRight, YGEdgeBottom};
  for (int side = 0; side < 4; ++side) {
    const int edge = kPosition + edges[side];
    units[side] = gRecord.units[edge];
    offsets[side] = units[side] == kUnitPoint || units[side] == kUnitPercent || units[side] == YGUnitCalculated
        ? gRecord.values[edge] : NAN;
  }
  std::fill_n(gRecord.units + kPosition, YGEdgeAll + 1, kUnitUndefined);
}

void setCssScrollAxes(int32_t slot, int8_t axes) {
  using namespace facebook::yoga;
  if (static_cast<size_t>(slot) >= gCssScrollAxes.size()) {
    if (axes < 0) return;
    if (gCssScrollAxes.empty()) setScrollAxisPolicy([](const Node& node, FlexDirection axis) {
      const int32_t slot = static_cast<int32_t>(reinterpret_cast<intptr_t>(node.getContext()));
      if (static_cast<size_t>(slot) < gCssScrollAxes.size() && gCssScrollAxes[slot] >= 0)
        return (gCssScrollAxes[slot] & (isRow(axis) ? 1 : 2)) != 0;
      return node.style().overflow() != Overflow::Visible;
    });
    gCssScrollAxes.resize(slot + 1, -1);
  }
  if (gCssScrollAxes[slot] == axes) return;
  gCssScrollAxes[slot] = axes;
  resolveRef(gNodes[slot])->markDirtyAndPropagate();
}

static double cssEdgeLength(YGValue value, double containingWidth) {
  if (value.unit == YGUnitPoint) return value.value;
  return value.unit == YGUnitPercent ? value.value * containingWidth * 0.01 : 0;
}

void cssTrailingPadding(int32_t slot, double* padding) {
  const auto node = gNodes[slot];
  const auto rtl = rightToLeft(slot);
  const auto right = edgeValue(YGNodeStyleGetPadding, node, peach_block::kRight, rtl);
  const auto bottom = edgeValue(YGNodeStyleGetPadding, node, peach_block::kBottom, rtl);
  const auto owner = right.unit == YGUnitPercent || bottom.unit == YGUnitPercent ? YGNodeGetOwner(node) : nullptr;
  const double inlineSize = owner ? YGNodeLayoutGetWidth(owner) -
      YGNodeLayoutGetPadding(owner, YGEdgeLeft) - YGNodeLayoutGetPadding(owner, YGEdgeRight) -
      YGNodeLayoutGetBorder(owner, YGEdgeLeft) - YGNodeLayoutGetBorder(owner, YGEdgeRight) : 0;
  padding[0] = cssEdgeLength(right, inlineSize);
  padding[1] = cssEdgeLength(bottom, inlineSize);
}

double cssEndMargin(int32_t slot, double containingWidth, bool horizontal) {
  const auto side = horizontal ? peach_block::kRight : peach_block::kBottom;
  return cssEdgeLength(edgeValue(YGNodeStyleGetMargin, gNodes[slot], side, rightToLeft(slot)), containingWidth);
}

int32_t fixedContainingBlock(int32_t slot) {
  for (YGNodeRef at = YGNodeGetOwner(gNodes[slot]); at; at = YGNodeGetOwner(at))
    if (formsFixedContainingBlock(slotOf(at)))
      return slotOf(at);
  return -1;
}

bool usesCssLayout(int32_t slot) {
  return holdsNode(slot) && (gFlags[slot] & kCssLayout);
}

bool setOutsideMarker(int32_t slot, bool outside) {
  const bool changed = outside ? gOutsideMarkers.insert(slot).second : gOutsideMarkers.erase(slot) != 0;
  if (changed) inlineContentChanged(slot);
  return changed;
}

bool setInlineStaticPosition(int32_t slot, bool enabled) {
  if (enabled == bool(gFlowFlags[slot] & kInlineStaticPosition)) return false;
  gFlowFlags[slot] ^= kInlineStaticPosition;
  inlineContentChanged(slot);
  return true;
}

void setSingleLinePlaceholder(int32_t slot) {
  gSingleLinePlaceholders.insert(slot);
}

void setFieldsetPart(int32_t slot, bool legend) {
  if (legend) gLegends.insert(slot);
  else gFieldsets.try_emplace(slot);
}

bool setCentersContent(int32_t slot, bool centers) {
  const bool changed = centers ? gCenteredContents.insert(slot).second : gCenteredContents.erase(slot) != 0;
  if (changed) inlineContentChanged(slot);
  return changed;
}

bool setUnseenContent(int32_t slot, bool unseen) {
  const bool changed = unseen ? gUnseenContents.insert(slot).second : gUnseenContents.erase(slot) != 0;
  if (changed) inlineContentChanged(slot);
  return changed;
}

InlineTransformChildren inlineTransformChildren(int32_t slot) {
  if (YGNodeStyleGetDisplay(gNodes[slot]) == YGDisplayContents)
    return InlineTransformChildren::Contents;
  if (isCssFlexContainer(slot) || gridDisplay(gBlock[slot]))
    return InlineTransformChildren::FlexOrGrid;
  return InlineTransformChildren::Ordinary;
}

bool acceptsTransform(int32_t slot) {
  if (!usesCssLayout(slot)) return true;
  const auto node = gNodes[slot];
  const auto display = YGNodeStyleGetDisplay(node);
  const auto role = tableRole(gBlock[slot]);
  if (display == YGDisplayNone || display == YGDisplayContents ||
      role == peach_block::kColumn || role == peach_block::kColumnGroup) return false;
  if (gBlock[slot] != kDisplayInline || gReplacedSizes.contains(slot) ||
      YGNodeStyleGetPositionType(node) == YGPositionTypeAbsolute || (gFlowFlags[slot] & kFloatSideMask)) return true;
  for (auto owner = YGNodeGetOwner(node); owner; owner = YGNodeGetOwner(owner)) {
    const auto children = inlineTransformChildren(slotOf(owner));
    if (children != InlineTransformChildren::Contents)
      return children == InlineTransformChildren::FlexOrGrid;
  }
  return false;
}

bool paintsAboveInFlow(int32_t slot, double opacity) {
  if (!holdsNode(slot)) return false;
  YGNodeRef node = gNodes[slot];
  const bool positioned = YGNodeStyleGetPositionType(node) != YGPositionTypeStatic;
  // in a css box a native view is the positioned box one's View is on the web
  if (!usesCssLayout(slot)) {
    const YGNodeRef owner = YGNodeGetOwner(node);
    return positioned && owner && usesCssLayout(slotOf(owner));
  }
  return opacity < 1 || positioned || formsFixedContainingBlock(slot);
}

bool formsFixedContainingBlock(int32_t slot) {
  if (!holdsNode(slot)) return false;
  const auto node = gNodes[slot];
  return YGNodeStyleGetDisplay(node) != YGDisplayContents &&
      YGNodeGetAlwaysFormsContainingBlock(node);
}

bool isCssFlexContainer(int32_t slot) {
  return usesCssLayout(slot) && !gBlock[slot] && YGNodeStyleGetDisplay(gNodes[slot]) == YGDisplayFlex;
}

int32_t flexItemOrder(int32_t slot) {
  const auto* item = peach_grid::styles(slot).item;
  return item && item->order && holdsNode(slot) &&
      YGNodeStyleGetPositionType(gNodes[slot]) != YGPositionTypeAbsolute ? item->order : 0;
}

bool setFixedContainingBlock(int32_t slot, bool establishes) {
  if (!holdsNode(slot)) return false;
  YGNodeRef node = gNodes[slot];
  const bool contains = establishes && usesCssLayout(slot) &&
      YGNodeStyleGetDisplay(node) != YGDisplayContents;
  if (YGNodeGetAlwaysFormsContainingBlock(node) == contains) return false;
  YGNodeSetAlwaysFormsContainingBlock(node, contains);
  facebook::yoga::resolveRef(node)->markDirtyAndPropagate();
  return true;
}

static void setReplacedMeasure(YGNodeRef node, bool css) {
  facebook::yoga::setNaturalRatioPolicy([](const facebook::yoga::Node& node) {
    const auto found = gReplacedSizes.find(slotOf(&node));
    return found != gReplacedSizes.end() && found->second.intrinsic().ratio > 0;
  });
  YGNodeSetMeasureFunc(node, css ? measureReplaced : nullptr);
  YGNodeSetMinContentMeasureFunc(node, css ? measureReplacedMin : nullptr);
  YGNodeSetNodeType(node, YGNodeTypeDefault);
}

void setCssLayout(int32_t slot, bool css) {
  if (!holdsNode(slot) || css == ((gFlags[slot] & kCssLayout) != 0)) return;
  gFlags[slot] ^= kCssLayout;
  if (css) ++gCssNodeCount;
  else --gCssNodeCount;
  YGNodeRef node = gNodes[slot];
  YGNodeSetConfig(node, configFor(css || gBlock[slot] ? 64 : gBindings[slot].scale, css));
  if (gReplacedSizes.contains(slot)) setReplacedMeasure(node, css);
  if (gLayoutRoots[slot].block) updateBlockDelegate(slot);
  markFlexTextContainerDirty(slot);
}

void setSizeContainment(int32_t slot, uint8_t axes) {
  if (!peach_layout::holdsNode(slot)) return;
  facebook::yoga::resolveRef(gNodes[slot])->setSizeContainment(axes);
  if (!axes) gContainedContent.erase(slot);
}

void setIntrinsicSize(int32_t slot, float width, float height) {
  if (!peach_layout::holdsNode(slot)) return;
  facebook::yoga::resolveRef(gNodes[slot])->setIntrinsicSize(width, height);
  inlineContentChanged(slot);
}

bool containedContentSize(int32_t slot, double out[2]) {
  if (!holdsNode(slot)) return false;
  const auto node = gNodes[slot];
  if (!facebook::yoga::resolveRef(node)->sizeContainment() || gBlock[slot] == kDisplayInline ||
      YGNodeStyleGetDisplay(node) == YGDisplayContents)
    return false;
  for (auto owner = node; owner; owner = YGNodeGetOwner(owner))
    if (YGNodeStyleGetDisplay(owner) == YGDisplayNone) return false;
  if (inBlockFlow(slot)) {
    const auto found = gContainedContent.find(slot);
    if (found == gContainedContent.end()) return false;
    out[0] = std::max(0.0, found->second.width);
    out[1] = std::max(0.0, found->second.height);
  } else {
    double inset[4];
    contentInsets(slot, inset, nullptr);
    out[0] = std::max(0.0, YGNodeLayoutGetWidth(node) - inset[1] - inset[3]);
    out[1] = std::max(0.0, YGNodeLayoutGetHeight(node) - inset[0] - inset[2]);
  }
  return true;
}

bool measureDetached(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "measure detached");
  if (!node || !YGNodeIsDirty(node)) return false;
  calculateWithFieldsets(node, YGUndefined, YGUndefined, YGDirectionLTR);
  return true;
}

void layoutSize(int32_t slot, double* size) {
  YGNodeRef node = gNodes[slot];
  const bool visible = YGNodeStyleGetDisplay(node) != YGDisplayNone;
  size[0] = visible ? YGNodeLayoutGetWidth(node) : 0;
  size[1] = visible ? YGNodeLayoutGetHeight(node) : 0;
}

double listRowExtent(int32_t slot, bool horizontal, double placedExtent) {
  if (!holdsNode(slot) || (gFlags[slot] & kCssLayout)) return placedExtent;
  const auto& box = facebook::yoga::resolveRef(gNodes[slot])->getLayout().cachedLayout;
  const float measured = horizontal ? box.computedWidth : box.computedHeight;
  // yoga rounds the placed extent from both edges, so it depends on the row's origin.
  return measured >= 0 ? measured : placedExtent;
}

void placeListRowExactly(int32_t slot) {
  if (!holdsNode(slot) || gBindings[slot].scale == 64) return;
  gBindings[slot].scale = 64;
  if (!(gFlags[slot] & kCssLayout) && !gBlock[slot]) YGNodeSetConfig(gNodes[slot], configFor(64));
}

bool placeDetached(int32_t slot, double x, double y, bool restore) {
  YGNodeRef node = gNodes[slot];
  ::writeFrame(node, x, y, YGNodeLayoutGetWidth(node), YGNodeLayoutGetHeight(node));
  if (restore) gFlags[slot] |= kForced | kPendingReadback;
  return (gFlags[slot] & kPendingReadback) || YGNodeGetHasNewLayout(node);
}

bool rightToLeft(int32_t slot) {
  for (YGNodeRef node = gNodes[slot]; node; node = YGNodeGetOwner(node)) {
    const auto direction = YGNodeStyleGetDirection(node);
    if (direction != YGDirectionInherit) return direction == YGDirectionRTL;
  }
  return false;
}

bool setReplacedSize(int32_t slot, double width, double height) {
  if (!holdsNode(slot)) return false;
  const auto found = gReplacedSizes.find(slot);
  if (found != gReplacedSizes.end() && found->second.size.width == width &&
      found->second.size.height == height) return false;
  gReplacedSizes[slot].size = {width, height};
  if (gLayoutRoots[slot].block) updateBlockDelegate(slot);
  // a box whose authored width and height are both lengths is sized without its content
  if (YGNodeStyleGetWidth(gNodes[slot]).unit == YGUnitPoint &&
      YGNodeStyleGetHeight(gNodes[slot]).unit == YGUnitPoint) return false;
  inlineContentChanged(slot);
  return (gFlags[slot] & kCssLayout) || inBlockFlow(slot);
}

#ifndef PEACH_NO_CSS_CASCADE
void applyCssLengthCalculations(int32_t slot, std::span<const peach_style_entry> entries) {
  using namespace peach::css;
  using namespace peach_style_store;
  auto found = gCssLengthCalculations.find(slot);
  facebook::yoga::LengthCalculations next;
  if (found != gCssLengthCalculations.end()) next = *found->second;
  bool changed = false;
  for (size_t i = 0; i < entries.size();) {
    const auto& entry = entries[i];
    i += styleSpan<false>(&entry, entries.size() - i);
    if (next.empty() && entry.unit != PEACH_STYLE_NUMBERS) continue;
    const auto key = peach_core_style::layoutKey(entry.field);
    if (key == peach_core_style::kLayoutKeyCount) continue;
    changed |= std::erase_if(next, [key](const auto& item) { return item.first == key; }) != 0;
    if (entry.unit != PEACH_STYLE_NUMBERS) continue;
    const auto* data = styleNumbers(entry);
    const size_t count = static_cast<size_t>(entry.value[0]);
    std::vector<MathInstruction> program;
    program.reserve(count / 3);
    for (size_t at = 0; at + 2 < count; at += 3)
      program.push_back({static_cast<MathOp>(data[at]), static_cast<MathUnit>(data[at + 1]), data[at + 2]});
    next.emplace_back(key, [math = MathValue{std::move(program)},
                            nonnegative = entry.value[1] != 0](float basis) {
      if (!std::isfinite(basis)) return static_cast<float>(NAN);
      uint32_t dependencies = 0;
      const auto result = evaluateMath(math, {}, dependencies, basis);
      if (!result) return static_cast<float>(NAN);
      return static_cast<float>(nonnegative ? std::max(0.0, result->value) : result->value);
    });
    changed = true;
  }
  if (!changed) return;
  if (next.empty()) gCssLengthCalculations.erase(slot);
  else gCssLengthCalculations.insert_or_assign(slot,
      std::make_shared<const facebook::yoga::LengthCalculations>(std::move(next)));
}
#endif

void retireCssLengthCalculations(int32_t slot) {
  if (!gCssLengthCalculations.empty()) gCssLengthCalculations.erase(slot);
}

// a live element can lose and regain its yoga node without a new style pass.
void retireCssElement(int32_t slot) {
  retireCssLengthCalculations(slot);
  gOutsideMarkers.erase(slot);
  gSingleLinePlaceholders.erase(slot);
  gCenteredContents.erase(slot);
  gUnseenContents.erase(slot);
  gLegends.erase(slot);
  gFieldsets.erase(slot);
}

void setTableStyle(int32_t slot, TableProperty property, double first, double second) {
  auto& stored = gTableStyles[slot];
  auto updated = stored;
  switch (property) {
    case TableProperty::Layout: updated.fixed = first != 0; break;
    case TableProperty::Border: updated.collapse = first != 0; break;
    case TableProperty::Spacing:
      updated.columnSpacing = first;
      updated.rowSpacing = second;
      break;
    case TableProperty::CaptionSide: updated.captionBottom = first != 0; break;
    case TableProperty::Span:
      updated.columns = first;
      updated.rows = second;
      break;
    case TableProperty::HiddenBorders: updated.hiddenBorders = first; break;
  }
  if (stored == updated) return;
  stored = updated;
  if (!updated.collapse) gCollapsedTableBorders.erase(slot);
  inlineContentChanged(slot);
}

bool setFloatShape(int32_t slot, std::string_view text) {
  // without inline layout no line box wraps a float area
  if constexpr (!peach_block::kInlineLayout) return true;
  std::optional<peach_block::FloatShape> shape;
  if (!text.empty() && !(shape = peach_block::parseFloatShape(text))) return false;
  auto& stored = gFloatShapes[slot];
  if (stored.shape == shape) return true;
  stored.shape = std::move(shape);
  if (!stored.shape && stored.margin.value == 0) gFloatShapes.erase(slot);
  inlineContentChanged(slot);
  return true;
}

size_t initialLetterTextStart(int32_t slot) {
  if (gInitialLetterTextStarts.empty()) return 0;
  const auto found = gInitialLetterTextStarts.find(slot);
  return found == gInitialLetterTextStarts.end() ? 0 : found->second;
}

bool setInitialLetterTextStart(int32_t slot, size_t start) {
  if (initialLetterTextStart(slot) == start) return false;
  if (start) gInitialLetterTextStarts.insert_or_assign(slot, start);
  else gInitialLetterTextStarts.erase(slot);
  inlineContentChanged(slot);
  return true;
}

void setInitialLetter(int32_t slot, const peach_block::InitialLetter& initial) {
  if (initial.size == 0) {
    if (gInitialLetters.erase(slot)) inlineContentChanged(slot);
  } else {
    auto& stored = gInitialLetters[slot];
    if (stored == initial) return;
    stored = initial;
    inlineContentChanged(slot);
  }
}

void setShapeMargin(int32_t slot, uint8_t unit, float value) {
  auto& stored = gFloatShapes[slot];
  if (stored.margin.unit == unit && stored.margin.value == value) return;
  stored.margin = {value, unit};
  if (!stored.shape && value == 0) gFloatShapes.erase(slot);
  inlineContentChanged(slot);
}

void borderRadiusChanged(int32_t slot) {
  if (gFloatShapes.empty()) return;
  const auto found = gFloatShapes.find(slot);
  if (found != gFloatShapes.end() && found->second.shape && found->second.shape->type == 'b') inlineContentChanged(slot);
}

const std::vector<peach_block::CollapsedBorder>* collapsedTableBorders(int32_t slot) {
  if (gCollapsedTableBorders.empty()) return nullptr;
  const auto found = gCollapsedTableBorders.find(slot);
  return found == gCollapsedTableBorders.end() ? nullptr : &found->second;
}

bool collapsesTableBorder(int32_t slot) {
  if (gCollapsedTableBorders.empty() || !holdsNode(slot)) return false;
  const auto role = tableRole(gBlock[slot]);
  if (role == peach_block::kNotTable || role == peach_block::kCaption) return false;
  for (auto* node = gNodes[slot]; node; node = YGNodeGetParent(node)) {
    const auto ancestor = slotOf(node);
    const auto table = tableRole(gBlock[ancestor]);
    if (table == peach_block::kTable || table == peach_block::kInlineTable) {
      return gCollapsedTableBorders.contains(ancestor);
    }
    if (table == peach_block::kCaption ||
        (table == peach_block::kNotTable && YGNodeStyleGetDisplay(node) != YGDisplayContents)) break;
  }
  return false;
}

void setReplacedDefaults(int32_t slot, double width, double height, double ratio) {
  auto found = gReplacedSizes.find(slot);
  if (found == gReplacedSizes.end()) {
    if (!holdsNode(slot) || (!width && !height && !ratio)) return;
    found = gReplacedSizes.try_emplace(slot).first;
    if (gLayoutRoots[slot].block) updateBlockDelegate(slot);
    if (usesCssLayout(slot)) setReplacedMeasure(gNodes[slot], true);
  }
  auto& defaults = found->second.defaults;
  if (defaults.size.width == width && defaults.size.height == height && defaults.ratio == ratio) return;
  defaults = {{width, height}, ratio};
  inlineContentChanged(slot);
}

void setReplacedFallbackRatio(int32_t slot, double ratio) {
  const auto found = gReplacedSizes.find(slot);
  if (found == gReplacedSizes.end() || found->second.fallbackRatio == ratio) return;
  found->second.fallbackRatio = ratio;
  inlineContentChanged(slot);
}

const peach_block::InlineRect* replacedContent(int32_t slot) {
  const auto found = gReplacedSizes.find(slot);
  if (found == gReplacedSizes.end()) return nullptr;
  auto& content = found->second.content;
  if (inBlockFlow(slot)) return std::isnan(content.width) ? nullptr : &content;
  if (!usesCssLayout(slot)) return nullptr;
  const auto node = gNodes[slot];
  double edges[4];
  blockInsets(node, edges);
  content = {edges[peach_block::kLeft], edges[peach_block::kTop],
      YGNodeLayoutGetWidth(node) - edges[peach_block::kLeft] - edges[peach_block::kRight],
      YGNodeLayoutGetHeight(node) - edges[peach_block::kTop] - edges[peach_block::kBottom]};
  return &content;
}

void setInlineEngine(peach_block::InlineEngine* engine) {
  if (gInlineEngine == engine) return;
  gInlineEngine = engine;
  gAbsolutePlacements.clear();
  gBlockPlacements.clear();
  for (auto& [slot, placed] : gInlineFragments) placed.inkRevision = 0;
}

bool inlineBoxPainted(int32_t slot) {
  if constexpr (!peach_block::kInlineLayout) return false;
  if (!gInlineEngine || !holdsNode(slot) || gBlock[slot] != kDisplayInline) return false;
  using namespace peach_scene;
  const int32_t bits = scene_integers[slot * kI32Stride + kPaintBits];
  return (bits & (kPaintGradient | kPaintShadow | kPaintOutline)) ||
      ((bits & kPaintFill) && scene_floats[slot * kF32Stride + kFill + 3] > 0);
}

const std::vector<peach_block::InlineRect>* inlineFragments(int32_t slot) {
  if (!gInlineEngine || !inBlockFlow(slot) ||
      (gBlock[slot] != kDisplayInline && !gInlineEngine->text(slot))) return nullptr;
  const auto found = gInlineFragments.find(slot);
  return found == gInlineFragments.end() ? nullptr : &found->second.rects;
}

bool stopsTextDecoration(int32_t slot) {
  if (!holdsNode(slot)) return false;
  return gBlock[slot] == kDisplayInlineBlock || gBlock[slot] == peach_grid::kDisplayInlineGrid ||
      (gFlags[slot] & (kInlineFlex | kFixedPosition)) || (gFlowFlags[slot] & kFloatSideMask) ||
      YGNodeStyleGetPositionType(gNodes[slot]) == YGPositionTypeAbsolute;
}

bool inBlockFlow(int32_t slot) {
  if (slot < 0 || slot >= static_cast<int32_t>(gNodes.size()) || !gNodes[slot]) return false;
  const auto* owner = blockFlowOwner(gNodes[slot]);
  if (!owner) return false;
  const int32_t ownerSlot = slotOf(owner);
  return gBlock[ownerSlot] ||
      (gInlineEngine && gInlineEngine->text(slot) && isCssFlexContainer(ownerSlot));
}

bool inlineElided(int32_t slot) {
  return holdsNode(slot) && (gFlowFlags[slot] & kInlineElided) &&
      !(gFlowFlags[slot] & kFloatSideMask) && inBlockFlow(slot) &&
      YGNodeStyleGetPositionType(gNodes[slot]) != YGPositionTypeAbsolute;
}

bool establishesBlockFlow(int32_t slot) { return holdsNode(slot) && gBlock[slot]; }

bool blockLevel(int32_t slot) {
  if (!holdsNode(slot)) return false;
  // a flex or grid item is blockified, whatever its own display
  if (const YGNodeRef owner = YGNodeGetOwner(gNodes[slot])) {
    const int32_t parent = slotOf(owner);
    if (parent >= 0 && (isCssFlexContainer(parent) || (holdsNode(parent) && gridDisplay(gBlock[parent]))))
      return true;
  }
  const uint8_t block = gBlock[slot];
  return block && block != kDisplayInline && block != kDisplayInlineBlock &&
      block != peach_grid::kDisplayInlineGrid && tableRole(block) != peach_block::kInlineTable;
}

bool inlineLevel(int32_t slot) { return holdsNode(slot) && gBlock[slot] && !blockLevel(slot); }

void inlineContentChanged(int32_t slot, bool textOnly) {
  if (slot >= 0 && slot < static_cast<int32_t>(gNodes.size()) && gNodes[slot]) {
    gInlineRevisions[slot] = ++gNextInlineRevision;
    auto* node = facebook::yoga::resolveRef(gNodes[slot]);
    if (gInlineEngine && gInlineEngine->text(slot)) {
      if (const auto* owner = blockFlowOwner(gNodes[slot]); owner && isCssFlexContainer(slotOf(owner)))
        pushDirtyFlexTextContainer(slotOf(owner));
    } else if (isCssFlexContainer(slot)) {
      pushDirtyFlexTextContainer(slot);
    }
    if (textOnly) mutateInsideBoundary(node, [&] { node->markDirtyAndPropagate(); }, false, true);
    else node->markDirtyAndPropagate();
  }
}

uint64_t inlineContentRevision(int32_t slot) { return gInlineRevisions[slot]; }

bool holdsAnimatedStyle(int sceneSlot, int tag) {
  return sceneSlot >= 0 && sceneSlot < static_cast<int>(gNodes.size()) && gNodes[sceneSlot] &&
      gBindings[sceneSlot].tag == tag;
}

bool writeAnimatedStyle(int sceneSlot, int tag, const int32_t* pairs, int count,
                        const double* values) {
  if (!holdsAnimatedStyle(sceneSlot, tag)) return false;
  YGNodeRef node = gNodes[sceneSlot];
  bool changed = false;
  for (int at = 0; at < count; at++) {
    const int key = pairs[2 * at];
    const double value = values[pairs[2 * at + 1]];
    if (!std::isfinite(value)) continue;
    // the same float the javascript record holds for a number; yoga's setters
    // dirty the node and its owners
    const float next = static_cast<float>(value);
    YGValue current;
    switch (key) {
      case kAnimatedWidth: current = YGNodeStyleGetWidth(node); break;
      case kAnimatedHeight: current = YGNodeStyleGetHeight(node); break;
      case kAnimatedMinWidth: current = YGNodeStyleGetMinWidth(node); break;
      case kAnimatedMaxWidth: current = YGNodeStyleGetMaxWidth(node); break;
      case kAnimatedMinHeight: current = YGNodeStyleGetMinHeight(node); break;
      case kAnimatedMaxHeight: current = YGNodeStyleGetMaxHeight(node); break;
      case kAnimatedLeft: current = YGNodeStyleGetPosition(node, YGEdgeLeft); break;
      case kAnimatedTop: current = YGNodeStyleGetPosition(node, YGEdgeTop); break;
      case kAnimatedRight: current = YGNodeStyleGetPosition(node, YGEdgeRight); break;
      case kAnimatedBottom: current = YGNodeStyleGetPosition(node, YGEdgeBottom); break;
      case kAnimatedMarginLeft: current = YGNodeStyleGetMargin(node, YGEdgeLeft); break;
      default: peach_fatal("an animated layout style key without a yoga setter");
    }
    if (current.unit == YGUnitPoint && current.value == next) continue;
    switch (key) {
      case kAnimatedWidth: YGNodeStyleSetWidth(node, next); break;
      case kAnimatedHeight: YGNodeStyleSetHeight(node, next); break;
      case kAnimatedMinWidth: YGNodeStyleSetMinWidth(node, next); break;
      case kAnimatedMaxWidth: YGNodeStyleSetMaxWidth(node, next); break;
      case kAnimatedMinHeight: YGNodeStyleSetMinHeight(node, next); break;
      case kAnimatedMaxHeight: YGNodeStyleSetMaxHeight(node, next); break;
      case kAnimatedLeft: YGNodeStyleSetPosition(node, YGEdgeLeft, next); break;
      case kAnimatedTop: YGNodeStyleSetPosition(node, YGEdgeTop, next); break;
      case kAnimatedRight: YGNodeStyleSetPosition(node, YGEdgeRight, next); break;
      case kAnimatedMarginLeft: YGNodeStyleSetMargin(node, YGEdgeLeft, next); break;
      default: YGNodeStyleSetPosition(node, YGEdgeBottom, next); break;
    }
    changed = true;
  }
  return changed;
}

bool holdsNode(int32_t slot) {
  return slot >= 0 && slot < static_cast<int32_t>(gNodes.size()) && gNodes[slot];
}
bool hasAnyNode() { return !gNodes.empty(); }

bool holdsPortal(int32_t slot) {
  return holdsNode(slot) && (gFlags[slot] & kPortal) != 0;
}

bool measuresNode(int32_t slot) {
  return holdsNode(slot) && YGNodeHasMeasureFunc(gNodes[slot]);
}

int32_t sceneSlotOf(int32_t slot) {
  return slot >= 0 && slot < static_cast<int32_t>(gNodes.size()) && gNodes[slot] &&
      gBindings[slot].tag >= 0 ? slot : -1;
}

void releasePreparedParagraph(int32_t slot) {
  gTextBuilders.erase(slot);
}

void prepareParagraph(int32_t slot, uint32_t revision,
    std::function<std::shared_ptr<skia::textlayout::Paragraph>()> build) {
  if (slot < 0 || slot >= static_cast<int32_t>(gNodes.size()) || !gNodes[slot] ||
      gTextMeasures[slot].revision != revision) return;
  gTextBuilders[slot] = std::move(build);
}

std::shared_ptr<skia::textlayout::Paragraph> buildPreparedParagraph(int32_t slot, double width) {
  auto found = gTextBuilders.find(slot);
  if (found == gTextBuilders.end()) return nullptr;
  auto build = found->second;
  auto paragraph = build();
  paragraph->layout(static_cast<float>(width));
  return paragraph;
}

void releaseParagraph(int32_t slot) {
  if (!gTextParagraphs.empty()) gTextParagraphs.erase(slot);
  if (!gTextRecipes.empty()) gTextRecipes.erase(slot);
  if (!gTextMetadata.empty()) gTextMetadata.erase(slot);
}

void retainParagraph(int32_t slot, std::shared_ptr<skia::textlayout::Paragraph> paragraph) {
  releasePreparedParagraph(slot);
  releaseParagraph(slot);
  gTextParagraphs[slot] = std::move(paragraph);
}

std::shared_ptr<skia::textlayout::Paragraph> layoutParagraph(int32_t slot, double width) {
  auto found = gTextParagraphs.find(slot);
  if (found == gTextParagraphs.end()) return nullptr;
  found->second->layout(static_cast<float>(width));
  return found->second;
}

void holdReadback() { gReadbackHeld = true; }
bool hasHeldReadback(int32_t rootSlot) { return gReadbackHeld && gReadbackRoot == rootSlot; }

double roundToGrid(double value, double scale) { return roundFrame(value, scale); }

double swiftTextFrameOffsetY(int32_t slot) {
  const auto index = holdsNode(slot) ? gBindings[slot].preciseOrigin : 0;
  return index ? gPreciseLayoutOrigins[index - 1].textOffsetY : 0;
}

void restoreSwiftLayoutOrigin(int32_t slot, double* origin) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (!holdsNode(slot)) return;
  for (auto node = gNodes[slot]; node; node = YGNodeGetOwner(node)) {
    const int at = slotOf(node);
    if (at < 0 || static_cast<size_t>(at) >= gSwift.size() || gSwift.read(at).kind == peach_swift::kNone) break;
    const double scale = gBindings[at].scale;
    if (scale <= 0) continue;
    const auto* mounted = frameOf(at);
    const double raw[] = {YGNodeLayoutGetLeft(node), YGNodeLayoutGetTop(node)};
    for (int axis = 0; axis < 2; ++axis) {
      const double placed = snapHalfPixel(raw[axis], scale);
      if (roundFrame(placed, scale) == mounted[axis])
        origin[axis] += placed - mounted[axis];
    }
  }
#endif
}

// yoga's float32 result can put a half-pixel tie just below it
double snapHalfPixel(double value, double scale) {
  const double half = roundFrame(value, scale * 2);
  return std::abs(value - half) * scale < 1.0 / 1024 ? half : value;
}

void setFrameRules(FrameRules rules) { gFrameRules = rules; }

const double* frameOf(int32_t slot) {
  if (gReadingBack && slot >= 0 && slot < static_cast<int32_t>(gBindings.size()) &&
      gBindings[slot].stamp == gReadbackStamp)
    return gBindings[slot].pending;
  return peach_scene::scene_doubles + slot * peach_scene::kF64Stride;
}

#ifndef PEACH_NO_SWIFT_LAYOUT
double swiftStackGap(std::span<const int32_t> row, int32_t below) {
  YogaSwiftTree tree;
  const auto view = [&](int32_t slot) {
    while (gSwift.read(slot).kind == peach_swift::kNone && !isText(slot) && tree.childCount(slot) == 1)
      slot = tree.child(slot, 0);
    return slot;
  };
  std::vector<int32_t> views;
  for (const int32_t slot : row) views.push_back(view(slot));
  return peach_swift::stackGap(tree, views, view(below));
}
#endif

double* frameMemo(int32_t slot) {
  return holdsNode(slot) ? gBindings[slot].memo : nullptr;
}

void applyFrameRules(int32_t slot, double* frame) {
  if (holdsNode(slot) && gBindings[slot].rules && gFrameRules)
    gFrameRules(slot, gBindings[slot].rules, frame);
}

void writeFrame(int32_t slot, const double* frame) {
  if (!gReadingBack) return;
  double placed[4] = {frame[0], frame[1], frame[2], frame[3]};
  applyFrameRules(slot, placed);
  if (peach_layout::holdsNode(slot)) {
    gBindings[slot].stamp = gReadbackStamp;
    std::copy(placed, placed + 4, gBindings[slot].pending);
  }
  gReadback.push_back({slot * 4 + kOpWrite, placed[0], placed[1], placed[2], placed[3]});
  gReadback.back().marks = syncDirection(slot);
}

void invalidateMeasurement(int32_t slot) {
  if (holdsNode(slot)) facebook::yoga::resolveRef(gNodes[slot])->markDirtyAndPropagate();
}

void observeContentInsets(int32_t slot, bool observe) {
  if (!observe) gContentInsetObservers.erase(slot);
  else if (gContentInsetObservers.try_emplace(slot, std::array<double, 4>{NAN}).second) {
    markDirty(slot, kDirtyStyle);
    invalidateMeasurement(slot);
  }
}

bool swiftSizesNode(int32_t slot) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  const int kind = holdsNode(slot) ? gSwift.read(slot).kind : peach_swift::kNone;
  return kind != peach_swift::kNone && kind != peach_swift::kHost && kind != peach_swift::kLeaf;
#else
  return false;
#endif
}

bool swiftScrollAnchorsEnd(int32_t slot) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  return holdsNode(slot) && gSwift.read(slot).params[peach_swift::kFrameAlignY] == 1;
#else
  return false;
#endif
}

std::optional<SwiftFrame> swiftFrame(int32_t slot, int32_t parent) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (holdsNode(slot) && gSwift.find(slot)) {
    auto* view = gNodes[slot];
    if (parent >= 0 && (gBindings[slot].retainFrame || YGNodeGetOwner(view) != gNodes[parent] ||
                        gSwift.read(slot).kind == peach_swift::kBackground))
      return std::nullopt;
    const SwiftFrame frame{YGNodeLayoutGetLeft(view), YGNodeLayoutGetTop(view),
                           {YGNodeLayoutGetWidth(view), YGNodeLayoutGetHeight(view)}};
    if (std::isfinite(frame.size.width) && std::isfinite(frame.size.height) &&
        std::isfinite(frame.x) && std::isfinite(frame.y)) return frame;
  }
#endif
  return std::nullopt;
}

bool presentSwiftLayout(int32_t slot, std::shared_ptr<const peach_swift::Presentation> presentation) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  auto* node = gSwift.find(slot);
  if (node && (presentation || node->cache.presentation)) {
    node->cache.presentation = std::move(presentation);
    invalidateMeasurement(slot);
    return true;
  }
#endif
  return false;
}

SwiftCalendarOffer swiftCalendarOffer(int32_t slot, const SwiftCalendarOffer& previous) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (holdsNode(slot) && gSwift.read(slot).kind == peach_swift::kMultiDatePicker) {
    const auto& placed = gSwift.read(slot).cache.placed;
    const double height = placed.proposal.height;
    const SwiftCalendarOffer offer{placed.inherited.bottom, std::isfinite(height) ? height : 0};
    if (previous.bottom != offer.bottom) {
      markDirty(slot, kDirtyStyle);
      invalidateMeasurement(slot);
    }
    return offer;
  }
#endif
  return {};
}

void swiftScrollInsetsChanged(int32_t slot) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (!holdsNode(slot)) return;
  const auto& swift = gSwift.read(slot);
  if (swift.kind != peach_swift::kScroll ||
      (!swift.cache.sizesFromContainer && std::isnan(swift.params[peach_swift::kFrameAlignY]))) return;
  markDirty(slot, kDirtyStyle);
  facebook::yoga::resolveRef(gNodes[slot])->markDirtyAndPropagate();
#endif
}

void observeMarginBox(int32_t slot, bool observe) {
  if (!observe) gMarginBoxObservers.erase(slot);
  else if (gMarginBoxObservers.try_emplace(slot, std::array<double, 4>{NAN}).second) {
    markDirty(slot, kDirtyStyle);
    invalidateMeasurement(slot);
  }
}

void marginBoxOutsets(int32_t slot, double* margins) {
  YGNodeRef node = nodeAt(slot, "margin_box");
  if (!node) return;
  if (const auto observed = gMarginBoxObservers.find(slot);
      observed != gMarginBoxObservers.end() && std::isfinite(observed->second[0]) && inBlockFlow(slot)) {
    std::copy(observed->second.begin(), observed->second.end(), margins);
    return;
  }
  const YGEdge edges[] = {YGEdgeTop, YGEdgeRight, YGEdgeBottom, YGEdgeLeft};
  for (int side = 0; side < 4; ++side) margins[side] = YGNodeLayoutGetMargin(node, edges[side]);
}

void contentInsets(int32_t slot, double* content, double* border) {
  YGNodeRef node = nodeAt(slot, "content_insets");
  if (!node) return;
  if (const auto observed = gContentInsetObservers.find(slot);
      observed != gContentInsetObservers.end() && std::isfinite(observed->second[0]) && inBlockFlow(slot)) {
    std::copy(observed->second.begin(), observed->second.end(), content);
    if (border) {
      const bool rtl = rightToLeft(slot);
      for (int i = 0; i < 4; ++i) border[i] = borderValue(node, i, rtl);
    }
    return;
  }
  const YGEdge edges[] = {YGEdgeTop, YGEdgeRight, YGEdgeBottom, YGEdgeLeft};
  for (int i = 0; i < 4; ++i) {
    const double width = YGNodeLayoutGetBorder(node, edges[i]);
    content[i] = YGNodeLayoutGetPadding(node, edges[i]) + width;
    if (border) border[i] = width;
  }
}

void transformContentInsets(int32_t slot, double* content) {
  const auto role = tableRole(gBlock[slot]);
  if (role != peach_block::kTable && role != peach_block::kInlineTable)
    contentInsets(slot, content, nullptr);
}

}  // namespace peach_layout

extern "C" {

void peach_layout_dirty_mark(int32_t slot, int mask) {
#ifndef PEACH_CORE_ABI
  if (mask == 1) peach_layout_driver::noteHookRestyled(slot);
#endif
  markDirty(slot, static_cast<uint8_t>(mask));
}

int peach_layout_dirty_has(int32_t slot, int mask) {
  return slot >= 0 && static_cast<size_t>(slot) < gDirtyFlags.size() &&
      (gDirtyFlags[slot] & mask) != 0;
}

void peach_layout_dirty_clear(int32_t slot) {
  clearDirty(slot);
}

uint32_t peach_layout_dirty_collect(int32_t root, bool (*laysOut)(int32_t), int32_t (*layoutParent)(int32_t)) {
  if (!nodeAt(root, "dirty_collect")) return 0;
  if (++gDirtyEpoch == 0) {
    std::fill(gDirtyMemberEpoch.begin(), gDirtyMemberEpoch.end(), 0);
    std::fill(gDirtyHostEpoch.begin(), gDirtyHostEpoch.end(), 0);
    ++gDirtyEpoch;
  }
  gDirtyPropagation.clear();
  for (const int kind : {1, 2, 0}) {
    for (int32_t slot = gDirtyHead[kind]; slot >= 0;) {
      const int32_t next = gDirtyNext[slot][kind];
      if (inDirtyRoot(slot, root, laysOut, layoutParent)) gDirtyPropagation.push_back(slot);
      else if ((static_cast<size_t>(slot) >= gNodes.size() || !gNodes[slot]) && !underLayoutTree(slot))
        clearDirty(slot);
      slot = next;
    }
  }
  gDirtyHosts.clear();
  for (const int32_t slot : gDirtyPropagation) {
    if (slot == root) continue;
    for (int32_t at = sceneParent(slot); at >= 0; at = sceneParent(at)) {
      ensureBookkeeping(at);
      if (gDirtyHostEpoch[at] == gDirtyEpoch) break;
      gDirtyHostEpoch[at] = gDirtyEpoch;
      const int flags = peach_scene::scene_integers[at * peach_scene::kI32Stride + peach_scene::kFlags];
      if ((flags & peach_scene::kTextNode) && static_cast<size_t>(at) < gNodes.size() &&
          gNodes[at] && YGNodeHasMeasureFunc(gNodes[at])) {
        markDirty(at, kDirtyStyle);
        gDirtyHosts.push_back(at);
      }
      if (at == root) break;
    }
  }
  gDirtyRecords.clear();
  for (const int kind : {1, 2, 0})
    for (int32_t slot = gDirtyHead[kind]; slot >= 0; slot = gDirtyNext[slot][kind])
      if (inDirtyRoot(slot, root, laysOut, layoutParent)) gDirtyRecords.push_back({slot, 1 << kind});
  for (const int32_t slot : gDirtyHosts) gDirtyRecords.push_back({slot, kDirtyTextHost});
  return static_cast<uint32_t>(gDirtyRecords.size());
}

DirtyRecord* peach_layout_dirty_records() {
  return gDirtyRecords.data();
}

int32_t* peach_layout_scope_input(uint32_t count) {
  gScopeInput.resize(count);
  return gScopeInput.data();
}

uint32_t peach_layout_scope_collect(int32_t root) {
  if (!nodeAt(root, "scope_collect")) return 0;
  if (++gScopeEpoch == 0) {
    std::fill(gScopeWalkEpoch.begin(), gScopeWalkEpoch.end(), 0);
    std::fill(gScopeSeenEpoch.begin(), gScopeSeenEpoch.end(), 0);
    ++gScopeEpoch;
  }
  gScopeRows.clear();
  for (const int32_t start : gScopeInput) {
    for (int32_t at = start; at >= 0; at = sceneParent(at)) {
      ensureBookkeeping(at);
      if (gScopeWalkEpoch[at] == gScopeEpoch) break;
      gScopeWalkEpoch[at] = gScopeEpoch;
      if (gScopeSeenEpoch[at] != gScopeEpoch) {
        gScopeSeenEpoch[at] = gScopeEpoch;
        gScopeRows.push_back(at);
      }
      for (int32_t child = peach_scene::scene_integers[at * peach_scene::kI32Stride + peach_scene::kFirstChild];
           child >= 0; child = peach_scene::scene_integers[child * peach_scene::kI32Stride + peach_scene::kNextSibling]) {
        if (peach_scene::scene_integers[child * peach_scene::kI32Stride + peach_scene::kTextRole] ==
            peach_scene::kTextFragment)
          continue;
        ensureBookkeeping(child);
        if (gScopeSeenEpoch[child] == gScopeEpoch) continue;
        gScopeSeenEpoch[child] = gScopeEpoch;
        gScopeRows.push_back(child);
      }
      if (at == root) break;
    }
  }
  return static_cast<uint32_t>(gScopeRows.size());
}

int32_t* peach_layout_scope_records() {
  return gScopeRows.data();
}

EMSCRIPTEN_KEEPALIVE float* peach_layout_values() {
  return gRecord.values;
}

EMSCRIPTEN_KEEPALIVE uint8_t* peach_layout_units() {
  return gRecord.units;
}

EMSCRIPTEN_KEEPALIVE uint8_t* peach_layout_enums() {
  return gRecord.enums;
}

void peach_layout_node_new(int32_t slot, float pointScaleFactor, int measured) {
  if (slot < 0 || (slot < static_cast<int32_t>(gNodes.size()) && gNodes[slot])) {
    snprintf(gFailure, sizeof gFailure, "node_new got unavailable scene slot %d", slot);
    peach_layout_fail();
    return;
  }
  if (slot >= static_cast<int32_t>(gNodes.size())) {
    gNodes.resize(slot + 1, nullptr);
    gFixedSizes.resize(slot + 1);
    gSplitSubtreeHeights.resize(slot + 1);
    gInlineRevisions.resize(slot + 1);
    gFlags.resize(slot + 1, 0);
    gBindings.resize(slot + 1);
    gVerticalGuides.resize(slot + 1);
    gTextMeasures.resize(slot + 1);
#ifndef PEACH_NO_SWIFT_LAYOUT
    gSwift.resize(slot + 1);
#endif
    gBlock.resize(slot + 1, 0);
    gLayoutRoots.resize(slot + 1);
    gHiddenIndex.resize(slot + 1, -1);
    gBlockQueued.resize(slot + 1);
    gFlexTextQueued.resize(slot + 1, 0);
    gFlowFlags.resize(slot + 1, 0);
    gPlaced.resize(slot + 1);
    gBlockCache.resize(slot + 1);
  }
  YGNodeRef node = YGNodeNewWithConfig(configFor(pointScaleFactor));
  YGNodeSetContext(node, reinterpret_cast<void*>(static_cast<intptr_t>(slot)));
  if (measured) YGNodeSetMeasureFunc(node, measure);
  gNodes[slot] = node;
  ++gYogaNodeCount;
  ++gFreshYogaNodeCount;
  gInlineRevisions[slot] = ++gNextInlineRevision;
  gFixedSizes[slot] = {};
  gSplitSubtreeHeights[slot] = 0;
  ++gSplitShape;
  gBindings[slot] = Binding{};
  gVerticalGuides[slot] = VerticalGuide{};
  gTextMeasures[slot] = TextMeasure{};
  gFlags[slot] = kFresh | kPendingReadback;
#ifndef PEACH_NO_SWIFT_LAYOUT
  gSwift.erase(slot);
#endif
}

// detaches the node from its owner, marking the owner dirty, then frees it.
// its children lose their owner; the engine frees or re-adopts them itself.
void peach_layout_node_free(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "node_free");
  if (!node) return;
  if (gFlags[slot] & kCssLayout) --gCssNodeCount;
  gContainedContent.erase(slot);
  gContentInsetObservers.erase(slot);
  gMarginBoxObservers.erase(slot);
  gTextMetadata.erase(slot);
  if (gInlineEngine) gInlineEngine->retire(slot);
  peach_layout::releaseParagraph(slot);
  peach_layout::releasePreparedParagraph(slot);
  if (YGNodeRef owner = YGNodeGetOwner(node)) {
    if (const auto* flow = blockFlowOwner(node)) markFlexTextContainerDirty(slotOf(flow));
    moveLayoutRoots(node, owner, nullptr);
    YGNodeRemoveChild(owner, node);
    invalidateSplitHeight(owner);
  }
  const bool wasBlock = std::exchange(gBlock[slot], 0) != 0;
  updateBlockRoots(slot, wasBlock);
  gLayoutRoots[slot] = {};
  gBlockQueued[slot] = false;
  YGNodeFree(node);
  gHostMeasureAlternates.erase(slot);
  gDirtyBoundaries.erase(slot);
  if (gBindings[slot].preciseOrigin) dropPreciseLayoutOrigin(slot);
  gBindings[slot] = Binding{};
  gTextMeasures[slot] = TextMeasure{};
  gPortals.erase(slot);
  gTransitionRoots.erase(slot);
#ifndef PEACH_NO_SWIFT_LAYOUT
  gDepartures.erase(slot);
#endif
  if ((gVerticalGuides[slot].flags >> 3) & 3)
    std::erase(gVerticalRows, slot);
  gVerticalGuides[slot] = VerticalGuide{};
  gGuideOffsets.erase(slot);
  gAlignmentGuides.erase(slot);
  if (const auto found = gCenteredPlacements.find(slot); found != gCenteredPlacements.end())
    found->second.left = found->second.fittedWidth = NAN;
  gAvoidanceOverrides.erase(slot);
  gViewportFixed.erase(slot);
  gAbsolutePlacements.erase(slot);
  gBlockPlacements.erase(slot);
  gContainingBlockRoots.erase(slot);
  if (static_cast<size_t>(slot) < gCssScrollAxes.size()) gCssScrollAxes[slot] = -1;
  gReplacedSizes.erase(slot);
  gBlockCache[slot].reset();
  gBlockLeafMetrics.erase(slot);
  gTableStyles.erase(slot);
  gFloatShapes.erase(slot);
  gInitialLetters.erase(slot);
  gInitialLetterTextStarts.erase(slot);
  gCollapsedTableBorders.erase(slot);
  if constexpr (peach_block::kInlineLayout) gInlineFragments.erase(slot);
  gFlexTextQueued[slot] = 0;
  gFlexTextContainers.erase(slot);
  gFlowFlags[slot] = 0;
  gPlaced[slot] = {};
#ifndef PEACH_NO_SWIFT_LAYOUT
  gSwiftNodes.erase(slot);
  gSwiftMatches.erase(slot);
  gMatchSources.erase(slot);
  gDepartingMatches.erase(slot);
  gMatchFollowers.erase(slot);
  gSwiftRootInsets.erase(slot);
  gSwift.erase(slot);
#endif
  gNodes[slot] = nullptr;
  --gYogaNodeCount;
  gFixedSizes[slot] = {};
  gSplitPlans.erase(slot);
  ++gSplitShape;
  if (gFlags[slot] & kFresh) --gFreshYogaNodeCount;
  gFlags[slot] = 0;
  clearDirty(slot);
  if (static_cast<size_t>(slot) < gLayoutSampledStyle.size()) gLayoutSampledStyle[slot] = 0;
  if (gReadbackHeld && gReadbackRoot == slot) {
    gReadbackHeld = false;
    gReadbackRoot = -1;
    gReadback.clear();
    gCommits.clear();
  }
}

uint32_t peach_layout_subtree_free(int32_t rootSlot) {
  if (!nodeAt(rootSlot, "subtree_free")) return 0;
  gFreedNodes.clear();
  gFreedNodes.push_back(rootSlot);
  for (size_t index = 0; index < gFreedNodes.size(); ++index) {
    const int32_t slot = gFreedNodes[index];
    YGNodeRef node = gNodes[slot];
    const size_t count = YGNodeGetChildCount(node);
    for (size_t child = 0; child < count; ++child)
      gFreedNodes.push_back(slotOf(YGNodeGetChild(node, child)));
    peach_layout_node_free(slot);
  }
  return static_cast<uint32_t>(gFreedNodes.size());
}

int32_t* peach_layout_freed_nodes() {
  return gFreedNodes.data();
}

#ifndef PEACH_NO_SWIFT_LAYOUT
static int bindInputs(int32_t slot, int parent, double styleEpoch, double scale, int facts,
                      int policy, Binding& binding);
#endif

// style/props publication binds the layout node to its scene owner. the tag
// prevents an old pending frame from committing into a recycled scene slot.
// facts: root 1, child fill 2, measured text 4 and the engine binding 8 with
// its inputs: a forced encode 16 and a text with inline attachments 64
EMSCRIPTEN_KEEPALIVE int peach_layout_bind(
    uint64_t handle, int32_t tag, int observers, double scale, int facts) {
  const int32_t slot = static_cast<uint32_t>(handle);
  if (!nodeAt(slot, "bind")) return 0;
  Binding& binding = gBindings[slot];
  binding.node = handle;
  binding.tag = tag;
  binding.observers = observers & 15;
  binding.rules = observers >> 4;
  binding.scale = scale;
  binding.point = scale;
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (facts & 8) {
    const int frame = peach_style_store::layoutFrameClass(slot);
    binding.rules = peach_style_store::layoutFrameRules(slot);
    if ((frame & 5) == 1) binding.scale = 0;
    if (frame & 8) binding.observers |= kObserveWrite;
  }
  if (facts & 8) {
    double width, height;
    auto* table = peach_core_txn::sceneNodeTable();
    const auto* record = table->record(handle);
    const auto* placement = record ? record->hookPlacement.get() : nullptr;
    if (placement && (placement->mask & peach_core_scene::HookPlacement::kAbsoluteFrame))
      binding.scale = 0;
    const bool portal = peach_paint::nodeFacts(slot).kind == peach_paint::paintField("portal-view");
    const bool root = peach_layout::passBinding(slot, portal, width, height);
    auto* row = gRecord.binding;
    row[kBindWidth] = width;
    row[kBindHeight] = height;
    std::fill_n(row + kBindPlacement, 5, 0);
    if (placement) std::copy_n(placement->values.data(), 5, row + kBindPlacement);
    row[kBindFlags] = (placement ? placement->mask * kBindPlaced : 0) |
        (root ? 2 : 0) | ((!portal && !std::isnan(width)) ? kBindSized : 0);
    if (root) facts |= 1;
  }
  auto* table = peach_core_txn::sceneNodeTable();
  const auto* record = table->record(handle);
  const int parent = record ? table->resolve(record->parent) : -1;
  binding.filled = !(facts & 1) && parent >= 0 && peach_layout::holdsNode(parent) && gBindings[parent].fillsChildren;
  const int policy = peach_style_store::layoutPolicy(slot,
      ((facts & 4) ? peach_style_store::kStretchText : 0) |
      peach_style_store::kSuppressScrollMinHeight |
      (binding.filled ? peach_style_store::kPropagateFill : 0));
  const bool fill = (facts & 2) || (binding.filled && (policy & peach_style_store::kPropagateFill));
  const bool changed = fill != binding.fillsChildren;
  binding.fillsChildren = fill;
  const int result = ((facts & 4) ? policy & peach_style_store::kStretchText : 0) |
      (policy & peach_style_store::kSuppressScrollMinHeight) |
      (binding.filled ? 4 : 0) | (changed ? 8 : 0);
  if (!(facts & 8)) return result;
  return result | bindInputs(slot, parent, record ? record->values[peach_core_scene::kStyleEpoch] : NAN,
                             scale, facts, result, binding);
#else
  return 0;
#endif
}

#ifndef PEACH_NO_SWIFT_LAYOUT
static void setAlignment(
    int32_t slot, int alignmentAxis, double alignmentGuide, double alignmentFraction,
    double alignmentScale) {
  if (alignmentAxis) {
    const auto entry = gAlignmentGuides.try_emplace(
        slot, AlignmentGuide{alignmentAxis, alignmentGuide, alignmentFraction, alignmentScale}).first;
    AlignmentGuide& guide = entry->second;
    if (guide.axis != alignmentAxis) guide.margin = NAN;
    guide.axis = alignmentAxis;
    guide.value = alignmentGuide;
    guide.fraction = alignmentFraction;
    guide.scale = alignmentScale;
    guide.pending = true;
  } else {
    gAlignmentGuides.erase(slot);
  }
}
#endif

// the frames a node's onLayout listener has been sent and has waiting, by
// node handle, so they outlive its layout node and end with the node
struct Heard {
  uint64_t owner = 0;
  bool sent = false, pending = false, scheduled = false;
  double last[4], next[4];
};
std::unordered_map<int32_t, Heard> gHeard;

// a node's onLayout bookkeeping. op 0 forgets the frame its listener was
// sent; 1 hears a laid out frame and returns 1 when the listener is due it;
// 2 takes the waiting frame, returning its address or 0; 3 returns 1 once a
// frame was sent; 4 records the frame as sent; 5 arms a host callback;
// 6 clears the arm when the callback fires
uintptr_t peach_layout_heard(
    uint64_t owner, int op, double x, double y, double width, double height) {
  const int32_t slot = static_cast<uint32_t>(owner);
  Heard& heard = gHeard[slot];
  if (heard.owner != owner) heard = Heard{owner};
  const double frame[4] = {x, y, width, height};
  switch (op) {
    case 0: heard.sent = false; return 0;
    case 1: {
      const double* prev = heard.pending ? heard.next : heard.sent ? heard.last : nullptr;
      if (prev && std::equal(frame, frame + 4, prev)) return 0;
      std::copy(frame, frame + 4, heard.next);
      heard.pending = true;
      return 1;
    }
    case 2:
      if (!heard.pending) return 0;
      heard.pending = false;
      return reinterpret_cast<uintptr_t>(heard.next);
    case 3: return heard.sent ? 1 : 0;
    case 4:
      std::copy(frame, frame + 4, heard.last);
      heard.sent = true;
      return 0;
    case 5: return !std::exchange(heard.scheduled, true);
    case 6: heard.scheduled = false; return 0;
  }
  return 0;
}

// 1 when the node paints right to left, as its last readback resolved it
EMSCRIPTEN_KEEPALIVE int peach_layout_rtl(int32_t slot) {
  return (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeRtl) ? 1 : 0;
}

int peach_layout_encoded(int32_t slot, int op, double width, double height);

EMSCRIPTEN_KEEPALIVE int peach_layout_hook_placement(
    int slot, int mask, double left, double right, double top, double width, double height) {
  auto* table = peach_core_txn::sceneNodeTable();
  auto* record = table->record(table->handle(slot));
  if (!record) return 0;
  auto& placement = record->hookPlacement;
  if (mask < 0) return bool(std::exchange(placement, nullptr));
  const peach_core_scene::HookPlacement next{
      static_cast<unsigned>(mask), {left, right, top, width, height}};
  if (placement && *placement == next) return 0;
  if (placement) *placement = next;
  else placement = std::make_unique<peach_core_scene::HookPlacement>(next);
  return 1;
}

static const peach_paint::PaintValue& layoutStyleValue(int32_t slot, const char* name) {
  static const peach_paint::PaintValue empty;
  const auto* key = peach_paint::styleFacts(slot).key(peach_paint::paintField(name));
  return key ? key->value : empty;
}

#ifndef PEACH_NO_SWIFT_LAYOUT
EMSCRIPTEN_KEEPALIVE int32_t peach_layout_swift_grid_count(int32_t slot) {
  return slot >= 0 && static_cast<size_t>(slot) < gSwift.size() && gNodes[slot] ? gSwift.read(slot).trackCount : 0;
}

EMSCRIPTEN_KEEPALIVE int32_t peach_layout_swift_selection(int32_t slot) {
  return slot >= 0 && static_cast<size_t>(slot) < gSwift.size() && gNodes[slot] ? gSwift.read(slot).selection : -1;
}

// gives the node the swiftui kind its retained style sets (layout_style.h
// SwiftStyle), with the symbol baselines its binding placed; false, leaving
// the node as it was, when a lazy grid track has an alignment the grid does
// not lay out
static bool applySwift(int32_t slot, YGNodeRef node, const EncodedInputs& inputs) {
  const peach_style_store::SwiftStyle& style = peach_style_store::layoutSwiftStyle(slot);
  peach_swift::defaultParams(gSwiftInput);
  for (const auto& [index, value] : style.params) gSwiftInput[index] = value;
  if (style.hostRow) gSwiftInput[33] = static_cast<float>(inputs.scale);
  if (inputs.baselines & 1) gSwiftInput[31] = static_cast<float>(inputs.symbol[0]);
  if (inputs.baselines & 2) gSwiftInput[32] = static_cast<float>(inputs.symbol[1]);
  SwiftNode& swift = gSwift.write(slot);
  if (style.tracks) {
    if (style.badTrack) {
      snprintf(gFailure, sizeof gFailure, "lazy grid alignment %s is not laid out yet", style.badAlignment.c_str());
      peach_layout_fail();
      return false;
    }
    gSwiftTracksInput.resize(style.trackRows.size() / 7);
    if (!gSwiftTracksInput.empty())
      memcpy(gSwiftTracksInput.data(), style.trackRows.data(), gSwiftTracksInput.size() * 7 * sizeof(double));
    auto& tracks = swift.tracks;
    if (tracks.size() != gSwiftTracksInput.size() ||
        (!tracks.empty() && memcmp(tracks.data(), gSwiftTracksInput.data(), tracks.size() * sizeof(peach_swift::GridTrack)) != 0)) {
      tracks = gSwiftTracksInput;
      gPlaced[slot] = {};
      facebook::yoga::resolveRef(node)->markDirtyAndPropagate();
    }
  }
  const int kind = style.kind;
  if (kind < 0 || kind >= peach_swift::kKindCount) {
    snprintf(gFailure, sizeof gFailure, "swift got kind %d for slot %d", kind, slot);
    peach_layout_fail();
    return false;
  }
  peach_swift::normalizeParams(gSwiftInput);
  // a fixed symbol frame carries pixel fractions into the host row's strict ceiling
  const peach_swift::Size frame{style.frameWidth, style.frameHeight};
  bool matchChanged = false;
  if (style.match) {
    auto [it, added] = gSwiftMatches.try_emplace(slot, *style.match);
    matchChanged = added || it->second != *style.match;
    if (matchChanged && !added) it->second = *style.match;
  } else if (!gSwiftMatches.empty()) {
    matchChanged = gSwiftMatches.erase(slot) != 0;
  }
  if (!matchChanged && swift.kind == kind && memcmp(swift.params, gSwiftInput, sizeof gSwiftInput) == 0 &&
      memcmp(&swift.frame, &frame, sizeof frame) == 0 &&
      memcmp(&swift.textSpacing, &style.textSpacing, sizeof style.textSpacing) == 0 &&
      memcmp(&swift.padding, &style.padding, sizeof style.padding) == 0) return true;
  swift.frame = frame;
  swift.padding = style.padding;
  swift.textSpacing = style.textSpacing;
  const bool kinded = kind != peach_swift::kNone;
  const bool wasKinded = swift.kind != peach_swift::kNone;
  if (swift.kind == peach_swift::kWindowRoot && kind != peach_swift::kWindowRoot)
    gSwiftRootInsets.erase(slot);
  swift.kind = static_cast<uint8_t>(kind);
  if (kind != peach_swift::kViewThatFits) swift.selection = -1;
  if (kind != peach_swift::kLazyVGrid && kind != peach_swift::kLazyHGrid) { swift.tracks.clear(); swift.trackCount = 0; }
  memcpy(swift.params, gSwiftInput, sizeof gSwiftInput);
  gPlaced[slot] = {};
  facebook::yoga::Node* yoga = facebook::yoga::resolveRef(node);
  if (kinded != wasKinded) {
    invalidateSplitHeight(node);
    ++gSplitShape;
    if (kinded) gSwiftNodes.insert(slot);
    else gSwiftNodes.erase(slot);
    changeLayoutRoots(node, kinded ? 1 : -1);
    if (gLayoutRoots[slot].block) updateBlockDelegate(slot);
    // yoga never laid out what swiftui placed, so none of its caches hold
    std::vector<facebook::yoga::Node*> pending = yoga->getChildren();
    while (!pending.empty()) {
      facebook::yoga::Node* next = pending.back();
      pending.pop_back();
      next->setDirty(true);
      for (facebook::yoga::Node* child : next->getChildren()) pending.push_back(child);
    }
  }
  yoga->markDirtyAndPropagate();
  return true;
}

// lays the alignment guide, swiftui kind and symbol guides a bound encode
// carries over its record
static bool applyInputs(int32_t slot, YGNodeRef node) {
  using peach_paint::kNull;
  using peach_paint::kString;
  using peach_paint::kUndefined;
  EncodedInputs& inputs = gSwift.write(slot).inputs;
  inputs.staged = false;
  const auto& axis = layoutStyleValue(slot, "_swiftUIAlignmentAxis");
  const int alignmentAxis =
      axis.kind != kString ? 0 : axis.text == "column" ? 1 : axis.text == "row" ? 2 : 0;
  if (alignmentAxis || gAlignmentGuides.count(slot)) {
    const auto& guide = layoutStyleValue(slot, "_swiftUIAlignmentGuide");
    const auto& fraction = layoutStyleValue(slot, "_swiftUIAlignmentFraction");
    const auto nullish = [](const peach_paint::PaintValue& value) {
      return value.kind == kUndefined || value.kind == kNull;
    };
    setAlignment(slot, alignmentAxis, nullish(guide) ? NAN : guide.numericValue(),
                 nullish(fraction) ? 0 : fraction.numericValue(),
                 peach_style_store::layoutFrameClass(slot) & 1 ? 0 : inputs.scale);
  }
  const bool swift = peach_style_store::layoutSwiftStyle(slot).present || inputs.baselines;
  if ((swift || inputs.swift) && !applySwift(slot, node, inputs)) return false;
  inputs.swift = swift;
  gRecord.symbolGuides[0] = inputs.symbol[2];
  gRecord.symbolGuides[1] = inputs.symbol[1];
  return true;
}

static bool sameValue(double a, double b) {
  return std::isnan(a) ? std::isnan(b) : a == b && std::signbit(a) == std::signbit(b);
}

// the frame observers, guides and symbol baselines a node's props and style
// give its binding, laid over the row the engine wrote. returns 16 when they
// or the node's style changed since its record was encoded; otherwise the row
// is spent
extern "C" const double* peach_portal_plan(int query, int slot, double treeVersion,
                                           double layoutVersion, double resultVersion);
extern "C" double peach_node_clock(int column, double delta);

// the host slot a portal view reparents into, or -1, from its root's portal
// plan at the tree, layout and layout result clocks (native-node-record.ts)
static int portalHost(int32_t slot) {
  return static_cast<int>(peach_portal_plan(1, slot, peach_node_clock(0, 0), peach_node_clock(3, 0),
                                            peach_node_clock(5, 0))[0]);
}

static int bindInputs(int32_t slot, int parent, double styleEpoch, double scale, int facts,
                      int policy, Binding& binding) {
  using namespace peach_paint;
  const PaintNodeFacts& node = nodeFacts(slot);
  const PaintValue& props = nodeProps(slot);
  const bool textInput = (node.flags & kNodeTextInput) ||
      (parent >= 0 && (nodeFacts(parent).flags & kNodeTextInput));
  if ((node.flags & (kNodeLayoutListener | kNodeTextLayoutListener | kNodeLayoutAnimation)) ||
      node.kind == paintField("portal-view") || node.kind == paintField("image") ||
      node.kind == paintField("svg-root") || (facts & 64) ||
      (textInput && peach_core_scene::sceneDevice().personality == PEACH_PERSONALITY_ANDROID))
    binding.observers |= kObserveWrite;
  const PaintValue& atTop = props.get("_swiftUIFirstTextBaselineAtTop");
  const PaintValue& baseline = props.get("sfSymbolBaseline");
  const PaintValue& lineCenter = props.get("sfSymbolFirstTextLineCenter");
  const bool top = atTop.kind == kBoolean && atTop.number != 0;
  const bool symbol = baseline.kind == kNumber;
  const int baselines = (top || symbol ? 1 : 0) | (symbol ? 2 : 0);
  const double guides[3] = {top ? 0 : symbol ? baseline.number : NAN, symbol ? baseline.number : NAN,
                            lineCenter.kind == kNumber ? lineCenter.number : NAN};
  const PaintValue& vertical = layoutStyleValue(slot, "_swiftUIVerticalGuide");
  const std::string_view guide =
      vertical.kind == kString ? std::string_view(vertical.text) : std::string_view();
  double* row = gRecord.binding;
  bool hosted = false;
  uint32_t portal = 0;
  if (node.kind == paintField("portal-view")) {
    // a host with a size gives the portal that size. one without, or no host,
    // leaves the surface size javascript bound, which a one portal drops so
    // that one laid out in one axis only pushes no in-flow sibling aside
    const int host = portalHost(slot);
    hosted = host >= 0;
    const PaintValue& one = props.get("onePortal");
    const bool onePortal = one.kind == kBoolean && one.number != 0;
    const double* size = hosted ? peach_core_txn::sceneNodeTable()->doubles(host) : nullptr;
    for (const int lane : {kBindWidth, kBindHeight}) {
      const double held = size ? size[lane == kBindWidth ? peach_scene::kWidth : peach_scene::kHeight] : 0;
      row[lane] = held > 0 ? held : onePortal ? NAN : row[lane];
    }
    portal = (!onePortal || hosted || !std::isnan(row[kBindWidth]) ? kBindPortalFrame : 0) |
             (std::isnan(row[kBindWidth]) ? 0 : kBindSized);
  }
  row[kBindFlags] = static_cast<double>(
      static_cast<uint32_t>(row[kBindFlags]) | portal | (centeredAt(slot) ? 4 : 0) |
      (node.kind == paintField("scrollview") ? kBindScroll : 0) |
      (guide == "firstTextLineCenter" ? 8 : guide == "firstTextBaseline" ? 16
                                          : guide == "lastTextBaseline"  ? 24 : 0) |
      (atTop.truthy() ? 32 : 0) | (props.get("sfSymbolName").kind == kString ? 64 : 0) |
      (node.kind == paintField("text") ? 128 : 0) | ((policy & 1) ? kBindStretchWidth : 0) |
      ((policy & 4) ? kBindFilled : 0));
  EncodedInputs& last = gSwift.write(slot).inputs;
  // a symbol's drawing can arrive after its size and bring the baseline the gaps around it need
  if (node.kind == paintField("svg-root")) {
    const auto* drawn = styleFacts(slot).key(paintField("sfSymbolBaseline"));
    const double value = drawn && drawn->value.kind == kNumber ? drawn->value.number : NAN;
    if (!sameValue(last.drawnBaseline, value)) {
      last.drawnBaseline = value;
      if (peach_layout::holdsNode(slot)) facebook::yoga::resolveRef(gNodes[slot])->markDirtyAndPropagate();
    }
  }
  bool same = last.encoded && !(facts & 16) && last.styleEpoch == styleEpoch &&
      last.suppressMinHeight == (policy & 2) && last.hosted == hosted && last.baselines == baselines;
  for (int lane = 0; same && lane < kBindLanes; ++lane) same = sameValue(last.binding[lane], row[lane]);
  for (int at = 0; same && at < 3; ++at) same = sameValue(last.symbol[at], guides[at]);
  if (same) {
    std::fill(row, row + kBindLanes, 0.0);
    return 0;
  }
  last.encoded = last.staged = true;
  last.hosted = hosted;
  last.suppressMinHeight = policy & 2;
  last.baselines = baselines;
  last.styleEpoch = styleEpoch;
  last.scale = scale;
  std::copy(row, row + kBindLanes, last.binding);
  std::copy(std::begin(guides), std::end(guides), last.symbol);
  return 16;
}
#endif

static void layBinding(Binding& binding, YGNodeRef node) {
  Record& r = gRecord;
  const uint32_t flags = static_cast<uint32_t>(r.binding[kBindFlags]);
  binding.retainFrame = (flags & kBindRetainFrame) != 0;
  // core animation supplies the absolute frame, except for an adopted view's intrinsic height.
  binding.snapIntrinsicHeight = (flags & kBindAbsoluteFrame) && !(flags & (kBindPlaced << 4));
  if (binding.retainFrame) r.enums[kDisplay] = YGDisplayNone;
  const auto point = [&r](int lane, double value) {
    r.units[lane] = kUnitPoint;
    r.values[lane] = static_cast<float>(value);
  };
  if (flags & kBindStretchWidth) {
    r.units[kWidth] = kUnitPercent;
    r.values[kWidth] = 100;
  }
  // a hosted portal's content lives in its host, so the portal takes no room
  // in its parent
  if (flags & kBindPortalFrame) {
    r.enums[kPositionType] = YGPositionTypeAbsolute;
    point(kPosition + YGEdgeTop, 0);
    point(kPosition + YGEdgeLeft, 0);
  }
  if (flags & kBindAbsoluteFrame) {
    r.enums[kPositionType] = YGPositionTypeAbsolute;
    // core animation has already placed this frame in its parent's coordinates.
    if (binding.scaleBeforeAbsoluteFrame < 0) {
      binding.scaleBeforeAbsoluteFrame = YGConfigGetPointScaleFactor(YGNodeGetConfig(node));
      YGNodeSetConfig(node, configFor(0, gFlags[slotOf(node)] & kCssLayout));
    }
  } else if (binding.scaleBeforeAbsoluteFrame >= 0) {
    const float scale = std::exchange(binding.scaleBeforeAbsoluteFrame, -1);
    YGNodeSetConfig(node, configFor(scale, gFlags[slotOf(node)] & kCssLayout));
  }
  if (flags & kBindFilled) r.values[kFlex] = 1;
  if (flags & kBindSized) {
    point(kWidth, r.binding[kBindWidth]);
    point(kHeight, r.binding[kBindHeight]);
  }
  if (flags & kBindScroll) r.enums[kOverflow] = YGOverflowScroll;
  constexpr int placed[] = {kPosition + YGEdgeLeft, kPosition + YGEdgeRight,
                            kPosition + YGEdgeTop, kWidth, kHeight};
  for (int edge = 0; edge < 5; ++edge)
    if (flags & (kBindPlaced << edge)) point(placed[edge], r.binding[kBindPlacement + edge]);
  r.enums[kKind] |= static_cast<uint8_t>(flags);
  std::fill(std::begin(r.binding), std::end(r.binding), 0.0);
}

// a node's encode cache between binds: forget it (op 0), or take a hosted
// portal's frame size (op 1), answering 1 when that differs from the encoded
// size or nothing is encoded
int peach_layout_encoded(int32_t slot, int op, double width, double height) {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (slot < 0 || static_cast<size_t>(slot) >= gNodes.size() || !gNodes[slot]) return 1;
  auto* swift = gSwift.find(slot);
  if (!swift) return 1;
  EncodedInputs& inputs = swift->inputs;
  if (op == 0) inputs.encoded = false;
  if (!inputs.encoded) return 1;
  if (inputs.binding[kBindWidth] == width && inputs.binding[kBindHeight] == height) return 0;
  inputs.binding[kBindWidth] = width;
  inputs.binding[kBindHeight] = height;
#endif
  return 1;
}

// a deferred portal's frame, from the host its root's portal plan gives it.
// op 0 answers the portal view enclosing that host, which takes its frame
// first, or -1. op 1 answers the address of {host, x, y, width, height}:
// -1 and zero while the portal is hidden, the host slot and its size, whose
// layout position the caller reads, a one portal's own frame under its parent
// when it has no host, else the surface
uintptr_t peach_layout_portal(int32_t slot, int op, double surfaceWidth,
                                                   double surfaceHeight) {
  static double frame[5];
#ifndef PEACH_NO_SWIFT_LAYOUT
  auto* table = peach_core_txn::sceneNodeTable();
  const auto parentOf = [table](int at) {
    const auto* record = table->record(table->handle(at));
    return record ? table->resolve(record->parent) : -1;
  };
  const int host = portalHost(slot);
  if (op == 0) {
    for (int at = host >= 0 ? parentOf(host) : -1; at >= 0; at = parentOf(at))
      if (peach_paint::nodeFacts(at).kind == peach_paint::paintField("portal-view")) return at;
    return static_cast<uintptr_t>(-1);
  }
  YGNodeRef node = nodeAt(slot, "portal");
  if (!node) return 0;
  std::fill(std::begin(frame), std::end(frame), 0.0);
  frame[0] = -1;
  if (YGNodeStyleGetDisplay(node) == YGDisplayNone) return reinterpret_cast<uintptr_t>(frame);
  frame[0] = host;
  if (host >= 0) {
    const double* size = table->doubles(host);
    frame[3] = size[peach_scene::kWidth];
    frame[4] = size[peach_scene::kHeight];
  } else if (const auto& one = peach_paint::nodeProps(slot).get("onePortal");
             one.kind == peach_paint::kBoolean && one.number != 0) {
    const int parent = parentOf(slot);
    const double* origin = parent >= 0 ? peach_scene_absolute_position(parent, 1, 0) : nullptr;
    frame[1] = (origin ? origin[0] : 0) + YGNodeLayoutGetLeft(node);
    frame[2] = (origin ? origin[1] : 0) + YGNodeLayoutGetTop(node);
    frame[3] = YGNodeLayoutGetWidth(node);
    frame[4] = YGNodeLayoutGetHeight(node);
  } else {
    frame[3] = surfaceWidth;
    frame[4] = surfaceHeight;
  }
#endif
  return reinterpret_cast<uintptr_t>(frame);
}

EMSCRIPTEN_KEEPALIVE void peach_layout_apply(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "apply");
  if (!node) return;
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (const auto* swift = gSwift.find(slot); swift && swift->inputs.staged && !applyInputs(slot, node)) return;
#endif
  Binding& binding = gBindings[slot];
  const bool retained = binding.retainFrame;
  layBinding(binding, node);
  if (binding.retainFrame && !retained) {
    binding.hasFrame = false;
    gTransitionRoots.insert(slot);
#ifndef PEACH_NO_SWIFT_LAYOUT
    gDepartures.insert_or_assign(slot, std::vector<Departure>{});
  } else if (!binding.retainFrame && retained) {
    gDepartures.erase(slot);
#endif
  }
  YGNodeRef owner = YGNodeGetOwner(node);
  const bool wasHidden = YGNodeStyleGetDisplay(node) == YGDisplayNone;
  const bool contents = gRecord.enums[kDisplay] == YGDisplayContents;
  const bool changesContents = (YGNodeStyleGetDisplay(node) == YGDisplayContents) != contents;
  const bool reinsert = owner && changesContents;
  size_t index = 0;
  if (reinsert) {
    while (YGNodeGetChild(owner, index) != node) ++index;
    moveLayoutRoots(node, owner, nullptr);
    YGNodeRemoveChild(owner, node);
  }
  const bool fixed = gRecord.enums[kPositionType] == peach_layout_style::kViewportFixed;
  if (fixed) gRecord.enums[kPositionType] = YGPositionTypeAbsolute;
  if (fixed != ((gFlags[slot] & kFixedPosition) != 0)) {
    gFlags[slot] ^= kFixedPosition;
    if (fixed) gViewportFixed.try_emplace(slot);
    else gViewportFixed.erase(slot);
    facebook::yoga::resolveRef(node)->markDirtyAndPropagate();
  }
  if (reinsert) applyRecord(node);
  else mutateInsideBoundary(node, [&] { applyRecord(node); });
  if (!(gRecord.enums[kKind] & 2)) {
    const FixedSize next = (gRecord.enums[kKind] & 5) || centeredAt(slot)
        ? FixedSize{} : fixedRecordSize();
    if (std::isnan(next.width) != std::isnan(gFixedSizes[slot].width)) ++gSplitShape;
    gFixedSizes[slot] = next;
  }
  const bool hidden = YGNodeStyleGetDisplay(node) == YGDisplayNone;
  if (!reinsert && wasHidden != hidden)
    changeLayoutRoots(owner, hidden ? -gLayoutRoots[slot].count : gLayoutRoots[slot].count);
  const uint8_t display = gRecord.enums[kDisplay];
  const bool inlineFlex = display == peach_layout_style::kEnum_display_inline_flex;
  const uint8_t block = display >= kDisplayBlock && !inlineFlex ? display : 0;
  const bool changesBlockFlow = bool(gBlock[slot]) != bool(block);
  if (block != gBlock[slot] || inlineFlex != ((gFlags[slot] & kInlineFlex) != 0)) {
    gFlags[slot] = (gFlags[slot] & ~kInlineFlex) | (inlineFlex ? kInlineFlex : 0);
    gBlock[slot] = block;
    if (!(gFlags[slot] & kCssLayout))
      YGNodeSetConfig(node, configFor(block ? 64 : gBindings[slot].scale));
    gPlaced[slot] = {};
    facebook::yoga::resolveRef(node)->markDirtyAndPropagate();
  }
  const uint8_t floating = gRecord.enums[kFloat] | (gRecord.enums[kClear] << kClearSideShift);
  if (floating != (gFlowFlags[slot] & kFloatAndClearMask)) {
    gFlowFlags[slot] = (gFlowFlags[slot] & ~kFloatAndClearMask) | floating;
    gPlaced[slot] = {};
    facebook::yoga::resolveRef(node)->markDirtyAndPropagate();
  }
  VerticalGuide& vertical = gVerticalGuides[slot];
  const uint8_t guideFlags = gRecord.enums[kKind] & 248;
  const bool wasRow = ((vertical.flags >> 3) & 3) != 0;
  const bool isRow = ((guideFlags >> 3) & 3) != 0;
  if (isRow && !wasRow) gVerticalRows.push_back(slot);
  else if (wasRow && !isRow)
    gVerticalRows.erase(std::remove(gVerticalRows.begin(), gVerticalRows.end(), slot), gVerticalRows.end());
  if (vertical.flags != guideFlags ||
      ((guideFlags & 64) && (!matchValue(vertical.symbol[0], gRecord.symbolGuides[0]) ||
                           !matchValue(vertical.symbol[1], gRecord.symbolGuides[1])))) {
    facebook::yoga::resolveRef(node)->markDirtyAndPropagate();
  }
  vertical.flags = guideFlags;
  if (guideFlags & 64) std::copy(std::begin(gRecord.symbolGuides), std::end(gRecord.symbolGuides), vertical.symbol);
  vertical.top = YGNodeStyleGetMargin(node, YGEdgeTop);
  vertical.margin = 0;
  for (const int edge : {YGEdgeTop, YGEdgeVertical, YGEdgeAll}) {
    const int lane = kMargin + edge;
    if (gRecord.units[lane] == kUnitUndefined) continue;
    if (gRecord.units[lane] == kUnitPoint) vertical.margin = gRecord.values[lane];
    break;
  }
  if (vertical.offset)
    YGNodeStyleSetMargin(node, YGEdgeTop, static_cast<float>(vertical.margin + vertical.offset));
  if (const CenteredPlacement* placement = centeredAt(slot)) applyCenteredPlacement(node, *placement);
  if (!gAvoidanceOverrides.empty()) {
    if (const auto found = gAvoidanceOverrides.find(slot); found != gAvoidanceOverrides.end()) {
      if (peach_core_txn::sceneNodeTable()->resolve(found->second.node) == slot) {
        captureAvoidanceOriginal(node, found->second);
        applyAvoidanceOverride(node, found->second);
      } else {
        gAvoidanceOverrides.erase(found);
      }
    }
  }
  if (!gAlignmentGuides.empty()) {
    const auto found = gAlignmentGuides.find(slot);
    if (found != gAlignmentGuides.end() && !std::isnan(found->second.margin)) {
      const AlignmentGuide& guide = found->second;
      YGNodeStyleSetMargin(node, guide.axis == 1 ? YGEdgeStart : YGEdgeTop, guide.margin);
    }
  }
  if (reinsert) {
    YGNodeInsertChild(owner, node, index);
    moveLayoutRoots(node, nullptr, owner);
    markReadbackPath(owner);
  }
  if (changesBlockFlow || changesContents) updateBlockRoots(slot, true);
  if (changesContents && YGNodeStyleGetDisplay(node) == YGDisplayContents && gFlexTextContainers.erase(slot)) {
    if (auto* parent = blockFlowOwner(node)) gFlexTextContainers.insert(slotOf(parent));
  }
  // the row that placed this box's text while it was contents no longer reaches it
  if (changesContents && !contents) resetFlexTextChildren(node);
  markFlexTextContainerDirty(slot);
  if (const auto* parent = blockFlowOwner(node)) markFlexTextContainerDirty(slotOf(parent));
  if (wasHidden && !hidden) {
    for (auto* at = facebook::yoga::resolveRef(node); at; at = at->getOwner())
      at->markDirtyAndPropagate();
  }
  // cached descendant frames can match while their published frames are zero.
  if (!binding.retainFrame &&
      (retained || wasHidden != (YGNodeStyleGetDisplay(node) == YGDisplayNone)))
    forceSubtree(node);
  const bool portal = (gRecord.enums[kKind] & kKindPortal) != 0;
  if (portal != ((gFlags[slot] & kPortal) != 0)) {
    ++gSplitShape;
    if (portal) {
      gFlags[slot] |= kPortal;
      gPortals.insert(slot);
    } else {
      gFlags[slot] &= static_cast<uint8_t>(~kPortal);
      gPortals.erase(slot);
    }
  }
}

// places child at index under parent, moving it off another owner first.
// index counts the parent's children without child, so it is at most that
// count. a node with a measure function takes no children.
void peach_layout_attach(int32_t parentSlot, int32_t childSlot, uint32_t index) {
  YGNodeRef parent = nodeAt(parentSlot, "attach (parent)");
  YGNodeRef child = nodeAt(childSlot, "attach (child)");
  if (!parent || !child) return;
  if (parent == child || YGNodeHasMeasureFunc(parent)) {
    snprintf(gFailure, sizeof gFailure, "attach of slot %d under slot %d, %s", childSlot, parentSlot,
             parent == child ? "itself" : "a measured leaf");
    peach_layout_fail();
    return;
  }
  YGNodeRef owner = YGNodeGetOwner(child);
  if (owner && owner != parent) {
    mutateInsideBoundary(owner, [&] { YGNodeRemoveChild(owner, child); }, true);
    moveLayoutRoots(child, owner, nullptr);
    invalidateSplitHeight(owner);
    ++gSplitShape;
  }
  YGNodeRef current = index < YGNodeGetChildCount(parent) ? YGNodeGetChild(parent, index) : nullptr;
  if (current == child) return;
  if (YGNodeGetOwner(child) == parent) {
    mutateInsideBoundary(parent, [&] { YGNodeRemoveChild(parent, child); }, true);
    invalidateSplitHeight(parent);
    ++gSplitShape;
  }
  const size_t count = YGNodeGetChildCount(parent);
  if (index > count) {
    if (owner == parent) moveLayoutRoots(child, parent, nullptr);
    updateBlockRoots(childSlot);
    snprintf(gFailure, sizeof gFailure, "attach of slot %d at index %u under slot %d, which has %zu other children",
             childSlot, index, parentSlot, count);
    peach_layout_fail();
    return;
  }
  mutateInsideBoundary(parent, [&] { YGNodeInsertChild(parent, child, index); }, true);
  if (owner != parent) moveLayoutRoots(child, nullptr, parent);
  updateBlockRoots(childSlot);
  if (owner && owner != parent) markFlexTextContainerDirty(slotOf(owner));
  if (nodeHasFlexTextState(child)) noteFlexTextContainerFor(parent);
  markFlexTextContainerDirty(parentSlot);
  invalidateSplitHeight(parent);
  ++gSplitShape;
  // a fresh or forced subtree may already be marked before it has an owner.
  // marking its new parent carries that pending read through the new tree.
  markReadbackPath(parent);
}

int32_t* peach_layout_children_input(uint32_t count) {
  gChildrenInput.resize(count);
  return gChildrenInput.data();
}

int32_t* peach_layout_removed_children() {
  return gRemovedChildren.data();
}

uint32_t peach_layout_sync_children(int32_t parentSlot) {
  auto* parent = facebook::yoga::resolveRef(nodeAt(parentSlot, "sync_children"));
  gRemovedChildren.clear();
  if (!parent) return 0;
  auto& desired = gDesiredChildren;
  desired.clear();
  desired.reserve(gChildrenInput.size());
  for (const int32_t slot : gChildrenInput) {
    auto* child = facebook::yoga::resolveRef(nodeAt(slot, "sync_children (child)"));
    if (!child || child == parent || parent->hasOwnMeasureFunc() || (gFlags[slot] & kWantedChild)) {
      if (child) {
        snprintf(gFailure, sizeof gFailure, "invalid child slot %d under slot %d", slot, parentSlot);
        peach_layout_fail();
      }
      for (auto* kept : desired) gFlags[slotOf(kept)] &= static_cast<uint8_t>(~kWantedChild);
      return 0;
    }
    gFlags[slot] |= kWantedChild;
    desired.push_back(child);
  }
  if (parent->getChildren() != desired) {
    ++gSplitShape;
    auto& added = gAddedChildren;
    added.clear();
    for (auto* child : desired) {
      auto* owner = child->getOwner();
      if (owner == parent) continue;
      added.push_back(child);
      if (owner) {
        mutateInsideBoundary(owner, [&] { YGNodeRemoveChild(owner, child); }, true);
        moveLayoutRoots(child, owner, nullptr);
        invalidateSplitHeight(owner);
      }
    }
    for (auto* child : parent->getChildren())
      if (!(gFlags[slotOf(child)] & kWantedChild) && child->getOwner() == parent)
        moveLayoutRoots(child, parent, nullptr);
    mutateInsideBoundary(parent, [&] {
      for (auto* child : parent->getChildren()) {
        const int32_t slot = slotOf(child);
        if (gFlags[slot] & kWantedChild) continue;
        gRemovedChildren.push_back(slot);
        if (child->getOwner() != parent) continue;
        child->resetLayout();
        child->setOwner(nullptr);
        updateBlockRoots(slot);
        const auto dirtied = child->getDirtiedFunc();
        child->setDirtiedFunc(nullptr);
        child->setDirty(true);
        child->setDirtiedFunc(dirtied);
      }
      for (auto* child : added) child->setOwner(parent);
      parent->setChildren(desired);
      parent->markDirtyAndPropagate();
    }, true);
    for (auto* child : added) {
      moveLayoutRoots(child, nullptr, parent);
      updateBlockRoots(slotOf(child));
      if (nodeHasFlexTextState(child)) noteFlexTextContainerFor(parent);
      if (!(gFlags[slotOf(child)] & kFresh)) forceSubtree(child);
    }
    for (int32_t removed : gRemovedChildren) resetFlexTextSlot(removed);
    markFlexTextContainerDirty(parentSlot);
    invalidateSplitHeight(parent);
    markReadbackPath(parent);
  }
  for (const int32_t slot : gChildrenInput)
    gFlags[slot] &= static_cast<uint8_t>(~kWantedChild);
  return static_cast<uint32_t>(gRemovedChildren.size());
}

EMSCRIPTEN_KEEPALIVE int32_t peach_layout_child(int32_t slot, uint32_t index) {
  YGNodeRef parent = nodeAt(slot, "child");
  if (!parent) return -1;
  return index < YGNodeGetChildCount(parent) ? slotOf(YGNodeGetChild(parent, index)) : -1;
}

// a split lays out its subtree as its own root, then its parent lays it out as
// a fixed leaf. its children step aside without YGNodeRemoveChild and
// YGNodeInsertChild, which dirty every owner to the root and clear each
// child's cached layout, so every pass would lay out every path to a split
// again. a split's size is fixed, so no owner reads the children it hides.
void peach_layout_split_hide(int32_t slot) {
  YGNodeRef ref = nodeAt(slot, "split_hide");
  if (!ref) return;
  facebook::yoga::Node* node = facebook::yoga::resolveRef(ref);
  gSplitChildren[slot] = node->getChildren();
  node->setChildren({});
}

void peach_layout_split_show(int32_t slot) {
  YGNodeRef ref = nodeAt(slot, "split_show");
  if (!ref) return;
  facebook::yoga::Node* node = facebook::yoga::resolveRef(ref);
  const auto hidden = gSplitChildren.find(slot);
  if (hidden == gSplitChildren.end()) return;
  node->setChildren(hidden->second);
  gSplitChildren.erase(hidden);
}

void peach_layout_detach(int32_t parentSlot, int32_t childSlot) {
  YGNodeRef parent = nodeAt(parentSlot, "detach (parent)");
  YGNodeRef child = nodeAt(childSlot, "detach (child)");
  if (!parent || !child) return;
  if (YGNodeGetOwner(child) == parent) {
    mutateInsideBoundary(parent, [&] { YGNodeRemoveChild(parent, child); }, true);
    moveLayoutRoots(child, parent, nullptr);
    invalidateSplitHeight(parent);
    updateBlockRoots(childSlot);
    resetFlexTextSlot(childSlot);
    markFlexTextContainerDirty(parentSlot);
    ++gSplitShape;
  }
}

// the owner's slot, or -1
int32_t peach_layout_owner(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "owner");
  if (!node) return -1;
  YGNodeRef owner = YGNodeGetOwner(node);
  return owner ? slotOf(owner) : -1;
}

uint32_t peach_layout_child_count(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "child_count");
  if (!node) return 0;
  return static_cast<uint32_t>(YGNodeGetChildCount(node));
}

// only a leaf with a measure function may be marked dirty by hand
EMSCRIPTEN_KEEPALIVE void peach_layout_mark_dirty(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "mark_dirty");
  if (!node) return;
  peach_layout::releasePreparedParagraph(slot);
  gTextMeasures[slot].cached = false;
  ++gTextMeasures[slot].revision;
  gTextMeasures[slot].baselines = {NAN, NAN};
  gTextRecipes.erase(slot);
  gTextMetadata.erase(slot);
  if (YGNodeHasMeasureFunc(node)) mutateInsideBoundary(node, [&] { YGNodeMarkDirty(node); });
}

EMSCRIPTEN_KEEPALIVE void peach_layout_text_policy(int32_t slot, int policy, double scale) {
  YGNodeRef node = nodeAt(slot, "text_policy");
  if (!node) return;
  auto& record = gTextMeasures[slot];
  if (record.policy == policy && record.scale == scale) return;
  gTextRecipes.erase(slot);
  gTextMetadata.erase(slot);
  peach_layout::releasePreparedParagraph(slot);
  constexpr auto clamped = peach_layout::kMeasureHostClampedWidth;
  if ((record.policy | policy) & clamped)
    YGNodeSetMinContentMeasureFunc(node, policy & clamped ? measureClampedTextMinContent : nullptr);
  record.policy = policy;
  YGNodeSetBaselineFunc(node, (policy & (kMeasureText | peach_layout::kMeasureHost)) ==
      (kMeasureText | peach_layout::kMeasureHost) ? hostBaseline : nullptr);
  record.scale = scale;
  record.cached = false;
  record.baselines = {NAN, NAN};
  ++record.revision;
  if (YGNodeHasMeasureFunc(node)) YGNodeMarkDirty(node);
  if (gLayoutRoots[slot].block) updateBlockDelegate(slot);
}

EMSCRIPTEN_KEEPALIVE void peach_layout_set_host_measure(peach_layout::HostMeasure measure, void* user) {
  if (gHostMeasure == measure && gHostMeasureUser == user) return;
  gHostMeasure = measure;
  gHostMeasureUser = user;
  for (size_t slot = 0; slot < gNodes.size(); ++slot) {
    if (gNodes[slot] && (gTextMeasures[slot].policy & peach_layout::kMeasureHost)) {
      gTextMeasures[slot].cached = false;
      gTextMeasures[slot].baselines = {NAN, NAN};
      ++gTextMeasures[slot].revision;
      YGNodeMarkDirty(gNodes[slot]);
    }
  }
}

EMSCRIPTEN_KEEPALIVE const double* peach_layout_text_baselines(int32_t slot) {
  if (!nodeAt(slot, "text_baselines")) return nullptr;
  return gTextMeasures[slot].baselines.data();
}

EMSCRIPTEN_KEEPALIVE void peach_layout_content_insets(int32_t slot, double* out) {
  peach_layout::contentInsets(slot, out, nullptr);
}

EMSCRIPTEN_KEEPALIVE uint32_t peach_layout_text_revision(int32_t slot) {
  if (!nodeAt(slot, "text_revision")) return 0;
  return gTextMeasures[slot].revision;
}

EMSCRIPTEN_KEEPALIVE void peach_layout_text_recipe(int32_t slot, uint32_t revision,
    double pixel, double epsilon, double textLength, double lineHeight,
    double leading, double adjustment, double trim, double widthPolicy,
    double heightPolicy, double paddingTop, double paddingBottom) {
  if (!nodeAt(slot, "text_recipe")) return;
  if (gTextMeasures[slot].revision != revision || !gTextParagraphs.count(slot)) return;
  gTextRecipes[slot] = {pixel, epsilon, textLength, lineHeight, leading, adjustment, trim,
      static_cast<peach_text::WidthPolicy>(widthPolicy),
      static_cast<peach_text::HeightPolicy>(heightPolicy), paddingTop, paddingBottom};
}

int32_t peach_layout_measure_requests_count() {
  return static_cast<int32_t>(gMeasureRequests.size() / 5);
}

EMSCRIPTEN_KEEPALIVE void peach_layout_supply_measure(int32_t slot, double width, int32_t widthMode,
                                                     float height, int32_t heightMode,
                                                     double measuredWidth, double measuredHeight,
                                                     int32_t cacheable, double insetTop) {
  if (!nodeAt(slot, "supply_measure")) return;
  auto* table = peach_core_txn::sceneNodeTable();
  const auto* record = table ? table->record(table->handle(slot)) : nullptr;
  const auto* text = record ? record->layoutText.get() : nullptr;
  const double firstLineCenter = text ? text->guides[0] + insetTop : NAN;
  const double firstBaseline = text ? text->guides[1] + insetTop : NAN;
  const double lastBaseline = text ? text->guides[2] + insetTop : NAN;
  auto& guides = gVerticalGuides[slot];
  guides.text[0] = firstLineCenter;
  guides.text[1] = firstBaseline;
  guides.text[2] = lastBaseline;
  bool found = false;
  auto& supplied = gSuppliedMeasures[slot];
  for (auto& item : supplied) {
    if (matchValue(item.width, width) &&
        item.widthMode == widthMode &&
        matchValue(item.height, height) &&
        item.heightMode == heightMode) {
      item.measuredWidth = measuredWidth;
      item.measuredHeight = measuredHeight;
      item.cacheable = cacheable != 0;
#ifndef PEACH_NO_SWIFT_LAYOUT
      item.baselines = {firstBaseline, lastBaseline};
      item.firstLineCenter = firstLineCenter;
#endif
      found = true;
      break;
    }
  }
  if (!found) {
    supplied.push_back({width, widthMode, height, heightMode, measuredWidth, measuredHeight, cacheable != 0
#ifndef PEACH_NO_SWIFT_LAYOUT
        , {firstBaseline, lastBaseline}, firstLineCenter
#endif
    });
  }
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (!gSynchronousClientMeasure && slot >= 0 && static_cast<size_t>(slot) < gNodes.size()) {
#else
  if (slot >= 0 && static_cast<size_t>(slot) < gNodes.size()) {
#endif
    YGNodeRef node = gNodes[slot];
    if (node && YGNodeHasMeasureFunc(node)) {
      YGNodeMarkDirty(node);
    }
  }
}

void peach_layout_clear_supplied_measures() {
  gSuppliedMeasures.clear();
  clearMeasureRequests();
}

static void abortUnmeasured() {
  for (size_t i = 0; i < gMeasureRequests.size(); i += 5) {
    const int32_t slot = static_cast<int32_t>(gMeasureRequests[i]);
    if (slot >= 0 && static_cast<size_t>(slot) < gNodes.size()) {
      YGNodeRef node = gNodes[slot];
      if (node && YGNodeHasMeasureFunc(node)) {
        YGNodeMarkDirty(node);
      }
    }
  }
  clearMeasureRequests();
}

void peach_layout_force(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "force");
  if (!node) return;
  gFlags[slot] |= kForced;
  markReadbackPath(node);
}

void peach_layout_force_subtree(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "force_subtree");
  if (!node) return;
  forceSubtree(node);
}

void peach_layout_seen(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "seen");
  if (!node) return;
  clearReadbackFlags(slot, node);
}

// whether yoga's own inputs under the root changed since its last calculation
EMSCRIPTEN_KEEPALIVE int peach_layout_dirty(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "dirty");
  if (!node) return 0;
  if (YGNodeIsDirty(node)) return 1;
  for (const auto& pending : gDirtyBoundaries)
    for (YGNodeRef at = gNodes[pending.first]; at; at = YGNodeGetOwner(at))
      if (at == node) return 1;
  return 0;
}

void peach_layout_calculate(int32_t rootSlot, float width, float height, int direction) {
  gTextLineRecords.clear();
  clearMeasureRequests();
  gHostMeasureFailed = false;
  YGNodeRef root = nodeAt(rootSlot, "calculate");
  if (!root) return;
  YGNodeStyleSetWidth(root, width);
  YGNodeStyleSetHeight(root, height);
  calculateWithFieldsets(root, width, height, static_cast<YGDirection>(direction));
  if (failedHostMeasure()) return;
  flushTextMetadata();
  if (!gMeasureRequests.empty()) return;
  for (int pass = 0; pass < 4; ++pass) {
    const bool aligned = alignGuides(root);
    const bool vertical = alignVerticalGuides(root);
    const bool placed = placeCentered(root);
    if (!aligned && !placed && !vertical) break;
    calculateWithFieldsets(root, width, height, static_cast<YGDirection>(direction));
    if (failedHostMeasure()) return;
    flushTextMetadata();
    if (!gMeasureRequests.empty()) return;
  }
  if (!gViewportFixed.empty()) {
    placeViewportFixed(root, width, height);
    if (!gMeasureRequests.empty() || gHostMeasureFailed)
      facebook::yoga::invalidateContentMeasurements();
    if (failedHostMeasure()) return;
    flushTextMetadata();
  }
}

static void calculateWithPlacements(int32_t slot, float width, float height, int direction,
                                    SwiftTextPlacements* placements) {
  auto* outerPlacements = std::exchange(gSwiftTextPlacements, placements);
  peach_layout_calculate(slot, width, height, direction);
  gSwiftTextPlacements = outerPlacements;
}

static bool publishSwiftTextPlacements(const SwiftTextPlacements& placements) {
  // publish the placed fit after all speculative size and line probes settle.
  for (const auto& [child, placement] : placements) {
    YGNodeRef node = gNodes[child];
    if (!node || YGNodeLayoutGetWidth(node) != static_cast<float>(placement.placedWidth) ||
        YGNodeLayoutGetHeight(node) != static_cast<float>(placement.placedHeight)) continue;
    if (!peach_layout_run_client(peach_layout::kClientPublishFittedText, child, placement.width,
          placement.widthMode, placement.height, placement.heightMode)) return false;
  }
  return true;
}

EMSCRIPTEN_KEEPALIVE void peach_layout_run(uint64_t rootHandle, float width, float height,
                                           int direction, int apply) {
  const int32_t rootSlot = static_cast<uint32_t>(rootHandle);
  YGNodeRef root = nodeAt(rootSlot, "run");
  if (!root) return;
  if (gBindings[rootSlot].node != rootHandle) {
    snprintf(gFailure, sizeof gFailure, "run got stale node handle for slot %d", rootSlot);
    peach_layout_fail();
    return;
  }
  const auto swift = [](int32_t slot) {
#ifndef PEACH_NO_SWIFT_LAYOUT
    return gSwift.read(slot).kind != peach_swift::kNone;
#else
    return false;
#endif
  };
  auto& plan = gSplitPlans[rootSlot];
  if (plan.shape != gSplitShape) {
    const auto reaches = [&](auto&& self, const facebook::yoga::Node* node, int depth) -> bool {
      if (depth <= 0) return true;
      const auto slot = slotOf(node);
      auto& height = gSplitSubtreeHeights[slot];
      if (swift(slot)) {
        height = 0;
        return false;
      }
      if (height >= 0) return height >= depth;
      if (-height - 1 >= depth) return true;
      const auto split = gSplitChildren.find(slot);
      const auto& children = split == gSplitChildren.end() ? node->getChildren() : split->second;
      int longest = 0;
      for (const auto* child : children) {
        if (self(self, child, depth - 1)) {
          height = static_cast<int8_t>(-depth - 1);
          return true;
        }
        longest = std::max(longest, 1 + gSplitSubtreeHeights[slotOf(child)]);
      }
      height = static_cast<int8_t>(longest);
      return false;
    };
    plan.picks.clear();
    std::vector<int32_t> chain;
    const auto visit = [&](auto&& self, YGNodeRef node, int depth, int floor, bool exhausted) -> void {
      const int32_t slot = slotOf(node);
      chain.push_back(slot);
      if (!exhausted && depth - floor >= kSplitDepth) {
        exhausted = true;
        for (int at = std::min(depth, floor + kSplitDepth - 1); at > floor; --at) {
          const int32_t candidate = chain[at];
          if ((gFlags[candidate] & kPortal) || swift(candidate) ||
              std::isnan(gFixedSizes[candidate].width) || !YGNodeGetChildCount(gNodes[candidate])) continue;
          floor = at;
          exhausted = false;
          if (std::none_of(plan.picks.begin(), plan.picks.end(), [candidate](const Split& split) {
                return split.slot == candidate;
              })) plan.picks.push_back({candidate, at});
          break;
        }
      }
      if (!exhausted && !swift(slot)) {
        for (auto* child : facebook::yoga::resolveRef(node)->getChildren()) {
          if (reaches(reaches, child, floor + kSplitDepth - depth - 1))
            self(self, child, depth + 1, floor, exhausted);
        }
      }
      chain.pop_back();
    };
    visit(visit, root, 0, 0, false);
    std::stable_sort(plan.picks.begin(), plan.picks.end(), [](const Split& a, const Split& b) {
      return a.depth > b.depth;
    });
    plan.shape = gSplitShape;
  }
  // measurement may lay out attachment subtrees, which can invalidate the plan
  const auto splits = plan.picks;
  const auto calculate = [apply](int32_t slot, float width, float height, int direction) {
    SwiftTextPlacements placements;
    bool success = true;
    for (int pass = 0; pass < 64; ++pass) {
#ifndef PEACH_NO_SWIFT_LAYOUT
      const bool prevSync = std::exchange(gSynchronousClientMeasure, true);
      gSyncClientMeasureFailed = false;
#endif
      calculateWithPlacements(slot, width, height, direction, apply ? &placements : nullptr);
#ifndef PEACH_NO_SWIFT_LAYOUT
      gSynchronousClientMeasure = prevSync;
#endif
#ifdef PEACH_NO_SWIFT_LAYOUT
      if (!peach_layout_run_client(1, slot, 0, 0, 0, 0)) { success = false; break; }
#else
      peach_layout_text_lines_drain();
      if (gHasFailure || gSyncClientMeasureFailed) { success = false; break; }
#endif
      if (gMeasureRequests.empty()) break;
      const auto requests = gMeasureRequests;
      for (size_t index = 0; index < requests.size(); index += 5)
        if (!peach_layout_run_client(0, requests[index], requests[index + 1], requests[index + 2],
              requests[index + 3], requests[index + 4])) { success = false; break; }
      if (!success) break;
    }
    if (success && gMeasureRequests.empty()) success = publishSwiftTextPlacements(placements);
    peach_layout_clear_supplied_measures();
    return success;
  };
  std::vector<int32_t> hidden;
  bool success = true;
  for (const auto& split : splits) {
    int inherited = direction;
    for (YGNodeRef at = gNodes[split.slot]; at; at = YGNodeGetOwner(at)) {
      const auto own = YGNodeStyleGetDirection(at);
      if (own != YGDirectionInherit) { inherited = own; break; }
    }
    const FixedSize size = gFixedSizes[split.slot];
    if (!calculate(split.slot, size.width, size.height, inherited)) { success = false; break; }
    if (apply) {
      peach_layout_force(split.slot);
      peach_layout_seen(split.slot);
      if (YGNodeGetChildCount(gNodes[split.slot]))
        peach_layout_force(slotOf(YGNodeGetChild(gNodes[split.slot], 0)));
      if (!peach_layout_run_client(2, split.slot, 0, 0, 0, 0)) { success = false; break; }
    }
    peach_layout_split_hide(split.slot);
    hidden.push_back(split.slot);
  }
  if (success && calculate(rootSlot, width, height, direction) && apply && !splits.empty())
    peach_layout_run_client(2, rootSlot, 0, 0, 0, 0);
  for (int32_t slot : hidden) peach_layout_split_show(slot);
}

float* peach_layout_computed(int32_t slot) {
  YGNodeRef node = nodeAt(slot, "computed");
  if (!node) return nullptr;
  const auto frame = computedFrame(slot, node);
  std::copy(frame.begin(), frame.end(), gScratch);
  return gScratch;
}

static void preserveCenteredSwiftTextWidth(YGNodeRef node, const TextMeasure& measure,
                                           double& x, double& width) {
  if (!(measure.policy & kMeasureZeroProposal) || !measure.cached ||
      width == measure.width || width != static_cast<float>(measure.width) ||
      YGNodeStyleGetWidth(node).unit != YGUnitAuto ||
      YGNodeStyleGetPositionType(node) == YGPositionTypeAbsolute) return;
  const YGNodeRef parent = YGNodeGetOwner(node);
  if (!parent || YGNodeStyleGetFlexWrap(parent) != YGWrapNoWrap) return;
  const auto direction = YGNodeStyleGetFlexDirection(parent);
  if (direction != YGFlexDirectionColumn && direction != YGFlexDirectionColumnReverse) return;
  auto alignment = YGNodeStyleGetAlignSelf(node);
  if (alignment == YGAlignAuto) alignment = YGNodeStyleGetAlignItems(parent);
  if (alignment != YGAlignCenter) return;

  // retain the measured width before yoga narrowed it, when the placement is
  // centered in the parent's frame and carries no net inset or offset.
  const float parentWidth = YGNodeLayoutGetWidth(parent);
  if (parentWidth == width || x != (parentWidth - static_cast<float>(width)) / 2) return;
  width = measure.width;
  x = (parentWidth - width) / 2;
}

#ifndef PEACH_NO_SWIFT_LAYOUT
// whether this view or one inside it was on screen before. moving a view into a new stack rebuilds
// its layout node, so the scene's record answers
static bool holdsPlacedView(const facebook::yoga::Node* node) {
  auto* table = peach_core_txn::sceneNodeTable();
  const int32_t slot = slotOf(node);
  const auto* record = table->record(table->handle(slot));
  return (record && record->lastLayout(peach_scene::scene_doubles + slot * peach_scene::kF64Stride)) ||
      std::ranges::any_of(node->getChildren(), holdsPlacedView);
}
#endif

#ifndef PEACH_NO_SWIFT_LAYOUT
static void findMovers() {
  gAnimated.clear();
  gMovers.clear();
  if (gDepartures.empty()) return;
  peach_swift_animation::eachDimension([](peach_node view, uint64_t started) {
    const int32_t slot = peach_core_txn::sceneNodeTable()->resolve(view);
    if (slot < 0 || !gNodes[slot]) return;
    const auto oldest = [started](auto& found, int32_t at) {
      auto& commit = found.try_emplace(at, started).first->second;
      commit = std::min(commit, started);
    };
    oldest(gAnimated, slot);
    for (auto* at = gNodes[slot]; at; at = YGNodeGetOwner(at)) oldest(gMovers, slotOf(at));
  });
}

// how far the animations carry a leaving view this pass
static Move carried(int32_t slot, bool model) {
  const auto departure = gDepartures.find(slot);
  if (departure == gDepartures.end() || gWalk.size() < 2) return {};
  auto& places = departure->second;
  const uint64_t left = peach_swift_animation::leftAt(peach_core_txn::sceneNodeTable()->handle(slot));
  const auto running = [left](const auto& found, size_t index) {
    const auto entry = found.find(slotOf(gWalk[index].node));
    return entry != found.end() && entry->second <= left;
  };
  Move by{};
  // `now` is a place inside the stack at `inside`
  const auto step = [&](size_t level, int32_t placed, size_t inside, const Move& now) {
    if (level < places.size() && places[level].slot != placed) places.resize(level);
    if (level == places.size()) places.push_back({placed});
    auto& place = places[level];
    if (model || !peach_swift_animation::presentsLayout()) place.rest = now;
    if (model) return;
    // an animated ancestor offers everything inside it a new size
    bool rides = running(gMovers, inside);
    for (size_t above = inside; !rides && above > 0;) rides = running(gAnimated, --above);
    for (size_t axis = 0; axis < 2; ++axis) {
      // a step moves the drawing and its lead on the rest place alike. a jump moves only the
      // drawing and a new target only the lead, so the smaller one is the step
      const double lead = now[axis] - place.rest[axis];
      const double moved = now[axis] - place.drawn[axis], gained = lead - place.ahead[axis];
      if (rides && !std::isnan(moved) && !std::isnan(gained))
        by[axis] += std::abs(moved) < std::abs(gained) ? moved : gained;
      place.drawn[axis] = now[axis];
      place.ahead[axis] = lead;
    }
  };
  size_t at = gWalk.size() - 2, level = 0;
  const int32_t owner = slotOf(gWalk[at].node);
  step(level++, -1, at, contentOrigin(owner));
  for (; at > 0 && layerlessSwift(slotOf(gWalk[at].node)); --at) {
    const int32_t stack = slotOf(gWalk[at].node);
    const double* old = peach_scene::scene_doubles + stack * peach_scene::kF64Stride;
    step(level++, stack, at - 1, {old[0] + gWalk[at].dx - gWalk[at - 1].dx, old[1] + gWalk[at].dy - gWalk[at - 1].dy});
  }
  return by;
}
#endif

// walks the tree under root in pre-order and records every node whose layout
// the engine must read: fresh and forced nodes and those Yoga gave a new
// layout. a node inside a display:none subtree reads as zero, which is the
// layout Yoga defines for it; zeroing leaves its descendants dirty, so their
// own results are never current. a portal records its position in the walk
// instead, since its frame comes from its host. after a node's subtree, an
// exit record follows when anything in it was written. returns the record
// count; peach_layout_readback_records gives their address. a root that keeps
// its origin commits at the position it holds, as yoga-layout.ts computeLayout
// preserveRootOrigin lays out a local root inside adopted geometry.
static uint32_t readback(int32_t rootSlot, int keepOrigin, std::vector<peach_layout::NativeFrame>* frames) {
  // portal geometry comes from its host, which can change in another branch.
  // resolve every live portal even when yoga cached its entire owning branch.
  if (gReadbackHeld) {
    snprintf(gFailure, sizeof gFailure, "a readback of slot %d over one held for javascript",
             rootSlot);
    peach_layout_fail();
    return 0;
  }
  if (!frames)
    for (const int32_t slot : gPortals) markReadbackPath(gNodes[slot]);
  gReadbackRoot = rootSlot;
  gReadback.clear();
  gCommits.clear();
  gWalk.clear();
  YGNodeRef root = nodeAt(rootSlot, "readback");
  if (!root) return 0;
  ++gReadbackStamp;
#ifndef PEACH_NO_SWIFT_LAYOUT
  const bool model = !gSwiftNodes.empty() && peach_swift_animation::readsModelLayout();
  const bool presenting = !gTransitionRoots.empty() && peach_swift_animation::presentsLayout();
  // a cached stack can move without laying out its children. visit the paths to
  // the drawings it left in place, including the pass that settles the stack.
  for (int32_t slot : gTransitionRoots) peach_layout_force(slot);
  findMovers();
#endif
  gReadingBack = true;
  gWalk.push_back({root, 0, false, false});
  bool entering = true;
  const auto layerless = []([[maybe_unused]] int32_t slot) {
#ifdef PEACH_NO_SWIFT_LAYOUT
    return false;
#else
    return layerlessSwift(slot);
#endif
  };
  while (!gWalk.empty()) {
    Frame& frame = gWalk.back();
    auto* node = facebook::yoga::resolveRef(frame.node);
    const int32_t slot = slotOf(node);
    if (entering) {
      // a detached native view keeps its published frames until reattached, at its place in the
      // host while the stacks it left move
      if (gBindings[slot].retainFrame) {
#ifndef PEACH_NO_SWIFT_LAYOUT
        const auto by = carried(slot, model);
        frame.dx -= by[0];
        frame.dy -= by[1];
#endif
        if (frame.dx != 0 || frame.dy != 0) {
          const double* old = peach_scene::scene_doubles + slot * peach_scene::kF64Stride;
          gCommits.push_back(
              {slot, gBindings[slot].tag, {old[0] - frame.dx, old[1] - frame.dy, old[2], old[3]}});
        }
        clearReadbackFlags(slot, node);
        gFlags[slot] &= static_cast<uint8_t>(~kPendingReadback);
        entering = false;
#ifndef PEACH_NO_SWIFT_LAYOUT
        if (gDepartingMatches.contains(slot)) {
          frame.dx = frame.dy = 0;
          continue;
        }
#endif
        gWalk.pop_back();
        continue;
      }
      [[maybe_unused]] const double dx = frame.dx, dy = frame.dy;
      if (!layerless(slot)) frame.dx = frame.dy = 0;
      if (node->style().display() == facebook::yoga::Display::None) frame.hidden = true;
      // yoga leaves descendants untouched when their constraints match. a new
      // layout, zeroed or not, only reaches a node through its owner's layout,
      // and every forced, fresh or portal node marks its owners, so a hidden
      // branch holding none of them below an unmarked node is skipped as well
      if (!(gFlags[slot] & kPendingReadback) && !node->getHasNewLayout()) {
        gWalk.pop_back();
        entering = false;
        continue;
      }
      if (gFlags[slot] & kPortal) {
        gReadback.push_back({slot * 4 + kOpPortal, 0, 0, 0, 0});
      } else if ((gFlags[slot] & (kFresh | kForced)) || node->getHasNewLayout()) {
        Binding& binding = gBindings[slot];
        const auto box = frame.hidden ? std::array<float, 4>{} : computedFrame(slot, node);
        double x = box[0], y = box[1], width = box[2], height = box[3];
        if (!frame.hidden && binding.preciseOrigin) {
          const auto& origin = gPreciseLayoutOrigins[binding.preciseOrigin - 1];
          x = origin.x;
          y = origin.y;
        }
        bool mountedFrame = false;
#ifndef PEACH_CORE_ABI
        const auto& device = peach_core_scene::sceneDevice();
        mountedFrame = device.personality == PEACH_PERSONALITY_IOS && device.scale > 0 &&
                       peach::one::isOneSlot(slot);
        if (mountedFrame) {
          peach_layout::snapMountedAxis(x, width, device.scale);
          peach_layout::snapMountedAxis(y, height, device.scale);
        }
#endif
        if (binding.snapIntrinsicHeight) height = roundFrame(height, binding.point);
        if (!frame.hidden && !binding.preciseOrigin && binding.scale == 0)
          preserveCenteredSwiftTextWidth(node, gTextMeasures[slot], x, width);
        using namespace peach_scene;
        const double* old = scene_doubles + slot * kF64Stride;
#ifndef PEACH_NO_SWIFT_LAYOUT
        if (model) {
          const bool outermost = gWalk.size() > 1 && !gWalk[gWalk.size() - 2].inserted;
          // a new stack around a view already on screen moves with it, and only the views added inside
          // start at their destination (RAN iOS 27.0: a bar given a background and a row as the
          // keyboard rises). a returning exit is held already, whatever it contains
          frame.inserted = !binding.hasFrame &&
              !(outermost && !gTransitionRoots.contains(slot) && holdsPlacedView(node));
          if (frame.inserted && !frame.hidden && outermost && gSwiftNodes.contains(slot)) {
            gTransitionRoots.insert(slot);
          } else if (!frame.inserted && (gFlags[slot] & kForced) && gTransitionRoots.contains(slot)) {
            // compare on the device grid. undoing a stack's fractional translation
            // must not turn an unrelated update into a new destination.
            if (roundFrame(x, binding.point) != roundFrame(old[0] - dx, binding.point) ||
                roundFrame(y, binding.point) != roundFrame(old[1] - dy, binding.point))
              gTransitionRoots.erase(slot);
          }
        } else if ((gFlags[slot] & kForced) && !gTransitionRoots.empty()) {
          if (!presenting) gTransitionRoots.erase(slot);
          else if (!frame.hidden && gTransitionRoots.contains(slot)) {
            // an inserted view is already at its destination in the enclosing host.
            x = old[0] - dx;
            y = old[1] - dy;
          }
        }
#endif
        const bool origin = keepOrigin && slot == rootSlot;
        const bool css = gFlags[slot] & kCssLayout;
        binding.stamp = gReadbackStamp;
        if (observesFrame(slot, binding)) {
          // fabric frames stay on the device grid after yoga's float32 result.
          // a list section lays out unrounded so its cells round from the
          // collection view's own origin, while its frame takes the grid
          // point that origin rounds to
          const bool raw = css || binding.scale == 0 || (binding.rules & kRuleSnapped);
          const bool section = binding.rules & kRuleSection;
          if (section) binding.memo[0] = y;
          double* placed = binding.pending;
          placed[0] = origin ? old[0] : raw ? x : roundFrame(x, binding.scale);
          placed[1] = origin ? old[1] : raw ? y : roundFrame(
              section ? peach_layout::snapHalfPixel(y, binding.scale) : y, binding.scale);
          placed[2] = raw ? width : roundFrame(width, binding.scale);
          placed[3] = raw ? height : roundFrame(height, binding.scale);
          if (binding.rules && gFrameRules) gFrameRules(slot, binding.rules, placed);
          gReadback.push_back({slot * 4 + kOpWrite, placed[0], placed[1], placed[2], placed[3]});
          gReadback.back().marks = syncDirection(slot);
          if (layerless(slot)) {
            frame.dx += placed[0] - old[0];
            frame.dy += placed[1] - old[1];
          }
        } else {
          // css block and inline layout keep blink's 1/64 layout unit
          const double scale = mountedFrame ? 0 :
              (css || gBlock[slot] || peach_layout::inBlockFlow(slot)) ? 64 : binding.scale;
          double commitX = origin ? old[0] : roundFrame(x, scale);
          double commitY = origin ? old[1] : roundFrame(y, scale);
          if (!origin && scale == 0 && binding.point > 0 &&
              peach_style_store::layoutStyleFlag(slot, peach_style_store::field("_pixelSnapped"))) {
            const auto floorPixel = [point = binding.point](double value) {
              return std::floor(peach_layout::snapHalfPixel(value, point) * point + 1e-6) / point;
            };
            commitX = floorPixel(x);
            commitY = peach_style_store::layoutStyleFlag(slot, peach_style_store::field("_uikitLabel"))
                ? roundFrame(y, binding.point) : floorPixel(y);
          }
          Commit commit{slot, binding.tag, {
              commitX, commitY,
              roundFrame(width, scale), roundFrame(height, scale)}};
          bool changed = false;
          for (int lane = 0; lane < 4; ++lane) {
            changed = changed || old[lane] != commit.frame[lane];
            binding.pending[lane] = commit.frame[lane];
          }
          if (changed) gCommits.push_back(commit);
          if (layerless(slot)) {
            frame.dx += commit.frame[0] - old[0];
            frame.dy += commit.frame[1] - old[1];
          }
          if (frames)
            frames->push_back({slot, changed, (gFlags[slot] & (kForced | kFresh)) != 0,
                {old[0], old[1], old[2], old[3]}});
          // only moved nodes and first frames need javascript notifications.
          if (changed || !binding.hasFrame) {
            const auto marks = syncDirection(slot);
            if (!frames) gReadback.emplace_back(slot * 4 + kOpCommitted, changed, 0, 0, 0).marks = marks;
          }
        }
        ++peach::diagnostics::tenant[kLayoutNodeFrames];
        binding.hasFrame = true;
        clearReadbackFlags(slot, node);
        frame.wrote = true;
      }
    }
    facebook::yoga::Node* next = nullptr;
#ifndef PEACH_NO_SWIFT_LAYOUT
    if (gBindings[slot].retainFrame) {
      const auto& matches = gDepartingMatches.at(slot);
      while (!next && frame.next < matches.size()) {
        const int32_t match = matches[frame.next++];
        if (peach_layout::holdsNode(match)) next = facebook::yoga::resolveRef(gNodes[match]);
      }
      if (next) {
        gWalk.push_back({next, 0, false, false});
        entering = true;
        continue;
      }
      gDepartingMatches.erase(slot);
    }
#endif
    const auto& children = node->getChildren();
    while (!gBindings[slot].retainFrame && frame.next < children.size()) {
      auto* child = children[frame.next++];
      if (!(gFlags[slotOf(child)] & kPendingReadback) && !child->getHasNewLayout()) continue;
      next = child;
      break;
    }
    if (next) {
      gWalk.push_back({next, 0, frame.hidden, false, false, frame.dx, frame.dy});
      entering = true;
      continue;
    }
    const bool wrote = frame.wrote;
    if (wrote && (gBindings[slot].observers & kObserveExit))
      gReadback.push_back({slot * 4 + kOpExit, 0, 0, 0, 0});
    gFlags[slot] &= static_cast<uint8_t>(~kPendingReadback);
    gWalk.pop_back();
    if (wrote && !gWalk.empty()) gWalk.back().wrote = true;
    entering = false;
  }
  gReadingBack = false;
  return static_cast<uint32_t>(gReadback.size());
}

EMSCRIPTEN_KEEPALIVE uint32_t peach_layout_readback(int32_t rootSlot, int keepOrigin) {
  return readback(rootSlot, keepOrigin, nullptr);
}

// damage observers read the old tree after readback and before this batch.
// commit uses the owner's latest generation counters, then returns their new
// values so later javascript mutations share the same monotonic sequences.
EMSCRIPTEN_KEEPALIVE double* peach_layout_commit(double paintGen, double boundsGen,
                                                 double retainedArea) {
  int changed = 0;
  for (const Commit& commit : gCommits) {
    if (peach_scene::scene_integers[commit.slot * peach_scene::kI32Stride +
                                    peach_scene::kTag] != commit.tag) continue;
    const double* lanes = peach_scene::scene_doubles + commit.slot * peach_scene::kF64Stride;
    [[maybe_unused]] const bool sized = lanes[peach_scene::kWidth] != commit.frame[2] ||
        lanes[peach_scene::kHeight] != commit.frame[3];
    peach_scene::commitLayout(commit.slot, commit.frame, retainedArea, paintGen, boundsGen);
#ifndef PEACH_CORE_ABI
    if (sized && commit.frame[3] > 0) {
      if (auto fn = peach_layout::controllerHooks().onNodeLayout)
        fn(peach_core_scene::sceneSlots().handle(commit.slot), commit.slot);
    }
    peach_text_input::notifyDriveLayoutChanged(commit.slot);
#endif
    ++changed;
  }
  gCommits.clear();
  gCommitResult[0] = changed;
  gCommitResult[1] = paintGen;
  gCommitResult[2] = boundsGen;
  return gCommitResult;
}

// the records' address. `watch` first marks each record whose node takes a
// new origin, or keeps it and takes a new size, against the frame the scene
// holds, for a caller damaging what moves before the commit replaces it
Readback* peach_layout_readback_records(int watch) {
  using namespace peach_layout;
  if (watch) for (Readback& record : gReadback) {
    const int kind = record.op & 3;
    if (kind == kOpCommitted && record.x != 0) record.marks |= kMarkMoving;
    if (kind != kOpWrite) continue;
    const double* old = peach_scene::scene_doubles + (record.op >> 2) * peach_scene::kF64Stride;
    if (old[0] != record.x || old[1] != record.y) record.marks |= kMarkMoving;
    else if (old[2] != record.width || old[3] != record.height) record.marks |= kMarkResized;
  }
  return gReadback.data();
}

// the record count of the readback a native frame held for javascript's
// layout of `rootSlot`, taking it, or -1 when none is held for that root
int32_t peach_layout_readback_take(int32_t rootSlot) {
  if (!peach_layout::hasHeldReadback(rootSlot)) return -1;
  gReadbackHeld = false;
  return static_cast<int32_t>(gReadback.size());
}

// the text metric policy for the measure, paint and selection paths that
// still run in javascript; native/text/metric_policy.h holds each rule

EMSCRIPTEN_KEEPALIVE double peach_text_ceil_physical_pixels(double pixels) {
  return peach_text::ceilPhysicalPixels(pixels);
}

double peach_text_fabric_attachment_extent(double extent, double scale) {
  return peach_text::fabricAttachmentExtent(extent, scale);
}

double peach_text_android_font_size(double fontSize, double ratio, int size,
    double scale) {
  return peach_text::androidFontSize(fontSize, ratio,
      static_cast<peach_text::AndroidTextSize>(size), scale);
}

double peach_text_ios_fitted_font_size(double fontSize, double ratio) {
  return peach_text::iosFittedFontSize(fontSize, ratio);
}

double peach_text_android_line_height(double lineHeight, double scale) {
  return peach_text::androidLineHeight(lineHeight, scale);
}

EMSCRIPTEN_KEEPALIVE const double* peach_text_android_system_metrics(double fontPixels,
    double pixel, double lineHeight, int includeFontPadding) {
  static double result[5];
  const auto metrics = peach_text::androidSystemMetrics(fontPixels, pixel, lineHeight,
      includeFontPadding != 0);
  result[0] = metrics.ascent;
  result[1] = metrics.descent;
  result[2] = metrics.height;
  result[3] = metrics.paddingTop;
  result[4] = metrics.paddingBottom;
  return result;
}

double peach_text_ios_system_adjustment(double fontSize) {
  return peach_text::iosSystemLineHeightAdjustment(fontSize);
}

double peach_text_ios_system_trim(double fontSize, double pixel) {
  return peach_text::iosSystemMeasuredHeightTrim(fontSize, pixel);
}

double peach_text_ios_system_line_height(double fontSize) {
  return peach_text::iosSystemLineHeight(fontSize);
}

EMSCRIPTEN_KEEPALIVE double peach_text_ios_natural_line_height(double ascender, double descender,
    double unitsPerEm, double fontSize) {
  return peach_text::iosNaturalLineHeight(ascender, descender, unitsPerEm, fontSize);
}

EMSCRIPTEN_KEEPALIVE double peach_text_ios_emoji_ascent(double fontSize, int systemFont) {
  return peach_text::iosEmojiMetrics(fontSize, systemFont != 0).ascent;
}

EMSCRIPTEN_KEEPALIVE double peach_text_ios_emoji_descent(double fontSize, int systemFont) {
  return peach_text::iosEmojiMetrics(fontSize, systemFont != 0).descent;
}

EMSCRIPTEN_KEEPALIVE const char* peach_layout_take_error() {
  if (!gHasFailure) return nullptr;
  gHasFailure = false;
  return gFailure;
}

#ifndef PEACH_NO_SWIFT_LAYOUT
EMSCRIPTEN_KEEPALIVE void peach_layout_text_lines_drain() {
  for (const auto& record : gTextLineRecords)
    peach_text::restoreLayoutTextLines(record.slot, record.height);
  gTextLineRecords.clear();
}
#endif

}  // extern "C"

bool peach_layout::setCenteredPlacement(uint64_t owner, const peach_scene_centered_record* inputs) {
  const auto slot = peach_core_txn::sceneNodeTable()->resolve(owner);
  if (slot < 0) return false;
  if (inputs) {
    auto& placement = gCenteredPlacements[slot];
    const auto& current = placement.inputs;
    if (placement.owner != owner) placement = CenteredPlacement{};
    else if (current.leading == inputs->leading && current.trailing == inputs->trailing &&
        current.margin == inputs->margin && current.width == inputs->width &&
        current.gap == inputs->gap) return false;
    placement.owner = owner;
    placement.inputs = *inputs;
  } else if (!gCenteredPlacements.erase(slot)) {
    return false;
  }
  peach_layout_encoded(slot, 0, 0, 0);
  return true;
}

bool peach_layout::setAvoidanceOverride(int32_t ownerSlot, uint64_t& targetHandle, int behavior,
                                        double bottom, double initialHeight) {
  const bool clear = behavior < 0 || bottom <= 0 || (behavior == 0 && initialHeight <= 0);
  int32_t targetSlot = -1;
  uint64_t nextHandle = 0;
  if (!clear && ownerSlot >= 0 && ownerSlot < static_cast<int32_t>(gNodes.size()) && gNodes[ownerSlot]) {
    YGNodeRef root = gNodes[ownerSlot];
    if (behavior == 1) {
      if (YGNodeGetChildCount(root) > 0) targetSlot = slotOf(YGNodeGetChild(root, 0));
    } else {
      targetSlot = ownerSlot;
    }
    if (targetSlot >= 0 && targetSlot < static_cast<int32_t>(gNodes.size()) && gNodes[targetSlot])
      nextHandle = peach_core_txn::sceneNodeTable()->handle(targetSlot);
    else
      targetSlot = -1;
  }
  bool clearedPrev = false;
  if (targetHandle != 0 && targetHandle != nextHandle)
    clearedPrev = clearAvoidanceOverride(targetHandle);
  if (clear || targetSlot < 0 || nextHandle == 0) return clearedPrev;

  const auto existing = gAvoidanceOverrides.find(targetSlot);
  if (existing != gAvoidanceOverrides.end() &&
      existing->second.node == nextHandle &&
      existing->second.behavior == behavior &&
      existing->second.bottom == bottom &&
      existing->second.initialHeight == initialHeight) {
    targetHandle = nextHandle;
    return clearedPrev;
  }
  AvoidanceOverride next{nextHandle, behavior, bottom, initialHeight};
  if (existing != gAvoidanceOverrides.end() && existing->second.node == nextHandle) {
    if (existing->second.behavior == behavior && existing->second.hasOrig) {
      next.hasOrig = true;
      next.origHeight = existing->second.origHeight;
      next.origFlex = existing->second.origFlex;
      next.origPositionBottom = existing->second.origPositionBottom;
      next.origPaddingBottom = existing->second.origPaddingBottom;
    } else {
      restoreAvoidanceOriginal(gNodes[targetSlot], existing->second);
      captureAvoidanceOriginal(gNodes[targetSlot], next);
    }
  } else {
    captureAvoidanceOriginal(gNodes[targetSlot], next);
  }
  gAvoidanceOverrides[targetSlot] = next;
  targetHandle = nextHandle;
  applyAvoidanceOverride(gNodes[targetSlot], next);
  facebook::yoga::resolveRef(gNodes[targetSlot])->markDirtyAndPropagate();
  gAvoidanceLayoutDirty = true;
  return true;
}

bool peach_layout::clearAvoidanceOverride(uint64_t& targetHandle) {
  const uint64_t prev = std::exchange(targetHandle, 0);
  if (prev == 0) return false;
  const int32_t prevSlot = peach_core_txn::sceneNodeTable()->resolve(prev);
  if (prevSlot < 0) return false;
  return clearAvoidanceAt(prevSlot, prev);
}

bool peach_layout::consumeAvoidanceLayoutDirty() {
  return std::exchange(gAvoidanceLayoutDirty, false);
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_layout_centered(
    uint64_t owner, uint64_t leading, uint64_t trailing, double margin, double width, double gap) {
  const peach_scene_centered_record inputs{leading, trailing, margin, width, gap};
  return peach_layout::setCenteredPlacement(owner, width < 0 ? nullptr : &inputs);
}

bool peach_layout::calculateFrame(int32_t rootSlot, float width, float height, int direction) {
  SwiftTextPlacements placements;
  calculateWithPlacements(rootSlot, width, height, direction, &placements);
  if (gMeasureRequests.empty() && publishSwiftTextPlacements(placements)) return true;
  abortUnmeasured();
  // the retry must place these leaves again even if it lands at the same size.
  for (const auto& [slot, placement] : placements)
    if (gNodes[slot]) facebook::yoga::resolveRef(gNodes[slot])->markDirtyAndPropagate();
  return false;
}

#ifndef PEACH_NO_SWIFT_LAYOUT
// the centered placement of the view at `slot` as six doubles: whether it
// has one, its leading and trailing peers' tags (-1 for none), margin, width
// and gap
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_layout_centered_read(int slot) {
  static double out[6];
  const auto* center = peach_layout::centeredPlacement(slot);
  out[0] = center != nullptr;
  if (!center) return out;
  auto* table = peach_core_txn::sceneNodeTable();
  const auto tag = [&](peach_node node) {
    const auto* record = table->record(node);
    return record ? record->tag : -1;
  };
  out[1] = tag(center->leading);
  out[2] = tag(center->trailing);
  out[3] = center->margin;
  out[4] = center->width;
  out[5] = center->gap;
  return out;
}

// the hook placement of the view at `slot` as six doubles: the mask of the
// edges it sets (-1 when it holds none), then left, right, top, width, height
extern "C" EMSCRIPTEN_KEEPALIVE const double* peach_layout_hook_placement_read(int slot) {
  static double out[6];
  auto* table = peach_core_txn::sceneNodeTable();
  const auto* record = table->record(table->handle(slot));
  out[0] = -1;
  if (!record || !record->hookPlacement) return out;
  const auto& placement = *record->hookPlacement;
  out[0] = placement.mask;
  for (unsigned i = 0; i < 5; ++i) out[1 + i] = placement.values[i];
  return out;
}

// centers the view at `slot` between the views at its peer slots (-1 for
// none) and marks it encoded; 1 when the placement changed
extern "C" EMSCRIPTEN_KEEPALIVE int peach_layout_center(
    int slot, int leading, int trailing, double margin, double width, double gap) {
  if (slot < 0) return 0;
  auto& table = *peach_core_txn::sceneNodeTable();
  const auto peer = [&](int at) -> peach_node { return at >= 0 ? table.handle(at) : 0; };
  return peach_layout_centered(table.handle(slot), peer(leading), peer(trailing), margin, width, gap);
}

#endif

namespace {
bool encodeLiveStoredLayout(int slot, bool suppressMinHeight, float* values,
                            uint8_t* units, uint8_t* enums, uint32_t flags) {
  using namespace peach_paint;
  const auto* facts = findStyleFacts(slot);
  if (!facts || facts->keys.empty()) return false;
  std::vector<peach_style_entry> entries;
  entries.reserve(facts->keys.size() * 2);
  for (const auto& item : facts->keys) {
    const auto& value = item.value;
    if (!value.defined()) continue;
    if (value.kind == kBoundScalar) {
      const double sampled = value.projected
          ? value.number
          : paintBoundScalar(value.slot >= 0 ? value.slot : slot, value.program, value.index, value.lane);
      if (value.text.empty()) {
        const double code = std::isnan(sampled) ? 1 : std::isinf(sampled) ? (sampled > 0 ? 2 : 3) : 0;
        entries.push_back({item.field, PEACH_STYLE_NUMBER, {code ? 0.0 : sampled, 1.0, code, 0.0}});
      } else {
        const std::string text = std::to_string(sampled) + value.text;
        peach_style_store::appendStyleText(entries, item.field, text);
      }
    } else if (value.kind == kNumber) {
      const double v = value.number;
      const double code = std::isnan(v) ? 1 : std::isinf(v) ? (v > 0 ? 2 : 3) : 0;
      entries.push_back({item.field, PEACH_STYLE_NUMBER, {code ? 0.0 : v, 1.0, code, 0.0}});
    } else if (value.kind == kString) {
      peach_style_store::appendStyleText(entries, item.field, value.text);
    } else if (value.kind == kNull) {
      entries.push_back({item.field, PEACH_STYLE_NUMBER, {0.0, 3.0, 0.0, 0.0}});
    } else {
      entries.push_back({item.field, PEACH_STYLE_NUMBER, {0.0, 2.0, 0.0, 0.0}});
    }
  }
  peach_layout_style::encodeSampled(entries.data(),
      static_cast<uint32_t>(entries.size() * sizeof(peach_style_entry)),
      suppressMinHeight, slot, slot, values, units, enums, flags);
  return true;
}
}  // namespace

extern "C" const double* peach_layout_sample_yoga(
    const peach_style_entry* entries, uint32_t bytes, int flags, int borderSlot, int visualSlot) {
  return peach_layout_style::encodeSampled(entries, bytes, flags & 8, borderSlot, visualSlot,
      gRecord.values, gRecord.units, gRecord.enums, flags & 7);
}

bool peach_layout::bindYogaStyle(int slot, double scale, bool force, bool nativeScene, bool rests) {
  using namespace peach_paint;
  using namespace peach_layout;
  using namespace peach_style_store;
  if (!holdsNode(slot)) return false;
  auto* table = peach_core_txn::sceneNodeTable();
  const auto handle = table->handle(slot);
  const auto* record = table->record(handle);
  if (!record) return false;
  const bool controller = (record->flags & peach_core_scene::kControllerSurfaceRecord) != 0;
  const auto& facts = nodeFacts(slot);
  const auto& props = nodeProps(slot);
  const bool text = facts.kind == paintField("text");
  const bool scroll = facts.kind == paintField("scrollview");
  const auto* hasAnimatedValue = styleFacts(slot).key(paintField("__hasAnimatedValue"));
  const bool animated = (styleFacts(slot).flags & kAnimatedStyle) || (hasAnimatedValue && (hasAnimatedValue->flags & kKeyTruthy));
  const bool measured = measuresNode(slot);
#ifndef PEACH_CORE_ABI
  const bool oneLeaf = peach::one::isMeasuredLeaf(slot);
#else
  const bool oneLeaf = false;
#endif
  const bool nativeMeasure = (facts.flags & kNodeNativeMeasure) != 0 || oneLeaf;
  const bool ios = peach_core_scene::sceneDevice().personality == PEACH_PERSONALITY_IOS;
  const bool hasContent = measured && hasAuthoredMeasureText(slot);
  const int parent = table->resolve(record->parent);
  const bool inTextInput = parent >= 0 && (nodeProps(parent).get("_isTextInput").truthy() || nodeProps(parent).get("__onChangeText").truthy());
  const bool swift = text && layoutStyleFlag(slot, paintField("_swiftUIText"));
  const bool label = text && layoutStyleFlag(slot, paintField("_uikitLabel"));
  const bool paper = text && ios && !swift && !label && !inTextInput && props.get("__paper").truthy();
  const bool observesTransform = transformNeedsFrameObserver(slot, styleFacts(slot).flags & kLiveStyle);
  const int policy = peach_layout_bind(handle, record->tag,
      (!(nativeScene || controller) ? kObserveWrite : observesTransform ? kObserveTransform : 0) |
          ((scroll || record->scrollController) ? kObserveExit : 0),
      scale, 8 | (props.get("__childFill").truthy() ? 2 : 0) |
          (hasContent ? 4 : 0) |
          (force || (animated && peach_layout_dirty_has(slot, 1)) ? 16 : 0) |
          (text && hasInlineAttachments(slot) ? 64 : 0) | (rests ? 128 : 0));
  if (measured) {
    const auto& strategy = props.get("lineBreakStrategyIOS");
    const double lines =
        peach_style_store::textLineLimit(slot, props.get("numberOfLines").floatValue());
    const auto& fits = props.get("adjustsFontSizeToFit");
    const bool exactFit = fits.kind == kBoolean && fits.truthy();
    const bool pushOut = peach_text::pushOutLines(strategy.text, label, lines);
    const bool widest = (paper || swift) && !exactFit && (!pushOut || lines == 1);
    const auto& minScale = layoutStyleValue(slot, "_minimumScaleFactor");
    const bool hasMinScale = minScale.kind == kNumber || minScale.kind == kBoundScalar;
    peach_layout_text_policy(slot, oneLeaf ? peach_layout::kMeasureHost : nativeMeasure ? 0 : kMeasureText | (paper ? kMeasurePaper : 0) |
        (swift ? kMeasureZeroProposal : 0) | (policy & 1 ? kMeasureStretch : 0) |
        ((swift && ios && hasMinScale) ? kMeasureHeightProposal : 0) |
        (facts.flags & kNodeTextLayoutListener ? kMeasureLineEvents : 0) | (widest ? kMeasureWidestLine : 0), scale);
  }
  bool changed = false;
  bool oneOwned = false;
  if (policy & 16) {
#ifndef PEACH_CORE_ABI
    if (!controller && peach::one::encodeLayout(slot, bool(policy & 2), gRecord.values,
                                                 gRecord.units, gRecord.enums, 0)) {
      changed = true;
      oneOwned = true;
    }
#endif
    if (!oneOwned) {
      const auto flags = peach_layout_style::kReactNative |
          (facts.kind == paintField("portal-view") ? peach_layout_style::kPortal : 0) |
          (props.get("_isTextInput").kind == kBoolean && props.get("_isTextInput").truthy() ?
              peach_layout_style::kTextInput : 0);
      if (record->controllerLayout) {
        peach_layout_style::encode(*record->controllerLayout, gRecord.values, gRecord.units,
                                    gRecord.enums, flags | peach_layout_style::kControllerLayout);
        changed = true;
      } else {
        changed =
#ifndef PEACH_GUEST
            (nativeScene || controller) && !animated && !(styleFacts(slot).flags & kLiveStyle) &&
#endif
            peach_layout_style::encodeStored(slot, bool(policy & 2), gRecord.values, gRecord.units,
                                             gRecord.enums, flags);
        if (!changed && !controller) {
          changed = encodeLiveStoredLayout(slot, bool(policy & 2), gRecord.values, gRecord.units,
                                           gRecord.enums, flags);
        }
      }
    }
  }
  if (changed) {
    const bool wasInlineOwner = oneOwned &&
        (peach_layout::establishesBlockFlow(slot) || peach_layout::isCssFlexContainer(slot));
    peach_layout_apply(slot);
#ifndef PEACH_CORE_ABI
    if (oneOwned)
      peach::one::onLayoutApplied(slot, wasInlineOwner,
          peach_layout::establishesBlockFlow(slot) || peach_layout::isCssFlexContainer(slot),
          gBlock[slot] == kDisplayInline);
#endif
  }
  if (policy & 8) {
    const auto count = peach_layout_child_count(slot);
    for (size_t i = 0; i < count; ++i) {
      const int child = peach_layout_child(slot, i);
      if (child >= 0) bindYogaStyle(child, scale, false, nativeScene, rests);
    }
  }
  return changed;
}

extern "C" EMSCRIPTEN_KEEPALIVE unsigned peach_yoga_node_count() { return gYogaNodeCount; }

bool peach_layout::hasOnlyNativeFrames() {
#ifndef PEACH_NO_SWIFT_LAYOUT
  if (!gSwiftNodes.empty()) return false;
#endif
  return !gCssNodeCount && gBlockRootCount == 0 && gPortals.empty();
}

void peach_layout::readNativeFrames(int32_t root, std::vector<NativeFrame>& frames) {
  readback(root, 0, &frames);
}

peach_layout::ControllerHooks& peach_layout::controllerHooks() {
  static ControllerHooks hooks;
  return hooks;
}
