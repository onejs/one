#include "grid_layout.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <numeric>

namespace peach_grid {
namespace {

using peach_block::Size;
using peach_block::Style;
using Kind = BreadthKind;
using Align = Alignment;
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr int kTrackLimit = 10000;
constexpr AxisSize kMin{SizeKind::MinContent}, kMax{SizeKind::MaxContent};

struct CompensatedSum {
  double value;
  double error = 0;

  void add(double term) {
    const double step = term - error;
    const double next = value + step;
    error = (next - value) - step;
    value = next;
  }
};

double unit(double value) { return std::floor(std::nextafter(value * 64, kInfinity)) / 64; }
double length(peach_block::Length value, double basis) {
  if (value.unit == peach_block::kPoint) return value.value;
  const double used = value.resolve(basis);
  return std::isfinite(used) ? unit(used) : 0;
}

double fixed(Breadth breadth, double available) {
  if (breadth.kind == Kind::Point) return unit(std::max(0.0, breadth.value));
  if (breadth.kind == Kind::Percent && std::isfinite(available))
    return unit(std::max(0.0, breadth.value * available + breadth.offset));
  return NAN;
}

struct Range {
  int start = 0, end = 0;
  int span = 1;
  bool placed() const { return start != end; }
};

struct Item {
  int32_t slot;
  std::array<Range, 2> range;
  int order;
};

struct TrackState {
  Track definition;
  double base, limit, offset = 0, end = 0;
  bool minFixed, maxFixed;
  bool collapsed;
  int limitSpan = 0;
};

struct AxisState {
  std::vector<Track> explicitTracks;
  std::vector<NamedLine> names;
  std::vector<TrackState> tracks;
  const std::vector<BaselineOffset>* baselineOffsets = nullptr;
  const std::vector<std::array<double, 2>>* borrowedBounds = nullptr;
  int first = 0, last = 0, areaTracks = 0;
  int autoFitStart = 0, autoFitEnd = 0;
  double gap = 0;
  bool subgrid = false;
  bool rtl = false;
  bool baselineAligned = false;

  int explicitEnd() const { return std::max(areaTracks, static_cast<int>(explicitTracks.size())); }

  std::array<double, 2> bounds(Range range) const {
    return {tracks[range.start - first].offset, tracks[range.end - first - 1].end};
  }

  double baselineOffset(int32_t slot) const {
    if (!baselineOffsets) return NAN;
    const auto at = std::lower_bound(baselineOffsets->begin(), baselineOffsets->end(), slot,
        [](const auto& offset, int32_t key) { return offset.slot < key; });
    return at != baselineOffsets->end() && at->slot == slot ? at->shift : NAN;
  }
};

AxisState expand(const peach_grid::Style& style, Axis axis, double available,
                 const InheritedTracks* inherited, bool rtl, RepeatSize repeatSize = {}) {
  const auto& list = style.explicitTracks[axis];
  AxisState out;
  out.gap = length(style.gap[axis], available);
  out.rtl = axis == kColumn && rtl;
  out.explicitTracks = list.tracks;
  out.names = list.names;
  if (list.subgrid && inherited && inherited->axes[axis].span) {
    const auto& parent = inherited->axes[axis];
    out.subgrid = true;
    out.gap = parent.gap;
    out.baselineOffsets = parent.baselineOffsets;
    out.explicitTracks.resize(parent.span);
    if (!parent.bounds.empty()) out.borrowedBounds = &parent.bounds;
    if (list.repeatTracks) {
      const int copies = std::max(0, parent.span + 1 - list.subgridLines) / list.repeatTracks;
      for (auto& name : out.names)
        if (name.index >= list.repeatStart) name.index += copies * list.repeatTracks;
      for (int copy = 0; copy < copies; ++copy)
        for (const auto& name : list.repeatNames)
          out.names.push_back({list.repeatStart + name.index + copy * list.repeatTracks, name.name});
    }
    out.names.insert(out.names.end(), parent.names.begin(), parent.names.end());
  } else if (list.subgrid) {
    out.names.clear();
  }
  const int repeat = list.subgrid ? 0 : list.repeatTracks;
  int copies = 1;
  const double repeatBasis = std::isfinite(repeatSize.value) ? repeatSize.value : available;
  if (repeat && std::isfinite(repeatBasis)) {
    const double repeatGap = length(style.gap[axis], repeatBasis);
    double remaining = repeatBasis + repeatGap;
    double group = 0;
    for (int i = 0; i < out.explicitEnd(); ++i) {
      const auto& definition = list.tracks[i];
      const double lo = fixed(definition.min, repeatBasis), hi = fixed(definition.max, repeatBasis);
      const double size = std::max(std::isnan(lo) ? 0.0 : lo, std::isnan(hi) ? 0.0 : hi);
      if (i >= list.repeatStart && i < list.repeatStart + repeat)
        group += std::max(1.0, size) + repeatGap;
      else
        remaining -= size + repeatGap;
    }
    const int maxCopies = (kTrackLimit - out.explicitEnd()) / repeat + 1;
    const double groups = remaining / group;
    copies = static_cast<int>(std::clamp(repeatSize.minimum ? std::ceil(groups) : std::floor(groups),
                                         1.0, double(maxCopies)));
    const int extra = (copies - 1) * repeat;
    const auto start = list.tracks.begin() + list.repeatStart;
    out.explicitTracks.insert(out.explicitTracks.begin() + list.repeatStart, extra, Track{});
    for (int i = 0; i < extra; ++i) out.explicitTracks[list.repeatStart + i] = start[i % repeat];
    for (auto& line : out.names)
      if (line.index >= list.repeatStart + repeat) line.index += extra;
  }
  if (repeat)
    for (int copy = 0; copy < copies; ++copy)
      for (const auto& line : list.repeatNames)
        out.names.push_back({list.repeatStart + line.index + copy * repeat, line.name});
  if (list.autoFit) {
    out.autoFitStart = list.repeatStart;
    out.autoFitEnd = list.repeatStart + copies * repeat;
  }
  if (!out.subgrid) out.areaTracks = style.areas.tracks[axis];
  for (const auto& area : style.areas.names) {
    const int start = area.start[axis];
    if (out.subgrid && start >= out.explicitEnd()) continue;
    const int end = out.subgrid ? std::min(area.end[axis], out.explicitEnd()) : area.end[axis];
    out.names.push_back({start, area.name + "-start", end});
    out.names.push_back({end, area.name + "-end", start});
  }
  std::sort(out.names.begin(), out.names.end(), [](const NamedLine& a, const NamedLine& b) {
    return a.index < b.index;
  });
  if (out.subgrid) {
    const int end = out.explicitEnd();
    std::erase_if(out.names, [&](const NamedLine& line) { return line.index > end; });
  }
  out.last = out.explicitEnd();
  return out;
}

int namedLine(const AxisState& axis, std::string_view name, int from, int steps) {
  if (steps > 0) {
    for (const auto& line : axis.names) {
      if (line.index <= from || line.name != name) continue;
      if (--steps == 0) return line.index;
      from = line.index;
    }
    return std::max(axis.explicitEnd(), from) + steps;
  }
  for (auto at = axis.names.rbegin(); at != axis.names.rend(); ++at) {
    if (at->index >= from || at->name != name) continue;
    if (++steps == 0) return at->index;
    from = at->index;
  }
  return std::min(from, 0) + steps;
}

int resolveLine(const AxisState& axis, const Line& line, bool end) {
  if (line.name.empty())
    return line.number > 0 ? line.number - 1 : axis.explicitEnd() + 1 + line.number;
  if (line.number == 0) {
    const auto derived = line.name + (end ? "-end" : "-start");
    for (const auto& named : axis.names)
      if (named.name == derived) return named.index;
  }
  return line.number >= 0
      ? namedLine(axis, line.name, -1, std::max(1, line.number))
      : namedLine(axis, line.name, axis.explicitEnd() + 1, line.number);
}

Range clampRange(int first, int last, int lower, int upper) {
  first = std::clamp(first, lower, upper - 1);
  last = std::clamp(last, first + 1, upper);
  return {first, last, last - first};
}

Range resolveRange(const AxisState& axis, const Placement& placement, bool deferSubgridClamp = false) {
  const auto& start = placement.start;
  const auto& end = placement.end;
  const bool hasStart = !start.span && (start.number || !start.name.empty());
  const bool hasEnd = !end.span && (end.number || !end.name.empty());
  const int startSpan = start.span ? std::max(1, start.number) : 1;
  const int endSpan = end.span ? std::max(1, end.number) : 1;
  if (!hasStart && !hasEnd) {
    const int span = start.span ? (start.name.empty() ? startSpan : 1) : end.name.empty() ? endSpan : 1;
    return {0, 0, axis.subgrid ? std::min(span, axis.explicitEnd()) : span};
  }
  int first = hasStart ? resolveLine(axis, start, false) : 0;
  int last = hasEnd ? resolveLine(axis, end, true) : 0;
  if (!hasStart) first = start.name.empty() ? last - startSpan : namedLine(axis, start.name, last, -startSpan);
  if (!hasEnd) last = end.name.empty() ? first + endSpan : namedLine(axis, end.name, first, endSpan);
  if (first > last) std::swap(first, last);
  return axis.subgrid && !deferSubgridClamp
      ? clampRange(first, last, 0, axis.explicitEnd())
      : clampRange(first, last, -kTrackLimit, kTrackLimit);
}

std::array<double, 2> absoluteBounds(const AxisState& axis, const Placement& placement,
                                      double start, double end) {
  const auto definite = [](const Line& line) { return !line.span && (line.number || !line.name.empty()); };
  const bool hasStart = definite(placement.start), hasEnd = definite(placement.end);
  const auto range = resolveRange(axis, placement);
  const auto coordinate = [&](int index, bool trailing) {
    if (index < axis.first || index > axis.last)
      return trailing ? end : start;
    if (axis.tracks.empty()) return 0.0;
    if (index == axis.last) return axis.tracks.back().end;
    if (trailing && index > axis.first) return axis.tracks[index - axis.first - 1].end;
    return axis.tracks[index - axis.first].offset;
  };
  if (hasStart || (hasEnd && placement.start.span)) {
    const int line = hasEnd || placement.end.span ? range.start : resolveLine(axis, placement.start, false);
    start = coordinate(line, false);
  }
  if (hasEnd || (hasStart && placement.end.span)) {
    int line = resolveLine(axis, placement.end, true);
    if (placement.end.span || placement.start.span) line = range.end;
    else if (hasStart) {
      const int first = resolveLine(axis, placement.start, false);
      line = first == line ? line + 1 : std::max(first, line);
    }
    end = coordinate(line, true);
  }
  return {start, std::max(start, end)};
}

class Occupancy {
 public:
  explicit Occupancy(int first) : first_(first) {}

  int advance(int major, int minor, int majorSpan, int minorSpan) const {
    int next = minor;
    const int end = std::min(major - first_ + majorSpan, static_cast<int>(rows_.size()));
    for (int row = major - first_; row < end; ++row) {
      const auto& used = rows_[row];
      const auto at = std::lower_bound(used.begin(), used.end(), minor,
          [](const Range& range, int line) { return range.end <= line; });
      if (at != used.end() && at->start < minor + minorSpan) next = std::max(next, at->end);
    }
    return next;
  }

  void occupy(Range major, Range minor) {
    const size_t end = major.end - first_;
    if (end > rows_.size()) rows_.resize(end);
    for (int row = major.start - first_; row < major.end - first_; ++row) {
      auto& used = rows_[row];
      auto at = std::lower_bound(used.begin(), used.end(), minor.start,
          [](const Range& range, int line) { return range.end < line; });
      auto after = at;
      Range merged = minor;
      for (; after != used.end() && after->start <= merged.end; ++after) {
        merged.start = std::min(merged.start, after->start);
        merged.end = std::max(merged.end, after->end);
      }
      if (at == after) used.insert(at, merged);
      else {
        *at = merged;
        used.erase(at + 1, after);
      }
    }
  }

 private:
  int first_;
  std::vector<std::vector<Range>> rows_;
};

void placeItems(const peach_grid::Style& style, std::array<AxisState, 2>& axes, std::vector<Item>& items) {
  const Axis major = style.flow, minor = major == kRow ? kColumn : kRow;
  auto& rows = axes[major];
  auto& columns = axes[minor];
  if (std::any_of(items.begin(), items.end(), [](const Item& item) { return item.order != 0; }))
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.order < b.order; });
  int widest = 0;
  for (const auto& item : items) {
    for (const Axis axis : {kColumn, kRow}) {
      const auto range = item.range[axis];
      if (!range.placed()) continue;
      axes[axis].first = std::min(axes[axis].first, range.start);
      axes[axis].last = std::max(axes[axis].last, range.end);
    }
    if (!item.range[minor].placed()) widest = std::max(widest, item.range[minor].span);
  }
  const auto placedCells = [&] {
    Occupancy cells(rows.first);
    for (const auto& item : items)
      if (item.range[major].placed() && item.range[minor].placed())
        cells.occupy(item.range[major], item.range[minor]);
    return cells;
  };
  auto cells = placedCells();

  // items locked to a major line establish the implicit minor grid before the cursor runs
  std::vector<int> rowCursors;
  if (!style.dense) rowCursors.resize(rows.last - rows.first, columns.first);
  for (auto& item : items) {
    auto& row = item.range[major];
    auto& column = item.range[minor];
    if (!row.placed() || column.placed()) continue;
    int at = style.dense ? columns.first : rowCursors[row.start - rows.first];
    const int lastColumn = columns.subgrid ? columns.explicitEnd() : kTrackLimit - column.span;
    for (int next; at <= lastColumn &&
                   (next = cells.advance(row.start, at, row.span, column.span)) > at;) at = next;
    at = std::min(at, lastColumn);
    column = {at, at + column.span, column.span};
    if (!style.dense) rowCursors[row.start - rows.first] = column.end;
    cells.occupy(row, column);
    columns.last = std::max(columns.last, column.end);
  }
  bool clamped = false;
  for (const Axis axis : {kRow, kColumn}) {
    auto& state = axes[axis];
    const int end = state.explicitEnd();
    if (!state.subgrid || (!state.first && state.last == end)) continue;
    state.first = 0;
    state.last = end;
    for (auto& item : items) {
      auto& range = item.range[axis];
      if (range.placed()) range = clampRange(range.start, range.end, 0, end);
    }
    clamped = true;
  }
  if (clamped) cells = placedCells();
  columns.last = std::max(columns.last, columns.first + widest);
  int rowCursor = rows.first, columnCursor = columns.first;
  for (auto& item : items) {
    auto& row = item.range[major];
    auto& column = item.range[minor];
    if (row.placed()) continue;
    if (style.dense) { rowCursor = rows.first; columnCursor = columns.first; }
    const int lastRow = (rows.subgrid ? rows.explicitEnd() : kTrackLimit) - row.span;
    if (column.placed()) {
      if (column.start < columnCursor) ++rowCursor;
      columnCursor = column.start;
      while (rowCursor < lastRow && cells.advance(rowCursor, columnCursor, row.span, column.span) > columnCursor)
        ++rowCursor;
    } else {
      for (; rowCursor < lastRow; ++rowCursor, columnCursor = columns.first) {
        while (columnCursor + column.span <= columns.last) {
          const int next = cells.advance(rowCursor, columnCursor, row.span, column.span);
          if (next == columnCursor) break;
          columnCursor = next;
        }
        if (columnCursor + column.span <= columns.last) break;
      }
      if (rowCursor >= lastRow) {
        columnCursor = columns.first;
        while (columnCursor + column.span <= columns.last) {
          const int next = cells.advance(lastRow, columnCursor, row.span, column.span);
          if (next == columnCursor) break;
          columnCursor = next;
        }
        columnCursor = std::min(columnCursor, columns.last - column.span);
      }
      column = {columnCursor, columnCursor + column.span, column.span};
    }
    const int at = std::min(rowCursor, lastRow);
    row = {at, at + row.span, row.span};
    rows.last = std::max(rows.last, row.end);
    cells.occupy(row, column);
  }
}

void borrowTracks(InheritedTracks& inherited, const peach_grid::Style* child, Axis axis,
                  const AxisState& parent, bool childRtl, Range range, double available,
                  std::array<double, 2> edge = {}, bool sized = true) {
  if (!child || !child->explicitTracks[axis].subgrid) return;
  auto& list = inherited.axes[axis];
  list.span = range.span;
  list.baselineOffsets = parent.baselineOffsets;
  list.gap = child->gap[axis].unit == peach_block::kUnset
      ? parent.gap : length(child->gap[axis], std::max(0.0, available - edge[0] - edge[1]));
  const bool reverse = axis == kColumn && parent.rtl != childRtl;
  if (sized) {
    // a gap wider than a parent track must still preserve the edges of a spanning area
    const auto [start, end] = parent.bounds(range);
    const double halfGap = (list.gap - parent.gap) / 2;
    list.bounds.reserve(range.span);
    for (int offset = 0; offset < range.span; ++offset) {
      const int index = reverse ? range.end - 1 - offset : range.start + offset;
      const auto& track = parent.tracks[index - parent.first];
      const double before = offset == 0 ? edge[0] : halfGap;
      const double after = offset + 1 == range.span ? edge[1] : halfGap;
      const double localStart = reverse ? end - track.end : track.offset - start;
      const double localEnd = reverse ? end - track.offset : track.end - start;
      list.bounds.push_back({localStart + before - edge[0], localEnd - after - edge[0]});
    }
  }
  for (const auto& name : parent.names) {
    if (name.oppositeAreaEdge >= 0) {
      if (std::min(name.index, name.oppositeAreaEdge) >= range.end ||
          std::max(name.index, name.oppositeAreaEdge) <= range.start) continue;
      list.names.push_back({
        std::clamp(name.index, range.start, range.end) - range.start,
        name.name,
        std::clamp(name.oppositeAreaEdge, range.start, range.end) - range.start,
      });
    } else if (name.index >= range.start && name.index <= range.end) {
      list.names.push_back({reverse ? range.end - name.index : name.index - range.start, name.name});
    }
  }
}

Track definitionAt(const AxisState& axis, const std::vector<Track>& implicit, int at) {
  const int sized = static_cast<int>(axis.explicitTracks.size());
  if (at >= 0 && at < sized) return axis.explicitTracks[at];
  if (implicit.empty()) return {};
  const int count = static_cast<int>(implicit.size());
  const int index = at < 0 ? (at % count + count) % count : (at - sized) % count;
  return implicit[index];
}

bool fixedTracks(const AxisState& state, const std::vector<Track>& implicit, AxisSize request) {
  if (state.borrowedBounds) return true;
  const double available = request.kind == SizeKind::Exact ? request.value : NAN;
  for (int line = state.first; line < state.last; ++line) {
    const auto track = definitionAt(state, implicit, line);
    if (!std::isfinite(fixed(track.min, available)) || !std::isfinite(fixed(track.max, available)))
      return false;
  }
  return true;
}

void initialize(AxisState& state, const peach_grid::Style& style, Axis axis,
                const std::vector<Item>& items, double available) {
  std::vector<int> covered;
  if (state.autoFitEnd > state.autoFitStart) {
    covered.resize(state.autoFitEnd - state.autoFitStart + 1);
    for (const auto& item : items) {
      const auto range = item.range[axis];
      const int start = std::max(range.start, state.autoFitStart);
      const int end = std::min(range.end, state.autoFitEnd);
      if (start < end) {
        ++covered[start - state.autoFitStart];
        --covered[end - state.autoFitStart];
      }
    }
    std::partial_sum(covered.begin(), covered.end(), covered.begin());
  }
  state.tracks.clear();
  state.tracks.reserve(state.last - state.first);
  for (int at = state.first; at < state.last; ++at) {
    const bool collapse = at >= state.autoFitStart && at < state.autoFitEnd && !covered[at - state.autoFitStart];
    const auto track = definitionAt(state, style.implicitTracks[axis], at);
    const double min = fixed(track.min, available), max = fixed(track.max, available);
    const double base = std::isnan(min) ? 0 : min;
    state.tracks.push_back({track, collapse ? 0 : base,
        collapse ? 0 : std::isnan(max) ? base : std::max(max, base), 0, 0,
        collapse || !std::isnan(min), collapse || !std::isnan(max), collapse});
  }
}

double gaps(const AxisState& state, Range range) {
  int count = 0;
  for (int at = range.start; at < range.end; ++at)
    count += !state.tracks[at - state.first].collapsed;
  return std::max(0, count - 1) * state.gap;
}

struct BoxAxis {
  double start, end, startEdge, endEdge, edges, preferred, min, max;
  bool startAuto, endAuto;
  uint8_t preferredUnit;
  bool contentLimits = false;

  std::array<double, 2> outerEdges(bool reverse) const {
    const double first = start + startEdge, last = end + endEdge;
    return reverse ? std::array{last, first} : std::array{first, last};
  }
};

BoxAxis boxAxis(const Style& style, Axis axis, Size containing) {
  const bool column = axis == kColumn;
  const auto start = column ? peach_block::kLeft : peach_block::kTop;
  const auto end = column ? peach_block::kRight : peach_block::kBottom;
  const auto preferred = column ? style.width : style.height;
  const auto min = column ? style.minWidth : style.minHeight;
  const auto max = column ? style.maxWidth : style.maxHeight;
  const double basis = column ? containing.width : containing.height;
  const double startEdge = length(style.padding[start], containing.width) + style.border[start];
  const double endEdge = length(style.padding[end], containing.width) + style.border[end];
  const double edges = startEdge + endEdge;
  const auto size = [&](peach_block::Length value, double otherwise) {
    const double used = value.resolve(basis);
    return std::isfinite(used) ? std::max(edges, length(value, basis) + (style.contentBox ? edges : 0)) : otherwise;
  };
  return {length(style.margin[start], containing.width), length(style.margin[end], containing.width),
      startEdge, endEdge, edges,
      size(preferred, NAN), size(min, edges), size(max, kInfinity),
      style.margin[start].unit == peach_block::kAuto, style.margin[end].unit == peach_block::kAuto, preferred.unit};
}

// css sizing §4: a limit can be a width that the item's content gives. where no room is known yet, what fits into
// it is the least there can be
BoxAxis itemAxis(Tree& tree, int32_t slot, Axis axis, Size containing) {
  const auto& style = tree.box(slot);
  auto box = boxAxis(style, axis, containing);
  if (axis == kRow || (!style.minWidth.intrinsic() && !style.maxWidth.intrinsic())) return box;
  const bool needMin = style.minWidth.unit == peach_block::kMinContent ||
      style.minWidth.unit == peach_block::kFitContent ||
      style.maxWidth.unit == peach_block::kMinContent ||
      style.maxWidth.unit == peach_block::kFitContent;
  const bool needMax = style.minWidth.unit == peach_block::kMaxContent ||
      style.minWidth.unit == peach_block::kFitContent ||
      style.maxWidth.unit == peach_block::kMaxContent ||
      style.maxWidth.unit == peach_block::kFitContent;
  const double min = needMin ? tree.contentWidth(slot, containing, peach_block::kMinContent) : 0;
  const double max = needMax ? tree.contentWidth(slot, containing, peach_block::kMaxContent) : min;
  const double room = containing.width - box.start - box.end;
  if (style.minWidth.intrinsic())
    box.min = peach_block::intrinsicWidth(style.minWidth, std::isfinite(room) ? room : 0, min, max);
  if (style.maxWidth.intrinsic()) box.max = peach_block::intrinsicWidth(style.maxWidth, room, min, max);
  box.contentLimits = true;
  return box;
}

double bound(double value, const BoxAxis& box) {
  return std::max(box.min, std::min(box.max, value));
}

Align itemAlignment(const peach_grid::Style& style, const ItemStyle& item, Axis axis, bool replaced,
                    bool absolute = false) {
  Align align = item.align[axis] == Align::Auto ? style.items[axis] : item.align[axis];
  if (axis == kColumn && align == Align::FirstBaseline) return absolute ? Align::Start : Align::SelfStart;
  if (align == Align::LastBaseline) {
    if (axis == kColumn || absolute) return Align::End;
    align = Align::Normal;
  }
  if (align == Align::Auto || align == Align::Normal) align = replaced ? Align::Start : Align::Stretch;
  return align;
}

double alignmentOffset(Tree& tree, int32_t slot, Axis axis, Align alignment, bool rtl, double free) {
  const auto flags = static_cast<uint8_t>(alignment);
  const auto align = (flags & kSafeAlignment) && free < 0
      ? Align::Start : static_cast<Align>(flags & ~(kSafeAlignment | kUnsafeAlignment));
  if (align == Align::Left) return 0;
  if (align == Align::Right) return axis == kColumn ? free : 0;
  if (align == Align::Center) return unit(free / 2);
  const bool self = align == Align::SelfStart || align == Align::SelfEnd;
  const bool reverse = axis == kColumn && (self ? tree.rightToLeft(slot) : rtl);
  const bool end = align == Align::End || align == Align::SelfEnd;
  return end != reverse ? free : 0;
}

AxisSize itemSize(const BoxAxis& box, Align align, double available, bool subgrid = false) {
  const double free = std::max(box.edges, available - box.start - box.end);
  if (subgrid) return {SizeKind::Exact, free};
  if (std::isfinite(box.preferred)) return {SizeKind::Exact, bound(box.preferred, box)};
  if (box.preferredUnit == peach_block::kMinContent) return {SizeKind::MinContent};
  if (box.preferredUnit == peach_block::kMaxContent) return {SizeKind::MaxContent};
  if (align == Align::Stretch && box.preferredUnit != peach_block::kFitContent && !box.startAuto && !box.endAuto)
    return {SizeKind::Exact, bound(free, box)};
  return {SizeKind::FitContent, free};
}

AxisSize itemWidth(Tree& tree, int32_t slot, const BoxAxis& box, Align align, double available, Size containing,
                   bool subgrid = false) {
  const auto size = itemSize(box, align, available, subgrid);
  if (!box.contentLimits || size.kind == SizeKind::Exact) return size;
  return {SizeKind::Exact, bound(tree.measure(slot, {size, kMax}, containing, nullptr, true).width, box)};
}

enum class ContributionEdges : uint8_t { Both, Start, End };

struct Contribution {
  Range range;
  ContributionEdges edges;
  double minimum, specifiedMinimum, minContent, maxContent;
};

Contribution contribution(Tree& tree, const Item& item, const peach_grid::Style& style,
                          const std::array<AxisState, 2>& axes, Axis axis) {
  Request request{kMax, kMax};
  Size containing{NAN, NAN};
  InheritedTracks inherited;
  const auto& box = tree.box(item.slot);
  const auto* nested = tree.container(item.slot);
  const Axis other = axis == kRow ? kColumn : kRow;
  if (axis == kRow || (!axes[kRow].tracks.empty() && (box.replaced || box.aspectRatio > 0 ||
                                                    (nested && nested->explicitTracks[kRow].subgrid)))) {
    const auto [start, end] = axes[other].bounds(item.range[other]);
    const double available = end - start;
    (other == kColumn ? containing.width : containing.height) = available;
    const auto cross = itemAxis(tree, item.slot, other, containing);
    const bool nestedRtl = nested && other == kColumn && tree.rightToLeft(item.slot);
    borrowTracks(inherited, nested, other, axes[other], nestedRtl, item.range[other], available,
                 cross.outerEdges(nestedRtl));
    const bool hasIntrinsicSize = box.replaced || (axis == kColumn && box.aspectRatio > 0);
    const auto alignment = itemAlignment(style, tree.item(item.slot), other, hasIntrinsicSize);
    const bool subgrid = inherited.axes[other].span > 0;
    request[other] = other == kColumn ? itemWidth(tree, item.slot, cross, alignment, available, containing, subgrid)
        : itemSize(cross, alignment, available, subgrid);
  }
  auto size = itemAxis(tree, item.slot, axis, containing);
  if (!std::isfinite(size.preferred) && box.aspectRatio > 0 && request[other].kind != SizeKind::Exact) {
    const auto cross = boxAxis(box, other, containing);
    if (std::isfinite(cross.preferred))
      size.preferred = sizeFromAspectRatio(box, axis, bound(cross.preferred, cross), cross.edges, size.edges);
  }
  const auto measure = [&](AxisSize mode) {
    request[axis] = mode;
    const auto measured = tree.measure(item.slot, request, containing,
                                       inherited.axes[other].span ? &inherited : nullptr, axis == kColumn);
    return bound(axis == kColumn ? std::ceil(measured.width * 64) / 64 : measured.height, size);
  };
  const bool compressible = box.replaced && axis == kColumn &&
      (box.width.relative() || box.maxWidth.relative());
  const bool least = axis == kColumn && size.preferredUnit == peach_block::kMinContent;
  const bool whole = axis == kColumn && size.preferredUnit == peach_block::kMaxContent;
  const double min = compressible ? size.min
      : std::isfinite(size.preferred) ? bound(size.preferred, size) : measure(whole || axis == kRow ? kMax : kMin);  // css sizing §5.1: a content height is one height
  const double max = std::isfinite(size.preferred) ? bound(size.preferred, size)
      : axis == kRow || least || whole || tree.sameIntrinsicWidths(item.slot) ? min : measure(kMax);
  const double margin = size.start + size.end;
  const double specifiedMinimum = std::isfinite(size.preferred) || least || whole ? min : size.min;
  const auto minimumUnit = (axis == kColumn ? box.minWidth : box.minHeight).unit;
  const bool automaticMinimum = minimumUnit == peach_block::kUnset || minimumUnit == peach_block::kAuto;
  const double minimum = automaticMinimum && !box.clips ? min : specifiedMinimum;
  return {item.range[axis], ContributionEdges::Both,
          minimum + margin, specifiedMinimum + margin, min + margin, std::max(min, max) + margin};
}

std::vector<Item> collectItems(Tree& tree, int32_t root, const peach_grid::Style& style,
                               std::array<AxisState, 2>& axes, std::vector<int32_t>* absolute = nullptr) {
  std::vector<Item> items;
  items.reserve(tree.childCount(root));
  axes[kRow].baselineAligned = style.items[kRow] == Align::FirstBaseline;
  std::vector<int32_t> text;
  const auto flushText = [&] {
    if (text.empty()) return;
    if (tree.anonymousText(root, text)) items.push_back({text.front(), {}, 0});
    text.clear();
  };
  const auto collect = [&](auto&& visit, int32_t parent) -> void {
    const int count = tree.childCount(parent);
    for (int i = 0; i < count; ++i) {
      const int32_t slot = tree.child(parent, i);
      const auto& box = tree.box(slot);
      if (box.display == peach_block::kContents || box.display == peach_block::kNone) {
        if (absolute) tree.clearFrame(slot);
        if (box.display == peach_block::kContents) visit(visit, slot);
      } else if (box.display == peach_block::kText) {
        text.push_back(slot);
      } else if (box.position == peach_block::kAbsolute) {
        flushText();
        if (absolute) absolute->push_back(slot);
      } else {
        flushText();
        const auto& properties = tree.item(slot);
        axes[kRow].baselineAligned |= properties.align[kRow] == Align::FirstBaseline;
        if (box.usesAtomicLayout()) {
          const auto* nested = tree.container(slot);
          axes[kRow].baselineAligned |= nested && nested->explicitTracks[kRow].subgrid;
        }
        items.push_back({slot, {resolveRange(axes[kColumn], properties.placement[kColumn], true),
                                resolveRange(axes[kRow], properties.placement[kRow], true)}, properties.order});
      }
    }
  };
  collect(collect, root);
  flushText();
  placeItems(style, axes, items);
  return items;
}

double sizeTracks(Tree& tree, std::array<AxisState, 2>& axes, const peach_grid::Style& style,
                  Axis axis, AxisSize request, const std::vector<Item>& items);

double sizeAxis(Tree& tree, std::array<AxisState, 2>& axes, const peach_grid::Style& style,
                Axis axis, AxisSize request, const std::vector<Item>& items) {
  auto& state = axes[axis];
  if (state.borrowedBounds) {
    state.tracks.resize(state.borrowedBounds->size());
    for (size_t i = 0; i < state.tracks.size(); ++i) {
      const auto [start, end] = (*state.borrowedBounds)[i];
      state.tracks[i].offset = start;
      state.tracks[i].end = end;
    }
    return request.value;
  }
  if (request.kind != SizeKind::FitContent) return sizeTracks(tree, axes, style, axis, request, items);
  const double min = sizeTracks(tree, axes, style, axis, kMin, items);
  const double max = sizeTracks(tree, axes, style, axis, kMax, items);
  const double used = std::min(std::max(min, request.value), max);
  return sizeTracks(tree, axes, style, axis, {SizeKind::Exact, used}, items);
}

struct SubgridItems {
  std::array<AxisState, 2> axes;
  std::array<double, 2> edge;
  std::vector<Item> items;
};

SubgridItems subgridItems(Tree& tree, const Item& item, const peach_grid::Style& style,
                          const std::array<AxisState, 2>& axes, Axis axis,
                          const peach_grid::Style& child, InheritedTracks& inherited,
                          bool sized = false) {
  const auto& box = tree.box(item.slot);
  const auto range = item.range[axis];
  const bool childRtl = tree.rightToLeft(item.slot);
  Size containing{NAN, NAN};
  const Axis other = axis == kRow ? kColumn : kRow;
  AxisSize crossRequest = kMax;
  if (axis == kRow || (!axes[kRow].tracks.empty() && child.explicitTracks[kRow].subgrid)) {
    const auto [start, end] = axes[other].bounds(item.range[other]);
    const double available = end - start;
    (other == kColumn ? containing.width : containing.height) = available;
    const auto cross = boxAxis(box, other, containing);
    borrowTracks(inherited, &child, other, axes[other], childRtl, item.range[other], available,
                 cross.outerEdges(other == kColumn && childRtl));
    const auto align = itemAlignment(style, tree.item(item.slot), other, box.aspectRatio > 0);
    crossRequest = itemSize(cross, align, available, inherited.axes[other].span > 0);
    crossRequest.value = std::max(0.0, crossRequest.value - cross.edges);
  }
  double mainSize = NAN;
  if (sized) {
    const auto [start, end] = axes[axis].bounds(range);
    mainSize = end - start;
    (axis == kRow ? containing.height : containing.width) = mainSize;
  }
  const auto mainBox = boxAxis(box, axis, containing);
  const auto edge = mainBox.outerEdges(axis == kColumn && childRtl);
  borrowTracks(inherited, &child, axis, axes[axis], childRtl, range, mainSize, edge, sized);
  const double crossSize = crossRequest.kind == SizeKind::Exact ? crossRequest.value : NAN;
  SubgridItems contents{{
      expand(child, kColumn, axis == kRow ? crossSize : NAN, &inherited, childRtl),
      expand(child, kRow, axis == kColumn ? crossSize : NAN, &inherited, childRtl)}, edge, {}};
  contents.items = collectItems(tree, item.slot, child, contents.axes);
  if (axis == kRow || fixedTracks(contents.axes[kRow], child.implicitTracks[kRow], crossRequest))
    sizeAxis(tree, contents.axes, child, other, crossRequest, contents.items);
  if (sized)
    sizeAxis(tree, contents.axes, child, axis, {SizeKind::Exact, mainSize - edge[0] - edge[1]}, contents.items);
  return contents;
}

void collectContributions(Tree& tree, const Item& item, const peach_grid::Style& style,
                          const std::array<AxisState, 2>& axes, Axis axis,
                          std::vector<Contribution>& contributions) {
  const auto* child = tree.container(item.slot);
  if (!child || !child->explicitTracks[axis].subgrid) {
    auto entry = contribution(tree, item, style, axes, axis);
    if (axis == kRow) {
      const double shift = axes[axis].baselineOffset(item.slot);
      if (shift > 0) {
        entry.minimum += shift;
        entry.specifiedMinimum += shift;
        entry.minContent += shift;
        entry.maxContent += shift;
      }
    }
    contributions.push_back(entry);
    return;
  }

  InheritedTracks inherited;
  const auto [childAxes, edge, items] = subgridItems(tree, item, style, axes, axis, *child, inherited);
  const auto range = item.range[axis];
  const bool reverse = childAxes[axis].rtl != axes[axis].rtl;
  const size_t first = contributions.size();
  for (const auto& nested : items)
    collectContributions(tree, nested, *child, childAxes, axis, contributions);
  const double gap = (childAxes[axis].gap - axes[axis].gap) / 2;
  for (size_t i = first; i < contributions.size(); ++i) {
    auto& entry = contributions[i];
    const double startInset = entry.range.start == 0 ? edge[0] : gap;
    const double endInset = entry.range.end == range.span ? edge[1] : gap;
    // a subgrid edge floor reserves only the inset on its own side of the track
    const double extra = (entry.edges == ContributionEdges::End ? 0 : startInset) +
        (entry.edges == ContributionEdges::Start ? 0 : endInset);
    entry.minimum += extra;
    entry.specifiedMinimum += extra;
    entry.minContent += extra;
    entry.maxContent += extra;
    if (reverse && entry.edges != ContributionEdges::Both)
      entry.edges = entry.edges == ContributionEdges::Start ? ContributionEdges::End : ContributionEdges::Start;
    const int start = reverse ? range.end - entry.range.end : range.start + entry.range.start;
    entry.range = {start, start + entry.range.span, entry.range.span};
  }
  const auto addEdge = [&](int track, double outer, ContributionEdges edges) {
    if (outer > 0) contributions.push_back({{track, track + 1}, edges, outer, outer, outer, outer});
  };
  if (range.span == 1) {
    addEdge(range.start, edge[0] + edge[1], ContributionEdges::Both);
  } else {
    addEdge(range.start, edge[reverse ? 1 : 0], ContributionEdges::Start);
    addEdge(range.end - 1, edge[reverse ? 0 : 1], ContributionEdges::End);
  }
}

struct RowBaseline {
  int32_t slot;
  int row;
  double ascent;
};

void measureRowBaselines(Tree& tree, const peach_grid::Style& style,
                         const std::array<AxisState, 2>& axes, const std::vector<Item>& items,
                         bool fixedRows, int rowOrigin, const std::vector<double>& insets,
                         std::vector<RowBaseline>& baselines) {
  const auto& rows = axes[kRow];
  if (!rows.baselineAligned) return;
  for (const auto& item : items) {
    const int rowIndex = item.range[kRow].start - rows.first;
    const auto* nested = tree.container(item.slot);
    if (nested && nested->explicitTracks[kRow].subgrid) {
      InheritedTracks inherited;
      const auto [childAxes, edge, children] = subgridItems(tree, item, style, axes, kRow,
                                                           *nested, inherited, fixedRows);
      if (!childAxes[kRow].baselineAligned) continue;
      std::vector<double> childInsets(item.range[kRow].span);
      const double gap = (childAxes[kRow].gap - rows.gap) / 2;
      for (int row = 0; row < item.range[kRow].span; ++row)
        childInsets[row] = (insets.empty() ? 0 : insets[rowIndex + row]) + (row ? gap : edge[0]);
      measureRowBaselines(tree, *nested, childAxes, children, fixedRows,
                          rowOrigin + rowIndex, childInsets, baselines);
      continue;
    }
    const auto& properties = tree.item(item.slot);
    if (itemAlignment(style, properties, kRow, false) != Align::FirstBaseline) continue;
    const auto& box = tree.box(item.slot);
    const auto [left, right] = axes[kColumn].bounds(item.range[kColumn]);
    Size containing{right - left, NAN};
    if (fixedRows) {
      const auto [top, bottom] = rows.bounds(item.range[kRow]);
      containing.height = bottom - top;
    }
    const auto row = boxAxis(box, kRow, containing);
    if (row.startAuto || row.endAuto) continue;
    const auto column = itemAxis(tree, item.slot, kColumn, containing);
    const bool nestedRtl = nested && tree.rightToLeft(item.slot);
    InheritedTracks inherited;
    borrowTracks(inherited, nested, kColumn, axes[kColumn], nestedRtl, item.range[kColumn],
                 containing.width, column.outerEdges(nestedRtl));
    const auto* shared = inherited.axes[kColumn].span ? &inherited : nullptr;
    const auto rowRequest = fixedRows ? itemSize(row, Align::FirstBaseline, containing.height) : kMax;
    const auto columnAlign = itemAlignment(style, properties, kColumn,
        box.replaced || (box.aspectRatio > 0 && std::isfinite(row.preferred)));
    const Request request{
        itemWidth(tree, item.slot, column, columnAlign, containing.width, containing, shared), rowRequest};
    const auto size = tree.measure(item.slot, request, containing, shared);
    const Request exact{{{SizeKind::Exact, size.width}, {SizeKind::Exact, size.height}}};
    const double baseline = tree.firstBaseline(item.slot, exact, containing, shared);
    const double inset = insets.empty() ? 0 : insets[rowIndex];
    baselines.push_back({item.slot, rowOrigin + rowIndex,
                         inset + row.start + (std::isnan(baseline) ? size.height : baseline)});
  }
}

void alignRowBaselines(Tree& tree, const peach_grid::Style& style, std::array<AxisState, 2>& axes,
                       const std::vector<Item>& items, bool fixedRows,
                       std::vector<BaselineOffset>& offsets) {
  auto& rows = axes[kRow];
  if (!rows.baselineAligned) return;
  if (rows.baselineOffsets && rows.baselineOffsets != &offsets) return;
  rows.baselineOffsets = nullptr;
  std::vector<RowBaseline> baselines;
  measureRowBaselines(tree, style, axes, items, fixedRows, 0, {}, baselines);
  if (baselines.empty()) return;
  std::vector<double> maximum(rows.last - rows.first, -kInfinity);
  for (const auto& baseline : baselines)
    maximum[baseline.row] = std::max(maximum[baseline.row], baseline.ascent);
  offsets.clear();
  offsets.reserve(baselines.size());
  for (const auto& baseline : baselines)
    offsets.push_back({baseline.slot, maximum[baseline.row] - baseline.ascent});
  std::sort(offsets.begin(), offsets.end(), [](const auto& a, const auto& b) { return a.slot < b.slot; });
  rows.baselineOffsets = &offsets;
}

void grow(std::vector<TrackState*>& tracks, double free, bool cap) {
  while (free > 0 && !tracks.empty()) {
    double share = free / tracks.size();
    if (cap)
      for (const auto* track : tracks) share = std::min(share, track->limit - track->base);
    for (auto* track : tracks) track->base += share;
    free -= share * tracks.size();
    if (!cap) break;
    const auto removed = std::erase_if(tracks, [](const TrackState* track) { return track->base >= track->limit; });
    if (!removed) break;
  }
}

double fraction(std::vector<TrackState>& tracks, Range range, double free) {
  double factors = 0;
  for (int at = range.start; at < range.end; ++at) {
    const auto& track = tracks[at];
    if (!track.collapsed && track.definition.max.kind == Kind::Fraction)
      factors += track.definition.max.value;
    else
      free -= track.base;
  }
  if (factors == 0) return 0;
  double result = std::max(0.0, free / std::max(1.0, factors));
  for (;;) {
    double remainingFactors = 0, remainingFree = free;
    for (int at = range.start; at < range.end; ++at) {
      const auto& track = tracks[at];
      if (track.collapsed || track.definition.max.kind != Kind::Fraction) continue;
      const double factor = track.definition.max.value;
      if (track.base > result * factor) remainingFree -= track.base;
      else remainingFactors += factor;
    }
    const double next = std::max(0.0, remainingFree / std::max(1.0, remainingFactors));
    if (next >= result) return result;
    result = next;
  }
}

struct TrackGrowth {
  TrackState* track;
  double headroom, increase = 0;
};

double distributeGrowth(std::vector<TrackGrowth>& growth, double free) {
  if (growth.size() > 1)
    std::qsort(growth.data(), growth.size(), sizeof(TrackGrowth), [](const void* first, const void* second) {
      const double a = static_cast<const TrackGrowth*>(first)->headroom;
      const double b = static_cast<const TrackGrowth*>(second)->headroom;
      return (a > b) - (a < b);
    });
  for (size_t index = 0; index < growth.size(); ++index) {
    const double share = free / (growth.size() - index);
    if (growth[index].headroom >= share) {
      for (; index < growth.size(); ++index) growth[index].increase = share;
      return 0;
    }
    growth[index].increase = growth[index].headroom;
    free -= growth[index].increase;
  }
  return free;
}

void alignTracks(AxisState& state, Align align, Axis axis, double free,
                 std::vector<TrackState*>& candidates) {
  if (align == Align::Left) align = state.rtl ? Align::End : Align::Start;
  if (align == Align::Right) align = axis == kColumn && !state.rtl ? Align::End : Align::Start;
  if (align == Align::Auto || align == Align::Normal) align = Align::Stretch;
  if (free > 0 && align == Align::Stretch) {
    candidates.clear();
    for (auto& track : state.tracks)
      if (!track.collapsed && track.definition.max.kind == Kind::Auto) candidates.push_back(&track);
    if (!candidates.empty()) {
      grow(candidates, free, false);
      free = 0;
    }
  }
  double position = 0, extraGap = 0;
  if (align == Align::End) position = free;
  if (align == Align::Center) position = free / 2;
  if (free > 0) {
    const auto visible = std::count_if(state.tracks.begin(), state.tracks.end(),
        [](const auto& track) { return !track.collapsed; });
    if (align == Align::Between && visible > 1) extraGap = free / (visible - 1);
    if (align == Align::Around && visible > 0) { extraGap = free / visible; position = extraGap / 2; }
    if (align == Align::Evenly && visible > 0) position = extraGap = free / (visible + 1);
  }
  bool seen = false;
  // retain fractional precision when many tracks advance the same grid line
  CompensatedSum line{position};
  for (auto& track : state.tracks) {
    if (!track.collapsed && seen) line.add(state.gap + extraGap);
    track.offset = unit(line.value);
    if (!track.collapsed) { line.add(track.base); seen = true; }
    track.end = unit(line.value);
  }
}

double sizeTracks(Tree& tree, std::array<AxisState, 2>& axes, const peach_grid::Style& style,
                  Axis axis, AxisSize request, const std::vector<Item>& items) {
  auto& state = axes[axis];
  const double available = request.kind == SizeKind::Exact ? request.value : NAN;
  if (style.gap[axis].relative() && !state.subgrid)
    state.gap = length(style.gap[axis], available);
  initialize(state, style, axis, items, available);
  std::vector<Contribution> contributions;
  std::vector<TrackState*> candidates;
  for (const auto& item : items) {
    const auto range = item.range[axis];
    for (int at = range.start; at < range.end; ++at) {
      const auto& track = state.tracks[at - state.first];
      if (!track.minFixed || (!track.maxFixed && track.definition.max.kind != Kind::Fraction) ||
          (!std::isfinite(available) && track.definition.max.kind == Kind::Fraction)) {
        collectContributions(tree, item, style, axes, axis, contributions);
        break;
      }
    }
  }
  const bool spansTracks =
      std::any_of(contributions.begin(), contributions.end(), [](const auto& item) { return item.range.span > 1; });
  if (spansTracks)
    std::qsort(contributions.data(), contributions.size(), sizeof(Contribution), [](const void* first, const void* second) {
      return static_cast<const Contribution*>(first)->range.span - static_cast<const Contribution*>(second)->range.span;
    });
  std::vector<double> planned(spansTracks ? state.tracks.size() : 0);
  const bool contentMinimums = spansTracks && std::any_of(state.tracks.begin(), state.tracks.end(), [](const auto& track) {
    return track.definition.min.kind == Kind::MinContent || track.definition.min.kind == Kind::MaxContent;
  });
  int span = 1;
  size_t groupStart = 0;
  const auto commitMinimums = [&] {
    for (size_t index = 0; index < planned.size(); ++index) {
      state.tracks[index].base += planned[index];
      planned[index] = 0;
    }
  };
  const auto planGrowth = [&](const TrackState* track, double increase) {
    const auto index = track - state.tracks.data();
    planned[index] = std::max(planned[index], increase);
  };
  std::vector<TrackGrowth> growth;
  const auto distribute = [&](double free, const auto& headroom) {
    growth.clear();
    for (auto* track : candidates) growth.push_back({track, headroom(track)});
    free = distributeGrowth(growth, free);
    for (const auto& entry : growth) planGrowth(entry.track, entry.increase);
    return free;
  };
  const auto addSpanningMinimum = [&](double free) {
    const auto headroom = [](const TrackState* track) {
      return track->maxFixed || track->limitSpan ? std::max(0.0, track->limit - track->base) : kInfinity;
    };
    free = distribute(free, headroom);
    if (free <= 0) return;
    if (std::any_of(candidates.begin(), candidates.end(), [](const auto* track) { return !track->maxFixed; }))
      std::erase_if(candidates, [](const auto* track) { return track->maxFixed; });
    for (const auto* track : candidates) planGrowth(track, headroom(track) + free / candidates.size());
  };
  const auto finishMinimums = [&](size_t groupEnd) {
    if (span == 1) return;
    commitMinimums();
    if (!contentMinimums) return;
    for (const auto phase : {Kind::MinContent, Kind::MaxContent}) {
      for (size_t index = groupStart; index < groupEnd; ++index) {
        const auto& item = contributions[index];
        double used = gaps(state, item.range);
        bool crossesFlex = false;
        candidates.clear();
        for (int at = item.range.start; at < item.range.end; ++at) {
          auto& track = state.tracks[at - state.first];
          used += track.base;
          crossesFlex |= track.definition.max.kind == Kind::Fraction;
          const auto minimum = track.definition.min.kind;
          if (!track.minFixed && (minimum == Kind::MaxContent ||
              (minimum == Kind::MinContent && phase == Kind::MinContent)))
            candidates.push_back(&track);
        }
        if (crossesFlex || candidates.empty()) continue;
        const double free = (phase == Kind::MinContent ? item.minContent : item.maxContent) - used;
        if (free > 0) addSpanningMinimum(free);
      }
      commitMinimums();
    }
  };
  const auto finishGrowth = [&](size_t groupEnd) {
    if (groupStart == groupEnd) return;
    for (auto& track : state.tracks) track.limit = std::max(track.limit, track.base);
    const auto headroom = [&](const TrackState* track) {
      const auto max = track->definition.max;
      double cap = kInfinity;
      if (max.kind == Kind::FitContent) cap = max.value;
      else if (max.kind == Kind::FitContentPercent && std::isfinite(available))
        cap = max.value * available + max.offset;
      return std::max(0.0, cap - track->limit);
    };
    for (const bool maxContent : {false, true}) {
      for (size_t index = groupStart; index < groupEnd; ++index) {
        const auto& item = contributions[index];
        const auto range = item.range;
        CompensatedSum used{gaps(state, range)};
        bool flexible = false;
        candidates.clear();
        for (int at = range.start; at < range.end; ++at) {
          auto& track = state.tracks[at - state.first];
          const auto kind = track.definition.max.kind;
          if (kind == Kind::Fraction) {
            flexible = true;
            break;
          }
          used.add(track.limit);
          if (!track.maxFixed && !(maxContent && kind == Kind::MinContent))
            candidates.push_back(&track);
        }
        if (flexible || candidates.empty()) continue;
        for (auto* track : candidates)
          if (!track->limitSpan) track->limitSpan = span;
        const double extra = (maxContent ? item.maxContent : item.minContent) - used.value;
        if (extra <= 0) continue;
        if (span == 1) {
          auto* track = candidates.front();
          track->limit += std::min(extra, headroom(track));
          continue;
        }
        const double remaining = distribute(extra, [&](const TrackState* track) {
          return track->limitSpan == span ? headroom(track) : 0;
        });
        if (remaining > 0) {
          std::erase_if(candidates, [&](const auto* track) { return track->limitSpan == span; });
          distribute(remaining, headroom);
        }
      }
      for (size_t index = 0; index < planned.size(); ++index) {
        state.tracks[index].limit += planned[index];
        planned[index] = 0;
      }
    }
  };
  for (size_t index = 0; index < contributions.size(); ++index) {
    const auto& item = contributions[index];
    const auto range = item.range;
    if (range.span != span) {
      finishMinimums(index);
      finishGrowth(index);
      span = range.span;
      groupStart = index;
    }
    const double gap = gaps(state, range);
    double used = gap, flex = 0, maximum = gap;
    bool crossesFlex = false;
    candidates.clear();
    for (int at = range.start; at < range.end; ++at)
      crossesFlex |= state.tracks[at - state.first].definition.max.kind == Kind::Fraction;
    for (int at = range.start; at < range.end; ++at) {
      auto& track = state.tracks[at - state.first];
      used += track.base;
      maximum += track.maxFixed ? track.limit : kInfinity;
      if (track.minFixed || (crossesFlex && track.definition.max.kind != Kind::Fraction)) continue;
      if (track.definition.max.kind == Kind::Fraction) flex += track.definition.max.value;
      candidates.push_back(&track);
    }
    if (candidates.empty()) continue;
    double minimum = item.specifiedMinimum;
    if (!crossesFlex || range.span == 1)
      minimum = std::max(minimum, std::min(item.minimum, maximum));
    if (range.span == 1) {
      const auto kind = candidates.front()->definition.min.kind;
      if (kind == Kind::MinContent) minimum = item.minContent;
      if (kind == Kind::MaxContent) minimum = item.maxContent;
    }
    const double free = minimum - used;
    if (free <= 0) continue;
    if (span > 1 && !crossesFlex) {
      addSpanningMinimum(free);
      continue;
    }
    for (auto* track : candidates) {
      const double increase = flex > 0 ? free * track->definition.max.value / flex : free / candidates.size();
      if (span == 1) track->base += increase;
      else planGrowth(track, increase);
    }
  }
  finishMinimums(contributions.size());
  finishGrowth(contributions.size());

  const double gap = gaps(state, {state.first, state.last});
  double occupied = gap;
  candidates.clear();
  for (auto& track : state.tracks) {
    if (request.kind == SizeKind::MaxContent && track.definition.max.kind != Kind::Fraction)
      track.base = track.limit;
    occupied += track.base;
    if (track.definition.max.kind != Kind::Fraction && track.limit > track.base)
      candidates.push_back(&track);
  }
  if (std::isfinite(available)) grow(candidates, available - occupied, true);
  double fr = 0;
  if (std::isfinite(available)) {
    fr = fraction(state.tracks, {0, static_cast<int>(state.tracks.size())}, available - gap);
  } else if (request.kind != SizeKind::MinContent) {
    for (const auto& track : state.tracks)
      if (track.definition.max.kind == Kind::Fraction && !track.collapsed)
        fr = std::max(fr, track.base / std::max(1.0, track.definition.max.value));
    for (const auto& item : contributions)
      fr = std::max(fr, fraction(state.tracks, {item.range.start - state.first, item.range.end - state.first},
          item.maxContent - gaps(state, item.range)));
  }
  occupied = gap;
  for (auto& track : state.tracks) {
    if (!track.collapsed && track.definition.max.kind == Kind::Fraction)
      track.base = std::max(track.base, fr * track.definition.max.value);
    occupied += track.base;
  }
  alignTracks(state, state.subgrid ? Align::Start : style.content[axis], axis,
              std::isfinite(available) ? available - occupied : 0, candidates);
  return std::isfinite(available) ? available : unit(occupied);
}

}  // namespace

peach_block::Size layout(Tree& tree, int32_t root, const peach_grid::Style& style, Request request,
                         const double inset[4], bool placing, const InheritedTracks* inherited,
                         const std::array<RepeatSize, 2>& repeatSizes, double* firstBaseline,
                         RowLimits rowLimits, bool widthOnly) {
  const auto definite = [&](Axis axis) {
    return request[axis].kind == SizeKind::Exact ? request[axis].value : NAN;
  };
  const bool rtl = tree.rightToLeft(root);
  std::array<AxisState, 2> axes{
      expand(style, kColumn, definite(kColumn), inherited, rtl, repeatSizes[kColumn]),
      expand(style, kRow, definite(kRow), inherited, rtl, repeatSizes[kRow])};
  std::vector<int32_t> absolute;
  const auto items = collectItems(tree, root, style, axes, placing ? &absolute : nullptr);
  const bool fixedRows = fixedTracks(axes[kRow], style.implicitTracks[kRow], request[kRow]);
  double height = 0;
  if (fixedRows) height = sizeAxis(tree, axes, style, kRow, request[kRow], items);
  double width = sizeAxis(tree, axes, style, kColumn, request[kColumn], items);
  const bool rowsWidenColumns = !fixedRows &&
      !fixedTracks(axes[kColumn], style.implicitTracks[kColumn], request[kColumn]) &&
      std::any_of(items.begin(), items.end(), [&](const auto& item) {
        const auto* child = tree.container(item.slot);
        return child && child->explicitTracks[kRow].subgrid && !child->explicitTracks[kColumn].subgrid;
      });
  if (widthOnly && !rowsWidenColumns) return {width, 0};
  std::vector<BaselineOffset> baselineOffsets;
  alignRowBaselines(tree, style, axes, items, fixedRows, baselineOffsets);
  if (!fixedRows) {
    height = sizeAxis(tree, axes, style, kRow, request[kRow], items);
    if (rowsWidenColumns) {
      width = sizeAxis(tree, axes, style, kColumn, request[kColumn], items);
      alignRowBaselines(tree, style, axes, items, false, baselineOffsets);
      height = sizeAxis(tree, axes, style, kRow, request[kRow], items);
    }
  }
  const Item* baselineItem = nullptr;
  if (firstBaseline) {
    *firstBaseline = NAN;
    const auto order = [&](const Item& item) {
      const int fallback = std::isnan(axes[kRow].baselineOffset(item.slot));
      return std::array{item.range[kRow].start, fallback, item.range[kColumn].start};
    };
    for (const auto& item : items) {
      if (!baselineItem || order(item) < order(*baselineItem)) baselineItem = &item;
    }
  }
  const double usedHeight = std::max(rowLimits.min, std::min(rowLimits.max, height));
  if (!placing && !baselineItem) return {width, usedHeight};
  auto& rows = axes[kRow];
  if (request[kRow].kind != SizeKind::Exact && !rows.subgrid) {
    const bool intrinsic = request[kRow].kind == SizeKind::MaxContent;
    const bool relative = style.gap[kRow].relative() ||
        std::any_of(rows.tracks.begin(), rows.tracks.end(), [](const auto& track) {
          return track.definition.min.kind == Kind::Percent || track.definition.max.kind == Kind::Percent ||
              track.definition.max.kind == Kind::FitContentPercent || track.definition.max.kind == Kind::Fraction;
        });
    if (intrinsic ? relative : usedHeight != height) {
      sizeAxis(tree, axes, style, kRow, {SizeKind::Exact, usedHeight}, items);
    } else if (usedHeight != height) {
      std::vector<TrackState*> candidates;
      alignTracks(rows, style.content[kRow], kRow, usedHeight - height, candidates);
    }
  }
  height = usedHeight;

  for (const auto& item : items) {
    if (!placing && &item != baselineItem) continue;
    auto [left, right] = axes[kColumn].bounds(item.range[kColumn]);
    const auto [top, bottom] = axes[kRow].bounds(item.range[kRow]);
    if (rtl) {
      const double oldLeft = left;
      left = width - right;
      right = width - oldLeft;
    }
    const Size containing{right - left, bottom - top};
    const auto* nested = tree.container(item.slot);
    const auto& box = tree.box(item.slot);
    const auto& itemStyle = tree.item(item.slot);
    std::array<BoxAxis, 2> margins{itemAxis(tree, item.slot, kColumn, containing), boxAxis(box, kRow, containing)};
    InheritedTracks subgrid;
    const bool nestedRtl = nested && tree.rightToLeft(item.slot);
    borrowTracks(subgrid, nested, kColumn, axes[kColumn], nestedRtl, item.range[kColumn], containing.width,
                 margins[kColumn].outerEdges(nestedRtl));
    borrowTracks(subgrid, nested, kRow, axes[kRow], nestedRtl, item.range[kRow], containing.height,
                 margins[kRow].outerEdges(false));
    const bool sharedColumns = subgrid.axes[kColumn].span > 0;
    const bool sharedRows = subgrid.axes[kRow].span > 0;
    const auto* inheritedTracks = sharedColumns || sharedRows ? &subgrid : nullptr;
    const auto blockAlign = itemAlignment(style, itemStyle, kRow, box.replaced || box.aspectRatio > 0);
    const auto blockSize = itemSize(margins[kRow], blockAlign, containing.height, sharedRows);
    const bool sizeFromBlock = box.replaced || (box.aspectRatio > 0 && blockSize.kind == SizeKind::Exact);
    const std::array<Align, 2> align{itemAlignment(style, itemStyle, kColumn, sizeFromBlock), blockAlign};
    const Request itemRequest{
        itemWidth(tree, item.slot, margins[kColumn], align[kColumn], containing.width, containing, sharedColumns),
        blockSize};
    Size measured{itemRequest[kColumn].value, itemRequest[kRow].value};
    if (itemRequest[kColumn].kind != SizeKind::Exact || itemRequest[kRow].kind != SizeKind::Exact)
      measured = tree.measure(item.slot, itemRequest, containing, inheritedTracks);
    const auto offset = [&](Axis axis, double available, double used) {
      const auto& margin = margins[axis];
      if (axis == kColumn ? sharedColumns : sharedRows) return margin.start;
      const double free = available - used - margin.start - margin.end;
      if (margin.startAuto || margin.endAuto) {
        if (free < 0) return margin.start + (axes[axis].rtl ? free : 0);
        return margin.start + (margin.startAuto ? free / (margin.endAuto ? 2 : 1) : 0);
      }
      return margin.start + alignmentOffset(tree, item.slot, axis, align[axis], rtl, free);
    };
    double x = inset[peach_block::kLeft] + left + offset(kColumn, containing.width, measured.width);
    double y = inset[peach_block::kTop] + top + offset(kRow, containing.height, measured.height);
    const double shift = rows.baselineOffset(item.slot);
    if (shift > 0) y += shift;
    const Request finalSize{{{SizeKind::Exact, measured.width}, {SizeKind::Exact, measured.height}}};
    if (&item == baselineItem) {
      const double baseline = tree.firstBaseline(item.slot, finalSize, containing, inheritedTracks);
      *firstBaseline = y + (std::isnan(baseline) ? measured.height : baseline);
    }
    if (!placing) break;
    if (box.position == peach_block::kRelative) {
      double dx = 0, dy = 0;
      peach_block::relativeOffset(box, containing.width, containing.height, rtl, dx, dy);
      x += dx;
      y += dy;
    }
    tree.place(item.slot, finalSize, containing, x, y, inheritedTracks);
  }
  for (const int32_t slot : absolute) {
    const auto& box = tree.box(slot);
    const auto& item = tree.item(slot);
    const auto& parent = tree.box(root);
    const bool contains = parent.fixedContainingBlock ||
        (!box.fixed && parent.position != peach_block::kStatic);
    std::array<double, 2> start{}, end{width, height};
    std::array<double, 2> paddingStart, paddingEnd;
    const std::array<peach_block::Side, 2> leading{peach_block::kLeft, peach_block::kTop};
    const std::array<peach_block::Side, 2> trailing{peach_block::kRight, peach_block::kBottom};
    for (const Axis axis : {kColumn, kRow}) {
      paddingStart[axis] = parent.border[leading[axis]] - inset[leading[axis]];
      paddingEnd[axis] = end[axis] + inset[trailing[axis]] - parent.border[trailing[axis]];
      if (!contains) continue;
      const bool reverse = axes[axis].rtl;
      const double low = reverse ? width - paddingEnd[axis] : paddingStart[axis];
      const double high = reverse ? width - paddingStart[axis] : paddingEnd[axis];
      auto [from, to] = absoluteBounds(axes[axis], item.placement[axis], low, high);
      if (reverse) {
        const double oldFrom = from;
        from = width - to;
        to = width - oldFrom;
      }
      start[axis] = from;
      end[axis] = to;
    }
    const Size containing{end[kColumn] - start[kColumn], end[kRow] - start[kRow]};
    const std::array<double, 2> available{containing.width, containing.height};
    const std::array<BoxAxis, 2> margins{itemAxis(tree, slot, kColumn, containing), boxAxis(box, kRow, containing)};
    std::array<double, 2> before, after;
    std::array<Align, 2> align = item.align;
    Request child;
    for (const Axis axis : {kColumn, kRow}) {
      const auto resolveInset = [&](peach_block::Side side) {
        const auto value = box.inset[side];
        return value.unit == peach_block::kPoint || value.relative()
            ? length(value, available[axis]) : NAN;
      };
      before[axis] = resolveInset(leading[axis]);
      after[axis] = resolveInset(trailing[axis]);
      const bool opposed = !std::isnan(before[axis]) && !std::isnan(after[axis]);
      if (align[axis] == Align::Auto) align[axis] = Align::Normal;
      auto size = margins[axis];
      const bool normal = align[axis] == Align::Normal && !box.replaced;
      if (normal) size.startAuto = size.endAuto = false;
      const bool stretch = opposed && (normal || align[axis] == Align::Stretch);
      const double room = available[axis] - (std::isnan(before[axis]) ? 0 : before[axis])
          - (std::isnan(after[axis]) ? 0 : after[axis]);
      const auto fill = stretch ? Align::Stretch : Align::Start;
      child[axis] = axis == kColumn ? itemWidth(tree, slot, size, fill, room, containing) : itemSize(size, fill, room);
    }
    if (box.aspectRatio > 0) {
      const auto normalAuto = [&](Axis axis) {
        return align[axis] == Align::Normal && std::isnan(margins[axis].preferred);
      };
      const bool columnExact = child[kColumn].kind == SizeKind::Exact;
      const bool rowExact = child[kRow].kind == SizeKind::Exact;
      const Axis source = !columnExact || (rowExact && normalAuto(kColumn) && !normalAuto(kRow))
          ? kRow : kColumn;
      const Axis target = source == kColumn ? kRow : kColumn;
      if (child[source].kind == SizeKind::Exact && (child[target].kind != SizeKind::Exact || normalAuto(target))) {
        const auto& from = margins[source];
        const auto& to = margins[target];
        const double preferred = sizeFromAspectRatio(box, target, child[source].value, from.edges, to.edges);
        const double clamped = bound(preferred, to);
        if (clamped != preferred && std::isnan(from.preferred))
          child[source].value = bound(sizeFromAspectRatio(box, source, clamped, to.edges, from.edges), from);
        child[target] = {SizeKind::Exact, clamped};
      }
    }
    const Size measured = tree.measure(slot, child, containing);
    const std::array<double, 2> used{measured.width, measured.height};
    for (const Axis axis : {kColumn, kRow}) {
      const auto& margin = margins[axis];
      const double room = available[axis] - used[axis] - margin.start - margin.end;
      const double first = before[axis], last = after[axis];
      const bool reverse = axes[axis].rtl;
      double offset = first;
      if (std::isnan(first)) {
        if (std::isnan(last)) {
          const auto staticAlign = itemAlignment(style, item, axis, box.replaced, true);
          offset = alignmentOffset(tree, slot, axis, staticAlign, rtl, room);
        } else offset = room - last;
      } else if (!std::isnan(last)) {
        const double free = room - first - last;
        if (margin.startAuto) {
          if (!margin.endAuto) offset += free;
          else if (axis == kRow || free >= 0) offset += free / 2;
          else if (reverse) offset += free;
        } else if (!margin.endAuto) {
          if (align[axis] == Align::Normal) offset += reverse ? free : 0;
          else {
            offset += alignmentOffset(tree, slot, axis, align[axis], rtl, free);
            if (free < 0 && !(static_cast<uint8_t>(align[axis]) & (kSafeAlignment | kUnsafeAlignment))) {
              const double min = std::min(first, paddingStart[axis] - start[axis]);
              const double max = room - std::min(last, end[axis] - paddingEnd[axis]);
              offset = min > max ? (reverse ? max : min) : std::clamp(offset, min, max);
            }
          }
        }
      }
      start[axis] += margin.start + offset + inset[leading[axis]];
    }
    tree.place(slot, {{{SizeKind::Exact, measured.width}, {SizeKind::Exact, measured.height}}}, containing,
               start[kColumn], start[kRow]);
  }
  return {width, height};
}

}  // namespace peach_grid
