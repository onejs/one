#ifndef PEACH_CORE_INPUT_SHELL_SCROLL_H_
#define PEACH_CORE_INPUT_SHELL_SCROLL_H_

// the shell worker's scroll input: which scroll view a touch, wheel or
// programmatic scroll drives, its drag, claim hold, momentum, refresh and edge
// effect, and the nested chain an android scroll view hands distance to. the
// host owns the registry entries, the shared offset slots, worklet event
// delivery, control messages, frames and timers (specs/peach/core-abi/scroll.md).

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <tuple>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "refresh.h"
#include "shell_scroll_packet.h"
#include "edge_effect.h"
#include "shell_scroll_entry.h"
#include "scroll_drag.h"
#include "scroll_geometry.h"

namespace peach::scroll {

enum class ShellScrollOp {
  hits = 1, read_slot, write_offset = 4, event, control, frame, cancel_frame,
  timeout, clear_timeout, microtask, scroll_frame, drive, drive_cancel, drive_rebase,
  debug = 22, claim_offset
};

enum class ShellEvent { scroll, begin_drag, end_drag, momentum_begin, momentum_end };
enum class ShellClock { wall, animation_epoch, input, animation_origin };
enum class ShellPhase { down, move, up, cancel };
enum class ShellDrivePhase { step, done, refused, canceled };

// a javascript Map: lookups by key, iteration in insertion order
template <class K, class V>
class OrderedMap {
 public:
  V get(const K& key) const {
    for (const auto& entry : entries_)
      if (entry.first == key) return entry.second;
    return V{};
  }
  void set(const K& key, V value) {
    for (auto& entry : entries_)
      if (entry.first == key) {
        entry.second = std::move(value);
        return;
      }
    entries_.emplace_back(key, std::move(value));
  }
  void erase(const K& key) {
    for (auto at = entries_.begin(); at != entries_.end(); ++at)
      if (at->first == key) {
        entries_.erase(at);
        return;
      }
  }
  std::vector<K> keys() const {
    std::vector<K> keys;
    for (const auto& entry : entries_) keys.push_back(entry.first);
    return keys;
  }
  template <class F> void each(F&& visit) const {
    for (const auto& entry : entries_) visit(entry.first, entry.second);
  }
  size_t size() const { return entries_.size(); }
  void clear() { entries_.clear(); }

 private:
  std::vector<std::pair<K, V>> entries_;
};

struct ShellPointer {
  int surface = 0, phase = 0;
  double pointer = 0, x = 0, y = 0, now = NAN, root = NAN;
  bool alt = false, shift = false;
  std::optional<std::u16string> source;
  std::vector<double> contacts;
};

int shell_surface_handle(int owner, std::string_view surface);
int shell_pointer_claim(int owner, int surface, double pointer);
std::optional<ShellOwner> shell_pointer_owner(int owner, int surface, double pointer);
bool abandon_shell_pointer(int owner, const ShellOwner& entry, double pointer);
bool confirm_shell_pointer(int owner, const ShellOwner& entry, double pointer);
bool has_pending_shell_effects(int owner);

inline constexpr uint32_t kNotifyScrollWorklets = 1u << 0;

struct ShellHostConfig {
  double runtime_id = 0;
  int scroll_inbox = 0;
  double epoch_offset = 0;
  double anim_origin = 0;
  bool lockstep_active = false;
  double lockstep_epoch = NAN;
  bool has_worklet_scroll_events = false;
  bool debug_touch = false;
};

void configure_shell_host(int owner, double runtime_id, int scroll_inbox);
void set_shell_host_flags(int owner, uint32_t flags);
void set_shell_host_clock(int owner, double epoch_offset, double anim_origin);
void set_shell_host_lockstep(int owner, bool active, double epoch_ms);
inline void (*mirror_registry_updated_observer)(int tracker) = nullptr;

struct DirectDragHooks {
  double now = 0;
  double animation_epoch = 0;
  double input_time = 0;
  double animation_origin = 0;
  double runtime_id = 0;
  void (*write_scroll_slots)(int version_slot, const double* words, int count) = nullptr;
  // writes only while the version slot still holds `expected`; returns the
  // version it leaves, or -1 when another writer took the slot
  double (*claim_scroll_slots)(int version_slot, double expected, const double* words,
                               int count) = nullptr;
  void (*read_scroll_slots)(const double* plan, double* dest, int count) = nullptr;
  bool (*write_control_packet)(void* ctx, const char* surface_id, size_t surface_len,
                               const double* packet, size_t words) = nullptr;
  void* ctx = nullptr;
  bool skip_events = false;
  bool skip_scroll_frame = false;
  bool needs_effects_drain = false;
  bool needs_scroll_frame = false;
};

bool try_direct_shell_drag_move(int owner, const char* surface_id, size_t surface_len,
                                double pointer, double x, double y, double timestamp,
                                DirectDragHooks& hooks);
bool dispatch_shell_ring_pointer(int owner, const char* surface_id, size_t surface_len,
                                 int phase, double pointer, double x, double y, double timestamp,
                                 double root, bool alt, bool shift,
                                 const std::u16string* source,
                                 const std::vector<double>* contacts,
                                 DirectDragHooks& hooks);
bool dispatch_shell_ring_wheel(int owner, const char* surface_id, size_t surface_len,
                               double x, double y, double dx, double dy, double timestamp,
                               double root, DirectDragHooks& hooks);
bool dispatch_shell_ring_wheel_track(int owner, const char* surface_id, size_t surface_len,
                                     int phase, double id, const std::vector<double>& input,
                                     double root, DirectDragHooks& hooks,
                                     std::vector<double>& out);
bool has_shell_interaction(int owner, const char* surface_id, size_t surface_len, double pointer);

enum ShellScrollCounter {
  kStarted, kCancelAdopted, kCancelSuperseded, kCancelRefresh, kCancelExternalSlotWrite,
  kCancelTouch, kCancelWorkletScrollTo, kCancelImperative, kRebaseSent, kRebaseFailed,
  kDriveCallbackFalse, kShellScrollCounterCount,
};
inline constexpr const char* kShellScrollCounterNames[kShellScrollCounterCount] = {
    "started", "cancelAdopted", "cancelSuperseded", "cancelRefresh", "cancelExternalSlotWrite",
    "cancelTouch", "cancelWorkletScrollTo", "cancelImperative", "rebaseSent", "rebaseFailed",
    "driveCallbackFalse"};

class ShellScrollInput {
 public:
  class Host {
   public:
    virtual ~Host() = default;
    virtual double call(ShellScrollOp op, const std::vector<double>& data) = 0;
    virtual std::vector<double> read(ShellScrollOp op, const std::vector<double>& data) = 0;
  };
  struct Handler;
  struct Interaction;
  struct Wheel;
  struct Device {
    peach_personality personality = PEACH_PERSONALITY_IOS;
    int platform = 0;
    double scale = 1;
    uint32_t flags = 0;
    bool has(uint32_t policy) const { return (flags & policy) != 0; }
  };

  ShellScrollInput(Host& host, MirrorRecords& mirrors);
  ~ShellScrollInput();

  bool handle_pointer(const ShellPointer& pointer, double adjusted_delta, double velocity_scale);
  bool can_direct_drag_move(int surface, double pointer) const;
  bool has_interaction(int surface, double pointer) const;
  int pointer_claim(int surface, double pointer) const;
  std::optional<ShellOwner> pointer_owner(int surface, double pointer) const;
  // surface, generation, node, horizontal, offset, min, max, scrollable
  std::vector<double> entry_handoff(const ShellOwner& owner);
  std::vector<double> pointer_handoff(int surface, double pointer);
  bool rebase_pointer_for_handoff(int surface, double pointer, double x, double y, double now, double offset);
  bool claim_pointer_for_handoff(int surface, double pointer, double node);
  bool abandon_for_pointer(const ShellOwner& owner, double pointer);
  bool confirm_for_pointer(const ShellOwner& owner, double pointer);
  bool wheel_needs_hit(int surface, bool tracked, double x, double y);
  void dispatch_wheel(int surface, double x, double y, double dx, double dy, double timestamp, double root);
  // begin 0, move 1, end 2; answers id and the target record, or nothing
  std::vector<double> track_wheel(int surface, int phase, double id, const std::vector<double>& input, double root);
  void shift_content_offset(const ShellOwner& owner, int mirror_owner, double x, double y);
  void update_registry();
  void apply_compositor_momentum(const ShellOwner& owner, double drive, int phase, double velocity,
                                 const std::vector<double>& chain);
  bool scroll_to_node(const ShellOwner& owner, double x, double y);
  void refuse_tenant_scroll_start(const ShellOwner& owner, int mirror_owner, double x, double y, double id);
  // animation kind: -1 none, 0 start, 1 cancel, 2 shift
  bool sync_tenant_scroll_to_node(const ShellOwner& owner, int mirror_owner, double x, double y, int kind, double id,
                                  double target, double duration, int curve, double started_at, bool report_offset);
  std::vector<double> debug_state();
  void start_trace(double limit);
  void sample_trace(double time, uint64_t frameNumber = 0);
  std::vector<double> take_trace();
  void clear(bool preserve_programmatic);
  void run(int token);

  // the core the handlers share
  Host& host() { return host_; }
  const Device& device();
  double now(ShellClock clock = ShellClock::wall);
  std::optional<ShellEntry> entry(const ShellOwner& owner);
  double read_slot(double runtime, double slot);
  int schedule(ShellScrollOp op, std::function<void()> callback, double delay = 0);
  void cancel(int token);
  void post(ShellControl kind, int surface, double generation, double pointer, double node,
            const std::vector<double>& payload = {});
  // the wall, animation epoch, input and animation origin in the host realm
  static constexpr size_t kHeaderSize = 5;
  void begin_call(const double* header);

 private:
  using HandlerRef = std::shared_ptr<Handler>;
  using InteractionRef = std::shared_ptr<Interaction>;
  friend struct Handler;
  Host& host_;
  MirrorRecords& mirrors_;
  Device device_;
  std::array<double, 4> clocks_{};
  double current_runtime_ = 0;
  OrderedMap<std::pair<int, double>, InteractionRef> interactions_;
  OrderedMap<ShellOwner, HandlerRef> active_;
  OrderedMap<std::pair<int, double>, HandlerRef> pending_;
  OrderedMap<int, std::shared_ptr<Wheel>> wheels_;
  struct Wake {
    ShellScrollOp op;
    std::function<void()> callback;
    double handle = NAN;
  };
  std::unordered_map<int, Wake> callbacks_;
  int next_token_ = 0;
  double next_drive_ = 1;
  // last phase, surface, pointer, handler node (NaN none), dx, dy, handled,
  // drag, held, then candidate count and ids
  std::vector<double> debug_last_ = {0, NAN, 0, NAN, 0, 0, 0, 0, 0, 0};
  std::vector<double> debug_chain_;
  std::vector<double> last_drive_;
  struct ScrollTrace {
    size_t limit = 0, start = 0, seq = 0;
    std::vector<std::array<double, 15>> samples;
  };
  ScrollTrace trace_;

  double runtime();
  // with a finite `expected` slot version, writes only if no other writer took
  // the slot since; returns the version left, -1 when taken, NaN when untracked
  double write_offset(double runtime, const ShellEntry& entry, double x, double y,
                      bool presented = false, bool sampled = false, double sample = -1,
                      double start = -1, double expected = NAN);
  void dispatch_event(double runtime, const ShellEntry& entry, ShellEvent kind, double x, double y,
                      const double* release);
  void post_scroll(const ShellOwner& owner, int mirror_owner, double pointer, std::vector<double> payload);
  static void append_edge(std::vector<double>& payload, const edge_effect::State* state);
  bool debug_on();
  void handler_done(Handler& handler);
  HandlerRef pointer_handler(int surface, double pointer) const;
  const ShellEntry* pick_candidate(Interaction& interaction, double x, double y, double timestamp);
  std::vector<ShellEntry> candidates_at(int surface, double x, double y, double root, bool touch,
                                        std::vector<ShellEntry>* raw, std::vector<double>* eligible);
  std::vector<ShellEntry> scrollables_at(int surface, double x, double y);
  std::vector<ShellEntry> nested_chain(const ShellEntry& entry);
  HandlerRef active(const ShellOwner& owner) const;
  void resume_suspended(const Interaction& interaction);
  void enroll_pending(const InteractionRef& interaction, const HandlerRef& handler);
  HandlerRef begin_handler(const InteractionRef& interaction, const ShellEntry& entry, double x, double y,
                           double time);
  HandlerRef begin_handler(const InteractionRef& interaction, const ShellEntry& entry);
  void claim(const InteractionRef& interaction, bool require_confirmation = false);
  bool apply_scroll_to_node(const ShellOwner& owner, double x, double y, bool clamp, bool report_offset = true);
  std::vector<double> handoff(const ShellEntry& entry);
  void end_wheel(int surface);
  std::shared_ptr<Wheel> begin_wheel(int surface, double x, double y, double dx, double dy, double timestamp,
                                     double root);
  std::optional<ShellEntry> current_wheel_entry(const Wheel& wheel);
  std::optional<ShellEntry> live_wheel_entry(int surface, Wheel& wheel);
  void write_wheel_offset(double runtime, int surface, Wheel& wheel, double x, double y, double timestamp);
  std::vector<double> wheel_target(double runtime, const ShellEntry& entry);
  void debug_touch(int kind, const std::vector<double>& payload);
};

}  // namespace peach::scroll

#endif
