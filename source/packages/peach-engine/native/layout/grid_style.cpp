#include "grid_layout.h"
#include "layout.h"
#include "style_record.h"
#include "../core/style/style_entries.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <unordered_map>

namespace peach_grid {
namespace {

using Kind = BreadthKind;
using A = Alignment;
constexpr int kTrackLimit = 10000;
struct Record {
  Style container;
  ItemStyle item;
  uint16_t sparse = 0;
  bool common = false;
};
std::unordered_map<int32_t, Record> records;

bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

std::string_view trim(std::string_view value) {
  while (!value.empty() && space(value.front())) value.remove_prefix(1);
  while (!value.empty() && space(value.back())) value.remove_suffix(1);
  return value;
}

std::string_view token(std::string_view& input, char separator = ' ') {
  input = trim(input);
  size_t end = 0;
  int depth = 0;
  for (; end < input.size(); ++end) {
    const char c = input[end];
    if (!depth && (separator == ' ' ? space(c) || (c == '[' && end) : c == separator)) break;
    if (c == '\\' && end + 1 < input.size()) ++end;
    else if (c == '(' || c == '[') ++depth;
    else if (c == ')' || c == ']') {
      --depth;
      if (separator == ' ' && !depth && c == ']') { ++end; break; }
    }
  }
  const auto result = trim(input.substr(0, end));
  input.remove_prefix(std::min(input.size(), end + (separator != ' ')));
  return result;
}

int integer(std::string_view value) {
  if (!value.empty() && value.front() == '+') value.remove_prefix(1);
  int number = 0;
  const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
  if (result.ptr != value.data() + value.size()) return 0;
  if (result.ec == std::errc::result_out_of_range)
    return value.front() == '-' ? -kTrackLimit : kTrackLimit;
  return std::clamp(number, -kTrackLimit, kTrackLimit);
}

bool lengthPercentage(std::string_view value, Breadth& out);

bool length(std::string_view value, Breadth& out, bool signedLength = false) {
  Kind kind = Kind::Point;
  if (value.ends_with("px")) value.remove_suffix(2);
  else if (value.ends_with('%')) { kind = Kind::Percent; value.remove_suffix(1); }
  else if (value.ends_with("fr")) { kind = Kind::Fraction; value.remove_suffix(2); }
  else if (value != "0") return false;
  const std::string number(value);
  char* end;
  const double scalar = std::strtod(number.c_str(), &end);
  if (number.empty() || end != number.data() + number.size() || !std::isfinite(scalar) ||
      (!signedLength && scalar < 0))
    return false;
  out = {kind, kind == Kind::Percent ? scalar / 100 : scalar};
  return true;
}

bool term(std::string_view value, Breadth& out) {
  return (length(value, out, true) || lengthPercentage(value, out)) && out.kind != Kind::Fraction;
}

bool comparison(std::string_view value, Breadth& out) {
  const auto open = value.find('(');
  const auto name = value.substr(0, open);
  if (open == std::string_view::npos || !value.ends_with(')') || (name != "min" && name != "max" && name != "clamp"))
    return false;
  value = value.substr(open + 1, value.size() - open - 2);
  std::vector<Breadth> parts;
  while (!trim(value).empty())
    if (!term(token(value, ','), parts.emplace_back())) return false;
  if (parts.empty() || (name == "clamp" && parts.size() != 3)) return false;
  out = {Kind::Percent};
  out.calculation = std::make_shared<const std::function<double(double)>>(
      [parts = std::move(parts), op = name[1]](double available) {
        double used = parts[0].resolve(available);
        if (op == 'l') return std::max(used, std::min(parts[1].resolve(available), parts[2].resolve(available)));
        for (const auto& part : parts)
          used = op == 'i' ? std::min(used, part.resolve(available)) : std::max(used, part.resolve(available));
        return used;
      });
  return true;
}

bool lengthPercentage(std::string_view value, Breadth& out) {
  if (comparison(value, out)) return true;
  if (!value.starts_with("calc(") || !value.ends_with(')')) return length(value, out);
  value = value.substr(5, value.size() - 6);
  double points = 0, percent = 0;
  bool hasPercent = false;
  std::vector<std::pair<int, Breadth>> compared;
  for (int sign = 1;;) {
    Breadth part;
    if (!term(token(value), part)) return false;
    if (part.calculation) compared.push_back({sign, part});
    else if (part.kind == Kind::Percent) {
      hasPercent = true;
      percent += sign * part.value;
      points += sign * part.offset;
    } else points += sign * part.value;
    const auto op = token(value);
    if (op.empty()) break;
    if (op != "+" && op != "-") return false;
    sign = op == "+" ? 1 : -1;
  }
  out = hasPercent || !compared.empty() ? Breadth{Kind::Percent, percent, points} : Breadth{Kind::Point, points};
  if (!compared.empty())
    out.calculation = std::make_shared<const std::function<double(double)>>(
        [compared = std::move(compared), percent, points](double available) {
          double used = percent * available + points;
          for (const auto& [sign, part] : compared) used += sign * part.resolve(available);
          return used;
        });
  return true;
}

bool breadth(std::string_view value, Breadth& out) {
  if (value == "auto") out = {Kind::Auto};
  else if (value == "min-content") out = {Kind::MinContent};
  else if (value == "max-content") out = {Kind::MaxContent};
  else return lengthPercentage(value, out);
  return true;
}

bool track(std::string_view value, Track& out) {
  if (value.starts_with("minmax(") && value.ends_with(')')) {
    value = value.substr(7, value.size() - 8);
    const auto min = token(value, ',');
    return breadth(min, out.min) && out.min.kind != Kind::Fraction && breadth(trim(value), out.max);
  }
  if (value.starts_with("fit-content(") && value.ends_with(')')) {
    value = trim(value.substr(12, value.size() - 13));
    if (!lengthPercentage(value, out.max) || out.max.kind == Kind::Fraction) return false;
    out.max.kind = out.max.kind == Kind::Percent ? Kind::FitContentPercent : Kind::FitContent;
    return true;
  }
  if (!breadth(value, out.max)) return false;
  if (out.max.kind != Kind::Fraction) out.min = out.max;
  return true;
}

bool lineNames(std::string_view names, std::vector<NamedLine>& out, int index) {
  if (!names.starts_with('[') || !names.ends_with(']')) return false;
  names = names.substr(1, names.size() - 2);
  for (auto name = token(names); !name.empty(); name = token(names))
    out.push_back({index, std::string(name)});
  return true;
}

bool tracks(std::string_view input, TrackList& out, bool allowNames, bool allowRepeat) {
  for (auto term = token(input); !term.empty(); term = token(input)) {
    if (allowNames && lineNames(term, out.names, static_cast<int>(out.tracks.size()))) continue;
    if (term.starts_with("repeat(") && term.ends_with(')') && allowRepeat) {
      term = term.substr(7, term.size() - 8);
      const auto count = token(term, ',');
      const bool automatic = count == "auto-fill" || count == "auto-fit";
      if (automatic && out.repeatTracks) return false;
      TrackList group;
      if (!tracks(term, group, true, false) || group.tracks.empty()) return false;
      const int size = static_cast<int>(group.tracks.size());
      const int copies = automatic ? 1 : integer(count);
      if (copies <= 0) return false;
      if (automatic) {
        out.repeatStart = static_cast<int>(out.tracks.size());
        out.repeatTracks = size;
        out.autoFit = count == "auto-fit";
        out.repeatNames = std::move(group.names);
      }
      for (int copy = 0; copy < copies && out.tracks.size() < kTrackLimit; ++copy) {
        const int start = static_cast<int>(out.tracks.size());
        const int take = std::min(size, kTrackLimit - start);
        out.tracks.insert(out.tracks.end(), group.tracks.begin(), group.tracks.begin() + take);
        for (const auto& line : group.names)
          if (line.index <= take) out.names.push_back({start + line.index, line.name});
      }
      continue;
    }
    Track next;
    if (!track(term, next)) return false;
    if (out.tracks.size() < kTrackLimit) out.tracks.push_back(next);
  }
  return true;
}

bool subgridNames(std::string_view input, TrackList& out) {
  const int limit = kTrackLimit + 1;
  for (auto term = token(input); !term.empty() && out.subgridLines < limit; term = token(input)) {
    if (lineNames(term, out.names, out.subgridLines)) {
      ++out.subgridLines;
      continue;
    }
    if (!term.starts_with("repeat(") || !term.ends_with(')')) return false;
    term = term.substr(7, term.size() - 8);
    const auto count = token(term, ',');
    std::vector<NamedLine> group;
    int lines = 0;
    for (auto list = token(term); !list.empty(); list = token(term), ++lines)
      if (!lineNames(list, group, lines)) return false;
    if (!lines) return false;
    if (count == "auto-fill") {
      if (out.repeatTracks) return false;
      out.repeatStart = out.subgridLines;
      out.repeatTracks = lines;
      out.repeatNames = std::move(group);
      continue;
    }
    const int copies = integer(count);
    if (copies <= 0) return false;
    for (int i = 0; i < copies && out.subgridLines < limit; ++i) {
      for (const auto& line : group)
        if (out.subgridLines + line.index < limit)
          out.names.push_back({out.subgridLines + line.index, line.name});
      out.subgridLines += lines;
    }
  }
  return true;
}

TrackList parseTracks(std::string_view value, bool implicit) {
  TrackList out;
  auto rest = value;
  if (!implicit && token(rest) == "subgrid") {
    out.subgrid = true;
    if (!subgridNames(rest, out)) return {};
    return out;
  }
  if (value != "none" && !tracks(value, out, !implicit, !implicit)) return {};
  return out;
}

Line parseLine(std::string_view value) {
  Line out;
  if (value == "auto" || value.empty()) return out;
  for (auto term = token(value); !term.empty(); term = token(value)) {
    if (term == "span") out.span = true;
    else if (const int n = integer(term)) out.number = n;
    else out.name = term;
  }
  return out;
}

Areas parseAreas(std::string_view value) {
  Areas result;
  int row = 0;
  for (value = trim(value); value.starts_with('"'); value = trim(value), ++row) {
    value.remove_prefix(1);
    const auto end = value.find('"');
    if (end == std::string_view::npos) return {};
    auto line = value.substr(0, end);
    value.remove_prefix(end + 1);
    int col = 0;
    for (auto name = token(line); !name.empty(); name = token(line), ++col) {
      if (name.starts_with('.')) continue;
      auto found = std::find_if(result.names.begin(), result.names.end(), [&](const Area& area) { return area.name == name; });
      if (found == result.names.end()) result.names.push_back({std::string(name), {col, row}, {col + 1, row + 1}});
      else {
        found->end[kColumn] = std::max(found->end[kColumn], col + 1);
        found->end[kRow] = row + 1;
      }
    }
    result.tracks[kColumn] = std::max(result.tracks[kColumn], col);
    result.tracks[kRow] = row + 1;
  }
  return result;
}

Alignment parseAlignment(std::string_view value) {
  uint8_t overflow = 0;
  if (value.starts_with("safe ")) {
    overflow = kSafeAlignment;
    value.remove_prefix(5);
  } else if (value.starts_with("unsafe ")) {
    overflow = kUnsafeAlignment;
    value.remove_prefix(7);
  }
  const auto position = [overflow](A align) { return static_cast<A>(static_cast<uint8_t>(align) | overflow); };
  if (value == "auto") return A::Auto;
  if (value == "start" || value == "flex-start") return position(A::Start);
  if (value == "end" || value == "flex-end") return position(A::End);
  if (value == "self-start") return position(A::SelfStart);
  if (value == "self-end") return position(A::SelfEnd);
  if (value == "baseline" || value == "first baseline") return A::FirstBaseline;
  if (value == "last baseline") return A::LastBaseline;
  if (value == "left") return position(A::Left);
  if (value == "right") return position(A::Right);
  if (value == "center") return position(A::Center);
  if (value == "stretch") return A::Stretch;
  if (value == "space-between") return A::Between;
  if (value == "space-around") return A::Around;
  if (value == "space-evenly") return A::Evenly;
  return A::Normal;
}

}  // namespace

Field styleField(uint32_t id) {
  using peach_style_store::field;
  switch (id) {
    case field("gridTemplateColumns"): return Field::TemplateColumns;
    case field("gridTemplateRows"): return Field::TemplateRows;
    case field("gridTemplateAreas"): return Field::TemplateAreas;
    case field("gridAutoColumns"): return Field::AutoColumns;
    case field("gridAutoRows"): return Field::AutoRows;
    case field("gridAutoFlow"): return Field::AutoFlow;
    case field("gridColumnStart"): return Field::ColumnStart;
    case field("gridColumnEnd"): return Field::ColumnEnd;
    case field("gridRowStart"): return Field::RowStart;
    case field("gridRowEnd"): return Field::RowEnd;
    case field("justifyItems"): return Field::JustifyItems;
    case field("justifySelf"): return Field::JustifySelf;
    case field("order"): return Field::Order;
    default: return Field::None;
  }
}

bool validStyle(Field field, uint32_t unit, double value) {
  if (unit == PEACH_STYLE_UNSET) return true;
  if (field != Field::Order) return unit == PEACH_STYLE_TEXT;
  return unit == PEACH_STYLE_NUMBER && std::floor(value) == value &&
      value >= std::numeric_limits<int32_t>::min() && value <= std::numeric_limits<int32_t>::max();
}

bool writeStyle(int32_t slot, Field field, uint32_t unit, double number, std::string_view text) {
  const bool unset = unit == PEACH_STYLE_UNSET;
  const auto bit = static_cast<uint16_t>(1u << static_cast<uint8_t>(field));
  const auto at = unset ? records.find(slot) : records.try_emplace(slot).first;
  if (at == records.end()) return false;
  auto& record = at->second;
  if (unset) {
    if (!(record.sparse & bit)) return false;
    record.sparse &= ~bit;
    if (!record.sparse && !record.common) {
      records.erase(at);
      return true;
    }
  } else record.sparse |= bit;
  auto& style = record.container;
  auto& item = record.item;
  switch (field) {
    case Field::TemplateColumns: style.explicitTracks[kColumn] = parseTracks(text, false); break;
    case Field::TemplateRows: style.explicitTracks[kRow] = parseTracks(text, false); break;
    case Field::TemplateAreas: style.areas = parseAreas(text); break;
    case Field::AutoColumns: style.implicitTracks[kColumn] = parseTracks(text, true).tracks; break;
    case Field::AutoRows: style.implicitTracks[kRow] = parseTracks(text, true).tracks; break;
    case Field::AutoFlow:
      style.flow = text.find("column") == std::string_view::npos ? kRow : kColumn;
      style.dense = text.find("dense") != std::string_view::npos;
      break;
    case Field::ColumnStart: item.placement[kColumn].start = parseLine(text); break;
    case Field::ColumnEnd: item.placement[kColumn].end = parseLine(text); break;
    case Field::RowStart: item.placement[kRow].start = parseLine(text); break;
    case Field::RowEnd: item.placement[kRow].end = parseLine(text); break;
    case Field::JustifyItems: style.items[kColumn] = unset ? A::Auto : parseAlignment(text); break;
    case Field::JustifySelf: item.align[kColumn] = unset ? A::Auto : parseAlignment(text); break;
    case Field::Order: item.order = unset ? 0 : static_cast<int32_t>(number); break;
    case Field::None: break;
  }
  return true;
}

bool updateCommonStyle(int32_t slot, const peach_layout_style::Authored& authored) {
  using namespace peach_layout_style;
  const auto ordinal = [&](Key key) {
    return authored.unit[key] == kUnitNumber + 1 ? static_cast<int>(authored.value[key]) : -1;
  };
  const int display = ordinal(k_display);
  const bool grid = display == kEnum_display_grid || display == kEnum_display_inline_grid;
  const int self = ordinal(k_alignSelf);
  if (!grid && self < 1 && records.empty()) return false;
  const auto at = grid || self > 0 ? records.try_emplace(slot).first : records.find(slot);
  if (at == records.end()) return false;
  auto& record = at->second;
  record.common = grid || self > 0;
  if (!record.common && !record.sparse) {
    records.erase(at);
    return true;
  }
  const auto align = [&](Key key, const auto& members) {
    const int member = ordinal(key);
    return member < 0 ? A::Auto : members[member];
  };
  constexpr A selfMembers[] = {A::Auto, A::Start, A::End, A::Center, A::Stretch, A::FirstBaseline,
                              A::LastBaseline, A::SelfStart, A::SelfEnd, A::Start, A::End};
  constexpr A itemMembers[] = {A::Start, A::End, A::Center, A::Stretch, A::FirstBaseline,
                              A::LastBaseline, A::SelfStart, A::SelfEnd, A::Start, A::End};
  constexpr A contentMembers[] = {A::Start, A::End, A::Center, A::Stretch, A::Between, A::Around, A::Evenly,
                                  A::Start, A::End};
  constexpr A justifyMembers[] = {A::Start, A::End, A::Center, A::Between, A::Around, A::Evenly,
                                  A::Left, A::Right, A::Start, A::End};
  static_assert(std::size(selfMembers) == kEnum_alignSelf_COUNT);
  static_assert(std::size(itemMembers) == kEnum_alignItems_COUNT);
  static_assert(std::size(contentMembers) == kEnum_alignContent_COUNT);
  static_assert(std::size(justifyMembers) == kEnum_justifyContent_COUNT);
  auto& style = record.container;
  const auto set = [](auto& previous, auto next) {
    const bool changed = previous != next;
    previous = next;
    return changed;
  };
  bool changed = set(record.item.align[kRow], align(k_alignSelf, selfMembers));
  changed |= set(style.items[kRow], align(k_alignItems, itemMembers));
  changed |= set(style.content[kRow], align(k_alignContent, contentMembers));
  changed |= set(style.content[kColumn], align(k_justifyContent, justifyMembers));
  for (const auto axis : {kColumn, kRow}) {
    Key key = axis == kColumn ? k_columnGap : k_rowGap;
    if (!authored.unit[key] || authored.unit[key] == kUnitUnset + 1) key = k_gap;
    const auto unit = authored.unit[key];
    peach_block::Length gap;
    if (unit == kUnitPoint + 1) gap = {authored.value[key], peach_block::kPoint};
    else if (unit == kUnitPercent + 1) gap = {authored.value[key], peach_block::kPercent};
    else if (unit == kUnitCalculated + 1)
      gap = {authored.value[key], peach_block::kCalculated, peach_layout::cssLengthCalculation(slot, authored.value[key])};
    changed |= style.gap[axis].unit != gap.unit || style.gap[axis].calculation != gap.calculation ||
        (gap.unit != peach_block::kUnset && style.gap[axis].value != gap.value);
    style.gap[axis] = gap;
  }
  return changed;
}

void retireStyle(int32_t slot) { records.erase(slot); }

StyleRecords styles(int32_t slot) {
  const auto at = records.find(slot);
  return at == records.end() ? StyleRecords{} : StyleRecords{&at->second.container, &at->second.item};
}

}  // namespace peach_grid
