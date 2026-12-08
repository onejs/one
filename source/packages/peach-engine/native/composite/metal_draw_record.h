#ifndef PEACH_METAL_DRAW_RECORD_H_
#define PEACH_METAL_DRAW_RECORD_H_

#include <cstddef>

namespace peach_composite::metal_effect {
constexpr size_t kDrawHeader = 26;
constexpr size_t kDrawArgument = 6;
enum DrawKind {
  kRecordFloat, kRecordFloat2, kRecordFloat3, kRecordFloat4, kRecordBuffer, kRecordTexture,
  kRecordColor, kRecordColorArray, kRecordBounds, kRecordBytes, kRecordSymbol,
};
}
#endif
