#pragma once

#include "../../native/animation/kernel.h"
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <span>
#include <unordered_map>
#include <vector>

namespace peach::kernels {
class Builder {
  using Key = std::vector<uint64_t>;
  struct Hash {
    size_t operator()(const Key& words) const {
      uint64_t hash = 14695981039346656037ull;
      for (const auto word : words) hash = (hash ^ word) * 1099511628211ull;
      return size_t(hash);
    }
  };
  std::array<std::unordered_map<Key, uint32_t, Hash>, 2> entries;
public:
  uint32_t intern(bool table, uint32_t offset, std::span<const double> values) {
    Key key;
    key.reserve(values.size());
    for (size_t i = 0; i < values.size(); ++i) {
      // JS's integer operands equate signed zeros. Constants and pool words preserve them.
      double value = values[i];
      if (!table && i < 4 && value == 0) value = 0;
      if (std::isnan(value)) value = std::numeric_limits<double>::quiet_NaN();
      key.push_back(std::bit_cast<uint64_t>(value));
    }
    return entries[table].try_emplace(std::move(key), offset).first->second;
  }
};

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
