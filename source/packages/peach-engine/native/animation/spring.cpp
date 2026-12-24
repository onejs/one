#include "spring.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "motion.h"

namespace peach_spring {

namespace {

double stiffnessFromOrigamiValue(double value) { return (value - 30.0) * 3.62 + 194.0; }

double dampingFromOrigamiValue(double value) { return (value - 8.0) * 3.0 + 25.0; }

double b3Nobounce(double tension) {
  if (tension <= 18.0)
    return 0.0007 * std::pow(tension, 3) - 0.031 * std::pow(tension, 2) + 0.64 * tension + 1.28;
  if (tension <= 44.0)
    return 0.000044 * std::pow(tension, 3) - 0.006 * std::pow(tension, 2) + 0.36 * tension + 2.0;
  return 0.00000045 * std::pow(tension, 3) - 0.000332 * std::pow(tension, 2) +
         0.1078 * tension + 5.84;
}

// SpringConfig.js fromBouncinessAndSpeed
void fromBouncinessAndSpeed(double bounciness, double speed, Resolved& out) {
  const double b = (bounciness / 1.7 / 20.0) * 0.8;
  const double s = speed / 1.7 / 20.0;
  const double bouncyTension = 0.5 + s * (200.0 - 0.5);
  const double t = 2.0 * b - b * b;
  const double bouncyFriction = t * 0.01 + (1.0 - t) * b3Nobounce(bouncyTension);
  out.stiffness = stiffnessFromOrigamiValue(bouncyTension);
  out.damping = dampingFromOrigamiValue(bouncyFriction);
}

double either(double value, double fallback) { return std::isnan(value) ? fallback : value; }

Sample evaluate(const Resolved& spring, double physicsVelocity, double from, double to,
                double t) {
  double velocity = 0;
  const double position = peach_motion::rnSpringAt(from, spring.stiffness, spring.damping,
                                                   spring.mass, physicsVelocity, to, t, &velocity);
  return {position, velocity, false};
}

}  // namespace

std::pair<double, double> uikitCoefficients(double response, double dampingRatio) {
  const double frequency = 2 * M_PI / response;
  return {frequency * frequency, 4 * M_PI * dampingRatio / response};
}

Resolved resolve(const Input& input) {
  Resolved out;
  out.overshootClamping = !std::isnan(input.overshootClamping) && input.overshootClamping != 0;
  out.restDisplacementThreshold = either(input.restDisplacementThreshold, 0.001);
  out.restSpeedThreshold =
      either(input.restSpeedThreshold, either(input.restVelocityThreshold, 0.001));
  out.initialVelocity = either(input.velocity, 0);
  out.uikitRestEpsilon = input.uikitRestEpsilon;
  out.animationKitScalarEpsilon = input.animationKitScalarEpsilon;
  if (!std::isnan(input.uikitResponse)) {
    const auto [stiffness, damping] = uikitCoefficients(input.uikitResponse, input.uikitRatio);
    out.stiffness = either(input.stiffness, stiffness);
    out.damping = either(input.damping, damping);
    out.mass = either(input.mass, 1);
  } else if (!std::isnan(input.stiffness) || !std::isnan(input.damping) || !std::isnan(input.mass)) {
    out.stiffness = either(input.stiffness, 100);
    out.damping = either(input.damping, 10);
    out.mass = either(input.mass, 1);
  } else if (!std::isnan(input.bounciness) || !std::isnan(input.speed)) {
    fromBouncinessAndSpeed(either(input.bounciness, 8), either(input.speed, 12), out);
    out.mass = 1;
  } else {
    out.stiffness = stiffnessFromOrigamiValue(either(input.tension, 40));
    out.damping = dampingFromOrigamiValue(either(input.friction, 7));
    out.mass = 1;
  }
  return out;
}

bool uikitEnded(double stiffness, double damping, double displacement, double velocity,
                double epsilon) {
  const double scaledVelocity = stiffness != 0 ? (damping / stiffness) * velocity : 0.0;
  return std::hypot(displacement, scaledVelocity) < epsilon;
}

bool atRest(const Resolved& spring, double to, double position, double velocity) {
  if (!std::isnan(spring.animationKitScalarEpsilon)) {
    // animationkit scalars use their nominal epsilon, independent of view
    // bounds
    const double displacement = to - position;
    const double scaledVelocity =
        spring.stiffness != 0 ? (spring.damping / spring.stiffness) * velocity : 0.0;
    return displacement * displacement + scaledVelocity * scaledVelocity <=
           spring.animationKitScalarEpsilon * spring.animationKitScalarEpsilon;
  }
  if (!std::isnan(spring.uikitRestEpsilon))
    return uikitEnded(spring.stiffness, spring.damping, to - position, velocity,
                      spring.uikitRestEpsilon);
  return std::fabs(velocity) <= spring.restSpeedThreshold &&
         (spring.stiffness == 0 || std::fabs(to - position) <= spring.restDisplacementThreshold);
}

Sample step(const Resolved& spring, double physicsVelocity, double from, double to,
            Clock& clock, double now) {
  if (std::isnan(clock.lastTime)) {
    // RCTSpringAnimation starts its clock on its first display-link step: the
    // start position, no rest yet. a JS-driven spring arrives with its start
    // time instead, as SpringAnimation.start sets _lastTime.
    clock.lastTime = now;
    return {from, clock.lastVelocity, false};
  }
  // a rebased host clock behind the last sample: negative time diverges, so
  // hold the spring time and continue from the new timestamp
  if (now < clock.lastTime) {
    clock.lastTime = now;
    const Sample held = evaluate(spring, physicsVelocity, from, to, clock.frameTime);
    clock.lastVelocity = held.velocity;
    return held;
  }
  const double clampedNow = std::fmin(now, clock.lastTime + kMaxStepMs);
  clock.frameTime += (clampedNow - clock.lastTime) / 1000.0;
  const Sample sample = evaluate(spring, physicsVelocity, from, to, clock.frameTime);
  clock.lastTime = now;
  clock.lastVelocity = sample.velocity;
  const double k = spring.stiffness;
  const bool overshooting = spring.overshootClamping && k != 0 &&
                            (from < to ? sample.value > to : sample.value < to);
  if ((overshooting || atRest(spring, to, sample.value, sample.velocity)) && k != 0) {
    clock.lastVelocity = 0;
    return {to, 0, true};
  }
  return sample;
}

Sample stepThrough(const Resolved& spring, double physicsVelocity, double from, double to,
                   Clock& clock, double now) {
  if (!std::isfinite(now) || !std::isfinite(spring.stiffness) || spring.stiffness <= 0) {
    return step(spring, physicsVelocity, from, to, clock, now);
  }
  constexpr int kMaxCatchupSteps = 1024;
  int steps = 0;
  while (!std::isnan(clock.lastTime) && now - clock.lastTime > kMaxStepMs &&
         steps++ < kMaxCatchupSteps) {
    const auto sample = step(spring, physicsVelocity, from, to, clock, clock.lastTime + kMaxStepMs);
    if (sample.done) {
      clock.lastTime = now;
      return sample;
    }
  }
  return step(spring, physicsVelocity, from, to, clock, now);
}

double graphRestMs(const Resolved& spring, double from, double to) {
  // react native judges rest once a frame, so a 16 ms grid finds the frame its
  // stepper stops on; a spring still moving after 30 s builds no graph
  const peach_motion::RNSpringCurve curve(from, spring.stiffness, spring.damping,
                                          spring.mass, spring.initialVelocity, to);
  const auto stops = [&](double ms) {
    double velocity = 0;
    const double position = curve.sample(ms / 1000.0, &velocity);
    if (!std::isfinite(position) || !std::isfinite(velocity)) return -1;
    const bool overshooting =
        spring.overshootClamping && (from < to ? position > to : position < to);
    return overshooting || atRest(spring, to, position, velocity) ? 1 : 0;
  };
  for (double t = 16; t <= 30000; t += 16) {
    const int stop = stops(t);
    if (stop < 0) return __builtin_nan("");
    if (!stop) continue;
    double lower = t - 16, upper = t;
    for (int iteration = 0; iteration < 20; iteration++) {
      const double middle = (lower + upper) / 2;
      if (stops(middle) == 1) upper = middle;
      else lower = middle;
    }
    return upper;
  }
  return __builtin_nan("");
}

double graphDuration(const Resolved& spring, double from, double to,
                     double anchor, double offset, double fixed) {
  const double stiffness = spring.stiffness, damping = spring.damping, mass = spring.mass,
      velocity = spring.initialVelocity;
  if (!std::isfinite(from) || !std::isfinite(to) || !std::isfinite(anchor) ||
      !std::isfinite(offset) || !std::isfinite(stiffness) || stiffness <= 0 ||
      !std::isfinite(damping) || damping <= 0 || !std::isfinite(mass) || mass <= 0 ||
      !std::isfinite(velocity) || (!std::isnan(fixed) && (!std::isfinite(fixed) || fixed < 0)))
    return NAN;
  if (from == to && velocity == 0) return 0;
  return std::isnan(fixed) ? graphRestMs(spring, from, to) : fixed;
}

double formSheetSettleEnd(double anchor, double from, double to, double stiffness,
                          double damping, double velocity, double restDistance,
                          double restSpeed) {
#pragma STDC FP_CONTRACT OFF
  if (!std::isfinite(anchor) || !std::isfinite(from) || !std::isfinite(to) ||
      !std::isfinite(stiffness) || stiffness <= 0 || !std::isfinite(damping) || damping <= 0 ||
      !std::isfinite(velocity) || !std::isfinite(restDistance) || restDistance <= 0 ||
      !std::isfinite(restSpeed) || restSpeed <= 0)
    return __builtin_nan("");
  const double offset = from - to;
  const auto settledAt = [&](double epochMs) {
    const auto sampled = formSheetSpring(offset, velocity, epochMs - anchor, stiffness, damping);
    return std::fabs(sampled.first) <= restDistance && std::fabs(sampled.second) <= restSpeed;
  };
  if (settledAt(anchor)) return anchor;
  // threshold crossings on each monotone piece of the curve and of its speed:
  // an oscillating spring needs every extremum before the decaying tail. for
  // critical damping each is (a + b t) exp(-decay t), otherwise
  // (a cos(frequency t) + b sin(frequency t)) exp(-decay t)
  const double omega = std::sqrt(stiffness);
  const double decay = damping / 2;
  const bool critical = decay == omega;
  const double frequency = std::sqrt(stiffness - decay * decay);
  const double slope = velocity + decay * offset;
  const double coefficients[2][3] = {
      {offset, critical ? slope : slope / frequency, restDistance},
      {velocity, critical ? -decay * slope : -frequency * offset - (decay * slope) / frequency,
       restSpeed}};
  std::vector<double> boundaries{0};
  for (const auto& row : coefficients) {
    const double a = row[0], b = row[1], threshold = row[2];
    const auto sample = [&](double t) {
      return std::exp(-decay * t) *
             (critical ? a + b * t : a * std::cos(frequency * t) + b * std::sin(frequency * t));
    };
    std::vector<double> pieces{0};
    double tail;
    if (critical) {
      const double extremum = (b - decay * a) / (decay * b);
      tail = std::max(1.0, std::isfinite(extremum) ? extremum + 1 : 1);
      while (std::isfinite(tail) &&
             (std::fabs(a) + std::fabs(b) * tail) * std::exp(-decay * tail) > threshold)
        tail *= 2;
      if (!std::isfinite(tail)) return __builtin_nan("");
      if (extremum > 0 && extremum < tail) pieces.push_back(extremum);
    } else {
      const double log = std::log(std::hypot(a, b) / threshold) / decay;
      // an overdamped curve has no frequency: like the typescript it replaced,
      // it finds no rest interval
      if (std::isnan(log) || std::isnan(frequency)) return __builtin_nan("");
      tail = std::max(0.0, log) + 1;
      const double angle =
          std::atan2(frequency * b - decay * a, frequency * a + decay * b);
      double extremum = std::fmod(std::fmod(angle, M_PI) + M_PI, M_PI) / frequency;
      if (extremum == 0) extremum += M_PI / frequency;
      for (; extremum < tail; extremum += M_PI / frequency) pieces.push_back(extremum);
    }
    pieces.push_back(tail);
    boundaries.push_back(tail);
    for (const double target : {-threshold, threshold}) {
      for (size_t index = 1; index < pieces.size(); index++) {
        double lo = pieces[index - 1];
        double hi = pieces[index];
        const double start = sample(lo) - target;
        const double end = sample(hi) - target;
        if (start == 0) boundaries.push_back(lo);
        if (end == 0) boundaries.push_back(hi);
        if ((start < 0) == (end < 0)) continue;
        for (int iteration = 0; iteration < 64; iteration++) {
          const double mid = (lo + hi) / 2;
          if ((sample(mid) - target < 0) == (start < 0)) lo = mid;
          else hi = mid;
        }
        boundaries.push_back((lo + hi) / 2);
      }
    }
  }
  std::sort(boundaries.begin(), boundaries.end());
  for (size_t index = 0; index < boundaries.size(); index++) {
    const double at = anchor + boundaries[index] * 1000;
    const double next =
        anchor + (index + 1 < boundaries.size() ? boundaries[index + 1] : boundaries[index]) * 1000;
    if (!settledAt((at + next) / 2)) continue;
    // round toward the interior of the rest interval at epoch precision
    double lo = at;
    double end = (at + next) / 2;
    for (int iteration = 0; iteration < 64; iteration++) {
      const double mid = (lo + end) / 2;
      if (settledAt(mid)) end = mid;
      else lo = mid;
    }
    return end;
  }
  return __builtin_nan("");
}

}  // namespace peach_spring
