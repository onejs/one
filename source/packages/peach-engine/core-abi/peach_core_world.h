#ifndef PEACH_CORE_WORLD_H_
#define PEACH_CORE_WORLD_H_

#include "../native/core/peach_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_world peach_world;
typedef struct peach_world_buffer peach_world_buffer;

enum {
  PEACH_WORLD_RENDER = 1,
  PEACH_WORLD_ENTITY_MASK = 0,
  PEACH_WORLD_ENTITY_ID = 1,
};
#define PEACH_WORLD_ENTITIES UINT32_MAX

typedef struct peach_world_column {
  uint32_t component;
  uint32_t field;
  uint32_t stride;
  uint32_t flags;
} peach_world_column;

// view may be PEACH_NODE_NONE when the simulation starts before its view mounts.
peach_status peach_world_create(peach_core* core, peach_node view,
    const peach_world_column* columns, size_t count, uint32_t capacity, peach_world** out);
void peach_world_destroy(peach_world* world);
void peach_world_retain(peach_world* world);
peach_status peach_world_add_column(peach_world* world, const peach_world_column* column, uint32_t* out);
peach_status peach_world_grow(peach_world* world, uint32_t capacity);

// one app-thread writer. addresses are stable until grow or destroy. a retained
// buffer keeps its allocation alive across both, e.g. for an ArrayBuffer view.
void* peach_world_column_data(peach_world* world, uint32_t column);
peach_world_buffer* peach_world_retain_column(peach_world* world, uint32_t column);
void* peach_world_buffer_data(peach_world_buffer* buffer);
size_t peach_world_buffer_size(const peach_world_buffer* buffer);
void peach_world_release_buffer(peach_world_buffer* buffer);

// count triples of (column, first entity index, past-the-end index). the first
// tick may be zero. every later tick must be greater than the last.
peach_status peach_world_commit_tick(peach_world* world, uint64_t tick,
    const uint32_t* dirty_ranges, size_t count);

typedef struct peach_world_hit {
  peach_node view;
  uint32_t entity;
  float point[3];
} peach_world_hit;

// surface coordinates in points. PEACH_E_STATE means no entity at the point.
peach_status peach_world_pick(peach_core* core, peach_surface surface, double x, double y,
    peach_world_hit* out);

#ifdef __cplusplus
}
#endif
#endif
