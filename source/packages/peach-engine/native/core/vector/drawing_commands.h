#pragma once

#include "vector.h"
#include <algorithm>
#include <string_view>

namespace peach_vector {
class DrawingCommands {
protected:
  std::vector<double>& output;
  explicit DrawingCommands(std::vector<double>& result) : output(result) {}

  size_t emit(int op, std::initializer_list<double> args = {}) {
    const size_t at = output.size();
    output.insert(output.end(), {double(op), double(args.size())});
    output.insert(output.end(), args);
    return at;
  }
  void finish(size_t start) { output[start + 1] = double(output.size() - start - 2); }
  void packed(std::string_view text) {
    for (size_t i = 0; i < text.size(); i += 4) {
      uint32_t word = 0;
      for (size_t j = 0; j < 4 && i + j < text.size(); ++j)
        word |= uint32_t(uint8_t(text[i + j])) << (8 * j);
      output.push_back(double(word));
    }
  }
  void save(double opacity = 1, std::span<const double> matrix = {}) {
    if (matrix.empty()) emit(PEACH_VECTOR_SAVE, {opacity, 1, 0, 0, 1, 0, 0});
    else emit(PEACH_VECTOR_SAVE, {opacity, matrix[0], matrix[1], matrix[2], matrix[3], matrix[4], matrix[5]});
  }
  size_t basicClip(std::string_view shape, const ViewBox& box) {
    return emit(PEACH_VECTOR_MASK, {1, kBasicShapeRegion, double(shape.size()),
        box.x, box.y, box.width, box.height, 0});
  }
  void finishClip(size_t start, std::string_view shape) {
    output[start + 9] = double(output.size() - start - 10);
    packed(shape);
    finish(start);
  }
  void corner(double x, double y, double fromX, double fromY, double toX, double toY) {
    constexpr double tangent = 0.5522847498307936;
    emit(PEACH_VECTOR_CUBIC, {fromX + (x - fromX) * tangent, fromY + (y - fromY) * tangent,
        toX + (x - toX) * tangent, toY + (y - toY) * tangent, toX, toY});
  }
  bool rectangle(double x, double y, double width, double height, double rx, double ry) {
    if (width <= 0 || height <= 0) return false;
    rx = std::clamp(rx, 0., width / 2);
    ry = std::clamp(ry, 0., height / 2);
    const double right = x + width, bottom = y + height;
    emit(PEACH_VECTOR_BEGIN);
    if (rx && ry) {
      emit(PEACH_VECTOR_MOVE, {x + rx, y});
      emit(PEACH_VECTOR_LINE, {right - rx, y});
      corner(right, y, right - rx, y, right, y + ry);
      emit(PEACH_VECTOR_LINE, {right, bottom - ry});
      corner(right, bottom, right, bottom - ry, right - rx, bottom);
      emit(PEACH_VECTOR_LINE, {x + rx, bottom});
      corner(x, bottom, x + rx, bottom, x, bottom - ry);
      emit(PEACH_VECTOR_LINE, {x, y + ry});
      corner(x, y, x, y + ry, x + rx, y);
    } else {
      emit(PEACH_VECTOR_MOVE, {x, y});
      emit(PEACH_VECTOR_LINE, {right, y});
      emit(PEACH_VECTOR_LINE, {right, bottom});
      emit(PEACH_VECTOR_LINE, {x, bottom});
    }
    emit(PEACH_VECTOR_CLOSE);
    return true;
  }
  bool ellipse(double cx, double cy, double rx, double ry, bool clockwise) {
    if (rx <= 0 || ry <= 0) return false;
    if (!clockwise) ry = -ry;
    emit(PEACH_VECTOR_BEGIN);
    emit(PEACH_VECTOR_MOVE, {cx + rx, cy});
    corner(cx + rx, cy + ry, cx + rx, cy, cx, cy + ry);
    corner(cx - rx, cy + ry, cx, cy + ry, cx - rx, cy);
    corner(cx - rx, cy - ry, cx - rx, cy, cx, cy - ry);
    corner(cx + rx, cy - ry, cx, cy - ry, cx + rx, cy);
    emit(PEACH_VECTOR_CLOSE);
    return true;
  }
};
}
