#pragma once

#include "include/core/SkSurface.h"
#include <cstdint>
#include <string_view>

namespace peach_realization_paint {
void retire_image(uint32_t image);
void enqueue_glyph(unsigned surface, double generation, int slot, std::string_view key);
bool current_text(uint64_t node, double dpr, double fontGeneration, double paintStamp);
int paint(uint64_t node, SkSurface* surface, bool glyph, double dpr, double scale, int flags);
}
