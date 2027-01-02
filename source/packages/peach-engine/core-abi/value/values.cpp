// the closure's values over the shared native implementation
// (native/core/value/values.h)
#include "values.h"
#include "../core/core.h"
#include "../core/css.h"
#include "../core/dom_host.h"
#include "../style/transform_style.h"
#include "../../native/paint/paint_facts.h"
#include "../../native/paint/walk_order.h"
#include "../../native/scene_table.h"
#include <algorithm>

using namespace peach_core_impl;

namespace {

class ClosureValuesHost final : public ClosureDomHost<ValuesHost> {
 public:
  explicit ClosureValuesHost(peach_core* core) : ClosureDomHost(core, *core->values) {}

  peach_core* core() const override { return core_; }
  peach_surface activeSurface() const override { return core_->active->surface; }
  peach_surface surfaceOf(int slot) const override { return core_->table->slot(slot).surface; }
  std::set<uint32_t>& dirtyValues() override { return core_->active->dirtyValues; }
  std::set<uint32_t>* surfaceDirtyValues(peach_surface surface) override {
    const auto found = core_->surfaces.find(surface);
    return found == core_->surfaces.end() ? nullptr : &found->second->dirtyValues;
  }
  void forgetDirtyValue(uint32_t index) override {
    for (const auto& [surface, state] : core_->surfaces) state->dirtyValues.erase(index);
  }
  size_t surfaceCount() const override { return core_->surfaces.size(); }
  PlatformValues& platformValues() override { return core_->active->platformValues; }
  void wake(peach_surface surface) override {
    if (core_->services.request_frame) core_->services.request_frame(core_->services.user, surface);
  }
  double now() const override {
    const auto& services = core_->services;
    return motionTime(core_, services.now_ms ? services.now_ms(services.user) : core_->active->time);
  }
  double time() const override { return motionTime(core_, core_->active->time); }
  ValueOverrides* overrides() override {
    return core_->active->transaction ? &core_->active->transaction->valueOverrides : nullptr;
  }
  bool layoutPending() const override { return !core_->active->layoutDirty.empty(); }
  peach_status commitValues() override {
    peach_txn* txn = nullptr;
    auto status = peach_txn_begin(core_, activeSurface(), &txn);
    if (status == PEACH_OK) {
      // value flushes share a deferred commit layout instead of forcing synchronous relayout mid-turn.
      if (core_->active && core_->active->commitLayoutPending) txn->deferLayout = true;
      status = peach_txn_commit(txn);
    }
    if (status != PEACH_OK && txn) peach_txn_abandon(txn);
    return status;
  }
  int capacity() const override { return peach_core_impl::capacity(core_); }
  std::vector<Motion>* motions(int slot, bool create = false) override {
    if (slot < 0 || size_t(slot) >= core_->cold.size()) return nullptr;
    auto& cold = core_->cold[slot];
    if (!cold.rare) return create ? &cold.ensureRare().motions : nullptr;
    return &cold.rare->motions;
  }
  bool presents(bool legacy) const override {
    return legacy ? core_->motionPresenter != nullptr : core_->propertyMotionPresenter != nullptr;
  }
  bool presentable(peach_node node, const Motion& motion) const override {
    if (!presents(motion.legacy)) return false;
    const int target = slotOf(core_, node);
    // a canvas camera's anchors follow its scale each frame (mount/stream.cpp), so the core runs its motion
    if (target >= 0 && peach_paint::nodeFacts(target).noteScale == peach_paint::CanvasNoteScale::camera)
      return false;
    if (core_->propertyMotionPresenter && !motion.legacy && motion.property <= PEACH_MOTION_ROTATE_Z &&
        target >= 0 && core_->cold[target].hasTransform) {
      const auto* matrix = transformStyleMatrix(core_, target);
      // scalar layer animations decompose the matrix and lose projective composition.
      if (matrix[3] != 0 || matrix[7] != 0 || matrix[11] != 0) return false;
    }
    if (core_->propertyMotionPresenter && motion.property == PEACH_MOTION_BACKGROUND_COLOR && target >= 0) {
      if (peach_paint::cssHasForegroundFilter(target)) return false;
      const auto* radii = core_->table->doubles(target) + peach_scene::kRadii;
      // nonuniform corners draw their fill in a separate shape layer.
      if (std::any_of(radii + 1, radii + 4, [&](double radius) { return radius != radii[0]; })) return false;
    }
    return true;
  }
  bool present(peach_node node, const Motion& motion, const peach_kernel& kernel,
               const uint32_t* outputs, uint32_t count) override {
    return motion.legacy
      ? core_->motionPresenter(core_->motionPresenterUser, node, &kernel, outputs[0])
      : core_->propertyMotionPresenter(core_->propertyMotionPresenterUser, node, motion.property, &kernel,
                                       outputs, count);
  }
  void cancel(peach_node node, const Motion& motion) override {
    if (motion.legacy) core_->motionPresenter(core_->motionPresenterUser, node, nullptr, 0);
    else core_->propertyMotionPresenter(core_->propertyMotionPresenterUser, node, motion.property, nullptr, nullptr, 0);
  }
  bool transformChannel(int slot, size_t index, std::optional<double> value) override {
    return transformStyleChannel(core_, slot, index, value);
  }
  bool changedVectors = false;
  void vectorMotion(int slot, uint32_t channel, uint32_t unit, std::optional<double> value) override {
#ifndef PEACH_NO_CSS_CASCADE
    changedVectors |= cssStyleVectorMotion(core_->active->cssStyle, slot, channel, unit, value);
#endif
  }
  void transformChannelsChanged(int slot) override { transformStyleChannelsChanged(core_, slot); }
  bool transformMotion(int slot, peach_motion_property property, std::optional<double> value) override {
    transformStyleMotion(core_, slot, property, value);
    return false;
  }
  bool isObserved(peach_value id) const override {
    const auto found = core_->jsObservedValues.find(id);
    return found != core_->jsObservedValues.end() && found->second > 0;
  }
};

struct ObservedSnapshot {
  peach_value id;
  ValueData data;
};

const ValueData* liveValueData(const peach_core* core, peach_value id) {
  if (!core || !core->values || !id) return nullptr;
  const uint32_t index = uint32_t(id) - 1;
  const auto& slots = core->values->slots;
  if (index >= slots.size()) return nullptr;
  const auto& slot = slots[index];
  if (!slot.live || slot.generation != uint32_t(id >> 32)) return nullptr;
  return slot.pending ? &*slot.pending : &slot.data;
}

bool valueDataEqual(const ValueData& a, const ValueData& b) {
  return a.kind == b.kind && a.number == b.number && a.bytes == b.bytes;
}

void wakeObserved(peach_core* core) {
  core->jsObservedValuesChanged = true;
  if (core->services.request_frame && core->active)
    core->services.request_frame(core->services.user, core->active->surface);
}

std::vector<ObservedSnapshot> captureObserved(const peach_core* core) {
  std::vector<ObservedSnapshot> before;
  if (!core || core->jsObservedValuesChanged || core->jsObservedValues.empty()) return before;
  before.reserve(core->jsObservedValues.size());
  for (const auto& [id, count] : core->jsObservedValues) {
    if (!count) continue;
    if (const auto* data = liveValueData(core, id)) before.push_back({id, *data});
  }
  return before;
}

void finishObserved(peach_core* core, const std::vector<ObservedSnapshot>& before) {
  if (before.empty() || core->jsObservedValuesChanged) return;
  for (const auto& entry : before) {
    const auto* after = liveValueData(core, entry.id);
    if (after && !valueDataEqual(entry.data, *after)) {
      wakeObserved(core);
      return;
    }
  }
}

}  // namespace

Values* peach_core_impl::valuesCreate() { return new Values; }
void peach_core_impl::valuesDestroy(Values* values) { delete values; }

bool peach_core_impl::valuesPending(const peach_core* core) { return !core->active->dirtyValues.empty(); }
peach_status peach_core_impl::valuesPrepare(peach_core* core, peach_txn* txn) {
  ClosureValuesHost host(core);
  return valuesPrepare(host, txn);
}
void peach_core_impl::valuesCommitted(peach_core* core) {
  ClosureValuesHost host(core);
  valuesCommitted(host);
#ifndef PEACH_NO_CSS_CASCADE
  if (host.changedVectors) cssStyleRestyle(core);
#endif
}
void peach_core_impl::valuesOverride(peach_txn* txn, peach_node node, uint32_t field) {
  valuesOverride(*txn->core->values, txn->valueOverrides, node, field);
}
void peach_core_impl::valuesOverrideStyle(peach_txn* txn, peach_node node, const uint8_t* bytes, size_t length) {
  valuesOverrideStyle(*txn->core->values, txn->valueOverrides, node, bytes, length);
}
void peach_core_impl::valuesAbandoned(peach_core* core) {
  ClosureValuesHost host(core);
  valuesAbandoned(host);
}
void peach_core_impl::valuesRetire(peach_core* core, peach_node node) {
  ClosureValuesHost host(core);
  valuesRetire(host, node);
}
void peach_core_impl::valuesDevice(peach_core* core) {
  const auto before = captureObserved(core);
  ClosureValuesHost host(core);
  valuesDevice(host);
  finishObserved(core, before);
}
void peach_core_impl::valuesCloseSurface(peach_core* core) {
  ClosureValuesHost host(core);
  valuesCloseSurface(host);
}
peach_status peach_core_impl::valuesPlatformSet(peach_core* core, peach_platform_value first,
                                                std::span<const double> scalars) {
  const auto before = captureObserved(core);
  ClosureValuesHost host(core);
  const auto status = valuesPlatformSet(host, first, scalars);
  finishObserved(core, before);
  return status;
}
bool peach_core_impl::valuesAcceptGesture(peach_core* core, peach_value id) {
  ClosureValuesHost host(core);
  return valuesAcceptGesture(host, id);
}
void peach_core_impl::valuesGestureSet(peach_core* core, peach_value id, double scalar) {
  std::optional<ValueData> before;
  if (!core->jsObservedValuesChanged && core->jsObservedValues.contains(id)) {
    if (const auto* current = liveValueData(core, id)) before = *current;
  }
  ClosureValuesHost host(core);
  valuesGestureSet(host, id, scalar);
  if (before) {
    const auto* after = liveValueData(core, id);
    if (after && !valueDataEqual(*before, *after)) wakeObserved(core);
  }
}
peach_status peach_core_impl::valuesFrame(peach_core* core, double time, bool scrolling) {
  const auto before = captureObserved(core);
  ClosureValuesHost host(core);
  const auto status = valuesFrame(host, time, scrolling);
  finishObserved(core, before);
  return status;
}
peach_status peach_core_impl::valuesScrolled(peach_core* core, peach_node scroll, double time) {
  const auto before = captureObserved(core);
  ClosureValuesHost host(core);
  const auto status = valuesScrolled(host, scroll, motionTime(core, time));
  finishObserved(core, before);
  return status;
}
bool peach_core_impl::valuesObserveScroll(peach_core* core, peach_node scroll) {
  ClosureValuesHost host(core);
  return valuesObserveScroll(host, scroll);
}
bool peach_core_impl::valuesNextFrame(peach_core* core) {
  ClosureValuesHost host(core);
  return valuesNextFrame(host);
}
bool peach_core_impl::valuesEnding(peach_core* core) {
  ClosureValuesHost host(core);
  return valuesEnding(host);
}
void peach_core_impl::valuesUseCoreBackgroundColor(peach_core* core, int slot) {
  ClosureValuesHost host(core);
  valuesUseCoreBackgroundColor(host, slot);
}

extern "C" peach_status peach_value_create(peach_core* core, const peach_value_data* initial, peach_value* out) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueCreate(host, initial, out);
}
extern "C" peach_status peach_value_set(peach_core* core, peach_value id, const peach_value_data* data) {
  if (!core) return PEACH_E_STALE_HANDLE;
  std::optional<ValueData> before;
  if (!core->jsObservedValuesChanged && core->jsObservedValues.contains(id)) {
    if (const auto* current = liveValueData(core, id)) before = *current;
  }
  ClosureValuesHost host(core);
  const auto status = valueSet(host, id, data);
  if (status == PEACH_OK && before) {
    const auto* after = liveValueData(core, id);
    if (after && !valueDataEqual(*before, *after)) wakeObserved(core);
  }
  return status;
}
extern "C" peach_status peach_value_get(peach_core* core, peach_value id, peach_value_data* out) {
  if (!core) return PEACH_E_STALE_HANDLE;
  ClosureValuesHost host(core);
  return valueGet(host, id, out);
}
extern "C" peach_status peach_value_release(peach_core* core, peach_value id) {
  if (!core) return PEACH_E_STALE_HANDLE;
  core->jsObservedValues.erase(id);
  ClosureValuesHost host(core);
  return valueRelease(host, id);
}
extern "C" peach_status peach_value_unbind(peach_core* core, peach_node node, uint32_t field) {
  if (!core) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  ClosureValuesHost host(core);
  return valueUnbind(host, node, field);
}
extern "C" peach_status peach_value_bind_text(peach_core* core, peach_node node, peach_value id) {
  if (!core) return PEACH_E_STALE_HANDLE;
  ClosureValuesHost host(core);
  return valueBindText(host, node, id);
}
extern "C" peach_status peach_value_bind_style(peach_core* core, peach_node node, uint32_t field, uint32_t unit,
                                               peach_value id) {
  if (!core) return PEACH_E_STALE_HANDLE;
  ClosureValuesHost host(core);
  return valueBindStyle(host, node, field, unit, id);
}
extern "C" peach_status peach_value_flush(peach_core* core) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueFlush(host);
}
extern "C" peach_status peach_value_batch_begin(peach_core* core) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueBatchBegin(host);
}
extern "C" peach_status peach_value_batch_end(peach_core* core) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueBatchEnd(host);
}
extern "C" peach_status peach_value_platform(peach_core* core, peach_platform_value field, peach_value* out) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valuePlatform(host, field, out);
}
extern "C" peach_status peach_value_kernel(peach_core* core, const peach_kernel* kernel, uint32_t output,
                                           const peach_value* inputs, size_t count, peach_value* out) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueKernel(host, kernel, output, inputs, count, out);
}
extern "C" peach_status peach_value_write(peach_core* core, const uint8_t* bytes, size_t length) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueWrite(host, bytes, length);
}
extern "C" peach_status peach_value_inputs(peach_core* core, peach_value id, const peach_value* inputs, size_t count) {
  if (!core) return PEACH_E_STALE_HANDLE;
  ClosureValuesHost host(core);
  return valueInputs(host, id, inputs, count);
}
extern "C" peach_status peach_value_source(peach_core* core, peach_value id, const peach_kernel* kernel,
    const uint32_t* outputs, uint32_t outputCount, const peach_value* inputs, size_t inputCount, double clock) {
  if (!core) return PEACH_E_STALE_HANDLE;
  ClosureValuesHost host(core);
  return valueSource(host, id, kernel, outputs, outputCount, inputs, inputCount, clock);
}
extern "C" peach_status peach_value_source_record(peach_core* core, peach_value id, const uint8_t* bytes,
                                                  size_t length) {
  if (!core) return PEACH_E_STALE_HANDLE;
  ClosureValuesHost host(core);
  return valueSourceRecord(host, id, bytes, length);
}
extern "C" peach_status peach_value_bind_motion(peach_core* core, peach_node node, peach_motion_property property,
                                                peach_value id) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueBindMotion(host, node, property, id);
}
extern "C" peach_status peach_value_bind_scroll(peach_core* core, peach_value id, peach_node scroll,
                                                uint32_t horizontal) {
  if (!core) return PEACH_E_STALE_HANDLE;
  const SurfaceScope scope(core, scroll);
  ClosureValuesHost host(core);
  return valueBindScroll(host, id, scroll, horizontal);
}
extern "C" peach_status peach_value_observe(peach_core* core, peach_value id, uint32_t observed) {
  if (!core) return observed ? PEACH_E_STALE_HANDLE : PEACH_OK;
  if (observed) {
    if (!liveValueData(core, id)) return PEACH_E_STALE_HANDLE;
    ++core->jsObservedValues[id];
  } else if (auto it = core->jsObservedValues.find(id); it != core->jsObservedValues.end()) {
    if (--it->second == 0) core->jsObservedValues.erase(it);
  }
  return PEACH_OK;
}
extern "C" uint32_t peach_value_take_changed(peach_core* core, uint32_t clear) {
  if (!core) return 0u;
  const bool changed = core->jsObservedValuesChanged;
  if (clear) core->jsObservedValuesChanged = false;
  return changed ? 1u : 0u;
}
extern "C" peach_status peach_closure_motion(peach_core* core, peach_node node, const peach_kernel* kernel,
                                             uint32_t output) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueLegacyMotion(host, node, 0, false, PEACH_MOTION_TRANSLATE_Y, kernel, &output, 1, true);
}
extern "C" peach_status peach_closure_scroll_motion(peach_core* core, peach_node node, peach_node scroll,
    uint32_t horizontal, const peach_kernel* kernel, uint32_t output) {
  if (!core || !scroll || horizontal > 1) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueLegacyMotion(host, node, scroll, horizontal, PEACH_MOTION_TRANSLATE_Y, kernel, &output, 1, true);
}
extern "C" peach_status peach_closure_property_motion(peach_core* core, peach_node node,
    peach_motion_property property, const peach_kernel* kernel, const uint32_t* outputs, uint32_t count) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueLegacyMotion(host, node, 0, false, property, kernel, outputs, count, false);
}
extern "C" peach_status peach_closure_cancel_motion(peach_core* core, peach_node node, peach_motion_property property) {
  if (!core) return PEACH_E_INVALID;
  ClosureValuesHost host(core);
  return valueCancelMotion(host, node, property);
}
extern "C" peach_status peach_closure_transform_origin(peach_core* core, peach_node node, double* origin) {
  const int slot = slotOf(core, node);
  if (!origin || !live(core, slot)) return PEACH_E_STALE_HANDLE;
  return transformStyleOrigin(core, slot, origin) ? PEACH_OK : PEACH_E_INVALID;
}
extern "C" peach_status peach_closure_motion_presenter(peach_core* core, peach_motion_presenter presenter, void* user) {
  if (!core || core->active->transaction) return PEACH_E_STATE;
  ClosureValuesHost host(core);
  valuesCancelPresentations(host, true);
  core->motionPresenter = presenter; core->motionPresenterUser = user;
  host.wake(core->active->surface);
  return PEACH_OK;
}
extern "C" peach_status peach_closure_property_motion_presenter(peach_core* core,
    peach_property_motion_presenter presenter, void* user) {
  if (!core || core->active->transaction) return PEACH_E_STATE;
  ClosureValuesHost host(core);
  valuesCancelPresentations(host, false);
  core->propertyMotionPresenter = presenter; core->propertyMotionPresenterUser = user;
  host.wake(core->active->surface);
  return PEACH_OK;
}
