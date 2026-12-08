#include "style_record.h"
#include "../core/style/edge_cascade.h"
#include "block_layout.h"
#include "grid_layout.h"
#include <yoga/YGEnums.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
namespace peach_layout_style {
namespace {
constexpr int kWidth = 0, kHeight = 1, kMinWidth = 2, kMinHeight = 3, kMaxWidth = 4,
              kMaxHeight = 5, kFlexBasis = 6, kPadding = 7, kMargin = 16, kPosition = 25,
              kGap = 34, kFlex = 37, kFlexGrow = 38, kFlexShrink = 39, kAspectRatio = 40,
              kBorder = 41;
constexpr int kDirection = 0, kFlexDirection = 1, kJustifyContent = 2, kAlignContent = 3,
              kAlignItems = 4, kAlignSelf = 5, kPositionType = 6, kFlexWrap = 7, kOverflow = 8,
              kDisplay = kRecordDisplay, kKind = 10, kTextRounding = 11, kBoxSizing = 12,
              kFloat = 13, kClear = 14;
constexpr uint8_t kYogaUndefined = 0, kYogaPoint = 1, kYogaPercent = 2, kYogaAuto = 3;
constexpr int kLeft = 0, kTop = 1, kRight = 2, kBottom = 3, kStart = 4, kEnd = 5,
              kHorizontal = 6, kVertical = 7, kAll = 8;
constexpr int kGutterColumn = 0, kGutterRow = 1, kGutterAll = 2;
constexpr uint8_t kAlignAuto = 0, kAlignFlexStart = 1, kAlignCenter = 2, kAlignFlexEnd = 3,
                  kAlignStretch = 4, kAlignBaseline = 5, kAlignSpaceBetween = 6,
                  kAlignSpaceAround = 7, kAlignSpaceEvenly = 8,
                  kAlignStart = 9, kAlignEnd = 10, kAlignSelfStart = 11, kAlignSelfEnd = 12;

bool authored(const Authored& style, Key key) { return style.unit[key] != 0; }
uint32_t unitOf(const Authored& style, Key key) { return style.unit[key] - 1u; }
float number(const Authored& style, Key key) {
  return authored(style, key) ? style.value[key] : NAN;
}
uint32_t ordinal(const Authored& style, Key key) {
  if (!authored(style, key)) return UINT32_MAX;
  const float v = style.value[key];
  if (!std::isfinite(v) || v < 0.0f || v >= 4294967296.0f) return UINT32_MAX;
  return static_cast<uint32_t>(v);
}

struct Record {
  float* values;
  uint8_t* units;
  bool native;
  void write(int index, uint8_t unit, float value) const {
    units[index] = unit;
    values[index] = value;
  }
  void length(int index, const Authored& style, Key key) const {
    if (!authored(style, key) || unitOf(style, key) == kUnitUnset) return write(index, kYogaUndefined, NAN);
    switch (unitOf(style, key)) {
      case kUnitPoint: return write(index, kYogaPoint, native ? style.value[key] : style.value[key] + 0.0f);
      case kUnitPercent: return write(index, kYogaPercent, native ? style.value[key] : style.value[key] + 0.0f);
      case kUnitIntrinsic: {
        constexpr uint8_t units[] = {kYogaAuto, YGUnitMinContent, YGUnitMaxContent, YGUnitFitContent};
        return write(index, units[static_cast<int>(style.value[key])], NAN);
      }
      case kUnitCalculated: return write(index, YGUnitCalculated, style.value[key]);
      default: return write(index, kYogaAuto, NAN);
    }
  }
  void alias(int index, const Authored& style, Key key) const {
    if (authored(style, key) && unitOf(style, key) != kUnitUnset) length(index, style, key);
  }
  void dimension(int index, const Authored& style, Key key) const {
    if (authored(style, key) && unitOf(style, key) != kUnitAuto) length(index, style, key);
    else write(index, kYogaAuto, NAN);
  }
};

void writePadding(const Record& r, int p, const Authored& s) {
  r.length(p + kAll, s, k_padding);
  r.length(p + kTop, s, k_paddingTop);
  r.length(p + kRight, s, k_paddingRight);
  r.length(p + kLeft, s, k_paddingLeft);
  r.length(p + kHorizontal, s, k_paddingHorizontal);
  r.length(p + kVertical, s, k_paddingVertical);
  r.length(p + kStart, s, k_paddingStart);
  r.length(p + kEnd, s, k_paddingEnd);
  r.length(p + kBottom, s, k_paddingBottom);
  r.alias(p + kHorizontal, s, k_paddingInline);
  r.alias(p + kStart, s, k_paddingInlineStart);
  r.alias(p + kEnd, s, k_paddingInlineEnd);
  r.alias(p + kVertical, s, k_paddingBlock);
  if (!authored(s, k_paddingTop)) r.alias(p + kTop, s, k_paddingBlockStart);
  if (!authored(s, k_paddingBottom)) r.alias(p + kBottom, s, k_paddingBlockEnd);
}

template<size_t Count>
uint8_t align(uint32_t member, const uint8_t (&values)[Count], uint8_t fallback, bool native) {
  if (native) return member <= kAlignSpaceEvenly ? static_cast<uint8_t>(member) : fallback;
  return member < Count ? values[member] : fallback;
}

}  // namespace

void paddingStyleEdges(const Authored& style, double (&edges)[11]) {
  float values[9];
  uint8_t units[9];
  writePadding({values, units, true}, 0, style);
  constexpr int order[] = {kAll, kHorizontal, kVertical, kStart, kEnd, kLeft, kTop, kRight, kBottom};
  unsigned defined = 0, numeric = 0;
  for (unsigned i = 0; i < 9; ++i) {
    const auto edge = order[i];
    if (units[edge] != kYogaUndefined) defined |= 1u << i;
    if (units[edge] == kYogaPoint) numeric |= 1u << i;
    edges[i] = units[edge] == kYogaPoint ? values[edge] : 0;
  }
  edges[9] = defined;
  edges[10] = numeric;
}

double textBackgroundPadding(const Authored& style) {
  double authored[11], edges[4];
  paddingStyleEdges(style, authored);
  peach_style_store::resolveEdges(authored, ordinal(style, k_direction) == kEnum_direction_rtl, edges);
  return std::max({0.0, edges[0], edges[2]});
}

void adjustScrollPadding(float* values, uint8_t* units, const float edges[4], bool rtl) {
  const auto apply = [&](float inset, int logical, int physical, int axis) {
    if (!inset) return;
    const int target = kPadding + logical;
    int source = target;
    for (int edge : {physical, axis, kAll})
      if (units[source] == kYogaUndefined) source = kPadding + edge;
    if (units[source] == kYogaPercent) return;
    const float padding = units[source] == kYogaPoint ? values[source] : 0;
    values[target] = inset > 0 ? std::max(padding, inset) : std::max(0.0f, padding + inset);
    units[target] = kYogaPoint;
  };
  apply(edges[0], kTop, kTop, kVertical);
  apply(edges[1], rtl ? kStart : kEnd, kRight, kHorizontal);
  apply(edges[2], kBottom, kBottom, kVertical);
  apply(edges[3], rtl ? kEnd : kStart, kLeft, kHorizontal);
}

void encode(const Authored& s, float* values, uint8_t* units, uint8_t* enums, uint32_t flags) {
  static constexpr uint8_t alignItems[] = {
      kAlignFlexStart, kAlignFlexEnd, kAlignCenter, kAlignStretch, kAlignBaseline, kAlignFlexEnd,
      kAlignSelfStart, kAlignSelfEnd, kAlignStart, kAlignEnd};
  static constexpr uint8_t alignContent[] = {
      kAlignFlexStart, kAlignFlexEnd, kAlignCenter, kAlignStretch,
      kAlignSpaceBetween, kAlignSpaceAround, kAlignSpaceEvenly, kAlignStart, kAlignEnd};
  static constexpr uint8_t alignSelf[] = {
      kAlignAuto, kAlignFlexStart, kAlignFlexEnd, kAlignCenter,
      kAlignStretch, kAlignBaseline, kAlignFlexEnd, kAlignSelfStart, kAlignSelfEnd, kAlignStart, kAlignEnd};
  static_assert(sizeof(alignItems) == kEnum_alignItems_COUNT);
  static_assert(sizeof(alignContent) == kEnum_alignContent_COUNT);
  static_assert(sizeof(alignSelf) == kEnum_alignSelf_COUNT);
  const Record r{values, units, (flags & kReactNative) != 0};

  values[kFlex] = number(s, k_flex);
  values[kFlexGrow] = number(s, k_flexGrow);
  values[kFlexShrink] = number(s, k_flexShrink);
  values[kAspectRatio] = number(s, k_aspectRatio);
  r.dimension(kFlexBasis, s, k_flexBasis);

  switch (ordinal(s, k_direction)) {
    case kEnum_direction_rtl: enums[kDirection] = 2; break;
    case kEnum_direction_ltr: enums[kDirection] = 1; break;
    default: enums[kDirection] = 0;
  }
  switch (ordinal(s, k_flexDirection)) {
    case kEnum_flexDirection_row: enums[kFlexDirection] = 2; break;
    case kEnum_flexDirection_row_reverse: enums[kFlexDirection] = 3; break;
    case kEnum_flexDirection_column_reverse: enums[kFlexDirection] = 1; break;
    default: enums[kFlexDirection] = 0;
  }
  // controller layouts use the named authored enums even on the Yoga path.
  const bool yogaAlignment = (flags & (kReactNative | kControllerLayout)) == kReactNative;
  enums[kAlignContent] = align(ordinal(s, k_alignContent), alignContent, kAlignFlexStart, yogaAlignment);
  enums[kAlignItems] = align(ordinal(s, k_alignItems), alignItems, kAlignStretch, yogaAlignment);
  const auto justify = ordinal(s, k_justifyContent);
  switch (justify) {
    case kEnum_justifyContent_flex_end: enums[kJustifyContent] = 3; break;
    case kEnum_justifyContent_center: enums[kJustifyContent] = 2; break;
    case kEnum_justifyContent_space_between: enums[kJustifyContent] = 4; break;
    case kEnum_justifyContent_space_around: enums[kJustifyContent] = 5; break;
    case kEnum_justifyContent_space_evenly: enums[kJustifyContent] = 6; break;
    case kEnum_justifyContent_left: case kEnum_justifyContent_right:
    case kEnum_justifyContent_start: case kEnum_justifyContent_end: {
      const uint8_t flow = enums[kFlexDirection];
      const bool physical = justify == kEnum_justifyContent_left || justify == kEnum_justifyContent_right;
      const bool end = physical && flow >= 2
          ? (justify == kEnum_justifyContent_right) != (enums[kDirection] == 2)
          : justify == kEnum_justifyContent_end;
      enums[kJustifyContent] = end != bool(flow & 1) ? 3 : 1;
      break;
    }
    default: enums[kJustifyContent] = 1;
  }
  enums[kAlignSelf] = align(ordinal(s, k_alignSelf), alignSelf,
                            kAlignAuto, yogaAlignment);
  switch (ordinal(s, k_flexWrap)) {
    case kEnum_flexWrap_wrap: enums[kFlexWrap] = 1; break;
    case kEnum_flexWrap_wrap_reverse: enums[kFlexWrap] = 2; break;
    default: enums[kFlexWrap] = 0;
  }
  switch (ordinal(s, k_position)) {
    case kEnum_position_absolute: enums[kPositionType] = 2; break;
    case kEnum_position_static: enums[kPositionType] = 0; break;
    case kEnum_position_fixed: enums[kPositionType] = kViewportFixed; break;
    case kEnum_position_relative:
    case kEnum_position_sticky: enums[kPositionType] = 1; break;
    default: enums[kPositionType] = (flags & kCssLayout) ? 0 : 1;
  }
  switch (ordinal(s, k_overflow)) {
    case kEnum_overflow_hidden: enums[kOverflow] = 1; break;
    case kEnum_overflow_scroll: case kEnum_overflow_auto: enums[kOverflow] = 2; break;
    default: enums[kOverflow] = 0;
  }
  const auto display = ordinal(s, k_display);
  switch (display) {
    case kEnum_display_none: enums[kDisplay] = kRecordDisplayNone; break;
    case kEnum_display_contents: enums[kDisplay] = 2; break;
    case kEnum_display_block:
    case kEnum_display_list_item: enums[kDisplay] = 3; break;
    case kEnum_display_flow_root: enums[kDisplay] = 4; break;
    case kEnum_display_inline: enums[kDisplay] = 5; break;
    case kEnum_display_inline_block: enums[kDisplay] = 6; break;
    case kEnum_display_grid: enums[kDisplay] = flags & kReactNative ? 0 : peach_grid::kDisplayGrid; break;
    case kEnum_display_inline_grid: enums[kDisplay] = flags & kReactNative ? 0 : peach_grid::kDisplayInlineGrid; break;
    case kEnum_display_inline_flex: enums[kDisplay] = flags & kReactNative ? 0 : kEnum_display_inline_flex; break;
    default:
      enums[kDisplay] = !(flags & kReactNative) && display >= kEnum_display_table &&
          display <= kEnum_display_table_caption ? display : 0;
      break;
  }
  switch (ordinal(s, k_float)) {
    case kEnum_float_left: enums[kFloat] = 1; break;
    case kEnum_float_right: enums[kFloat] = 2; break;
    case kEnum_float_inline_start: enums[kFloat] = peach_block::kFloatInlineStart; break;
    case kEnum_float_inline_end: enums[kFloat] = peach_block::kFloatInlineEnd; break;
    default: enums[kFloat] = 0;
  }
  switch (ordinal(s, k_clear)) {
    case kEnum_clear_left: enums[kClear] = 1; break;
    case kEnum_clear_right: enums[kClear] = 2; break;
    case kEnum_clear_both: enums[kClear] = 3; break;
    case kEnum_clear_inline_start: enums[kClear] = peach_block::kFloatInlineStart; break;
    case kEnum_clear_inline_end: enums[kClear] = peach_block::kFloatInlineEnd; break;
    default: enums[kClear] = 0;
  }
  if (flags & kReactNative) {
    if (enums[kDisplay] > 2) enums[kDisplay] = 0;
    enums[kFloat] = enums[kClear] = 0;
  }
  enums[kKind] = (flags & kPortal) ? 1 : 0;
  enums[kTextRounding] = (flags & kTextInput) ? 1 : 0;
  enums[kBoxSizing] = ordinal(s, k_boxSizing) == kEnum_boxSizing_content_box ? 1 : 0;

  r.dimension(kWidth, s, k_width);
  r.dimension(kHeight, s, k_height);
  r.length(kMinWidth, s, k_minWidth);
  r.length(kMinHeight, s, k_minHeight);
  r.length(kMaxWidth, s, k_maxWidth);
  r.length(kMaxHeight, s, k_maxHeight);

  writePadding(r, kPadding, s);

  const int m = kMargin;
  r.length(m + kAll, s, k_margin);
  r.length(m + kTop, s, k_marginTop);
  r.length(m + kRight, s, k_marginRight);
  r.length(m + kBottom, s, k_marginBottom);
  r.length(m + kLeft, s, k_marginLeft);
  r.length(m + kHorizontal, s, k_marginHorizontal);
  r.length(m + kVertical, s, k_marginVertical);
  r.length(m + kStart, s, k_marginStart);
  r.length(m + kEnd, s, k_marginEnd);
  r.alias(m + kHorizontal, s, k_marginInline);
  r.alias(m + kStart, s, k_marginInlineStart);
  r.alias(m + kEnd, s, k_marginInlineEnd);
  r.alias(m + kVertical, s, k_marginBlock);
  if (!authored(s, k_marginTop)) r.alias(m + kTop, s, k_marginBlockStart);
  if (!authored(s, k_marginBottom)) r.alias(m + kBottom, s, k_marginBlockEnd);

  const int o = kPosition;
  r.length(o + kTop, s, k_top);
  r.length(o + kRight, s, k_right);
  r.length(o + kBottom, s, k_bottom);
  r.length(o + kLeft, s, k_left);
  r.length(o + kStart, s, k_start);
  r.length(o + kEnd, s, k_end);
  r.length(o + kHorizontal, s, k_insetInline);
  r.length(o + kVertical, s, k_insetBlock);
  r.length(o + kAll, s, k_inset);
  r.alias(o + kStart, s, k_insetInlineStart);
  r.alias(o + kEnd, s, k_insetInlineEnd);
  if (!authored(s, k_top)) r.alias(o + kTop, s, k_insetBlockStart);
  if (!authored(s, k_bottom)) r.alias(o + kBottom, s, k_insetBlockEnd);

  float* border = values + kBorder;
  border[kAll] = number(s, k_borderWidth);
  border[kTop] = number(s, k_borderTopWidth);
  border[kRight] = number(s, k_borderRightWidth);
  border[kBottom] = number(s, k_borderBottomWidth);
  border[kLeft] = number(s, k_borderLeftWidth);
  border[kStart] = border[kEnd] = border[kHorizontal] = border[kVertical] = NAN;

  r.length(kGap + kGutterAll, s, k_gap);
  r.length(kGap + kGutterRow, s, k_rowGap);
  r.length(kGap + kGutterColumn, s, k_columnGap);
}

}  // namespace peach_layout_style

namespace peach_layout_style {
}  // namespace peach_layout_style
