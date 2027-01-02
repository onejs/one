#include "scroll_physics.h"
#include "../host_now.h"
#include "../trace.h"

#include <utility>
#include <array>
#include <cmath>

namespace peach::scroll {
namespace {

// javascript's Math semantics where they differ from <cmath>: NaN propagates
// through min and max, round takes halves toward +infinity, sign keeps zero
// Math.min and Math.max, which order -0 below +0
double jmin(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}
double jmax(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}
double clamp(double value, double min, double max) { return jmax(min, jmin(max, value)); }
double jround(double value) {
  const double floor = std::floor(value);
  return value - floor >= 0.5 ? floor + 1 : floor;
}
double jsign(double value) { return value > 0 ? 1 : value < 0 ? -1 : value; }
double fround(double value) { return static_cast<double>(static_cast<float>(value)); }

constexpr double kPi = 3.141592653589793;
constexpr double kIosDecelerationStopSpeed = 10;
constexpr double kIosReaimMinSpeed = 250;
constexpr double kIosShortReaimRate = 0.985;
constexpr double kPagingSnapVelocity = 200;
constexpr double kIosPagingDirectedSpeed = 0.3;
constexpr double kIosPagingRestSpeed = 0.01;
constexpr double kIosPagingCrossingSpeed = 0.1;
constexpr double kIosPagingNudgeSpeed = 0.5;
constexpr double kAndroidEdgeStiffness = 124, kAndroidEdgeDamping = 22.5;
constexpr double kIosEdgeBounceDecayPerMs = 0.01005;
constexpr double kCollapseBandExpandOmega = 12.7, kCollapseBandCollapseOmega = 15.5;
constexpr double kSpringPositionEpsilon = 0.5, kSpringVelocityEpsilon = 10;
constexpr double kViewAlignedProjectionFraction = 0.255;
constexpr double kDefaultIosFrameMs = 1000.0 / 60;
constexpr double kRestingLimitMs = 30000;

double ios_momentum_period() {
  const double interval = peach::currentFrameRefreshIntervalMs();
  return interval > 0 && interval < 1000.0 / 90 ? 1000.0 / 120 : kDefaultIosFrameMs;
}

double androidDecelerationRate() {
  static const double rate = std::log(0.78) / std::log(0.9);
  return rate;
}
constexpr double kAndroidFlingInflexion = 0.35;
constexpr double kAndroidStartTension = 0.5, kAndroidEndTension = 1;
constexpr double kAndroidSplineP1 = kAndroidStartTension * kAndroidFlingInflexion;
constexpr double kAndroidSplineP2 = 1 - kAndroidEndTension * (1 - kAndroidFlingInflexion);
constexpr int kAndroidSplineSamples = 100;
// density cancels in logical points, leaving the 160 dpi coefficient
constexpr double kAndroidPhysicalCoefficient = 9.80665 * 39.37 * 160 * 0.84;

std::array<double, kAndroidSplineSamples + 1> createAndroidSpline() {
  std::array<double, kAndroidSplineSamples + 1> position{};
  double xMin = 0;
  for (int i = 0; i < kAndroidSplineSamples; i++) {
    const double alpha = static_cast<double>(i) / kAndroidSplineSamples;
    double xMax = 1, x = 0, coefficient = 0;
    while (true) {
      x = xMin + (xMax - xMin) / 2;
      coefficient = 3 * x * (1 - x);
      const double tx = coefficient * ((1 - x) * kAndroidSplineP1 + x * kAndroidSplineP2) + x * x * x;
      if (std::fabs(tx - alpha) < 1e-5) break;
      if (tx > alpha) xMax = x;
      else xMin = x;
    }
    position[i] = coefficient * ((1 - x) * kAndroidStartTension + x) + x * x * x;
  }
  position[kAndroidSplineSamples] = 1;
  return position;
}

const std::array<double, kAndroidSplineSamples + 1> kAndroidSpline = createAndroidSpline();

MomentumStep step(const MomentumState& state, bool done = false) {
  MomentumStep result;
  result.state = state;
  result.done = done;
  return result;
}

Edge absorbedEdge(const MomentumState& state, Edge edge) {
  const bool outward = edge == Edge::start ? state.velocity < 0 : state.velocity > 0;
  return state.driver.kind == Physics::Kind::android_over_scroller && outward ? edge : Edge::none;
}

MomentumStep clampedStep(const MomentumState& from, double offset, Edge edge) {
  MomentumStep result = step(from, true);
  result.clamped = true;
  result.absorbed_edge = absorbedEdge(from, edge);
  result.absorbed_velocity = result.absorbed_edge == Edge::none ? 0 : std::fabs(from.velocity);
  result.state.offset = offset;
  result.state.velocity = 0;
  result.state.bouncing = false;
  return result;
}

bool hasInterval(const MomentumConfig& config) {
  return config.snap_to_interval && std::isfinite(*config.snap_to_interval) && *config.snap_to_interval > 0;
}

std::optional<double> configuredSnapTarget(double offset, double velocity, double projected,
                                           const MomentumConfig& config, bool android) {
  const auto& offsets = config.snap_to_offsets;
  const bool css = config.snap_to_alignment == SnapAlignment::css;
  if ((css || config.view_aligned_snap) && !offsets.empty()) {
    const double aimed = clamp(css ? projected : offset + kViewAlignedProjectionFraction * (projected - offset),
                               config.min, config.max);
    double nearest = css ? clamp(offsets[0], config.min, config.max) : offsets[0];
    for (double candidate : offsets) {
      if (!std::isfinite(candidate)) continue;
      const double snap = clamp(candidate, config.min, config.max);
      if (std::fabs(snap - aimed) < std::fabs(nearest - aimed)) nearest = snap;
    }
    return clamp(nearest, config.min, config.max);
  }
  if (!offsets.empty()) {
    const bool pinned = config.disable_interval_momentum && android;
    const double target = clamp(pinned ? offset : projected, config.min, config.max);
    double smaller = config.min, larger = config.max;
    for (double candidate : offsets) {
      if (!std::isfinite(candidate)) continue;
      const double snap = clamp(candidate, config.min, config.max);
      if (snap <= target && snap > smaller) smaller = snap;
      if (snap >= target && snap < larger) larger = snap;
    }
    const double first = offsets.front(), last = offsets.back();
    const std::optional<double> freeTarget = pinned ? std::optional<double>(target) : std::nullopt;
    if (!config.snap_to_end && target >= last) {
      return offset >= last ? freeTarget : std::optional<double>(clamp(last, config.min, config.max));
    }
    if (!config.snap_to_start && target <= first) {
      return offset <= first ? freeTarget : std::optional<double>(clamp(first, config.min, config.max));
    }
    if (velocity > 0) return larger;
    if (velocity < 0) return smaller;
    return target - smaller < larger - target ? smaller : larger;
  }
  if (!hasInterval(config)) return std::nullopt;
  const double interval = *config.snap_to_interval;
  const double target = clamp(config.disable_interval_momentum ? offset : projected, config.min, config.max);
  const double alignment = config.snap_to_alignment == SnapAlignment::center ? config.page_size * 0.5 + interval * 0.5
                           : config.snap_to_alignment == SnapAlignment::end  ? config.page_size
                                                                             : 0;
  const double fractional = (target + alignment) / interval;
  const double index = velocity > 0 ? std::ceil(fractional) : velocity < 0 ? std::floor(fractional) : jround(fractional);
  return clamp(index * interval - alignment, config.min, config.max);
}

MomentumState sampleAndroidOverScroller(const MomentumState& state, double dtMs) {
  MomentumState next = state;
  const Driver& driver = state.driver;
  const double safeDt = std::isfinite(dtMs) && dtMs > 0 ? dtMs : 0;
  const double elapsed = clamp(driver.elapsed_ms + safeDt, 0, driver.duration_ms);
  next.driver.elapsed_ms = elapsed;
  if (!std::isfinite(driver.duration_ms) || driver.duration_ms <= 0) {
    next.velocity = 0;
    return next;
  }
  const double progress = clamp(elapsed / driver.duration_ms, 0, 1);
  const double index = std::floor(kAndroidSplineSamples * progress);
  double distanceCoefficient = 1, velocityCoefficient = 0;
  if (std::isfinite(index) && index >= 0 && index < kAndroidSplineSamples) {
    const int i = static_cast<int>(index);
    const double before = index / kAndroidSplineSamples;
    const double after = (index + 1) / kAndroidSplineSamples;
    velocityCoefficient = (kAndroidSpline[i + 1] - kAndroidSpline[i]) / (after - before);
    distanceCoefficient = kAndroidSpline[i] + (progress - before) * velocityCoefficient;
  }
  next.offset = driver.start_offset + distanceCoefficient * driver.distance;
  next.velocity = (velocityCoefficient * driver.distance * 1000) / driver.duration_ms;
  return next;
}

double uikitExponentialFactor(double exponent) {
  return exponent >= -0.5 ? 1 + exponent + (exponent * exponent) / 2 : std::exp(exponent);
}

MomentumState advanceIosDeceleration(const MomentumState& state, double rate, double multiplier, double dtMs) {
  const double safeRate = std::isfinite(rate) && rate > 0 && rate <= 1 ? rate : 0.998;
  const double safeDt = std::isfinite(dtMs) && dtMs > 0 ? dtMs : 0;
  const double decay = uikitExponentialFactor(std::log(safeRate) * safeDt);
  const double distanceFactor = safeRate == 1 ? safeDt : (safeRate * (1 - decay)) / (1 - safeRate);
  MomentumState next = state;
  next.driver.elapsed_ms = state.driver.elapsed_ms + safeDt;
  next.velocity = state.velocity * decay;
  next.offset = state.offset + (multiplier * state.velocity * distanceFactor) / 1000;
  return next;
}

MomentumStep advanceIosEdgeBounce(const MomentumState& state, double rate, double dtMs, double edge) {
  const double safeRate = std::isfinite(rate) && rate > 0 && rate <= 1 ? rate : 0.998;
  const double safeDt = std::isfinite(dtMs) && dtMs > 0 ? dtMs : 0;
  const double deceleration = uikitExponentialFactor(std::log(safeRate) * safeDt);
  const double edgeDecay = uikitExponentialFactor(-kIosEdgeBounceDecayPerMs * safeDt);
  const double distanceFactor = safeRate == 1 ? safeDt : (safeRate * (1 - deceleration)) / (1 - safeRate);
  const double offset = edge + edgeDecay * (state.offset - edge + (distanceFactor * state.velocity) / 1000);
  const double velocity = state.velocity * deceleration * edgeDecay;
  const bool crossedEdge = state.offset != edge && (state.offset - edge) * (offset - edge) <= 0;
  const bool done = crossedEdge || (std::fabs(offset - edge) < kSpringPositionEpsilon &&
                                    std::fabs(velocity) < kIosDecelerationStopSpeed);
  MomentumStep result = step(state, done);
  result.state.offset = done ? edge : offset;
  result.state.velocity = done ? 0 : velocity;
  result.state.bouncing = !done;
  return result;
}

bool settlesByIosPaging(const MomentumState& state, const MomentumConfig& config) {
  return state.driver.kind == Physics::Kind::ios_exponential && config.paging_enabled && config.page_size > 0 &&
         config.snap_to_offsets.empty() && !hasInterval(config);
}

std::optional<PagingSettle> selectIosPagingSettle(double offset, double panVelocity, const MomentumConfig& config) {
  const double pageSize = config.page_size;
  if (std::fmod(offset, pageSize) == 0) return std::nullopt;
  const double speed = panVelocity / 1000;
  const double position = offset / pageSize;
  const double page = speed > kIosPagingDirectedSpeed    ? std::ceil(position)
                      : speed < -kIosPagingDirectedSpeed ? std::floor(position)
                      : offset >= config.max             ? std::ceil(position)
                                                         : std::floor(position + 0.5);
  PagingSettle settle;
  settle.target = clamp(page * pageSize, config.min, config.max);
  settle.direction = speed > kIosPagingDirectedSpeed                                    ? 1
                     : speed < -kIosPagingDirectedSpeed || settle.target < offset       ? -1
                     : speed == 0                                                       ? 0
                                                                                        : 1;
  settle.range = {config.min, config.max};
  return settle;
}

MomentumStep advanceIosPaging(const MomentumState& current, double dtMs, const MomentumConfig& config) {
  MomentumState state = current;
  std::optional<PagingSettle> settle =
      current.paging ? current.paging : selectIosPagingSettle(current.offset, current.release_pan_velocity, config);
  if (settle && (settle->range.min != config.min || settle->range.max != config.max)) {
    MomentumState ranged = current;
    ranged.paging = *settle;
    ranged.paging->range = {config.min, config.max};
    state = rebase_momentum(ranged, clamp(current.offset, config.min, config.max));
    settle = state.paging;
  }
  if (!settle) {
    MomentumStep result = step(state, true);
    result.state.velocity = 0;
    result.state.bouncing = false;
    return result;
  }
  const double steps = std::isfinite(dtMs) ? jmin(std::trunc(dtMs), 1000.0) : 0;
  if (steps < 1) {
    MomentumStep result = step(state);
    result.state.paging = settle;
    return result;
  }
  const double width = jmin(config.bounds_width, 1024);
  const double pull = (25280 - 13 * width) / 70400000;
  const double friction = (680640 + 7 * width) / 704000;
  const double start = state.offset;
  double position = start, velocity = state.velocity / 1000, distance = 0;
  for (double i = 0; i < steps; i++) {
    distance = settle->target - position;
    velocity = (velocity + distance * pull) * friction;
    position += velocity;
  }
  const double scale =
      std::isfinite(config.pixel_scale) && config.pixel_scale > 0 ? config.pixel_scale : 1;
  double offset = round_to_ios_pixel(position, scale);
  if (offset != settle->target && offset == start && std::fabs(velocity) < kIosPagingNudgeSpeed) {
    offset = round_to_ios_pixel(offset + (distance < 0 ? -1 : 1) / scale, scale);
  }
  const bool crossed = settle->direction > 0   ? start <= settle->target && offset > settle->target
                       : settle->direction < 0 ? start >= settle->target && offset < settle->target
                                               : false;
  const bool done =
      (std::fabs(velocity) < kIosPagingRestSpeed && std::fabs(distance) <= 1 &&
       std::fabs(offset - settle->target) < 5) ||
      (!config.allows_overscroll && (offset < config.min || offset > config.max)) ||
      (crossed && std::fabs(velocity) < kIosPagingCrossingSpeed);
  MomentumStep result = step(state, done);
  result.state.offset = done ? clamp(settle->target, config.min, config.max) : offset;
  result.state.velocity = done ? 0 : velocity * 1000;
  result.state.bouncing = !done && (offset < config.min || offset > config.max);
  result.state.paging = settle;
  return result;
}

}  // namespace

double consume_nested_delta(std::vector<NestedScrollOffset>& chain, double delta) {
  if (!std::isfinite(delta) || delta == 0) return std::isfinite(delta) ? delta : 0;
  double unconsumed = delta;
  for (size_t index = 0; index < chain.size() && unconsumed != 0; index++) {
    NestedScrollOffset& entry = chain[index];
    const double min = std::isfinite(entry.min) ? entry.min : 0;
    const double max = jmax(min, std::isfinite(entry.max) ? entry.max : min);
    const double offset = clamp(std::isfinite(entry.offset) ? entry.offset : min, min, max);
    const double next = clamp(offset + unconsumed, min, max);
    unconsumed -= next - offset;
    entry.offset = next;
  }
  return unconsumed;
}

double ModelOffset::settle(double before, double offset, double max, double scale, bool final_layout, bool last, uint64_t pass) {
  const auto same = [scale](double a, double b) { return std::round(a * scale) == std::round(b * scale); };
  if (final_layout) {
    if (offset < before && !same(offset, before) && same(offset, max)) {
      growing = Rest{before, offset, offset};
      grew = pass;
    }
  } else {
    if (std::exchange(moved, false) && offset < before) rest = {before, before, before};
    if (const auto grown = std::exchange(growing, std::nullopt); grown && pass == grew + 1 && same(grown->shown, before))
      rest = grown;
  }
  if (rest && !same(rest->shown, before)) rest.reset();
  if (!rest) return offset;
  const double reached = std::max(offset, std::min(rest->target, max));
  rest->shown = reached;
  if (!final_layout && (last || same(reached, rest->end))) rest.reset();
  return reached;
}

AndroidFling android_over_scroller_fling(double velocity, double friction) {
  const double speed = std::fabs(velocity);
  if (speed == 0 || !std::isfinite(speed) || friction <= 0 || !std::isfinite(friction)) return {};
  const double deceleration = std::log((kAndroidFlingInflexion * speed) / (friction * kAndroidPhysicalCoefficient));
  const double decelerationMinusOne = androidDecelerationRate() - 1;
  const double distance = friction * kAndroidPhysicalCoefficient *
                          std::exp((androidDecelerationRate() / decelerationMinusOne) * deceleration);
  return {jsign(velocity) * distance, 1000 * std::exp(deceleration / decelerationMinusOne)};
}

MomentumState create_momentum(double offset, double velocity, Physics physics, double release_pan_velocity,
                              bool bouncing, double fast_scroll_multiplier) {
  MomentumState state;
  state.offset = offset;
  state.velocity = velocity;
  state.bouncing = bouncing;
  state.release_pan_velocity = release_pan_velocity;
  state.driver.kind = physics.kind;
  if (physics.kind == Physics::Kind::android_over_scroller) {
    const AndroidFling fling = android_over_scroller_fling(velocity, physics.value);
    state.driver.start_offset = offset;
    state.driver.duration_ms = fling.duration_ms;
    state.driver.distance = fling.distance;
  } else {
    state.driver.deceleration_rate = physics.value;
    state.driver.fast_scroll_multiplier = fast_scroll_multiplier;
  }
  return state;
}

MomentumState rebase_momentum(const MomentumState& state, double offset, bool preserve_target) {
  MomentumState next = state;
  next.offset = offset;
  if (preserve_target) {
    if (next.snap_target) *next.snap_target += offset - state.offset;
  } else {
    next.velocity = state.snap_omega ? 0 : state.velocity;
    next.snap_target.reset();
    next.snap_omega.reset();
  }
  if (state.driver.kind == Physics::Kind::android_over_scroller) {
    next.driver.start_offset = state.driver.start_offset + (offset - state.offset);
  } else if (next.paging) {
    next.paging->target = state.paging->target + (offset - state.offset);
  }
  return next;
}

double projected_offset(const MomentumState& state) {
  if (state.driver.kind == Physics::Kind::android_over_scroller) {
    return state.driver.start_offset + state.driver.distance;
  }
  const double rate = state.driver.deceleration_rate;
  if (!std::isfinite(rate) || rate <= 0 || rate >= 1) return state.offset;
  const double speedPastStop = jmax(0, std::fabs(state.velocity) - kIosDecelerationStopSpeed);
  return state.offset + (state.driver.fast_scroll_multiplier * jsign(state.velocity) * speedPastStop) /
                            (-1000 * std::log(rate));
}

bool ios_delegate_moves_target(const MomentumState& state, double target, Range range) {
  return target != clamp(projected_offset(state), range.min, range.max);
}

MomentumState reaim_ios_momentum(const MomentumState& state, double target) {
  if (state.driver.kind != Physics::Kind::ios_exponential) return state;
  const double multiplier =
      std::isfinite(state.driver.fast_scroll_multiplier) && state.driver.fast_scroll_multiplier > 0
          ? state.driver.fast_scroll_multiplier
          : 1;
  const double distance = target - state.offset;
  const double unscaledDistance = distance / multiplier;
  const double stopVelocity = (state.velocity < 0 ? -1 : 1) * kIosDecelerationStopSpeed;
  const double rate =
      std::isfinite(state.driver.deceleration_rate) && state.driver.deceleration_rate > 0 &&
              state.driver.deceleration_rate < 1
          ? state.driver.deceleration_rate
          : 0.998;
  const double projectedDistance = projected_offset(state) - state.offset;
  const bool fallsShort = projectedDistance != 0 && distance != 0 && unscaledDistance != 0 &&
                          (projectedDistance > 0 ? distance < projectedDistance : distance > projectedDistance);
  double decelerationRate = rate, velocity;
  if (fallsShort) {
    velocity = state.velocity;
    decelerationRate = jmin(0.999, std::exp(-((velocity - stopVelocity) / (1000 * unscaledDistance))));
  } else {
    velocity = stopVelocity - 1000 * unscaledDistance * std::log(rate);
    if (std::fabs(velocity) < kIosReaimMinSpeed) {
      decelerationRate = kIosShortReaimRate;
      velocity = stopVelocity - 1000 * unscaledDistance * std::log(decelerationRate);
    }
  }
  MomentumState next = state;
  next.velocity = velocity;
  next.snap_target = target;
  next.snap_omega.reset();
  next.driver.deceleration_rate = decelerationRate;
  return next;
}

bool needs_settle(const MomentumConfig& config, double offset) {
  if (offset < config.min || offset > config.max) return config.allows_overscroll;
  if (config.collapse_band && config.collapse_band->contains(offset)) return true;
  if (const auto snap = configuredSnapTarget(offset, 0, offset, config, false)) {
    return std::fabs(*snap - offset) >= kSpringPositionEpsilon;
  }
  if (!config.paging_enabled || config.page_size <= 0) return false;
  const double maxPages = std::floor(config.max / config.page_size);
  const double page = jmax(0, jmin(maxPages, jround(offset / config.page_size)));
  return std::fabs(clamp(page * config.page_size, config.min, config.max) - offset) >= kSpringPositionEpsilon;
}

// deceleration catches up after a missed display update (CR-08b3a6c9).
// integrate one display period at a time so springs and stop tests see the usual steps.
template <typename Advance>
static MomentumStep advance_frames(const MomentumState& state, double dt_ms, Advance advance) {
  if (state.driver.kind != Physics::Kind::ios_exponential) return advance(state, dt_ms);
  const double period = ios_momentum_period();
  if (dt_ms <= period) return advance(state, dt_ms);
  auto next = advance(state, period);
  for (int frame = 1; frame * period < dt_ms && !next.done; ++frame)
    next = advance(next.state, jmin(period, dt_ms - frame * period));
  return next;
}

static MomentumStep spring_step(const MomentumState& state, double dt_ms, double target, double stiffness,
                                double damping) {
  const double dtS = dt_ms / 1000;
  const double displacement = state.offset - target;
  const double force = -stiffness * displacement - damping * state.velocity;
  const double velocity = state.velocity + force * dtS;
  const double offset = state.offset + velocity * dtS;
  const bool crossed = displacement * (offset - target) <= 0;
  if (crossed ||
      (std::fabs(displacement) < kSpringPositionEpsilon && std::fabs(velocity) < kSpringVelocityEpsilon)) {
    MomentumStep result = step(state, true);
    result.state.offset = target;
    result.state.velocity = 0;
    result.state.bouncing = false;
    return result;
  }
  MomentumStep result = step(state);
  result.state.offset = offset;
  result.state.velocity = velocity;
  return result;
}

MomentumStep advance_spring(const MomentumState& state, double dt_ms, double target, double stiffness,
                            double damping) {
  return advance_frames(state, dt_ms, [&](const MomentumState& current, double dt) {
    return spring_step(current, dt, target, stiffness, damping);
  });
}

MomentumStep advance_momentum(const MomentumState& state, double dt_ms, const MomentumConfig& config) {
  if (settlesByIosPaging(state, config)) return advanceIosPaging(state, dt_ms, config);
  const bool ios = state.driver.kind == Physics::Kind::ios_exponential;

  const bool outOfBounds = state.offset < config.min || state.offset > config.max;
  if (outOfBounds || (state.bouncing && !ios)) {
    const double target = state.offset <= config.min ? config.min : config.max;
    if (!config.allows_overscroll) {
      return clampedStep(state, target, state.offset < config.min ? Edge::start : Edge::end);
    }
    MomentumState bouncing = state;
    bouncing.bouncing = true;
    if (ios) return advanceIosEdgeBounce(bouncing, state.driver.deceleration_rate, dt_ms, target);
    return advance_spring(bouncing, dt_ms, target, kAndroidEdgeStiffness, kAndroidEdgeDamping);
  }

  std::optional<CollapseBand> band = config.collapse_band;
  const bool startsBandSettle = !state.snap_omega && !state.snap_target && state.velocity == 0 && band &&
                                band->contains(state.offset);
  if (startsBandSettle) band = band->around(state.offset);
  const bool toBandEnd = startsBandSettle && state.offset - band->start > (band->end - band->start) / 2;
  if (startsBandSettle && ios) {
    return advance_momentum(reaim_ios_momentum(state, toBandEnd ? band->end : band->start), dt_ms, config);
  }
  std::optional<std::pair<double, double>> settle;
  if (startsBandSettle) {
    settle.emplace(toBandEnd ? band->end : band->start,
                   toBandEnd ? kCollapseBandCollapseOmega : kCollapseBandExpandOmega);
  } else if (state.snap_omega && state.snap_target) {
    settle.emplace(*state.snap_target, *state.snap_omega);
  }
  if (settle) {
    const auto [target, omega] = *settle;
    const double offset = target + (state.offset - target) * std::exp((-omega * dt_ms) / 1000);
    const bool done = std::fabs(offset - target) < kSpringPositionEpsilon;
    MomentumStep result = step(state, done);
    result.state.offset = done ? target : offset;
    result.state.velocity = done ? 0 : -omega * (offset - target);
    result.state.bouncing = false;
    result.state.snap_target = done ? std::nullopt : std::optional<double>(target);
    result.state.snap_omega = done ? std::nullopt : std::optional<double>(omega);
    return result;
  }

  const std::optional<double> configured =
      state.snap_target ? state.snap_target
                        : configuredSnapTarget(state.offset, state.velocity, projected_offset(state), config, !ios);
  const std::optional<double> iosSnapTarget = ios && !state.snap_omega ? state.snap_target : std::nullopt;
  if (configured && !iosSnapTarget) {
    if (!ios) {
      MomentumState snapping = state;
      snapping.snap_target = configured;
      return advance_spring(snapping, dt_ms, *configured);
    }
    if (ios_delegate_moves_target(state, *configured, {config.min, config.max})) {
      return advance_momentum(reaim_ios_momentum(state, *configured), dt_ms, config);
    }
  }

  if (ios && !state.snap_target && state.velocity != 0 && band) {
    const double projected = projected_offset(state);
    if (band->contains(projected)) {
      band = band->around(projected);
      const double target = projected - band->start > (band->end - band->start) / 2 ? band->end : band->start;
      return advance_momentum(reaim_ios_momentum(state, target), dt_ms, config);
    }
  }

  if (config.paging_enabled && config.page_size > 0 && !iosSnapTarget) {
    const double currentPage = state.offset / config.page_size;
    const double rawTarget = std::fabs(state.velocity) > kPagingSnapVelocity
                                 ? (state.velocity > 0 ? std::floor(currentPage) + 1 : std::ceil(currentPage) - 1)
                                 : jround(currentPage);
    const double adjacent = jmax(config.page_start_page - 1, jmin(config.page_start_page + 1, rawTarget));
    const double maxPages = std::floor(config.max / config.page_size);
    const double target = clamp(jmax(0, jmin(maxPages, adjacent)) * config.page_size, config.min, config.max);
    return advance_spring(state, dt_ms, target);
  }

  const MomentumState integrated =
      ios ? advanceIosDeceleration(state, state.driver.deceleration_rate, state.driver.fast_scroll_multiplier, dt_ms)
          : sampleAndroidOverScroller(state, dt_ms);

  if (iosSnapTarget) {
    const double target = *iosSnapTarget;
    const bool reached = integrated.velocity > 0   ? target <= integrated.offset
                         : integrated.velocity < 0 ? integrated.offset <= target
                                                   : false;
    if (reached) {
      MomentumStep result = step(integrated, true);
      result.state.offset = target;
      result.state.velocity = 0;
      result.state.snap_target.reset();
      result.state.bouncing = false;
      return result;
    }
    if (std::fabs(integrated.velocity) < kIosDecelerationStopSpeed && integrated.offset != target) {
      MomentumStep result = step(integrated);
      result.state.velocity = (target < integrated.offset ? -1 : 1) * kIosDecelerationStopSpeed;
      result.state.bouncing = false;
      return result;
    }
  }

  if (!config.allows_overscroll) {
    const double clamped = clamp(integrated.offset, config.min, config.max);
    if (clamped != integrated.offset) {
      return clampedStep(integrated, clamped, integrated.offset < config.min ? Edge::start : Edge::end);
    }
  }

  if (config.allows_overscroll && ios && (integrated.offset < config.min || integrated.offset > config.max)) {
    const double rate = state.driver.deceleration_rate;
    const double edge = integrated.offset < config.min ? config.min : config.max;
    const double crossingMs = (dt_ms * std::fabs(edge - state.offset)) / std::fabs(integrated.offset - state.offset);
    MomentumState atEdge =
        advanceIosDeceleration(state, rate, state.driver.fast_scroll_multiplier, crossingMs);
    atEdge.bouncing = true;
    return advanceIosEdgeBounce(atEdge, rate, dt_ms - crossingMs, edge);
  }

  if (integrated.offset < config.min || integrated.offset > config.max) {
    MomentumStep result = step(integrated);
    result.state.bouncing = true;
    return result;
  }

  if (!ios) {
    const bool done = integrated.driver.elapsed_ms >= integrated.driver.duration_ms;
    MomentumStep result = step(integrated, done);
    result.state.velocity = done ? 0 : integrated.velocity;
    result.state.bouncing = false;
    return result;
  }

  // on ProMotion (120Hz), iOS steps down toward 60Hz near rest so the stop test lands on a
  // whole 60Hz boundary rather than halting 8.33ms early and one device pixel short
  const bool on60HzBoundary =
      dt_ms >= kDefaultIosFrameMs - 0.5 ||
      std::fabs(integrated.driver.elapsed_ms -
                jround(integrated.driver.elapsed_ms / kDefaultIosFrameMs) * kDefaultIosFrameMs) < 0.5;
  if (std::fabs(integrated.velocity) < kIosDecelerationStopSpeed && on60HzBoundary) {
    // uikit ends a coast at the stop speed only when it comes to rest inside the content; one
    // whose undamped projection still crosses an edge carries on and settles on that edge
    const double rate = integrated.driver.deceleration_rate;
    const double reach = integrated.offset + (integrated.driver.fast_scroll_multiplier * integrated.velocity) /
                                                 (-1000 * std::log(rate));
    if (!iosSnapTarget && (reach > config.max || reach < config.min)) {
      MomentumStep result = step(integrated);
      result.state.snap_target = reach > config.max ? config.max : config.min;
      result.state.bouncing = false;
      return result;
    }
    MomentumStep result = step(integrated, true);
    result.state.velocity = 0;
    result.state.snap_target.reset();
    result.state.snap_omega.reset();
    result.state.bouncing = false;
    return result;
  }
  MomentumStep result = step(integrated);
  result.state.bouncing = false;
  return result;
}

MomentumStep advance_momentum_frames(const MomentumState& state, double dt_ms, const MomentumConfig& config) {
  return advance_frames(state, dt_ms, [&](const MomentumState& current, double dt) {
    return advance_momentum(current, dt, config);
  });
}

std::optional<double> resting_offset(const MomentumState& state, const MomentumConfig& config) {
  MomentumState current = state;
  for (double elapsed = 0; elapsed < kRestingLimitMs; elapsed += kDefaultIosFrameMs) {
    const MomentumStep next = advance_momentum(current, kDefaultIosFrameMs, config);
    if (!next.done && next.state.snap_target && !next.state.snap_omega &&
        next.state.driver.kind == Physics::Kind::ios_exponential) {
      return next.state.snap_target;
    }
    if (next.done) {
      const bool freeIosDeceleration = current.driver.kind == Physics::Kind::ios_exponential &&
                                       !current.snap_target && !current.bouncing && !next.clamped &&
                                       !settlesByIosPaging(current, config);
      if (!freeIosDeceleration) return next.state.offset;
      return clamp(round_to_ios_pixel(projected_offset(state), config.pixel_scale), config.min, config.max);
    }
    current = next.state;
  }
  return std::nullopt;
}

double round_to_ios_pixel(double value, double scale) {
  if (scale == 1) return jsign(value) * jround(std::fabs(value));
  const double whole = std::floor(value);
  return whole + jround((value - whole) * scale) / scale;
}

double ios_rubber_band(double overscroll, double dimension, double coefficient, double decoration) {
  if (dimension <= 0) return 0;
  if (overscroll <= decoration) return overscroll;
  return decoration + (1 - 1 / (((overscroll - decoration) * coefficient) / dimension + 1)) * dimension;
}

double inverse_ios_rubber_band(double displayed, double dimension, double coefficient, double decoration) {
  if (dimension <= 0) return displayed * 10;
  if (displayed <= decoration) return displayed;
  const double banded = displayed - decoration;
  if (banded >= dimension) return displayed * 10;
  return decoration + (banded * dimension) / (coefficient * (dimension - banded));
}

double sample_timed_scroll(double from, double target, double duration_ms, double elapsed_ms, TimedCurve curve) {
  const double fraction = jmin(1, jmax(0, elapsed_ms / duration_ms));
  double progress;
  if (curve == TimedCurve::ios_set_content_offset) {
    const double s = std::sin((fraction * kPi) / 2);
    progress = std::pow(s, 2);
  } else if (fraction == 0 || fraction == 1) {
    progress = fraction;
  } else {
    double lower = 0, upper = 1;
    for (int i = 0; i < 24; i++) {
      const double u = (lower + upper) / 2;
      const double eased = 3 * u * u - 2 * u * u * u;
      if (eased < fraction) lower = u;
      else upper = u;
    }
    const double u = (lower + upper) / 2;
    const double inverse = 1 - u;
    const double controlY = fround(0.2);
    const double springInput = 3 * controlY * inverse * inverse * u + 3 * inverse * u * u + u * u * u;
    const double omega = (2 * kPi) / 0.6;
    const double omegaTime = omega * ((1600.0 / 1000) * springInput);
    progress = 1 - (1 + omegaTime) * std::exp(-omegaTime);
  }
  return from + (target - from) * progress;
}

namespace {

constexpr double kReleaseVelocityWindowMs = 100;
// one spiky android sample cannot win on its own: a stretch's speed divides by
// at least this
constexpr double kMinMomentumSampleWindowMs = 24;
constexpr double kIosMaxMomentumVelocity = 6000;
// uikit's release, measured on ios 27 (iPhone 17 Pro, toolbar-oracle -scenario
// fling, one injected touch per display frame): after each move the pan
// recognizer's velocity is 0.8 of the previous move's speed plus 0.2 of this
// move's, and UIScrollView releases at 0.75 of the pan velocity one move before
// the last plus 0.25 of the last. the lift itself is not a sample. this
// reproduced every coasting release of 50 flings within 0.1pt/s.
constexpr double kIosPanPreviousWeight = 0.8;
constexpr double kIosReleasePreviousWeight = 0.75;
// every coasting release had a last pan velocity of at least 251pt/s and every
// settled one at most 246pt/s: -[UIScrollView _endPanNormal:] zeroes the
// release when the pan speed's square is under 0.0625pt²/ms² inside the
// content. an overscrolled release keeps its velocity into the bounce, and
// paging still picks its page from the unzeroed pan.
constexpr double kIosMinPanVelocity = 250;
// android ViewConfiguration's density-scaled 50/8000px/s limits, in dp/s
constexpr double kAndroidMinMomentumVelocity = 50;
constexpr double kAndroidMaxMomentumVelocity = 8000;
// a pointer that rests before it lifts sheds momentum as a finger resting on
// the glass does. the first stretch is free: a trackpad or mouse release lags
// the last move by ~26ms with no pause and ~96ms when the hand settles.
constexpr double kIdleGraceMs = 100;
constexpr double kIdleCutoffMs = 250;
// a pointer crawling slower than this is settling, and counts as idle
constexpr double kMovingSpeed = 120;
constexpr double kSampleRetentionMs = kReleaseVelocityWindowMs + kIdleCutoffMs;

std::vector<VelocitySample> moves(const std::vector<VelocitySample>& samples) {
  std::vector<VelocitySample> result;
  for (const auto& sample : samples) {
    if (sample.dt > 0) result.push_back(sample);
  }
  return result;
}

double iosPanVelocity(const std::vector<VelocitySample>& moves, int index) {
  const auto speed = [&](int at) {
    const auto& sample = moves[at < 0 ? 0 : at];
    return (-sample.delta / sample.dt) * 1000;
  };
  return combine_ios_pan_segments(speed(index - 1), speed(index));
}

ReleaseVelocity iosRelease(const std::vector<VelocitySample>& samples, bool overscrolled,
                           std::optional<double> sheet_pan_scale) {
  const auto list = moves(samples);
  if (list.empty()) return {};
  const int last = static_cast<int>(list.size()) - 1;
  const double pan = iosPanVelocity(list, last) / sheet_pan_scale.value_or(1);
  if (!overscrolled && std::fabs(pan) < kIosMinPanVelocity) return {0, pan};
  const double velocity =
      sheet_pan_scale ? pan
                      : kIosReleasePreviousWeight * iosPanVelocity(list, last - 1) + (1 - kIosReleasePreviousWeight) * pan;
  return {clamp(velocity, -kIosMaxMomentumVelocity, kIosMaxMomentumVelocity), pan};
}

}  // namespace

double idle_velocity_scale(double idle_ms) {
  return jmin(1, jmax(0, (kIdleCutoffMs - idle_ms) / (kIdleCutoffMs - kIdleGraceMs)));
}

double combine_ios_pan_segments(std::optional<double> previous, double current) {
  if (!previous) return current;
  return kIosPanPreviousWeight * *previous + (1 - kIosPanPreviousWeight) * current;
}

void push_velocity_sample(std::vector<VelocitySample>& samples, VelocitySample sample) {
  samples.push_back(sample);
  const double oldest = sample.timestamp - kSampleRetentionMs;
  size_t stale = 0;
  while (stale < samples.size() && samples[stale].timestamp < oldest) stale++;
  samples.erase(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(stale));
}

double latest_ios_pan_velocity(const std::vector<VelocitySample>& samples) {
  const auto list = moves(samples);
  return list.empty() ? 0 : iosPanVelocity(list, static_cast<int>(list.size()) - 1);
}

// UIScrollView's fast scroll on ios 27, replayed against native flicks:
// from the third fast lift in a row (0.6pt/ms or more), each drag raises a multiplier that scales later deceleration steps and the
// projected target, never the velocity. -[UIScrollView _beginTrackingWithEvent:]
// keeps the run only when the touch catches a deceleration a lift started
// within the last second.
void begin_fast_scroll(FastScroll& fast, bool catches_deceleration, double now) {
  if (!catches_deceleration || now > fast.last_flick_at + 1000) {
    fast.count = 0;
    fast.multiplier = 1;
  }
  fast.start_multiplier = fast.multiplier;
}

// -[UIScrollView _updatePanGesture]: a pan slower than 0.13pt/ms or turned
// around ends the run; each drag adds its length over 240pt, at most 0.9 per
// counted lift, taken in single precision
void update_fast_scroll(FastScroll& fast, double velocity, double distance) {
  if (velocity != 0) {
    const double direction = jsign(velocity);
    if (fast.count > 0 && (direction != fast.direction || std::fabs(velocity) < 130)) {
      fast.count = 0;
      fast.multiplier = 1;
    }
    fast.direction = direction;
  }
  if (fast.count < 3) return;
  const double length = fround(std::sqrt(fround(distance * distance)));
  const double stepSize = jmin(length / 240, 0.9);
  fast.multiplier = jmin(fast.start_multiplier + ((fast.count - 3) / 2.0 + 1) * stepSize, 16);
}

double release_fast_scroll(FastScroll& fast, double velocity, double now, bool paging, bool out_of_bounds) {
  if (out_of_bounds || std::fabs(velocity) < 600) {
    fast.count = 0;
    fast.multiplier = 1;
  } else if (!paging) {
    fast.count++;
    fast.last_flick_at = now;
  }
  return fast.multiplier;
}

// uiscrollview narrows the ratio and atan result to float before comparing
// with double 20 and 70 degree bounds
DirectionalLock select_directional_lock(double dx, double dy, bool horizontal_available, bool vertical_available,
                                        DirectionalLock selected) {
  if (dx == 0 && dy == 0) return selected;
  const double angle = fround(std::atan(std::fabs(fround(dy / dx))));
  if (horizontal_available && angle <= kPi / 9) return DirectionalLock::horizontal;
  if (vertical_available && angle >= (7 * kPi) / 18) return DirectionalLock::vertical;
  return selected;
}

// a UIScrollView's pan begins once the finger has travelled 10pt along its
// axis (ios 27.0, toolbar-oracle -scenario slop). android's radial begin
// consumes none.
double ScrollPersonality::touch_slop(double primary_delta) const {
  return android() ? 0 : jsign(primary_delta) * 10;
}

// uiscrollview accepts a pan within 60 degrees of its axis, tested on the move
// from the slop origin each time it fills the slop: on ios 27, (40, 23) and
// (60, 34) stay unclaimed and (40, 24) and (60, 35) begin. android takes the
// dominant axis.
bool ScrollPersonality::drag_matches_axis(double primary_delta, double cross_delta) const {
  const double primary = std::fabs(primary_delta), cross = std::fabs(cross_delta);
  return android() ? primary > cross : primary * std::sqrt(3.0) > cross;
}

// host pointer coordinates pass through float32 browser geometry, so the slop
// boundary allows its sub-pixel error
constexpr double kTouchSlopTolerance = 0.0001;

Admission ScrollPersonality::drag_admission(double primary_delta, double cross_delta) const {
  if (primary_delta == 0 || std::fabs(primary_delta) + kTouchSlopTolerance < std::fabs(touch_slop(primary_delta))) {
    return Admission::pending;
  }
  return drag_matches_axis(primary_delta, cross_delta) ? Admission::begin : Admission::reject;
}

// the ios begin move applies its travel past the slop. a react native android
// scroll view begins its drag in onInterceptTouchEvent, which moves
// mLastMotionY to the begin move and applies none of it.
double ScrollPersonality::drag_delta(double pointer_delta, double slop, bool began_drag) const {
  if (!began_drag) return -pointer_delta;
  return android() ? 0 : slop - pointer_delta;
}

double PanTranslation::step(const ScrollPersonality& scroll, double pointer_delta, double slop,
                            bool began) {
  // a pan that crosses its slop while the window gate is still possible is blocked behind
  // it: content holds, and when the gate fails the translation rebases to the last held
  // sample, so the release sample moves by its own finger delta.
  // a uikit recognizer can supply the origin itself, consuming the slop
  // before translation. the window gate still applies to that pan.
  if (gated_ && !scroll.android() && (held_ || began) && system_gestures_possible) {
    held_ = true;
    return 0;
  }
  if (held_) {
    held_ = false;
    return scroll.drag_delta(pointer_delta, slop, false);
  }
  if (!began && needs_origin_) {
    needs_origin_ = pointer_delta == 0;
    return 0;
  }
  const double delta = scroll.drag_delta(pointer_delta, slop, began);
  // otherwise an exact-slop recognition leaves the origin to the next move.
  needs_origin_ = began && slop != 0 && std::abs(delta) <= kTouchSlopTolerance;
  return needs_origin_ ? 0 : delta;
}

// uikit keeps only its normal and fast rates: on ios 27 (toolbar-oracle
// -scenario fling -rate R) 0.995, 0.9985, 1 and 1.5 read back 0.998 and 0.993
// and 0.5 read back 0.99
double ScrollPersonality::deceleration_rate(DecelerationRateProp prop) const {
  using Kind = DecelerationRateProp::Kind;
  if (prop.kind == Kind::fast) return android() ? 0.9 : 0.99;
  if (prop.kind == Kind::number && std::isfinite(prop.value)) {
    if (android()) return prop.value;
    return prop.value >= 0.994 ? 0.998 : 0.99;
  }
  return android() ? 0.985 : 0.998;
}

// an out-of-contract android rate falls back to the native default friction,
// so the shell and compositor never disagree about a fling
Physics ScrollPersonality::momentum_physics(DecelerationRateProp prop) const {
  const double rate = deceleration_rate(prop);
  if (!android()) return {Physics::Kind::ios_exponential, rate};
  const double friction = 1 - rate;
  return {Physics::Kind::android_over_scroller,
          std::isfinite(friction) && friction > 0 && rate >= 0 ? friction : 1 - 0.985};
}

ReleaseVelocity ScrollPersonality::release_velocity(const std::vector<VelocitySample>& samples,
                                                    double release_timestamp, bool overscrolled,
                                                    std::optional<double> sheet_pan_scale) const {
  if (!android() && overscrolled) return iosRelease(samples, true, sheet_pan_scale);
  double lastMoveAt = -1.0 / 0.0, direction = 0;
  for (const auto& sample : samples) {
    if (sample.dt <= 0 || sample.timestamp < lastMoveAt) continue;
    if ((std::fabs(sample.delta) / sample.dt) * 1000 < kMovingSpeed) continue;
    lastMoveAt = sample.timestamp;
    direction = jsign(sample.delta);
  }
  if (direction == 0) return {};
  const double idleDecay = idle_velocity_scale(jmax(0, release_timestamp - lastMoveAt));
  if (idleDecay == 0) return {};
  if (!android()) {
    const ReleaseVelocity release = iosRelease(samples, overscrolled, sheet_pan_scale);
    return {release.velocity * idleDecay, release.pan_velocity * idleDecay};
  }
  std::vector<VelocitySample> window;
  for (const auto& sample : samples) {
    if (sample.timestamp <= lastMoveAt && lastMoveAt - sample.timestamp <= kReleaseVelocityWindowMs) {
      window.push_back(sample);
    }
  }
  double best = 0;
  for (size_t start = 0; start < window.size(); start++) {
    double delta = 0, dt = 0;
    for (size_t end = start; end < window.size(); end++) {
      delta += window[end].delta;
      dt += window[end].dt;
      if (jsign(delta) != direction) continue;
      const double speed = (std::fabs(delta) / jmax(dt, kMinMomentumSampleWindowMs)) * 1000;
      if (speed > best) best = speed;
    }
  }
  if (best == 0) return {};
  const double clamped =
      clamp(-direction * best * idleDecay, -kAndroidMaxMomentumVelocity, kAndroidMaxMomentumVelocity);
  const double release = std::fabs(clamped) < kAndroidMinMomentumVelocity ? 0 : clamped;
  return {release, release};
}

constexpr double kMaxAndroidMomentumStepMs = 64;

// free coasting advances on display boundaries. rubber-band return starts at
// lift, so a partial interval already moves the content on the first refresh.
double ScrollPersonality::display_elapsed(double elapsed_ms) const {
  if (android()) return elapsed_ms;
  const double period = ios_momentum_period();
  return jround(elapsed_ms / period) * period;
}

double ScrollPersonality::momentum_frame_duration(double elapsed_ms, double& lag_ms, bool edge) const {
  if (elapsed_ms <= 0) return 0;
  if (android()) return jmin(elapsed_ms, kMaxAndroidMomentumStepMs);
  const double owed = jmin(elapsed_ms + lag_ms, kRestingLimitMs);
  const double elapsed = edge ? (owed < 1 ? 0 : owed) : display_elapsed(owed);
  lag_ms = owed - elapsed;
  return elapsed;
}

// _endPanNormal: advances once synchronously only while the previous pan
// update is this recent (specs/peach/engine/scroll-pan-input.md)
double ScrollPersonality::momentum_release_step(std::optional<double> previous_update_ms, double release_ms) const {
  if (android() || !previous_update_ms) return 0;
  const double period = ios_momentum_period();
  const double age = release_ms - *previous_update_ms;
  return age > 0.8 * period && age < 2.4 * period ? period : 0;
}

// android stores applied scroll positions as integer device pixels
double ScrollPersonality::applied_offset(double value, double scale) const {
  return android() ? jround(value * scale) / scale : round_to_ios_pixel(value, scale);
}

// a touch that moves less than this from a candidate's slop origin stays a tap
constexpr double kDragTapThreshold = 8;

namespace {

bool candidateMatchesAxis(const ScrollPersonality& scroll, const DragCandidate& c, double dx, double dy) {
  if (c.zoom_pan) return std::fabs(dx) > std::fabs(dy) ? c.span_x : c.span_y;
  if (c.zoomable && !(c.horizontal ? c.span_x : c.span_y)) return false;
  return scroll.drag_matches_axis(std::fabs(c.horizontal ? dx : dy), std::fabs(c.horizontal ? dy : dx));
}

// an edge yields only to a same-axis ancestor among the candidates. the
// terminal ancestor owns the rubber band even when every scroll view is at
// its edge.
bool yieldsAtEdge(const std::vector<DragCandidate>& candidates, const DragCandidate& c) {
  int parent = c.parent;
  for (size_t steps = 0; parent >= 0 && steps < candidates.size(); steps++) {
    const DragCandidate& p = candidates[static_cast<size_t>(parent)];
    if (p.scroll_enabled && p.horizontal == c.horizontal) return true;
    parent = p.parent;
  }
  return false;
}

}  // namespace

namespace {

// a claim's candidate as the scroll trace records it: index, outcome, then
// horizontal, offset is known, the parent and whether the slop origin moved,
// with the pointer's distance from the origin
void traceCandidate(size_t index, peach_trace::CandidateOutcome outcome, const DragCandidate& c, double dx,
                    double dy) {
  if (!peach_trace::on(peach_trace::kScroll)) return;
  peach_trace::Record& record = peach_trace::push(peach_trace::kScroll, peach_trace::kCandidate);
  record.i[0] = static_cast<int32_t>(index);
  record.i[1] = outcome;
  record.i[2] = c.horizontal ? 1 : 0;
  record.i[3] = c.parent;
  record.i[4] = c.origin_moved ? 1 : 0;
  record.i[5] = c.zoom_pan ? 1 : 0;
  record.d[0] = dx;
  record.d[1] = dy;
}

int pickDragCandidate(const ScrollPersonality& scroll, std::vector<DragCandidate>& candidates, double x, double y) {
  for (size_t i = 0; i < candidates.size(); i++) {
    DragCandidate& c = candidates[i];
    if (!c.scroll_enabled || !c.has_origin) {
      traceCandidate(i, c.scroll_enabled ? peach_trace::kNoOrigin : peach_trace::kDisabled, c, 0, 0);
      continue;
    }
    const double dx = x - c.origin_x, dy = y - c.origin_y;
    if (std::hypot(dx, dy) < kDragTapThreshold) {
      traceCandidate(i, peach_trace::kWithinTapSlop, c, dx, dy);
      continue;
    }
    if (!c.zoom_pan &&
        scroll.drag_admission(c.horizontal ? dx : dy, c.horizontal ? dy : dx) == Admission::pending) {
      traceCandidate(i, peach_trace::kAdmissionPending, c, dx, dy);
      continue;
    }
    if (!candidateMatchesAxis(scroll, c, dx, dy)) {
      if (scroll.rejected_move_moves_slop_origin()) {
        c.origin_x = x;
        c.origin_y = y;
        c.origin_moved = true;
      }
      traceCandidate(i, peach_trace::kOffAxis, c, dx, dy);
      continue;
    }
    if (scroll.edge_yields_to_ancestor() && !c.zoom_pan && !std::isnan(c.offset)) {
      const double primary = (c.horizontal ? dx : dy) * (c.axis_flipped ? -1 : 1);
      if (Range{c.min, c.max}.draggingOutward(c.offset, primary) && yieldsAtEdge(candidates, c)) {
        traceCandidate(i, peach_trace::kYieldsAtEdge, c, dx, dy);
        continue;
      }
    }
    traceCandidate(i, peach_trace::kClaimed, c, dx, dy);
    return static_cast<int>(i);
  }
  return -1;
}

}  // namespace

int pick_drag_candidate(const ScrollPersonality& scroll, std::vector<DragCandidate>& candidates, double x, double y) {
  const int picked = pickDragCandidate(scroll, candidates, x, y);
  if (peach_trace::on(peach_trace::kScroll)) {
    peach_trace::Record& record = peach_trace::push(peach_trace::kScroll, peach_trace::kClaim);
    record.i[0] = picked;
    record.i[1] = static_cast<int32_t>(candidates.size());
    record.d[0] = x;
    record.d[1] = y;
  }
  return picked;
}

MomentumPlan plan_momentum(MomentumState state, const MomentumConfig& config, double period,
                           std::optional<TimedScroll> timed) {
  MomentumPlan plan;
  plan.period = period;
  const ScrollPersonality personality(state.driver.kind == Physics::Kind::ios_exponential ? PEACH_PERSONALITY_IOS
                                                                                         : PEACH_PERSONALITY_ANDROID);
  double lag = 0;
  while (!plan.rests && plan.steps.size() * period < 8000) {
    MomentumStep next;
    if (timed) {
      timed->elapsed_ms += period;
      next.state = state;
      next.state.offset = sample_timed_scroll(timed->from, timed->target, timed->duration_ms,
                                              timed->elapsed_ms, timed->curve);
      next.state.velocity = 0;
      next.done = timed->elapsed_ms >= timed->duration_ms;
    } else {
      const double dt = personality.momentum_frame_duration(period, lag);
      next = dt > 0 ? advance_momentum_frames(state, dt, config) : MomentumStep{state};
    }
    plan.steps.push_back(next);
    state = next.state;
    plan.rests = next.done;
  }
  return plan;
}

}  // namespace peach::scroll
