#include "PeachMacAdaptive.h"

#import <Foundation/Foundation.h>
#include <os/lock.h>

namespace {
os_unfair_lock traitsLock = OS_UNFAIR_LOCK_INIT;
PeachMacAdaptiveTraits currentTraits{};

std::string_view text(id value) {
  return [value isKindOfClass:NSString.class] ? std::string_view([value UTF8String]) : std::string_view();
}
}

PeachMacAdaptiveTraits peachMacReadAdaptiveTraits(NSDictionary* profile) {
  id angle = profile[@"hingeAngle"];
  return peachMacMakeAdaptiveTraits(text(profile[@"horizontalSizeClass"]), text(profile[@"verticalSizeClass"]),
      text(profile[@"hingePosture"]), [angle isKindOfClass:NSNumber.class] ? [angle doubleValue] : NAN);
}

PeachMacAdaptiveTraits peachMacAdaptiveTraits(void) {
  os_unfair_lock_lock(&traitsLock);
  const auto value = currentTraits;
  os_unfair_lock_unlock(&traitsLock);
  return value;
}

NSString* peachMacAdaptiveNotificationName(bool hinge) {
  return hinge ? @"PeachMacHingeDidChange" : @"PeachMacSizeClassDidChange";
}

void peachMacUpdateAdaptiveTraits(PeachMacAdaptiveTraits traits) {
  os_unfair_lock_lock(&traitsLock);
  const auto previous = currentTraits;
  currentTraits = traits;
  os_unfair_lock_unlock(&traitsLock);
  NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
  if (previous.horizontal != traits.horizontal || previous.vertical != traits.vertical)
    [center postNotificationName:peachMacAdaptiveNotificationName(false) object:nil];
  if (previous.hinge != traits.hinge || previous.hingeAngle != traits.hingeAngle)
    [center postNotificationName:peachMacAdaptiveNotificationName(true) object:nil];
}
