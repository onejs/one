#include "list.h"
#include "window.h"
#include "../bridge_records.h"

#include "../../animation/motion.h"
#include "../../layout/layout.h"
#include "../../scene_table.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace peach::list {
namespace {
using namespace peach_scene;

constexpr double kAwaitingRow = -1;

// recompute parents from children to avoid subtraction residue across measurements
struct ExtentSum {
  double measured = 0;
  uint32_t unknown = 0, awaiting = 0;

  ExtentSum operator+(ExtentSum other) const {
    return {measured + other.measured, unknown + other.unknown, awaiting + other.awaiting};
  }
  double total(double estimate, bool placed = false) const {
    return measured + (unknown - (placed ? awaiting : 0)) * estimate;
  }
};

struct Sums {
  std::vector<ExtentSum> tree;
  size_t leaves = 1, count = 0;
  void clear() {
    tree.clear();
    tree.shrink_to_fit();
    leaves = 1;
    count = 0;
  }
  void reset(const std::vector<double>& values) {
    count = values.size();
    leaves = 1;
    while (leaves < count) leaves *= 2;
    tree.assign(leaves * 2, {});
    for (size_t i = 0; i < count; ++i)
      tree[leaves + i] = values[i] >= 0 ? ExtentSum{values[i]} : ExtentSum{0, 1, values[i] == kAwaitingRow};
    for (size_t i = leaves; --i;) tree[i] = tree[i * 2] + tree[i * 2 + 1];
  }
  void set(size_t index, double value) {
    size_t at = leaves + index;
    tree[at] = {value, 0};
    while ((at /= 2)) tree[at] = tree[at * 2] + tree[at * 2 + 1];
  }
  double estimate(double fallback) const {
    if (count < 4) return fallback;
    const auto& root = tree[1];
    const size_t measured = count - root.unknown;
    return measured >= 4 && root.measured > 0 ? root.measured / measured : fallback;
  }
  bool hasUnknown() const { return count && tree[1].unknown; }
  double prefix(size_t end, double estimate, bool placed) const {
    ExtentSum sum;
    for (size_t left = leaves, right = leaves + end; left < right; left /= 2, right /= 2) {
      if (left & 1) sum = sum + tree[left++];
      if (right & 1) sum = sum + tree[--right];
    }
    return sum.total(estimate, placed);
  }
  size_t find(double offset, double estimate) const {
    if (estimate == 0 && count) {
      if (tree[1].measured == 0) return 0;
      offset = std::min(offset, std::nextafter(tree[1].measured, 0.0));
    }
    size_t at = 1;
    while (at < leaves) {
      at *= 2;
      const double extent = tree[at].total(estimate);
      if (extent <= offset) { offset -= extent; ++at; }
    }
    return std::min(at - leaves, count ? count - 1 : 0);
  }
};

// sparse extent table for large virtualized lists where only a tiny viewport of rows is measured;
// promotes to the dense segment tree once measured/awaiting entries exceed kSparseLimit.
struct Extents {
  static constexpr size_t kSparseLimit = 1024;
  size_t count = 0;
  bool dense = false;
  std::vector<std::pair<uint32_t, double>> sparse;
  struct SparseSum {
    double measured = 0;
    uint32_t mCount = 0, aCount = 0;
  };
  mutable std::vector<SparseSum> sparsePrefix;
  mutable bool sparsePrefixDirty = true;
  double measuredSum = 0;
  uint32_t measuredCount = 0, awaitingCount = 0;
  std::vector<double> values;
  Sums sums;

  void ensureSparsePrefix() const {
    if (!sparsePrefixDirty) return;
    sparsePrefix.resize(sparse.size() + 1);
    SparseSum acc;
    sparsePrefix[0] = acc;
    for (size_t i = 0; i < sparse.size(); ++i) {
      const double val = sparse[i].second;
      if (val >= 0) { acc.measured += val; ++acc.mCount; }
      else if (val == kAwaitingRow) ++acc.aCount;
      sparsePrefix[i + 1] = acc;
    }
    sparsePrefixDirty = false;
  }

  double at(size_t index) const {
    if (dense) return values[index];
    const auto it = std::lower_bound(sparse.begin(), sparse.end(), uint32_t(index),
        [](const auto& e, uint32_t k) { return e.first < k; });
    return it != sparse.end() && it->first == index ? it->second : NAN;
  }
  void promoteToDense() {
    if (dense) return;
    values.assign(count, NAN);
    for (const auto& [idx, val] : sparse) values[idx] = val;
    sums.reset(values);
    sparse.clear();
    sparse.shrink_to_fit();
    sparsePrefix.clear();
    sparsePrefix.shrink_to_fit();
    sparsePrefixDirty = true;
    dense = true;
  }
  void resetEmpty(size_t n) {
    count = n;
    dense = false;
    values.clear();
    values.shrink_to_fit();
    sums.clear();
    sparse.clear();
    sparsePrefix.clear();
    sparsePrefixDirty = true;
    measuredSum = 0;
    measuredCount = 0;
    awaitingCount = 0;
  }
  void resetDense(std::vector<double>&& next) {
    count = next.size();
    dense = true;
    sparse.clear();
    sparse.shrink_to_fit();
    sparsePrefix.clear();
    sparsePrefix.shrink_to_fit();
    sparsePrefixDirty = true;
    values = std::move(next);
    sums.reset(values);
  }
  void resetSparse(size_t n, std::vector<std::pair<uint32_t, double>>&& next) {
    std::sort(next.begin(), next.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    size_t out = 0;
    for (size_t i = 0; i < next.size(); ++i) {
      if (std::isnan(next[i].second)) continue;
      if (i + 1 < next.size() && next[i].first == next[i + 1].first) continue;
      next[out++] = next[i];
    }
    next.resize(out);
    if (next.size() > kSparseLimit) {
      std::vector<double> full(n, NAN);
      for (const auto& [idx, val] : next) full[idx] = val;
      resetDense(std::move(full));
      return;
    }
    count = n;
    dense = false;
    values.clear();
    values.shrink_to_fit();
    sums.clear();
    sparse = std::move(next);
    sparsePrefixDirty = true;
    measuredSum = 0;
    measuredCount = 0;
    awaitingCount = 0;
    for (const auto& [idx, val] : sparse) {
      if (val >= 0) { measuredSum += val; ++measuredCount; }
      else if (val == kAwaitingRow) ++awaitingCount;
    }
  }
  void set(size_t index, double value) {
    if (dense) {
      values[index] = value;
      sums.set(index, value);
      return;
    }
    const auto it = std::lower_bound(sparse.begin(), sparse.end(), uint32_t(index),
        [](const auto& e, uint32_t k) { return e.first < k; });
    if (it != sparse.end() && it->first == index) {
      const double prev = it->second;
      if (prev >= 0) measuredSum += value - prev;
      else {
        if (prev == kAwaitingRow) --awaitingCount;
        ++measuredCount;
        measuredSum += value;
      }
      it->second = value;
      sparsePrefixDirty = true;
      return;
    }
    sparse.insert(it, {uint32_t(index), value});
    sparsePrefixDirty = true;
    ++measuredCount;
    measuredSum += value;
    if (sparse.size() > kSparseLimit) promoteToDense();
  }
  double estimate(double fallback) const {
    if (dense) return sums.estimate(fallback);
    if (count < 4) return fallback;
    return measuredCount >= 4 && measuredSum > 0 ? measuredSum / measuredCount : fallback;
  }
  bool hasUnknown() const {
    return dense ? sums.hasUnknown() : count > measuredCount;
  }
  double prefix(size_t end, double est, bool placed) const {
    if (dense) return sums.prefix(end, est, placed);
    if (sparse.empty()) return double(end) * est;
    ensureSparsePrefix();
    const size_t k = size_t(std::lower_bound(sparse.begin(), sparse.end(), uint32_t(end),
        [](const auto& e, uint32_t v) { return e.first < v; }) - sparse.begin());
    const auto& s = sparsePrefix[k];
    const uint32_t unknown = uint32_t(end) - s.mCount;
    return s.measured + (unknown - (placed ? s.aCount : 0)) * est;
  }
  size_t find(double offset, double est) const {
    if (dense) return sums.find(offset, est);
    if (!count) return 0;
    if (est == 0) {
      if (measuredSum == 0) return 0;
      offset = std::min(offset, std::nextafter(measuredSum, 0.0));
    }
    size_t pos = 0;
    double rem = offset;
    const auto stepGap = [&](size_t gap) -> std::optional<size_t> {
      if (!gap) return std::nullopt;
      const double total = double(gap) * est;
      if (total <= rem) {
        rem -= total;
        pos += gap;
        return std::nullopt;
      }
      if (est <= 0) return pos;
      size_t step = static_cast<size_t>(std::floor(rem / est));
      if (step >= gap) step = gap - 1;
      while (step + 1 < gap && double(step + 1) * est <= rem) ++step;
      while (step > 0 && double(step) * est > rem) --step;
      return std::min(pos + step, count - 1);
    };
    for (const auto& [idx, val] : sparse) {
      if (const auto hit = stepGap(idx - pos)) return *hit;
      const double e = val >= 0 ? val : est;
      if (e <= rem) {
        rem -= e;
        pos = size_t(idx) + 1;
      } else {
        return idx;
      }
    }
    if (const auto hit = stepGap(count - pos)) return *hit;
    return count - 1;
  }
};

struct RowMap {
  std::vector<std::pair<uint32_t, int>> entries;
  uint32_t listCount = 0;
  bool ready = false;
  void reset(uint32_t count) {
    entries.clear();
    listCount = count;
    ready = true;
  }
  void push(uint32_t index, int row) { entries.emplace_back(index, row); }
  void finish() {
    std::stable_sort(entries.begin(), entries.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });
    if (entries.size() > 1) {
      size_t out = 0;
      for (size_t i = 0; i < entries.size(); ++i) {
        if (i + 1 < entries.size() && entries[i].first == entries[i + 1].first) continue;
        entries[out++] = entries[i];
      }
      entries.resize(out);
    }
  }
  bool matches(uint32_t count) const { return ready && listCount == count; }
  int get(uint32_t index) const {
    const auto it = std::lower_bound(entries.begin(), entries.end(), index,
        [](const auto& e, uint32_t k) { return e.first < k; });
    return it != entries.end() && it->first == index ? it->second : -1;
  }
  void eraseIf(uint32_t index, int row) {
    const auto it = std::lower_bound(entries.begin(), entries.end(), index,
        [](const auto& e, uint32_t k) { return e.first < k; });
    if (it != entries.end() && it->first == index && it->second == row) entries.erase(it);
  }
};

using Driver = std::shared_ptr<const std::vector<double>>;
using Drivers = std::array<Driver, PEACH_LIST_CHANGES>;

struct RowIntent {
  unsigned anchor;
  std::optional<Driver> driver;
  bool report;
  uint64_t frame;
};

struct Binding {
  uint32_t index = PEACH_LIST_UNBOUND;
  uint64_t key = 0, epoch = 0, placedEpoch = 0;
  int placedList = -1;
  uint32_t placedIndex = PEACH_LIST_UNBOUND;
  bool pinned = false, exiting = false, announcedExit = false;
  bool ownResize = false;
  double exitY = 0, exitExtent = 0;
  std::optional<RowIntent> transition;
};

struct RowPosition {
  int slot;
  uint32_t index;
  double start, extent;
};

struct ListMotion {
  Drivers config;
  std::array<bool, PEACH_LIST_CHANGES> report{};
  std::unordered_map<uint64_t, Driver> resizeDrivers;
  std::unordered_set<uint64_t> reportResizes;
  std::unordered_map<uint64_t, RowPosition> before;
  struct Insertion {
    uint32_t index;
    peach_list_change kind;
    double shift = 0, speed = 0;
  };
  std::unordered_map<uint64_t, Insertion> inserted;
  std::unordered_set<uint64_t> moved;
  std::vector<uint64_t> removed;
  double offset = 0, viewport = 0, frameViewport = 0, leading = 0;
  bool ready = false, scrolling = false;

  const Driver& resizeDriver(uint64_t key) const {
    const auto found = resizeDrivers.find(key);
    return found == resizeDrivers.end() ? config[PEACH_LIST_RESIZE] : found->second;
  }
};

struct LinkedProgress {
  int owner;
  uint64_t value = 0, frame = 0;
  double progress = 0;
  bool finished = false;
};

struct Track {
  double start = 0, duration = 0, from = 0;
  Driver driver;
  std::shared_ptr<LinkedProgress> linked;
  std::optional<peach_motion::RNSpringCurve> curve;
  double sample(double time, double* speed = nullptr) const {
    if (!active(time)) {
      if (speed) *speed = 0;
      return 0;
    }
    const double elapsed = std::max(0.0, time - start);
    if (curve) return curve->sample(elapsed / 1000, speed);
    const auto kind = int(driver->front());
    if (kind == 6) {
      if (speed) *speed = 0;
      return from * (1 - (linked ? linked->progress : 0));
    }
    bool settled = false;
    const double progress = peach_motion::sampleLeaf(kind, driver->data() + 1, elapsed, &settled);
    if (speed) {
      const double next = peach_motion::sampleLeaf(kind, driver->data() + 1, elapsed + 1, &settled);
      *speed = (progress - next) * from * 1000;
    }
    return from * (1 - progress);
  }
  double retarget(double delta, double time, const Driver& source,
                  const std::shared_ptr<LinkedProgress>& progress = nullptr,
                  double initialSpeed = 0) {
    const bool carried = active(time);
    double speed;
    from = delta + sample(time, &speed);
    driver = source;
    linked = progress;
    curve.reset();
    start = time;
    const auto& p = *source;
    if (p[0] == peach_motion::kSpring) {
      if (!carried) speed = initialSpeed;
      duration = p[8];
      curve.emplace(from, p[4], p[5], p[6], speed ? speed : -from * p[7], 0, true);
    } else if (p[0] == peach_motion::kTimed) duration = p[4];
    else if (p[0] == peach_motion::kCssKeyframes)
      duration = p[3] < 0 ? std::numeric_limits<double>::infinity() : p[2] * p[3];
    else duration = std::numeric_limits<double>::infinity();
    return from;
  }
  bool active(double time) const { return driver && time < start + duration && (!linked || !linked->finished); }
};

constexpr double kRevealFade = 24;

struct RowMotion {
  int list;
  bool horizontal;
  Track position, opacity, clip;
  double fadeOrigin = 0;
  uint32_t run = 0, change = 0;
  std::shared_ptr<LinkedProgress> linked;
  bool exiting = false, settled = false;
  bool exitFades = false;

  double fade(double hidden) const {
    return std::max(0.0, std::min({kRevealFade, hidden, fadeOrigin - hidden}));
  }
};

// ios's default spring, half a second with no bounce, as a natural frequency
constexpr double kSeekFrequency = 4 * 3.14159265358979323846;
// a flight longer than kSeekCut viewports starts kSeekArrival viewports short of the end,
// once the rows there are placed or kSeekCoverWait seconds have passed
constexpr double kSeekCut = 1.5, kSeekArrival = 0.5, kSeekCoverWait = 0.25;

// the host keeps the reader's place; the core keeps time, speed and the long trip's wait
struct Seek {
  double velocity = 0, wait = 0, lastFrameMs = NAN;
  bool fresh = true;
};

#ifndef PEACH_STANDALONE_WASM_LISTS
struct PlannedWindow {
  RowRetention retention;
  struct {
    RowRetention::Plan rows;
    std::vector<uint32_t> prefetch;
  } plan;
  std::vector<uint32_t> pinned;
  uint32_t prefetchLookahead = 0, computedSequence = 0;
  double trimAt = NAN;
  bool reserve = false, needsPlan = true;
};
#endif

struct List {
  uint32_t count = 0;
  double estimate = 0, lead = 0, velocity = 0, rangeVelocity = 0;
  // unknown rows use estimates. a new row inside the painted window waits for its first measure.
  std::vector<uint64_t> keys;
  Extents extents;
  // the row bound to each item, -1 for none
  RowMap rowOf;
  uint32_t first = 0, end = 0, sequence = 0;
  uint32_t visibleFirst = 0, visibleEnd = 0;
  // the last range the app was told of; a plan-only event tells it nothing
  uint32_t reportedFirst = 0, reportedEnd = 0;
  uint32_t prependAnchor = PEACH_LIST_UNBOUND;
  double requestedViewport = 0, requestedLead = 0;
  // following tracks where reader and programmatic scrolls leave the viewport
  bool requested = false, followEnd = false, following = false;
  uint32_t followMode = 0;
  double followThreshold = 0, followedEdge = NAN;
  double placedOrigin = NAN;
  bool firstFrame = true, pending = false, lastBack = false, contract = false;
  double budgetTime = -1;
  uint32_t budget = 0;
  std::unique_ptr<ListMotion> motion;
  uint32_t anchorIndex = 0;
  uint32_t viewportRows = 0;
#ifndef PEACH_STANDALONE_WASM_LISTS
  std::unique_ptr<PlannedWindow> planned;
#endif
  double base = 0;
  bool userScroll = false;
  double estimatedExtent() const { return estimate == 0 ? 0 : extents.estimate(estimate); }
  double extentAt(size_t index) const { return extents.at(index); }
  double value(size_t index) const { const double e = extentAt(index); return e >= 0 ? e : estimatedExtent(); }
  double prefix(size_t end, bool placed = false) const { return extents.prefix(end, estimatedExtent(), placed) + base; }
  size_t find(double offset) const { return extents.find(std::max(0.0, offset - base), estimatedExtent()); }
};

#ifndef PEACH_STANDALONE_WASM_LISTS
// the high bit distinguishes retention-only updates in the fixed range record.
constexpr uint32_t kPlanOnly = 0x80000000;
uint32_t nextSequence(List& list) {
  if (++list.sequence == kPlanOnly) list.sequence = 1;
  return list.sequence;
}
#endif
}  // namespace

struct Lists {
  std::unordered_map<int, List> lists;
  // a list child's item, or PEACH_LIST_UNBOUND
  std::unordered_map<int, Binding> rows;
  uint64_t nextEpoch = 0;
  uint64_t frame = 0;
  uint32_t nextRun = 0;
  std::unordered_set<int> bound;
  std::unordered_map<int, RowMotion> presenting;
  // out-of-flow children can outlive their row projection, including a cancelled one
  std::unordered_map<int, uint32_t> retainedClips;
  // a scroll node travelling to its end
  std::unordered_map<int, Seek> seeking;
  size_t motionCount = 0;
  bool dirty = false;
};

namespace {
#ifndef PEACH_STANDALONE_WASM_LISTS
void planRows(const Lists& lists, Host& host, int slot, List& list) {
  auto& plan = *list.planned;
  std::vector<uint32_t> mounted;
  mounted.reserve(list.end - list.first);
  auto& table = host.table();
  for (int row = table.integers(slot)[kFirstChild]; row >= 0; row = table.integers(row)[kNextSibling]) {
    const auto found = lists.rows.find(row);
    if (found == lists.rows.end()) continue;
    const auto index = found->second.index;
    if (index < list.count && list.rowOf.matches(list.count) && list.rowOf.get(index) == row)
      mounted.push_back(index);
  }
  std::sort(mounted.begin(), mounted.end());
  const RowWindow window{{list.first, list.end}, {list.visibleFirst, list.visibleEnd}};
  const uint32_t retainedViewports = list.lead > 0 && host.expandOverscan() ? 1 : 0;
  plan.plan.rows = plan.retention.apply(
      window, true, list.lead > 0 && plan.reserve, mounted, plan.pinned, retainedViewports, 0,
      list.viewportRows);
  if (list.estimate == 0 && list.extents.hasUnknown()) {
    const auto unknown = [&](uint32_t i) { return !(list.extentAt(i) >= 0); };
    std::erase_if(plan.plan.rows.urgent, unknown);
    if (plan.plan.rows.rows) std::erase_if(*plan.plan.rows.rows, unknown);
  }
  plan.plan.prefetch = plan.retention.prefetch(window.visible, list.count, plan.prefetchLookahead);
  plan.trimAt = plan.reserve && plan.retention.needsTrim() ? host.nowMs() + 150 : NAN;
  plan.computedSequence = list.sequence;
}
#endif

int scrollOf(Host& host, int list) {
  auto& table = host.table();
  for (int parent = table.integers(list)[kParent]; parent >= 0;
       parent = table.integers(parent)[kParent])
    if (host.isScroll(parent)) return parent;
  return -1;
}

double origin(Host& host, int list, int scroll, bool horizontal) {
  auto& table = host.table();
  double position = 0;
  for (int slot = list; slot != scroll && slot >= 0;
       slot = table.integers(slot)[kParent])
    position += table.doubles(slot)[horizontal ? kX : kY];
  return position;
}

// an estimated row can start a fraction of a point below the offset UIKit reports
// and still occupy the first visible pixel.
struct AnchorGrid {
  double origin, scale;
  size_t index(const List& list, double position) const {
    const double edge = scale > 0
        ? std::nextafter((std::round(position * scale) + 0.5) / scale, -INFINITY)
        : position;
    return list.find(std::max(0.0, edge - origin));
  }
  double start(const List& list, size_t index) const {
    const double start = origin + list.prefix(index, true);
    return scale > 0 ? std::round(start * scale) / scale : start;
  }

  template<class Survives>
  size_t firstMeasured(const List& list, double from, double to, Survives survives) const {
    const size_t first = index(list, from);
    double start = list.prefix(first);
    for (size_t row = first; row < list.count && start < to - origin; ++row) {
      if (list.extentAt(row) >= 0 && survives(row)) return row;
      start += list.value(row);
    }
    return first;
  }
};

bool onScreen(const RowPosition& row, double offset, double viewport) {
  return row.start + row.extent > offset && row.start < offset + viewport;
}

void stopMotion(Lists& lists, Host& host, int list) {
  auto& presenting = lists.presenting;
  for (auto it = presenting.begin(); it != presenting.end();) {
    if (it->second.list != list) { ++it; continue; }
    auto& row = it->second;
    if (row.run && !row.settled) host.emitProjection(it->first, row.change, row.run, true);
    host.presentationChanged(it->first);
    it = presenting.erase(it);
  }
}

bool atEnd(const List& list, Host& host, int scroll, bool horizontal) {
  const double distance = host.scrollRange(scroll, horizontal).max - host.scrollOffset(scroll, horizontal);
  const auto insets = host.insets(scroll, horizontal);
  const double length = host.table().doubles(scroll)[horizontal ? kWidth : kHeight];
  const double threshold = list.followMode == 3
      ? list.followThreshold * std::max(0.0, length - insets.first - insets.second)
      : list.followMode == 2 ? list.followThreshold : 1;
  return distance <= threshold;
}

uint32_t frameBudgetFor(Host& host, const List& list) {
  const uint32_t base = host.frameBudget();
  const uint32_t cap = host.maxFrameBudget();
  const double speed = std::fabs(list.rangeVelocity);
  if (cap <= base || !(speed > 0)) return base;
  const double row = list.estimate > 0 ? list.estimate : 64.0;
  const double needed = std::min(double(cap), std::ceil(speed / 60.0 / row) + 1.0);
  return std::max(base, static_cast<uint32_t>(needed));
}

bool disjointWindow(const List& list, uint32_t first, uint32_t end) {
  return list.requested && (end <= list.first || first >= list.end);
}

// keep the full lead covered so new rows render in small batches
void window(Host& host, int slot, List& list, bool fromScroll = false) {
  // a list with no scroll viewport has nothing to window; layout and scrolling re-arm it
  list.pending = false;
  const int scroll = scrollOf(host, slot);
  if (scroll < 0 || !list.rowOf.matches(list.count)) return;
  auto& table = host.table();
  const bool horizontal = host.horizontal(scroll);
  const double* s = table.doubles(scroll);
  const double viewport = s[horizontal ? kWidth : kHeight];
  const double offset = host.scrollOffset(scroll, horizontal) - origin(host, slot, scroll, horizontal);
  if (viewport <= 0) return;
  const double now = host.nowMs();
  const double lead = list.lead * viewport;
  const double ahead = std::max(lead, std::min(std::fabs(list.rangeVelocity) * 0.25, lead * 2));
  const double behind = list.firstFrame ? lead * 0.5 : lead;
  if (list.rangeVelocity != 0) list.lastBack = list.rangeVelocity < 0;
  const bool back = list.lastBack;
  const double before = back ? ahead : behind, after = back ? behind : ahead;
  // the scroll moves before requested rows present, so the visible rows span
  // the viewport this frame shows and the one the display presents next.
  const double travel = std::clamp(list.rangeVelocity * host.travelLeadSeconds(), -viewport, viewport);
  const double from = offset + std::min(0.0, travel), to = offset + viewport + std::max(0.0, travel);
  uint32_t first = 0, end = 0, visibleFirst = 0, visibleEnd = 0, viewportRows = 0;
  bool trim = false;
  // rows can come back into view while still mounted, which needs no plan but is a new range
  bool reported = true;
#ifndef PEACH_STANDALONE_WASM_LISTS
  bool planOnly = false;
  const bool needsPlan = list.planned && list.planned->needsPlan;
#else
  constexpr bool needsPlan = false;
#endif
  const bool contract = !fromScroll && list.contract && !list.userScroll && !host.scrolling(scroll);
  if (!list.count) {
    if (contract) list.contract = false;
  } else {
    const auto at = [&](double edge) { return static_cast<uint32_t>(list.find(std::max(0.0, edge))); };
    const auto endAt = [&](double edge) {
      uint32_t end = at(edge) + 1;
      // find() clamps below measured total when estimate == 0 so trailing unmeasured rows stay out;
      // keep measured zero-height rows at that edge mounted so they can grow in place.
      if (list.estimate == 0 && end < list.count && list.extentAt(end) == 0 &&
          list.prefix(end) <= std::max(0.0, edge)) {
        while (end < list.count && list.extentAt(end) == 0) ++end;
      }
      return end;
    };
    const double start = from - before, finish = to + after;
    const uint32_t wantedFirst = at(start), wantedEnd = endAt(finish);
    bool covered = true;
    for (uint32_t i = wantedFirst; covered && i < wantedEnd; ++i)
      covered = list.rowOf.get(i) >= 0;
    if (contract && covered) list.contract = false;
    // a seed or a larger viewport can leave surplus rows outside the covered window.
    const bool contracted = list.requested &&
        (contract || viewport < list.requestedViewport || list.lead < list.requestedLead) &&
        (wantedFirst > list.first || wantedEnd < list.end);
    trim = covered && (list.sequence == 0 || contracted) &&
        ((wantedFirst > 0 && list.rowOf.get(wantedFirst - 1) >= 0) ||
         (wantedEnd < list.count && list.rowOf.get(wantedEnd) >= 0));
    reported = !list.requested || (at(from) >= list.reportedFirst && endAt(to) <= list.reportedEnd);
    if (covered && !trim && !needsPlan && reported) { list.firstFrame = false; return; }
#ifndef PEACH_STANDALONE_WASM_LISTS
    planOnly = covered && !trim && reported;
#endif
    visibleFirst = first = at(from);
    visibleEnd = end = endAt(to);
    const uint32_t vpFirst = at(offset), vpEnd = endAt(offset + viewport);
    viewportRows = vpEnd > vpFirst ? vpEnd - vpFirst : 0;
    bool visibleMissing = false;
    for (uint32_t i = visibleFirst; !visibleMissing && i < visibleEnd; ++i)
      visibleMissing = list.rowOf.get(i) < 0;
    if (disjointWindow(list, first, end) || visibleMissing) {
      if (fromScroll && disjointWindow(list, first, end)) { list.pending = true; return; }
      // visible rows still need mounting, so skip speculative overscan this frame instead of splitting
      // the update into an urgent render plus a between-frame transition commit
      list.budget = 0;
    } else if (!fromScroll && list.requested && list.budget) {
      uint32_t outstanding = 0;
      const uint32_t limit = frameBudgetFor(host, list);
      for (uint32_t i = list.first; i < list.end && outstanding < limit; ++i) {
        if ((i >= visibleFirst && i < visibleEnd) ||
            (i >= list.visibleFirst && i < list.visibleEnd)) continue;
        outstanding += list.rowOf.get(i) < 0;
      }
      list.budget = std::min(list.budget, limit - outstanding);
    }
    const auto extend = [&](uint32_t index) {
      if (list.rowOf.get(index) >= 0 ||
          (list.requested && index >= list.first && index < list.end)) return true;
      if (fromScroll || !list.budget) return false;
      --list.budget;
      return true;
    };
    const auto grow = [&](bool backwards) {
      if (backwards && first > wantedFirst && extend(first - 1)) { --first; return true; }
      if (!backwards && end < wantedEnd && extend(end)) { ++end; return true; }
      return false;
    };
    while (grow(back)) {}
    while (grow(!back)) {}
    list.pending = first != wantedFirst || end != wantedEnd;
  }
  list.firstFrame = false;
  // a spent overscan budget can leave a narrower request with no new rows.
  // keep the prior window until it can trade those rows for new ones.
  if (list.requested && !trim && !needsPlan && reported && first >= list.first && end <= list.end) {
    if (visibleFirst == list.visibleFirst && visibleEnd == list.visibleEnd) return;
    bool covered = true;
    for (uint32_t i = visibleFirst; covered && i < visibleEnd; ++i)
      covered = list.rowOf.get(i) >= 0;
    if (covered) return;
  }
  list.first = first;
  list.end = end;
  list.visibleFirst = visibleFirst;
  list.visibleEnd = visibleEnd;
  list.viewportRows = viewportRows;
  list.requestedViewport = viewport;
  list.requestedLead = list.lead;
  list.requested = true;
#ifndef PEACH_STANDALONE_WASM_LISTS
  uint32_t sequence = nextSequence(list);
  if (list.planned) {
    list.planned->needsPlan = false;
    list.planned->trimAt = NAN;
  }
  if (planOnly) sequence |= kPlanOnly;
  else
#endif
  { list.reportedFirst = first; list.reportedEnd = end; }
#ifndef PEACH_STANDALONE_WASM_LISTS
  const peach_list_range_event range{first, end, sequence, visibleFirst, visibleEnd};
#else
  const peach_list_range_event range{first, end, ++list.sequence, visibleFirst, visibleEnd};
#endif
  host.emitRange(slot, range, now);
}
}  // namespace

namespace {
uint64_t keyAt(const uint8_t* keys, size_t index) {
  uint64_t key;
  std::memcpy(&key, keys + index * sizeof(key), sizeof(key));
  return key;
}

class ListKeyIndex {
public:
  ListKeyIndex(const uint8_t* keys, uint32_t count) : keys_(keys) {
    if (count > 64) {
      uint64_t minKey = std::numeric_limits<uint64_t>::max();
      uint64_t maxKey = 0;
      bool valid = true;
      for (uint32_t i = 0; i < count; ++i) {
        const uint64_t key = keyAt(keys, i);
        if (!key) { valid = false; break; }
        if (key < minKey) minKey = key;
        if (key > maxKey) maxKey = key;
      }
      const uint64_t span = maxKey - minKey;
      if (valid && span <= std::max<uint64_t>(uint64_t(count) * 2, 16384)) {
        base_ = minKey;
        dense_.assign(size_t(span) + 1, 0);
        return;
      }
    }
    mask_ = std::bit_ceil(size_t(count) * 2) - 1;
    if (mask_ >= local_.size()) overflow_.resize(mask_ + 1);
    buckets_ = overflow_.empty() ? local_.data() : overflow_.data();
  }
  ListKeyIndex(const ListKeyIndex&) = delete;
  ListKeyIndex& operator=(const ListKeyIndex&) = delete;

  bool build(uint32_t count) {
    const auto* keys = keys_;
    if (!dense_.empty()) {
      auto* dense = dense_.data();
      const auto base = base_;
      for (uint32_t index = 0; index < count; ++index) {
        const size_t offset = size_t(keyAt(keys, index) - base);
        if (dense[offset]) return false;
        dense[offset] = index + 1;
      }
      return true;
    }
    const auto mask = mask_;
    auto* buckets = buckets_;
    for (uint32_t index = 0; index < count; ++index) {
      const uint64_t key = keyAt(keys, index);
      if (!key || probe<true>(key, keys, buckets, mask, index + 1)) return false;
    }
    return true;
  }

  uint32_t find(uint64_t key) const {
    if (!dense_.empty()) {
      if (key < base_) return PEACH_LIST_UNBOUND;
      const uint64_t offset = key - base_;
      const uint32_t entry = offset < dense_.size() ? dense_[size_t(offset)] : 0;
      return entry ? entry - 1 : PEACH_LIST_UNBOUND;
    }
    const uint32_t entry = probe<false>(key, keys_, buckets_, mask_, 0);
    return entry ? entry - 1 : PEACH_LIST_UNBOUND;
  }

  bool contains(uint64_t key) const { return find(key) != PEACH_LIST_UNBOUND; }

private:
  template <bool Insert>
  static uint32_t probe(uint64_t key, const uint8_t* keys, uint32_t* buckets,
                        size_t mask, uint32_t value) {
    // mix caller keys before truncating to the bucket index.
    uint64_t hash = (key ^ (key >> 33)) * 0xff51afd7ed558ccdULL;
    hash = (hash ^ (hash >> 33)) * 0xc4ceb9fe1a85ec53ULL;
    size_t bucket = (hash ^ (hash >> 33)) & mask;
    while (const uint32_t entry = buckets[bucket]) {
      if (keyAt(keys, entry - 1) == key) return entry;
      bucket = (bucket + 1) & mask;
    }
    if constexpr (Insert) buckets[bucket] = value;
    return 0;
  }

  const uint8_t* keys_;
  size_t mask_ = 0;
  uint64_t base_ = 0;
  std::array<uint32_t, 64> local_{};
  std::vector<uint32_t> overflow_;
  std::vector<uint32_t> dense_;
  uint32_t* buckets_ = nullptr;
};

peach_status validateKeys(const peach_list_props& props, const uint8_t* keys) {
  if (props.follow_end > 3 || !std::isfinite(props.follow_threshold) || props.follow_threshold < 0 ||
      props.count > (1u << 24) || !std::isfinite(props.estimate) ||
      props.estimate < 0 || !std::isfinite(props.lead) || props.lead < 0 || props.lead > 8 ||
      (props.count && !keys))
    return PEACH_E_INVALID;
  if (props.motion) for (const auto& driver : props.motion->changes) {
    if (!driver.count) continue;
    if (!driver.data) return PEACH_E_INVALID;
    const auto p = std::span(driver.data, driver.count);
    const auto kind = p.front();
    const bool valid = kind == peach_motion::kSpring
        ? p.size() == 10 && p[4] > 0 && p[5] > 0 && p[6] > 0 && p[8] >= 0
        : kind == peach_motion::kTimed ? p.size() == 10 && p[4] >= 0
        : kind == peach_motion::kCssKeyframes ? p.size() >= 22 && p[2] > 0 &&
            peach_motion::cssKeyframeParamCount(p.subspan(1)) + 1 == p.size()
        : kind == 6 && p.size() == 1;
    if (!valid || !std::all_of(p.begin(), p.end(), [](double n) { return std::isfinite(n); }))
      return PEACH_E_INVALID;
  }
  if (props.count > 64) {
    uint64_t minKey = std::numeric_limits<uint64_t>::max();
    uint64_t maxKey = 0;
    for (uint32_t i = 0; i < props.count; ++i) {
      const uint64_t key = keyAt(keys, i);
      if (!key) return PEACH_E_INVALID;
      if (key < minKey) minKey = key;
      if (key > maxKey) maxKey = key;
    }
    const uint64_t span = maxKey - minKey;
    const uint64_t bitsetCap = std::max<uint64_t>(uint64_t(props.count) * 4, 32768);
    if (span <= bitsetCap) {
      std::vector<uint64_t> seen((size_t(span) >> 6) + 1, 0);
      for (uint32_t i = 0; i < props.count; ++i) {
        const size_t offset = size_t(keyAt(keys, i) - minKey);
        const uint64_t bit = uint64_t(1) << (offset & 63);
        auto& word = seen[offset >> 6];
        if (word & bit) return PEACH_E_INVALID;
        word |= bit;
      }
      return PEACH_OK;
    }
  }
  ListKeyIndex index(keys, props.count);
  return index.build(props.count) ? PEACH_OK : PEACH_E_INVALID;
}
}  // namespace

peach_status validate(const peach_list_props& props) {
  return validateKeys(props, reinterpret_cast<const uint8_t*>(props.keys));
}

peach_status validate(const ListRecord& record) {
  if (!record.valid) return PEACH_E_INVALID;
#ifndef PEACH_STANDALONE_WASM_LISTS
  const auto& payload = record.window;
  uint32_t prior = 0;
  for (uint32_t i = 0; i < payload.pinned_count; ++i) {
    const auto index = payload.pin(i);
    if (index >= record.value.count || (i && index <= prior)) return PEACH_E_INVALID;
    prior = index;
  }
#endif
  return validateKeys(record.value, record.keyBytes);
}

Lists* create() { return new Lists; }
void destroy(Lists* lists) { delete lists; }

void clear(Lists& lists) {
  lists.lists.clear();
  lists.rows.clear();
  lists.bound.clear();
  lists.presenting.clear();
  lists.retainedClips.clear();
  lists.seeking.clear();
  lists.motionCount = 0;
  lists.dirty = false;
}

// old rows an update reordered, leaving out the most rows that kept their order
std::vector<bool> movedRows(const List& list, const ListKeyIndex& positions, const uint8_t* keys, uint32_t count) {
  std::vector<bool> moved(list.count);
  const uint32_t shared = std::min(list.count, count);
  uint32_t start = 0, end = 0;
  while (start < shared && list.keys[start] == keyAt(keys, start)) ++start;
  while (end < shared - start && list.keys[list.count - 1 - end] == keyAt(keys, count - 1 - end)) ++end;
  if (start + end >= shared) return moved;
  struct Row { uint32_t row, next; size_t length; };
  std::vector<Row> rows;
  std::vector<uint32_t> tails;
  for (uint32_t row = start; row < list.count - end; ++row) {
    const auto next = positions.find(list.keys[row]);
    if (next == PEACH_LIST_UNBOUND) continue;
    const auto tail = std::lower_bound(tails.begin(), tails.end(), next);
    rows.push_back({row, next, size_t(tail - tails.begin()) + 1});
    if (tail == tails.end()) tails.push_back(next);
    else *tail = next;
  }
  size_t length = tails.size();
  uint32_t bound = PEACH_LIST_UNBOUND;
  for (auto row = rows.rbegin(); row != rows.rend(); ++row) {
    if (row->length == length && row->next < bound) {
      bound = row->next;
      --length;
    } else moved[row->row] = true;
  }
  return moved;
}

void apply(Lists& lists, Host& host, int slot, const ListRecord& record) {
  const auto& props = record.value;
  auto& table = host.table();
  List& list = lists.lists[slot];
  const size_t keySize = size_t(props.count) * sizeof(uint64_t);
  const bool reordered = props.count != list.count ||
      (keySize && std::memcmp(list.keys.data(), record.keyBytes, keySize) != 0);
  const int scroll = scrollOf(host, slot);
  const bool horizontal = scroll >= 0 && host.horizontal(scroll);
  const double position = scroll >= 0 ? host.scrollOffset(scroll, horizontal) : 0;
  const AnchorGrid grid{scroll >= 0 ? origin(host, slot, scroll, horizontal) : 0,
                        scroll >= 0 ? host.scrollPixelScale(scroll) : 0};
  const double offset = position - grid.origin;
  list.followMode = props.follow_end;
  list.followThreshold = props.follow_threshold;
  list.following = props.follow_end &&
      (list.followEnd ? list.following : !list.count || (scroll >= 0 && atEnd(list, host, scroll, horizontal)));
  double oldStart = 0;
  uint64_t anchor = 0;
  std::optional<ListKeyIndex> positions;
  const bool reconcileMotion = reordered && props.motion && list.motion &&
      list.motion->ready && !list.motion->scrolling;
  if (reordered && (list.count || reconcileMotion)) {
    positions.emplace(record.keyBytes, props.count);
    positions->build(props.count);
  }
#ifndef PEACH_STANDALONE_WASM_LISTS
  if (record.hasWindow) {
    if (!list.planned) list.planned = std::make_unique<PlannedWindow>();
    auto& plan = *list.planned;
    const auto& options = record.window;
    const size_t pinBytes = size_t(options.pinned_count) * sizeof(uint32_t);
    const bool pinsChanged = plan.pinned.size() != options.pinned_count ||
        (pinBytes && std::memcmp(plan.pinned.data(), options.pinned, pinBytes));
    if (reordered || (list.lead == 0) != (props.lead == 0) || plan.reserve != options.reserve ||
        plan.prefetchLookahead != options.prefetch_lookahead || pinsChanged) {
      plan.needsPlan = true;
      plan.trimAt = NAN;
      plan.reserve = options.reserve;
      plan.prefetchLookahead = options.prefetch_lookahead;
      if (pinsChanged) {
        plan.pinned.resize(options.pinned_count);
        if (pinBytes) std::memcpy(plan.pinned.data(), options.pinned, pinBytes);
      }
    }
    if (reordered && positions)
      plan.retention.remap([&](uint32_t index) -> std::optional<uint32_t> {
        const auto next = positions->find(list.keys[index]);
        return next == PEACH_LIST_UNBOUND ? std::nullopt : std::optional(next);
      });
  } else list.planned.reset();
#endif
  if (props.motion) {
    if (!list.motion) {
      list.motion = std::make_unique<ListMotion>();
      ++lists.motionCount;
    }
    auto& motion = *list.motion;
    for (size_t i = 0; i < motion.config.size(); ++i) {
      const auto& driver = props.motion->changes[i];
      motion.report[i] = driver.observe;
      auto& config = motion.config[i];
      if (!driver.count) config.reset();
      else if (!config || config->size() != driver.count ||
               !std::equal(config->begin(), config->end(), driver.data))
        config = std::make_shared<const std::vector<double>>(driver.data, driver.data + driver.count);
    }
    if (reconcileMotion) {
      for (const auto& [key, row] : motion.before)
        if (!positions->contains(key) && onScreen(row, motion.offset, motion.viewport))
          motion.removed.push_back(key);
      ListKeyIndex previous(reinterpret_cast<const uint8_t*>(list.keys.data()), list.count);
      previous.build(list.count);
      for (auto it = motion.inserted.begin(); it != motion.inserted.end();) {
        const auto next = positions->find(it->first);
        if (next == PEACH_LIST_UNBOUND) it = motion.inserted.erase(it);
        else {
          it->second.index = next;
          ++it;
        }
      }
      uint32_t first = props.count, last = 0;
      std::vector<uint64_t> survivors;
      for (const auto key : list.keys) if (positions->contains(key)) survivors.push_back(key);
      for (uint32_t index = 0, kept = 0; index < props.count; ++index) {
        const uint64_t key = keyAt(record.keyBytes, index);
        if (!previous.contains(key)) continue;
        if (survivors[kept++] != key) motion.moved.insert(key);
        first = std::min(first, index);
        last = index;
      }
      for (uint32_t index = 0; index < props.count; ++index) {
        const uint64_t key = keyAt(record.keyBytes, index);
        if (previous.contains(key)) continue;
        const auto change = first == props.count || index > last ? PEACH_LIST_APPEND
            : index < first ? PEACH_LIST_PREPEND : PEACH_LIST_INSERT;
        motion.inserted.emplace(key, ListMotion::Insertion{index, change});
      }
    }
  } else if (list.motion) {
    stopMotion(lists, host, slot);
    list.motion.reset();
    --lists.motionCount;
  }
  const auto [leadingInset, trailingInset] = scroll >= 0 ? host.insets(scroll, horizontal)
      : std::pair<double, double>{0, 0};
  if (reordered && list.count) {
    const double viewport = scroll >= 0 ? table.doubles(scroll)[horizontal ? kWidth : kHeight] : 0;
    const auto moved = movedRows(list, *positions, record.keyBytes, props.count);
    const auto stays = [&](size_t row) { return !moved[row] && positions->contains(list.keys[row]); };
    const auto oldAnchor = list.prependAnchor != PEACH_LIST_UNBOUND ? list.prependAnchor
        : static_cast<uint32_t>(grid.firstMeasured(list, position + leadingInset, position + viewport - trailingInset,
            stays));
    uint32_t kept = oldAnchor;
    while (kept < list.count && !stays(kept)) ++kept;
    if (kept == list.count) {
      kept = oldAnchor;
      while (kept && !stays(kept)) --kept;
    }
    if (stays(kept)) {
      anchor = list.keys[kept];
      oldStart = grid.start(list, kept);
    }
    // a seed can cover the viewport without a range request. only its contiguous
    // run around the reader counts, since pinned rows can be far outside it.
    RowRange prior{list.first, list.end};
    if (!list.requested && list.rowOf.matches(list.count)) {
      const uint32_t edge = list.following ? list.count - 1 : oldAnchor;
      RowRange run;
      for (const auto& [index, row] : list.rowOf.entries) {
        if (index != run.end) run.first = index;
        run.end = index + 1;
        if (run.contains(edge)) prior = run;
      }
    }
    uint32_t first = props.count, end = 0;
    const auto clampWindow = [&] {
      const uint32_t capacity = prior.end - prior.first;
      if (list.following && prior.end == list.count) {
        end = props.count;
        first = std::max(first, end - std::min(end, capacity));
      } else end = std::min(end, first + capacity);
    };
    if (!list.extents.dense) {
      std::unordered_set<uint32_t> survivingWindow;
      const uint32_t winEnd = std::min(prior.end, list.count);
      for (uint32_t i = prior.first; i < winEnd; ++i) {
        const auto next = positions->find(list.keys[i]);
        if (next == PEACH_LIST_UNBOUND) continue;
        first = std::min(first, next);
        end = std::max(end, next + 1);
        survivingWindow.insert(next);
      }
      if (end) {
        clampWindow();
        std::erase_if(survivingWindow, [&](uint32_t j) { return j < first || j >= end; });
      }
      std::vector<std::pair<uint32_t, double>> nextSparse;
      nextSparse.reserve(list.extents.sparse.size() + (end > first ? end - first : 0));
      for (const auto& [i, val] : list.extents.sparse) {
        const auto next = positions->find(list.keys[i]);
        if (next == PEACH_LIST_UNBOUND) continue;
        if (val == kAwaitingRow && (next < first || next >= end)) continue;
        nextSparse.emplace_back(next, val);
        if (next >= first && next < end) survivingWindow.insert(next);
      }
      // any index in [first, end) not yet matched from old window/sparse may be a newly inserted key
      if (first < end && survivingWindow.size() < end - first) {
        std::unordered_map<uint64_t, uint32_t> candidates;
        for (uint32_t j = first; j < end; ++j)
          if (!survivingWindow.contains(j)) candidates.emplace(keyAt(record.keyBytes, j), j);
        for (uint32_t i = 0; i < list.count && !candidates.empty(); ++i)
          candidates.erase(list.keys[i]);
        for (const auto& [k, j] : candidates) nextSparse.emplace_back(j, kAwaitingRow);
      }
      for (int row = table.integers(slot)[kFirstChild]; row >= 0; row = table.integers(row)[kNextSibling]) {
        auto found = lists.rows.find(row);
        if (found == lists.rows.end() || found->second.index >= list.count || lists.bound.count(row)) continue;
        const auto next = positions->find(list.keys[found->second.index]);
        found->second.index = next;
      }
      list.extents.resetSparse(props.count, std::move(nextSparse));
    } else {
      std::vector<double> extents(props.count, kAwaitingRow);
      for (uint32_t i = 0; i < list.count; ++i) {
        const auto next = positions->find(list.keys[i]);
        if (next == PEACH_LIST_UNBOUND) continue;
        extents[next] = list.extents.values[i];
        if (prior.contains(i)) {
          first = std::min(first, next);
          end = std::max(end, next + 1);
        }
      }
      if (end) clampWindow();
      for (uint32_t i = 0; i < props.count; ++i)
        if (extents[i] == kAwaitingRow && (i < first || i >= end)) extents[i] = NAN;
      for (int row = table.integers(slot)[kFirstChild]; row >= 0; row = table.integers(row)[kNextSibling]) {
        auto found = lists.rows.find(row);
        if (found == lists.rows.end() || found->second.index >= list.count || lists.bound.count(row)) continue;
        const auto next = positions->find(list.keys[found->second.index]);
        found->second.index = next;
      }
      list.extents.resetDense(std::move(extents));
    }
  } else if (reordered) list.extents.resetEmpty(props.count);
  const bool hadItems = list.count > 0;
  list.count = props.count;
  list.estimate = props.estimate;
  list.lead = props.lead;
  if (!list.followEnd && props.follow_end) list.followedEdge = NAN;
  list.followEnd = props.follow_end;
  // a following list reaches the end after layout, in measured
  if (reordered) {
    list.base = 0;
    list.keys.resize(props.count);
    if (keySize) std::memcpy(list.keys.data(), record.keyBytes, keySize);
    list.requested = false;
    // css scroll anchoring suppresses adjustment while resting at the leading edge. a list that
    // follows its end pages older rows in when its reader reaches that edge, so it keeps a kept row in place.
    const bool atLeading = position + leadingInset <= 0 || offset + leadingInset <= 0;
    const bool preservePrepend = list.followEnd && (atLeading || list.prependAnchor != PEACH_LIST_UNBOUND);
    const bool userScrolling = scroll >= 0 && (host.scrolling(scroll) || (list.motion && list.motion->scrolling));
    list.prependAnchor = PEACH_LIST_UNBOUND;
    if (scroll >= 0 && (!list.following || userScrolling) && (!atLeading || (list.followEnd && anchor)) && host.overflowAnchor(scroll)) {
      const auto next = anchor ? positions->find(anchor) : PEACH_LIST_UNBOUND;
      // measuring new rows can put them ahead of the reader's original anchor.
      if (preservePrepend && !list.following) list.prependAnchor = next;
      const double delta = anchor ? grid.start(list, next) - oldStart : (hadItems && offset > 0 ? -offset : 0);
      if (delta != 0) {
        host.shiftScroll(scroll, horizontal, delta, list.velocity);
        if (list.following && std::isfinite(list.followedEdge)) list.followedEdge += delta;
      }
    }
  }
  lists.dirty = true;
}

void bind(Lists& lists, Host& host, int slot, uint32_t index) {
  auto& row = lists.rows[slot];
  const bool exiting = index != PEACH_LIST_UNBOUND && (index & PEACH_LIST_EXITING);
  const uint32_t item = index == PEACH_LIST_UNBOUND || exiting ? PEACH_LIST_UNBOUND : index & ~PEACH_LIST_PINNED;
  const bool pinned = index != PEACH_LIST_UNBOUND && (index & PEACH_LIST_PINNED);
  const bool pinChanged = row.pinned != pinned;
  if (!row.epoch || row.index != item || pinChanged || row.exiting != exiting) {
    if (!exiting && item == PEACH_LIST_UNBOUND && lists.presenting.erase(slot)) host.presentationChanged(slot);
    row.index = item;
    row.pinned = pinned;
    row.exiting = exiting;
    row.announcedExit = false;
    row.epoch = ++lists.nextEpoch;
  }
  host.rowBindChanged(slot, index != PEACH_LIST_UNBOUND, pinChanged);
  lists.bound.insert(slot);
  lists.dirty = true;
}

void transition(Lists& lists, Host& host, int slot, uint32_t flags, const uint8_t* bytes, size_t length) {
  const auto found = lists.rows.find(slot);
  if (found == lists.rows.end() || !length || length % sizeof(double)) return;
  if (flags == 128) {
    double retain;
    if (length != sizeof retain) return;
    std::memcpy(&retain, bytes, length);
    if (retain == 1) {
      if (++lists.retainedClips[slot] == 1) host.presentationChanged(slot);
    } else if (auto clip = lists.retainedClips.find(slot);
               retain == 0 && clip != lists.retainedClips.end() && !--clip->second) {
      lists.retainedClips.erase(clip);
      host.presentationChanged(slot);
    }
    return;
  }
  if (flags == 64) {
    double enabled = 0;
    if (length != sizeof enabled) return;
    std::memcpy(&enabled, bytes, length);
    found->second.ownResize = enabled == 1;
    return;
  }
  if (flags == 16 || flags == 32) {
    const auto run = lists.presenting.find(slot);
    if (run == lists.presenting.end()) return;
    auto& motion = run->second;
    double data[3]{};
    if (length != (flags == 16 ? sizeof data : sizeof(double))) return;
    std::memcpy(data, bytes, length);
    if (data[0] != motion.run || motion.settled || !motion.linked) return;
    if (flags == 16) motion.linked->value = uint64_t(data[1]) | (uint64_t(data[2]) << 32);
    else motion.linked->finished = true;
    return;
  }
  const uint32_t anchor = flags & 3;
  if (anchor > 2 || flags > 15) return;
  std::optional<Driver> source;
  if (flags & 4) {
    std::vector<double> data(length / sizeof(double));
    std::memcpy(data.data(), bytes, length);
    source = data.front() < 0 ? Driver{} : std::make_shared<const std::vector<double>>(std::move(data));
  }
  found->second.transition = RowIntent{anchor, std::move(source), bool(flags & 8), lists.frame};
  lists.dirty = true;
}

void retire(Lists& lists, Host& host, int slot) {
  if (const auto found = lists.lists.find(slot); found != lists.lists.end()) {
    if (found->second.motion) {
      stopMotion(lists, host, slot);
      --lists.motionCount;
    }
    lists.lists.erase(found);
  }
  lists.presenting.erase(slot);
  lists.retainedClips.erase(slot);
  lists.seeking.erase(slot);
  if (const auto row = lists.rows.find(slot); row != lists.rows.end()) {
    if (const auto list = lists.lists.find(row->second.placedList);
        list != lists.lists.end() && row->second.placedIndex < list->second.count) {
      list->second.rowOf.eraseIf(row->second.placedIndex, slot);
    }
    lists.rows.erase(row);
    lists.dirty = true;
  }
  lists.bound.erase(slot);
}

bool place(Lists& lists, Host& host) {
  if (!lists.dirty) return false;
  lists.dirty = false;
  auto& table = host.table();
  for (auto& [slot, list] : lists.lists) {
    const int scroll = scrollOf(host, slot);
    if (scroll < 0) continue;
    const bool horizontal = host.horizontal(scroll);
    list.rowOf.reset(list.count);
    for (int row = table.integers(slot)[kFirstChild]; row >= 0; row = table.integers(row)[kNextSibling]) {
      const auto bound = lists.rows.find(row);
      if (bound == lists.rows.end()) continue;
      auto& binding = bound->second;
      const uint32_t index = binding.index;
      if (binding.exiting) {
        const auto old = list.motion ? list.motion->before.find(binding.key) : decltype(list.motion->before)::iterator{};
        if (!binding.announcedExit && list.motion && old != list.motion->before.end()) {
          binding.exitY = old->second.start - list.motion->offset;
          binding.exitExtent = old->second.extent;
        }
        host.placeRow(row, horizontal, host.scrollOffset(scroll, horizontal) -
            origin(host, slot, scroll, horizontal) + binding.exitY);
        continue;
      }
      const bool placed = index < list.count;
      const uint64_t key = placed ? list.keys[index] : 0;
      // moving a key keeps its motion when a commit rebinds the row at a new index
      if (binding.placedList != (placed ? slot : -1) || binding.key != key) {
        if (lists.presenting.erase(row)) host.presentationChanged(row);
        binding.key = key;
        binding.epoch = ++lists.nextEpoch;
      }
      if (!placed) {
        binding.placedList = -1;
        binding.placedIndex = PEACH_LIST_UNBOUND;
        host.placeRowHidden(row);
        continue;
      }
      binding.placedEpoch = binding.epoch;
      binding.placedList = slot;
      binding.placedIndex = index;
      list.rowOf.push(index, row);
      host.placeRow(row, horizontal, list.prefix(index, true));
    }
    list.rowOf.finish();
    host.placeExtent(slot, horizontal, list.prefix(list.count, true));
  }
  lists.bound.clear();
  return true;
}

bool measured(Lists& lists, Host& host) {
  auto& table = host.table();
  for (auto& [slot, list] : lists.lists) {
    const int scroll = scrollOf(host, slot);
    if (scroll < 0) continue;
    const bool horizontal = host.horizontal(scroll);
    const auto* geometry = table.doubles(scroll);
    // a hidden viewport has no valid row layout to anchor against.
    if (geometry[kWidth] <= 0 || geometry[kHeight] <= 0) continue;
    const double position = host.scrollOffset(scroll, horizontal);
    const bool seeking = lists.seeking.contains(scroll);
    const AnchorGrid grid{origin(host, slot, scroll, horizontal), seeking ? 0 : host.scrollPixelScale(scroll)};
    const double priorOrigin = std::exchange(list.placedOrigin, grid.origin);
    const double offset = position - grid.origin;
    const bool prepended = list.followEnd && list.prependAnchor != PEACH_LIST_UNBOUND;
    const auto [leading, trailing] = host.insets(scroll, horizontal);
    const double viewport = geometry[horizontal ? kWidth : kHeight];
    const bool canAnchor = !seeking && !host.scrolling(scroll) && (!list.motion || !list.motion->scrolling);
    const bool pastLeading = position + leading > 0 && offset + leading > 0;
    size_t anchor = list.count ? grid.index(list, position + leading) : 0;
    bool anchoredMeasured = false;
    if (prepended) anchor = list.prependAnchor;
    else if (list.count && (!list.following || !canAnchor) && !seeking && !(list.extentAt(anchor) >= 0) &&
             (list.followEnd || pastLeading)) {
      // when scrolling back into unmeasured rows, anchor on the first already-measured
      // visible row so newly measured rows above it cannot push visible content away.
      const auto measured = grid.firstMeasured(list, position + leading, position + viewport - trailing,
                                               [](size_t) { return true; });
      anchoredMeasured = anchor != measured;
      anchor = measured;
    }
    // a reader travelling to the end is held at the viewport's trailing edge: a row that
    // grows in view moves the rows before it, and only growth past that edge lengthens the trip
    if (list.count && seeking) {
      const double edge = offset + geometry[horizontal ? kWidth : kHeight];
      anchor = edge >= list.prefix(list.count) ? list.count : list.find(std::max(0.0, edge));
    }
    list.anchorIndex = anchor;
    const double oldStart = grid.start(list, anchor);
    const double oldUnrounded = list.prefix(anchor, true);
    const double oldEstimate = list.estimatedExtent();
    const double oldTotal = list.prefix(list.count, true);
    struct RequestedAnchor { uint32_t index, kind; double oldStart; };
    std::optional<RequestedAnchor> request;
    bool measuredChange = false;
    bool measuredUnmeasuredAbove = false;
    for (int row = table.integers(slot)[kFirstChild]; row >= 0; row = table.integers(row)[kNextSibling]) {
      const auto bound = lists.rows.find(row);
      if (bound == lists.rows.end() || bound->second.index >= list.count) continue;
      auto& binding = bound->second;
      const uint32_t index = binding.index;
      if (binding.epoch != binding.placedEpoch || binding.key != list.keys[index]) continue;
      const double extent = peach_layout::listRowExtent(row, horizontal,
          table.doubles(row)[horizontal ? kWidth : kHeight]);
      const double previous = list.extentAt(index);
      bool ownsResize = false;
      if (binding.transition) {
        ownsResize = binding.ownResize && canAnchor &&
            lists.frame - binding.transition->frame <= 2;
        if (previous >= 0 && extent != previous &&
            (!binding.ownResize || ownsResize)) {
          const auto& transition = binding.transition;
          if (list.motion) {
            if (transition->driver) list.motion->resizeDrivers[binding.key] = *transition->driver;
            if (transition->report) list.motion->reportResizes.insert(binding.key);
          }
          const double start = grid.start(list, index);
          if (transition->anchor && canAnchor && start < position + viewport - trailing &&
              start + previous > position + leading && (!request || index < request->index))
            request = RequestedAnchor{index, transition->anchor, start};
          if (ownsResize) {
            binding.transition->frame = lists.frame;
            binding.transition->report = false;
          }
        }
        if (!ownsResize) binding.transition.reset();
      }
      if (extent == previous) continue;
      if (index < anchor && !(previous >= 0)) measuredUnmeasuredAbove = true;
      if (binding.ownResize && !ownsResize && list.motion) list.motion->resizeDrivers[binding.key] = {};
      list.extents.set(index, extent);
      measuredChange |= extent != (previous == kAwaitingRow ? 0 : std::isnan(previous) ? oldEstimate : previous);
    }
    measuredChange |= list.extents.hasUnknown() && list.estimatedExtent() != oldEstimate;
    const double originShift = !seeking && std::isfinite(priorOrigin) ? grid.origin - priorOrigin : 0;
    const bool nearTop = offset < viewport * 2 || offset - list.base < viewport * 2;
    const bool anchorEligible = (!list.following || !canAnchor) && list.count &&
        (prepended || anchoredMeasured || (list.followEnd && measuredUnmeasuredAbove) || pastLeading) &&
        host.overflowAnchor(scroll);
    // hold the anchor's coordinate steady during a live scroll so estimate drift does not
    // move every mounted row and shift the scroll offset on every commit
    const bool holdBase = list.userScroll && list.rangeVelocity != 0 && !seeking && !request && !prepended &&
        !list.motion && !nearTop && originShift == 0 && anchorEligible;
    bool heldBase = false;
    bool foldedBase = false;
    if (holdBase && measuredChange) {
      const double delta = list.prefix(anchor, true) - oldUnrounded;
      if (delta != 0) {
        list.base -= delta;
        heldBase = true;
      }
    } else if (!holdBase && list.base != 0) {
      list.base = 0;
      measuredChange = true;
      foldedBase = true;
    }
    lists.dirty |= measuredChange;
    double shift = heldBase || (foldedBase && !pastLeading) ? 0
        : (measuredChange ? grid.start(list, anchor) - oldStart : 0);
    const bool preserve = (!list.following || !canAnchor) && (shift || originShift) && list.count &&
        (prepended || anchoredMeasured || (list.followEnd && measuredUnmeasuredAbove) || pastLeading) &&
        host.overflowAnchor(scroll);
    if (preserve) shift += originShift;
    bool clamped = false;
    if (request) {
      const auto [index, kind, before] = *request;
      const auto range = host.scrollRange(scroll, horizontal, list.prefix(list.count, true) - oldTotal);
      const double start = grid.start(list, index);
      const double extent = list.value(index);
      const bool keepsEnd = kind == 2 && list.following && start >= range.max + leading &&
          start < range.max + viewport - trailing;
      if (!keepsEnd) {
        double target = position + start - before + originShift;
        if (kind == 2) {
          const double header = start - leading;
          target = extent >= viewport - leading - trailing ? header
              : std::min(header, std::max(target, start + extent - viewport + trailing));
        }
        target = std::clamp(target, range.min, range.max);
        // a resizing row can change end following without moving the viewport.
        const bool wasFollowing = list.following;
        list.following = list.followEnd && target >= range.max - 0.01;
        if (target == position && wasFollowing != list.following)
          host.shiftScroll(scroll, horizontal, 0, 0);
        if (!list.following) {
          host.followingEnd(scroll, horizontal);
          if (target != position) host.shiftScroll(scroll, horizontal, target - position, 0);
          list.anchorIndex = index;
          continue;
        }
      }
    }
    if (list.following) {
      if (canAnchor) {
        shift = 0;
        if (!measuredChange) {
          const double end = host.followingEnd(scroll, horizontal);
          const bool moved = end != list.followedEdge;
          list.followedEdge = end;
          const double difference = end - position;
          // a host can report the same edge after dividing pixels into points
          const double magnitude = std::max(std::abs(end), geometry[horizontal ? kWidth : kHeight]);
          // a stationary edge leaves the host in charge of the drag and its rubber-band return.
          if (moved && std::abs(difference) > magnitude * std::numeric_limits<double>::epsilon())
            shift = difference;
        }
      } else {
        // preserve above-anchor shifts while scrolling near the end without fighting tail rubber-band
        if (!preserve) shift = 0;
        else if (std::isfinite(list.followedEdge)) list.followedEdge += shift;
      }
    } else if (measuredChange && !host.scrolling(scroll)) {
      // a resting reader the rows no longer reach moves to the new end in layout, so the rows
      // spring down to it; the range still holds the content laid out before this measure
      const double end = host.scrollRange(scroll, horizontal, list.prefix(list.count, true) - oldTotal).max;
      if (position <= host.scrollRange(scroll, horizontal).max && position + shift > end) {
        shift = end - position;
        clamped = true;
      }
    }
    if (shift != 0 && ((list.following && canAnchor) || clamped || preserve))
      host.shiftScroll(scroll, horizontal, shift, list.velocity);
  }
  if (lists.dirty) return true;
  for (auto& [slot, list] : lists.lists) list.pending = true;
  return false;
}

void present(Lists& lists, Host& host) {
  auto& table = host.table();
  if (!lists.motionCount) return;
  for (auto& [slot, list] : lists.lists) {
    if (!list.motion) continue;
    const int scroll = scrollOf(host, slot);
    if (scroll < 0) continue;
    auto& motion = *list.motion;
    const bool horizontal = host.horizontal(scroll);
    const auto* geometry = table.doubles(scroll);
    const double offset = host.scrollOffset(scroll, horizontal);
    const double viewport = geometry[horizontal ? kWidth : kHeight];
    const double start = origin(host, slot, scroll, horizontal);
    const auto [leading, trailing] = host.insets(scroll, horizontal);
    const double visibleOffset = offset + leading;
    const double visibleExtent = std::max(0.0, viewport - leading - trailing);
    const bool scrolling = motion.scrolling || lists.seeking.contains(scroll) || host.scrolling(scroll);
    const bool animate = motion.ready && !scrolling && !host.reducedMotion() && visibleExtent > 0;
    if (!animate) stopMotion(lists, host, slot);
    std::unordered_map<uint64_t, RowPosition> next;
    std::unordered_map<uint64_t, peach_list_change> changes;
    std::vector<std::pair<uint32_t, double>> immediate;
    Driver displacement;
    int displacementRow = -1;
    const auto& config = motion.config;
    const double time = host.nowMs();
    const auto announce = [&](int row, RowMotion& animation, uint32_t kind,
                              const std::shared_ptr<LinkedProgress>& linked) {
      if (animation.run && !animation.settled)
        host.emitProjection(row, animation.change, animation.run, true);
      animation.linked = linked && linked->owner == row ? linked : nullptr;
      animation.run = ++lists.nextRun;
      animation.change = kind;
      animation.settled = false;
      host.emitProjection(row, kind, animation.run, false);
    };
    if (animate && !motion.removed.empty()) displacement = config[PEACH_LIST_REMOVE];
    for (int row = table.integers(slot)[kFirstChild]; row >= 0;
         row = table.integers(row)[kNextSibling]) {
      const auto found = lists.rows.find(row);
      if (found == lists.rows.end()) continue;
      auto& binding = found->second;
      if (binding.exiting && !binding.announcedExit) {
        binding.announcedExit = true;
        auto& animation = lists.presenting.try_emplace(row, RowMotion{slot, horizontal}).first->second;
        animation.exiting = true;
        const auto& driver = config[PEACH_LIST_REMOVE];
        animation.exitFades = animate && bool(driver);
        const auto linked = animation.exitFades && driver->front() == 6
            ? std::make_shared<LinkedProgress>(row) : nullptr;
        if (animation.exitFades) animation.opacity.retarget(1, time, driver, linked);
        announce(row, animation, PEACH_LIST_REMOVE, linked);
        host.presentationChanged(row);
      }
      if (binding.index >= list.count ||
          found->second.epoch != found->second.placedEpoch)
        continue;
      const uint32_t index = found->second.index;
      const uint64_t key = list.keys[index];
      const auto* d = table.doubles(row);
      const RowPosition position{row, index, start + d[horizontal ? kX : kY], list.value(index)};
      next.emplace(key, position);
      if (!animate) continue;
      const auto old = motion.before.find(key);
      const bool visible = onScreen(position, visibleOffset, visibleExtent) ||
          (old != motion.before.end() && onScreen(old->second, motion.offset + motion.leading, motion.viewport));
      const auto insertion = motion.inserted.find(key);
      if (insertion != motion.inserted.end()) {
        const auto kind = insertion->second.kind;
        changes.emplace(key, kind);
        if (visible && !displacement) {
          displacement = config[kind];
          displacementRow = row;
        }
      } else if (old != motion.before.end() && old->second.slot == row && old->second.extent != position.extent) {
        changes.emplace(key, PEACH_LIST_RESIZE);
        const auto& driver = motion.resizeDriver(key);
        if (visible && driver) {
          if (!displacement) {
            displacement = driver;
            displacementRow = row;
          }
        } else immediate.emplace_back(index, position.extent - old->second.extent);
      } else if (motion.moved.contains(key)) {
        changes.emplace(key, PEACH_LIST_MOVE);
        if (visible && !displacement) {
          displacement = config[PEACH_LIST_MOVE];
          displacementRow = row;
        }
      }
    }

    if (displacement && !immediate.empty()) std::sort(immediate.begin(), immediate.end());
    const auto immediateBefore = [&](uint32_t index) {
      double shift = 0;
      for (const auto& [row, delta] : immediate) {
        if (row >= index) break;
        shift += delta;
      }
      return shift;
    };
    const double corrected = list.following ? immediateBefore(list.count)
        : immediateBefore(list.anchorIndex);
    // seed inserts from the survivor's presentation before any row retargets
    for (auto& [key, insertion] : motion.inserted) {
      if (!animate) break;
      if (!next.contains(key)) continue;
      insertion.shift = insertion.speed = 0;
      auto index = insertion.index;
      while (index-- > 0) {
        const uint64_t key = list.keys[index];
        if (motion.inserted.contains(key)) continue;
        const auto now = next.find(key);
        const auto old = motion.before.find(key);
        if (now == next.end() || old == motion.before.end() || old->second.slot != now->second.slot) break;
        insertion.shift = old->second.start - motion.offset - (now->second.start - offset) +
            immediateBefore(index) - corrected;
        const auto running = lists.presenting.find(now->second.slot);
        if (running != lists.presenting.end())
          insertion.shift += running->second.position.sample(time, &insertion.speed);
        break;
      }
    }
    const auto displacementLink = displacement && displacement->front() == 6 && displacementRow >= 0
        ? std::make_shared<LinkedProgress>(displacementRow) : nullptr;
    for (const auto& [key, row] : next) {
      if (!animate) break;
      const auto old = motion.before.find(key);
      const bool same = old != motion.before.end() && old->second.slot == row.slot;
      const auto previous = lists.presenting.find(row.slot);
      const bool returning = previous != lists.presenting.end() && previous->second.exiting;
      if (!onScreen(row, offset, viewport) &&
          !returning &&
          (!same || !onScreen(old->second, motion.offset, motion.frameViewport))) continue;
      const auto change = changes.find(key);
      if (change == changes.end() && !same) continue;
      const auto kind = change == changes.end() ? PEACH_LIST_MOVE : change->second;
      const bool observed = change != changes.end() && (motion.report[kind] || motion.reportResizes.contains(key));
      const Driver placement = displacement && displacement->front() == 6 && !displacementLink
          ? config[PEACH_LIST_MOVE] : displacement;
      const Driver ownDriver = change == changes.end() ? Driver{}
          : kind == PEACH_LIST_RESIZE ? motion.resizeDriver(key) : config[kind];
      const Driver driver = same && !ownDriver ? placement : ownDriver;
      const auto linked = !driver || driver->front() != 6 ? nullptr
          : (!ownDriver || row.slot == displacementRow) && displacementLink
              ? displacementLink : std::make_shared<LinkedProgress>(row.slot);
      if (!driver && !observed && !returning) continue;
      const auto& binding = lists.rows.at(row.slot);
      const auto insertion = motion.inserted.find(key);
      const auto* entry = !returning && !same && insertion != motion.inserted.end() ? &insertion->second : nullptr;
      const double shift = returning ? binding.exitY - (row.start - offset)
          : same ? old->second.start - motion.offset - (row.start - offset) +
              immediateBefore(row.index) - corrected
          : entry ? entry->shift : 0;
      const double clip = returning ? row.extent - binding.exitExtent
          : same ? (ownDriver ? row.extent - old->second.extent : 0) : row.extent;
      const bool project = driver && std::abs(shift) <= viewport &&
          (returning || std::abs(shift) >= 0.01 || std::abs(clip) >= 0.01);
      if (!project && !observed && !returning) continue;
      auto& animation = lists.presenting.try_emplace(row.slot, RowMotion{slot, horizontal}).first->second;
      if (returning) {
        const double opacity = animation.exitFades ? animation.opacity.sample(time) : 1;
        animation.exiting = animation.exitFades = false;
        animation.opacity = {};
        if (project) animation.opacity.retarget(opacity - 1, time, driver, linked);
        else animation.position = animation.clip = {};
      }
      if (observed || returning) announce(row.slot, animation, kind, linked);
      if (project && std::abs(shift) >= 0.01)
        animation.position.retarget(shift, time, driver, linked, entry ? entry->speed : 0);
      if (project && std::abs(clip) >= 0.01) {
        const double hidden = animation.clip.retarget(clip, time, driver, linked);
        animation.fadeOrigin = hidden + animation.fade(hidden - clip);
      }
      host.presentationChanged(row.slot);
    }
    motion.before = std::move(next);
    motion.removed.clear();
    motion.moved.clear();
    motion.resizeDrivers.clear();
    motion.reportResizes.clear();
    for (auto it = motion.inserted.begin(); it != motion.inserted.end();) {
      const auto index = it->second.index;
      const RowPosition estimated{-1, index, start + list.prefix(index), list.value(index)};
      if (!animate || motion.before.contains(it->first) ||
          (list.extentAt(index) != kAwaitingRow && !onScreen(estimated, visibleOffset, visibleExtent)))
        it = motion.inserted.erase(it);
      else ++it;
    }
    motion.leading = leading;
    motion.offset = offset;
    motion.viewport = visibleExtent;
    motion.frameViewport = viewport;
    motion.ready = visibleExtent > 0 && (list.count == 0 || !motion.before.empty());
  }
}

void scrollPhase(Lists& lists, Host& host, int scroll, peach_scroll_phase phase, double vx, double vy) {
  if (phase == PEACH_SCROLL_DRAG_BEGAN) lists.seeking.erase(scroll);
  const bool started = phase == PEACH_SCROLL_DRAG_BEGAN || phase == PEACH_SCROLL_MOMENTUM_BEGAN;
  const bool ended = phase == PEACH_SCROLL_DRAG_ENDED || phase == PEACH_SCROLL_MOMENTUM_ENDED;
  if (!lists.motionCount && !started && !ended) return;
  for (auto& [slot, list] : lists.lists) {
    if ((!started && !ended && !list.motion) || scrollOf(host, slot) != scroll) continue;
    if (ended) {
      list.rangeVelocity = 0;
      list.userScroll = false;
      if (!host.expandOverscan()) {
        list.contract = true;
        list.pending = true;
      }
      if (list.base != 0) host.requestLayout(slot);
    } else if (started) {
      list.contract = false;
      if (phase == PEACH_SCROLL_MOMENTUM_BEGAN) {
        const double vel = host.horizontal(scroll) ? vx : vy;
        if (vel != 0) {
          list.velocity = list.rangeVelocity = vel;
          list.userScroll = true;
          list.pending = true;
        }
      }
    }
    if (!list.motion) continue;
    if (phase == PEACH_SCROLL_DRAG_BEGAN || phase == PEACH_SCROLL_MOMENTUM_BEGAN) {
      list.motion->scrolling = true;
      list.motion->inserted.clear();
    } else if (ended) {
      list.motion->scrolling = false;
    }
  }
}

bool scrolled(Lists& lists, Host& host, int scroll, double vx, double vy, bool nativeViewport,
                   peach_scroll_source source) {
  bool needsFrame = false;
  for (auto& [slot, list] : lists.lists)
    if (scrollOf(host, slot) == scroll) {
      const bool horizontal = host.horizontal(scroll);
      list.velocity = horizontal ? vx : vy;
      // an anchor or viewport correction is not a new sample of scroll velocity.
      if (source != PEACH_SCROLL_LAYOUT) {
        list.rangeVelocity = list.velocity;
        list.userScroll = source == PEACH_SCROLL_USER;
        if (list.userScroll) list.contract = false;
        list.prependAnchor = PEACH_LIST_UNBOUND;
      }
      // the list's own layout shifts keep the baseline rows animate from; an inset or
      // keyboard move the host reports is not a row change
      if (list.motion && (source != PEACH_SCROLL_LAYOUT || nativeViewport)) {
        auto& motion = *list.motion;
        const double offset = host.scrollOffset(scroll, horizontal);
        if (std::abs(offset - motion.offset) > motion.viewport) stopMotion(lists, host, slot);
        motion.offset = offset;
        if (source != PEACH_SCROLL_LAYOUT) motion.inserted.clear();
      }
      // a layout report can pair an offset from the previous layout with the new range
      if (list.followEnd && source != PEACH_SCROLL_LAYOUT)
        list.following = atEnd(list, host, scroll, horizontal);
      if (list.base != 0 && source != PEACH_SCROLL_LAYOUT) {
        const double viewport = host.table().doubles(scroll)[horizontal ? kWidth : kHeight];
        const double offset = host.scrollOffset(scroll, horizontal) - origin(host, slot, scroll, horizontal);
        if (viewport > 0 && (offset < viewport * 2 || offset - list.base < viewport * 2))
          host.requestLayout(slot);
      }
      if (nativeViewport && !list.pending) window(host, slot, list, true);
      else list.pending = true;
      needsFrame |= list.pending;
    }
  return needsFrame;
}

bool pending(const Lists& lists) {
  for (const auto& [_, row] : lists.presenting) if (!row.settled) return true;
  for (const auto& [slot, list] : lists.lists) if (list.pending) return true;
  return false;
}

#ifndef PEACH_STANDALONE_WASM_LISTS
double nextTrim(const Lists& lists) {
  double next = NAN;
  for (const auto& [slot, list] : lists.lists)
    if (list.planned && std::isfinite(list.planned->trimAt))
      next = std::fmin(next, list.planned->trimAt);
  return next;
}
#endif

bool pinned(const Lists& lists, int slot) {
  const auto found = lists.rows.find(slot);
  return found != lists.rows.end() && found->second.pinned &&
      found->second.index != PEACH_LIST_UNBOUND;
}

uint32_t boundIndex(const Lists& lists, int slot) {
  const auto found = lists.rows.find(slot);
  return found == lists.rows.end() ? PEACH_LIST_UNBOUND : found->second.index;
}

bool visibleWindow(const Lists& lists, Host& host, int slot, uint32_t& first, uint32_t& end) {
  const auto found = lists.lists.find(slot);
  if (found == lists.lists.end() || !found->second.count) return false;
  const int scroll = scrollOf(host, slot);
  if (scroll < 0) return false;
  const bool horizontal = host.horizontal(scroll);
  const double viewport = host.table().doubles(scroll)[horizontal ? kWidth : kHeight];
  if (!(viewport > 0)) return false;
  const double offset = host.scrollOffset(scroll, horizontal) - origin(host, slot, scroll, horizontal);
  const auto& list = found->second;
  first = uint32_t(list.find(std::max(0.0, offset)));
  end = uint32_t(list.find(std::max(0.0, offset + viewport))) + 1;
  return true;
}

#ifndef PEACH_STANDALONE_WASM_LISTS
bool rowPlan(Lists& lists, Host& host, int slot, uint32_t sequence, peach_list_plan& out) {
  auto found = lists.lists.find(slot);
  if (found == lists.lists.end()) return false;
  auto& list = found->second;
  if (!list.planned || list.planned->needsPlan || list.sequence != sequence) return false;
  if (list.planned->computedSequence != sequence) planRows(lists, host, slot, list);
  const auto& plan = list.planned->plan;
  const auto& rows = plan.rows;
  out = {rows.urgent.data(), uint32_t(rows.urgent.size()),
         rows.rows ? rows.rows->data() : nullptr, rows.rows ? uint32_t(rows.rows->size()) : 0,
         plan.prefetch.data(), uint32_t(plan.prefetch.size()), rows.rows.has_value()};
  return true;
}
#endif

void frame(Lists& lists, Host& host, double frameTime) {
  ++lists.frame;
  for (auto& [slot, list] : lists.lists) {
    if (list.pending) {
      if (list.budgetTime != frameTime) {
        list.budgetTime = frameTime;
        list.budget = frameBudgetFor(host, list);
      }
      window(host, slot, list);
    }
#ifndef PEACH_STANDALONE_WASM_LISTS
    if (!list.planned || !(list.planned->trimAt <= frameTime)) continue;
    auto& plan = *list.planned;
    plan.trimAt = NAN;
    const int scroll = scrollOf(host, slot);
    if (scroll < 0) continue;
    if (host.scrolling(scroll)) {
      plan.trimAt = frameTime + 150;
      continue;
    }
    uint32_t first, end;
    if (!visibleWindow(lists, host, slot, first, end) || !plan.retention.trim({first, end})) continue;
    plan.plan = {};
    plan.plan.rows.rows = plan.retention.publish(plan.pinned);
    if (plan.retention.needsTrim()) plan.trimAt = frameTime + 150;
    plan.computedSequence = nextSequence(list);
    host.emitRange(slot, {list.first, list.end, list.sequence | kPlanOnly, first, end}, frameTime);
#endif
  }
  const double time = host.nowMs();
  for (auto it = lists.presenting.begin(); it != lists.presenting.end();) {
    auto& row = it->second;
    if (row.settled) { ++it; continue; }
    if (host.reducedMotion()) row.position = row.clip = row.opacity = {};
    for (const auto* track : {&row.position, &row.clip, &row.opacity})
      if (auto& link = track->linked; link && !link->finished && link->frame != lists.frame) {
        link->frame = lists.frame;
        const auto owner = lists.presenting.find(link->owner);
        if (owner == lists.presenting.end() || owner->second.linked != link) link->finished = true;
        else if (link->value) link->progress = host.progress(link->owner, link->value);
      }
    host.presentationChanged(it->first);
    if (row.position.active(time) || row.opacity.active(time) || row.clip.active(time)) ++it;
    else {
      if (row.run) host.emitProjection(it->first, row.change, row.run, true);
      if (row.exiting) {
        row.settled = true;
        ++it;
      } else it = lists.presenting.erase(it);
    }
  }
}

bool hasPresentation(const Lists& lists) {
  return !lists.presenting.empty() || !lists.retainedClips.empty();
}

Presentation presentation(const Lists& lists, int slot, double time) {
  const auto& presenting = lists.presenting;
  const bool retained = !lists.retainedClips.empty() && lists.retainedClips.contains(slot);
  if (presenting.empty()) return {.clipping = retained};
  const auto found = presenting.find(slot);
  if (found == presenting.end()) return {.clipping = retained};
  const auto& row = found->second;
  const double hidden = row.clip.sample(time);
  const double opacity = row.exitFades ? row.opacity.sample(time) : 1 + row.opacity.sample(time);
  return {row.position.sample(time), std::clamp(opacity, 0.0, 1.0),
    hidden, row.horizontal, retained || row.clip.active(time), row.fade(hidden)};
}

// every row the scroll viewport shows is bound and placed
static bool scrollCovered(const Lists& lists, Host& host, int scroll) {
  if (!host.isScroll(scroll)) return true;
  const bool horizontal = host.horizontal(scroll);
  const double viewport = host.table().doubles(scroll)[horizontal ? kWidth : kHeight];
  if (viewport <= 0) return true;
  for (const auto& [slot, list] : lists.lists) {
    if (!list.count || scrollOf(host, slot) != scroll) continue;
    if (!list.rowOf.matches(list.count)) return false;
    const double offset = host.scrollOffset(scroll, horizontal) - origin(host, slot, scroll, horizontal);
    const auto first = static_cast<uint32_t>(list.find(std::max(0.0, offset)));
    const auto end = static_cast<uint32_t>(list.find(std::max(0.0, offset + viewport))) + 1;
    for (uint32_t index = first; index < end; ++index)
      if (list.rowOf.get(index) < 0) return false;
  }
  return true;
}

bool scrollNeedsRefill(const Lists& lists, Host& host, int scroll) {
  return !scrollCovered(lists, host, scroll);
}

bool subtreeAwaitingRows(const Lists& lists, Host& host, int ancestorSlot,
                         bool (*isDescendant)(int slot, int ancestor)) {
  if (ancestorSlot < 0) return false;
  auto& table = host.table();
  for (const auto& [slot, list] : lists.lists) {
    if (!list.count) continue;
    bool descendant = false;
    if (isDescendant) {
      descendant = isDescendant(slot, ancestorSlot);
    } else {
      for (int parent = slot; parent >= 0; parent = table.integers(parent)[kParent]) {
        if (parent == ancestorSlot) {
          descendant = true;
          break;
        }
      }
    }
    if (!descendant) continue;
    const int scroll = scrollOf(host, slot);
    if (scroll < 0) continue;
    const bool horizontal = host.horizontal(scroll);
    const double viewport = table.doubles(scroll)[horizontal ? kWidth : kHeight];
    if (viewport <= 0 || !scrollCovered(lists, host, scroll)) return true;
  }
  return false;
}

bool scrollJoinsEnd(const Lists& lists, Host& host, int scroll, double rest, double travel) {
  if (!host.isScroll(scroll) || travel <= 0) return false;
  const bool horizontal = host.horizontal(scroll);
  const double viewport = host.table().doubles(scroll)[horizontal ? kWidth : kHeight];
  const double gap = host.scrollRange(scroll, horizontal).max - rest;
  if (viewport <= 0 || gap <= 0 || gap > viewport * 0.1) return false;
  for (const auto& [slot, list] : lists.lists)
    if (list.followEnd && scrollOf(host, slot) == scroll) return true;
  return false;
}

bool followingEnd(const Lists& lists, Host& host, int scroll) {
  if (lists.seeking.contains(scroll)) return true;
  for (const auto& [slot, list] : lists.lists)
    if (list.following && scrollOf(host, slot) == scroll) return true;
  return false;
}

void seek(Lists& lists, Host& host, int scroll, double velocity) {
  if (!host.isScroll(scroll)) return;
  lists.seeking[scroll] = {velocity};
  for (const auto& [slot, list] : lists.lists)
    if (list.base != 0 && scrollOf(host, slot) == scroll) host.requestLayout(slot);
}

SeekState seekFrame(Lists& lists, Host& host, int scroll, double timeMs, double intervalMs, double end,
                    double& position) {
  const auto found = lists.seeking.find(scroll);
  if (found == lists.seeking.end()) return SeekState::none;
  auto& seek = found->second;
  // the display clock can include an idle gap from before the seek started.
  const double elapsed = (std::isnan(seek.lastFrameMs)
      ? std::min(intervalMs, 1000.0 / 60.0)
      : std::max(0.0, timeMs - seek.lastFrameMs)) / 1000.0;
  seek.lastFrameMs = timeMs;
  const double viewport = host.table().doubles(scroll)[host.horizontal(scroll) ? kWidth : kHeight];
  const double arrival = viewport * kSeekArrival;
  // a long trip would cross rows faster than they can mount, so it starts near the end.
  // this frame only moves there; rows are placed against that place from the next
  if (std::exchange(seek.fresh, false) && end - position > viewport * kSeekCut) {
    seek.wait = kSeekCoverWait;
    position = end - arrival;
    return SeekState::moving;
  }
  if (seek.wait > 0) {
    // the reader holds still while rows there measure, whichever way they move the end
    seek.wait -= elapsed;
    if (seek.wait <= 0 || scrollCovered(lists, host, scroll)) {
      seek.wait = 0;
      // at this speed the spring is a plain decelerating arrival
      seek.velocity = kSeekFrequency * (end - position);
    }
    return SeekState::moving;
  }
  const double distance = position - end;
  const double decay = std::exp(-kSeekFrequency * elapsed);
  const double drive = seek.velocity + kSeekFrequency * distance;
  const double next = (distance + drive * elapsed) * decay;
  seek.velocity = (seek.velocity - kSeekFrequency * drive * elapsed) * decay;
  if (std::abs(next) < 0.25 && std::abs(seek.velocity) < 30) {
    lists.seeking.erase(found);
    position = end;
    return SeekState::arrived;
  }
  position = end + next;
  return SeekState::moving;
}

void seekStop(Lists& lists, int scroll) { lists.seeking.erase(scroll); }

peach_status readItem(const Lists& lists, Host& host, int listSlot, ItemTarget& target,
                      peach_list_item_record* out) {
  const auto found = lists.lists.find(listSlot);
  if (found == lists.lists.end()) return PEACH_E_INVALID;
  const auto& list = found->second;
  auto index = target.index;
  if (target.key && (index >= list.count || list.keys[index] != target.key)) {
    const auto match = std::find(list.keys.begin(), list.keys.end(), target.key);
    if (match == list.keys.end()) return PEACH_E_STALE_HANDLE;
    index = uint32_t(match - list.keys.begin());
  }
  if (index >= list.count) return PEACH_E_INVALID;
  const int scroll = scrollOf(host, listSlot);
  if (scroll < 0) return PEACH_E_STATE;
  auto& table = host.table();
  const auto scrollNode = table.handle(scroll);
  if (target.scroll && target.scroll != scrollNode) return PEACH_E_STALE_HANDLE;
  target = {index, list.keys[index], scrollNode};
  if (!out) return PEACH_OK;
  const bool horizontal = host.horizontal(scroll);
  const auto* d = table.doubles(listSlot);
  const double start = origin(host, listSlot, scroll, horizontal) + list.prefix(index, true);
  const double cross = origin(host, listSlot, scroll, !horizontal);
  const int row = list.rowOf.matches(list.count) ? list.rowOf.get(index) : -1;
  *out = {horizontal ? peach_rect{start, cross, list.value(index), d[kHeight]}
                     : peach_rect{cross, start, d[kWidth], list.value(index)},
          row >= 0 ? table.handle(row) : 0, uint32_t(list.extentAt(index) >= 0)};
  return PEACH_OK;
}

peach_status readRow(const Lists& lists, Host& host, int rowSlot, peach_list_row_record* out) {
  if (!out) return PEACH_E_INVALID;
  const auto binding = lists.rows.find(rowSlot);
  const int parent = host.table().integers(rowSlot)[kParent];
  const auto list = lists.lists.find(parent);
  if (binding == lists.rows.end() || list == lists.lists.end() ||
      binding->second.index >= list->second.count) return PEACH_E_STATE;
  const auto& value = binding->second;
  *out = {value.key, value.epoch, value.index, list->second.count, uint32_t(value.pinned)};
  return PEACH_OK;
}

}  // namespace peach::list
