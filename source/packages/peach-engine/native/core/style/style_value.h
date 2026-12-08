#ifndef PEACH_CORE_STYLE_STYLE_VALUE_H_
#define PEACH_CORE_STYLE_STYLE_VALUE_H_

// an authored style value as a numbers entry's float64s (native-gradient-style.ts
// styleValueWords): 0 undefined, 1 null, 2 false, 3 true, 4 then a number,
// 5 then a UTF-8 byte count and the bytes packed six to a word, 6 then an item
// count, the array's colour and its items, 7 then a key count, the object's
// colour and each key's FNV-1a hash before its value, and 8 then the colour of
// an object read only as a colour (an animated value). a colour is the value
// read as a style colour, light rgba then dark rgba.

#include <stddef.h>
#include <stdint.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace peach_style_store {

struct StyleValue {
  enum Kind : uint8_t {
    kUndefined = 0,
    kNull = 1,
    kFalse = 2,
    kTrue = 3,
    kNumber = 4,
    kString = 5,
    kArray = 6,
    kObject = 7,
    kOpaque = 8,
  };
  Kind kind = kUndefined;
  double number = 0;
  std::string text;
  std::vector<uint32_t> keys;
  std::vector<StyleValue> items;
  double color[8]{};

  bool nullish() const { return kind <= kNull; }
  // javascript's typeof value === 'object' && !Array.isArray(value)
  bool record() const { return kind == kObject || kind == kOpaque; }
  bool isNumber() const { return kind == kNumber; }
  bool finite() const { return kind == kNumber && std::isfinite(number); }
  bool is(const char* value) const { return kind == kString && text == value; }
  bool truthy() const {
    switch (kind) {
      case kUndefined:
      case kNull:
      case kFalse:
        return false;
      case kNumber:
        return number != 0 && !std::isnan(number);
      case kString:
        return !text.empty();
      default:
        return true;
    }
  }
  // a property of an object, undefined for anything else
  const StyleValue& get(uint32_t key) const {
    if (kind == kObject)
      for (size_t index = 0; index < keys.size(); ++index)
        if (keys[index] == key) return items[index];
    return undefinedValue();
  }
  // an array item, undefined past its end or for anything else
  const StyleValue& at(size_t index) const {
    return kind == kArray && index < items.size() ? items[index] : undefinedValue();
  }
  static const StyleValue& undefinedValue() {
    static const StyleValue value;
    return value;
  }
};

inline void appendStyleValueText(std::vector<double>& words, std::string_view text) {
  words.push_back(StyleValue::kString);
  words.push_back(double(text.size()));
  for (size_t at = 0; at < text.size(); at += 6) {
    uint64_t chunk = 0;
    for (size_t end = std::min(text.size(), at + 6); end > at;)
      chunk = (chunk << 8) | uint8_t(text[--end]);
    words.push_back(double(chunk));
  }
}

// reads one value from `words`, advancing `at`; false for a malformed run.
// a null `out` only checks the run
inline bool readStyleValue(const double* words, size_t count, size_t& at, StyleValue* out,
                           int depth = 0) {
  const auto whole = [](double value, double limit) {
    return value >= 0 && value <= limit && std::floor(value) == value;
  };
  if (at >= count || depth > 32 || !whole(words[at], 8)) return false;
  const auto kind = static_cast<StyleValue::Kind>(words[at++]);
  if (out) {
    *out = StyleValue{};
    out->kind = kind;
  }
  const auto color = [&] {
    if (count - at < 8) return false;
    if (out) std::copy(words + at, words + at + 8, out->color);
    at += 8;
    return true;
  };
  switch (kind) {
    case StyleValue::kNumber:
      if (at >= count) return false;
      if (out) out->number = words[at];
      ++at;
      return true;
    case StyleValue::kString: {
      if (at >= count || !whole(words[at], 6.0 * static_cast<double>(count - at - 1))) return false;
      const size_t length = static_cast<size_t>(words[at++]);
      if (out) out->text.resize(length);
      for (size_t index = 0; index < length; index += 6) {
        const double word = words[at++];
        if (!whole(word, 281474976710655.0)) return false;
        if (!out) continue;
        uint64_t bytes = static_cast<uint64_t>(word);
        for (size_t byte = index; byte < length && byte < index + 6; ++byte, bytes >>= 8)
          out->text[byte] = static_cast<char>(bytes & 255);
      }
      return true;
    }
    case StyleValue::kArray:
    case StyleValue::kObject: {
      if (at >= count || !whole(words[at], static_cast<double>(count - at))) return false;
      const size_t items = static_cast<size_t>(words[at++]);
      if (!color()) return false;
      const bool object = kind == StyleValue::kObject;
      if (out) {
        out->items.resize(items);
        if (object) out->keys.resize(items);
      }
      for (size_t index = 0; index < items; ++index) {
        if (object) {
          if (at >= count || !whole(words[at], 4294967295.0)) return false;
          if (out) out->keys[index] = static_cast<uint32_t>(words[at]);
          ++at;
        }
        if (!readStyleValue(words, count, at, out ? &out->items[index] : nullptr, depth + 1))
          return false;
      }
      return true;
    }
    case StyleValue::kOpaque:
      return color();
    default:
      return true;
  }
}

}  // namespace peach_style_store

#endif  // PEACH_CORE_STYLE_STYLE_VALUE_H_
