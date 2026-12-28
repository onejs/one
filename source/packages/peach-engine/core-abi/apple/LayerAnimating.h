#pragma once

#import <QuartzCore/QuartzCore.h>

// a layer, or one below it, runs an animation that ends
static inline BOOL PeachLayerAnimating(CALayer* layer) {
  if (layer.hidden) return NO;
  for (NSString* key in layer.animationKeys) {
    CAAnimation* animation = [layer animationForKey:key];
    if (animation.removedOnCompletion && animation.repeatCount <= 1 && animation.repeatDuration == 0)
      return YES;
  }
  for (CALayer* child in layer.sublayers)
    if (PeachLayerAnimating(child)) return YES;
  return NO;
}
