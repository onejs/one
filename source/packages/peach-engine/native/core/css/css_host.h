#pragma once

#include "../style/cascade/value_properties.h"
#include "../dom/element_state.h"
#include "../dom/host.h"
#include "../peach_core_closure.h"
#include "../peach_core_css.h"
#include "../style/cascade/query_condition.h"
#include "../style/cascade/rule_set.h"
#include "../../layout/authored_layout.h"
#include <array>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

struct peach_service_value;

namespace peach::css {
enum class GeneratedPseudo : uint8_t;
struct ComputedStyle;
}

namespace peach_scene {
struct OverflowClipStyle;
}

namespace peach_style_store {
struct BackgroundCanvas;
}

namespace peach_core_impl {

struct CssStyle;
struct CssSelectionPaint {
  std::optional<std::array<float, 4>> color;
  std::optional<std::array<float, 4>> background;
};
struct CssScrollPresentation {
  uint8_t bounceAxes = 3;
  bool showsIndicators = true;
  bool overflowAnchor = true;
  bool oneScroll = false;
  uint8_t chainAxes = 3;
};
struct CssFieldMetrics { double fontSize, lineHeight; bool content; };

struct CssSnapStyle {
  double axes, mandatory, align[2], stop;
  double padding[4], fraction[4], margin[4];
};

struct CssState {
  std::unordered_map<int, CssSnapStyle> snapStyles;
  peach_css_platform_color_fn platformColor = nullptr;
  peach_css_platform_font_fn platformFont = nullptr;
  uint32_t textSize = 0;
  peach::css::ScaleFont scaleFont = nullptr;
  uint32_t colorTraits = 0;
  uint64_t generation = 0;
  // rises when what is styled may have been seen: at a frame, at a read of style or layout, and at
  // the first commit after React's layout effects
  uint32_t seen = 1;
  bool reducedMotion = false;
  // peach_dom_capability flags
  uint32_t domCapabilities = 0;
};

using CssClassStrings = std::unordered_map<uint32_t, std::string>;
constexpr uint32_t kResidentCssClassLimit = 1024;
struct CssClassDefinition {
  uint32_t id = 0;
  std::string_view name;
  bool resident = false;
};

struct CssElementBatch {
  std::span<const uint8_t> bytes;
  std::unordered_set<uint64_t> verifiedText;
  CssClassStrings classes, newClasses;
  CssClassStrings* resident = nullptr;
  std::vector<std::unique_ptr<peach::css::SheetChunk>> sheets;

  const std::string* className(uint32_t id, bool retained) const {
    const auto& pending = retained ? newClasses : classes;
    if (const auto found = pending.find(id); found != pending.end()) return &found->second;
    if (retained && resident)
      if (const auto found = resident->find(id); found != resident->end()) return &found->second;
    return nullptr;
  }

  void define(CssClassDefinition entry) {
    (entry.resident ? newClasses : classes).emplace(entry.id, entry.name);
  }

  void commitClasses() {
    if (resident) resident->merge(newClasses);
  }
};

struct CssFontSource {
  uint64_t sheet;
  size_t index;
  std::string_view family;
  std::span<const uint8_t> bytes;
  std::shared_ptr<const std::vector<uint8_t>> owner;
};

enum class CssFontMetric { ZeroAdvance, XHeight, LineHeight };

struct CssGeneratedEdit {
  peach::css::GeneratedPseudo pseudo;
  int origin, before, remove;
  int box = -1, text = -1;
  int parent = -1;
};

inline peach_css_motion_event cssMotionEvent(peach_css_motion_kind kind, std::string_view name, double elapsed) {
  peach_css_motion_event event{elapsed, uint32_t(kind), 0, {}};
  event.length = uint32_t(name.copy(event.name, sizeof event.name));
  return event;
}

// a scene-table host supplies live slots, authored layout and text, style writes,
// generated-node edits, scroll and font metrics, and surface invalidation.
class CssHost : public DomTree {
 public:
  CssHost(CssState& state, CssStyle*& style) : state(state), style(style) {}

  CssState& state;
  CssStyle*& style;

  virtual uint64_t topologyRevision() const = 0;
  virtual uint32_t generation(int slot) const = 0;
  virtual bool hiddenByParent(int slot) const = 0;
  virtual bool hasTextField(int slot) const = 0;
  virtual bool hasSelection(int slot) const = 0;
  // the routed types the element's own listeners handle (dom/route.h)
  virtual uint32_t domOwnListen(int slot) const = 0;
  virtual bool generatesPlaceholder(int, bool container) const { return container; }

  virtual bool commitGenerated(std::span<CssGeneratedEdit>) = 0;
  virtual bool setGeneratedText(int slot, std::string_view) = 0;
  virtual void setSingleLinePlaceholder(int slot) = 0;
  virtual void setFieldsetPart(int slot, bool legend) = 0;
  virtual bool setCentersContent(int slot, bool centers) = 0;
  virtual bool setUnseenContent(int slot, bool unseen) = 0;
  virtual bool setOutsideMarker(int slot, bool outside) = 0;
  virtual void setControlIntrinsicSize(int slot, float width, float height) = 0;
  virtual bool setInlineStaticPosition(int slot, bool enabled) = 0;
  virtual bool setStyleContainingBlock(int slot, bool enabled) = 0;
  virtual bool containedContentSize(int slot, double size[2]) const = 0;
  virtual int fixedContainingBlock(int slot) const = 0;
  virtual bool formsFixedContainingBlock(int slot) const = 0;
  virtual void contentInsets(int slot, double content[4], double border[4]) const = 0;

  virtual uint8_t scrollAxes(int slot) const = 0;
  virtual double scrollExtent(int slot, bool horizontal) const = 0;
  virtual void invalidateSnapAreas() = 0;

  void apply(int slot, std::span<const peach_style_entry>, bool& layout, bool& transform,
             const std::shared_ptr<const peach::css::ComputedStyle>& initial = {});
  virtual void applyEntries(int slot, std::span<const peach_style_entry>, bool& layout, bool& transform,
                            const std::shared_ptr<const peach::css::ComputedStyle>& initial) = 0;
  // an svg shape draws with its svg, so motion reaches it through the drawing and not a style of its own
  bool drawnBySvg(int slot) const;
  void setAnimatedDashOffset(int slot, const std::optional<peach::css::LengthPair>&);
  virtual void layoutChanged(int slot) = 0;
  virtual void layersChanged(int slot) = 0;
  virtual void setNativeColorScheme(int, std::optional<bool>, bool) {}
  virtual void setPageColorScheme(std::optional<bool>, bool) {}
  virtual void hitSlopChanged(int slot, const std::array<double, 4>& slop) = 0;
  virtual void textFieldMetricsChanged(int slot) = 0;
  virtual void controlStyleChanged(int slot) = 0;
  virtual void overflowClipChanged(int slot, const peach_scene::OverflowClipStyle&) = 0;
  virtual void positionProjectionChanged() = 0;
  virtual void setZeroStacking(int slot, bool active, uint8_t reason) = 0;
  virtual bool canPresentCssLayerMotion() const { return true; }
  // the platform plays a time kernel on the node's own layer, as
  // peach_closure_property_motion_presenter does; false when it does not.
  // a null kernel ends an accepted presentation.
  virtual bool presentMotion(int slot, peach_motion_property, const peach_kernel*, const uint32_t* outputs,
                             uint32_t count) = 0;
  virtual void setVector(int slot, std::span<const double>) = 0;
  virtual void setBackgroundCanvas(int slot, const std::optional<peach_style_store::BackgroundCanvas>&) = 0;

  virtual bool setFonts(std::span<const CssFontSource>) = 0;
  virtual std::optional<double> fontMetric(std::string_view family, double size, int weight,
                                           bool italic, CssFontMetric) = 0;
  virtual double now() const = 0;
  virtual void animationFinished(int slot, uint32_t id, double time) = 0;
  // whether the element or anything its events reach listens for animation and transition events
  virtual bool hearsMotion(int slot) const = 0;
  virtual void motionEvent(int slot, peach_css_motion_kind, std::string_view name, double elapsedSeconds) = 0;
  // the keyboard frame as x, y, width and height while content overlays it, else empty
  virtual std::array<double, 4> keyboardOverlay() const = 0;
  // the strip beside a desktop window's buttons as x, y, width and height, else empty
  virtual std::array<double, 4> titlebarArea() const { return {}; }
  // what an HTML element's record and host facts expose: focus, interaction,
  // React listeners and accessibility
  virtual void domElementState(int slot, const DomElementState&) = 0;
  virtual void finishRestyle(bool layout, bool transform) = 0;
  virtual void refresh() = 0;
};

#ifndef PEACH_NO_CSS_CASCADE
std::string_view cssElementTag(std::span<const uint8_t>);
void cssStyleDestroy(CssHost&);
void cssStyleRetire(CssHost&, int slot);
void cssStyleResetSubtree(CssHost&, int slot);
void cssStyleExcludeRetiringBranch(CssHost&, int slot);
void cssStyleChildren(CssHost&, int slot);
// a dialog or popover drawn in the top layer styles as a child of `owner`, after its sibling
// `after`; with no owner it styles where the scene has it
void cssStyleOwner(CssHost&, int slot, int owner, int after);
void cssStyleInvalidate(CssHost&, int slot);
bool cssTextRequiresRestyle(CssHost&, int slot, std::string_view next);
void cssStyleElement(CssHost&, int slot, std::span<const uint8_t>, CssElementBatch*);
void cssStyleSheet(CssHost&, std::span<const uint8_t>, CssElementBatch* = nullptr);
bool cssStyleVector(CssHost&, int slot, std::span<const uint8_t>);
bool cssStyleVectorMotion(CssStyle*, int slot, uint32_t channel, uint32_t unit, std::optional<double> value);
// the element's own listeners changed, so what it derives from them changes
void cssDomListenChanged(CssHost&, int slot);
bool cssStyleRestyle(CssHost&);
bool cssStyleHasWork(CssHost&);
bool cssStyleFontMetricsChanged(CssHost&);
bool cssStyleAnimating(const CssStyle*);
// what a style still moves towards an end, or nullptr
const char* cssStyleEnding(const CssStyle*, double time);
bool cssStyleFrame(CssHost&, double time);
const double* cssStyleHitSlop(CssHost&, int slot);
// the entry span the element's computed style holds for one field, empty without one
std::span<const peach_style_entry> cssStyleComputedEntry(CssHost&, int slot, uint32_t field);
void cssStyleScrollChanged(CssHost&);
bool cssStyleMeasureContainers(CssHost&);
bool cssStyleMeasureAnchors(CssHost&);
bool cssStyleHasAnchors(const CssStyle*);
std::vector<std::pair<int, std::string_view>> cssStyleViewTransitionNames(const CssStyle*);
CssSelectionPaint cssStyleSelection(CssHost&, int slot, bool withDefault = true);
// what the page's ::selection gives a field, whose text and band the platform draws
CssSelectionPaint cssStyleFieldSelection(CssHost&, int slot);
// the color the page's ::placeholder gives it, whether its placeholder shows or not
std::optional<peach::css::Color> cssStyleFieldPlaceholder(CssHost&, int slot);
uint64_t cssStylePseudoRevision(const CssStyle*);
bool cssStyleHasPlaceholderRules(const CssStyle*);
bool cssStyleWatchPlaceholder(CssStyle*, int slot);
std::optional<std::vector<int>> cssStyleTakeRestyledPlaceholders(CssStyle*);
bool cssStyleAnchorLayout(CssHost&, int slot, peach_core_style::Authored&);
int cssStyleDocumentViewport(CssHost&);
CssScrollPresentation cssStyleScrollPresentation(CssHost&, int slot);
std::optional<std::array<uint32_t, 2>> cssStyleCanvasSize(CssHost&, int slot);
void cssStylePositionBackground(CssHost&);
void cssStylePointer(CssHost&, int slot, bool active);
std::optional<bool> cssStylePointerNone(const CssStyle&, int slot);
bool cssInert(CssHost&, int slot);
void cssStyleFocus(CssHost&, int slot, bool visible);
int cssPointerTarget(CssHost&, int slot);
bool cssStyleDisabled(CssHost&, int slot);
uint64_t cssStyleDisabledRevision(CssHost&);
void cssStyleTextValueEmpty(CssHost&, int slot, std::optional<bool>);
std::string_view cssStyleAttribute(CssHost&, int slot, std::string_view name);
std::optional<std::string_view> cssStyleLinkHref(CssHost&, int slot);
uint8_t cssStyleTouchAction(CssHost&, int slot);
CssFieldMetrics cssStyleFieldMetrics(CssHost&, int slot);

class CssInlineElementRecord {
 public:
  void begin(std::string_view tag, std::string_view classes = {},
             std::initializer_list<std::pair<std::string_view, std::string_view>> attributes = {});
  void append(const peach_service_value& declarations);
  void number(std::string_view name, double value);
  void text(std::string_view name, std::string_view value);
  std::span<const uint8_t> finish();

 private:
  void word(uint32_t value);
  void string(std::string_view value);

  std::vector<uint8_t> bytes_;
  size_t countOffset_ = 0;
  uint32_t count_ = 0;
};

peach_status cssValidateElement(CssElementBatch&, std::span<const uint8_t>, CssClassDefinition&);
peach_status cssStageSheet(CssHost&, CssElementBatch&, peach_css_sheet_op, uint32_t id,
                           int32_t position, const uint8_t*, size_t, std::array<uint32_t, 4>&);
peach_status cssMediaMatch(const CssHost&, const uint8_t*, size_t, uint32_t*);
size_t cssQuerySelector(CssHost&, int slot, peach_selector_query,
                        const uint8_t*, size_t, peach_node*, size_t);
uint32_t cssAnimate(CssHost&, int slot, const uint8_t*, size_t, const char*, size_t,
                    double duration, double delay, double iterations, uint32_t direction, uint32_t fill);
uint32_t cssAnimation(CssHost&, int slot, uint32_t id, peach_animation_command, double value, double out[2]);
size_t cssAnimationTimes(CssHost&, int slot, double*, size_t);
size_t cssComputedStyle(CssHost&, int slot, uint8_t*, size_t);
uint32_t cssTextStyle(CssHost&, int slot, peach_css_text_style*);
uint32_t cssClassTextStyle(CssHost&, int slot, std::string_view tag, std::string_view classes,
                           peach_css_class_text_style*);
uint32_t cssColor(CssHost&, int slot, const char*, size_t, double rgba[4]);
size_t cssComputedValue(CssHost&, int slot, const char*, size_t, char*, size_t);
uint32_t cssSystemButton(CssHost&, int slot);
void cssSetState(CssHost&, int slot, uint32_t set, uint32_t clear);
uint32_t cssReadState(CssHost&, int slot);
#endif

}  // namespace peach_core_impl
