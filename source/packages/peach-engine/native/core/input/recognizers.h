#pragma once

// shared gesture recognizer table and transaction staging (peach_core_gesture.h)
// over peach::input::PointerArena, used by both closure links and shipping wasm.

#include "../node_table.h"
#include "../peach_core_gesture.h"
#include "../peach_core_value.h"
#include "pointer_arena.h"
#include "responder.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace peach::recognizers {

inline input::gesture::WheelPhase wheelPhase(uint32_t mode) {
  using input::gesture::WheelPhase;
  constexpr WheelPhase phases[] = {WheelPhase::kPinchStart, WheelPhase::kPinchChange,
                                   WheelPhase::kPinchEnd, WheelPhase::kDelta};
  return mode & PEACH_WHEEL_MAGNIFY_FLAG ? phases[mode & 3u] : WheelPhase::kDelta;
}

struct Recognizer {
  enum class State : uint8_t { free, speculative, live };
  uint32_t generation = 1;
  State state = State::free;
  peach_recognizer_kind kind = PEACH_RECOGNIZER_TAP;
  int node = -1;
  int tag = 0;
  peach::input::gesture::Config config;
  peach_gesture_values values{};
  bool valueBinding = false;
  bool updates = false;
  uint8_t observePointers = 0;
  uint8_t changeZone = 0;
  bool tracking = false;
  // the core's own tap or long press on an element (dom/element_state.h),
  // which publishes as PEACH_RECOGNIZER_DOM_TAP or PEACH_RECOGNIZER_DOM_LONG_PRESS
  bool dom = false;
};

struct Change {
  struct Group {
    peach_gesture_group_kind kind;
    std::vector<std::vector<peach_recognizer>> members;
  };
  enum class Op : uint8_t { add, set, remove };
  Op op;
  uint32_t index = 0;
  peach_node node = 0;
  peach::input::gesture::Config config;
  std::vector<peach_recognizer> requireToFail, simultaneousWith, blocks;
  std::vector<Group> groups;
  bool applied = false;
};

struct Table {
  std::vector<Recognizer> slots;
  std::vector<uint32_t> free;
  std::unordered_map<int, std::vector<uint32_t>> byNode;
};

struct CoreState {
  std::vector<uint32_t> generations;
  uint64_t revision = 0;
  int nextTag = 1;
  peach_gesture_host gestureHost{};
};

struct TxnState {
  std::vector<Change> changes;
  std::vector<uint32_t> created;
};

struct Host {
  virtual ~Host() = default;
  virtual peach_core_scene::Table& table() = 0;
  virtual peach::input::PointerArena& input() = 0;
  virtual peach_surface surface() = 0;
  virtual bool valuesAcceptGesture(peach_value id) = 0;
  virtual void valuesGestureSet(peach_value id, double scalar) = 0;
  virtual void emitEvent(const peach_event& event) = 0;
};

int64_t findIndex(const Table& table, peach_recognizer handle);
peach_recognizer handleOf(const Table& table, uint32_t index);

peach_status stageAdd(CoreState& coreState, Table& table, TxnState& txnState,
                      peach_core_scene::Txn& sceneTxn, uint32_t payloadType, int nodeSlot,
                      peach_node node, const peach_recognizer_desc* desc, peach_recognizer* out);
peach_status stageSet(Table& table, TxnState& txnState, peach_core_scene::Table& sceneTable,
                      peach_core_scene::Txn& sceneTxn, uint32_t payloadType,
                      peach_recognizer handle, const peach_recognizer_desc* desc);
peach_status stageRemove(Table& table, TxnState& txnState, peach_core_scene::Table& sceneTable,
                         peach_core_scene::Txn& sceneTxn, uint32_t payloadType,
                         peach_recognizer handle);

void apply(CoreState& coreState, Table& table, TxnState& txnState, Host& host, int slot,
           uint32_t changeIndex);
void committed(CoreState& coreState, Table& table, TxnState& txnState, Host& host);
void abandoned(CoreState& coreState, Table& table, TxnState& txnState);
void retireNode(CoreState& coreState, Table& table, int slot);
// a tap, long press or native view recognizer sits on the slot: a control, as
// a button, a Pressable or a gesture handler button
bool pressable(const Table& table, int slot);
// attaches or removes the element's own tap and long press; their transitions
// publish as PEACH_RECOGNIZER_DOM_TAP and PEACH_RECOGNIZER_DOM_LONG_PRESS
void domGestures(CoreState& coreState, Table& table, peach::input::PointerArena& input, int slot,
                 bool tap, bool hold);
void reset(CoreState& coreState, Table& table, peach::input::Responder& responder);

void onEvent(const CoreState& coreState, Table& table, Host& host, int slot,
             const peach::input::gesture::Event& gesture);
void onPointers(const CoreState& coreState, const Table& table, Host& host, int tag,
                peach_pointer_phase phase, const peach_pointer_point* points, size_t count,
                double time, bool contentTouch);

peach_status bindGestureValues(Table& table, Host& host, bool inTransaction,
                               peach_recognizer handle, const peach_gesture_values* values,
                               uint32_t updates);
peach_status observePointers(Table& table, peach_recognizer handle, uint32_t observe);
size_t readInfo(const Table& table, const peach_core_scene::Table& sceneTable,
                peach_recognizer_info* out, size_t capacity);
int simultaneous(const Table& table, const peach::input::PointerArena& input,
                 peach_recognizer a, peach_recognizer b);
peach_status cancelTouches(Table& table, peach::input::PointerArena& input, bool inTransaction,
                           peach_recognizer handle);
peach_status setState(const CoreState& coreState, Table& table,
                      peach::input::PointerArena& input, bool inTransaction,
                      peach_recognizer handle, peach_gesture_state state, int32_t pointers);
peach_status negotiateResponder(peach::input::Responder& responder, bool inTransaction,
                                peach_node target, uint32_t phase,
                                const std::function<peach_node(peach_node)>& parent,
                                peach_responder_invoke invoke, void* user, peach_node* out);

}  // namespace peach::recognizers
