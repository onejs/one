// swiftui's proposal layout: a parent proposes a size, the child chooses its
// own, and the parent places it. the algorithms follow OpenSwiftUI (MIT,
// Sources/OpenSwiftUICore/Layout) and native probes; the host owns the tree,
// the leaf measures and where frames are written.
#pragma once

#include "../core/peach_core.h"
#include "swift_spacing.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace peach_swift {

// per axis, NaN is unspecified (swiftui's nil); 0 and infinity are values
struct Proposal {
  double width;
  double height;
  bool operator==(const Proposal& other) const;
};

struct Size {
  double width;
  double height;
};

struct AbsolutePlacement {
  int32_t host = -1;
  // perf: a point top change keeps the child clean, but its placement must move.
  float top = 0;
  Size bounds{};
  constexpr bool operator==(const AbsolutePlacement& other) const {
    return host == other.host && top == other.top &&
           bounds.width == other.bounds.width && bounds.height == other.bounds.height;
  }
};
static_assert(AbsolutePlacement{1, 76, {320, 120}} != AbsolutePlacement{1, 0, {320, 120}},
              "reordering a clean child changes placement within the same host");

// yoga and ideal image dimensions arrive as floats. restore exact pixel lengths
// before a stack or an aspect ratio puts a shared edge on a half-pixel tie.
inline double pixelLength(double length, double scale) {
  if (!(scale > 0)) return length;
  const double exact = std::round(length * scale) / scale;
  return static_cast<float>(exact) == length ? exact : length;
}

enum Kind : uint8_t {
  kNone = 0,
  // a react native node whose children lay out as swiftui inside its bounds
  kHost = 1,
  kHStack = 2,
  kVStack = 3,
  kZStack = 4,
  kSpacer = 5,
  // sized by the host: text, or a react native subtree in a native slot
  kLeaf = 6,
  // takes its parent's final size and lies over it, as .background does
  kBackground = 7,
  // columns of its GridRow children's cells; any other child spans them
  kGrid = 8,
  kGridRow = 9,
  // a Shape takes its whole proposal, 10 on an unspecified axis; a Circle is
  // the square of that size's shorter side. the host lays out what it paints
  kShape = 10,
  kCircle = 11,
  kLazyVGrid = 12,
  kLazyHGrid = 13,
  kViewThatFits = 14,
  kFitCandidate = 15,
  kCustom = 16,
  kGeometryReader = 17,
  kScroll = 18,
  kWindowRoot = 19,
  kListRow = 20,
  kUIKitHosting = 21,
  kMultiDatePicker = 22,
  kKindCount = 23,
};

// whether the host lays out the node's children, as it does a leaf's
inline bool hostLaysOutChildren(uint8_t kind) {
  return kind == kLeaf || kind == kShape || kind == kCircle || kind == kMultiDatePicker;
}

// the five-row grid uses the same pixel-rounded height in the proposal and the controller.
struct CalendarGrid {
  static constexpr double titleHeight = 113.0 / 3, weekdayHeight = 47.0 / 3, margin = 8;
  // each label takes whole pixels before the day grid begins.
  double title, weekday;
  explicit CalendarGrid(double scale)
      : title(std::ceil(titleHeight * scale) / scale), weekday(std::ceil(weekdayHeight * scale) / scale) {}
  double weekdayTop() const { return title + 32; }
  double daysTop() const { return weekdayTop() + weekday + 1; }
  double chromeHeight() const { return daysTop() + 9; }
  // RAN, iOS 27.1: a single-date calendar on a duo has no margin under its days, open or closed
  double singleDateChrome(uint32_t pose) const {
    return chromeHeight() - (pose & PEACH_DUO_PRESENT ? margin : 0);
  }
  static double maxWidth(double screenWidth, uint32_t pose) {
    if (pose & PEACH_DUO_COVER) return std::max(280.0, screenWidth - 48);
    return pose & PEACH_DUO_PRESENT ? 375 : 391;
  }
  static double rowsHeight(double width, double scale) {
    return std::round(std::max(width, 280.0) * (5.0 / 7) * scale) / scale;
  }
};

// a node's parameters, in the order its modifiers wrap its content:
// content, padding, flexible frame, fixed frame, fixedSize
enum Param : uint8_t {
  kSpacing,         // a stack's uniform spacing; NaN spaces each pair as its views ask
  kSpaceKind,       // how a view spaces in a stack: 0 by its kind, 1 text, 2 a bare symbol image, 3 plain, 5 a lazy row not built yet
  kStackAlignment,  // the minor axis guide as a fraction; kFirstLine centers on first lines
  kFrameAlignX,     // where a frame puts its content, or a scroll view content shorter than it, as a fraction
  kFrameAlignY,
  kPriority,
  kMinWidth = 10,  // flexible frame; NaN unset
  kIdealWidth,
  kMaxWidth,
  kMinHeight,
  kIdealHeight,
  kMaxHeight,
  kFixedSize = 18,  // 1 horizontal, 2 vertical
  kSpacerMin,  // a spacer's minimum length
  kAxis,       // a spacer's stack axis: 0 none, 1 horizontal, 2 vertical
  kGuideX,     // an .alignmentGuide position for the horizontal guide at kGuideXAt; NaN unset
  kGuideXAt,
  kGuideY,     // the same for a vertical guide
  kGuideYAt,
  kRowSpacing = 28,    // a grid's spacing between rows; NaN spaces each pair as its views ask
  kBoundsProposal,  // 1 for a ZStack, which proposes each child its bounds when placing it
  kHostMatchContents,  // expo host content-sized axes (1 horizontal, 2 vertical); NaN for One
  kExplicitFirstBaseline,
  kExplicitLastBaseline,
  kHostRowScale,  // a list cell ceilings its fitted height at this device scale
  kGridCellColumns,
  kGridUnsizedAxes,
  kGridAnchorX,
  kGridAnchorY,
  kGridColumnAlignment,
  kFitAxes,
  kIgnoresSafeAreaEdges,    // Edge.Set raw value (top 1, leading 2, bottom 4, trailing 8); NaN unset
  kIgnoresSafeAreaRegions,  // SafeAreaRegions raw value: bit 0 container, bit 1 keyboard
  kAspectRatio,             // positive explicit ratio; NaN uses the child's ideal size
  kAspectRatioContentMode,  // 0 absent, 1 fit, 2 fill
  kDefaultListSectionMarginEdges,
  kDefaultListRowInsetEdges,
  kPositionX,  // .position center in a geometry reader, .offset displacement in a single-child stack; NaN unset
  kPositionY,
  kZStackAlignX,
  kZStackAlignY,
  kContainerAxes,     // a .containerRelativeFrame's axes: 1 horizontal, 2 vertical, 4 custom length; NaN unset
  kContainerCount,    // the columns it divides its container into; NaN takes the whole container
  kContainerSpan,
  kContainerSpacing,
  kLazyContent,  // 1 for a lazy stack or a list, which instantiates no children when it has no room
  kListSectionSafeAreaEdges,
  kSafeAreaBarCount,  // positive for bars before the content, negative for bars after it
  kSafeAreaPadding,  // 1 widens the safe area by the padding; 2 pads a hosted page down to the window's safe area
  kCalendarInset,  // a calendar's leading inset beside its day grid; NaN is a multi-date picker's 0
  kCalendarUnplaced,  // 1 measures a multi-date picker its host has not laid out yet
  kRightToLeft,  // 1 lays its views out from the right, 0 from the left; NaN follows the view that holds it
  kListSectionIndexWidth,  // a list's index letters, which its trailing margin widens to hold
  kParamCount,
};

constexpr double kFirstLine = -1;
// an app's AlignmentIDs count down from here
constexpr double kAppGuide = -100;
constexpr double kFirstBaseline = -2;
constexpr double kLastBaseline = -3;
// midway between a view's first and last baselines, in a row whose views all have text
constexpr double kMiddleBaseline = -4;
struct Baselines { double first = NAN; double last = NAN; };

constexpr int kCacheEntries = 8;

struct ListMargins {
  uint8_t sectionLeading = 16;
  uint8_t sectionTrailing = 16;
  uint8_t row = 16;
  bool operator==(const ListMargins&) const = default;
};

struct ListWindow {
  double width = 0;
  double scale = 1;
  double safeLeading = 0;
  double safeTrailing = 0;
  bool inOpenDuoSheet = false;
  uint32_t duoPose = 0;
  // One's host sizes a multi-date calendar once, before UIKit lays it out
  bool calendarInOneHost = false;
};

// the safe area still ahead of a node on each side: what a view that ignores
// the safe area grows into. a child set back from the edge inherits none of it.
struct Insets {
  double top = 0;
  double leading = 0;
  double bottom = 0;
  double trailing = 0;
  double keyboardBottom = 0;
  // the part of each edge added by safeAreaPadding or a safeAreaInset bar, while flush with its edge
  double paddingTop = 0;
  double paddingBottom = 0;
  double paddingLeading = 0;
  double paddingTrailing = 0;
  // how far each edge already sits outside the safe-area boundary, into the insets above
  double pastTop = 0;
  double pastLeading = 0;
  double pastBottom = 0;
  double pastTrailing = 0;
  bool operator==(const Insets&) const = default;
};

struct Presentation {
  Size model{};
  Size displayed{};
  virtual void place(int32_t child, double& x, double& y) const = 0;
  virtual ~Presentation() = default;
};

struct Cache {
  struct PlacedState {
    bool valid = false;
    bool positioned = false;
    Size size{};
    Proposal proposal{};
    Insets inherited{};
    Insets bleed{};
    Insets band{};
    ListMargins listMargins{};
    // how far the sides are from the page's, up to the widest list margin; zero where margins ignore it
    Size outerInsets{};
    bool rightToLeft = false;
    double x = 0;
    double y = 0;
  };
  Proposal proposals[kCacheEntries];
  Size sizes[kCacheEntries];
  Proposal contentProposals[4];
  Size contentSizes[4];
  std::vector<std::pair<Proposal, Size>> overflow;
  std::vector<std::pair<Proposal, Size>> contentOverflow;
  uint8_t count = 0;
  uint8_t next = 0;
  uint8_t contentCount = 0;
  uint8_t contentNext = 0;
  uint8_t guides = 0xff;
  ListMargins listMargins;
  Size container{NAN, NAN};
  // axes read from the enclosing container, separate from the scroll inset dependency
  uint8_t containerAxes = 0;
  bool sizesFromContainer = false;
  bool hasCustomFrame = false;
  bool hasClientTextPublish = false;
  bool hasHosting = false;
  Proposal customFrameProposal{NAN, NAN};
  Size customFrameSize{NAN, NAN};
  PlacedState placed;
  std::shared_ptr<const Presentation> presentation;
  void clear() {
    count = next = contentCount = contentNext = containerAxes = 0;
    hasCustomFrame = false;
    hasClientTextPublish = false;
    hasHosting = false;
    overflow.clear();
    contentOverflow.clear();
    guides = 0xff;
    placed.valid = false;
  }
};

struct GridTrack {
  double kind, minimum, maximum, value, spacing, alignX, alignY;
};

struct CustomPlacement {
  int32_t slot;
  double x, y;
  Size size;
  Proposal proposal;
  bool visible;
};

struct CustomPlacementSink {
  const void* context;
  void (*write)(const void*, const CustomPlacement&);
};

struct LayoutGeometry {
  double dx, dy, width, height;
  bool rightToLeft = false;
  bool operator==(const LayoutGeometry&) const = default;
};

class Tree {
 public:
  ListMargins listMargins;
  double outerLeadingInset = 0, outerTrailingInset = 0;
  bool projectsListMargins = false;
  // the size a .containerRelativeFrame divides: a list cell's width, else the nearest scroll viewport
  // inside its content insets, else the window's safe region; NaN on an axis nothing has sized
  Size container{NAN, NAN};
  uint8_t containerRead = 0;
  bool clientTextPublish = false;
  bool hostingSeen = false;
  // where the view an overlay or background is being placed on holds the layer's guides; NaN without
  double hostGuideX = NAN, hostGuideY = NAN;
  // the safe area beyond the window's content, or a hosting view's: how far a view whose edge lies
  // in it may grow to the window edge
  Insets band;
  // the direction around the views this lays out, until one of them sets its own
  bool rightToLeft = false;
  virtual ~Tree() = default;
  virtual ListWindow listWindow(int32_t node) = 0;
  virtual uint8_t kind(int32_t node) = 0;
  virtual const float* params(int32_t node) = 0;
  virtual Size fixedFrame(int32_t node) = 0;
  virtual const Padding& padding(int32_t node) = 0;
  virtual void setTopPadding(int32_t, double) {}
  // the children that lay out: display contents passes its own through and
  // hidden or absolute children are left out
  virtual int32_t childCount(int32_t node) = 0;
  virtual int32_t child(int32_t node, int32_t index) = 0;
  virtual Size measureLeaf(int32_t node, Proposal proposal) = 0;
  virtual Size measureCustom(int32_t, Proposal) { std::abort(); }
  virtual void placeCustom(int32_t, double, double, Size, Proposal, CustomPlacementSink) { std::abort(); }
  // a leaf's first text line guide; NaN when it has no guide
  virtual double firstLineCenter(int32_t node, Proposal proposal) = 0;
  virtual Baselines textBaselines(int32_t node, Proposal proposal) = 0;
  virtual TextSpacing hostTextSpacing(int32_t, bool) { return {}; }
  virtual Cache& cache(int32_t node) = 0;
  virtual bool canSkipCleanPlacement(int32_t) { return false; }
  virtual double placementScale(int32_t) { return 0; }
  // the scale of the pixels a node that keeps a fractional frame is drawn from, 0 when it has none
  virtual double drawingScale(int32_t) { return 0; }
  // the bars, safe area and content margins a scroll view's content rests inside
  virtual Padding scrollInsets(int32_t) { return {0, 0, 0, 0}; }
  virtual const GridTrack* gridTracks(int32_t node, int32_t& count) = 0;
  virtual void gridTrackCount(int32_t node, int32_t count) = 0;
  virtual void selectChild(int32_t node, int32_t index) = 0;
  virtual double gridAvailable(int32_t node, bool horizontal, double available, bool placing) = 0;
  // origin relative to the node's swiftui parent
  virtual void place(int32_t node, double x, double y, Size size, Proposal proposal, Insets insets,
                     double textOffsetY, const LayoutGeometry& layout) = 0;
};

class ListMarginScope {
 public:
  ListMarginScope(Tree& tree, int32_t node, double viewportWidth);
  ~ListMarginScope() { tree_.listMargins = previous_; }
  ListMarginScope(const ListMarginScope&) = delete;
  ListMarginScope& operator=(const ListMarginScope&) = delete;

 private:
  Tree& tree_;
  ListMargins previous_;
};

class ContainerScope {
 public:
  // an axis the viewport leaves unsized keeps the outer container's length
  ContainerScope(Tree& tree, Size viewport, int32_t scroll = -1)
      : tree_(tree), scroll_(scroll), previous_(tree.container), read_(std::exchange(tree.containerRead, 0)) {
    if (std::isfinite(viewport.width)) {
      tree.container.width = viewport.width;
      supplied_ |= 1;
    }
    if (std::isfinite(viewport.height)) {
      tree.container.height = viewport.height;
      supplied_ |= 2;
    }
  }
  ~ContainerScope() {
    if (scroll_ >= 0 && tree_.containerRead) tree_.cache(scroll_).sizesFromContainer = true;
    tree_.container = previous_;
    tree_.containerRead = read_ | (tree_.containerRead & ~supplied_);
  }
  ContainerScope(const ContainerScope&) = delete;
  ContainerScope& operator=(const ContainerScope&) = delete;

 private:
  Tree& tree_;
  int32_t scroll_;
  Size previous_;
  uint8_t read_, supplied_ = 0;
};

// the parameters of a node that sets none: no frame, padding or priority,
// centered, and the stack spacing left to the stack
void defaultParams(float* params);

// swiftui's _FlexFrameLayout initializer: min is at least 0, ideal at least
// min and max at least ideal
void normalizeParams(float* params);

Size sizeThatFits(Tree& tree, int32_t node, Proposal proposal);
// the default spacing between a row of views and the view a vertical stack puts below it
double stackGap(Tree& tree, std::span<const int32_t> row, int32_t below);
struct ContentBounds {
  double x, y;
  Size size;
  Proposal proposal;
};
ContentBounds contentBounds(Tree& tree, int32_t node, Size size, Proposal proposal);

// lays out node's children inside node at size, as proposed; inherited is the
// safe area at node's own edges and bleed the distance from them to the window edge
void placeChildren(Tree& tree, int32_t node, Size size, Proposal proposal, Insets inherited = {},
                   Insets bleed = {});
void placeChildren(Tree& tree, int32_t node, Size size, Proposal proposal, Insets inherited,
                   Insets bleed, Insets band);
void placeWindowRoot(Tree& tree, int32_t node, Size size, Insets insets);
Baselines explicitBaselines(Tree& tree, int32_t node, Size size, Proposal proposal);
double explicitAlignment(Tree& tree, int32_t node, Size size, Proposal proposal, double guide, bool horizontal);
double heldGuide(Tree& tree, int32_t node, Size size, Proposal proposal, double guide, bool horizontal);

}  // namespace peach_swift

namespace peach_layout {
struct SwiftFrame {
  double x, y;
  peach_swift::Size size;
};
std::optional<SwiftFrame> swiftFrame(int32_t slot, int32_t parent = -1);
bool presentSwiftLayout(int32_t slot, std::shared_ptr<const peach_swift::Presentation> presentation);
}
