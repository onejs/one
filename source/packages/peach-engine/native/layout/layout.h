#ifndef PEACH_LAYOUT_LAYOUT_H_
#define PEACH_LAYOUT_LAYOUT_H_

#include <cmath>
#include <stdint.h>
#include <memory>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace skia::textlayout { class Paragraph; }
namespace peach_block {
class InlineEngine;
struct InlineRect;
struct InitialLetter;
struct CollapsedBorder;
}

namespace peach_core_scene { struct SnapshotWriter; struct SnapshotReader; }
namespace peach_text { struct TextMeasureEnvironment; }
struct peach_scene_centered_record;
struct peach_device;
struct peach_style_entry;

namespace peach_layout {

bool windowDeviceChanged(const peach_device& previous, const peach_device& next);

constexpr int kMeasureHost = 64;
constexpr int kMeasureHostClampedWidth = 256;
enum HostMeasureResult {
  kHostWidth, kHostHeight, kHostFirstBaseline, kHostLastBaseline,
  kHostFirstLineAscender, kHostMeasureResultCount,
};
using HostMeasure = int (*)(void* user, int32_t slot, double width, int widthMode,
    double height, int heightMode, double* out);

struct NativeFrame {
  int32_t slot;
  bool moved;
  bool forced;
  double previous[4];
};
bool hasOnlyNativeFrames();
void readNativeFrames(int32_t root, std::vector<NativeFrame>& frames);
void setNaturalHeightRoot(int32_t slot);

// animated style point lengths, written by the native animation step straight
// into the yoga style of the layout node bound to the scene slot and its tag.
// `pairs` holds layout key and value index pairs from the scene program.
// a changed style means the slot's surface owes a layout pass
constexpr int kAnimatedWidth = 0;
constexpr int kAnimatedHeight = 1;
constexpr int kAnimatedMinWidth = 2;
constexpr int kAnimatedMaxWidth = 3;
constexpr int kAnimatedMinHeight = 4;
constexpr int kAnimatedMaxHeight = 5;
constexpr int kAnimatedLeft = 6;
constexpr int kAnimatedTop = 7;
constexpr int kAnimatedRight = 8;
constexpr int kAnimatedBottom = 9;
constexpr int kAnimatedMarginLeft = 10;
// whether yoga holds a record for the scene slot's node, which an animated
// style write reaches
bool holdsAnimatedStyle(int sceneSlot, int tag);
bool writeAnimatedStyle(int sceneSlot, int tag, const int32_t* pairs, int count,
                        const double* values);

// whether the slot holds a layout node, and whether that node is a measured leaf
bool holdsNode(int32_t slot);
bool hasAnyNode();
void forceReadbackTrees(const std::unordered_set<int32_t>& roots);
bool bindYogaStyle(int slot, double scale, bool force, bool nativeScene, bool rests);
bool hasAuthoredMeasureText(int32_t slot);
bool hasMeasureContent(int32_t slot, bool ios);
bool hasInlineAttachments(int32_t slot);
void invalidateFontWaiters(std::span<const uint64_t> nodes);
// a bar changed a scroll view's insets after layout, which its content may be sized or placed from
void swiftScrollInsetsChanged(int32_t slot);
struct SwiftCalendarOffer {
  double bottom = 0, height = 0;
  bool operator==(const SwiftCalendarOffer&) const = default;
};
SwiftCalendarOffer swiftCalendarOffer(int32_t slot, const SwiftCalendarOffer& previous);
// a view swiftui sizes itself, such as its own text field, unlike a uikit view it hosts
bool swiftSizesNode(int32_t slot);
// a swift scroll view whose default anchor is its bottom edge
bool swiftScrollAnchorsEnd(int32_t slot);
void invalidateTextFonts();
bool passBinding(int slot, bool portal, double& width, double& height);
#ifndef PEACH_GUEST
void retireDriverSlot(int slot);
bool hasAnyDriverSlot();
#endif
bool hasAnyCenteredPlacement();
const peach_scene_centered_record* centeredPlacement(int slot);
bool setCenteredPlacement(uint64_t owner, const peach_scene_centered_record* inputs);
void retireCenteredPlacement(int slot);
bool setAvoidanceOverride(int32_t ownerSlot, uint64_t& targetHandle, int behavior, double bottom,
                          double initialHeight);
bool clearAvoidanceOverride(uint64_t& targetHandle);
bool consumeAvoidanceLayoutDirty();
void snapshotCenteredPlacements(peach_core_scene::SnapshotWriter& out);
void restoreCenteredPlacements(peach_core_scene::SnapshotReader& in);
bool measuresNode(int32_t slot);
// whether the slot's layout node is a portal, whose frame its host gives
bool holdsPortal(int32_t slot);

bool measureDetached(int32_t slot);
bool layoutRasterRoot(uint64_t root, double width, double height, double scale,
                      const peach_text::TextMeasureEnvironment& environment);
bool layoutMeasuredHost(uint64_t host, double width, double height);
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
void layoutImportedHost(uint64_t host, const peach_device& device, double fontManager, int textFlags);
void layoutImportedUIKitHosts(uint64_t window);
#endif
#ifdef PEACH_GUEST
void layoutSharedRoot(uint64_t root, const peach_device& device, int textFlags);
#endif
void layoutSize(int32_t slot, double* size);
double listRowExtent(int32_t slot, bool horizontal, double placedExtent);
// rounds a list row on css's grid, as its content is, instead of to whole pixels.
void placeListRowExactly(int32_t slot);
bool placeDetached(int32_t slot, double x, double y, bool restore);

// the scene slot a layout node is bound to, or -1
int32_t sceneSlotOf(int32_t slot);

void releasePreparedParagraph(int32_t slot);
void prepareParagraph(int32_t slot, uint32_t revision,
    std::function<std::shared_ptr<skia::textlayout::Paragraph>()> build);
std::shared_ptr<skia::textlayout::Paragraph> buildPreparedParagraph(int32_t slot, double width);
void releaseParagraph(int32_t slot);
void retainParagraph(int32_t slot, std::shared_ptr<skia::textlayout::Paragraph> paragraph);
std::shared_ptr<skia::textlayout::Paragraph> layoutParagraph(int32_t slot, double width);

// the engine that lays out text in css inline formatting contexts, which the
// core's skia builds supply; without one text nodes stay plain boxes
void setInlineEngine(peach_block::InlineEngine* engine);
bool inlineBoxPainted(int32_t slot);
bool rightToLeft(int32_t slot);
// a node's text or face changed, so the formatting context it is in lays out
// again
void inlineContentChanged(int32_t slot, bool textOnly = false);
uint64_t inlineContentRevision(int32_t slot);
bool usesCssLayout(int32_t slot);
enum class InlineTransformChildren : uint8_t { Ordinary, FlexOrGrid, Contents };
InlineTransformChildren inlineTransformChildren(int32_t slot);
bool acceptsTransform(int32_t slot);
bool formsFixedContainingBlock(int32_t slot);
void transformContentInsets(int32_t slot, double* content);
int32_t fixedContainingBlock(int32_t slot);
void takeCssStickyInsets(float* offsets, uint8_t* units);
const std::function<float(float)>* cssLengthCalculation(int32_t slot, float key);
void cssTrailingPadding(int32_t slot, double* padding);
// the right (horizontal) or bottom margin; percentages resolve against the containing width
double cssEndMargin(int32_t slot, double containingWidth, bool horizontal);
void setCssScrollAxes(int32_t slot, int8_t axes);
bool paintsAboveInFlow(int32_t slot, double opacity);
bool isCssFlexContainer(int32_t slot);
int32_t flexItemOrder(int32_t slot);
void setCssLayout(int32_t slot, bool css);
void applyCssLengthCalculations(int32_t slot, std::span<const peach_style_entry> entries);
void retireCssLengthCalculations(int32_t slot);
void retireCssElement(int32_t slot);
bool setOutsideMarker(int32_t slot, bool outside);
bool setInlineStaticPosition(int32_t slot, bool enabled);
void setSingleLinePlaceholder(int32_t slot);
void setFieldsetPart(int32_t slot, bool legend);
bool setCentersContent(int32_t slot, bool centers);
// the content gives the box its width but no baseline, as a select's options do
bool setUnseenContent(int32_t slot, bool unseen);
bool setFixedContainingBlock(int32_t slot, bool establishes);
void setSizeContainment(int32_t slot, uint8_t axes);
void setIntrinsicSize(int32_t slot, float width, float height);
bool containedContentSize(int32_t slot, double out[2]);
// updates a replaced image's decoded size and reports whether layout depends on it
bool setReplacedSize(int32_t slot, double width, double height);
void setReplacedDefaults(int32_t slot, double width, double height, double ratio);
void setReplacedFallbackRatio(int32_t slot, double ratio);
enum class TableProperty : uint8_t { Layout, Border, Spacing, CaptionSide, Span, HiddenBorders };
void setTableStyle(int32_t slot, TableProperty property, double first, double second = 0);
// a float's encoded shape-outside, empty for none; false when it is malformed
bool setFloatShape(int32_t slot, std::string_view text);
// unit is a peach_block::Unit, point or percent
void setShapeMargin(int32_t slot, uint8_t unit, float value);
void setInitialLetter(int32_t slot, const peach_block::InitialLetter& initial);
size_t initialLetterTextStart(int32_t slot);
bool setInitialLetterTextStart(int32_t slot, size_t start);
// a box shape-outside rounds its reference box with the float's border radii
void borderRadiusChanged(int32_t slot);
const std::vector<peach_block::CollapsedBorder>* collapsedTableBorders(int32_t slot);
bool collapsesTableBorder(int32_t slot);
// a css replaced image's used content box
const peach_block::InlineRect* replacedContent(int32_t slot);
// whether a css block or inline box lays the node out
bool inBlockFlow(int32_t slot);
bool inlineElided(int32_t slot);
bool establishesBlockFlow(int32_t slot);
// a css box that starts its own lines: a block-level box or a flex or grid item, unlike
// an inline-level box, whose content stays in its parent's lines
bool blockLevel(int32_t slot);
// a css inline-level box: inline, inline-block, inline-grid or inline-table outside a flex or grid
bool inlineLevel(int32_t slot);
bool stopsTextDecoration(int32_t slot);
// an inline box or text run's rectangles on each line, relative to its frame
const std::vector<peach_block::InlineRect>* inlineFragments(int32_t slot);

// the placement rules a frame takes from its ancestors' frames, which the
// node table's owner supplies (layout_frame.cpp). `rules` are the bits the
// node was bound with
using FrameRules = void (*)(int32_t slot, int rules, double* frame);
void setFrameRules(FrameRules rules);
// registers those rules at the device pixel grid they round to
void useFrameRules(double scale);
// places a frame that came from outside a readback
void applyFrameRules(int32_t slot, double* frame);
// the frame the running readback gives a node, or the one the scene holds
const double* frameOf(int32_t slot);
// the spacing swiftui's vertical stack leaves between the views these nodes host, a row and the one below
double swiftStackGap(std::span<const int32_t> row, int32_t below);
// a list section's unrounded top and a list cell's pitch, NaN when unset
double* frameMemo(int32_t slot);
// writes a frame for a node the readback's rules moved
void writeFrame(int32_t slot, const double* frame);
// core animation mounts the two edges independently, preserving subpixel hairlines.
inline void snapMountedAxis(double& origin, double& size, double scale) {
  const double first = std::round(origin * scale);
  const double extent = std::round((origin + size) * scale) - first;
  origin = first / scale;
  if (extent > 0 || size <= 0) size = extent / scale;
}

// SwiftUI geometry readers see layout coordinates before mounting on the display grid.
void restoreSwiftLayoutOrigin(int32_t slot, double* origin);
double swiftTextFrameOffsetY(int32_t slot);
double roundToGrid(double value, double scale);
double snapHalfPixel(double value, double scale);
constexpr int kClientPublishFittedText = 9;
bool calculateFrame(int32_t rootSlot, float width, float height, int direction);
struct VerticalFrame {
  double top, bottom;
};
std::optional<VerticalFrame> swiftUIListRenderFrameY(int32_t slot, double top,
                                                    double bottom, double pixel);
void contentInsets(int32_t slot, double* content, double* border);
void invalidateMeasurement(int32_t slot);
void observeContentInsets(int32_t slot, bool observe);
void observeMarginBox(int32_t slot, bool observe);
void marginBoxOutsets(int32_t slot, double* margins);

// leaves the last readback and its pending commits for javascript's next
// layout of that root (peach_layout_readback_take)
void holdReadback();
bool hasHeldReadback(int32_t rootSlot);

// a readback record (peach_layout_readback, read by yoga-layout.ts and
// frame.cpp): op is slot * 4 plus its kind. a write carries the frame the node
// takes; a commit, whether it moved, in x. marks flag a node that draws by
// direction and yoga resolved the other way this pass, and, when the records
// are read watched, one taking a new origin or only a new size
constexpr int32_t kOpWrite = 0;
constexpr int32_t kOpPortal = 1;
constexpr int32_t kOpExit = 2;
constexpr int32_t kOpCommitted = 3;
constexpr int32_t kMarkFlipped = 1;
constexpr int32_t kMarkMoving = 2;
constexpr int32_t kMarkResized = 4;
struct Readback {
  int32_t op;
  int32_t marks = 0;
  double x;
  double y;
  double width;
  double height;
  Readback(int32_t op, double x, double y, double width, double height)
      : op(op), x(x), y(y), width(width), height(height) {}
};
static_assert(sizeof(Readback) == 40, "yoga-layout.ts READBACK_BYTES");

}  // namespace peach_layout

extern "C" {
void peach_layout_force_subtree(int32_t slot);
peach_layout::Readback* peach_layout_readback_records(int watch);
void peach_layout_set_host_measure(peach_layout::HostMeasure measure, void* user);
void peach_layout_text_policy(int32_t slot, int policy, double scale);
void peach_layout_mark_dirty(int32_t slot);
const double* peach_layout_text_baselines(int32_t slot);
void peach_layout_content_insets(int32_t slot, double* out);
const char* peach_layout_take_error();
}

#endif
