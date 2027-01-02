#pragma once

#include "../dom/host.h"
#include "../peach_core_value.h"
#include "../../animation/kernel.h"
#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_core_impl {

// a value driving one of a node's motion properties
struct Motion {
  uint64_t value = 0;
  bool owned = false;
  peach_motion_property property = PEACH_MOTION_TRANSLATE_Y;
  peach_node scroll = PEACH_NODE_NONE;
  bool horizontal = false;
  bool external = false;
  bool legacy = false;
};

struct ValueData {
  peach_value_kind kind = PEACH_VALUE_NUMBER;
  std::array<double, 4> number{};
  std::vector<uint8_t> bytes;
};
struct ValueBinding { peach_node node; uint32_t field, unit; };
struct ValueTarget { uint32_t field; peach_value id; };
inline constexpr uint32_t kNoValueSlot = UINT32_MAX;
struct ValueSlot {
  uint32_t generation = 1;
  uint32_t dependentEpoch = 0;
  uint64_t visit = 0;
  uint32_t observers = 0;
  bool sampled = false;
  bool needsFrame = false;
  bool live = false, queued = false, platform = false;
  ValueData data;
  std::optional<ValueData> pending;
  std::optional<std::array<double, 2>> keyboardMotion;
  struct KeyboardLayout {
    double transition, time, delta, previousEnd, committedEnd, presented;
  };
  std::unique_ptr<KeyboardLayout> keyboardLayout;
  std::vector<ValueBinding> readers;
  std::unique_ptr<peach_kernel_ir::Kernel> kernel;
  std::vector<peach_value> inputs;
  std::vector<peach_value> dependents;
  std::array<uint32_t, 4> outputs{};
  uint32_t outputCount = 1;
  peach_node scroll = 0;
  uint32_t previousScrollValue = kNoValueSlot, nextScrollValue = kNoValueSlot;
  bool boundScroll = false;
  bool horizontal = false;
  bool directTime = false, readsTime = false, settledAtEnd = false;
  bool dirtyKernel = false, dirtyQueued = false;
  bool needsFrameAnchor = false;
  double anchorTime = 0;
  double until = std::numeric_limits<double>::infinity();
  double lastScrollOffset = std::numeric_limits<double>::quiet_NaN();
};

// a core's values, shared by its surfaces
struct Values {
  std::vector<ValueSlot> slots;
  std::vector<uint32_t> free, dirty, kernels, timeKernels, dirtyKernels, scrollKernels, dirtyQueue;
  uint32_t firstScrollValue = kNoValueSlot, lastScrollValue = kNoValueSlot;
  std::unordered_map<peach_node, std::vector<uint32_t>> scrollValueOwners;
  std::vector<peach_value> dependentQueue;
  std::vector<double> sampleInputs;
  std::vector<peach_value> inputValidationQueue;
  std::vector<uint32_t> inputValidationMarks;
  uint32_t inputValidationEpoch = 0;
  uint32_t dependentQueueEpoch = 0;
  uint64_t visit = 0;
  std::vector<std::vector<ValueTarget>> bindings;
  bool applying = false;
  bool observedEventQueued = false;
  uint32_t batchDepth = 0;
};

// node fields a transaction wrote itself, which drop their value bindings
using ValueOverrides = std::vector<std::pair<peach_node, uint32_t>>;
using PlatformValues = std::array<peach_value, 14>;
using KeyboardValues = std::array<double, PEACH_VALUE_KEYBOARD_VISIBLE - PEACH_VALUE_KEYBOARD_X + 1>;

struct KeyboardValueMotion {
  KeyboardValues from, to;
  double progress, transition, time;
};

// a scene-table host adds the active surface's value state, its transaction,
// motion presentation and transform channels to the tree facts
class ValuesHost : public DomTree {
 public:
  explicit ValuesHost(Values& values) : values(values) {}

  Values& values;

  virtual peach_core* core() const = 0;
  virtual peach_surface activeSurface() const = 0;
  virtual peach_surface surfaceOf(int slot) const = 0;
  // the values whose readers wait for the active surface's next transaction
  virtual std::set<uint32_t>& dirtyValues() = 0;
  virtual std::set<uint32_t>* surfaceDirtyValues(peach_surface) = 0;
  virtual void forgetDirtyValue(uint32_t index) = 0;
  virtual size_t surfaceCount() const = 0;
  virtual PlatformValues& platformValues() = 0;
  virtual const KeyboardValueMotion* keyboardMotion() const { return nullptr; }
  virtual void wake(peach_surface) = 0;
  virtual double now() const = 0;
  virtual double time() const = 0;
  // the open transaction's overrides, null outside one
  virtual ValueOverrides* overrides() = 0;
  // layout waits on a transaction to settle
  virtual bool layoutPending() const = 0;
  virtual peach_status commitValues() {
    peach_txn* txn = nullptr;
    auto status = peach_txn_begin(core(), activeSurface(), &txn);
    if (status == PEACH_OK) status = peach_txn_commit(txn);
    if (status != PEACH_OK && txn) peach_txn_abandon(txn);
    return status;
  }
  virtual int capacity() const = 0;
  virtual std::vector<Motion>* motions(int slot, bool create = false) = 0;
  virtual bool presents(bool legacy) const = 0;
  // the presenter can run the motion on the node's own layer
  virtual bool presentable(peach_node, const Motion&) const = 0;
  virtual bool present(peach_node, const Motion&, const peach_kernel&, const uint32_t* outputs,
                       uint32_t count) = 0;
  virtual void cancel(peach_node, const Motion&) = 0;
  virtual void vectorMotion(int slot, uint32_t channel, uint32_t unit, std::optional<double> value) = 0;
  // sets or clears one transform list entry's value; true when it changed
  virtual bool transformChannel(int slot, size_t index, std::optional<double> value) = 0;
  virtual void transformChannelsChanged(int slot) = 0;
  // true when the host needs transformChannelsChanged to present the new motion.
  virtual bool transformMotion(int slot, peach_motion_property, std::optional<double> value) = 0;
  virtual bool isObserved(peach_value) const { return false; }
  virtual void observedValuesChanged() {}
  virtual bool anchorsOnFrame() const { return false; }
};

bool valuesPending(ValuesHost&);
peach_status valuesPrepare(ValuesHost&, peach_txn* txn);
void valuesCommitted(ValuesHost&);
void valuesOverride(const Values&, ValueOverrides&, peach_node node, uint32_t field);
void valuesOverrideStyle(const Values&, ValueOverrides&, peach_node node, const uint8_t* bytes,
                         size_t length);
void valuesAbandoned(ValuesHost&);
void valuesRetire(ValuesHost&, peach_node node);
void valuesDevice(ValuesHost&);
void valuesCloseSurface(ValuesHost&);
peach_status valuesPlatformSet(ValuesHost&, peach_platform_value first, std::span<const double> scalars,
                               bool resample = false);
bool valuesAcceptGesture(ValuesHost&, peach_value id);
void valuesGestureSet(ValuesHost&, peach_value id, double scalar);
peach_status valuesFrame(ValuesHost&, double time, bool scrolling = false);
peach_status valuesScrolled(ValuesHost&, peach_node scroll, double time);
bool valuesObserveScroll(ValuesHost&, peach_node scroll);
bool valuesNextFrame(ValuesHost&);
// a value on its way to an end, unlike one that repeats or reads the clock forever
bool valuesEnding(ValuesHost&);
void valuesUseCoreBackgroundColor(ValuesHost&, int slot);
void valuesCancelPresentations(ValuesHost&, bool legacy);

// peach_core_value.h, against the active surface
peach_status valueCreate(ValuesHost&, const peach_value_data* initial, peach_value* out);
peach_status valueSet(ValuesHost&, peach_value id, const peach_value_data* data);
peach_status valueGet(ValuesHost&, peach_value id, peach_value_data* out);
peach_status valueRelease(ValuesHost&, peach_value id);
peach_status valueObserve(ValuesHost&, peach_value id, bool observed);
peach_status valueUnbind(ValuesHost&, peach_node node, uint32_t field, bool restoreTransform = true);
peach_status valueBindText(ValuesHost&, peach_node node, peach_value id);
peach_status valueBindStyle(ValuesHost&, peach_node node, uint32_t field, uint32_t unit, peach_value id);
peach_status valueFlush(ValuesHost&);
peach_status valueBatchBegin(ValuesHost&);
peach_status valueBatchEnd(ValuesHost&);
peach_status valuePlatform(ValuesHost&, peach_platform_value field, peach_value* out);
peach_status valueKernel(ValuesHost&, const peach_kernel* kernel, uint32_t output,
                         const peach_value* inputs, size_t count, peach_value* out);
peach_status valueWrite(ValuesHost&, const uint8_t* bytes, size_t length);
peach_status valueInputs(ValuesHost&, peach_value id, const peach_value* inputs, size_t count);
peach_status valueSource(ValuesHost&, peach_value id, const peach_kernel* kernel, const uint32_t* outputs,
                         uint32_t outputCount, const peach_value* inputs, size_t inputCount, double clock);
peach_status valueSourceRecord(ValuesHost&, peach_value id, const uint8_t* bytes, size_t length);
peach_status valueBindMotion(ValuesHost&, peach_node node, peach_motion_property property, peach_value id);
peach_status valueBindScroll(ValuesHost&, peach_value id, peach_node scroll, uint32_t horizontal);
peach_status valueLegacyMotion(ValuesHost&, peach_node node, peach_node scroll, bool horizontal,
                               peach_motion_property property, const peach_kernel* kernel,
                               const uint32_t* outputs, uint32_t count, bool legacy);
peach_status valueCancelMotion(ValuesHost&, peach_node node, peach_motion_property property);

}  // namespace peach_core_impl
