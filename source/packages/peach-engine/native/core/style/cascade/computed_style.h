#ifndef PEACH_CORE_STYLE_CASCADE_COMPUTED_STYLE_H_
#define PEACH_CORE_STYLE_CASCADE_COMPUTED_STYLE_H_

#include "value_background.h"
#include "value_animation.h"
#include "value_anchor.h"
#include "value_counters.h"
#include "value_effects.h"
#include "value_inline.h"
#include "value_scroll.h"
#include "../../input/touch_action.h"
#include "value_substitution.h"
#include "rule_set.h"
#include "../../../scene_table.h"

namespace peach::css {

struct MatchedBlock;
struct SheetChunk;
struct PreResolvedDeclaration;
class AtomTable;

struct ValueBlock {
  uint64_t identity;
  std::span<const AuthoredValue> declarations;
  CascadePosition position;
  bool hasRollback = false;
  const PreResolvedDeclaration* preResolved = nullptr;
  bool hasCustom = true;
};

struct StyleHints {
  std::string_view tag;
  std::string_view inputType;
  // a checkbox or radio the host draws at android's size
  bool androidCheckable = false;
  bool uikitSwitch = false;
  // peach_system_button, for a button on a host that draws its own
  uint8_t systemButton = 0;
  std::string_view direction;
  std::string_view width;
  std::string_view height;
  std::string_view columnSpan;
  std::string_view rowSpan;
  std::optional<double> intrinsicWidth;
  std::optional<double> intrinsicHeight;
  bool numericWidth = false;
  bool numericHeight = false;
  bool link = false;
  bool hidden = false;
  bool collapseWhitespace = false;
  bool svg = false;
  bool generated = false;
  bool marker = false;
  bool placeholder = false;
  bool placeholderMultiline = false;
  bool sliderThumb = false;
  bool sliderTrack = false;
  // the text an input button's label starts from
  std::string_view buttonLabel;
  uint64_t svgPresentationMask = 0;
  uint64_t svgPresentation = 0;

  bool operator==(const StyleHints&) const = default;
};

// hints a cache keeps, with texts of its own: an element's go with the element
struct OwnedHints {
  std::array<std::string, 8> strings;
  StyleHints view;

  explicit OwnedHints(const StyleHints& hints)
      : strings{std::string(hints.tag), std::string(hints.inputType), std::string(hints.direction),
                std::string(hints.width), std::string(hints.height), std::string(hints.columnSpan),
                std::string(hints.rowSpan), std::string(hints.buttonLabel)}, view(hints) {
    view.tag = strings[0];
    view.inputType = strings[1];
    view.direction = strings[2];
    view.width = strings[3];
    view.height = strings[4];
    view.columnSpan = strings[5];
    view.rowSpan = strings[6];
    view.buttonLabel = strings[7];
  }
  // the view points into the strings beside it
  OwnedHints(const OwnedHints&) = delete;
  OwnedHints& operator=(const OwnedHints&) = delete;
};

struct StyleInputs {
  LengthContext lengths;
  QueryEnvironment query;
  bool dark = false;
  uint64_t environmentRevision = 0;
  uint64_t registrationRevision = 0;
  uint64_t fontMetricsRevision = 0;
  ValueFunctions functions;
  FindVariableRegistration registration;
  std::function<std::optional<double>(std::string_view, double, double, bool)> zeroAdvance;
  std::function<std::optional<double>(std::string_view, double, double, bool)> xHeight;
  std::function<std::optional<double>(std::string_view, double, double, bool)> normalLineHeight;
};

struct ComputedText {
  double fontSize = 16;
  bool fontUsesPlatform = false;
  struct SizeAdjustment {
    enum Mode { Auto, None, Percentage } mode = Auto;
    double factor = 1;
    bool operator==(const SizeAdjustment&) const = default;
  } sizeAdjustment;
  std::optional<double> lineHeight;
  std::optional<double> lineHeightRatio;
  std::optional<Color> accent, caret;
  uint8_t schemes = 0; // 8 is explicit normal, which resets a native ancestor's override
  std::optional<bool> nativeDark;
  bool followsColorSchemePreference() const { return (schemes & 3) == 3; }
  bool rtl = false;
  std::string tableAlign;
  std::optional<ShadowValue> shadow;
  bool specifiesShadow = false;
  std::optional<double> borderCollapse, captionSide;
  std::optional<std::array<double, 2>> borderSpacing;
  // css pointer-events inherits, and none leaves descendants that set auto
  // targetable, so a none element maps to the core's box-none
  bool pointerNone = false;

  bool operator==(const ComputedText&) const = default;
};

struct ComputedGroup {
  Records entries;
  std::unique_ptr<const ComputedText> text;
};

struct PaintColorValue {
  Color color;
  ValueTokens currentColorExpression;

  bool operator==(const PaintColorValue&) const = default;
};

struct SvgPaint {
  enum Geometry { X, Y, Width, Height, Cx, Cy, R, Rx, Ry, X1, Y1, X2, Y2, Offset, Fx, Fy, Fr, GeometryCount };
  enum Inherited { Fill, Stroke, StrokeWidth, StrokeDasharray, StrokeDashoffset, FillOpacity, StrokeOpacity,
                   StrokeLinecap, StrokeLinejoin, StrokeMiterlimit, FillRule, ClipRule, Visibility, InheritedCount };
  std::array<std::optional<LengthPair>, GeometryCount> geometry;
  uint16_t specified = 0;
  std::string fillResource, strokeResource;
  Color color{0, 0, 0, 1}, stopColor{0, 0, 0, 1};
  double stopOpacity = 1, miterLimit = 4;
  uint8_t lineCap = 0, lineJoin = 0;
  bool dark = false, hidden = false, evenOddFill = false, evenOddClip = false;
  std::optional<PaintColorValue> fill, stroke;
  std::optional<LengthPair> strokeWidth, dashOffset;
  std::optional<std::vector<LengthPair>> dashes;
  std::optional<double> fillOpacity, strokeOpacity;
  std::optional<bool> alphaMask;

  bool operator==(const SvgPaint&) const = default;
};

bool sameSvgPaint(const SvgPaint* before, const SvgPaint* after);

// an image whose value reads custom properties, kept to resolve again as those animate
struct AnimatedImage {
  ValueTokens source;
  LengthContext lengths;
  QueryEnvironment environment;
  Color color;
  bool shorthand, dark;
};

struct ComputedStyle {
  std::array<std::shared_ptr<const ComputedGroup>, static_cast<size_t>(StyleGroup::Count)> groups;
  std::shared_ptr<const ComputedGroup> inheritedPassThrough;
  std::shared_ptr<const Variables> variables;
  ValueDependencies dependencies;
  std::vector<std::string> containerNames;
  std::vector<std::string> variableOverrides;
  std::string_view containerType = "normal";
  double rootFontSize = 16;
  double rootLineHeight = 19.2;
  bool rn = false;
  bool rootFontUsesPlatform = false;
  bool declaresColor = false;
  bool containsDocumentPaint = false;
  bool cssContainingBlock = false;
  bool willChangeOpacity = false, willChangeContainingBlock = false;
  peach_scene::OverflowClipStyle overflowClip;
  bool explicitInheritance = false;
  bool inlineStaticPosition = false;
  std::array<std::shared_ptr<const Records>, 4> transforms;
  std::shared_ptr<const std::vector<ShadowValue>> shadows;
  std::array<std::shared_ptr<const FilterOperations>, 2> filters;
  std::optional<std::string> clipPath, clipRect;
  std::array<uint8_t, 4> borderStrokes{};
  uint8_t outlineStroke = 0;
  std::shared_ptr<const GeneratedContent> generatedContent;
  std::shared_ptr<const CounterChanges> counters;
  std::shared_ptr<const ComputedPaint> paint;
  std::shared_ptr<const AnimatedImage> animatedBackground, animatedMask;
  std::shared_ptr<const std::map<uint32_t, PaintColorValue>> paintColors;
  std::shared_ptr<const SvgPaint> svgPaint;
  std::optional<ScrollSnap> scrollSnap;
  std::array<double, 4> hitSlop{};
  ScrollPresentation scrollPresentation;
  uint8_t touchAction = input::touch_action::kAuto;
  bool fieldSizingContent = false;
  std::optional<std::array<float, 2>> controlIntrinsicSize;
  uint8_t systemButton = 0;
  std::shared_ptr<const AnchorStyle> anchor;
  std::shared_ptr<const std::string> viewTransitionName;
  std::shared_ptr<const TransitionList> transitions;
  std::shared_ptr<const AnimationList> animationList;
  std::shared_ptr<const std::vector<StyleAnimation>> animations;

  const ComputedGroup& group(StyleGroup group) const { return *groups[static_cast<size_t>(group)]; }
  const std::shared_ptr<const ComputedGroup>& inheritedGroupPtr() const {
    return rn ? inheritedPassThrough : groups[static_cast<size_t>(StyleGroup::Inherited)];
  }
  const peach_style_entry* entry(StyleGroup group, uint32_t field) const;
  bool canReuseWithParent(const ComputedStyle* before, const ComputedStyle* after) const;
  const ComputedText& text() const {
    const auto& target = inheritedGroupPtr();
    return *(target ? target->text : group(StyleGroup::Inherited).text);
  }
};

class ValueResolver {
 public:
  ValueResolver();
  ~ValueResolver();

  std::shared_ptr<const ComputedStyle> compute(
      std::span<const ValueBlock> blocks, const StyleHints& hints,
      const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs,
      const ComputedStyle* previous = nullptr);
  std::shared_ptr<const ComputedStyle> computeMatched(
      std::span<const MatchedBlock> blocks, const AtomTable& atoms, const StyleHints& hints,
      const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs,
      const ComputedStyle* previous = nullptr, const InlineStyle* inlineStyle = nullptr);
  // a style read once, as an animation keyframe is, which the shared cache would only retain
  std::shared_ptr<const ComputedStyle> computeTransient(
      std::span<const MatchedBlock> blocks, const AtomTable& atoms, const StyleHints& hints,
      const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs);
  void retireBlocks(const SheetChunk&);
  void clearMatched();

 private:
  std::shared_ptr<const ComputedStyle> computeCached(
      std::span<const ValueBlock>, const StyleHints&,
      const std::shared_ptr<const ComputedStyle>&, const StyleInputs&, const ComputedStyle*,
      const InlineStyle*);
  std::shared_ptr<const ComputedStyle> computeUncached(
      std::span<const ValueBlock>, const StyleHints&,
      const std::shared_ptr<const ComputedStyle>&, const StyleInputs&, const ComputedStyle*);

  class Cache;
  std::unique_ptr<Cache> cache_;
};

bool supportsDeclaration(std::string_view name, ValueView value);
int svgPresentationAttributeIndex(std::string_view name);
bool isSvgPresentationAttribute(std::string_view name);
void appendStyleChanges(const ComputedStyle* before, const ComputedStyle& after, Records& changes);

}  // namespace peach::css

#endif
