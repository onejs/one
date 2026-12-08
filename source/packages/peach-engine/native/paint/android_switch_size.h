#ifndef PEACH_PAINT_ANDROID_SWITCH_SIZE_H_
#define PEACH_PAINT_ANDROID_SWITCH_SIZE_H_

namespace peach_android_switch {

struct LayoutSize {
    double width;
    double height;
};

// SwitchCompat's measured size in points at a screen density (paint/box.cpp)
LayoutSize layoutSize(double density);

}  // namespace peach_android_switch

#endif  // PEACH_PAINT_ANDROID_SWITCH_SIZE_H_
