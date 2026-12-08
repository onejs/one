#pragma once

#include "peach_core.h"
#include "scene_client.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace peach::app_events {

inline constexpr uint32_t kRecordWords = 28;
// high bit on peach_event::surface tags app-event records pushed into the
// single core scene event queue (peach_core_scene::sceneEvents()).
inline constexpr uint32_t kAppSurfaceTag = 0x80000000u;

// subtypes for PEACH_EVENT_PRESS
enum class PressKind : uint32_t {
  kBegin = 0,
  kRelease = 1,
  kTap = 2,
  kCancel = 3,
  kLongPress = 4,
  kMenuPrepare = 5,
  kMenuEnd = 6,
};

// subtypes for PEACH_EVENT_GESTURE (packed into surface bits 28..30)
enum class GestureKind : uint32_t {
  kEvent = 0,
  kArbitrationEmit = 1,
  kArbitrationCancel = 2,
  kPan = 3,
  kSeam = 4,
};

// subtypes for GestureKind::kPan (packed into surface bits 0..3)
enum class PanKind : uint32_t {
  kStart = 0,
  kMove = 1,
  kEnd = 2,
  kCancel = 3,
  kSwipeUp = 4,
};

// subtypes for PEACH_EVENT_SCROLL (packed into surface bits 0..3)
enum class RefreshKind : uint32_t {
  kRefresh = 1,
  kAnimationStart = 2,
};

// synchronous decision families for peach_app_handler_invoke(handle, family, record*)
enum class SyncFamily : int {
  kResponderStartCapture = 0,
  kResponderStartBubble = 1,
  kResponderMoveCapture = 2,
  kResponderMoveBubble = 3,
  kResponderTerminationRequest = 4,
  kResponderRawCapture = 5,
  kResponderRawBubble = 6,
  kMeasureReady = 7,
  kGestureWorklet = 8,
  kScrollWorklet = 9,
};

struct Record {
  std::array<double, kRecordWords> words{};
};

struct ScrollPayload {
  int slot = -1;
  peach_node node = PEACH_NODE_NONE;
  uint32_t event = 0;  // peach::scroll::ControllerEvent
  peach_scroll_source source = PEACH_SCROLL_PROGRAMMATIC;
  double time_ms = 0;
  double throttle_ms = 0;
  bool force = false;
  double inset_top = 0, inset_bottom = 0, inset_left = 0, inset_right = 0;
  double offset_x = 0, offset_y = 0;
  double viewport_w = 0, viewport_h = 0;
  double content_w = 0, content_h = 0;
  double zoom = 1;
  bool has_velocity = false;
  double velocity_x = 0, velocity_y = 0;
  bool has_target = false;
  double target_x = 0, target_y = 0;
};

struct TouchPayload {
  int slot = -1;
  peach_node node = PEACH_NODE_NONE;
  uint32_t action = 0;  // peach::input::Responder::Action
  uint32_t phase = 0;
  double time_ms = 0;
  double touch_bank_id = 0;
  double pointer_id = 0;
  peach_node target = PEACH_NODE_NONE;
  double x = 0, y = 0, local_x = 0, local_y = 0;
  uint32_t active_count = 0, changed_count = 0;
};

struct PressPayload {
  int slot = -1;
  peach_node node = PEACH_NODE_NONE;
  PressKind kind = PressKind::kBegin;
  int surface = 0;
  int pointer = 0;
  double x = 0, y = 0;
  double time_ms = 0;
  uint32_t flags = 0;
};

struct GesturePayload {
  int slot = -1;
  peach_node node = PEACH_NODE_NONE;
  GestureKind kind = GestureKind::kEvent;
  int arbitrator_index = 0;
  int recognizer = 0;
  int state = 0, old_state = 0;
  int pointers = 0;
  bool pointer_inside = false;
  double x = 0, y = 0, surface_x = 0, surface_y = 0;
  double translation_x = 0, translation_y = 0;
  double velocity_x = 0, velocity_y = 0;
  double duration_ms = 0;
  double scale = 1, rotation = 0;
  double focal_x = 0, focal_y = 0;
  bool motion = false, last_pointer = false;
  double timestamp = 0, time_ms = 0;
  int event_id = 0;
  bool cancel_visible = false;
};

inline constexpr uint32_t kPanTouch = 1u;

struct PanPayload {
  int slot = -1;
  peach_node node = PEACH_NODE_NONE;
  PanKind kind = PanKind::kStart;
  int surface = 0;
  int pointer = 0;
  double x = 0, y = 0, dx = 0, dy = 0, vx = 0, vy = 0;
  double time_ms = 0;
  uint32_t flags = 0;
};

// handler-bit helpers backed by NodeRecord::scalarBits (scene_client.h GuestCallback)
bool has_handler(int slot, peach_scene_client::GuestCallback family);
void set_handler(int slot, peach_scene_client::GuestCallback family, bool present);

// push helpers: gate on handler bits & throttle, and push directly into the
// single core scene event queue (peach_core_scene::sceneEvents()).
bool enqueue_scroll(const ScrollPayload& p, bool require_handler = true);
bool enqueue_touch(const TouchPayload& p, bool require_handler = true);
bool enqueue_press(const PressPayload& p, bool require_handler = true);
bool enqueue_gesture(const GesturePayload& p, bool require_handler = true);
bool enqueue_pan(const PanPayload& p, bool require_handler = true);
bool enqueue_refresh(int slot, peach_node node, RefreshKind kind, double time_ms);
void enqueue_shell_scroll_effects(int owner, double time_ms);
void enqueue_scroll_control_reply(int owner, int surface, int pointer, double node,
                                  double generation, uint32_t reply_kind, double time_ms);
void enqueue_abandon_scroll(int owner, int surface, int pointer, double node, double generation,
                            double time_ms);
void enqueue_gesture_seam(peach_node node, uint32_t channel, double time_ms,
                          std::span<const uint8_t> payload);
void enqueue_shell_region(uint8_t region_code, uint8_t phase, double pointer_id, double x,
                          double y, double now_ms, uint8_t pointer_type_code);
void enqueue_wheel_reply(double reply_id, uint32_t target_kind, uint16_t surface_tag,
                         double target_node, double target_allocation, const double* fields_10);

// T2a shared families on PEACH_EVENT_FRAME_CHANGED (surface bits 28..30 = subkind):
//   0 = layout (x, y, width, height)
//   1 = textLayout (revision, line_count, text_id)
//   2 = valueListener (value_id, sync_flag, value)
//   3 = animationEnd (animation_id, finished, value, outcome)
//   4 = scrollListener (x, y, zoom)
//   5 = accessibilityChanged
//   6 = screenFollow (surface bits 0..7 = surface_code; frame = generation, stack_id, transition_id, shown)
//   7 = animatedNode (instance, tag or completion token, value, kind)
enum class AnimatedNodeEvent { kValue, kCancelled, kFinished };
void enqueue_animated_node(int instance, double token, double value, AnimatedNodeEvent kind);
void enqueue_accessibility_change();
void enqueue_accessibility_action(peach_node node, uint32_t action, double time_ms,
                                  std::string_view custom);
bool enqueue_layout(int slot, peach_node node, double x, double y, double width, double height,
                    double time_ms, bool require_handler = true);
bool enqueue_text_layout(int slot, peach_node node, double revision, double line_count,
                         double time_ms, bool require_handler = true,
                         std::string_view text = {});
bool enqueue_value_listener(int value_id, int listener_id, double value, double time_ms);
bool enqueue_animation_end(int animation_id, bool finished, double value, double time_ms,
                           int outcome = 0);
bool enqueue_scroll_listener(int slot, peach_node node, double x, double y, double zoom,
                             double time_ms, bool require_handler = true);
bool enqueue_screen_follow(int surface_code, double generation, double stack_id,
                           double transition_id, double shown, double time_ms);

// synchronous decision import (only used by Responder::negotiate / terminationRequest)
int invoke_sync_handler(peach_node handle, SyncFamily family, const Record& record);

void clear_slot(int slot);
void clear_all();

}  // namespace peach::app_events
