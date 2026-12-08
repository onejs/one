#ifndef PEACH_PAINT_ANIMATED_GLASS_H_
#define PEACH_PAINT_ANIMATED_GLASS_H_

#include "animated_parameters.h"

// the liquid glass parameters a presented animation moves. a glass program
// react published draws with them in place of the values it was published
// with, so the glass of a morphing material follows the step without
// republishing its program.
namespace peach_animated_glass {

enum Parameter { kCornerRadius = 0, kBodyOpacity, kBlurSigma, kVibrancy,
                 kRectX, kRectY, kRectWidth, kRectHeight, kInteractionIntensity, kMaterialOpacity,
                 kForegroundLight, kForegroundDark, kMaterialization, kInteractionGlow,
                 kThickness, kLightIntensity, kAmbientStrength, kEdgeAmbient,
                 kChromaticAberration, kRimFoldBand, kRimFoldPower, kRimAmbient, kRimKey, kRimKick,
                 kContour, kCount = kContour + 4 };

using Slot = peach_animated::Parameters<kCount>::Slot;

inline peach_animated::Parameters<kCount>& table() {
    static peach_animated::Parameters<kCount> parameters;
    return parameters;
}

inline const Slot* at(int slot, double tag) { return table().at(slot, tag); }

}  // namespace peach_animated_glass

// the effect parameters whose reach past the box a presented animation moves:
// the legacy shadow's radius, the backdrop blur and the shadow path's rect,
// read by the walk's damage and extent
namespace peach_animated_reach {

enum Parameter { kShadowRadius = 0, kBackdropFilter, kShadowPathX, kShadowPathY,
                 kShadowPathWidth, kShadowPathHeight, kCount };

inline peach_animated::Parameters<kCount>& table() {
    static peach_animated::Parameters<kCount> parameters;
    return parameters;
}

}  // namespace peach_animated_reach

#endif
