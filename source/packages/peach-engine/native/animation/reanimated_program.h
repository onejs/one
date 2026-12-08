#ifndef PEACH_REANIMATED_PROGRAM_H_
#define PEACH_REANIMATED_PROGRAM_H_

#include "kernel.h"
#include <memory>
#include <vector>

namespace peach_reanimated_program {
enum Kind { Timing = 0, Spring, Decay, Delay, Sequence, Repeat, Clamp };
struct Config {
  Kind kind = Timing;
  int reduceMotion = -1;
  double to = 0, duration = 300;
  peach_kernel_ir::Kernel easing;
  int easingOutput = -1;
  double stiffness = 900, damping = 120, mass = 4, dampingRatio = 1;
  double velocity = 0, energyThreshold = 6e-9;
  bool useDuration = false, overshootClamping = false;
  double minimum = -INFINITY, maximum = INFINITY;
  double deceleration = .998, velocityFactor = 1, rubberBandFactor = .6;
  bool rubberBand = false, hasClamp = false, hasMinimum = true, hasMaximum = true;
  double delay = 0, repetitions = 2;
  bool reverse = false;
  std::vector<Config> children;
};

// react-native-reanimated 4.7.1 src/animation: retain onFrame's state and operation order.
struct Animation {
  Config config;
  double current = 0, velocity = 0, lastTimestamp = 0, startTimestamp = 0;
  double startValue = 0, zeta = 0, omega0 = 0, omega1 = 0, initialEnergy = 0;
  double initialVelocity = 0;
  bool finished = false, started = false, springActive = false, skip = false;
  size_t index = 0;
  double reps = 0;
  std::vector<std::shared_ptr<Animation>> children;
  std::shared_ptr<Animation> previous;
  explicit Animation(Config value = {});
  void start(double value, double now, std::shared_ptr<Animation> previous = nullptr, bool reduce = false);
  bool frame(double now);
};
bool read(const double* words, size_t length, Config& out);
}
#endif
