#include <emscripten/emscripten.h>

#include "list_policy.h"
#include "window.h"

#include <cmath>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <map>
#include <utility>

namespace {
#if !defined(PEACH_BROWSER_LIST_STANDALONE)
std::vector<double> output(32);
std::vector<double> input;

struct Viewability {
  std::vector<int> indices;
  std::map<double, std::vector<int>> pending;
  uint32_t revision = 0;
  bool interacted = false;
};

double* result(size_t size) {
  output.resize(size);
  return output.data();
}

peach::list::Window window(int first, int last) { return {first, last}; }
using WasmList = peach::list::Policy;
using ConfigResult = void;
#else

using peach::list::RowRange;
using peach::list::RowWindow;

struct BrowserList {
  peach::list::WindowPolicy window;
  peach::list::RowRetention retention;
  std::vector<double> heights{0};
  std::vector<uint32_t> pinned, mounted, plan;
  std::optional<RowWindow> active;
  RowRange denseMounted;
  double estimate = 1, lead = 0, offset = 0, viewport = 0, top = 0;
  double lastScrollMs = -1, nextTravel = 0;
  uint32_t revision = 0;
  bool modelChanged = true, mountedChanged = true, posted = false, refillPending = false;
  bool reportRange = false;

  uint32_t count() const { return uint32_t(heights.size() - 1); }

  double offsetAt(uint32_t index) const {
    double offset = 0;
    for (; index; index &= index - 1) offset += heights[index];
    return offset;
  }

  void updateHeight(uint32_t index, double delta) {
    for (++index; index <= count(); index += index & -index) heights[index] += delta;
  }

  void buildHeightIndex() {
    for (uint32_t index = 1; index <= count(); ++index) {
      const uint32_t parent = index + (index & -index);
      if (parent <= count()) heights[parent] += heights[index];
    }
  }

  uint32_t indexAt(double position) const {
    if (estimate == 0) {
      const double total = offsetAt(count());
      if (total == 0) return 0;
      position = std::min(position, std::nextafter(total, 0.0));
    }
    // binary lifting finds the last fenwick prefix at or below the position.
    uint32_t index = 0;
    double offset = 0;
    for (uint32_t step = std::bit_floor(count()); step; step >>= 1) {
      const uint32_t next = index + step;
      if (next > count()) continue;
      const double end = offset + heights[next];
      if (end > position) continue;
      offset = end;
      index = next;
    }
    return index;
  }

  RowRange visible(double total) const {
    // browser scrolling can move on the compositor before the next scroll listener runs.
    double travel = nextTravel;
    if (travel && !denseMounted.empty() && denseMounted.end <= count()) {
      const double rowHeight = (offsetAt(denseMounted.end) - offsetAt(denseMounted.first)) /
          (denseMounted.end - denseMounted.first);
      if (rowHeight > 0 && rowHeight < estimate)
        travel = std::clamp(travel * estimate / rowHeight, -2 * viewport, 2 * viewport);
    }
    const double bottom = offset + viewport;
    const double first = travel < 0 && offset < viewport
        ? 0 : offset + std::min(0.0, travel);
    const double end = travel > 0 && total - bottom < viewport
        ? total : bottom + std::max(0.0, travel);
    return {indexAt(first), std::min(count(), indexAt(end) + 1)};
  }
};
std::vector<BrowserList*> browserRefills;
bool browserFramePending = false;
using WasmList = BrowserList;
using ConfigResult = uintptr_t;

// the standalone browser build uses commands on the list ABI's configuration entry.
enum class BrowserCommand {
  Metrics, Pins, Mounted, Index, Covered, Plan, Position, Scroll, ScrollEnd, Frame, Height, BuildHeights,
};

extern "C" void peach_browser_list_post(BrowserList* list);
extern "C" void peach_browser_list_request_frame();

double* browserMetrics(BrowserList* list, uint32_t count,
    double estimate, double lead, uint32_t revision, bool reportRange, bool resetHeights) {
  if (list->revision != revision) {
    list->window.keysChanged();
    list->window.mountedChanged();
    list->retention = {};
    list->active.reset();
    list->plan.clear();
  }
  list->revision = revision;
  list->reportRange = reportRange;
  list->estimate = estimate;
  list->lead = std::max(0.0, lead);
  if (resetHeights) list->heights.assign(size_t(count) + 1, estimate);
  list->modelChanged = true;
  list->window.invalidateGeometry();
  return list->heights.data();
}
bool browserCovered(BrowserList* list, double offset, double viewport) {
  const RowRange visible{list->indexAt(offset), std::min(list->count(), list->indexAt(offset + viewport) + 1)};
  return peach::list::rowsCovered(visible, [&](uint32_t index) {
    return std::binary_search(list->mounted.begin(), list->mounted.end(), index);
  });
}
void browserRefill(BrowserList* list) {
  if (list->refillPending) return;
  list->refillPending = true;
  browserRefills.push_back(list);
  if (!std::exchange(browserFramePending, true)) peach_browser_list_request_frame();
}
void browserSample(BrowserList* list, bool frame) {
  if (!(list->viewport > 0)) return;
  if (std::exchange(list->mountedChanged, false)) {
    list->denseMounted = {};
    RowRange run;
    for (uint32_t index : list->mounted) {
      if (run.empty() || index != run.end) run.first = index;
      run.end = index + 1;
      if (run.end - run.first > list->denseMounted.end - list->denseMounted.first)
        list->denseMounted = run;
    }
  }
  const double total = list->offsetAt(list->count());
  const RowRange visible = list->visible(total);
  const auto mounted = [&](uint32_t index) {
    return std::binary_search(list->mounted.begin(), list->mounted.end(), index);
  };
  const bool covered = peach::list::rowsCovered(visible, mounted);
  if (!frame && covered && !list->modelChanged) {
    browserRefill(list);
    return;
  }
  const bool moving = list->lastScrollMs >= 0;
  const auto result = list->window.update({
      {list->offset, 0, 0, list->viewport, 0, total}, list->count(), list->denseMounted,
      list->estimate, list->lead, {}, moving, false, false, true, true, true,
      false, true, frame && covered, 2, !moving, moving ? 0.5 : 1.0, 0,
  }, [&]() { return std::optional{visible}; }, mounted, [&](uint32_t index) {
    return peach::list::RowGeometry{list->offsetAt(index), list->offsetAt(index + 1)};
  }, [&](double offset) { return list->indexAt(offset); });
  if (result.refill) browserRefill(list);
  bool changed = std::exchange(list->modelChanged, false);
  if (result.change) {
    list->active = result.change->window;
    changed = true;
  }
  if (!changed || !list->active) return;
  const bool urgent = result.change && result.change->urgent;
  auto plan = list->retention.apply(*list->active, urgent, false, list->mounted, list->pinned, 0, 2);
  const auto range = list->active->rows;
  if (plan.urgent.empty() && !plan.rows) {
    if (!list->reportRange || list->plan.empty() ||
        (range.first == list->plan[1] && range.end == list->plan[2])) return;
    list->plan[1] = range.first;
    list->plan[2] = range.end;
    list->plan[3] = 0;
  } else {
    const auto& rows = plan.rows ? *plan.rows : plan.urgent;
    list->plan = {list->revision, range.first, range.end, uint32_t(urgent), uint32_t(rows.size())};
    list->plan.insert(list->plan.end(), rows.begin(), rows.end());
  }
  if (!std::exchange(list->posted, true)) peach_browser_list_post(list);
}
void browserScroll(BrowserList* list, double offset,
    double timeMs, double receivedMs) {
  const double next = offset - list->top;
  const double delta = next - list->offset;
  if (delta != 0) {
    const double elapsed = timeMs - list->lastScrollMs;
    if (list->lastScrollMs >= 0 && elapsed > 0 && elapsed <= 50) {
      const double age = std::clamp(receivedMs - timeMs, 0.0, elapsed);
      list->nextTravel = std::clamp(delta * (1 + age / elapsed), -list->viewport, list->viewport);
    } else {
      list->nextTravel = std::clamp(delta, -list->viewport, list->viewport);
    }
    list->lastScrollMs = timeMs;
    list->window.direction(delta);
  }
  list->offset = next;
  browserSample(list, false);
}
void browserFrame() {
  browserFramePending = false;
  const auto pending = std::exchange(browserRefills, {});
  for (auto* list : pending) {
    list->refillPending = false;
    browserSample(list, true);
  }
}
#endif
}

extern "C" {
EMSCRIPTEN_KEEPALIVE WasmList* peach_list_create(WasmList* parent) {
#if defined(PEACH_BROWSER_LIST_STANDALONE)
  (void)parent;
  return new WasmList;
#else
  return parent ? parent->fork() : new WasmList;
#endif
}
EMSCRIPTEN_KEEPALIVE void peach_list_release(WasmList* policy) {
  if (!policy) return;
#if defined(PEACH_BROWSER_LIST_STANDALONE)
  if (policy->refillPending) std::erase(browserRefills, policy);
#endif
  delete policy;
}
EMSCRIPTEN_KEEPALIVE ConfigResult peach_list_configure(WasmList* policy, double total, int highest,
    double initial, double batch, double size, double period, int measured) {
  if (!policy) {
#if defined(PEACH_BROWSER_LIST_STANDALONE)
    return 0;
#else
    return;
#endif
  }
#if defined(PEACH_BROWSER_LIST_STANDALONE)
  switch (static_cast<BrowserCommand>(highest)) {
    case BrowserCommand::Metrics:
      return reinterpret_cast<uintptr_t>(browserMetrics(policy, uint32_t(total), initial, batch, uint32_t(measured), size != 0, period != 0));
    case BrowserCommand::Pins:
      policy->pinned.resize(uint32_t(total));
      policy->modelChanged = true;
      return reinterpret_cast<uintptr_t>(policy->pinned.data());
    case BrowserCommand::Mounted:
      policy->mounted.resize(uint32_t(total));
      policy->mountedChanged = true;
      policy->window.mountedChanged();
      browserRefill(policy);
      return reinterpret_cast<uintptr_t>(policy->mounted.data());
    case BrowserCommand::Index:
      return policy->indexAt(total);
    case BrowserCommand::Covered:
      return browserCovered(policy, total, initial);
    case BrowserCommand::Plan:
      return std::exchange(policy->posted, false) && !policy->plan.empty()
          ? reinterpret_cast<uintptr_t>(policy->plan.data()) : 0;
    case BrowserCommand::Position:
      if (policy->viewport != batch) policy->retention = {};
      policy->offset = total - initial;
      policy->top = initial;
      policy->viewport = batch;
      browserSample(policy, false);
      break;
    case BrowserCommand::Scroll:
      browserScroll(policy, total, initial, batch);
      break;
    case BrowserCommand::ScrollEnd:
      policy->nextTravel = 0;
      policy->lastScrollMs = -1;
      browserSample(policy, false);
      break;
    case BrowserCommand::Frame:
      browserFrame();
      break;
    case BrowserCommand::Height:
      policy->updateHeight(uint32_t(total), initial);
      break;
    case BrowserCommand::BuildHeights:
      policy->buildHeightIndex();
      break;
  }
  return 0;
#else
  policy->total = total;
  policy->highest_measured = highest;
  policy->config = {std::min(peach::list::positive(initial, 10), static_cast<double>(std::max(1, policy->count()))),
      std::min(peach::list::positive(batch, 10), static_cast<double>(std::max(1, policy->count()))),
      peach::list::positive(size, 21), peach::list::positive(period, 50), measured != 0, policy->count() <= 50};
#endif
}
#if !defined(PEACH_BROWSER_LIST_STANDALONE)
EMSCRIPTEN_KEEPALIVE double* peach_list_input(int size) {
  input.resize(size > 0 ? static_cast<size_t>(size) : 0);
  return input.data();
}
EMSCRIPTEN_KEEPALIVE double* peach_list_output() { return output.data(); }
EMSCRIPTEN_KEEPALIVE double* peach_list_metrics(peach::list::Policy* policy, int count) {
  if (!policy || count < 0) return nullptr;
  const size_t nextSize = static_cast<size_t>(count) * 2;
  const bool shrinking = nextSize < policy->cells.size();
  policy->cells.resize(nextSize);
  if (shrinking) policy->cells.shrink_to_fit();
  return policy->cells.data();
}
EMSCRIPTEN_KEEPALIVE void peach_list_initial(peach::list::Policy* policy, double index) {
  auto* out = result(2);
  if (!policy) { out[0] = 0; out[1] = -1; return; }
  const int first = std::isfinite(index) ? static_cast<int>(std::clamp(std::floor(index), 0.0, static_cast<double>(std::max(0, policy->count() - 1)))) : 0;
  out[0] = first;
  out[1] = policy->config.skip ? policy->count() - 1 : std::min(policy->count() - 1, first + static_cast<int>(policy->config.initial) - 1);
  if (policy->config.skip) out[0] = 0;
}
EMSCRIPTEN_KEEPALIVE double peach_list_clamp(peach::list::Policy* policy, double offset, double viewport) {
  return policy ? policy->clamp_offset(offset, viewport) : 0;
}
EMSCRIPTEN_KEEPALIVE int peach_list_scroll_ack(int pending) { return std::max(0, pending - 1); }
EMSCRIPTEN_KEEPALIVE void peach_list_constrain(peach::list::Policy* policy, int first, int last,
    double adjustment, int pending) {
  auto* out = result(3);
  if (!policy) { out[0] = 0; out[1] = -1; out[2] = pending; return; }
  const auto next = policy->constrain(window(first, last), adjustment);
  out[0] = next.first;
  out[1] = next.last;
  out[2] = policy->pending_after_change(pending, adjustment);
}
EMSCRIPTEN_KEEPALIVE void peach_list_regions(peach::list::Policy* policy, int first, int last,
    double initial_index, int has_layout, int header, int sticky_count) {
  if (!policy) { auto* out = result(2); out[0] = 0; out[1] = 0; return; }
  const int safeSticky = std::clamp(sticky_count, 0, static_cast<int>(input.size()));
  policy->render_regions(window(first, last), initial_index, has_layout != 0, header != 0,
      input.data(), safeSticky);
  auto* out = result(2 + policy->regions.size() * 4 + policy->sticky_children.size());
  *out++ = policy->regions.size();
  *out++ = policy->sticky_children.size();
  for (const auto& region : policy->regions) {
    *out++ = region.window.first;
    *out++ = region.window.last;
    *out++ = region.spacer;
    *out++ = region.size;
  }
  for (const int index : policy->sticky_children) *out++ = index;
}
EMSCRIPTEN_KEEPALIVE int peach_list_end_reached(peach::list::Policy* policy, double offset,
    double viewport, double threshold, int first, int last, int pending) {
  return policy->end_reached(offset, viewport, threshold, window(first, last), pending);
}

EMSCRIPTEN_KEEPALIVE Viewability* peach_list_viewability_create() { return new Viewability; }
EMSCRIPTEN_KEEPALIVE void peach_list_viewability_release(Viewability* state) { delete state; }
EMSCRIPTEN_KEEPALIVE void peach_list_viewability_interact(Viewability* state) { state->interacted = true; }
EMSCRIPTEN_KEEPALIVE void peach_list_viewability_reset(Viewability* state) {
  state->indices.clear();
  ++state->revision;
}
EMSCRIPTEN_KEEPALIVE int peach_list_viewability_compute(peach::list::Policy* policy, double offset,
    double viewport, int area, double threshold, int first, int last) {
  std::vector<int> indices;
  const int end = std::min(last, policy->count() - 1);
  bool seen = false;
  for (int index = std::max(0, first); index <= end; ++index) {
    const double top = std::floor(policy->offset(index) - offset);
    const double bottom = std::floor(top + policy->length(index));
    if (top < viewport && bottom > 0) {
      seen = true;
      if (peach::list::viewable(policy->offset(index), policy->length(index), offset, viewport, area != 0, threshold))
        indices.push_back(index);
    } else if (seen) break;
  }
  auto* out = result(1 + indices.size());
  *out++ = indices.size();
  for (const int index : indices) *out++ = index;
  return indices.size();
}
EMSCRIPTEN_KEEPALIVE double peach_list_viewability_update(Viewability* state, peach::list::Policy* policy,
    double offset, double viewport, int area, double threshold, int wait, int first, int last) {
  if ((wait && !state->interacted) || policy->count() == 0) return -1;
  const int size = peach_list_viewability_compute(policy, offset, viewport, area, threshold, first, last);
  bool same = state->indices.size() == static_cast<size_t>(size);
  if (same) for (int i = 0; i < size; ++i) if (state->indices[i] != output[i + 1]) { same = false; break; }
  if (same) return -1;
  state->indices.clear();
  for (int i = 0; i < size; ++i) state->indices.push_back(static_cast<int>(output[i + 1]));
  const auto revision = ++state->revision;
  state->pending.emplace(revision, state->indices);
  return revision;
}
EMSCRIPTEN_KEEPALIVE int peach_list_viewability_read(Viewability* state, double revision) {
  const auto pending = state->pending.find(revision);
  if (pending == state->pending.end()) return -1;
  auto* out = result(1 + pending->second.size());
  int size = 0;
  for (const int index : pending->second) {
    if (std::binary_search(state->indices.begin(), state->indices.end(), index))
      out[++size] = index;
  }
  out[0] = size;
  state->pending.erase(pending);
  return size;
}
#endif
}
