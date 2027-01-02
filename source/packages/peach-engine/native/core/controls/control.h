#ifndef PEACH_CORE_CONTROLS_CONTROL_H_
#define PEACH_CORE_CONTROLS_CONTROL_H_

#include <stddef.h>
#include <stdint.h>

#include <initializer_list>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "../peach_core_controls.h"
#include "../scene_snapshot.h"

namespace peach::controls {

// where a control reports: each call queues PEACH_EVENT_CONTROL for its node,
// carrying the control's flags after the call that made it. `report` is the
// kind's own code for what the payload holds, laid out as its header documents
class Events {
 public:
  Events(std::vector<peach_event>& queue, peach_node node, uint32_t kind, int slot)
      : queue_(queue), node_(node), kind_(kind), slot_(slot) {}
  // up to kValues doubles
  void emit(peach_control_phase phase, uint32_t flags, std::initializer_list<double> values,
            uint16_t report = 0);
  // utf-8 of any length, which the client receives as one string
  void emitText(peach_control_phase phase, uint32_t flags, std::string_view text,
                uint16_t report = 0);

  // what the control shows now, into its slot's state lane: its flags and up
  // to kStateValues doubles laid out by the kind's State enum. the client
  // reads it in place and keeps no copy; reports remain for what happened
  void state(uint32_t flags, std::initializer_list<double> values);
  peach_node node() const { return node_; }

  static constexpr size_t kValues = sizeof(peach_control_event::payload.values) / sizeof(double);
  static constexpr size_t kStateValues = PEACH_CONTROL_STATE_STRIDE - PEACH_CONTROL_STATE_VALUES;

 private:
  peach_event& push(peach_control_phase phase, uint32_t flags, uint16_t report, size_t count);

  std::vector<peach_event>& queue_;
  peach_node node_;
  uint32_t kind_;
  int slot_;
};

// the browser's pointerType, as the input ring codes it
enum class PointerType : uint8_t { unknown = 0, touch = 1, mouse = 2, pen = 3 };

struct Touch {
  peach_pointer_phase phase;
  // the point in the control's box, from its top left
  double x, y;
  // translation from the down, and velocity in points per second
  double dx, dy, vx, vy;
  // when the sample happened, in milliseconds on the input clock: coalesced
  // samples delivered together keep their own times. only the interval
  // between samples of one touch means anything, for velocity; schedule
  // against now()
  double time;
  PointerType pointerType = PointerType::unknown;
};

// the time of the call in progress on that clock, the one a control counts
// its delays against: a commit's, an action's, a touch's delivery or a frame's
double now();
// the host frame callback time on the animation clock
double displayTime();
// the display tick reached while the current producer frame was preparing its transaction
double transactionTime(double frameTime);
bool stepping();
// draws the controls and search fields a layout just sized, at this frame's clock
void drawSized(peach_core* core);
void requestFrame();
enum class TintDimming { none, vibrant, plain };
TintDimming tintDimming(peach_node node);
inline bool tintDimmed(peach_node node) { return tintDimming(node) != TintDimming::none; }
void invalidateDimming();
void setFrameRequestCallback(void (*fn)(void*), void* user);
void markLayoutPending();
bool framePending();
bool advanceFrame(double input, double display, double epoch);

// a peach_control_action_kind with the doubles and utf-8 text it documents
struct Action {
  uint32_t kind;
  std::span<const double> values;
  std::string_view text;
};

// the control node's laid out size when the call arrives
struct Size {
  double width, height;
};

class Control {
 public:
  virtual ~Control() = default;
  // a committed record: the first configures a new control, a later one
  // updates it in place. the size is 0 by 0 before the node's first layout
  virtual void configure(const double* record, Size size, Events& events) = 0;
  // the node's laid out size changed with no touch in between
  virtual void resized(Size size, Events& events) {}
  virtual void touch(const Touch& touch, Size size, Events& events) = 0;
  virtual void action(const Action& action, Size size, Events& events) = 0;
  // one display tick, called while running() holds
  virtual void frame(double now, Events& events) = 0;
  virtual bool running() const = 0;
};

// a kind's record length and constructor; controls.cpp lists every kind
struct Kind {
  uint32_t kind;
  size_t fields;
  std::unique_ptr<Control> (*make)();
};

// the device the surface runs as: a control reads its personality and scale
// here, never from its record
const peach_device& device();

bool valid(uint32_t kind, size_t fields);
enum class PanAxis : uint8_t { horizontal, vertical, free };
// cancel: the control tracks the finger until the sheet's pan begins and takes it
enum class SheetTouch : uint8_t { block, share, none, cancel };

struct GuestControl {
  uint32_t kind;
  bool (*owns)(peach_node);
  bool (*touch)(peach_node, const Touch&, double);
  peach_status (*stage)(peach_txn*, uint32_t, peach_node, std::span<const double>, std::string_view);
  peach_status (*remove)(peach_txn*, peach_node);
  bool (*frame)(peach_core*, double);
  void (*reset)();
  PanAxis panAxis = PanAxis::horizontal;
  bool (*canStartDeferredPan)(int slot, double translation) = nullptr;
  SheetTouch (*sheetTouch)(peach_node, double x, double y) = nullptr;
  // whether its touch stays its own when the finger turns along a scroll view, `age` ms after it landed
  bool (*keepsTouch)(peach_node, double age) = nullptr;
  bool defersRemoval() const;
};

const GuestControl* guestControl(uint32_t kind);
const GuestControl* guestControlOn(peach_node node);
bool ownsPanRelease(uint32_t kind);
uint32_t kind(int slot);
bool touch(peach_node node, uint32_t kind, const Touch& sample, double delivery_time);
// the slot's state lane, or null when the slot holds no control of that kind
const double* state(int slot, uint32_t kind);
// the node's control of that kind with its slot, or null
Control* control(peach_node node, uint32_t kind, int* slot);
// the committed record's text, valid while configure runs
std::string_view recordText();

// applies a record, its kind's doubles followed by its text, to the
// slot's control; an empty record removes it
void apply(int slot, peach_node node, uint32_t kind, const uint8_t* record, size_t bytes,
           std::vector<peach_event>& queue);
void configureInteractiveGlass(int slot, bool interactive, bool portalMasked, std::span<const double> fields,
                               double littleGlowOpacity);
void interactiveGlassPointer(peach_surface surface, int hit, uint32_t pointer,
                             peach_pointer_phase phase, double x, double y, double time,
                             double animationEpoch);
void holdInteractiveGlass(int slot);
void releaseInteractiveGlass(int slot);
bool frameInteractiveGlass(double now);

struct FrameActivity {
  int running;
  bool repaint;
  bool repaintOnStop;
};

[[gnu::visibility("hidden")]]
FrameActivity stepFrame(peach_core* core, double timeMs, double displayMs, bool splitLayout = false,
                        double* nextDueMs = nullptr);
[[gnu::visibility("hidden")]]
bool stepSwiftFrame(double timeMs);
[[gnu::visibility("hidden")]]
bool stepAfterLayout(peach_core* core, double timeMs);
[[gnu::visibility("hidden")]]
bool publishLayerAnimations();

void retire(int slot);
bool hasAny();
void setSurfaceRetireHook(void (*fn)(int));
void reset();
// sizes the state lanes to the scene's slot capacity and returns their address
double* stateLanes(size_t capacity);
void snapshot(peach_core_scene::SnapshotWriter& out);
void restore(peach_core_scene::SnapshotReader& in, std::vector<peach_event>& scratch);

}  // namespace peach::controls

#endif
