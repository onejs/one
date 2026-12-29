#ifndef PEACH_SPRING_H_
#define PEACH_SPRING_H_

// react native's spring (Libraries/Animated/SpringConfig.js and
// animations/SpringAnimation.js), stepped the way SpringAnimation.onUpdate
// steps it, plus the uikit and animationkit rest tests engine springs end on.
#include <algorithm>
#include <cmath>
#include <utility>

struct peach_service_value;
namespace peach_spring { struct Resolved; }
namespace peach::shell { peach_spring::Resolved resolveDriverSpring(const peach_service_value& config); }

namespace peach_spring {

// SpringAnimation's constructor: stiffness/damping/mass, else bounciness and
// speed, else origami tension and friction, with react native's defaults. an
// absent input is NaN.
struct Input {
  double stiffness, damping, mass, bounciness, speed, tension, friction;
  double velocity, overshootClamping, restDisplacementThreshold, restSpeedThreshold,
      restVelocityThreshold, uikitRestEpsilon, animationKitScalarEpsilon;
  double uikitResponse = __builtin_nan("");
  double uikitRatio = __builtin_nan("");
};

// an absent epsilon is NaN
struct Resolved {
  double stiffness = 100;
  double damping = 10;
  double mass = 1;
  double initialVelocity = 0;
  bool overshootClamping = false;
  double restDisplacementThreshold = 0.001;
  double restSpeedThreshold = 0.001;
  double uikitRestEpsilon = __builtin_nan("");
  double animationKitScalarEpsilon = __builtin_nan("");
};

Resolved resolve(const Input& input);
std::pair<double, double> uikitCoefficients(double response, double dampingRatio);

// swiftui's fluid spring advances position before velocity
inline constexpr double kFluidStepsPerSecond = 300;
inline constexpr double kFluidStepSeconds = 1 / kFluidStepsPerSecond;

// an in-process uikit spring ends on the first tick where
// hypot(displacement, damping / stiffness * velocity) falls below its
// property's epsilon, and presents its target at rest
bool uikitEnded(double stiffness, double damping, double displacement, double velocity,
                double epsilon);

// react native's rest test, or the spring's uikit or animationkit epsilon
bool atRest(const Resolved& spring, double to, double position, double velocity);

// react native Libraries/Animated/animations/SpringAnimation.js, onUpdate MAX_STEPS
inline constexpr double kMaxStepMs = 64.0;

// a sampler's clock: accumulated spring time in seconds, the last sample's
// time (NaN before the first) and velocity
struct Clock {
  double frameTime = 0;
  double lastTime = 0;
  double lastVelocity = 0;
};

struct Sample {
  double value;
  double velocity;
  bool done;
};

// one SpringAnimation.onUpdate at now from `from` toward `to`. the curve
// starts at physicsVelocity: a retargeted spring passes the running one's
// last velocity (SpringAnimation.start's previousAnimation branch)
Sample step(const Resolved& spring, double physicsVelocity, double from, double to,
            Clock& clock, double now);

// a sample after another clock ran the curve while nothing stepped it: no
// frame was late, so it takes all the time to now in steps of at most 64 ms
Sample stepThrough(const Resolved& spring, double physicsVelocity, double from, double to,
                   Clock& clock, double now);

struct Sampler {
  Resolved spring;
  double from, to, velocity;
  Clock clock;
  bool settled = false;

  Sample sample(double now, bool through) {
    // a parked spring can reach rest between display frames, before the
    // owning drive sees a frame timestamp that can retire it.
    if (settled) return {to, 0, true};
    const auto result = through ? stepThrough(spring, velocity, from, to, clock, now)
                                : step(spring, velocity, from, to, clock, now);
    settled = result.done;
    return result;
  }
};

// the first rest of a graph spring sampled from wall time (animation-graph.ts
// createSpringAnimationGraph), NaN when it still moves after 30 seconds
double graphRestMs(const Resolved& spring, double from, double to);
double graphDuration(const Resolved& spring, double from, double to,
                     double anchor, double offset, double fixed);

// mass 1, with displacement and velocity in the same units.
inline std::pair<double, double> formSheetSpring(double offset, double velocity, double elapsedMs,
                                                 double stiffness, double damping) {
#pragma STDC FP_CONTRACT OFF
  const double omega = std::sqrt(stiffness);
  const double zeta = damping / (2.0 * omega);
  const double t = std::max(0.0, elapsedMs) / 1000.0;
  if (zeta == 1.0) {
    const double envelope = std::exp(-omega * t);
    const double slope = velocity + omega * offset;
    const double remaining = envelope * (offset + slope * t);
    return {remaining, envelope * slope - omega * remaining};
  }
  if (zeta < 1.0) {
    const double decay = zeta * omega;
    const double frequency = omega * std::sqrt(1.0 - zeta * zeta);
    const double sine = std::sin(frequency * t);
    const double cosine = std::cos(frequency * t);
    const double amplitude = (velocity + decay * offset) / frequency;
    const double envelope = std::exp(-decay * t);
    const double remaining = envelope * (offset * cosine + amplitude * sine);
    return {remaining,
            envelope * frequency * (amplitude * cosine - offset * sine) - decay * remaining};
  }
  const double spread = std::sqrt(zeta * zeta - 1.0);
  const double slow = -omega * (zeta - spread);
  const double fast = -omega * (zeta + spread);
  const double slowAmplitude = (velocity - fast * offset) / (slow - fast);
  const double slowPart = slowAmplitude * std::exp(slow * t);
  const double fastPart = (offset - slowAmplitude) * std::exp(fast * t);
  return {slowPart + fastPart, slow * slowPart + fast * fastPart};
}

inline double stepFluid(double target, double stiffnessPerMass, double dampingPerMass,
                        double& value, double& velocity) {
#pragma STDC FP_CONTRACT OFF
  constexpr double step = kFluidStepSeconds;
  // the position-first update is stable only while k*h² + 2*c*h < 4.
  // solve that interval exactly when a fast spring exceeds the fixed tick rate.
  if ((stiffnessPerMass * step + 2 * dampingPerMass) * step >= 4) {
    const auto [offset, speed] = formSheetSpring(value - target, velocity, 1000 * step,
                                                 stiffnessPerMass, dampingPerMass);
    value = target + offset;
    velocity = speed;
    return -stiffnessPerMass * offset - dampingPerMass * speed;
  }
  value += velocity * step;
  const double acceleration = stiffnessPerMass * (target - value) - dampingPerMass * velocity;
  velocity += acceleration * step;
  return acceleration;
}

// the epoch after which a form sheet settle's sample stays at rest, NaN when it
// has none
double formSheetSettleEnd(double anchor, double from, double to, double stiffness,
                          double damping, double velocity, double restDistance,
                          double restSpeed);

}  // namespace peach_spring

#endif  // PEACH_SPRING_H_
