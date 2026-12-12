#ifndef PEACH_CORE_INPUT_SCROLL_DRAG_H_
#define PEACH_CORE_INPUT_SCROLL_DRAG_H_

#include "scroll_physics.h"
#include "shell_scroll_entry.h"
#include "edge_effect.h"
#include <cmath>
#include <cstddef>
#include <memory>
#include <array>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include "../handle_table.h"

namespace peach::scroll {

struct PanState {
  double start_x = 0, start_y = 0, slop_x = 0, slop_y = 0, last_x = 0, last_y = 0;
  bool dragging = false;
  DirectionalLock lock = DirectionalLock::none;
};

struct PanConfig {
  bool horizontal = false, zoom = false, span_x = false, span_y = false;
  bool directional_lock = false, yield_at_edge = false;
  double offset = 0, min = 0, max = 0;
};

struct PanMove {
  double x = 0, y = 0, slop = 0, cross_slop = 0;
  bool handled = false, began = false, origin_moved = false;
};

PanMove admit_pan(const ScrollPersonality& scroll, PanState& state, const PanConfig& config,
                  double x, double y);

double dragged_offset(double raw, Range range, double dimension, bool overscroll,
                      double coefficient = 0.55, double decoration = 0);
double virtual_offset(double displayed, Range range, double dimension, bool overscroll,
                      double coefficient = 0.55, double decoration = 0);
double accumulate_edge_pull(double previous, double unconsumed, double delta);

struct DragStep {
  double raw = 0, offset = 0, pull = 0;
};

struct PanContact {
  double id = 0, x = 0, y = 0, magnitude = 0;
  bool moving = true;
};

class PanContacts {
 public:
  bool begin(double id, double x, double y);
  // 0 unknown, 1 moved, 2 repeated delivery
  int move(double id, bool repeated, bool ignores_stationary, const double* changes, size_t count);
  bool end(double id);
  void clear() { contacts_.clear(); }
  size_t size() const { return contacts_.size(); }
  double x() const { return x_; }
  double y() const { return y_; }

 private:
  std::vector<PanContact> contacts_;
  double x_ = 0, y_ = 0;
};

struct ShellPan {
  double virtual_offset = 0, pull = 0, page_start = 0;
  double start_x = 0, start_y = 0, slop_x = 0, slop_y = 0, last_x = 0, last_y = 0, last_time = 0;
  double lock = 0, sheet_pan = 0, sheet_scale = 1, sample_time = -1, start_time = -1, last_update = NAN;
};
static_assert(sizeof(ShellPan) == 16 * sizeof(double));

class ShellClaim {
 public:
  enum Lane { hold, confirmed, protect, started, claimed, pointer, done, pending, held, awaiting, count };
  static constexpr double kVerdictTimeoutMs = 250;
  std::array<double, count> values{};
  void set(int lane, double value) {
    values[lane] = value;
    values[awaiting] = values[hold] && !values[confirmed];
    values[held] = values[awaiting] || values[pending];
  }
  void initialize(bool wait, double id) {
    set(hold, wait); set(confirmed, !wait); set(pointer, id);
  }
  void claim(double id, bool wait) {
    if (!values[claimed]) set(pointer, id);
    if (wait) { set(hold, true); set(confirmed, false); }
    set(claimed, true);
  }
  int confirm() {
    if (values[confirmed]) return 0;
    set(confirmed, true);
    return values[done] ? 1 : 2;
  }
  int auto_confirm(double now, bool deadline) {
    if (!values[hold] || values[confirmed]) return 0;
    if (!deadline && (values[started] == 0 || !(now - values[started] > kVerdictTimeoutMs))) return 0;
    set(protect, true);
    return confirm();
  }
  double write(double now) {
    if (values[started] != 0) return 0;
    set(started, now);
    return kVerdictTimeoutMs;
  }
  void adopt(double id) {
    set(pointer, id); set(claimed, false); set(protect, false);
    set(confirmed, !values[hold]); set(started, 0);
  }
};

struct ScrollTransportState {
  std::array<double, 12> values{0, 0, 0, 0, NAN, 0, NAN, NAN, 0, 1, 0, 0};
  double control_time = 0;
  double node = -1;
  bool horizontal = false;
};

struct ShellTracking {
  ShellPan pan;
  ShellClaim claim;
  std::optional<MomentumState> momentum;
  PanTranslation translation;
};

struct ScrollTransportRecords {
  double last_tick = 0, momentum_lag = 0;
  std::map<double, ScrollTransportState> transport;
  std::vector<double> order;
  std::optional<std::vector<double>> cancel_chain;
  void configure(double key, double node, bool horizontal) {
    auto& state = transport[key];
    if (state.node == -1) order.push_back(key);
    state.node = node; state.horizontal = horizontal;
  }
  bool replaced(double version) {
    const auto& state = transport[0].values;
    return !std::isnan(state[4]) && version != state[5];
  }
  bool adopt(const double* chain, size_t count, bool canceled, bool absolute, double& shift);
  bool control_due(double node, double now, double requested, bool force) {
    double& previous = transport[node].control_time;
    const double throttle = requested > 16 ? requested : 16;
    if (!force && now - previous < throttle) return false;
    previous = now;
    return true;
  }
};

static_assert(offsetof(ShellTracking, claim) == sizeof(ShellPan));

class MirrorRecords {
 public:
  double command(int op, double a, double b, double c, double d, double e,
                 std::vector<double>& buffer);
  // the enabled shell mirrors on `surface_owner`'s surface under x, y, a
  // descendant before its ancestors and smaller before larger; parent is -1
  // for none
  struct Hit {
    double generation, node, parent;
  };
  int owner_handle(std::u16string surface, double generation, double node);
  const std::u16string& surface_name(int surface) { return owners_[surface].surface; }
  const std::u16string& allocation_name(int handle) { return allocations_[handle].id; }
  const ShellEntry* shell_entry(int surface_owner, double generation, double node);
  std::vector<Hit> hits_at(int surface_owner, double x, double y);
  struct TraceEntry {
    int surface;
    double generation, node, slot_x, slot_y, content_width, content_height, width, height;
  };
  struct PresentationEntry {
    double node = 0;
    bool has_zoom_range = false;
  };
  std::vector<TraceEntry> trace_entries();
  const std::vector<PresentationEntry>& presentation_entries(const std::u16string& surface,
                                                             double generation);
  uint64_t presentation_revision() const { return presentation_revision_; }
  std::array<double, 2> shell_slot_range();
  std::array<double, 3> speculative_slots(int owner);
  std::array<double, 2> content_shift(int owner);
  std::array<double, 2> shift_content(int owner, double x, double y);
  void stage_scroll_event(int owner, double x, double y);
  bool append_shell_offset_write(int owner, double x, double y, bool presented, bool sampled,
                                 double sample, double start, std::vector<double>& write);
  struct Motion {
    FastScroll fast;
    std::unique_ptr<ScrollTransportRecords> wheel;
  };
  std::shared_ptr<Motion> shell_motion(int owner);
  void set_refresh_hold(int owner, bool holding);
  void set_refresh_progress(int owner, double progress);
  void record_refresh_release(int owner, const std::array<double, 7>& release);
  static constexpr size_t kSlotCount = 15;
  static constexpr size_t kPointerTime = 11, kPointerOriginX = 12, kPointerOriginY = 13, kPhase = 14;
  static constexpr size_t kVersion = 3;
  // a newly bound block: offset 0, zoom 1, no input sample or pointer time
  static constexpr std::array<double, kSlotCount> kSeeds{0, 0, 1, 0, -1, -1, 0, 0, 0, 0, 0, -1, 0, 0, 0};
  void set_edge_effect(int owner, const std::optional<edge_effect::State>& effect);

 private:
  std::vector<int> shell_handles(int owner = 0);
  std::vector<int> shell_at(int surface_owner, double x, double y);
  struct Owner {
    std::u16string surface;
    double generation = 0, node = 0;
    std::unique_ptr<ShellEntry> shell;
    std::shared_ptr<Motion> motion;
    int shell_surface = 0;
    bool seen = false;
    uint64_t order = 0;
    double shift_x = 0, shift_y = 0;
    int current = 0;
    std::array<double, 24> state{};
  };
  struct Allocation {
    int owner = 0, runtime = 0;
    std::u16string id;
    std::array<double, kSlotCount> slots{};
    bool published = false, live = true;
  };
  struct ScrollWriter {
    int owner;
    bool horizontal;
    double offset = NAN;
    bool pending = false;
  };
  static std::array<double, 2> refresh_presentation(const Owner& owner, int platform,
                                                    double offset, double scale);
  peach::HandleTable<Owner> owners_;
  peach::HandleTable<ScrollWriter> writers_;
  std::unordered_map<int, std::vector<int>> writers_by_owner_;
  peach::HandleTable<Allocation> allocations_;
  std::map<std::tuple<std::u16string, double, double>, int> keys_;
  std::map<std::pair<int, int>, int> active_;
  std::map<std::pair<int, std::u16string>, int> retired_;
  std::map<std::u16string, double> generations_;
  struct CachedPresentation {
    double generation = -1;
    std::vector<PresentationEntry> entries;
  };
  std::unordered_map<std::u16string, CachedPresentation> presentation_cache_;
  uint64_t next_order_ = 0;
  uint64_t presentation_revision_ = 0;
  int retire(int owner, int runtime);
  void erase_unused(int owner);
  void remove_shell(int owner);
  void snapshot(int allocation, std::vector<double>& buffer);
};

struct ScrollTracking {
  PanContacts contacts;
  std::vector<VelocitySample> samples;
  FastScroll fast;
  std::unique_ptr<ShellTracking> motion;
  std::unique_ptr<ScrollTransportRecords> transport;
  std::unique_ptr<MirrorRecords> mirrors;
};

// a tracker the scroll physics module created (scroll_physics_wasm.cpp)
ScrollTracking& scroll_tracker(int handle);
MirrorRecords& scroll_mirror_records(int tracker);

DragStep advance_drag(double raw, double delta, double pull, Range range, double dimension,
                      bool overscroll, double coefficient = 0.55, double decoration = 0);

}  // namespace peach::scroll

#endif
