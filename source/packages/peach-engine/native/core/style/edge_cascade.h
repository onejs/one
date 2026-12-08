#pragma once

namespace peach_style_store {
inline void resolveEdges(const double* values, bool rtl, double* out) {
  const unsigned defined = static_cast<unsigned>(values[9]);
  const unsigned numeric = static_cast<unsigned>(values[10]);
  const auto number = [&](int index, double otherwise) {
    return numeric & (1u << index) ? values[index] : otherwise;
  };
  const double all = number(0, 0);
  const double horizontal = number(1, all), vertical = number(2, all);
  const int left = rtl ? 4 : 3, right = rtl ? 3 : 4;
  out[0] = number(defined & (1u << left) ? left : 5, horizontal);
  out[1] = number(6, vertical);
  out[2] = number(defined & (1u << right) ? right : 7, horizontal);
  out[3] = number(8, vertical);
}
}
