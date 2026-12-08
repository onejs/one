#ifndef PEACH_CORE_REACT_NODE_API_H_
#define PEACH_CORE_REACT_NODE_API_H_

// Direct C++ node, query, geometry, style, gradient, text, text-field, control,
// and binding-fence APIs for cross-chunk callers. Replaces the frame-path JS
// wrappers in:
//   engine/node.ts, engine/native-scene-author.ts, engine/native-node-queries.ts,
//   engine/native-style-store.ts, engine/native-node-geometry.ts,
//   engine/native-app-values.ts, engine/native-value.ts, engine/native-controls.ts,
//   engine/native-gradient.ts, engine/native-text-field.ts,
//   engine/native-text-host-mutations.ts, render-worker/native-hot-ops.ts,
//   render-worker/shared-tree-{codec,inbox,values}.ts, render-worker/tree-sync-port.ts.

#include "node_table.h"
#include "peach_core.h"
#include "react_commit.h"
#include "scene_client.h"
#include "scene_slots.h"
#include "style/gradient_style.h"
#include "style/rn_style_normalize.h"
#include "style/style_store.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach_react {

// --- Node identity, topology & lifecycle (replaces node.ts, native-node-queries.ts) ---

int resolveSlot(peach_node node);
peach_node handleForSlot(int slot);
bool isNodeLive(peach_node node);
peach_node nodeParent(peach_node node);
std::vector<peach_node> nodeChildren(peach_node node);
int32_t nodeTag(peach_node node);
peach_node nodeForTag(int32_t tag);
double nodeRecordValue(peach_node node, int column);
void setNodeRecordValue(peach_node node, int column, double value);
void releaseNode(peach_node node, bool subtree = true);

// --- Authored props, handlers & styles (replaces native-scene-author.ts, native-style-store.ts) ---

const peach_commit::AuthoredNodeState* nodeState(int slot);
uint32_t nodeHandlerId(int slot, uint32_t fieldHash);
uint32_t nodeHandlerId(int slot, std::string_view propName);
int installNodeStyle(int slot, const peach_commit::CommitValue& rawStyle, bool initial = false);
void applyNodeNativeProps(peach_node node, const peach_commit::CommitValue& patch,
                          bool animated = false);
void connectNodeStyle(peach_node node, double owner, const peach_commit::CommitValue& style);
void disconnectNodeStyle(peach_node node, double owner);

// --- Gradient & style family queries (replaces native-gradient.ts, native-style-store.ts) ---

bool nodeHasGradientLayers(int slot);
size_t nodeGradientLayerCount(int slot);
peach_style_store::BorderBox nodeBorderBox(int slot, bool dark);
peach_style_store::OutlineStroke nodeVisualOutline(int slot, bool dark);
peach_style_store::LegacyShadow nodeLegacyShadow(int slot, bool dark);
size_t nodeBoxShadowCount(int slot);
peach_style_store::BoxShadow nodeBoxShadow(int slot, size_t index, bool dark);

// --- Geometry, bounds & clocks (replaces native-node-geometry.ts) ---

struct NodeBoundsDamage {
  double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0;
  bool full = false, none = true;
};

std::array<double, 4> nodeLayoutRect(peach_node node);
double nodeLayoutHeight(peach_node node);
bool focusWithin(peach_node node);
bool nodePresentedBounds(peach_node node, double outRect[4]);
std::array<double, 2> nodeAbsolutePosition(peach_node node, bool includeSelf = true,
                                           bool ignorePresentation = false);
NodeBoundsDamage nodeBoundsDamage(peach_node node, double outset = 0.0);
uint64_t sceneGeometryEpoch();
uint64_t sceneTopologyRevision();

// --- Text host mutations (replaces native-text-host-mutations.ts) ---

uint32_t writeTextHost(peach_node node, std::u16string_view text, bool isFragment);
std::u16string readTextHost(int slot, bool inspect = false);

// --- TextInput fields (replaces native-text-field.ts) ---

enum class TextFieldRefOp : int {
  kReady = 0,
  kFocus = 1,
  kBlur = 2,
  kClear = 3,
  kFocused = 4,
  kSelection = 5,
  kSyncSelection = 6,
};

bool hasTextInputField(peach_node node);
int syncTextInputFieldValue(peach_node node, std::u16string value);
bool dispatchTextFieldRef(peach_node node, TextFieldRefOp op, double start = 0.0,
                          double end = 0.0);

// --- Controls & core events (replaces native-controls.ts) ---

bool isControlNode(peach_node node);
bool activateControl(peach_node node);
std::vector<peach_event> drainSceneCoreEvents();

// --- Cross-worker scene binding fence (replaces shared-tree-inbox.ts encodeAppSceneBinding) ---

struct SceneBindingFence {
  uint64_t publisher = 0;
  uint32_t epoch = 0;
  uint32_t transaction = 0;
  uint32_t surface = 0;
  uint32_t generation = 0;
  uint32_t flags = 0;
  uint64_t sequence = 0;
  std::span<const uint32_t> exits{};
};

// Encodes an AppSceneBindingHeader + exit tag array into `out` (48 + 4*N bytes).
// Returns false if any field fails validation.
bool encodeSceneBindingFence(const SceneBindingFence& fence, std::vector<uint8_t>& out);

}  // namespace peach_react

extern "C" {
// Cross-chunk scene entry points consumed by animation_boundaries.h (s329844)
int8_t peach_scene_node_surface_owner_kind(int32_t scene_slot, int32_t home_root_slot);
int32_t peach_scene_tag_to_slot(int32_t view_tag);
bool peach_scene_write_driven_style_lane(int32_t scene_slot, uint32_t field_id, uint8_t value_kind,
                                         double number_value, uint32_t color_argb);
bool peach_scene_style_field_affects_layout(uint32_t field_id);
void peach_scene_mark_wire_style_changed(int32_t scene_slot);
}

#endif  // PEACH_CORE_REACT_NODE_API_H_
