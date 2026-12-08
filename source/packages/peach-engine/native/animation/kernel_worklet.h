#pragma once
#include "kernel.h"
#include <optional>
#include <string>

namespace peach_kernel_worklet {
using namespace peach_kernel_ir;
template<class Host>
std::optional<int> side(Host& host, const typename Host::Value& value, const typename Host::Value& closure) {
  const auto named = host.isNull(value) ? host.value("extend") : host.isString(value)
      ? value : host.call(closure, "member", value[1], value[2]);
  if (named == host.value("extend")) return 0;
  if (named == host.value("clamp")) return 1;
  if (named == host.value("identity")) return 2;
  return std::nullopt;
}

template<class Host>
typename Host::Value lower(Host& host, const typename Host::Value& recipe, const typename Host::Value& closure, const typename Host::Value& builder) {
  const auto steps = recipe["steps"];
  auto at = host.array();
  auto instruction = [&](int op, std::optional<typename Host::Value> a = {}, std::optional<typename Host::Value> b = {}, std::optional<typename Host::Value> c = {}, double imm = 0) {
    return host.call(builder, "instruction", host.value(op), a.value_or(host.value(0.0)), b.value_or(host.value(0.0)), c.value_or(host.value(0.0)), host.value(imm));
  };
  auto constant = [&](double value) { return instruction(kConst, host.value(0.0), host.value(0.0), host.value(0.0), value); };
  auto held = [&](const typename Host::Value& index) -> std::optional<double> {
    const auto value = builder["code"][index];
    if (host.isUndefined(value) || host.number(value[0]) != kConst) return std::nullopt;
    return host.number(value[4]);
  };
  for (unsigned i = 0; i < host.number(steps["length"]); ++i) {
    const auto step = steps[i];
    const auto kind = host.string(step[0]);
    auto index = host.undefined();
    if (kind == "number") index = constant(host.number(step[1]));
    else if (kind == "closure") {
      const auto value = host.call(closure, "number", step[1]);
      if (!host.isUndefined(value)) index = constant(host.number(value));
    } else if (kind == "shared") index = host.call(closure, "shared", step[1]);
    else if (kind == "event") {
      if (!host.isUndefined(closure["event"])) index = host.call(closure, "event", step[1]);
    } else if (kind == "op") {
      const auto name = host.string(step[1]);
      const auto a = at[step[2]], b = host.isUndefined(step[3]) ? host.value(0.0) : at[step[3]];
      const auto av = held(a), bv = held(b);
      std::optional<double> folded;
      if (av) {
        if (name == "neg") folded = -*av;
        else if (bv) {
          if (name == "add") folded = *av + *bv;
          else if (name == "sub") folded = *av - *bv;
          else if (name == "mul") folded = *av * *bv;
          else if (name == "quotient") folded = *av / *bv;
        }
      }
      if (folded) index = constant(*folded);
      else {
        static const char* names[] = {"add", "sub", "mul", "quotient", "neg", "min", "max", "gt", "gte", "select", "abs", "sqrt", "exp", "sin", "cos", "pow"};
        static constexpr int ops[] = {kAdd, kSub, kMul, kQuotient, kNeg, kMin, kMax, kGt, kGte, kSelect, kAbs, kSqrt, kExp, kSin, kCos, kPow};
        for (unsigned op = 0; op < sizeof(ops) / sizeof(ops[0]); ++op)
          if (name == names[op]) {
            index = instruction(ops[op], a, b, host.isUndefined(step[4]) ? host.value(0.0) : at[step[4]]);
            break;
          }
      }
    } else if (kind == "interpolate") {
      const auto left = side(host, step[5][0], closure), right = side(host, step[5][1], closure);
      const auto inputs = step[3], outputs = step[4];
      auto table = host.array();
      bool constants = true;
      for (const auto& range : {inputs, outputs})
        for (unsigned j = 0; j < host.number(range["length"]); ++j) {
          const auto value = held(at[range[j]]);
          if (!value) constants = false;
          else host.call(table, "push", *value);
        }
      if (host.call(closure, "fn", step[1]) == host.value("interpolate") && left && right && constants)
        index = instruction(kReanimatedInterpolate, at[step[2]], host.call(builder, "table", table), inputs["length"], *left * 4 + *right);
    } else if (kind == "clamp") {
      if (host.call(closure, "fn", step[1]) == host.value("clamp"))
        index = instruction(kMin, instruction(kMax, at[step[2]], at[step[3]]), at[step[4]]);
    }
    if (host.isUndefined(index)) return host.undefined();
    host.call(at, "push", index);
  }
  return at;
}
}
