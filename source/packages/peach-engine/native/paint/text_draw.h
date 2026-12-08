#pragma once
#include "include/core/SkCanvas.h"
#include "include/core/SkPicture.h"
#include <cstdint>
#include <string>

namespace peach_text_draw {
struct Numeric {
    bool enabled = false;
    std::u16string text, key;
    double fontSize = 0, speed = 0, delay = 0, direction = 1, now = 0;
    uint64_t clockRevision = 0;
    void set(double* data);
    bool draw(uint64_t node, SkCanvas* canvas, uintptr_t paragraph, bool attributed,
              const sk_sp<SkPicture>& overlay, double x, double y, double offsetX,
              double offsetY, double height, double dpr) const;
};
}
