#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace peach::world {

// predicted motion is removed only after the corresponding world tick publishes.
class OrbitMotion {
 public:
  struct Options {
    std::array<double, 3> target;
    std::array<double, 2> polar, radius;
    double rotate, zoom;
  };
  struct Pose {
    std::array<float, 3> position;
    std::array<float, 4> rotation;
  };
  using Clock = std::chrono::steady_clock;

  void options(const Options& options) { options_ = options; enabled_ = true; }
  void disable() { enabled_ = false; pointers_.clear(); actions_.clear(); spinX_ = spinY_ = 0; }
  bool active() const {
    const double decay = std::exp(-coastAge_ / .3);
    return enabled_ && (!pointers_.empty() || !actions_.empty() ||
        std::abs(spinX_ * decay) > 0.02 || std::abs(spinY_ * decay) > 0.02);
  }
  void down(uint32_t id, double x, double y) {
    if (!enabled_) return;
    spinX_ = spinY_ = span_ = 0;
    count_ = 0;
    pointers_[id] = {x, y, x, y, false};
    if (pointers_.size() > 1) for (auto& [_, pointer] : pointers_) pointer.moved = true;
  }
  void move(uint64_t sequence, uint32_t id, double x, double y, double time) {
    auto it = pointers_.find(id);
    if (!enabled_ || it == pointers_.end()) return;
    auto& p = it->second;
    if (!p.moved) {
      if (std::hypot(x - p.startX, y - p.startY) < 10) return;
      p.moved = true; p.x = x; p.y = y;
      return;
    }
    const double dx = x - p.x, dy = y - p.y;
    p.x = x; p.y = y;
    if (pointers_.size() == 1) {
      actions_.push_back({sequence, -dx * .008 * options_.rotate, -dy * .005 * options_.rotate, 1});
      history_[count_++ % history_.size()] = {time, dx, dy};
    } else {
      auto first = pointers_.begin(), second = std::next(first);
      const double span = std::hypot(first->second.x - second->second.x, first->second.y - second->second.y);
      if (span_ && span) actions_.push_back({sequence, 0, 0, std::pow(span_ / span, options_.zoom)});
      span_ = span;
    }
  }
  void up(uint32_t id, double time, bool cancelled) {
    auto it = pointers_.find(id);
    if (it == pointers_.end()) return;
    const bool moved = it->second.moved;
    pointers_.erase(it);
    span_ = 0;
    if (!pointers_.empty()) { count_ = 0; return; }
    if (cancelled || !moved) return;
    double dx = 0, dy = 0, earliest = time;
    for (size_t i = 0; i < std::min(count_, history_.size()); ++i) {
      const auto& item = history_[i];
      if (time - item[0] > 100) continue;
      earliest = std::min(earliest, item[0]); dx += item[1]; dy += item[2];
    }
    const double seconds = std::max(time - earliest, 16.) / 1000;
    spinX_ = -dx * .008 * options_.rotate / seconds;
    spinY_ = -dy * .005 * options_.rotate / seconds;
    released_ = Clock::now();
    coastAge_ = 0;
  }
  void acknowledge(uint64_t sequence, double speed) {
    std::erase_if(actions_, [sequence](const auto& action) { return action.sequence <= sequence; });
    const auto now = Clock::now();
    if (spinX_ || spinY_) {
      coastAge_ += std::max(0., std::chrono::duration<double>(now - std::max(acknowledged_, released_)).count()) * speed;
      const double decay = std::exp(-coastAge_ / .3);
      if (std::abs(spinX_ * decay) <= 0.02 && std::abs(spinY_ * decay) <= 0.02) {
        spinX_ = spinY_ = 0;
      }
    }
    acknowledged_ = now;
  }
  Pose apply(Pose pose, double speed, Clock::time_point now) const {
    if (!enabled_) return pose;
    const bool spinning = (spinX_ || spinY_) && pointers_.empty() && speed > 0;
    if (actions_.empty() && !spinning) return pose;
    const double x = pose.position[0] - options_.target[0];
    const double y = pose.position[1] - options_.target[1];
    const double z = pose.position[2] - options_.target[2];
    double radius = std::hypot(x, y, z);
    if (!radius) return pose;
    double azimuth = std::atan2(x, z), polar = std::acos(std::clamp(y / radius, -1., 1.));
    for (const auto& action : actions_) {
      azimuth += action.azimuth;
      polar = std::clamp(polar + action.polar, options_.polar[0], options_.polar[1]);
      radius = std::clamp(radius * action.radius, options_.radius[0], options_.radius[1]);
    }
    if (spinning) {
      const auto start = std::max(acknowledged_, released_);
      const double elapsed = std::max(0., std::chrono::duration<double>(now - start).count()) * speed;
      const double travel = .3 * std::exp(-coastAge_ / .3) * (1 - std::exp(-elapsed / .3));
      azimuth += spinX_ * travel;
      polar = std::clamp(polar + spinY_ * travel, options_.polar[0], options_.polar[1]);
    }
    const double sinP = std::sin(polar), cosP = std::cos(polar);
    const double sinA = std::sin(azimuth), cosA = std::cos(azimuth);
    pose.position = {float(options_.target[0] + sinP * sinA * radius),
      float(options_.target[1] + cosP * radius),
      float(options_.target[2] + sinP * cosA * radius)};
    // +Z forward lookAt basis matching one/game math.ts lookAt(eye, target)
    const double m00 = -cosA, m01 = -cosP * sinA, m02 = -sinP * sinA;
    const double m10 = 0.,    m11 = sinP,         m12 = -cosP;
    const double m20 = sinA,  m21 = -cosP * cosA, m22 = -sinP * cosA;
    const double trace = m00 + m11 + m22;
    double qx, qy, qz, qw;
    if (trace > 0.) {
      const double s = std::sqrt(trace + 1.) * 2.;
      qw = 0.25 * s; qx = (m21 - m12) / s; qy = (m02 - m20) / s; qz = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
      const double s = std::sqrt(1. + m00 - m11 - m22) * 2.;
      qw = (m21 - m12) / s; qx = 0.25 * s; qy = (m01 + m10) / s; qz = (m02 + m20) / s;
    } else if (m11 > m22) {
      const double s = std::sqrt(1. + m11 - m00 - m22) * 2.;
      qw = (m02 - m20) / s; qx = (m01 + m10) / s; qy = 0.25 * s; qz = (m12 + m21) / s;
    } else {
      const double s = std::sqrt(1. + m22 - m00 - m11) * 2.;
      qw = (m10 - m01) / s; qx = (m02 + m20) / s; qy = (m12 + m21) / s; qz = 0.25 * s;
    }
    pose.rotation = {float(qx), float(qy), float(qz), float(qw)};
    return pose;
  }
 private:
  struct Pointer { double x, y, startX, startY; bool moved; };
  struct Action { uint64_t sequence; double azimuth, polar, radius; };
  Options options_{};
  bool enabled_ = false;
  std::map<uint32_t, Pointer> pointers_;
  std::vector<Action> actions_;
  std::array<std::array<double, 3>, 8> history_{};
  size_t count_ = 0;
  double span_ = 0, spinX_ = 0, spinY_ = 0, coastAge_ = 0;
  Clock::time_point acknowledged_{}, released_{};
};

}
