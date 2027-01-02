#include "computed_style.h"
#include "../../counter_stats.h"
#include "../../peach_core_css.h"
#include "rule_set.h"

#include "../color_parse.h"
#include "../style_entries.h"
#include "../peach_core_closure_fields.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <ranges>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <utility>

namespace peach::css {
namespace {

using Unit = QuantityKind;
using Kind = ValueTokenKind;
using Group = StyleGroup;
constexpr size_t groupCount = static_cast<size_t>(Group::Count);
constexpr std::array<double, 6> headingScale{2, 1.5, 1.17, 1, .83, .67};
constexpr Color black{0, 0, 0, 1};
constexpr std::array<std::string_view, SvgPaint::GeometryCount> svgGeometry{
    "x", "y", "width", "height", "cx", "cy", "r", "rx", "ry", "x1", "y1", "x2", "y2", "offset",
    "fx", "fy", "fr"};
constexpr std::string_view svgPaintAttributes[]{"fill", "stroke", "stroke-width", "fill-opacity", "stroke-opacity",
    "mask-type", "stroke-dasharray", "stroke-dashoffset", "visibility", "fill-rule", "clip-rule",
    "stroke-linecap", "stroke-linejoin", "stroke-miterlimit", "stop-color", "stop-opacity"};
constexpr std::string_view svgBoxAttributes[]{"filter", "clip-path", "mask", "opacity", "display", "overflow"};
constexpr size_t kSvgPaintBase = svgGeometry.size();
constexpr size_t kSvgBoxBase = kSvgPaintBase + std::size(svgPaintAttributes);
constexpr size_t kSvgColorBit = kSvgBoxBase + std::size(svgBoxAttributes);
constexpr size_t kSvgTransformBit = kSvgColorBit + 1;
constexpr size_t kSvgTransformOriginBit = kSvgTransformBit + 1;
static_assert(kSvgTransformOriginBit < 64);

uint64_t mix(uint64_t hash, uint64_t part) {
  return hash ^ (part + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2));
}

uint64_t textHash(uint64_t hash, std::string_view text) {
  return mix(hash, std::hash<std::string_view>{}(text));
}

std::string_view ident(ValueView value) {
  value = trimValue(value);
  if (value.size() != 1 || value.front().kind != Kind::Ident) return {};
  const auto* token = value.data();
  return {token->text.data(), token->text.size()};
}

bool word(ValueView value, std::string_view expected) {
  return cssEqual(ident(value), expected);
}

std::optional<double> fontSize(ValueView value, const LengthContext& lengths, uint32_t& reads,
                               bool inlineNumber = false) {
  if (inlineNumber) return pointValue(value, lengths, reads, true);
  constexpr std::pair<std::string_view, double> sizes[]{
      {"xx-small", 9}, {"x-small", 10}, {"small", 13}, {"medium", 16},
      {"large", 18}, {"x-large", 24}, {"xx-large", 32}, {"xxx-large", 48},
  };
  if (const auto name = ident(value); !name.empty()) {
    for (const auto& [keyword, pixels] : sizes)
      if (cssEqual(name, keyword)) return pixels;
    // blink's kSmallerFontScaleFactor and kLargerFontScaleFactor
    if (cssEqual(name, "smaller")) return lengths.fontSize * 5 / 6;
    if (cssEqual(name, "larger")) return lengths.fontSize * 1.2;
    return {};
  }
  if (const auto length = lengthPair(value, lengths, reads))
    return length->points + length->percent * lengths.fontSize / 100;
  return {};
}

bool fontUsesPlatform(ValueView value, bool parentUsesPlatform, bool rootUsesPlatform) {
  if (parentUsesPlatform && (word(value, "smaller") || word(value, "larger"))) return true;
  return (parentUsesPlatform || rootUsesPlatform) && std::ranges::any_of(value, [&](const auto& token) {
    if (token.kind == Kind::Percentage) return parentUsesPlatform;
    if (token.kind != Kind::Dimension) return false;
    if (cssEqual(token.text, "rem")) return rootUsesPlatform;
    return parentUsesPlatform && (cssEqual(token.text, "em") || cssEqual(token.text, "ch") ||
                                  cssEqual(token.text, "ex") || cssEqual(token.text, "lh"));
  });
}

constexpr unsigned smallCapsBit = 1u << 1;
constexpr unsigned numericVariantBits = (15u << 2) | (3u << 26) | (3u << 28);

struct FontShorthand {
  double size;
  ValueView family;
  ValueView lineHeight;
  ValueView style;
  std::optional<double> weight;
  unsigned variant;
  ValueView sizeValue;
};

std::optional<FontShorthand> fontShorthand(ValueView value, const LengthContext& lengths,
                                           uint32_t& reads, double inheritedWeight) {
  FontShorthand font{};
  bool foundSize = false;
  unsigned optionalTerms = 0;
  while (!(value = trimValue(value)).empty()) {
    const size_t end = std::min(valueSeparator(value, Kind::Whitespace),
                                valueSeparator(value, Kind::Delim, "/"));
    const auto term = value.first(end);
    value = trimValue(value.subspan(end));
    if (const auto size = fontSize(term, lengths, reads); size && *size >= 0 && *size <= 256) {
      font.size = *size;
      font.sizeValue = term;
      foundSize = true;
      break;
    }
    if (++optionalTerms > 4 || term.empty()) return {};
    if (word(term, "normal")) continue;
    if ((word(term, "italic") || word(term, "oblique")) && font.style.empty()) {
      font.style = term;
    } else if (!font.variant && word(term, "small-caps")) {
      font.variant = smallCapsBit;
    } else if (!font.weight) {
      font.weight = fontWeight(term, inheritedWeight);
      if (!font.weight) return {};
    } else return {};
  }
  if (!foundSize) return {};
  if (!value.empty() && value.front().kind == Kind::Delim && value.front().text == "/") {
    value = trimValue(value.subspan(1));
    const size_t end = valueSeparator(value, Kind::Whitespace);
    font.lineHeight = value.first(end);
    value = trimValue(value.subspan(end));
    const auto* property = cssProperty("line-height");
    auto context = lengths;
    context.fontSize = font.size;
    if (!word(font.lineHeight, "normal") &&
        !resolveProperty(*property, parseSpecified(*property, font.lineHeight, false),
                         context, reads, {}, false)) return {};
  }
  if (!validFontFamily(value)) return {};
  font.family = value;
  return font;
}

// webkit's text style keywords take the platform font of that style at the preferred text size
std::optional<FontShorthand> platformFont(ValueView value, const QueryEnvironment& environment, uint32_t& reads) {
  value = trimValue(value);
  if (value.size() != 1 || value.front().kind != Kind::Ident) return {};
  std::string keyword = value.front().text;
  std::ranges::transform(keyword, keyword.begin(), [](unsigned char c) { return std::tolower(c); });
  if (!keyword.starts_with("-apple-system-")) return {};
  // the keyword's validity follows the host's fonts, which can arrive after the first style
  reads |= PlatformText;
  double sizeWeight[2];
  if (!environment.platformFont ||
      !environment.platformFont(keyword.data(), keyword.size(), environment.textSize, sizeWeight)) return {};
  static const ValueTokens family = *tokenizeValue("system-ui");
  return FontShorthand{sizeWeight[0], family, {}, {}, sizeWeight[1], 0, {}};
}

// native text starts in the platform's own system face, as native apps do; a browser starts in serif
constexpr std::string_view kInitialFontFamily = "system-ui";

std::optional<double> attributeDimension(std::string_view value, bool allowNegativeZero = false) {
  while (!value.empty() && std::string_view(" \t\r\n\f").find(value.front()) != value.npos)
    value.remove_prefix(1);
  const bool negative = allowNegativeZero && value.starts_with('-');
  if (negative || value.starts_with('+')) value.remove_prefix(1);
  const auto end = value.find_first_not_of("0123456789");
  if (value.empty() || end == 0) return {};
  const std::string digits(value.substr(0, end));
  const double dimension = std::strtod(digits.c_str(), nullptr);
  if (std::isfinite(dimension) && (!negative || dimension == 0)) return dimension;
  return {};
}

double firstValue(const peach_style_entry* entry, double fallback = 0) {
  return entry ? entry->value[0] : fallback;
}

size_t fieldSpan(std::span<const peach_style_entry> records) {
  if (records.empty()) return 0;
  const auto n = records.front().field;
  size_t used = 0;
  do {
    const size_t count = peach_style_store::styleSpan<false>(records.data() + used, records.size() - used);
    if (!count) return 0;
    used += count;
  } while (used < records.size() && records[used].field == n);
  return used;
}

std::span<const peach_style_entry> findField(std::span<const peach_style_entry> records,
                                             uint32_t field) {
  while (!records.empty() && records.front().field <= field) {
    const auto span = fieldSpan(records);
    if (!span) return {};
    if (records.front().field == field) return records.first(span);
    records = records.subspan(span);
  }
  return {};
}

bool equalRecords(std::span<const peach_style_entry> a, std::span<const peach_style_entry> b) {
  return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size_bytes()) == 0);
}

}  // namespace

struct PreResolvedDeclaration {
  const Property* property = nullptr;
  std::optional<SpecifiedValue> specified;
  peach_style_entry constant{};
  StyleGroup group = StyleGroup::Box;
  bool hasSubstitution = false;
  bool hasConstant = false;
  bool isCustom = false;
  bool isLogical = false;
};

namespace {

bool isPlainConstantProperty(std::string_view name) {
  static constexpr std::string_view plain[] = {
    "align-items", "align-self", "box-sizing", "clear", "column-gap", "cursor",
    "flex-basis", "flex-direction", "flex-grow", "flex-shrink", "flex-wrap", "float",
    "gap", "isolation", "justify-content", "justify-items", "justify-self",
    "margin-bottom", "margin-left", "margin-right", "margin-top",
    "max-height", "max-width", "min-height", "min-width", "mix-blend-mode",
    "object-fit", "opacity", "order",
    "padding-bottom", "padding-left", "padding-right", "padding-top",
    "position", "row-gap", "user-select", "vertical-align", "z-index",
  };
  return std::ranges::binary_search(plain, name);
}

bool hasOnlyConstantTokens(ValueView value) {
  for (const auto& token : value) {
    switch (token.kind) {
      case ValueTokenKind::Ident:
      case ValueTokenKind::Number:
      case ValueTokenKind::Percentage:
      case ValueTokenKind::Whitespace:
        break;
      case ValueTokenKind::Dimension:
        if (!cssEqual(token.text, "px") && !cssEqual(token.text, "pt") &&
            !cssEqual(token.text, "pc") && !cssEqual(token.text, "in") &&
            !cssEqual(token.text, "cm") && !cssEqual(token.text, "mm") &&
            !cssEqual(token.text, "q"))
          return false;
        break;
      default:
        return false;
    }
  }
  return true;
}

struct MaterializedBlock {
  uint64_t identity = 0;
  std::vector<AuthoredValue> declarations;
  std::vector<PreResolvedDeclaration> preResolved;
  bool hasRollback = false;
  bool hasCustom = false;
};

uint64_t blockIdentity(const ValueBlock& block) {
  const auto& place = block.position;
  return mix(block.identity, (uint64_t(place.layer) << 4) | (uint64_t(place.origin) << 2) |
      (uint64_t(place.important) << 1) | uint64_t(place.elementAttached));
}

struct RecordMap {
  struct Field {
    uint32_t id;
    size_t offset;
  };
  struct GroupRecords {
    std::vector<Field> fields;
    Records entries;
    const ComputedGroup* inherited = nullptr;

    std::span<const peach_style_entry> view() const {
      return inherited ? std::span(inherited->entries) : std::span(entries);
    }

    void materialize() {
      entries = inherited->entries;
      inherited = nullptr;
      auto remaining = std::span(entries);
      while (!remaining.empty()) {
        fields.push_back({remaining.front().field, entries.size() - remaining.size()});
        remaining = remaining.subspan(fieldSpan(remaining));
      }
    }

    void replace(std::vector<Field>::iterator field, std::span<const peach_style_entry> records) {
      const auto next = field + 1;
      const auto begin = entries.begin() + field->offset;
      const auto end = next == fields.end() ? entries.end() : entries.begin() + next->offset;
      const auto oldSize = size_t(end - begin);
      const auto common = std::min(oldSize, records.size());
      std::copy_n(records.begin(), common, begin);
      if (oldSize > common) entries.erase(begin + common, end);
      else if (records.size() > common) entries.insert(end, records.begin() + common, records.end());
      if (oldSize != records.size())
        for (auto following = next; following != fields.end(); ++following)
          following->offset = following->offset - oldSize + records.size();
    }
  };
  std::array<GroupRecords, groupCount> groups;

  const peach_style_entry* get(Group group, uint32_t field) const {
    const auto& target = groups[static_cast<size_t>(group)];
    if (target.inherited) {
      const auto found = findField(target.view(), field);
      return found.empty() ? nullptr : found.data();
    }
    const auto found = std::ranges::lower_bound(target.fields, field, {}, &Field::id);
    return found != target.fields.end() && found->id == field ? target.entries.data() + found->offset : nullptr;
  }

  void set(Group group, std::span<const peach_style_entry> records) {
    if (records.empty() || fieldSpan(records) != records.size()) return;
    const auto field = records.front().field;
    auto& target = groups[static_cast<size_t>(group)];
    if (target.inherited) {
      if (equalRecords(records, findField(target.view(), field))) return;
      target.materialize();
    }
    auto found = std::ranges::lower_bound(target.fields, field, {}, &Field::id);
    if (found == target.fields.end() || found->id != field)
      found = target.fields.insert(found, {field, found == target.fields.end() ? target.entries.size() : found->offset});
    target.replace(found, records);
  }

  void set(Group group, uint32_t field, uint32_t unit, double a = 0, double b = 0, double c = 0, double d = 0) {
    const peach_style_entry entry{field, unit, {a, b, c, d}};
    set(group, {&entry, 1});
  }

  void erase(Group group, uint32_t field) {
    auto& target = groups[static_cast<size_t>(group)];
    if (target.inherited) {
      if (findField(target.view(), field).empty()) return;
      target.materialize();
    }
    const auto found = std::ranges::lower_bound(target.fields, field, {}, &Field::id);
    if (found == target.fields.end() || found->id != field) return;
    target.replace(found, {});
    target.fields.erase(found);
  }

  void inherit(const ComputedGroup& inherited) {
    groups[static_cast<size_t>(Group::Inherited)].inherited = &inherited;
  }
};

struct ResolvedDeclaration {
  const AuthoredValue* authored;
  std::optional<ValueTokens> substituted;
  bool changed = false;
  const PreResolvedDeclaration* pre = nullptr;
  const CascadePosition* position = nullptr;
  unsigned rolledBack = 0;

  ValueView value() const {
    return changed ? (substituted ? ValueView(*substituted) : ValueView{}) : ValueView(authored->tokens);
  }
};

std::span<const peach_style_entry> fieldRecord(const ComputedStyle* style, Group group, uint32_t field) {
  if (!style) return {};
  const ComputedGroup* target = group == Group::Inherited ? style->inheritedGroupPtr().get() : &style->group(group);
  return target ? findField(target->entries, field) : std::span<const peach_style_entry>{};
}

Records combinedTransforms(const ComputedStyle& style) {
  Records entries;
  for (const auto& transform : style.transforms)
    if (transform) entries.insert(entries.end(), transform->begin(), transform->end());
  return entries;
}

Records replacingComputedField(const ComputedGroup& group, uint32_t field,
                               std::span<const peach_style_entry> entries) {
  const auto source = std::span(group.entries);
  auto remaining = source;
  while (!remaining.empty() && remaining.front().field < field)
    remaining = remaining.subspan(fieldSpan(remaining));
  const auto prefix = source.first(source.size() - remaining.size());
  if (!remaining.empty() && remaining.front().field == field)
    remaining = remaining.subspan(fieldSpan(remaining));
  Records result;
  result.reserve(prefix.size() + entries.size() + remaining.size());
  result.insert(result.end(), prefix.begin(), prefix.end());
  result.insert(result.end(), entries.begin(), entries.end());
  result.insert(result.end(), remaining.begin(), remaining.end());
  return result;
}

void replaceComputedField(ComputedStyle& style, Group family, uint32_t field,
                          std::span<const peach_style_entry> entries) {
  style.groups[static_cast<size_t>(family)] = std::make_shared<ComputedGroup>(
      ComputedGroup{replacingComputedField(style.group(family), field, entries)});
}

bool sameAfterReplace(const Records& candidate, const Records& base, uint32_t field,
                      std::span<const peach_style_entry> replacement) {
  const auto source = std::span(base);
  auto remaining = source;
  while (!remaining.empty() && remaining.front().field < field)
    remaining = remaining.subspan(fieldSpan(remaining));
  const auto prefix = source.first(source.size() - remaining.size());
  if (!remaining.empty() && remaining.front().field == field)
    remaining = remaining.subspan(fieldSpan(remaining));
  if (candidate.size() != prefix.size() + replacement.size() + remaining.size()) return false;
  const auto target = std::span(candidate);
  return equalRecords(target.first(prefix.size()), prefix) &&
      equalRecords(target.subspan(prefix.size(), replacement.size()), replacement) &&
      equalRecords(target.subspan(prefix.size() + replacement.size()), remaining);
}

std::string_view defaultDisplay(std::string_view tag, bool input) {
  static constexpr std::string_view block[] = {
    "address", "article", "aside", "blockquote", "body", "details", "dialog", "div", "dl", "dt", "dd",
    "fieldset", "figcaption", "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6",
    "header", "hgroup", "hr", "html", "main", "menu", "nav", "ol", "optgroup", "option", "p", "pre",
    "section", "summary", "ul",
  };
  static constexpr std::pair<std::string_view, std::string_view> table[] = {
    {"table", "table"}, {"tbody", "table-row-group"}, {"thead", "table-header-group"},
    {"tfoot", "table-footer-group"}, {"tr", "table-row"}, {"colgroup", "table-column-group"},
    {"col", "table-column"}, {"td", "table-cell"}, {"th", "table-cell"}, {"caption", "table-caption"},
  };
  for (const auto& [name, display] : table)
    if (tag == name) return display;
  if (tag == "head" || tag == "style" || tag == "script" || tag == "template" ||
      tag == "datalist" || tag == "title" || tag == "source" ||
      tag == "link" || tag == "meta") return "none";
  if (input || tag == "button" || tag == "textarea" || tag == "select" || tag == "progress") return "inline-block";
  if (tag == "li") return "list-item";
  if (std::find(std::begin(block), std::end(block), tag) != std::end(block)) return "block";
  return "inline";
}

}  // namespace

std::string_view physicalProperty(std::string_view name, bool rtl) {
  if (name.empty()) return name;
  const char c = name[0];
  if (c != '-' && c != 'i' && c != 'b' && c != 'm' && c != 'p') return name;
  if (c == '-') {
    if (name == "-webkit-appearance") return "appearance";
    if (name == "-webkit-background-clip") return "background-clip";
    if (name == "-webkit-box-shadow") return "box-shadow";
    return name;
  }
  if (name.find("inline") == std::string_view::npos && name.find("block") == std::string_view::npos &&
      name.find("start") == std::string_view::npos && name.find("end") == std::string_view::npos)
    return name;
  struct Logical { std::string_view logical, start, rtl; };
  static constexpr Logical edges[] = {
    {"inline-size", "width", {}}, {"min-inline-size", "min-width", {}}, {"max-inline-size", "max-width", {}},
    {"block-size", "height", {}}, {"min-block-size", "min-height", {}}, {"max-block-size", "max-height", {}},
    {"inset-block-start", "top", {}}, {"inset-block-end", "bottom", {}},
    {"inset-inline-start", "left", "right"}, {"inset-inline-end", "right", "left"},
    {"margin-block-start", "margin-top", {}}, {"margin-block-end", "margin-bottom", {}},
    {"margin-inline-start", "margin-left", "margin-right"}, {"margin-inline-end", "margin-right", "margin-left"},
    {"padding-block-start", "padding-top", {}}, {"padding-block-end", "padding-bottom", {}},
    {"padding-inline-start", "padding-left", "padding-right"}, {"padding-inline-end", "padding-right", "padding-left"},
    {"border-block-start", "border-top", {}}, {"border-block-end", "border-bottom", {}},
    {"border-inline-start", "border-left", "border-right"}, {"border-inline-end", "border-right", "border-left"},
    {"border-block-start-color", "border-top-color", {}}, {"border-block-end-color", "border-bottom-color", {}},
    {"border-inline-start-color", "border-left-color", "border-right-color"},
    {"border-inline-end-color", "border-right-color", "border-left-color"},
    {"border-block-start-width", "border-top-width", {}}, {"border-block-end-width", "border-bottom-width", {}},
    {"border-inline-start-width", "border-left-width", "border-right-width"},
    {"border-inline-end-width", "border-right-width", "border-left-width"},
    {"border-block-start-style", "border-top-style", {}}, {"border-block-end-style", "border-bottom-style", {}},
    {"border-inline-start-style", "border-left-style", "border-right-style"},
    {"border-inline-end-style", "border-right-style", "border-left-style"},
    {"border-start-start-radius", "border-top-left-radius", "border-top-right-radius"},
    {"border-start-end-radius", "border-top-right-radius", "border-top-left-radius"},
    {"border-end-start-radius", "border-bottom-left-radius", "border-bottom-right-radius"},
    {"border-end-end-radius", "border-bottom-right-radius", "border-bottom-left-radius"},
  };
  for (const auto& edge : edges)
    if (name == edge.logical) return rtl && !edge.rtl.empty() ? edge.rtl : edge.start;
  return name;
}

namespace {

std::optional<bool> specifiedDirection(ValueView value, bool inherited, bool substituted) {
  if (word(value, "rtl")) return true;
  if (word(value, "ltr") || word(value, "initial")) return false;
  if (word(value, "inherit") || word(value, "unset") || substituted) return inherited;
  return {};
}

uint64_t hintsHash(const StyleHints& hints) {
  uint64_t hash = 0;
  for (auto text : {hints.tag, hints.inputType, hints.direction, hints.width, hints.height,
                    hints.columnSpan, hints.rowSpan, hints.buttonLabel})
    hash = textHash(hash, text);
  hash = mix(hash, std::bit_cast<uint64_t>(hints.intrinsicWidth.value_or(0)));
  hash = mix(hash, std::bit_cast<uint64_t>(hints.intrinsicHeight.value_or(0)));
  hash = mix(hash, hints.svgPresentationMask);
  hash = mix(hash, hints.svgPresentation);
  return mix(hash, hints.link | (hints.hidden << 1) | (hints.collapseWhitespace << 2) |
                   (hints.numericWidth << 3) | (hints.numericHeight << 4) | (hints.svg << 5) |
                   (hints.generated << 6) | (hints.marker << 7) | (hints.placeholder << 8) |
                   (hints.placeholderMultiline << 9) | (hints.androidCheckable << 10) |
                   (hints.uikitSwitch << 11) | (uint32_t(hints.systemButton) << 12));
}

struct InputKey {
  double rootFontSize;
  std::optional<double> viewportWidth, viewportHeight;
  bool dark;
  uint64_t environment, registration, metrics;
  QueryEnvironment query;

  explicit InputKey(const StyleInputs& inputs)
      : rootFontSize(inputs.lengths.rootFontSize), viewportWidth(inputs.lengths.viewportWidth),
        viewportHeight(inputs.lengths.viewportHeight), dark(inputs.dark), environment(inputs.environmentRevision),
        registration(inputs.registrationRevision), metrics(inputs.fontMetricsRevision), query(inputs.query) {}

  bool equal(const InputKey& other, const ValueDependencies& dependencies) const {
    const auto reads = dependencies.bits;
    return registration == other.registration &&
      (!(reads & FontMetrics) || metrics == other.metrics) &&
      (!(reads & Environment) || environment == other.environment) &&
      (!dependencies.queryInputs || !(dependencies.queryInputs & changedQueryInputs(query, other.query))) &&
      (!(reads & ColorScheme) || dark == other.dark) &&
      (!(reads & PlatformPalette) || query.colorTraits == other.query.colorTraits) &&
      (!(reads & PlatformText) ||
       (query.textSize == other.query.textSize && query.platformFont == other.query.platformFont &&
        query.scaleFont == other.query.scaleFont)) &&
      (!(reads & RootFont) || (rootFontSize == other.rootFontSize &&
        query.rootLineHeight == other.query.rootLineHeight &&
        query.rootFontUsesPlatform == other.query.rootFontUsesPlatform)) &&
      (!(reads & ViewportWidth) || viewportWidth == other.viewportWidth) &&
      (!(reads & ViewportHeight) || viewportHeight == other.viewportHeight);
  }
};

struct MatchedCacheEntry {
  std::vector<std::pair<uint64_t, CascadePosition>> blocks;
  OwnedHints hints;
  InputKey inputs;
  std::shared_ptr<const ComputedStyle> parent, computed;

  MatchedCacheEntry(std::span<const ValueBlock> matched, const StyleHints& styleHints,
                    const InputKey& inputKey, std::shared_ptr<const ComputedStyle> inherited,
                    std::shared_ptr<const ComputedStyle> result)
      : hints(styleHints), inputs(inputKey), parent(std::move(inherited)), computed(std::move(result)) {
    blocks.reserve(matched.size());
    for (const auto& block : matched) blocks.emplace_back(block.identity, block.position);
  }
};

const void* inheritedKey(const std::shared_ptr<const ComputedStyle>& style) {
  return style ? style->inheritedGroupPtr().get() : nullptr;
}

const void* variablesKey(const std::shared_ptr<const ComputedStyle>& style) {
  return style ? style->variables.get() : nullptr;
}

bool matchesComputed(const MatchedCacheEntry& entry, std::span<const ValueBlock> blocks,
                     const StyleHints& hints, const std::shared_ptr<const ComputedStyle>& parent,
                     const StyleInputs& inputs, const InputKey& key) {
  if (!entry.computed->canReuseWithParent(entry.parent.get(), parent.get()) ||
      hints != entry.hints.view || !key.equal(entry.inputs, entry.computed->dependencies)) return false;
  if (!std::ranges::equal(blocks, entry.blocks, [](const ValueBlock& block, const auto& prior) {
        return block.identity == prior.first && block.position == prior.second;
      })) return false;
  return std::ranges::all_of(entry.computed->dependencies.parentVariables, [&](const auto& read) {
    if (!inputs.functions.parentVariable) return false;
    const auto actual = inputs.functions.parentVariable(read.first);
    return actual == read.second || (actual && read.second && *actual == *read.second);
  });
}

enum class Stroke { None, Hidden, Solid, Dashed, Dotted, Double, Groove, Ridge, Inset, Outset };
enum Containment : uint8_t { ContainSize = 1, ContainInline = 2, ContainLayout = 4, ContainStyle = 8, ContainPaint = 16 };

struct BorderSide { std::string_view stroke, style, width, color, radius; };
constexpr std::array<BorderSide, 4> sides{{
  {"border-top", "border-top-style", "border-top-width", "border-top-color", "border-top-left-radius"},
  {"border-right", "border-right-style", "border-right-width", "border-right-color", "border-top-right-radius"},
  {"border-bottom", "border-bottom-style", "border-bottom-width", "border-bottom-color", "border-bottom-right-radius"},
  {"border-left", "border-left-style", "border-left-width", "border-left-color", "border-bottom-left-radius"},
}};

PaintColorValue paintColorValue(Color color, ValueView source) {
  if (std::any_of(source.begin(), source.end(), [](const ValueToken& token) {
    return token.kind == Kind::Ident && cssEqual(token.text, "currentcolor");
  })) return {color, ValueTokens(source.begin(), source.end())};
  return {color, {}};
}

PaintColorValue currentColorValue(Color color) {
  PaintColorValue value{color, {}};
  value.currentColorExpression.emplace_back(Kind::Ident, "currentColor", 0, "currentColor");
  return value;
}

std::optional<Color> inlineColor(ValueView value) {
  value = trimValue(value);
  if (value.empty()) return {};
  if (value.size() == 1 && value.front().kind == Kind::Hash) {
    const auto hex = value.front().text;
    const auto nibble = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      if (c >= 'A' && c <= 'F') return c - 'A' + 10;
      return -1;
    };
    if (hex.size() == 3 || hex.size() == 4) {
      const int r = nibble(hex[0]), g = nibble(hex[1]), b = nibble(hex[2]);
      const int a = hex.size() == 4 ? nibble(hex[3]) : 15;
      if (r < 0 || g < 0 || b < 0 || a < 0) return {};
      return Color{(r * 17) / 255.0, (g * 17) / 255.0, (b * 17) / 255.0, (a * 17) / 255.0};
    }
    if (hex.size() == 6 || hex.size() == 8) {
      int bytes[4]{0, 0, 0, 255};
      for (size_t i = 0; i < hex.size() / 2; ++i) {
        const int hi = nibble(hex[i * 2]), lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return {};
        bytes[i] = (hi << 4) | lo;
      }
      return Color{bytes[0] / 255.0, bytes[1] / 255.0, bytes[2] / 255.0, bytes[3] / 255.0};
    }
    return {};
  }
  if (value.size() < 7 || value.front().kind != Kind::Function || value.back().kind != Kind::CloseParen) return {};
  const auto name = value.front().spelling;
  const bool hsl = cssEqual(name, "hsl(") || cssEqual(name, "hsla(");
  if (!hsl && !cssEqual(name, "rgb(") && !cssEqual(name, "rgba(")) return {};
  const ValueToken* parts[7]{};
  size_t count = 0;
  for (size_t i = 1; i + 1 < value.size(); ++i) {
    if (value[i].kind == Kind::Whitespace) continue;
    if (count >= 7) return {};
    parts[count++] = &value[i];
  }
  if ((count != 5 && count != 7) || parts[1]->kind != Kind::Comma || parts[3]->kind != Kind::Comma) return {};
  const auto valid = [](const ValueToken& token) {
    return (token.kind == Kind::Number || token.kind == Kind::Percentage) &&
        token.spelling.size() < 64 && std::isfinite(token.number);
  };
  if (!valid(*parts[0]) || !valid(*parts[2]) || !valid(*parts[4])) return {};
  float rgba[4]{0, 0, 0, 1};
  if (count == 7) {
    if (parts[5]->kind != Kind::Comma || !valid(*parts[6])) return {};
    const auto& alpha = *parts[6];
    rgba[3] = std::clamp(alpha.number / (alpha.kind == Kind::Percentage ? 100.0 : 1.0), 0.0, 1.0);
  }
  if (hsl) {
    if (parts[0]->kind != Kind::Number || parts[2]->kind != Kind::Percentage ||
        parts[4]->kind != Kind::Percentage) return {};
    const auto fraction = [](double percent) {
      return std::clamp((percent / 100.0 * 100.0) / 100.0, 0.0, 1.0);
    };
    peach_style_store::hslToRgb(parts[0]->number, fraction(parts[2]->number), fraction(parts[4]->number), rgba);
  } else {
    for (size_t i = 0; i < 3; ++i) {
      const auto& channel = *parts[i * 2];
      const double magnitude = channel.kind == Kind::Percentage
          ? channel.number / 100.0 * 255.0 : channel.number;
      rgba[i] = std::clamp(magnitude / 255.0, 0.0, 1.0);
    }
  }
  return Color{std::round(rgba[0] * 255) / 255.0, std::round(rgba[1] * 255) / 255.0,
               std::round(rgba[2] * 255) / 255.0, std::round(rgba[3] * 255) / 255.0};
}

std::optional<Stroke> strokeStyle(ValueView value) {
  if (word(value, "none")) return Stroke::None;
  if (word(value, "hidden")) return Stroke::Hidden;
  if (word(value, "solid")) return Stroke::Solid;
  if (word(value, "dashed")) return Stroke::Dashed;
  if (word(value, "dotted")) return Stroke::Dotted;
  if (word(value, "double")) return Stroke::Double;
  if (word(value, "groove")) return Stroke::Groove;
  if (word(value, "ridge")) return Stroke::Ridge;
  if (word(value, "inset")) return Stroke::Inset;
  if (word(value, "outset")) return Stroke::Outset;
  return {};
}

std::string_view strokeKeyword(Stroke stroke) {
  constexpr std::string_view words[]{"none", "hidden", "solid", "dashed", "dotted", "double", "solid", "solid", "solid", "solid"};
  return words[static_cast<unsigned>(stroke)];
}

constexpr std::string_view textInputTypes[]{
  "text", "password", "email", "tel", "url", "search", "number",
};

std::string_view inputType(const StyleHints& hints) {
  if (hints.tag != "input") return {};
  constexpr std::string_view otherTypes[]{"checkbox", "radio", "range", "hidden", "color", "date", "time", "datetime-local"};
  for (const auto type : textInputTypes)
    if (cssEqual(hints.inputType, type)) return type;
  for (const auto type : otherTypes)
    if (cssEqual(hints.inputType, type)) return type;
  return "text";
}

// html rendering 15.3.13 (and chromium's html.css): these form controls, and tables, size their
// border box
bool borderBoxByDefault(const StyleHints& hints) {
  if (hints.tag == "table" || hints.tag == "button" || hints.tag == "select") return true;
  if (hints.tag != "input") return false;
  constexpr std::string_view types[]{"radio", "checkbox", "reset", "button", "submit", "color", "search"};
  return std::ranges::any_of(types, [&](std::string_view type) { return cssEqual(hints.inputType, type); });
}

using ParseValue = std::function<const SpecifiedValue&(const Property&, ValueView, bool)>;

class Compute {
 public:
  Compute(const StyleHints& hints, const ComputedStyle* parent, const StyleInputs& inputs,
          const ParseValue& parse)
      : hints_(hints), parent_(parent), inputs_(inputs), parse_(parse),
        lengths_(inputs.lengths), inputType_(inputType(hints)) {}

  void apply(std::span<const ValueBlock> blocks);
  bool accepts(const AuthoredValue&);
  const ComputedText& text() const { return text_; }
  ComputedStyle result;
  RecordMap records;

 private:
  void applyRn(const std::vector<ResolvedDeclaration>& declarations);
  double normalLineHeight() const;
  void textStyle(const std::vector<ResolvedDeclaration>& declarations);
  bool cornerShape(std::string_view name, const ResolvedDeclaration& declaration);
  void svgStyle(const std::vector<ResolvedDeclaration>& declarations);
  bool attributeTokens(std::string_view name, ValueTokens& tokens);
  void defaultStyle(const std::vector<ResolvedDeclaration>& declarations);
  void keepSwitchSize();
  bool declaration(const ResolvedDeclaration& declaration);
  void finish();
  void shadeBorderSides();
  void blockify();
  bool stroke(std::string_view, ValueView, bool);
  bool radius(const Property&, ValueView, bool, bool);
  bool gridPlacement(std::string_view, ValueView);
  bool textDecoration(ValueView);
  bool listStyle(ValueView);
  bool gridTemplate(ValueView, bool grid);
  bool flex(ValueView value);
  bool overflow(std::string_view name, ValueView value);
  bool container(std::string_view name, ValueView value);
  void setKeyword(std::string_view property, std::string_view keyword);
  std::optional<Records> parse(std::string_view property, ValueView value, bool inlineNumber = false);
  bool set(std::string_view property, ValueView value, bool inlineNumber = false);
  bool set(const Property& property, const SpecifiedValue& specified);
  void fromParent(const Property& property);
  PaintColorValue inheritedPaintColor(uint32_t field);
  void setPaintColor(uint32_t field, PaintColorValue color);

  const StyleHints& hints_;
  const ComputedStyle* parent_;
  const StyleInputs& inputs_;
  const ParseValue& parse_;
  const LookupVariable* lookup_ = nullptr;
  LengthContext lengths_;
  std::string_view inputType_;
  ComputedText text_;
  Color current_ = black;
  bool dark_ = false;
  bool accepted_ = false;
  bool directionSpecified_ = false;
  bool replaced_ = false;
  // whether `all` cleared the browser's sheet
  bool cleared_ = false;
  int heading_ = -1;
  uint8_t overflowX_ = 0, overflowY_ = 0;
  bool hasOverflow_ = false;
  bool pointerAutoDeclared_ = false;
  Stroke borderStyle_ = Stroke::None, outlineStyle_ = Stroke::None;
  enum class LegacyBox : uint8_t { None, Block, Inline };
  LegacyBox legacyBox_ = LegacyBox::None;
  uint32_t lineClamp_ = 0;
  bool legacyClamp_ = false, legacyBoxVertical_ = false;
  std::optional<std::array<Stroke, 4>> sideStyles_;
  std::string_view containerType_ = "normal";
  bool specifiesContainerType_ = false;
  uint8_t containment_ = 0;

  std::optional<ComputedPaint> paint_;
  const AuthoredValue* backgroundSource_ = nullptr;
  const AuthoredValue* maskSource_ = nullptr;
  std::optional<TransitionList> transitions_;
  std::optional<AnimationList> animations_;
  std::unique_ptr<AnchorStyle> anchor_;
  std::shared_ptr<CounterChanges> counters_;
  std::shared_ptr<const GeneratedContent> defaultMarker_;
  std::map<uint32_t, PaintColorValue> paintColors_;
};

PaintColorValue Compute::inheritedPaintColor(uint32_t field) {
  result.explicitInheritance = true;
  if (parent_ && parent_->paintColors) {
    const auto& colors = *parent_->paintColors;
    auto found = colors.find(field);
    for (const auto& side : sides) {
      if (found == colors.end() && field == cssProperty(side.color)->field)
        found = colors.find(PEACH_FIELD_borderColor);
    }
    if (found != colors.end()) {
      auto value = found->second;
      if (!value.currentColorExpression.empty())
        value.color = resolveColor(value.currentColorExpression, current_, dark_, result.dependencies.bits).value_or(current_);
      return value;
    }
  }
  if (field == PEACH_FIELD_backgroundColor) {
    const auto* record = parent_ ? parent_->entry(Group::Paint, field) : nullptr;
    const auto* color = record ? record->value : nullptr;
    return {color ? Color{color[0], color[1], color[2], color[3]} : Color{}, {}};
  }
  return currentColorValue(current_);
}

void Compute::setPaintColor(uint32_t field, PaintColorValue value) {
  const auto& color = value.color;
  records.set(Group::Paint, field, PEACH_STYLE_NUMBER, color[0], color[1], color[2], color[3]);
  if (field == PEACH_FIELD_backgroundColor && value.currentColorExpression.empty())
    paintColors_.erase(field);
  else paintColors_.insert_or_assign(field, std::move(value));
}

std::optional<Records> Compute::parse(std::string_view name, ValueView value, bool inlineNumber) {
  if (auto* property = cssProperty(name))
    return resolveProperty(*property, parse_(*property, value, inlineNumber), lengths_,
                           result.dependencies.bits, current_, dark_);
  return {};
}

bool Compute::set(const Property& property, const SpecifiedValue& specified) {
  auto parsed = resolveProperty(property, specified, lengths_,
                                result.dependencies.bits, current_, dark_);
  if (!parsed) return false;
  if (property.name == "aspect-ratio") {
    if (parsed->front().field == PEACH_FIELD__cssReplacedRatio && replaced_) {
      records.erase(Group::Box, PEACH_FIELD_aspectRatio);
    } else {
      records.erase(Group::Box, PEACH_FIELD__cssReplacedRatio);
      parsed->front().field = PEACH_FIELD_aspectRatio;
    }
  }
  records.set(property.group, *parsed);
  return true;
}

bool Compute::set(std::string_view name, ValueView value, bool inlineNumber) {
  const auto* property = cssProperty(name);
  if (!property) return false;
  return set(*property, parse_(*property, value, inlineNumber));
}

void Compute::setKeyword(std::string_view name, std::string_view keyword) {
  const auto* property = cssProperty(name);
  if (auto ordinal = propertyOrdinal(*property, keyword))
    records.set(property->group, property->field, PEACH_STYLE_NUMBER, *ordinal);
}

void Compute::fromParent(const Property& property) {
  result.explicitInheritance = true;
  const auto prior = fieldRecord(parent_, property.group, property.field);
  if (prior.empty()) records.erase(property.group, property.field);
  else records.set(property.group, prior);
}

// the rules of chromium's html.css that are plain declarations on one tag; they
// cascade ahead of the element's own declarations, as the user agent origin does
const std::vector<AuthoredValue>& browserSheet(std::string_view tag) {
  struct Rule { std::string_view tags, property, value; };
  static constexpr Rule rules[] = {
    {"body", "margin", "8px"},
    {"p blockquote figure", "margin-block", "1em"},
    {"h1", "margin-block", "0.67em"},
    {"h2", "margin-block", "0.83em"},
    {"h3", "margin-block", "1em"},
    {"h4", "margin-block", "1.33em"},
    {"h5", "margin-block", "1.67em"},
    {"h6", "margin-block", "2.33em"},
    {"blockquote figure", "margin-inline", "40px"},
    {"pre", "margin-block", "1em"},
    {"pre", "white-space", "pre"},
    {"pre code kbd samp tt", "font-family", "monospace"},
    {"ul ol menu dl", "margin-block", "1em"},
    {"ul ol menu", "padding-inline-start", "40px"},
    {"dd", "margin-inline-start", "40px"},
    {"hr", "margin-block", "0.5em"},
    {"hr", "margin-inline", "auto"},
    {"hr", "border-style", "inset"},
    {"hr", "border-width", "1px"},
    {"hr", "color", "gray"},
    {"hr", "overflow", "hidden"},
    {"fieldset", "margin-inline", "2px"},
    {"fieldset", "padding-block", "0.35em 0.625em"},
    {"fieldset", "padding-inline", "0.75em"},
    {"fieldset", "border", "2px groove rgb(192, 192, 192)"},
    {"fieldset", "min-inline-size", "min-content"},
    {"sub", "vertical-align", "sub"},
    {"sup", "vertical-align", "super"},
    {"sub sup small", "font-size", "smaller"},
    {"u ins", "text-decoration", "underline"},
    {"s strike del", "text-decoration", "line-through"},
    {"mark", "background-color", "yellow"},
    {"mark", "color", "black"},
    {"button", "display", "inline-block"},
    {"button", "padding-block", "1px"},
    {"button", "padding-inline", "6px"},
    {"button", "border", "2px outset rgb(118, 118, 118)"},
    {"button", "background-color", "ButtonFace"},
    {"button", "color", "ButtonText"},
    {"button", "text-align", "center"},
    {"button", "font", "13.333333px system-ui"},
    // UIButton.Configuration.bordered()
    {"#uikit-button #uikit-button-disabled", "display", "inline-block"},
    {"#uikit-button #uikit-button-disabled", "padding", "7px 12px"},
    {"#uikit-button #uikit-button-disabled", "text-align", "center"},
    {"#uikit-button #uikit-button-disabled", "font", "17px system-ui"},
    {"#uikit-button", "color", "-apple-system-blue"},
    {"#uikit-button-disabled", "color", "-apple-system-tertiary-label"},
    // material 3's tonal button
    {"#material-button #material-button-disabled", "display", "inline-block"},
    {"#material-button #material-button-disabled", "padding", "10px 24px"},
    {"#material-button #material-button-disabled", "text-align", "center"},
    {"#material-button #material-button-disabled", "font", "500 14px/20px system-ui"},
    {"#material-button", "color", "-android-button-text"},
    {"#material-button-disabled", "color", "-android-disabled-text"},
    // applied after the page's own: unseen options that make a select as wide as the longest,
    // with room for its arrow and insets
    {"#option #optgroup", "visibility", "hidden"},
    {"#option #optgroup", "position", "static"},
    {"#option #optgroup", "height", "0"},
    {"#option #optgroup", "min-height", "0"},
    {"#option #optgroup", "margin", "0"},
    {"#option #optgroup", "border-width", "0"},
    {"#option #optgroup", "padding", "0"},
    {"#option #optgroup", "overflow", "clip"},
    {"#option", "padding", "0 44px 0 0"},
    {"#option", "white-space", "nowrap"},
  };
  static const auto sheet = [] {
    std::unordered_map<std::string_view, std::vector<AuthoredValue>> byTag;
    for (const auto& rule : rules)
      for (size_t start = 0; start < rule.tags.size();) {
        const size_t end = std::min(rule.tags.find(' ', start), rule.tags.size());
        byTag[rule.tags.substr(start, end - start)].push_back(
          {std::string(rule.property), *tokenizeValue(rule.value), false});
        start = end + 1;
      }
    return byTag;
  }();
  static const std::vector<AuthoredValue> none;
  const auto found = sheet.find(tag);
  return found == sheet.end() ? none : found->second;
}

// a browser stops drawing the system's button once the page styles its background or border,
// or its last appearance is none
template <typename Substitute>
bool drawsOwnButton(std::span<const ValueBlock> blocks, Substitute&& substitute) {
  const AuthoredValue* appearance = nullptr;
  for (const auto& block : blocks)
    for (const auto& decl : block.declarations) {
      const auto name = physicalProperty(decl.name, false);
      if (name == "all" || name.starts_with("background") ||
          (name.starts_with("border") && name != "border-spacing" && name != "border-collapse")) return true;
      if (name == "appearance") appearance = &decl;
    }
  if (!appearance) return false;
  const auto none = [](ValueView value) {
    return word(value, "none") || word(value, "initial") || word(value, "unset");
  };
  if (!hasValueSubstitution(appearance->tokens)) return none(appearance->tokens);
  const auto value = substitute(appearance->tokens);
  return !value || none(*value);
}

void Compute::apply(std::span<const ValueBlock> blocks) {
  VariableDeclarations custom;
  for (const auto& block : blocks) {
    if (!block.hasCustom) continue;
    for (size_t i = 0; i < block.declarations.size(); ++i) {
      const auto& decl = block.declarations[i];
      if ((block.preResolved ? block.preResolved[i].isCustom : decl.name.starts_with("--")) &&
          decl.name.size() > 2 && validCustomValue(decl.tokens))
        custom.emplace(decl.name, VariableDeclaration{decl.tokens, block.position});
    }
  }
  result.variables = computeVariables(parent_ ? parent_->variables : nullptr, custom, inputs_.registration,
      inputs_.functions, inputs_.query, result.dependencies, &result.variableOverrides);
  LookupVariable lookup = [&](std::string_view name) {
    if (inputs_.functions.parentVariable && !std::ranges::binary_search(result.variableOverrides, name)) {
      const auto* registration = inputs_.registration ? inputs_.registration(name) : nullptr;
      if (registration && !registration->inherits) return registration->initial;
      return result.dependencies.readParentVariable(name, inputs_.functions.parentVariable);
    }
    return result.variables->get(name, inputs_.registration);
  };
  lookup_ = &lookup;
  if (hints_.systemButton && !drawsOwnButton(blocks, [&](ValueView value) {
        return substituteValue(value, lookup, inputs_.functions, inputs_.query, inputs_.registration,
            result.dependencies);
      })) result.systemButton = hints_.systemButton;
  const bool material = result.systemButton & PEACH_SYSTEM_BUTTON_MATERIAL;
  const auto& uaRules = browserSheet(!result.systemButton ? hints_.tag
      : result.systemButton & PEACH_SYSTEM_BUTTON_DISABLED
      ? (material ? "#material-button-disabled" : "#uikit-button-disabled")
      : material ? "#material-button" : "#uikit-button");
  size_t totalDecls = uaRules.size();
  for (const auto& block : blocks) totalDecls += block.declarations.size();
  std::vector<ResolvedDeclaration> declarations;
  declarations.reserve(totalDecls);
  for (const auto& rule : uaRules) declarations.push_back({&rule, std::nullopt});
  bool rollsBack = std::ranges::any_of(blocks, &ValueBlock::hasRollback);
  for (const auto& block : blocks) {
    for (size_t i = 0; i < block.declarations.size(); ++i) {
      const auto& decl = block.declarations[i];
      const auto* pre = block.preResolved ? &block.preResolved[i] : nullptr;
      if (pre ? pre->isCustom : decl.name.starts_with("--")) continue;
      const bool changed = pre ? pre->hasSubstitution : hasValueSubstitution(decl.tokens);
      auto substituted = changed ? substituteValue(decl.tokens, lookup, inputs_.functions,
          inputs_.query, inputs_.registration, result.dependencies) : std::nullopt;
      rollsBack |= substituted && rollbackKeyword(*substituted);
      declarations.push_back({&decl, std::move(substituted), changed, pre, &block.position});
    }
  }
  if (rollsBack) {
    struct Rollback {
      std::string_view key;
      const CascadePosition* position;
      bool origin;
    };
    std::vector<Rollback> rollbacks;
    const auto recordRollback = [&](std::string_view name, const CascadePosition* position, ValueView value) {
      rollbacks.push_back({name, position, word(value, "revert")});
    };
    const auto suppressed = [&](std::string_view name, const CascadePosition& position) {
      return std::ranges::any_of(rollbacks, [&](const Rollback& rollback) {
        const bool all = rollback.key == "all" && name != "direction" && name != "unicode-bidi";
        return (all || rollback.key == name) && cascadeReverts(*rollback.position, position, rollback.origin);
      });
    };

    const bool inheritedRtl = parent_ && parent_->text().rtl;
    bool rtl = cssEqual(hints_.direction, "rtl") || (!cssEqual(hints_.direction, "ltr") && inheritedRtl);
    auto authored = std::span(declarations).subspan(uaRules.size());
    for (auto& decl : std::views::reverse(authored)) {
      if (decl.authored->name != "direction" || suppressed("direction", *decl.position)) continue;
      const auto value = decl.value();
      if (rollbackKeyword(value)) recordRollback("direction", decl.position, value);
      else if (auto direction = specifiedDirection(value, inheritedRtl, decl.changed)) {
        rtl = *direction;
        break;
      }
    }
    rollbacks.clear();
    for (auto& decl : std::views::reverse(authored)) {
      const std::string_view name = decl.authored->name;
      const auto value = decl.value();
      const bool rollback = rollbackKeyword(value);
      const auto* shorthand = shorthandFor(name);
      const unsigned count = shorthand ? shorthand->count : 1;
      for (unsigned i = 0; i < count; ++i) {
        const auto part = physicalProperty(shorthand ? shorthand->parts[i] : name, rtl);
        if (suppressed(part, *decl.position)) decl.rolledBack |= 1u << i;
        else if (rollback) recordRollback(part, decl.position, value);
      }
      if (rollback || decl.rolledBack == (1u << count) - 1) decl.authored = nullptr;
    }
    std::erase_if(declarations, [](const ResolvedDeclaration& decl) { return !decl.authored; });
  }
  if (hints_.tag == "#rn") {
    applyRn(declarations);
    return;
  }
  // `all` drops what comes before it in the cascade, the browser's sheet included
  for (size_t i = declarations.size(); i-- > 0;) {
    if (declarations[i].authored->name != "all") continue;
    const auto value = declarations[i].value();
    const bool initial = word(value, "initial");
    if (!initial && !word(value, "unset")) continue;
    cleared_ = accepted_ = true;
    size_t at = 0;
    std::erase_if(declarations, [&](const ResolvedDeclaration& decl) {
      return at++ < i && decl.authored->name != "direction" && decl.authored->name != "unicode-bidi";
    });
    if (initial) {
      static const auto inherited = [] {
        std::vector<AuthoredValue> values;
        for (const auto* name : {"color", "cursor", "font", "letter-spacing", "line-height", "text-align",
                                "text-transform", "visibility", "white-space", "word-spacing"})
          values.push_back({name, *tokenizeValue("initial"), false});
        return values;
      }();
      std::vector<ResolvedDeclaration> resets;
      for (const auto& reset : inherited) resets.push_back({&reset, std::nullopt});
      declarations.insert(declarations.begin(), std::make_move_iterator(resets.begin()),
                          std::make_move_iterator(resets.end()));
    }
    break;
  }
  if (hints_.tag == "option" || hints_.tag == "optgroup")
    for (const auto& rule : browserSheet(hints_.tag == "option" ? "#option" : "#optgroup"))
      declarations.push_back({&rule, std::nullopt});
  std::optional<AuthoredValue> svgColor;
  if ((hints_.svgPresentationMask & (uint64_t(1) << kSvgColorBit)) &&
      (inputs_.functions.attributeText || inputs_.functions.attribute)) {
    ValueTokens tokens;
    if (attributeTokens("color", tokens)) {
      svgColor.emplace(AuthoredValue{"color", std::move(tokens), false});
      declarations.insert(declarations.begin(), {&*svgColor, std::nullopt, false, nullptr});
    }
  }
  textStyle(declarations);
  if (!result.variableOverrides.empty() && inputs_.registration)
    result.variables = measureVariables(result.variables, result.variableOverrides, inputs_.registration, lengths_,
                                        result.dependencies.bits);
  if (hints_.tag != "#text") {
    for (const auto& decl : declarations)
      if ((!decl.pre || !decl.pre->hasConstant) && decl.authored->name == "field-sizing") declaration(decl);
    defaultStyle(declarations);
    if (hints_.svg) svgStyle(declarations);
    const bool allowConstantFast = !hints_.svg && !hints_.generated && hints_.tag != "#selection";
    for (const auto& decl : declarations) {
      if (allowConstantFast && decl.pre && decl.pre->hasConstant) {
        records.set(decl.pre->group, {&decl.pre->constant, 1});
        continue;
      }
      if (decl.authored->name == "field-sizing") continue;
      if (hints_.tag == "#selection" && decl.authored->name != "background" &&
          decl.authored->name != "background-color") continue;
      if (hints_.placeholder && decl.authored->name != "background" &&
          decl.authored->name != "background-color" && decl.authored->name != "opacity" &&
          !animationProperty(decl.authored->name) && !transitionProperty(decl.authored->name))
        continue;
      if (!hints_.marker || decl.authored->name == "content" ||
          animationProperty(decl.authored->name) || transitionProperty(decl.authored->name))
        declaration(decl);
    }
    finish();
    if (!custom.empty() && !replaced_ && !hints_.svg && hints_.tag != "input" && hints_.tag != "select") {
      constexpr std::string_view sides[]{"--one-hit-slop-top", "--one-hit-slop-right",
        "--one-hit-slop-bottom", "--one-hit-slop-left"};
      for (size_t side = 0; side < std::size(sides); ++side) {
        if (!custom.contains(sides[side])) continue;
        if (auto value = lookup(sides[side]))
          result.hitSlop[side] = std::max(0.0, pointValue(*value, lengths_, result.dependencies.bits).value_or(0));
      }
    }
  } else {
    setKeyword("position", "static");
    if (hints_.collapseWhitespace || hints_.hidden) setKeyword("display", "none");
  }
  if (text_.pointerNone) setKeyword("pointer-events", "box-none");
  else if (pointerAutoDeclared_ && parent_ && parent_->text().pointerNone)
    setKeyword("pointer-events", "auto");
  records.set(Group::Box, PEACH_FIELD__cssLayout, PEACH_STYLE_NUMBER, 1);
}

const Property* rnProperty(std::string_view name) {
  static constexpr const char* borderCurveKeywords[] = PEACH_ENUM_borderCurve_NAMES;
  static constexpr const char* resizeModeKeywords[] = PEACH_ENUM_resizeMode_NAMES;
  static constexpr const char* userInterfaceStyleKeywords[] = PEACH_ENUM_userInterfaceStyle_NAMES;
  static constexpr const char* textAlignVerticalKeywords[] = PEACH_ENUM_textAlignVertical_NAMES;
  static constexpr const char* writingDirectionKeywords[] = PEACH_ENUM_writingDirection_NAMES;
  static constexpr const char* dynamicTypeRampKeywords[] = PEACH_ENUM__dynamicTypeRamp_NAMES;
  static constexpr Property table[] = {
    {"padding", PEACH_FIELD_padding, PropertyKind::Length, StyleGroup::Box, {}},
    {"padding-inline", PEACH_FIELD_paddingInline, PropertyKind::Length, StyleGroup::Box, {}},
    {"padding-inline-start", PEACH_FIELD_paddingInlineStart, PropertyKind::Length, StyleGroup::Box, {}},
    {"padding-inline-end", PEACH_FIELD_paddingInlineEnd, PropertyKind::Length, StyleGroup::Box, {}},
    {"padding-block", PEACH_FIELD_paddingBlock, PropertyKind::Length, StyleGroup::Box, {}},
    {"padding-block-start", PEACH_FIELD_paddingBlockStart, PropertyKind::Length, StyleGroup::Box, {}},
    {"padding-block-end", PEACH_FIELD_paddingBlockEnd, PropertyKind::Length, StyleGroup::Box, {}},
    {"margin", PEACH_FIELD_margin, PropertyKind::Dimension, StyleGroup::Box, {}},
    {"margin-inline", PEACH_FIELD_marginInline, PropertyKind::Dimension, StyleGroup::Box, {}},
    {"margin-inline-start", PEACH_FIELD_marginInlineStart, PropertyKind::Dimension, StyleGroup::Box, {}},
    {"margin-inline-end", PEACH_FIELD_marginInlineEnd, PropertyKind::Dimension, StyleGroup::Box, {}},
    {"margin-block", PEACH_FIELD_marginBlock, PropertyKind::Dimension, StyleGroup::Box, {}},
    {"margin-block-start", PEACH_FIELD_marginBlockStart, PropertyKind::Dimension, StyleGroup::Box, {}},
    {"margin-block-end", PEACH_FIELD_marginBlockEnd, PropertyKind::Dimension, StyleGroup::Box, {}},
    {"inset", PEACH_FIELD_inset, PropertyKind::Inset, StyleGroup::Box, {}},
    {"inset-inline", PEACH_FIELD_insetInline, PropertyKind::Inset, StyleGroup::Box, {}},
    {"inset-inline-start", PEACH_FIELD_insetInlineStart, PropertyKind::Inset, StyleGroup::Box, {}},
    {"inset-inline-end", PEACH_FIELD_insetInlineEnd, PropertyKind::Inset, StyleGroup::Box, {}},
    {"inset-block", PEACH_FIELD_insetBlock, PropertyKind::Inset, StyleGroup::Box, {}},
    {"inset-block-start", PEACH_FIELD_insetBlockStart, PropertyKind::Inset, StyleGroup::Box, {}},
    {"inset-block-end", PEACH_FIELD_insetBlockEnd, PropertyKind::Inset, StyleGroup::Box, {}},
    {"start", PEACH_FIELD_start, PropertyKind::Inset, StyleGroup::Box, {}},
    {"end", PEACH_FIELD_end, PropertyKind::Inset, StyleGroup::Box, {}},
    {"gap", PEACH_FIELD_gap, PropertyKind::Gap, StyleGroup::Box, {}},
    {"border-start-width", PEACH_FIELD_borderStartWidth, PropertyKind::StrokeWidth, StyleGroup::Box, {}},
    {"border-end-width", PEACH_FIELD_borderEndWidth, PropertyKind::StrokeWidth, StyleGroup::Box, {}},
    {"border-start-color", PEACH_FIELD_borderStartColor, PropertyKind::Color, StyleGroup::Paint, {}},
    {"border-end-color", PEACH_FIELD_borderEndColor, PropertyKind::Color, StyleGroup::Paint, {}},
    {"border-top-start-radius", PEACH_FIELD_borderTopStartRadius, PropertyKind::Radius, StyleGroup::Paint, {}},
    {"border-top-end-radius", PEACH_FIELD_borderTopEndRadius, PropertyKind::Radius, StyleGroup::Paint, {}},
    {"border-bottom-start-radius", PEACH_FIELD_borderBottomStartRadius, PropertyKind::Radius, StyleGroup::Paint, {}},
    {"border-bottom-end-radius", PEACH_FIELD_borderBottomEndRadius, PropertyKind::Radius, StyleGroup::Paint, {}},
    {"border-curve", PEACH_FIELD_borderCurve, PropertyKind::Keyword, StyleGroup::Paint, borderCurveKeywords},
    {"resize-mode", PEACH_FIELD_resizeMode, PropertyKind::Keyword, StyleGroup::Paint, resizeModeKeywords},
    {"user-interface-style", PEACH_FIELD_userInterfaceStyle, PropertyKind::Keyword, StyleGroup::Paint, userInterfaceStyleKeywords},
    {"tint-color", PEACH_FIELD_tintColor, PropertyKind::Color, StyleGroup::Paint, {}},
    {"shadow-color", PEACH_FIELD_shadowColor, PropertyKind::Color, StyleGroup::Paint, {}},
    {"shadow-opacity", PEACH_FIELD_shadowOpacity, PropertyKind::Opacity, StyleGroup::Paint, {}},
    {"shadow-radius", PEACH_FIELD_shadowRadius, PropertyKind::PixelNumber, StyleGroup::Paint, {}},
    {"elevation", PEACH_FIELD_elevation, PropertyKind::PixelNumber, StyleGroup::Paint, {}},
    {"text-shadow-color", PEACH_FIELD_textShadowColor, PropertyKind::Color, StyleGroup::Inherited, {}},
    {"text-shadow-radius", PEACH_FIELD_textShadowRadius, PropertyKind::PixelNumber, StyleGroup::Inherited, {}},
    {"text-align-vertical", PEACH_FIELD_textAlignVertical, PropertyKind::Keyword, StyleGroup::Inherited, textAlignVerticalKeywords},
    {"writing-direction", PEACH_FIELD_writingDirection, PropertyKind::Keyword, StyleGroup::Inherited, writingDirectionKeywords},
    {"-peach-max-font-size-multiplier", PEACH_FIELD__maxFontSizeMultiplier, PropertyKind::Number, StyleGroup::Inherited, {}},
    {"-peach-dynamic-type-ramp", PEACH_FIELD__dynamicTypeRamp, PropertyKind::Keyword, StyleGroup::Inherited, dynamicTypeRampKeywords},
  };
  static const auto map = [] {
    std::unordered_map<std::string_view, const Property*> index;
    for (const auto& prop : table) index.emplace(prop.name, &prop);
    return index;
  }();
  const auto found = map.find(name);
  return found == map.end() ? nullptr : found->second;
}

uint32_t rnFontVariantBits(ValueView value) {
  static constexpr std::pair<std::string_view, uint32_t> variants[] = {
    {"small-caps", 1u << 1}, {"oldstyle-nums", 1u << 2}, {"lining-nums", 1u << 3},
    {"tabular-nums", 1u << 4}, {"proportional-nums", 1u << 5},
    {"stylistic-one", 1u << 6}, {"stylistic-two", 1u << 7}, {"stylistic-three", 1u << 8},
    {"stylistic-four", 1u << 9}, {"stylistic-five", 1u << 10}, {"stylistic-six", 1u << 11},
    {"stylistic-seven", 1u << 12}, {"stylistic-eight", 1u << 13}, {"stylistic-nine", 1u << 14},
    {"stylistic-ten", 1u << 15}, {"stylistic-eleven", 1u << 16}, {"stylistic-twelve", 1u << 17},
    {"stylistic-thirteen", 1u << 18}, {"stylistic-fourteen", 1u << 19}, {"stylistic-fifteen", 1u << 20},
    {"stylistic-sixteen", 1u << 21}, {"stylistic-seventeen", 1u << 22}, {"stylistic-eighteen", 1u << 23},
    {"stylistic-nineteen", 1u << 24}, {"stylistic-twenty", 1u << 25},
    {"ordinal", 1u << 26}, {"slashed-zero", 1u << 27},
    {"diagonal-fractions", 1u << 28}, {"stacked-fractions", 1u << 29},
  };
  uint32_t bits = 0;
  for (const auto part : valueTerms(value)) {
    const auto keyword = ident(part);
    if (keyword.empty()) continue;
    for (const auto& [name, bit] : variants)
      if (cssEqual(keyword, name)) { bits |= bit; break; }
  }
  return bits;
}

void Compute::applyRn(const std::vector<ResolvedDeclaration>& declarations) {
  result.rn = true;
  if (parent_) {
    result.inheritedPassThrough = parent_->inheritedGroupPtr();
    text_ = parent_->text();
    if (text_.followsColorSchemePreference()) result.dependencies.bits |= ColorScheme;
    result.rootFontSize = parent_->rootFontSize;
    result.rootLineHeight = parent_->rootLineHeight;
    result.rootFontUsesPlatform = parent_->rootFontUsesPlatform;
  } else {
    result.rootFontSize = inputs_.lengths.rootFontSize;
    result.rootLineHeight = inputs_.lengths.rootLineHeight;
    result.rootFontUsesPlatform = inputs_.query.rootFontUsesPlatform;
  }
  lengths_.fontSize = text_.fontSize;
  dark_ = inputs_.dark;
  current_ = black;

  // resolve font-size and color first so em and currentColor on sibling properties see them
  for (const auto& decl : declarations) {
    if (decl.changed && !decl.substituted) continue;
    const std::string_view name = decl.authored->name;
    const auto value = decl.value();
    const bool inlineNumber = decl.authored->inlineNumber;
    if (name == "font-size") {
      std::optional<double> size;
      if (inlineNumber) size = pointValue(value, lengths_, result.dependencies.bits, true);
      else size = fontSize(value, lengths_, result.dependencies.bits, false);
      if (size && *size >= 0 && std::isfinite(*size)) {
        lengths_.fontSize = *size;
        records.set(Group::Inherited, PEACH_FIELD_fontSize, PEACH_STYLE_NUMBER, *size);
      }
    } else if (name == "color") {
      if (const auto color = resolveColor(value, current_, dark_, result.dependencies.bits)) {
        current_ = *color;
        result.declaresColor = true;
        records.set(Group::Inherited, PEACH_FIELD_color, PEACH_STYLE_NUMBER,
                    (*color)[0], (*color)[1], (*color)[2], (*color)[3]);
      }
    }
  }

  for (const auto& decl : declarations) {
    if (decl.changed && !decl.substituted) continue;
    const std::string_view name = decl.authored->name;
    const auto value = decl.value();
    const bool inlineNumber = decl.authored->inlineNumber;
    if (name == "font-size" || name == "color") continue;

    if (name == "flex") {
      if (inlineNumber) {
        if (const auto n = pointValue(value, lengths_, result.dependencies.bits, true))
          records.set(Group::Box, PEACH_FIELD_flex, PEACH_STYLE_NUMBER, *n);
      } else if (!flex(value)) {
        if (const auto math = parseMath(value)) {
          if (const auto q = evaluateMath(*math, lengths_, result.dependencies.bits);
              q && q->kind == Unit::Number && std::isfinite(q->value))
            records.set(Group::Box, PEACH_FIELD_flex, PEACH_STYLE_NUMBER, q->value);
        }
      }
      continue;
    }
    if (name == "line-height") {
      if (word(value, "normal")) {
        records.erase(Group::Inherited, PEACH_FIELD_lineHeight);
      } else if (inlineNumber) {
        if (const auto points = pointValue(value, lengths_, result.dependencies.bits, true);
            points && *points >= 0)
          records.set(Group::Inherited, PEACH_FIELD_lineHeight, PEACH_STYLE_NUMBER, *points);
      } else if (auto resolved = parse("line-height", value, false)) {
        records.set(Group::Inherited, *resolved);
      }
      continue;
    }
    if (name == "font-family") {
      const auto trimmed = trimValue(value);
      if (!trimmed.empty()) {
        const std::string family = trimmed.size() == 1 && trimmed.front().kind == Kind::String
            ? trimmed.front().text : serializeValue(trimmed);
        if (!family.empty()) records.set(Group::Inherited, textRecord(PEACH_FIELD_fontFamily, family));
      }
      continue;
    }
    if (name == "font-style") {
      if (word(value, "oblique")) setKeyword("font-style", "italic");
      else set("font-style", value, false);
      continue;
    }
    if (name == "font-weight") {
      if (const auto weight = fontWeight(value, 400))
        records.set(Group::Inherited, PEACH_FIELD_fontWeight, PEACH_STYLE_NUMBER, *weight);
      else if (const auto keyword = ident(value); !keyword.empty())
        records.set(Group::Inherited, textRecord(PEACH_FIELD_fontWeight, keyword));
      continue;
    }
    if (name == "font-variant") {
      const uint32_t bits = rnFontVariantBits(value);
      if (bits) records.set(Group::Inherited, PEACH_FIELD_fontVariant, PEACH_STYLE_NUMBER, bits);
      else records.erase(Group::Inherited, PEACH_FIELD_fontVariant);
      continue;
    }
    if (name == "font-variation-settings") {
      if (word(value, "normal")) records.erase(Group::Inherited, PEACH_FIELD_fontVariationSettings);
      else if (const auto text = serializeValue(trimValue(value)); !text.empty())
        records.set(Group::Inherited, textRecord(PEACH_FIELD_fontVariationSettings, text));
      continue;
    }
    if (name == "include-font-padding" || name == "-peach-allow-font-scaling") {
      const uint32_t field = name == "include-font-padding"
          ? PEACH_FIELD_includeFontPadding : PEACH_FIELD__allowFontScaling;
      std::optional<double> flag;
      if (word(value, "true")) flag = 1;
      else if (word(value, "false")) flag = 0;
      else if (const auto n = pointValue(value, lengths_, result.dependencies.bits, true))
        flag = *n != 0 ? 1.0 : 0.0;
      if (flag) records.set(Group::Inherited, field, PEACH_STYLE_NUMBER, *flag);
      continue;
    }
    if (name == "shadow-offset" || name == "text-shadow-offset") {
      const auto terms = valueTerms(value);
      if (terms.size() == 2) {
        const auto w = pointValue(terms[0], lengths_, result.dependencies.bits, true);
        const auto h = pointValue(terms[1], lengths_, result.dependencies.bits, true);
        if (w && h) {
          const bool text = name == "text-shadow-offset";
          records.set(text ? Group::Inherited : Group::Paint,
                      text ? PEACH_FIELD_textShadowOffset : PEACH_FIELD_shadowOffset,
                      PEACH_STYLE_NUMBER, *w, *h, 0, 0);
        }
      }
      continue;
    }
    if (name == "z-index") {
      if (word(value, "auto")) {
        records.erase(Group::Box, PEACH_FIELD_zIndex);
      } else if (const auto math = parseMath(value)) {
        if (const auto q = evaluateMath(*math, lengths_, result.dependencies.bits);
            q && q->kind == Unit::Number && std::isfinite(q->value))
          records.set(Group::Box, PEACH_FIELD_zIndex, PEACH_STYLE_NUMBER, q->value);
      }
      continue;
    }
    if (name == "box-shadow") {
      if (auto shadows = parseBoxShadow(value, lengths_, result.dependencies.bits, black, dark_)) {
        if (shadows->empty()) records.erase(Group::Paint, PEACH_FIELD_boxShadow);
        else records.set(Group::Paint, shadowRecords(*shadows, black));
      }
      continue;
    }
    if (name == "filter" || name == "backdrop-filter") {
      const bool backdrop = name == "backdrop-filter";
      const auto field = backdrop ? PEACH_FIELD_backdropFilter : PEACH_FIELD_filter;
      if (auto ops = parseFilter(value, lengths_, result.dependencies.bits, current_, dark_)) {
        if (ops->empty()) records.erase(Group::Rare, field);
        else records.set(Group::Rare, textRecord(field, filterText(*ops, current_)));
      }
      continue;
    }
    if (name == "clip-path") {
      if (auto shape = clipPathValue(value, lengths_, result.dependencies.bits)) {
        if (shape->empty()) records.erase(Group::Rare, PEACH_FIELD_clipPath);
        else records.set(Group::Rare, textRecord(PEACH_FIELD_clipPath, *shape));
      }
      continue;
    }
    if (name == "transform-origin") {
      if (auto origin = transformValue(name, value, lengths_, result.dependencies.bits, inlineNumber)) {
        if (origin->empty()) records.erase(Group::Rare, PEACH_FIELD_transformOrigin);
        else records.set(Group::Rare, *origin);
      }
      continue;
    }
    if (name == "transform" || name == "translate" || name == "rotate" || name == "scale") {
      const size_t index = name == "translate" ? 0 : name == "rotate" ? 1 : name == "scale" ? 2 : 3;
      if (auto resolved = transformValue(name, value, lengths_, result.dependencies.bits, inlineNumber))
        result.transforms[index] = std::make_shared<const Records>(std::move(*resolved));
      continue;
    }
    if (name == "background" || name == "background-image") {
      if (!paint_) paint_.emplace();
      const bool shorthand = name == "background";
      if (auto bg = applyBackgroundImage(*paint_, shorthand, value, lengths_,
                                         result.dependencies.bits, current_, dark_)) {
        if (bg->color)
          records.set(Group::Paint, PEACH_FIELD_backgroundColor, PEACH_STYLE_NUMBER,
                      (*bg->color)[0], (*bg->color)[1], (*bg->color)[2], (*bg->color)[3]);
        records.set(Group::Paint, bg->records);
      }
      continue;
    }
    if (name.starts_with("background-") && name != "background-color") {
      if (!paint_) paint_.emplace();
      applyBackgroundLonghand(*paint_, name, value, nullptr, lengths_, result.dependencies.bits);
      continue;
    }
    if (name == "text-decoration") {
      textDecoration(value);
      continue;
    }
    const Property* property = rnProperty(name);
    if (!property) property = cssProperty(name);
    if (property && property->kind == PropertyKind::StrokeWidth) {
      std::optional<double> points;
      if (word(value, "thin")) points = 1;
      else if (word(value, "medium")) points = 3;
      else if (word(value, "thick")) points = 5;
      else points = pointValue(value, lengths_, result.dependencies.bits, inlineNumber);
      if (points && *points >= 0)
        records.set(property->group, property->field, PEACH_STYLE_NUMBER, *points);
      continue;
    }
    if (property && property->kind == PropertyKind::Radius) {
      const auto terms = valueTerms(value);
      if (name == "border-radius" && terms.size() > 1) {
        radius(*property, value, inlineNumber, decl.changed);
      } else if (!terms.empty() && terms.size() <= 2) {
        if (auto resolved = cornerRadius(property->field, terms[0],
                                         terms.size() == 2 ? terms[1] : ValueView{},
                                         lengths_, result.dependencies.bits, inlineNumber))
          records.set(Group::Paint, std::span(&*resolved, 1));
      }
      continue;
    }
    if (const auto* shorthand = shorthandFor(name)) {
      const auto terms = valueTerms(value);
      if (terms.size() > 1 && terms.size() <= shorthand->count) {
        const ValueView expanded[]{terms[0], terms.size() > 1 ? terms[1] : terms[0],
          terms.size() > 2 ? terms[2] : terms[0],
          terms.size() > 3 ? terms[3] : terms.size() > 1 ? terms[1] : terms[0]};
        std::array<Records, 4> parsed;
        bool ok = true;
        for (size_t i = 0; i < shorthand->count; ++i) {
          auto record = parse(physicalProperty(shorthand->parts[i], false), expanded[i], inlineNumber);
          if (!record) { ok = false; break; }
          parsed[i] = std::move(*record);
        }
        if (ok) {
          for (size_t i = 0; i < shorthand->count; ++i) {
            if (decl.rolledBack & (1u << i)) continue;
            if (!parsed[i].empty()) records.set(Group::Box, std::move(parsed[i]));
            else records.erase(Group::Box, cssProperty(physicalProperty(shorthand->parts[i], false))->field);
          }
        }
        continue;
      }
    }
    if (!property) continue;
    const auto& specified = parse_(*property, value, inlineNumber);
    if (auto resolved = resolveProperty(*property, specified, lengths_, result.dependencies.bits, current_, dark_)) {
      if (resolved->size() == 1 && resolved->front().unit == PEACH_STYLE_UNSET)
        records.erase(property->group, property->field);
      else
        records.set(property->group, *resolved);
    }
  }

  if (paint_) {
    for (auto& record : backgroundRecords(*paint_)) records.set(Group::Paint, record);
    result.paint = std::make_shared<const ComputedPaint>(std::move(*paint_));
  }
  const auto transforms = combinedTransforms(result);
  if (!transforms.empty()) records.set(Group::Rare, transforms);
}

// presentation attributes take var() like authored declarations
bool Compute::attributeTokens(std::string_view name, ValueTokens& tokens) {
  std::optional<std::string_view> text;
  SharedValue raw;
  if (inputs_.functions.attributeText) {
    text = inputs_.functions.attributeText(name);
    if (!text) return false;
  } else {
    const ValueToken key{Kind::Ident, std::string(name)};
    raw = inputs_.functions.attribute(std::span(&key, 1));
    if (!raw || raw->empty()) return false;
    text = raw->front().text;
  }
  if (!tokenizeValue(*text, tokens)) return false;
  if (lookup_ && hasValueSubstitution(tokens)) {
    auto value = substituteValue(tokens, *lookup_, inputs_.functions, inputs_.query, inputs_.registration,
                                 result.dependencies);
    if (!value) return false;
    tokens = std::move(*value);
  }
  return true;
}

void Compute::svgStyle(const std::vector<ResolvedDeclaration>& declarations) {
  static const SvgPaint defaults{};
  const auto& inherited = parent_ && parent_->svgPaint ? *parent_->svgPaint : defaults;
  auto storage = std::make_shared<SvgPaint>(inherited);
  auto& paint = *storage;
  const auto resolveInherited = [&](std::optional<PaintColorValue>& color) {
    if (color && !color->currentColorExpression.empty())
      color->color = resolveColor(color->currentColorExpression, current_, dark_, result.dependencies.bits)
          .value_or(current_);
  };
  resolveInherited(paint.fill);
  resolveInherited(paint.stroke);
  paint.alphaMask.reset();
  paint.geometry = {};
  paint.specified = 0;
  paint.color = current_;
  paint.dark = dark_;
  paint.stopColor = black;
  paint.stopOpacity = 1;
  const auto length = [&](ValueView term, bool numeric) -> std::optional<LengthPair> {
    if (const auto points = pointValue(term, lengths_, result.dependencies.bits, numeric))
      return LengthPair{*points};
    return lengthPair(term, lengths_, result.dependencies.bits);
  };
  const auto apply = [&](std::string_view name, ValueView source, bool attribute, bool numeric) {
    auto matched = std::ranges::find(svgGeometry, name);
    if (matched != svgGeometry.end() && (attribute || matched < svgGeometry.begin() + SvgPaint::X1)) {
      auto& size = paint.geometry[matched - svgGeometry.begin()];
      const auto value = trimValue(source);
      if (word(value, "inherit")) size = inherited.geometry[matched - svgGeometry.begin()];
      else if (word(value, "initial") || word(value, "unset") ||
               ((name == "width" || name == "height" || name == "rx" || name == "ry") && word(value, "auto")))
        size.reset();
      else if (auto parsed = length(value, attribute || numeric)) {
        if ((name == "width" || name == "height" || name == "r" || name == "rx" || name == "ry" || name == "fr") &&
            (parsed->points < 0 || (parsed->points == 0 && parsed->percent < 0))) return false;
        size = *parsed;
      } else return false;
      return true;
    }
    const auto value = trimValue(source);
    const bool initial = word(value, "initial");
    const bool inherit = word(value, "inherit") || word(value, "unset");
    if (name == "visibility") {
      if (inherit) paint.hidden = inherited.hidden;
      else if (initial || word(value, "visible")) paint.hidden = false;
      else if (word(value, "hidden") || word(value, "collapse")) paint.hidden = true;
      else return false;
    } else if (name == "fill-rule" || name == "clip-rule") {
      auto& evenOdd = name == "fill-rule" ? paint.evenOddFill : paint.evenOddClip;
      if (inherit) evenOdd = name == "fill-rule" ? inherited.evenOddFill : inherited.evenOddClip;
      else if (initial || word(value, "nonzero")) evenOdd = false;
      else if (word(value, "evenodd")) evenOdd = true;
      else return false;
    } else if (name == "stop-color") {
      if (word(value, "inherit")) paint.stopColor = inherited.stopColor;
      else if (initial || word(value, "unset")) paint.stopColor = black;
      else if (auto color = resolveColor(value, current_, dark_, result.dependencies.bits)) paint.stopColor = *color;
      else return false;
    } else if (name == "stroke-linecap" || name == "stroke-linejoin") {
      const bool cap = name == "stroke-linecap";
      constexpr std::array<std::string_view, 3> caps{"butt", "round", "square"}, joins{"miter", "round", "bevel"};
      const auto& choices = cap ? caps : joins;
      auto& setting = cap ? paint.lineCap : paint.lineJoin;
      if (inherit) setting = cap ? inherited.lineCap : inherited.lineJoin;
      else if (initial) setting = 0;
      else {
        const auto option = std::ranges::find_if(choices, [&](auto keyword) { return word(value, keyword); });
        if (option == choices.end()) return false;
        setting = option - choices.begin();
      }
    } else if (name == "stroke-miterlimit") {
      if (inherit) paint.miterLimit = inherited.miterLimit;
      else if (initial) paint.miterLimit = 4;
      else if (auto math = parseMath(value)) {
        const auto n = evaluateMath(*math, lengths_, result.dependencies.bits);
        if (!n || n->kind != Unit::Number || n->value < 1) return false;
        paint.miterLimit = n->value;
      } else return false;
    } else if (name == "mask-type") {
      if (word(value, "inherit")) paint.alphaMask = inherited.alphaMask;
      else if (auto alpha = maskAlpha(value)) paint.alphaMask = *alpha;
      else return false;
    } else if (name == "fill" || name == "stroke") {
      auto& color = name == "fill" ? paint.fill : paint.stroke;
      auto& resource = name == "fill" ? paint.fillResource : paint.strokeResource;
      if (inherit) {
        color = name == "fill" ? inherited.fill : inherited.stroke;
        resolveInherited(color);
        resource = name == "fill" ? inherited.fillResource : inherited.strokeResource;
      } else {
        auto fallback = value;
        std::string fragment;
        if (!value.empty() && (value.front().kind == Kind::Url ||
                               (value.front().kind == Kind::Function && cssEqual(value.front().text, "url")))) {
          size_t end = 1;
          if (value.front().kind == Kind::Function) {
            while (end < value.size() && value[end].kind != Kind::CloseParen) ++end;
            if (end == value.size()) return false;
            ++end;
          }
          auto url = clipPathValue(value.first(end), lengths_, result.dependencies.bits);
          if (!url || !url->starts_with('#')) return false;
          fragment = std::move(*url);
          fallback = trimValue(value.subspan(end));
        }
        if (word(fallback, "none") || initial || (!fragment.empty() && fallback.empty()))
          color = PaintColorValue{initial && name == "fill" ? black : Color{}, {}};
        else if (auto parsed = resolveColor(fallback, current_, dark_, result.dependencies.bits))
          color = paintColorValue(*parsed, fallback);
        else return false;
        resource = std::move(fragment);
      }
    } else if (name == "stroke-dasharray" || name == "stroke-dashoffset") {
      const bool offset = name == "stroke-dashoffset";
      if (offset) {
        if (inherit) paint.dashOffset = inherited.dashOffset;
        else if (initial) paint.dashOffset = LengthPair{};
        else if (const auto parsed = length(value, true)) paint.dashOffset = *parsed;
        else return false;
      } else if (inherit) paint.dashes = inherited.dashes;
      else if (initial || word(value, "none")) paint.dashes.emplace();
      else {
        std::vector<LengthPair> dashes;
        auto remaining = value;
        for (;;) {
          const size_t comma = valueSeparator(remaining, Kind::Comma);
          const auto terms = valueTerms(remaining.first(comma));
          if (terms.empty()) return false;
          for (const auto term : terms) {
            const auto parsed = length(term, true);
            if (!parsed || parsed->points < 0 || parsed->percent < 0) return false;
            dashes.push_back(*parsed);
          }
          if (comma == remaining.size()) break;
          remaining = remaining.subspan(comma + 1);
        }
        paint.dashes = std::move(dashes);
      }
    } else if (name == "stroke-width" || name == "fill-opacity" || name == "stroke-opacity" || name == "stop-opacity") {
      if (name == "stroke-width") {
        if (inherit) paint.strokeWidth = inherited.strokeWidth;
        else if (initial) paint.strokeWidth = LengthPair{1, 0, false};
        else if (auto parsed = pointValue(value, lengths_, result.dependencies.bits, true); parsed && *parsed >= 0)
          paint.strokeWidth = LengthPair{*parsed, 0, false};
        else if (auto parsed = lengthPair(value, lengths_, result.dependencies.bits); parsed && parsed->percent >= 0)
          paint.strokeWidth = *parsed;
        else return false;
      } else {
        const bool stop = name == "stop-opacity";
        const bool fill = name == "fill-opacity";
        auto opacity = fill ? paint.fillOpacity : paint.strokeOpacity;
        if (word(value, "inherit") || (!stop && word(value, "unset")))
          opacity = stop ? std::optional{inherited.stopOpacity} : fill ? inherited.fillOpacity : inherited.strokeOpacity;
        else if (initial || word(value, "unset")) opacity = 1;
        else if (auto math = parseMath(value)) {
          if (auto n = evaluateMath(*math, lengths_, result.dependencies.bits)) {
            if (n->kind == Unit::Number) opacity = std::clamp(n->value, 0.0, 1.0);
            else if (n->kind == Unit::Percent) opacity = std::clamp(n->value / 100, 0.0, 1.0);
            else return false;
          } else return false;
        } else return false;
        if (stop) paint.stopOpacity = *opacity;
        else if (fill) paint.fillOpacity = opacity;
        else paint.strokeOpacity = opacity;
      }
    } else return false;
    return true;
  };
  const auto applyPaint = [&](std::string_view name, ValueView value, bool attribute, bool numeric) {
    if (!apply(name, value, attribute, numeric)) return false;
    constexpr std::array<std::string_view, SvgPaint::InheritedCount> names{
      "fill", "stroke", "stroke-width", "stroke-dasharray", "stroke-dashoffset", "fill-opacity", "stroke-opacity",
      "stroke-linecap", "stroke-linejoin", "stroke-miterlimit", "fill-rule", "clip-rule", "visibility"};
    const auto entry = std::ranges::find(names, name);
    if (entry != names.end()) {
      const uint16_t bit = 1u << (entry - names.begin());
      if (word(value, "inherit") || word(value, "unset")) paint.specified &= ~bit;
      else paint.specified |= bit;
    }
    return true;
  };
  if (hints_.svgPresentationMask && (inputs_.functions.attributeText || inputs_.functions.attribute)) {
    ValueTokens tokens;
    constexpr uint64_t paintMask = (uint64_t(1) << kSvgBoxBase) - 1;
    constexpr uint64_t boxMask = ((uint64_t(1) << std::size(svgBoxAttributes)) - 1) << kSvgBoxBase;
    for (uint64_t bits = hints_.svgPresentationMask & paintMask; bits; bits &= bits - 1) {
      const size_t bit = std::countr_zero(bits);
      const auto name = bit < kSvgPaintBase ? svgGeometry[bit] : svgPaintAttributes[bit - kSvgPaintBase];
      if (attributeTokens(name, tokens)) applyPaint(name, tokens, true, true);
    }
    for (uint64_t bits = hints_.svgPresentationMask & boxMask; bits; bits &= bits - 1) {
      const auto name = svgBoxAttributes[std::countr_zero(bits) - kSvgBoxBase];
      if (attributeTokens(name, tokens)) {
        const AuthoredValue authored{std::string(name), std::move(tokens), false};
        declaration({&authored, std::nullopt, false});
      }
    }
    if (hints_.tag == "svg" && (hints_.svgPresentationMask & (uint64_t(1) << kSvgTransformBit)))
      if (attributeTokens("transform", tokens))
        if (auto value = svgTransformAttribute(tokens))
          result.transforms.back() = std::make_shared<const Records>(std::move(*value));
    if (hints_.svgPresentationMask & (uint64_t(1) << kSvgTransformOriginBit)) {
      if (attributeTokens("transform-origin", tokens)) {
        for (auto& part : tokens) if (part.kind == Kind::Number) {
          part.kind = Kind::Dimension;
          part.text = "px";
        }
        if (auto value = transformValue("transform-origin", tokens, lengths_, result.dependencies.bits, false);
            value && !value->empty())
          records.set(Group::Rare, *value);
      }
    }
  }
  for (const auto& declaration : declarations) {
    const std::string_view name = declaration.authored->name;
    const auto value = declaration.value();
    const bool numeric = declaration.authored->inlineNumber;
    if (applyPaint(name, value, false, numeric)) accepted_ = true;
    else if (declaration.changed) {
      const ValueToken unset{Kind::Ident, "unset"};
      applyPaint(name, std::span(&unset, 1), false, numeric);
    }
  }
  result.svgPaint = std::move(storage);
}

double Compute::normalLineHeight() const {
  if (inputs_.normalLineHeight) {
    const auto* font = records.get(Group::Inherited, PEACH_FIELD_fontFamily);
    const auto family = font ? peach_style_store::styleText(*font) : std::string_view(kInitialFontFamily);
    const auto weight = firstValue(records.get(Group::Inherited, PEACH_FIELD_fontWeight), 400);
    const bool italic = firstValue(records.get(Group::Inherited, PEACH_FIELD_fontStyle)) != 0;
    if (auto line = inputs_.normalLineHeight(family, text_.fontSize, weight, italic)) return *line;
  }
  return text_.fontSize * 1.2;
}

void Compute::textStyle(const std::vector<ResolvedDeclaration>& declarations) {
  const auto tag = hints_.tag;
  const auto* inheritedGroup = parent_ ? parent_->inheritedGroupPtr().get() : nullptr;
  if (inheritedGroup) {
    text_ = *inheritedGroup->text;
    records.inherit(*inheritedGroup);
  } else {
    records.set(Group::Inherited, textRecord(PEACH_FIELD_fontFamily, kInitialFontFamily));
  }
  const double inheritedFont = text_.fontSize;
  const bool inheritedPlatformFont = text_.fontUsesPlatform;
  const auto inheritedSchemes = text_.schemes;
  const auto inheritedAdjustment = text_.sizeAdjustment;
  lengths_.fontSize = inheritedFont;
  if (hints_.marker) setKeyword("white-space", "pre");
  if (hints_.placeholder) {
    text_.pointerNone = true;
    setKeyword("white-space", hints_.placeholderMultiline ? "pre-wrap" : "pre");
    constexpr double gray = 117.0 / 255;
    records.set(Group::Inherited, PEACH_FIELD_color, PEACH_STYLE_NUMBER, gray, gray, gray, 1);
    result.declaresColor = true;
  }
  if (!cleared_ && (tag == "ol" || tag == "ul" || tag == "menu"))
    setKeyword("list-style-type", tag == "ol" ? "decimal" : "disc");
  lengths_.lineHeight = text_.lineHeight;
  if (tag == "html") {
    lengths_.rootFontSize = 16;
    if (inputs_.normalLineHeight) {
      result.dependencies.bits |= FontMetrics;
      lengths_.rootLineHeight = inputs_.normalLineHeight(kInitialFontFamily, 16, 400, false).value_or(19.2);
    } else {
      lengths_.rootLineHeight = 19.2;
    }
  }
  enum FontUnit { Ch = 1, Ex = 2 };
  unsigned units = 0, inheritedUnits = 0;
  for (const auto& declaration : declarations) {
    if (declaration.pre && declaration.pre->hasConstant) continue;
    unsigned used = 0;
    for (const auto& token : declaration.value()) {
      if (token.kind != Kind::Dimension) continue;
      if (cssEqual(token.text, "ch")) used |= Ch;
      if (cssEqual(token.text, "ex")) used |= Ex;
    }
    if (!used) continue;
    units |= used;
    const std::string_view name = declaration.authored->name;
    if (name == "font-size" || name == "font") inheritedUnits |= used;
  }
  const auto measureFontUnits = [&](unsigned used, double size) {
    if (!used) return;
    const auto* font = records.get(Group::Inherited, PEACH_FIELD_fontFamily);
    const auto family = font ? peach_style_store::styleText(*font) : std::string_view(kInitialFontFamily);
    const auto weight = firstValue(records.get(Group::Inherited, PEACH_FIELD_fontWeight), 400);
    const bool italic = firstValue(records.get(Group::Inherited, PEACH_FIELD_fontStyle)) != 0;
    if ((used & Ch) && inputs_.zeroAdvance) lengths_.zeroAdvance = inputs_.zeroAdvance(family, size, weight, italic);
    if ((used & Ex) && inputs_.xHeight) lengths_.xHeight = inputs_.xHeight(family, size, weight, italic);
  };
  measureFontUnits(inheritedUnits, inheritedFont);
  if (tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6') {
    heading_ = tag[1] - '1';
    text_.fontSize *= headingScale[heading_];
  }
  if (heading_ >= 0 || tag == "b" || tag == "strong" || tag == "th")
    records.set(Group::Inherited, PEACH_FIELD_fontWeight, PEACH_STYLE_NUMBER, 700);
  if (tag == "em" || tag == "i") setKeyword("font-style", "italic");
  if (tag == "th" || tag == "caption") setKeyword("text-align", "center");
  if (!inputType_.empty() &&
      std::ranges::find(textInputTypes, inputType_) != std::end(textInputTypes))
    records.set(Group::Inherited, PEACH_FIELD_textAlignVertical, PEACH_STYLE_NUMBER,
                PEACH_ENUM_textAlignVertical_center);
  if (cssEqual(hints_.direction, "rtl") || cssEqual(hints_.direction, "ltr")) text_.rtl = cssEqual(hints_.direction, "rtl");
  if (hints_.link) {
    records.set(Group::Inherited, PEACH_FIELD_color, PEACH_STYLE_NUMBER, 0, 0, 238.0 / 255, 1);
    setKeyword("text-decoration-line", "underline");
    result.declaresColor = true;
  }
  if (tag == "table") {
    text_.borderCollapse = PEACH_ENUM_borderCollapse_separate;
    text_.borderSpacing = std::array{2.0, 2.0};
  }
  if (tag == "thead" || tag == "tbody" || tag == "tfoot") text_.tableAlign = "middle";

  const auto parentWeight = fieldRecord(parent_, Group::Inherited, PEACH_FIELD_fontWeight);
  const double inheritedWeight = parentWeight.empty() ? 400 : parentWeight.front().value[0];
  struct ShorthandText {
    ValueView lineHeight;
    unsigned variant = 0;
  };
  std::vector<std::optional<ShorthandText>> shorthandText;
  for (const auto& decl : declarations) {
    if (decl.pre && decl.pre->hasConstant) continue;
    const std::string_view name = decl.authored->name;
    const auto value = decl.value();
    if (name == "direction") {
      if (auto direction = specifiedDirection(value, parent_ && parent_->text().rtl, decl.changed)) {
        text_.rtl = *direction;
        directionSpecified_ = true;
        accepted_ = true;
      }
    } else if (name == "color-scheme") {
      if (word(value, "normal") || word(value, "initial")) {
        text_.schemes = 8;
        accepted_ = true;
      } else if (word(value, "inherit") || word(value, "unset") || (decl.changed && !decl.substituted)) {
        text_.schemes = inheritedSchemes;
        accepted_ = true;
      } else {
        auto parts = valueTerms(value);
        uint8_t schemes = 0;
        bool valid = !parts.empty();
        for (const auto term : parts) {
          if (word(term, "only")) continue;
          const uint8_t bit = word(term, "light") ? 1 : word(term, "dark") ? 2 : 0;
          if (!bit) valid = false;
          if (!schemes && bit == 2) schemes |= 4;
          schemes |= bit;
        }
        if (valid && (schemes & 3)) {
          text_.schemes = schemes;
          accepted_ = true;
        }
      }
    } else if (name == "font") {
      const bool inherit = word(value, "inherit") || word(value, "unset");
      if (inherit || word(value, "initial")) {
        accepted_ = true;
        text_.fontSize = inherit ? inheritedFont : 16;
        text_.fontUsesPlatform = inherit && inheritedPlatformFont;
        records.set(Group::Inherited, textRecord(PEACH_FIELD_fontFamily, kInitialFontFamily));
        records.erase(Group::Inherited, PEACH_FIELD_fontStyle);
        records.erase(Group::Inherited, PEACH_FIELD_fontWeight);
        if (inherit && parent_) {
          for (const auto property : {"font-family", "font-style", "font-weight"})
            fromParent(*cssProperty(property));
        }
        shorthandText.emplace_back(ShorthandText{value});
      } else if (auto font = platformFont(value, inputs_.query, result.dependencies.bits);
                 font || (font = fontShorthand(value, lengths_, result.dependencies.bits, inheritedWeight))) {
        accepted_ = true;
        text_.fontSize = font->size;
        text_.fontUsesPlatform = font->sizeValue.empty() ||
            fontUsesPlatform(font->sizeValue, inheritedPlatformFont,
                             tag == "html" ? false : inputs_.query.rootFontUsesPlatform);
        set("font-family", font->family);
        records.erase(Group::Inherited, PEACH_FIELD_fontStyle);
        records.erase(Group::Inherited, PEACH_FIELD_fontWeight);
        if (!font->style.empty()) setKeyword("font-style", "italic");
        if (font->weight) records.set(Group::Inherited, PEACH_FIELD_fontWeight, PEACH_STYLE_NUMBER, *font->weight);
        shorthandText.emplace_back(ShorthandText{font->lineHeight, font->variant});
      } else shorthandText.emplace_back(std::nullopt);
    } else if (name == "font-size") {
      const auto font = fontSize(value, lengths_, result.dependencies.bits, decl.authored->inlineNumber);
      if (word(value, "inherit") || word(value, "unset")) {
        accepted_ = true;
        text_.fontSize = inheritedFont;
        text_.fontUsesPlatform = inheritedPlatformFont;
      } else if (word(value, "initial")) {
        accepted_ = true;
        text_.fontSize = 16;
        text_.fontUsesPlatform = false;
      } else if (font && *font >= 0 && *font <= 256) {
        accepted_ = true;
        text_.fontSize = *font;
        text_.fontUsesPlatform = fontUsesPlatform(
            value, inheritedPlatformFont, tag == "html" ? false : inputs_.query.rootFontUsesPlatform);
      }
    } else if (name == "text-size-adjust") {
      using Adjustment = ComputedText::SizeAdjustment;
      if (word(value, "auto") || word(value, "initial")) {
        text_.sizeAdjustment = {};
        accepted_ = true;
      } else if (word(value, "inherit") || word(value, "unset") || (decl.changed && !decl.substituted)) {
        text_.sizeAdjustment = inheritedAdjustment;
        accepted_ = true;
      } else if (word(value, "none")) {
        text_.sizeAdjustment = {Adjustment::None};
        accepted_ = true;
      } else if (value.size() == 1 && value.front().kind == Kind::Percentage && value.front().number >= 0) {
        text_.sizeAdjustment = {Adjustment::Percentage, value.front().number / 100};
        accepted_ = true;
      }
    } else if (name == "font-weight") {
      if (word(value, "inherit") || word(value, "unset"))
        records.set(Group::Inherited, PEACH_FIELD_fontWeight, PEACH_STYLE_NUMBER, inheritedWeight);
      else if (word(value, "initial"))
        records.erase(Group::Inherited, PEACH_FIELD_fontWeight);
      else if (const auto weight = fontWeight(value, inheritedWeight)) {
        accepted_ = true;
        records.set(Group::Inherited, PEACH_FIELD_fontWeight, PEACH_STYLE_NUMBER, *weight);
      }
    } else if (name == "font-style" && word(value, "oblique")) {
      accepted_ = true;
      setKeyword("font-style", "italic");
    } else if (name == "font-family" || name == "font-style") {
      if (decl.changed && !decl.substituted) continue;
      if (word(value, "inherit") || word(value, "unset")) fromParent(*cssProperty(name));
      else if (!word(value, "initial")) {
        accepted_ |= set(name, value, decl.authored->inlineNumber);
        continue;
      } else if (name == "font-style") records.erase(Group::Inherited, PEACH_FIELD_fontStyle);
      else records.set(Group::Inherited, textRecord(PEACH_FIELD_fontFamily, kInitialFontFamily));
      accepted_ = true;
    }
  }
  const bool followsPreference = text_.followsColorSchemePreference();
  if (followsPreference) result.dependencies.bits |= ColorScheme;
  dark_ = followsPreference ? inputs_.dark : (text_.schemes & 4) != 0;
  text_.nativeDark = text_.schemes ? std::optional(dark_) : std::nullopt;

  lengths_.fontSize = text_.fontSize;
  if (tag == "html") lengths_.rootFontSize = text_.fontSize;
  result.rootFontSize = lengths_.rootFontSize;
  result.rootFontUsesPlatform = tag == "html" ? text_.fontUsesPlatform : inputs_.query.rootFontUsesPlatform;
  const auto initialColor = [&] {
    static const ValueToken canvasText{Kind::Ident, "CanvasText"};
    return *resolveColor(std::span(&canvasText, 1), black, dark_, result.dependencies.bits);
  };
  const auto inherited = fieldRecord(parent_, Group::Inherited, PEACH_FIELD_color);
  const Color inheritedColor = inherited.empty() ? (!parent_ && dark_ ? initialColor() : black) :
    Color{inherited.front().value[0], inherited.front().value[1], inherited.front().value[2], inherited.front().value[3]};
  current_ = inheritedColor;
  if (const auto* color = records.get(Group::Inherited, PEACH_FIELD_color))
    current_ = {color->value[0], color->value[1], color->value[2], color->value[3]};
  else if (!parent_ && dark_)
    records.set(Group::Inherited, PEACH_FIELD_color, PEACH_STYLE_NUMBER,
                current_[0], current_[1], current_[2], current_[3]);
  measureFontUnits(units, text_.fontSize);
  if (text_.lineHeightRatio)
    lengths_.lineHeight = *text_.lineHeightRatio * text_.fontSize;

  auto shorthand = shorthandText.begin();
  const auto setVariant = [&](unsigned bits, unsigned mask) {
    const auto previous = firstValue(records.get(Group::Inherited, PEACH_FIELD_fontVariant));
    const auto next = (static_cast<unsigned>(previous) & ~mask) | bits;
    if (next) records.set(Group::Inherited, PEACH_FIELD_fontVariant, PEACH_STYLE_NUMBER, next);
    else records.erase(Group::Inherited, PEACH_FIELD_fontVariant);
  };
  const auto inheritedVariant = fieldRecord(parent_, Group::Inherited, PEACH_FIELD_fontVariant);
  const unsigned parentVariant = inheritedVariant.empty() ? 0 : inheritedVariant.front().value[0];
  std::vector<const ResolvedDeclaration*> textFills;
  for (const auto& decl : declarations) {
    if (decl.pre && decl.pre->hasConstant) continue;
    std::string_view name = decl.authored->name;
    auto value = decl.value();
    if (name == "font") {
      const auto& font = *shorthand++;
      if (!font) continue;
      const auto height = font->lineHeight;
      if ((word(height, "inherit") || word(height, "unset")) && parent_) {
        setVariant(parentVariant, ~0u);
        fromParent(*cssProperty("font-variation-settings"));
        text_.lineHeightRatio = parent_->text().lineHeightRatio;
        lengths_.lineHeight = text_.lineHeightRatio ? std::optional(*text_.lineHeightRatio * text_.fontSize)
                                                    : parent_->text().lineHeight;
        continue;
      }
      setVariant(font->variant, ~0u);
      records.erase(Group::Inherited, PEACH_FIELD_fontVariationSettings);
      name = "line-height";
      value = word(height, "initial") || word(height, "inherit") || word(height, "unset")
          ? ValueView{} : height;
    }
    if (name == "-webkit-text-fill-color") {
      textFills.push_back(&decl);
      continue;
    }
    if (name == "list-style") {
      accepted_ |= listStyle(value);
      continue;
    }
    if (decl.changed && !decl.substituted && name != "color") continue;
    if (name == "font-size" || name == "font-family" || name == "font-style" || name == "font-weight" ||
        name == "direction" || name == "color-scheme" || name == "text-size-adjust") continue;
    if (name == "visibility" || name == "word-break" || name == "overflow-wrap") {
      if (word(value, "inherit") || word(value, "unset")) fromParent(*cssProperty(name));
      else if (word(value, "initial")) setKeyword(name, name == "visibility" ? "visible" : "normal");
      else if (!set(name, value)) continue;
      accepted_ = true;
      continue;
    }
    if (name == "white-space") {
      if (word(value, "inherit") || word(value, "unset")) fromParent(*cssProperty(name));
      else if (word(value, "initial")) setKeyword(name, "normal");
      else if (!set(name, value)) continue;
      accepted_ = true;
      continue;
    }
    if (name == "text-wrap" || name == "text-wrap-style" || name == "text-wrap-mode") {
      const auto& style = *cssProperty("text-wrap-style");
      const bool setsStyle = name != "text-wrap-mode";
      const bool setsMode = name != style.name;
      const bool inherit = word(value, "inherit") || word(value, "unset");
      const bool initial = word(value, "initial");
      static constexpr unsigned spaces[][2] = {
        {PEACH_ENUM_whiteSpace_normal, PEACH_ENUM_whiteSpace_nowrap},
        {PEACH_ENUM_whiteSpace_pre_wrap, PEACH_ENUM_whiteSpace_pre},
        {PEACH_ENUM_whiteSpace_pre_line, PEACH_ENUM_whiteSpace_preserve_breaks_nowrap},
        {PEACH_ENUM_whiteSpace_break_spaces, PEACH_ENUM_whiteSpace_break_spaces_nowrap},
      };
      std::optional<bool> nowrap;
      std::optional<unsigned> wrapStyle;
      if (inherit || initial) {
        const auto parentSpace = fieldRecord(parent_, Group::Inherited, PEACH_FIELD_whiteSpace);
        const auto space = inherit && !parentSpace.empty() ? parentSpace.front().value[0] : 0;
        nowrap = std::ranges::any_of(spaces, [&](const auto& pair) { return pair[1] == space; });
      } else {
        bool valid = !value.empty();
        for (const auto term : valueTerms(value)) {
          const auto keyword = ident(term);
          if (setsMode && !nowrap && (cssEqual(keyword, "wrap") || cssEqual(keyword, "nowrap")))
            nowrap = cssEqual(keyword, "nowrap");
          else if (setsStyle && !wrapStyle)
            valid &= (wrapStyle = propertyOrdinal(style, keyword)).has_value();
          else valid = false;
        }
        if (!valid || (!nowrap && !wrapStyle)) continue;
      }
      if (setsStyle) {
        if (inherit) fromParent(style);
        else records.set(Group::Inherited, style.field, PEACH_STYLE_NUMBER, wrapStyle.value_or(0));
      }
      if (setsMode) {
        const auto space = firstValue(records.get(Group::Inherited, PEACH_FIELD_whiteSpace));
        for (const auto& pair : spaces) {
          if (space != pair[0] && space != pair[1]) continue;
          records.set(Group::Inherited, PEACH_FIELD_whiteSpace, PEACH_STYLE_NUMBER, pair[nowrap.value_or(false)]);
          break;
        }
      }
      accepted_ = true;
      continue;
    }
    // safari alone knows -webkit-hyphens, and tailwind asks for it to find one without @property
    if (name == "hyphens") {
      if (word(value, "inherit") || word(value, "unset")) fromParent(*cssProperty("hyphens"));
      else if (word(value, "initial")) setKeyword("hyphens", "manual");
      else accepted_ |= set("hyphens", value);
      continue;
    }
    if (name == "text-shadow") {
      if (word(value, "none") || word(value, "initial")) {
        accepted_ = true;
        text_.specifiesShadow = true;
        text_.shadow.reset();
      } else if (word(value, "inherit") || word(value, "unset")) {
        accepted_ = true;
        text_.specifiesShadow = parent_ && parent_->text().specifiesShadow;
        text_.shadow = parent_ ? parent_->text().shadow : std::nullopt;
      } else if (auto shadow = parseShadow(value, lengths_, result.dependencies.bits, inheritedColor, dark_, false)) {
        accepted_ = true;
        text_.specifiesShadow = true;
        text_.shadow = *shadow;
      }
      continue;
    }
    if (name == "font-variant" || name == "font-variant-caps" || name == "font-variant-numeric") {
      const unsigned mask = name == "font-variant" ? ~0u
          : name == "font-variant-caps" ? smallCapsBit : numericVariantBits;
      if (word(value, "inherit") || word(value, "unset")) {
        accepted_ = true;
        setVariant(parentVariant & mask, mask);
      } else if (word(value, "normal") || word(value, "initial")) {
        accepted_ = true;
        setVariant(0, mask);
      } else {
        struct Variant { std::string_view keyword; unsigned bit, group; };
        constexpr Variant variants[]{
          {"small-caps", smallCapsBit, smallCapsBit},
          {"oldstyle-nums", 1u << 2, (1u << 2) | (1u << 3)},
          {"lining-nums", 1u << 3, (1u << 2) | (1u << 3)},
          {"tabular-nums", 1u << 4, (1u << 4) | (1u << 5)},
          {"proportional-nums", 1u << 5, (1u << 4) | (1u << 5)},
          {"ordinal", 1u << 26, 1u << 26}, {"slashed-zero", 1u << 27, 1u << 27},
          {"diagonal-fractions", 1u << 28, (1u << 28) | (1u << 29)},
          {"stacked-fractions", 1u << 29, (1u << 28) | (1u << 29)},
        };
        unsigned bits = 0;
        for (auto part : valueTerms(value)) {
          const auto match = std::find_if(std::begin(variants), std::end(variants),
            [part](const Variant& item) { return word(part, item.keyword); });
          if (match == std::end(variants) || !(mask & match->bit) || (bits & match->group)) {
            bits = 0;
            break;
          }
          bits |= match->bit;
        }
        if (bits) {
          accepted_ = true;
          setVariant(bits, mask);
        }
      }
      continue;
    }
    if (name == "caret-color" || name == "accent-color") {
      auto& color = name == "caret-color" ? text_.caret : text_.accent;
      if (word(value, "auto") || word(value, "initial")) {
        accepted_ = true;
        color.reset();
      }
      else if (word(value, "inherit") || word(value, "unset"))
        color = parent_ ? (name == "caret-color" ? parent_->text().caret : parent_->text().accent) : std::nullopt;
      else if (auto resolved = resolveColor(value, inheritedColor, dark_, result.dependencies.bits)) {
        accepted_ = true;
        color = resolved;
      }
      continue;
    }
    const auto* property = (!decl.changed && decl.pre && !decl.pre->isLogical && name == decl.authored->name)
      ? decl.pre->property : cssProperty(name);
    if (!property || property->group != Group::Inherited) continue;
    if (name == "color") {
      const bool initial = word(value, "initial");
      // the system draws its button in its own scheme until the page names one
      const bool system = result.systemButton && !decl.position && !text_.schemes;
      if (system) result.dependencies.bits |= ColorScheme;
      const auto color = initial ? std::optional(initialColor())
          : resolveColor(value, inheritedColor, system ? inputs_.dark : dark_, result.dependencies.bits);
      if (color) {
        accepted_ = true;
        current_ = *color;
        result.declaresColor = !word(value, "currentcolor");
        records.set(Group::Inherited, PEACH_FIELD_color, PEACH_STYLE_NUMBER, (*color)[0], (*color)[1], (*color)[2], (*color)[3]);
      } else if (decl.changed || word(value, "inherit") || word(value, "unset")) {
        current_ = inheritedColor;
        result.declaresColor = false;
        records.set(Group::Inherited, PEACH_FIELD_color, PEACH_STYLE_NUMBER,
                    current_[0], current_[1], current_[2], current_[3]);
      }
      continue;
    }
    if (name == "border-spacing" || name == "border-collapse" || name == "caption-side") {
      const bool inherit = word(value, "inherit") || word(value, "unset");
      const bool initial = word(value, "initial");
      const ComputedText defaults;
      const auto& parentText = parent_ ? parent_->text() : defaults;
      if (name == "border-spacing") {
        if (inherit) text_.borderSpacing = parentText.borderSpacing;
        else if (initial) text_.borderSpacing.reset();
        else if (auto parsed = parse(name, value, decl.authored->inlineNumber)) {
          accepted_ = true;
          text_.borderSpacing = std::array{parsed->front().value[0], parsed->front().value[1]};
        }
      } else {
        auto& setting = name == "caption-side" ? text_.captionSide : text_.borderCollapse;
        if (inherit) setting = name == "caption-side" ? parentText.captionSide : parentText.borderCollapse;
        else if (initial) setting.reset();
        else if (auto parsed = parse(name, value)) {
          accepted_ = true;
          setting = parsed->front().value[0];
        }
      }
      continue;
    }
    if (name == "line-height") {
      if (word(value, "inherit") || word(value, "unset")) {
        const ComputedText defaults;
        const auto& inherited = parent_ ? parent_->text() : defaults;
        text_.lineHeightRatio = inherited.lineHeightRatio;
        lengths_.lineHeight = text_.lineHeightRatio ? std::optional(*text_.lineHeightRatio * text_.fontSize)
                                                    : inherited.lineHeight;
        accepted_ = true;
      } else if (value.empty() || word(value, "normal") || word(value, "initial")) {
        accepted_ = true;
        text_.lineHeightRatio.reset();
        lengths_.lineHeight.reset();
      } else if (auto resolved = parse(name, value, decl.authored->inlineNumber)) {
        accepted_ = true;
        text_.lineHeightRatio.reset();
        if (auto math = parseMath(value)) {
          if (auto quantity = evaluateMath(*math, lengths_, result.dependencies.bits);
              quantity && quantity->kind == Unit::Number) text_.lineHeightRatio = quantity->value;
        }
        lengths_.lineHeight = resolved->front().value[0];
      }
      continue;
    }
    if ((name == "letter-spacing" || name == "word-spacing") && word(value, "normal")) {
      accepted_ = true;
      records.erase(Group::Inherited, property->field);
    }
    else if (word(value, "inherit") || word(value, "unset")) {
      if (name == "text-align" || name == "text-align-last" || name == "text-underline-offset" ||
          name == "text-transform" || name == "border-collapse" || name == "border-spacing" ||
          name == "caption-side" || name == "list-style-type" ||
          name == "list-style-position" || name == "font-variation-settings" ||
          name == "image-rendering" || name == "-webkit-font-smoothing") fromParent(*property);
    } else if (word(value, "initial") && (name == "caption-side" || name == "border-spacing" || name == "border-collapse"))
      records.erase(Group::Inherited, property->field);
    else if (word(value, "initial") && name == "text-align") setKeyword(name, "start");
    else if (word(value, "initial") && name == "text-align-last") setKeyword(name, "auto");
    else if (word(value, "initial") && name == "text-transform") setKeyword(name, "none");
    else if (word(value, "initial") && name == "list-style-type") setKeyword(name, "disc");
    else if (word(value, "initial") && name == "list-style-position") setKeyword(name, "outside");
    else if (word(value, "initial") && (name == "image-rendering" || name == "-webkit-font-smoothing"))
      setKeyword(name, "auto");
    else if (word(value, "initial") && name == "font-variation-settings")
      records.erase(Group::Inherited, property->field);
    else accepted_ |= set(name, value, decl.authored->inlineNumber);
  }
  // inheritance and em-based geometry use the authored metrics; layout and paint share the adjusted runs
  text_.lineHeight = lengths_.lineHeight;
  if (!lengths_.lineHeight) lengths_.normalLineHeight = [this] { return normalLineHeight(); };
  if (tag == "html") {
    lengths_.rootLineHeight = lengths_.lineHeight ? *lengths_.lineHeight : normalLineHeight();
  }
  result.rootLineHeight = lengths_.rootLineHeight;
  double scale = 1;
  if (const auto scaleFont = inputs_.query.scaleFont) {
    records.set(Group::Inherited, PEACH_FIELD__allowFontScaling, PEACH_STYLE_NUMBER, 0);
    const auto adjustment = text_.sizeAdjustment;
    if (adjustment.mode == ComputedText::SizeAdjustment::Percentage) scale = adjustment.factor;
    else if (adjustment.mode == ComputedText::SizeAdjustment::Auto && !text_.fontUsesPlatform && text_.fontSize > 0) {
      result.dependencies.bits |= PlatformText;
      scale = scaleFont(text_.fontSize, inputs_.query.textSize) / text_.fontSize;
    }
  }
  records.set(Group::Inherited, PEACH_FIELD_fontSize, PEACH_STYLE_NUMBER, text_.fontSize * scale);
  if (text_.lineHeight)
    records.set(Group::Inherited, PEACH_FIELD_lineHeight, PEACH_STYLE_NUMBER, *text_.lineHeight * scale);
  else records.erase(Group::Inherited, PEACH_FIELD_lineHeight);
  for (const auto* decl : textFills) {
    const auto& property = *cssProperty("-webkit-text-fill-color");
    const auto value = decl->value();
    if (word(value, "initial") || word(value, "currentcolor")) {
      accepted_ = true;
      records.erase(Group::Inherited, property.field);
    } else if (word(value, "inherit") || word(value, "unset")) {
      accepted_ = true;
      fromParent(property);
    } else if (auto color = parse(property.name, value)) {
      accepted_ = true;
      records.set(Group::Inherited, *color);
    } else if (decl->changed)
      fromParent(property);
  }
  if (text_.specifiesShadow) {
    const auto rgba = text_.shadow ? text_.shadow->color.value_or(current_) : Color{};
    records.set(Group::Inherited, PEACH_FIELD_textShadowColor, PEACH_STYLE_NUMBER, rgba[0], rgba[1], rgba[2], rgba[3]);
    records.set(Group::Inherited, PEACH_FIELD_textShadowOffset, PEACH_STYLE_NUMBER,
                text_.shadow ? text_.shadow->x : 0, text_.shadow ? text_.shadow->y : 0);
    records.set(Group::Inherited, PEACH_FIELD_textShadowRadius, PEACH_STYLE_NUMBER, text_.shadow ? text_.shadow->blur : 0);
  } else {
    records.erase(Group::Inherited, PEACH_FIELD_textShadowColor);
    records.erase(Group::Inherited, PEACH_FIELD_textShadowOffset);
    records.erase(Group::Inherited, PEACH_FIELD_textShadowRadius);
  }
  const bool accent = tag == "progress" || inputType_ == "checkbox" || inputType_ == "radio" || inputType_ == "range";
  const auto& color = accent ? text_.accent : text_.caret;
  if (color && (accent || tag == "textarea" || std::ranges::find(textInputTypes, inputType_) != std::end(textInputTypes)))
    records.set(Group::Paint, PEACH_FIELD_tintColor, PEACH_STYLE_NUMBER, (*color)[0], (*color)[1], (*color)[2], (*color)[3]);
}

// a switch cannot shrink, so a smaller box in the flow grows to hold it. boxes that hide the checkbox
// (no size, one pixel, transparent, out of the flow) or draw their own control stay as authored.
void Compute::keepSwitchSize() {
  const auto position = firstValue(records.get(Group::Box, PEACH_FIELD_position));
  if (position == PEACH_ENUM_position_absolute || position == PEACH_ENUM_position_fixed ||
      firstValue(records.get(Group::Paint, PEACH_FIELD_opacity), 1) == 0 ||
      firstValue(records.get(Group::Paint, PEACH_FIELD_appearance)) == PEACH_ENUM_appearance_none) return;
  constexpr struct { uint32_t size, minimum; double natural; } axes[]{
    {PEACH_FIELD_width, PEACH_FIELD_minWidth, 63}, {PEACH_FIELD_height, PEACH_FIELD_minHeight, 28}};
  for (const auto& axis : axes) {
    const auto* size = records.get(Group::Box, axis.size);
    if (size && size->unit == PEACH_STYLE_POINT && size->value[0] > 1 && size->value[0] < axis.natural &&
        !records.get(Group::Box, axis.minimum))
      records.set(Group::Box, axis.minimum, PEACH_STYLE_POINT, axis.natural);
  }
}

void Compute::defaultStyle(const std::vector<ResolvedDeclaration>& declarations) {
  const auto tag = hints_.tag;
  auto display = defaultDisplay(tag, !inputType_.empty());
  if (cleared_ && display != "none" && display != "inline-block") display = "inline";
  setKeyword("display", hints_.placeholder ? "block" : display);
  setKeyword("box-sizing", !cleared_ && borderBoxByDefault(hints_) ? "border-box" : "content-box");
  setKeyword("position", "static");
  setKeyword("flex-direction", "row");
  if (tag == "ol" || tag == "ul" || tag == "menu") {
    counters_ = std::make_shared<CounterChanges>();
    (*counters_)[size_t(CounterProperty::Reset)].push_back({"list-item", 0});
  }
  if (hints_.marker) {
    const auto type = firstValue(records.get(Group::Inherited, PEACH_FIELD_listStyleType));
    GeneratedContent content;
    switch (int(type)) {
      case PEACH_ENUM_listStyleType_none: break;
      case PEACH_ENUM_listStyleType_disc: content.text = "• "; break;
      case PEACH_ENUM_listStyleType_circle: content.text = "◦ "; break;
      case PEACH_ENUM_listStyleType_square: content.text = "▪ "; break;
      default: {
        std::string_view format = "decimal";
        switch (int(type)) {
          case PEACH_ENUM_listStyleType_lower_alpha: format = "lower-alpha"; break;
          case PEACH_ENUM_listStyleType_upper_alpha: format = "upper-alpha"; break;
          case PEACH_ENUM_listStyleType_lower_roman: format = "lower-roman"; break;
          case PEACH_ENUM_listStyleType_upper_roman: format = "upper-roman"; break;
        }
        content.counted.emplace_back(CounterReference{"list-item", std::string(format), {}});
        content.counted.emplace_back(std::string(". "));
      }
    }
    if (!content.text.empty() || !content.counted.empty())
      result.generatedContent = defaultMarker_ = std::make_shared<const GeneratedContent>(std::move(content));
  }
  if (!hints_.buttonLabel.empty())
    result.generatedContent = defaultMarker_ = std::make_shared<const GeneratedContent>(GeneratedContent{std::string(hints_.buttonLabel), {}});
  records.set(Group::Box, PEACH_FIELD_flexShrink, PEACH_STYLE_NUMBER, 1);
  if (directionSpecified_ || text_.rtl || cssEqual(hints_.direction, "ltr"))
    setKeyword("direction", text_.rtl ? "rtl" : "ltr");
  replaced_ = tag == "img" || tag == "canvas" || tag == "video" || tag == "svg";
  if (replaced_) {
    const bool canvas = tag == "canvas";
    const auto width = attributeDimension(hints_.width, canvas), height = attributeDimension(hints_.height, canvas);
    if (!canvas) {
      if (tag == "svg") {
        if (auto value = tokenizeValue(hints_.width)) set("width", *value, hints_.numericWidth);
        if (auto value = tokenizeValue(hints_.height)) set("height", *value, hints_.numericHeight);
      } else {
        if (width) records.set(Group::Box, PEACH_FIELD_width, PEACH_STYLE_POINT, *width);
        if (height) records.set(Group::Box, PEACH_FIELD_height, PEACH_STYLE_POINT, *height);
      }
      if (width && height && *width > 0 && *height > 0)
        records.set(Group::Box, PEACH_FIELD__cssReplacedRatio, PEACH_STYLE_NUMBER, *width / *height);
    }
    if (tag != "img") {
      const double naturalRatio = hints_.intrinsicWidth && hints_.intrinsicHeight &&
        *hints_.intrinsicWidth > 0 && *hints_.intrinsicHeight > 0 ? *hints_.intrinsicWidth / *hints_.intrinsicHeight : 0;
      const double svgWidth = naturalRatio ? std::min(300.0, 150 * naturalRatio) : 300;
      const double w = canvas ? (width && *width <= INT32_MAX ? *width : 300) :
                       tag == "svg" ? svgWidth : hints_.intrinsicWidth.value_or(300);
      const double h = canvas ? (height && *height <= INT32_MAX ? *height : 150) :
                       tag == "svg" && naturalRatio ? svgWidth / naturalRatio : hints_.intrinsicHeight.value_or(150);
      records.set(Group::Box, PEACH_FIELD__cssReplacedSize, PEACH_STYLE_NUMBER, w, h, canvas && h ? w / h : naturalRatio);
    } else {
      hasOverflow_ = true;
      overflowX_ = overflowY_ = PEACH_ENUM_overflow_clip;
    }
  }
  if (tag == "tr" || tag == "td" || tag == "th")
    if (!text_.tableAlign.empty()) records.set(Group::Box, textRecord(PEACH_FIELD_verticalAlign, text_.tableAlign));
  if (!cleared_ && (tag == "td" || tag == "th")) records.set(Group::Box, PEACH_FIELD_padding, PEACH_STYLE_POINT, 1);
  if (display.starts_with("table") && (!hints_.columnSpan.empty() || !hints_.rowSpan.empty()))
    records.set(Group::Box, PEACH_FIELD__tableSpan, PEACH_STYLE_NUMBER,
      std::clamp(attributeDimension(hints_.columnSpan).value_or(1), 1.0, 1000.0),
      std::min(65534.0, attributeDimension(hints_.rowSpan).value_or(1)));
  if (tag == "select") {
    records.set(Group::Box, PEACH_FIELD_height, PEACH_STYLE_POINT, 34);
    records.set(Group::Box, PEACH_FIELD_minWidth, PEACH_STYLE_POINT, 120);
  }
  if (tag == "progress") {
    records.set(Group::Box, PEACH_FIELD_height, PEACH_STYLE_POINT, 24);
    records.set(Group::Box, PEACH_FIELD_width, PEACH_STYLE_POINT, 160);
  }
  const auto lineHeight = [&] {
    return firstValue(records.get(Group::Inherited, PEACH_FIELD_lineHeight),
        1.2 * firstValue(records.get(Group::Inherited, PEACH_FIELD_fontSize), text_.fontSize));
  };
  if (tag == "textarea") {
    hasOverflow_ = true;
    overflowX_ = overflowY_ = PEACH_ENUM_overflow_auto;
    if (!result.fieldSizingContent) {
      double rows = 2;
      if (inputs_.functions.attribute) {
        result.dependencies.bits |= AttributeValue;
        const ValueToken key{Kind::Ident, "rows"};
        if (const auto value = inputs_.functions.attribute(std::span(&key, 1)); value && !value->empty())
          if (const auto count = attributeDimension(value->front().text); count && *count > 0)
            rows = std::min(*count, double(UINT32_MAX));
      }
      result.controlIntrinsicSize = std::array{176.f, float(rows * lineHeight())};
    }
  }
  if (inputType_ == "color") {
    records.set(Group::Box, PEACH_FIELD_width, PEACH_STYLE_POINT, 64);
    records.set(Group::Box, PEACH_FIELD_height, PEACH_STYLE_POINT, 36);
  } else if (hints_.androidCheckable) {
    result.controlIntrinsicSize = std::array{32.f, 32.f};
  } else if (inputType_ == "radio") {
    result.controlIntrinsicSize = std::array{28.f, 28.f};
  } else if (!inputType_.empty()) {
    const bool scalesText = inputs_.query.scaleFont &&
        std::ranges::find(textInputTypes, inputType_) != std::end(textInputTypes);
    const float width = inputType_ == "checkbox" ? 64 : inputType_ == "datetime-local" ? 250 : 176;
    const float height = scalesText ? std::max(36., lineHeight()) : 36;
    result.controlIntrinsicSize = std::array{width, height};
  }
  for (const auto& decl : declarations)
    if ((!decl.pre || !decl.pre->hasConstant) && decl.authored->name == "display" &&
        (word(decl.value(), "flex") || word(decl.value(), "inline-flex"))) {
      setKeyword("align-content", "stretch");
      break;
    }
}

bool Compute::overflow(std::string_view name, ValueView value) {
  const auto parts = valueTerms(value);
  if (parts.empty() || parts.size() > (name == "overflow" ? 2 : 1)) return false;
  const auto* property = cssProperty("overflow");
  const auto ordinal = [&](ValueView term) {
    if (word(term, "initial") || word(term, "unset")) return std::optional<unsigned>(0);
    return propertyOrdinal(*property, ident(term));
  };
  const auto first = ordinal(parts[0]);
  const auto second = parts.size() == 1 ? first : ordinal(parts[1]);
  if (!first || !second) return false;
  hasOverflow_ = true;
  if (name != "overflow-y") overflowX_ = *first;
  if (name != "overflow-x") overflowY_ = *second;
  return true;
}

bool Compute::container(std::string_view name, ValueView value) {
  const auto type = [&](ValueView source) -> std::string_view {
    for (const auto keyword : {"normal", "inline-size", "size", "scroll-state"})
      if (word(source, keyword)) return std::string_view(keyword) == "scroll-state" ? "normal" : keyword;
    return {};
  };
  if (name == "container-type") {
    if (auto keyword = word(value, "initial") || word(value, "unset") ? std::string_view("normal") : type(value);
        !keyword.empty()) {
      containerType_ = keyword;
      specifiesContainerType_ = true;
      return true;
    }
    return false;
  }
  const auto slash = valueSeparator(value, Kind::Delim, "/");
  std::string_view parsedType = "normal";
  if (slash != value.size()) {
    if (name == "container-name") return false;
    parsedType = type(value.subspan(slash + 1));
    if (parsedType.empty()) return false;
  }
  const auto names = valueTerms(value.first(slash));
  if (names.empty()) return false;
  std::vector<std::string> parsed;
  for (const auto part : names) {
    const auto label = ident(part);
    if (label.empty()) return false;
    if (names.size() == 1 && (word(part, "none") || word(part, "initial") || word(part, "unset") ||
                             word(part, "revert") || word(part, "revert-layer"))) break;
    for (const auto reserved : {"none", "and", "or", "not", "default", "initial", "inherit", "unset", "revert", "revert-layer"})
      if (cssEqual(label, reserved)) return false;
    parsed.emplace_back(label);
  }
  result.containerNames = std::move(parsed);
  if (name == "container") {
    containerType_ = parsedType;
    specifiesContainerType_ = true;
  }
  return true;
}

bool Compute::flex(ValueView value) {
  double factors[2]{1, 1};
  Records basis{{PEACH_FIELD_flexBasis, PEACH_STYLE_PERCENT, {0, 0, 0, 0}}};
  if (word(value, "none") || word(value, "auto") || word(value, "initial")) {
    factors[0] = word(value, "auto") ? 1 : 0;
    factors[1] = word(value, "none") ? 0 : 1;
    basis.front().unit = PEACH_STYLE_AUTO;
  } else {
    auto terms = valueTerms(value);
    if (terms.empty() || terms.size() > 3) return false;
    unsigned count = 0;
    bool hasBasis = false;
    for (size_t i = 0; i < terms.size(); ++i) {
      if (auto number = parse("flex-grow", terms[i]); number && count < 2) {
        if (number->front().value[0] < 0) return false;
        factors[count++] = number->front().value[0];
      } else {
        if (hasBasis || (i > 0 && i + 1 < terms.size())) return false;
        auto length = parse("flex-basis", terms[i]);
        if (!length || length->front().value[0] < 0) return false;
        hasBasis = true;
        basis = std::move(*length);
      }
    }
  }
  records.set(Group::Box, PEACH_FIELD_flexGrow, PEACH_STYLE_NUMBER, factors[0]);
  records.set(Group::Box, PEACH_FIELD_flexShrink, PEACH_STYLE_NUMBER, factors[1]);
  records.set(Group::Box, basis);
  return true;
}

bool Compute::stroke(std::string_view name, ValueView value, bool inlineNumber) {
  const auto terms = valueTerms(value);
  if (terms.empty()) return false;
  const bool outline = name == "outline" || name == "outline-style";
  const auto group = outline ? Group::Paint : Group::Box;
  const auto width = outline ? PEACH_FIELD_outlineWidth : PEACH_FIELD_borderWidth;
  const auto color = outline ? PEACH_FIELD_outlineColor : PEACH_FIELD_borderColor;
  size_t side = sides.size();
  for (size_t i = 0; i < sides.size(); ++i)
    if (name == sides[i].stroke || name == sides[i].style) side = i;
  const bool block = name == "border-block" || name == "border-block-style" ||
                     name == "border-block-color" || name == "border-block-width";
  const bool inlineAxis = name == "border-inline" || name == "border-inline-style" ||
                          name == "border-inline-color" || name == "border-inline-width";
  if (!(outline || name == "border" || name == "border-style" ||
        name == "border-width" || name == "border-color" || side < sides.size() || block || inlineAxis)) return false;
  const std::array<size_t, 2> pair = block ? std::array<size_t, 2>{0, 2}
                                         : text_.rtl ? std::array<size_t, 2>{1, 3} : std::array<size_t, 2>{3, 1};
  const auto assignSide = [&](size_t index, Stroke paint) {
    if (!sideStyles_) sideStyles_ = std::array{borderStyle_, borderStyle_, borderStyle_, borderStyle_};
    (*sideStyles_)[index] = paint;
  };
  if (name.ends_with("-style")) {
    if (word(value, "inherit") || word(value, "unset") || word(value, "initial")) {
      const bool inherits = word(value, "inherit");
      result.explicitInheritance |= inherits;
      const auto* parent = inherits ? parent_ : nullptr;
      if (outline) outlineStyle_ = parent ? Stroke(parent->outlineStroke) : Stroke::None;
      else if (side < sides.size()) assignSide(side, parent ? Stroke(parent->borderStrokes[side]) : Stroke::None);
      else if (block || inlineAxis) {
        for (auto at : pair) assignSide(at, parent ? Stroke(parent->borderStrokes[at]) : Stroke::None);
      } else {
        borderStyle_ = Stroke::None;
        sideStyles_.reset();
        if (parent)
          for (size_t at = 0; at < sides.size(); ++at) assignSide(at, Stroke(parent->borderStrokes[at]));
      }
      return true;
    }
    const size_t max = name == "border-style" ? 4 : (block || inlineAxis) ? 2 : 1;
    if (terms.size() > max) return false;
    std::array<Stroke, 4> parsed;
    for (size_t i = 0; i < terms.size(); ++i) {
      const auto stroke = strokeStyle(terms[i]);
      if (!stroke) return false;
      parsed[i] = *stroke;
    }
    if (side < sides.size()) assignSide(side, parsed[0]);
    else if (block || inlineAxis) {
      assignSide(pair[0], parsed[0]);
      assignSide(pair[1], terms.size() > 1 ? parsed[1] : parsed[0]);
    } else if (outline) outlineStyle_ = parsed[0];
    else if (terms.size() == 1) {
      borderStyle_ = parsed[0];
      sideStyles_.reset();
    } else {
      sideStyles_ = std::array{parsed[0], parsed[1], terms.size() > 2 ? parsed[2] : parsed[0],
                              terms.size() > 3 ? parsed[3] : parsed[1]};
    }
    return true;
  }
  if (name == "border-width" || name == "border-color" ||
      ((block || inlineAxis) && (name.ends_with("-color") || name.ends_with("-width")))) {
    const bool axis = block || inlineAxis;
    const bool colors = name.ends_with("-color");
    if (terms.size() > (axis ? 2 : 4)) return false;
    const Group family = colors ? Group::Paint : Group::Box;
    const bool spread = axis || terms.size() > 1 || (colors && word(terms[0], "inherit"));
    const size_t count = axis ? 2 : spread ? 4 : 1;
    const auto* whole = axis ? nullptr : cssProperty(name);
    const std::array<ValueView, 4> expanded{terms[0], terms.size() > 1 ? terms[1] : terms[0],
      terms.size() > 2 ? terms[2] : terms[0], terms.size() > 3 ? terms[3] : terms.size() > 1 ? terms[1] : terms[0]};
    std::array<Records, 4> parsed;
    std::array<std::optional<PaintColorValue>, 4> painted;
    for (size_t i = 0; i < count; ++i) {
      const size_t edge = axis ? pair[i] : i;
      const auto part = expanded[i];
      const auto sideProperty = colors ? sides[edge].color : sides[edge].width;
      const auto* property = spread ? cssProperty(sideProperty) : whole;
      if (colors) {
        if (word(part, "inherit")) {
          if (terms.size() > 1) return false;
          painted[i] = inheritedPaintColor(property->field);
        } else if (word(part, "initial") || word(part, "unset")) {
          if (terms.size() > 1) return false;
          painted[i] = currentColorValue(current_);
        } else if (auto color = resolveColor(part, current_, dark_, result.dependencies.bits)) {
          painted[i] = paintColorValue(*color, part);
        } else return false;
        parsed[i].push_back({property->field, PEACH_STYLE_NUMBER, {}});
      } else {
        const auto result = parse(property->name, part, inlineNumber);
        if (!result) return false;
        parsed[i] = std::move(*result);
      }
    }
    if (!axis) {
      records.erase(family, whole->field);
      if (colors) paintColors_.erase(whole->field);
      for (const auto& edge : sides) {
        const auto field = cssProperty(colors ? edge.color : edge.width)->field;
        records.erase(family, field);
        if (colors) paintColors_.erase(field);
      }
    }
    for (size_t i = 0; i < count; ++i) {
      if (painted[i]) setPaintColor(parsed[i].front().field, std::move(*painted[i]));
      else records.set(family, parsed[i]);
    }
    return true;
  }
  if (terms.size() > 3) return false;
  std::optional<Stroke> stroke;
  std::optional<double> points;
  std::optional<Color> rgba;
  ValueView colorSource;
  if (!word(value, "initial") && !word(value, "unset")) for (auto term : terms) {
    if (auto parsed = strokeStyle(term)) {
      if (stroke) return false;
      stroke = *parsed;
    } else if (auto parsed = parse(outline ? "outline-width" : "border-width", term, inlineNumber)) {
      if (points) return false;
      points = parsed->front().value[0];
    } else if (auto parsed = resolveColor(term, current_, dark_, result.dependencies.bits)) {
      if (rgba) return false;
      rgba = *parsed;
      colorSource = term;
    } else return false;
  }
  const auto paint = stroke.value_or(Stroke::None);
  const auto colorValue = rgba ? paintColorValue(*rgba, colorSource) : currentColorValue(current_);
  const auto store = [&](uint32_t w, uint32_t c) {
    records.set(group, w, PEACH_STYLE_NUMBER, points.value_or(3));
    setPaintColor(c, colorValue);
  };
  if (side < sides.size() || block || inlineAxis) {
    const auto writeSide = [&](size_t edge) {
      store(cssProperty(sides[edge].width)->field, cssProperty(sides[edge].color)->field);
      assignSide(edge, paint);
    };
    if (side < sides.size()) writeSide(side);
    else for (const auto edge : pair) writeSide(edge);
  } else {
    if (outline) outlineStyle_ = paint;
    else {
      if (name == "border" && paint_) paint_->borderImage.reset();
      borderStyle_ = paint;
      sideStyles_.reset();
      for (const auto& edge : sides) {
        records.erase(Group::Box, cssProperty(edge.width)->field);
        records.erase(Group::Paint, cssProperty(edge.color)->field);
        paintColors_.erase(cssProperty(edge.color)->field);
      }
    }
    store(width, color);
  }
  return true;
}

bool Compute::gridPlacement(std::string_view name, ValueView value) {
  if (word(value, "initial") || word(value, "unset")) {
    static const std::array autoTokens{ValueToken{Kind::Ident, "auto", 0, "auto"}};
    value = autoTokens;
  }
  const auto field = name == "grid-row" ? std::array<std::string_view, 4>{"grid-row-start", "grid-row-end", "", ""} :
                     name == "grid-column" ? std::array<std::string_view, 4>{"grid-column-start", "grid-column-end", "", ""} :
                     std::array<std::string_view, 4>{"grid-row-start", "grid-column-start", "grid-row-end", "grid-column-end"};
  const size_t limit = name == "grid-area" ? 4 : 2;
  std::array<ValueView, 4> lines;
  size_t count = 0;
  for (;;) {
    if (count == limit) return false;
    const size_t separator = valueSeparator(value, Kind::Delim, "/");
    lines[count++] = trimValue(value.first(separator));
    if (lines[count - 1].empty()) return false;
    if (separator == value.size()) break;
    value = value.subspan(separator + 1);
  }
  std::array<Records, 4> parsed;
  for (size_t i = 0; i < limit; ++i) {
    const auto* property = cssProperty(field[i]);
    const auto shorthand = lines[i % 2].empty() ? lines[0] : lines[i % 2];
    if (i >= count && (ident(shorthand).empty() || word(shorthand, "span"))) {
      parsed[i] = textRecord(property->field, "auto");
    } else {
      auto record = parse(field[i], i < count ? lines[i] : shorthand);
      if (!record) return false;
      parsed[i] = std::move(*record);
    }
  }
  for (size_t i = 0; i < limit; ++i) records.set(Group::Box, parsed[i]);
  return true;
}

// the list-style shorthand. list-style-image is not read, so a value naming an
// image is not applied
bool Compute::listStyle(ValueView value) {
  const auto& type = *cssProperty("list-style-type");
  const auto& position = *cssProperty("list-style-position");
  if (word(value, "inherit") || word(value, "unset")) {
    fromParent(type);
    fromParent(position);
    return true;
  }
  std::string_view typeKeyword, positionKeyword;
  unsigned nones = 0;
  if (!word(value, "initial"))
    for (const auto term : valueTerms(value)) {
      const auto keyword = ident(term);
      if (cssEqual(keyword, "none")) ++nones;
      else if (positionKeyword.empty() && propertyOrdinal(position, keyword)) positionKeyword = keyword;
      else if (typeKeyword.empty() && propertyOrdinal(type, keyword)) typeKeyword = keyword;
      else return false;
    }
  if (nones > 2 || (nones == 2 && !typeKeyword.empty())) return false;
  setKeyword(type.name, !typeKeyword.empty() ? typeKeyword : nones ? "none" : "disc");
  setKeyword(position.name, positionKeyword.empty() ? "outside" : positionKeyword);
  return true;
}

// grid-template, or the grid shorthand, which also resets the implicit grid
bool Compute::gridTemplate(ValueView value, bool grid) {
  constexpr std::string_view templates[]{"grid-template-rows", "grid-template-columns", "grid-template-areas"};
  constexpr std::string_view implicit[]{"grid-auto-rows", "grid-auto-columns", "grid-auto-flow"};
  const auto each = [&](auto apply) {
    for (const auto name : templates) apply(*cssProperty(name));
    if (grid)
      for (const auto name : implicit) apply(*cssProperty(name));
  };
  if (word(value, "inherit")) {
    each([&](const Property& property) { fromParent(property); });
    return true;
  }
  const auto slash = valueSeparator(value, Kind::Delim, "/");
  const bool none = word(value, "none") || word(value, "initial") || word(value, "unset");
  if (!none && slash == value.size()) return false;
  // [auto-flow && dense?] <track-size>* on one side of the slash
  struct Flow { bool dense = false; ValueView tracks; };
  const auto flow = [&](ValueView side) -> std::optional<Flow> {
    auto terms = valueTerms(side);
    Flow result;
    bool found = false;
    size_t used = 0;
    for (; used < terms.size() && used < 2; ++used) {
      if (word(terms[used], "auto-flow") && !found) found = true;
      else if (word(terms[used], "dense") && !result.dense) result.dense = true;
      else break;
    }
    if (!grid || !found) return {};
    side = trimValue(side);
    for (size_t skipped = 0; skipped < used; ++skipped) side = trimValue(side.subspan(terms[skipped].size()));
    result.tracks = side;
    return result;
  };
  const auto rows = none ? ValueView{} : trimValue(value.first(slash));
  const auto columns = none ? ValueView{} : trimValue(value.subspan(slash + 1));
  const auto rowFlow = none ? std::nullopt : flow(rows);
  const auto columnFlow = none ? std::nullopt : flow(columns);
  if (rowFlow && columnFlow) return false;
  std::vector<Records> applied;
  // an implicit track list may be empty and then stays auto
  const auto read = [&](std::string_view property, ValueView tokens) {
    if (tokens.empty()) return none || property.starts_with("grid-auto");
    auto parsed = parse(property, tokens);
    if (parsed) applied.push_back(std::move(*parsed));
    return parsed.has_value();
  };
  if (rowFlow ? !read("grid-auto-rows", rowFlow->tracks) : !read("grid-template-rows", rows)) return false;
  if (columnFlow ? !read("grid-auto-columns", columnFlow->tracks) : !read("grid-template-columns", columns))
    return false;
  if (const auto* chosen = rowFlow ? &*rowFlow : columnFlow ? &*columnFlow : nullptr) {
    auto tokens = tokenizeValue(std::string(rowFlow ? "row" : "column") + (chosen->dense ? " dense" : ""));
    if (!tokens || !read("grid-auto-flow", *tokens)) return false;
  }
  each([&](const Property& property) { records.erase(Group::Box, property.field); });
  for (auto& entry : applied) records.set(Group::Box, std::move(entry));
  return true;
}

bool Compute::textDecoration(ValueView value) {
  const auto terms = valueTerms(value);
  if (terms.empty()) return false;
  std::optional<Records> thickness;
  std::optional<Color> color;
  ValueView colorSource;
  std::string_view style;
  bool underline = false, strike = false;
  for (const auto term : terms) {
    if (word(term, "underline")) {
      if (underline) return false;
      underline = true;
    } else if (word(term, "line-through")) {
      if (strike) return false;
      strike = true;
    } else if (word(term, "none") || word(term, "overline") || word(term, "blink")) {
      continue;
    } else if (auto definition = cssProperty("text-decoration-style");
               propertyOrdinal(*definition, ident(term)) || word(term, "wavy")) {
      if (!style.empty()) return false;
      style = ident(term);
    } else if (auto parsed = parse("text-decoration-thickness", term)) {
      if (thickness) return false;
      thickness = std::move(*parsed);
    } else if (auto parsed = resolveColor(term, current_, dark_, result.dependencies.bits)) {
      if (color) return false;
      color = *parsed;
      colorSource = term;
    } else if (!word(term, "initial") && !word(term, "inherit") && !word(term, "unset")) return false;
  }
  setKeyword("text-decoration-line", underline ? (strike ? "underline line-through" : "underline") :
                                     strike ? "line-through" : "none");
  setKeyword("text-decoration-style", style.empty() ? "solid" : style);
  if (thickness) records.set(Group::Paint, *thickness);
  else records.set(Group::Paint, PEACH_FIELD_textDecorationThickness, PEACH_STYLE_UNSET);
  setPaintColor(PEACH_FIELD_textDecorationColor, color ? paintColorValue(*color, colorSource) :
                currentColorValue(current_));
  return true;
}

bool Compute::radius(const Property& property, ValueView value, bool inlineNumber, bool substituted) {
  const bool shorthand = property.field == PEACH_FIELD_borderRadius;
  const bool inherit = word(value, "inherit");
  const bool reset = word(value, "initial") || word(value, "unset");
  std::array<peach_style_entry, 4> parsed;
  size_t count = 0;
  if (!inherit && !reset) {
    const auto slash = valueSeparator(value, Kind::Delim, "/");
    const auto x = valueTerms(value.first(slash));
    const bool divided = slash != value.size();
    const auto y = divided ? valueTerms(value.subspan(slash + 1)) : x;
    const size_t max = shorthand ? 4 : 2;
    if (!x.empty() && !y.empty() && x.size() <= max && y.size() <= max && (shorthand || !divided)) {
      const auto expand = [](const auto& terms, size_t corner) {
        return terms[corner < terms.size() ? corner : corner == 3 && terms.size() > 1 ? 1 : 0];
      };
      count = shorthand && (x.size() > 1 || y.size() > 1) ? 4 : 1;
      for (size_t i = 0; i < count; ++i) {
        const uint32_t field = count == 1 ? property.field : cssProperty(sides[i].radius)->field;
        const auto vertical = shorthand ? expand(y, i) : x.size() == 2 ? x[1] : x[0];
        const auto radius = cornerRadius(field, expand(x, i), vertical, lengths_, result.dependencies.bits, inlineNumber);
        if (!radius) { count = 0; break; }
        parsed[i] = *radius;
      }
    }
    if (!count && !substituted) return false;
  }
  if (inherit) result.explicitInheritance = true;
  if (shorthand) {
    records.erase(Group::Paint, property.field);
    for (const auto& side : sides) records.erase(Group::Paint, cssProperty(side.radius)->field);
  }
  if (!count) {
    count = shorthand && inherit ? 4 : 1;
    for (size_t i = 0; i < count; ++i) {
      const uint32_t field = count == 1 ? property.field : cssProperty(sides[i].radius)->field;
      auto inherited = inherit ? fieldRecord(parent_, Group::Paint, field) : std::span<const peach_style_entry>{};
      if (inherit && inherited.empty()) inherited = fieldRecord(parent_, Group::Paint, PEACH_FIELD_borderRadius);
      parsed[i] = inherited.empty() ? peach_style_entry{field, PEACH_STYLE_NUMBER, {}} : inherited.front();
      parsed[i].field = field;
    }
  }
  for (size_t i = 0; i < count; ++i) records.set(Group::Paint, std::span(&parsed[i], 1));
  return true;
}

bool Compute::cornerShape(std::string_view name, const ResolvedDeclaration& declaration) {
  constexpr std::array<std::string_view, 4> names{
    "corner-top-left-shape", "corner-top-right-shape", "corner-bottom-right-shape", "corner-bottom-left-shape",
  };
  const bool shorthand = name == "corner-shape";
  const auto corner = std::ranges::find(names, name) - names.begin();
  if (!shorthand && corner == names.size()) return false;
  constexpr auto field = PEACH_FIELD__cssCornerShapes;
  constexpr std::array<double, 4> round{2, 2, 2, 2};
  const auto* prior = records.get(Group::Paint, field);
  auto curves = prior ? std::to_array(prior->value) : round;
  const auto value = declaration.value();
  std::array<double, 4> specified = round;
  if (word(value, "inherit")) {
    result.explicitInheritance = true;
    const auto parent = fieldRecord(parent_, Group::Paint, field);
    if (!parent.empty()) specified = std::to_array(parent.front().value);
  } else if (!word(value, "initial") && !word(value, "unset")) {
    const auto power = [&](ValueView term) -> std::optional<double> {
      if (word(term, "round")) return 2;
      if (word(term, "squircle")) return 4;
      if (word(term, "square")) return 1000;
      if (word(term, "bevel")) return 1;
      if (word(term, "scoop")) return 0.5;
      if (word(term, "notch")) return 0.001;
      if (term.size() < 3 || term.front().kind != Kind::Function ||
          !cssEqual(term.front().text, "superellipse") || term.back().kind != Kind::CloseParen) return {};
      if (const auto math = parseMath(term.subspan(1, term.size() - 2))) {
        if (const auto number = evaluateMath(*math, lengths_, result.dependencies.bits);
            number && number->kind == Unit::Number && std::isfinite(number->value))
          return std::clamp(std::exp2(number->value), 0.001, 1000.0);
      }
      return {};
    };
    const auto terms = valueTerms(value);
    bool valid = !terms.empty() && terms.size() <= (shorthand ? 4 : 1);
    for (size_t i = 0; valid && i < terms.size(); ++i) {
      const auto curve = power(terms[i]);
      if (curve) specified[i] = *curve;
      else valid = false;
    }
    if (!valid) {
      if (!declaration.changed) return false;
      specified = round;
    } else if (shorthand) {
      if (terms.size() == 1) specified[1] = specified[0];
      if (terms.size() < 3) specified[2] = specified[0];
      if (terms.size() < 4) specified[3] = specified[1];
    } else specified[corner] = specified[0];
  }
  if (shorthand) curves = specified;
  else curves[corner] = specified[corner];
  if (curves == round) records.erase(Group::Paint, field);
  else records.set(Group::Paint, field, PEACH_STYLE_NUMBER, curves[0], curves[1], curves[2], curves[3]);
  return true;
}

bool Compute::declaration(const ResolvedDeclaration& declaration) {
  const auto name = physicalProperty(declaration.authored->name, text_.rtl);
  const auto value = declaration.value();
  const bool inlineNumber = declaration.authored->inlineNumber;
  if (name == "view-transition-name") {
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      result.viewTransitionName = parent_ ? parent_->viewTransitionName : nullptr;
      return true;
    }
    if (word(value, "none") || word(value, "initial") || word(value, "unset") ||
        (value.empty() && declaration.changed)) {
      result.viewTransitionName.reset();
      return true;
    }
    const auto tokens = trimValue(value);
    if (tokens.size() != 1 || tokens.front().kind != Kind::Ident ||
        word(tokens, "match-element") || word(tokens, "revert") || word(tokens, "revert-layer") ||
        word(tokens, "default")) return false;
    result.viewTransitionName = std::make_shared<const std::string>(tokens.front().text);
    return true;
  }
  if (name == "anchor-name" || (name.starts_with("position-") &&
      (name == "position-anchor" || name == "position-area" || name == "position-try" || name == "position-try-fallbacks"))) {
    if (!anchor_) anchor_ = std::make_unique<AnchorStyle>();
    if (word(value, "inherit")) result.explicitInheritance = true;
    return applyAnchorProperty(*anchor_, parent_ ? parent_->anchor.get() : nullptr, name, value, text_.rtl);
  }
  if (name == "content") {
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      result.generatedContent = parent_ ? parent_->generatedContent : nullptr;
      return true;
    }
    if (word(value, "none") || word(value, "normal") || word(value, "initial") ||
        word(value, "unset") || (value.empty() && declaration.changed)) {
      result.generatedContent = word(value, "none") ? nullptr : defaultMarker_;
      return true;
    }
    auto content = parseGeneratedContent(value);
    if (content) result.generatedContent = std::make_shared<const GeneratedContent>(std::move(*content));
    else if (declaration.changed) result.generatedContent = defaultMarker_;
    return content.has_value();
  }
  if (name.starts_with("counter-")) {
    const auto property = name == "counter-reset" ? CounterProperty::Reset :
      name == "counter-increment" ? CounterProperty::Increment :
      name == "counter-set" ? CounterProperty::Set : CounterProperty::Count;
    if (property == CounterProperty::Count) return false;
    const auto index = size_t(property);
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      if (!counters_) counters_ = std::make_shared<CounterChanges>();
      (*counters_)[index] = parent_ && parent_->counters ? (*parent_->counters)[index] : std::vector<CounterChange>{};
      return true;
    }
    if (auto changes = parseCounterChanges(value, property == CounterProperty::Increment ? 1 : 0)) {
      if (!counters_) counters_ = std::make_shared<CounterChanges>();
      (*counters_)[index] = std::move(*changes);
      return true;
    }
    if (declaration.changed && counters_) (*counters_)[index].clear();
    return false;
  }
  if (name.starts_with("corner-")) return cornerShape(name, declaration);
  if (name == "pointer-events") {
    if (word(value, "inherit") || word(value, "unset")) text_.pointerNone = parent_ && parent_->text().pointerNone;
    else if (valueTerms(value).size() != 1) return false;
    else text_.pointerNone = word(value, "none");
    pointerAutoDeclared_ = word(value, "auto") || word(value, "initial");
    return true;
  }
  if (name == "display" && (word(value, "-webkit-box") || word(value, "-webkit-inline-box"))) {
    const bool inlined = word(value, "-webkit-inline-box");
    legacyBox_ = inlined ? LegacyBox::Inline : LegacyBox::Block;
    setKeyword(name, inlined ? "inline-flex" : "flex");
    return true;
  }
  if (name == "-webkit-box-orient") {
    if (word(value, "vertical") || word(value, "block-axis")) legacyBoxVertical_ = true;
    else if (word(value, "horizontal") || word(value, "inline-axis") ||
             word(value, "initial") || word(value, "unset")) legacyBoxVertical_ = false;
    else return false;
    return true;
  }
  if (name == "line-clamp" || name == "-webkit-line-clamp") {
    const auto clamp = trimValue(value);
    uint32_t lines = 0;
    if (word(clamp, "inherit")) {
      result.explicitInheritance = true;
      if (parent_) lines = firstValue(parent_->entry(Group::Box, PEACH_FIELD__cssLineClamp));
    } else if (clamp.size() == 1 && clamp.front().kind == Kind::Number &&
               clamp.front().number >= 1 && std::floor(clamp.front().number) == clamp.front().number) {
      lines = std::min(clamp.front().number, double(INT32_MAX - 1));
    } else if (!word(clamp, "none") && !word(clamp, "initial") && !word(clamp, "unset")) {
      return false;
    }
    lineClamp_ = lines;
    legacyClamp_ = name == "-webkit-line-clamp";
    return true;
  }
  if (animationProperty(name)) {
    if (!animations_) animations_.emplace();
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      animations_->inherit(name, parent_ ? parent_->animationList.get() : nullptr);
      return true;
    }
    return animations_->apply(name, value, lengths_, result.dependencies.bits);
  }
  if (name == "align-content" && word(value, "normal")) {
    setKeyword(name, "stretch");
    return true;
  }
  if (transitionProperty(name)) {
    if (!transitions_) transitions_.emplace();
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      const TransitionList defaults;
      const auto& inherited = parent_ && parent_->transitions ? *parent_->transitions : defaults;
      if (name == "transition") *transitions_ = inherited;
      else if (name == "transition-property") transitions_->properties = inherited.properties;
      else if (name == "transition-duration") transitions_->durations = inherited.durations;
      else if (name == "transition-delay") transitions_->delays = inherited.delays;
      else if (name == "transition-behavior") transitions_->discrete = inherited.discrete;
      else transitions_->curves = inherited.curves;
      return true;
    }
    return applyTransition(*transitions_, name, value);
  }
  if ((name == "overflow-anchor" || name == "scrollbar-width" || name.starts_with("overscroll-behavior")) &&
      applyScrollPresentation(result.scrollPresentation, parent_ ? &parent_->scrollPresentation : nullptr, name, value)) {
    if (word(value, "inherit")) result.explicitInheritance = true;
    return true;
  }
  if (name == "touch-action") {
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      result.touchAction = parent_ ? parent_->touchAction : input::touch_action::kAuto;
    } else if (value.empty() || word(value, "initial") || word(value, "unset"))
      result.touchAction = input::touch_action::kAuto;
    else if (const auto action = touchAction(value)) result.touchAction = *action;
    else return false;
    return true;
  }
  if (name == "field-sizing") {
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      result.fieldSizingContent = parent_ && parent_->fieldSizingContent;
    } else if (word(value, "content")) result.fieldSizingContent = true;
    else if (value.empty() || word(value, "initial") || word(value, "unset") || word(value, "fixed"))
      result.fieldSizingContent = false;
    else return false;
    return true;
  }
  if (name.starts_with("scroll-") &&
      applyScrollSnap(result.scrollSnap, parent_ && parent_->scrollSnap ? &*parent_->scrollSnap : nullptr,
                      name, value, lengths_, result.dependencies.bits, text_.rtl, inlineNumber)) {
    if (word(value, "inherit")) result.explicitInheritance = true;
    return true;
  }
  const auto* property = (!declaration.changed && declaration.pre && !declaration.pre->isLogical)
      ? declaration.pre->property : cssProperty(name);
  if (property && property->kind == PropertyKind::Radius) {
    return radius(*property, value, inlineNumber, declaration.changed);
  }
  if (name == "background" || name == "background-image") {
    if (!paint_) paint_.emplace();
    const bool shorthand = name == "background";
    if (word(value, "inherit")) {
      backgroundSource_ = nullptr;
      result.explicitInheritance = true;
      const auto* inherited = parent_ ? parent_->paint.get() : nullptr;
      paint_->visibleLayers = inherited ? inherited->visibleLayers : std::nullopt;
      paint_->backgroundLayers = inherited ? inherited->backgroundLayers : 1;
      const auto image = fieldRecord(parent_, Group::Paint, PEACH_FIELD_experimental_backgroundImage);
      if (image.empty()) records.erase(Group::Paint, PEACH_FIELD_experimental_backgroundImage);
      else records.set(Group::Paint, image);
      if (shorthand) {
        paint_->background = inherited ? inherited->background : decltype(paint_->background){};
        setPaintColor(PEACH_FIELD_backgroundColor, inheritedPaintColor(PEACH_FIELD_backgroundColor));
      }
      return true;
    }
    if (auto background = applyBackgroundImage(*paint_, shorthand, value, lengths_,
                                     result.dependencies.bits, current_, dark_)) {
      backgroundSource_ = declaration.changed ? declaration.authored : nullptr;
      if (background->color)
        setPaintColor(PEACH_FIELD_backgroundColor, paintColorValue(*background->color, background->colorSource));
      records.set(Group::Paint, background->records);
      return true;
    }
    return false;
  }
  if (name.starts_with("background-") && name != "background-color") {
    if (!paint_) paint_.emplace();
    if (applyBackgroundLonghand(*paint_, name, value, parent_ ? parent_->paint.get() : nullptr,
                                lengths_, result.dependencies.bits)) {
      if (word(value, "inherit")) result.explicitInheritance = true;
      return true;
    }
  }
  if (name.starts_with("border-image")) {
    if (!paint_) paint_.emplace();
    if (applyBorderImage(*paint_, name, value, parent_ ? parent_->paint.get() : nullptr,
                         lengths_, result.dependencies.bits, current_, dark_)) {
      if (word(value, "inherit")) result.explicitInheritance = true;
      return true;
    }
  }
  if (name.starts_with("mask")) {
    if (!paint_) paint_.emplace();
    if (applyMask(*paint_, name, value, parent_ ? parent_->paint.get() : nullptr, lengths_,
                  result.dependencies.bits, current_, dark_, declaration.changed)) {
      if (word(value, "inherit")) result.explicitInheritance = true;
      if (name == "mask" || name == "mask-image") maskSource_ = declaration.changed ? declaration.authored : nullptr;
      return true;
    }
  }
  if (name == "box-shadow") {
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      result.shadows = parent_ ? parent_->shadows : nullptr;
      return true;
    } else if (auto shadow = parseBoxShadow(value, lengths_, result.dependencies.bits, current_, dark_))
      {
        result.shadows = std::make_shared<const std::vector<ShadowValue>>(std::move(*shadow));
        return true;
      }
    return false;
  }
  if (name == "filter" || name == "backdrop-filter") {
    const bool backdrop = name == "backdrop-filter";
    const auto field = backdrop ? PEACH_FIELD_backdropFilter : PEACH_FIELD_filter;
    auto& operations = result.filters[backdrop];
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      operations = parent_ ? parent_->filters[backdrop] : nullptr;
    } else if (auto filter = parseFilter(value, lengths_, result.dependencies.bits, current_, dark_)) {
      operations = std::make_shared<const FilterOperations>(std::move(*filter));
    } else if (declaration.changed) operations.reset();
    else return false;
    if (operations && !operations->empty()) records.set(Group::Rare, textRecord(field, filterText(*operations, current_)));
    else records.set(Group::Rare, field, PEACH_STYLE_UNSET);
    return true;
  }
  if (name == "shape-outside") {
    auto shape = shapeOutsideValue(value, lengths_, result.dependencies.bits);
    if (!shape && !declaration.changed) return false;
    if (!shape || shape->empty()) records.set(Group::Rare, PEACH_FIELD_shapeOutside, PEACH_STYLE_UNSET);
    else records.set(Group::Rare, textRecord(PEACH_FIELD_shapeOutside, *shape));
    return true;
  }
  if (name == "clip" || name == "clip-path") {
    auto& clip = name == "clip" ? result.clipRect : result.clipPath;
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      clip = parent_ ? (name == "clip" ? parent_->clipRect : parent_->clipPath).value_or("") : "";
    } else {
      auto shape = name == "clip" ? clipRectValue(value, lengths_, result.dependencies.bits)
                                  : clipPathValue(value, lengths_, result.dependencies.bits);
      if (shape) clip = std::move(*shape);
      else if (declaration.changed) clip = "";
      else return false;
    }
    return true;
  }
  constexpr std::string_view transforms[]{"translate", "rotate", "scale", "transform", "transform-origin"};
  const auto transform = std::find(std::begin(transforms), std::end(transforms), name);
  if (transform != std::end(transforms)) {
    if (name == "transform-origin") {
      if (word(value, "inherit")) {
        result.explicitInheritance = true;
        const auto inherited = fieldRecord(parent_, Group::Rare, PEACH_FIELD_transformOrigin);
        if (inherited.empty()) records.erase(Group::Rare, PEACH_FIELD_transformOrigin);
        else records.set(Group::Rare, inherited);
      } else if (auto origin = transformValue(name, value, lengths_, result.dependencies.bits, inlineNumber)) {
        if (origin->empty()) records.erase(Group::Rare, PEACH_FIELD_transformOrigin);
        else records.set(Group::Rare, *origin);
      } else return false;
    } else {
      size_t index = transform - std::begin(transforms);
      if (word(value, "inherit")) {
        result.explicitInheritance = true;
        result.transforms[index] = parent_ ? parent_->transforms[index] : nullptr;
      } else if (auto resolved = transformValue(name, value, lengths_, result.dependencies.bits, inlineNumber)) {
        result.transforms[index] = std::make_shared<const Records>(std::move(*resolved));
      } else return false;
    }
    return true;
  }
  if (declaration.changed && !declaration.substituted &&
      (!property || property->kind != PropertyKind::Color)) return false;
  if (name == "container" || name == "container-type" || name == "container-name") {
    return container(name, value);
  }
  if (name == "will-change") {
    const bool inherit = word(value, "inherit");
    bool containing = inherit && parent_ && parent_->willChangeContainingBlock;
    bool opacity = inherit && parent_ && parent_->willChangeOpacity;
    if (!inherit && !word(value, "auto") && !word(value, "initial") && !word(value, "unset")) {
      for (auto remaining = value;;) {
        const size_t comma = valueSeparator(remaining, Kind::Comma);
        const auto property = ident(trimValue(remaining.first(comma)));
        if (property.empty() || cssEqual(property, "auto") || cssEqual(property, "none") ||
            cssEqual(property, "all") || cssEqual(property, "will-change")) return false;
        containing |= cssEqual(property, "transform") || cssEqual(property, "filter");
        opacity |= cssEqual(property, "opacity");
        if (comma == remaining.size()) break;
        remaining = remaining.subspan(comma + 1);
      }
    }
    result.explicitInheritance |= inherit;
    result.willChangeOpacity = opacity;
    result.willChangeContainingBlock = containing;
    return true;
  }
  if (name == "contain") {
    if (word(value, "none") || word(value, "initial") || word(value, "unset")) containment_ = 0;
    else if (word(value, "strict")) containment_ = ContainSize | ContainLayout | ContainStyle | ContainPaint;
    else if (word(value, "content")) containment_ = ContainLayout | ContainStyle | ContainPaint;
    else {
      uint8_t flags = 0;
      for (const auto term : valueTerms(value)) {
        const uint8_t bit = word(term, "size") ? ContainSize : word(term, "inline-size") ? ContainInline :
          word(term, "layout") ? ContainLayout : word(term, "style") ? ContainStyle : word(term, "paint") ? ContainPaint : 0;
        if (!bit || (flags & bit)) return false;
        flags |= bit;
      }
      if (!flags || (flags & (ContainSize | ContainInline)) == (ContainSize | ContainInline)) return false;
      containment_ = flags;
    }
    return true;
  }
  if (name == "overflow" || name == "overflow-x" || name == "overflow-y") {
    return overflow(name, value);
  }
  if (name == "overflow-clip-margin") {
    using peach_scene::OverflowClipBox;
    if (word(value, "inherit")) {
      result.explicitInheritance = true;
      const auto inherited = parent_ ? parent_->overflowClip : peach_scene::OverflowClipStyle{};
      result.overflowClip.margin = inherited.margin;
      result.overflowClip.box = inherited.box;
      return true;
    }
    std::optional<OverflowClipBox> box;
    std::optional<double> length;
    if (!word(value, "initial") && !word(value, "unset")) {
      const auto terms = valueTerms(value);
      if (terms.empty() || terms.size() > 2) return false;
      for (const auto term : terms) {
        if (!box && word(term, "padding-box")) box = OverflowClipBox::Padding;
        else if (!box && word(term, "border-box")) box = OverflowClipBox::Border;
        else if (!box && word(term, "content-box")) box = OverflowClipBox::Content;
        else {
          if (length) return false;
          length = pointValue(term, lengths_, result.dependencies.bits, inlineNumber);
          if (!length || *length < 0) return false;
        }
      }
    }
    result.overflowClip = {length.value_or(0), box.value_or(OverflowClipBox::Padding)};
    return true;
  }
  if (name == "grid-row" || name == "grid-column" || name == "grid-area") {
    return gridPlacement(name, value);
  }
  if (name == "grid-template" || name == "grid") {
    return gridTemplate(value, name == "grid");
  }
  if (name == "text-decoration") {
    return textDecoration(value);
  }
  if (name == "border-color" && declaration.changed && valueTerms(value).size() <= 1 &&
      !resolveColor(value, current_, dark_, result.dependencies.bits)) {
    for (const auto& edge : sides) records.erase(Group::Paint, cssProperty(edge.color)->field);
    for (const auto& edge : sides) paintColors_.erase(cssProperty(edge.color)->field);
    setPaintColor(PEACH_FIELD_borderColor, currentColorValue(current_));
    return true;
  }
  if ((name.starts_with("border") || name.starts_with("outline")) &&
      (!property || name == "border-style" || name == "outline-style" ||
       name == "border-color" || name == "border-width")) {
    return stroke(name, value, inlineNumber);
  }
  if (name == "flex") {
    return flex(value);
  }
  if (name == "flex-flow") {
    if (word(value, "initial") || word(value, "unset")) {
      setKeyword("flex-direction", "row");
      setKeyword("flex-wrap", "nowrap");
      return true;
    }
    auto parts = valueTerms(value);
    std::string_view direction, wrap;
    const auto* directionProperty = cssProperty("flex-direction");
    const auto* wrapProperty = cssProperty("flex-wrap");
    for (auto part : parts) {
      auto keyword = ident(part);
      if (direction.empty() && propertyOrdinal(*directionProperty, keyword)) direction = keyword;
      else if (wrap.empty() && propertyOrdinal(*wrapProperty, keyword)) wrap = keyword;
      else return false;
    }
    if (!parts.empty()) {
      setKeyword("flex-direction", direction.empty() ? "row" : direction);
      setKeyword("flex-wrap", wrap.empty() ? "nowrap" : wrap);
      return true;
    }
    return false;
  }
  if (const auto* shorthand = shorthandFor(name)) {
    const auto terms = valueTerms(value);
    if (terms.empty() || terms.size() > shorthand->count) return false;
    const ValueView expanded[]{terms[0], terms.size() > 1 ? terms[1] : terms[0],
      terms.size() > 2 ? terms[2] : terms[0], terms.size() > 3 ? terms[3] : terms.size() > 1 ? terms[1] : terms[0]};
    std::array<std::string_view, 4> parts;
    std::array<Records, 4> parsed;
    std::optional<std::array<std::optional<AnchorReference>, 4>> references;
    for (size_t i = 0; i < shorthand->count; ++i) {
      parts[i] = physicalProperty(shorthand->parts[i], text_.rtl);
      auto record = parse(parts[i], expanded[i], inlineNumber);
      if (record) parsed[i] = std::move(*record);
      else {
        if (!name.starts_with("inset") || !isAnchorReference(expanded[i])) return false;
        if (!references) references.emplace();
        const auto edge = std::ranges::find(kAnchorInsets, parts[i]) - kAnchorInsets.begin();
        (*references)[i] = parseAnchorReference(expanded[i], edge, text_.rtl, lengths_, result.dependencies.bits);
        if (!(*references)[i]) return false;
      }
    }
    if (references && !anchor_) anchor_ = std::make_unique<AnchorStyle>();
    const bool anchorInsets = anchor_ && name.starts_with("inset");
    for (size_t i = 0; i < shorthand->count; ++i) {
      if (declaration.rolledBack & (1u << i)) continue;
      if (anchorInsets) {
        const auto edge = std::ranges::find(kAnchorInsets, parts[i]) - kAnchorInsets.begin();
        anchor_->insets[edge] = references ? std::move((*references)[i]) : std::nullopt;
      }
      if (!parsed[i].empty()) records.set(Group::Box, std::move(parsed[i]));
      else records.erase(Group::Box, cssProperty(parts[i])->field);
    }
    return true;
  }
  if (!property || property->group == Group::Inherited) return false;
  if (property->kind == PropertyKind::Color && property->group == Group::Paint) {
    if (word(value, "inherit")) setPaintColor(property->field, inheritedPaintColor(property->field));
    else if (auto color = parse(name, value, inlineNumber)) {
      const auto* rgba = color->front().value;
      setPaintColor(property->field, paintColorValue({rgba[0], rgba[1], rgba[2], rgba[3]}, value));
    } else if (word(value, "initial") || word(value, "unset") || declaration.changed)
      setPaintColor(property->field, name == "background-color" ? PaintColorValue{{}, {}} :
                    currentColorValue(current_));
    else return false;
    return true;
  }
  if (property->group == Group::Rare && word(value, "inherit")) {
    fromParent(*property);
    return true;
  }
  const auto anchorSize = std::ranges::find(kAnchorSizes, name) - kAnchorSizes.begin();
  if (anchorSize < kAnchorSizes.size() && (anchor_ || hasAnchorSize(value) ||
      (parent_ && parent_->anchor && word(value, "inherit")))) {
    if (word(value, "inherit")) {
      fromParent(*property);
      if (!anchor_) anchor_ = std::make_unique<AnchorStyle>();
      anchor_->sizes[anchorSize] = parent_ && parent_->anchor ? parent_->anchor->sizes[anchorSize] : std::nullopt;
      return true;
    }
    if (hasAnchorSize(value)) {
      if (auto expression = parseAnchorSize(value, anchorSize % 2, lengths_, result.dependencies.bits)) {
        if (!anchor_) anchor_ = std::make_unique<AnchorStyle>();
        anchor_->sizes[anchorSize] = std::move(expression);
        records.erase(property->group, property->field);
        return true;
      }
    }
    const bool applied = set(name, value, inlineNumber);
    if ((applied || declaration.changed) && anchor_) anchor_->sizes[anchorSize].reset();
    return applied;
  }
  if (property->kind == PropertyKind::Inset && (anchor_ ||
      isAnchorReference(value) ||
      (parent_ && parent_->anchor && word(value, "inherit")))) {
    const size_t index = std::ranges::find(kAnchorInsets, name) - kAnchorInsets.begin();
    if (word(value, "inherit")) {
      fromParent(*property);
      if (!anchor_ && parent_ && parent_->anchor) anchor_ = std::make_unique<AnchorStyle>();
      if (anchor_) anchor_->insets[index] = parent_ && parent_->anchor ? parent_->anchor->insets[index] : std::nullopt;
      return true;
    }
    if (auto reference = parseAnchorReference(value, index, text_.rtl, lengths_, result.dependencies.bits)) {
      if (!anchor_) anchor_ = std::make_unique<AnchorStyle>();
      anchor_->insets[index] = std::move(reference);
      records.erase(property->group, property->field);
      return true;
    }
    if (word(value, "initial") || word(value, "unset")) {
      if (anchor_) anchor_->insets[index].reset();
      records.set(property->group, property->field, PEACH_STYLE_UNSET);
      return true;
    }
    const bool applied = set(name, value, inlineNumber);
    if ((applied || declaration.changed) && anchor_) anchor_->insets[index].reset();
    return applied;
  }
  const bool applied = (!declaration.changed && declaration.pre && !declaration.pre->isLogical &&
      declaration.pre->property == property && declaration.pre->specified)
      ? set(*property, *declaration.pre->specified) : set(name, value, inlineNumber);
  if (applied && name == "display") legacyBox_ = LegacyBox::None;
  return applied;
}

// chromium's CalculateBorderStyleColor: a groove, ridge, inset or outset side
// paints as a solid side darkened or lightened by which edge it is. groove and
// ridge paint the color of their outer half across the whole width
void Compute::shadeBorderSides() {
  constexpr auto difference = [](const Color& a, std::array<int, 3> b) {
    int sum = 0;
    for (size_t i = 0; i < 3; ++i) {
      const int d = static_cast<int>(a[i] * 255 + .5) - b[i];
      sum += d * d;
    }
    return sum;
  };
  for (size_t i = 0; i < sides.size(); ++i) {
    const auto stroke = sideStyles_ ? (*sideStyles_)[i] : borderStyle_;
    if (stroke < Stroke::Groove) continue;
    const auto field = cssProperty(sides[i].color)->field;
    const auto* own = records.get(Group::Paint, field);
    const auto* whole = own ? own : records.get(Group::Paint, PEACH_FIELD_borderColor);
    Color color = whole ? Color{whole->value[0], whole->value[1], whole->value[2], whole->value[3]} : current_;
    const bool topLeft = i == 0 || i == 3;
    const bool darken = topLeft == (stroke == Stroke::Inset || stroke == Stroke::Groove);
    const double v = std::max({color[0], color[1], color[2]});
    if (darken && difference(color, {0, 0, 0}) > difference(color, {0x20, 0x20, 0x20})) {
      if (color[0] == 1 && color[1] == 1 && color[2] == 1) color = {0xab / 255.0, 0xab / 255.0, 0xab / 255.0, color[3]};
      else for (size_t c = 0; c < 3; ++c) color[c] *= std::max(0.0, (v - .33) / v);
    } else if (!darken && difference(color, {255, 255, 255}) > difference(color, {0xeb, 0xeb, 0xeb})) {
      if (v == 0) color = {0x54 / 255.0, 0x54 / 255.0, 0x54 / 255.0, color[3]};
      else for (size_t c = 0; c < 3; ++c) color[c] *= std::min(1.0, v + .33) / v;
    } else continue;
    for (size_t c = 0; c < 3; ++c) color[c] = std::floor(color[c] * 255.99998) / 255;
    records.set(Group::Paint, field, PEACH_STYLE_NUMBER, color[0], color[1], color[2], color[3]);
  }
}

// css-display's blockification: a flex or grid item and an absolutely
// positioned box take the block-level form of their display
void Compute::blockify() {
  const auto* own = records.get(Group::Box, PEACH_FIELD_display);
  if (!own) return;
  const double display = own->value[0];
  const bool tableInternal = display >= PEACH_ENUM_display_table_row_group &&
                             display <= PEACH_ENUM_display_table_caption;
  double block;
  if (display == PEACH_ENUM_display_inline || display == PEACH_ENUM_display_inline_block || tableInternal)
    block = PEACH_ENUM_display_block;
  else if (display == PEACH_ENUM_display_inline_flex) block = PEACH_ENUM_display_flex;
  else if (display == PEACH_ENUM_display_inline_grid) block = PEACH_ENUM_display_grid;
  else if (display == PEACH_ENUM_display_inline_table) block = PEACH_ENUM_display_table;
  else return;

  const double position = firstValue(records.get(Group::Box, PEACH_FIELD_position), -1);
  const bool positioned = position == PEACH_ENUM_position_absolute || position == PEACH_ENUM_position_fixed;
  if (!positioned) {
    const double outer = firstValue(parent_ ? parent_->entry(Group::Box, PEACH_FIELD_display) : nullptr, -1);
    if (outer != PEACH_ENUM_display_flex && outer != PEACH_ENUM_display_inline_flex &&
        outer != PEACH_ENUM_display_grid && outer != PEACH_ENUM_display_inline_grid) return;
  }
  result.inlineStaticPosition = positioned && !tableInternal;
  records.set(Group::Box, PEACH_FIELD_display, PEACH_STYLE_NUMBER, block);
}

void Compute::finish() {
  const bool legacyClamp = legacyBox_ != LegacyBox::None && legacyBoxVertical_;
  if (lineClamp_ && (!legacyClamp_ || legacyClamp)) {
    records.set(Group::Box, PEACH_FIELD__cssLineClamp, PEACH_STYLE_NUMBER, lineClamp_);
    if (legacyClamp) setKeyword("display", legacyBox_ == LegacyBox::Inline ? "inline-block" : "block");
  } else if (legacyClamp) {
    setKeyword("flex-direction", "column");
  }
  if (anchor_ && (!anchor_->names.empty() || !anchor_->target.empty() || anchor_->positioned() || !anchor_->flips.empty()))
    result.anchor = std::move(anchor_);
  if (counters_ && std::ranges::any_of(*counters_, [](const auto& changes) { return !changes.empty(); }))
    result.counters = std::move(counters_);
  if (transitions_)
    result.transitions = std::make_shared<const TransitionList>(std::move(*transitions_));
  if (animations_) {
    auto animations = animations_->assemble();
    result.animationList = std::make_shared<const AnimationList>(std::move(*animations_));
    if (!animations.empty())
      result.animations = std::make_shared<const std::vector<StyleAnimation>>(std::move(animations));
  }
  if ((result.animations || result.transitions) && !result.dependencies.variables.empty()) {
    const auto source = [&](const AuthoredValue* value, std::string_view shorthand) -> std::shared_ptr<const AnimatedImage> {
      if (!value) return {};
      auto lengths = lengths_;
      lengths.containerSize = {};
      if (lengths.normalLineHeight) lengths.lineHeight = lengths.normalLineHeight();
      lengths.normalLineHeight = {};
      return std::make_shared<const AnimatedImage>(AnimatedImage{
          value->tokens, std::move(lengths), inputs_.query, current_, value->name == shorthand, dark_});
    };
    result.animatedBackground = source(backgroundSource_, "background");
    result.animatedMask = source(maskSource_, "mask");
  }
  if (hints_.uikitSwitch) keepSwitchSize();
  // a select shows a hidden option while it is the chosen one
  if ((hints_.hidden && hints_.tag != "option") || hints_.collapseWhitespace || inputType_ == "hidden" ||
      (hints_.generated && !hints_.placeholder && !result.generatedContent))
    setKeyword("display", "none");
  result.containerType = containerType_;
  result.containsDocumentPaint = containment_ || containerType_ == "size" || containerType_ == "inline-size";
  result.overflowClip.containsPaint = containment_ & ContainPaint;
  const auto containmentDisplay = firstValue(records.get(Group::Box, PEACH_FIELD_display));
  const bool containmentBox = containmentDisplay != PEACH_ENUM_display_inline &&
      containmentDisplay != PEACH_ENUM_display_none && containmentDisplay != PEACH_ENUM_display_contents &&
      (containmentDisplay < PEACH_ENUM_display_table_row_group || containmentDisplay >= PEACH_ENUM_display_table_cell);
  result.cssContainingBlock = result.willChangeContainingBlock ||
      (containmentBox && (containment_ & (ContainLayout | ContainPaint))) ||
      std::ranges::any_of(result.filters, [](const auto& list) { return list && !list->empty(); });

  if ((containment_ & ContainSize)) setKeyword("container-type", "size");
  else if ((containment_ & ContainInline) && containerType_ != "size") setKeyword("container-type", "inline-size");
  else if (specifiesContainerType_) setKeyword("container-type", containerType_);
  if (hasOverflow_) {
    constexpr auto visible = PEACH_ENUM_overflow_visible, clip = PEACH_ENUM_overflow_clip;
    constexpr auto automatic = PEACH_ENUM_overflow_auto, scroll = PEACH_ENUM_overflow_scroll, hidden = PEACH_ENUM_overflow_hidden;
    const auto computed = [&](unsigned mode, unsigned cross) {
      if (cross == visible || cross == clip) return mode;
      return mode == visible ? unsigned(automatic) : mode == clip ? unsigned(hidden) : mode;
    };
    const auto x = computed(overflowX_, overflowY_), y = computed(overflowY_, overflowX_);
    const auto any = [x, y](unsigned mode) { return x == mode || y == mode; };
    records.set(Group::Box, PEACH_FIELD_overflowX, PEACH_STYLE_NUMBER, x);
    records.set(Group::Box, PEACH_FIELD_overflowY, PEACH_STYLE_NUMBER, y);
    records.set(Group::Box, PEACH_FIELD_overflow, PEACH_STYLE_NUMBER,
                any(scroll) ? scroll : any(automatic) ? automatic : any(hidden) ? hidden : any(clip) ? clip : visible);
  }
  blockify();
  double display = firstValue(records.get(Group::Box, PEACH_FIELD_display));
  if (display == PEACH_ENUM_display_table || display == PEACH_ENUM_display_inline_table) {
    if (text_.borderCollapse)
      records.set(Group::Box, PEACH_FIELD_borderCollapse, PEACH_STYLE_NUMBER, *text_.borderCollapse);
    if (text_.borderSpacing)
      records.set(Group::Box, PEACH_FIELD_borderSpacing, PEACH_STYLE_NUMBER, (*text_.borderSpacing)[0], (*text_.borderSpacing)[1]);
  }
  if (display == PEACH_ENUM_display_table_caption && text_.captionSide)
    records.set(Group::Box, PEACH_FIELD_captionSide, PEACH_STYLE_NUMBER, *text_.captionSide);
  if (display >= PEACH_ENUM_display_table && display < PEACH_ENUM_display_table_caption) {
    unsigned hidden = 0;
    for (size_t i = 0; i < sides.size(); ++i)
      if ((sideStyles_ ? (*sideStyles_)[i] : borderStyle_) == Stroke::Hidden) hidden |= 1u << i;
    if (hidden) records.set(Group::Box, PEACH_FIELD__tableHiddenBorders, PEACH_STYLE_NUMBER, hidden);
  }
  for (size_t side = 0; side < sides.size(); ++side)
    result.borderStrokes[side] = uint8_t(sideStyles_ ? (*sideStyles_)[side] : borderStyle_);
  result.outlineStroke = uint8_t(outlineStyle_);
  if (sideStyles_) {
    unsigned active = 0;
    const double width = firstValue(records.get(Group::Box, PEACH_FIELD_borderWidth), 3);
    for (size_t i = 0; i < sides.size(); ++i) {
      const auto side = (*sideStyles_)[i];
      const auto field = cssProperty(sides[i].width)->field;
      const double points = side == Stroke::None || side == Stroke::Hidden ? 0 : firstValue(records.get(Group::Box, field), width);
      records.set(Group::Box, field, PEACH_STYLE_NUMBER, points);
      if (points > 0) active |= 1u << static_cast<unsigned>(side);
    }
    if (std::has_single_bit(active)) borderStyle_ = static_cast<Stroke>(std::countr_zero(active));
  }
  if (borderStyle_ == Stroke::None || borderStyle_ == Stroke::Hidden) {
    for (auto field : {PEACH_FIELD_borderWidth, PEACH_FIELD_borderTopWidth, PEACH_FIELD_borderRightWidth,
                       PEACH_FIELD_borderBottomWidth, PEACH_FIELD_borderLeftWidth})
      records.erase(Group::Box, field);
  } else {
    setKeyword("border-style", strokeKeyword(borderStyle_));
    if (!records.get(Group::Box, PEACH_FIELD_borderWidth))
      records.set(Group::Box, PEACH_FIELD_borderWidth, PEACH_STYLE_NUMBER, 3);
    if (!records.get(Group::Paint, PEACH_FIELD_borderColor))
      records.set(Group::Paint, PEACH_FIELD_borderColor, PEACH_STYLE_NUMBER, current_[0], current_[1], current_[2], current_[3]);
    if (paint_ && paint_->visibleLayers && !paint_->visibleLayers->empty() &&
        std::all_of(paint_->background.begin(), paint_->background.end(), [](const auto& layers) { return layers.empty(); }))
      paint_->background[ComputedPaint::Size] = {"auto"};
  }
  shadeBorderSides();
  if (outlineStyle_ == Stroke::None || outlineStyle_ == Stroke::Hidden) records.erase(Group::Paint, PEACH_FIELD_outlineWidth);
  else {
    setKeyword("outline-style", strokeKeyword(outlineStyle_));
    if (!records.get(Group::Paint, PEACH_FIELD_outlineWidth))
      records.set(Group::Paint, PEACH_FIELD_outlineWidth, PEACH_STYLE_NUMBER, 3);
    if (!records.get(Group::Paint, PEACH_FIELD_outlineColor))
      records.set(Group::Paint, PEACH_FIELD_outlineColor, PEACH_STYLE_NUMBER, current_[0], current_[1], current_[2], current_[3]);
  }
  if (paint_) {
    for (auto& record : backgroundRecords(*paint_)) records.set(Group::Paint, record);
    if (paint_->borderImage)
      if (auto image = borderImageRecords(*paint_->borderImage)) records.set(Group::Paint, *image);
    if (!hints_.svg || paint_->fragmentMask().empty())
      if (auto mask = maskRecords(*paint_)) records.set(Group::Rare, *mask);
    result.paint = std::make_shared<const ComputedPaint>(std::move(*paint_));
  }
  if (!paintColors_.empty()) result.paintColors = std::make_shared<const std::map<uint32_t, PaintColorValue>>(std::move(paintColors_));
  if (result.shadows && !result.shadows->empty())
    records.set(Group::Paint, shadowRecords(*result.shadows, current_));
  const auto transforms = combinedTransforms(result);
  if (!transforms.empty()) records.set(Group::Rare, transforms);
  if (result.clipPath || result.clipRect) {
    const auto* position = records.get(Group::Box, PEACH_FIELD_position);
    const auto mode = firstValue(position, PEACH_ENUM_position_static);
    auto clip = result.clipPath.value_or("");
    if (result.clipRect && !result.clipRect->empty() &&
        (mode == PEACH_ENUM_position_absolute || mode == PEACH_ENUM_position_fixed))
      clip = "l " + *result.clipRect + '\n' + clip;
    if (clip.empty()) records.set(Group::Rare, PEACH_FIELD_clipPath, PEACH_STYLE_UNSET);
    else records.set(Group::Rare, textRecord(PEACH_FIELD_clipPath, clip));
  }
  auto justify = records.get(Group::Box, PEACH_FIELD_justifyContent);
  if (justify && justify->unit == PEACH_STYLE_NUMBER &&
      (justify->value[0] == PEACH_ENUM_justifyContent_left || justify->value[0] == PEACH_ENUM_justifyContent_right))
    setKeyword("direction", text_.rtl ? "rtl" : "ltr");
}

bool Compute::accepts(const AuthoredValue& authored) {
  const ResolvedDeclaration declaration{&authored, std::nullopt, false};
  textStyle({declaration});
  if (hints_.svg) svgStyle({declaration});
  return accepted_ || this->declaration(declaration);
}

}  // namespace

int svgPresentationAttributeIndex(std::string_view attr) {
  if (attr.empty()) return -1;
  switch (attr.front()) {
    case 'c':
      if (attr == "cx") return 4;
      if (attr == "cy") return 5;
      if (attr == "clip-rule") return int(kSvgPaintBase + 10);
      if (attr == "clip-path") return int(kSvgBoxBase + 1);
      if (attr == "color") return int(kSvgColorBit);
      return -1;
    case 'd':
      return attr == "display" ? int(kSvgBoxBase + 4) : -1;
    case 'f':
      if (attr == "fx") return 14;
      if (attr == "fy") return 15;
      if (attr == "fr") return 16;
      if (attr == "fill") return int(kSvgPaintBase + 0);
      if (attr == "fill-opacity") return int(kSvgPaintBase + 3);
      if (attr == "fill-rule") return int(kSvgPaintBase + 9);
      if (attr == "filter") return int(kSvgBoxBase + 0);
      return -1;
    case 'h':
      return attr == "height" ? 3 : -1;
    case 'm':
      if (attr == "mask-type") return int(kSvgPaintBase + 5);
      if (attr == "mask") return int(kSvgBoxBase + 2);
      return -1;
    case 'o':
      if (attr == "offset") return 13;
      if (attr == "opacity") return int(kSvgBoxBase + 3);
      if (attr == "overflow") return int(kSvgBoxBase + 5);
      return -1;
    case 'r':
      if (attr == "r") return 6;
      if (attr == "rx") return 7;
      if (attr == "ry") return 8;
      return -1;
    case 's':
      if (attr == "stroke") return int(kSvgPaintBase + 1);
      if (attr == "stroke-width") return int(kSvgPaintBase + 2);
      if (attr == "stroke-opacity") return int(kSvgPaintBase + 4);
      if (attr == "stroke-dasharray") return int(kSvgPaintBase + 6);
      if (attr == "stroke-dashoffset") return int(kSvgPaintBase + 7);
      if (attr == "stroke-linecap") return int(kSvgPaintBase + 11);
      if (attr == "stroke-linejoin") return int(kSvgPaintBase + 12);
      if (attr == "stroke-miterlimit") return int(kSvgPaintBase + 13);
      if (attr == "stop-color") return int(kSvgPaintBase + 14);
      if (attr == "stop-opacity") return int(kSvgPaintBase + 15);
      return -1;
    case 't':
      if (attr == "transform") return int(kSvgTransformBit);
      if (attr == "transform-origin") return int(kSvgTransformOriginBit);
      return -1;
    case 'v':
      return attr == "visibility" ? int(kSvgPaintBase + 8) : -1;
    case 'w':
      return attr == "width" ? 2 : -1;
    case 'x':
      if (attr == "x") return 0;
      if (attr == "x1") return 9;
      if (attr == "x2") return 11;
      return -1;
    case 'y':
      if (attr == "y") return 1;
      if (attr == "y1") return 10;
      if (attr == "y2") return 12;
      return -1;
    default:
      return -1;
  }
}

bool isSvgPresentationAttribute(std::string_view name) {
  return svgPresentationAttributeIndex(name) >= 0;
}

bool supportsDeclaration(std::string_view wireName, ValueView value) {
  const auto name = propertyName(wireName);
  value = trimValue(value);
  if (!validCustomValue(value)) return false;
  if (name.starts_with("--")) return name.size() > 2;
  if (value.empty()) return false;

  const auto physical = physicalProperty(name, false);
  const bool deferred = hasValueSubstitution(value);
  if (deferred && !validSubstitutionSyntax(value)) return false;
  const bool cssWide = deferred || word(value, "inherit") || word(value, "initial") ||
      word(value, "unset") || word(value, "revert") || word(value, "revert-layer");
  if (cssWide && (cssProperty(physical) || shorthandFor(physical))) return true;
  if (cssWide) {
    static const std::array initialTokens{ValueToken{Kind::Ident, "initial", 0, "initial"}};
    value = initialTokens;
  }

  StyleInputs inputs;
  inputs.lengths.lineHeight = 19.2;
  inputs.lengths.viewportWidth = inputs.lengths.viewportHeight = 100;
  inputs.lengths.containerWidth = inputs.lengths.containerHeight = 100;
  // perf: animated inline transforms can validate with the same parser without
  // building text, SVG and computed styles for every CSSOM write.
  if (name == "transform") {
    uint32_t reads = 0;
    return transformValue(name, value, inputs.lengths, reads, false).has_value();
  }
  StyleHints hints{.tag = "svg", .svg = true};
  SpecifiedValue parsed;
  const ParseValue parse = [&](const Property& property, ValueView tokens, bool number) -> const SpecifiedValue& {
    parsed = parseSpecified(property, tokens, number);
    return parsed;
  };
  return Compute(hints, nullptr, inputs, parse).accepts({name, ValueTokens(value.begin(), value.end()), false});
}

const peach_style_entry* ComputedStyle::entry(StyleGroup group, uint32_t field) const {
  const auto& records = this->group(group).entries;
  for (size_t at = 0; at < records.size();) {
    const auto& record = records[at];
    if (record.field >= field) return record.field == field ? &record : nullptr;
    const size_t span = peach_style_store::styleSpan<false>(&record, records.size() - at);
    if (!span) break;
    at += span;
  }
  return nullptr;
}

struct InlineStyleBase {
  std::shared_ptr<const uint8_t> epoch;
  MatchedCacheEntry matching;
  std::vector<AuthoredValue> inlineDeclarations;
  size_t inlineCount;

  InlineStyleBase(std::shared_ptr<const uint8_t> epoch, std::span<const ValueBlock> blocks,
                  const StyleHints& hints, const InputKey& key,
                  const std::shared_ptr<const ComputedStyle>& parent,
                  const std::shared_ptr<const ComputedStyle>& computed, size_t inlineCount)
      : epoch(std::move(epoch)), matching(blocks, hints, key, parent, computed), inlineCount(inlineCount) {}
};

namespace {
enum StyleCounter { kComputedHits, kComputedMisses, kParsedHits, kParsedMisses, kStyleCounterCount };
constexpr const char* kStyleCounterNames[kStyleCounterCount] = {
    "computedHits", "computedMisses", "parsedHits", "parsedMisses"};
uint64_t styleCounters[kStyleCounterCount]{};
}

void appendStyleCacheStats(std::string& out) {
  peach::diagnostics::appendCounters(out, kStyleCounterNames, styleCounters);
}

class ValueResolver::Cache {
 public:
  uint64_t nextIdentity = uint64_t(1) << 63;
  std::shared_ptr<const uint8_t> inlineEpoch = std::make_shared<const uint8_t>(0);
  std::unordered_map<uint64_t, std::vector<MaterializedBlock>> chunks;
  uint64_t lastChunkIdentity = 0;
  std::vector<MaterializedBlock>* lastChunk = nullptr;
  RecordMap scratch;
  std::array<ValueBlock, 48> matchedBlocks;
  std::array<std::shared_ptr<const ComputedStyle>, 2> textDefaults;

  ValueBlock materialize(const MatchedBlock& block, const AtomTable& atoms) {
    const uint64_t chunkId = block.chunk->identity;
    if (lastChunkIdentity != chunkId) {
      auto& entries = chunks[chunkId];
      if (entries.size() < block.chunk->blocks.size()) entries.resize(block.chunk->blocks.size());
      lastChunkIdentity = chunkId;
      lastChunk = &entries;
    }
    auto& slot = (*lastChunk)[block.index];
    if (slot.identity) {
      return {slot.identity, slot.declarations, block.position, slot.hasRollback,
              slot.preResolved.empty() ? nullptr : slot.preResolved.data(), slot.hasCustom};
    }
    slot.identity = nextIdentity++;
    const auto decls = block.declarations();
    slot.declarations.reserve(decls.size());
    slot.preResolved.reserve(decls.size());
    const LengthContext zeroLengths{};
    for (const auto& declaration : decls) {
      auto value = valueFromRuleTokens(declaration.tokens.in(block.chunk->tokens), atoms);
      if (!value) continue;
      const bool hasSub = hasValueSubstitution(*value);
      if (hasSub && !validSubstitutionSyntax(*value)) continue;
      slot.hasRollback |= rollbackKeyword(*value);
      auto name = propertyName(atoms.text(declaration.name));
      PreResolvedDeclaration pre;
      pre.hasSubstitution = hasSub;
      pre.isCustom = name.starts_with("--");
      slot.hasCustom |= pre.isCustom;
      if (!pre.isCustom && !hasSub) {
        const auto physLtr = physicalProperty(name, false);
        const auto physRtl = physicalProperty(name, true);
        pre.isLogical = (physLtr != name || physRtl != name);
        if (!pre.isLogical) {
          pre.property = cssProperty(name);
          if (pre.property && !word(*value, "inherit") && !word(*value, "initial") && !word(*value, "unset")) {
            auto spec = parseSpecified(*pre.property, trimValue(*value), false);
            if (isPlainConstantProperty(name) && hasOnlyConstantTokens(*value)) {
              uint32_t deps = 0;
              if (auto resolved = resolveProperty(*pre.property, spec, zeroLengths, deps, black, false);
                  resolved && resolved->size() == 1 && deps == 0) {
                pre.hasConstant = true;
                pre.group = pre.property->group;
                pre.constant = resolved->front();
              }
            }
            if (!pre.hasConstant) pre.specified = std::move(spec);
          }
        }
      }
      slot.declarations.push_back({std::move(name), std::move(*value)});
      slot.preResolved.push_back(std::move(pre));
    }
    return {slot.identity, slot.declarations, block.position, slot.hasRollback,
            slot.preResolved.empty() ? nullptr : slot.preResolved.data(), slot.hasCustom};
  }

  std::unordered_multimap<uint64_t, std::shared_ptr<const InlineStyleBase>> matched, inlineMatched;
  unsigned svgInsertions = 0;
  struct ParsedEntry { const Property* property; SpecifiedValue value; };
  std::unordered_multimap<uint64_t, ParsedEntry> parsed;
  std::unordered_multimap<uint64_t, std::weak_ptr<const ComputedGroup>> groups;
  size_t parsedSize = 0;

  const SpecifiedValue& parse(const Property& property, ValueView tokens, bool inlineNumber) {
    tokens = trimValue(tokens);
    const uint64_t hash = mix(valueHash(tokens), (uint64_t(property.field) << 1) | inlineNumber);
    const auto [begin, end] = parsed.equal_range(hash);
    for (auto it = begin; it != end; ++it) {
      const auto& entry = it->second.value;
      if (it->second.property == &property && inlineNumber == entry.inlineNumber &&
          std::equal(tokens.begin(), tokens.end(), entry.tokens.begin(), entry.tokens.end())) {
        ++styleCounters[kParsedHits];
        return entry;
      }
    }
    ++styleCounters[kParsedMisses];
    if (parsed.size() >= 8192 || parsedSize + tokens.size() > 131072) {
      parsed.clear();
      parsedSize = 0;
    }
    parsedSize += tokens.size();
    return parsed.emplace(hash, ParsedEntry{&property, parseSpecified(property, tokens, inlineNumber)})->second.value;
  }

  std::shared_ptr<const ComputedGroup> share(Records&& entries, const ComputedText* text) {
    const uint64_t hash = entries.empty() ? uint64_t(text != nullptr) :
        textHash(text != nullptr, {reinterpret_cast<const char*>(entries.data()), entries.size() * sizeof(peach_style_entry)});
    if (groups.size() >= 8192) groups.clear();
    auto [begin, end] = groups.equal_range(hash);
    for (auto it = begin; it != end;) {
      if (auto current = it->second.lock()) {
        if (bool(current->text) == bool(text) && (!text || *current->text == *text) &&
            equalRecords(current->entries, entries)) return current;
        ++it;
      } else it = groups.erase(it);
    }
    auto result = std::make_shared<ComputedGroup>(std::move(entries),
        text ? std::make_unique<const ComputedText>(*text) : nullptr);
    groups.emplace(hash, result);
    return result;
  }
};

ValueResolver::ValueResolver() : cache_(std::make_unique<Cache>()) {}
ValueResolver::~ValueResolver() = default;
void ValueResolver::clearMatched() {
  cache_->matched.clear();
  cache_->inlineMatched.clear();
  cache_->chunks.clear();
  cache_->lastChunkIdentity = 0;
  cache_->lastChunk = nullptr;
  cache_->inlineEpoch = std::make_shared<const uint8_t>(0);
}

void ValueResolver::retireBlocks(const SheetChunk& chunk) {
  if (cache_->lastChunkIdentity == chunk.identity) {
    cache_->lastChunkIdentity = 0;
    cache_->lastChunk = nullptr;
  }
  cache_->chunks.erase(chunk.identity);
}

std::shared_ptr<const ComputedStyle> ValueResolver::computeMatched(
    std::span<const MatchedBlock> blocks, const AtomTable& atoms, const StyleHints& hints,
    const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs,
    const ComputedStyle* previous, const InlineStyle* inlineStyle) {
  const auto inlineBlock = [&](std::span<const AuthoredValue> values, bool important) {
    return ValueBlock{0, values, {UINT32_MAX, CascadeOrigin::Author, important, true},
                      inlineStyle->hasRollback, nullptr, inlineStyle->hasCustom};
  };
  if (inlineStyle && inlineStyle->hasImportant) {
    std::vector<AuthoredValue> normalInline, importantInline;
    for (const auto& declaration : inlineStyle->declarations)
      (declaration.important ? importantInline : normalInline).push_back(declaration);
    std::vector<ValueBlock> ordered;
    ordered.reserve(blocks.size() + 2);
    auto it = blocks.begin();
    for (; it != blocks.end() && !it->position.important; ++it)
      ordered.push_back(cache_->materialize(*it, atoms));
    if (!normalInline.empty())
      ordered.push_back(inlineBlock(normalInline, false));
    for (; it != blocks.end() && it->position.origin == CascadeOrigin::Author; ++it)
      ordered.push_back(cache_->materialize(*it, atoms));
    ordered.push_back(inlineBlock(importantInline, true));
    for (; it != blocks.end(); ++it)
      ordered.push_back(cache_->materialize(*it, atoms));
    return computeUncached(ordered, hints, parent, inputs, previous);
  }
  auto& local = cache_->matchedBlocks;
  std::vector<ValueBlock> overflow;
  const size_t count = blocks.size() + (inlineStyle != nullptr);
  if (count > local.size()) overflow.resize(count);
  auto adapted = std::span(overflow.empty() ? local.data() : overflow.data(), count);
  if (!inlineStyle) {
    std::ranges::transform(blocks, adapted.begin(), [&](const auto& block) { return cache_->materialize(block, atoms); });
    return compute(adapted, hints, parent, inputs, previous);
  }
  const auto important = std::ranges::find_if(blocks, [](const MatchedBlock& block) {
    return block.position.important;
  });
  auto target = adapted.begin();
  for (auto it = blocks.begin(); it != important; ++it) *target++ = cache_->materialize(*it, atoms);
  const auto declarations = std::span(inlineStyle->declarations);
  *target++ = inlineBlock(declarations, false);
  for (auto it = important; it != blocks.end(); ++it) *target++ = cache_->materialize(*it, atoms);
  if (hints.svg || hints.generated || hints.tag == "#text" || important != blocks.end() || inlineStyle->hasRollback)
    return computeUncached(adapted, hints, parent, inputs, previous);
  if (!previous || inlineStyle->suffixStart == declarations.size() || hints.tag == "#rn")
    return computeCached(adapted, hints, parent, inputs, previous, inlineStyle);

  std::optional<Records> transform;
  std::optional<peach_style_entry> opacity;
  std::optional<Color> background, color;
  uint32_t reads = 0;
  for (const auto& declaration : declarations.subspan(inlineStyle->suffixStart)) {
    if (hasValueSubstitution(declaration.tokens))
      return computeUncached(adapted, hints, parent, inputs, previous);
    if (declaration.name == "transform") {
      const auto absolute = std::ranges::all_of(declaration.tokens, [](const ValueToken& token) {
        return token.kind != Kind::Dimension || cssEqual(token.text, "px") || cssEqual(token.text, "deg") ||
          cssEqual(token.text, "grad") || cssEqual(token.text, "rad") || cssEqual(token.text, "turn");
      });
      if (!absolute) return computeUncached(adapted, hints, parent, inputs, previous);
      transform = transformValue(declaration.name, declaration.tokens, inputs.lengths, reads,
                                 declaration.inlineNumber);
      if (!transform) return computeUncached(adapted, hints, parent, inputs, previous);
    } else if (declaration.name == "opacity") {
      if (declaration.tokens.size() != 1 ||
          (declaration.tokens.front().kind != Kind::Number &&
           declaration.tokens.front().kind != Kind::Percentage))
        return computeUncached(adapted, hints, parent, inputs, previous);
      const auto& token = declaration.tokens.front();
      if (!std::isfinite(token.number)) return computeUncached(adapted, hints, parent, inputs, previous);
      const double value = std::clamp(token.number / (token.kind == Kind::Percentage ? 100 : 1), 0.0, 1.0);
      opacity = peach_style_entry{PEACH_FIELD_opacity, PEACH_STYLE_NUMBER, {value, 0, 0, 0}};
    } else {
      // a background decides whether the system draws the button
      if (hints.systemButton && declaration.name != "color")
        return computeCached(adapted, hints, parent, inputs, previous, inlineStyle);
      if (std::ranges::any_of(declaration.tokens, [](const ValueToken& token) {
            return token.kind == Kind::Ident && cssEqual(token.text, "currentcolor");
          })) return computeUncached(adapted, hints, parent, inputs, previous);
      auto& result = declaration.name == "color" ? color : background;
      result = inlineColor(declaration.tokens);
      if (!result) result = resolveColor(declaration.tokens, black, inputs.dark, reads);
      if (!result) return computeUncached(adapted, hints, parent, inputs, previous);
    }
  }
  if (reads) return computeUncached(adapted, hints, parent, inputs, previous);
  adapted.back().declarations = declarations.first(inlineStyle->suffixStart);
  std::shared_ptr<const ComputedStyle> base;
  const InputKey key(inputs);
  if (inlineStyle->base && inlineStyle->base->epoch == cache_->inlineEpoch &&
      inlineStyle->base->inlineCount == inlineStyle->suffixStart &&
      matchesComputed(inlineStyle->base->matching, adapted, hints, parent, inputs, key)) {
    ++styleCounters[kComputedHits];
    base = inlineStyle->base->matching.computed;
  } else {
    inlineStyle->base.reset();
    base = computeCached(adapted, hints, parent, inputs, previous, inlineStyle);
  }
  // the base can bake currentcolor into paint, filters and text styles.
  if (color && (!base->group(Group::Paint).entries.empty() || !base->group(Group::Rare).entries.empty() ||
      base->paint || base->animatedBackground || base->paintColors || base->text().specifiesShadow ||
      base->entry(Group::Inherited, PEACH_FIELD_textFillColor))) {
    adapted.back().declarations = declarations;
    return computeUncached(adapted, hints, parent, inputs, previous);
  }
  auto style = std::make_shared<ComputedStyle>(*base);
  if (color) {
    const auto& [r, g, b, a] = *color;
    const peach_style_entry entry{PEACH_FIELD_color, PEACH_STYLE_NUMBER, {r, g, b, a}};
    const auto& inherited = base->group(Group::Inherited);
    if (previous && previous->group(Group::Inherited).text && inherited.text &&
        *previous->group(Group::Inherited).text == *inherited.text &&
        sameAfterReplace(previous->group(Group::Inherited).entries, inherited.entries,
                         entry.field, std::span(&entry, 1))) {
      style->groups[static_cast<size_t>(Group::Inherited)] =
          previous->groups[static_cast<size_t>(Group::Inherited)];
    } else {
      style->groups[static_cast<size_t>(Group::Inherited)] =
          cache_->share(replacingComputedField(inherited, entry.field, std::span(&entry, 1)), inherited.text.get());
    }
    style->declaresColor = true;
  }
  if (transform) {
    const auto individual = std::span(style->transforms).first(style->transforms.size() - 1);
    const bool combines = std::ranges::any_of(individual, [](const auto& list) { return list && !list->empty(); });
    if (!combines && base->group(Group::Rare).entries.empty()) {
      if (previous && equalRecords(previous->group(Group::Rare).entries, *transform)) {
        const auto& prior = previous->groups[static_cast<size_t>(Group::Rare)];
        style->transforms.back() = std::shared_ptr<const Records>(prior, &prior->entries);
        style->groups[static_cast<size_t>(Group::Rare)] = prior;
      } else {
        auto group = std::make_shared<ComputedGroup>();
        group->entries = std::move(*transform);
        style->transforms.back() = std::shared_ptr<const Records>(group, &group->entries);
        style->groups[static_cast<size_t>(Group::Rare)] = std::move(group);
      }
    } else {
      style->transforms.back() = std::make_shared<const Records>(std::move(*transform));
      if (combines) {
        replaceComputedField(*style, Group::Rare, PEACH_FIELD_transform, combinedTransforms(*style));
      } else if (previous && sameAfterReplace(previous->group(Group::Rare).entries,
                                              base->group(Group::Rare).entries,
                                              PEACH_FIELD_transform, *style->transforms.back())) {
        style->groups[static_cast<size_t>(Group::Rare)] = previous->groups[static_cast<size_t>(Group::Rare)];
      } else {
        replaceComputedField(*style, Group::Rare, PEACH_FIELD_transform, *style->transforms.back());
      }
    }
  }
  if (opacity && !background) {
    if (previous && sameAfterReplace(previous->group(Group::Paint).entries, base->group(Group::Paint).entries,
                                     opacity->field, std::span(&*opacity, 1))) {
      style->groups[static_cast<size_t>(Group::Paint)] = previous->groups[static_cast<size_t>(Group::Paint)];
    } else {
      replaceComputedField(*style, Group::Paint, opacity->field, std::span(&*opacity, 1));
    }
  } else if (background && !opacity) {
    const auto& [r, g, b, a] = *background;
    const peach_style_entry entry{PEACH_FIELD_backgroundColor, PEACH_STYLE_NUMBER, {r, g, b, a}};
    if (previous && sameAfterReplace(previous->group(Group::Paint).entries, base->group(Group::Paint).entries,
                                     entry.field, std::span(&entry, 1))) {
      style->groups[static_cast<size_t>(Group::Paint)] = previous->groups[static_cast<size_t>(Group::Paint)];
    } else {
      replaceComputedField(*style, Group::Paint, entry.field, std::span(&entry, 1));
    }
    if (base->paintColors && base->paintColors->contains(entry.field)) {
      auto colors = std::make_shared<std::map<uint32_t, PaintColorValue>>(*base->paintColors);
      colors->erase(entry.field);
      style->paintColors = colors->empty() ? nullptr : std::move(colors);
    }
  } else {
    if (opacity) replaceComputedField(*style, Group::Paint, opacity->field, std::span(&*opacity, 1));
    if (background) {
      const auto& [r, g, b, a] = *background;
      const peach_style_entry entry{PEACH_FIELD_backgroundColor, PEACH_STYLE_NUMBER, {r, g, b, a}};
      replaceComputedField(*style, Group::Paint, entry.field, std::span(&entry, 1));
      if (base->paintColors && base->paintColors->contains(entry.field)) {
        auto colors = std::make_shared<std::map<uint32_t, PaintColorValue>>(*base->paintColors);
        colors->erase(entry.field);
        style->paintColors = colors->empty() ? nullptr : std::move(colors);
      }
    }
  }
  return style;
}

std::shared_ptr<const ComputedStyle> ValueResolver::computeTransient(
    std::span<const MatchedBlock> blocks, const AtomTable& atoms, const StyleHints& hints,
    const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs) {
  std::vector<ValueBlock> materialized;
  materialized.reserve(blocks.size());
  for (const auto& block : blocks) materialized.push_back(cache_->materialize(block, atoms));
  return computeUncached(materialized, hints, parent, inputs, nullptr);
}

std::shared_ptr<const ComputedStyle> ValueResolver::compute(
    std::span<const ValueBlock> blocks, const StyleHints& hints,
    const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs,
    const ComputedStyle* previous) {
  return computeCached(blocks, hints, parent, inputs, previous, nullptr);
}

std::shared_ptr<const ComputedStyle> ValueResolver::computeCached(
    std::span<const ValueBlock> blocks, const StyleHints& hints,
    const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs,
    const ComputedStyle* previous, const InlineStyle* inlineStyle) {
  const InputKey inputKey(inputs);
  const auto inlineDeclarations = inlineStyle ? blocks.back().declarations : std::span<const AuthoredValue>{};
  if (inlineStyle && inlineStyle->interned && inlineStyle->base &&
      inlineStyle->base->epoch == cache_->inlineEpoch &&
      inlineStyle->base->inlineCount == inlineDeclarations.size() &&
      matchesComputed(inlineStyle->base->matching, blocks, hints, parent, inputs, inputKey)) {
    ++styleCounters[kComputedHits];
    return inlineStyle->base->matching.computed;
  }
  const auto inherited = inheritedKey(parent);
  const auto variables = variablesKey(parent);
  uint64_t hash = mix(mix(hintsHash(hints), reinterpret_cast<uintptr_t>(inherited)),
                      reinterpret_cast<uintptr_t>(variables));
  for (const auto& block : blocks) hash = mix(hash, blockIdentity(block));
  constexpr size_t maxSharedInlineBytes = 512;
  size_t inlineBytes = 0;
  if (inlineStyle) {
    if (inlineStyle->inlineSummaryCount != inlineDeclarations.size()) {
      size_t bytes = 0;
      uint64_t inlineHash = 0;
      for (const auto& declaration : inlineDeclarations) {
        bytes += declaration.name.size();
        for (const auto& token : declaration.tokens)
          bytes += sizeof(ValueToken) + token.text.size() + token.spelling.size();
        if (bytes > maxSharedInlineBytes) break;
        inlineHash = mix(textHash(inlineHash, declaration.name), declaration.inlineNumber);
        inlineHash = mix(inlineHash, valueHash(declaration.tokens));
      }
      inlineStyle->inlineBytes = bytes;
      inlineStyle->inlineHash = inlineHash;
      inlineStyle->inlineSummaryCount = inlineDeclarations.size();
    }
    inlineBytes = inlineStyle->inlineBytes;
    if (inlineBytes <= maxSharedInlineBytes) hash = mix(hash, inlineStyle->inlineHash);
  }
  auto& matched = inlineStyle ? cache_->inlineMatched : cache_->matched;
  const bool share = inlineBytes <= maxSharedInlineBytes;
  if (share) {
    const auto [begin, end] = matched.equal_range(hash);
    for (auto it = begin; it != end; ++it) {
      const auto& entry = it->second;
      if (!std::ranges::equal(inlineDeclarations, entry->inlineDeclarations,
            [](const AuthoredValue& left, const AuthoredValue& right) {
              return left.name == right.name && left.inlineNumber == right.inlineNumber &&
                  left.tokens == right.tokens;
            })) continue;
      if (!matchesComputed(entry->matching, blocks, hints, parent, inputs, inputKey)) continue;
      if (inlineStyle) inlineStyle->base = entry;
      ++styleCounters[kComputedHits];
      return entry->matching.computed;
    }
  }
  ++styleCounters[kComputedMisses];
  auto computed = computeUncached(blocks, hints, parent, inputs, previous);
  if (!(computed->dependencies.bits & (AttributeValue | ContainerWidth | ContainerHeight))) {
    auto entry = std::make_shared<InlineStyleBase>(cache_->inlineEpoch, blocks, hints, inputKey, parent, computed,
                                                  inlineDeclarations.size());
    if (inlineStyle) inlineStyle->base = entry;
    if (share) {
      // perf: remounting an svg gets new presentation ids once its last copy
      // goes away. trim cache-only styles in batches, keeping live rows shared.
      if (hints.svgPresentation && ++cache_->svgInsertions % 256 == 0)
        std::erase_if(matched, [](const auto& item) {
          const auto& match = item.second->matching;
          return match.hints.view.svgPresentation && match.computed.use_count() == 1;
        });
      if (matched.size() >= (inlineStyle ? 2048 : 4096)) matched.clear();
      entry->inlineDeclarations.assign(inlineDeclarations.begin(), inlineDeclarations.end());
      matched.emplace(hash, std::move(entry));
    }
  }
  return computed;
}

std::shared_ptr<const ComputedStyle> ValueResolver::computeUncached(
    std::span<const ValueBlock> blocks, const StyleHints& hints,
    const std::shared_ptr<const ComputedStyle>& parent, const StyleInputs& inputs,
    const ComputedStyle* previous) {
  if (blocks.empty() && parent && parent->inheritedGroupPtr() && hints.tag == "#text" &&
      hints == StyleHints{.tag = "#text", .hidden = hints.hidden, .collapseWhitespace = hints.collapseWhitespace}) {
    const bool hidden = hints.hidden || hints.collapseWhitespace;
    auto& defaults = cache_->textDefaults[hidden];
    if (!defaults) defaults = computeUncached({}, hints, {}, StyleInputs{}, nullptr);
    auto computed = std::make_shared<ComputedStyle>(*defaults);
    constexpr auto inherited = static_cast<size_t>(Group::Inherited);
    computed->groups[inherited] = parent->inheritedGroupPtr();
    computed->rootFontSize = inputs.lengths.rootFontSize;
    computed->rootLineHeight = inputs.lengths.rootLineHeight;
    computed->rootFontUsesPlatform = inputs.query.rootFontUsesPlatform;
    if (computed->text().followsColorSchemePreference()) computed->dependencies.bits |= ColorScheme;
    computed->variables = computeVariables(parent->variables, {}, inputs.registration, inputs.functions,
                                          inputs.query, computed->dependencies);
    return computed;
  }
  ParseValue parse = [&](const Property& property, ValueView value, bool inlineNumber) -> const SpecifiedValue& {
    return cache_->parse(property, value, inlineNumber);
  };
  Compute computation(hints, parent.get(), inputs, parse);
  computation.records = std::exchange(cache_->scratch, {});
  computation.apply(blocks);
  for (size_t i = 0; i < groupCount; ++i) {
    auto& records = computation.records.groups[i];
    const auto* text = i == static_cast<size_t>(Group::Inherited) ? &computation.text() : nullptr;
    if (previous) {
      const auto& prior = previous->groups[i];
      if ((!text || *prior->text == *text) &&
          (records.inherited == prior.get() || equalRecords(records.view(), prior->entries))) {
        computation.result.groups[i] = prior;
        continue;
      }
    }
    if (records.inherited && text && *records.inherited->text == *text) {
      computation.result.groups[i] = parent->inheritedGroupPtr();
      continue;
    }
    if (records.inherited) records.entries = records.inherited->entries;
    computation.result.groups[i] = cache_->share(std::move(records.entries), text);
  }
  for (auto& group : computation.records.groups) {
    group.fields.clear();
    group.entries.clear();
    group.inherited = nullptr;
  }
  cache_->scratch = std::move(computation.records);
  return std::make_shared<ComputedStyle>(std::move(computation.result));
}

bool sameSvgPaint(const SvgPaint* before, const SvgPaint* after) {
  return before == after || (before && after && *before == *after);
}

bool ComputedStyle::canReuseWithParent(const ComputedStyle* before, const ComputedStyle* after) const {
  if (before == after) return true;
  if (!before || !after || explicitInheritance || before->inheritedGroupPtr() != after->inheritedGroupPtr() ||
      !sameSvgPaint(before->svgPaint.get(), after->svgPaint.get()) ||
      before->variables != after->variables || before->rootFontSize != after->rootFontSize ||
      before->rootLineHeight != after->rootLineHeight || before->rootFontUsesPlatform != after->rootFontUsesPlatform)
    return false;
  const auto* previousDisplay = before->entry(Group::Box, PEACH_FIELD_display);
  const auto* currentDisplay = after->entry(Group::Box, PEACH_FIELD_display);
  return bool(previousDisplay) == bool(currentDisplay) &&
    (!previousDisplay || previousDisplay->value[0] == currentDisplay->value[0]);
}

void appendStyleChanges(const ComputedStyle* before, const ComputedStyle& after, Records& changes) {
  if (before == &after) return;
  if (!before) {
    size_t total = 0;
    for (size_t i = 0; i < groupCount; ++i) total += after.groups[i]->entries.size();
    changes.reserve(changes.size() + total);
  }
  for (size_t i = 0; i < groupCount; ++i) {
    if (before && before->groups[i] == after.groups[i]) continue;
    const auto& next = after.groups[i]->entries;
    if (!before || before->groups[i]->entries.empty()) {
      changes.insert(changes.end(), next.begin(), next.end());
      continue;
    }
    const auto& previous = before->groups[i]->entries;
    size_t a = 0, b = 0;
    while (a < previous.size() || b < next.size()) {
      const auto* old = a < previous.size() ? &previous[a] : nullptr;
      const auto* value = b < next.size() ? &next[b] : nullptr;
      if (old && (!value || old->field < value->field)) {
        changes.push_back({old->field, PEACH_STYLE_UNSET, {}});
        a += fieldSpan({old, previous.size() - a});
      } else {
        const size_t span = fieldSpan({value, next.size() - b});
        size_t oldSpan = 0;
        if (old && old->field == value->field) {
          oldSpan = fieldSpan({old, previous.size() - a});
          a += oldSpan;
        }
        if (!oldSpan || (span == 1 && oldSpan == 1
            ? std::memcmp(old, value, sizeof(peach_style_entry)) != 0
            : !equalRecords({old, oldSpan}, {value, span})))
          changes.insert(changes.end(), value, value + span);
        b += span;
      }
    }
  }
}

}  // namespace peach::css
