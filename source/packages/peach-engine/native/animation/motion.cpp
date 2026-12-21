#include "motion.h"

#include "kernel.h"
#include "spring.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

// javascript rounds every multiply and add; a native host compiler would otherwise fuse them
#pragma STDC FP_CONTRACT OFF

namespace peach_motion {

namespace {

constexpr double kExactRemainderLimit = 4503599627370496.0;

double timingRemainder(double value, double divisor, double quotient, bool exactPeriod) {
  if (std::abs(value) < divisor) return value;
  // bounded integer products stay exact in binary64; correct a quotient rounded
  // across an iteration boundary before dividing the remainder for progress.
  if (exactPeriod && std::abs(value) <= kExactRemainderLimit) {
    double result = value - std::trunc(quotient) * divisor;
    if (value >= 0) {
      if (result < 0) result += divisor;
      else if (result >= divisor) result -= divisor;
    } else {
      if (result > 0) result -= divisor;
      else if (result <= -divisor) result += divisor;
    }
    return result == 0 ? std::copysign(0.0, value) : result;
  }
  return std::fmod(value, divisor);
}

// a timing loop's iterations and child's timing parameters are contiguous.
constexpr int kDriveTimingLoop = -1;

}  // namespace

RNSpringCurve::RNSpringCurve(double from, double stiffness, double damping,
                             double mass, double initialVelocity, double to, bool allowsOverdamping)
    : to_(to), displacement_(to - from), velocity_(-initialVelocity) {
  const double ratio = damping / (2.0 * std::sqrt(stiffness * mass));
  const double omega = std::sqrt(stiffness / mass);
  const double dampedFrequency = ratio < 1.0 ? omega * std::sqrt(1.0 - ratio * ratio) : 0.0;
  underdamped_ = ratio < 1.0 && dampedFrequency > 0.0;
  decay_ = underdamped_ ? ratio * omega : omega;
  frequency_ = underdamped_ ? dampedFrequency : omega;
  slope_ = velocity_ + decay_ * displacement_;
  if (allowsOverdamping && ratio > 1.0 + 1e-7) {
    fastDecay_ = omega * (ratio + std::sqrt(ratio * ratio - 1));
    decay_ = omega * omega / fastDecay_;
    fastWeight_ = (-velocity_ - decay_ * displacement_) / (fastDecay_ - decay_);
  }
}

double RNSpringCurve::sample(double time, double* velocity) const {
  const double envelope = std::exp(-decay_ * time);
  if (fastDecay_ > 0) {
    const double slow = (displacement_ - fastWeight_) * envelope;
    const double fast = fastWeight_ * std::exp(-fastDecay_ * time);
    if (velocity) *velocity = decay_ * slow + fastDecay_ * fast;
    return to_ - slow - fast;
  }
  if (underdamped_) {
    const double sine = std::sin(frequency_ * time);
    const double cosine = std::cos(frequency_ * time);
    if (velocity) {
      *velocity = decay_ * envelope *
                      ((sine * slope_) / frequency_ + displacement_ * cosine) -
                  envelope * (cosine * slope_ - frequency_ * displacement_ * sine);
    }
    return to_ - envelope * ((slope_ / frequency_) * sine + displacement_ * cosine);
  }
  if (velocity) *velocity = envelope * (velocity_ * (time * decay_ - 1.0) +
      time * displacement_ * (decay_ * decay_));
  return to_ - envelope * (displacement_ + slope_ * time);
}

double rnSpringAt(double from, double stiffness, double damping, double mass,
                  double initialVelocity, double to, double t, double* velocity) {
  return RNSpringCurve(from, stiffness, damping, mass, initialVelocity, to).sample(t, velocity);
}

namespace {

// AnimatedInterpolation findRange: the segment whose end is the first input
// point at or past the input, the last segment past the range
int findRange(double input, const double* inputRange, int length) {
  int i = 1;
  for (; i < length - 1; i++) {
    if (inputRange[i] >= input) break;
  }
  return i - 1;
}

// the segment's progress, the degenerate segment stepping at its point
double segmentProgress(double input, double inMin, double inMax) {
  if (inMin == inMax) return input <= inMin ? 0.0 : 1.0;
  return (input - inMin) / (inMax - inMin);
}

// Math.round, then & 0xff: the low byte of the rounded channel
int roundedLowByte(double x) {
  if (!std::isfinite(x)) return 0;
  double rounded = std::floor(x);
  if (x - rounded >= 0.5) rounded += 1.0;
  double low = std::fmod(rounded, 256.0);
  if (low < 0.0) low += 256.0;
  return static_cast<int>(low);
}

// RCTFrameAnimation: the sample under the elapsed time lerped toward the next,
// or past the table its last sample, which finishes it
bool frameSample(const double* frames, int count, double elapsed, double* output) {
  const double startIndex = std::floor(elapsed / kFrameMs);
  const double nextIndex = startIndex + 1.0;
  if (nextIndex >= count) {
    *output = count > 0 ? frames[count - 1] : 1.0;
    return true;
  }
  const double frameStart = startIndex * kFrameMs;
  const double fraction = (elapsed - frameStart) / kFrameMs;
  const double fromOutput = startIndex >= 0.0 ? frames[static_cast<int>(startIndex)] : 0.0;
  const double toOutput = nextIndex >= 0.0 ? frames[static_cast<int>(nextIndex)] : fromOutput;
  *output = fromOutput + (toOutput - fromOutput) * fraction;
  return false;
}

// a restart clears the clock; a loop reset also restores the acquired start.
struct DriveValueRef {
  double* local;
  DriveScalar* scalar;
  operator double() const { return scalar ? scalar->read() : *local; }
  void operator=(double next) { if (scalar) scalar->write(next); else *local = next; }
};
inline DriveValueRef driveValue(Drive& drive, int index, DriveScalar* const* external) {
  return {external ? nullptr : &drive.values[index], external ? external[index] : nullptr};
}

void buildLeaf(Drive& drive, DriveNode& node, bool resetValues, DriveScalar* const* external) {
  if (resetValues) driveValue(drive, node.value, external) = node.from;
  node.started = false;
  node.frameTime = 0.0;
}

void resetNode(Drive& drive, int index, bool resetValues, DriveScalar* const* external) {
  DriveNode& node = drive.nodes[index];
  switch (node.type) {
    case kDriveTiming:
    case kDriveSpring:
    case kDriveDecay:
      buildLeaf(drive, node, resetValues, external);
      return;
    case kDriveDelay:
      node.started = false;
      return;
    case kDriveTimingLoop:
      node.started = false;
      node.count = 1;
      if (resetValues) driveValue(drive, node.value, external) = node.from;
      return;
    case kDriveLoop:
      node.count = 0;
      resetNode(drive, drive.kids[node.firstKid], resetValues, external);
      return;
    default:  // sequence and parallel
      node.count = 0;
      std::fill(drive.kidDone.begin() + node.firstKid,
                drive.kidDone.begin() + node.firstKid + node.kidCount, 0);
      for (int k = node.kidCount - 1; k >= 0; k--) resetNode(drive, drive.kids[node.firstKid + k], resetValues, external);
  }
}

// ── reanimated CSS keyframes (react-native-reanimated 4.6
// Common/cpp/reanimated/CSS), operation for operation ──

constexpr int kCssEasingLinear = 0;
constexpr int kCssEasingCubicBezier = 1;
constexpr int kCssEasingSteps = 2;
constexpr int kCssEasingLinearStops = 3;

// a track's interpolator: ValueInterpolator over a CSSDouble, or (1) a
// transform operation's value in OperationsStyleInterpolator (CSSLength or
// CSSDouble), or a rotation's CSSAngle in radians
constexpr int kCssTrackValue = 0;
constexpr int kCssTrackAngle = 2;

// AnimationDirection and the fill mode's bits
constexpr int kCssReverse = 1;
constexpr int kCssAlternate = 2;
constexpr int kCssAlternateReverse = 3;
constexpr int kCssFillBackwards = 1;
constexpr int kCssFillForwards = 2;

// cubicBezier.cpp: one axis of a unit cubic Bezier in Horner form, as in
// WebKit's UnitBezier
struct CurveCoefficients {
  double c, b, a;
  CurveCoefficients(double p1, double p2) : c(3.0 * p1), b(3.0 * (p2 - p1) - c), a(1.0 - c - b) {}
  double sample(double t) const { return ((a * t + b) * t + c) * t; }
  double sampleDerivative(double t) const { return (3.0 * a * t + 2.0 * b) * t + c; }
};

// cubicBezier.cpp solveCurve: 8 Newton steps, then 60 bisections
double solveCurve(double x, const CurveCoefficients& curve) {
  constexpr double kEpsilon = 1e-6;
  double t = x;
  for (int iteration = 0; iteration < 8; ++iteration) {
    const double distance = curve.sample(t) - x;
    if (distance == 0.0) {
      if (t >= 0.0 && t <= 1.0) return t;
      break;
    }
    const double slope = curve.sampleDerivative(t);
    if (std::abs(slope) < kEpsilon) break;
    const double step = distance / slope;
    t -= step;
    if (std::abs(distance) < kEpsilon && std::abs(step) < kEpsilon) {
      if (t >= 0.0 && t <= 1.0) return t;
      break;
    }
  }
  double low = 0.0, high = 1.0;
  for (int iteration = 0; iteration < 60; ++iteration) {
    const double middle = (low + high) / 2.0;
    if (curve.sample(middle) < x) {
      low = middle;
    } else {
      high = middle;
    }
  }
  return (low + high) / 2.0;
}

// algorithms.cpp firstSmallerOrEqual
size_t firstSmallerOrEqual(double x, const double* points, int count) {
  const double* it = std::upper_bound(points, points + count, x);
  return it == points ? 0 : static_cast<size_t>(it - points) - 1;
}

// EasingConfigs.cpp getEasingFunctionFromConfig, applied
double ease(const CssRun& run, const CssEasing& easing, double x) {
  const double* p = run.numbers.data() + easing.first;
  switch (easing.kind) {
    case kCssEasingCubicBezier: {
      const CurveCoefficients xCurve(p[0], p[2]);
      const CurveCoefficients yCurve(p[1], p[3]);
      return yCurve.sample(solveCurve(x, xCurve));
    }
    case kCssEasingSteps:
      return p[easing.count + firstSmallerOrEqual(x, p, easing.count)];
    case kCssEasingLinearStops: {
      // linear.cpp interpolateValue
      if (easing.count <= 0) return x;
      const double* ys = p + easing.count;
      const size_t left = firstSmallerOrEqual(x, p, easing.count);
      if (left == static_cast<size_t>(easing.count) - 1) return ys[left];
      const double span = p[left + 1] - p[left];
      if (span == 0.0) return ys[left];
      const double a = (ys[left + 1] - ys[left]) / span;
      return ys[left] + a * (x - p[left]);
    }
    default:
      return x;
  }
}

// AnimationProgressProvider::getStartTimestamp, with no paused time: a paused
// run never runs natively
double cssStartTimestamp(const CssRun& run) { return run.start + run.delay; }

// AnimationProgressProvider::shouldFinish
bool cssShouldFinish(const CssRun& run, double timestamp) {
  if (run.iterations == -1) return false;
  const double elapsed = timestamp - cssStartTimestamp(run);
  if (elapsed < 0) return false;
  if (run.iterations == 0) return true;
  return elapsed >= run.duration * run.iterations;
}

// AnimationProgressProvider::updateIterationProgress
double cssIterationProgress(CssRun& run, double elapsed) {
  if (run.duration <= 0) return 1;
  const double progress = elapsed / run.duration;
  if (!std::isfinite(progress) || progress < 0) return 0;
  constexpr double kMaxUnsigned = 4294967295.0;
  const double maxDelta = kMaxUnsigned - static_cast<double>(run.iteration);
  const auto deltaIterations = static_cast<unsigned>(std::min(progress, maxDelta));
  if (deltaIterations > 0) {
    run.iteration += deltaIterations;
    const double lastIteration = std::min(std::max(1.0, std::ceil(run.iterations)), kMaxUnsigned);
    if (run.iterations >= 0 && run.iteration > lastIteration) {
      run.iteration = static_cast<unsigned>(lastIteration);
    }
    run.previousIterations = (run.iteration - 1) * run.duration;
  }
  return progress - deltaIterations;
}

// TimeProgressProvider::update over calculateRawProgress: the raw progress,
// or false while the run has none
bool cssRawProgress(CssRun& run, double timestamp, double* raw) {
  if (timestamp - run.start < run.delay) return false;
  const double elapsed = timestamp - (cssStartTimestamp(run) + run.previousIterations);
  if (elapsed < 0) return false;
  double progress = cssIterationProgress(run, elapsed);
  if (cssShouldFinish(run, timestamp)) {
    const double intPart = std::floor(run.iterations);
    progress = intPart == run.iterations ? 1 : run.iterations - intPart;
  }
  if (progress < 0) return false;
  *raw = progress >= 1 ? 1 : progress;
  return true;
}

// AnimationProgressProvider::applyAnimationDirection
double cssDirected(const CssRun& run, double progress) {
  switch (run.direction) {
    case kCssReverse:
      return 1.0 - progress;
    case kCssAlternate:
      return run.iteration % 2 == 0 ? 1.0 - progress : progress;
    case kCssAlternateReverse:
      return run.iteration % 2 == 0 ? progress : 1.0 - progress;
    default:
      return progress;
  }
}

// AnimationProgressProvider::getKeyframeProgress
double cssKeyframeProgress(const CssRun& run, double global, double fromOffset,
                           double toOffset) {
  if (fromOffset == toOffset) return 1;
  const double progress = (global - fromOffset) / (toOffset - fromOffset);
  for (size_t index = 1; index < run.easings.size(); index++) {
    if (run.easings[index].offset == fromOffset) return ease(run, run.easings[index], progress);
  }
  return ease(run, run.easings[0], progress);
}

// CSSAngle::toString's std::fixed setprecision(4), read back as the number
// the prop carries
double cssAngleValue(double radians) {
  constexpr double scale = 10000;
  const double magnitude = std::abs(radians);
  const double ticks = magnitude * scale;
  if (ticks < 0x1p52) {
    const double base = std::floor(ticks);
    const double fraction = ticks - base;
    bool roundUp = fraction > 0.5;
    if (fraction == 0.5) {
      // the multiplication can round either side of a decimal midpoint to a tie.
      const double residual = std::fma(magnitude, scale, -ticks);
      roundUp = residual > 0 || (residual == 0 && std::fmod(base, 2) != 0);
    }
    return std::copysign((base + roundUp) / scale, radians);
  }
  char text[64];
  std::snprintf(text, sizeof(text), "%.4f", radians);
  return std::strtod(text, nullptr);
}

double cssInterpolate(const CssRun& run, const CssTrack& track, double global) {
  const double* frames = run.numbers.data() + track.first;
  if (track.kind == kCssTrackValue) {
    // ValueInterpolator::getToKeyframeIndex: the first keyframe past the
    // progress, else the last
    int to = 0;
    while (to < track.count && !(global < frames[2 * to])) to++;
    if (to == track.count) to = track.count - 1;
    if (to < 1) to = 1;
    const double* from = frames + 2 * (to - 1);
    const double* next = frames + 2 * to;
    const double progress = cssKeyframeProgress(run, global, from[0], next[0]);
    if (progress == 1.0) return next[1];
    if (progress == 0.0) return from[1];
    return from[1] + progress * (next[1] - from[1]);
  }
  // OperationsStyleInterpolator::getIndexOfCurrentKeyframe: the first
  // keyframe pair whose end is not before the progress, else the last
  const int pairs = track.count - 1;
  int pair = 0;
  while (pair < pairs && frames[2 * (pair + 1)] < global) pair++;
  if (pair == pairs) pair = pairs - 1;
  const double* from = frames + 2 * pair;
  const double* next = frames + 2 * (pair + 1);
  const double progress = cssKeyframeProgress(run, global, from[0], next[0]);
  const double value = from[1] + (next[1] - from[1]) * progress;
  return track.kind == kCssTrackAngle ? cssAngleValue(value) : value;
}

// the values the animation holds at the timestamp (CSSLoopAnimation::update,
// CSSAnimation::getBackwardsFillStyle, and the registry's revert). true once
// the run finished.
bool stepCss(Drive& drive, double timestamp, DriveScalar* const* external) {
  CssRun& run = drive.css;
  double raw = 0;
  const bool hasProgress = cssRawProgress(run, timestamp, &raw);
  const bool finished = cssShouldFinish(run, timestamp);
  const bool reversed = run.direction == kCssReverse || run.direction == kCssAlternateReverse;
  for (const CssTrack& track : run.tracks) {
    auto value = driveValue(drive, track.value, external);
    const double* frames = run.numbers.data() + track.first;
    if (finished) {
      value = (run.fill & kCssFillForwards) != 0
                  ? cssInterpolate(run, track, cssDirected(run, raw))
                  : track.reset;
    } else if (timestamp < cssStartTimestamp(run) || !hasProgress) {
      if ((run.fill & kCssFillBackwards) == 0) {
        value = track.reset;
      } else {
        // a keyframe's own value, as its CSSAngle::toString presents it
        value = reversed ? frames[2 * (track.count - 1) + 1] : frames[1];
        if (track.kind == kCssTrackAngle) value = cssAngleValue(value);
      }
    } else {
      value = cssInterpolate(run, track, cssDirected(run, raw));
    }
  }
  return finished;
}

// ints: track count, easing count, direction, fill, then per easing its kind
// and point count, then per track its value index, kind and keyframe count.
// doubles: start, duration, delay, iterations, then per easing its offset
// and numbers, then per track its reset value and (offset, value) keyframes.
void parseCss(Drive& drive, const int32_t*& ints, const double*& doubles) {
  CssRun& run = drive.css;
  const int trackCount = *ints++;
  const int easingCount = *ints++;
  run.direction = *ints++;
  run.fill = *ints++;
  run.start = *doubles++;
  run.duration = *doubles++;
  run.delay = *doubles++;
  run.iterations = *doubles++;
  run.easings.resize(easingCount);
  for (CssEasing& easing : run.easings) {
    easing.kind = *ints++;
    easing.count = *ints++;
    easing.offset = *doubles++;
    easing.first = static_cast<int>(run.numbers.size());
    const int numbers = easing.kind == kCssEasingCubicBezier ? 4
                        : easing.kind == kCssEasingLinear    ? 0
                                                             : 2 * easing.count;
    run.numbers.insert(run.numbers.end(), doubles, doubles + numbers);
    doubles += numbers;
  }
  run.tracks.resize(trackCount);
  for (CssTrack& track : run.tracks) {
    track.value = *ints++;
    track.kind = *ints++;
    track.count = *ints++;
    track.reset = *doubles++;
    track.first = static_cast<int>(run.numbers.size());
    run.numbers.insert(run.numbers.end(), doubles, doubles + 2 * track.count);
    doubles += 2 * track.count;
  }
}

int parseNode(Drive& drive, const int32_t*& ints, const double*& doubles) {
  const int index = static_cast<int>(drive.nodes.size());
  drive.nodes.emplace_back();
  DriveNode node;
  node.type = *ints++;
  if (node.type == kDriveCss) {
    parseCss(drive, ints, doubles);
    drive.nodes[index] = node;
    return index;
  }
  int numbers = 0;
  switch (node.type) {
    case kDriveTiming:
      node.value = *ints++;
      node.fromCurrent = *ints++ != 0;
      node.frameCount = *ints++;
      numbers = 3 + std::max(node.frameCount, 0);
      break;
    case kDriveSpring:
      node.value = *ints++;
      node.flag = *ints++;
      numbers = 8;
      break;
    case kDriveDecay:
      node.value = *ints++;
      numbers = 3;
      break;
    case kDriveDelay:
      numbers = 1;
      break;
    case kDriveLoop:
      node.flag = *ints++;
      node.kidCount = 1;
      numbers = 1;
      break;
    default:  // sequence and parallel
      node.kidCount = *ints++;
  }
  node.param = static_cast<int>(drive.params.size());
  drive.params.insert(drive.params.end(), doubles, doubles + numbers);
  if (node.type == kDriveTiming || node.type == kDriveSpring || node.type == kDriveDecay)
    node.from = *doubles;
  doubles += numbers;
  node.firstKid = static_cast<int>(drive.kids.size());
  drive.kids.resize(node.firstKid + node.kidCount);
  drive.kidDone.resize(node.firstKid + node.kidCount, 0);
  for (int k = 0; k < node.kidCount; k++) {
    const int kid = parseNode(drive, ints, doubles);
    drive.kids[node.firstKid + k] = kid;
  }
  if (node.type == kDriveLoop) {
    const DriveNode& timing = drive.nodes[drive.kids[node.firstKid]];
    if (timing.type == kDriveTiming) {
      node.type = kDriveTimingLoop;
      node.value = timing.value;
      node.from = timing.from;
      node.fromCurrent = timing.fromCurrent;
      node.frameCount = timing.frameCount;
      node.count = 1;
      const double period = drive.params[timing.param + 2];
      node.exactPeriod =
          period >= 1 && period <= kExactRemainderLimit && period == std::trunc(period);
    }
  }
  drive.nodes[index] = node;
  return index;
}

bool stepNode(Drive& drive, int index, double now, DriveScalar* const* external);

// the runner's loop over a timing: a frame table restarts on its finishing
// frame, a linear timing runs a continuous modulo
bool stepTimingLoop(Drive& drive, DriveNode& loop, const double* p, double now,
                    DriveScalar* const* external) {
  const double iterations = p[0];
  const double to = p[2];
  const double duration = p[3];
  const bool reset = loop.flag != 0;
  auto value = driveValue(drive, loop.value, external);
  if (!loop.started) loop.from = loop.fromCurrent ? value : p[1];
  const double from = loop.from;
  if (loop.frameCount > 0) {
    if (!loop.started) {
      loop.started = true;
      loop.start = now;
    }
    double output;
    const bool finished = frameSample(p + 4, loop.frameCount, now - loop.start, &output);
    if (finished && (iterations < 0.0 || loop.count < iterations)) {
      loop.start = now;
      loop.count++;
      value = from + (to - from) * p[4];
      return false;
    }
    value = from + (to - from) * output;
    return finished;
  }
  if (duration <= 0.0) {
    value = to;
    return iterations >= 0.0;
  }
  if (!loop.started) {
    loop.started = true;
    const bool absolute =
        drive.absolutePhase && iterations < 0.0 && reset && loop.frameCount < 0;
    loop.start = absolute
        ? now - timingRemainder(now, duration, now / duration, loop.exactPeriod)
        : now;
  }
  const double elapsed = now - loop.start;
  const double cyclesDone = elapsed / duration;
  if (iterations >= 0.0 && cyclesDone >= iterations) {
    value = to;
    return true;
  }
  const double progress =
      reset ? timingRemainder(elapsed, duration, cyclesDone, loop.exactPeriod) / duration
            : std::min(cyclesDone, 1.0);
  value = from + (to - from) * progress;
  return false;
}

bool stepNode(Drive& drive, int index, double now, DriveScalar* const* external) {
  DriveNode& node = drive.nodes[index];
  const double* p = drive.params.data() + node.param;
  switch (node.type) {
    case kDriveTiming: {
      // params: from, to, duration, then the frame table
      auto value = driveValue(drive, node.value, external);
      if (!node.started) {
        node.from = node.fromCurrent ? value : p[0];
        node.started = true;
        node.start = now;
      }
      const double elapsed = now - node.start;
      if (node.frameCount >= 0) {
        double output;
        const bool finished = frameSample(p + 3, node.frameCount, elapsed, &output);
        value = node.from + output * (p[1] - node.from);
        return finished;
      }
      const double t = p[2] <= 0.0 ? 1.0 : std::min(elapsed / p[2], 1.0);
      value = node.from + (p[1] - node.from) * t;
      return t >= 1.0;
    }
    case kDriveSpring: {
      // params: from, to, stiffness, damping, mass, initial velocity, rest
      // displacement and rest speed thresholds
      auto value = driveValue(drive, node.value, external);
      const double to = p[1];
      const double k = p[2];
      double position = node.from;
      bool finished = false;
      if (!node.started) {
        node.from = p[0];
        position = node.from;
        node.started = true;
        node.start = now;
      } else {
        const double clamped = std::min(now, node.start + peach_spring::kMaxStepMs);
        node.frameTime += (clamped - node.start) / 1000.0;
        double velocity;
        position = rnSpringAt(node.from, k, p[3], p[4], p[5], to, node.frameTime, &velocity);
        node.start = now;
        bool overshooting = false;
        if (node.flag != 0 && k != 0.0) overshooting = node.from < to ? position > to : position < to;
        const bool resting = std::fabs(velocity) <= p[7];
        const bool placed = k != 0.0 ? std::fabs(to - position) <= p[6] : true;
        if ((overshooting || (resting && placed)) && k != 0.0) {
          position = to;
          finished = true;
        }
      }
      if (!std::isfinite(position)) {
        value = to;
        return true;
      }
      value = position;
      return finished;
    }
    case kDriveDecay: {
      // params: from, velocity, deceleration. like RCTDecayAnimation the first
      // step counts its start one frame back, and the stop test is the
      // movement over the last whole frame, so sample spacing cannot end a
      // decay that native, stepping once per display frame, would still run.
      if (!node.started) {
        node.from = p[0];
        node.started = true;
        node.start = now - kFrameMs;
      }
      const double deceleration = p[2] >= 0.0 && p[2] < 1.0 ? p[2] : 0.998;
      const double rate = 1.0 - deceleration;
      const double elapsed = now - node.start;
      const double next = node.from + (p[1] / rate) * (1.0 - std::exp(-rate * elapsed));
      const double previous =
          node.from + (p[1] / rate) *
                          (1.0 - std::exp(-rate * std::max(elapsed - kFrameMs, 0.0)));
      driveValue(drive, node.value, external) = next;
      return std::fabs(next - previous) < 0.1;
    }
    case kDriveDelay:
      if (!node.started) {
        node.started = true;
        node.start = now;
      }
      return now - node.start >= p[0];
    case kDriveCss:
      return stepCss(drive, now, external);
    case kDriveTimingLoop:
      return stepTimingLoop(drive, node, p, now, external);
    case kDriveLoop: {
      const int kid = drive.kids[node.firstKid];
      if (stepNode(drive, kid, now, external)) {
        node.count++;
        if (p[0] >= 0.0 && node.count >= p[0]) return true;
        resetNode(drive, kid, node.flag != 0, external);
      }
      return false;
    }
    case kDriveSequence:
      while (node.count < node.kidCount &&
             stepNode(drive, drive.kids[node.firstKid + node.count], now, external)) {
        node.count++;
        if (node.count < node.kidCount) resetNode(drive, drive.kids[node.firstKid + node.count], false, external);
      }
      return node.count >= node.kidCount;
    default: {  // parallel
      bool allDone = true;
      for (int k = 0; k < node.kidCount; k++) {
        if (drive.kidDone[node.firstKid + k]) continue;
        if (stepNode(drive, drive.kids[node.firstKid + k], now, external)) {
          drive.kidDone[node.firstKid + k] = 1;
        } else {
          allDone = false;
        }
      }
      return allDone;
    }
  }
}

}  // namespace

void stepLoupe(double* state, double x, double y, double epochMs) {
  // _UITextMagnifiedGlassLoupeView: a 60 hz display link blends the model
  // center, then UIViewSpringAnimationBehavior retargets its presentation.
  constexpr double frameMs = 1000.0 / 60.0;
  constexpr double epsilon = 1.1920928955078125e-7;
  constexpr double omega = 2.0 * 3.14159265358979323846 / 0.2;
  constexpr double stiffness = omega * omega;
  constexpr double damping = 2.0 * 0.7 * omega;
  const double tick = std::floor(epochMs / frameMs + 1e-7);
  if (state[0] == 0.0) {
    std::fill(state, state + kLoupeStateSize, 0.0);
    state[0] = 1.0;
    state[1] = tick;
    state[12] = epochMs;
    for (int axis = 0; axis < 2; axis++) {
      const double value = axis == 0 ? x : y;
      state[2 + axis] = state[4 + axis] = state[8 + axis] = state[13 + axis] = value;
    }
    return;
  }
  const double elapsed = std::max(0.0, (epochMs - state[12]) / 1000.0);
  for (int axis = 0; axis < 2; axis++) {
    state[4 + axis] = rnSpringAt(state[8 + axis], stiffness, damping, 1.0,
                               state[10 + axis], state[13 + axis], elapsed,
                               &state[6 + axis]);
  }
  const bool modelMoving = std::hypot(x - state[2], y - state[3]) >= epsilon;
  if (tick > state[1]) {
    state[1] = tick;
    if (modelMoving) {
      // a missed display callback does not synthesize intermediate updates.
      state[2] = 0.7 * state[2] + 0.30000000000000004 * x;
      state[3] = 0.7 * state[3] + 0.30000000000000004 * y;
      for (int axis = 0; axis < 2; axis++) {
        state[8 + axis] = state[4 + axis];
        state[10 + axis] = state[6 + axis];
        state[13 + axis] = state[2 + axis];
      }
      state[12] = epochMs;
    }
  }
  const bool springMoving =
      std::hypot(state[4] - state[13], state[5] - state[14]) >= epsilon ||
      std::hypot(state[6], state[7]) >= epsilon;
  state[15] = modelMoving || springMoving ? 1.0 : 0.0;
}

static double stepProgress(double progress, double intervals, double first, double jumps, bool before) {
  const double position = progress * intervals;
  const double step = std::floor(position);
  const double count = step + first - int(before && position == step);
  return std::clamp(count, 0.0, jumps) / jumps;
}

double sampleLinearEasing(std::span<const double> points, double progress, bool before) {
  if (before && progress == points[0]) return points[1];
  const size_t n = points.size() >> 1;
  size_t lo = 0, hi = n;
  while (lo < hi) {
    const auto mid = (lo + hi) >> 1;
    if (progress < points[mid * 2]) hi = mid;
    else lo = mid + 1;
  }
  const size_t r = (lo < 1 ? 1 : lo >= n ? n - 1 : lo) * 2;
  const size_t l = r - 2;
  if (points[l] == points[r])
    return progress < points[l] ? points[l + 1] : points[r + 1];
  return std::lerp(points[l + 1], points[r + 1],
                   (progress - points[l]) / (points[r] - points[l]));
}

size_t cssKeyframeParamCount(std::span<const double> params) {
  if (params.size() < kCssKeyframeHeader) return 0;
  const double count = params[7];
  if (!(count >= 2 && count <= 65536 && count == std::floor(count))) return 0;
  const size_t fixed = kCssKeyframeHeader + size_t(count) * kCssKeyframeStride;
  if (fixed > params.size()) return 0;
  size_t end = fixed;
  for (size_t i = kCssKeyframeHeader; i < fixed; i += kCssKeyframeStride) {
    if (params[i + 2] != kCssLinearStops) continue;
    const double off = params[i + 3], len = params[i + 4];
    if (!(off >= fixed && len >= 4 && off <= params.size() &&
          len <= params.size() - off))
      return 0;
    const auto o = size_t(off), l = size_t(len);
    if (o != off || l != len || (l & 1)) return 0;
    end = std::max(end, o + l);
  }
  return end;
}

static double sampleCssKeyframes(const double* p, double epochMs, bool* settled,
                                 const double* effectEasing = nullptr, bool effectSteps = false,
                                 std::span<const double> effectLinear = {}) {
  const double duration = p[1], iterations = p[2], elapsed = p[8] ? p[6] : epochMs - p[0];
  const int direction = int(p[3]), fill = int(p[4]), count = int(p[7]);
  const bool before = elapsed < 0, after = iterations >= 0 && elapsed >= duration * iterations;
  *settled = after || p[8];
  if ((before && !(fill & 1)) || (after && !(fill & 2))) return p[5];
  const double total = before ? 0 : after ? iterations : duration > 0 ? elapsed / duration : 0;
  const double whole = std::floor(total);
  const double fraction = total - whole;
  const bool completed = after && total > 0 && fraction == 0;
  const double iteration = whole - int(completed);
  const bool reverse = bool(direction & 1) != (bool(direction & 2) && std::fmod(iteration, 2.0) == 1);
  const double progress = completed ? 1 : fraction;
  double directed = reverse ? 1 - progress : progress;
  const bool beforeFlag = (before && !reverse) || (after && reverse);
  if (!effectLinear.empty()) directed = sampleLinearEasing(effectLinear, directed, beforeFlag);
  else if (effectEasing) directed = effectSteps
    ? stepProgress(directed, effectEasing[0], effectEasing[1], effectEasing[2], beforeFlag)
    : sampleCubicBezierEasing(directed, effectEasing[0], effectEasing[1], effectEasing[2], effectEasing[3]);
  const double* left = p + kCssKeyframeHeader;
  const double* last = left + kCssKeyframeStride * (count - 1);
  while (left + kCssKeyframeStride < last && directed >= left[kCssKeyframeStride])
    left += kCssKeyframeStride;
  const double* right = left + kCssKeyframeStride;
  const double span = right[0] - left[0];
  const double local = span > 0 ? (directed - left[0]) / span : (directed < left[0] ? 0 : 1);
  const double eased = left[2] == kCssLinearStops
    ? sampleLinearEasing({p + size_t(left[3]), size_t(left[4])}, local, beforeFlag)
    : left[2] == -1 ? stepProgress(local, left[3], left[4], left[5], beforeFlag)
                   : sampleCubicBezierEasing(local, left[2], left[3], left[4], left[5]);
  return left[1] + (right[1] - left[1]) * eased;
}

double sampleWebKeyframes(const double* p, double time, const double* easing, bool steps,
                          std::span<const double> linear) {
  bool settled = false;
  return sampleCssKeyframes(p, time, &settled, easing, steps, linear);
}

double sampleCurveLeaf(int kind, const double* p, double epochMs, bool* settled) {
  const double elapsed = epochMs - p[0] - (kind == kSpring ? p[8] : 0.0);
  if (kind == kFormSheetSettle) {
#pragma STDC FP_CONTRACT OFF
    // retain the first rest endpoint even if an underdamped tail exits it later.
    *settled = elapsed >= p[8];
    if (*settled) return p[2];
    return p[2] + peach_spring::formSheetSpring(p[1] - p[2], p[5], elapsed, p[3], p[4]).first;
  }
  if (kind == kSpring) {
    *settled = elapsed >= p[7];
    if (elapsed <= 0.0) return p[1];
    if (elapsed >= p[7]) return p[2];
    return rnSpringAt(p[1], p[3], p[4], p[5], p[6], p[2], elapsed / 1000.0, nullptr);
  }
  if (kind == kStepped) {
    *settled = elapsed >= p[3];
    if (elapsed < 0.0) return p[1];
    if (*settled) return p[2];
    return p[1] + (p[2] - p[1]) * stepProgress(elapsed / p[3], p[4], p[5], p[6], false);
  }
  if (kind == kTimed) {
    *settled = elapsed >= p[3];
    if (elapsed <= 0.0) return p[1];
    if (elapsed >= p[3]) return p[2];
    const double eased = sampleCubicBezierEasing(elapsed / p[3], p[4], p[5], p[6], p[7]);
    return p[1] + (p[2] - p[1]) * eased;
  }
  *settled = false;
  const double span = p[3] - p[2];
  if (span == 0.0) return p[1];
  const double progressed = (elapsed / p[4]) * span;
  const double wrapped = std::fmod(p[1] + progressed - p[2], span);
  return p[2] + (wrapped < 0.0 ? wrapped + span : wrapped);
}

double sampleLeaf(int kind, const double* p, double epochMs, bool* settled) {
  if (kind == kCssKeyframes) return sampleCssKeyframes(p, epochMs, settled);
  return sampleCurveLeaf(kind, p, epochMs, settled);
}

double sampleGraphLeaf(int kind, const double* p, double epochMs, bool* settled) {
  return sampleCurveLeaf(kind, p, epochMs, settled);
}

bool leafSettled(int kind, const double* p, double epochMs) {
  if (kind == kLinearLoop) return false;
  const double elapsed = epochMs - p[0];
  if (kind == kSpring) return elapsed - p[8] >= p[7];
  return elapsed >= p[kind == kTimed ? 3 : 8];
}

double interpolateAnimationGraph(double input, const double* inputRange, const double* outputRange,
                                 int length, bool clamp) {
  int at = 0;
  while (at < length - 2 && !(input <= inputRange[at + 1])) ++at;
  const double start = inputRange[at], end = inputRange[at + 1];
  if (start == end) return input <= start ? outputRange[at] : outputRange[at + 1];
  const double progress = (input - start) / (end - start);
  const double applied = clamp && !std::isnan(progress) ? std::max(0.0, std::min(1.0, progress)) : progress;
  return outputRange[at] + (outputRange[at + 1] - outputRange[at]) * applied;
}

double interpolate(double input, const double* inputRange, const double* outputRange,
                   int length, int left, int right) {
  const int i = findRange(input, inputRange, length);
  const int next = length > 1 ? i + 1 : i;
  const double inMin = inputRange[i];
  const double inMax = inputRange[next];
  const double outMin = outputRange[i];
  const double outMax = outputRange[next];
  double result = input;
  if (result < inMin) {
    if (left == kIdentity) return result;
    if (left == kClamp) result = inMin;
  }
  if (result > inMax) {
    if (right == kIdentity) return result;
    if (right == kClamp) result = inMax;
  }
  if (outMin == outMax) return outMin;
  if (inMin == inMax) return input <= inMin ? outMin : outMax;
  if (inMin == -INFINITY) {
    result = -result;
  } else if (inMax == INFINITY) {
    result = result - inMin;
  } else {
    result = (result - inMin) / (inMax - inMin);
  }
  if (outMin == -INFINITY) return -result;
  if (outMax == INFINITY) return result + outMin;
  return result * (outMax - outMin) + outMin;
}

double reanimatedInterpolate(double input, const double* inputRange, const double* outputRange,
                             int length, int left, int right) {
  int segment = length - 1;
  if (!(input > inputRange[length - 1])) {
    int low = 1;
    while (low < segment) {
      const int mid = (low + segment) / 2;
      if (input <= inputRange[mid]) segment = mid;
      else low = mid + 1;
    }
    segment = low;
  }
  const double leftInput = inputRange[segment - 1];
  const double rightInput = inputRange[segment];
  const double leftOutput = outputRange[segment - 1];
  const double rightOutput = outputRange[segment];
  if (rightInput - leftInput == 0) return leftOutput;
  const double progress = (input - leftInput) / (rightInput - leftInput);
  const double value = leftOutput + progress * (rightOutput - leftOutput);
  const double coef = rightOutput >= leftOutput ? 1 : -1;
  const auto beyond = [&](int type) {
    if (type == kIdentity) return input;
    if (type == kClamp) return coef * value < coef * leftOutput ? leftOutput : rightOutput;
    return value;
  };
  if (coef * value < coef * leftOutput) return beyond(left);
  if (coef * value > coef * rightOutput) return beyond(right);
  return value;
}

static double jsRound(double x) {
  double r = std::floor(x);
  if (x - r >= 0.5) r += 1;
  return r == 0 && x < 0 ? -0.0 : r;
}

double roundToIosPixel(double value, double scale) {
  if (scale == 1) return (value > 0 ? 1 : value < 0 ? -1 : value) * jsRound(std::abs(value));
  const double whole = std::floor(value);
  return whole + jsRound((value - whole) * scale) / scale;
}

double roundFrameValue(double value, double scale) {
  const double sign = value > 0 ? 1 : value < 0 ? -1 : value;
  return sign * jsRound(std::abs(value) * scale) / scale;
}

double androidScrollEventOffset(double value, double scale) {
  const double applied = jsRound(value * scale) / scale;
  const double pixels = static_cast<float>(jsRound(applied * scale));
  return static_cast<float>(pixels / static_cast<float>(scale));
}

double interpolateColor(double input, const double* inputRange, const double* stops,
                        int length) {
  const int i = findRange(input, inputRange, length);
  const int next = length > 1 ? i + 1 : i;
  const double progress = segmentProgress(input, inputRange[i], inputRange[next]);
  const double* from = stops + 4 * i;
  const double* to = stops + 4 * next;
  uint32_t channels[4];
  for (int c = 0; c < 4; c++) {
    channels[c] = static_cast<uint32_t>(roundedLowByte(from[c] + (to[c] - from[c]) * progress));
  }
  return static_cast<double>((channels[3] << 24) | (channels[0] << 16) | (channels[1] << 8) |
                             channels[2]);
}

double packColor(double r, double g, double b, double a) {
  const uint32_t red = static_cast<uint32_t>(roundedLowByte(r));
  const uint32_t green = static_cast<uint32_t>(roundedLowByte(g));
  const uint32_t blue = static_cast<uint32_t>(roundedLowByte(b));
  const uint32_t alpha = static_cast<uint32_t>(roundedLowByte(a * 255.0));
  return static_cast<double>((alpha << 24) | (red << 16) | (green << 8) | blue);
}

void buildDrive(Drive& drive, const int32_t*& ints, const double*& doubles) {
  parseNode(drive, ints, doubles);
}

bool stepDrive(Drive& drive, double now, DriveScalar* const* external) { return stepNode(drive, 0, now, external); }
void resetDrive(Drive& drive, bool resetValues, DriveScalar* const* external) { resetNode(drive, 0, resetValues, external); }

}  // namespace peach_motion

namespace peach_kernel_ir {

static bool validSteps(double intervals, double first, double jumps) {
  return intervals >= 1 && intervals <= INT32_MAX && intervals == std::floor(intervals) &&
    (first == 0 || first == 1) && jumps > 0 &&
    (jumps == intervals || jumps == intervals + (first == 1 ? 1 : -1));
}

static bool validCssLeaf(const double* p, int count) {
  if (!(p[1] >= 0 && (p[2] == -1 || p[2] >= 0) &&
        p[3] == std::floor(p[3]) && p[3] >= 0 && p[3] <= 3 &&
        p[4] == std::floor(p[4]) && p[4] >= 0 && p[4] <= 3 &&
        (p[8] == 0 || p[8] == 1))) return false;
  double previous = -1;
  for (int i = 0; i < count; ++i) {
    const double* stop = p + peach_motion::kCssKeyframeHeader + i * peach_motion::kCssKeyframeStride;
    const auto offset = stop[0];
    if (!(offset > previous && offset <= 1) || (!i && offset != 0) ||
        (i + 1 == count && offset != 1)) return false;
    if (stop[2] == peach_motion::kCssLinearStops) {
      const auto* points = p + size_t(stop[3]);
      for (size_t j = 0; j < size_t(stop[4]); j += 2)
        if (!std::isfinite(points[j]) || !std::isfinite(points[j + 1]) ||
            (j && points[j] < points[j - 2])) return false;
    } else if (stop[2] == -1) {
      if (!validSteps(stop[3], stop[4], stop[5])) return false;
    } else if (!(stop[2] >= 0 && stop[2] <= 1 && stop[4] >= 0 && stop[4] <= 1)) return false;
    previous = offset;
  }
  return true;
}

bool validCode(const Kernel& kernel, int inputs) {
  const size_t pool = kernel.pool.size();
  const auto table = [pool](int first, int64_t count) {
    return count >= 1 && first >= 0 && static_cast<uint64_t>(first) + static_cast<uint64_t>(count) <= pool;
  };
  const auto input = [inputs](int slot) { return slot >= 0 && slot < inputs; };
  for (size_t index = 0; index < kernel.code.size(); index++) {
    const Instruction& in = kernel.code[index];
    const auto before = [index](int at) { return at >= 0 && static_cast<size_t>(at) < index; };
    bool ok = false;
    switch (in.op) {
      case kConst: ok = true; break;
      case kInput: ok = input(in.a); break;
      case kAdd: case kSub: case kMul: case kDiv: case kMin: case kMax: case kGt: case kGte:
      case kQuotient: case kPow:
        ok = before(in.a) && before(in.b);
        break;
      case kSelect: case kPresentationSpring: ok = before(in.a) && before(in.b) && before(in.c); break;
      case kExp: case kSin: case kCos: case kNeg: case kSqrt: case kAbs: case kCbrt: ok = before(in.a); break;
      case kSampledCurve: ok = before(in.a) && table(in.b, in.c) && in.imm > 0; break;
      case kLeaf:
        ok = in.a >= peach_motion::kSpring && in.a <= peach_motion::kCssKeyframes &&
             table(in.b, peach_motion::kLeafParams) && input(in.c);
        if (ok && in.a == peach_motion::kCssKeyframes) {
          const double* p = kernel.pool.data() + in.b;
          ok = peach_motion::cssKeyframeParamCount({p, pool - in.b}) && validCssLeaf(p, int(p[7]));
        }
        if (ok && in.a == peach_motion::kStepped) {
          const double* p = kernel.pool.data() + in.b;
          ok = p[3] >= 0 && validSteps(p[4], p[5], p[6]);
        }
        break;
      case kInterpolate: case kReanimatedInterpolate:
        ok = before(in.a) && in.c >= (in.op == kInterpolate ? 1 : 2) && table(in.b, 2 * int64_t{in.c}) &&
             in.imm >= 0 && in.imm < 12 && in.imm == std::floor(in.imm) &&
             static_cast<int>(in.imm) % 4 <= peach_motion::kIdentity;
        break;
      case kMod: ok = before(in.a); break;
      case kIosPixelRound: ok = before(in.a) && in.imm >= 1 && in.imm <= 4; break;
      case kAndroidEventRound: ok = before(in.a) && in.imm > 0 && in.imm <= 5; break;
      case kInterpolateColor:
        ok = before(in.a) && in.c >= 1 && table(in.b, 5 * int64_t{in.c});
        break;
    }
    if (!ok) return false;
  }
  return true;
}

size_t read(const double* words, size_t length, Kernel& out, int inputs) {
  out = {};
  const auto count = [](double v) { return v >= 0 && v <= 65536 && v == std::floor(v); };
  const auto integer = [](double v) { return v >= -2147483648.0 && v <= 2147483647.0 && v == std::floor(v); };
  if (length < kHeaderWords || !count(words[0]) || !count(words[1])) return 0;
  const size_t instructions = static_cast<size_t>(words[0]);
  const size_t total = kHeaderWords + kInstructionWords * instructions + static_cast<size_t>(words[1]);
  if (total > length) return 0;
  out.code.resize(instructions);
  for (size_t i = 0; i < instructions; i++) {
    const double* w = words + kHeaderWords + kInstructionWords * i;
    for (int k = 0; k < 4; k++)
      if (!integer(w[k])) {
        out = {};
        return 0;
      }
    out.code[i] = {static_cast<int32_t>(w[0]), static_cast<int32_t>(w[1]), static_cast<int32_t>(w[2]),
                   static_cast<int32_t>(w[3]), w[4]};
  }
  out.pool.assign(words + kHeaderWords + kInstructionWords * instructions, words + total);
  if (compile(out, inputs)) return total;
  out = {};
  return 0;
}

double presentationSpring(double elapsedMs, double response, double damping) {
  if (elapsedMs <= 0) return 0;
  if (!std::isfinite(elapsedMs) || !std::isfinite(response) || response <= 0 || !std::isfinite(damping) ||
      damping <= 0)
    return 1;
  const double omega = (2 * 3.14159265358979323846) / response;
  const double stiffness = omega * omega;
  const double dampingCoeff = 2 * damping * omega;
  const double targetSeconds = elapsedMs / 1000;
  double value = 0;
  double velocity = 0;
  double t = 0;
  constexpr int kMaxSteps = 6000;
  for (int steps = 0; t < targetSeconds && steps < kMaxSteps; ++steps) {
    peach_spring::stepFluid(1, stiffness, dampingCoeff, value, velocity);
    t += peach_spring::kFluidStepSeconds;
    if (std::abs(1 - value) < 1e-9 && std::abs(velocity) < 1e-9) return 1;
  }
  return value;
}

double sampledCurve(const double* samples, size_t count, double elapsed, double frameMs) {
  const double step = std::isnan(elapsed) ? elapsed : std::max(0.0, elapsed) / frameMs;
  const double index = std::floor(step);
  if (std::isnan(index)) return NAN;
  if (index >= static_cast<double>(count) - 1) return samples[count - 1];
  const auto at = static_cast<size_t>(index);
  return samples[at] + (samples[at + 1] - samples[at]) * (step - index);
}

double evaluateOutOfLine(const Step& s, const double* v, const double* pool, const double* inputs,
                         bool* settled) {
  switch (s.op) {
    case kExp: return std::exp(v[s.a]);
    case kSin: return std::sin(v[s.a]);
    case kCos: return std::cos(v[s.a]);
    case kPresentationSpring: return presentationSpring(v[s.a], v[s.b], v[s.c]);
    case kSampledCurve: return sampledCurve(pool + s.b, s.c, v[s.a], s.imm);
    // Math.pow: a NaN exponent, or 1 or -1 to an infinite power, is NaN where C's pow gives 1
    case kPow: {
      const double a = v[s.a], b = v[s.b];
      return std::isnan(b) || (std::abs(a) == 1.0 && std::isinf(b)) ? NAN : std::pow(a, b);
    }
    case kCbrt: return std::cbrt(v[s.a]);
    case kLeaf: {
      bool done = false;
      const double value = s.d
          ? peach_motion::sampleGraphLeaf(s.a, pool + s.b, inputs[s.c], &done)
          : peach_motion::sampleLeaf(s.a, pool + s.b, inputs[s.c], &done);
      if (!done && settled) *settled = false;
      return value;
    }
  }
  std::abort();
}

bool compile(Kernel& kernel, int inputs, bool graph) {
  kernel.reads.clear();
  kernel.steps.clear();
  kernel.values.assign(kernel.code.size(), 0);
  if (!validCode(kernel, inputs)) return false;
  // an instruction folds when it reads no input slot, directly or through an operand
  std::vector<bool> folds(kernel.code.size());
  for (size_t at = 0; at < kernel.code.size(); at++) {
    const Instruction& in = kernel.code[at];
    Step step{in.op, static_cast<int32_t>(at), in.a, in.b, in.c, 0, in.imm};
    if (graph && (in.op == kSin || in.op == kCos || in.op == kPow || in.op == kLeaf))
      step.d = 1;
    bool constant;
    switch (in.op) {
      case kInput: case kLeaf: constant = false; break;
      case kConst: constant = true; break;
      case kAdd: case kSub: case kMul: case kDiv: case kMin: case kMax: case kGt: case kGte:
      case kQuotient: case kPow:
        constant = folds[in.a] && folds[in.b];
        break;
      case kSelect: case kPresentationSpring: constant = folds[in.a] && folds[in.b] && folds[in.c]; break;
      case kInterpolate: case kReanimatedInterpolate:
        if (graph && in.op == kInterpolate) step.op = kGraphInterpolationStep;
        step.d = static_cast<int>(in.imm) / 4;
        step.imm = static_cast<int>(in.imm) % 4;
        constant = folds[in.a];
        break;
      default: constant = folds[in.a];
    }
    folds[at] = constant;
    if (constant)
      kernel.values[at] = evaluate(step, kernel.values.data(), kernel.pool.data(), nullptr, nullptr);
    else
      (in.op == kInput ? kernel.reads : kernel.steps).push_back(step);
  }
  return true;
}

}  // namespace peach_kernel_ir
