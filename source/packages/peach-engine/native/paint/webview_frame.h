#pragma once

class SkCanvas;

namespace peach_webview_frame {

// draws the page a captured web view's box shows under its children, when
// javascript holds a frame for it on the surface the walk paints
void draw(SkCanvas* canvas, int slot, double x, double y, double w, double h, double recordingDpr);

}  // namespace peach_webview_frame
