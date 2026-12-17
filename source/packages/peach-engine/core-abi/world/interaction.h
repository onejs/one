#pragma once

#include "../../native/core/input/world_target.h"
#include "picking.h"
#include "renderer.h"
#include "orbit.h"
#include <functional>
#include <map>
#include <mutex>

namespace peach::world {

class Interaction final : public peach::hit::WorldTarget {
 public:
  Interaction(uint32_t transform, uint32_t pickable, uint32_t hidden,
      uint32_t target, uint32_t background, uint32_t orbit);
  void pointer(peach_pointer_phase phase, uint32_t pointer, double x, double y,
      double width, double height, double time) override;
  void pointer(peach_pointer_phase phase, uint32_t pointer, double x, double y,
      double width, double height, double time, uint32_t type, int32_t button, uint32_t buttons);
  void activate(uint32_t entity, double width, double height, double time) override;
  std::optional<hit::WorldHit> pick(double x, double y) const override;
  std::vector<hit::WorldElement> elements() const override;
  void publish(Ticks ticks, std::span<const CameraFrame> cameras);
  std::optional<std::array<float, 40>> snapshot(uint32_t camera) const;
  void labels(std::map<uint32_t, std::string> labels);
  std::vector<double> drain();
  void cancel();
  void acknowledge(double speed);
  Camera predict(const Ticks& ticks, Camera camera, uint32_t entity, double speed,
      OrbitMotion::Clock::time_point now);
  std::optional<Camera> presented() const;
  void presented(Camera camera);
  bool hasCameraMotion() const;
  bool hasPendingInput() const;
  void setOnInput(std::function<void()> callback);

 private:
  using Sample = std::array<double, 23>;
  struct Active { int64_t target; bool capture; Sample last; };
  struct Body { uint32_t id; PickShape shape; };
  struct Selected { int64_t target = -1; std::optional<PickIntersection> hit; uint32_t entity = 0; };
  std::optional<Body> body(uint32_t row) const;
  const CameraFrame& cameraAt(double x, double y) const;
  PickRay ray(double x, double y) const;
  Selected select(const PickRay& ray) const;
  bool valid(uint32_t entity) const;
  Sample sample(peach_pointer_phase phase, uint32_t id, double x, double y,
      double width, double height, double time) const;

  const uint32_t transform_, pickable_, hidden_, target_, background_, orbit_;
  mutable std::mutex lock_;
  Ticks ticks_;
  CameraFrame camera_{};
  std::vector<CameraFrame> cameras_;
  std::vector<CameraFrame> snapshots_;
  std::map<uint32_t, std::string> labels_;
  std::map<uint32_t, Active> pointers_;
  std::vector<double> queue_;
  uint64_t sequence_ = 0, delivered_ = 0;
  OrbitMotion motion_;
  std::optional<Camera> presented_;
  std::function<void()> onInput_;
};

}
