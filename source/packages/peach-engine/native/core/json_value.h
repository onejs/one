#pragma once
#include "services/service_value.h"
#include "utf.h"
#include "../animation/value.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <string_view>
#include <vector>
#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif

namespace peach::json {
using services::Value;

inline void appendString(std::string& out, const std::string& value) {
  constexpr char hex[] = "0123456789abcdef";
  out += '"';
  size_t start = 0;
  size_t i = 0;
#ifdef __wasm_simd128__
  // a signed comparison keeps non-ascii, including surrogate sequences, on the scalar path.
  while (value.size() - i >= 16) {
    const auto c = wasm_v128_load(value.data() + i);
    const auto punctuation = wasm_v128_or(wasm_i8x16_eq(c, wasm_i8x16_splat('"')),
                                          wasm_i8x16_eq(c, wasm_i8x16_splat('\\')));
    if (wasm_v128_any_true(wasm_v128_or(punctuation, wasm_i8x16_lt(c, wasm_i8x16_splat(32))))) break;
    i += 16;
  }
#endif
  for (; i < value.size(); ++i) {
    const unsigned char c = value[i];
    const bool surrogate = c == 0xed && i + 2 < value.size() &&
        (uint8_t(value[i + 1]) & 0xe0) == 0xa0 && (uint8_t(value[i + 2]) & 0xc0) == 0x80;
    if (c >= 32 && c != '"' && c != '\\' && !surrogate) continue;
    out.append(value, start, i - start);
    start = i + 1;
    switch (c) {
      case '"':
        out += "\\\"";
        continue;
      case '\\':
        out += "\\\\";
        continue;
      case '\b':
        out += "\\b";
        continue;
      case '\f':
        out += "\\f";
        continue;
      case '\n':
        out += "\\n";
        continue;
      case '\r':
        out += "\\r";
        continue;
      case '\t':
        out += "\\t";
        continue;
    }
    uint16_t unit = c;
    if (surrogate) {
      unit = 0xd000 | ((uint8_t(value[i + 1]) & 63) << 6) | (uint8_t(value[i + 2]) & 63);
      i += 2;
      start += 2;
    }
    out += "\\u";
    for (int shift : {12, 8, 4, 0}) out += hex[(unit >> shift) & 15];
  }
  out.append(value, start);
  out += '"';
}

// swift dictionaries can enumerate identical fields in different orders.
inline std::vector<size_t> sortedKeyIndices(const Value& value) {
  std::vector<size_t> order(value.keys.size());
  std::iota(order.begin(), order.end(), size_t{0});
  std::ranges::sort(order, {}, [&](size_t i) { return std::string_view(value.keys[i]); });
  return order;
}

inline void append(std::string& out, const Value& value, bool sorted = false) {
  switch (value.kind) {
    case PEACH_SERVICE_BOOLEAN:
      out += value.truthy() ? "true" : "false";
      return;
    case PEACH_SERVICE_NUMBER:
      out += std::isfinite(value.number) ? peach_animation::numericText(value.number) : "null";
      return;
    case PEACH_SERVICE_TEXT:
      appendString(out, value.text);
      return;
    case PEACH_SERVICE_ARRAY:
      out += '[';
      for (size_t i = 0; i < value.items.size(); ++i) {
        if (i) out += ',';
        append(out, value.items[i], sorted);
      }
      out += ']';
      return;
    case PEACH_SERVICE_OBJECT: {
      out += '{';
      bool first = true;
      const auto order = sorted ? sortedKeyIndices(value) : std::vector<size_t>{};
      for (size_t at = 0; at < value.keys.size(); ++at) {
        const size_t i = sorted ? order[at] : at;
        const auto& field = value.items[i];
        if (!field.defined() || field.kind == PEACH_SERVICE_RESOURCE) continue;
        if (!first) out += ',';
        first = false;
        appendString(out, value.keys[i]);
        out += ':';
        append(out, field, sorted);
      }
      out += '}';
      return;
    }
    default:
      out += "null";
  }
}

class Reader {
  std::string_view input;
  size_t at = 0;
  void space() {
    const char* data = input.data();
    const size_t size = input.size();
    while (at < size && static_cast<unsigned char>(data[at]) <= ' ' &&
           (data[at] == ' ' || data[at] == '\r' || data[at] == '\t' || data[at] == '\n'))
      ++at;
  }
  bool take(char c) {
    if (at == input.size() || input[at] != c) return false;
    ++at;
    return true;
  }
  bool unit(char16_t& value) {
    if (input.size() - at < 4) return false;
    unsigned v = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = input[at++];
      if (c >= '0' && c <= '9')
        v = v * 16 + c - '0';
      else if (c >= 'A' && c <= 'F')
        v = v * 16 + c - 'A' + 10;
      else if (c >= 'a' && c <= 'f')
        v = v * 16 + c - 'a' + 10;
      else
        return false;
    }
    value = char16_t(v);
    return true;
  }
  bool string(std::string& out) {
    if (!take('"')) return false;
    const char* data = input.data();
    const size_t size = input.size();
    const auto first = at;
    while (at < size && static_cast<unsigned char>(data[at]) >= 32 &&
           data[at] != '"' && data[at] != '\\') ++at;
    if (at < size && data[at] == '"') {
      out.assign(data + first, at - first);
      ++at;
      return true;
    }
    out.assign(data + first, at - first);
    while (at < input.size()) {
      if (at != first) {
        const auto start = at;
        while (at < input.size() && static_cast<unsigned char>(input[at]) >= 32 &&
               input[at] != '"' && input[at] != '\\') ++at;
        out.append(input.data() + start, at - start);
        if (take('"')) return true;
      }
      if (!take('\\') || at == input.size()) return false;
      switch (input[at++]) {
        case '"':
          out += '"';
          break;
        case '/':
          out += '/';
          break;
        case '\\':
          out += '\\';
          break;
        case 'b':
          out += '\b';
          break;
        case 'f':
          out += '\f';
          break;
        case 'n':
          out += '\n';
          break;
        case 'r':
          out += '\r';
          break;
        case 't':
          out += '\t';
          break;
        case 'u': {
          char16_t pair[2];
          if (!unit(pair[0])) return false;
          size_t n = 1;
          if (pair[0] >= 0xd800 && pair[0] <= 0xdbff && input.substr(at, 2) == "\\u") {
            const size_t previous = at;
            at += 2;
            if (!unit(pair[1])) return false;
            if (pair[1] >= 0xdc00 && pair[1] <= 0xdfff)
              n = 2;
            else
              at = previous;
          }
          out += utf8({pair, n});
          break;
        }
        default:
          return false;
      }
    }
    return false;
  }
  bool digits() {
    const auto start = at;
    while (at < input.size() && input[at] >= '0' && input[at] <= '9') ++at;
    return start != at;
  }
  bool atom(Value& out) {
    if (at == input.size()) return false;
    switch (input[at]) {
      case '"':
        out.kind = PEACH_SERVICE_TEXT;
        return string(out.text);
      case 't':
        if (input.size() - at < 4 || std::memcmp(input.data() + at, "true", 4) != 0) return false;
        at += 4;
        out.kind = PEACH_SERVICE_BOOLEAN;
        out.number = 1;
        return true;
      case 'f':
        if (input.size() - at < 5 || std::memcmp(input.data() + at, "false", 5) != 0) return false;
        at += 5;
        out.kind = PEACH_SERVICE_BOOLEAN;
        out.number = 0;
        return true;
      case 'n':
        if (input.size() - at < 4 || std::memcmp(input.data() + at, "null", 4) != 0) return false;
        at += 4;
        out.kind = PEACH_SERVICE_NULL;
        return true;
      default:
        break;
    }
    const auto start = at;
    const bool neg = take('-');
    uint64_t intVal = 0;
    size_t intDigits = 0;
    if (take('0')) {
      intDigits = 1;
    } else {
      const auto dStart = at;
      while (at < input.size() && input[at] >= '0' && input[at] <= '9') {
        if (intDigits < 15) intVal = intVal * 10 + static_cast<uint64_t>(input[at] - '0');
        ++intDigits;
        ++at;
      }
      if (at == dStart) return false;
    }
    bool isFloat = false;
    if (take('.')) {
      isFloat = true;
      if (!digits()) return false;
    }
    if (take('e') || take('E')) {
      isFloat = true;
      if (!take('+')) take('-');
      if (!digits()) return false;
    }
    out.kind = PEACH_SERVICE_NUMBER;
    if (!isFloat && intDigits <= 15) {
      out.number = neg ? (intVal == 0 ? -0.0 : -static_cast<double>(intVal)) : static_cast<double>(intVal);
      return true;
    }
    const size_t len = at - start;
    if (len < 64) {
      char buf[64];
      std::memcpy(buf, input.data() + start, len);
      buf[len] = '\0';
      out.number = std::strtod(buf, nullptr);
      return true;
    }
    const std::string token(input.substr(start, len));
    out.number = std::strtod(token.c_str(), nullptr);
    return true;
  }

 public:
  explicit Reader(std::string_view input) : input(input) {}
  Value read() {
    struct Frame {
      Value value;
      std::string key;
    };
    std::vector<Frame> stack;
    stack.reserve(16);
    Value parsed;
    bool more = true;
    while (true) {
      space();
      if (more && !stack.empty() && stack.back().value.kind == PEACH_SERVICE_OBJECT) {
        auto& key = stack.back().key;
        key.clear();
        if (!string(key)) return {};
        space();
        if (!take(':')) return {};
        space();
      }
      if (more) {
        if (at == input.size()) return {};
        const char ch = input[at];
        const bool object = ch == '{';
        if (object || ch == '[') {
          ++at;
          Value container(object ? PEACH_SERVICE_OBJECT : PEACH_SERVICE_ARRAY);
          space();
          if (!take(object ? '}' : ']')) {
            if (object) {
              container.keys.reserve(4);
              container.items.reserve(4);
            } else {
              container.items.reserve(4);
            }
            stack.push_back({std::move(container), {}});
            continue;
          }
          parsed = std::move(container);
        } else if (!stack.empty()) {
          auto& frame = stack.back();
          const bool inObj = frame.value.kind == PEACH_SERVICE_OBJECT;
          Value* target;
          if (inObj) {
            auto& keys = frame.value.keys;
            auto found = std::find(keys.begin(), keys.end(), frame.key);
            if (found == keys.end()) {
              keys.push_back(std::move(frame.key));
              target = &frame.value.items.emplace_back();
            } else {
              target = &frame.value.items[found - keys.begin()];
              *target = Value();
            }
          } else {
            target = &frame.value.items.emplace_back();
          }
          if (!atom(*target)) return {};
          space();
          more = take(',');
          if (more) continue;
          if (!take(inObj ? '}' : ']')) return {};
          parsed = std::move(frame.value);
          stack.pop_back();
          continue;
        } else {
          Value root;
          if (!atom(root)) return {};
          space();
          return at == input.size() ? std::move(root) : Value();
        }
      }
      if (stack.empty()) {
        space();
        return at == input.size() ? std::move(parsed) : Value();
      }
      auto& frame = stack.back();
      const bool object = frame.value.kind == PEACH_SERVICE_OBJECT;
      if (object)
        frame.value.set(std::move(frame.key), std::move(parsed));
      else
        frame.value.items.push_back(std::move(parsed));
      space();
      more = take(',');
      if (more) continue;
      if (!take(object ? '}' : ']')) return {};
      parsed = std::move(frame.value);
      stack.pop_back();
    }
  }
};
}  // namespace peach::json
