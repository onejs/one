#pragma once
#include "../peach_core_vector.h"
#include <cstddef>
#include <cstdint>
#include <vector>
#include <span>

namespace peach_vector {
constexpr size_t kMaxContentBytes = 16 * 1024 * 1024;
enum MaskRegion { kUserRegion, kObjectRegion, kUnboundedRegion, kBasicShapeRegion };
enum MaskContent { kUserContent, kObjectContent, kTransformedObjectContent };
constexpr double kSvgSource = 2;
constexpr size_t kSvgSourceHeader = 10, kSvgNodeHeader = 22;
bool valid(const uint8_t* bytes, size_t length, bool allowSource = false);
struct ViewBox { double x, y, width, height; };
ViewBox viewport(const double* header, double width, double height);
ViewBox maskBox(const double* args, const ViewBox& target);
ViewBox imageBox(const double* args, double width, double height);
inline void appendPackedBytes(std::vector<double>& words, std::span<const uint8_t> data) {
  size_t target = words.size();
  const size_t tail = data.size() % 4;
  const size_t full = data.size() - tail;
  words.insert(words.end(), full / 4 + (tail != 0), 0.0);
  for (size_t i = 0; i < full; i += 4) {
    const uint32_t word = uint32_t(data[i]) | (uint32_t(data[i + 1]) << 8) |
        (uint32_t(data[i + 2]) << 16) | (uint32_t(data[i + 3]) << 24);
    words[target++] = double(word);
  }
  if (tail) {
    uint32_t word = 0;
    for (size_t j = 0; j < tail; ++j) word |= uint32_t(data[full + j]) << (8 * j);
    words[target] = double(word);
  }
}
inline std::vector<double> packBytes(std::span<const uint8_t> data) {
  std::vector<double> words;
  appendPackedBytes(words, data);
  return words;
}
void unpackBytes(const double* words, std::span<uint8_t> bytes);
std::vector<uint8_t> unpackBytes(const double* words, size_t byteCount);
}
