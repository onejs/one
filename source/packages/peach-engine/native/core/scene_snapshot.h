#ifndef PEACH_CORE_SCENE_SNAPSHOT_H_
#define PEACH_CORE_SCENE_SNAPSHOT_H_

#include <cstring>
#include <cstdint>
#include <span>
#include <vector>
#include <string>
#include <string_view>

namespace peach_core_scene {

// private snapshots cross native instances built from the same source.
struct SnapshotWriter {
  std::vector<uint8_t>& bytes;
  template <typename T> void value(const T& value) {
    const auto* from = reinterpret_cast<const uint8_t*>(&value);
    bytes.insert(bytes.end(), from, from + sizeof(T));
  }
  void text(const std::u16string& text) {
    value(static_cast<uint32_t>(text.size()));
    const auto* from = reinterpret_cast<const uint8_t*>(text.data());
    if (!text.empty()) bytes.insert(bytes.end(), from, from + text.size() * sizeof(char16_t));
  }
  void string(std::string_view text) {
    value(static_cast<uint32_t>(text.size()));
    if (!text.empty()) bytes.insert(bytes.end(), text.begin(), text.end());
  }
  template <typename T> void vector(const std::vector<T>& values) {
    range(std::span<const T>(values));
  }
  template <typename T> void range(std::span<const T> values) {
    value(static_cast<uint32_t>(values.size()));
    const auto* from = reinterpret_cast<const uint8_t*>(values.data());
    if (!values.empty()) bytes.insert(bytes.end(), from, from + values.size() * sizeof(T));
  }
};

struct SnapshotReader {
  const uint8_t* bytes;
  template <typename T> T value() {
    T result;
    std::memcpy(&result, bytes, sizeof(T));
    bytes += sizeof(T);
    return result;
  }
  std::u16string text() {
    std::u16string result(value<uint32_t>(), u'\0');
    if (!result.empty()) std::memcpy(result.data(), bytes, result.size() * sizeof(char16_t));
    bytes += result.size() * sizeof(char16_t);
    return result;
  }
  std::string string() {
    const auto size = value<uint32_t>();
    std::string result(reinterpret_cast<const char*>(bytes), size);
    bytes += size;
    return result;
  }
  template <typename T> void vector(std::vector<T>& values) {
    values.resize(value<uint32_t>());
    if (!values.empty()) std::memcpy(values.data(), bytes, values.size() * sizeof(T));
    bytes += values.size() * sizeof(T);
  }
};

}  // namespace peach_core_scene
#endif
