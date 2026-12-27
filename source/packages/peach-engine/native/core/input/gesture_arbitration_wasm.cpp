#ifndef PEACH_GUEST
// the gesture arbitrator and the recognizers it arbitrates, as wasm exports
// (src/render-worker/gesture-arbitration-native.ts). each arbitrator index
// owns an arena of core recognizers; every arbitration call runs through the
// arena, which keeps its own events (negative ids) and recognizers and
// relays the rest to javascript.
//
// javascript's events stay there under positive ids; the arbitrator
// publishes and cancels them through peach_arbitration_callback(kind, id,
// tag, oldState, visible): kind 1 emits event id (with oldState in place of
// its own when not -1), kind 2 cancels tag with event id's payload, which is
// the arena's when id is negative. a graph arrives in the buffer as
// detector, peer epoch, surface, owner generation, generation, revision, the
// member count and tags, the group count and per group its kind, member count
// and per member its count and tags, then the relation count and per relation
// its tag and the counted simultaneous, require-to-fail and blocks lists.
//
// a recognizer asks peach_gesture_locate(index, tag, x, y) for a
// surface point in its view, which writes the local point, the view's size,
// its hit slop (set, left, top, right, bottom, width, height) and whether it
// is a scroll view to the locate buffer and returns 1, or returns 0 when the
// view has no layout. a
// published event lands in the event buffer as recognizer, state, old state,
// pointers, x, y, absolute x and y, duration, translation x and y, velocity
// x and y, scale, rotation, focal x and y, motion, last pointer, timestamp
// and pointer inside, then peach_gesture_event(index) reads it.

#include "../host_census.h"
#include "../host_import.h"
#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <unordered_set>
#include <vector>

#if !defined(PEACH_GESTURE_STANDALONE)
#include "../app_event_queue.h"
#include "../host_now.h"
#include "../scene_slots.h"
#include "hit_test.h"
#include "shell_gesture_seam.h"
#endif
#include "gesture_arbitration.h"
#include "gesture_arena.h"

using peach::arbitration::Arbitrator;
using peach::arbitration::Callbacks;
using peach::arbitration::EventRef;
using peach::arbitration::Graph;
using peach::arbitration::GroupKind;
using peach::arbitration::Owner;
namespace gesture = peach::input::gesture;

#if defined(PEACH_GESTURE_STANDALONE)
extern "C" {
void peach_arbitration_callback(int kind, int id, int tag, int old_state, int visible);
int peach_gesture_locate(int index, int tag, double x, double y);
void peach_gesture_event(int index);
int peach_gesture_scroll_axes(int index, int tag);
}
#endif

namespace {

std::vector<double> arbitration_buffer(64);
double locate_buffer[12];
double event_buffer[23];
std::vector<int> scratch;

#if !defined(PEACH_GESTURE_STANDALONE)
int find_slot_for_view_tag(int tag) {
  auto& table = peach_core_scene::sceneSlots();
  const size_t cap = table.capacity();
  for (size_t s = 0; s < cap; ++s) {
    if (table.slot(int(s)).state == peach_core_scene::State::free) continue;
    const auto& hit = peach::hit::get(int(s));
    if (hit.viewTag == double(tag)) return int(s);
    const auto* rec = table.record(table.handle(int(s)));
    if (rec && rec->tag == tag) return int(s);
  }
  return -1;
}

int locator_slot(int index, int tag) {
  if (const auto slot = peach::input::seam_handler_slot(index, tag)) return *slot;
  return find_slot_for_view_tag(tag);
}

bool locate_native_view(int index, int tag, double x, double y, gesture::Located& out) {
  const int slot = locator_slot(index, tag);
  if (slot < 0) return false;
  auto& table = peach_core_scene::sceneSlots();
  const double* frame = table.doubles(slot);
  const auto local = peach::hit::local_point(peach::hit::wasm_host(), slot, x, y);
  out.x = local.x;
  out.y = local.y;
  out.width = frame[peach_scene::kWidth];
  out.height = frame[peach_scene::kHeight];
  const auto& hit = peach::hit::get(slot);
  const bool has_slop = hit.slop[0] != 0 || hit.slop[1] != 0 || hit.slop[2] != 0 || hit.slop[3] != 0;
  out.slop.set = has_slop;
  out.slop.top = has_slop ? hit.slop[0] : NAN;
  out.slop.right = has_slop ? hit.slop[1] : NAN;
  out.slop.bottom = has_slop ? hit.slop[2] : NAN;
  out.slop.left = has_slop ? hit.slop[3] : NAN;
  out.slop.width = NAN;
  out.slop.height = NAN;
  out.scroll = (hit.flags & peach::hit::kScrollView) != 0;
  return true;
}

void native_scroll_axes(int index, int tag, bool& vertical, bool& horizontal) {
  vertical = false;
  horizontal = false;
  if (peach::input::seam_has_simultaneous_native_scroll(index, tag)) return;
  const int root_slot = locator_slot(index, tag);
  if (root_slot < 0) return;
  auto& table = peach_core_scene::sceneSlots();
  std::vector<peach_node> stack;
  stack.push_back(table.handle(root_slot));
  while (!stack.empty() && !(vertical && horizontal)) {
    const peach_node node = stack.back();
    stack.pop_back();
    const int slot = table.resolve(node);
    if (slot < 0) continue;
    if (peach::input::seam_is_native_view_slot(index, slot)) continue;
    const auto* rec = table.record(node);
    if (!rec) continue;
    const auto& hit = peach::hit::get(slot);
    if ((hit.flags & peach::hit::kScrollView) && !(hit.press & peach::hit::kPressScrollDisabled)) {
      const auto extent = table.scrollContentExtent(node);
      const auto* frame = table.doubles(slot);
      const bool bounces = !(hit.press & peach::hit::kPressBouncesDisabled);
      if (hit.gesture & peach::hit::kGestureBothAxes) {
        if (bounces || extent[0] > frame[peach_scene::kWidth] + 0.5) horizontal = true;
        if (bounces || extent[1] > frame[peach_scene::kHeight] + 0.5) vertical = true;
      } else {
        const bool along_x = (hit.gesture & peach::hit::kGestureHorizontal) != 0;
        if (bounces || extent[along_x ? 0 : 1] >
                frame[along_x ? peach_scene::kWidth : peach_scene::kHeight] + 0.5) {
          if (along_x) horizontal = true;
          else vertical = true;
        }
      }
    }
    for (const peach_node child : rec->children) stack.push_back(child);
  }
}
#endif

#if !defined(PEACH_GESTURE_STANDALONE)
void enqueue_arbitrated_gesture(int index, int tag, peach::app_events::GesturePayload& gp,
                                const std::unordered_set<int>& registered_tags);
#endif

class ModuleCallbacks final : public Callbacks {
 public:
  ModuleCallbacks(int index, const std::unordered_set<int>& registered_tags)
      : index_(index), registered_tags_(registered_tags) {}
  void emit(const EventRef& event, int old_state) override {
#if defined(PEACH_GESTURE_STANDALONE)
    peach_arbitration_callback(1, event.id, event.tag, old_state, 0);
#else
    peach::app_events::GesturePayload gp{};
    gp.kind = peach::app_events::GestureKind::kArbitrationEmit;
    gp.arbitrator_index = index_;
    gp.recognizer = event.tag;
    gp.state = event.state;
    gp.old_state = old_state;
    gp.event_id = event.id;
    gp.time_ms = peach::hostNow();
    enqueue_arbitrated_gesture(index_, event.tag, gp, registered_tags_);
#endif
  }
  void cancel(const EventRef& source, int tag, int old_state, bool visible) override {
#if defined(PEACH_GESTURE_STANDALONE)
    peach_arbitration_callback(2, source.id, tag, old_state, visible ? 1 : 0);
#else
    peach::app_events::GesturePayload gp{};
    gp.kind = peach::app_events::GestureKind::kArbitrationCancel;
    gp.arbitrator_index = index_;
    gp.recognizer = tag;
    gp.old_state = old_state;
    gp.event_id = source.id;
    gp.cancel_visible = visible;
    gp.time_ms = peach::hostNow();
    enqueue_arbitrated_gesture(index_, tag, gp, registered_tags_);
#endif
  }
 private:
  int index_;
  const std::unordered_set<int>& registered_tags_;
};

#if !defined(PEACH_GESTURE_STANDALONE)
void enqueue_arbitrated_gesture(int index, int tag, peach::app_events::GesturePayload& gp,
                                const std::unordered_set<int>& registered_tags) {
  (void)index;
  const int slot = find_slot_for_view_tag(tag);
  if (slot >= 0) {
    gp.slot = slot;
    gp.node = peach_core_scene::sceneSlots().handle(slot);
    peach::app_events::enqueue_gesture(gp, true);
    return;
  }
  if (!registered_tags.contains(tag)) return;
  peach::app_events::enqueue_gesture(gp, false);
}
#endif

struct Core {
  explicit Core(int index)
      : callbacks(index, registered_tags),
        arena(
            arbitrator,
            [index](int tag, double x, double y, gesture::Located& out) {
#if defined(PEACH_GESTURE_STANDALONE)
              if (!peach_gesture_locate(index, tag, x, y)) return false;
              out.x = locate_buffer[0];
              out.y = locate_buffer[1];
              out.width = locate_buffer[2];
              out.height = locate_buffer[3];
              out.slop.set = locate_buffer[4] != 0;
              out.slop.left = locate_buffer[5];
              out.slop.top = locate_buffer[6];
              out.slop.right = locate_buffer[7];
              out.slop.bottom = locate_buffer[8];
              out.slop.width = locate_buffer[9];
              out.slop.height = locate_buffer[10];
              out.scroll = locate_buffer[11] != 0;
              return true;
#else
              return locate_native_view(index, tag, x, y, out);
#endif
            },
            [index, this](const gesture::Event& e) {
#if defined(PEACH_GESTURE_STANDALONE)
              const double values[23] = {static_cast<double>(e.recognizer),
                                         static_cast<double>(e.state),
                                         static_cast<double>(e.old_state),
                                         static_cast<double>(e.pointers),
                                         e.x,
                                         e.y,
                                         e.absolute_x,
                                         e.absolute_y,
                                         e.duration,
                                         e.translation_x,
                                         e.translation_y,
                                         e.velocity_x,
                                         e.velocity_y,
                                         e.scale,
                                         e.rotation,
                                         e.focal_x,
                                         e.focal_y,
                                         e.motion ? 1.0 : 0.0,
                                         e.last_pointer ? 1.0 : 0.0,
                                         e.timestamp,
                                         e.pointer_inside ? 1.0 : 0.0,
                                         e.time,
                                         e.source == peach::input::gesture::Source::kWheel ? 1.0 : 0.0};
              std::copy(std::begin(values), std::end(values), event_buffer);
              peach_gesture_event(index);
#else
              if (peach::input::publish_shell_seam_recognition(index, e)) return;
              peach::app_events::GesturePayload gp{};
              gp.kind = peach::app_events::GestureKind::kEvent;
              gp.arbitrator_index = index;
              gp.recognizer = e.recognizer;
              gp.state = e.state;
              gp.old_state = e.old_state;
              gp.pointers = e.pointers;
              gp.pointer_inside = e.pointer_inside;
              gp.x = e.x;
              gp.y = e.y;
              gp.surface_x = e.absolute_x;
              gp.surface_y = e.absolute_y;
              gp.translation_x = e.translation_x;
              gp.translation_y = e.translation_y;
              gp.velocity_x = e.velocity_x;
              gp.velocity_y = e.velocity_y;
              gp.duration_ms = e.duration;
              gp.scale = e.scale;
              gp.rotation = e.rotation;
              gp.focal_x = e.focal_x;
              gp.focal_y = e.focal_y;
              gp.motion = e.motion;
              gp.last_pointer = e.last_pointer;
              gp.timestamp = e.timestamp;
              gp.time_ms = e.time;
              enqueue_arbitrated_gesture(index, e.recognizer, gp, registered_tags);
#endif
            },
            [index](int tag, double, double, bool& vertical, bool& horizontal) {
#if defined(PEACH_GESTURE_STANDALONE)
              const int axes = peach_gesture_scroll_axes(index, tag);
              vertical = (axes & 1) != 0;
              horizontal = (axes & 2) != 0;
#else
              native_scroll_axes(index, tag, vertical, horizontal);
#endif
            }) {
    arena.set_host(&callbacks);
  }
  std::unordered_set<int> registered_tags;
  ModuleCallbacks callbacks;
  Arbitrator arbitrator;
  gesture::Arena arena;
#if defined(PEACH_GESTURE_STANDALONE)
  gesture::ConfigGraphs graphs{arena, arbitrator};
#endif
};

std::vector<std::unique_ptr<Core>> cores;

Core& core(int index) { return *cores[static_cast<size_t>(index)]; }

// every arbitration call runs through the arena, which relays what is not its own
template <class Run>
void arbitrate(int index, Run run) {
  Core& c = core(index);
  c.arena.arbitrate([&](Callbacks& relay) { run(c.arbitrator, relay); });
}

class Reader {
 public:
  Reader(const double* values, size_t length) : values_(values), length_(length) {}
  double next() { return at_ < length_ ? values_[at_++] : 0; }
  int count() { return static_cast<int>(next()); }
  std::vector<int> tags() {
    std::vector<int> out(static_cast<size_t>(count()));
    for (int& tag : out) tag = count();
    return out;
  }
  std::vector<gesture::Touch> touches() {
    std::vector<gesture::Touch> out(static_cast<size_t>(count()));
    for (auto& touch : out) touch = {count(), next(), next()};
    return out;
  }

 private:
  const double* values_;
  size_t length_;
  size_t at_ = 0;
};

gesture::Toggle toggle(double value) { return static_cast<gesture::Toggle>(static_cast<int>(value)); }

// a recognizer config in the buffer: kind, enabled, cancels when outside,
// hit slop (set, left, top, right, bottom, width, height), the three touch
// toggles, then the tap, long press and pan fields in Config's order with
// each offset range's two bounds, avg touches, manual activation, a fling's
// direction, then a native view's activate on start, stays when outside, ui
// control, disallow interruption and yields to continuous flags
gesture::Config config(int length) {
  Reader r(arbitration_buffer.data(), static_cast<size_t>(length));
  gesture::Config c;
  c.kind = static_cast<gesture::Kind>(r.count());
  c.enabled = r.next() != 0;
  c.cancels_when_outside = r.next() != 0;
  c.hit_slop.set = r.next() != 0;
  for (double* field : {&c.hit_slop.left, &c.hit_slop.top, &c.hit_slop.right, &c.hit_slop.bottom, &c.hit_slop.width,
                        &c.hit_slop.height})
    *field = r.next();
  c.cancels_touches_in_view = toggle(r.next());
  c.delays_touches_began = toggle(r.next());
  c.delays_touches_ended = toggle(r.next());
  for (double* field : {&c.taps, &c.max_duration_ms, &c.max_delay_ms, &c.max_dist, &c.max_delta_x, &c.max_delta_y,
                        &c.min_pointers, &c.min_duration_ms, &c.long_press_max_dist, &c.pointers, &c.max_pointers,
                        &c.min_dist, &c.min_velocity, &c.min_velocity_x, &c.min_velocity_y,
                        &c.activate_after_long_press_ms})
    *field = r.next();
  for (double* range : {c.active_offset_x, c.active_offset_y, c.fail_offset_x, c.fail_offset_y}) {
    range[0] = r.next();
    range[1] = r.next();
  }
  c.avg_touches = r.next() != 0;
  c.manual_activation = r.next() != 0;
  c.direction = r.next();
  c.activate_on_start = r.next() != 0;
  c.stays_when_outside = r.next() != 0;
  c.ui_control = r.next() != 0;
  c.disallow_interruption = r.next() != 0;
  c.yields_to_continuous = r.next() != 0;
#if defined(PEACH_GESTURE_STANDALONE)
  c.require_to_fail = r.tags();
  c.simultaneous_with = r.tags();
  c.blocks = r.tags();
  c.groups.resize(static_cast<size_t>(r.count()));
  for (auto& group : c.groups) {
    group.kind = static_cast<GroupKind>(r.count());
    group.members.resize(static_cast<size_t>(r.count()));
    for (auto& member : group.members) member = r.tags();
  }
#endif
  c.wheel = r.next() != 0;
  c.wheel_smoothing_ms = r.next();
  return c;
}

}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_arbitration_buffer(int size) {
  if (arbitration_buffer.size() < static_cast<size_t>(size)) arbitration_buffer.resize(static_cast<size_t>(size));
  return arbitration_buffer.data();
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_gesture_locate_buffer() { return locate_buffer; }

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_gesture_event_buffer() { return event_buffer; }

extern "C" EMSCRIPTEN_KEEPALIVE int peach_arbitration_create() {
  for (size_t index = 0; index < cores.size(); ++index)
    if (!cores[index]) {
      cores[index] = std::make_unique<Core>(static_cast<int>(index));
      return static_cast<int>(index);
    }
  const int index = static_cast<int>(cores.size());
  cores.push_back(std::make_unique<Core>(index));
  return index;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_destroy(int index) { cores[static_cast<size_t>(index)].reset(); }

#if !defined(PEACH_GESTURE_STANDALONE)
extern "C" EMSCRIPTEN_KEEPALIVE int peach_arbitration_upsert(int index, int length) {
  Reader reader(arbitration_buffer.data(), static_cast<size_t>(length));
  Graph graph;
  graph.encoded.assign(arbitration_buffer.begin(), arbitration_buffer.begin() + length);
  graph.detector = reader.count();
  graph.owner.peer_epoch = reader.next();
  graph.owner.surface = reader.count();
  graph.owner.generation = reader.next();
  graph.generation = reader.next();
  graph.revision = reader.next();
  graph.members = reader.tags();
  graph.groups.resize(static_cast<size_t>(reader.count()));
  for (auto& group : graph.groups) {
    group.kind = static_cast<GroupKind>(reader.count());
    group.members.resize(static_cast<size_t>(reader.count()));
    for (auto& member : group.members) member = reader.tags();
  }
  graph.relations.resize(static_cast<size_t>(reader.count()));
  for (auto& relation : graph.relations) {
    relation.tag = reader.count();
    relation.simultaneous_with = reader.tags();
    relation.require_to_fail = reader.tags();
    relation.blocks_external = reader.tags();
  }
  for (const int member : graph.members) core(index).registered_tags.insert(member);
  bool accepted = false;
  arbitrate(index, [&](Arbitrator& a, Callbacks& relay) { accepted = a.upsert(std::move(graph), relay); });
  return accepted ? 1 : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_drop(int index, int tag) {
  arbitrate(index, [&](Arbitrator& a, Callbacks& relay) { a.drop(tag, relay); });
  core(index).registered_tags.erase(tag);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_clear(int index) {
  core(index).arbitrator.clear();
  core(index).registered_tags.clear();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_clear_owner(int index, double peer_epoch, int surface,
                                                                  double generation) {
  core(index).arbitrator.clear_owner(Owner{peer_epoch, surface, generation});
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_handle(int index, int id, int tag, int state, int old_state) {
  arbitrate(index, [&](Arbitrator& a, Callbacks& relay) { a.handle(EventRef{id, tag, state, old_state}, relay); });
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_arbitration_should_emit_update(int index, int tag) {
  return core(index).arbitrator.should_emit_update(tag) ? 1 : 0;
}

// the pointer ids come in the buffer
extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_set_tracked_pointers(int index, int tag, int count) {
  scratch.assign(static_cast<size_t>(count), 0);
  for (int i = 0; i < count; i++) scratch[static_cast<size_t>(i)] = static_cast<int>(arbitration_buffer[static_cast<size_t>(i)]);
  core(index).arena.track(tag, scratch);
}

// writes the pointer ids to the buffer and returns their count
extern "C" EMSCRIPTEN_KEEPALIVE int peach_arbitration_tracked_pointers(int index, int tag) {
  const std::vector<int>* pointers = core(index).arbitrator.tracked_pointers(tag);
  if (!pointers) return 0;
  double* out = peach_arbitration_buffer(static_cast<int>(pointers->size()));
  for (size_t i = 0; i < pointers->size(); i++) out[i] = (*pointers)[i];
  return static_cast<int>(pointers->size());
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_arbitration_allows_simultaneous(int index, int a, int b) {
  return core(index).arbitrator.allows_simultaneous(a, b) ? 1 : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_arbitration_has_blocking_relation(int index, int a, int b) {
  return core(index).arbitrator.has_blocking_relation(a, b) ? 1 : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_set_coexists(int index, int tag, int value) {
  core(index).arbitrator.set_coexists_with_native_views(tag, value != 0);
}

// writes the graph, retired owner and tag counts to the buffer
extern "C" EMSCRIPTEN_KEEPALIVE void peach_arbitration_sizes(int index) {
  double* out = peach_arbitration_buffer(3);
  const Arbitrator& a = core(index).arbitrator;
  out[0] = static_cast<double>(a.graph_count());
  out[1] = static_cast<double>(a.retired_count());
  out[2] = static_cast<double>(a.tag_count());
}

// writes the event ids the arbitrator holds to the buffer and returns their count
extern "C" EMSCRIPTEN_KEEPALIVE int peach_arbitration_live_events(int index) {
  core(index).arbitrator.live_events(scratch);
  double* out = peach_arbitration_buffer(static_cast<int>(scratch.size()));
  for (size_t i = 0; i < scratch.size(); i++) out[i] = scratch[i];
  return static_cast<int>(scratch.size());
}
#endif

// the config comes in the buffer
extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_add(int index, int tag, int length) {
#if defined(PEACH_GESTURE_STANDALONE)
  core(index).graphs.add(tag, config(length));
#else
  core(index).registered_tags.insert(tag);
  core(index).arena.add(tag, config(length));
#endif
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_update(int index, int tag, int length) {
#if defined(PEACH_GESTURE_STANDALONE)
  core(index).graphs.update(tag, config(length));
#else
  core(index).arena.update(tag, config(length));
#endif
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_remove(int index, int tag) {
#if defined(PEACH_GESTURE_STANDALONE)
  core(index).graphs.remove(tag);
#else
  core(index).arena.remove(tag);
  core(index).registered_tags.erase(tag);
#endif
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_pointer(int index, int phase, double time, int length) {
  PEACH_HOST_EVENT_SCOPE;
  Reader r(arbitration_buffer.data(), static_cast<size_t>(length));
  if (phase >= 10) {
    const double x = r.next();
    const double y = r.next();
    const double dx = r.next();
    const double dy = r.next();
    const bool zoom = r.next() != 0;
    const auto wp = static_cast<gesture::WheelPhase>(phase - 10);
    const bool consumed =
        core(index).arena.wheel(r.tags(), wp, gesture::WheelEvent{x, y, dx, dy, time, zoom});
    arbitration_buffer[0] = consumed ? 1.0 : 0.0;
    return;
  }
  gesture::PointerEvent event;
  event.time = time;
  event.timestamp = time;
  event.x = r.next();
  event.y = r.next();
  event.changed = {r.count(), r.next(), r.next()};
  event.changed_touches = {event.changed};
  event.touches = r.touches();
  core(index).arena.pointer(r.tags(), static_cast<gesture::Phase>(phase), event);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_hover(int index, int pointer, double x, double y, double time,
                                                       int count) {
  PEACH_HOST_EVENT_SCOPE;
  Reader r(arbitration_buffer.data(), static_cast<size_t>(count));
  std::vector<int> path;
  for (int item = 0; item < count; ++item) path.push_back(r.count());
  core(index).arena.hover(pointer, path, x, y, time);
}

#if !defined(PEACH_GESTURE_STANDALONE)
extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_set_android(int index, int android) {
  core(index).arena.set_android(android != 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_gesture_target_actions(int index, int tag, int android) {
  core(index).arena.set_android(android != 0);
  return core(index).arena.target_actions(tag) ? 1 : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_pointer_order(int index, int count, int android) {
  core(index).arena.set_android(android != 0);
  std::vector<int> tags;
  for (int i = 0; i < count; i++) tags.push_back(static_cast<int>(arbitration_buffer[i]));
  core(index).arena.pointer_order(tags);
  for (int i = 0; i < count; i++) arbitration_buffer[i] = tags[i];
}

// phase 0 down, 1 move, 2 up, 3 cancel; timestamp is the pointer's own clock;
// the buffer holds x, y, the changed touch as id, x, y and the counted touches
// still down as id, x, y
extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_feed(int index, int tag, int phase, double time, double timestamp,
                                                         int length) {
  PEACH_HOST_EVENT_SCOPE;
  Reader r(arbitration_buffer.data(), static_cast<size_t>(length));
  gesture::PointerEvent event;
  event.time = time;
  event.timestamp = timestamp;
  event.x = r.next();
  event.y = r.next();
  event.changed = {r.count(), r.next(), r.next()};
  event.touches = r.touches();
  core(index).arena.feed(tag, static_cast<gesture::Phase>(phase), event);
}
#endif

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_advance(int index, double now) { core(index).arena.advance(now); }

extern "C" EMSCRIPTEN_KEEPALIVE double peach_gesture_next_deadline(int index) {
  return core(index).arena.next_deadline();
}

#if !defined(PEACH_GESTURE_STANDALONE)
extern "C" EMSCRIPTEN_KEEPALIVE int peach_gesture_state(int index, int tag) { return core(index).arena.state(tag); }

extern "C" EMSCRIPTEN_KEEPALIVE int peach_gesture_activations(int index, int tag) {
  return core(index).arena.activations(tag);
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_gesture_cleanups(int index, int tag) { return core(index).arena.cleanups(tag); }

extern "C" EMSCRIPTEN_KEEPALIVE int peach_gesture_yielded(int index, int tag) { return core(index).arena.yielded(tag) ? 1 : 0; }
#endif

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_set_state(int index, int tag, int state, int manual_pointers) {
  core(index).arena.set_state(tag, state, manual_pointers);
}

#if !defined(PEACH_GESTURE_STANDALONE)
extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_cancel(int index, int tag) { core(index).arena.cancel(tag); }

extern "C" EMSCRIPTEN_KEEPALIVE void peach_gesture_reset_for_pointer(int index, int tag) {
  core(index).arena.reset_for_pointer(tag);
}

namespace peach::input {
void feed_gesture_arena(int index, int tag, int phase, const gesture::PointerEvent& event,
                        bool android) {
  auto& arena = core(index).arena;
  arena.set_android(android);
  arena.feed(tag, static_cast<gesture::Phase>(phase), event);
}
}  // namespace peach::input
#endif
#endif
