#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_set>
#include <vector>

namespace peach::list {

struct RowRange {
  uint32_t first = 0, end = 0;
  bool operator==(const RowRange&) const = default;
  bool empty() const { return first >= end; }
  bool contains(uint32_t row) const { return row >= first && row < end; }
  bool contains(RowRange range) const { return range.first >= first && range.end <= end; }
  bool intersects(RowRange range) const { return range.first < end && range.end > first; }
};

struct RowWindow {
  RowRange rows, visible;
};

template<class Mounted>
bool rowsCovered(RowRange range, const Mounted& mounted) {
  for (uint32_t index = range.first; index < range.end; ++index)
    if (!mounted(index)) return false;
  return true;
}

class RowRetention {
 public:
  struct Plan {
    std::vector<uint32_t> urgent;
    std::optional<std::vector<uint32_t>> rows;
  };

  Plan apply(RowWindow window, bool urgent, bool reserve,
             std::span<const uint32_t> mounted, std::span<const uint32_t> pinned,
             uint32_t retainedViewports = 2, uint32_t retainedRows = 0,
             uint32_t viewportRows = 0) {
    const uint32_t required = window.rows.end - window.rows.first;
    const uint32_t visible = viewportRows ? viewportRows : (window.visible.end - window.visible.first);
    const uint64_t capacity = uint64_t(required) + retainedViewports * uint64_t(visible);
    capacity_ = retainedViewports
        ? capacity
        : std::min(std::max(capacity_, capacity), capacity + retainedRows);
    uint64_t spare = capacity_ + (reserve ? capacity_ / 2 : 0) - required;
    const auto previous = recent_.empty() ? mounted : std::span<const uint32_t>(recent_);
    std::vector<uint32_t> next;
    for (auto row = previous.rbegin(); row != previous.rend() && spare; ++row) {
      if (window.rows.contains(*row) || std::binary_search(pinned.begin(), pinned.end(), *row) ||
          !std::binary_search(mounted.begin(), mounted.end(), *row)) continue;
      next.push_back(*row);
      --spare;
    }
    std::reverse(next.begin(), next.end());
    append(next, window.rows);
    recent_.swap(next);
    active_ = window.rows;

    Plan result;
    auto rows = orderedRows(pinned);
    const bool waitingForVisible = urgent && !rowsCovered(window.visible, [&](uint32_t index) {
      return std::binary_search(mounted.begin(), mounted.end(), index);
    });
    if (waitingForVisible && pendingVisible_ != window.visible) {
      const bool speculative = std::any_of(rows.begin(), rows.end(), [&](uint32_t index) {
        return !window.visible.contains(index) && !std::binary_search(mounted.begin(), mounted.end(), index);
      });
      if (!speculative) {
        result.urgent = rows;
      } else {
        result.urgent.assign(mounted.begin(), mounted.end());
        append(result.urgent, window.visible);
        order(result.urgent, pinned);
      }
    }
    pendingVisible_ = waitingForVisible ? window.visible : RowRange{};
    if (rows != published_ || !result.urgent.empty()) {
      published_ = rows;
      if (rows != result.urgent) result.rows = std::move(rows);
    }
    return result;
  }

  bool needsTrim() const { return recent_.size() > capacity_; }
  bool hasRows() const { return !recent_.empty(); }

  bool trim(RowRange visible) {
    if (!needsTrim() || visible.empty()) return false;
    const uint32_t viewport = visible.end - visible.first;
    const uint32_t nearFirst = visible.first - std::min(visible.first, viewport);
    const uint64_t nearEnd = uint64_t(visible.end) + viewport;
    const auto found = std::find_if(recent_.begin(), recent_.end(), [&](uint32_t index) {
      return !active_.contains(index) && (index < nearFirst || index >= nearEnd);
    });
    if (found == recent_.end()) return false;
    recent_.erase(found);
    return true;
  }

  const std::vector<uint32_t>& publish(std::span<const uint32_t> pinned) {
    published_ = orderedRows(pinned);
    return published_;
  }

  std::vector<uint32_t> prefetch(RowRange visible, uint32_t count, uint32_t ahead) {
    if (prefetched_.size() > 512) prefetched_.clear();
    visible.first = std::min(visible.first, count);
    visible.end = std::min(visible.end, count);
    std::vector<uint32_t> next;
    const auto warm = [&](uint32_t first, uint32_t end) {
      for (uint32_t index = first; index < end; ++index)
        if (prefetched_.insert(index).second) next.push_back(index);
    };
    warm(visible.end, visible.end + std::min(ahead, count - visible.end));
    warm(visible.first - std::min(ahead, visible.first), visible.first);
    return next;
  }

  template<class Remap>
  void remap(const Remap& indexOf) {
    size_t kept = 0;
    for (uint32_t index : recent_) {
      if (auto next = indexOf(index)) recent_[kept++] = *next;
    }
    recent_.resize(kept);
    std::unordered_set<uint32_t> mapped;
    for (uint32_t index : prefetched_) {
      if (auto next = indexOf(index)) mapped.insert(*next);
    }
    prefetched_.swap(mapped);
    active_ = {};
    published_.clear();
    pendingVisible_ = {};
  }

 private:
  std::vector<uint32_t> orderedRows(std::span<const uint32_t> pinned) const {
    auto result = recent_;
    order(result, pinned);
    return result;
  }

  static void append(std::vector<uint32_t>& rows, RowRange range) {
    for (uint32_t index = range.first; index < range.end; ++index) rows.push_back(index);
  }
  static void order(std::vector<uint32_t>& rows, std::span<const uint32_t> pinned) {
    rows.insert(rows.end(), pinned.begin(), pinned.end());
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
  }

  RowRange active_, pendingVisible_;
  uint64_t capacity_ = 0;
  std::vector<uint32_t> recent_, published_;
  std::unordered_set<uint32_t> prefetched_;
};

template<class Mounted>
uint32_t rowsInFlight(RowWindow requested, RowRange visible, uint32_t limit, const Mounted& mounted) {
  uint32_t count = 0;
  for (uint32_t index = requested.rows.first; index < requested.rows.end && count < limit; ++index) {
    if (!visible.contains(index) && !requested.visible.contains(index))
      count += !mounted(index);
  }
  return count;
}

template<class Mounted>
RowRange admitRows(RowRange visible, RowRange wanted, RowRange requested, bool back,
                   uint32_t release, uint32_t& budget, const Mounted& mounted) {
  const auto admit = [&](uint32_t index) {
    if (mounted(index) || requested.contains(index)) return true;
    if (!budget) return false;
    --budget;
    return true;
  };
  RowRange rows = visible;
  const auto grow = [&](bool before) {
    if (before) {
      while (rows.first > wanted.first && admit(rows.first - 1)) --rows.first;
    } else {
      while (rows.end < wanted.end && admit(rows.end)) ++rows.end;
    }
  };
  grow(back);
  grow(!back);
  if (!requested.empty() && release && visible.intersects(requested)) {
    rows.first = std::min(rows.first, requested.first + release);
    rows.end = std::max(rows.end, requested.end - std::min(release, requested.end));
  }
  return rows;
}

struct RowGeometry {
  double start, end;
};

struct WindowGeometry {
  double offset, inset, width, height, contentWidth, contentHeight;
};

struct WindowSample {
  WindowGeometry geometry;
  uint32_t count;
  RowRange denseMounted;
  double estimate, lead;
  std::optional<double> coastTarget;
  bool dragging, decelerating, seeking, attached, layoutStable, keysStable;
  bool preparingReturn, refillAllowed, frame;
  uint32_t speculativeBudget = 1;
  bool trimCovered = false;
  double trailingLead = 0.5;
  uint32_t releaseStep = 1;
};

class WindowPolicy {
 public:
  struct Change {
    RowWindow window;
    bool urgent;
  };
  struct Update {
    std::optional<Change> change;
    bool refill = false;
  };

  void direction(double delta) {
    if (delta) back_ = delta < 0;
  }
  void invalidateGeometry() { coast_.reset(); }
  void mountedChanged() { coast_.reset(); covered_.reset(); }
  void keysChanged() { requested_.reset(); }

  template<class Visible, class Mounted, class Geometry, class Index = std::nullptr_t>
  Update update(const WindowSample& sample, const Visible& visibleRows, const Mounted& mounted,
                const Geometry& rowGeometry, const Index& indexAt = nullptr) {
    const auto& view = sample.geometry;
    const uint32_t count = sample.count;
    if (!count || (!sample.trimCovered && covered_ && covered_->first == 0 && covered_->end >= count))
      return {};

    const bool coasting = sample.decelerating && sample.coastTarget && !sample.dragging;
    const bool canCache = coasting && sample.layoutStable && sample.keysStable && sample.attached;
    const double target = preparationLimit(sample);
    if (canCache && coast_ && coast_->viewport.width == view.width && coast_->viewport.height == view.height &&
        coast_->viewport.contentWidth == view.contentWidth && coast_->viewport.contentHeight == view.contentHeight &&
        std::min(view.offset, target) >= coast_->span.start && std::max(view.offset, target) + view.height <= coast_->span.end)
      return {};

    const auto measured = [&]() -> std::optional<RowRange> {
      const auto raw = visibleRows();
      if (!raw) return std::nullopt;
      const uint32_t first = std::min(raw->first, count);
      const uint32_t end = std::min(raw->end, count);
      return first < end ? std::optional<RowRange>(RowRange{first, end}) : std::nullopt;
    }();
    const double estimate = std::max(1.0, sample.estimate);
    const double viewport = std::max(estimate, view.height);
    const double top = std::max(0.0, view.offset + view.inset);
    const auto clampIndex = [count](double index) { return uint32_t(std::clamp(index, 0.0, double(count))); };
    const RowRange visible = measured.value_or(RowRange{
        clampIndex(std::floor(top / estimate)), clampIndex(std::ceil((top + viewport) / estimate))});
    if (sample.preparingReturn && rowsCovered(visible, mounted)) return {};

    const bool spill = requested_ && !sample.dragging && !sample.decelerating && !sample.seeking;
    RowRange wanted;
    if constexpr (std::is_invocable_v<Index, double>) {
      const double ahead = view.height * sample.lead;
      const double behind = view.height * (sample.lead * sample.trailingLead);
      const double first = view.offset - (back_ ? ahead : behind);
      const double end = view.offset + view.height + (back_ ? behind : ahead);
      const double start = spill
          ? std::max(view.offset - ahead, first - std::max(0.0, end - view.contentHeight))
          : first;
      const double finish = spill
          ? std::min(view.offset + view.height + ahead, end - std::min(0.0, first))
          : end;
      wanted = {std::min(visible.first, indexAt(start)),
                std::max(visible.end, std::min(count, indexAt(finish) + 1))};
    } else {
      const double ahead = std::ceil(viewport * sample.lead / estimate);
      const double behind = std::ceil(viewport * (sample.lead * sample.trailingLead) / estimate);
      const double first = visible.first - (back_ ? ahead : behind);
      const double end = visible.end + (back_ ? behind : ahead);
      wanted = {
          clampIndex(first - (spill ? std::max(0.0, end - count) : 0)),
          clampIndex(end - (spill ? std::min(0.0, first) : 0))};
    }
    const bool trim = sample.trimCovered && (!requested_ ||
        (requested_->rows.contains(wanted) && requested_->rows != wanted));
    const bool overlaps = covered_ && covered_->intersects(wanted);
    const bool covered = overlaps
        ? rowsCovered({wanted.first, std::max(wanted.first, covered_->first)}, mounted) &&
          rowsCovered({covered_->end, wanted.end}, mounted)
        : rowsCovered(wanted, mounted);
    const RowRange dense = sample.denseMounted;
    const auto rememberCoast = [&] {
      if (canCache && !coast_ && !dense.empty() && dense.end <= count)
        coast_ = Coast{{rowGeometry(dense.first).start, rowGeometry(dense.end - 1).end}, view};
    };
    if (covered) {
      covered_ = overlaps ? RowRange{std::min(covered_->first, wanted.first), std::max(covered_->end, wanted.end)} : wanted;
      if (measured) rememberCoast();
      if (!trim) return {};
    }
    if (measured && (sample.dragging || coasting) && sample.keysStable && !dense.empty() &&
        dense.end <= count && dense.contains(visible)) {
      const bool forward = target >= view.offset;
      if (forward ? dense.end == count || target + view.height <= rowGeometry(dense.end - 1).end
                  : dense.first == 0 || target >= rowGeometry(dense.first).start) {
        rememberCoast();
        return {};
      }
    }

    const bool jumped = requested_ && !visible.intersects(requested_->rows);
    const uint32_t inFlight = requested_ && !jumped
        ? rowsInFlight(*requested_, visible, sample.speculativeBudget, mounted) : 0;
    uint32_t budget = sample.frame && !jumped ? sample.speculativeBudget - inFlight : 0;
    Update result;
    result.refill = !sample.frame && !inFlight && sample.refillAllowed;
    const auto rows = admitRows(visible, wanted, requested_ ? requested_->rows : RowRange{},
                                back_, sample.releaseStep, budget, mounted);
    const bool urgent = !rowsCovered(visible, mounted);
    if (requested_ && requested_->rows.contains(rows) && (!trim || rows == requested_->rows) &&
        (visible == requested_->visible || !urgent)) return result;
    requested_ = RowWindow{rows, visible};
    result.change = Change{*requested_, urgent && !sample.preparingReturn};
    return result;
  }

  template<class Measured>
  static bool canPrepare(double offset, double height, RowGeometry row, const Measured& measuredExtent) {
    if (!(row.end > row.start)) return false;
    if (row.start >= offset + height * 1.5) return true;
    if (row.end > offset - height * 0.5) return false;
    const double measured = measuredExtent();
    return measured > 0.5 &&
        std::abs(std::max(1.0, measured) - (row.end - row.start)) <= 0.5;
  }

 private:
  struct Coast { RowGeometry span; WindowGeometry viewport; };

  double preparationLimit(const WindowSample& sample) const {
    const auto& view = sample.geometry;
    const double target = sample.dragging ? view.offset : sample.coastTarget.value_or(view.offset);
    const bool forward = target == view.offset ? !back_ : target > view.offset;
    const double runway = view.height * (sample.dragging ? 1 : 0.5);
    return target + (forward ? runway : -runway);
  }

  bool back_ = false;
  std::optional<Coast> coast_;
  std::optional<RowRange> covered_;
  std::optional<RowWindow> requested_;
};

}  // namespace peach::list
