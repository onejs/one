#pragma once

#include "kernel_client.h"
#include "../../native/animation/spring.h"
#include "../../native/core/scene_slots.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

namespace peach::motion_source {
using peach_kernel_ir::Instruction;
using peach_kernel_ir::Kernel;

struct Source {
  Kernel kernel;
  std::array<uint32_t, 4> outputs{};
  unsigned channels = 0;
  uint32_t inputCount = 0;
};

template<class Host>
double scalar(Host& host, typename Host::Value value) {
  return host.isNumber(value) ? host.number(value) : NAN;
}

template<class Host>
std::optional<std::array<double, peach_motion::kLeafParams>> springLeaf(
    Host& host, typename Host::Value start, typename Host::Value target, typename Host::Value config,
    typename Host::Value clock, typename Host::Value duration) {
  const double from = scalar(host, start), to = scalar(host, target), anchor = scalar(host, clock);
  const double fixed = scalar(host, duration);
  if (std::isnan(fixed) && !host.isUndefined(duration)) return std::nullopt;
  const auto field = [&](const char* key) { return scalar(host, config[key]); };
  const auto profile = config["uikit"];
  double epsilon = field("uikitRestEpsilon"), response = NAN, ratio = NAN;
  if (!host.isUndefined(profile) && !host.isNull(profile)) {
    response = scalar(host, profile[0]);
    ratio = scalar(host, profile[1]);
    const auto pixels = profile[2], span = profile[3];
    if (std::isnan(epsilon) && !host.isUndefined(pixels) && !host.isNull(pixels)) {
      const double scale = peach_core_scene::sceneDevice().scale;
      epsilon = scalar(host, pixels) / (std::isfinite(scale) && scale > 0 ? scale : 1) /
          (host.isUndefined(span) || host.isNull(span) ? 1 : scalar(host, span));
    }
  }
  const auto spring = peach_spring::resolve({
    field("stiffness"), field("damping"), field("mass"), field("bounciness"),
    field("speed"), field("tension"), field("friction"), field("velocity"),
    double(host.truthy(config["overshootClamping"])), field("restDisplacementThreshold"), field("restSpeedThreshold"),
    field("restVelocityThreshold"), epsilon, field("animationKitScalarEpsilon"), response, ratio,
  });
  if (host.failed()) return std::nullopt;
  const double rest = peach_spring::graphDuration(spring, from, to, anchor, 0, fixed);
  if (std::isnan(rest)) return std::nullopt;
  return std::array<double, peach_motion::kLeafParams>{
    anchor, from, to, spring.stiffness, spring.damping, spring.mass, spring.initialVelocity, rest, 0,
  };
}

template<class Host>
typename Host::Value publish(Host& host, const Kernel& kernel, uint32_t output) {
  std::vector<typename Host::Value> rows;
  for (const auto& i : kernel.code) {
    const double row[]{double(i.op), double(i.a), double(i.b), double(i.c), i.imm};
    rows.push_back(host.numbers(row));
  }
  auto ir = host.pair("code", host.list(rows), "pool", host.numbers(kernel.pool));
  return host.pair("kernel", ir, "outputs", host.value(double(output)));
}

template<class Host>
typename Host::Value resolve(Host& host, typename Host::Value source, double from, double clock) {
  auto config = source["config"];
  const double to = scalar(host, source["to"]);
  const auto field = [&](const char* key) { return scalar(host, config[key]); };
  Kernel kernel;
  int kind;
  if (host.string(source["kind"]) == "timing") {
    kind = peach_motion::kTimed;
    const double duration = field("duration");
    if (duration < 0) return host.error("timing duration must be nonnegative");
    const auto easing = config["easing"];
    kernel.pool = {clock, from, to, duration, 0, 0, 1, 1, 0};
    if (!host.isUndefined(easing) && !host.isNull(easing)) {
      if (!host.isArray(easing) || host.arrayLength(easing) != 4)
        return host.error("invalid timing easing");
      for (unsigned i = 0; i < 4; ++i) kernel.pool[4 + i] = scalar(host, easing[i]);
    }
  } else {
    kind = peach_motion::kSpring;
    peach_spring::Resolved spring;
    spring.stiffness = field("stiffness");
    spring.damping = field("damping");
    spring.mass = field("mass");
    const auto velocity = config["velocity"], rest = config["restMs"];
    spring.initialVelocity = host.isUndefined(velocity) ? 0 : scalar(host, velocity);
    const double duration = scalar(host, rest);
    if (!std::isfinite(spring.stiffness) || spring.stiffness <= 0 ||
        !std::isfinite(spring.damping) || spring.damping < 0 ||
        !std::isfinite(spring.mass) || spring.mass <= 0 ||
        !std::isfinite(spring.initialVelocity) || duration < 0)
      return host.error("invalid spring parameters");
    // rest is the point the spring can no longer move a thousandth of its travel, in any unit.
    const double omega = std::sqrt(spring.stiffness / spring.mass);
    spring.restDisplacementThreshold =
        0.001 * std::max(std::fabs(to - from), std::fabs(spring.initialVelocity) / omega);
    spring.restSpeedThreshold = spring.restDisplacementThreshold * omega;
    const double end = peach_spring::graphDuration(spring, from, to, clock, 0, duration);
    if (std::isnan(end) || (!host.isUndefined(rest) && std::isnan(duration)))
      return host.error("spring must settle within thirty seconds");
    kernel.pool = {clock, from, to, spring.stiffness, spring.damping, spring.mass,
                   spring.initialVelocity, end, 0};
  }
  kernel.code.push_back({peach_kernel_ir::kLeaf, kind, 0, 0, 0});
  auto result = publish(host, kernel, 0);
  const double duration = kernel.pool[kind == peach_motion::kTimed ? 3 : 7];
  host.set(result, "settle", host.pair("at", host.value(clock + duration), "to", host.value(to)));
  return result;
}

template<class Host>
typename Host::Value interpolation(Host& host, typename Host::Value inputs,
    typename Host::Value outputs, typename Host::Value options) {
  const auto length = host.arrayLength(inputs);
  constexpr auto rangeError = "interpolation ranges must have matching lengths and increasing inputs";
  if (length < 2 || length > INT32_MAX || host.arrayLength(outputs) != length)
    return host.error(rangeError);
  Kernel kernel;
  for (uint32_t i = 0; i < length; ++i) {
    const double n = scalar(host, inputs[i]);
    if (!std::isfinite(n) || (i && n <= kernel.pool.back())) return host.error(rangeError);
    kernel.pool.push_back(n);
  }
  for (uint32_t i = 0; i < length; ++i) kernel.pool.push_back(scalar(host, outputs[i]));
  const auto side = [&](const char* key) -> double {
    if (host.isUndefined(options)) return 0;
    const auto value = options[key];
    if (host.isUndefined(value) || host.isNull(value)) return 0;
    const auto name = host.string(value);
    return name == "extend" ? 0 : name == "clamp" ? 1 : name == "identity" ? 2 : NAN;
  };
  kernel.code = {{peach_kernel_ir::kInput, 1}, {peach_kernel_ir::kInterpolate,
      0, 0, int32_t(length), side("left") * 4 + side("right")}};
  return publish(host, kernel, 1);
}

template<class Host>
bool prepare(Host& host, typename Host::Value source, double inputCount, Source& out) {
  if (!(inputCount >= 0 && inputCount < INT32_MAX && inputCount == std::floor(inputCount))) return false;
  out.inputCount = uint32_t(inputCount);
  if (!kernels::read(host, source["kernel"], out.kernel, true) || out.kernel.code.empty() ||
      !std::all_of(out.kernel.pool.begin(), out.kernel.pool.end(), [](double n) { return std::isfinite(n); }) ||
      !std::all_of(out.kernel.code.begin(), out.kernel.code.end(), [](const auto& i) { return std::isfinite(i.imm); }))
    return false;
  const auto outputs = source["outputs"];
  const bool many = host.isArray(outputs);
  out.channels = many ? host.arrayLength(outputs) : 1;
  if (out.channels != 1 && out.channels != 4) return false;
  for (unsigned i = 0; i < out.channels; ++i) {
    const double n = scalar(host, many ? outputs[i] : outputs);
    if (!(n >= 0 && n < out.kernel.code.size() && n == std::floor(n))) return false;
    out.outputs[i] = uint32_t(n);
  }
  if (host.failed()) return false;
  return peach_kernel_ir::compile(out.kernel, int(out.inputCount + 1));
}

template<class Host>
typename Host::Value sample(Host& host, Source& source, typename Host::Value inputs, double now) {
  if (source.inputCount) {
    if (host.arrayLength(inputs) != source.inputCount) return host.error("invalid kernel inputs");
    std::vector<double> values;
    values.reserve(source.inputCount + 1);
    values.push_back(now);
    for (uint32_t i = 0; i < source.inputCount; ++i) {
      values.push_back(scalar(host, inputs[i]));
      if (host.failed()) return host.undefined();
    }
    peach_kernel_ir::run(source.kernel, values.data());
  } else {
    peach_kernel_ir::run(source.kernel, &now);
  }
  std::array<double, 4> result{};
  for (unsigned i = 0; i < source.channels; ++i) {
    result[i] = source.kernel.values[source.outputs[i]];
    if (!std::isfinite(result[i])) return host.error("nonfinite kernel source output");
  }
  return host.numbers(result);
}

inline std::vector<uint8_t> record(const Source& source, double clock, std::span<const uint8_t> ids) {
  static_assert(std::endian::native == std::endian::little);
  static_assert(sizeof(Instruction) == 24 && offsetof(Instruction, imm) == 16);
  const auto& kernel = source.kernel;
  const uint32_t counts[]{uint32_t(kernel.code.size()), uint32_t(kernel.pool.size()),
      source.channels, uint32_t(ids.size() / 8)};
  const size_t codeBytes = kernel.code.size() * sizeof(Instruction);
  const size_t poolBytes = kernel.pool.size() * sizeof(double);
  std::vector<uint8_t> bytes(40 + codeBytes + poolBytes + ids.size());
  std::memcpy(bytes.data(), &clock, 8);
  std::memcpy(bytes.data() + 8, counts, 16);
  std::memcpy(bytes.data() + 24, source.outputs.data(), 16);
  std::memcpy(bytes.data() + 40, kernel.code.data(), codeBytes);
  if (poolBytes) std::memcpy(bytes.data() + 40 + codeBytes, kernel.pool.data(), poolBytes);
  if (!ids.empty()) std::memcpy(bytes.data() + 40 + codeBytes + poolBytes, ids.data(), ids.size());
  return bytes;
}
}
