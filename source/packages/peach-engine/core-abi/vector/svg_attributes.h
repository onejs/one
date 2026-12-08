#pragma once

#include "../../native/paint/svg_geometry.h"
#include <optional>

namespace peach_vector::svg {
using namespace peach_svg::geometry;

inline bool decimal(std::string_view s) {
  size_t i = !s.empty() && (s[0] == '+' || s[0] == '-');
  const auto digits = [&] {
    const auto start = i;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
    return i != start;
  };
  const bool integral = digits();
  bool fraction = false;
  if (i < s.size() && s[i] == '.') { ++i; fraction = digits(); }
  if (!integral && !fraction) return false;
  if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    ++i;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    if (!digits()) return false;
  }
  return i == s.size();
}

inline double number(std::string_view token, bool strict) {
  if (decimal(token)) return std::strtod(std::string(token).c_str(), nullptr);
  if (strict) return NAN;
  if (token.empty()) return 0;
  if (token.size() < 3 || token[0] != '0') return NAN;
  const char prefix = char(token[1] | 0x20);
  const unsigned base = prefix == 'x' ? 16 : prefix == 'b' ? 2 : prefix == 'o' ? 8 : 0;
  double out = 0;
  for (const char c : token.substr(2)) {
    const unsigned digit = c >= '0' && c <= '9' ? c - '0' :
        (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : 16;
    if (digit >= base) return NAN;
    out = out * base + digit;
  }
  return out;
}

inline std::string_view trim(std::string_view text) {
  const auto i = text.find_first_not_of(' ');
  if (i == text.npos) return {};
  return text.substr(i, text.find_last_not_of(' ') - i + 1);
}

inline bool numberList(std::string_view text, bool strict, std::vector<double>& result) {
  text = trim(text);
  while (true) {
    const size_t end = text.find_first_of(" ,");
    const auto value = number(text.substr(0, end), strict);
    if (!std::isfinite(value)) return false;
    result.push_back(value);
    if (end == text.npos) return true;
    size_t i = end;
    bool comma = false;
    while (i < text.size() && (text[i] == ' ' || text[i] == ',')) {
      if (text[i++] == ',') {
        if (strict && comma) return false;
        comma = true;
      }
    }
    text.remove_prefix(i);
  }
}

inline std::optional<std::array<double, 4>> viewBox(const std::string& source) {
  std::vector<double> values;
  if (!numberList(spaces(source), false, values) || values.size() != 4 ||
      values[2] < 0 || values[3] < 0) return {};
  return std::array<double, 4>{values[0], values[1], values[2], values[3]};
}

inline std::optional<Matrix> transform(const std::string& source, bool strict, std::string& error) {
  const std::string text = spaces(source);
  const auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
  Matrix result = identity;
  size_t offset = 0;
  for (size_t i = 0; i < text.size();) {
    if (!letter(text[i])) { ++i; continue; }
    const size_t start = i++;
    while (i < text.size() && letter(text[i])) ++i;
    const std::string_view name(text.data() + start, i - start);
    while (i < text.size() && text[i] == ' ') ++i;
    if (i == text.size() || text[i] != '(') continue;
    const size_t end = text.find(')', i + 1);
    if (end == text.npos) break;
    if (strict) {
      const auto gap = trim(std::string_view(text).substr(offset, start - offset));
      if (!gap.empty() && !(offset && gap == ",")) return {};
    }
    std::vector<double> args;
    if (!numberList(std::string_view(text).substr(i + 1, end - i - 1), strict, args)) {
      error = "invalid vector transform";
      return {};
    }
    const auto count = args.size();
    const double x = args.front(), y = count > 1 ? args[1] : 0;
    Matrix op = identity;
    if (name == "matrix") {
      if (count != 6) { error = "invalid affine matrix"; return {}; }
      std::copy(args.begin(), args.end(), op.begin());
    } else if (name == "translate") {
      if (strict && count > 2) return {};
      op[4] = x;
      op[5] = y;
    } else if (name == "scale") {
      if (strict && count > 2) return {};
      op[0] = x;
      op[3] = count > 1 ? y : x;
    } else if (name == "rotate") {
      if (strict && count != 1 && count != 3) return {};
      const double angle = x * M_PI / 180, z = count > 2 ? args[2] : 0;
      const double c = std::cos(angle), s = std::sin(angle);
      op = {c, s, -s, c, y - c*y + s*z, z - s*y - c*z};
    } else if (name == "skewX" || name == "skewY") {
      if (strict && count != 1) return {};
      op[name == "skewX" ? 2 : 1] = std::tan(x * M_PI / 180);
    } else {
      error = "unsupported vector transform " + std::string(name);
      return {};
    }
    result = multiply(result, op);
    i = offset = end + 1;
  }
  if (strict && (!trim(std::string_view(text).substr(offset)).empty() ||
      !std::all_of(result.begin(), result.end(), [](double n) { return std::isfinite(n); }))) return {};
  return result;
}
}
