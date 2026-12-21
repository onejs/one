#include "reanimated_program.h"
#include <limits>
#include <utility>

#pragma STDC FP_CONTRACT OFF

namespace peach_reanimated_program {
namespace {
double energy(double displacement, double velocity, double stiffness, double mass) {
  return .5 * stiffness * (displacement * displacement) + .5 * mass * (velocity * velocity);
}
double stiffnessForDuration(double x0, const Config& c, double v0) {
  const auto fraction = [&](double stiffness) {
    const double t = (c.duration * 1.5) / 1000;
    const double w = std::sqrt(stiffness / c.mass) * c.dampingRatio;
    const double x = (x0 + (v0 + x0 * w) * t) * std::exp(-w * t);
    const double v = (x0 + (v0 + x0 * w) * t) * std::exp(-w * t) * -w +
                     (v0 + x0 * w) * std::exp(-w * t);
    const double e0 = energy(x0, v0, stiffness, c.mass);
    if (e0 <= 0) return -c.energyThreshold;
    return energy(x, v, stiffness, c.mass) / e0 - c.energyThreshold;
  };
  double min = std::numeric_limits<double>::epsilon(), max = 8000;
  const double direction = fraction(max) >= fraction(min) ? 1 : -1;
  double current = (max + min) / 2;
  int count = 100;
  while (std::abs(fraction(current)) > c.energyThreshold * 1e-3 && count > 0) {
    --count;
    if (fraction(current) * direction < 0) min = current;
    else max = current;
    current = (min + max) / 2;
  }
  return current;
}
}

Animation::Animation(Config value) : config(std::move(value)) {
  if (config.kind == Spring || config.kind == Decay) velocity = config.velocity;
  for (auto& child : config.children) children.push_back(std::make_shared<Animation>(std::move(child)));
  config.children.clear();
}

void Animation::start(double value, double now, std::shared_ptr<Animation> old, bool reduce) {
  if (config.reduceMotion < 0) config.reduceMotion = reduce;
  finished = false;
  current = value;
  if (config.kind <= Decay && config.reduceMotion) {
    if (config.kind != Decay) current = config.to;
    else {
      velocity = initialVelocity = config.velocity;
      lastTimestamp = startTimestamp = now;
      if (config.hasClamp) {
        if (value < config.minimum) current = config.minimum;
        else if (value > config.maximum) current = config.maximum;
      }
    }
    if (config.kind != Decay) startTimestamp = 0;
    finished = true;
    return;
  }
  if (config.kind == Timing) {
    if (old && old->config.kind == Timing && old->config.to == config.to && old->startTimestamp) {
      startTimestamp = old->startTimestamp;
      startValue = old->startValue;
    } else {
      startTimestamp = now;
      startValue = value;
    }
  } else if (config.kind == Spring) {
    const bool twice = old && old->config.kind == Spring && old->lastTimestamp && old->startTimestamp && old->config.to == config.to;
    const double x0 = twice ? old->startValue : value - config.to;
    startValue = x0;
    velocity = old ? (twice ? old->velocity : (old->config.kind == Spring || old->config.kind == Decay) ? old->velocity + config.velocity : 0) : config.velocity;
    if (!velocity || std::isnan(velocity)) velocity = 0;
    if ((config.to > value && velocity < 0) || (config.to < value && velocity > 0)) velocity = 0;
    skip = config.stiffness <= 0 || config.damping <= 0 || config.dampingRatio <= 0 ||
           config.mass <= 0 || config.energyThreshold <= 0 || config.duration <= 0 ||
           (config.minimum && config.maximum && config.minimum > config.maximum);
    if (twice) {
      zeta = old->zeta; omega0 = old->omega0; omega1 = old->omega1;
    } else {
      if (!skip && config.useDuration) config.stiffness = stiffnessForDuration(x0, config, velocity);
      zeta = skip ? 0 : config.useDuration ? config.dampingRatio :
          config.damping / (2 * std::sqrt(config.stiffness * config.mass));
      omega0 = skip ? 0 : std::sqrt(config.stiffness / config.mass);
      omega1 = zeta < 1 ? omega0 * std::sqrt(1 - zeta * zeta) : 0;
      if (config.hasClamp && x0 != 0) {
        const double first = x0 <= 0 ? config.minimum : config.maximum;
        const double second = x0 <= 0 ? config.maximum : config.minimum;
        if (x0 <= 0 ? config.hasMaximum : config.hasMinimum) zeta = std::max(zeta, std::abs(std::log(std::abs((second - config.to) / x0)) / M_PI));
        if (x0 <= 0 ? config.hasMinimum : config.hasMaximum) zeta = std::max(zeta, std::abs(std::log(std::abs((first - config.to) / x0)) / (2 * M_PI)));
      }
    }
    initialEnergy = energy(x0, config.velocity, config.stiffness, config.mass);
    lastTimestamp = old && old->lastTimestamp ? old->lastTimestamp : now;
    startTimestamp = twice ? old->startTimestamp : now;
  } else if (config.kind == Decay) {
    velocity = initialVelocity = config.velocity;
    lastTimestamp = startTimestamp = now;
  } else if (config.kind == Delay) {
    startTimestamp = now;
    started = false;
    previous = old.get() == this ? old->previous : std::move(old);
  } else if (config.kind == Sequence) {
    if (children.empty()) { current=0; finished=true; return; }
    index = 0;
    for (auto& child : children) if (child->config.reduceMotion < 0) child->config.reduceMotion = config.reduceMotion;
    while (index + 1 < children.size() && children[index]->config.reduceMotion) ++index;
    children[index]->start(value, now, old ? old : children.back());
  } else if (config.kind == Repeat) {
    if (children.empty()) { finished = true; return; }
    startValue = value;
    reps = 0;
    if (config.reduceMotion && config.reverse && (config.repetitions <= 0 || std::fmod(config.repetitions, 2) == 0)) finished = true;
    else children[0]->start(value, now, old, config.reduceMotion);
  } else if (config.kind == Clamp) {
    if (children.empty()) { finished = true; return; }
    const auto before = old && old->config.kind == Clamp && !old->children.empty() ? old->children[0] : nullptr;
    children[0]->start(before && before->current ? before->current : value, now, before);
  }
}

bool Animation::frame(double now) {
  if (finished) return true;
  auto& c = config;
  if (c.kind == Timing) {
    double runtime = now - startTimestamp;
    if (runtime < 0) { startTimestamp = now; runtime = 0; }
    if (runtime >= c.duration) { startTimestamp = 0; current = c.to; return finished = true; }
    const double progress = std::min(std::max(runtime / c.duration, 0.), 1.);
    double eased;
    if (c.easing.code.empty()) eased = progress < .5 ? ((progress * 2) * (progress * 2)) / 2 : 1 - (((1 - progress) * 2) * ((1 - progress) * 2)) / 2;
    else { peach_kernel_ir::run(c.easing, &progress); eased = c.easing.values[c.easingOutput]; }
    current = startValue + (c.to - startValue) * eased;
  } else if (c.kind == Spring) {
    if (skip) { current = c.to; lastTimestamp = 0; return finished = true; }
    const double dt = std::min(std::max(now - lastTimestamp, 0.), 64.);
    lastTimestamp = now;
    const double t = dt / 1000, v0 = velocity, x0 = current - c.to;
    if (zeta < 1 && omega1 > 0) {
      const double sin1 = std::sin(omega1 * t), cos1 = std::cos(omega1 * t);
      const double envelope = std::exp(-zeta * omega0 * t);
      const double frag = envelope * (sin1 * ((v0 + zeta * omega0 * x0) / omega1) + x0 * cos1);
      current = c.to + frag;
      velocity = -zeta * omega0 * frag + envelope * (cos1 * (v0 + zeta * omega0 * x0) - omega1 * x0 * sin1);
    } else {
      const double envelope = std::exp(-omega0 * t);
      current = c.to + envelope * (x0 + (v0 + omega0 * x0) * t);
      velocity = envelope * -omega0 * (x0 + (v0 + omega0 * x0) * t) + envelope * (v0 + omega0 * x0);
    }
    const double left = startValue >= 0 ? c.to : c.to + startValue;
    const bool overshoot = c.overshootClamping && (current < left || current > left + std::abs(startValue));
    if (overshoot || initialEnergy == 0 || energy(c.to - current, velocity, c.stiffness, c.mass) / initialEnergy <= c.energyThreshold) {
      velocity = 0; current = c.to; lastTimestamp = 0; finished = true;
    }
  } else if (c.kind == Decay) {
    const double dt = std::min(std::max(now - lastTimestamp, 0.), 64.);
    const double bound = std::abs(current - c.minimum) < std::abs(current - c.maximum) ? c.minimum : c.maximum;
    const double derivative = c.rubberBand && (current < c.minimum || current > c.maximum) ? current - bound : 0;
    const double v = velocity * std::exp(-(1 - c.deceleration) * (now - startTimestamp) * .1) - derivative * (c.rubberBand ? c.rubberBandFactor : 0);
    if (c.rubberBand) {
      if (std::abs(derivative) > .1) springActive = true;
      else if (springActive) { current = bound; return finished = true; }
      else if (std::abs(v) < 1) return finished = true;
    }
    current = current + (v * c.velocityFactor * dt) / 1000;
    velocity = v;
    lastTimestamp = now;
    if (!c.rubberBand) {
      if (c.hasClamp && initialVelocity < 0 && current <= c.minimum) { current = c.minimum; return finished = true; }
      if (c.hasClamp && initialVelocity > 0 && current >= c.maximum) { current = c.maximum; return finished = true; }
      finished = std::abs(v) < 1;
    }
  } else if (c.kind == Delay) {
    if (children.empty()) return finished = true;
    if (now - startTimestamp >= c.delay || c.reduceMotion) {
      if (!started) { children[0]->start(current, now, previous, c.reduceMotion); previous.reset(); started = true; }
      finished = children[0]->frame(now);
      current = children[0]->current;
    } else if (previous) {
      const bool done = previous->finished || previous->frame(now);
      current = previous->current;
      if (done) previous.reset();
    }
  } else if (c.kind == Sequence) {
    if (index >= children.size()) return finished = true;
    const auto& child = children[index];
    const bool done = child->frame(now);
    current = child->current;
    if (done) {
      ++index;
      while (index + 1 < children.size() && children[index]->config.reduceMotion) ++index;
      if (index < children.size()) children[index]->start(current, now, child);
      else finished = true;
    }
  } else if (c.kind == Repeat) {
    if (children.empty()) return finished = true;
    const auto& child = children[0];
    const bool done = child->frame(now);
    current = child->current;
    if (done) {
      ++reps;
      if (c.reduceMotion || (c.repetitions > 0 && reps >= c.repetitions)) return finished = true;
      const double from = c.reverse ? child->current : startValue;
      if (c.reverse) { child->config.to = startValue; startValue = from; }
      child->start(from, now, child->previous);
    }
  } else if (c.kind == Clamp) {
    if (children.empty()) return finished = true;
    finished = children[0]->frame(now);
    const double value = children[0]->current;
    current = c.maximum < value ? c.maximum : c.minimum > value ? c.minimum : value;
  }
  return finished;
}
}

namespace peach_reanimated_program {
namespace {
bool integer(double n, double min, double max) { return std::isfinite(n) && n >= min && n <= max && std::floor(n) == n; }
bool decode(const double*& p, const double* end, Config& c, int depth) {
  if (depth > 64 || end - p < 25) return false;
  const double* h = p; p += 25;
  if (!integer(h[0], Timing, Clamp) || !integer(h[1], -1, 1) || !integer(h[22], 0, 1024) || !integer(h[23], 0, end-p)) return false;
  for (int i=2;i<22;++i) if ((i == 13 || i == 14) ? std::isnan(h[i]) : !std::isfinite(h[i])) return false;
  for (int i : {10,11,17,21}) if (!integer(h[i],0,1)) return false;
  c.kind = static_cast<Kind>(h[0]); c.reduceMotion = h[1];
  c.to=h[2]; c.duration=h[3]; c.stiffness=h[4]; c.damping=h[5]; c.mass=h[6]; c.dampingRatio=h[7];
  c.velocity=h[8]; c.energyThreshold=h[9]; c.useDuration=h[10]; c.overshootClamping=h[11];
  if (!integer(h[12],0,7)) return false;
  const int clampFlags=h[12];
  c.hasMinimum=clampFlags&2; c.hasMaximum=clampFlags&4;
  c.hasClamp=clampFlags&1; c.minimum=h[13]; c.maximum=h[14]; c.deceleration=h[15]; c.velocityFactor=h[16];
  c.rubberBand=h[17]; c.rubberBandFactor=h[18]; c.delay=h[19]; c.repetitions=h[20]; c.reverse=h[21];
  const size_t count=h[22], words=h[23];
  if ((c.kind <= Decay && count) || (c.kind >= Delay && c.kind != Sequence && count != 1)) return false;
  if (c.kind == Decay && (c.velocityFactor <= 0 || (c.rubberBand && !c.hasClamp))) return false;
  if (!integer(h[24],-1,65535)) return false;
  c.easingOutput=h[24];
  if (words) {
    if (c.kind != Timing || peach_kernel_ir::read(p,words,c.easing) != words || c.easing.code.empty() || c.easingOutput < 0 || c.easingOutput >= static_cast<int>(c.easing.code.size())) return false;
    p += words;
  }
  c.children.resize(count);
  for (auto& child : c.children) if (!decode(p,end,child,depth+1)) return false;
  return true;
}
}
bool read(const double* words, size_t length, Config& out) {
  if (!words) return false;
  Config decoded;
  const double* cursor=words;
  if (!decode(cursor,words+length,decoded,0) || cursor != words+length) return false;
  out=std::move(decoded); return true;
}
}
