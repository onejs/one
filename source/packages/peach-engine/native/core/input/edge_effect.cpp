#include "edge_effect.h"

#include <cmath>

#pragma STDC FP_CONTRACT OFF

namespace peach::edge_effect {
namespace {

// Math.min and Math.max, which propagate NaN and order -0 below +0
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

// linear plus saturating exponential, asymptoting near 0.030
constexpr double kLinearStretchIntensity = 0.016;
constexpr double kExpStretchIntensity = 0.016;
constexpr double kScrollDistAffectedByExpStretch = 0.33;
constexpr double kE = 2.718281828459045;
// the terminal OverScroller velocity is multiplied by 13 in EdgeEffect.onAbsorb
constexpr double kOnAbsorbVelocityAdjustment = 13;
constexpr double kNaturalFrequency = 24.657;
constexpr double kDampingRatio = 0.98;
constexpr double kLinearVelocityTakeOverThreshold = 0.001;

struct Spring {
  double distance, velocity;
  bool done;
};

Spring advance_spring(double distance, double velocity, double dt_seconds) {
  if (!std::isfinite(distance) || !std::isfinite(velocity) || !std::isfinite(dt_seconds))
    return {0, 0, true};
  if (std::fabs(distance) < kLinearVelocityTakeOverThreshold && std::fabs(velocity) < 0.05)
    return {0, 0, true};
  const double omega_n = kNaturalFrequency;
  const double zeta = kDampingRatio;
  const double omega_d = omega_n * std::sqrt(1 - zeta * zeta);
  const double exp_term = std::exp(-zeta * omega_n * dt_seconds);
  const double cos_term = std::cos(omega_d * dt_seconds);
  const double sin_term = std::sin(omega_d * dt_seconds);
  const double next_distance =
      exp_term * (distance * cos_term + ((zeta * omega_n * distance + velocity) / omega_d) * sin_term);
  const double next_velocity =
      exp_term * (velocity * cos_term -
                  ((omega_n * omega_n * distance + zeta * omega_n * velocity) / omega_d) * sin_term);
  return {next_distance, next_velocity, false};
}

double damp_stretch_vector(double normalized_distance) {
  const double sign = normalized_distance >= 0 ? 1 : -1;
  const double overscroll = std::fabs(normalized_distance);
  const double linear = kLinearStretchIntensity * overscroll;
  const double scalar = kE / kScrollDistAffectedByExpStretch;
  const double exp = kExpStretchIntensity * (1 - std::exp(-overscroll * scalar));
  return sign * (linear + exp);
}

Edge edge_for(bool horizontal, bool end) {
  return horizontal ? (end ? Edge::right : Edge::left) : (end ? Edge::bottom : Edge::top);
}

}  // namespace

bool create_pull(bool horizontal, double signed_pull, double viewport_size, double now, State& out) {
  const double pull = std::fabs(signed_pull);
  if (!(std::isfinite(pull) && pull > 0.5 && std::isfinite(viewport_size) && viewport_size > 0))
    return false;
  const bool at_start = signed_pull < 0;
  const double signed_distance = (at_start ? 1 : -1) * jmin(1, pull / viewport_size);
  const double damped = damp_stretch_vector(signed_distance);
  out = State{};
  out.edge = edge_for(horizontal, !at_start);
  out.progress = jmin(1, pull / jmax(1, viewport_size * 0.35));
  out.overscroll_x = horizontal ? damped : 0;
  out.overscroll_y = horizontal ? 0 : damped;
  out.raw_x = horizontal ? signed_distance : 0;
  out.raw_y = horizontal ? 0 : signed_distance;
  out.spring_last_time = now;
  return true;
}

bool create_absorb(bool end, bool horizontal, double velocity, double viewport_size, double now,
                   State& out) {
  if (!std::isfinite(velocity) || velocity <= 0 || viewport_size <= 0) return false;
  const double spring_velocity = (end ? -1 : 1) * ((velocity * kOnAbsorbVelocityAdjustment) / viewport_size);
  out = State{};
  out.edge = edge_for(horizontal, end);
  out.releasing = true;
  out.spring_velocity_x = horizontal ? spring_velocity : 0;
  out.spring_velocity_y = horizontal ? 0 : spring_velocity;
  out.spring_last_time = now;
  return true;
}

void begin_release(State& state, double now) {
  state.releasing = true;
  state.spring_velocity_x = 0;
  state.spring_velocity_y = 0;
  state.spring_last_time = now;
}

bool advance_release(State& state, double dt_seconds, double now) {
  if (!state.releasing || !std::isfinite(dt_seconds)) return false;
  const double dt = jmax(0, jmin(0.05, dt_seconds));
  bool active_x = false, active_y = false;
  if (state.raw_x != 0 || state.spring_velocity_x != 0) {
    const Spring next = advance_spring(state.raw_x, state.spring_velocity_x, dt);
    state.raw_x = next.distance;
    state.spring_velocity_x = next.velocity;
    active_x = !next.done;
  }
  if (state.raw_y != 0 || state.spring_velocity_y != 0) {
    const Spring next = advance_spring(state.raw_y, state.spring_velocity_y, dt);
    state.raw_y = next.distance;
    state.spring_velocity_y = next.velocity;
    active_y = !next.done;
  }
  if (!active_x && !active_y) return false;
  state.overscroll_x = damp_stretch_vector(state.raw_x);
  state.overscroll_y = damp_stretch_vector(state.raw_y);
  state.progress = jmin(1, jmax(std::fabs(state.raw_x), std::fabs(state.raw_y)) / 0.35);
  state.spring_last_time = now;
  return true;
}

}  // namespace peach::edge_effect
