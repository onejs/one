// css block layout (css 2 sections 9 and 10): block-level boxes stacked in a
// block formatting context with collapsing margins, runs of inline-level boxes
// in anonymous block boxes, and absolutely positioned boxes. the host owns the
// tree, the boxes other algorithms lay out, the inline engine and where frames
// are written.
#pragma once

#include <span>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "float_shape.h"

namespace peach_block {

// a build without text layout (PEACH_NO_INLINE_LAYOUT) has no inline-level boxes
#ifdef PEACH_NO_INLINE_LAYOUT
inline constexpr bool kInlineLayout = false;
#else
inline constexpr bool kInlineLayout = true;
#endif

enum Unit : uint8_t { kUnset, kPoint, kPercent, kAuto, kCalculated, kMinContent, kMaxContent, kFitContent };

// an unset width or height is auto, an unset maximum is none
struct Length {
  float value = NAN;
  uint8_t unit = kUnset;
  const std::function<float(float)>* calculation = nullptr;

  bool relative() const { return unit == kPercent || unit == kCalculated; }
  bool intrinsic() const { return unit >= kMinContent && unit <= kFitContent; }
  double resolve(double basis) const {
    if (unit == kPoint) return value;
    if (!std::isfinite(basis)) return NAN;
    if (unit == kPercent) return value * basis / 100;
    return calculation ? (*calculation)(basis) : NAN;
  }
};

// css sizing §4: the width that a content keyword gives in the room available, NaN for none
inline double intrinsicWidth(Length length, double available, double min, double max) {
  if (length.unit == kMinContent) return min;
  if (length.unit == kMaxContent || std::isnan(available)) return max;
  return std::clamp(available, min, std::max(min, max));
}

enum Display : uint8_t {
  kBlock = 0,
  // a block-level box another algorithm lays out, such as a flex container
  kAtomic = 1,
  kNone = 2,
  // the children take the box's place in the flow
  kContents = 3,
  // an inline box: its children continue its parent's inline formatting context
  kInline = 4,
  // an atomic inline-level block container
  kInlineBlock = 5,
  // a run of text in an inline formatting context
  kText = 6,
};

enum Position : uint8_t { kStatic = 0, kRelative = 1, kAbsolute = 2 };

enum Side : uint8_t { kTop = 0, kRight = 1, kBottom = 2, kLeft = 3 };
enum FloatSide : uint8_t { kFloatInlineStart = 4, kFloatInlineEnd = 5 };
constexpr uint8_t physicalFloatSide(uint8_t side, bool rtl) {
  return side < kFloatInlineStart ? side : 1 + (rtl == (side == kFloatInlineStart));
}

enum TableRole : uint8_t {
  kNotTable, kTable, kInlineTable, kRowGroup, kHeaderGroup, kFooterGroup,
  kRow, kColumnGroup, kColumn, kCell, kCaption,
};
enum CellAlign : uint8_t { kCellBaseline, kCellTop, kCellMiddle, kCellBottom };

struct TableStyle {
  TableRole role = kNotTable;
  CellAlign align = kCellBaseline;
  uint8_t borderStroke = 0;
  uint8_t hiddenBorders = 0;
  uint16_t columns = 1;
  uint16_t rows = 1;
  float columnSpacing = 0;
  float rowSpacing = 0;
  bool fixed = false;
  bool collapse = false;
  bool captionBottom = false;
  bool operator==(const TableStyle&) const = default;
};

struct Size {
  double width;
  double height;
};

struct InitialLetter {
  double size = 0;
  double sink = 0;
  bool operator==(const InitialLetter&) const = default;
};

struct Style {
  uint8_t display = kBlock;
  uint8_t position = kStatic;
  uint8_t floatSide = 0;
  uint8_t clear = 0;
  bool contentBox = false;
  bool replaced = false;
  bool fixed = false;
  bool inlineAtomic = false;
  bool usesAtomicLayout() const { return display == kAtomic || inlineAtomic; }
  bool fixedContainingBlock = false;
  bool recordContentBox = false;
  bool recordMarginBox = false;
  bool outsideMarker = false;
  bool inlineStaticPosition = false;
  bool collapseVisibility = false;
  bool singleLinePlaceholder = false;
  // a button centers its content in its height (html, button layout)
  bool centersContent = false;
  // the track of a slider the page draws, and where its thumb stands in it
  bool sliderTrack = false;
  double sliderPosition = NAN;
  // starts a block formatting context: overflow other than visible, display
  // flow-root, which the root element of a web page has, or inline-block
  bool independent = false;
  // overflow other than visible
  bool clips = false;
  uint8_t sizeContainment = 0;
  bool formControl = false;
  Size containedSize{NAN, NAN};
  float aspectRatio = NAN;
  double replacedFallbackRatio = 0;
  TableStyle table;
  InitialLetter initialLetter;
  Length width, height, minWidth, minHeight, maxWidth, maxHeight;
  Length margin[4], padding[4], inset[4];
  float border[4] = {0, 0, 0, 0};
  // a float's shape-outside, null for its margin box
  const FloatShape* shape = nullptr;
  Length shapeMargin{0, kPoint};
};

struct WidthConstraint {
  double containingWidth, containingHeight, height;
};

struct IntrinsicSize {
  Size size;
  double ratio;
};

Size resolveReplacedSize(IntrinsicSize intrinsic, Size preferred, Size minimum, Size maximum,
                         double ratio = 0, Size ratioInsets = {0, 0});

// one item of an inline formatting context, in order (css 2 9.2.2, 10.8)
struct InlineItem {
  enum Kind : uint8_t { kRun = 0, kOpen = 1, kClose = 2, kAtomicInline = 3, kFloat = 4 };
  uint8_t kind;
  bool continuation = false;
  uint8_t clear = 0;
  int32_t node;
  // an open or close item's margin, and its border plus padding, on that side
  double margin = 0;
  double inner = 0;
  // an atomic inline's margin box: its widths, and its height above and below
  // its baseline
  double width = 0;
  double minWidth = 0;
  double ascent = 0;
  double descent = 0;
  bool anonymousTable = false;
  bool initialLetter = false;
};

// NaN width when the item has no fragment
struct InlineRect {
  double x = 0;
  double y = 0;
  double width = NAN;
  double height = 0;
  bool operator==(const InlineRect&) const = default;
};

struct CollapsedBorder {
  InlineRect rect;
  int32_t owner;
  Side side;
};

// extends a rect over another, an empty rect taking it whole
inline void join(InlineRect& rect, double left, double right, double top, double bottom) {
  if (std::isnan(rect.width)) {
    rect = {left, top, right - left, bottom - top};
    return;
  }
  const double x = rect.x < left ? rect.x : left, y = rect.y < top ? rect.y : top;
  const double r = rect.x + rect.width > right ? rect.x + rect.width : right;
  const double b = rect.y + rect.height > bottom ? rect.y + rect.height : bottom;
  rect = {x, y, r - x, b - y};
}

struct InlinePoint {
  double x = 0;
  double y = 0;
};

struct InlineLines {
  int32_t lines = 0;
  // a shared layout carries the same glyphs at the same local positions
  uint64_t inkRevision = 0;
  double height = 0;
  // relative to the first line box's top, NaN without line boxes
  double firstBaseline = NAN;
  double lastBaseline = NAN;
  // per item, relative to the first line box's top-left: a run's content
  // areas joined; on an open item, its box's content areas joined from its
  // start border edge to its end border edge; an atomic inline's margin box
  std::vector<InlineRect> rects;
  // open item indices on zero-height lines, in source order
  std::vector<size_t> phantom;
  std::vector<size_t> elided;
  struct Cursor {
    double x = 0;
    double y = 0;
    double precedingLineEnd = 0;
  };
  std::vector<Cursor> cursors;
  // per text run or open item, its content area on each line it is on
  std::vector<std::vector<InlineRect>> fragments;
};

class LineSpace {
 public:
  virtual ~LineSpace() = default;
  virtual InlineRect available(double top, double height, double required) = 0;
  virtual double initialLineTop() const { return 0; }
  virtual double clearance(unsigned sides) const = 0;
  virtual void resetLine() = 0;
  virtual void placeFloat(int32_t node, double top, double height, double prefix) = 0;
  virtual void commitLine() = 0;
};

// shapes and breaks inline formatting contexts; the host owns text and fonts
enum class InlineLayout { Measure, Geometry, Place };

struct ColdInlineBlock {
  int32_t slot;
  double contentWidth;
};

class Tree;
class InlineEngine;
class FrozenInlineLayout {
 public:
  virtual ~FrozenInlineLayout() = default;
  virtual std::unique_ptr<InlineEngine> makeWorker() const = 0;
  virtual void buildWorkerInputs(InlineEngine&, Tree&, std::span<const ColdInlineBlock>) const = 0;
  virtual void shapeWorkerInputs(std::span<const std::unique_ptr<InlineEngine>>,
                                 const std::function<void()>& ownerWork) = 0;
};

class InlineEngine {
 public:
  virtual ~InlineEngine() = default;
  virtual bool batchesColdLayout() const { return false; }
  virtual std::unique_ptr<FrozenInlineLayout> freezeForLayout(std::span<const int32_t>) { return {}; }
  virtual void prepareColdLayout(Tree&, std::span<const ColdInlineBlock>) {}
  virtual void finishColdLayout() {}
  virtual void retire(int32_t node) = 0;
  virtual bool text(int32_t node) = 0;
  virtual bool whitespaceOnly(int32_t node) = 0;
  virtual CellAlign cellAlignment(int32_t node) = 0;
  struct InitialLetterMetrics {
    double baseline, lineHeight, scale, indent;
  };
  virtual InitialLetterMetrics initialLetterMetrics(int32_t paragraph, int32_t letter, double size, double width) = 0;
  virtual double setInitialLetterScale(double scale) = 0;
  // container is the block container whose font and line height set the strut
  virtual void layout(int32_t container, const std::vector<InlineItem>& items, double width, bool firstLine,
                      InlineLayout mode, InlineLines& out, const std::vector<size_t>& cursors,
                      LineSpace* space = nullptr) = 0;
  virtual void widths(int32_t container, const std::vector<InlineItem>& items, bool firstLine, double& min,
                      double& max) = 0;
};

struct AbsoluteInputs {
  double width, height, left, top;
  double staticX, staticY, parentX, parentY;
  bool rtl, staticRight;
  bool operator==(const AbsoluteInputs&) const = default;
};

struct BlockChildInputs {
  double cbWidth, cbHeight, available;
  bool rtl;
  bool needsFirstBaseline, needsLastBaseline;
};

struct BlockChildResult {
  double width, height;
  double topPositive, topNegative;
  double bottomPositive, bottomNegative;
  bool through;
  double baseline, firstBaseline;
};

class Tree {
 public:
  virtual ~Tree() = default;
  virtual bool placing() const = 0;
  virtual bool skipInMeasure(int32_t) const { return false; }
  virtual bool rightToLeft(int32_t node) = 0;
  virtual int32_t childCount(int32_t node) = 0;
  virtual int32_t child(int32_t node, int32_t index) = 0;
  virtual const Style& style(int32_t node) = 0;
  virtual bool paintsInlineBox(int32_t node) = 0;
  // a NaN width measures intrinsic width at the given height. containing block
  // dimensions resolve percentages. firstBaseline is relative to the border box
  // top and is NaN when the box has no baseline.
  virtual Size layoutAtomic(int32_t node, double borderWidth, double containingWidth,
                            double containingHeight, double borderHeight = NAN,
                            double* firstBaseline = nullptr) = 0;
  // whether a flex box without a position holds absolute boxes that belong to a containing block around it
  virtual bool holdsOuterAbsolutes(int32_t node) = 0;
  // containing is relative to the flex box's border box
  virtual void layoutOuterAbsolutes(int32_t node, const InlineRect& containing) = 0;
  virtual IntrinsicSize intrinsicSize(int32_t node) = 0;
  // the border box width that min-content or max-content gives an atomic box, whatever its own width and limits
  virtual double contentWidth(int32_t node, Size containing, Unit keyword) = 0;
  virtual bool measuredWidths(int32_t node, WidthConstraint space, double& min, double& max) = 0;
  virtual void rememberWidths(int32_t node, WidthConstraint space, double min, double max) = 0;
  // origin relative to the parent's border box
  virtual void place(int32_t node, double x, double y, double width, double height,
                     const InlineRect* content = nullptr) = 0;
  virtual void marginBox(int32_t, double, double, double, double) {}
  // a box's used corner radii at a border box size, from the top-left corner
  // clockwise; a host without them leaves square corners
  virtual void cornerRadii(int32_t, double, double, double[4], double[4]) {}
  virtual void padding(int32_t node, const std::array<double, 4>& used) = 0;
  // null when the build lays out no text
  virtual InlineEngine* inlineEngine() = 0;
  virtual bool absolutePlacementRetained(int32_t node, const AbsoluteInputs&) = 0;
  virtual void rememberAbsolutePlacement(int32_t node, const AbsoluteInputs&) = 0;
  virtual bool absoluteAtomicSizeRetained(int32_t, double, double, double, bool, double, double&) { return false; }
  virtual void rememberAbsoluteAtomicSize(int32_t, double, double, double, bool, double, double) {}
  virtual bool blockChildRetained(int32_t, const BlockChildInputs&, BlockChildResult&) { return false; }
  virtual void rememberBlockChild(int32_t, const BlockChildInputs&, const BlockChildResult&) {}
  virtual void positionedAnchor(int32_t slot, InlinePoint offset, bool right) = 0;
  // an inline box's border box on each line, relative to its own origin
  virtual void fragments(int32_t node, std::vector<InlineRect> rects, uint64_t inkRevision) = 0;
  virtual void elideInline(int32_t, bool) {}
  virtual void collapsedBorders(int32_t, std::vector<CollapsedBorder>, bool) {}
};

struct ContainingBlock {
  InlineRect box;
  InlinePoint rootOrigin;
  bool rtl = false;
  bool used = false;
};

// lays out root's children in its content box of width and height, NaN when
// indefinite. inset is the padding and border on each side. root starts a
// block formatting context and is the containing block of absolutely
// positioned descendants without a positioned ancestor below it unless
// containing names an enclosing positioned ancestor. returns the content
// height. firstBaseline, when requested, is relative to the border box top and
// is NaN when the block has no in-flow baseline.
double layoutContents(Tree& tree, int32_t root, double width, double height,
                      const double inset[4], double positionedHeight = NAN,
                      double* firstBaseline = nullptr,
                      ContainingBlock* containing = nullptr);

void relativeOffset(const Style& s, double cbWidth, double cbHeight, bool rtl,
                    double& dx, double& dy);

void layoutPositioned(Tree& tree, int32_t node, const InlineRect& containing,
                      InlinePoint staticPosition, InlinePoint parent, bool rtl, bool staticRight);

// root's min-content and max-content content box widths
void contentWidths(Tree& tree, int32_t root, double& min, double& max, double height = NAN);

bool widthIndependentInlineItems(Tree& tree, int32_t parent, bool rtl, std::vector<InlineItem>& items);

}  // namespace peach_block
