#include "interaction.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace peach::world {

Interaction::Interaction(uint32_t transform, uint32_t pickable, uint32_t hidden,
    uint32_t target, uint32_t background, uint32_t orbit)
    : transform_(transform), pickable_(pickable), hidden_(hidden), target_(target), background_(background), orbit_(orbit) {}

std::optional<Interaction::Body> Interaction::body(uint32_t row) const {
  if (!ticks_.current || row >= ticks_.current->extent) return {};
  const auto& current = *ticks_.current;
  const auto& previous = *ticks_.previous;
  const auto mask = column(current, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  if (!present(mask, transform_, row) || !present(mask, pickable_, row) || present(mask, hidden_, row)) return {};
  const uint32_t id = word(column(current, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID), row);
  const auto oldMask = column(previous, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const double alpha = present(oldMask, transform_, row) &&
      word(column(previous, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID), row) == id ? camera_.alpha : 1;
  PickShape shape{};
  const auto interpolate = [&](uint32_t field, uint32_t axis) {
    return std::lerp(double(scalar(column(previous, transform_, field), row, axis)),
        double(scalar(column(current, transform_, field), row, axis)), alpha);
  };
  for (uint32_t axis = 0; axis < 3; ++axis) {
    shape.position[axis] = interpolate(0, axis);
    shape.scale[axis] = interpolate(2, axis);
    shape.halfExtents[axis] = scalar(column(current, pickable_, 3), row, axis);
    shape.offset[axis] = scalar(column(current, pickable_, 5), row, axis);
  }
  double dot = 0;
  for (uint32_t axis = 0; axis < 4; ++axis)
    dot += double(scalar(column(previous, transform_, 1), row, axis)) * scalar(column(current, transform_, 1), row, axis);
  double length = 0;
  for (uint32_t axis = 0; axis < 4; ++axis) {
    const double old = scalar(column(previous, transform_, 1), row, axis) * (dot < 0 ? -1 : 1);
    shape.rotation[axis] = std::lerp(old, double(scalar(column(current, transform_, 1), row, axis)), alpha);
    length += shape.rotation[axis] * shape.rotation[axis];
  }
  length = std::sqrt(length);
  if (length) for (auto& value : shape.rotation) value /= length;
  else shape.rotation = {0, 0, 0, 1};
  shape.kind = word(column(current, pickable_, 0), row);
  shape.radius = scalar(column(current, pickable_, 1), row);
  shape.height = scalar(column(current, pickable_, 2), row);
  shape.size = {scalar(column(current, pickable_, 4), row, 0), scalar(column(current, pickable_, 4), row, 1)};
  return Body{id, shape};
}

const CameraFrame& Interaction::cameraAt(double x, double y) const {
  for (auto it = cameras_.rbegin(); it != cameras_.rend(); ++it) {
    const auto [left, top, width, height] = it->viewport;
    if (x >= left && x <= left + width && y >= top && y <= top + height) return *it;
  }
  return camera_;
}

PickRay Interaction::ray(double x, double y) const {
  x = (x + 1) / 2;
  y = (1 - y) / 2;
  const auto& camera = cameraAt(x, y);
  const auto [left, top, width, height] = camera.viewport;
  const double ndcX = 2 * (x - left) / std::max(1.e-6f, width) - 1;
  const double ndcY = 1 - 2 * (y - top) / std::max(1.e-6f, height);
  Point3 origin{camera.eye[0], camera.eye[1], camera.eye[2]};
  if (camera.orthoHeight > 0) {
    for (size_t axis = 0; axis < 3; ++axis)
      origin[axis] += camera.orthoHeight / 2 * (camera.right[axis] * ndcX * camera.aspect + camera.up[axis] * ndcY);
    return {origin, {camera.forward[0], camera.forward[1], camera.forward[2]}};
  }
  const double scale = core::tangent(camera.fov / 2);
  Point3 direction;
  for (size_t axis = 0; axis < 3; ++axis)
    direction[axis] = camera.forward[axis] + scale * (camera.right[axis] *
        (ndcX - 2 * camera.viewOffset[0]) * camera.aspect + camera.up[axis] * (ndcY + 2 * camera.viewOffset[1]));
  const double length = std::hypot(direction[0], direction[1], direction[2]);
  if (length) for (auto& value : direction) value /= length;
  return {origin, direction};
}

Interaction::Selected Interaction::select(const PickRay& cast) const {
  Selected result;
  if (!ticks_.current) return result;
  const auto& tick = *ticks_.current;
  const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  const auto ids = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
  double nearest = std::numeric_limits<double>::infinity(), claimed = nearest;
  for (uint32_t row = 0; row < tick.extent; ++row) {
    const auto found = body(row);
    if (!found) continue;
    const auto hit = intersect(cast, found->shape);
    if (!hit) continue;
    if (hit->distance < nearest || (hit->distance == nearest && found->id < result.entity)) {
      nearest = hit->distance;
      result.hit = hit;
      result.entity = found->id;
    }
    if (present(mask, target_, row) &&
        (hit->distance < claimed || (hit->distance == claimed && int64_t(found->id) < result.target))) {
      claimed = hit->distance;
      result.target = found->id;
    }
  }
  if (result.target < 0)
    for (uint32_t row = 0; row < tick.extent; ++row) {
      if (!present(mask, target_, row) || !present(mask, background_, row) || present(mask, hidden_, row)) continue;
      const auto id = word(ids, row);
      if (result.target < 0 || int64_t(id) < result.target) result.target = id;
    }
  return result;
}

bool Interaction::valid(uint32_t entity) const {
  if (!ticks_.current) return false;
  const auto& tick = *ticks_.current;
  const uint32_t row = entity & 0xfffff;
  if (row >= tick.extent || word(column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID), row) != entity) return false;
  const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  return present(mask, target_, row) && !present(mask, hidden_, row) &&
      (present(mask, pickable_, row) || present(mask, background_, row));
}

Interaction::Sample Interaction::sample(peach_pointer_phase phase, uint32_t id, double x, double y,
    double width, double height, double time) const {
  const auto cast = ray(2 * x / width - 1, 1 - 2 * y / height);
  const auto selected = select(cast);
  Sample out{};
  out[0] = phase; out[1] = id; out[2] = 1; out[3] = 0;
  out[4] = phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL ? 0 : 1;
  out[5] = time; out[6] = x; out[7] = y;
  for (int axis = 0; axis < 3; ++axis) {
    out[8 + axis] = cast.origin[axis]; out[11 + axis] = cast.direction[axis];
  }
  out[14] = selected.target;
  out[15] = selected.hit ? double(selected.entity) : -1;
  if (selected.hit) {
    for (int axis = 0; axis < 3; ++axis) {
      out[16 + axis] = selected.hit->point[axis];
      out[19 + axis] = selected.hit->normal[axis];
    }
    out[22] = selected.hit->distance;
  }
  return out;
}

void Interaction::pointer(peach_pointer_phase phase, uint32_t id, double x, double y,
    double width, double height, double time) {
  pointer(phase, id, x, y, width, height, time, 1, 0,
      phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL ? 0 : 1);
}

void Interaction::pointer(peach_pointer_phase phase, uint32_t id, double x, double y,
    double width, double height, double time, uint32_t type, int32_t button, uint32_t buttons) {
  std::function<void()> notify;
  {
    const std::lock_guard guard(lock_);
    if (!ticks_.current || !(width > 0) || !(height > 0)) return;
    auto next = sample(phase, id, x, y, width, height, time);
    next[2] = type; next[3] = button; next[4] = buttons;
    const auto sequence = ++sequence_;
    if (phase == PEACH_POINTER_DOWN) {
      if (pointers_.contains(id)) return;
      const auto target = int64_t(next[14]);
      const bool capture = target >= 0 && word(column(*ticks_.current, target_, 0), uint32_t(target) & 0xfffff) != 0;
      pointers_.emplace(id, Active{target, capture, next});
      if (target < 0) motion_.down(id, x, y);
    } else {
      const auto found = pointers_.find(id);
      if (found == pointers_.end()) return;
      auto& active = found->second;
      if (active.target >= 0 && !valid(uint32_t(active.target))) {
        next = active.last;
        next[0] = PEACH_POINTER_CANCEL; next[4] = 0; next[5] = time; next[14] = active.target;
        pointers_.erase(found);
      } else {
        if (active.capture || active.target < 0) next[14] = active.target;
        if (active.target < 0) {
          if (phase == PEACH_POINTER_MOVE) motion_.move(sequence, id, x, y, time);
          else motion_.up(id, time, phase == PEACH_POINTER_CANCEL);
        }
        active.last = next;
        if (phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL) pointers_.erase(found);
      }
    }
    queue_.insert(queue_.end(), next.begin(), next.end());
    notify = onInput_;
  }
  if (notify) notify();
}

void Interaction::activate(uint32_t entity, double width, double height, double time) {
  std::function<void()> notify;
  {
    const std::lock_guard guard(lock_);
    if (!(width > 0) || !(height > 0) || !ticks_.current) return;
    const auto shape = body(entity & 0xfffff);
    if (!shape || shape->id != entity) return;
    Point3 local = shape->shape.offset;
    if (shape->shape.kind == 0) local[1] += shape->shape.height / 2;
    for (int axis = 0; axis < 3; ++axis) local[axis] *= shape->shape.scale[axis];
    auto position = rotate(local, shape->shape.rotation);
    for (int axis = 0; axis < 3; ++axis) position[axis] += shape->shape.position[axis];
    const auto& m = camera_.projection;
    const double w = m[3] * position[0] + m[7] * position[1] + m[11] * position[2] + m[15];
    if (w <= 0) return;
    const auto [left, top, viewWidth, viewHeight] = camera_.viewport;
    const double ndcX = (m[0] * position[0] + m[4] * position[1] + m[8] * position[2] + m[12]) / w;
    const double ndcY = (m[1] * position[0] + m[5] * position[1] + m[9] * position[2] + m[13]) / w;
    const double x = width * (left + viewWidth * (1 + ndcX) / 2);
    const double y = height * (top + viewHeight * (1 - ndcY) / 2);
    auto event = sample(PEACH_POINTER_DOWN, UINT32_MAX, x, y, width, height, time);
    event[14] = valid(entity) ? entity : -1;
    queue_.insert(queue_.end(), event.begin(), event.end());
    event[0] = PEACH_POINTER_UP; event[4] = 0;
    queue_.insert(queue_.end(), event.begin(), event.end());
    notify = onInput_;
  }
  if (notify) notify();
}

bool Interaction::hasCameraMotion() const {
  const std::lock_guard guard(lock_);
  return motion_.active();
}

bool Interaction::hasPendingInput() const {
  const std::lock_guard guard(lock_);
  return !queue_.empty();
}

void Interaction::setOnInput(std::function<void()> callback) {
  const std::lock_guard guard(lock_);
  onInput_ = std::move(callback);
}

std::optional<hit::WorldHit> Interaction::pick(double x, double y) const {
  const std::lock_guard guard(lock_);
  const auto selected = select(ray(x, y));
  if (!selected.hit) return {};
  return hit::WorldHit{selected.entity, {float(selected.hit->point[0]), float(selected.hit->point[1]), float(selected.hit->point[2])}};
}

std::vector<hit::WorldElement> Interaction::elements() const {
  const std::lock_guard guard(lock_);
  if (!ticks_.current || labels_.empty()) return {};
  std::vector<hit::WorldElement> result;
  const auto& m = camera_.projection;
  const auto [viewLeft, viewTop, viewWidth, viewHeight] = camera_.viewport;
  const auto& tick = *ticks_.current;
  for (uint32_t row = 0; row < tick.extent; ++row) {
    const auto shape = body(row);
    if (!shape) continue;
    const auto label = labels_.find(shape->id);
    if (label == labels_.end()) continue;
    const auto& s = shape->shape;
    const Point3 half = s.kind == 1 ? s.halfExtents : s.kind == 2 ? Point3{s.size[0] / 2, 0, s.size[1] / 2} : Point3{s.radius, s.height / 2, s.radius};
    Point3 center = s.offset;
    if (s.kind == 0) center[1] += s.height / 2;
    double left = 1, right = 0, top = 1, bottom = 0;
    for (int bits = 0; bits < 8; ++bits) {
      Point3 p;
      for (int axis = 0; axis < 3; ++axis) p[axis] = (center[axis] + (bits & (1 << axis) ? half[axis] : -half[axis])) * s.scale[axis];
      p = rotate(p, s.rotation);
      for (int axis = 0; axis < 3; ++axis) p[axis] += s.position[axis];
      const double w = m[3]*p[0] + m[7]*p[1] + m[11]*p[2] + m[15];
      if (w <= 0) continue;
      const double u = (1 + (m[0]*p[0] + m[4]*p[1] + m[8]*p[2] + m[12]) / w) / 2;
      const double v = (1 - (m[1]*p[0] + m[5]*p[1] + m[9]*p[2] + m[13]) / w) / 2;
      left = std::min(left, u); right = std::max(right, u); top = std::min(top, v); bottom = std::max(bottom, v);
    }
    left = std::max(left, 0.); right = std::min(right, 1.); top = std::max(top, 0.); bottom = std::min(bottom, 1.);
    if (left >= right || top >= bottom) continue;
    Point3 p;
    for (int axis = 0; axis < 3; ++axis) p[axis] = center[axis] * s.scale[axis];
    p = rotate(p, s.rotation);
    result.push_back({{shape->id, {float(p[0]+s.position[0]), float(p[1]+s.position[1]), float(p[2]+s.position[2])}},
        {viewLeft + left * viewWidth, viewTop + top * viewHeight,
            (right - left) * viewWidth, (bottom - top) * viewHeight}, label->second});
  }
  return result;
}

void Interaction::publish(Ticks ticks, const FrameStats& frame) {
  // offscreen passes leave the last displayed scene and its input coordinates intact
  const auto cameras = frame.views;
  if (cameras.empty()) return;
  std::function<void()> notify;
  {
    const std::lock_guard guard(lock_);
    ticks_ = std::move(ticks);
    cameras_.assign(cameras.begin(), cameras.end());
    camera_ = cameras.front();
    presented_ = frame.primaryPose;
    if (const auto& tick = ticks_.current; tick && camera_.entity) {
      const auto ids = column(*tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID);
      std::erase_if(snapshots_, [&](const auto& old) {
        return word(ids, old.entity & 0xfffff) != old.entity;
      });
      for (const auto& latest : cameras) {
        const auto found = std::ranges::find(snapshots_, latest.entity, &CameraFrame::entity);
        if (found == snapshots_.end()) snapshots_.push_back(latest);
        else *found = latest;
      }
    }
    for (auto it = pointers_.begin(); it != pointers_.end();) {
      if (it->second.target < 0 || valid(uint32_t(it->second.target))) { ++it; continue; }
      auto event = it->second.last;
      event[0] = PEACH_POINTER_CANCEL; event[4] = 0; event[14] = it->second.target;
      queue_.insert(queue_.end(), event.begin(), event.end());
      it = pointers_.erase(it);
      notify = onInput_;
    }
  }
  if (notify) notify();
}

std::optional<std::array<float, 40>> Interaction::snapshot(uint32_t entity) const {
  const std::lock_guard guard(lock_);
  const auto found = std::ranges::find(snapshots_, entity, &CameraFrame::entity);
  if (found == snapshots_.end()) return {};
  const auto& [matrix, eye, forward, right, up, fov, aspect, alpha, offset, height, near, far,
      viewport, logical, camera] = *found;
  const auto [x, y, w, h] = viewport;
  std::array<float, 40> out;
  std::ranges::copy(matrix, out.begin());
  const float values[] = {eye[0], eye[1], eye[2], forward[0], forward[1], forward[2],
      right[0], right[1], right[2], up[0], up[1], up[2], fov, aspect, offset[0], offset[1],
      height, near, far, x * logical[0], y * logical[1], std::max(1.f, w * logical[0]),
      std::max(1.f, h * logical[1]), alpha};
  std::ranges::copy(values, out.begin() + matrix.size());
  return out;
}

void Interaction::labels(std::map<uint32_t, std::string> labels) {
  const std::lock_guard guard(lock_);
  labels_ = std::move(labels);
}

std::vector<double> Interaction::drain() {
  const std::lock_guard guard(lock_);
  std::vector<double> result;
  result.swap(queue_);
  delivered_ = sequence_;
  return result;
}

void Interaction::cancel() {
  std::function<void()> notify;
  {
    const std::lock_guard guard(lock_);
    if (!pointers_.empty()) notify = onInput_;
    for (const auto& [_, active] : pointers_) {
      auto event = active.last;
      event[0] = PEACH_POINTER_CANCEL; event[4] = 0; event[14] = active.target;
      queue_.insert(queue_.end(), event.begin(), event.end());
    }
    pointers_.clear();
    motion_.disable();
  }
  if (notify) notify();
}

void Interaction::acknowledge(double speed) {
  const std::lock_guard guard(lock_);
  motion_.acknowledge(delivered_, speed);
}

Camera Interaction::predict(const Ticks& ticks, Camera camera, uint32_t entity, double speed,
    OrbitMotion::Clock::time_point now) {
  const std::lock_guard guard(lock_);
  if (!ticks.current) return camera;
  const auto& tick = *ticks.current;
  const auto row = entity & 0xfffff;
  const auto mask = column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_MASK);
  if (row >= tick.extent || word(column(tick, PEACH_WORLD_ENTITIES, PEACH_WORLD_ENTITY_ID), row) != entity ||
      !present(mask, orbit_, row)) {
    motion_.disable();
    return camera;
  }
  const auto value = [&](uint32_t field, uint32_t lane = 0) { return scalar(column(tick, orbit_, field), row, lane); };
  OrbitMotion::Options options{{value(0, 0), value(0, 1), value(0, 2)},
      {value(1, 0), value(1, 1)}, {value(2, 0), value(2, 1)}, value(3), value(4)};
  if (options.polar[0] > options.polar[1] || options.radius[0] > options.radius[1]) return camera;
  motion_.options(options);
  const auto predicted = motion_.apply({camera.position, camera.rotation}, speed, now);
  camera.position = predicted.position;
  camera.rotation = predicted.rotation;
  return camera;
}

std::optional<Camera> Interaction::presented() const {
  const std::lock_guard guard(lock_);
  return presented_;
}

}
