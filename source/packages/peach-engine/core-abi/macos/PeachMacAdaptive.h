#pragma once

#include <stdbool.h>
#include <stdint.h>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#define PEACH_ADAPTIVE_ENUM CF_ENUM
#else
#define PEACH_ADAPTIVE_ENUM(type, name) type name; enum : type
#endif

typedef PEACH_ADAPTIVE_ENUM(uint8_t, PeachMacSizeClass) {
  PeachMacSizeClassUnspecified,
  PeachMacSizeClassCompact,
  PeachMacSizeClassRegular,
};

typedef PEACH_ADAPTIVE_ENUM(uint8_t, PeachMacHingePosture) {
  PeachMacHingePostureNone,
  PeachMacHingePostureClosed,
  PeachMacHingePostureOpen,
};

typedef struct PeachMacAdaptiveTraits {
  PeachMacSizeClass horizontal;
  PeachMacSizeClass vertical;
  PeachMacHingePosture hinge;
  double hingeAngle;
} PeachMacAdaptiveTraits;

#ifdef __cplusplus
extern "C" {
#endif

PeachMacAdaptiveTraits peachMacAdaptiveTraits(void);
void peachMacUpdateAdaptiveTraits(PeachMacAdaptiveTraits traits);

#ifdef __OBJC__
@class NSDictionary;
@class NSString;
PeachMacAdaptiveTraits peachMacReadAdaptiveTraits(NSDictionary* _Nonnull profile);
NSString* _Nonnull peachMacAdaptiveNotificationName(bool hinge);
#endif

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include <cmath>
#include <numbers>
#include <string_view>

// the traits a device profile names; hingeAngle is NAN when the profile gives none
inline PeachMacAdaptiveTraits peachMacMakeAdaptiveTraits(std::string_view horizontal, std::string_view vertical,
                                                         std::string_view posture, double hingeAngle) {
  const auto sizeClass = [](std::string_view value) {
    return value == "compact" ? PeachMacSizeClassCompact
        : value == "regular"  ? PeachMacSizeClassRegular
                              : PeachMacSizeClassUnspecified;
  };
  const auto horizontalClass = sizeClass(horizontal);
  const auto verticalClass = sizeClass(vertical);
  if (posture == "closed")
    return {horizontalClass, verticalClass, PeachMacHingePostureClosed, std::isnan(hingeAngle) ? 0.0 : hingeAngle};
  if (posture == "open")
    return {horizontalClass, verticalClass, PeachMacHingePostureOpen,
            std::isnan(hingeAngle) ? std::numbers::pi : hingeAngle};
  return {horizontalClass, verticalClass, PeachMacHingePostureNone, 0};
}
#endif
