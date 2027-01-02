#ifndef PEACH_CORE_SWIFT_EDGE_ANIMATION_H_
#define PEACH_CORE_SWIFT_EDGE_ANIMATION_H_

#include "uikit_commit.h"
#include "../animation/bezier.h"
#include "../animation/spring.h"

#include <cmath>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// guest field 17: SwiftUI's animatable attribute retargeting
// runs on core curves and
// springs, one channel per animated scalar style entry
namespace peach_swift_animation {

using peach_uikit::Animation;
using peach_uikit::AnimationCurve;
using peach_uikit::RepeatAnimation;

inline bool validCurve(const Animation& animation) {
  if (!std::isfinite(animation.delaySeconds) || animation.delaySeconds < 0) return false;
  for (const double value : animation.parameters)
    if (!std::isfinite(value)) return false;
  switch (animation.curve) {
    case AnimationCurve::cubicBezier:
      return std::isfinite(animation.durationSeconds) && animation.durationSeconds >= 0 &&
          animation.parameters[0] >= 0 && animation.parameters[0] <= 1 &&
          animation.parameters[2] >= 0 && animation.parameters[2] <= 1;
    case AnimationCurve::circularIn:
    case AnimationCurve::circularOut:
    case AnimationCurve::circularInOut:
      return std::isfinite(animation.durationSeconds) && animation.durationSeconds >= 0 &&
          animation.parameters[0] == 0 && animation.parameters[1] == 0 &&
          animation.parameters[2] == 0 && animation.parameters[3] == 0;
    case AnimationCurve::spring:
    case AnimationCurve::fluidSpring:
      return animation.parameters[0] > 0 && animation.parameters[1] > 0 &&
          animation.parameters[2] >= 0 &&
          (animation.curve == AnimationCurve::spring || animation.parameters[3] >= 0);
  }
  return false;
}

inline double sampleCircular(AnimationCurve curve, double x) {
  const auto arc = [](double t) { return std::sqrt(std::max(0.0, 1 - t * t)); };
  if (curve == AnimationCurve::circularIn) return 1 - arc(x);
  if (curve == AnimationCurve::circularOut) return arc(1 - x);
  return x < 0.5 ? (1 - arc(2 * x)) / 2
                 : (1 + std::sqrt(std::max(0.0, (-4.0 * x + 8.0) * x - 3.0))) / 2;
}

// one leg's drive: a timing curve over its duration, or a react native
// spring stepped frame by frame (the Kit driver's Animated.spring)
class Motion {
 public:
  // a spring started over a running one keeps its clock (SpringAnimation.start)
  Motion(const RepeatAnimation& repeat, double from, double to, double velocity,
         double lastTime = __builtin_nan(""))
      : curve_(repeat.base.curve), originFrom_(from), originTo_(to), from_(from), to_(to), value_(from),
        outerDelay_(repeat.outerDelaySeconds * 1000), delay_(repeat.base.delaySeconds * 1000),
        duration_(repeat.base.durationSeconds * 1000), repeatCount_(repeat.repeatCount),
        autoreverses_(repeat.autoreverses != 0) {
    for (int at = 0; at < 4; ++at) points_[at] = repeat.base.parameters[at];
    if (isTiming()) return;
    spring_.mass = repeat.base.parameters[0];
    spring_.stiffness = repeat.base.parameters[1];
    spring_.damping = repeat.base.parameters[2];
    initialVelocity_ = velocity;
    velocity_ = velocity;
    clock_.lastTime = (outerDelay_ == 0 && delay_ == 0) ? lastTime : __builtin_nan("");
    clock_.lastVelocity = velocity;
  }

  Motion(const Animation& animation, double from, double to, double velocity,
         double lastTime = __builtin_nan(""))
      : Motion(RepeatAnimation{animation}, from, to, velocity, lastTime) {}

  double value() const { return value_; }
  double velocity() const { return done_ ? 0 : clock_.lastVelocity; }
  double lastTime() const { return clock_.lastTime; }
  bool done() const { return done_; }
  bool infinite() const { return std::isinf(repeatCount_); }

  void step(double now, bool missedDisplay = false) {
    if (done_) return;
    // start the drive on its first display frame, when the original pose is still presented.
    if (!start_) {
      // a callback can outlive the tick. only the first sample waits for the next display.
      if (missedDisplay && !std::exchange(deferred_, true)) return;
      start_ = now + outerDelay_ + delay_;
      if (curve_ == AnimationCurve::fluidSpring && outerDelay_ == 0 && delay_ == 0 && clock_.lastTime < now)
        start_ = clock_.lastTime;
      if (std::isnan(clock_.lastTime)) clock_.lastTime = *start_;
    }
    if (pendingReset_) {
      pendingReset_ = false;
      from_ = originFrom_;
      to_ = originTo_;
      value_ = from_;
      clock_ = {};
      start_ = now + delay_;
      clock_.lastTime = *start_;
      velocity_ = initialVelocity_;
      clock_.lastVelocity = velocity_;
      if (now < *start_) return;
    }
    if (now < *start_) return;
    if (isTiming()) {
      stepTiming(now);
      return;
    }
    if (curve_ == AnimationCurve::fluidSpring) {
      stepFluid(now);
    } else {
      const auto sample = peach_spring::step(spring_, velocity_, from_, to_, clock_, now);
      value_ = sample.value;
      done_ = sample.done;
    }
    if (done_ && (infinite() || double(leg_ + 1) < repeatCount_)) {
      ++leg_;
      done_ = false;
      const bool reverse = autoreverses_ && (leg_ % 2 == 1);
      if (!autoreverses_) {
        // publish the completed non-reversing leg before resetting on the next frame
        value_ = originTo_;
        pendingReset_ = true;
        return;
      }
      from_ = reverse ? originTo_ : originFrom_;
      to_ = reverse ? originFrom_ : originTo_;
      value_ = from_;
      clock_ = {};
      start_ = now + (reverse ? 0 : delay_);
      clock_.lastTime = *start_;
      velocity_ = reverse ? -initialVelocity_ : initialVelocity_;
      clock_.lastVelocity = velocity_;
    } else if (done_) {
      value_ = originTo_;
    }
  }

 private:
  bool isTiming() const {
    return curve_ != AnimationCurve::spring && curve_ != AnimationCurve::fluidSpring;
  }

  double sampleTiming(double x) const {
    if (curve_ == AnimationCurve::cubicBezier)
      return peach_motion::sampleCubicBezierEasing(x, points_[0], points_[1], points_[2], points_[3]);
    return sampleCircular(curve_, x);
  }

  void stepTiming(double now) {
    const double elapsed = now - *start_;
    const bool repeating = infinite() || repeatCount_ > 1 || autoreverses_;
    if (duration_ <= 0) {
      value_ = originTo_;
      if (!infinite()) done_ = true;
      return;
    }
    if (!repeating) {
      const double x = elapsed / duration_;
      if (x >= 1) {
        value_ = originTo_;
        done_ = true;
        return;
      }
      value_ = originFrom_ + (originTo_ - originFrom_) * sampleTiming(x);
      return;
    }
    constexpr double kEps = 1e-6;
    if (!autoreverses_) {
      const double stride = duration_ + delay_;
      if (!infinite()) {
        const double total = (repeatCount_ - 1) * stride + duration_;
        if (elapsed >= total - kEps) {
          value_ = originTo_;
          done_ = true;
          return;
        }
      }
      const double legIndex = std::floor(elapsed / stride);
      const double inStride = elapsed - legIndex * stride;
      if (delay_ == 0 && legIndex > double(leg_) && inStride < kEps) {
        leg_ = static_cast<size_t>(legIndex);
        value_ = originTo_;
        return;
      }
      leg_ = static_cast<size_t>(legIndex);
      if (inStride > duration_ + kEps) {
        value_ = originFrom_;
        return;
      }
      const double x = std::min(1.0, inStride / duration_);
      value_ = originFrom_ + (originTo_ - originFrom_) * sampleTiming(x);
      return;
    }
    const double cycle = 2 * duration_ + delay_;
    if (!infinite()) {
      const double forwardLegs = std::floor((repeatCount_ + 1) / 2);
      const double total = repeatCount_ * duration_ + (forwardLegs - 1) * delay_;
      if (elapsed >= total - kEps) {
        value_ = originTo_;
        done_ = true;
        return;
      }
    }
    const double inCycle = std::fmod(elapsed, cycle);
    if (inCycle <= duration_ + kEps) {
      const double x = std::min(1.0, inCycle / duration_);
      value_ = originFrom_ + (originTo_ - originFrom_) * sampleTiming(x);
    } else if (inCycle <= 2 * duration_ + kEps) {
      const double x = std::min(1.0, (inCycle - duration_) / duration_);
      value_ = originTo_ + (originFrom_ - originTo_) * sampleTiming(x);
    } else {
      value_ = originFrom_;
    }
  }

  void stepFluid(double now) {
    // CR-b66e93d4: advance the original spring in animation time. a retarget inherits wall-clock velocity.
    const double speed = points_[3] > 0 ? points_[3] : 1;
    const double elapsed = (now - *start_) * speed / 1000;
    const double stiffness = spring_.stiffness / spring_.mass / (speed * speed);
    const double damping = spring_.damping / spring_.mass / speed;
    double velocity = clock_.lastVelocity / speed;
    double acceleration = 0;
    int steps = 0;
    while (clock_.frameTime + 1e-9 < elapsed && steps < 4096) {
      acceleration = peach_spring::stepFluid(to_, stiffness, damping, value_, velocity);
      clock_.frameTime += peach_spring::kFluidStepSeconds;
      ++steps;
    }
    // CR-26e3f129: test the displayed sample. a retarget can start at its goal with velocity.
    if (steps && (to_ == from_ || std::abs(to_ - value_) <= std::abs(to_ - from_) * .01) &&
        std::abs(velocity) <= .06 && std::abs(acceleration) <= .06) {
      value_ = to_;
      velocity = 0;
      done_ = true;
    }
    if (clock_.frameTime < elapsed) clock_.frameTime = elapsed;
    clock_.lastVelocity = velocity * speed;
    clock_.lastTime = now;
  }

  AnimationCurve curve_;
  double points_[4];
  double originFrom_, originTo_;
  double from_, to_, value_;
  double outerDelay_, delay_, duration_;
  double repeatCount_ = 1;
  bool autoreverses_ = false;
  size_t leg_ = 0;
  bool pendingReset_ = false;
  bool deferred_ = false;
  std::optional<double> start_;
  peach_spring::Resolved spring_;
  peach_spring::Clock clock_;
  double initialVelocity_ = 0;
  double velocity_ = 0;
  bool done_ = false;
};

// the Kit channel's graph: a base drive, then in order every unanimated
// translation and every blend leg whose progress carries the output below it
// to that leg's target
class Channel {
 public:
  static bool isImmediateTiming(const RepeatAnimation& animation) {
    return animation.base.curve != AnimationCurve::spring &&
        animation.base.curve != AnimationCurve::fluidSpring &&
        animation.outerDelaySeconds == 0 && animation.base.delaySeconds == 0 &&
        animation.base.durationSeconds <= 0 && !std::isinf(animation.repeatCount);
  }

  static Channel rested(double target) { return Channel{target}; }

  // a change while at rest. nullopt keeps the channel at rest
  static std::optional<Channel> start(const RepeatAnimation& animation, double from, double to) {
    if (!std::isfinite(from) || !std::isfinite(to) || from == to) return std::nullopt;
    if (isImmediateTiming(animation)) return std::nullopt;
    Channel channel{to};
    channel.base_.emplace(animation, from, to, baseVelocity(animation.base, from, to));
    channel.fluidBase_ = isPlainFluid(animation);
    return channel;
  }

  static std::optional<Channel> start(const Animation& animation, double from, double to) {
    return start(RepeatAnimation{animation}, from, to);
  }

  bool active() const { return base_.has_value(); }
  bool settling() const { return active() && !latest().infinite(); }
  double target() const { return target_; }

  double output() const {
    double value = base_ ? base_->value() : target_;
    for (const auto& op : ops_)
      value = op.blend ? value * (1 - op.blend->value()) + op.target * op.blend->value()
                       : value + op.target;
    return value;
  }

  // an unanimated change keeps every finite leg and translates the output;
  // an unbounded repeat cannot settle on its own, so stop it at the new target
  void shift(double to) {
    if (to == target_) return;
    if (active() && latest().infinite()) {
      base_.reset();
      ops_.clear();
      fluidBase_ = false;
      newest_ = -1;
      target_ = to;
      return;
    }
    ops_.push_back({to - target_, std::nullopt});
    target_ = to;
  }

  void retarget(const RepeatAnimation& animation, double to) {
    if (isImmediateTiming(animation)) {
      base_.reset();
      ops_.clear();
      fluidBase_ = false;
      newest_ = -1;
      target_ = to;
      return;
    }
    if (to == target_) return;
    // at rest the channel starts over from the target it rests on
    if (!base_) {
      *this = *start(animation, target_, to);
      return;
    }
    target_ = to;
    if (isPlainFluid(animation)) {
      // a lone fluid spring keeps running with its velocity; any other
      // flight restarts it from the presented value at rest
      if (fluidBase_) {
        double translated = 0;
        for (const auto& op : ops_) translated += op.target;
        const double from = base_->value();
        base_.emplace(animation, from, to - translated, base_->velocity(), base_->lastTime());
      } else {
        const double presented = output();
        ops_.clear();
        base_.emplace(animation, presented, to, 0);
      }
      fluidBase_ = true;
      newest_ = -1;
      return;
    }
    const double velocity = animation.base.curve == AnimationCurve::spring ? animation.base.parameters[3] : 0;
    ops_.push_back({to, Motion(animation, 0, 1, velocity)});
    fluidBase_ = false;
    newest_ = static_cast<int>(ops_.size()) - 1;
  }

  void retarget(const Animation& animation, double to) { retarget(RepeatAnimation{animation}, to); }

  // true while it still moves; at rest the output is the target
  bool step(double now, bool snap = false, bool missedDisplay = false) {
    if (!base_) return false;
    base_->step(now, missedDisplay);
    for (auto& op : ops_)
      if (op.blend) op.blend->step(now, missedDisplay);
    const auto& newest = latest();
    if (!newest.done() && (!snap || newest.infinite())) return true;
    base_.reset();
    ops_.clear();
    fluidBase_ = false;
    newest_ = -1;
    return false;
  }

 private:
  struct Op {
    double target;  // a blend's target, or a translation's amount
    std::optional<Motion> blend;
  };

  explicit Channel(double target) : target_(target) {}

  const Motion& latest() const {
    return newest_ < 0 ? *base_ : *ops_[size_t(newest_)].blend;
  }

  static bool isPlainFluid(const RepeatAnimation& animation) {
    return animation.base.curve == AnimationCurve::fluidSpring &&
        animation.outerDelaySeconds == 0 && animation.repeatCount == 1 && !animation.autoreverses;
  }

  // the record's spring velocity is in target distances per second
  static double baseVelocity(const Animation& animation, double from, double to) {
    return animation.curve == AnimationCurve::spring ? animation.parameters[3] * (to - from) : 0;
  }

  double target_;
  std::optional<Motion> base_;
  std::vector<Op> ops_;
  bool fluidBase_ = false;
  int newest_ = -1;
};

// a field 17 record for `node`, consumed by the next style record for the
// same node in the packet
peach_status select(peach_node node, const RepeatAnimation& animation);

// field 65: a transition-marked view's insertion, removal or reinsertion
// under `animation` (its styleField opacity). `removed` is the opacity scale at
// the transition's active state. a nonzero `done` removes the view: it gives
// up its place, keeps drawing at its last frame and reports `done` once its
// presence rests, for the guest to release it
struct PresenceTransform {
  double x = 0, y = 0, scale = 1, anchorX = .5, anchorY = .5;
  // the translation is an offset in points unless relative, and lies outside the scale and the turn unless flagged
  static constexpr uint32_t kRelative = 1, kScalesTranslation = 2, kRotatesTranslation = 4;
  uint32_t flags = 0;
  float blur = 0;
  double scaleY = 1;
  double rotation = 0;  // degrees, clockwise

  bool anchored() const { return scale != 1 || scaleY != 1 || rotation != 0; }
  bool transformed() const { return x != 0 || y != 0 || anchored(); }
  bool active() const { return transformed() || blur != 0; }
  bool operator==(const PresenceTransform&) const = default;
};

struct PresenceRecord {
  Animation animation;
  double removed;
  peach_uikit::EventSlot done;
  PresenceTransform transform;
};
inline constexpr size_t kOpacityPresenceSize = offsetof(PresenceRecord, transform);
// one scale for both axes and no turn
inline constexpr size_t kEvenPresenceSize = kOpacityPresenceSize + offsetof(PresenceTransform, scaleY);
static_assert(kOpacityPresenceSize == 72 && kEvenPresenceSize == 120 && sizeof(PresenceRecord) == 136);

peach_status presence(peach_txn* txn, uint32_t scope, peach_node node, const PresenceRecord& record);

// a field 2 record for `node`: a selected scalar that changed starts or
// retargets its channel, an unanimated change translates a running one, and
// each live channel writes its presented value into the packet's scratch entries
peach_status style(uint32_t scope, peach_node node, std::span<peach_style_entry> entries);

// the packet's staging ended: a selection no style record consumed is a
// schema error. channel changes publish only when `committed`
peach_status endPacket();
bool startsAnimations();
void publishPacket(bool committed);
void retire(peach_node node);

// a removed view still drawing its exit at its last frame
bool exiting(peach_node node);

// commits count up, so a leaving view can tell the animated sizes and paddings already running
// when it was removed from those that started later. zero when `node` is not leaving
uint64_t leftAt(peach_node node);
void eachDimension(void (*visit)(peach_node node, uint64_t started));

// a view's box as its edges draw once every animated transform on it and above it rests.
// `transformed` when one is running or left
struct RestingBounds {
  double left, top, right, bottom;
  bool transformed;
};
std::optional<RestingBounds> restingBounds(peach_node node);

// one display tick on the controls clock; true while a channel moves
bool frame(double now, bool missedDisplay = false);
bool hasFiniteMotion(bool (*visible)(peach_node));

// geometry readers read SwiftUI's model layout, as on iOS, while animated
// layout dimensions present in-between values. a pass over presented
// dimensions notifies no reader; after a commit while one animates, the scene
// lays out once with every animated dimension at its model value first
void requestModelLayout();
bool presentsLayout();
bool readsModelLayout();
bool beginModelLayout();
void endModelLayout();
template <class Layout>
void layoutModelFirst(Layout&& layout) {
  if (beginModelLayout()) {
    layout();
    endModelLayout();
  }
  layout();
}

void reset();

}  // namespace peach_swift_animation

#endif
