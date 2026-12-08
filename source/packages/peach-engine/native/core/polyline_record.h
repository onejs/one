#pragma once
#include "peach_core_paint.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

inline bool validPolyline(const peach_polyline& line) {
  if (!line.count) return true;
  if (line.count < 2 || line.count > (1u << 20) || !line.points || line.cap > 2 || line.join > 2 ||
      !std::isfinite(line.width) || line.width < 0 || !std::isfinite(line.miter_limit) || line.miter_limit < 1 ||
      !std::isfinite(line.trim_start) || !std::isfinite(line.trim_end) ||
      line.trim_start < 0 || line.trim_end > 1 || line.trim_start > line.trim_end) return false;
  for (double channel : line.color) if (!std::isfinite(channel) || channel < 0 || channel > 1) return false;
  for (size_t i = 0; i < line.count; ++i)
    if (!std::isfinite(line.points[i].x) || !std::isfinite(line.points[i].y)) return false;
  return true;
}

inline std::vector<uint8_t> copyPolyline(const peach_polyline& line) {
  if (!line.count) return {};
  std::vector<uint8_t> bytes(sizeof line + line.count * sizeof(peach_polyline_point));
  std::memcpy(bytes.data(), &line, sizeof line);
  std::memcpy(bytes.data() + sizeof line, line.points, line.count * sizeof(peach_polyline_point));
  return bytes;
}

struct StoredPolyline {
  peach_polyline props{};
  std::vector<peach_polyline_point> points;

  void assign(const uint8_t* bytes) {
    std::memcpy(&props, bytes, sizeof props);
    points.resize(props.count);
    std::memcpy(points.data(), bytes + sizeof props, points.size() * sizeof(peach_polyline_point));
    props.points = points.data();
  }
};

struct PolylineRecord {
  peach_polyline value{};
  std::vector<peach_polyline_point> points;
  bool valid = false;
  PolylineRecord(const uint8_t* bytes, size_t length) {
    if (!length) { valid = true; return; }
    if (length < 120 || length % 8) return;
    double fields[11];
    std::memcpy(fields, bytes, sizeof fields);
    if (!std::isfinite(fields[10]) || fields[10] < 2 || fields[10] > (1u << 20) ||
        fields[10] != std::floor(fields[10]) || length != (11 + size_t(fields[10]) * 2) * 8 ||
        !std::isfinite(fields[5]) || fields[5] < 0 || fields[5] > 2 || fields[5] != std::floor(fields[5]) ||
        !std::isfinite(fields[6]) || fields[6] < 0 || fields[6] > 2 || fields[6] != std::floor(fields[6])) return;
    std::copy_n(fields, 4, value.color);
    value.width = fields[4]; value.cap = fields[5]; value.join = fields[6];
    value.miter_limit = fields[7]; value.trim_start = fields[8]; value.trim_end = fields[9];
    value.count = fields[10];
    points.resize(value.count);
    std::memcpy(points.data(), bytes + sizeof fields, points.size() * sizeof(peach_polyline_point));
    value.points = points.data();
    valid = validPolyline(value);
  }
};
