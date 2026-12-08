#ifndef PEACH_ANIMATION_KEYBOARD_VIEW_ANIMATION_H_
#define PEACH_ANIMATION_KEYBOARD_VIEW_ANIMATION_H_

// native keyboard view translation spring scope and per-node residual springs.
// tracks additive spring residuals across translateX/Y/Z when keyboard-driven
// layout updates arrive inside an animated delivery scope.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace peach_keyboard_view_animation {

enum Axis : int {
  kTranslateX = 0,
  kTranslateY = 1,
  kTranslateZ = 2,
  kAxisCount = 3,
};

struct SpringSpec {
  double mass = 3.0;
  double stiffness = 1000.0;
  double damping = 500.0;
  double velocity = 0.0;
  double fixed_duration_ms = 500.0;
};

struct ResidualSpring {
  double anchor_epoch_ms = 0.0;
  double from = 0.0;
  SpringSpec spec{};
};

struct AxisState {
  double model = 0.0;
  double ends_at_ms = 0.0;
  std::vector<ResidualSpring> residuals;
};

struct NodeState {
  std::array<AxisState, kAxisCount> axes{};
};

inline double sample_spring(const ResidualSpring& r, double now_ms) {
  const double dt = std::max(0.0, (now_ms - r.anchor_epoch_ms) * 0.001);
  if (r.spec.fixed_duration_ms > 0.0 && now_ms >= r.anchor_epoch_ms + r.spec.fixed_duration_ms) {
    return 0.0;
  }
  const double m = std::max(1e-6, r.spec.mass);
  const double k = std::max(1e-6, r.spec.stiffness);
  const double c = std::max(0.0, r.spec.damping);
  const double omega0 = std::sqrt(k / m);
  const double zeta = c / (2.0 * std::sqrt(k * m));
  const double x0 = r.from;
  const double v0 = r.spec.velocity;
  if (zeta < 1.0 - 1e-6) {
    const double wd = omega0 * std::sqrt(1.0 - zeta * zeta);
    const double env = std::exp(-zeta * omega0 * dt);
    return env * (x0 * std::cos(wd * dt) + ((v0 + zeta * omega0 * x0) / wd) * std::sin(wd * dt));
  }
  if (zeta > 1.0 + 1e-6) {
    const double s = omega0 * std::sqrt(zeta * zeta - 1.0);
    const double r1 = -zeta * omega0 + s;
    const double r2 = -zeta * omega0 - s;
    const double c1 = (v0 - r2 * x0) / (r1 - r2);
    const double c2 = x0 - c1;
    return c1 * std::exp(r1 * dt) + c2 * std::exp(r2 * dt);
  }
  return std::exp(-omega0 * dt) * (x0 + (v0 + omega0 * x0) * dt);
}

class Controller {
 public:
  double begin_scope(double anchor_epoch_ms) {
    const double prev = active_scope_ ? scope_anchor_ms_ : -1.0;
    if (!active_scope_) {
      active_scope_ = true;
      scope_anchor_ms_ = anchor_epoch_ms;
    }
    return prev;
  }

  void end_scope(double previous_anchor_ms) {
    if (previous_anchor_ms < 0.0) {
      active_scope_ = false;
      scope_anchor_ms_ = 0.0;
    } else {
      active_scope_ = true;
      scope_anchor_ms_ = previous_anchor_ms;
    }
  }

  bool in_scope() const { return active_scope_; }
  double scope_anchor_ms() const { return scope_anchor_ms_; }

  bool inherit_translation(uint64_t node_key, const std::array<double, kAxisCount>& target,
                           double now_ms, const SpringSpec& spring) {
    auto it = nodes_.find(node_key);
    if (!active_scope_ && it == nodes_.end()) return false;
    NodeState& state = it != nodes_.end() ? it->second : nodes_[node_key];
    bool any_active = false;
    for (int i = 0; i < kAxisCount; ++i) {
      AxisState& axis = state.axes[size_t(i)];
      const double prev_model = axis.model;
      const double next_model = target[size_t(i)];
      axis.residuals.erase(
          std::remove_if(axis.residuals.begin(), axis.residuals.end(),
                         [now_ms](const ResidualSpring& r) {
                           return now_ms >= r.anchor_epoch_ms + r.spec.fixed_duration_ms;
                         }),
          axis.residuals.end());
      if (active_scope_ && prev_model != next_model) {
        axis.residuals.push_back({scope_anchor_ms_, prev_model - next_model, spring});
        axis.ends_at_ms = std::max(axis.ends_at_ms, scope_anchor_ms_ + spring.fixed_duration_ms);
      }
      axis.model = next_model;
      if (!axis.residuals.empty()) any_active = true;
    }
    if (!any_active) nodes_.erase(node_key);
    return any_active;
  }

  double sample_axis(uint64_t node_key, Axis axis, double now_ms, double fallback) const {
    const auto it = nodes_.find(node_key);
    if (it == nodes_.end()) return fallback;
    const AxisState& st = it->second.axes[size_t(axis)];
    double value = st.model;
    for (const auto& r : st.residuals) value += sample_spring(r, now_ms);
    return value;
  }

  bool has_active(uint64_t node_key) const { return nodes_.find(node_key) != nodes_.end(); }
  void clear_node(uint64_t node_key) { nodes_.erase(node_key); }

 private:
  bool active_scope_ = false;
  double scope_anchor_ms_ = 0.0;
  std::unordered_map<uint64_t, NodeState> nodes_;
};

inline Controller& controller() {
  static Controller instance;
  return instance;
}

}  // namespace peach_keyboard_view_animation

#endif
