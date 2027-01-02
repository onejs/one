// animated values: plain, kernel-driven, scroll-linked and platform values
// and the node fields they drive, over a scene-table host (values.h)
#include "values.h"
#include "../bridge_records.h"
#include "../peach_core_closure.h"
#include "../style/mutation_flags.h"
#include "../style/peach_core_closure_fields.h"
#include "../style/style_entries.h"
#include "../../animation/kernel.h"
#include "../../animation/motion.h"
#include "../../scene_table.h"
#include "../../text/utf8.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <limits>


namespace peach_core_impl {
namespace {
using Data = ValueData;
using Binding = ValueBinding;
using Target = ValueTarget;
using Slot = ValueSlot;
bool equal(const Data& a, const Data& b) {
  return a.kind == b.kind && a.number == b.number && a.bytes == b.bytes;
}
template<class F> bool walkStyle(const uint8_t* bytes, size_t length, F&& body) {
  if (!length) return true;
  if (length % sizeof(peach_style_entry)) return false;
  const size_t count = length / sizeof(peach_style_entry);
  std::vector<peach_style_entry> aligned;
  const auto* entries = reinterpret_cast<const peach_style_entry*>(bytes);
  if (reinterpret_cast<uintptr_t>(bytes) % alignof(peach_style_entry)) {
    aligned.resize(count);
    std::memcpy(aligned.data(), bytes, length);
    entries = aligned.data();
  }
  for (size_t at = 0; at < count;) {
    const size_t span = peach_style_store::styleSpan(entries + at, count - at);
    if (!span || !body(entries[at])) return false;
    at += span;
  }
  return true;
}
peach_status read(const peach_value_data* data, Data& out) {
  if (!data || data->kind < PEACH_VALUE_NUMBER || data->kind > PEACH_VALUE_OPAQUE ||
      (!data->bytes && data->length)) return PEACH_E_INVALID;
  out.kind = data->kind;
  std::copy_n(data->number, 4, out.number.begin());
  if (data->kind == PEACH_VALUE_NUMBER) {
    if (data->length || !std::all_of(out.number.begin(), out.number.end(), [](double n) { return std::isfinite(n); })) return PEACH_E_INVALID;
  } else {
    if (data->kind == PEACH_VALUE_TEXT && !validUtf8(reinterpret_cast<const char*>(data->bytes), data->length)) return PEACH_E_INVALID;
    if (data->kind == PEACH_VALUE_STYLE && (!data->length || !walkStyle(data->bytes, data->length, [](const peach_style_entry&) { return true; }))) return PEACH_E_SCHEMA;
    if (data->length) out.bytes.assign(data->bytes, data->bytes + data->length);
  }
  return PEACH_OK;
}
}
namespace {
int surfaceSlot(ValuesHost& host, peach_node node) {
  const int at = host.resolve(node);
  return at >= 0 && host.surfaceOf(at) == host.activeSurface() ? at : -1;
}
Slot* slot(ValuesHost& host, peach_value value) {
  if (!value) return nullptr;
  const uint32_t index = uint32_t(value) - 1;
  auto& slots = host.values.slots;
  if (index >= slots.size()) return nullptr;
  auto& result = slots[index];
  return result.live && result.generation == uint32_t(value >> 32) ? &result : nullptr;
}
peach_value handle(const Slot& value, uint32_t index) { return (uint64_t(value.generation) << 32) | (uint64_t(index) + 1); }
void queue(ValuesHost& host, Slot& value) {
  const auto index = uint32_t(&value - host.values.slots.data());
  for (const auto& reader : value.readers) {
    const int target = host.resolve(reader.node);
    if (target < 0) continue;
    const auto id = host.surfaceOf(target);
    auto* dirty = host.surfaceDirtyValues(id);
    if (!dirty) continue;
    const bool wake = dirty->empty();
    dirty->insert(index);
    if (wake) host.wake(id);
  }
  if (value.queued) return;
  const bool first = host.values.dirty.empty();
  value.queued = true;
  host.values.dirty.push_back(index);
  if (first) host.wake(host.activeSurface());
}
constexpr uint32_t vectorField = 0xfffffe00u;
constexpr uint32_t motionField = 0xffffff00u;
bool isVectorField(uint32_t field) { return field >= vectorField && field < motionField; }
constexpr uint32_t transformChannelField = 0xffffff80u;
bool isMotionField(uint32_t field) { return field >= motionField && field < transformChannelField; }
bool isTransformChannel(uint32_t field) { return field >= transformChannelField && field != UINT32_MAX; }
bool isLayoutMotion(peach_motion_property property) { return property >= PEACH_MOTION_LAYOUT_X; }
uint32_t motionOutputs(peach_motion_property property) {
  return property >= PEACH_MOTION_BACKGROUND_COLOR && property <= PEACH_MOTION_SHADOW_COLOR ? 4 : 1;
}
double now(ValuesHost& host) { return host.now(); }
void cancelPresentation(ValuesHost& host, peach_node node, Motion& motion) {
  if (!motion.external) return;
  host.cancel(node, motion);
  motion.external = false;
}
struct PresentationProgram {
  std::vector<peach_kernel_instruction> code;
  std::vector<double> pool;
  std::vector<std::pair<peach_value, uint32_t>> outputs;

  bool append(ValuesHost& host, const Slot& value, std::array<uint32_t, 4>& result, uint32_t depth) {
    if (!value.kernel || value.scroll || depth == 64) return false;
    using namespace peach_kernel_ir;
    std::vector<uint32_t> indices;
    indices.reserve(value.kernel->code.size());
    const int32_t poolStart = int32_t(pool.size());
    pool.insert(pool.end(), value.kernel->pool.begin(), value.kernel->pool.end());
    for (const auto& in : value.kernel->code) {
      if (code.size() >= 4096 || pool.size() > 65536) return false;
      peach_kernel_instruction out{in.op, in.a, in.b, in.c, in.imm};
      switch (in.op) {
        case kInput:
          if (in.a != kTime) {
            const auto input = value.inputs[in.a - 1];
            const auto found = std::find_if(outputs.begin(), outputs.end(), [&](const auto& entry) { return entry.first == input; });
            uint32_t index;
            if (found != outputs.end()) index = found->second;
            else {
              const auto* source = slot(host, input);
              std::array<uint32_t, 4> sourceOutputs{};
              if (!source || !append(host, *source, sourceOutputs, depth + 1)) return false;
              index = sourceOutputs[0];
              outputs.emplace_back(input, index);
            }
            if (in.imm == 0) { indices.push_back(index); continue; }
            code.push_back({kConst, 0, 0, 0, in.imm});
            out = {kSub, int32_t(index), int32_t(code.size() - 1), 0, 0};
          }
          break;
        case kSampledCurve: case kInterpolate: out.a = indices[in.a]; out.b += poolStart; break;
        case kLeaf:
          if (in.c != kTime) return false;
          out.b += poolStart;
          break;
        case kAdd: case kSub: case kMul: case kDiv:
          out.b = indices[in.b];
          [[fallthrough]];
        case kNeg: out.a = indices[in.a]; break;
        case kConst: break;
        default: return false;
      }
      indices.push_back(uint32_t(code.size()));
      code.push_back(out);
    }
    for (uint32_t i = 0; i < value.outputCount; ++i) result[i] = indices[value.outputs[i]];
    return true;
  }
};
void present(ValuesHost& host, peach_node node, Motion& motion) {
  auto* value = slot(host, motion.value);
  if (!value || !value->kernel || value->scroll) return;
  if (!host.presentable(node, motion)) return;
  PresentationProgram program;
  auto outputs = value->outputs;
  const auto* pool = &value->kernel->pool;
  if (value->inputs.empty()) {
    for (const auto& in : value->kernel->code) program.code.push_back({in.op, in.a, in.b, in.c, in.imm});
  } else {
    if (!program.append(host, *value, outputs, 0)) return;
    pool = &program.pool;
  }
  const peach_kernel kernel{program.code.data(), program.code.size(), pool->data(), pool->size()};
  motion.external = host.present(node, motion, kernel, outputs.data(), value->outputCount);
}
const Data& current(const Slot& value) { return value.pending ? *value.pending : value.data; }
void markDirtyKernel(ValuesHost& host, uint32_t index, Slot& target) {
  if (!target.live || !target.kernel || target.scroll) return;
  target.dirtyKernel = true;
  if (target.dirtyQueued) return;
  target.dirtyQueued = true;
  host.values.dirtyKernels.push_back(index);
}
void markDependentsDirty(ValuesHost& host, const Slot& source) {
  if (source.dependents.empty()) return;
  auto& queue = host.values.dirtyQueue;
  queue.clear();
  for (const auto dep : source.dependents) {
    auto* target = slot(host, dep);
    if (!target || !target->kernel || target->scroll || target->dirtyKernel) continue;
    const uint32_t index = uint32_t(dep) - 1;
    markDirtyKernel(host, index, *target);
    if (!target->dependents.empty()) queue.push_back(index);
  }
  for (size_t at = 0; at < queue.size(); ++at) {
    const auto& current = host.values.slots[queue[at]];
    for (const auto dep : current.dependents) {
      auto* target = slot(host, dep);
      if (!target || !target->kernel || target->scroll || target->dirtyKernel) continue;
      const uint32_t index = uint32_t(dep) - 1;
      markDirtyKernel(host, index, *target);
      if (!target->dependents.empty()) queue.push_back(index);
    }
  }
}
bool timeLeavesSettled(const peach_kernel_ir::Kernel& kernel, double time) {
  using namespace peach_motion;
  for (const auto& leaf : kernel.steps) {
    if (leaf.op != peach_kernel_ir::kLeaf || leaf.c != peach_kernel_ir::kTime) continue;
    const auto* p = kernel.pool.data() + leaf.b;
    if (leaf.a == kTimed || leaf.a == kStepped) {
      if (!(time - p[0] >= p[3])) return false;
    } else if (leaf.a == kSpring) {
      if (!(time - p[0] - p[8] >= p[7])) return false;
    } else if (leaf.a == kFormSheetSettle) {
      if (!(time - p[0] >= p[8])) return false;
    } else if (leaf.a == kCssKeyframes) {
      if (!p[8] && !(p[2] >= 0 && time - p[0] >= p[1] * p[2])) return false;
    } else {
      return false;
    }
  }
  return true;
}
peach_status set(ValuesHost& host, Slot& value, Data data) {
  if (equal(current(value), data)) return PEACH_OK;
  value.pending = std::move(data);
  markDependentsDirty(host, value);
  queue(host, value);
  return PEACH_OK;
}
bool keyboardLayoutField(const Binding& binding) {
  return binding.unit == PEACH_STYLE_POINT &&
      (peach_style_mutation::flags(binding.field) & peach_style_mutation::kLayoutProp);
}
peach_status apply(ValuesHost& host, peach_txn* txn, const Binding& binding, const Slot& value) {
  const auto& data = current(value);
  if (host.resolve(binding.node) < 0) return PEACH_OK;
  if (isVectorField(binding.field) || isTransformChannel(binding.field)) return data.kind == PEACH_VALUE_NUMBER ? PEACH_OK : PEACH_E_SCHEMA;
  if (isMotionField(binding.field)) {
    const auto property = peach_motion_property(binding.field & 0xffu);
    if (property <= PEACH_MOTION_ROTATE_Z || isLayoutMotion(property)) return PEACH_OK;
    const uint32_t field = property == PEACH_MOTION_OPACITY ? PEACH_FIELD_opacity
      : property == PEACH_MOTION_BACKGROUND_COLOR ? PEACH_FIELD_backgroundColor
      : property == PEACH_MOTION_BORDER_COLOR ? PEACH_FIELD_borderColor : PEACH_FIELD_shadowColor;
    const peach_closure_style_entry entry{field, 0, {data.number[0], data.number[1], data.number[2], data.number[3]}};
    return peach_txn_set_style(txn, binding.node, reinterpret_cast<const uint8_t*>(&entry), sizeof entry);
  }
  if (!binding.field) {
    if (data.kind != PEACH_VALUE_TEXT) return PEACH_E_SCHEMA;
    return peach_txn_set_text(txn, binding.node, reinterpret_cast<const char*>(data.bytes.data()), data.bytes.size());
  }
  if (data.kind == PEACH_VALUE_STYLE) {
    if (!walkStyle(data.bytes.data(), data.bytes.size(), [&](const peach_style_entry& entry) { return entry.field == binding.field; })) return PEACH_E_SCHEMA;
    return peach_txn_set_style(txn, binding.node, data.bytes.data(), data.bytes.size());
  }
  if (data.kind == PEACH_VALUE_OPAQUE) return PEACH_E_SCHEMA;
  const double number = value.keyboardMotion && value.keyboardLayout && keyboardLayoutField(binding)
      ? value.keyboardLayout->presented : data.number[0];
  peach_closure_style_entry entry{binding.field, binding.unit, {number, data.number[1], data.number[2], data.number[3]}};
  if (data.kind == PEACH_VALUE_TEXT) {
    if (binding.unit != PEACH_STYLE_TEXT) return PEACH_E_SCHEMA;
    entry.value[0] = double(data.bytes.size());
    std::vector<uint8_t> record(sizeof entry + ((data.bytes.size() + sizeof entry - 1) / sizeof entry) * sizeof entry);
    std::memcpy(record.data(), &entry, sizeof entry);
    if (!data.bytes.empty()) std::memcpy(record.data() + sizeof entry, data.bytes.data(), data.bytes.size());
    return peach_txn_set_style(txn, binding.node, record.data(), record.size());
  }
  return peach_txn_set_style(txn, binding.node, reinterpret_cast<const uint8_t*>(&entry), sizeof entry);
}
}
bool valuesPending(ValuesHost& host) { return !host.dirtyValues().empty(); }

peach_status valuesPrepare(ValuesHost& host, peach_txn* txn) {
  auto* values = &host.values;
  if (values->applying) return PEACH_OK;
  const auto* overrides = host.overrides();
  values->applying = true;
  peach_status status = PEACH_OK;
  for (uint32_t index : host.dirtyValues()) {
    auto& value = values->slots[index];
    if (!value.live) continue;
    for (const auto& reader : value.readers) {
      if (surfaceSlot(host, reader.node) < 0) continue;
      if (overrides && std::find(overrides->begin(), overrides->end(), std::pair{reader.node, reader.field}) != overrides->end()) continue;
      status = apply(host, txn, reader, value);
      if (status != PEACH_OK) break;
    }
    if (status != PEACH_OK) break;
  }
  values->applying = false;
  return status;
}
namespace {
void publishValues(ValuesHost& host) {
  std::vector<int> changedTransforms;
  bool observedChange = false;
  for (uint32_t index : host.values.dirty) {
    auto& value = host.values.slots[index];
    if (value.pending) {
      observedChange = observedChange || (value.observers && !equal(value.data, *value.pending));
      value.data = std::move(*value.pending);
      value.pending.reset();
    }
    value.queued = false;
  }
  for (uint32_t index : host.dirtyValues()) {
    auto& value = host.values.slots[index];
    if (value.keyboardLayout && value.keyboardMotion)
      value.keyboardLayout->committedEnd = (*value.keyboardMotion)[1];
    for (const auto& reader : value.readers) {
      const int target = surfaceSlot(host, reader.node);
      if (target < 0) continue;
      if (isVectorField(reader.field)) {
        host.vectorMotion(target, reader.field - vectorField, reader.unit, value.data.number[0]);
        continue;
      }
      if (isTransformChannel(reader.field)) {
        if (host.transformChannel(target, reader.field - transformChannelField, value.data.number[0]))
          changedTransforms.push_back(target);
        continue;
      }
      const auto property = peach_motion_property(reader.field & 0xffu);
      if (!(isMotionField(reader.field)) || property > PEACH_MOTION_ROTATE_Z) continue;
      // perf: present a node's x, y and rotation together. flushing each
      // property rebuilt its transform and layer style several times per frame.
      if (host.transformMotion(target, property, value.data.number[0]))
        changedTransforms.push_back(target);
    }
  }
  std::sort(changedTransforms.begin(), changedTransforms.end());
  const auto end = std::unique(changedTransforms.begin(), changedTransforms.end());
  for (auto changed = changedTransforms.begin(); changed != end; ++changed)
    host.transformChannelsChanged(*changed);
  host.values.dirty.clear();
  host.dirtyValues().clear();
  if (observedChange) host.observedValuesChanged();
}
}
void valuesCommitted(ValuesHost& host) {
  if (auto* overrides = host.overrides()) {
    const auto committed = std::move(*overrides);
    overrides->clear();
    for (const auto& [node, field] : committed) valueUnbind(host, node, field);
  }
  publishValues(host);
}
void valuesOverride(const Values& values, ValueOverrides& overrides, peach_node node, uint32_t field) {
  if (values.applying) return;
  overrides.emplace_back(node, field);
  if (field == PEACH_FIELD_transform) {
    for (uint32_t property = PEACH_MOTION_TRANSLATE_X; property <= PEACH_MOTION_ROTATE_Z; ++property)
      overrides.emplace_back(node, motionField | property);
  } else {
    const uint32_t property = field == PEACH_FIELD_opacity ? PEACH_MOTION_OPACITY
      : field == PEACH_FIELD_backgroundColor ? PEACH_MOTION_BACKGROUND_COLOR
      : field == PEACH_FIELD_borderColor ? PEACH_MOTION_BORDER_COLOR
      : field == PEACH_FIELD_shadowColor ? PEACH_MOTION_SHADOW_COLOR : 0;
    if (property) overrides.emplace_back(node, motionField | property);
  }
}
void valuesOverrideStyle(const Values& values, ValueOverrides& overrides, peach_node node, const uint8_t* bytes, size_t length) {
  if (values.applying) return;
  walkStyle(bytes, length, [&](const peach_style_entry& entry) { valuesOverride(values, overrides, node, entry.field); return true; });
}
void valuesAbandoned(ValuesHost& host) {
  if (host.surfaceCount() > 1) return;
  for (uint32_t index : host.values.dirty) {
    auto& value = host.values.slots[index];
    value.pending.reset(); value.queued = false;
    if (value.live && value.kernel) {
      value.settledAtEnd = false;
      if (value.scroll) value.lastScrollOffset = std::numeric_limits<double>::quiet_NaN();
      else markDirtyKernel(host, index, value);
    }
    if (value.live) markDependentsDirty(host, value);
  }
  host.values.dirty.clear();
  host.dirtyValues().clear();
}
namespace {
void removeScrollValueOwner(Values& values, const ValueSlot& value, uint32_t index) {
  auto owner = values.scrollValueOwners.find(value.scroll);
  if (owner == values.scrollValueOwners.end()) return;
  std::erase(owner->second, index);
  if (owner->second.empty()) values.scrollValueOwners.erase(owner);
}

void unlinkScrollValue(Values& values, ValueSlot& value) {
  const auto previous = value.previousScrollValue;
  const auto next = value.nextScrollValue;
  if (previous == kNoValueSlot) values.firstScrollValue = next;
  else values.slots[previous].nextScrollValue = next;
  if (next == kNoValueSlot) values.lastScrollValue = previous;
  else values.slots[next].previousScrollValue = previous;
  value.previousScrollValue = value.nextScrollValue = kNoValueSlot;
  value.boundScroll = false;
}

void detachScrollValue(Values& values, ValueSlot& value, uint32_t index) {
  if (!value.boundScroll) return;
  removeScrollValueOwner(values, value, index);
  unlinkScrollValue(values, value);
}
}

void valuesRetire(ValuesHost& host, peach_node node) {
  const auto index = uint32_t(node);
  if (index < host.values.bindings.size()) {
    auto& targets = host.values.bindings[index];
    while (!targets.empty()) valueUnbind(host, node, targets.back().field);
  }
  if (auto owned = host.values.scrollValueOwners.extract(node)) {
    for (uint32_t slotIndex : owned.mapped()) {
      auto& value = host.values.slots[slotIndex];
      unlinkScrollValue(host.values, value);
      value.scroll = 0;
      value.horizontal = false;
    }
  }
}
bool valuesAcceptGesture(ValuesHost& host, peach_value id) {
  const auto* value = slot(host, id);
  return value && !value->platform && value->data.kind == PEACH_VALUE_NUMBER;
}
void valuesGestureSet(ValuesHost& host, peach_value id, double scalar) {
  if (!std::isfinite(scalar)) return;
  auto* value = slot(host, id);
  if (!value || value->kernel) return;
  Data data; data.number[0] = scalar;
  set(host, *value, std::move(data));
}
void valuesDevice(ValuesHost& host) {
  const auto& d = host.device();
  const double numbers[] = {d.safe_top, d.safe_right, d.safe_bottom, d.safe_left, d.width, d.height, d.scale, double(d.dark)};
  for (size_t index = 0; index < 8; ++index) {
    if (auto* value = slot(host, host.platformValues()[index])) {
      Data data; data.number[0] = numbers[index]; set(host, *value, std::move(data));
    }
  }
}
void valuesCloseSurface(ValuesHost& host) {
  for (const auto id : host.platformValues()) {
    auto* value = slot(host, id);
    if (!value || !value->readers.empty()) continue;
    value->platform = false;
    if (valueRelease(host, id) != PEACH_OK) value->platform = true;
  }
}
namespace {
bool refreshScrollSlot(ValuesHost& host, Slot& value) {
  if (!value.scroll) return false;
  const int source = host.resolve(value.scroll);
  if (source < 0) return false;
  Data data;
  data.number[0] = host.doubles(source)[value.horizontal ? peach_scene::kScrollX : peach_scene::kScrollY];
  if (equal(current(value), data)) return false;
  set(host, value, std::move(data));
  return true;
}
peach_status sample(ValuesHost& host, peach_value id, double time, uint64_t visit) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (!value->kernel) {
    value->keyboardMotion.reset();
    refreshScrollSlot(host, *value);
    return PEACH_OK;
  }
  if (value->visit == visit) return value->sampled ? PEACH_OK : PEACH_E_INVALID;
  value->visit = visit;
  value->sampled = false;
  for (auto input : value->inputs) {
    const auto status = sample(host, input, time, visit);
    if (status != PEACH_OK) return status;
  }
  auto& inputs = host.values.sampleInputs;
  const auto* motion = host.keyboardMotion();
  const size_t count = 1 + value->inputs.size();
  inputs.resize(motion ? 2 * count : count);
  inputs[0] = time;
  if (value->scroll) {
    const int source = host.resolve(value->scroll);
    if (source < 0) return PEACH_E_STALE_HANDLE;
    inputs[0] = host.doubles(source)[value->horizontal ? peach_scene::kScrollX : peach_scene::kScrollY];
  }
  const auto keyboardInput = [&](peach_value input, const Slot& source) {
    if (source.keyboardMotion) return *source.keyboardMotion;
    if (source.platform) {
      for (size_t i = 0; i < motion->from.size(); ++i) {
        if (host.platformValues()[PEACH_VALUE_KEYBOARD_X + i] == input)
          return std::array{motion->from[i], motion->to[i]};
      }
    }
    const double scalar = current(source).number[0];
    return std::array{scalar, scalar};
  };
  bool followsKeyboard = false;
  if (motion) inputs[count] = inputs[0];
  for (size_t i = 0; i < value->inputs.size(); ++i) {
    const auto input = value->inputs[i];
    const auto& source = *slot(host, input);
    if (!motion) {
      inputs[i + 1] = current(source).number[0];
      continue;
    }
    const auto [from, to] = keyboardInput(input, source);
    inputs[i + 1] = from;
    inputs[count + i + 1] = to;
    followsKeyboard |= from != to;
  }
  Data data;
  auto& layout = value->keyboardLayout;
  const std::optional<double> previousLayout = layout && value->keyboardMotion
      ? std::optional(layout->presented) : std::nullopt;
  bool layoutChanged = previousLayout.has_value();
  value->keyboardMotion.reset();
  peach_kernel_ir::run(*value->kernel, inputs.data());
  for (uint32_t channel = 0; channel < value->outputCount; ++channel)
    data.number[channel] = value->kernel->values[value->outputs[channel]];
  if (followsKeyboard) {
    // uikit mounts the new keyboard-guide layout and interpolates the resulting properties.
    peach_kernel_ir::run(*value->kernel, inputs.data() + count);
    value->keyboardMotion = std::array{data.number[0], value->kernel->values[value->outputs[0]]};
    for (uint32_t channel = 0; channel < value->outputCount; ++channel)
      data.number[channel] = std::lerp(data.number[channel],
          value->kernel->values[value->outputs[channel]], motion->progress);
  }
  if (!std::all_of(data.number.begin(), data.number.end(), [](double n) { return std::isfinite(n); }))
    return PEACH_E_INVALID;
  if (value->keyboardMotion && value->outputCount == 1 &&
      std::any_of(value->readers.begin(), value->readers.end(), keyboardLayoutField)) {
    const auto [from, to] = *value->keyboardMotion;
    if (!layout || layout->transition != motion->transition)
      layout = std::make_unique<Slot::KeyboardLayout>(
          Slot::KeyboardLayout{motion->transition, motion->time, to - from, to, to, data.number[0]});
    if (layout->time != motion->time) {
      layout->previousEnd = layout->committedEnd;
      layout->time = motion->time;
    }
    // the keyboard's additive layout animation uses the last committed model bounds.
    const double presented = layout->previousEnd - (1 - motion->progress) * layout->delta;
    if (!std::isfinite(presented)) return PEACH_E_INVALID;
    layout->presented = presented;
    layoutChanged = previousLayout != presented || layout->committedEnd != to;
  }
  if (!motion) layout.reset();
  if (layoutChanged && equal(current(*value), data)) queue(host, *value);
  value->sampled = true;
  value->dirtyKernel = false;
  if (value->scroll) value->lastScrollOffset = inputs[0];
  else if (value->directTime)
    value->settledAtEnd = !value->readsTime && timeLeavesSettled(*value->kernel, time);
  return set(host, *value, std::move(data));
}
void resetDependentQueue(Values& values) {
  values.dependentQueue.clear();
  if (++values.dependentQueueEpoch) return;
  for (auto& value : values.slots) value.dependentEpoch = 0;
  ++values.dependentQueueEpoch;
}

void enqueueDependent(ValuesHost& host, peach_value id) {
  if (auto* value = slot(host, id)) {
    if (value->dependentEpoch == host.values.dependentQueueEpoch) return;
    value->dependentEpoch = host.values.dependentQueueEpoch;
  }
  host.values.dependentQueue.push_back(id);
}

void collectDependents(ValuesHost& host) {
  auto& queue = host.values.dependentQueue;
  for (size_t i = 0; i < queue.size(); ++i) {
    const auto* target = slot(host, queue[i]);
    if (!target) continue;
    for (const auto next : target->dependents) enqueueDependent(host, next);
  }
}

void refreshPresentations(ValuesHost& host, peach_value id) {
  if (!host.presents(true) && !host.presents(false)) return;
  resetDependentQueue(host.values);
  enqueueDependent(host, id);
  collectDependents(host);
  // presenter callbacks can reuse the dependency queue.
  auto affected = std::move(host.values.dependentQueue);
  for (const auto source : affected) {
    const auto* value = slot(host, source);
    if (!value) continue;
    for (const auto& reader : value->readers) {
      if (!isMotionField(reader.field)) continue;
      auto* motions = host.motions(host.resolve(reader.node));
      if (!motions) continue;
      for (auto& motion : *motions) {
        if (motion.value != source || uint32_t(motion.property) != (reader.field & 0xffu)) continue;
        cancelPresentation(host, reader.node, motion);
        present(host, reader.node, motion);
      }
    }
  }
  host.values.dependentQueue = std::move(affected);
}

peach_status sampleDependentQueue(ValuesHost& host, double time, uint64_t visit) {
  collectDependents(host);
  for (const auto dep : host.values.dependentQueue) {
    const auto status = sample(host, dep, time, visit);
    if (status != PEACH_OK) return status;
  }
  return PEACH_OK;
}
}
peach_status valuesPlatformSet(ValuesHost& host, peach_platform_value first, std::span<const double> scalars,
                               bool resample) {
  resetDependentQueue(host.values);
  for (size_t index = 0; index < scalars.size(); ++index) {
    if (!std::isfinite(scalars[index])) return PEACH_E_INVALID;
    peach_value id = 0;
    const auto status = valuePlatform(host, static_cast<peach_platform_value>(first + index), &id);
    if (status != PEACH_OK) return status;
    auto& value = *slot(host, id);
    Data data;
    data.number[0] = scalars[index];
    if (!resample && equal(current(value), data)) continue;
    set(host, value, std::move(data));
    enqueueDependent(host, id);
  }
  const auto status = sampleDependentQueue(host, now(host), ++host.values.visit);
  return status == PEACH_OK ? valueFlush(host) : status;
}
peach_status sampleDirtyKernels(ValuesHost& host, double time, uint64_t visit) {
  auto& dirtyKernels = host.values.dirtyKernels;
  size_t at = 0;
  peach_status status = PEACH_OK;
  for (; at < dirtyKernels.size(); ++at) {
    const uint32_t index = dirtyKernels[at];
    auto& value = host.values.slots[index];
    value.dirtyQueued = false;
    if (!value.live || !value.kernel || value.scroll || !value.dirtyKernel) continue;
    status = sample(host, handle(value, index), time, visit);
    if (status != PEACH_OK) {
      value.dirtyQueued = true;
      break;
    }
  }
  if (at == dirtyKernels.size()) dirtyKernels.clear();
  else dirtyKernels.erase(dirtyKernels.begin(), dirtyKernels.begin() + ptrdiff_t(at));
  return status;
}
namespace {
bool isExternallyPresented(ValuesHost& host, const Slot& value, uint32_t index) {
  if (value.readers.empty() || !value.dependents.empty()) return false;
  const auto id = handle(value, index);
  for (const auto& reader : value.readers) {
    if (!isMotionField(reader.field)) return false;
    const auto* motions = host.motions(host.resolve(reader.node));
    if (!motions) continue;
    const auto found = std::find_if(motions->begin(), motions->end(), [&](const Motion& motion) {
      return motion.value == id && uint32_t(motion.property) == (reader.field & 0xffu);
    });
    if (found == motions->end() || !found->external) return false;
  }
  return true;
}
}
peach_status valuesFrame(ValuesHost& host, double time, bool scrolling) {
  if (scrolling) {
    if (host.values.firstScrollValue == kNoValueSlot && host.values.scrollKernels.empty() &&
        host.values.dirtyKernels.empty())
      return valueFlush(host);
    const auto visit = ++host.values.visit;
    resetDependentQueue(host.values);
    for (uint32_t index = host.values.firstScrollValue; index != kNoValueSlot;
         index = host.values.slots[index].nextScrollValue) {
      auto& value = host.values.slots[index];
      if (!value.live || !value.scroll) continue;
      if (!refreshScrollSlot(host, value)) continue;
      for (const auto dep : value.dependents) enqueueDependent(host, dep);
    }
    const auto status = sampleDependentQueue(host, time, visit);
    if (status != PEACH_OK) return status;
    for (uint32_t index : host.values.scrollKernels) {
      auto& value = host.values.slots[index];
      if (!value.live || !value.kernel || !value.scroll) continue;
      if (!value.dirtyKernel) {
        const int source = host.resolve(value.scroll);
        if (source >= 0) {
          const double offset = host.doubles(source)[value.horizontal ? peach_scene::kScrollX : peach_scene::kScrollY];
          if (offset == value.lastScrollOffset && std::signbit(offset) == std::signbit(value.lastScrollOffset)) continue;
        }
      }
      const auto scrollStatus = sample(host, handle(value, index), time, visit);
      if (scrollStatus != PEACH_OK) return scrollStatus;
    }
    if (!host.values.dirtyKernels.empty()) {
      const auto dirtyStatus = sampleDirtyKernels(host, time, visit);
      if (dirtyStatus != PEACH_OK) return dirtyStatus;
    }
    return valueFlush(host);
  }
  if (host.values.timeKernels.empty() && host.values.dirtyKernels.empty())
    return valueFlush(host);
  const auto visit = ++host.values.visit;
  for (uint32_t index : host.values.timeKernels) {
    auto& value = host.values.slots[index];
    if (!value.live || !value.kernel || value.scroll || !value.directTime) continue;
    if (value.needsFrameAnchor) {
      value.needsFrameAnchor = false;
      const double shift = time - value.anchorTime;
      // the previous display tick can predate this source by an entire idle interval.
      if (shift > 0) {
        std::vector<size_t> anchors;
        for (const auto& code : value.kernel->code) {
          if (code.op == peach_kernel_ir::kLeaf && code.c == 0 && code.b >= 0)
            anchors.push_back(size_t(code.b));
        }
        std::sort(anchors.begin(), anchors.end());
        anchors.erase(std::unique(anchors.begin(), anchors.end()), anchors.end());
        for (size_t anchor : anchors)
          if (anchor < value.kernel->pool.size()) value.kernel->pool[anchor] += shift;
        if (std::isfinite(value.until)) value.until += shift;
        refreshPresentations(host, handle(value, index));
      }
    }
    if (value.settledAtEnd && time >= value.until && !value.dirtyKernel) continue;
    // a compositor-presented motion drives the layer itself; skip per-frame cpu sampling
    // until it settles so it never wakes the display link or dirties the mount tree.
    if (!value.dirtyKernel && time < value.until && !value.observers &&
        !host.isObserved(handle(value, index)) && isExternallyPresented(host, value, index))
      continue;
    const auto status = sample(host, handle(value, index), time, visit);
    if (status != PEACH_OK) return status;
  }
  const auto status = sampleDirtyKernels(host, time, visit);
  if (status != PEACH_OK) return status;
  return valueFlush(host);
}
peach_status valuesScrolled(ValuesHost& host, peach_node scroll, double time) {
  if (!valuesObserveScroll(host, scroll)) return PEACH_OK;
  const auto visit = ++host.values.visit;
  resetDependentQueue(host.values);
  for (uint32_t index = host.values.firstScrollValue; index != kNoValueSlot;
       index = host.values.slots[index].nextScrollValue) {
    auto& value = host.values.slots[index];
    if (!value.live || value.scroll != scroll) continue;
    if (!refreshScrollSlot(host, value)) continue;
    for (const auto dep : value.dependents) enqueueDependent(host, dep);
  }
  auto status = sampleDependentQueue(host, time, visit);
  if (status != PEACH_OK) return status;
  for (uint32_t index : host.values.scrollKernels) {
    auto& value = host.values.slots[index];
    if (!value.live || !value.kernel || value.scroll != scroll) continue;
    status = sample(host, handle(value, index), time, visit);
    if (status != PEACH_OK) return status;
  }
  return valueFlush(host);
}
bool valuesObserveScroll(ValuesHost& host, peach_node scroll) {
  return host.values.scrollValueOwners.contains(scroll) ||
      std::any_of(host.values.scrollKernels.begin(), host.values.scrollKernels.end(), [&](uint32_t index) {
    const auto& value = host.values.slots[index];
    return value.live && value.kernel && value.scroll == scroll;
  });
}
namespace {
bool needsTime(ValuesHost& host, Slot& value, uint64_t visit, double time) {
  if (!value.kernel || value.scroll) return false;
  if (value.visit == visit) return value.needsFrame;
  value.visit = visit;
  value.needsFrame = value.directTime && (time < value.until || !value.settledAtEnd);
  if (!value.needsFrame) {
    for (const auto input : value.inputs) {
      if (auto* source = slot(host, input); source && needsTime(host, *source, visit, time)) {
        value.needsFrame = true;
        break;
      }
    }
  }
  return value.needsFrame;
}
}
bool valuesEnding(ValuesHost& host) {
  const double time = host.time();
  return std::ranges::any_of(host.values.timeKernels, [&](uint32_t index) {
    const auto& value = host.values.slots[index];
    return value.live && value.kernel && !value.scroll && value.directTime &&
        std::isfinite(value.until) && time < value.until;
  });
}
bool valuesNextFrame(ValuesHost& host) {
  for (uint32_t index : host.values.dirtyKernels) {
    const auto& value = host.values.slots[index];
    if (value.live && value.kernel && !value.scroll && value.dirtyKernel) return true;
  }
  if (host.values.timeKernels.empty()) return false;
  const double time = host.time();
  const bool anyTime = std::any_of(host.values.timeKernels.begin(), host.values.timeKernels.end(), [&](uint32_t index) {
    const auto& value = host.values.slots[index];
    return value.live && value.kernel && !value.scroll && value.directTime &&
        (time < value.until || !value.settledAtEnd);
  });
  if (!anyTime) return false;
  const auto visit = ++host.values.visit;
  for (uint32_t index : host.values.kernels) {
    auto& value = host.values.slots[index];
    if (!value.live || !value.kernel || value.scroll) continue;
    if (!needsTime(host, value, visit, time)) continue;
    if (value.needsFrameAnchor || value.observers) return true;
    bool presented = !value.readers.empty();
    for (const auto& reader : value.readers) {
      if (!(isMotionField(reader.field))) { presented = false; break; }
      const auto* motions = host.motions(host.resolve(reader.node));
      if (!motions) continue;
      const auto found = std::find_if(motions->begin(), motions->end(), [&](const Motion& motion) { return motion.value == handle(value, index) && uint32_t(motion.property) == (reader.field & 0xffu); });
      if (found == motions->end() || !found->external) { presented = false; break; }
    }
    if (!presented) return true;
  }
  return false;
}
void valuesUseCoreBackgroundColor(ValuesHost& host, int slot) {
  auto* motions = host.motions(slot);
  if (!motions) return;
  for (auto& motion : *motions) {
    if (motion.property != PEACH_MOTION_BACKGROUND_COLOR || !motion.external) continue;
    cancelPresentation(host, host.handle(slot), motion);
    host.wake(host.activeSurface());
    return;
  }
}
peach_status valueCreate(ValuesHost& host, const peach_value_data* initial, peach_value* out) {
  if (!out) return PEACH_E_INVALID;
  Data data;
  const auto status = read(initial, data);
  if (status != PEACH_OK) return status;
  auto& values = host.values;
  uint32_t index;
  if (values.free.empty()) { index = uint32_t(values.slots.size()); values.slots.emplace_back(); }
  else { index = values.free.back(); values.free.pop_back(); }
  auto& value = values.slots[index];
  value.live = true; value.data = std::move(data);
  *out = handle(value, index);
  return PEACH_OK;
}
peach_status valueSet(ValuesHost& host, peach_value id, const peach_value_data* data) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (value->kernel || value->platform) return PEACH_E_STATE;
  Data next;
  const auto status = read(data, next);
  if (status != PEACH_OK) return status;
  if (next.kind != value->data.kind) return PEACH_E_SCHEMA;
  return set(host, *value, std::move(next));
}
peach_status valueGet(ValuesHost& host, peach_value id, peach_value_data* out) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (!out) return PEACH_E_INVALID;
  if (value->kernel) {
    const auto status = sample(host, id, now(host), ++host.values.visit);
    if (status != PEACH_OK) return status;
  } else if (value->scroll) {
    refreshScrollSlot(host, *value);
  }
  const auto& data = current(*value);
  *out = {}; out->kind = data.kind;
  std::copy(data.number.begin(), data.number.end(), out->number);
  out->bytes = data.bytes.data(); out->length = data.bytes.size();
  return PEACH_OK;
}
peach_status valueObserve(ValuesHost& host, peach_value id, bool observed) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (observed) {
    if (value->observers == UINT32_MAX) return PEACH_E_STATE;
    if (!value->observers++ && value->kernel) host.wake(host.activeSurface());
  } else if (value->observers) {
    --value->observers;
  }
  return PEACH_OK;
}
peach_status valueRelease(ValuesHost& host, peach_value id) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (value->platform) return PEACH_E_STATE;
  if (!value->dependents.empty()) return PEACH_E_STATE;
  while (!value->readers.empty()) {
    const auto reader = value->readers.back();
    if (isMotionField(reader.field)) {
      if (auto* motions = host.motions(host.resolve(reader.node))) {
        for (auto& motion : *motions)
          if (motion.value == id) motion.owned = false;
      }
    }
    valueUnbind(host, reader.node, reader.field);
  }
  const uint32_t index = uint32_t(id) - 1;
  std::erase(host.values.dirty, index); std::erase(host.values.kernels, index);
  std::erase(host.values.timeKernels, index); std::erase(host.values.dirtyKernels, index);
  std::erase(host.values.scrollKernels, index);
  detachScrollValue(host.values, *value, index);
  for (auto input : value->inputs)
    if (auto* source = slot(host, input)) std::erase(source->dependents, id);
  host.forgetDirtyValue(index);
  const auto generation = value->generation;
  *value = Slot{};
  value->generation = generation + 1;
  if (value->generation) host.values.free.push_back(index);
  return PEACH_OK;
}
peach_status valueUnbind(ValuesHost& host, peach_node node, uint32_t field, bool restoreTransform) {
  const auto index = uint32_t(node);
  if (index >= host.values.bindings.size()) return PEACH_OK;
  auto& targets = host.values.bindings[index];
  const auto found = std::find_if(targets.begin(), targets.end(), [field](const Target& target) { return target.field == field; });
  if (found == targets.end()) return PEACH_OK;
  const auto valueId = found->id;
  bool owned = false;
  if (isVectorField(field)) {
    const int target = host.resolve(node);
    if (target >= 0) host.vectorMotion(target, field - vectorField, 0, std::nullopt);
  }
  if (isTransformChannel(field)) {
    const int target = host.resolve(node);
    if (target >= 0 && host.transformChannel(target, field - transformChannelField, std::nullopt))
      host.transformChannelsChanged(target);
  }
  if (isMotionField(field)) {
    const int target = host.resolve(node);
    const auto property = peach_motion_property(field & 0xffu);
    if (auto* motions = host.motions(target)) {
      const auto motion = std::find_if(motions->begin(), motions->end(), [property](const Motion& entry) {
        return entry.property == property;
      });
      if (motion != motions->end()) {
        cancelPresentation(host, node, *motion);
        owned = motion->owned;
        motions->erase(motion);
        if (restoreTransform && property <= PEACH_MOTION_ROTATE_Z &&
            host.transformMotion(target, property, std::nullopt))
          host.transformChannelsChanged(target);
      }
    }
  }
  if (auto* value = slot(host, valueId))
    std::erase_if(value->readers, [=](const Binding& reader) { return reader.node == node && reader.field == field; });
  targets.erase(found);
  if (owned) valueRelease(host, valueId);
  return PEACH_OK;
}
namespace {
peach_status bind(ValuesHost& host, peach_node node, uint32_t field, uint32_t unit, peach_value id) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (host.resolve(node) < 0) return PEACH_E_STALE_HANDLE;
  if (host.inTransaction()) return PEACH_E_STATE;
  if (!field && (value->data.kind != PEACH_VALUE_TEXT || host.kind(host.resolve(node)) != PEACH_NODE_TEXT)) return PEACH_E_SCHEMA;
  valueUnbind(host, node, field);
  auto& targets = host.values.bindings;
  if (uint32_t(node) >= targets.size()) targets.resize(size_t(uint32_t(node)) + 1);
  targets[uint32_t(node)].push_back({field, id});
  value->readers.push_back({node, field, unit}); queue(host, *value);
  return PEACH_OK;
}
}
peach_status valueBindText(ValuesHost& host, peach_node node, peach_value id) { return bind(host, node, 0, 0, id); }
peach_status valueBindStyle(ValuesHost& host, peach_node node, uint32_t field, uint32_t unit, peach_value id) {
  if (!field) return PEACH_E_INVALID;
  if (isMotionField(field)) return valueBindMotion(host, node, peach_motion_property(field & 0xffu), id);
  return bind(host, node, field, unit, id);
}
peach_status valueFlush(ValuesHost& host) {
  const auto& values = host.values;
  if ((values.dirty.empty() && !valuesPending(host)) || host.inTransaction() || values.batchDepth)
    return PEACH_OK;
  if (!valuesPending(host) && !host.layoutPending()) {
    publishValues(host);
    return PEACH_OK;
  }
  return host.commitValues();
}
peach_status valueBatchBegin(ValuesHost& host) {
  if (host.values.batchDepth == UINT32_MAX) return PEACH_E_STATE;
  ++host.values.batchDepth;
  return PEACH_OK;
}
peach_status valueBatchEnd(ValuesHost& host) {
  if (!host.values.batchDepth) return PEACH_E_STATE;
  --host.values.batchDepth;
  return valueFlush(host);
}
peach_status valuePlatform(ValuesHost& host, peach_platform_value field, peach_value* out) {
  if (!out || field < PEACH_VALUE_SAFE_TOP || field > PEACH_VALUE_KEYBOARD_VISIBLE) return PEACH_E_INVALID;
  auto& id = host.platformValues()[field];
  if (!id) {
    peach_value_data initial{};
    const auto status = valueCreate(host, &initial, &id);
    if (status != PEACH_OK) return status;
    slot(host, id)->platform = true; valuesDevice(host);
  }
  *out = id;
  return PEACH_OK;
}
peach_status valueKernel(ValuesHost& host, const peach_kernel* kernel, uint32_t output,
    const peach_value* inputs, size_t count, peach_value* out) {
  peach_value_data initial{};
  auto status = valueCreate(host, &initial, out);
  if (status != PEACH_OK) return status;
  status = valueSource(host, *out, kernel, &output, 1, inputs, count, now(host));
  if (status != PEACH_OK) { valueRelease(host, *out); *out = 0; }
  return status;
}
peach_status valueWrite(ValuesHost& host, const uint8_t* bytes, size_t length) {
  if (!bytes && length) return PEACH_E_INVALID;
  std::vector<std::pair<Slot*, Data>> writes;
  size_t at = 0;
  while (at < length) {
    peach_value_data data;
    if (!peach::ValueRecord::read(bytes + at, length - at, data)) return PEACH_E_SCHEMA;
    const auto span = peach::ValueRecord::size(data);
    if (span > length - at) return PEACH_E_SCHEMA;
    const auto id = peach::BridgeRecord(bytes + at, span).read<peach_value>(0);
    auto* value = slot(host, id);
    if (!value) return PEACH_E_STALE_HANDLE;
    if (value->kernel || value->platform) return PEACH_E_STATE;
    Data next;
    const auto status = read(&data, next);
    if (status != PEACH_OK) return status;
    if (next.kind != value->data.kind) return PEACH_E_SCHEMA;
    writes.emplace_back(value, std::move(next));
    at += span;
  }
  for (auto& [value, data] : writes) set(host, *value, std::move(data));
  return valueFlush(host);
}

static peach_status validateValueInputs(ValuesHost& host, peach_value id, const peach_value* inputs, size_t count) {
  if (!count) return PEACH_OK;
  auto& pending = host.values.inputValidationQueue;
  auto& marks = host.values.inputValidationMarks;
  auto& epoch = host.values.inputValidationEpoch;
  pending.assign(inputs, inputs + count);
  marks.resize(host.values.slots.size());
  if (++epoch == 0) {
    std::ranges::fill(marks, 0);
    ++epoch;
  }
  while (!pending.empty()) {
    const auto input = pending.back(); pending.pop_back();
    if (input == id) return PEACH_E_INVALID;
    auto* source = slot(host, input);
    if (!source) return PEACH_E_STALE_HANDLE;
    const auto index = uint32_t(input) - 1;
    if (marks[index] == epoch) continue;
    marks[index] = epoch;
    pending.insert(pending.end(), source->inputs.begin(), source->inputs.end());
  }
  return PEACH_OK;
}

peach_status valueInputs(ValuesHost& host, peach_value id, const peach_value* inputs, size_t count) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (value->kernel || value->platform || count > 1024 || (count && !inputs)) return PEACH_E_INVALID;
  if (const auto status = validateValueInputs(host, id, inputs, count); status != PEACH_OK) return status;
  value->inputs.clear();
  if (count) value->inputs.assign(inputs, inputs + count);
  return PEACH_OK;
}

peach_status valueSource(ValuesHost& host, peach_value id, const peach_kernel* kernel,
    const uint32_t* outputs, uint32_t outputCount, const peach_value* inputs, size_t inputCount, double clock) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  const uint32_t index = uint32_t(id) - 1;
  if (value->platform || value->boundScroll || current(*value).kind != PEACH_VALUE_NUMBER || host.inTransaction())
    return PEACH_E_STATE;
  std::unique_ptr<peach_kernel_ir::Kernel> compiled;
  if (kernel) {
    if (!kernel->code || !kernel->count || kernel->count > 4096 || !outputs ||
        (outputCount != 1 && outputCount != 4) || kernel->pool_count > 65536 ||
        (kernel->pool_count && !kernel->pool) || inputCount > 1024 || (inputCount && !inputs) || !std::isfinite(clock)) return PEACH_E_INVALID;
    for (uint32_t i = 0; i < outputCount; ++i) if (outputs[i] >= kernel->count) return PEACH_E_INVALID;
    compiled = std::make_unique<peach_kernel_ir::Kernel>();
    compiled->code.reserve(kernel->count);
    const double offset = now(host) - clock;
    std::vector<size_t> anchors;
    for (size_t i = 0; i < kernel->count; ++i) {
      const auto& code = kernel->code[i];
      if (!std::isfinite(code.imm)) return PEACH_E_INVALID;
      compiled->code.push_back({code.op, code.a, code.b, code.c, code.imm});
      if (code.op == peach_kernel_ir::kInput && code.a == 0) compiled->code.back().imm += offset;
      if (code.op == peach_kernel_ir::kLeaf && code.c == 0 && code.b >= 0) anchors.push_back(size_t(code.b));
    }
    if (kernel->pool_count) compiled->pool.assign(kernel->pool, kernel->pool + kernel->pool_count);
    for (double n : compiled->pool) if (!std::isfinite(n)) return PEACH_E_INVALID;
    std::sort(anchors.begin(), anchors.end());
    anchors.erase(std::unique(anchors.begin(), anchors.end()), anchors.end());
    for (size_t anchor : anchors) { if (anchor >= compiled->pool.size()) return PEACH_E_INVALID; compiled->pool[anchor] += offset; }
    if (!peach_kernel_ir::compile(*compiled, int(inputCount + 1))) return PEACH_E_INVALID;
    // a numeric js-derived input may itself depend on text or opaque values.
    for (size_t i = 0; i < inputCount; ++i) {
      const auto* source = slot(host, inputs[i]);
      if (!source) return PEACH_E_STALE_HANDLE;
      if (current(*source).kind != PEACH_VALUE_NUMBER) return PEACH_E_SCHEMA;
    }
    if (const auto status = validateValueInputs(host, id, inputs, inputCount); status != PEACH_OK) return status;
  }
  const bool hadKernel = bool(value->kernel);
  const bool wasTimed = value->directTime;
  if (hadKernel) {
    const auto status = sample(host, id, now(host), ++host.values.visit);
    if (status != PEACH_OK) return status;
  }
  value->readsTime = false;
  value->directTime = false;
  value->settledAtEnd = false;
  value->needsFrameAnchor = false;
  value->anchorTime = 0;
  value->until = std::numeric_limits<double>::infinity();
  value->lastScrollOffset = std::numeric_limits<double>::quiet_NaN();
  if (compiled && !value->scroll) {
    for (const auto& read : compiled->reads)
      if (read.a == peach_kernel_ir::kTime) { value->readsTime = true; break; }
    using namespace peach_motion;
    double end = -value->until;
    bool hasTimeLeaf = false;
    for (const auto& leaf : compiled->steps) {
      if (leaf.op != peach_kernel_ir::kLeaf || leaf.c != peach_kernel_ir::kTime) continue;
      const auto* p = compiled->pool.data() + leaf.b;
      if (leaf.a == kCssKeyframes && p[8]) continue;
      hasTimeLeaf = true;
      double span = 0;
      if (leaf.a == kTimed || leaf.a == kStepped) span = p[3];
      else if (leaf.a == kSpring) span = p[7] + p[8];
      else if (leaf.a == kFormSheetSettle) span = p[8];
      else if (leaf.a == kCssKeyframes && p[2] >= 0) span = p[1] * p[2];
      else { end = value->until; break; }
      end = std::max(end, p[0] + span);
    }
    value->directTime = value->readsTime || hasTimeLeaf;
    if (!value->readsTime) {
      value->until = end;
      if (hasTimeLeaf && host.anchorsOnFrame()) {
        value->needsFrameAnchor = true;
        value->anchorTime = now(host);
      }
    }
  }
  value->kernel = std::move(compiled);
  for (auto input : value->inputs)
    if (auto* source = slot(host, input)) std::erase(source->dependents, id);
  value->inputs.clear();
  if (kernel) {
    value->outputCount = outputCount;
    std::copy_n(outputs, outputCount, value->outputs.begin());
    if (inputCount) value->inputs.assign(inputs, inputs + inputCount);
    for (auto input : value->inputs) {
      auto& dependents = slot(host, input)->dependents;
      if (std::find(dependents.begin(), dependents.end(), id) == dependents.end()) dependents.push_back(id);
    }
    if (!hadKernel) {
      host.values.kernels.push_back(index);
      if (value->scroll) host.values.scrollKernels.push_back(index);
    }
    if (value->directTime != wasTimed) {
      if (value->directTime) host.values.timeKernels.push_back(index);
      else std::erase(host.values.timeKernels, index);
    }
    refreshPresentations(host, id);
    const auto status = sample(host, id, now(host), ++host.values.visit);
    if (status != PEACH_OK) {
      if (!value->scroll) markDirtyKernel(host, index, *value);
      markDependentsDirty(host, *value);
      return status;
    }
  } else {
    if (hadKernel) {
      std::erase(host.values.kernels, index);
      if (wasTimed) std::erase(host.values.timeKernels, index);
      if (value->scroll) std::erase(host.values.scrollKernels, index);
    }
    std::erase(host.values.dirtyKernels, index);
    value->dirtyKernel = false;
    value->dirtyQueued = false;
    refreshPresentations(host, id);
  }
  // a new source may need a frame before its sampled value changes.
  if (!valuesPending(host))
    host.wake(host.activeSurface());
  return valueFlush(host);
}
peach_status valueSourceRecord(ValuesHost& host, peach_value id, const uint8_t* bytes, size_t length) {
  if (!length) return valueSource(host, id, nullptr, nullptr, 0, nullptr, 0, 0);
  if (!bytes || length < 40) return PEACH_E_INVALID;
  double clock;
  uint32_t counts[4], outputs[4];
  std::memcpy(&clock, bytes, 8); std::memcpy(counts, bytes + 8, 16); std::memcpy(outputs, bytes + 24, 16);
  const size_t codeCount = counts[0], poolCount = counts[1], outputCount = counts[2], inputCount = counts[3];
  if (codeCount > 4096 || poolCount > 65536 || inputCount > 1024 ||
      (outputCount != 1 && outputCount != 4) || length != 40 + codeCount * 24 + poolCount * 8 + inputCount * 8) return PEACH_E_INVALID;
  std::vector<peach_kernel_instruction> code(codeCount);
  std::vector<double> pool(poolCount);
  std::vector<peach_value> inputs(inputCount);
  if (codeCount) std::memcpy(code.data(), bytes + 40, codeCount * 24);
  if (poolCount) std::memcpy(pool.data(), bytes + 40 + codeCount * 24, poolCount * 8);
  if (inputCount) std::memcpy(inputs.data(), bytes + 40 + codeCount * 24 + poolCount * 8, inputCount * 8);
  const peach_kernel kernel{code.data(), codeCount, pool.data(), poolCount};
  return valueSource(host, id, &kernel, outputs, uint32_t(outputCount), inputs.data(), inputCount, clock);
}
peach_status valueBindMotion(ValuesHost& host, peach_node node, peach_motion_property property, peach_value id) {
  if (property < PEACH_MOTION_TRANSLATE_X || property > PEACH_MOTION_LAYOUT_HEIGHT ||
      (isLayoutMotion(property) && !host.presents(false))) return PEACH_E_INVALID;
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (current(*value).kind != PEACH_VALUE_NUMBER || (value->kernel && value->outputCount != motionOutputs(property))) return PEACH_E_SCHEMA;
  if (host.resolve(node) < 0) return PEACH_E_STALE_HANDLE;
  const auto status = bind(host, node, motionField | uint32_t(property), 0, id);
  if (status != PEACH_OK) return status;
  Motion motion; motion.value = id; motion.property = property;
  present(host, node, motion);
  auto* motions = host.motions(host.resolve(node), true);
  if (!motions) return PEACH_E_STALE_HANDLE;
  motions->push_back(motion);
  return PEACH_OK;
}
peach_status valueBindScroll(ValuesHost& host, peach_value id, peach_node scroll, uint32_t horizontal) {
  auto* value = slot(host, id);
  if (!value) return PEACH_E_STALE_HANDLE;
  if (horizontal > 1) return PEACH_E_INVALID;
  if (value->platform || value->kernel || current(*value).kind != PEACH_VALUE_NUMBER) return PEACH_E_STATE;
  const uint32_t index = uint32_t(id) - 1;
  if (!scroll) {
    detachScrollValue(host.values, *value, index);
    value->scroll = 0;
    value->horizontal = false;
    return PEACH_OK;
  }
  const int target = host.resolve(scroll);
  if (target < 0) return PEACH_E_STALE_HANDLE;
  const auto kind = host.kind(target);
  if (kind != PEACH_NODE_SCROLL && kind != PEACH_NODE_BOX) return PEACH_E_INVALID;
  auto& values = host.values;
  if (!value->boundScroll) {
    const auto previous = values.lastScrollValue;
    value->previousScrollValue = previous;
    if (previous == kNoValueSlot) values.firstScrollValue = index;
    else values.slots[previous].nextScrollValue = index;
    values.lastScrollValue = index;
    values.scrollValueOwners[scroll].push_back(index);
    value->boundScroll = true;
  } else if (value->scroll != scroll) {
    removeScrollValueOwner(values, *value, index);
    values.scrollValueOwners[scroll].push_back(index);
  }
  value->scroll = scroll;
  value->horizontal = horizontal != 0;
  refreshScrollSlot(host, *value);
  if (!host.inTransaction()) {
    resetDependentQueue(host.values);
    for (const auto dep : value->dependents) enqueueDependent(host, dep);
    const auto status = sampleDependentQueue(host, now(host), ++host.values.visit);
    if (status != PEACH_OK) return status;
    return valueFlush(host);
  }
  return PEACH_OK;
}
peach_status valueLegacyMotion(ValuesHost& host, peach_node node, peach_node scroll, bool horizontal,
    peach_motion_property property, const peach_kernel* kernel, const uint32_t* outputs, uint32_t count, bool legacy) {
  if (!kernel || !outputs || property < PEACH_MOTION_TRANSLATE_X || property > PEACH_MOTION_SHADOW_COLOR ||
      count != (property >= PEACH_MOTION_BACKGROUND_COLOR ? 4u : 1u) || host.inTransaction()) return PEACH_E_INVALID;
  if (host.resolve(node) < 0 || (scroll && host.resolve(scroll) < 0)) return PEACH_E_STALE_HANDLE;
  if (scroll && host.kind(host.resolve(scroll)) != PEACH_NODE_SCROLL) return PEACH_E_INVALID;
  peach_value_data initial{}; peach_value id = 0;
  auto status = valueCreate(host, &initial, &id);
  if (status == PEACH_OK) {
    auto* value = slot(host, id); value->scroll = scroll; value->horizontal = horizontal;
  }
  if (status == PEACH_OK) status = valueSource(host, id, kernel, outputs, count, nullptr, 0, now(host));
  if (status == PEACH_OK) {
    status = bind(host, node, motionField | uint32_t(property), 0, id);
    if (status == PEACH_OK) {
      Motion motion; motion.value = id; motion.owned = true; motion.property = property; motion.scroll = scroll; motion.horizontal = horizontal; motion.legacy = legacy;
      present(host, node, motion);
      if (auto* motions = host.motions(host.resolve(node), true)) {
        motions->push_back(motion);
        return valueFlush(host);
      }
      status = PEACH_E_STALE_HANDLE;
    }
  }
  if (id) valueRelease(host, id);
  return status;
}
peach_status valueCancelMotion(ValuesHost& host, peach_node node, peach_motion_property property) {
  if (property < PEACH_MOTION_TRANSLATE_X || property > PEACH_MOTION_SHADOW_COLOR) return PEACH_E_INVALID;
  if (host.inTransaction()) return PEACH_E_STATE;
  const int target = host.resolve(node);
  if (target < 0) return PEACH_E_STALE_HANDLE;
  auto* motions = host.motions(target);
  if (motions) {
    auto found = std::find_if(motions->begin(), motions->end(), [property](const Motion& motion) { return motion.property == property; });
    if (found != motions->end()) {
      const auto status = sample(host, found->value, now(host), ++host.values.visit);
      if (status != PEACH_OK) return status;
      const auto flushed = valueFlush(host);
      if (flushed != PEACH_OK) return flushed;
      valueUnbind(host, node, motionField | uint32_t(property), false);
    }
  }
  host.wake(host.activeSurface());
  return PEACH_OK;
}
void valuesCancelPresentations(ValuesHost& host, bool legacy) {
  for (int index = 0; index < host.capacity(); ++index) {
    auto* motions = host.motions(index);
    if (!motions) continue;
    for (auto& motion : *motions)
      if (motion.legacy == legacy) cancelPresentation(host, host.handle(index), motion);
  }
}

}  // namespace peach_core_impl
