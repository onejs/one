#include "world.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>

using peach::world::Range;
using peach::world::Tick;

struct peach_world_buffer {
  std::atomic<size_t> refs{1};
  size_t bytes;
  void* data;
};

namespace {
using Buffer = std::unique_ptr<peach_world_buffer, decltype(&peach_world_release_buffer)>;

Buffer allocate(size_t bytes) {
  Buffer buffer(new (std::nothrow) peach_world_buffer{1, bytes, nullptr}, peach_world_release_buffer);
  if (buffer) {
    buffer->data = std::calloc(1, bytes);
    if (!buffer->data) buffer.reset();
  }
  return buffer;
}

struct WorkingColumn {
  peach_world_column layout;
  Buffer buffer;
};

struct Slot {
  std::shared_ptr<Tick> tick;
  std::vector<Range> pending;
};
}

struct peach_world {
  std::atomic<size_t> refs{1};
  uint32_t capacity;
  std::vector<WorkingColumn> columns;
  std::vector<Range> dirty;
  std::array<Slot, 3> slots;
  int previous = 0;
  int current = 1;
  std::mutex publish;
  void (*notifyTick)(void*) = nullptr;
  void* tickContext = nullptr;
  std::shared_ptr<peach::world::Animator> animation;
};

namespace peach::world {

void Range::merge(Range other) {
  if (other.first >= other.end) return;
  first = std::min(first, other.first);
  end = std::max(end, other.end);
}

std::shared_ptr<Animator>& animator(peach_world& world) { return world.animation; }

namespace animation {
[[gnu::noinline]] void publish(const Animator& animator, AnimationFrame& next) {
  const auto& frame = animator.frame();
  if (next.revision == frame.revision) return;
  if (frame.palettes.empty()) next = {.revision = frame.revision};
  else next = frame;
}
}

Ticks readTicks(peach_world* world) {
  const std::lock_guard lock(world->publish);
  const auto& current = world->slots[world->current].tick;
  const auto& previous = world->slots[world->previous].tick;
  return {previous ? previous : current, current};
}

void observeTick(peach_world* world, void (*notify)(void*), void* context) {
  const std::lock_guard lock(world->publish);
  world->notifyTick = notify;
  world->tickContext = context;
}

}

extern "C" peach_status peach_world_create(peach_core* core, peach_node view,
    const peach_world_column* columns, size_t count, uint32_t capacity, peach_world** out) {
  if (!core || !out || !capacity || (count && !columns) || count > UINT32_MAX)
    return PEACH_E_INVALID;
  if (view != PEACH_NODE_NONE) {
    peach_rect bounds;
    const auto status = peach_node_frame(core, view, &bounds);
    if (status != PEACH_OK) return status;
  }
  peach_world* world = nullptr;
  const auto status = peach::world::create(capacity, &world);
  if (status != PEACH_OK) return status;
  std::unique_ptr<peach_world> pending(world);
  for (size_t index = 0; index < count; ++index) {
    uint32_t column;
    const auto added = peach_world_add_column(world, &columns[index], &column);
    if (added != PEACH_OK) return added;
  }
  *out = pending.release();
  return PEACH_OK;
}

peach_status peach::world::create(uint32_t capacity, peach_world** out) {
  if (!capacity || !out) return PEACH_E_INVALID;
  auto* world = new (std::nothrow) peach_world;
  if (!world) return PEACH_E_NO_MEMORY;
  world->capacity = capacity;
  *out = world;
  return PEACH_OK;
}

extern "C" void peach_world_destroy(peach_world* world) {
  if (world && world->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete world;
}

extern "C" void peach_world_retain(peach_world* world) {
  world->refs.fetch_add(1, std::memory_order_relaxed);
}

extern "C" peach_status peach_world_add_column(peach_world* world,
    const peach_world_column* column, uint32_t* out) {
  if (!world || !column || !out || !column->stride || (column->flags & ~PEACH_WORLD_RENDER) ||
      world->columns.size() == UINT32_MAX) return PEACH_E_INVALID;
  for (const auto& existing : world->columns)
    if (existing.layout.component == column->component && existing.layout.field == column->field)
      return PEACH_E_SCHEMA;
  if (column->stride > std::numeric_limits<size_t>::max() / world->capacity)
    return PEACH_E_NO_MEMORY;
  auto buffer = allocate(size_t(column->stride) * world->capacity);
  if (!buffer) return PEACH_E_NO_MEMORY;
  *out = uint32_t(world->columns.size());
  world->columns.push_back({*column, std::move(buffer)});
  return PEACH_OK;
}

extern "C" peach_status peach_world_grow(peach_world* world, uint32_t capacity) {
  if (!world || capacity < world->capacity) return PEACH_E_INVALID;
  if (capacity == world->capacity) return PEACH_OK;
  std::vector<Buffer> next;
  next.reserve(world->columns.size());
  for (const auto& column : world->columns) {
    if (column.layout.stride > std::numeric_limits<size_t>::max() / capacity)
      return PEACH_E_NO_MEMORY;
    auto buffer = allocate(size_t(column.layout.stride) * capacity);
    if (!buffer) return PEACH_E_NO_MEMORY;
    std::memcpy(buffer->data, column.buffer->data, column.buffer->bytes);
    next.push_back(std::move(buffer));
  }
  for (size_t i = 0; i < next.size(); ++i) world->columns[i].buffer = std::move(next[i]);
  world->capacity = capacity;
  return PEACH_OK;
}

extern "C" void* peach_world_column_data(peach_world* world, uint32_t column) {
  return world && column < world->columns.size() ? world->columns[column].buffer->data : nullptr;
}

extern "C" peach_world_buffer* peach_world_retain_column(peach_world* world, uint32_t column) {
  if (!world || column >= world->columns.size()) return nullptr;
  auto* buffer = world->columns[column].buffer.get();
  buffer->refs.fetch_add(1, std::memory_order_relaxed);
  return buffer;
}

extern "C" void* peach_world_buffer_data(peach_world_buffer* buffer) {
  return buffer ? buffer->data : nullptr;
}

extern "C" size_t peach_world_buffer_size(const peach_world_buffer* buffer) {
  return buffer ? buffer->bytes : 0;
}

extern "C" void peach_world_release_buffer(peach_world_buffer* buffer) {
  if (buffer && buffer->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    std::free(buffer->data);
    delete buffer;
  }
}

extern "C" peach_status peach_world_commit_tick(peach_world* world, uint64_t tick,
    const uint32_t* ranges, size_t count) {
  if (!world || (count && !ranges) || count > SIZE_MAX / (3 * sizeof(uint32_t)))
    return PEACH_E_INVALID;
  const auto& current = world->slots[world->current].tick;
  if (current && tick <= current->number) return PEACH_E_STATE;
  const size_t size = world->columns.size();
  world->dirty.assign(size, {});
  for (size_t i = 0; i < count; ++i) {
    const uint32_t column = ranges[i * 3];
    const Range range{ranges[i * 3 + 1], ranges[i * 3 + 2]};
    if (column >= size || range.first > range.end || range.end > world->capacity ||
        !(world->columns[column].layout.flags & PEACH_WORLD_RENDER)) return PEACH_E_INVALID;
    world->dirty[column].merge(range);
  }

  const int write = 3 - world->current - world->previous;
  auto& slot = world->slots[write];
  // if the renderer still owns this slot's old tick, give the writer new storage.
  if (!slot.tick || slot.tick.use_count() > 1) {
    slot.tick = current ? std::make_shared<Tick>(*current) : std::make_shared<Tick>();
    slot.pending.clear();
  }
  for (auto& entry : world->slots) {
    entry.pending.resize(size);
    for (size_t i = 0; i < size; ++i) entry.pending[i].merge(world->dirty[i]);
  }
  auto& next = *slot.tick;
  next.extent = current ? current->extent : 0;
  next.columns.resize(size);
  for (size_t i = 0; i < size; ++i) {
    const auto& source = world->columns[i];
    auto& target = next.columns[i];
    target.layout = source.layout;
    if (!(source.layout.flags & PEACH_WORLD_RENDER)) continue;
    auto copy = slot.pending[i];
    target.dirty = world->dirty[i];
    if (source.layout.component == PEACH_WORLD_ENTITIES && source.layout.field == PEACH_WORLD_ENTITY_MASK)
      next.extent = std::max(next.extent, target.dirty.end);
    const size_t oldSize = target.bytes.size();
    if (oldSize < source.buffer->bytes) {
      target.bytes.resize(source.buffer->bytes);
      copy.merge({uint32_t(oldSize / source.layout.stride), world->capacity});
    }
    const size_t lastSize = current && i < current->columns.size() ? current->columns[i].bytes.size() : 0;
    if (lastSize < source.buffer->bytes)
      target.dirty.merge({uint32_t(lastSize / source.layout.stride), world->capacity});
    if (copy.first < copy.end) {
      const size_t offset = size_t(copy.first) * source.layout.stride;
      std::memcpy(target.bytes.data() + offset,
          static_cast<const uint8_t*>(source.buffer->data) + offset,
          size_t(copy.end - copy.first) * source.layout.stride);
    }
  }
  slot.pending.clear();
  if (world->animation) peach::world::animation::publish(*world->animation, next.animation);
  next.number = tick;
  next.capacity = world->capacity;
  next.committed = std::chrono::steady_clock::now();
  const std::lock_guard lock(world->publish);
  world->previous = world->current;
  world->current = write;
  if (world->notifyTick) world->notifyTick(world->tickContext);
  return PEACH_OK;
}
