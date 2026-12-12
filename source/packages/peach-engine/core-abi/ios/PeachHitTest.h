#pragma once
#import <UIKit/UIKit.h>
#import <QuartzCore/CAShapeLayer.h>
#include "../peach_core_mount.h"

@protocol PeachHitView <NSObject>
@property(nonatomic) uint32_t peachHit;
@property(nonatomic) peach_node peachNode;
@end

BOOL PeachCSSViewportContainsPoint(UIView* viewport, CGPoint point);
BOOL PeachIsHitView(UIView* view);

static inline UIView* PeachHitTest(UIView* view, uint32_t hit, CGPoint point, UIEvent* event,
    peach_core* core = nullptr, peach_node node = 0,
    UIView* (^hitChildren)(CGPoint, UIEvent*) = nil) {
  if (!hit || !view.userInteractionEnabled || view.hidden || view.alpha < 0.01) return nil;
  const BOOL inside = [view pointInside:point withEvent:event];
  if (!inside && view.clipsToBounds) return nil;
  if (hit & PEACH_MOUNT_HIT_CHILDREN) {
    if (hitChildren) {
      if (UIView* target = hitChildren(point, event)) return target;
    } else {
      NSArray<UIView*>* children = view.subviews;
      for (NSUInteger i = children.count; i > 0; --i) {
        UIView* child = children[i - 1];
        UIView* target = [child hitTest:[child convertPoint:point fromView:view] withEvent:event];
        if (!target) continue;
        if (!(hit & PEACH_MOUNT_HIT_CSS_POINTER_NONE)) return target;
        // native peers draw this node's surface, while mounted children can opt back in.
        const peach_node hostNode = [(id<PeachHitView>)view peachNode];
        for (UIView* owner = target; owner && owner != view; owner = owner.superview) {
          if (!PeachIsHitView(owner)) continue;
          const peach_node childNode = [(id<PeachHitView>)owner peachNode];
          if (childNode && childNode != hostNode) return target;
        }
      }
    }
  }
  if (!(hit & PEACH_MOUNT_HIT_SELF)) return nil;
  if (inside) return view;
  if (!core) return nil;
  const CGPoint origin = view.bounds.origin;
  return peach_mount_hit_slop_contains(core, node, point.x - origin.x, point.y - origin.y) ? view : nil;
}
