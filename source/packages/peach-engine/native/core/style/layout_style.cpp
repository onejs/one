#include "layout_style.h"

#include "mutation_flags.h"
#include "style_entries.h"
#include "style_store.h"
#include "edge_cascade.h"
#include "../hot_ops.h"
#include "../../layout/style_record.h"
#ifndef PEACH_CORE_ABI
#ifndef PEACH_GUEST
#include "../../layout/layout_adoption.h"
#endif
#include "../layout_transition.h"
#endif
#include "../../layout/layout.h"
#include "../../layout/layout_tree.h"
#include "../../layout/swift_layout.h"
#include "../node_kinds.h"
#include "../node_table.h"
#include "../scene_slots.h"
#include "../utf.h"
#include "../../paint/paint_facts.h"
#include "../txn.h"
#include "../../scene_table.h"

#include <cmath>
#include <cstring>
#include <algorithm>
#include <string_view>
#include <limits>
#include <memory>
#include <vector>
#include <unordered_map>
#include <emscripten/emscripten.h>

namespace peach_style_store {

namespace {

constexpr uint32_t kLengths[] = {
    field("height"),        field("margin"),          field("marginVertical"),
    field("marginTop"),     field("marginBottom"),    field("padding"),
    field("paddingVertical"), field("paddingTop"),    field("paddingBottom"),
    field("gap"),           field("rowGap"),          field("width"),
    field("maxHeight"),     field("minHeight"),       field("flexBasis"),
    field("flex"),          field("flexGrow"),        field("marginHorizontal"),
    field("marginLeft"),    field("marginRight"),     field("marginStart"),
    field("marginEnd"),
};
constexpr size_t kLengthCount = sizeof(kLengths) / sizeof(kLengths[0]);
constexpr uint32_t kFlags[] = {
    field("_uikitLabel"),          field("_coreTextLine"),
    field("_swiftUIText"),         field("_swiftUILayout"),
    field("_swiftUIFrameSnapped"), field("_uikitPresentationFrame"),
    field("_swiftUIListSection"),  field("_swiftUIListCell"),
    field("_swiftUIListSeparator"), field("_swiftUIPlatformView"),
    field("_uikitControlContent"), field("_swiftUIRNHostMatchesVertical"),
    field("_textKitLeadingAbove"), field("_pixelSnapped"),
};
constexpr size_t kFlagCount = sizeof(kFlags) / sizeof(kFlags[0]);

constexpr uint32_t kSwift = field("_swift");
constexpr uint32_t kLayoutWrite = field("__layoutWrite");
constexpr uint32_t kLayoutDynamic = field("__layoutDynamic");

size_t g_authoredDirectionCount = 0;

bool isExplicitDirection(int direction) {
  return direction == peach_layout_style::kEnum_direction_rtl ||
      direction == peach_layout_style::kEnum_direction_ltr;
}

struct DirectionField {
  int value = -1;
  DirectionField() = default;
  DirectionField(const DirectionField& other) : value(other.value) {
    if (isExplicitDirection(value)) ++g_authoredDirectionCount;
  }
  DirectionField(DirectionField&& other) noexcept : value(other.value) {
    other.value = -1;
  }
  DirectionField& operator=(const DirectionField& other) {
    set(other.value);
    return *this;
  }
  DirectionField& operator=(DirectionField&& other) noexcept {
    if (this != &other) {
      set(other.value);
      other.set(-1);
    }
    return *this;
  }
  ~DirectionField() {
    if (isExplicitDirection(value)) --g_authoredDirectionCount;
  }
  void set(int next) {
    const bool had = isExplicitDirection(value);
    const bool has = isExplicitDirection(next);
    if (had != has) g_authoredDirectionCount += has ? 1 : -1;
    value = next;
  }
  operator int() const { return value; }
};

}  // namespace

struct LayoutRecord {
  double padding[11]{};
  double margin[11]{};
  double lengthValues[kLengthCount]{};
  uint8_t lengthKinds[kLengthCount]{};
  int flexDirection = -1;
  int position = -1;
  DirectionField direction;
  int alignSelf = -1;
  int alignItems = -1;
  uint32_t flags = 0;
  bool dynamic = false;
  std::shared_ptr<const SwiftStyle> swift;
  std::vector<AdoptionFact> adoptions;

  LayoutLength lengthAt(int index) const { return {lengthKinds[index], lengthValues[index]}; }
};

namespace {

LayoutRecord g_scratch;
std::unordered_map<uint32_t, uint32_t> gAdoptionNames;

uint32_t adoptionFamily(std::string_view name) {
  if (name.substr(0, 6) == "margin") return kMarginFact;
  if (name.substr(0, 7) == "padding") return kPaddingFact;
  if (name.substr(0, 6) == "border" && name.size() >= 11 && name.substr(name.size() - 5) == "Width") return kBorderFact;
  if (name.substr(0, 8) == "minWidth" || name.substr(0, 9) == "minHeight") return kMinFact;
  if (name == "maxWidth" || name == "maxHeight") return kMaxFact;
  for (auto key : {"left", "top", "bottom", "right", "width", "height", "aspectRatio", "start", "end",
                   "position", "display", "direction"})
    if (name == key) return kLayoutFact;
  return 0;
}

template <size_t Buckets, size_t Count>
struct FieldIndices {
  const uint32_t (&fields)[Count];
  std::array<int8_t, Buckets> indices;

  constexpr explicit FieldIndices(const uint32_t (&fields)[Count]) : fields(fields) {
    indices.fill(-1);
    for (size_t index = 0; index < Count; ++index)
      indices[bucket(fields[index])] = static_cast<int8_t>(index);
  }

  constexpr size_t bucket(uint32_t field) const {
    const size_t mask = Buckets - 1;
    size_t at = (field ^ (field >> 16)) & mask;
    while (indices[at] >= 0 && fields[indices[at]] != field) at = (at + 1) & mask;
    return at;
  }

  constexpr int index(uint32_t field) const { return indices[bucket(field)]; }
};

constexpr FieldIndices<64, kLengthCount> lengthFields(kLengths);
constexpr FieldIndices<32, kFlagCount> flagFields(kFlags);
constexpr int lengthIndex(uint32_t f) { return lengthFields.index(f); }
constexpr int flagIndex(uint32_t f) { return flagFields.index(f); }

constexpr uint32_t flagMask(uint32_t f) { return 1u << flagIndex(f); }

int enumCount(uint32_t f) {
  if (f == field("flexDirection")) return peach_layout_style::kEnum_flexDirection_COUNT;
  if (f == field("position")) return peach_layout_style::kEnum_position_COUNT;
  if (f == field("direction")) return peach_layout_style::kEnum_direction_COUNT;
  if (f == field("alignSelf") || f == field("alignItems")) return kAlignOther + 1;
  return 0;
}

const LayoutRecord& recordForRead(int slot) {
  return slot < 0 ? g_scratch : readDerivedStyle(slot, &DerivedStyleRecords::layout);
}

// a nonfinite number travels as a code in value[2]: 1 NaN, 2 Infinity, 3 -Infinity
double lengthValue(const peach_style_entry& entry) {
  switch (static_cast<int>(entry.value[2])) {
    case 1: return std::numeric_limits<double>::quiet_NaN();
    case 2: return std::numeric_limits<double>::infinity();
    case 3: return -std::numeric_limits<double>::infinity();
    default: return entry.value[0];
  }
}

// the swiftui layout keys (peach-kit swift-layout-contract.ts) that write
// their number into the parameter row as is
struct SwiftParam {
  uint32_t field;
  uint8_t index;
};
constexpr SwiftParam kSwiftParams[] = {
    {field("spacing"), 0},          {field("frameAlignX"), 3},   {field("frameAlignY"), 4},
    {field("priority"), 5},         {field("minWidth"), 10},
    {field("idealWidth"), 11},      {field("maxWidth"), 12},     {field("minHeight"), 13},
    {field("idealHeight"), 14},     {field("maxHeight"), 15},
    {field("spacerMinLength"), 19}, {field("guideX"), 21},
    {field("guideXAt"), 22},        {field("guideY"), 23},       {field("guideYAt"), 24},
    {field("rowSpacing"), 28},      {field("gridCellColumns"), 34}, {field("gridAnchorX"), 36},
    {field("gridAnchorY"), 37},     {field("gridColumnAlignment"), 38}, {field("fitAxes"), 39},
    {field("ignoresSafeAreaEdges"), 40}, {field("ignoresSafeAreaRegions"), 41},
    {field("aspectRatio"), peach_swift::kAspectRatio},
    {field("aspectRatioContentMode"), peach_swift::kAspectRatioContentMode},
    {field("defaultListSectionMarginEdges"), peach_swift::kDefaultListSectionMarginEdges},
    {field("defaultListRowInsetEdges"), peach_swift::kDefaultListRowInsetEdges},
    {field("listSectionSafeAreaEdges"), peach_swift::kListSectionSafeAreaEdges},
    {field("listSectionIndexWidth"), peach_swift::kListSectionIndexWidth},
    {field("safeAreaBarCount"), peach_swift::kSafeAreaBarCount},
    {field("safeAreaPadding"), peach_swift::kSafeAreaPadding},
    {field("calendarInset"), peach_swift::kCalendarInset},
    {field("calendarUnplaced"), peach_swift::kCalendarUnplaced},
    {field("rightToLeft"), peach_swift::kRightToLeft},
    {field("positionX"), peach_swift::kPositionX},
    {field("positionY"), peach_swift::kPositionY},
    {field("zStackAlignX"), peach_swift::kZStackAlignX},
    {field("zStackAlignY"), peach_swift::kZStackAlignY},
    {field("containerAxes"), peach_swift::kContainerAxes},
    {field("containerCount"), peach_swift::kContainerCount},
    {field("containerSpan"), peach_swift::kContainerSpan},
    {field("containerSpacing"), peach_swift::kContainerSpacing},
    {field("lazyContent"), peach_swift::kLazyContent},
    {field("explicitFirstBaseline"), peach_swift::kExplicitFirstBaseline},
    {field("explicitLastBaseline"), peach_swift::kExplicitLastBaseline},
};
// swift_layout.h Kind, from 1; a leaf is laid out by yoga
constexpr std::string_view kSwiftKinds[] = {
    "host", "hstack", "vstack", "zstack", "spacer", "leaf", "background", "grid",
    "gridRow", "shape", "circle", "lazyVGrid", "lazyHGrid", "viewThatFits", "fitCandidate", "custom",
    "geometryReader", "scroll", "windowRoot", "listRow", "uikitHosting", "multiDatePicker",
};
constexpr uint8_t kStackAlignment = 2, kSpaceKind = 1, kFixedSize = 18, kAxis = 20,
                  kBoundsProposal = 29, kHostMatchContents = 30, kGridUnsizedAxes = 35;

double swiftNumber(const peach_style_entry& entry) {
  return entry.unit == PEACH_STYLE_NUMBER ? lengthValue(entry)
                                          : std::numeric_limits<double>::quiet_NaN();
}
std::string_view swiftText(const peach_style_entry& entry) {
  return entry.unit == PEACH_STYLE_TEXT ? styleText(entry) : std::string_view{};
}

void setTrack(SwiftStyle& s, const peach_style_entry& entry) {
  const uint32_t f = entry.field;
  if (f == field("kind")) {
    const std::string_view kind = swiftText(entry);
    const double values[] = {kind == "fixed" ? 0.0 : kind == "adaptive" ? 2.0 : 1.0,
                             std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity(), 0, 8, 0.5, 0.5};
    s.trackRows.insert(s.trackRows.end(), values, values + 7);
    return;
  }
  if (s.trackRows.empty()) return;
  double* row = s.trackRows.data() + s.trackRows.size() - 7;
  if (f == field("min")) row[1] = swiftNumber(entry);
  else if (f == field("max")) row[2] = swiftNumber(entry);
  else if (f == field("value")) row[3] = swiftNumber(entry);
  else if (f == field("spacing")) row[4] = swiftNumber(entry);
  else if (f == field("alignH") || f == field("alignV")) {
    const std::string_view value = swiftText(entry);
    double& at = row[f == field("alignH") ? 5 : 6];
    if (value == "center") at = 0.5;
    else if (value == "leading" || value == "top") at = 0;
    else if (value == "trailing" || value == "bottom") at = 1;
    else if (!s.badTrack) {
      s.badTrack = true;
      s.badAlignment = value;
    }
  }
}

void setSwiftKey(SwiftStyle& s, const peach_style_entry* item, size_t span) {
  const peach_style_entry& entry = *item;
  const uint32_t f = entry.field;
  if (f == field("matchSource") || f == field("matchFollower") || f == field("matchX") ||
      f == field("matchY") || f == field("matchPosition") || f == field("matchSize") || f == field("matchProgress")) {
    if (!s.match) s.match = std::make_shared<SwiftMatch>();
    if (f == field("matchX")) s.match->x = swiftNumber(entry);
    else if (f == field("matchY")) s.match->y = swiftNumber(entry);
    else if (f == field("matchProgress")) s.match->progress = swiftNumber(entry);
    else if (f == field("matchSize")) s.match->size = swiftNumber(entry) == 1;
    else if (f == field("matchPosition")) s.match->position = swiftNumber(entry) == 1;
    else {
      s.match->source = f == field("matchSource");
      s.match->key = swiftText(entry);
    }
    return;
  }
  if (f == field("width") || f == field("height")) {
    (f == field("width") ? s.frameWidth : s.frameHeight) = swiftNumber(entry);
    return;
  }
  if (f == field("spaceTop")) { s.textSpacing.top = swiftNumber(entry); return; }
  if (f == field("spaceBottom")) { s.textSpacing.bottom = swiftNumber(entry); return; }
  if (f == field("spaceLeading")) { s.textSpacing.leading = swiftNumber(entry); return; }
  if (f == field("padTop")) { s.padding.top = swiftNumber(entry); return; }
  if (f == field("padLeading")) { s.padding.leading = swiftNumber(entry); return; }
  if (f == field("padBottom")) { s.padding.bottom = swiftNumber(entry); return; }
  if (f == field("padTrailing")) { s.padding.trailing = swiftNumber(entry); return; }
  for (const SwiftParam& param : kSwiftParams)
    if (param.field == f) {
      s.params.emplace_back(param.index, static_cast<float>(swiftNumber(entry)));
      return;
    }
  const std::string_view text = swiftText(entry);
  const auto param = [&](uint8_t index, double value) {
    s.params.emplace_back(index, static_cast<float>(value));
  };
  if (f == field("kind")) {
    for (size_t index = 0; index < sizeof(kSwiftKinds) / sizeof(kSwiftKinds[0]); ++index)
      if (kSwiftKinds[index] == text) s.kind = text == "leaf" ? 0 : static_cast<int>(index) + 1;
  } else if (f == field("alignment")) {
    param(kStackAlignment, text == "firstLine" ? -1 : swiftNumber(entry));
  } else if (f == field("fixedSize")) {
    param(kFixedSize, text == "horizontal" ? 1 : text == "vertical" ? 2 : 3);
  } else if (f == field("axis")) {
    param(kAxis, text == "horizontal" ? 1 : text == "both" ? 3 : 2);
  } else if (f == field("space")) {
    param(kSpaceKind, text == "text" ? 1 : text == "plain" ? 3 : text == "listLabel" ? 4 : text == "unbuilt" ? 5 : 2);
  } else if (f == field("boundsProposal")) {
    if (swiftNumber(entry) == 1) param(kBoundsProposal, 1);
  } else if (f == field("hostRow")) {
    s.hostRow = swiftNumber(entry) == 1;
  } else if (f == field("gridUnsizedAxes")) {
    param(kGridUnsizedAxes, text == "both" ? 3 : text == "horizontal" ? 1 : 2);
  } else if (f == field("hostMatchContents")) {
    param(kHostMatchContents,
          text == "both" ? 3 : text == "horizontal" ? 1 : text == "vertical" ? 2 : 0);
  } else if (f == field("gridTracks") && entry.unit == PEACH_STYLE_LIST) {
    s.tracks = true;
    const peach_style_entry* track = item + 1;
    const peach_style_entry* end = item + span;
    const size_t count = entry.value[0] > 0 && std::isfinite(entry.value[0])
        ? static_cast<size_t>(entry.value[0]) : 0;
    for (size_t index = 0; index < count && track < end; ++index) {
      const size_t next = styleSpan(track, static_cast<size_t>(end - track), 2);
      if (!next) break;
      setTrack(s, *track);
      track += next;
    }
  }
}

void setSwift(SwiftStyle& s, const peach_style_entry* entry, size_t length) {
  s = SwiftStyle{};
  if (entry->unit != PEACH_STYLE_LIST) return;
  s.present = true;
  const peach_style_entry* item = entry + 1;
  const peach_style_entry* end = entry + length;
  const size_t count = entry->value[0] > 0 && std::isfinite(entry->value[0])
      ? static_cast<size_t>(entry->value[0]) : 0;
  for (size_t index = 0; index < count && item < end; ++index) {
    const size_t span = styleSpan(item, static_cast<size_t>(end - item), 1);
    if (!span) break;
    setSwiftKey(s, item, span);
    item += span;
  }
}

}  // namespace

bool layoutStyleOwns(uint32_t f) {
  return f == kLayoutWrite || f == kLayoutDynamic || f == field("__layoutName") || f == field("__layoutAdoption") || f == field("__layoutPadding") || f == field("__layoutMargin") || f == kSwift || lengthIndex(f) >= 0 || flagIndex(f) >= 0 || enumCount(f) > 0;
}

bool layoutStyleValid(const peach_style_entry* at, size_t length) {
  const peach_style_entry& entry = *at;
  if (entry.field == kLayoutWrite)
    return entry.unit == PEACH_STYLE_NUMBER && length == 1 &&
        (entry.value[0] == 0 || entry.value[0] == 1);
  if (entry.field == kLayoutDynamic)
    return entry.unit == PEACH_STYLE_NUMBER && length == 1 && entry.value[0] == 1;
  if (entry.field == field("__layoutName")) return entry.unit == PEACH_STYLE_TEXT;
  if (entry.field == field("__layoutAdoption"))
    return (entry.unit == PEACH_STYLE_UNSET && length == 1) ||
        (entry.unit == PEACH_STYLE_NUMBERS && static_cast<int>(entry.value[0]) % 6 == 0);
  if (entry.field == field("__layoutPadding") || entry.field == field("__layoutMargin"))
    return (entry.unit == PEACH_STYLE_UNSET && length == 1) ||
        (entry.unit == PEACH_STYLE_NUMBERS && entry.value[0] == 11);
  if (entry.field == kSwift) {
    if (entry.unit == PEACH_STYLE_UNSET) return length == 1;
    if (entry.unit != PEACH_STYLE_LIST) return false;
    const auto* end = at + length;
    for (auto* item = at + 1; item < end;) {
      const size_t span = styleSpan(item, static_cast<size_t>(end - item), 1);
      if (!span) return false;
      if (item->field == field("aspectRatio")) {
        const double ratio = swiftNumber(*item);
        if (!std::isfinite(ratio) || ratio <= 0 ||
            ratio > std::numeric_limits<float>::max() ||
            ratio < std::numeric_limits<float>::denorm_min()) return false;
      } else if (item->field == field("aspectRatioContentMode")) {
        const double mode = swiftNumber(*item);
        if (mode != 0 && mode != 1 && mode != 2) return false;
      } else if (item->field == field("defaultListSectionMarginEdges") ||
                 item->field == field("defaultListRowInsetEdges")) {
        const double edges = swiftNumber(*item);
        if (item->unit != PEACH_STYLE_NUMBER || (edges != 2 && edges != 8 && edges != 10)) return false;
      }
      item += span;
    }
    return true;
  }
  if (length != 1) return false;
  if (entry.unit == PEACH_STYLE_UNSET) return true;
  if (entry.unit != PEACH_STYLE_NUMBER) return false;
  if (lengthIndex(entry.field) >= 0) {
    const double kind = entry.value[1], code = entry.value[2];
    return kind >= LayoutLength::kNumber && kind <= LayoutLength::kPercentText && std::floor(kind) == kind && code >= 0 &&
           code <= 3 && std::floor(code) == code;
  }
  if (flagIndex(entry.field) >= 0) return entry.value[0] == 1;
  const double ordinal = entry.value[0];
  return ordinal >= 0 && ordinal < enumCount(entry.field) && std::floor(ordinal) == ordinal;
}

void layoutStyleSet(int slot, DerivedStyleRecords* styles, const peach_style_entry* at, size_t length) {
  if (slot >= 0 && !styles) return;
  const auto& entry = *at;
  if (entry.field == kLayoutWrite) {
    if (styles) styles->layout.reset();
    else g_scratch = {};
    return;
  }
  if (entry.field == field("__layoutName")) {
    const auto key = static_cast<uint32_t>(entry.value[1]);
    gAdoptionNames[key] = adoptionFamily(styleText(entry)) |
        ((peach_style_mutation::flags(key) & peach_style_mutation::kLayoutProp) ? kDrivenFact : 0);
    return;
  }
  if (entry.field == field("__layoutAdoption")) {
    if (entry.unit == PEACH_STYLE_UNSET) {
      if (styles) {
        if (styles->layout) writeDerivedStyle(styles->layout).adoptions.clear();
      } else {
        g_scratch.adoptions.clear();
      }
      return;
    }
    auto& adoption = (styles ? writeDerivedStyle(styles->layout) : g_scratch).adoptions;
    adoption.clear();
    if (entry.unit == PEACH_STYLE_NUMBERS) {
      const int count = static_cast<int>(entry.value[0]);
      adoption.reserve(static_cast<size_t>(count / 6));
      const double* values = styleNumbers(entry);
      for (int index = 0; index < count; index += 6)
        adoption.push_back({static_cast<uint32_t>(values[index]), static_cast<int>(values[index + 1]),
            values[index + 2], static_cast<uint32_t>(values[index + 3]), values[index + 4] != 0, values[index + 5],
            gAdoptionNames[static_cast<uint32_t>(values[index])]});
    }
    return;
  }
  auto& r = styles ? writeDerivedStyle(styles->layout) : g_scratch;
  if (entry.field == kLayoutDynamic) {
    r.dynamic = true;
    return;
  }
  if (entry.field == field("__layoutPadding") || entry.field == field("__layoutMargin")) {
    double* edges = entry.field == field("__layoutPadding") ? r.padding : r.margin;
    if (entry.unit == PEACH_STYLE_UNSET) std::fill(edges, edges + 11, 0);
    else std::copy(styleNumbers(entry), styleNumbers(entry) + 11, edges);
    return;
  }
  if (entry.field == kSwift) {
    if (entry.unit == PEACH_STYLE_UNSET) r.swift.reset();
    else {
      auto swift = std::make_shared<SwiftStyle>();
      setSwift(*swift, at, length);
      r.swift = std::move(swift);
    }
    return;
  }
  const bool unset = entry.unit == PEACH_STYLE_UNSET;
  if (const int index = lengthIndex(entry.field); index >= 0) {
    const int kind = unset ? LayoutLength::kAbsent : static_cast<int>(entry.value[1]);
    r.lengthKinds[index] = static_cast<uint8_t>(kind);
    r.lengthValues[index] = kind == LayoutLength::kNumber ? lengthValue(entry) : 0;
    return;
  }
  if (const int index = flagIndex(entry.field); index >= 0) {
    if (unset) r.flags &= ~(1u << index);
    else r.flags |= 1u << index;
    return;
  }
  const int ordinal = unset ? -1 : static_cast<int>(entry.value[0]);
  if (entry.field == field("flexDirection")) r.flexDirection = ordinal;
  else if (entry.field == field("position")) r.position = ordinal;
  else if (entry.field == field("direction")) r.direction.set(ordinal);
  else if (entry.field == field("alignSelf")) r.alignSelf = ordinal;
  else if (entry.field == field("alignItems")) r.alignItems = ordinal;
}

namespace {
using namespace peach_paint;
constexpr std::array<std::string_view, 9> edgeNames{
    "", "Horizontal", "Vertical", "Start", "End", "Left", "Top", "Right", "Bottom"};
const auto edgeFields = [] {
  std::array<std::array<uint32_t, 9>, 2> fields{};
  for (size_t at = 0; at < edgeNames.size(); ++at) {
    fields[0][at] = field(("padding" + std::string(edgeNames[at])).c_str());
    fields[1][at] = field(("margin" + std::string(edgeNames[at])).c_str());
  }
  return fields;
}();
constexpr const char* layoutFlags[] = {
  "_uikitLabel", "_coreTextLine", "_swiftUIText", "_swiftUILayout", "_swiftUIFrameSnapped",
  "_uikitPresentationFrame", "_swiftUIListSection", "_swiftUIListCell", "_swiftUIListSeparator",
  "_swiftUIPlatformView", "_uikitControlContent", "_swiftUIRNHostMatchesVertical",
  "_pixelSnapped", "_swift", "__animated", "__hasAnimatedValue",
};
constexpr std::pair<uint32_t, std::string_view> enums[] = {
  {field("direction"), "inherit"}, {field("direction"), "ltr"}, {field("direction"), "rtl"},
  {field("flexDirection"), "row"}, {field("flexDirection"), "column"},
  {field("flexDirection"), "row-reverse"}, {field("flexDirection"), "column-reverse"},
  {field("position"), "relative"}, {field("position"), "absolute"}, {field("position"), "static"},
};

bool layoutEdges(uint32_t key) {
  return std::any_of(edgeFields.begin(), edgeFields.end(), [key](const auto& family) {
    return std::find(family.begin(), family.end(), key) != family.end();
  });
}

uint32_t layoutAdoptionFamily(uint32_t field, std::string_view name) {
  return adoptionFamily(name) |
      ((peach_style_mutation::flags(field) & peach_style_mutation::kLayoutProp) ? kDrivenFact : 0);
}

struct LayoutSample {
  uint32_t field, family;
  bool enumerable, object, changed;
  const PaintValue* raw;
  const PaintValue* sampled;
};

double specialNumber(double value) {
  return std::isfinite(value) ? 0 : std::isnan(value) ? 1 : value > 0 ? 2 : 3;
}

void appendSwift(std::vector<peach_style_entry>& entries, uint32_t key, const PaintValue& value) {
  if (value.kind == kString) {
    const size_t length = value.text.size();
    entries.push_back({key, PEACH_STYLE_TEXT, {double(length)}});
    const size_t at = entries.size();
    entries.resize(at + (length + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
    if (length) std::memcpy(entries.data() + at, value.text.data(), length);
  } else if (value.kind == kBoolean || value.kind == kNumber) {
    const double special = specialNumber(value.number);
    entries.push_back({key, PEACH_STYLE_NUMBER, {special ? 0 : value.number, 0, special}});
  } else {
    entries.push_back({key, PEACH_STYLE_UNSET, {}});
  }
}

void writeSwiftStyle(std::vector<peach_style_entry>& entries, const PaintValue& swift) {
  if (swift.kind != kObject && swift.kind != kArray) return;
  const auto header = entries.size();
  entries.push_back({kSwift, PEACH_STYLE_LIST, {0}});
  for (const auto& name : swift.elements) {
    if (name.kind != kString) continue;
    const auto key = paintField(name.text.c_str());
    const auto& value = swift.get(key);
    if (!value.defined()) continue;
    ++entries[header].value[0];
    if (key != field("gridTracks") || value.kind != kArray) {
      appendSwift(entries, key, value);
      continue;
    }
    const auto tracks = entries.size();
    entries.push_back({key, PEACH_STYLE_LIST, {0}});
    for (const auto& track : value.elements) {
      appendSwift(entries, field("kind"), track.get("kind"));
      ++entries[tracks].value[0];
      for (const auto& name : track.elements) {
        if (name.kind != kString || name.text == "kind") continue;
        const auto field = paintField(name.text.c_str());
        const auto& item = track.get(field);
        if (!item.defined()) continue;
        appendSwift(entries, field, item);
        ++entries[tracks].value[0];
      }
    }
  }
}

int writeLayoutStyle(int slot, const std::vector<LayoutSample>& samples) {
  const auto sample = [&](uint32_t key) -> const LayoutSample& {
    static const PaintValue missing;
    static const LayoutSample empty{0, 0, false, false, false, &missing, &missing};
    for (const auto& item : samples) if (item.field == key) return item;
    return empty;
  };
  const auto value = [&](uint32_t key) -> const PaintValue& { return *sample(key).raw; };
  bool dynamic = value(field("__animated")).truthy() || value(field("__hasAnimatedValue")).truthy();
  std::vector<peach_style_entry> entries{{kLayoutWrite, PEACH_STYLE_NUMBER, {0}}};
  const auto number = [&](uint32_t field, double value) {
    entries.push_back({field, PEACH_STYLE_NUMBER, {value}});
  };
  const auto list = [&](uint32_t field, const double* values, size_t count) {
    entries.push_back({field, PEACH_STYLE_NUMBERS, {double(count)}});
    const size_t offset = entries.size();
    const size_t bytes = count * sizeof(double);
    entries.resize(offset + (bytes + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
    std::memcpy(entries.data() + offset, values, bytes);
  };
  std::vector<double> adoption;
  for (const auto& item : samples) {
    const auto& raw = *item.raw;
    if (!item.enumerable || !item.family || !raw.defined()) continue;
    const auto& resolved = *item.sampled;
    gAdoptionNames[item.field] = item.family;
    const int kind = raw.kind == kNumber ? 1 : raw.kind == kNull ? 2 :
        raw.kind == kString ? (raw.text.ends_with('%') ? 7 : 3) :
        raw.kind == kBoolean ? (raw.number ? 4 : 5) : 6;
    const uint32_t token = raw.kind == kString ? peach_style_mutation::hash(peach::utf16(raw.text)) : 0;
    adoption.insert(adoption.end(), {double(item.field), double(kind), kind == 1 ? raw.number : 0,
        double(token), double(resolved.kind == kNumber), resolved.kind == kNumber ? resolved.number : 0});
    if (kind == 6 && item.changed) dynamic = true;
  }
  if (!adoption.empty()) list(field("__layoutAdoption"), adoption.data(), adoption.size());
  for (unsigned family = 0; family < edgeFields.size(); ++family) {
    double edges[11]{};
    unsigned defined = 0, numeric = 0;
    for (unsigned index = 0; index < edgeNames.size(); ++index) {
      const auto& item = sample(edgeFields[family][index]);
      if (item.raw->defined()) defined |= 1u << index;
      if (item.sampled->kind == kNumber) {
        numeric |= 1u << index;
        edges[index] = item.sampled->number;
      }
      if (item.object) dynamic = true;
    }
    edges[9] = defined;
    edges[10] = numeric;
    if (defined) list(family ? field("__layoutMargin") : field("__layoutPadding"), edges, 11);
  }
  for (const auto key : kLengths) {
    const auto& item = sample(key);
    if (!item.raw->defined()) continue;
    const bool sampled = key == field("width") || key == field("flex") || key == field("flexGrow");
    const auto& raw = sampled ? *item.sampled : *item.raw;
    if (key == field("width") && !raw.defined()) continue;
    const int kind = raw.kind == kNumber ? LayoutLength::kNumber :
        raw.kind == kString && raw.text.ends_with('%') ? LayoutLength::kPercentText : LayoutLength::kOther;
    const double length = kind == LayoutLength::kNumber ? raw.number : 0;
    const double special = specialNumber(length);
    entries.push_back({key, PEACH_STYLE_NUMBER, {special ? 0 : length, double(kind), special}});
  }
  for (const auto key : kFlags) {
    const auto& raw = value(key);
    if (raw.kind == kBoolean && raw.number) number(key, 1);
  }
  uint32_t previous = 0;
  int ordinal = 0;
  for (const auto& [key, name] : enums) {
    if (key != previous) {
      previous = key;
      ordinal = 0;
    }
    const auto& raw = value(key);
    if (raw.kind == kString && raw.text == name) number(key, ordinal);
    ++ordinal;
  }
  for (const auto key : {field("alignSelf"), field("alignItems")}) {
    const auto& raw = value(key);
    if (raw.kind == kUndefined || raw.kind == kNull) continue;
    number(key, raw.text == "auto" ? kAlignAuto : raw.text == "stretch" ? kAlignStretch :
        raw.truthy() ? kAlignOther : kAlignFalsy);
  }
  writeSwiftStyle(entries, value(kSwift));
  if (dynamic) number(kLayoutDynamic, 1);
  const auto* current = authoredDerivedStyles(slot);
  if (entries.size() == 1 && (!current || !current->layout)) return PEACH_OK;
  return peach_core_scene::stageStyleFamily(slot, entries.data(),
      entries.size() * sizeof(peach_style_entry), 0);
}
}

bool stageLayoutStyle(int slot, const peach_paint::PaintStyleFacts& style,
                      std::span<const uint32_t> names) {
  if (style.laneIdentity || (style.flags & kAnimatedStyle)) return false;
  std::vector<LayoutSample> samples;
  for (size_t index = 0; index < style.keys.size(); ++index) {
    const auto& key = style.keys[index];
    const auto name = size_t(names[index]);
    if (!name || name >= paintStrings.size()) continue;
    const auto family = layoutAdoptionFamily(key.field, paintStrings[name]);
    const bool relevant = family || layoutStyleOwns(key.field) || layoutEdges(key.field) ||
        key.field == field("__animated") || key.field == field("__hasAnimatedValue");
    if (!relevant) continue;
    const bool object = key.flags & kKeyObject;
    if (key.flags & (kKeyAccessor | kKeyLive) || !(key.flags & kKeySnapshot) ||
        (object && key.field != kSwift)) return false;
    samples.push_back({key.field, family, bool(key.flags & kKeyEnumerable), object, false,
                       &key.value, &key.value});
  }
  return writeLayoutStyle(slot, samples) == PEACH_OK;
}

extern "C" int peach_layout_sample_commit(int slot, const double* input) {
  if (slot < 0) return PEACH_OK;
  const size_t size = *input++;
  std::vector<std::pair<PaintValue, PaintValue>> values;
  std::vector<LayoutSample> samples;
  values.reserve(size);
  samples.reserve(size);
  for (size_t index = 0; index < size; ++index) {
    const uint32_t key = *input++;
    const size_t name = *input++;
    const unsigned flags = *input++;
    auto raw = readPaintValue(input, slot);
    auto resolved = flags & 8 ? readPaintValue(input, slot) : PaintValue{};
    const auto& pair = values.emplace_back(std::move(raw), std::move(resolved));
    const std::string_view nameText = name < paintStrings.size() ? std::string_view(paintStrings[name]) : std::string_view{};
    const auto family = layoutAdoptionFamily(key, nameText);
    samples.push_back({key, family, bool(flags & 1), bool(flags & 2), bool(flags & 4),
                       &pair.first, flags & 8 ? &pair.second : &pair.first});
  }
  return writeLayoutStyle(slot, samples);
}

extern "C" const char* peach_layout_input_keys(unsigned* length) {
  static const std::string keys = [] {
    std::string names;
    const auto add = [&](std::string_view name) {
      if (!names.empty()) names.push_back('\n');
      names.append(name);
    };
#define PEACH_LAYOUT_KEY(name, kind) \
    if (layoutStyleOwns(field(#name)) || layoutEdges(field(#name))) add(#name);
#include "../../layout/style_keys.inc"
#undef PEACH_LAYOUT_KEY
    for (const auto* name : layoutFlags) add(name);
    return names;
  }();
  *length = keys.size();
  return keys.data();
}

LayoutLength layoutStyleLength(int slot, uint32_t f) {
  const int index = lengthIndex(f);
  if (index < 0) return {};
  return recordForRead(slot).lengthAt(index);
}

const std::vector<AdoptionFact>& layoutAdoptionStyle(int slot) {
  return recordForRead(slot).adoptions;
}

int layoutStyleEnum(int slot, uint32_t f) {
  const LayoutRecord& r = recordForRead(slot);
  if (f == field("flexDirection")) return r.flexDirection;
  if (f == field("position")) return r.position;
  if (f == field("direction")) return r.direction;
  if (f == field("alignSelf")) return r.alignSelf;
  if (f == field("alignItems")) return r.alignItems;
  return -1;
}

void layoutStyleEdges(int slot, bool margin, bool rootIsRtl, double* out) {
  const auto& r = recordForRead(slot);
  resolveEdges(margin ? r.margin : r.padding,
      r.direction == peach_layout_style::kEnum_direction_rtl ||
      (r.direction != peach_layout_style::kEnum_direction_ltr && rootIsRtl), out);
}

namespace {
double edgePolicy(double slot, double margin, double rtl, double border) {
  double* out = peach::shell::hot::buffer();
  layoutStyleEdges(static_cast<int>(slot), margin, rtl, out + 4);
  if (border)
    for (int edge = 0; edge < 4; ++edge) out[4 + edge] += out[edge];
  return 0;
}
const bool edgesRegistered = peach::shell::hot::add(peach::shell::hot::kLayoutEdges, edgePolicy);
}

int layoutPolicy(int slot, int requested) {
  if (recordForRead(slot).lengthKinds[lengthIndex(field("minHeight"))] != LayoutLength::kPercentText)
    requested &= ~kSuppressScrollMinHeight;
  if (!requested) return 0;
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || slot < 0 || static_cast<size_t>(slot) >= table->capacity()) return 0;
  const auto* node = table->record(table->handle(slot));
  if (!node) return 0;
  const auto present = [](int at, int index) {
    return recordForRead(at).lengthKinds[index] != LayoutLength::kAbsent;
  };
  const auto row = [](int at) {
    const int direction = recordForRead(at).flexDirection;
    return direction == peach_layout_style::kEnum_flexDirection_row ||
           direction == peach_layout_style::kEnum_flexDirection_row_reverse;
  };
  const auto positiveFlex = [](int at) {
    const auto& record = recordForRead(at);
    const LayoutLength flex = record.lengthAt(lengthIndex(field("flex")));
    const LayoutLength grow = record.lengthAt(lengthIndex(field("flexGrow")));
    return (flex.number() && flex.value > 0) || (grow.number() && grow.value > 0);
  };
  const auto kind = [&](int at) {
    return peach_core_scene::kNodeKindNames[static_cast<int>(
        table->record(table->handle(at))->values[peach_core_scene::kNodeKind])];
  };
  const auto parentOf = [&](int at) {
    return table->resolve(table->record(table->handle(at))->parent);
  };
  const auto alignment = [](int at, uint32_t key) {
    const auto& style = recordForRead(at);
    const int value = key == field("alignItems") ? style.alignItems : style.alignSelf;
    return key == field("alignItems") && value < 0 ? kAlignStretch : value;
  };
  const int parent = requested & (kStretchText | kSuppressScrollMinHeight) ? table->resolve(node->parent) : -1;
  const int selfAlign = requested & kStretchText ? alignment(slot, field("alignSelf")) : -1;
  int result = 0;
  if ((requested & kStretchText) && parent >= 0 && !present(slot, lengthIndex(field("width"))) &&
      layoutStyleEnum(slot, field("position")) != peach_layout_style::kEnum_position_absolute &&
      selfAlign != kAlignOther && alignment(parent, field("alignSelf")) != kAlignOther &&
      !row(parent) &&
      (selfAlign == kAlignStretch || alignment(parent, field("alignItems")) == kAlignStretch)) {
    bool margins = false;
    for (const int index : {lengthIndex(field("margin")), lengthIndex(field("marginHorizontal")), lengthIndex(field("marginLeft")),
                            lengthIndex(field("marginRight")), lengthIndex(field("marginStart")), lengthIndex(field("marginEnd"))}) {
      const LayoutLength value = recordForRead(slot).lengthAt(index);
      margins |= value.kind != LayoutLength::kAbsent && (!value.number() || value.value != 0);
    }
    if (!margins && present(parent, lengthIndex(field("width")))) result |= kStretchText;
    else if (!margins) {
      const int grandparent = parentOf(parent);
      const int parentAlign = alignment(parent, field("alignSelf"));
      const bool flexWidth = positiveFlex(parent) &&
          (grandparent < 0 || row(grandparent) ||
           (parentAlign != kAlignAuto && parentAlign != kAlignFalsy && parentAlign >= 0
                ? parentAlign == kAlignStretch
                : alignment(grandparent, field("alignItems")) == kAlignStretch));
      if (flexWidth) result |= kStretchText;
    }
  }
  int flowChild = -1;
  if (requested & kPropagateFill) for (const peach_node child : node->children) {
    const auto* record = table->record(child);
    const int at = table->resolve(child);
    if (!record || (record->flags & peach_core_scene::kFragmentRecord) || kind(at) != "view" ||
        layoutStyleEnum(at, field("position")) == peach_layout_style::kEnum_position_absolute)
      continue;
    if (flowChild >= 0) { flowChild = -1; break; }
    flowChild = at;
  }
  if (flowChild >= 0 && !present(flowChild, lengthIndex(field("flex"))) &&
      !present(flowChild, lengthIndex(field("flexGrow"))) && !present(flowChild, lengthIndex(field("height"))))
    result |= kPropagateFill;
  if (!(requested & kSuppressScrollMinHeight) ||
      parent < 0 || kind(parent) != "scrollview" || row(parent) ||
      !(table->integers(parent)[peach_scene::kFlags] & peach_scene::kVerticalScroll))
    return result;
  int inner = -1;
  for (const peach_node child : table->record(node->parent)->children) {
    if (!(table->record(child)->flags & peach_core_scene::kFragmentRecord)) inner = table->resolve(child);
  }
  if (inner != slot) return result;
  if (present(parent, lengthIndex(field("maxHeight"))) && !present(parent, lengthIndex(field("height"))) &&
      !present(parent, lengthIndex(field("flex"))) && !present(parent, lengthIndex(field("flexBasis"))))
    return result | kSuppressScrollMinHeight;
  for (int at = parentOf(parent); at >= 0; at = parentOf(at)) {
    if (kind(at) == "scrollview") break;
    const bool definite = present(at, lengthIndex(field("height"))) || positiveFlex(at) || present(at, lengthIndex(field("flexBasis")));
    if (present(at, lengthIndex(field("maxHeight")))) {
      if (!definite) result |= kSuppressScrollMinHeight;
      break;
    }
    if (definite) break;
  }
  return result;
}

int layoutFrameRules(int slot) {
  const auto flags = recordForRead(slot).flags;
  return ((flags & flagMask(field("_swiftUIListSection"))) ? 1 : 0) |
      ((flags & flagMask(field("_uikitControlContent"))) ? 2 : 0) |
      ((flags & flagMask(field("_swiftUIListCell"))) ? 4 : 0) |
      ((flags & flagMask(field("_swiftUIListSeparator"))) ? 8 : 0) |
      ((flags & flagMask(field("_swiftUIPlatformView"))) ? 16 : 0) |
      ((flags & flagMask(field("_swiftUIFrameSnapped"))) ? 32 : 0);
}

int layoutFrameClass(int slot) {
  const uint32_t flags = recordForRead(slot).flags;
  constexpr auto snapped = flagMask(field("_swiftUIFrameSnapped"));
  constexpr auto section = flagMask(field("_swiftUIListSection"));
  constexpr auto fractional = snapped | flagMask(field("_uikitLabel")) |
      flagMask(field("_coreTextLine")) | flagMask(field("_swiftUIText")) |
      flagMask(field("_swiftUILayout")) | flagMask(field("_uikitPresentationFrame"));
  constexpr auto observer = snapped | section | flagMask(field("_swiftUIListCell")) |
      flagMask(field("_swiftUIListSeparator")) | flagMask(field("_swiftUIPlatformView")) |
      flagMask(field("_uikitControlContent"));
  const bool isFractional = (flags & fractional) != 0 ||
      layoutStyleFlag(slot, field("_swiftUIText")) ||
      layoutStyleFlag(slot, field("_uikitLabel"));
  return (isFractional ? 1 : 0) | ((flags & section) ? 2 : 0) |
      ((flags & snapped) ? 4 : 0) | ((flags & observer) ? 8 : 0);
}

bool layoutStyleFlag(int slot, uint32_t f) {
  const int index = flagIndex(f);
  if (index >= 0 && (recordForRead(slot).flags & (1u << index)) != 0) return true;
  const auto* key = peach_paint::styleFacts(slot).key(f);
  return key && key->value.kind == peach_paint::kBoolean && key->value.number == 1;
}

const SwiftStyle& layoutSwiftStyle(int slot) {
  static const SwiftStyle empty;
  const auto& swift = recordForRead(slot).swift;
  return swift ? *swift : empty;
}

SwiftStyle detachedSwiftStyle(std::span<const peach_style_entry> entries) {
  SwiftStyle style;
  for (size_t at = 0; at < entries.size();) {
    const auto* entry = entries.data() + at;
    const auto length = styleSpan<false>(entry, entries.size() - at);
    if (entry->field == kSwift) setSwift(style, entry, length);
    at += length;
  }
  return style;
}

#ifndef PEACH_CORE_ABI
void retireLayoutSlot(int slot) {
#ifndef PEACH_GUEST
  peach_layout_adoption::retire(slot);
#endif
  peach_layout_driver::retireHook(slot);
#ifndef PEACH_GUEST
  peach_layout::retireDriverSlot(slot);
#endif
  peach_layout_transition::retire(slot);
}

bool hasAnyLayoutSlot() {
  return
#ifndef PEACH_GUEST
      peach_layout_adoption::hasAny() || peach_layout::hasAnyDriverSlot() ||
#endif
      peach_layout_driver::hasAnyHook() || peach_layout_transition::hasAny();
}
#else
void retireLayoutSlot(int) {}
bool hasAnyLayoutSlot() { return false; }
#endif

bool hasAnyAuthoredDirection() { return g_authoredDirectionCount != 0; }

}  // namespace peach_style_store

extern "C" int peach_layout_fact_field(uint32_t key) {
  const auto found = peach_style_store::gAdoptionNames.find(key);
  return (found == peach_style_store::gAdoptionNames.end() ? 0 : found->second) |
      ((peach_style_mutation::flags(key) & peach_style_mutation::kLayoutProp) ? peach_style_store::kDrivenFact : 0);
}

extern "C" int peach_layout_style_has_record(int slot) {
  if (slot < 0) return 0;
  const auto* derived = peach_style_store::authoredDerivedStyles(slot);
  return derived && derived->layout;
}

extern "C" int peach_layout_style_live(int slot) {
  return slot >= 0 && peach_style_store::recordForRead(slot).dynamic;
}
