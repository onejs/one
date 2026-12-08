#ifndef PEACH_PAINT_SCROLL_REFRESH_H_
#define PEACH_PAINT_SCROLL_REFRESH_H_

class SkCanvas;
namespace skia::textlayout { class FontCollection; }

#include "scroll_chrome.h"

namespace peach_paint {

struct RefreshFrame {
    bool android;
    bool dark;
    // false when the pass leaves text out
    bool text;
    double now;
    double scale;
    skia::textlayout::FontCollection* fonts;
};

// whether a scroll view's refresh control shows: a live RefreshControl, or a
// hold or pull the scroll controller left
bool refreshShows(int slot);
void advanceRefreshPaint(double now, const peach::scroll::ChromeDamage& damage);

// a scroll view's pull to refresh control over its children, as the scroll
// controller left its hold and pull: true while its spinner turns
bool drawScrollRefresh(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                       const RefreshFrame& frame);

}  // namespace peach_paint

#endif
