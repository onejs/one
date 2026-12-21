#include "list_policy.h"

#include <algorithm>
#include <cmath>

namespace peach::list {

double positive(double value, double fallback) {
  return std::isfinite(value) && value > 0 ? value : fallback;
}

double Policy::offset(int index) const {
  return index >= 0 && index < count() ? cells[index * 2] : 0;
}

double Policy::length(int index) const {
  return index >= 0 && index < count() ? cells[index * 2 + 1] : 0;
}

int Policy::overlapping(double value) const {
  int left = 0, right = count() - 1;
  while (left <= right) {
    const int mid = left + (right - left) / 2;
    const double start = offset(mid), end = start + length(mid);
    if ((mid == 0 && value < start) || (mid != 0 && value <= start)) right = mid - 1;
    else if (value > end) left = mid + 1;
    else return mid;
  }
  return -1;
}

double Policy::clamp_offset(double value, double viewport) const {
  if (!std::isfinite(value)) return 0;
  if (!std::isfinite(total) || !std::isfinite(viewport)) return std::max(0.0, value);
  return std::clamp(value, 0.0, std::max(0.0, total - std::max(0.0, viewport)));
}

Window Policy::window(double value, double viewport, Window previous, double batch, int pending) const {
  const int n = count();
  if (n == 0) return {};
  if (pending > 0) return previous;
  if (config.skip) return {0, n - 1};
  viewport = std::floor(viewport * 1000 + 0.5) / 1000;
  if (!config.measured || viewport <= 0 || total <= 0) {
    return previous.last >= n ? Window{previous.first, n - 1} : previous;
  }
  const double begin = std::max(0.0, value), end = begin + viewport;
  const double overscan = (config.window - 1) * viewport;
  const double overscan_begin = std::max(0.0, begin - overscan * 0.5);
  const double overscan_end = std::max(0.0, end + overscan * 0.5);
  const double max_offset = std::max(0.0, total - viewport);
  if (begin >= std::max(0.0, max_offset - viewport)) {
    const int first = overlapping(std::max(0.0, max_offset - overscan * 0.5));
    return {std::clamp(first < 0 ? std::max(0, n - static_cast<int>(batch)) : first, 0, n - 1), n - 1};
  }
  if (offset(n - 1) < overscan_begin) return {std::max(0, n - 1 - static_cast<int>(batch)), n - 1};
  const int found_overscan_first = overlapping(overscan_begin);
  const int overscan_first = found_overscan_first < 0 ? 0 : found_overscan_first;
  const int found_first = overlapping(begin), found_last = overlapping(end);
  const int found_overscan_last = overlapping(overscan_end);
  int first = found_first < 0 ? std::max(0, overscan_first) : found_first;
  int last = found_last < 0 ? std::min(n - 1, first + static_cast<int>(batch) - 1) : found_last;
  const int overscan_last = found_overscan_last < 0 ? n - 1 : found_overscan_last;
  const int overlap = std::max(0, 1 + std::min(last, previous.last) - std::max(first, previous.first));
  int new_cells = last < first ? 0 : last - first + 1 - overlap;
  while (first > overscan_first || last < overscan_last) {
    const bool max_new = new_cells >= batch;
    const bool first_adds = first <= previous.first || first > previous.last;
    const bool last_adds = last >= previous.last || last < previous.first;
    const bool extend_first = first > overscan_first && (!max_new || !first_adds);
    const bool extend_last = last < overscan_last && (!max_new || !last_adds);
    if (max_new && !extend_first && !extend_last) break;
    if (extend_first) { if (first_adds) ++new_cells; --first; }
    if (extend_last) { if (last_adds) ++new_cells; ++last; }
  }
  return {std::clamp(first, 0, n - 1), std::clamp(last, 0, n - 1)};
}

bool Policy::priority(double value, double viewport, Window rendered) const {
  if (count() == 0 || rendered.last < rendered.first) return true;
  const double begin = std::max(0.0, value);
  const double end = begin + std::max(0.0, viewport);
  if (begin < offset(rendered.first) || end > offset(rendered.last) + length(rendered.last)) return true;
  const int first = overlapping(begin), last = overlapping(begin + viewport);
  const int visible_first = first < 0 ? 0 : first;
  const int visible_last = last < 0 ? std::min(count() - 1, visible_first) : last;
  return visible_first < rendered.first || visible_last > rendered.last;
}

bool Policy::needs_fill(double value, double viewport, Window rendered, int pending) const {
  return viewport > 0 && !config.skip && pending == 0 &&
         !(window(value, viewport, rendered, count(), pending) == rendered);
}

bool WindowSchedule::acknowledge_scroll() {
  if (pending_ <= 0) return false;
  return --pending_ == 0;
}

bool WindowSchedule::sample(const Policy& policy, double offset, double viewport,
                            double now, bool layout) {
  offset = policy.clamp_offset(offset, viewport);
  const Window previous = rendered_;
  const bool urgent = !layout && viewport > 0 && policy.priority(offset, viewport, rendered_);
  const bool fill = layout || urgent || viewport <= 0;
  if (fill) {
    const double batch = urgent ? policy.count() : policy.config.batch;
    rendered_ = policy.window(offset, viewport, rendered_, batch, pending_);
  }
  if (fill ? policy.needs_fill(offset, viewport, rendered_, pending_)
           : (pending_ == 0 && !policy.config.skip)) {
    deadline_ = now + policy.config.period;
  } else {
    deadline_.reset();
  }
  return !(rendered_ == previous);
}

bool WindowSchedule::step(const Policy& policy, double offset, double viewport, double now) {
  if (!deadline_ || now < *deadline_) return false;
  return sample(policy, offset, viewport, now, true);
}

Window Policy::constrain(Window previous, double adjustment) const {
  if (count() == 0) return {};
  const int shift =
      std::isfinite(adjustment) && adjustment >= -1e9 && adjustment <= 1e9
          ? static_cast<int>(adjustment)
          : 0;
  const int first = std::clamp(previous.first + shift, 0, std::max(0, count() - 1 - static_cast<int>(config.batch)));
  return {first, std::max(first, std::min(count() - 1, previous.last + shift))};
}

int Policy::pending_after_change(int pending, double adjustment) const {
  return pending + (std::isnan(adjustment) ? 0 : 1);
}

void Policy::render_regions(Window rendered, double initial_index, bool has_layout, bool header,
                            const double* sticky, int sticky_count) {
  regions.clear();
  sticky_children.clear();
  if (count() == 0) return;
  std::vector<Window> ranges;
  if (config.skip) ranges.push_back({0, count() - 1});
  else {
    if (std::isnan(initial_index) || initial_index <= 0)
      ranges.push_back({0, std::min(count() - 1, static_cast<int>(config.initial) - 1)});
    if (rendered.last >= rendered.first)
      ranges.push_back({std::clamp(rendered.first, 0, count() - 1), std::clamp(rendered.last, 0, count() - 1)});
    int closest = -1;
    const int safeSticky = sticky ? std::max(0, sticky_count) : 0;
    for (int i = 0; i < safeSticky; ++i) {
      const double index = sticky[i] - (header ? 1 : 0);
      if (std::isfinite(index) && std::floor(index) == index && index >= 0 && index < rendered.first)
        closest = std::max(closest, static_cast<int>(index));
    }
    if (closest >= 0) ranges.push_back({closest, closest});
  }
  std::sort(ranges.begin(), ranges.end(), [](Window a, Window b) { return a.first < b.first; });
  int next = 0;
  for (const auto range : ranges) {
    if (!regions.empty() && range.first <= next) {
      regions.back().window.last = std::max(regions.back().window.last, range.last);
    } else {
      if (next < range.first) regions.push_back({{next, range.first - 1}, true, 0});
      regions.push_back({range, false, 0});
    }
    next = std::max(next, range.last + 1);
  }
  if (next < count()) regions.push_back({{next, count() - 1}, true, 0});
  std::vector<int> indices;
  const int safeStickyCount = sticky ? std::max(0, sticky_count) : 0;
  for (int i = 0; i < safeStickyCount; ++i)
    if (std::isfinite(sticky[i]) && std::floor(sticky[i]) == sticky[i] && sticky[i] >= 0 && sticky[i] < count() + (header ? 1 : 0))
      indices.push_back(static_cast<int>(sticky[i]));
  std::sort(indices.begin(), indices.end());
  if (header && std::binary_search(indices.begin(), indices.end(), 0)) sticky_children.push_back(0);
  int child = header ? 1 : 0;
  for (auto& region : regions) {
    if (region.spacer) {
      const int last = &region == &regions.back() && !has_layout
          ? std::max(region.window.first - 1, std::min(region.window.last, highest_measured)) : region.window.last;
      region.size = last < region.window.first ? 0 : std::max(0.0, offset(last) + length(last) - offset(region.window.first));
      if (region.size > 0) ++child;
    } else {
      auto it = std::lower_bound(indices.begin(), indices.end(), region.window.first + (header ? 1 : 0));
      while (it != indices.end() && *it <= region.window.last + (header ? 1 : 0)) {
        const int mapped = child + *it - (header ? 1 : 0) - region.window.first;
        if (sticky_children.empty() || sticky_children.back() != mapped) sticky_children.push_back(mapped);
        ++it;
      }
      child += region.window.last - region.window.first + 1;
    }
  }
}

bool Policy::end_reached(double value, double viewport, double threshold, Window rendered, int pending) {
  if (!edge || count() == 0 || viewport <= 0 || pending > 0) return false;
  const double distance = total - value - viewport;
  if (!(distance <= viewport * threshold + 0.001)) { edge->sent_end_length = -1; return false; }
  if (rendered.last != count() - 1 || edge->sent_end_length == total) return false;
  edge->sent_end_length = total;
  return true;
}

bool viewable(double offset, double length, double scroll, double viewport, bool area, double threshold) {
  const double top = std::floor(offset - scroll), bottom = std::floor(top + length);
  if (!(top < viewport && bottom > 0)) return false;
  if (top >= 0 && bottom <= viewport && bottom > top) return true;
  const double denom = area ? viewport : length;
  if (!std::isfinite(denom) || denom <= 0) return false;
  const double pixels = std::max(0.0, std::min(bottom, viewport) - std::max(top, 0.0));
  return 100 * (pixels / denom) >= threshold;
}
}
