#include "vector.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace {
bool ordinal(double n, int max) { return n >= 0 && n <= max && std::floor(n) == n; }
bool unit(double n) { return n >= 0 && n <= 1; }
bool packed(double n) { return n >= 0 && n <= UINT32_MAX && std::floor(n) == n; }

bool validShader(const double* a, int count) {
  if (count < 7 || a[2] <= 0 || a[3] <= 0 || !ordinal(a[4], 64 * 1024) ||
      a[4] == 0 || !ordinal(a[5], 128)) return false;
  int offset = 6 + (int(a[4]) + 3) / 4;
  if (offset > count || !std::all_of(a + 6, a + offset, packed)) return false;
  for (int i = 0; i < int(a[5]); ++i) {
    if (offset + 2 > count || !ordinal(a[offset], 128) || a[offset] == 0 ||
        !ordinal(a[offset + 1], 64) || a[offset + 1] == 0) return false;
    const int nameEnd = offset + 2 + (int(a[offset]) + 3) / 4;
    const int next = nameEnd + int(a[offset + 1]);
    if (next > count || !std::all_of(a + offset + 2, a + nameEnd, packed) ||
        !std::all_of(a + nameEnd, a + next, [](double n) {
          return std::abs(n) <= std::numeric_limits<float>::max();
        })) return false;
    offset = next;
  }
  return offset == count;
}

bool validCommands(const double* v, size_t size, int nesting) {
  if (nesting > 64) return false;
  int depth = 0;
  bool path = false, point = false, brush = false;
  for (size_t at = 0; at < size;) {
    if (size - at < 2 || !ordinal(v[at], PEACH_VECTOR_RADIAL) || v[at] == 0 ||
        !ordinal(v[at + 1], int(size - at - 2))) return false;
    const int op = int(v[at]), count = int(v[at + 1]);
    const double* a = v + at + 2;
    switch (op) {
      case PEACH_VECTOR_SAVE:
        if (count < 7 || !unit(a[0]) || ++depth > 256) return false;
        if (count != 7 && (count < 9 || !ordinal(a[7], (count - 8) * 4) ||
            a[7] <= (count - 9) * 4 || !std::all_of(a + 8, a + count, packed))) return false;
        break;
      case PEACH_VECTOR_RESTORE: if (count || --depth < 0) return false; brush = false; break;
      case PEACH_VECTOR_BEGIN: if (count) return false; path = true; point = false; break;
      case PEACH_VECTOR_MOVE: if (count != 2 || !path) return false; point = true; break;
      case PEACH_VECTOR_LINE: if (count != 2 || !point) return false; break;
      case PEACH_VECTOR_CUBIC: if (count != 6 || !point) return false; break;
      case PEACH_VECTOR_QUAD: if (count != 4 || !point) return false; break;
      case PEACH_VECTOR_CLOSE: if (count || !point) return false; break;
      case PEACH_VECTOR_SOLID:
        if (count != 4 || !std::all_of(a, a + 4, unit)) return false;
        brush = true; break;
      case PEACH_VECTOR_LINEAR:
      case PEACH_VECTOR_RADIAL: {
        const bool radial = op == PEACH_VECTOR_RADIAL;
        const int first = radial ? 14 : 12;
        if (count < first + 5 || !ordinal(a[0], 1) || (radial && (a[5] < 0 || a[6] < 0)) ||
            !ordinal(a[first - 1], (count - first) / 5) ||
            a[first - 1] < 1 || count != first + int(a[first - 1]) * 5) return false;
        for (int stop = first; stop < count; stop += 5)
          if (!std::all_of(a + stop, a + stop + 5, unit) || (stop > first && a[stop] < a[stop - 5])) return false;
        brush = true;
        break;
      }
      case PEACH_VECTOR_FILL: if (count != 2 || !path || !brush || !ordinal(a[0], 1) || !unit(a[1])) return false; break;
      case PEACH_VECTOR_STROKE:
        if (count < 6 || (count - 6) % 2 || !path || !brush || a[0] < 0 || !ordinal(a[1], 2) || !ordinal(a[2], 2) ||
            a[3] < 1 || !unit(a[4]) || !std::all_of(a + 6, a + count, [](double n) { return n >= 0; }) ||
            (count > 6 && std::all_of(a + 6, a + count, [](double n) { return n == 0; }))) return false;
        break;
      case PEACH_VECTOR_IMAGE:
        if (count < 8 || a[2] <= 0 || a[3] <= 0 || !ordinal(a[4], 9) || !ordinal(a[5], 1) ||
            !ordinal(a[6], (count - 7) * 4) || a[6] <= (count - 8) * 4 ||
            !std::all_of(a + 7, a + count, packed)) return false;
        break;
      case PEACH_VECTOR_MASK: {
        if (count < 8 || !ordinal(a[0], 1) || !ordinal(a[1], peach_vector::kBasicShapeRegion) ||
            !ordinal(a[7], count - 8)) return false;
        const size_t target = size_t(a[7]);
        if (!validCommands(a + 8, target, nesting + 1)) return false;
        if (a[1] == peach_vector::kBasicShapeRegion) {
          if (!ordinal(a[2], 65536) || !a[2] || a[5] < 0 || a[6] < 0 ||
              (size_t(a[2]) + 3) / 4 != size_t(count - 8) - target ||
              !std::all_of(a + 8 + target, a + count, packed)) return false;
        } else {
          if (!ordinal(a[2], peach_vector::kTransformedObjectContent)) return false;
          const size_t matrix = a[2] == double(peach_vector::kTransformedObjectContent) ? 6 : 0;
          const size_t mask = size_t(count - 8) - target;
          if (matrix && (a[1] != double(peach_vector::kUnboundedRegion) || matrix > mask)) return false;
          if (!validCommands(a + 8 + target + matrix, mask - matrix, nesting + 1)) return false;
        }
        break;
      }
      case PEACH_VECTOR_SHADER: if (!validShader(a, count)) return false; break;
    }
    at += 2 + count;
  }
  return depth == 0;
}

bool validSvgNodes(const double* words, size_t count, int depth) {
  if (depth > 128) return false;
  while (count) {
    if (count < peach_vector::kSvgNodeHeader || !ordinal(words[0], count) ||
        words[0] < peach_vector::kSvgNodeHeader || !packed(words[1]) || !words[1] ||
        words[16] < 0 || words[17] < 0 || !ordinal(words[18], 9) || !ordinal(words[19], 1)) return false;
    const size_t size = size_t(words[0]);
    const auto* data = words + peach_vector::kSvgNodeHeader;
    if (!ordinal(words[21], size - peach_vector::kSvgNodeHeader)) return false;
    const size_t payload = size_t(words[21]);
    if (words[20]) {
      if (!ordinal(words[20], payload * 4) || (size_t(words[20]) + 3) / 4 != payload ||
          !std::all_of(data, data + payload, packed)) return false;
    } else {
      bool point = false;
      for (size_t at = 0; at < payload;) {
        if (payload - at < 2 || !ordinal(data[at], PEACH_VECTOR_CLOSE) || data[at] < double(PEACH_VECTOR_MOVE))
          return false;
        constexpr size_t counts[] = {2, 2, 6, 4, 0};
        const size_t args = counts[size_t(data[at]) - PEACH_VECTOR_MOVE];
        if (data[at + 1] != args || args > payload - at - 2 ||
            (!point && data[at] != double(PEACH_VECTOR_MOVE))) return false;
        point = true;
        at += 2 + args;
      }
    }
    if (!validSvgNodes(data + payload, size - peach_vector::kSvgNodeHeader - payload, depth + 1)) return false;
    words += size;
    count -= size;
  }
  return true;
}
}
bool peach_vector::valid(const uint8_t* bytes, size_t length, bool allowSource) {
  if (!length) return true;
  if (!bytes || length % 8 || length < 64 || length > kMaxContentBytes) return false;
  std::vector<double> words(length / 8);
  std::memcpy(words.data(), bytes, length);
  if (!std::all_of(words.begin(), words.end(), [](double n) { return std::isfinite(n); })) return false;
  const auto* v = words.data();
  if (v[3] < 0 || v[4] < 0 || !ordinal(v[5], 9) || !ordinal(v[6], 1) || v[7]) return false;
  if (v[0] == 1) return validCommands(v + 8, words.size() - 8, 0);
  return allowSource && v[0] == kSvgSource && words.size() >= kSvgSourceHeader &&
      v[8] >= 0 && v[9] >= 0 &&
      validSvgNodes(v + kSvgSourceHeader, words.size() - kSvgSourceHeader, 0);
}
peach_vector::ViewBox peach_vector::viewport(const double* h, double width, double height) {
  if (!h || !std::isfinite(h[3]) || !std::isfinite(h[4]) || h[3] <= 0 || h[4] <= 0)
    return {0, 0, 1, 1};
  double sx = width / h[3], sy = height / h[4];
  if (!h[5]) return {-h[1] * sx, -h[2] * sy, sx, sy};
  sx = sy = h[6] ? std::max(sx, sy) : std::min(sx, sy);
  const int align = int(h[5]) - 1;
  return {(width - h[3] * sx) * (align % 3) / 2 - h[1] * sx,
    (height - h[4] * sy) * (align / 3) / 2 - h[2] * sy, sx, sy};
}
peach_vector::ViewBox peach_vector::maskBox(const double* a, const ViewBox& target) {
  if (!a) return {};
  if (a[1] == kUserRegion) return {a[3], a[4], std::max(0.0, a[5]), std::max(0.0, a[6])};
  return {target.x + a[3] * target.width, target.y + a[4] * target.height,
          std::max(0.0, a[5] * target.width), std::max(0.0, a[6] * target.height)};
}
peach_vector::ViewBox peach_vector::imageBox(const double* a, double width, double height) {
  if (!a) return {};
  const double box[] = {1, 0, 0, width, height, a[4], a[5], 0};
  const auto frame = viewport(box, a[2], a[3]);
  return {a[0] + frame.x, a[1] + frame.y, width * frame.width, height * frame.height};
}
void peach_vector::unpackBytes(const double* words, std::span<uint8_t> bytes) {
  if (!words || bytes.empty()) return;
  for (size_t i = 0; i < bytes.size(); ++i)
    bytes[i] = uint32_t(words[i / 4]) >> ((i % 4) * 8);
}
std::vector<uint8_t> peach_vector::unpackBytes(const double* words, size_t byteCount) {
  std::vector<uint8_t> bytes(byteCount);
  unpackBytes(words, bytes);
  return bytes;
}
