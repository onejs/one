#pragma once

#include "../peach_core.h"
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace peach::hit {

struct WorldHit {
  uint32_t entity;
  std::array<float, 3> point;
};

struct WorldElement {
  WorldHit hit;
  peach_rect bounds;
  std::string label;
};

class WorldTarget {
 public:
  virtual ~WorldTarget() = default;
  virtual void pointer(peach_pointer_phase phase, uint32_t pointer, double x, double y,
      double width, double height, double time) = 0;
  virtual void activate(uint32_t entity, double width, double height, double time) = 0;
  virtual std::optional<WorldHit> pick(double x, double y) const = 0;
  virtual std::vector<WorldElement> elements() const = 0;
};

bool setWorldTarget(peach_core* core, peach_node node, std::shared_ptr<WorldTarget> target);
std::vector<WorldElement> worldElements(peach_core* core, peach_node node);
bool activateWorldEntity(peach_core* core, peach_node node, uint32_t entity);

}
