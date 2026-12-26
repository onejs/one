#pragma once

#include "../../native/core/vector/drawing_commands.h"
#include <string>

namespace peach_vector {
struct VectorText {
  std::string text, family;
  double x, y, size, spacing, anchor;
  uint32_t weight;
  bool italic;
};
class GlyphOutline : private DrawingCommands {
  size_t start_;
public:
  explicit GlyphOutline(std::vector<double>& words) : DrawingCommands(words), start_(words.size()) {}
  bool empty() const { return output.size() == start_; }
  void move(double x, double y) {
    if (empty()) emit(PEACH_VECTOR_BEGIN);
    emit(PEACH_VECTOR_MOVE, {x, y});
  }
  void line(double x, double y) { emit(PEACH_VECTOR_LINE, {x, y}); }
  void quad(double x1, double y1, double x, double y) { emit(PEACH_VECTOR_QUAD, {x1, y1, x, y}); }
  void cubic(double x1, double y1, double x2, double y2, double x, double y) {
    emit(PEACH_VECTOR_CUBIC, {x1, y1, x2, y2, x, y});
  }
  void close() { emit(PEACH_VECTOR_CLOSE); }
};
using ShapeVectorText = void (*)(const VectorText&, GlyphOutline&);
void shapeParagraphText(peach_core*, const VectorText&, GlyphOutline&);
}
