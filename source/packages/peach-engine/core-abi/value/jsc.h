#pragma once
#include "../peach_core_value.h"
#include "motion_source.h"
#include "../vector/path-commands.h"
#include "../vector/prop-renderer.h"
#include "../peach_core_gesture.h"
#include "../native/JscApiLock.h"
#include "../native/JscWorkletKernel.h"
#include "../../native/animation/kernel.h"
#include "../../native/animation/spring.h"
#include "../../native/core/one_host_calls.h"
#include "../../native/core/scene_slots.h"
#include <JavaScriptCore/JavaScript.h>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace peach_values_jsc {
struct Bridge {
  peach_core* core;
  peach_vector::ShapeVectorText shapeText;
  peach_vector::PathCommands paths;
  peach_core** liveCore = nullptr;
};
inline std::string string(JSContextRef context, JSValueRef value) {
  auto source = JSValueToStringCopy(context, value, nullptr);
  std::string result(JSStringGetMaximumUTF8CStringSize(source), '\0');
  const size_t size = JSStringGetUTF8CString(source, result.data(), result.size());
  result.resize(size ? size - 1 : 0); JSStringRelease(source);
  return result;
}
inline JSValueRef text(JSContextRef context, const std::string& value) {
  auto source = JSStringCreateWithUTF8CString(value.c_str());
  auto result = JSValueMakeString(context, source); JSStringRelease(source); return result;
}
inline JSObjectRef fail(JSContextRef context, const std::string& message) {
  const JSValueRef detail = text(context, message);
  return JSObjectMakeError(context, 1, &detail, nullptr);
}
inline JSValueRef numbers(JSContextRef context, std::span<const double> values,
    JSValueRef* exception) {
  if (values.size() <= 16) {
    JSValueRef small[16];
    for (size_t i = 0; i < values.size(); ++i) small[i] = JSValueMakeNumber(context, values[i]);
    return JSObjectMakeArray(context, values.size(), small, exception);
  }
  std::vector<JSValueRef> result;
  result.reserve(values.size());
  for (double value : values) result.push_back(JSValueMakeNumber(context, value));
  return JSObjectMakeArray(context, result.size(), result.data(), exception);
}
struct ValueHost : peach_worklet_jsc::Host {
  using Host::Host;
  peach_vector::ShapeVectorText shapeText = nullptr;
  bool outline(const peach_vector::VectorText& text, peach_vector::GlyphOutline& path) {
    if (!shapeText) return false;
    shapeText(text, path);
    return true;
  }
  bool failed() const { return *exception != nullptr; }
  bool truthy(Value v) const { return JSValueToBoolean(context, v.ref); }
  bool object(Value v) const {
    return JSValueIsObject(context, v.ref) && !JSObjectIsFunction(context, JSValueToObject(context, v.ref, nullptr));
  }
  bool hasProperty(Value v, const char* key) {
    auto object = JSValueToObject(context, v.ref, exception);
    if (!object || failed()) return false;
    bool owned = false;
    auto name = peach_worklet_jsc::cachedPropertyKey(key, owned);
    const bool present = JSObjectHasProperty(context, object, name);
    if (owned) JSStringRelease(name);
    return present;
  }
  std::string describe(Value v) { return string(v); }
  uint32_t arrayLength(Value v) {
    if (!isArray(v) || failed()) return 0;
    auto object = JSValueToObject(context, v.ref, exception);
    if (!object || failed()) return 0;
    bool owned = false;
    auto name = peach_worklet_jsc::cachedPropertyKey("length", owned);
    auto lengthVal = JSObjectGetProperty(context, object, name, exception);
    if (owned) JSStringRelease(name);
    if (failed()) return 0;
    const double length = JSValueToNumber(context, lengthVal, exception);
    return failed() ? 0 : uint32_t(length);
  }
  double coerceNumber(Value v) { return number(v); }
  bool isNumber(Value v) const { return JSValueIsNumber(context, v.ref); }
  bool isArray(Value v) const { return JSValueIsArray(context, v.ref); }
  Value numbers(std::span<const double> bytes) {
    return hold(peach_values_jsc::numbers(context, bytes, exception));
  }
  Value list(std::span<const Value> values) {
    if (values.size() <= 32) {
      JSValueRef small[32];
      for (size_t i = 0; i < values.size(); ++i) small[i] = values[i].ref;
      return hold(JSObjectMakeArray(context, values.size(), small, exception));
    }
    std::vector<JSValueRef> refs;
    refs.reserve(values.size());
    for (auto value : values) refs.push_back(value.ref);
    return hold(JSObjectMakeArray(context, refs.size(), refs.data(), exception));
  }
  void set(Value target, const char* name, Value field) {
    auto object = JSValueToObject(context, target.ref, exception);
    if (!object || failed()) return;
    bool owned = false;
    auto key = peach_worklet_jsc::cachedPropertyKey(name, owned);
    JSObjectSetProperty(context, object, key, field.ref, kJSPropertyAttributeNone, exception);
    if (owned) JSStringRelease(key);
  }
  Value pair(const char* first, Value a, const char* second, Value b) {
    const auto object = JSObjectMake(context, nullptr, nullptr);
    auto result = hold(object);
    bool ownedFirst = false;
    auto keyFirst = peach_worklet_jsc::cachedPropertyKey(first, ownedFirst);
    JSObjectSetProperty(context, object, keyFirst, a.ref, kJSPropertyAttributeNone, exception);
    if (ownedFirst) JSStringRelease(keyFirst);
    bool ownedSecond = false;
    auto keySecond = peach_worklet_jsc::cachedPropertyKey(second, ownedSecond);
    JSObjectSetProperty(context, object, keySecond, b.ref, kJSPropertyAttributeNone, exception);
    if (ownedSecond) JSStringRelease(keySecond);
    return result;
  }
  Value error(const char* message) {
    if (!failed()) {
      const JSValueRef detail = value(message).ref;
      *exception = JSObjectMakeError(context, 1, &detail, nullptr);
    }
    return undefined();
  }
};

struct NativeValueHost : ValueHost {
  using ValueHost::ValueHost;

  Value semantic(Value value, double dark) {
    const auto names = value["semantic"];
    if (!isArray(names)) return error("invalid semantic color names");
    const auto count = arrayLength(names);
    for (uint32_t i = 0; i < count; ++i) {
      if (!isString(names[i])) return error("invalid semantic color names");
    }
    for (uint32_t i = 0; i < count; ++i) {
      if (const auto rgba = peach::one_host_calls::semanticColor(string(names[i]), dark != 0))
        return numbers(*rgba);
    }
    return error("UIKit color cannot resolve to RGB");
  }
};

struct LegacyValueHost : ValueHost {
  using ValueHost::ValueHost;

  Value semantic(Value value, double dark) {
#ifdef __APPLE__
    const auto json = JSValueCreateJSONString(context, value.ref, 0, exception);
    if (!json) return undefined();
    auto record = hold(JSValueMakeString(context, json));
    JSStringRelease(json);
    return call(hold(JSContextGetGlobalObject(context)), "__peachCall", "resolveColor", record, dark);
#else
    return undefined();
#endif
  }
};
inline JSValueRef byteArray(JSContextRef context, std::span<const uint8_t> values, JSValueRef* exception) {
  const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeUint8Array, values.size(), exception);
  if (array && !values.empty()) {
    auto* bytes = JSObjectGetTypedArrayBytesPtr(context, array, exception);
    if (bytes) std::memcpy(bytes, values.data(), values.size());
  }
  return array;
}
inline const double* float64Bytes(JSContextRef context, JSObjectRef array, JSValueRef* exception) {
  const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
  const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
  return bytes ? reinterpret_cast<const double*>(bytes + offset) : nullptr;
}
inline bool readKernel(JSContextRef context, JSValueRef words, size_t inputs,
    peach_kernel_ir::Kernel& kernel, JSValueRef* exception) {
  if (inputs > std::numeric_limits<int>::max() ||
      JSValueGetTypedArrayType(context, words, exception) != kJSTypedArrayTypeFloat64Array)
    return false;
  const auto array = JSValueToObject(context, words, exception);
  const auto length = JSObjectGetTypedArrayLength(context, array, exception);
  const auto* encoded = float64Bytes(context, array, exception);
  return encoded && length >= peach_kernel_ir::kHeaderWords &&
      peach_kernel_ir::read(encoded, length, kernel, int(inputs)) == length;
}
inline JSClassRef kernelBuilderClass() {
  static const JSClassRef klass = [] {
    JSClassDefinition def = kJSClassDefinitionEmpty;
    def.className = "PeachKernelBuilder";
    def.finalize = [](JSObjectRef self) {
      delete static_cast<peach::kernels::Builder*>(JSObjectGetPrivate(self));
    };
    return JSClassCreate(&def);
  }();
  return klass;
}
inline JSClassRef motionSourceClass() {
  static const JSClassRef klass = [] {
    JSClassDefinition def = kJSClassDefinitionEmpty;
    def.className = "PeachMotionSource";
    def.finalize = [](JSObjectRef self) {
      delete static_cast<peach::motion_source::Source*>(JSObjectGetPrivate(self));
    };
    return JSClassCreate(&def);
  }();
  return klass;
}
inline JSValueRef sampleKernel(JSContextRef context, const JSValueRef args[], JSValueRef* exception) {
  if (JSValueGetTypedArrayType(context, args[2], exception) == kJSTypedArrayTypeFloat64Array) {
    const auto inputs = JSValueToObject(context, args[2], exception);
    const auto count = JSObjectGetTypedArrayLength(context, inputs, exception);
    peach_kernel_ir::Kernel kernel;
    if (readKernel(context, args[1], count, kernel, exception)) {
      const auto* samples = float64Bytes(context, inputs, exception);
      if (!*exception && (samples || !count)) {
        peach_kernel_ir::run(kernel, samples);
        return numbers(context, kernel.values, exception);
      }
    }
  }
  if (!*exception) *exception = fail(context, "invalid kernel sample");
  return JSValueMakeUndefined(context);
}
inline JSValueRef springLeaf(JSContextRef context, const JSValueRef args[], JSValueRef* exception) {
  const bool durationMissing = JSValueIsUndefined(context, args[5]);
  if (!JSValueIsNumber(context, args[1]) || !JSValueIsNumber(context, args[2]) ||
      !JSValueIsNumber(context, args[4]) || (!durationMissing && !JSValueIsNumber(context, args[5])))
    return JSValueMakeNull(context);
  peach_worklet_jsc::Host host(context, exception);
  const auto config = host.hold(args[3]);
  const auto profile = config["uikit"];
  const auto field = [&](const char* key) { return host.number(config[key]); };
  double epsilon = field("uikitRestEpsilon"), response = NAN, ratio = NAN;
  if (!host.isUndefined(profile) && !host.isNull(profile)) {
    response = host.number(profile[0]);
    ratio = host.number(profile[1]);
    const auto pixels = profile[2], span = profile[3];
    if (std::isnan(epsilon) && !host.isUndefined(pixels) && !host.isNull(pixels)) {
      const double scale = peach_core_scene::sceneDevice().scale;
      epsilon = host.number(pixels) / (std::isfinite(scale) && scale > 0 ? scale : 1) /
          (host.isUndefined(span) || host.isNull(span) ? 1 : host.number(span));
    }
  }
  const auto spring = peach_spring::resolve({
    field("stiffness"), field("damping"), field("mass"), field("bounciness"),
    field("speed"), field("tension"), field("friction"), field("velocity"),
    field("overshootClamping"), field("restDisplacementThreshold"), field("restSpeedThreshold"),
    field("restVelocityThreshold"), epsilon, field("animationKitScalarEpsilon"), response, ratio,
  });
  const double from = host.number(host.hold(args[1])), to = host.number(host.hold(args[2])),
      anchor = host.number(host.hold(args[4])), fixed = host.number(host.hold(args[5]));
  if (*exception || (std::isnan(fixed) && !durationMissing))
    return JSValueMakeNull(context);
  const double rest = peach_spring::graphDuration(spring, from, to, anchor, 0, fixed);
  if (std::isnan(rest)) return JSValueMakeNull(context);
  const std::array<double, peach_motion::kLeafParams> leaf{
    anchor, from, to, spring.stiffness, spring.damping, spring.mass, spring.initialVelocity, rest, 0,
  };
  return numbers(context, leaf, exception);
}
template<class Host>
inline JSValueRef call(JSContextRef context, JSObjectRef function, JSObjectRef,
    size_t count, const JSValueRef args[], JSValueRef* exception) {
  peach::JscApiLock lock(context);
  auto* bridge = static_cast<Bridge*>(JSObjectGetPrivate(function));
  auto* core = bridge ? (bridge->liveCore ? *bridge->liveCore : bridge->core) : nullptr;
  if (!core) { *exception = fail(context, "the value host has closed"); return JSValueMakeUndefined(context); }
  const auto op = count ? string(context, args[0]) : "";
  if (op == "resolveMotion" && count == 4) {
    Host host(context, exception);
    return peach::motion_source::resolve(host, host.hold(args[1]),
        host.number(host.hold(args[2])), host.number(host.hold(args[3]))).ref;
  }
  if (op == "interpolateMotion" && count == 4) {
    Host host(context, exception);
    return peach::motion_source::interpolation(host, host.hold(args[1]), host.hold(args[2]), host.hold(args[3])).ref;
  }
  if (op == "prepareMotion" && count == 3) {
    Host host(context, exception);
    auto source = std::make_unique<peach::motion_source::Source>();
    const auto inputCount = peach::motion_source::scalar(host, host.hold(args[2]));
    if (!peach::motion_source::prepare(host, host.hold(args[1]), inputCount, *source))
      return host.error("invalid kernel source").ref;
    return JSObjectMake(context, motionSourceClass(), source.release());
  }
  if ((op == "sampleMotion" || op == "motionRecord") && count == 4) {
    Host host(context, exception);
    if (!JSValueIsObjectOfClass(context, args[1], motionSourceClass()))
      return host.error("invalid kernel source").ref;
    auto* source = static_cast<peach::motion_source::Source*>(
        JSObjectGetPrivate(JSValueToObject(context, args[1], exception)));
    const double clock = JSValueToNumber(context, args[3], exception);
    if (*exception) return host.undefined().ref;
    if (op == "sampleMotion")
      return peach::motion_source::sample(host, *source, {&host, args[2]}, clock).ref;
    if (JSValueGetTypedArrayType(context, args[2], exception) != kJSTypedArrayTypeUint8Array)
      return host.error("invalid kernel inputs").ref;
    const auto array = JSValueToObject(context, args[2], exception);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, exception);
    if (length > 8192 || length != source->inputCount * sizeof(uint64_t))
      return host.error("invalid kernel inputs").ref;
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
    const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
    if (*exception || (length && !bytes)) return host.error("invalid kernel inputs").ref;
    const auto record = peach::motion_source::record(*source, clock, {length ? bytes + offset : nullptr, length});
    return byteArray(context, record, exception);
  }
  if (op == "kernelBuilder" && count == 1)
    return JSObjectMake(context, kernelBuilderClass(), new peach::kernels::Builder());
  if (op == "kernelIntern" && count == 5 && JSValueIsObjectOfClass(context, args[1], kernelBuilderClass()) &&
      JSValueGetTypedArrayType(context, args[4], exception) == kJSTypedArrayTypeFloat64Array) {
    auto* builder = static_cast<peach::kernels::Builder*>(JSObjectGetPrivate(JSValueToObject(context, args[1], exception)));
    const bool table = JSValueToBoolean(context, args[2]);
    const double offset = JSValueToNumber(context, args[3], exception);
    if (!(offset >= 0 && offset <= UINT32_MAX && offset == std::floor(offset))) return JSValueMakeUndefined(context);
    const auto array = JSValueToObject(context, args[4], exception);
    const auto length = JSObjectGetTypedArrayLength(context, array, exception);
    const auto* bytes = float64Bytes(context, array, exception);
    if (*exception || (length && !bytes)) return JSValueMakeUndefined(context);
    return JSValueMakeNumber(context, builder->intern(table, uint32_t(offset), {bytes, length}));
  }
  if (op == "validKernel" && count == 4) {
    Host host(context, exception);
    peach_kernel_ir::Kernel kernel;
    return JSValueMakeBoolean(context, peach::kernels::read(host, host.hold(args[1]), kernel,
        JSValueToBoolean(context, args[3])) && peach::kernels::valid(kernel, JSValueToNumber(context, args[2], exception)));
  }
  if ((op == "domSvgContent" && count == 2) || (op == "svgContent" && count == 3)) {
    Host host(context, exception);
    std::vector<double> words;
    std::string error;
    host.shapeText = bridge->shapeText;
    const bool encoded = op == "domSvgContent"
        ? peach_vector::svg::encodeSource(host, host.hold(args[1]), bridge->paths, words, error)
        : peach_vector::svg::PropRenderer(host, bridge->paths, words, error)
              .render(host.hold(args[1]), host.hold(args[2]));
    if (!encoded)
      return host.failed() ? JSValueMakeUndefined(context) : text(context, error);
    return byteArray(context, {reinterpret_cast<const uint8_t*>(words.data()), words.size() * sizeof(double)}, exception);
  }
  if (op == "svgGeometry" && count >= 3 && count <= 9) {
    Host host(context, exception);
    std::array<ValueHost::Value, 7> values;
    for (size_t i = 2; i < count; ++i) values[i - 2] = host.hold(args[i]);
    return peach_vector::svg::guestGeometry(host, string(context, args[1]),
        std::span(values).first(count - 2)).ref;
  }
  if ((op == "validVector" || op == "packVector") && count == 2 &&
      JSValueGetTypedArrayType(context, args[1], exception) == kJSTypedArrayTypeUint8Array) {
    const auto array = JSValueToObject(context, args[1], exception);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, exception);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
    const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
    std::span<const uint8_t> data(length ? bytes + offset : nullptr, length);
    if (op == "validVector") return JSValueMakeBoolean(context, peach_vector::valid(data.data(), data.size()));
    return numbers(context, peach_vector::packBytes(data), exception);
  }
  if (op == "svgPathCommands" && count == 2) {
    const auto words = bridge->paths.get(string(context, args[1]));
    return words ? numbers(context, *words, exception) : JSValueMakeNull(context);
  }
  if constexpr (std::is_same_v<Host, LegacyValueHost>) {
    if (op == "lowerWorkletKernel" && count == 4)
      return peach_worklet_jsc::lower(context, args, exception);
  }
  if (op == "sampleKernel" && count == 3) return sampleKernel(context, args, exception);
  if (op == "validKernel" && count == 3) {
    const double inputs = JSValueToNumber(context, args[2], exception);
    peach_kernel_ir::Kernel kernel;
    return JSValueMakeBoolean(context, inputs >= 0 &&
        inputs <= std::numeric_limits<int>::max() && inputs == std::floor(inputs) &&
        readKernel(context, args[1], size_t(inputs), kernel, exception));
  }
  if (op == "springLeaf" && count == 6) return springLeaf(context, args, exception);
  const auto id = [&](size_t index) -> uint64_t {
    const auto source = JSValueToStringCopy(context, args[index], exception);
    if (!source) return 0;
    char digits[21];
    const auto length = JSStringGetLength(source);
    const auto size = JSStringGetUTF8CString(source, digits, sizeof digits);
    JSStringRelease(source);
    if (!length || size != length + 1) return 0;
    uint64_t result = 0;
    const auto end = digits + length;
    const auto parsed = std::from_chars(digits, end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end ? result : 0;
  };
  const auto number = [&](size_t index) { return index < count ? JSValueToNumber(context, args[index], exception) : 0; };
  peach_status status = PEACH_E_INVALID;
  peach_value output = 0;
  if ((op == "create" || op == "write") && count == 2 && JSValueIsObject(context, args[1])) {
    const auto array = JSValueToObject(context, args[1], exception);
    const auto type = JSValueGetTypedArrayType(context, array, exception);
    if (type != kJSTypedArrayTypeUint8Array) { *exception = fail(context, "value writes require Uint8Array"); return JSValueMakeUndefined(context); }
    const auto length = JSObjectGetTypedArrayByteLength(context, array, exception);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
    const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception)) + offset;
    if (op == "write") status = peach_value_write(core, bytes, length);
    else if (length >= 48) {
      uint32_t kind, size;
      std::memcpy(&kind, bytes + 8, 4); std::memcpy(&size, bytes + 12, 4);
      if (size <= length - 48) {
        peach_value_data data{}; data.kind = static_cast<peach_value_kind>(kind);
        std::memcpy(data.number, bytes + 16, 32); data.bytes = bytes + 48; data.length = size;
        status = peach_value_create(core, &data, &output);
      }
    }
  } else if (op == "source" && count == 3 && JSValueGetTypedArrayType(context, args[2], exception) == kJSTypedArrayTypeUint8Array) {
    const auto target = id(1);
    const auto array = JSValueToObject(context, args[2], exception);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, exception);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
    const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
    status = peach_value_source_record(core, target, length ? bytes + offset : nullptr, length);
  } else if (op == "inputs" && count == 3 && JSValueGetTypedArrayType(context, args[2], exception) == kJSTypedArrayTypeUint8Array) {
    const auto array = JSValueToObject(context, args[2], exception);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, exception);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
    std::vector<peach_value> inputs(length / 8);
    if (length % 8 == 0) {
      if (length) std::memcpy(inputs.data(), static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception)) + offset, length);
      status = peach_value_inputs(core, id(1), inputs.data(), inputs.size());
    }
  } else if (op == "gesture" && count == 4 &&
             JSValueGetTypedArrayType(context, args[2], exception) == kJSTypedArrayTypeUint8Array) {
    const auto handle = id(1);
    const auto updates = JSValueToBoolean(context, args[3]);
    const auto array = JSValueToObject(context, args[2], exception);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, exception);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
    peach_gesture_values values{};
    if (length == sizeof values) {
      std::memcpy(&values, static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception)) + offset, length);
      status = peach_value_bind_gesture(core, handle, &values, updates);
    }
  } else if (op == "gesturePointers" && count == 3) {
    status = peach_core_observe_gesture_pointers(core, id(1), uint32_t(number(2)));
  } else if (op == "scroll" && count == 4) {
    status = peach_value_bind_scroll(core, id(1), id(2), uint32_t(number(3)));
  } else if (op == "get" && count == 2) {
    peach_value_data data{}; status = peach_value_get(core, id(1), &data);
    if (status == PEACH_OK) {
      const size_t size = 48 + ((data.length + 7) / 8) * 8;
      auto* bytes = static_cast<uint8_t*>(std::calloc(size, 1));
      if (!bytes) status = PEACH_E_NO_MEMORY;
      else {
        const uint32_t kind = data.kind, length = uint32_t(data.length);
        std::memcpy(bytes + 8, &kind, 4); std::memcpy(bytes + 12, &length, 4);
        std::memcpy(bytes + 16, data.number, 32);
        if (data.length) std::memcpy(bytes + 48, data.bytes, data.length);
        return JSObjectMakeArrayBufferWithBytesNoCopy(context, bytes, size, [](void* data, void*) { std::free(data); }, nullptr, exception);
      }
    }
  } else if (op == "platform" && count == 2) status = peach_value_platform(core, static_cast<peach_platform_value>(number(1)), &output);
  else if (op == "release" && count == 2) status = peach_value_release(core, id(1));
  else if (op == "text" && count == 3) status = peach_value_bind_text(core, id(1), id(2));
  else if (op == "style" && count == 5) status = peach_value_bind_style(core, id(1), uint32_t(number(3)), uint32_t(number(4)), id(2));
  else if (op == "unbind" && count == 3) status = peach_value_unbind(core, id(1), uint32_t(number(2)));
  else if (op == "flush" && count == 1) status = peach_value_flush(core);
  else if (op == "batchBegin" && count == 1) status = peach_value_batch_begin(core);
  else if (op == "batchEnd" && count == 1) status = peach_value_batch_end(core);
  else if (op == "observe" && count == 3) {
    if constexpr (std::is_same_v<Host, LegacyValueHost>) {
      status = peach_value_observe(core, id(1), uint32_t(number(2)));
      if (status == PEACH_OK) return JSValueMakeBoolean(context, true);
    } else {
      return JSValueMakeBoolean(context, false);
    }
  } else if constexpr (std::is_same_v<Host, LegacyValueHost>) {
    if (op == "takeChanged" && count == 1) return JSValueMakeBoolean(context, peach_value_take_changed(core, 1) != 0);
  }
  if (status != PEACH_OK) {
    char error[256]{};
    peach_core_last_error(core, error, sizeof error);
    *exception = fail(context, "core value " + op + ": " + (*error ? std::string(error) : "status " + std::to_string(status)));
  }
  return output ? text(context, std::to_string(output)) : JSValueMakeUndefined(context);
}
template<class Host>
inline void install(JSContextRef context, Bridge* bridge) {
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.callAsFunction = call<Host>;
  definition.finalize = [](JSObjectRef function) { delete static_cast<Bridge*>(JSObjectGetPrivate(function)); };
  const auto klass = JSClassCreate(&definition);
  const auto function = JSObjectMake(context, klass, bridge); JSClassRelease(klass);
  const auto key = JSStringCreateWithUTF8CString("__peachValue");
  JSObjectSetProperty(context, JSContextGetGlobalObject(context), key, function, kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
}
}

inline void peachInstallValues(JSContextRef context, peach_core* core, peach_vector::ShapeVectorText shapeText = nullptr) {
  using namespace peach_values_jsc;
  install<LegacyValueHost>(context, new Bridge{core, shapeText});
}

inline void peachCloseValues(JSContextRef context) {
  if (!context) return;
  const auto key = JSStringCreateWithUTF8CString("__peachValue");
  const auto value = JSObjectGetProperty(context, JSContextGetGlobalObject(context), key, nullptr);
  JSStringRelease(key);
  if (!JSValueIsObject(context, value)) return;
  auto* bridge = static_cast<peach_values_jsc::Bridge*>(JSObjectGetPrivate(JSValueToObject(context, value, nullptr)));
  if (bridge) bridge->core = nullptr;
}
