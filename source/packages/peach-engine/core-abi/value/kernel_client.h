#pragma once

#include "../../native/animation/kernel.h"
#include <array>
#include <cmath>

namespace peach::kernels {
template<class Host>
bool read(Host& host, typename Host::Value object, peach_kernel_ir::Kernel& out, bool rejectNaN) {
  if (host.isNull(object) || host.isUndefined(object)) return false;
  const auto code = object["code"], pool = object["pool"];
  if (!host.isArray(code) || !host.isArray(pool)) return false;
  const auto instructions = host.arrayLength(code), constants = host.arrayLength(pool);
  out.code.reserve(out.code.size() + instructions);
  out.pool.reserve(out.pool.size() + constants);
  for (uint32_t i = 0; i < instructions; ++i) {
    const auto row = code[i];
    if (!host.isArray(row) || host.arrayLength(row) != 5) return false;
    std::array<int32_t, 4> operands{};
    for (unsigned k = 0; k < 4; ++k) {
      const auto v = row[k];
      if (!host.isNumber(v)) return false;
      const double n = host.number(v);
      if (!(n >= INT32_MIN && n <= INT32_MAX && n == std::floor(n))) return false;
      operands[k] = int32_t(n);
    }
    const auto imm = row[4];
    if (!host.isNumber(imm)) return false;
    const double n = host.number(imm);
    if (rejectNaN && std::isnan(n)) return false;
    out.code.push_back({operands[0], operands[1], operands[2], operands[3], n});
  }
  for (uint32_t i = 0; i < constants; ++i) {
    const auto v = pool[i];
    if (!host.isNumber(v)) return false;
    const double n = host.number(v);
    if (rejectNaN && std::isnan(n)) return false;
    out.pool.push_back(n);
  }
  return !host.failed();
}

inline bool valid(const peach_kernel_ir::Kernel& kernel, double inputs) {
  const int count = inputs >= INT32_MAX ? INT32_MAX : inputs > 0 ? int(std::ceil(inputs)) : 0;
  return peach_kernel_ir::validCode(kernel, count);
}
}
