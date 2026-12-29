#include "gesture_arena.h"
#include "control_tracking.h"
#include "../trace.h"

#include <algorithm>
#include <bit>
#include <numbers>
#include <unordered_map>
#include <utility>

namespace peach::input::gesture {

namespace {

enum Timer : int {
  kTapDuration = 0,
  kTapDelay = 1,
  kLongPress = 2,
  kPanActivate = 3,
  kFlingFail = 4,
  kTapJoin = 5,
  kWheelEnd = 6,
  kTimers = 7,
};

constexpr double kWheelPinchZoomRate = 0.01;
constexpr double kWheelEndMs = 140.0;
// canvasMapEmbed.normalizeZoomWheelDelta maps ±48..±140 mouse wheel notches to 22.5..28.4 while trackpad pinch stays <= 17
constexpr double kWheelDiscreteZoomDelta = 21.0;
constexpr double kWheelDiscreteZoomEaseMs = 180.0;
constexpr double kWheelDiscreteZoomEndTailMs = 80.0;

// avoids pulling musl libm exp (~3 KB brotli) into standalone gestures.wasm; accurate to <1e-9
double wheel_exp(double x) {
  x = std::clamp(x, -20.0, 20.0);
  const double k = std::floor(x * std::numbers::log2e + 0.5);
  const double r = x - k * std::numbers::ln2;
  const double poly =
      1.0 + r * (1.0 + r * (0.5 + r * (1.0 / 6.0 + r * (1.0 / 24.0 + r * (1.0 / 120.0 + r * (1.0 / 720.0))))));
  const uint64_t scale_bits = static_cast<uint64_t>(static_cast<int64_t>(k) + 1023) << 52;
  return poly * std::bit_cast<double>(scale_bits);
}

// an unset field is NaN; an infinite one is no limit
double pick(double value, double fallback) { return std::isnan(value) ? fallback : value; }

bool terminal(int state) { return state == kEnded || state == kFailed || state == kCancelled; }

bool has(const std::vector<int>& list, int value) {
  return std::find(list.begin(), list.end(), value) != list.end();
}

double inset(double value) { return std::isnan(value) ? 0 : value; }

void centroid(const PointerEvent& event, double& x, double& y) {
  if (event.touches.empty()) { x = event.x; y = event.y; return; }
  x = y = 0;
  for (const Touch& touch : event.touches) { x += touch.x; y += touch.y; }
  x /= static_cast<double>(event.touches.size());
  y /= static_cast<double>(event.touches.size());
}

// ios RNGHHitSlopInsetRect plus the NSNumber all-sides form
bool slop_contains(const HitSlop& slop, double x, double y, double width, double height) {
  double left = -inset(slop.left), top = -inset(slop.top), w = width, h = height;
  if (!std::isnan(slop.width)) {
    if (!std::isnan(slop.right)) left = width - slop.width + inset(slop.right);
    w = slop.width;
  } else {
    w = width + inset(slop.left) + inset(slop.right);
  }
  if (!std::isnan(slop.height)) {
    if (!std::isnan(slop.bottom)) top = height - slop.height + inset(slop.bottom);
    h = slop.height;
  } else {
    h = height + inset(slop.top) + inset(slop.bottom);
  }
  return x >= left && x <= left + w && y >= top && y <= top + h;
}

}  // namespace

struct Arena::Recognizer {
  int tag = 0;
  Config config;
  int state = kPossible, activations = 0, cleanups = 0;
  bool cleanup_consumed = false;
  // the last pointer the recognizer recorded
  double last_x = 0, last_y = 0;
  int last_pointers = 1;
  void record(const PointerEvent& event) {
    last_x = event.x;
    last_y = event.y;
    last_pointers = static_cast<int>(event.touches.size());
  }
  double deadline[kTimers] = {kUnset, kUnset, kUnset, kUnset, kUnset, kUnset, kUnset};
  unsigned timers = 0;
  uint64_t sequence[kTimers] = {};
  // tap
  double start_x = 0, start_y = 0, start_t = 0, last_up = 0;
  int tap_count = 0, max_pointers = 0, last_pointer_count = 1;
  bool awaiting_next_tap = false;
  bool tap_origin_set = false, preliminary_done = false, press_active = false;
  int tap_arrived = 0;
  std::vector<Touch> tap_contacts;
  double delay_x = 0, delay_y = 0, delay_abs_x = 0, delay_abs_y = 0;
  // long press
  double press_x = 0, press_y = 0, press_start = 0;
  int current_pointers = 0;
  // pan: the anchor translation measures from, the last position and its
  // time, and the velocity samples
  double pan_start_x = 0, pan_start_y = 0, pan_x = 0, pan_y = 0, pan_t = 0, velocity_x = 0, velocity_y = 0;
  struct Sample {
    double x, y, t;
  };
  std::vector<Sample> samples;
  bool pan_active = false;
  bool yielded = false;
  // ios default criteria: uikit's silent Began ran at the move that crossed
  // its hysteresis and rebased the translation there; the next move is the
  // first Changed, which react-native-gesture-handler reports as ACTIVE
  bool past_hysteresis = false;
  int pan_count = 1;
  // pinch and rotation: the two touches locked by identity at the anchor, the
  // pinch's span at its began frame, the rotation's last angle and unwrapped
  // sum, and the last value, time, velocity and focal point reported
  bool anchored = false;
  int touch_a = 0, touch_b = 0;
  double start_distance = 1, last_scale = 1, last_angle = 0, rotation = 0;
  double anchor_distance = 0;
  double two_t = 0, two_velocity = 0, focal_x = 0, focal_y = 0;
  double initial_scale = 1, initial_angle = 0, previous_velocity = 0, last_dt = 0;
  double analyzer_translation = 0, analyzer_pinch = 0, analyzer_rotation = 0;
  int rotation_count = 0;
  Touch previous_a, previous_b;
  // fling: the start and last positions on the pointer clock, the velocity
  // between the last two, and the most pointers down at once
  double fling_start_x = 0, fling_start_y = 0, fling_start_t = 0, fling_x = 0, fling_y = 0, fling_t = 0;
  double fling_vx = 0, fling_vy = 0;
  int fling_pointers = 0;
  // hover: the pointer clock at its last change
  double hover_t = 0;
  // native view: the pointer clock and whether the pointer is inside at the
  // change, the down point, and the last change reported while tracking
  double native_t = 0, native_down_x = 0, native_down_y = 0;
  peach_control_tracking_state control{};
  bool native_last_inside = false;
  int native_last_pointers = 0;
  // an ios UIControl host: the touch it tracks and whether it has reported an
  // ACTIVE since that touch landed
  int native_touch = 0;
  bool native_reported = false;
  // the pointers fed to it
  std::vector<int> inputs;
  std::vector<int> ignored_inputs;
  // first pointers of the streams a scroll claim cancelled
  std::vector<int> scroll_cancelled;
  // trackpad wheel pan / pinch state (with optional native linear smoothing on the frame clock)
  bool wheel_active = false;
  double wheel_start_t = 0, wheel_last_t = 0;
  double wheel_x = 0, wheel_y = 0, wheel_abs_x = 0, wheel_abs_y = 0;
  bool wheel_inside = true;
  double wheel_from_x = 0, wheel_from_y = 0, wheel_target_x = 0, wheel_target_y = 0, wheel_cur_x = 0, wheel_cur_y = 0;
  double wheel_from_scale = 1, wheel_target_scale = 1, wheel_cur_scale = 1;
  double wheel_from_log_scale = 0, wheel_target_log_scale = 0;
  double wheel_start_scale = 1, wheel_start_rot = 0, wheel_rot = 0;
  double wheel_ease_start = 0, wheel_ease_ms = 0;
};

struct Arena::Recognizers {
  std::unordered_map<int, Recognizer> by_tag;
};

Arena::Arena(peach::arbitration::Arbitrator& arbitration, Locate locate, Emit emit, ScrollAxes scroll_axes)
    : locate_(std::move(locate)),
      emit_(std::move(emit)),
      scroll_axes_(std::move(scroll_axes)),
      arbitration_(arbitration),
      recognizers_(std::make_unique<Recognizers>()) {}

Arena::~Arena() = default;

class Arena::Relay final : public peach::arbitration::Callbacks {
 public:
  explicit Relay(Arena& arena) : arena_(arena) {}
  void emit(const peach::arbitration::EventRef& ref, int old_state) override {
    if (!arena_.events_.contains(ref.id)) {
      if (arena_.host_) arena_.host_->emit(ref, old_state);
      return;
    }
    Event shown = arena_.events_.at(ref.id);
    if (old_state >= 0) shown.old_state = old_state;
    arena_.emit_visible(shown);
  }
  void cancel(const peach::arbitration::EventRef& source, int tag, int old_state, bool visible) override {
    if (!arena_.find(tag)) {
      if (arena_.host_) arena_.host_->cancel(source, tag, old_state, visible);
      return;
    }
    // a host event's payload stays with the host
    const auto held = arena_.events_.find(source.id);
    Event own = held == arena_.events_.end() ? Event{} : held->second;
    own.recognizer = tag;
    own.state = kCancelled;
    own.old_state = old_state;
    arena_.cancel_native(own, visible);
  }
  bool uikit_should_begin(int tag) override {
    return !arena_.host_ || arena_.host_->uikit_should_begin(tag);
  }
  bool uikit_requires_failure(int tag, int other) override {
    return arena_.host_ && arena_.host_->uikit_requires_failure(tag, other);
  }
  bool uikit_simultaneous(int tag, int other) override {
    return arena_.host_ && arena_.host_->uikit_simultaneous(tag, other);
  }
  bool uikit_can_prevent(int tag, int other) override {
    return !arena_.host_ || arena_.host_->uikit_can_prevent(tag, other);
  }
  bool uikit_can_be_prevented(int tag, int other) override {
    return !arena_.host_ || arena_.host_->uikit_can_be_prevented(tag, other);
  }
  void uikit_untrack(int tag) override {
    if (arena_.host_) arena_.host_->uikit_untrack(tag);
  }

 private:
  Arena& arena_;
};

void Arena::arbitrate(const std::function<void(peach::arbitration::Callbacks&)>& run) {
  Relay relay(*this);
  depth_++;
  run(relay);
  if (--depth_ > 0) return;
  arbitration_.live_events(live_);
  std::erase_if(events_, [this](const auto& entry) { return !has(live_, entry.first); });
}

Arena::Recognizer* Arena::find(int tag) {
  const auto found = recognizers_->by_tag.find(tag);
  return found != recognizers_->by_tag.end() ? &found->second : nullptr;
}

const Arena::Recognizer* Arena::find(int tag) const {
  const auto& index = recognizers_->by_tag;
  const auto found = index.find(tag);
  return found != index.end() ? &found->second : nullptr;
}

namespace {

// gesture handler's isContinuous: every kind but tap, long press and fling
peach::arbitration::Policy policy(const Config& c, bool android) {
  return {c.kind != Kind::kTap && c.kind != Kind::kLongPress && c.kind != Kind::kFling, c.kind == Kind::kNativeView,
          c.disallow_interruption, c.yields_to_continuous,
          !android && c.kind == Kind::kNativeView && c.ui_control, c.kind == Kind::kHover};
}

}  // namespace

void Arena::set_android(bool android) {
  if (android_ == android) return;
  android_ = android;
  for (const Recognizer* r : order_) arbitration_.configure(r->tag, policy(r->config, android_));
}

void Arena::add(int tag, const Config& config) {
  arbitration_.configure(tag, policy(config, android_));
  const auto [found, inserted] = recognizers_->by_tag.try_emplace(tag);
  auto* r = &found->second;
  if (!inserted) {
    const int state = r->state, activations = r->activations, cleanups = r->cleanups;
    if (r->timers) std::erase(armed_timers_, r);
    *r = Recognizer();
    r->tag = tag;
    r->config = config;
    r->state = state;
    r->activations = activations;
    r->cleanups = cleanups;
    return;
  }
  r->tag = tag;
  r->config = config;
  order_.push_back(r);
}

void Arena::update(int tag, const Config& config) {
  arbitration_.configure(tag, policy(config, android_));
  if (auto* r = find(tag)) r->config = config;
}

void Arena::remove(int tag) {
  Recognizer* r = find(tag);
  if (!r) return;
  if (tag == wheel_pan_tag_) wheel_pan_tag_ = 0;
  if (tag == wheel_pinch_tag_) {
    wheel_pinch_tag_ = 0;
    wheel_safari_ = false;
  }
  cleanup(*r);
  if (r->timers) std::erase(armed_timers_, r);
  std::erase(order_, r);
  recognizers_->by_tag.erase(tag);
  for (auto& [pointer, tags] : hovers_) std::erase(tags, tag);
}

void Arena::reset() {
  order_.clear();
  armed_timers_.clear();
  recognizers_->by_tag.clear();
  hovers_.clear();
  if (depth_ == 0) events_.clear();
}

int Arena::state(int tag) const {
  const Recognizer* r = find(tag);
  return r ? r->state : kPossible;
}

const Config* Arena::config(int tag) const {
  const Recognizer* r = find(tag);
  return r ? &r->config : nullptr;
}

double Arena::pinch_scale(int tag) const {
  const Recognizer* r = find(tag);
  return r ? r->last_scale : 1;
}

double Arena::transform_velocity(int tag) const {
  const Recognizer* r = find(tag);
  return r ? (r->config.contract == Contract::kUIKit && r->previous_velocity != 0
                  ? .75 * r->previous_velocity + .25 * r->two_velocity : r->two_velocity) : 0;
}

void Arena::set_pinch_scale(int tag, double scale) {
  Recognizer* r = find(tag);
  if (!r || !std::isfinite(scale) || scale <= 0) return;
  if (r->anchored) r->start_distance = r->last_scale * r->start_distance / scale;
  r->initial_scale = r->last_scale = scale;
}

double Arena::rotation(int tag) const {
  const Recognizer* r = find(tag);
  return r ? r->rotation : 0;
}

void Arena::set_rotation(int tag, double value) {
  Recognizer* r = find(tag);
  if (!r || !std::isfinite(value)) return;
  r->rotation = value;
  const double raw = value + r->last_angle;
  if (!std::isfinite(raw)) return;
  constexpr double kTwoPi = 2 * std::numbers::pi;
  const double turns = std::round(raw / kTwoPi);
  r->initial_angle = raw - turns * kTwoPi;
  r->rotation_count =
      turns >= static_cast<double>(std::numeric_limits<int>::min()) &&
              turns <= static_cast<double>(std::numeric_limits<int>::max())
          ? static_cast<int>(turns)
          : 0;
}

PanValues Arena::pan_values(int tag) const {
  const Recognizer* r = find(tag);
  return r ? PanValues{r->pan_x - r->pan_start_x, r->pan_y - r->pan_start_y,
                       r->velocity_x, r->velocity_y, r->pan_start_x - r->start_x, r->pan_start_y - r->start_y}
           : PanValues{};
}

void Arena::set_pan_translation(int tag, double x, double y) {
  Recognizer* r = find(tag);
  if (!r || r->samples.empty() || r->current_pointers == 0) return;
  r->pan_start_x = r->pan_x - x;
  r->pan_start_y = r->pan_y - y;
}

std::optional<std::pair<double, double>> Arena::tap_location(int tag) const {
  const Recognizer* r = find(tag);
  if (!r || !r->tap_origin_set) return std::nullopt;
  return std::pair{r->start_x, r->start_y};
}

bool Arena::local(const Recognizer& r, double x, double y, double& lx, double& ly) const {
  Located at;
  if (!locate_(r.tag, x, y, at)) return false;
  lx = at.x;
  ly = at.y;
  return true;
}

// ios RNGestureHandler shouldReceiveTouch: the inset rect when the
// recognizer or else its view has a hit slop (uikit's hit test already
// proved the view's), else the view's own nonzero bounds
bool Arena::contains(const Recognizer& r, const PointerEvent& event) const {
  Located at;
  if (!locate_(r.tag, event.x, event.y, at) || !std::isfinite(at.width) || !std::isfinite(at.height)) return false;
  const HitSlop& slop = r.config.hit_slop.set ? r.config.hit_slop : at.slop;
  if (!slop.set)
    return at.hit_descendant ||
        (at.width > 0 && at.height > 0 && at.x >= 0 && at.x <= at.width && at.y >= 0 && at.y <= at.height);
  return slop_contains(slop, at.x, at.y, at.width, at.height);
}

bool Arena::fail_or_cancel_outside(Recognizer& r, const PointerEvent& event) {
  if (!r.config.cancels_when_outside) return false;
  if (r.state != kBegan && r.state != kActive) return false;
  if (contains(r, event)) return false;
  transition(r, r.state == kActive ? kCancelled : kFailed, 1, event.x, event.y, kUnset);
  return true;
}

void Arena::transition(Recognizer& r, int state, int pointers, double x, double y, double duration, int old_state,
                       const Motion* motion, bool last_pointer) {
  Event event;
  event.recognizer = r.tag;
  event.state = state;
  event.old_state = old_state < 0 ? r.state : old_state;
  event.pointers = pointers;
  event.absolute_x = x;
  event.absolute_y = y;
  if (!local(r, x, y, event.x, event.y)) event.x = event.y = 0;
  // a long press always reports its held duration, zero when unmeasured
  event.duration = r.config.kind == Kind::kLongPress && std::isnan(duration) ? 0 : duration;
  if (motion) {
    event.translation_x = motion->translation_x;
    event.translation_y = motion->translation_y;
    event.velocity_x = motion->velocity_x;
    event.velocity_y = motion->velocity_y;
    event.motion = true;
  }
  if (r.config.kind == Kind::kPan) event.timestamp = r.pan_t;
  else if (r.config.kind == Kind::kFling) event.timestamp = r.fling_t;
  else if (r.config.kind == Kind::kHover) {
    event.timestamp = r.hover_t;
    event.pointer_inside = state == kBegan || state == kActive;
  } else if (r.config.kind == Kind::kNativeView) {
    event.timestamp = r.native_t;
    // an app or api state change reports no pointerInside
    event.pointer_inside = !last_pointer && r.control.inside;
  }
  // a pinch or rotation reports its recognizer's current values on every
  // change, as RNPinchHandler and PinchGestureHandlerEventDataBuilder do
  if (r.config.kind == Kind::kPinch || r.config.kind == Kind::kRotation) two_touch_values(r, event);
  event.last_pointer = last_pointer;
  emit_state(event);
}

void Arena::emit_state(Event event) {
  Recognizer* r = find(event.recognizer);
  if (peach_trace::on(peach_trace::kArena)) {
    peach_trace::Record& record = peach_trace::push(peach_trace::kArena, peach_trace::kTransition);
    record.i[0] = event.recognizer;
    record.i[1] = r ? static_cast<int32_t>(r->config.kind) : 0;
    record.i[2] = event.old_state;
    record.i[3] = event.state;
    record.i[4] = event.pointers;
    record.d[0] = event.absolute_x;
    record.d[1] = event.absolute_y;
  }
  if (r) {
    // the recognizer commits its state before arbitration decides whether
    // the transition is visible
    r->state = event.state;
    if (event.state == kBegan) r->cleanup_consumed = false;
    if (terminal(event.state)) cleanup(*r);
    if (r->config.kind == Kind::kPan) pan_state(*r, event.state);
  }
  handle(event);
}

void Arena::schedule(Recognizer& r, int timer, double at) {
  if (!std::isfinite(at)) {
    clear_timer(r, timer);
  } else {
    if (!r.timers) armed_timers_.push_back(&r);
    r.timers |= 1u << timer;
    r.deadline[timer] = at;
  }
  r.sequence[timer] = ++timer_sequence_;
}

void Arena::clear_timer(Recognizer& r, int timer) {
  const unsigned bit = 1u << timer;
  if (!(r.timers & bit)) return;
  r.deadline[timer] = kUnset;
  r.timers &= ~bit;
  if (!r.timers) std::erase(armed_timers_, &r);
}

void Arena::cleanup(Recognizer& r) {
  if (r.cleanup_consumed) return;
  r.cleanup_consumed = true;
  if (r.config.kind != Kind::kPinch && r.config.kind != Kind::kRotation) r.cleanups++;
  if (r.config.kind == Kind::kTap || (r.config.contract == Contract::kUIKit && r.config.kind == Kind::kLongPress)) {
    clear_timer(r, kTapDelay);
    clear_timer(r, kTapDuration);
    clear_timer(r, kTapJoin);
    r.tap_count = 0;
    r.last_up = 0;
    r.max_pointers = 0;
    r.awaiting_next_tap = false;
    if (r.config.kind == Kind::kTap) return;
  }
  if (r.config.kind == Kind::kLongPress) {
    clear_timer(r, kLongPress);
  } else if (r.config.kind == Kind::kFling) {
    clear_timer(r, kFlingFail);
  } else {
    clear_timer(r, kPanActivate);
  }
}

// react-native-gesture-handler setGestureState: the allowed transitions only
void Arena::set_state(int tag, int state, int manual_pointers) {
  Recognizer* r = find(tag);
  if (!r || r->state == state) return;
  // rngh drops every android manual request before the first touch; an
  // activation from possible with tracked touches reports began first
  if (android_ && manual_pointers == 0 && r->state == kPossible) return;
  if (state == kActive && r->state == kPossible && manual_pointers > 0)
    transition(*r, kBegan, manual_pointers, r->last_x, r->last_y, kUnset, -1, nullptr, true);
  const int from = r->state;
  const bool allowed = state == kBegan       ? from == kPossible
                       : state == kActive    ? from == kBegan
                       : state == kFailed    ? from == kActive || from == kPossible || from == kBegan
                       : state == kEnded     ? from == kBegan || from == kActive
                       : state == kCancelled ? from == kActive || from == kPossible || from == kBegan
                                             : true;
  if (!allowed) return;
  if (state == kActive && from != kActive) r->activations++;
  const int pointers = manual_pointers >= 0              ? manual_pointers
                       : state == kEnded || state == kFailed ? 0
                                                             : r->last_pointers;
  transition(*r, state, pointers, r->last_x, r->last_y, kUnset, -1, nullptr, true);
  cancel_controls();
}

void Arena::cancel(int tag) {
  Recognizer* r = find(tag);
  if (!r || (r->state != kPossible && r->state != kBegan && r->state != kActive)) return;
  cleanup(*r);
  transition(*r, kCancelled, r->last_pointers, r->last_x, r->last_y, kUnset, -1, nullptr, true);
}

void Arena::reset_for_pointer(int tag) {
  Recognizer* r = find(tag);
  if (r && terminal(r->state)) r->state = kPossible;
}

void Arena::hover(int pointer, const std::vector<int>& path, double x, double y, double time) {
  advance(time, false);
  std::vector<int> next;
  for (int tag : path) {
    const Config* record = config(tag);
    if (record && record->kind == Kind::kHover) next.push_back(tag);
  }
  const auto found = hovers_.find(pointer);
  const auto previous = found == hovers_.end() ? std::vector<int>{} : found->second;
  const auto has = [](const auto& tags, int tag) { return std::find(tags.begin(), tags.end(), tag) != tags.end(); };
  PointerEvent event;
  event.x = x;
  event.y = y;
  event.time = time;
  event.changed = {pointer, x, y};
  event.changed_touches = {event.changed};
  event.touches = {event.changed};
  for (int tag : previous)
    if (!has(next, tag)) {
      feed(tag, Phase::kUp, event);
      arbitration_.set_tracked_pointers(tag, {});
    }
  for (int tag : next) {
    arbitration_.set_tracked_pointers(tag, {pointer});
    if (has(previous, tag)) feed(tag, Phase::kMove, event);
    else {
      reset_for_pointer(tag);
      feed(tag, Phase::kDown, event);
    }
  }
  if (next.empty()) hovers_.erase(pointer);
  else hovers_[pointer] = std::move(next);
}

int Arena::activations(int tag) const {
  const Recognizer* r = find(tag);
  return r ? r->activations : 0;
}

int Arena::cleanups(int tag) const {
  const Recognizer* r = find(tag);
  return r ? r->cleanups : 0;
}

bool Arena::yielded(int tag) const {
  const Recognizer* r = find(tag);
  return r && r->yielded;
}

double Arena::next_deadline() const {
  double next = kUnset;
  for (const Recognizer* r : armed_timers_) {
    for (unsigned timers = r->timers; timers; timers &= timers - 1) {
      const double deadline = r->deadline[std::countr_zero(timers)];
      if (std::isnan(next) || deadline < next) next = deadline;
    }
  }
  for (const int tag : {wheel_pan_tag_, wheel_pinch_tag_}) {
    if (!tag || (tag == wheel_pinch_tag_ && wheel_safari_)) continue;
    const Recognizer* r = find(tag);
    if (!r || !r->wheel_active) continue;
    const double ease_ms = r->wheel_ease_ms > 0 ? r->wheel_ease_ms : r->config.wheel_smoothing_ms;
    const bool easing =
        r->wheel_cur_x != r->wheel_target_x ||
        r->wheel_cur_y != r->wheel_target_y ||
        r->wheel_cur_scale != r->wheel_target_scale;
    if (ease_ms > 0 && (now_ < r->wheel_ease_start + ease_ms || easing)) {
      if (std::isnan(next) || now_ < next) next = now_;
    }
  }
  return next;
}

bool Arena::target_actions(int tag) const {
  const Recognizer* r = find(tag);
  return r && target_actions(*r);
}

bool Arena::target_actions(const Recognizer& r) const {
  return !android_ && r.config.kind == Kind::kNativeView && r.config.ui_control;
}

int Arena::visible(int tag) const {
  const Recognizer* r = find(tag);
  return r && target_actions(*r) ? r->state : arbitration_.visible(tag, kPossible);
}

void Arena::pointer_order(std::vector<int>& tags) const {
  std::stable_partition(tags.begin(), tags.end(), [this](int tag) { return !target_actions(tag); });
}

bool Arena::filter_input(Recognizer& r, Phase phase, PointerEvent& event) {
  if (event.changed_touches.empty()) event.changed_touches.push_back(event.changed);
  if (phase == Phase::kDown && r.config.contract != Contract::kUIKit)
    for (const Touch& touch : event.changed_touches) std::erase(r.ignored_inputs, touch.id);
  std::erase_if(event.touches, [&](const Touch& touch) { return has(r.ignored_inputs, touch.id); });
  std::erase_if(event.changed_touches, [&](const Touch& touch) {
    const bool ignored = has(r.ignored_inputs, touch.id);
    if ((phase == Phase::kUp || phase == Phase::kCancel) && r.config.contract != Contract::kUIKit)
      std::erase(r.ignored_inputs, touch.id);
    return ignored;
  });
  if (event.changed_touches.empty()) return false;
  if (std::none_of(event.changed_touches.begin(), event.changed_touches.end(), [&](const Touch& touch) {
        return touch.id == event.changed.id;
      })) {
    event.changed = event.changed_touches.front();
    event.x = event.changed.x;
    event.y = event.changed.y;
  }
  return true;
}

void Arena::feed(int tag, Phase phase, const PointerEvent& event) {
  advance(event.time, false);
  Recognizer* r = find(tag);
  if (!r) return;
  if (r->config.contract == Contract::kUIKit && phase == Phase::kDown)
    std::erase_if(r->ignored_inputs, [&](int id) {
      return std::none_of(event.touches.begin(), event.touches.end(), [&](const Touch& touch) { return touch.id == id; }) ||
          (event.changed_touches.empty() ? event.changed.id == id :
           std::any_of(event.changed_touches.begin(), event.changed_touches.end(), [&](const Touch& touch) { return touch.id == id; }));
    });
  if (r->config.contract == Contract::kUIKit && r->anchored && phase == Phase::kDown)
    for (const Touch& touch : event.touches)
      if (touch.id != r->touch_a && touch.id != r->touch_b && !has(r->ignored_inputs, touch.id))
        r->ignored_inputs.push_back(touch.id);
  const bool capped = (r->config.kind == Kind::kPan && r->pan_active) ||
      (r->config.kind == Kind::kLongPress && r->press_active);
  if (r->config.contract == Contract::kUIKit && capped && phase == Phase::kDown) {
    double count = r->inputs.size();
    for (const Touch& touch : event.touches) {
      if (has(r->inputs, touch.id) || has(r->ignored_inputs, touch.id)) continue;
      const double limit = r->config.kind == Kind::kPan ? pick(r->config.max_pointers, UINT32_MAX) : pick(r->config.pointers, 1);
      if (count < limit) ++count;
      else r->ignored_inputs.push_back(touch.id);
    }
  }
  if (r->config.contract == Contract::kUIKit && !r->ignored_inputs.empty())
    if (const auto* pointers = arbitration_.tracked_pointers(tag)) track(tag, *pointers);
  if (r->ignored_inputs.empty()) dispatch(*r, phase, event);
  else {
    PointerEvent input = event;
    if (filter_input(*r, phase, input)) dispatch(*r, phase, input);
  }
}

void Arena::dispatch(Recognizer& r, Phase phase, const PointerEvent& input) {
  if (r.config.contract == Contract::kUIKit) {
    if (!target_actions(r)) r.state = arbitration_.visible(r.tag, kPossible);
    if (terminal(r.state)) return;
    r.record(input);
    if (r.config.kind == Kind::kPan) return uikit_pan(r, phase, input);
    if (r.config.kind == Kind::kTap || r.config.kind == Kind::kLongPress) return uikit_timed(r, phase, input);
    if (phase == Phase::kCancel) {
      if (r.anchored && std::any_of(input.touches.begin(), input.touches.end(), [&](const Touch& t) {
            return t.id == r.touch_a;
          }) && std::any_of(input.touches.begin(), input.touches.end(), [&](const Touch& t) {
            return t.id == r.touch_b;
          })) return;
      transition(r, r.state == kPossible ? kFailed : kCancelled, r.last_pointers, input.x, input.y, kUnset);
      return;
    }
  }
  if (phase == Phase::kCancel) {
    // a UIControl's TouchCancel reports the pointer outside
    if (!android_ && r.config.kind == Kind::kNativeView && r.config.ui_control) {
      ControlTracking::cancel(r.control, true);
    }
    if (r.state == kBegan || r.state == kActive) set_state(r.tag, kCancelled);
  } else if (r.config.kind == Kind::kTap) {
    if (phase == Phase::kDown) tap_down(r, input);
    else if (phase == Phase::kMove) tap_move(r, input);
    else tap_up(r, input);
  } else if (r.config.kind == Kind::kLongPress) {
    if (phase == Phase::kDown) long_press_down(r, input);
    else if (phase == Phase::kMove) long_press_move(r, input);
    else long_press_up(r, input);
  } else if (r.config.kind == Kind::kPan) {
    if (phase == Phase::kDown) pan_down(r, input);
    else if (phase == Phase::kMove) pan_move(r, input);
    else pan_up(r, input);
  } else if (r.config.kind == Kind::kFling) {
    if constexpr (PEACH_GESTURE_KINDS >= 6) {
      if (phase == Phase::kDown) fling_down(r, input);
      else if (phase == Phase::kMove) fling_move(r, input);
      else fling_up(r, input);
    }
  } else if (r.config.kind == Kind::kManual) {
    if constexpr (PEACH_GESTURE_KINDS >= 7) manual(r, phase, input);
  } else if (r.config.kind == Kind::kHover) {
    if constexpr (PEACH_GESTURE_KINDS >= 8) hover(r, phase, input);
  } else if (r.config.kind == Kind::kNativeView) {
    if constexpr (PEACH_GESTURE_KINDS >= 9) native_view(r, phase, input);
  } else {
    two_touch(r, input, phase);
  }
}

// a manual recognizer begins on a touch inside its view and otherwise moves
// only as the app sets its state
void Arena::manual(Recognizer& r, Phase phase, const PointerEvent& event) {
  if (!r.config.enabled) return;
  if (phase == Phase::kDown) {
    if (!contains(r, event)) return;
    r.record(event);
    if (r.state == kPossible) transition(r, kBegan, r.last_pointers, event.x, event.y, kUnset, -1, nullptr, true);
    return;
  }
  if (phase == Phase::kMove && fail_or_cancel_outside(r, event)) return;
  r.record(event);
}

void Arena::pointer(const std::vector<int>& path, Phase phase, const PointerEvent& source, bool scroll_claimed,
                    const std::vector<PointerTarget>& targets) {
  // keep the last painted pose on pointer takeover instead of advancing the wheel ease on input
  if (phase == Phase::kDown) end_wheel(true, source.time, false);
  advance(source.time, false);
  const auto present = [](const std::vector<Touch>& touches, int id) {
    return std::any_of(touches.begin(), touches.end(), [id](const Touch& t) { return t.id == id; });
  };
  // each recognizer sees only the pointers it tracks
  struct Input {
    Recognizer* r;
    PointerEvent event;
    int at_start;
    bool scroll_claimed;
  };
  std::vector<Input> inputs;
  std::vector<int> ordered = path;
  pointer_order(ordered);
  for (const int tag : ordered) {
    Recognizer* r = find(tag);
    if (!r) continue;
    auto& members = r->inputs;
    std::erase_if(members, [&](int id) { return !present(source.touches, id) && !present(source.changed_touches, id); });
    if (phase == Phase::kDown)
      for (const Touch& t : source.changed_touches)
        if (!has(members, t.id) &&
            (targets.empty() || std::any_of(targets.begin(), targets.end(), [&](const PointerTarget& target) {
              return target.pointer == t.id && has(target.recognizers, tag);
            }))) members.push_back(t.id);
    PointerEvent input = source;
    input.touches.clear();
    input.changed_touches.clear();
    for (const Touch& t : source.touches)
      if (has(members, t.id)) input.touches.push_back(t);
    for (const Touch& t : source.changed_touches)
      if (has(members, t.id)) input.changed_touches.push_back(t);
    if (phase == Phase::kUp || phase == Phase::kCancel)
      std::erase_if(members, [&](int id) { return present(source.changed_touches, id); });
    if (input.changed_touches.empty() || !filter_input(*r, phase, input)) continue;
    if (target_actions(*r)) input.touches = source.touches;
    if (input.touches.size() != source.touches.size() || input.changed_touches.size() != source.changed_touches.size()) {
      Touch changed = input.changed_touches.front();
      for (const Touch& t : input.changed_touches)
        if (t.id == source.changed.id) changed = t;
      input.changed = changed;
      input.x = changed.x;
      input.y = changed.y;
    }
    if (phase == Phase::kDown || phase == Phase::kMove) track(r->tag, input.touches);
    const bool claimed = targets.empty() ? scroll_claimed :
        std::any_of(targets.begin(), targets.end(), [&](const PointerTarget& target) {
          return target.scroll_claimed && present(input.changed_touches, target.pointer);
        });
    inputs.push_back({r, std::move(input), kPossible, claimed});
  }
  if (phase == Phase::kDown) {
    for (Input& item : inputs) {
      auto& r = *item.r;
      if (terminal(r.state)) {
        const bool timed = r.config.contract == Contract::kUIKit &&
            (r.config.kind == Kind::kTap || r.config.kind == Kind::kLongPress);
        if (!timed || item.event.touches.size() == item.event.changed_touches.size()) {
          r.state = kPossible;
          if (timed) {
            arbitration_.reset_uikit_stream(r.tag);
            r.cleanup_consumed = r.tap_origin_set = r.preliminary_done = r.press_active = false;
            r.tap_arrived = 0;
            r.tap_contacts.clear();
          }
        }
      }
      item.at_start = r.state;
    }
  }
  for (Input& item : inputs) {
    Recognizer* r = item.r;
    const PointerEvent& input = item.event;
    // a race lost during this same down is never handed the pointer
    if (phase == Phase::kDown && item.at_start == kPossible && r->state == kCancelled) continue;
    const bool lift = phase == Phase::kUp || phase == Phase::kCancel;
    // a stream is keyed by the recognizer's first tracked touch; a lift that
    // leaves none matches any stream of the recognizer
    auto& cancelled_streams = r->scroll_cancelled;
    const bool keyed = !input.touches.empty();
    const int first = keyed ? input.touches.front().id : 0;
    if (keyed && phase == Phase::kDown) std::erase(cancelled_streams, first);
    auto cancelled = keyed ? std::find(cancelled_streams.begin(), cancelled_streams.end(), first)
                     : lift ? std::min_element(cancelled_streams.begin(), cancelled_streams.end())
                            : cancelled_streams.end();
    if (cancelled != cancelled_streams.end()) {
      if (lift) cancelled_streams.erase(cancelled);
      continue;
    }
    dispatch(*r, phase, input);
    const bool touch_observer = r->config.kind == Kind::kTap || r->config.kind == Kind::kLongPress;
    if (item.scroll_claimed && phase != Phase::kDown && touch_observer &&
        (r->state == kPossible || r->state == kBegan || r->state == kActive)) {
      if (keyed && !has(cancelled_streams, first)) cancelled_streams.push_back(first);
      cleanup(*r);
      const int pointers = r->last_pointers;
      transition(*r, kCancelled, pointers, r->last_x, r->last_y, kUnset);
    }
  }
  if (phase == Phase::kUp) {
    for (const Input& item : inputs) track(item.r->tag, item.event.touches);
  } else if (phase == Phase::kCancel) {
    const std::vector<Touch> no_touches;
    for (const Input& item : inputs) track(item.r->tag, no_touches);
  }
}

void Arena::advance(double now, bool advance_wheel) {
  for (;;) {
    Recognizer* due = nullptr;
    int timer = 0;
    for (Recognizer* r : armed_timers_) {
      for (unsigned timers = r->timers; timers; timers &= timers - 1) {
        const int t = std::countr_zero(timers);
        if (t == kWheelEnd && !advance_wheel) continue;
        if (r->deadline[t] > now) continue;
        if (!due || r->deadline[t] < due->deadline[timer] ||
            (r->deadline[t] == due->deadline[timer] && r->sequence[t] < due->sequence[timer])) {
          due = r;
          timer = t;
        }
      }
    }
    if (!due) break;
    now_ = due->deadline[timer];
    clear_timer(*due, timer);
    if (due->config.contract == Contract::kUIKit) uikit_timed_fire(*due, timer);
    else if (timer == kLongPress) long_press_fire(*due);
    else if (timer == kPanActivate) pan_fire(*due);
    else if (timer == kFlingFail) {
      if constexpr (PEACH_GESTURE_KINDS >= 6) fling_fire(*due);
    } else if (timer == kWheelEnd) {
      wheel_fire(*due);
    } else {
      tap_fire(*due, timer);
    }
    cancel_controls();
  }
  // an input event timestamp can trail the last rAF sample; never rewind an in-flight wheel ease
  const double wheel_now = std::max(now_, now);
  now_ = now;
  if (advance_wheel) tick_wheel(wheel_now);
}

bool Arena::uikit_tap(Recognizer& r, Phase phase, const PointerEvent& event) {
  const double required = pick(r.config.kind == Kind::kTap ? r.config.min_pointers : r.config.pointers, 1);
  const int count = static_cast<int>(event.touches.size());
  const auto fail = [&] {
    cleanup(r);
    transition(r, kFailed, count, event.x, event.y, kUnset);
    return false;
  };
  if (phase == Phase::kDown) {
    if (count > required) return fail();
    if (r.max_pointers == 0) {
      schedule(r, kTapDuration, now_ + pick(r.config.max_duration_ms, 1500));
      clear_timer(r, kTapDelay);
      if (required > 1) schedule(r, kTapJoin, now_ + 750);
    }
    r.start_t = now_;
    r.max_pointers = count;
    r.tap_arrived += static_cast<int>(event.changed_touches.empty() ? 1 : event.changed_touches.size());
    if (count == required) {
      r.tap_contacts = event.touches;
      double x, y;
      centroid(event, x, y);
      if (r.tap_origin_set && std::hypot(x - r.start_x, y - r.start_y) > pick(r.config.max_dist, 45)) return fail();
      if (!r.tap_origin_set) { r.start_x = x; r.start_y = y; r.tap_origin_set = true; }
      clear_timer(r, kTapJoin);
    }
    return false;
  }
  bool moved = false;
  for (Touch& contact : r.tap_contacts) {
    const auto found = std::find_if(event.changed_touches.begin(), event.changed_touches.end(),
                                    [&](const Touch& touch) { return touch.id == contact.id; });
    if (found == event.changed_touches.end()) continue;
    moved |= contact.x != found->x || contact.y != found->y;
    contact = *found;
  }
  if (phase == Phase::kMove && moved && !r.tap_contacts.empty()) {
    double x = 0, y = 0;
    for (const Touch& contact : r.tap_contacts) { x += contact.x; y += contact.y; }
    x /= r.tap_contacts.size();
    y /= r.tap_contacts.size();
    if (std::hypot(x - r.start_x, y - r.start_y) > pick(r.config.max_dist, 45)) return fail();
  }
  if (phase != Phase::kUp) return false;
  if (r.max_pointers != required) return fail();
  if (count > 0 || now_ <= r.start_t) return false;
  ++r.tap_count;
  clear_timer(r, kTapDuration);
  clear_timer(r, kTapJoin);
  r.max_pointers = r.tap_arrived = 0;
  if (r.tap_count == pick(r.config.taps, r.config.kind == Kind::kTap ? 1 : 0)) {
    clear_timer(r, kTapDelay);
    return true;
  }
  schedule(r, kTapDelay, now_ + pick(r.config.max_delay_ms, 350));
  return false;
}

void Arena::uikit_timed(Recognizer& r, Phase phase, const PointerEvent& event) {
  if (!r.config.enabled) return;
  const bool tap = r.config.kind == Kind::kTap;
  const bool active = r.state == kBegan || r.state == kActive;
  const int count = static_cast<int>(event.touches.size());
  r.inputs.clear();
  for (const Touch& touch : event.touches) r.inputs.push_back(touch.id);
  r.current_pointers = count;
  if (phase == Phase::kCancel) {
    cleanup(r);
    transition(r, active ? kCancelled : kFailed, count, event.x, event.y, kUnset);
    return;
  }
  if (tap || (!r.preliminary_done && pick(r.config.taps, 0) > 0)) {
    if (!uikit_tap(r, phase, event)) return;
    if (tap) transition(r, kEnded, count, r.start_x, r.start_y, kUnset);
    else {
      r.preliminary_done = true;
      r.tap_count = 0;
      r.tap_contacts.clear();
      schedule(r, kTapDelay, now_ + pick(r.config.max_delay_ms, 350));
    }
    return;
  }
  if (phase == Phase::kUp) {
    cleanup(r);
    transition(r, r.press_active ? kEnded : kFailed, count, event.x, event.y, kUnset);
    return;
  }
  double x, y;
  centroid(event, x, y);
  r.last_x = x;
  r.last_y = y;
  const double required = pick(r.config.pointers, 1);
  if (phase == Phase::kDown) {
    clear_timer(r, kTapDelay);
    if (count > required) {
      cleanup(r);
      transition(r, kFailed, count, x, y, kUnset);
    } else if (count == required) {
      r.press_x = x;
      r.press_y = y;
      r.press_start = now_;
      const double duration = pick(r.config.min_duration_ms, 500);
      if (duration > 0) schedule(r, kLongPress, now_ + duration);
      else { r.press_active = true; transition(r, kBegan, count, x, y, kUnset); }
    }
    return;
  }
  if (r.press_active) transition(r, r.state == kPossible ? kBegan : kActive, count, x, y, kUnset);
  else if (count == required && pick(r.config.long_press_max_dist, 10) >= 0 &&
           std::hypot(x - r.press_x, y - r.press_y) > pick(r.config.long_press_max_dist, 10)) {
    cleanup(r);
    transition(r, kFailed, count, x, y, kUnset);
  }
}

void Arena::uikit_timed_fire(Recognizer& r, int timer) {
  r.state = visible(r.tag);
  if (terminal(r.state) || !r.config.enabled) { cleanup(r); return; }
  if (timer == kTapJoin && r.tap_arrived >= pick(r.config.kind == Kind::kTap ? r.config.min_pointers : r.config.pointers, 1)) return;
  if (timer == kLongPress && r.state == kPossible && r.current_pointers == pick(r.config.pointers, 1)) {
    r.press_active = true;
    transition(r, kBegan, r.current_pointers, r.last_x, r.last_y, kUnset);
  } else {
    cleanup(r);
    transition(r, kFailed, r.current_pointers, r.last_x, r.last_y, kUnset);
  }
}

// TapGestureHandler: one BEGAN across a multi-tap sequence, failed by the
// max duration while held and by the max delay between taps
void Arena::tap_down(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled || !contains(r, event)) return;
  const double now = now_;
  if (r.tap_count > 0 && r.last_up > 0 && now - r.last_up > pick(r.config.max_delay_ms, 200)) {
    // the max delay is already due: fail as it would have, then start fresh
    r.cleanup_consumed = false;
    cleanup(r);
    transition(r, kFailed, 0, event.x, event.y, kUnset);
  }
  clear_timer(r, kTapDelay);
  r.record(event);
  const int pointers = event.touches.empty() ? 1 : static_cast<int>(event.touches.size());
  r.max_pointers = std::max(r.max_pointers, pointers);
  r.last_pointer_count = pointers;
  const double max_duration = pick(r.config.max_duration_ms, kTapMaxDurationMs);
  if (r.state == kBegan) {
    if (r.awaiting_next_tap) {
      r.awaiting_next_tap = false;
      r.start_x = event.x;
      r.start_y = event.y;
      r.start_t = now;
      schedule(r, kTapDuration, now + max_duration);
    } else if (!android_) {
      // ios reschedules the max duration for every finger; android only at
      // the first down
      r.start_t = now;
      schedule(r, kTapDuration, now + max_duration);
    }
    return;
  }
  r.start_x = event.x;
  r.start_y = event.y;
  r.start_t = now;
  // the duration timer is armed before the began event publishes
  schedule(r, kTapDuration, now + max_duration);
  transition(r, kBegan, pointers, event.x, event.y, kUnset);
}

void Arena::tap_move(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled) return;
  r.record(event);
  const int pointers = event.touches.empty() ? 1 : static_cast<int>(event.touches.size());
  r.max_pointers = std::max(r.max_pointers, pointers);
  r.last_pointer_count = pointers;
  if (fail_or_cancel_outside(r, event)) {
    r.cleanup_consumed = false;
    cleanup(r);
    return;
  }
  if (r.state != kBegan) return;
  const double dx = event.x - r.start_x, dy = event.y - r.start_y;
  const double slop = r.config.fails_past_touch_slop ? touchSlop(android_) : kInfinity;
  if (std::hypot(dx, dy) > std::min(slop, pick(r.config.max_dist, kInfinity)) || std::fabs(dx) > pick(r.config.max_delta_x, kInfinity) ||
      std::fabs(dy) > pick(r.config.max_delta_y, kInfinity) || now_ - r.start_t > pick(r.config.max_duration_ms, kTapMaxDurationMs)) {
    r.cleanup_consumed = false;
    cleanup(r);
    transition(r, kFailed, 1, event.x, event.y, kUnset);
  }
}

void Arena::tap_up(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled) return;
  r.record(event);
  if (r.state != kBegan || !event.touches.empty()) return;
  const double dx = event.x - r.start_x, dy = event.y - r.start_y;
  if (now_ - r.start_t > pick(r.config.max_duration_ms, kTapMaxDurationMs) || std::hypot(dx, dy) > pick(r.config.max_dist, kInfinity) ||
      std::fabs(dx) > pick(r.config.max_delta_x, kInfinity) || std::fabs(dy) > pick(r.config.max_delta_y, kInfinity) ||
      r.max_pointers < pick(r.config.min_pointers, 1)) {
    r.cleanup_consumed = false;
    cleanup(r);
    transition(r, kFailed, 0, event.x, event.y, kUnset);
    return;
  }
  r.tap_count += 1;
  r.max_pointers = 0;
  if (r.tap_count < pick(r.config.taps, 1)) {
    r.awaiting_next_tap = true;
    r.last_up = now_;
    clear_timer(r, kTapDelay);
    clear_timer(r, kTapDuration);
    r.delay_abs_x = event.x;
    r.delay_abs_y = event.y;
    schedule(r, kTapDelay, now_ + pick(r.config.max_delay_ms, 200));
    return;
  }
  r.cleanup_consumed = false;
  cleanup(r);
  // ios replays the pointers cached at the last down or move; android
  // reports one at the lift
  const int pointers = android_ ? 1 : r.last_pointer_count;
  transition(r, kActive, pointers, event.x, event.y, kUnset);
  transition(r, kEnded, pointers, event.x, event.y, kUnset, kActive);
  r.tap_count = 0;
}

void Arena::tap_fire(Recognizer& r, int timer) {
  if (timer == kTapDuration) {
    if (r.state != kBegan) return;
    r.cleanup_consumed = false;
    cleanup(r);
    transition(r, kFailed, 1, r.last_x, r.last_y, kUnset);
    return;
  }
  if (r.tap_count == 0) return;
  r.cleanup_consumed = false;
  cleanup(r);
  transition(r, kFailed, 0, r.delay_abs_x, r.delay_abs_y, kUnset);
}

// LongPressGestureHandler: active after the minimum duration within the
// maximum distance, failed by an early lift or travel, cancelled by travel
// once active
void Arena::long_press_down(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled || !contains(r, event)) return;
  double x, y;
  centroid(event, x, y);
  r.record(event);
  r.current_pointers = event.touches.empty() ? 1 : static_cast<int>(event.touches.size());
  const int required = std::max(1, static_cast<int>(std::trunc(pick(r.config.pointers, 1))));
  const auto duration = [&] { return r.press_start == 0 ? 0.0 : std::max(0.0, std::floor(now_ - r.press_start)); };
  if (r.state != kBegan && r.state != kActive) transition(r, kBegan, r.current_pointers, x, y, 0);
  if (r.current_pointers > required) {
    clear_timer(r, kLongPress);
    transition(r, kFailed, r.current_pointers, x, y, duration());
    return;
  }
  if (r.state == kBegan && r.current_pointers == required) {
    r.press_x = x;
    r.press_y = y;
    r.press_start = now_;
    const double min_duration = pick(r.config.min_duration_ms, 500);
    if (min_duration > 0) schedule(r, kLongPress, now_ + min_duration);
    else transition(r, kActive, r.current_pointers, x, y, 0);
  }
}

void Arena::long_press_move(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled) return;
  double x, y;
  centroid(event, x, y);
  r.current_pointers = event.touches.empty() ? 1 : static_cast<int>(event.touches.size());
  r.record(event);
  if (fail_or_cancel_outside(r, event)) {
    clear_timer(r, kLongPress);
    return;
  }
  if (std::hypot(x - r.press_x, y - r.press_y) <= pick(r.config.long_press_max_dist, 10)) return;
  const double duration = r.press_start == 0 ? 0.0 : std::max(0.0, std::floor(now_ - r.press_start));
  if (r.state == kActive) {
    clear_timer(r, kLongPress);
    transition(r, kCancelled, r.current_pointers, x, y, duration);
  } else if (r.state == kBegan) {
    clear_timer(r, kLongPress);
    transition(r, kFailed, r.current_pointers, x, y, duration);
  }
}

void Arena::long_press_up(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled) return;
  double x, y;
  centroid(event, x, y);
  r.current_pointers = static_cast<int>(event.touches.size());
  r.record(event);
  const int required = std::max(1, static_cast<int>(std::trunc(pick(r.config.pointers, 1))));
  const auto duration = [&] { return r.press_start == 0 ? 0.0 : std::max(0.0, std::floor(now_ - r.press_start)); };
  if (r.current_pointers > 0) {
    if (r.state == kBegan && r.current_pointers < required) {
      clear_timer(r, kLongPress);
      transition(r, kFailed, r.current_pointers, x, y, duration());
    } else {
      r.press_x = x;
      r.press_y = y;
    }
    return;
  }
  clear_timer(r, kLongPress);
  const double max_dist = pick(r.config.long_press_max_dist, 10);
  if (r.state == kBegan && duration() >= pick(r.config.min_duration_ms, 500) &&
      std::hypot(x - r.press_x, y - r.press_y) <= max_dist)
    transition(r, kActive, required, x, y, duration());
  // ios still counts the lifting touch at ended; android reports one
  if (r.state == kActive) transition(r, kEnded, 1, x, y, duration());
  else if (r.state == kBegan) transition(r, kFailed, 0, x, y, duration());
}

void Arena::long_press_fire(Recognizer& r) {
  if (r.state != kBegan || !r.config.enabled) return;
  const double duration = r.press_start == 0 ? 0.0 : std::max(0.0, std::floor(now_ - r.press_start));
  transition(r, kActive, r.current_pointers, r.press_x, r.press_y, duration);
}

// PanGestureHandler: BEGAN at the down, ACTIVE once its activation criteria
// or uikit's hysteresis pass, an update per move while active, then ENDED at
// the lift, or FAILED when it never activated
namespace {
constexpr size_t kPanHistory = 20;
constexpr double kPanHorizonMs = 300, kPanStoppedMs = 40;
constexpr size_t kPanMinSamples = 3;
// UIPanGestureRecognizer.velocityInView blends the newest raw sample with the
// previous one
constexpr double kUiKitNewestWeight = 0.19999999999999996, kUiKitPreviousWeight = 0.8;
constexpr double kUiKitMinSampleMs = 1, kUiKitPreviousMinMs = 1000.0 / (1 << 23);

bool crosses(double value, const double (&range)[2]) {
  return (std::isfinite(range[0]) && value < range[0]) || (std::isfinite(range[1]) && value > range[1]);
}

// android's VelocityTracker: a second degree least squares fit over the
// samples within the horizon, reduced to first degree when its endpoint
// overshoots a monotonic history
bool solve_velocity(const std::vector<double>& times, const std::vector<double>& positions, double& out) {
  const size_t n = times.size();
  if (n < kPanMinSamples) return false;
  double s1 = 0, s2 = 0, s3 = 0, s4 = 0, p0 = 0, p1 = 0, p2 = 0;
  const double s0 = static_cast<double>(n);
  for (size_t i = 0; i < n; ++i) {
    const double t = times[i], t2 = t * t, p = positions[i];
    s1 += t;
    s2 += t2;
    s3 += t2 * t;
    s4 += t2 * t2;
    p0 += p;
    p1 += p * t;
    p2 += p * t2;
  }
  const double det = s0 * (s2 * s4 - s3 * s3) - s1 * (s1 * s4 - s3 * s2) + s2 * (s1 * s3 - s2 * s2);
  if (std::fabs(det) < 1e-10) return false;
  const double quadratic = (s0 * (p1 * s4 - s3 * p2) - p0 * (s1 * s4 - s3 * s2) + s2 * (s1 * p2 - p1 * s2)) / det;
  double direction = 0;
  bool monotonic = true;
  for (size_t i = 1; i < n; ++i) {
    const double delta = positions[i - 1] - positions[i];
    if (delta == 0) continue;
    const double sign = delta > 0 ? 1 : -1;
    if (direction == 0) direction = sign;
    else if (sign != direction) {
      monotonic = false;
      break;
    }
  }
  if (!monotonic || direction == 0 || quadratic == 0 || (quadratic > 0 ? 1 : -1) == direction) {
    out = quadratic;
    return true;
  }
  const double linear = s0 * s2 - s1 * s1;
  out = std::fabs(linear) < 1e-10 ? 0 : (s0 * p1 - s1 * p0) / linear;
  return true;
}
}  // namespace

struct Arena::PanSample {
  double x, y, dx, dy;
  int count;
};

namespace {
// uikit tracks the centroid of every touch; android the latest pointer unless
// avgTouches asks for the centroid
void pan_position(bool android, const Config& config, const PointerEvent& event, double& x, double& y) {
  if (event.touches.empty() || !android || config.avg_touches) return centroid(event, x, y);
  x = event.touches.back().x;
  y = event.touches.back().y;
}

double sample_time(const PointerEvent& event, double now) { return std::isfinite(event.timestamp) ? event.timestamp : now; }
}  // namespace

Arena::PanSample Arena::pan_sample(Recognizer& r, const PointerEvent& event, bool velocity) {
  const double t = sample_time(event, now_);
  PanSample c{0, 0, 0, 0, event.touches.empty() ? 1 : static_cast<int>(event.touches.size())};
  pan_position(android_, r.config, event, c.x, c.y);
  // a touch joining or lifting moves the centroid: the anchor moves with it
  // so the translation stays continuous. uikit shifts its samples too and
  // keeps their clock; android restarts its tracker
  const bool changed = c.count != r.pan_count;
  if (changed) {
    const double shift_x = c.x - r.pan_x, shift_y = c.y - r.pan_y;
    r.pan_start_x += shift_x;
    r.pan_start_y += shift_y;
    if (r.config.contract == Contract::kUIKit) { r.start_x += shift_x; r.start_y += shift_y; }
    r.pan_count = c.count;
    if (android_) {
      r.samples = {{c.x, c.y, t}};
      r.velocity_x = r.velocity_y = 0;
    } else {
      for (auto& s : r.samples) {
        s.x += shift_x;
        s.y += shift_y;
      }
    }
  }
  c.dx = c.x - r.pan_start_x;
  c.dy = c.y - r.pan_start_y;
  if (!changed && velocity) pan_velocity(r, c.x, c.y, t);
  r.pan_x = c.x;
  r.pan_y = c.y;
  r.pan_t = t;
  return c;
}

void Arena::pan_velocity(Recognizer& r, double x, double y, double t) {
  // a sample under a millisecond after the last carries no velocity on
  // android; uikit takes any later one and converts a sub-millisecond
  // interval to zero
  if (!r.samples.empty() && (android_ ? t - r.samples.back().t < 1 : t <= r.samples.back().t)) return;
  if (r.samples.empty() || r.samples.back().x != x || r.samples.back().y != y || r.samples.back().t != t) {
    r.samples.push_back({x, y, t});
    if (r.samples.size() > kPanHistory) r.samples.erase(r.samples.begin());
  }
  const auto& s = r.samples;
  r.velocity_x = r.velocity_y = 0;
  if (android_) {
    std::vector<double> times, xs, ys;
    const auto& newest = s.back();
    const Recognizer::Sample* previous = &newest;
    for (size_t i = s.size(); i-- > 0;) {
      if (newest.t - s[i].t > kPanHorizonMs || std::fabs(s[i].t - previous->t) > kPanStoppedMs) break;
      times.push_back(s[i].t - newest.t);
      xs.push_back(s[i].x);
      ys.push_back(s[i].y);
      previous = &s[i];
    }
    double vx, vy;
    if (solve_velocity(times, xs, vx) && solve_velocity(times, ys, vy)) {
      r.velocity_x = std::isfinite(vx) ? vx * 1000 : 0;
      r.velocity_y = std::isfinite(vy) ? vy * 1000 : 0;
    }
    return;
  }
  const size_t last = s.size() - 1;
  if (last < 1) return;
  const auto raw = [&](size_t from, size_t to, double& vx, double& vy) {
    const double dt = s[to].t - s[from].t;
    vx = dt < kUiKitMinSampleMs ? 0 : (s[to].x - s[from].x) / dt * 1000;
    vy = dt < kUiKitMinSampleMs ? 0 : (s[to].y - s[from].y) / dt * 1000;
  };
  raw(last - 1, last, r.velocity_x, r.velocity_y);
  if (last < 2 || s[last - 1].t - s[last - 2].t <= kUiKitPreviousMinMs) return;
  double px, py;
  raw(last - 2, last - 1, px, py);
  r.velocity_x = kUiKitNewestWeight * r.velocity_x + kUiKitPreviousWeight * px;
  r.velocity_y = kUiKitNewestWeight * r.velocity_y + kUiKitPreviousWeight * py;
}

// RNPanHandler.m updateHasCustomActivationCriteria; PanGestureHandler.kt also
// counts the fail offsets
bool Arena::pan_custom_criteria(const Recognizer& r) const {
  const Config& c = r.config;
  const auto set = [](double value) { return std::isfinite(value); };
  return set(c.min_dist) || set(c.min_velocity) || set(c.min_velocity_x) || set(c.min_velocity_y) ||
         set(c.active_offset_x[0]) || set(c.active_offset_x[1]) || set(c.active_offset_y[0]) ||
         set(c.active_offset_y[1]) ||
         (android_ && (set(c.fail_offset_x[0]) || set(c.fail_offset_x[1]) || set(c.fail_offset_y[0]) ||
                       set(c.fail_offset_y[1])));
}

bool Arena::pan_should_activate(const Recognizer& r, double dx, double dy) const {
  const Config& c = r.config;
  // both platforms drop the default distance once another criterion is set
  const double min_dist = pick(c.min_dist, pan_custom_criteria(r) ? kInfinity : 10);
  return crosses(dx, c.active_offset_x) || crosses(dy, c.active_offset_y) || std::hypot(dx, dy) >= min_dist ||
         std::fabs(r.velocity_x) >= std::fabs(pick(c.min_velocity_x, kInfinity)) ||
         std::fabs(r.velocity_y) >= std::fabs(pick(c.min_velocity_y, kInfinity)) ||
         std::hypot(r.velocity_x, r.velocity_y) >= std::fabs(pick(c.min_velocity, kInfinity));
}

// a scroll container under the pan that consumes a drag along the drag's axis
// takes it, unless the pan's offsets declare the other axis
bool Arena::pan_yields(const Recognizer& r, double dx, double dy) const {
  if (!scroll_axes_ || r.config.simultaneous_with_scroll) return false;
  bool vertical = false, horizontal = false;
  scroll_axes_(r.tag, dx, dy, vertical, horizontal);
  const Config& c = r.config;
  const bool y_offset = std::isfinite(c.active_offset_y[0]) || std::isfinite(c.active_offset_y[1]);
  const bool x_offset = std::isfinite(c.active_offset_x[0]) || std::isfinite(c.active_offset_x[1]);
  const bool declared_vertical = y_offset && !x_offset, declared_horizontal = x_offset && !y_offset;
  const bool undeclared = x_offset == y_offset;
  return (vertical && std::fabs(dy) > std::fabs(dx) && (declared_vertical || undeclared)) ||
         (horizontal && std::fabs(dx) > std::fabs(dy) && (declared_horizontal || undeclared));
}

// the pan hears each state it enters, its own transitions and an arbitration
// cancel alike
void Arena::pan_state(Recognizer& r, int state) {
  if (state == kActive) r.pan_active = true;
  else if (terminal(state)) r.pan_active = false;
  if (state != kBegan) r.past_hysteresis = false;
}

// an update reaches observers only while arbitration neither suppresses nor
// holds the recognizer
void Arena::emit_update(const Event& event) {
  const Recognizer* r = find(event.recognizer);
  if (!r || !arbitration_.should_emit_update(r->tag)) return;
  emit_visible(event);
}

void Arena::emit_wheel(Recognizer& r, int state, int old_state, double vx, double vy, bool update) {
  Event e;
  e.recognizer = r.tag;
  e.state = state;
  e.old_state = old_state;
  e.pointers = 2;
  e.x = e.focal_x = r.wheel_x;
  e.y = e.focal_y = r.wheel_y;
  e.absolute_x = r.wheel_abs_x;
  e.absolute_y = r.wheel_abs_y;
  e.duration = std::max(0.0, now_ - r.wheel_start_t);
  e.pointer_inside = r.wheel_inside;
  e.source = Source::kWheel;
  if (r.config.kind == Kind::kPan) {
    e.translation_x = r.wheel_cur_x;
    e.translation_y = r.wheel_cur_y;
    e.velocity_x = vx;
    e.velocity_y = vy;
    e.scale = 1.0;
    e.motion = true;
  } else {
    e.scale = r.wheel_cur_scale;
    e.rotation = r.wheel_rot;
  }
  if (update) emit_update(e);
  else {
    r.state = state;
    emit_state(e);
  }
}

void Arena::finish_wheel(int& active_tag, bool success, double now, bool snap_to_target) {
  if (!active_tag) return;
  const int tag = active_tag;
  active_tag = 0;
  if (tag == wheel_pinch_tag_) wheel_pinch_tag_ = 0;
  Recognizer* r = find(tag);
  if (!r || !r->wheel_active) return;
  now_ = now;
  clear_timer(*r, kWheelEnd);
  r->wheel_active = false;
  if (snap_to_target) {
    const bool snapped =
        r->wheel_cur_x != r->wheel_target_x ||
        r->wheel_cur_y != r->wheel_target_y ||
        r->wheel_cur_scale != r->wheel_target_scale;
    r->wheel_cur_x = r->wheel_target_x;
    r->wheel_cur_y = r->wheel_target_y;
    r->wheel_cur_scale = r->wheel_target_scale;
    r->wheel_from_log_scale = r->wheel_target_log_scale = 0.0;
    r->wheel_ease_ms = 0.0;
    if (success && snapped) emit_wheel(*r, kActive, kActive, 0, 0, true);
  } else {
    r->wheel_target_x = r->wheel_cur_x;
    r->wheel_target_y = r->wheel_cur_y;
    r->wheel_target_scale = r->wheel_cur_scale;
    r->wheel_from_log_scale = r->wheel_target_log_scale = 0.0;
    r->wheel_ease_ms = 0.0;
  }
  emit_wheel(*r, success ? kEnded : kCancelled, kActive, 0, 0, false);
  r->state = kPossible;
}

void Arena::wheel_fire(Recognizer& r) {
  if (r.tag == wheel_pan_tag_) finish_wheel(wheel_pan_tag_, true, now_);
  else if (r.tag == wheel_pinch_tag_) {
    wheel_safari_ = false;
    finish_wheel(wheel_pinch_tag_, true, now_);
  }
}

void Arena::end_wheel(bool success, double now, bool snap_to_target) {
  finish_wheel(wheel_pan_tag_, success, now, snap_to_target);
  wheel_safari_ = false;
  finish_wheel(wheel_pinch_tag_, success, now, snap_to_target);
}

void Arena::tick_wheel(double now) {
  for (const int tag : {wheel_pan_tag_, wheel_pinch_tag_}) {
    if (!tag || (tag == wheel_pinch_tag_ && wheel_safari_)) continue;
    Recognizer* r = find(tag);
    if (!r || !r->wheel_active) continue;
    const double ease_ms = r->wheel_ease_ms > 0 ? r->wheel_ease_ms : r->config.wheel_smoothing_ms;
    if (ease_ms <= 0) continue;
    const double alpha = std::clamp((now - r->wheel_ease_start) / ease_ms, 0.0, 1.0);
    if (r->config.kind == Kind::kPan) {
      const double nx = r->wheel_from_x + (r->wheel_target_x - r->wheel_from_x) * alpha;
      const double ny = r->wheel_from_y + (r->wheel_target_y - r->wheel_from_y) * alpha;
      if (nx == r->wheel_cur_x && ny == r->wheel_cur_y) continue;
      const double dt = std::max(0.004, (now - r->wheel_last_t) / 1000.0);
      const double vx = (nx - r->wheel_cur_x) / dt;
      const double vy = (ny - r->wheel_cur_y) / dt;
      r->wheel_cur_x = nx;
      r->wheel_cur_y = ny;
      r->wheel_last_t = now;
      emit_wheel(*r, kActive, kActive, vx, vy, true);
    } else {
      const double inv = 1.0 - alpha;
      const double t = ease_ms > r->config.wheel_smoothing_ms ? 1.0 - inv * inv * inv : alpha;
      const double ns = alpha >= 1.0
          ? r->wheel_target_scale
          : wheel_exp(r->wheel_from_log_scale +
                      (r->wheel_target_log_scale - r->wheel_from_log_scale) * t);
      if (ns == r->wheel_cur_scale) continue;
      r->wheel_cur_scale = ns;
      emit_wheel(*r, kActive, kActive, 0, 0, true);
    }
  }
}

bool Arena::wants_wheel() const {
  if (wheel_pan_tag_ || wheel_pinch_tag_) return true;
  for (const Recognizer* r : order_)
    if (r->config.enabled && r->config.wheel) return true;
  return false;
}

bool Arena::wheel(const std::vector<int>& path, WheelPhase phase, const WheelEvent& event) {
  // only an in-flight ease has a sampled pose that late input must not rewind.
  const double ease_start = std::max(now_, event.time);
  now_ = event.time;
  if (phase == WheelPhase::kEnd || phase == WheelPhase::kCancel) {
    end_wheel(phase == WheelPhase::kEnd, event.time);
    return false;
  }
  const auto retarget = [&](Recognizer& r) {
    // advance the previous ease to the sample time before changing its destination.
    const double start = std::max(r.wheel_ease_start, ease_start);
    const double ease_ms = r.wheel_ease_ms > 0 ? r.wheel_ease_ms : r.config.wheel_smoothing_ms;
    const double alpha = ease_ms > 0
        ? std::min((start - r.wheel_ease_start) / ease_ms, 1.0)
        : 1.0;
    r.wheel_ease_start = start;
    return alpha;
  };
  auto locate_wheel = [&](Recognizer& r) {
    Located loc{};
    if (locate_(r.tag, event.x, event.y, loc)) {
      r.wheel_x = loc.x;
      r.wheel_y = loc.y;
      r.wheel_inside = loc.x >= 0 && loc.y >= 0 && loc.x <= loc.width && loc.y <= loc.height;
    } else {
      r.wheel_x = event.x;
      r.wheel_y = event.y;
      r.wheel_inside = true;
    }
    r.wheel_abs_x = event.x;
    r.wheel_abs_y = event.y;
  };
  auto find_kind = [&](Kind kind) -> Recognizer* {
    for (const int tag : path) {
      Recognizer* r = find(tag);
      if (r && r->config.enabled && r->config.kind == kind && r->config.wheel) return r;
    }
    return nullptr;
  };

  if (phase == WheelPhase::kPinchStart) {
    Recognizer* r = find_kind(Kind::kPinch);
    if (!r) return false;
    end_wheel(true, event.time);
    wheel_pinch_tag_ = r->tag;
    wheel_safari_ = true;
    r->wheel_active = true;
    r->wheel_start_t = r->wheel_last_t = event.time;
    r->wheel_start_scale = event.dx > 0 ? event.dx : 1.0;
    r->wheel_start_rot = event.dy;
    r->wheel_from_scale = r->wheel_target_scale = r->wheel_cur_scale = 1.0;
    r->wheel_from_log_scale = r->wheel_target_log_scale = 0.0;
    r->wheel_ease_ms = 0.0;
    r->wheel_rot = 0.0;
    locate_wheel(*r);
    emit_wheel(*r, kBegan, kPossible, 0, 0, false);
    emit_wheel(*r, kActive, kBegan, 0, 0, false);
    return true;
  }
  if (phase == WheelPhase::kPinchChange) {
    if (!wheel_safari_ || !wheel_pinch_tag_) return false;
    Recognizer* r = find(wheel_pinch_tag_);
    if (!r || !r->wheel_active) {
      wheel_safari_ = false;
      wheel_pinch_tag_ = 0;
      return false;
    }
    r->wheel_target_scale = r->wheel_cur_scale = (event.dx > 0 ? event.dx : 1.0) / r->wheel_start_scale;
    r->wheel_rot = (event.dy - r->wheel_start_rot) * (std::numbers::pi / 180.0);
    emit_wheel(*r, kActive, kActive, 0, 0, true);
    return true;
  }
  if (phase == WheelPhase::kPinchEnd) {
    if (!wheel_safari_ || !wheel_pinch_tag_) return false;
    wheel_safari_ = false;
    finish_wheel(wheel_pinch_tag_, true, event.time);
    return true;
  }

  // WheelPhase::kDelta
  if (event.zoom) {
    Recognizer* r = find_kind(Kind::kPinch);
    if (!r) return false;
    if (wheel_safari_ || event.dy == 0) return true;
    finish_wheel(wheel_pan_tag_, true, event.time);
    if (wheel_pinch_tag_ && wheel_pinch_tag_ != r->tag) finish_wheel(wheel_pinch_tag_, true, event.time);
    const double next_ease_ms = r->config.wheel_smoothing_ms > 0
        ? (std::abs(event.dy) >= kWheelDiscreteZoomDelta
               ? std::max(r->config.wheel_smoothing_ms, kWheelDiscreteZoomEaseMs)
               : r->config.wheel_smoothing_ms)
        : 0.0;
    if (!r->wheel_active) {
      // keep focal point anchored until this pinch ends so cursor drift mid-zoom never teleports cameras
      locate_wheel(*r);
      wheel_pinch_tag_ = r->tag;
      r->wheel_active = true;
      r->wheel_start_t = r->wheel_last_t = event.time;
      r->wheel_from_scale = r->wheel_target_scale = r->wheel_cur_scale = 1.0;
      r->wheel_from_log_scale = r->wheel_target_log_scale = 0.0;
      r->wheel_ease_start = event.time;
      r->wheel_ease_ms = next_ease_ms;
      r->wheel_rot = 0.0;
      emit_wheel(*r, kBegan, kPossible, 0, 0, false);
      emit_wheel(*r, kActive, kBegan, 0, 0, false);
    } else {
      const double prev_ease_ms =
          r->wheel_ease_ms > 0 ? r->wheel_ease_ms : r->config.wheel_smoothing_ms;
      const double alpha = retarget(*r);
      const double inv = 1.0 - alpha;
      const double t = prev_ease_ms > r->config.wheel_smoothing_ms ? 1.0 - inv * inv * inv : alpha;
      r->wheel_from_log_scale += (r->wheel_target_log_scale - r->wheel_from_log_scale) * t;
      r->wheel_from_scale = wheel_exp(r->wheel_from_log_scale);
      r->wheel_ease_ms = next_ease_ms;
    }
    r->wheel_target_log_scale += -event.dy * kWheelPinchZoomRate;
    r->wheel_target_scale = wheel_exp(r->wheel_target_log_scale);
    const double end_ms = next_ease_ms > r->config.wheel_smoothing_ms
        ? std::max(kWheelEndMs, next_ease_ms + kWheelDiscreteZoomEndTailMs)
        : kWheelEndMs;
    schedule(*r, kWheelEnd, event.time + end_ms);
    if (r->config.wheel_smoothing_ms <= 0) {
      r->wheel_cur_scale = r->wheel_target_scale;
      emit_wheel(*r, kActive, kActive, 0, 0, true);
    }
    return true;
  }

  if (wheel_safari_) return false;
  Recognizer* r = find_kind(Kind::kPan);
  if (!r) return false;
  if (event.dx == 0 && event.dy == 0) return r->wheel_active;
  finish_wheel(wheel_pinch_tag_, true, event.time);
  if (wheel_pan_tag_ && wheel_pan_tag_ != r->tag) finish_wheel(wheel_pan_tag_, true, event.time);
  locate_wheel(*r);
  const bool first = !r->wheel_active;
  if (first) {
    wheel_pan_tag_ = r->tag;
    r->wheel_active = true;
    r->wheel_start_t = r->wheel_last_t = event.time;
    r->wheel_from_x = r->wheel_target_x = r->wheel_cur_x = 0.0;
    r->wheel_from_y = r->wheel_target_y = r->wheel_cur_y = 0.0;
    r->wheel_ease_start = event.time;
    r->wheel_ease_ms = r->config.wheel_smoothing_ms;
    emit_wheel(*r, kBegan, kPossible, 0, 0, false);
    emit_wheel(*r, kActive, kBegan, 0, 0, false);
  } else {
    const double alpha = retarget(*r);
    r->wheel_from_x += (r->wheel_target_x - r->wheel_from_x) * alpha;
    r->wheel_from_y += (r->wheel_target_y - r->wheel_from_y) * alpha;
  }
  const double tx = -event.dx;
  const double ty = -event.dy;
  r->wheel_target_x += tx;
  r->wheel_target_y += ty;
  schedule(*r, kWheelEnd, event.time + kWheelEndMs);
  if (r->config.wheel_smoothing_ms <= 0) {
    const double dt = first ? (1.0 / 60.0) : std::max(0.004, (event.time - r->wheel_last_t) / 1000.0);
    r->wheel_cur_x = r->wheel_target_x;
    r->wheel_cur_y = r->wheel_target_y;
    r->wheel_last_t = event.time;
    emit_wheel(*r, kActive, kActive, tx / dt, ty / dt, true);
  }
  return true;
}

void Arena::pan_update(Recognizer& r, double x, double y, int pointers) {
  Event event;
  event.recognizer = r.tag;
  event.state = event.old_state = r.state;
  event.pointers = pointers;
  event.absolute_x = x;
  event.absolute_y = y;
  if (!local(r, x, y, event.x, event.y)) event.x = event.y = 0;
  event.translation_x = x - r.pan_start_x;
  event.translation_y = y - r.pan_start_y;
  event.velocity_x = r.velocity_x;
  event.velocity_y = r.velocity_y;
  event.motion = true;
  event.timestamp = r.pan_t;
  emit_update(event);
}

void Arena::uikit_pan(Recognizer& r, Phase phase, const PointerEvent& event) {
  if (!r.config.enabled) return;
  const int count = static_cast<int>(event.touches.size());
  r.inputs.clear();
  for (const Touch& touch : event.touches) r.inputs.push_back(touch.id);
  r.current_pointers = count;
  if (phase == Phase::kCancel) {
    if (count > 0) pan_sample(r, event, false);
    else transition(r, kCancelled, 0, r.pan_x, r.pan_y, kUnset);
    return;
  }
  if (phase == Phase::kUp && count == 0) {
    const Motion motion{r.pan_x - r.pan_start_x, r.pan_y - r.pan_start_y, r.velocity_x, r.velocity_y};
    transition(r, r.state == kPossible ? kFailed : kEnded, 0, r.pan_x, r.pan_y, kUnset, -1, &motion);
    return;
  }
  if (phase == Phase::kDown && r.samples.empty()) {
    centroid(event, r.pan_x, r.pan_y);
    r.start_x = r.pan_start_x = r.pan_x;
    r.start_y = r.pan_start_y = r.pan_y;
    r.pan_count = count;
    r.pan_t = sample_time(event, now_);
    r.samples = {{r.pan_x, r.pan_y, r.pan_t}};
  } else pan_sample(r, event, phase == Phase::kMove);
  if (phase == Phase::kDown && count > pick(r.config.max_pointers, UINT32_MAX) && r.state == kPossible) {
    transition(r, kFailed, count, r.pan_x, r.pan_y, kUnset);
    return;
  }
  if (phase != Phase::kMove) return;
  if (!r.pan_active) {
    if (count < pick(r.config.min_pointers, 1)) return;
    const double dx = r.pan_x - r.pan_start_x, dy = r.pan_y - r.pan_start_y;
    const double distance = pick(r.config.min_dist, 10);
    if (r.config.strict_pan_hysteresis ? std::fabs(dx) <= distance && std::fabs(dy) <= distance
                                      : std::fabs(dx) < distance && std::fabs(dy) < distance) return;
    r.pan_start_x += std::clamp(dx, -distance, distance);
    r.pan_start_y += std::clamp(dy, -distance, distance);
    r.pan_active = true;
  }
  const Motion motion{r.pan_x - r.pan_start_x, r.pan_y - r.pan_start_y, r.velocity_x, r.velocity_y};
  transition(r, r.state == kPossible ? kBegan : kActive, count, r.pan_x, r.pan_y, kUnset, -1, &motion);
}

void Arena::pan_down(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled || !contains(r, event)) return;
  r.record(event);
  const int count = event.touches.empty() ? 1 : static_cast<int>(event.touches.size());
  const double max_pointers = pick(r.config.max_pointers, 10), min_pointers = pick(r.config.min_pointers, 1);
  if (r.state == kBegan || r.state == kActive) {
    if (count > max_pointers) {
      double x, y;
      pan_position(android_, r.config, event, x, y);
      r.pan_t = sample_time(event, now_);
      transition(r, r.state == kActive ? kCancelled : kFailed, count, x, y, kUnset);
      return;
    }
    const PanSample c = pan_sample(r, event, false);
    // a touch joining after uikit's silent Began is the first Changed
    if (r.past_hysteresis) {
      r.past_hysteresis = false;
      const Motion motion{c.dx, c.dy, r.velocity_x, r.velocity_y};
      transition(r, kActive, c.count, c.x, c.y, kUnset, -1, &motion);
      r.pan_active = r.state == kActive;
      if (r.pan_active) pan_update(r, c.x, c.y, c.count);
    }
    return;
  }
  if (count < min_pointers || count > max_pointers) return;
  double x, y;
  pan_position(android_, r.config, event, x, y);
  r.pan_start_x = r.pan_x = x;
  r.pan_start_y = r.pan_y = y;
  r.pan_count = count;
  r.pan_t = sample_time(event, now_);
  r.velocity_x = r.velocity_y = 0;
  // both platforms seed the tracker with the down
  r.samples = {{x, y, r.pan_t}};
  r.pan_active = r.past_hysteresis = r.yielded = false;
  const Motion none;
  transition(r, kBegan, count, x, y, kUnset, -1, &none);
  // a manual pan activates only through set_state
  if (r.config.manual_activation) return;
  const double long_press = pick(r.config.activate_after_long_press_ms, 0);
  if (long_press > 0) {
    schedule(r, kPanActivate, now_ + long_press);
  } else if (pick(r.config.min_dist, pan_custom_criteria(r) ? kInfinity : 10) <= 0) {
    r.pan_start_x = x;
    r.pan_start_y = y;
    transition(r, kActive, count, x, y, kUnset, -1, &none);
    r.pan_active = r.state == kActive;
  }
}

void Arena::pan_move(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled || (r.state != kBegan && r.state != kActive)) return;
  if (fail_or_cancel_outside(r, event)) return;
  r.record(event);
  const PanSample c = pan_sample(r, event, true);
  const double long_press = pick(r.config.activate_after_long_press_ms, 0);
  if (!r.pan_active && !r.past_hysteresis &&
      ((long_press > 0 && std::hypot(c.dx, c.dy) > 10) || crosses(c.dx, r.config.fail_offset_x) ||
       crosses(c.dy, r.config.fail_offset_y))) {
    clear_timer(r, kPanActivate);
    const Motion motion{c.dx, c.dy, r.velocity_x, r.velocity_y};
    transition(r, kFailed, c.count, c.x, c.y, kUnset, -1, &motion);
    return;
  }
  if (!r.pan_active && !r.config.manual_activation && long_press <= 0 &&
      (r.past_hysteresis || pan_should_activate(r, c.dx, c.dy))) {
    if (!r.past_hysteresis) {
      if (pan_yields(r, c.dx, c.dy)) {
        r.yielded = true;
        return;
      }
      if (!android_ && !pan_custom_criteria(r)) {
        r.pan_start_x = c.x;
        r.pan_start_y = c.y;
        r.past_hysteresis = true;
        return;
      }
    }
    clear_timer(r, kPanActivate);
    if (!r.past_hysteresis) {
      r.pan_start_x = c.x;
      r.pan_start_y = c.y;
    }
    r.past_hysteresis = false;
    const Motion motion{c.x - r.pan_start_x, c.y - r.pan_start_y, r.velocity_x, r.velocity_y};
    transition(r, kActive, c.count, c.x, c.y, kUnset, -1, &motion);
    r.pan_active = r.state == kActive;
  }
  if (r.pan_active) pan_update(r, c.x, c.y, c.count);
}

void Arena::pan_up(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled || (r.state != kBegan && r.state != kActive)) return;
  r.record(event);
  // the lift moves the translation, never the velocity
  const PanSample c = pan_sample(r, event, false);
  if (static_cast<double>(event.touches.size()) >= pick(r.config.min_pointers, 1)) {
    if (r.pan_active) pan_update(r, c.x, c.y, c.count);
    return;
  }
  clear_timer(r, kPanActivate);
  const bool ended = r.pan_active || r.past_hysteresis;
  // ios reports a rest at the end when the lift lands over 40 ms after the
  // last move
  const bool rested = !android_ && !r.samples.empty() && r.pan_t - r.samples.back().t > kPanStoppedMs;
  // uikit reports no touches at Ended; android still counts the lifting one
  const int pointers = ended && android_ ? 1 : 0;
  const Motion motion{c.dx, c.dy, r.velocity_x, r.velocity_y};
  const Motion end{c.dx, c.dy, rested ? 0 : r.velocity_x, rested ? 0 : r.velocity_y};
  if (r.past_hysteresis) {
    // lifted after the silent Began, before any Changed: the ACTIVE the end
    // needs is synthesized
    r.past_hysteresis = false;
    transition(r, kActive, pointers, c.x, c.y, kUnset, -1, &motion);
    transition(r, kEnded, pointers, c.x, c.y, kUnset, kActive, &end);
  } else {
    transition(r, ended ? kEnded : kFailed, pointers, c.x, c.y, kUnset, -1, ended ? &end : &motion);
  }
  r.pan_active = false;
}

// activateAfterLongPress: ios activates without touching the translation, so
// drift during the hold stays in it; android rebases
void Arena::pan_fire(Recognizer& r) {
  if (r.state != kBegan || r.pan_count < pick(r.config.min_pointers, 1)) return;
  if (android_) {
    r.pan_start_x = r.pan_x;
    r.pan_start_y = r.pan_y;
  }
  const Motion motion{r.pan_x - r.pan_start_x, r.pan_y - r.pan_start_y, r.velocity_x, r.velocity_y};
  transition(r, kActive, r.pan_count, r.pan_x, r.pan_y, kUnset, -1, &motion);
  r.pan_active = r.state == kActive;
}

// FlingGestureHandler. android owns the explicit native thresholds: 800 ms,
// 2000 pt/s and a 30 degree alignment cone. ios hands the gesture to a
// UISwipeGestureRecognizer (RNFlingHandler.m), whose private thresholds were
// measured on ios 27: it fails 500 ms after
// touch down, and recognizes on a move once the primary displacement reaches
// 50 pt less 0.047 pt per ms since touch down while the cross axis stays
// within 50 pt less 0.049 pt per ms. it fails on the first move that leaves
// no configured direction possible, and a lift before recognition fails.
// both default to one pointer moving right and end right after activating.
namespace {

enum Direction : int { kRight = 1, kLeft = 2, kUp = 4, kDown = 8 };
constexpr double kFlingMaxDurationMs = 800, kFlingMinVelocity = 2000;
const double kFlingAxial = std::cos(std::numbers::pi / 12), kFlingDiagonal = std::cos(std::numbers::pi / 6);
constexpr double kSwipeMaxDurationMs = 500, kSwipeMinPrimary = 50, kSwipePrimaryDecay = 0.047;
constexpr double kSwipeMaxSecondary = 50, kSwipeSecondaryDecay = 0.049;

int fling_count(const PointerEvent& event) { return std::max(1, static_cast<int>(event.touches.size())); }

// android: the velocity's direction within the cone of a configured direction
bool fling_matches(int direction, double vx, double vy) {
  const double speed = std::hypot(vx, vy);
  if (speed <= kFlingMinVelocity) return false;
  const double x = vx / speed, y = vy / speed, d = std::numbers::sqrt2 / 2;
  const auto aligned = [&](int bits, double dx, double dy, double threshold) {
    return (direction & bits) == bits && x * dx + y * dy > threshold;
  };
  return aligned(kRight, 1, 0, kFlingAxial) || aligned(kLeft, -1, 0, kFlingAxial) || aligned(kUp, 0, -1, kFlingAxial) ||
         aligned(kDown, 0, 1, kFlingAxial) || aligned(kRight | kUp, d, -d, kFlingDiagonal) ||
         aligned(kRight | kDown, d, d, kFlingDiagonal) || aligned(kLeft | kUp, -d, -d, kFlingDiagonal) ||
         aligned(kLeft | kDown, -d, d, kFlingDiagonal);
}

}  // namespace

void Arena::fling_down(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled) return;
  // a later finger joins the swipe in progress
  if (r.state == kBegan) {
    r.record(event);
    r.fling_pointers = std::max(r.fling_pointers, fling_count(event));
    return;
  }
  if (!contains(r, event)) return;
  r.record(event);
  r.fling_start_x = r.fling_x = event.x;
  r.fling_start_y = r.fling_y = event.y;
  r.fling_start_t = r.fling_t = sample_time(event, now_);
  r.fling_vx = r.fling_vy = 0;
  r.fling_pointers = fling_count(event);
  transition(r, kBegan, r.fling_pointers, event.x, event.y, kUnset);
  schedule(r, kFlingFail, now_ + (android_ ? kFlingMaxDurationMs : kSwipeMaxDurationMs));
}

void Arena::fling_move(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled || r.state != kBegan) return;
  r.record(event);
  r.fling_pointers = std::max(r.fling_pointers, fling_count(event));
  // the touch's own clock, as uikit derives the swipe's velocity from touch
  // times, so a loaded host never turns a fling into a slow drag
  const double t = sample_time(event, now_);
  const double dt = std::max(1.0, t - r.fling_t);
  r.fling_vx = (event.x - r.fling_x) / dt * 1000;
  r.fling_vy = (event.y - r.fling_y) / dt * 1000;
  r.fling_x = event.x;
  r.fling_y = event.y;
  r.fling_t = t;
  const int direction = static_cast<int>(pick(r.config.direction, kRight));
  bool matches = false;
  if (!android_) {
    const double elapsed = t - r.fling_start_t;
    bool possible = false;
    if (elapsed <= kSwipeMaxDurationMs) {
      const double dx = event.x - r.fling_start_x, dy = event.y - r.fling_start_y;
      const double primary = kSwipeMinPrimary - kSwipePrimaryDecay * elapsed;
      const double secondary = kSwipeMaxSecondary - kSwipeSecondaryDecay * elapsed;
      const auto axis = [&](int bit, double along, double across) {
        if ((direction & bit) != bit || along < 0 || std::fabs(across) > secondary) return;
        possible = true;
        if (along >= primary) matches = true;
      };
      axis(kRight, dx, dy);
      axis(kLeft, -dx, dy);
      axis(kUp, -dy, dx);
      axis(kDown, dy, dx);
    }
    if (!possible) {
      clear_timer(r, kFlingFail);
      transition(r, kFailed, fling_count(event), event.x, event.y, kUnset);
      return;
    }
  } else {
    matches = fling_matches(direction, r.fling_vx, r.fling_vy);
  }
  if (r.fling_pointers != static_cast<int>(pick(r.config.pointers, 1)) || !matches) return;
  clear_timer(r, kFlingFail);
  transition(r, kActive, fling_count(event), event.x, event.y, kUnset);
  // ios reports the live touch count while the finger is down
  // (RNFlingHandler.m eventExtraData), android one pointer at ACTION_UP
  transition(r, kEnded, 1, event.x, event.y, kUnset);
}

void Arena::fling_up(Recognizer& r, const PointerEvent& event) {
  if (!r.config.enabled) return;
  r.record(event);
  if (r.state != kBegan) return;
  clear_timer(r, kFlingFail);
  transition(r, kFailed, 0, event.x, event.y, kUnset);
}

void Arena::fling_fire(Recognizer& r) {
  if (r.state == kBegan) transition(r, kFailed, 0, r.last_x, r.last_y, kUnset, -1, nullptr, true);
}

// a hover recognizer, fed the host's hover stream as down on entering its
// view, move and up on leaving: UIHoverGestureRecognizer and android
// ACTION_HOVER enter as BEGAN then ACTIVE, update inside and END on exit
void Arena::hover(Recognizer& r, Phase phase, const PointerEvent& event) {
  if (!r.config.enabled) return;
  if (phase == Phase::kDown) {
    if (!contains(r, event)) return;
    r.record(event);
    r.hover_t = sample_time(event, now_);
    transition(r, kBegan, 1, event.x, event.y, kUnset);
    transition(r, kActive, 1, event.x, event.y, kUnset);
    return;
  }
  if (r.state != kActive) return;
  r.record(event);
  r.hover_t = sample_time(event, now_);
  if (phase != Phase::kMove) {
    transition(r, kEnded, 0, event.x, event.y, kUnset);
    return;
  }
  Event update;
  update.recognizer = r.tag;
  update.state = update.old_state = r.state;
  update.pointers = 1;
  update.absolute_x = event.x;
  update.absolute_y = event.y;
  if (!local(r, event.x, event.y, update.x, update.y)) update.x = update.y = 0;
  update.timestamp = r.hover_t;
  update.pointer_inside = true;
  emit_update(update);
}

// a native view handler. ios RNNativeViewHandler gives a plain view a dummy
// recognizer that only tracks pointers and resets without an action on the
// lift, so a plain-view tap publishes nothing; a scroll view's dummy copies
// the scroll pan, going POSSIBLE to ACTIVE once the drag passes the pan's
// 10pt hysteresis and cancelling with one touch at the lift; a UIControl
// host takes the target-action path (native_control). android activates
// every view (NativeViewGestureHandler.kt). an END reports one pointer, ios's
// allTouches count and android's pointerCount at ACTION_UP.
void Arena::native_view(Recognizer& r, Phase phase, const PointerEvent& event) {
  if (!r.config.enabled) return;
  if (!android_ && r.config.ui_control) {
    native_control(r, phase, event);
    return;
  }
  Located at;
  const bool known = locate_(r.tag, event.x, event.y, at);
  const bool scroll = !android_ && known && at.scroll;
  const bool plain = !android_ && known && !at.scroll;
  const int touches = static_cast<int>(event.touches.size());
  r.control.inside = contains(r, event);
  if (phase == Phase::kDown) {
    if (!r.control.inside) return;
    r.record(event);
    r.native_t = sample_time(event, now_);
    r.native_down_x = event.x;
    r.native_down_y = event.y;
    if (plain || scroll) {
      // the dummy recognizer only tracks the pointer
    } else if (r.state == kPossible) {
      // android NativeViewGestureHandler.onHandle begins only from undetermined
      transition(r, kBegan, touches, event.x, event.y, kUnset);
      if (r.config.activate_on_start) transition(r, kActive, touches, event.x, event.y, kUnset);
    }
    r.control.tracking = true;
    r.native_last_inside = true;
    r.native_last_pointers = touches;
    return;
  }
  r.record(event);
  r.native_t = sample_time(event, now_);
  if (phase == Phase::kMove) {
    if (r.state == kPossible && r.control.tracking && scroll &&
        std::hypot(event.x - r.native_down_x, event.y - r.native_down_y) >= 10)
      transition(r, kActive, touches, event.x, event.y, kUnset);
    const int pointers = r.state == kEnded ? 1 : touches;
    const bool inside = r.control.inside;
    if (!inside && !r.config.stays_when_outside) {
      transition(r, r.state == kActive ? kCancelled : kFailed, pointers, event.x, event.y, kUnset);
      return;
    }
    if (r.state == kActive &&
        (!r.control.tracking || r.native_last_inside != inside || r.native_last_pointers != pointers))
      native_view_update(r, event, pointers, inside);
    r.control.tracking = true;
    r.native_last_inside = inside;
    r.native_last_pointers = pointers;
    return;
  }
  // android acts only on the final ACTION_UP
  if (android_ && !event.touches.empty()) return;
  r.control.tracking = false;
  if (plain && r.state == kPossible) return;
  if (scroll) {
    if (r.state == kActive) transition(r, kCancelled, 1, event.x, event.y, kUnset);
    return;
  }
  if (r.state == kBegan) transition(r, kActive, touches, event.x, event.y, kUnset);
  if (r.state == kActive) transition(r, kEnded, 1, event.x, event.y, kUnset);
}

// an ios UIControl host, gesture handler's button: RNNativeViewHandler's
// target actions over UIControl tracking of the first touch, judged against
// the button's strict hit frame (specs/peach/engine/gesture-handler-uicontrol.md).
// BEGAN on touch down; each drag reports ACTIVE unless it repeats the last
// ACTIVE's pointerInside and pointer count; leaving with
// shouldCancelWhenOutside cancels tracking, whose TouchCancel is CANCELLED,
// and the touch reports nothing more; the lift reports END, inside after an
// ACTIVE, outside unless shouldCancelWhenOutside.
bool Arena::control_interrupted(const Recognizer& control) const {
  for (const Recognizer* peer : order_) {
    if (target_actions(*peer) || peer->config.cancels_touches_in_view == Toggle::kOff) continue;
    const auto* pointers = arbitration_.tracked_pointers(peer->tag);
    if (!pointers || !has(*pointers, control.native_touch)) continue;
    const int shown = arbitration_.visible(peer->tag, kPossible);
    if ((peer->state == kActive && shown == kActive) || (peer->state == kEnded && shown == kEnded) ||
        (peer->state == kBegan && peer->past_hysteresis && arbitration_.allows_activation(peer->tag))) return true;
  }
  return false;
}

void Arena::cancel_controls() {
  for (Recognizer* r : order_) {
    if (!r->control.tracking || terminal(r->state) || !target_actions(*r) || !control_interrupted(*r)) continue;
    ControlTracking::cancel(r->control, true);
    transition(*r, kCancelled, r->last_pointers, r->last_x, r->last_y, kUnset);
  }
}

void Arena::native_control(Recognizer& r, Phase phase, const PointerEvent& event) {
  const int touches = static_cast<int>(event.touches.size());
  const bool held = std::any_of(event.touches.begin(), event.touches.end(),
                                [&](const Touch& t) { return t.id == r.native_touch && t.id != event.changed.id; });
  if (phase == Phase::kDown) {
    if ((r.control.tracking && held && !terminal(r.state)) || !contains(r, event)) return;
    r.record(event);
    r.native_t = sample_time(event, now_);
    r.native_touch = event.changed.id;
    if (control_interrupted(r)) return;
    ControlTracking::begin(r.control, true);
    r.native_last_inside = true;
    r.native_reported = false;
    if (r.config.disallow_interruption) {
      for (Recognizer* peer : order_) {
        if (target_actions(*peer) || (r.config.yields_to_continuous && policy(peer->config, android_).continuous))
          continue;
        const auto* pointers = arbitration_.tracked_pointers(peer->tag);
        if (!pointers || !std::any_of(event.touches.begin(), event.touches.end(),
                                     [&](const Touch& touch) { return has(*pointers, touch.id); })) continue;
        for (const int id : *pointers)
          if (!has(peer->ignored_inputs, id)) peer->ignored_inputs.push_back(id);
        if (peer->state == kBegan || peer->state == kActive) {
          const Motion motion{peer->pan_x - peer->pan_start_x, peer->pan_y - peer->pan_start_y,
                              peer->velocity_x, peer->velocity_y};
          transition(*peer, peer->state == kActive || peer->past_hysteresis ? kCancelled : kFailed,
                     peer->last_pointers, peer->last_x, peer->last_y, kUnset, -1,
                     peer->config.kind == Kind::kPan ? &motion : nullptr);
        } else if (peer->state == kPossible) {
          peer->state = kFailed;
          cleanup(*peer);
        }
        arbitration_.set_tracked_pointers(peer->tag, {});
      }
    }
    // TouchDown resets the handler, so BEGAN always comes from undetermined
    transition(r, kBegan, touches, event.x, event.y, kUnset, kPossible);
    return;
  }
  r.record(event);
  if (!r.control.tracking || terminal(r.state) || event.changed.id != r.native_touch) return;
  r.native_t = sample_time(event, now_);
  if (control_interrupted(r)) {
    ControlTracking::cancel(r.control, true);
    transition(r, kCancelled, touches + (phase == Phase::kUp ? 1 : 0), event.x, event.y, kUnset);
    return;
  }
  const bool inside = contains(r, event);
  if (phase == Phase::kMove) {
    const auto actions = ControlTracking::move(r.control, true, inside);
    if ((actions & PEACH_CONTROL_DRAG_EXIT) && r.config.cancels_when_outside) {
      ControlTracking::cancel(r.control, true);
      transition(r, kCancelled, touches, event.x, event.y, kUnset);
      return;
    }
    if (inside || !r.config.cancels_when_outside) native_control_active(r, event, touches, inside);
    return;
  }
  ControlTracking::end(r.control, inside);
  // allTouches still holds the lifting touch
  const int pointers = touches + 1;
  if (inside) {
    native_control_active(r, event, pointers, true);
  } else {
    if (r.config.cancels_when_outside) return;
    r.control.inside = false;
    // END from BEGAN reports ACTIVE first with the same payload
    if (r.state == kBegan) transition(r, kActive, pointers, event.x, event.y, kUnset);
  }
  transition(r, kEnded, pointers, event.x, event.y, kUnset);
}

void Arena::native_control_active(Recognizer& r, const PointerEvent& event, int pointers, bool inside) {
  const bool repeat = r.native_reported && r.native_last_inside == inside && r.native_last_pointers == pointers;
  r.native_last_inside = inside;
  if (repeat) return;
  r.native_reported = true;
  r.native_last_pointers = pointers;
  r.control.inside = inside;
  if (r.state == kActive) native_view_update(r, event, pointers, inside);
  else transition(r, kActive, pointers, event.x, event.y, kUnset);
}

void Arena::native_view_update(Recognizer& r, const PointerEvent& event, int pointers, bool inside) {
  Event update;
  update.recognizer = r.tag;
  update.state = update.old_state = r.state;
  update.pointers = pointers;
  update.absolute_x = event.x;
  update.absolute_y = event.y;
  if (!local(r, event.x, event.y, update.x, update.y)) update.x = update.y = 0;
  update.timestamp = r.native_t;
  update.pointer_inside = inside;
  emit_update(update);
}

// pinch and rotation, the seam's two-touch recognizers: the first two
// touches lock by identity at an anchor inside the node; android begins and
// activates there, ios waits for uikit's recognition span or angle, begins
// with the value reset, and activates on the next change. losing either
// touch ends it.
constexpr double kIosPinchSpan = 8;
constexpr double kIosRotationAngle = std::numbers::pi / 36;

// rngh's two-touch payloads carry the focal point alone, without x, y or the
// absolute position
void Arena::two_touch_values(const Recognizer& r, Event& event) const {
  if (!local(r, r.focal_x, r.focal_y, event.focal_x, event.focal_y)) event.focal_x = event.focal_y = 0;
  if (r.config.kind == Kind::kPinch) event.scale = r.last_scale;
  else event.rotation = r.rotation;
  event.velocity_x = r.two_velocity;
}

void Arena::two_touch_emit(Recognizer& r, int state, int old_state, int pointers, bool update) {
  Event event;
  event.recognizer = r.tag;
  event.state = state;
  event.old_state = old_state;
  event.pointers = pointers;
  two_touch_values(r, event);
  if (update) emit_update(event);
  else emit_state(event);
}

void Arena::uikit_two_touch(Recognizer& r, const PointerEvent& event, Phase phase) {
  const int pointers = static_cast<int>(event.touches.size());
  if (pointers < 2) {
    r.anchored = false;
    if (phase == Phase::kUp && pointers == 0)
      two_touch_emit(r, r.state == kPossible ? kFailed : kEnded, r.state, pointers, false);
    return;
  }
  const Touch* a = nullptr;
  const Touch* b = nullptr;
  if (r.anchored) {
    for (const Touch& touch : event.touches) {
      if (touch.id == r.touch_a) a = &touch;
      if (touch.id == r.touch_b) b = &touch;
    }
    if (!a || !b) { r.anchored = false; return; }
  } else {
    a = &event.touches[0];
    b = &event.touches[1];
    if (a->x > b->x || (a->x == b->x && a->y > b->y)) std::swap(a, b);
  }
  const bool pinch = r.config.kind == Kind::kPinch;
  const double distance = std::hypot(b->x - a->x, b->y - a->y);
  const double angle = std::atan2(a->y - b->y, b->x - a->x);
  const double fx = (a->x + b->x) / 2, fy = (a->y + b->y) / 2;
  const double t = sample_time(event, event.time);
  if (!r.anchored) {
    r.anchored = true;
    r.touch_a = a->id;
    r.touch_b = b->id;
    r.initial_scale = r.last_scale;
    r.anchor_distance = distance;
    r.start_distance = distance / r.last_scale;
    r.two_t = t;
    r.focal_x = fx;
    r.focal_y = fy;
    r.previous_a = *a;
    r.previous_b = *b;
    r.initial_angle += angle - r.last_angle;
    r.last_angle = angle;
    while (r.initial_angle > std::numbers::pi) {
      r.initial_angle -= 2 * std::numbers::pi;
      ++r.rotation_count;
    }
    while (r.initial_angle < -std::numbers::pi) {
      r.initial_angle += 2 * std::numbers::pi;
      --r.rotation_count;
    }
    return;
  }
  if (phase != Phase::kMove) return;
  double tx = 0, ty = 0, radial = 0, tangential = 0;
  for (const auto pair : {std::pair{a, &r.previous_a}, std::pair{b, &r.previous_b}}) {
    const Touch& touch = *pair.first;
    const auto previous = std::find_if(event.previous_touches.begin(), event.previous_touches.end(),
        [&](const Touch& sample) { return sample.id == touch.id; });
    const Touch& before = previous == event.previous_touches.end() ? *pair.second : *previous;
    const double dx = touch.x - before.x, dy = touch.y - before.y;
    const double rx = touch.x - fx, ry = touch.y - fy;
    const double length = std::sqrt(static_cast<float>(rx * rx + ry * ry));
    tx += dx;
    ty += dy;
    if (length != 0) {
      radial += (dx * rx + dy * ry) / length;
      tangential += (dx * ry - dy * rx) / length;
    }
  }
  r.previous_a = *a;
  r.previous_b = *b;
  r.analyzer_translation = .2 * std::hypot(tx, ty) + .6 * r.analyzer_translation;
  r.analyzer_pinch = .2 * radial + .6 * r.analyzer_pinch;
  r.analyzer_rotation = .2 * tangential + .6 * r.analyzer_rotation;
  const double translation = std::fabs(r.analyzer_translation) * (pinch ? .5 : .25);
  const double scale_score = std::fabs(r.analyzer_pinch) * (pinch ? 4 : .25);
  const double rotation_score = std::fabs(r.analyzer_rotation) * (pinch ? .5 : 1);
  const auto dominates = [](double score, double other) { return other == 0 || score / other > 1.4; };
  const int dominant = dominates(translation, scale_score) && dominates(translation, rotation_score) ? 1
      : dominates(scale_score, translation) && dominates(scale_score, rotation_score) ? 2
      : dominates(rotation_score, translation) && dominates(rotation_score, scale_score) ? 3 : 0;
  const double delta = angle - r.last_angle;
  const int previous_count = r.rotation_count;
  if (!pinch && std::fabs(delta) > std::numbers::pi / 2) r.rotation_count += delta >= 0 ? 1 : -1;
  if (!r.past_hysteresis) {
    if (pinch) {
      if (std::fabs(r.start_distance * r.initial_scale - distance) <= kIosPinchSpan) return;
      if (event.usable_bounds) {
        const auto& bounds = *event.usable_bounds;
        for (const Touch* touch : {a, b})
          if (touch->x < bounds.left || touch->y < bounds.top || touch->x >= bounds.left + bounds.width ||
              touch->y >= bounds.top + bounds.height) return;
      }
      r.start_distance += (r.start_distance > distance ? -kIosPinchSpan : kIosPinchSpan) / r.initial_scale;
    } else {
      const double ratio = r.anchor_distance > 0
          ? std::min(std::fabs(distance - r.anchor_distance) / r.anchor_distance, 1.0)
          : 1.0;
      const float degrees = 5 + 5 * std::sqrt(ratio);
      const float hysteresis = degrees * static_cast<float>(std::numbers::pi / 180);
      if (std::fabs(r.initial_angle - angle) <= hysteresis) return;
      r.initial_angle += r.initial_angle > angle ? -hysteresis : hysteresis;
    }
  }
  const double previous_value = pinch ? r.last_scale : r.rotation;
  const double previous_angle = r.last_angle;
  double dt = t - r.two_t;
  r.previous_velocity = r.two_velocity;
  r.two_t = t;
  r.focal_x = fx;
  r.focal_y = fy;
  if (pinch) {
    if (dominant == 2 && r.start_distance > 0) r.last_scale = distance / r.start_distance;
    else { r.start_distance = distance / r.last_scale; r.two_velocity = 0; }
    if (dt > 0) r.last_dt = dt;
    else if (dt == 0) dt = r.last_dt;
    if (dominant == 2 && dt > 0) r.two_velocity = (r.last_scale - previous_value) * 1000 / dt;
  } else {
    r.last_angle = angle;
    if (dominant != 3) {
      r.initial_angle += delta;
      r.two_velocity = 0;
      r.rotation = r.initial_angle - angle + r.rotation_count * 2 * std::numbers::pi;
      return;
    }
    r.rotation = r.initial_angle - angle + r.rotation_count * 2 * std::numbers::pi;
    if (dt > 0) r.two_velocity = (previous_angle - angle +
        (r.rotation_count - previous_count) * 2 * std::numbers::pi) * 1000 / dt;
  }
  r.past_hysteresis = true;
  two_touch_emit(r, r.state == kPossible ? kBegan : kActive, r.state, pointers, false);
}

void Arena::two_touch(Recognizer& r, const PointerEvent& event, Phase phase) {
  if (!r.config.enabled) return;
  if (r.config.contract == Contract::kUIKit) return uikit_two_touch(r, event, phase);
  const bool moved = phase == Phase::kMove;
  const bool pinch = r.config.kind == Kind::kPinch;
  const int pointers = static_cast<int>(event.touches.size());
  const Touch* a = nullptr;
  const Touch* b = nullptr;
  if (pointers >= 2) {
    if (!r.anchored) {
      a = &event.touches[0];
      b = &event.touches[1];
    } else {
      for (const Touch& t : event.touches) {
        if (t.id == r.touch_a) a = &t;
        else if (t.id == r.touch_b) b = &t;
      }
    }
  }
  if (!a || !b) {
    if (r.anchored && (r.state == kActive || r.state == kBegan)) {
      const int old = r.state;
      if (!android_ && old == kBegan && !r.config.manual_activation) {
        two_touch_emit(r, kActive, old, pointers, false);
        two_touch_emit(r, kEnded, kActive, pointers, false);
      } else {
        two_touch_emit(r, !android_ || old == kActive ? kEnded : kFailed, old, pointers, false);
      }
    }
    r.anchored = false;
    return;
  }
  const double distance = std::hypot(b->x - a->x, b->y - a->y), angle = std::atan2(b->y - a->y, b->x - a->x);
  const double fx = (a->x + b->x) / 2, fy = (a->y + b->y) / 2;
  const auto reset = [&] {
    r.start_distance = std::max(distance, 1.0);
    r.last_scale = 1;
    r.rotation = 0;
    r.two_t = sample_time(event, event.time);
    r.two_velocity = 0;
    r.focal_x = fx;
    r.focal_y = fy;
  };
  if (!r.anchored) {
    const auto in_bounds = [&](double px, double py) {
      PointerEvent point = event;
      point.x = px;
      point.y = py;
      return contains(r, point);
    };
    if (!in_bounds(fx, fy) && !in_bounds(a->x, a->y) && !in_bounds(b->x, b->y)) return;
    r.anchored = true;
    r.touch_a = a->id;
    r.touch_b = b->id;
    r.last_angle = angle;
    reset();
    if (android_) {
      two_touch_emit(r, kBegan, r.state, pointers, false);
      two_touch_emit(r, kActive, kBegan, pointers, false);
    }
    return;
  }
  // the unwrapped delta keeps the sum continuous across the atan2 seam
  double delta = 0;
  if (!pinch) {
    delta = angle - r.last_angle;
    if (delta > std::numbers::pi) delta -= 2 * std::numbers::pi;
    else if (delta < -std::numbers::pi) delta += 2 * std::numbers::pi;
    r.rotation += delta;
    r.last_angle = angle;
  }
  if (!android_ && r.state != kBegan && r.state != kActive) {
    if (!moved || (pinch ? std::fabs(distance - r.start_distance) <= kIosPinchSpan
                         : std::fabs(r.rotation) <= kIosRotationAngle + std::numeric_limits<double>::epsilon()))
      return;
    reset();
    two_touch_emit(r, kBegan, r.state, pointers, false);
    return;
  }
  const double scale = distance / r.start_distance;
  if (!android_ && r.state == kBegan &&
      (!moved || ((pinch ? scale == r.last_scale : delta == 0) && fx == r.focal_x && fy == r.focal_y)))
    return;
  const double t = sample_time(event, event.time);
  const double elapsed = std::max(1.0, t - r.two_t) / 1000;
  r.two_velocity = (pinch ? scale - r.last_scale : delta) / elapsed;
  if (pinch) r.last_scale = scale;
  r.two_t = t;
  r.focal_x = fx;
  r.focal_y = fy;
  if (!android_ && r.state == kBegan && !r.config.manual_activation)
    two_touch_emit(r, kActive, kBegan, pointers, false);
  two_touch_emit(r, r.state, r.state, pointers, true);
}

// arbitration runs in the shipping arbitrator: recognizers advance privately
// while their blockers resolve, and nothing observes an activation until
// every relation has


void Arena::track(int tag, const std::vector<Touch>& touches) {
  std::vector<int> ids;
  for (const Touch& t : touches) ids.push_back(t.id);
  track(tag, ids);
}

void Arena::track(int tag, const std::vector<int>& pointers) {
  const Recognizer* r = find(tag);
  std::vector<int> kept;
  for (int id : pointers)
    if ((!r || !has(r->ignored_inputs, id)) && !has(kept, id)) kept.push_back(id);
  arbitration_.set_tracked_pointers(tag, kept);
}

void Arena::emit_visible(const Event& event) {
  Event shown = event;
  shown.time = now_;
  emit_(shown);
}

void Arena::handle(const Event& event) {
  const int id = --next_event_;
  events_[id] = event;
  arbitrate([&](peach::arbitration::Callbacks& relay) {
    arbitration_.handle({id, event.recognizer, event.state, event.old_state}, relay);
  });
}

void Arena::cancel_native(const Event& event, bool visible) {
  Recognizer* r = find(event.recognizer);
  if (!r) return;
  Event cancelled = event;
  cancelled.state = kCancelled;
  cancelled.last_pointer = true;
  cancelled.pointers = r->last_pointers;
  cancelled.absolute_x = r->last_x;
  cancelled.absolute_y = r->last_y;
  if (!local(*r, r->last_x, r->last_y, cancelled.x, cancelled.y)) cancelled.x = cancelled.y = 0;
  // an awaited recognizer already privately ended keeps its terminal state
  if (r->state != kEnded) {
    r->state = kCancelled;
    if (r->config.kind == Kind::kPan) pan_state(*r, kCancelled);
    cleanup(*r);
  }
  if (visible) emit_visible(cancelled);
}

void ConfigGraphs::add(int tag, const Config& config) {
  if (arena_.config(tag)) return update(tag, config);
  arena_.add(tag, config);
  relate(tag);
}

void ConfigGraphs::update(int tag, const Config& config) {
  const Config* previous = arena_.config(tag);
  if (!previous) return;
  const bool relations_changed = previous->simultaneous_with != config.simultaneous_with ||
      previous->require_to_fail != config.require_to_fail || previous->blocks != config.blocks ||
      previous->groups != config.groups;
  arena_.update(tag, config);
  if (relations_changed) relate(tag);
}

void ConfigGraphs::remove(int tag) {
  if (!arena_.config(tag)) return;
  dirty_relations_.erase(tag);
  arena_.remove(tag);
  // a dropped blocker fails for everything still waiting on it
  arena_.arbitrate([&](peach::arbitration::Callbacks& relay) { arbitration_.drop(tag, relay); });
}

void ConfigGraphs::reset() {
  arena_.reset();
  arbitration_.clear();
  dirty_relations_.clear();
}

void ConfigGraphs::begin_batch() {
  // removing a blocker can release pending gestures during a commit
  batching_ = !arbitration_.has_pending_events();
}

void ConfigGraphs::end_batch() {
  batching_ = false;
  for (int tag : std::exchange(dirty_relations_, {})) relate(tag);
}

void ConfigGraphs::relate(int tag) {
  if (batching_) {
    dirty_relations_.insert(tag);
    return;
  }
  const Config& config = *arena_.config(tag);
  arbitration_.set_config_relations({tag, config.simultaneous_with, config.require_to_fail, config.blocks},
                                    config.groups);
}

}  // namespace peach::input::gesture
