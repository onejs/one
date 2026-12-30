#ifndef PEACH_CORE_SCENE_H_
#define PEACH_CORE_SCENE_H_

#include "peach_core.h"
#include "scene_record_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_scene_owner {
  // assigned by the host for one publisher lifetime, preserved across module adoption.
  uint64_t publisher;
  uint32_t surface;
  uint32_t generation;
} peach_scene_owner;

typedef enum peach_scene_batch_flags {
  PEACH_SCENE_FULL = 1,
  PEACH_SCENE_RETIRE = 2,
} peach_scene_batch_flags;

// topology stage operations 6 and 7 carry scroll commands and records, 10 animation
// commands, 12 and 13 probe queries and writes, 14 authored node records and 15 image records
enum {
  PEACH_SCENE_TOPOLOGY_IMPORT = 8,
  PEACH_SCENE_TOPOLOGY_PUBLISH = 9,
  PEACH_SCENE_TOPOLOGY_FORGET = 11,
  PEACH_SCENE_TOPOLOGY_PROBE = 12,
  PEACH_SCENE_TOPOLOGY_PROBE_WRITE = 13,
  PEACH_SCENE_TOPOLOGY_AUTHOR = 14,
  // an image leaf's record (native/core/image_record.h) at the parent address
  // with the sibling byte length; length 0 clears it
  PEACH_SCENE_TOPOLOGY_IMAGE = 15,
  PEACH_SCENE_TOPOLOGY_PAINT_STATE = 16,
  // unit count, original UTF-16 units, then the rendered UTF-8 bytes
  PEACH_SCENE_TOPOLOGY_TEXT_UTF16 = 17,
  // a family header (two u32s), then style entries
  PEACH_SCENE_TOPOLOGY_STYLE_FAMILY = 18,
};

typedef struct peach_scene_batch {
  uint32_t version;
  uint32_t bytes;
  peach_scene_owner owner;
  uint64_t sequence;
  peach_node root;
  uint32_t flags;
  uint32_t operations;
} peach_scene_batch;

// little-endian records follow the header, each padded with zeroes to eight bytes.
// length includes the record header and padding; flags are zero; all node handles name
// the sender.
typedef struct peach_scene_record {
  uint16_t type;
  uint16_t flags;
  uint32_t length;
  peach_node node;
} peach_scene_record;

typedef struct peach_scene_node_record {
  uint32_t kind;
  int32_t tag;
  uint32_t hostFlags;
  uint32_t reserved;
  double fabricTextEpsilon;
} peach_scene_node_record;

// the sender's resolved scene lanes that no style record derives: its
// structural and style flags, text role, the opacity, shadow opacity and z
// order its own readers resolved, and its scroll, pinned header and zoom state
typedef struct peach_scene_lanes_record {
  double opacity;
  double shadowOpacity;
  double zIndex;
  double scrollX;
  double scrollY;
  double zoomScale;
  int32_t flags;
  uint16_t textRole;
  uint8_t clipAxis, clipMode;
  double stickyHidden;
  double clipInsets[4];
} peach_scene_lanes_record;

typedef struct peach_scene_text_record {
  uint32_t bytes;
  uint32_t reserved;
} peach_scene_text_record;

typedef struct peach_scene_identity {
  peach_scene_owner owner;
  peach_node node;
} peach_scene_identity;

#ifdef __cplusplus
}

#include "../scene_table.h"

namespace peach_core_scene {
// flags each realm derives for itself: its resolved matrices, presented box
// and paint boundary recordings never cross in a lanes record
constexpr int kRealmFlags = peach_scene::kTransform | peach_scene::kLayoutTransform |
    peach_scene::kPresentedBox | peach_scene::kJsBoundary | peach_scene::kLiveChunk |
    peach_scene::kJsBoundaryDirty;
constexpr uint32_t kNodeHostPaper = 1u << 0;
constexpr uint32_t kNodeHostAndroidLinearText = 1u << 1;
constexpr uint32_t kNodeHostSvgColorUsesPaintOpacity = 1u << 2;
constexpr uint32_t kNodeHostCoreAnimationLayer = 1u << 3;
constexpr uint32_t kNodeHostRotationUsesArrivingFrame = 1u << 4;
constexpr uint32_t kNodeHostReactAuthored = 1u << 5;
// recorded scenes carry bits 6 and 7, which nothing reads any more
constexpr uint32_t kNodeHostReserved = 3u << 6;
constexpr uint32_t kNodeHostOne = 1u << 8;
constexpr uint32_t kNodeHostSwiftLayout = 1u << 9;
constexpr uint32_t kNodeHostFlagsMask =
    kNodeHostPaper | kNodeHostAndroidLinearText | kNodeHostSvgColorUsesPaintOpacity |
    kNodeHostCoreAnimationLayer | kNodeHostRotationUsesArrivingFrame | kNodeHostReactAuthored |
    kNodeHostReserved | kNodeHostOne | kNodeHostSwiftLayout;
}  // namespace peach_core_scene

static_assert(sizeof(peach_scene_owner) == 16);
static_assert(sizeof(peach_scene_batch) == 48);
static_assert(sizeof(peach_scene_record) == 16);
static_assert(sizeof(peach_scene_node_record) == 24);
static_assert(sizeof(peach_scene_lanes_record) == 96);
static_assert(sizeof(peach_scene_scroll_paint_record) == 64);
static_assert(sizeof(peach_scene_svg_picture_record) == 24);
static_assert(sizeof(peach_scene_text_record) == 8);
#endif

#endif
