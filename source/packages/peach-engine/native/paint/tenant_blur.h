#ifndef PEACH_PAINT_TENANT_BLUR_H_
#define PEACH_PAINT_TENANT_BLUR_H_

class SkCanvas;

// the ios material a shell surface draws over the app beneath it
// (`_tenantBlur`): the compositor's snapshot of that app, blurred and colour
// mapped under the box, beneath any backgroundColor tint on the same node
namespace peach_tenant_blur {

// reads the slot's `_tenantBlur`: false unless its sigma is positive
bool read(int slot);

// the slot's blur at its box under `radius` (0 for a plain rect), over the
// snapshot javascript holds for the surface being painted: false while it
// has none
bool paint(SkCanvas* canvas, int slot, double x, double y, double w, double h, double radius);

}  // namespace peach_tenant_blur

#endif
