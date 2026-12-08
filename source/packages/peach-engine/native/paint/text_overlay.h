#pragma once
#include "include/core/SkColor.h"
#include "include/core/SkPicture.h"
#include "include/core/SkMatrix.h"
#include <cstdint>
#include <string>
#include <vector>

class SkCanvas;

namespace peach_text_overlay {
void drawSymbol(SkCanvas*, const SkRect&, double size, double boxY, double boxHeight,
                SkColor4f color, const std::string& path);
sk_sp<SkPicture> record(double* data, const SkMatrix* paintMatrix = nullptr);
std::vector<uint32_t> symbols(const char16_t* text, size_t length);
}
