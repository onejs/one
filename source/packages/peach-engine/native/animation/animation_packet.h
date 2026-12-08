#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace peach::animation_packet {

enum Kind : uint32_t {
  Undefined, Null, False, True, Number, String, Array, Object, Opaque
};

using Bytes = std::vector<uint8_t>;

class Reader {
  uint8_t* cursor_;

 public:
  explicit Reader(uint8_t* cursor) : cursor_(cursor) {}

  template<class T> T read() {
    T value;
    std::memcpy(&value, cursor_, sizeof(T));
    cursor_ += sizeof(T);
    return value;
  }

  uint8_t* take(size_t size) {
    auto* start = cursor_;
    cursor_ += size;
    return start;
  }

  Reader value() { return Reader(take(read<uint32_t>())); }
  Kind kind() { return static_cast<Kind>(read<uint32_t>()); }

  std::u16string_view string() {
    const uint32_t size = read<uint32_t>();
    return {reinterpret_cast<const char16_t*>(take((size + (size & 1)) * 2)), size};
  }

  Reader member(std::u16string_view name) {
    switch (kind()) {
      case Object:
        for (auto count = read<uint32_t>(); count; --count) {
          const auto field = string();
          const auto entry = value();
          if (field == name) return entry;
        }
        break;
      case Array: {
        const auto count = read<uint32_t>();
        if (name.empty() || name.size() > 10 || (name.size() > 1 && name.front() == u'0')) break;
        uint64_t index = 0;
        for (const auto digit : name) {
          if (digit < u'0' || digit > u'9') return Reader(nullptr);
          index = index * 10 + digit - u'0';
        }
        if (index < count) {
          while (index--) value();
          return value();
        }
        break;
      }
      default: break;
    }
    return Reader(nullptr);
  }

  explicit operator bool() const { return cursor_ != nullptr; }
};

template<class T> inline void write(Bytes& bytes, T value) {
  const auto at = bytes.size();
  bytes.resize(at + sizeof(T));
  std::memcpy(bytes.data() + at, &value, sizeof(T));
}

inline void writeString(Bytes& bytes, std::u16string_view text) {
  write(bytes, uint32_t(text.size()));
  const auto at = bytes.size();
  bytes.resize(at + (text.size() + (text.size() & 1)) * 2);
  if (!text.empty()) std::memcpy(bytes.data() + at, text.data(), text.size() * 2);
}

inline Bytes& input() {
  static Bytes bytes(16384);
  return bytes;
}

inline uint8_t* address(uint32_t offset) { return input().data() + offset; }

inline bool equal(Reader a, Reader b) {
  const auto kind = a.kind();
  if (kind != b.kind()) return false;
  switch (kind) {
    case Number: {
      const auto x = a.read<double>(), y = b.read<double>();
      return x == y ? x != 0 || std::signbit(x) == std::signbit(y)
                    : std::isnan(x) && std::isnan(y);
    }
    case Opaque: return a.read<uint32_t>() == b.read<uint32_t>();
    case String: return a.string() == b.string();
    case Array: {
      const auto size = a.read<uint32_t>();
      if (size != b.read<uint32_t>()) return false;
      for (uint32_t i = 0; i < size; ++i)
        if (!equal(a.value(), b.value())) return false;
      return true;
    }
    case Object: {
      const auto size = a.read<uint32_t>();
      if (size != b.read<uint32_t>()) return false;
      for (uint32_t i = 0; i < size; ++i) {
        const auto key = a.string();
        const auto value = a.value();
        auto entries = b;
        bool found = false;
        for (uint32_t j = 0; j < size; ++j) {
          const auto member = entries.string();
          const auto other = entries.value();
          if (member != key) continue;
          if (!equal(value, other)) return false;
          found = true;
          break;
        }
        if (!found) return false;
      }
      return true;
    }
    default: return true;
  }
}
}
