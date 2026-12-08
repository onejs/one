#pragma once

#include "../peach_core_world.h"
#include "animation.h"

#include <chrono>
#include <memory>
#include <vector>

namespace peach::world {

struct Range {
  uint32_t first = UINT32_MAX;
  uint32_t end = 0;

  void merge(Range other);
};

struct Column {
  peach_world_column layout;
  std::vector<uint8_t> bytes;
  Range dirty;
};

struct Tick {
  uint64_t number = 0;
  uint32_t capacity = 0;
  uint32_t extent = 0;
  std::chrono::steady_clock::time_point committed;
  std::vector<Column> columns;
  AnimationFrame animation;
};

struct Ticks {
  std::shared_ptr<const Tick> previous;
  std::shared_ptr<const Tick> current;
};

peach_status create(uint32_t capacity, peach_world** out);
std::shared_ptr<Animator>& animator(peach_world& world);
peach_status animationAsset(peach_world* world, uint32_t id, std::span<const uint32_t> words);
peach_status animate(peach_world* world, float dt, std::span<uint32_t> words);

// holds both immutable ticks while the render owner reads or uploads them.
Ticks readTicks(peach_world* world);

#ifdef __APPLE__
// the observer may signal a consumer but must not call back into the world
void observeTick(peach_world* world, void (*notify)(void*), void* context);
#endif

}
