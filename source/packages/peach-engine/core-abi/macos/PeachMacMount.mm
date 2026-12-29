#import "PeachMac.h"
#include "../core/calls.h"
#import "../mount/PeachBoxShadow.h"
#import "../mount/PeachProjectedClip.h"
#import "../mount/PeachGradient.h"
#import "../mount/PeachOutline.h"
#import "../mount/PeachRasterImage.h"
#include "../paint/mask_images.h"
#include "../../native/paint/css_mask.h"
#include "../../native/core/containers/tooltip_record.h"
#include "../../native/core/containers/context_menu_record.h"
#import "PeachMacText.h"
#include "../text/text_record.h"
#import "PeachMacTextInput.h"
#import "PeachMacImage.h"
#import "PeachMacSafeArea.h"
#import "PeachMacNavigation.h"
#import "PeachMacPresentation.h"
#import "PeachMacSplit.h"
#import "../ios/PeachWebView.h"
#if PEACH_NATIVE_VIDEO
#import "../ios/PeachVideo.h"
#endif
#import "../vector/PeachVector.h"
#include "../peach_core_leaf.h"
#include "../peach_core_image.h"
#include "../peach_core_accessibility.h"
#include "../peach_core_css.h"
#include "../peach_core_dom_route.h"
#include "../peach_core_list.h"
#include "../peach_core_mount.h"
#include "../core/core.h"
#include "../input/host_scroll.h"
#include "../mount/stream.h"
#include "../../native/core/resources.h"
#import "OneMacosControlsHosting.h"
#import "OneMacosToggleHosting.h"
#import "PeachMacSwift.h"
#import <objc/runtime.h>
#include "../../native/core/peach_core_scroll.h"
#include "../../native/composite/layer_tree.h"
#include "../../native/paint/walk_order.h"
#include "../../native/paint/paint_facts.h"
#include "../../native/core/value/values.h"
#include "../style/transform_style.h"
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <cmath>
#include <array>
#include <limits>
using namespace peach_composite;

@interface PeachMacMasks : NSObject {
@public
  CALayer *outer, *inner;
  peach_paint::CssMaskRaster raster;
}
@end
@implementation PeachMacMasks
@end

static NSImage* resourceImage(peach_core* core, peach_resource id) {
  auto* resource = peach_core_impl::resourceOf(core, id);
  return resource ? (__bridge NSImage*)resource->hostImage.get() : nil;
}

template <class T>
static inline T findObj(const std::unordered_map<peach_node, T>& map, peach_node node) {
  const auto it = map.find(node);
  return it == map.end() ? nil : it->second;
}

static NSDictionary<NSString*, id<CAAction>>* peachNoLayerActions() {
  static NSDictionary<NSString*, id<CAAction>>* const actions = @{
    @"bounds": NSNull.null, @"position": NSNull.null, @"contents": NSNull.null,
    @"transform": NSNull.null, @"opacity": NSNull.null, @"backgroundColor": NSNull.null,
    @"borderWidth": NSNull.null, @"borderColor": NSNull.null, @"cornerRadius": NSNull.null,
    @"masksToBounds": NSNull.null, @"shadowOpacity": NSNull.null, @"shadowRadius": NSNull.null,
    @"shadowOffset": NSNull.null, @"shadowColor": NSNull.null,
  };
  return actions;
}

@interface PeachMacLayer : CALayer
@property(nonatomic) peach_node peachNode;
@end

@implementation PeachMacLayer
- (instancetype)init {
  if ((self = [super init])) {
    self.anchorPoint = CGPointZero;
    self.actions = peachNoLayerActions();
  }
  return self;
}
@end

@interface PeachMacBorders : NSObject {
@public
  std::array<double, 21> values;
  std::optional<std::array<double, 8>> cssRadii;
  std::optional<peach_paint::css_corner::Curvatures> curves;
  CGSize size;
  double scale, radius;
  BOOL valid;
  NSMutableArray<CALayer*>* strips;
  NSMutableArray<CAShapeLayer*>* sides;
}
@end
@implementation PeachMacBorders
@end
static char borderKey;
static char boxShadowKey;
static char radiusMaskKey;
static char scrollFillKey;
static char masksKey;
static char imageLayerKey;
static char symbolLayerKey;

static CGPathRef roundedPath(CGRect rect, const std::array<CGSize, 4>& authored,
                            const peach_paint::css_corner::Curvatures* curves = nullptr) {
  if (curves) return PeachCssCornerPath(PeachCssBox(rect, authored, *curves));
  auto radii = authored;
  CGFloat factor = 1;
  const CGFloat widths[] = {radii[0].width + radii[1].width, radii[3].width + radii[2].width};
  const CGFloat heights[] = {radii[0].height + radii[3].height, radii[1].height + radii[2].height};
  for (CGFloat width : widths) if (width > rect.size.width && width > 0) factor = std::min(factor, rect.size.width / width);
  for (CGFloat height : heights) if (height > rect.size.height && height > 0) factor = std::min(factor, rect.size.height / height);
  for (auto& radius : radii) { radius.width *= factor; radius.height *= factor; }
  CGMutablePathRef path = CGPathCreateMutable();
  const CGFloat left = CGRectGetMinX(rect), top = CGRectGetMinY(rect), right = CGRectGetMaxX(rect), bottom = CGRectGetMaxY(rect);
  const CGPoint centers[] = {{left + radii[0].width, top + radii[0].height}, {right - radii[1].width, top + radii[1].height},
    {right - radii[2].width, bottom - radii[2].height}, {left + radii[3].width, bottom - radii[3].height}};
  CGPathMoveToPoint(path, nullptr, left + radii[0].width, top);
  for (int step = 1; step <= 4; ++step) {
    const int corner = step % 4;
    if (radii[corner].width > 0 && radii[corner].height > 0) {
      const CGAffineTransform transform = CGAffineTransformMake(radii[corner].width, 0, 0, radii[corner].height, centers[corner].x, centers[corner].y);
      CGPathAddArc(path, &transform, 0, 0, 1, (step - 2) * M_PI_2, (step - 1) * M_PI_2, false);
    } else CGPathAddLineToPoint(path, nullptr, corner == 0 || corner == 3 ? left : right, corner < 2 ? top : bottom);
  }
  CGPathCloseSubpath(path);
  return path;
}
static void clearBorders(CALayer* layer) {
  PeachMacBorders* state = objc_getAssociatedObject(layer, &borderKey);
  if (state && state->valid) {
    for (CALayer* strip in state->strips) strip.hidden = YES;
    for (CALayer* side in state->sides) side.hidden = YES;
    state->valid = NO;
  }
}
// the sides go above the backgrounds, which are the layer's first sublayers
static void applyBorders(CALayer* layer, NSUInteger backgrounds, const double* values, double scale,
                         const std::optional<std::array<double, 8>>& cssRadii,
                         const std::optional<peach_paint::css_corner::Curvatures>& curves) {
  const BOOL equalWidths = std::equal(values + 1, values + 4, values);
  const BOOL equalColors = std::equal(values + 4, values + 8, values + 8) && std::equal(values + 4, values + 8, values + 12) && std::equal(values + 4, values + 8, values + 16);
  if (!cssRadii && equalWidths && equalColors) {
    clearBorders(layer);
    if (layer.borderWidth != values[0] / scale) layer.borderWidth = values[0] / scale;
    NSColor* color = [NSColor colorWithSRGBRed:values[4] green:values[5] blue:values[6] alpha:values[7]];
    if (!layer.borderColor || !CGColorEqualToColor(layer.borderColor, color.CGColor)) layer.borderColor = color.CGColor;
    return;
  }
  if (layer.borderWidth) layer.borderWidth = 0;
  PeachMacBorders* state = objc_getAssociatedObject(layer, &borderKey);
  if (!state) {
    state = [PeachMacBorders new];
    objc_setAssociatedObject(layer, &borderKey, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  if (state->valid && std::equal(values, values + 21, state->values.begin()) &&
      CGSizeEqualToSize(state->size, layer.bounds.size) && state->scale == scale &&
      state->radius == layer.cornerRadius && state->cssRadii == cssRadii && state->curves == curves) return;
  std::copy_n(values, 21, state->values.begin()); state->size = layer.bounds.size; state->scale = scale; state->radius = layer.cornerRadius; state->valid = YES;
  state->cssRadii = cssRadii;
  state->curves = curves;
  const CGRect outer = CGRectMake(0, 0, layer.bounds.size.width, layer.bounds.size.height);
  const double widths[] = {values[0] / scale, values[1] / scale, values[2] / scale, values[3] / scale};
  auto sameColor = [&](int a, int b) {
    return std::equal(values + 4 + a * 4, values + 8 + a * 4, values + 4 + b * 4);
  };
  const BOOL squareCorners = !cssRadii && !curves && layer.cornerRadius <= 0;
  const BOOL nonOverlappingStrips = squareCorners &&
    (!(widths[0] > 0 && widths[1] > 0) || sameColor(0, 1)) &&
    (!(widths[1] > 0 && widths[2] > 0) || sameColor(1, 2)) &&
    (!(widths[2] > 0 && widths[3] > 0) || sameColor(2, 3)) &&
    (!(widths[3] > 0 && widths[0] > 0) || sameColor(3, 0));
  if (nonOverlappingStrips) {
    // plain CALayer strips avoid allocating CAShapeLayer masks and CGPaths for square single/matching-color borders
    if (state->sides.count) {
      for (CALayer* side in state->sides) [side removeFromSuperlayer];
      [state->sides removeAllObjects];
    }
    const double w = outer.size.width, h = outer.size.height;
    const double topH = std::min(widths[0], h);
    const double botH = std::min(widths[2], std::max(0.0, h - topH));
    const double midH = std::max(0.0, h - topH - botH);
    const double leftW = std::min(widths[3], w);
    const double rightW = std::min(widths[1], std::max(0.0, w - leftW));
    const CGRect rects[4] = {
      CGRectMake(0, 0, w, topH),
      CGRectMake(w - rightW, topH, rightW, midH),
      CGRectMake(0, h - botH, w, botH),
      CGRectMake(0, topH, leftW, midH),
    };
    if (!state->strips) state->strips = [NSMutableArray array];
    NSUInteger used = 0;
    for (int side = 0; side < 4; ++side) {
      if (widths[side] <= 0 || rects[side].size.width <= 0 || rects[side].size.height <= 0) continue;
      CALayer* strip = nil;
      if (used < state->strips.count) {
        strip = state->strips[used];
      } else {
        strip = [CALayer layer];
        strip.actions = peachNoLayerActions();
        [layer insertSublayer:strip atIndex:unsigned(backgrounds + used)];
        [state->strips addObject:strip];
      }
      strip.hidden = NO;
      if (!CGRectEqualToRect(strip.frame, rects[side])) strip.frame = rects[side];
      CGColorRef fill = [NSColor colorWithSRGBRed:values[4 + side * 4] green:values[5 + side * 4] blue:values[6 + side * 4] alpha:values[7 + side * 4]].CGColor;
      if (!strip.backgroundColor || !CGColorEqualToColor(strip.backgroundColor, fill)) strip.backgroundColor = fill;
      ++used;
    }
    for (NSUInteger idx = used; idx < state->strips.count; ++idx) state->strips[idx].hidden = YES;
    return;
  }
  if (state->strips.count) {
    for (CALayer* strip in state->strips) [strip removeFromSuperlayer];
    [state->strips removeAllObjects];
  }
  if (!state->sides) state->sides = [NSMutableArray array];
  const CGRect inner = CGRectMake(widths[3], widths[0], MAX(0, outer.size.width - widths[3] - widths[1]), MAX(0, outer.size.height - widths[0] - widths[2]));
  std::array<CGSize, 4> corners, insideCorners;
  const double radius = MIN(layer.cornerRadius, MIN(outer.size.width, outer.size.height) * 0.5);
  for (int corner = 0; corner < 4; ++corner) {
    corners[corner] = cssRadii ? CGSizeMake((*cssRadii)[2 * corner], (*cssRadii)[2 * corner + 1])
                              : CGSizeMake(radius, radius);
    insideCorners[corner] = CGSizeMake(MAX(0, corners[corner].width - widths[corner == 0 || corner == 3 ? 3 : 1]),
                                       MAX(0, corners[corner].height - widths[corner < 2 ? 0 : 2]));
  }
  const auto* curve = curves ? &*curves : nullptr;
  CGPathRef outsidePath = roundedPath(outer, corners, curve);
  CGMutablePathRef ring = CGPathCreateMutableCopy(outsidePath); CGPathRelease(outsidePath);
  if (inner.size.width > 0 && inner.size.height > 0) {
    CGPathRef hole = curves ? PeachInsetCssCornerPath(outer, inner, corners, *curves)
                            : roundedPath(inner, insideCorners);
    CGPathAddPath(ring, nullptr, hole);
    CGPathRelease(hole);
  }
  const CGPoint outside[] = {{0,0}, {outer.size.width,0}, {outer.size.width,outer.size.height}, {0,outer.size.height}};
  const auto inside = PeachBorderJoins(outer.size, widths, corners);
  NSUInteger used = 0;
  for (int side = 0; side < 4; ++side) {
    if (widths[side] <= 0) continue;
    CAShapeLayer* border = nil;
    if (used < state->sides.count) {
      border = state->sides[used];
    } else {
      border = [CAShapeLayer layer];
      CAShapeLayer* mask = [CAShapeLayer layer]; mask.fillRule = kCAFillRuleEvenOdd; border.mask = mask;
      [layer insertSublayer:border atIndex:unsigned(backgrounds + used)];
      [state->sides addObject:border];
    }
    border.hidden = NO;
    border.frame = outer; border.mask.frame = outer;
    border.fillColor = [NSColor colorWithSRGBRed:values[4 + side * 4] green:values[5 + side * 4] blue:values[6 + side * 4] alpha:values[7 + side * 4]].CGColor;
    CGMutablePathRef path = CGPathCreateMutable();
    CGPathMoveToPoint(path, nullptr, outside[side].x, outside[side].y);
    for (CGPoint point : {outside[(side + 1) % 4], inside[(side + 1) % 4], inside[side]}) CGPathAddLineToPoint(path, nullptr, point.x, point.y);
    CGPathCloseSubpath(path); border.path = path; CGPathRelease(path);
    ((CAShapeLayer*)border.mask).path = ring;
    ++used;
  }
  for (NSUInteger idx = used; idx < state->sides.count; ++idx) state->sides[idx].hidden = YES;
  CGPathRelease(ring);
}

@interface PeachMacMount ()
- (BOOL)performAccessibilityAction:(uint32_t)action forNode:(peach_node)node;
- (BOOL)isAccessibilityElementForNode:(peach_node)node;
- (NSAccessibilityRole)accessibilityRoleForNode:(peach_node)node;
- (NSString*)accessibilityLabelForNode:(peach_node)node;
- (NSString*)accessibilityHelpForNode:(peach_node)node;
- (NSString*)accessibilityIdentifierForNode:(peach_node)node;
- (id)accessibilityValueForNode:(peach_node)node;
- (BOOL)isAccessibilityEnabledForNode:(peach_node)node;
- (BOOL)isAccessibilitySelectedForNode:(peach_node)node;
- (BOOL)isAccessibilityExpandedForNode:(peach_node)node;
- (id)accessibilityMinValueForNode:(peach_node)node;
- (id)accessibilityMaxValueForNode:(peach_node)node;
- (BOOL)accessibilityActivatableForNode:(peach_node)node;
- (BOOL)accessibilityAdjustableForNode:(peach_node)node;
- (NSArray*)accessibilityLayerChildrenForLayer:(CALayer*)layer container:(NSView*)container parent:(id)parent;
- (BOOL)popUpMenuForNode:(peach_node)node from:(NSView*)view;
- (NSMenu*)contextMenuForNode:(peach_node)node;
- (NSMenu*)contextMenuAtEvent:(NSEvent*)event fallbackNode:(peach_node)fallback;
@end

@interface PeachMacAccessibilityElement : NSAccessibilityElement
@property(nonatomic, weak) PeachMacMount* mount;
@property(nonatomic, weak) CALayer* layer;
@property(nonatomic, weak) NSView* container;
@property(nonatomic) peach_node node;
@end

@implementation PeachMacAccessibilityElement
- (BOOL)isAccessibilityElement { return [_mount isAccessibilityElementForNode:_node]; }
- (NSAccessibilityRole)accessibilityRole { return [_mount accessibilityRoleForNode:_node]; }
- (NSString*)accessibilityRoleDescription { return NSAccessibilityRoleDescription(self.accessibilityRole, nil); }
- (NSString*)accessibilityLabel { return [_mount accessibilityLabelForNode:_node]; }
- (NSString*)accessibilityHelp { return [_mount accessibilityHelpForNode:_node]; }
- (NSString*)accessibilityIdentifier { return [_mount accessibilityIdentifierForNode:_node]; }
- (id)accessibilityValue { return [_mount accessibilityValueForNode:_node]; }
- (BOOL)isAccessibilityEnabled { return [_mount isAccessibilityEnabledForNode:_node]; }
- (BOOL)isAccessibilitySelected { return [_mount isAccessibilitySelectedForNode:_node]; }
- (BOOL)isAccessibilityExpanded { return [_mount isAccessibilityExpandedForNode:_node]; }
- (id)accessibilityMinValue { return [_mount accessibilityMinValueForNode:_node]; }
- (id)accessibilityMaxValue { return [_mount accessibilityMaxValueForNode:_node]; }
- (id)accessibilityWindow { return _container.window; }
- (id)accessibilityTopLevelUIElement { return _container.window; }
- (NSRect)accessibilityFrame {
  CALayer* layer = _layer;
  NSView* container = _container;
  NSWindow* window = container.window;
  if (!layer || !container || !window) return NSZeroRect;
  const CGRect local = [container.layer convertRect:layer.bounds fromLayer:layer];
  return [window convertRectToScreen:[container convertRect:local toView:nil]];
}
- (NSArray*)accessibilityChildren {
  CALayer* layer = _layer;
  NSView* container = _container;
  return layer && container ? [_mount accessibilityLayerChildrenForLayer:layer container:container parent:self] : @[];
}
- (NSArray*)accessibilityChildrenInNavigationOrder { return self.accessibilityChildren; }
- (id)accessibilityHitTest:(NSPoint)point {
  if (!NSPointInRect(point, self.accessibilityFrame)) return nil;
  id fallback = nil;
  for (id child in self.accessibilityChildren.reverseObjectEnumerator) {
    if (id hit = [child accessibilityHitTest:point]) {
      if ([hit isKindOfClass:PeachMacAccessibilityElement.class]) {
        PeachMacAccessibilityElement* ax = (PeachMacAccessibilityElement*)hit;
        if (![_mount accessibilityActivatableForNode:ax.node] &&
            ![_mount accessibilityAdjustableForNode:ax.node]) {
          if (!fallback) fallback = hit;
          continue;
        }
      }
      return hit;
    }
  }
  if ([_mount accessibilityActivatableForNode:_node] || [_mount accessibilityAdjustableForNode:_node])
    return self;
  return fallback ?: self;
}
- (BOOL)isAccessibilitySelectorAllowed:(SEL)selector {
  if (selector == @selector(accessibilityPerformPress)) return [_mount accessibilityActivatableForNode:_node];
  if (selector == @selector(accessibilityPerformIncrement) ||
      selector == @selector(accessibilityPerformDecrement)) return [_mount accessibilityAdjustableForNode:_node];
  return [super isAccessibilitySelectorAllowed:selector];
}
- (BOOL)accessibilityPerformPress {
  return [_mount accessibilityActivatableForNode:_node] &&
    [_mount performAccessibilityAction:PEACH_ACCESSIBILITY_ACTION_ACTIVATE forNode:_node];
}
- (BOOL)accessibilityPerformIncrement {
  return [_mount accessibilityAdjustableForNode:_node] &&
    [_mount performAccessibilityAction:PEACH_ACCESSIBILITY_ACTION_INCREMENT forNode:_node];
}
- (BOOL)accessibilityPerformDecrement {
  return [_mount accessibilityAdjustableForNode:_node] &&
    [_mount performAccessibilityAction:PEACH_ACCESSIBILITY_ACTION_DECREMENT forNode:_node];
}
@end

@interface PeachMacView ()
@property(nonatomic, weak) PeachMacMount* accessibilityMount;
@property(nonatomic) peach_node accessibilityNode;
@property(nonatomic) uint32_t peachHit;
@end

static BOOL overText;

static NSCursor* hoverCursor() { return overText ? NSCursor.IBeamCursor : NSCursor.arrowCursor; }

// each set rebuilds the cursor image when the pointer has accessibility styling, so set only a
// change; another app's cursor may show while this one was inactive, so activation sets once
static void showCursor(NSCursor* cursor) {
  static BOOL stale = YES;
  static dispatch_once_t observed;
  dispatch_once(&observed, ^{
    [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationWillBecomeActiveNotification object:nil
      queue:nil usingBlock:^(NSNotification*) { stale = YES; }];
  });
  if (!stale && NSCursor.currentCursor == cursor) return;
  stale = NO;
  [cursor set];
}

void PeachMacPointerOverText(BOOL text) {
  if (overText == text) return;
  overText = text;
  if (NSApp.active) showCursor(hoverCursor());
}

@implementation PeachMacView
- (instancetype)initWithFrame:(NSRect)frame {
  if ((self = [super initWithFrame:frame])) _peachHit = PEACH_MOUNT_HIT_SELF | PEACH_MOUNT_HIT_CHILDREN;
  return self;
}
// pointer events reach this node and its children as the core's own hit test lets them, so an
// overlay with pointerEvents none passes clicks to the native controls under it
- (NSView*)hitTest:(NSPoint)point {
  if (self.hidden || !(_peachHit & (PEACH_MOUNT_HIT_SELF | PEACH_MOUNT_HIT_CHILDREN))) return nil;
  const NSPoint local = [self convertPoint:point fromView:self.superview];
  const BOOL inside = NSPointInRect(local, self.bounds);
  if ((_peachHit & PEACH_MOUNT_HIT_CHILDREN) && (!self.clipsToBounds || inside)) {
    for (NSView* child in self.subviews.reverseObjectEnumerator) {
      NSView* target = [child hitTest:local];
      if (!target) continue;
      if (!(_peachHit & PEACH_MOUNT_HIT_CSS_POINTER_NONE)) return target;
      // native peers draw this node's surface, while mounted children can opt back in
      for (NSView* owner = target; owner && owner != self; owner = owner.superview)
        if ([owner isKindOfClass:PeachMacView.class] && static_cast<PeachMacView*>(owner).accessibilityNode &&
            static_cast<PeachMacView*>(owner).accessibilityNode != _accessibilityNode) return target;
    }
  }
  return (_peachHit & PEACH_MOUNT_HIT_SELF) && inside ? self : nil;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)wantsUpdateLayer { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
// appkit repeats cursorUpdate after every geometry change and pointer move
- (void)cursorUpdate:(NSEvent*)event { showCursor(hoverCursor()); }
- (void)mouseDown:(NSEvent*)event {
  if (![_accessibilityMount popUpMenuForNode:_accessibilityNode from:self]) [self.superview mouseDown:event];
}
- (NSMenu*)menuForEvent:(NSEvent*)event {
  if (NSMenu* menu = [_accessibilityMount contextMenuAtEvent:event fallbackNode:_accessibilityNode]) return menu;
  return [super menuForEvent:event];
}
- (void)mouseDragged:(NSEvent*)event { [self.superview mouseDragged:event]; }
- (void)mouseUp:(NSEvent*)event { [self.superview mouseUp:event]; }
- (BOOL)isAccessibilityElement {
  return _accessibilityMount ? [_accessibilityMount isAccessibilityElementForNode:_accessibilityNode] : NO;
}
- (NSAccessibilityRole)accessibilityRole {
  return _accessibilityMount ? [_accessibilityMount accessibilityRoleForNode:_accessibilityNode] : NSAccessibilityUnknownRole;
}
- (NSString*)accessibilityLabel {
  return _accessibilityMount ? [_accessibilityMount accessibilityLabelForNode:_accessibilityNode] : nil;
}
- (NSString*)accessibilityHelp {
  return _accessibilityMount ? [_accessibilityMount accessibilityHelpForNode:_accessibilityNode] : nil;
}
- (NSString*)accessibilityIdentifier {
  return _accessibilityMount ? [_accessibilityMount accessibilityIdentifierForNode:_accessibilityNode] : nil;
}
- (id)accessibilityValue {
  return _accessibilityMount ? [_accessibilityMount accessibilityValueForNode:_accessibilityNode] : nil;
}
- (BOOL)isAccessibilityEnabled {
  return _accessibilityMount ? [_accessibilityMount isAccessibilityEnabledForNode:_accessibilityNode] : YES;
}
- (BOOL)isAccessibilitySelected {
  return _accessibilityMount ? [_accessibilityMount isAccessibilitySelectedForNode:_accessibilityNode] : NO;
}
- (BOOL)isAccessibilityExpanded {
  return _accessibilityMount ? [_accessibilityMount isAccessibilityExpandedForNode:_accessibilityNode] : NO;
}
- (id)accessibilityMinValue {
  return _accessibilityMount ? [_accessibilityMount accessibilityMinValueForNode:_accessibilityNode] : nil;
}
- (id)accessibilityMaxValue {
  return _accessibilityMount ? [_accessibilityMount accessibilityMaxValueForNode:_accessibilityNode] : nil;
}
- (NSArray*)accessibilityChildren {
  NSArray* viewChildren = [super accessibilityChildren] ?: @[];
  if (!_accessibilityMount || !self.layer) return viewChildren;
  id parent = NSAccessibilityUnignoredAncestor(self);
  NSArray* layerChildren = [_accessibilityMount accessibilityLayerChildrenForLayer:self.layer container:self parent:parent];
  return layerChildren.count ? [viewChildren arrayByAddingObjectsFromArray:layerChildren] : viewChildren;
}
- (NSArray*)accessibilityChildrenInNavigationOrder {
  return _accessibilityMount ? [self accessibilityChildren] : [super accessibilityChildrenInNavigationOrder];
}
- (id)accessibilityHitTest:(NSPoint)point {
  if (_accessibilityMount && self.layer) {
    id parent = NSAccessibilityUnignoredAncestor(self);
    NSArray* layerChildren = [_accessibilityMount accessibilityLayerChildrenForLayer:self.layer container:self parent:parent];
    id fallback = nil;
    for (id child in layerChildren.reverseObjectEnumerator) {
      if (id hit = [child accessibilityHitTest:point]) {
        if ([hit isKindOfClass:PeachMacAccessibilityElement.class]) {
          PeachMacAccessibilityElement* ax = (PeachMacAccessibilityElement*)hit;
          if (![_accessibilityMount accessibilityActivatableForNode:ax.node] &&
              ![_accessibilityMount accessibilityAdjustableForNode:ax.node]) {
            if (!fallback) fallback = hit;
            continue;
          }
        }
        return hit;
      }
    }
    if (fallback) return fallback;
  }
  return [super accessibilityHitTest:point];
}
- (BOOL)isAccessibilitySelectorAllowed:(SEL)selector {
  if (selector == @selector(accessibilityPerformPress))
    return _accessibilityMount && [_accessibilityMount accessibilityActivatableForNode:_accessibilityNode];
  if (selector == @selector(accessibilityPerformIncrement) ||
      selector == @selector(accessibilityPerformDecrement))
    return _accessibilityMount && [_accessibilityMount accessibilityAdjustableForNode:_accessibilityNode];
  return [super isAccessibilitySelectorAllowed:selector];
}
- (BOOL)accessibilityPerformPress {
  return _accessibilityMount && [_accessibilityMount accessibilityActivatableForNode:_accessibilityNode] &&
    [_accessibilityMount performAccessibilityAction:PEACH_ACCESSIBILITY_ACTION_ACTIVATE forNode:_accessibilityNode];
}
- (BOOL)accessibilityPerformIncrement {
  return _accessibilityMount && [_accessibilityMount accessibilityAdjustableForNode:_accessibilityNode] &&
    [_accessibilityMount performAccessibilityAction:PEACH_ACCESSIBILITY_ACTION_INCREMENT forNode:_accessibilityNode];
}
- (BOOL)accessibilityPerformDecrement {
  return _accessibilityMount && [_accessibilityMount accessibilityAdjustableForNode:_accessibilityNode] &&
    [_accessibilityMount performAccessibilityAction:PEACH_ACCESSIBILITY_ACTION_DECREMENT forNode:_accessibilityNode];
}
@end

// a menu record's NSMenu: a tap menu opens under its trigger, a context menu at a right click.
// it reports the events native-context-menu.tsx reads
@interface PeachMacTapMenu : NSObject <NSMenuDelegate>
@property(nonatomic) BOOL disabled;
@property(nonatomic) BOOL context;
@property(nonatomic) peach_node owner;
@property(nonatomic, copy) PeachMacContainerEmit emit;
- (void)setEntries:(const std::vector<peach_container::MenuElement>&)entries;
- (NSMenu*)prepareMenu;
- (void)popUpFrom:(NSView*)view;
@end
@implementation PeachMacTapMenu {
  std::vector<peach_container::MenuElement> _entries;
}
- (void)setEntries:(const std::vector<peach_container::MenuElement>&)entries { _entries = entries; }
- (void)send:(NSString*)event payload:(NSDictionary*)payload {
  PeachMacContainerEmit emit = _emit;
  // appkit tracks the menu in a nested run loop; js hears each event after it
  if (emit) dispatch_async(dispatch_get_main_queue(), ^{ emit(event, payload); });
}
- (void)choose:(NSMenuItem*)item {
  if (item.representedObject) [self send:@"action" payload:@{@"id": item.representedObject}];
}
- (NSMenu*)prepareMenu {
  if (_emit) _emit(@"willShow", @{});
  if (_entries.empty()) return nil;
  NSMenu* menu = PeachMacMenu(_entries, self, @selector(choose:));
  menu.delegate = self;
  return menu;
}
- (void)menuWillOpen:(NSMenu*)menu {
  [self send:@"didShow" payload:@{}];
}
// appkit fires menuDidClose before invoking the chosen item's action; defer hide one turn so action arrives first
- (void)menuDidClose:(NSMenu*)menu {
  dispatch_async(dispatch_get_main_queue(), ^{
    [self send:@"willHide" payload:@{}];
    [self send:@"didHide" payload:@{}];
  });
}
- (void)popUpFrom:(NSView*)view {
  if (NSMenu* menu = [self prepareMenu]) {
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, NSHeight(view.bounds) + 4) inView:view];
  }
}
@end

@interface PeachMacClipHost : PeachMacView
@end
@implementation PeachMacClipHost
- (NSView*)hitTest:(NSPoint)point {
  NSView* child = self.subviews.firstObject;
  if (self.hidden || !child) return nil;
  const NSPoint local = [self convertPoint:point fromView:self.superview];
  if (self.clipsToBounds && !NSPointInRect(local, self.bounds)) return nil;
  const NSPoint mapped = [child.layer convertPoint:local fromLayer:self.layer];
  return [child hitTest:[child convertPoint:mapped toView:self]];
}
@end

@interface PeachMacScroll : NSScrollView
@property(nonatomic) peach_core* core;
@property(nonatomic) peach_node node;
@property(nonatomic) peach_surface surface;
@property(nonatomic) BOOL mounting;
@property(nonatomic) BOOL mounted;
@property(nonatomic) BOOL suppressScrollerFlash;
@property(nonatomic) BOOL enabled;
@property(nonatomic) BOOL horizontal;
@property(nonatomic) BOOL css;
@property(nonatomic) uint32_t cssAxes;
@property(nonatomic) NSPoint mountedOffset;
@property(nonatomic) NSPoint appliedContentShift;
@property(nonatomic) NSPoint mountTravel;
- (void)seekEnd;
- (void)seekFrame;
- (void)endSeek;
- (void)resetForPool;
@end

@interface PeachMacMount ()
- (void)seekStarted:(PeachMacScroll*)scroll;
- (void)seekEnded:(PeachMacScroll*)scroll;
@end

@interface PeachMacScrollDocument : PeachMacView
@end
@implementation PeachMacScrollDocument
- (void)prepareContentInRect:(NSRect)rect {
  PeachMacScroll* scroll = (PeachMacScroll*)self.enclosingScrollView;
  const NSRect visible = scroll.documentVisibleRect;
  const BOOL horizontal = scroll.horizontal;
  // keep a viewport of overdraw so appkit can scroll retained layers between preparations.
  const NSRect overdraw = NSInsetRect(visible, horizontal ? -NSWidth(visible) * .5 : 0,
      horizontal ? 0 : -NSHeight(visible) * .5);
  [super prepareContentInRect:NSUnionRect(rect, NSIntersectionRect(self.bounds, overdraw))];
}
@end

@implementation PeachMacScroll {
  NSPoint _reportedContentOffset;
  CFTimeInterval _reportTime;
  BOOL _seeking;
  NSTimer* _wheelEnd;
  CFTimeInterval _coastTime;
  double _seekPosition, _seekShown;
  double _dragTravel, _dragStart, _coastVelocity;
  CFTimeInterval _lastUserScrollTime;
  BOOL _liveScroll, _coasting, _suppressMomentum, _forwardWheel, _scrollerReflectionPending;
}
+ (BOOL)isCompatibleWithResponsiveScrolling { return YES; }
- (instancetype)initWithFrame:(NSRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.wantsLayer = YES;
    self.drawsBackground = NO;
    self.borderType = NSNoBorder;
    self.scrollerStyle = NSScrollerStyleOverlay;
    self.automaticallyAdjustsContentInsets = NO;
    self.contentView.clipsToBounds = YES;
    self.contentView.postsBoundsChangedNotifications = YES;
    self.documentView = [PeachMacScrollDocument new];
    self.documentView.wantsLayer = YES;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(moved:) name:NSViewBoundsDidChangeNotification object:self.contentView];
    [center addObserver:self selector:@selector(began:) name:NSScrollViewWillStartLiveScrollNotification object:self];
    [center addObserver:self selector:@selector(ended:) name:NSScrollViewDidEndLiveScrollNotification object:self];
  }
  return self;
}
- (void)dealloc {
  [_wheelEnd invalidate];
  [NSNotificationCenter.defaultCenter removeObserver:self];
}
- (void)resetForPool {
  [self endSeek];
  [_wheelEnd invalidate];
  _wheelEnd = nil;
  _core = nullptr;
  _node = 0;
  _surface = 0;
  _mounted = NO;
  _mounting = NO;
  _liveScroll = NO;
  _coasting = NO;
  _suppressMomentum = NO;
  _forwardWheel = NO;
  _scrollerReflectionPending = NO;
  _suppressScrollerFlash = NO;
  _reportedContentOffset = NSZeroPoint;
  _appliedContentShift = NSZeroPoint;
  _mountedOffset = NSZeroPoint;
  _mountTravel = NSZeroPoint;
  _lastUserScrollTime = 0;
  self.contentInsets = NSEdgeInsetsZero;
  self.scrollerInsets = NSEdgeInsetsZero;
  self.hidden = NO;
  self.alphaValue = 1;
  self.layer.opacity = 1;
  self.layer.transform = CATransform3DIdentity;
  NSView* doc = self.documentView;
  if (doc) {
    for (NSView* sub in [doc.subviews copy]) [sub removeFromSuperview];
    doc.layer.sublayers = nil;
    doc.frame = NSZeroRect;
  }
  [self.contentView scrollToPoint:NSZeroPoint];
}
- (void)viewWillMoveToWindow:(NSWindow*)window {
  if (!window) {
    [self endSeek];
    [_wheelEnd invalidate];
    _wheelEnd = nil;
    _liveScroll = NO;
  }
  [super viewWillMoveToWindow:window];
}
- (double)along:(NSPoint)point { return _horizontal ? point.x : point.y; }
- (double)position { return [self along:self.contentView.bounds.origin]; }
- (double)endOffset {
  const NSSize content = self.documentView.frame.size, viewport = self.contentView.bounds.size;
  return std::max(0.0, _horizontal ? content.width - viewport.width : content.height - viewport.height);
}
- (void)report:(peach_scroll_phase)phase source:(peach_scroll_source)source {
  if (_mounting || !_core) return;
  const NSPoint point = self.contentView.bounds.origin;
  const NSPoint previous = std::exchange(_reportedContentOffset, point);
  const NSPoint mountTravel = std::exchange(_mountTravel, NSZeroPoint);
  const double now = CACurrentMediaTime();
  NSPoint velocity{};
  if (phase == PEACH_SCROLL_MOVED && source == PEACH_SCROLL_USER) {
    // a list requests the rows a scroll is about to reach from its velocity, at most a viewport of them
    const NSSize viewport = self.contentView.bounds.size;
    const double elapsed = std::max(now - _reportTime, 1.0 / std::max<NSInteger>(60, self.window.screen.maximumFramesPerSecond));
    velocity = {std::clamp(point.x - previous.x - mountTravel.x, -viewport.width, viewport.width) / elapsed,
                std::clamp(point.y - previous.y - mountTravel.y, -viewport.height, viewport.height) / elapsed};
  }
  _reportTime = now;
  // appkit can deliver wheel movement before the list's new anchor has mounted.
  const peach_core_impl::HostScrollProjection projection{
    {_appliedContentShift.x, _appliedContentShift.y}, !NSEqualPoints(previous, point)
  };
  peach_core_impl::reportHostScroll(_core, _surface, _node, phase, point.x, point.y, velocity.x, velocity.y,
      now * 1000, source, nullptr, _css || !_mounted ? nullptr : &projection);
}
- (void)flushPendingScrollerReflection {
  if (!_scrollerReflectionPending) return;
  _scrollerReflectionPending = NO;
  [super reflectScrolledClipView:self.contentView];
}
- (void)reflectScrolledClipView:(NSClipView*)clipView {
  // programmatic layout and bottom-following must not flash hidden overlay scrollers
  const BOOL userRecentlyScrolled = _liveScroll || _coasting || _seeking ||
      (_lastUserScrollTime > 0 && CACurrentMediaTime() - _lastUserScrollTime < 1.5);
  if ((_mounting || _suppressScrollerFlash) && !userRecentlyScrolled &&
      self.scrollerStyle == NSScrollerStyleOverlay) {
    _scrollerReflectionPending = YES;
    return;
  }
  _scrollerReflectionPending = NO;
  [super reflectScrolledClipView:clipView];
}
// appkit picks the knob for the window's appearance, which a page's own background can contradict
- (void)matchKnobToBackground {
  NSScrollerKnobStyle knob = NSScrollerKnobStyleDefault;
  for (CALayer* layer = self.layer; layer; layer = layer.superlayer) {
    CALayer* fill = objc_getAssociatedObject(layer, &scrollFillKey) ?: layer;
    const CGColorRef painted = fill.backgroundColor;
    if (!painted || CGColorGetAlpha(painted) < 0.9) continue;
    NSColor* color = [[NSColor colorWithCGColor:painted] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    const double brightness = 0.2126 * color.redComponent + 0.7152 * color.greenComponent + 0.0722 * color.blueComponent;
    knob = brightness > 0.5 ? NSScrollerKnobStyleDark : NSScrollerKnobStyleLight;
    break;
  }
  if (self.scrollerKnobStyle != knob) self.scrollerKnobStyle = knob;
}
- (void)flashScrollers {
  [self matchKnobToBackground];
  [self flushPendingScrollerReflection];
  [super flashScrollers];
}
- (void)moved:(NSNotification*)notification {
  // a css box scrolls only along its user axes; AppKit may move the others, so they return
  if (_css && !_mounting) {
    NSPoint point = self.contentView.bounds.origin;
    if (!(_cssAxes & kScrollCssUserX)) point.x = _mountedOffset.x;
    if (!(_cssAxes & kScrollCssUserY)) point.y = _mountedOffset.y;
    if (!NSEqualPoints(point, self.contentView.bounds.origin)) {
      _mounting = YES;
      [self.contentView scrollToPoint:point];
      [self reflectScrolledClipView:self.contentView];
      _mounting = NO;
    }
  }
  [self report:PEACH_SCROLL_MOVED source:_liveScroll || _coasting ? PEACH_SCROLL_USER : PEACH_SCROLL_PROGRAMMATIC];
  // appkit shows the new offset this turn, so rows it reveals that are not mounted yet render in it too
  if (!_mounting && _core && peach_list_scroll_needs_refill(_core, _node) &&
      [NSApp.delegate respondsToSelector:@selector(drawScrolledRows)])
    [NSApp.delegate performSelector:@selector(drawScrolledRows)];
}
- (void)joinEnd {
  if (!_css && peach_list_scroll_joins_end(_core, _node, [self position], _dragTravel))
    [self seekEnd];
}
- (void)began:(NSNotification*)notification {
  if (_liveScroll) return;
  [self endSeek];
  _liveScroll = YES;
  _lastUserScrollTime = CACurrentMediaTime();
  [self matchKnobToBackground];
  [self flushPendingScrollerReflection];
  _dragTravel = 0;
  _dragStart = [self position];
  [self report:PEACH_SCROLL_DRAG_BEGAN source:PEACH_SCROLL_USER];
}
- (void)ended:(NSNotification*)notification {
  if (!_liveScroll || _wheelEnd) return;
  [self report:PEACH_SCROLL_DRAG_ENDED source:PEACH_SCROLL_USER];
  _liveScroll = NO;
  _lastUserScrollTime = CACurrentMediaTime();
  if (!_dragTravel) _dragTravel = [self position] - _dragStart;
  if (!_coasting) [self joinEnd];
}
- (void)discreteWheel {
  if (_wheelEnd) {
    _wheelEnd.fireDate = [NSDate dateWithTimeIntervalSinceNow:0.1];
    return;
  }
  // appkit can apply unphased wheel motion after scrollWheel returns.
  [self began:nil];
  __weak PeachMacScroll* weakSelf = self;
  _wheelEnd = [NSTimer timerWithTimeInterval:0.1 repeats:NO block:^(NSTimer*) {
    PeachMacScroll* owner = weakSelf;
    if (!owner) return;
    owner->_wheelEnd = nil;
    [owner ended:nil];
  }];
  [NSRunLoop.mainRunLoop addTimer:_wheelEnd forMode:NSRunLoopCommonModes];
}
- (void)scrollWheel:(NSEvent*)event {
  const auto phase = event.phase;
  const auto momentum = event.momentumPhase;
  const BOOL discrete = momentum == NSEventPhaseNone && phase == NSEventPhaseNone;
  if (discrete || phase == NSEventPhaseBegan) {
    _forwardWheel = NO;
    if (self.enclosingScrollView) {
      // appkit can capture the gesture in a nested view with no range along its axis.
      const BOOL horizontal = std::abs(event.scrollingDeltaX) > std::abs(event.scrollingDeltaY);
      const NSSize content = self.documentView.frame.size, viewport = self.contentView.bounds.size;
      const uint32_t axis = horizontal ? kScrollCssUserX : kScrollCssUserY;
      const BOOL enabled = _css ? (_cssAxes & axis) != 0 : horizontal == _horizontal;
      const BOOL hasRange = horizontal ? content.width > viewport.width : content.height > viewport.height;
      _forwardWheel = !enabled || !hasRange;
    }
  } else if (phase == NSEventPhaseMayBegin) {
    _forwardWheel = NO;
  }
  if (!_enabled || _forwardWheel) { [self.nextResponder scrollWheel:event]; return; }
  _lastUserScrollTime = CACurrentMediaTime();
  [self flushPendingScrollerReflection];
  if (!discrete && _wheelEnd) {
    [_wheelEnd invalidate];
    _wheelEnd = nil;
    [self ended:nil];
  }
  if (momentum == NSEventPhaseNone) {
    [self endSeek];
    if (_coasting) {
      [self report:PEACH_SCROLL_MOMENTUM_ENDED source:PEACH_SCROLL_USER];
      _coasting = NO;
    }
    _suppressMomentum = NO;
  } else if (_seeking || _suppressMomentum) {
    _suppressMomentum = momentum != NSEventPhaseEnded && momentum != NSEventPhaseCancelled;
    return;
  }
  if (momentum == NSEventPhaseBegan) {
    _coasting = YES;
    _coastTime = event.timestamp;
    _coastVelocity = 0;
    [self report:PEACH_SCROLL_MOMENTUM_BEGAN source:PEACH_SCROLL_USER];
  }
  if (discrete) [self discreteWheel];
  const double before = [self position];
  const double input = _horizontal ? event.scrollingDeltaX : event.scrollingDeltaY;
  if (input && _liveScroll && momentum == NSEventPhaseNone) _dragTravel = -input;
  [super scrollWheel:event];
  const double travel = [self position] - before;
  if (travel && momentum == NSEventPhaseNone) _dragTravel = travel;
  if (_coasting && event.timestamp > _coastTime) {
    _coastVelocity = travel / std::max(event.timestamp - _coastTime, 1.0 / 120);
    _coastTime = event.timestamp;
  }
  if (momentum == NSEventPhaseEnded || momentum == NSEventPhaseCancelled) {
    [self report:PEACH_SCROLL_MOMENTUM_ENDED source:PEACH_SCROLL_USER];
    _coasting = NO;
    [self joinEnd];
  }
}
- (PeachMacMount*)mount {
  return static_cast<PeachMacView*>(self.documentView).accessibilityMount;
}
- (void)seekEnd {
  if (_seeking || !self.window) return;
  _lastUserScrollTime = CACurrentMediaTime();
  [self flushPendingScrollerReflection];
  const double velocity = _coasting ? _coastVelocity : 0;
  if (_coasting) {
    [self report:PEACH_SCROLL_MOMENTUM_ENDED source:PEACH_SCROLL_USER];
    _coasting = NO;
    _suppressMomentum = YES;
  }
  _seekPosition = _seekShown = [self position];
  peach_list_scroll_seek(_core, _node, velocity);
  _seeking = YES;
  [[self mount] seekStarted:self];
}
- (void)seekFrame {
  _seekPosition += [self position] - _seekShown;
  const int state = peach_list_scroll_seek_frame(_core, _node, [self endOffset], &_seekPosition);
  if (state) {
    NSPoint point = self.contentView.bounds.origin;
    const CGFloat scale = self.window.backingScaleFactor;
    (_horizontal ? point.x : point.y) = state == 1 ? std::round(_seekPosition * scale) / scale : _seekPosition;
    [self.contentView scrollToPoint:point];
    [self reflectScrolledClipView:self.contentView];
    _seekShown = [self position];
  }
  if (state != 1) [self endSeek];
}
- (void)endSeek {
  if (!_seeking) return;
  _seeking = NO;
  [[self mount] seekEnded:self];
  peach_list_scroll_seek_stop(_core, _node);
  [self report:PEACH_SCROLL_MOMENTUM_ENDED source:PEACH_SCROLL_PROGRAMMATIC];
}
@end

using peach::core_calls::ScrollCommand;

@interface PeachMacTable : NSTableView <NSTableViewDataSource, NSTableViewDelegate>
@property(nonatomic, weak) PeachMacMount* owner;
@property(nonatomic) peach_core* core;
@property(nonatomic) peach_node node;
@property(nonatomic) peach_surface surface;
@property(nonatomic, copy) void (^emit)(NSString*, NSDictionary*);
- (void)configure:(const peach_container::MacTableList&)spec;
- (void)mountIn:(NSView*)host;
- (void)placeRow:(peach_node)row index:(uint32_t)index frame:(NSRect)frame;
- (BOOL)selectable:(NSInteger)row;
- (void)updateSelectedTextContrast;
@end

static NSString* axComputed(peach_core* core, peach_node node, size_t (*read)(peach_core*, peach_node, char*, size_t));

static void emphasizeTableText(CALayer* layer, BOOL emphasized) {
  if ([layer isKindOfClass:PeachMacParagraphLayer.class])
    ((PeachMacParagraphLayer*)layer).tableRowEmphasized = emphasized;
  for (CALayer* child in layer.sublayers) emphasizeTableText(child, emphasized);
}

@interface PeachMacTableCell : NSTableCellView
@property(nonatomic) peach_core* core;
@property(nonatomic) peach_node node;
- (void)updateTextContrast;
@end
@implementation PeachMacTableCell
- (BOOL)isFlipped { return YES; }
- (void)updateTextContrast {
  emphasizeTableText(self.subviews.firstObject.layer, self.backgroundStyle == NSBackgroundStyleEmphasized);
}
- (void)setBackgroundStyle:(NSBackgroundStyle)style {
  const BOOL changed = self.backgroundStyle != style;
  [super setBackgroundStyle:style];
  if (changed) [self updateTextContrast];
}
- (NSString*)accessibilityLabel { return _node ? axComputed(_core, _node, peach_accessibility_label) : nil; }
- (NSArray*)accessibilityChildren { return NSAccessibilityUnignoredChildren(self.subviews); }
- (PeachMacTable*)table {
  NSView* view = self.superview;
  while (view && ![view isKindOfClass:PeachMacTable.class]) view = view.superview;
  return (PeachMacTable*)view;
}
// a cell's press selects its row as a click does; appkit still answers the caller -25205
- (BOOL)accessibilityPerformPress {
  PeachMacTable* table = self.table;
  const NSInteger row = [table rowForView:self];
  if (![table selectable:row]) return NO;
  [table selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)row] byExtendingSelection:NO];
  return YES;
}
@end

@implementation PeachMacTable {
  std::vector<peach_container::MacTableList::Row> _rows;
  // the rows appkit shows; none until the first load
  std::optional<std::vector<peach_container::MacTableList::Row>> _shown;
  std::optional<std::string> _controlledKey, _selection;
  std::optional<std::string> _scrubKey;
  std::vector<CGFloat> _heights;
  CGFloat _estimate;
  NSPoint _scrubPoint;
  NSTimer* _scrubTimer;
  BOOL _controlled, _animated, _reload, _applying, _forwarding, _selectionScheduled;
  BOOL _scrubbing;
}
- (instancetype)initWithFrame:(NSRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.headerView = nil;
    self.style = NSTableViewStyleSourceList;
    self.backgroundColor = NSColor.clearColor;
    self.intercellSpacing = NSZeroSize;
    self.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
    self.verticalMotionCanBeginDrag = NO;
    [self addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"row"]];
    self.dataSource = self;
    self.delegate = self;
    self.target = self;
    self.doubleAction = @selector(doubleClick:);
  }
  return self;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (NSView*)hitTest:(NSPoint)point {
  NSView* hit = [super hitTest:point];
  for (NSView* view = hit; view && view != self; view = view.superview)
    if ([view isKindOfClass:NSControl.class] || [view isKindOfClass:NSScrollView.class]) return hit;
  return hit ? self : nil;
}
// hit testing hands a row's clicks to the table, so menuForEvent finds the cell content's context menu
- (NSMenu*)menuForEvent:(NSEvent*)event {
  if (NSMenu* menu = [_owner contextMenuAtEvent:event fallbackNode:0]) return menu;
  for (NSView* view = [super hitTest:[self.superview convertPoint:event.locationInWindow fromView:nil]];
       view && view != self; view = view.superview) {
    if ([view isKindOfClass:PeachMacView.class]) {
      if (NSMenu* menu = [_owner contextMenuForNode:static_cast<PeachMacView*>(view).accessibilityNode]) return menu;
    }
  }
  return [super menuForEvent:event];
}
- (void)configure:(const peach_container::MacTableList&)spec {
  if (spec.rows && _rows != *spec.rows) { _rows = *spec.rows; _reload = YES; }
  _estimate = spec.estimatedRowHeight;
  const NSTableViewStyle style = spec.plain ? NSTableViewStylePlain : NSTableViewStyleSourceList;
  if (self.style != style) {
    self.style = style;
    self.backgroundColor = NSColor.clearColor;
  }
  _controlled = spec.controlled;
  _controlledKey = spec.selectedKey;
  _animated = spec.animated;
}
- (BOOL)selectable:(NSInteger)row {
  return row >= 0 && size_t(row) < _rows.size() && _rows[row].selectable;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView*)tableView { return _rows.size(); }
- (BOOL)tableView:(NSTableView*)tableView shouldSelectRow:(NSInteger)row {
  return [self selectable:row];
}
- (CGFloat)tableView:(NSTableView*)tableView heightOfRow:(NSInteger)row {
  peach_list_item_record record{};
  if (peach_list_item_read(_core, _node, (uint32_t)row, &record) == PEACH_OK && record.frame.height > 0)
    return record.frame.height;
  return _estimate;
}
- (void)attach:(peach_node)row frame:(NSRect)frame cell:(PeachMacTableCell*)cell {
  NSView* content = [_owner view:row];
  if (!cell) return;
  cell.core = _core;
  cell.node = row;
  if (!content) return;
  if (content.superview != cell) {
    for (NSView* child in cell.subviews.copy) [child removeFromSuperview];
    [cell addSubview:content];
    [cell updateTextContrast];
  }
  frame.origin.x -= NSMinX([self rectOfColumn:0]);
  frame.origin.y = 0;
  if (!NSEqualRects(content.frame, frame)) content.frame = frame;
}
- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row {
  PeachMacTableCell* cell = [self makeViewWithIdentifier:column.identifier owner:self];
  if (!cell) {
    cell = [PeachMacTableCell new];
    cell.identifier = column.identifier;
  }
  peach_list_item_record record{};
  if (peach_list_item_read(_core, _node, (uint32_t)row, &record) == PEACH_OK && record.row) {
    const auto& f = record.frame;
    [self attach:record.row frame:NSMakeRect(f.x, f.y, f.width, f.height) cell:cell];
  } else {
    cell.node = 0;
    for (NSView* child in cell.subviews.copy) [child removeFromSuperview];
  }
  return cell;
}
- (void)placeRow:(peach_node)row index:(uint32_t)index frame:(NSRect)frame {
  if (index >= _heights.size()) return;
  if (_heights[index] != frame.size.height) {
    _heights[index] = frame.size.height;
    [self noteHeightOfRowsWithIndexesChanged:[NSIndexSet indexSetWithIndex:index]];
  }
  [self attach:row frame:frame cell:(PeachMacTableCell*)[self viewAtColumn:0 row:index makeIfNecessary:NO]];
}
- (void)mountIn:(NSView*)host {
  if (!host) return;
  _applying = YES;
  if (self.superview != host) [host addSubview:self];
  if (!NSEqualRects(self.frame, host.bounds)) self.frame = host.bounds;
  NSTableColumn* column = self.tableColumns.firstObject;
  if (column.width != NSWidth(host.bounds)) column.width = NSWidth(host.bounds);
  if (_reload) {
    _reload = NO;
    [self showRows];
  }
  _applying = NO;
  if (!_selectionScheduled) [self applySelection];
}
- (void)updateSelectedTextContrast {
  const NSInteger row = self.selectedRow;
  if (row >= 0)
    [(PeachMacTableCell*)[self viewAtColumn:0 row:row makeIfNecessary:NO] updateTextContrast];
}
// keyed edits reach appkit as row inserts, moves and removes, so surviving rows keep their views,
// cached heights and selection; keys that do not identify rows reload
- (void)showRows {
  const auto reload = [&] {
    _heights.assign(_rows.size(), 0);
    [self reloadData];
  };
  const auto shown = std::move(_shown);
  _shown = _rows;
  if (!shown) return reload();
  std::unordered_set<std::string_view> wanted, had;
  for (const auto& row : _rows) wanted.insert(row.key);
  for (const auto& row : *shown) had.insert(row.key);
  if (wanted.size() != _rows.size() || had.size() != shown->size()) return reload();
  NSMutableIndexSet* removed = [NSMutableIndexSet indexSet];
  NSMutableIndexSet* inserted = [NSMutableIndexSet indexSet];
  std::vector<std::string_view> keys;
  std::vector<CGFloat> heights;
  for (size_t index = 0; index < shown->size(); ++index) {
    if (!wanted.contains((*shown)[index].key)) [removed addIndex:index];
    else {
      keys.push_back((*shown)[index].key);
      heights.push_back(index < _heights.size() ? _heights[index] : 0);
    }
  }
  const BOOL animate = _animated && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
  if (animate) {
    [CATransaction begin];
    [CATransaction setDisableActions:NO];
  }
  [NSAnimationContext beginGrouping];
  NSAnimationContext.currentContext.duration = animate ? 0.2 : 0;
  NSAnimationContext.currentContext.allowsImplicitAnimation = animate;
  [self beginUpdates];
  [self removeRowsAtIndexes:removed withAnimation:animate
      ? (NSTableViewAnimationEffectFade | NSTableViewAnimationSlideUp)
      : NSTableViewAnimationEffectNone];
  size_t at = 0;
  for (const auto& row : _rows) {
    if (!had.contains(row.key)) continue;
    if (keys[at] != row.key) {
      const size_t from = std::find(keys.begin() + at, keys.end(), row.key) - keys.begin();
      [self moveRowAtIndex:from toIndex:at];
      std::rotate(keys.begin() + at, keys.begin() + from, keys.begin() + from + 1);
      std::rotate(heights.begin() + at, heights.begin() + from, heights.begin() + from + 1);
    }
    ++at;
  }
  for (size_t index = 0; index < _rows.size(); ++index) {
    if (had.contains(_rows[index].key)) continue;
    [inserted addIndex:index];
    heights.insert(heights.begin() + index, 0);
  }
  [self insertRowsAtIndexes:inserted withAnimation:animate
      ? (NSTableViewAnimationEffectFade | NSTableViewAnimationSlideDown)
      : NSTableViewAnimationEffectNone];
  [self endUpdates];
  [NSAnimationContext endGrouping];
  if (animate) [CATransaction commit];
  _heights = std::move(heights);
}
- (void)applySelection {
  _applying = YES;
  const auto& key = _scrubbing ? _scrubKey : _controlled ? _controlledKey : _selection;
  const NSInteger selected = self.selectedRow;
  if (key && (selected < 0 || size_t(selected) >= _rows.size() ||
      _rows[selected].key != *key)) {
    const auto row = std::find_if(_rows.begin(), _rows.end(), [&](const auto& row) {
      return row.selectable && row.key == *key;
    });
    if (row == _rows.end()) [self deselectAll:nil];
    else [self selectRowIndexes:[NSIndexSet indexSetWithIndex:(row - _rows.begin())] byExtendingSelection:NO];
  } else if (!key && selected >= 0) [self deselectAll:nil];
  if (!_scrubbing) _selection = key;
  _applying = NO;
}
- (void)publishSelection {
  if (_applying || _selectionScheduled) return;
  _selectionScheduled = YES;
  __weak PeachMacTable* weak = self;
  // appkit may be inside its mouse tracking loop when it notifies the delegate.
  CFRunLoopRef loop = CFRunLoopGetMain();
  CFRunLoopPerformBlock(loop, kCFRunLoopCommonModes, ^{
    PeachMacTable* table = weak;
    if (!table) return;
    table->_selectionScheduled = NO;
    if (!table.window) return;
    const NSInteger row = table.selectedRow;
    if ([table selectable:row] && table->_selection != table->_rows[row].key) {
      table->_selection = table->_rows[row].key;
      if (table->_emit) table->_emit(@"select", @{@"index": @(row), @"key": MacRecordString(*table->_selection)});
    }
    if (table->_controlled && !table->_scrubbing) [table applySelection];
  });
  CFRunLoopWakeUp(loop);
}
- (void)tableViewSelectionIsChanging:(NSNotification*)notification {
  if (!_scrubbing) [self publishSelection];
}
- (void)tableViewSelectionDidChange:(NSNotification*)notification {
  if (_applying || _scrubbing) return;
  [self publishSelection];
}
- (peach_node)hit:(NSEvent*)event {
  NSPoint pt = [_owner.root convertPoint:event.locationInWindow fromView:nil];
  return peach_mount_hit_test_in_root(_core, _surface, _node, pt.x, pt.y);
}
- (void)doubleClick:(id)sender {
  NSEvent* event = NSApp.currentEvent;
  if (_emit && event && [self selectable:self.clickedRow]) {
    const peach_node target = [self hit:event];
    if (target) _emit(@"doubleClick", @{@"target": @(target)});
  }
}
- (BOOL)trackScrubScrolling:(BOOL)scrolling {
  NSRect visible = self.visibleRect;
  if (NSIsEmptyRect(visible)) return NO;
  NSPoint point = [self convertPoint:_scrubPoint fromView:nil];
  const CGFloat edge = std::min<CGFloat>(48, NSHeight(visible) / 3);
  BOOL scrolled = NO;
  if (scrolling) {
    const CGFloat y = std::clamp(point.y, NSMinY(visible), NSMaxY(visible));
    const CGFloat speed = (std::max<CGFloat>(0, y - NSMaxY(visible) + edge) -
                           std::max<CGFloat>(0, NSMinY(visible) + edge - y)) / edge;
    if (speed) {
      NSScrollView* scroll = self.enclosingScrollView;
      NSClipView* clip = scroll.contentView;
      NSRect bounds = clip.bounds;
      const CGFloat before = bounds.origin.y;
      bounds.origin.y += 12 * speed;
      [clip scrollToPoint:[clip constrainBoundsRect:bounds].origin];
      scrolled = before != NSMinY(clip.bounds);
      if (scrolled) {
        [scroll reflectScrolledClipView:clip];
        visible = self.visibleRect;
        point = [self convertPoint:_scrubPoint fromView:nil];
      }
    }
  }
  point.x = NSMidX(visible);
  point.y = std::clamp(point.y, NSMinY(visible), NSMaxY(visible) - std::min<CGFloat>(1, NSHeight(visible)));
  const NSInteger row = [self rowAtPoint:point];
  if ([self selectable:row] && _scrubKey != _rows[row].key) {
    _scrubKey = _rows[row].key;
    [self selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    [self publishSelection];
  }
  return scrolled;
}
- (void)stopScrubTimer {
  [_scrubTimer invalidate];
  _scrubTimer = nil;
}
- (void)dealloc { [_scrubTimer invalidate]; }
- (void)scrubFrame {
  if (![self trackScrubScrolling:YES]) [self stopScrubTimer];
}
- (void)viewWillMoveToWindow:(NSWindow*)window {
  if (!window) {
    [self stopScrubTimer];
    _scrubbing = NO;
    _scrubKey.reset();
  }
  [super viewWillMoveToWindow:window];
}
- (void)mouseDown:(NSEvent*)event {
  const NSInteger row = [self rowAtPoint:[self convertPoint:event.locationInWindow fromView:nil]];
  const auto hit = [self hit:event];
  peach_dom_route_step step;
  _forwarding = ![self selectable:row] || (hit &&
    peach_dom_route(_core, hit, PEACH_DOM_CLICK, PEACH_DOM_ROUTE_BUBBLES | PEACH_DOM_ROUTE_REACT, &step, 1, 0));
  if (_forwarding) [_owner.root mouseDown:event];
  else if (self.style == NSTableViewStyleSourceList && event.clickCount == 1 &&
           !(event.modifierFlags & (NSEventModifierFlagShift | NSEventModifierFlagControl |
                                    NSEventModifierFlagOption | NSEventModifierFlagCommand))) {
    [self.window makeFirstResponder:self];
    _scrubbing = YES;
    _scrubPoint = event.locationInWindow;
    _scrubKey = _rows[row].key;
    [self selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    [self publishSelection];
  } else [super mouseDown:event];
}
- (void)mouseDragged:(NSEvent*)event {
  if (_forwarding) [_owner.root mouseDragged:event];
  else if (_scrubbing) {
    _scrubPoint = event.locationInWindow;
    [self trackScrubScrolling:NO];
    if (!_scrubTimer) {
      __weak PeachMacTable* weak = self;
      _scrubTimer = [NSTimer timerWithTimeInterval:1.0 / 60 repeats:YES
          block:^(NSTimer*) { [weak scrubFrame]; }];
      [NSRunLoop.mainRunLoop addTimer:_scrubTimer forMode:NSRunLoopCommonModes];
    }
  } else [super mouseDragged:event];
}
- (void)mouseUp:(NSEvent*)event {
  if (_forwarding) [_owner.root mouseUp:event];
  else if (_scrubbing) {
    _scrubPoint = event.locationInWindow;
    [self trackScrubScrolling:NO];
    [self stopScrubTimer];
    _scrubbing = NO;
    _scrubKey.reset();
    [self publishSelection];
  } else [super mouseUp:event];
  _forwarding = NO;
}
@end

// a box mounted without a layer: its children join `host` with `origin` added to their place
struct PeachMacElided { uint32_t host; CGPoint origin; };

static char peachScrollAccessibilityContext;

struct PeachZSpan {
  CGFloat minZ = 0.0;
  CGFloat maxZ = 0.0;
};

// separate sibling planes in Core Animation when any sibling tilts out of z=0,
// so 3D perspective never intersects earlier backdrops or pokes past later overlays
static PeachZSpan sync3DLayerDepths(CALayer* layer) {
  NSArray<CALayer*>* sublayers = layer.sublayers;
  const bool preserves3D = [layer isKindOfClass:CATransformLayer.class];
  CGFloat childMin = 0.0;
  CGFloat childMax = 0.0;
  if (sublayers.count > 0) {
    std::vector<PeachZSpan> spans;
    spans.reserve(sublayers.count);
    bool anyDepth = false;
    bool anyZ = false;
    for (CALayer* child in sublayers) {
      const PeachZSpan s = sync3DLayerDepths(child);
      spans.push_back(s);
      if (s.maxZ - s.minZ > 1e-3) anyDepth = true;
      if (child.zPosition != 0.0) anyZ = true;
    }
    if (preserves3D) {
      for (NSUInteger i = 0; i < sublayers.count; ++i) {
        const CGFloat z = sublayers[i].zPosition;
        childMin = std::min(childMin, z + spans[i].minZ);
        childMax = std::max(childMax, z + spans[i].maxZ);
      }
    } else if (anyDepth || anyZ) {
      CGFloat cursor = 0.0;
      for (NSUInteger i = 0; i < sublayers.count; ++i) {
        CALayer* child = sublayers[i];
        const PeachZSpan s = spans[i];
        const bool tilted = (s.maxZ - s.minZ > 1e-3);
        const CGFloat target = tilted ? (cursor - s.minZ + 4.0) : cursor;
        if (child.zPosition != target) child.zPosition = target;
        if (tilted) cursor = target + s.maxZ + 4.0;
        childMin = std::min(childMin, target + s.minZ);
        childMax = std::max(childMax, target + s.maxZ);
      }
    }
  }
  const CATransform3D t = CATransform3DConcat(layer.sublayerTransform, layer.transform);
  const CGFloat own =
      (std::abs(t.m13) > 1e-6 || std::abs(t.m23) > 1e-6)
          ? 0.5 * (layer.bounds.size.width * std::abs(t.m13) +
                   layer.bounds.size.height * std::abs(t.m23))
          : 0.0;
  return {childMin - own, childMax + own};
}

@implementation PeachMacMount {
  NSHashTable<PeachMacScroll*>* _seeking;
  NSView* _windowBackdrop;
  __weak NSView* _backdropSource;
  __weak CALayer* _backdropPaint;
  bool _has3DDepth;
  peach_core* _core;
  peach_surface _surface;
  LayerTree _tree;
  std::unordered_map<uint32_t, peach_node> _nodes;
  std::unordered_map<uint32_t, PeachMacElided> _elided;
  std::vector<ScrollCommand> _scrollCommands;
  NSMutableDictionary<NSNumber*, NSView*>* _views;
  std::unordered_map<peach_node, __unsafe_unretained NSView*> _viewIndex;
  const std::unordered_set<const void*>* _retiringViews;
  std::unordered_map<peach_node, NSView*> _clipHosts;
  std::unordered_map<peach_node, CALayer*> _layers;
  std::unordered_map<peach_node, CALayer*> _clipLayers;
  std::unordered_set<peach_node> _presentedContent;
  NSMutableDictionary<NSNumber*, PeachMacAccessibilityElement*>* _axElements;
  NSMutableDictionary<NSNumber*, NSView*>* _controls;
  NSMutableArray<NSView<OneMacosButtonHosting>*>* _idleButtons;
  NSMutableArray<PeachMacScroll*>* _idleScrolls;
  NSMutableDictionary<NSNumber*, PeachMacTable*>* _tables;
  NSMutableDictionary<NSNumber*, PeachMacTapMenu*>* _menus;
  std::unordered_set<peach_node> _menuNodes;
  NSMutableDictionary<NSNumber*, PeachMacSymbol*>* _symbols;
  NSMutableSet<NSNumber*>* _attachments;
  std::unordered_set<peach_node> _attachmentNodes;
  NSMutableDictionary<NSNumber*, NSString*>* _portalNames;
  std::unordered_set<uint32_t> _portalParents;
  bool _accessibilityNeedsTree;
  NSMutableDictionary<NSNumber*, PeachSafeAreaScope*>* _safeAreas;
  NSMutableDictionary<NSNumber*, PeachMacNavigation*>* _containers;
  PeachMacNavigationChrome* _navigation;
  NSMutableDictionary<NSNumber*, PeachMacTabsChrome*>* _tabHosts;
  std::unordered_map<uint64_t, std::vector<uint64_t>> _tabHostScreens;
  std::unordered_set<uint64_t> _tabScreenNodes;
  std::unordered_map<uint64_t, uint64_t> _splitHeaders;
  std::unordered_set<uint64_t> _splitHeaderNodes;
  NSMutableDictionary<NSNumber*, NSString*>* _tooltips;
  std::unordered_set<peach_node> _tooltipNodes;
  std::unordered_set<peach_node> _axNodes;
  NSMutableDictionary<NSNumber*, PeachMacPresentation*>* _presentations;
  NSMutableDictionary<NSNumber*, PeachMacSplit*>* _splits;
  NSMutableDictionary<NSNumber*, NSGlassEffectView*>* _glass;
  NSMutableDictionary<NSNumber*, PeachWebView*>* _webViews;
#if PEACH_NATIVE_VIDEO
  NSMutableDictionary<NSNumber*, PeachVideo*>* _videos;
#endif
  PeachMacTextInput* _inputs;
  PeachMacWindowHold* _hold;
  // nil when the app links no webgpu
  PeachMacGPU* _gpu;
}
- (instancetype)initWithRoot:(NSView*)root core:(peach_core*)core {
  if ((self = [super init])) {
    _root = root; _core = core;
    if ([root isKindOfClass:PeachMacView.class]) static_cast<PeachMacView*>(root).accessibilityMount = self;
    _navigation = [[PeachMacNavigationChrome alloc] initWithRoot:root];
    _views = [NSMutableDictionary dictionary]; _controls = [NSMutableDictionary dictionary];
    _idleButtons = [NSMutableArray array];
    _idleScrolls = [NSMutableArray array];
    __weak PeachMacMount* weakMount = self;
    // the node's layer drawn at the toolbar's backing scale whenever the image draws
    _navigation.nodeImage = ^NSImage*(uint64_t node) {
      PeachMacMount* mount = weakMount;
      NSRect frame;
      if (!mount || ![mount frameInRoot:node out:&frame]) return nil;
      const uint32_t layer = peach_layers_id(node);
      NSImage* image = [NSImage imageWithSize:frame.size flipped:YES
        drawingHandler:^BOOL(NSRect) {
          PeachMacMount* current = weakMount;
          return current && [current render:layer into:NSGraphicsContext.currentContext.CGContext];
        }];
      [image setTemplate:YES];
      return image;
    };
    _tables = [NSMutableDictionary dictionary];
    _menus = [NSMutableDictionary dictionary];
    _symbols = [NSMutableDictionary dictionary];
    _axElements = [NSMutableDictionary dictionary];
    _attachments = [NSMutableSet set];
    _safeAreas = [NSMutableDictionary dictionary];
    _containers = [NSMutableDictionary dictionary];
    _tabHosts = [NSMutableDictionary dictionary];
    _tooltips = [NSMutableDictionary dictionary];
    _presentations = [NSMutableDictionary dictionary];
    _splits = [NSMutableDictionary dictionary];
    _glass = [NSMutableDictionary dictionary];
    _webViews = [NSMutableDictionary dictionary];
#if PEACH_NATIVE_VIDEO
    _videos = [NSMutableDictionary dictionary];
#endif
    _inputs = [[PeachMacTextInput alloc] initWithCore:core];
#if PEACH_NATIVE_WEBGPU
    _hold = _gpu = [[PeachMacGPU alloc] initWithRoot:root];
#else
    _hold = [[PeachMacWindowHold alloc] init];
#endif
    NSWorkspace* workspace = NSWorkspace.sharedWorkspace;
    _accessibilityNeedsTree = workspace.voiceOverEnabled || workspace.switchControlEnabled;
    for (NSString* key in @[@"voiceOverEnabled", @"switchControlEnabled"])
      [workspace addObserver:self forKeyPath:key options:0 context:&peachScrollAccessibilityContext];
  }
  return self;
}
- (void)dealloc {
  [_windowBackdrop removeFromSuperview];
  for (NSString* key in @[@"voiceOverEnabled", @"switchControlEnabled"])
    [NSWorkspace.sharedWorkspace removeObserver:self forKeyPath:key context:&peachScrollAccessibilityContext];
  while (!_nodes.empty()) [self retire:_nodes.begin()->first];
  for (PeachWebView* view in _webViews.allValues) [view close];
  for (PeachMacNavigation* container in _containers.allValues) [container close];
  for (PeachMacTabsChrome* tabs in _tabHosts.allValues) [tabs close];
  for (PeachMacPresentation* presentation in _presentations.allValues) [presentation close];
  for (PeachMacSplit* split in _splits.allValues) [split close];
  for (PeachSafeAreaScope* scope in _safeAreas.allValues) [scope close];
}
- (void)observeValueForKeyPath:(NSString*)key ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
  if (context != &peachScrollAccessibilityContext) {
    [super observeValueForKeyPath:key ofObject:object change:change context:context];
    return;
  }
  __weak PeachMacMount* weak = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachMacMount* mount = weak;
    if (!mount) return;
    NSWorkspace* workspace = NSWorkspace.sharedWorkspace;
    const bool needsTree = workspace.voiceOverEnabled || workspace.switchControlEnabled;
    if (mount->_accessibilityNeedsTree == needsTree) return;
    mount->_accessibilityNeedsTree = needsTree;
    if (mount->_surface && mount->_core->services.request_frame)
      mount->_core->services.request_frame(mount->_core->services.user, mount->_surface);
  });
}
- (void)dirtyAttachment:(NSNumber*)key {
  [_attachments addObject:key];
  using namespace peach_core_impl;
  const auto node = key.unsignedLongLongValue;
  _attachmentNodes.insert(node);
  layersSetPlatformFact(_core, node, LayerPlatformFact::attachment, true);
  layersSetPlatformFact(_core, node, LayerPlatformFact::placement,
      _containers[key] || _splits[key] || _presentations[key] || _tables[key]);
}
- (NSView*)view:(peach_node)node { return findObj(_viewIndex, node); }
- (BOOL)tableRow:(peach_node)node origin:(NSPoint*)origin {
  NSView* row = [self view:node];
  NSView* cell = row.superview;
  if (![cell isKindOfClass:PeachMacTableCell.class] || ((PeachMacTableCell*)cell).node != node ||
      !cell.window || cell.window != _root.window) return NO;
  *origin = [cell convertPoint:row.frame.origin toView:_root];
  return YES;
}
- (NSView*)videoView:(NSNumber*)key {
#if PEACH_NATIVE_VIDEO
  return _videos[key].view;
#else
  return nil;
#endif
}
- (void)nativeView:(peach_node)node view:(NSView*)view {
  NSNumber* key = @(node);
  [_controls[key] removeFromSuperview];
  _controls[key] = view;
  [self dirtyAttachment:key];
}
- (NSView*)nativeViewForNode:(peach_node)node { return _controls[@(node)]; }
- (void)portal:(peach_node)node name:(NSString*)name {
  NSNumber* key = @(node);
  if (name.length) {
    if ([_portalNames[key] isEqualToString:name]) return;
    if (!_portalNames) _portalNames = [NSMutableDictionary new];
    _portalNames[key] = name;
  } else {
    if (!_portalNames[key]) return;
    [_portalNames removeObjectForKey:key];
  }
  LayerModel model;
  if (_tree.model(peach_layers_id(node), model)) _portalParents.insert(model.parent);
  [self dirtyAttachment:key];
  if (self.requestFrame) self.requestFrame();
}
// draws a node's layer, or for an elided box the layers it placed in its host
- (BOOL)render:(uint32_t)layer into:(CGContextRef)context {
  const auto elided = _elided.find(layer);
  if (elided == _elided.end()) {
    const auto found = _nodes.find(layer);
    CALayer* own = found == _nodes.end() ? nil : findObj(_viewIndex, found->second).layer ?: findObj(_layers, found->second);
    [own renderInContext:context];
    return own != nil;
  }
  LayerModel model;
  if (!_tree.model(layer, model)) return NO;
  std::vector<uint32_t> hosted;
  [self hosted:*model.children into:hosted];
  for (uint32_t child : hosted) {
    const auto found = _nodes.find(child);
    if (found == _nodes.end()) continue;
    const peach_node node = found->second;
    CALayer* drawn = findObj(_clipHosts, node).layer ?: findObj(_viewIndex, node).layer ?: findObj(_clipLayers, node) ?: findObj(_layers, node);
    if (!drawn) continue;
    CGContextSaveGState(context);
    CGContextTranslateCTM(context,
        drawn.position.x - drawn.anchorPoint.x * drawn.bounds.size.width - elided->second.origin.x,
        drawn.position.y - drawn.anchorPoint.y * drawn.bounds.size.height - elided->second.origin.y);
    [drawn renderInContext:context];
    CGContextRestoreGState(context);
  }
  return YES;
}
- (BOOL)frameInRoot:(peach_node)node out:(NSRect*)out {
  if (const auto elided = _elided.find(peach_layers_id(node)); elided != _elided.end()) {
    LayerModel model;
    CALayer* host = [self hostLayer:elided->second.host];
    if (!host || !_root.layer || !_tree.model(elided->first, model)) return NO;
    const CGFloat scale = _root.window.backingScaleFactor ?: 1;
    *out = [_root.layer convertRect:CGRectMake(elided->second.origin.x, elided->second.origin.y,
        model.fields[kWidth] / scale, model.fields[kHeight] / scale) fromLayer:host];
    return YES;
  }
  CALayer* layer = findObj(_viewIndex, node).layer ?: findObj(_layers, node);
  if (!layer || !_root.layer) return NO;
  *out = [_root.layer convertRect:layer.bounds fromLayer:layer];
  return YES;
}
- (NSArray<NSDictionary*>*)identified {
  std::vector<peach_node> nodes;
  peach_mount_read(_core, _surface, [](void* user, const peach_mount_node* mount) {
    if (mount->opacity > 0) static_cast<std::vector<peach_node>*>(user)->push_back(mount->node);
  }, &nodes);
  NSMutableArray<NSDictionary*>* found = [NSMutableArray array];
  const CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
  for (const peach_node node : nodes) {
    peach_accessibility_record record{};
    NSRect frame;
    if (![self readAccessibility:node record:&record kind:nullptr] || !record.identifier.len ||
        ![self frameInRoot:node out:&frame] || NSIsEmptyRect(frame)) continue;
    frame = [_root.window convertRectToScreen:[_root convertRect:frame toView:nil]];
    [found addObject:@{
      @"id": axString(record.identifier), @"content": axComputed(_core, node, peach_accessibility_text) ?: @"",
      @"x": @(NSMinX(frame)), @"y": @(top - NSMaxY(frame)),
      @"width": @(NSWidth(frame)), @"height": @(NSHeight(frame)),
    }];
  }
  return found;
}
- (NSUInteger)viewCount { return _nodes.size(); }
- (CGSize)measure:(peach_node)node {
  if (PeachMacSymbol* symbol = _symbols[@(node)]) return symbol.fittingSize;
  NSView* control = _controls[@(node)];
#if PEACH_APP_SWIFT_PACKAGES
  Class swiftHost = NSClassFromString(@"PeachMacSwiftHostView");
  if (swiftHost && [control isKindOfClass:swiftHost]) return control.fittingSize;
#endif
  NSView* inner = control.subviews.firstObject;
  if (!inner) return NSZeroSize;
  const NSSize intrinsic = inner.intrinsicContentSize;
  if (intrinsic.width != NSViewNoIntrinsicMetric && intrinsic.height != NSViewNoIntrinsicMetric)
    return intrinsic;
  return inner.fittingSize;
}
#if PEACH_APP_SWIFT_PACKAGES
- (void)swiftView:(peach_node)node package:(NSString*)package view:(NSString*)name hash:(NSString*)hash
    props:(NSString*)props fill:(BOOL)fill emit:(void (^)(NSString*, NSString*))emit {
  PeachMacLoadSwiftPackage(package);
  PeachMacSwiftHostView* host = (id)_controls[@(node)];
  if (!host) {
    Class cls = NSClassFromString(@"PeachMacSwiftHostView");
    if (!cls) return;
    _controls[@(node)] = host = [[cls alloc] initWithFrame:NSZeroRect];
  }
  host.onEvent = emit;
  [host configureWithPackage:package view:name contractHash:hash props:props fill:fill];
  peach_leaf_invalidate(_core, node);
  [self dirtyAttachment:@(node)];
}
#endif
- (void)activityIndicator:(peach_node)node props:(NSDictionary*)props {
  NSProgressIndicator* indicator = (id)_controls[@(node)];
  if (!indicator) {
    _controls[@(node)] = indicator = [NSProgressIndicator new];
    indicator.style = NSProgressIndicatorStyleSpinning;
    indicator.indeterminate = YES;
  }
  indicator.controlSize = [props[@"size"] isEqualToString:@"large"] ? NSControlSizeLarge : NSControlSizeSmall;
  indicator.displayedWhenStopped = ![props[@"hidesWhenStopped"] boolValue];
  if ([props[@"animating"] boolValue]) [indicator startAnimation:nil];
  else [indicator stopAnimation:nil];
  [self dirtyAttachment:@(node)];
}
- (void)systemImage:(peach_node)node props:(NSDictionary*)props {
  PeachMacSymbol* symbol = _symbols[@(node)];
  if (!symbol) _symbols[@(node)] = symbol = [PeachMacSymbol new];
  [symbol configure:props];
  peach_leaf_invalidate(_core, node);
  [self dirtyAttachment:@(node)];
}
- (void)image:(peach_resource)resource data:(NSData*)data decoded:(NSImage*)image pixelSize:(CGSize)pixelSize {
  auto* entry = peach_core_impl::resourceOf(_core, resource);
  if (!entry || (data.length && peach_core_resource_ready(_core, resource,
      static_cast<const uint8_t*>(data.bytes), data.length) == PEACH_OK)) return;
  if (!image && data.length) {
    image = [[NSImage alloc] initWithData:data];
    CGImageRef pixels = [image CGImageForProposedRect:nullptr context:nil hints:nil];
    if (pixels) pixelSize = CGSizeMake(CGImageGetWidth(pixels), CGImageGetHeight(pixels));
  }
  if (image) entry->hostImage.reset((__bridge_retained CFTypeRef)image, CFRelease);
  peach_core_resource_size(_core, resource, uint32_t(pixelSize.width), uint32_t(pixelSize.height), 0);
}
- (void)toggle:(peach_node)node label:(NSString*)label value:(BOOL)value acknowledged:(NSInteger)ack
      revision:(NSInteger)revision changed:(void (^)(BOOL, NSInteger, NSInteger))changed {
  PeachMacLoadSwiftPackages();
  NSView<OneMacosToggleHosting>* host = (id)_controls[@(node)];
  if (!host) _controls[@(node)] = host = [[NSClassFromString(@"OneMacToggleHostView") alloc] initWithFrame:NSZeroRect];
  host.label = label; host.onChange = changed;
  [host applyValue:value acknowledged:ack revision:revision];
  peach_leaf_invalidate(_core, node);
  [self dirtyAttachment:@(node)];
}
- (void)control:(peach_node)node spec:(const peach_container::MacControl&)spec
    emit:(void (^)(NSString*, NSDictionary*))emit {
  using Control = peach_container::MacControl;
  void (^changed)(NSInteger, NSInteger, NSInteger) = ^(NSInteger value, NSInteger count, NSInteger revision) {
    emit(@"change", @{@"value": @(value), @"count": @(count), @"revision": @(revision)});
  };
  if (spec.kind == Control::Kind::toggle) {
    [self toggle:node label:MacRecordString(spec.title) value:spec.value != 0
        acknowledged:spec.acknowledged revision:spec.revision
        changed:^(BOOL value, NSInteger count, NSInteger revision) { changed(value, count, revision); }];
    return;
  }
  const bool buttonControl = spec.kind == Control::Kind::button;
  const bool segments = spec.kind == Control::Kind::segments;
  NSString* className = buttonControl ? @"OneMacButtonHostView"
    : segments ? @"OneMacSegmentedControlHostView" : @"OneMacPopUpButtonHostView";
  NSView* view = _controls[@(node)];
  NSString* symbol = buttonControl ? MacRecordString(spec.systemImage) : nil;
  if (!view) {
    if (buttonControl) {
      for (NSView<OneMacosButtonHosting>* button in _idleButtons) {
        if ([button.systemImage isEqualToString:symbol]) { view = button; break; }
      }
      if (view) [_idleButtons removeObjectIdenticalTo:(id)view];
    }
    if (!view) {
      PeachMacLoadSwiftPackages();
      view = [[NSClassFromString(className) alloc] initWithFrame:NSZeroRect];
    }
    _controls[@(node)] = view;
  }
  if (buttonControl) {
    NSView<OneMacosButtonHosting>* host = (id)view;
    host.title = MacRecordString(spec.title); host.systemImage = symbol;
    host.disabled = spec.disabled; host.bordered = spec.bordered;
    host.prominent = spec.prominent; host.onPress = ^{ emit(@"press", @{}); };
    NSButton* button = (NSButton*)view.subviews.firstObject;
    button.bezelStyle =
        spec.bezelStyle == Control::BezelStyle::glass ? NSBezelStyleGlass : NSBezelStylePush;
    button.tintProminence = host.prominent ? NSTintProminencePrimary : NSTintProminenceAutomatic;
    switch (spec.borderShape) {
      case Control::BorderShape::automatic: button.borderShape = NSControlBorderShapeAutomatic; break;
      case Control::BorderShape::capsule: button.borderShape = NSControlBorderShapeCapsule; break;
      case Control::BorderShape::roundedRectangle:
        button.borderShape = NSControlBorderShapeRoundedRectangle;
        break;
      case Control::BorderShape::circle: button.borderShape = NSControlBorderShapeCircle; break;
    }
  } else {
    NSView<OneMacosPopUpButtonHosting>* host = (id)view;
    NSMutableArray<NSString*>* labels = [NSMutableArray arrayWithCapacity:spec.labels.size()];
    for (const auto& label : spec.labels) [labels addObject:MacRecordString(label)];
    host.labels = labels; host.disabled = spec.disabled;
    if (segments) {
      NSString* role = spec.role == Control::Role::tabs ? @"tabs"
        : spec.role == Control::Role::valueSelection ? @"valueSelection" : @"automatic";
      ((NSView<OneMacosSegmentedControlHosting>*)view).controlRole = role;
      NSSegmentedControl* segmented = (NSSegmentedControl*)view.subviews.firstObject;
      if ([segmented isKindOfClass:NSSegmentedControl.class]) {
        static char segmentImagesKey;
        NSMutableArray<NSString*>* imageSignature = [NSMutableArray arrayWithCapacity:spec.systemImages.size() + labels.count];
        for (const auto& symbol : spec.systemImages) [imageSignature addObject:MacRecordString(symbol)];
        if (spec.systemImages.size() == size_t(segmented.segmentCount)) {
          for (NSString* label in labels) [imageSignature addObject:label];
        }
        NSArray<NSString*>* previousImages = objc_getAssociatedObject(segmented, &segmentImagesKey);
        if (![previousImages isEqualToArray:imageSignature]) {
          objc_setAssociatedObject(segmented, &segmentImagesKey, imageSignature, OBJC_ASSOCIATION_COPY_NONATOMIC);
          const bool hasImages = spec.systemImages.size() == size_t(segmented.segmentCount);
          for (NSInteger index = 0; index < segmented.segmentCount; ++index) {
            NSString* label = (NSUInteger)index < labels.count ? labels[(NSUInteger)index] : @"";
            if (hasImages) {
              const auto& symbol = spec.systemImages[index];
              NSImage* image = symbol.empty() ? nil : [NSImage imageWithSystemSymbolName:MacRecordString(symbol) accessibilityDescription:label];
              [segmented setImage:image forSegment:index];
              [segmented setImageScaling:NSImageScaleProportionallyDown forSegment:index];
              [segmented setLabel:@"" forSegment:index];
              [segmented setToolTip:label forSegment:index];
            } else {
              [segmented setImage:nil forSegment:index];
              [segmented setToolTip:nil forSegment:index];
            }
          }
        }
        const NSSegmentDistribution nextDistribution = spec.distribution == Control::Distribution::fillEqually
          ? NSSegmentDistributionFillEqually
          : spec.distribution == Control::Distribution::fillProportionally
            ? NSSegmentDistributionFillProportionally
            : NSSegmentDistributionFill;
        if (segmented.segmentDistribution != nextDistribution) segmented.segmentDistribution = nextDistribution;
        if (@available(macOS 26.0, *)) {
          const NSControlBorderShape nextShape = spec.borderShape == Control::BorderShape::capsule
            ? NSControlBorderShapeCapsule
            : spec.borderShape == Control::BorderShape::roundedRectangle
              ? NSControlBorderShapeRoundedRectangle
              : NSControlBorderShapeAutomatic;
          if (spec.borderShape == Control::BorderShape::capsule || spec.borderShape == Control::BorderShape::roundedRectangle) {
            if (segmented.segmentStyle != NSSegmentStyleAutomatic) segmented.segmentStyle = NSSegmentStyleAutomatic;
          }
          if (segmented.borderShape != nextShape) segmented.borderShape = nextShape;
        }
      }
    }
    [host applyValue:spec.value acknowledged:spec.acknowledged revision:spec.revision];
    host.onChange = changed;
  }
  peach_leaf_invalidate(_core, node);
  [self dirtyAttachment:@(node)];
}
- (BOOL)shader:(peach_node)node source:(NSString*)source backdrop:(BOOL)backdrop size:(NSUInteger)size {
  if (![_gpu shader:node source:source backdrop:backdrop size:size]) return NO;
  [self dirtyAttachment:@(node)];
  return YES;
}
- (void)shaderUniforms:(peach_node)node data:(NSData*)data { [_gpu shaderUniforms:node data:data]; }
- (void)shaderAnimation:(peach_node)node active:(BOOL)active { [_gpu shaderAnimation:node active:active]; }
- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post {
  return [_gpu gpuAPI:context post:post];
}
- (JSObjectRef)gpuCanvas:(JSGlobalContextRef)context node:(peach_node)node requestFrame:(void (^)(void))requestFrame {
  JSObjectRef canvas = [_gpu canvas:context core:_core node:node requestFrame:requestFrame];
  if (canvas) [self dirtyAttachment:@(node)];
  return canvas;
}
- (void)textInput:(peach_node)node props:(NSDictionary*)props emit:(void (^)(NSString*, NSDictionary*))emit {
  [_inputs configure:node props:props emit:emit];
  [self dirtyAttachment:@(node)];
}
- (void)textInputCommand:(peach_node)node name:(NSString*)name args:(NSArray*)args {
  [_inputs command:node name:name args:args];
}
- (void)releaseTextInput:(peach_node)node { [_inputs forget:node]; }
- (BOOL)textInputFocused:(peach_node)node { return [_inputs focused:node]; }
- (void)webView:(peach_node)node props:(NSDictionary*)props emit:(void (^)(NSString*, NSDictionary*))emit {
  PeachWebView* view = _webViews[@(node)];
  if (!view) {
    Class webViewClass = NSClassFromString(@"PeachWebView");
    if (!webViewClass) [NSException raise:NSInvalidArgumentException format:@"this app does not link WebView"];
    _webViews[@(node)] = view = [[webViewClass alloc] initWithProps:props];
  }
  view.emit = emit;
  [view configure:props];
  [self dirtyAttachment:@(node)];
}
- (void)webViewCommand:(peach_node)node command:(NSString*)command arguments:(NSArray*)arguments {
  [_webViews[@(node)] command:command arguments:arguments];
}
- (void)video:(peach_node)node record:(NSData*)record emit:(void (^)(NSString*, NSDictionary*))emit {
#if PEACH_NATIVE_VIDEO
  PeachVideo* video = _videos[@(node)];
  if (!video) _videos[@(node)] = video = [[PeachVideo alloc] initWithCore:_core node:node];
  [video configureRecord:record emit:emit];
  [self dirtyAttachment:@(node)];
#else
  [NSException raise:NSInvalidArgumentException format:@"this app does not link video"];
#endif
}
- (void)containerCommand:(peach_node)node name:(NSString*)name payload:(NSDictionary*)payload {
#if PEACH_NATIVE_VIDEO
  if (PeachVideo* video = _videos[@(node)]) return [video command:name payload:payload];
#endif
  [NSException raise:NSInvalidArgumentException format:@"no native container for command %@", name];
}
- (void)releaseWebView:(peach_node)node {
  [_webViews[@(node)] close];
  [_webViews[@(node)] removeFromSuperview];
  [_webViews removeObjectForKey:@(node)];
}
- (NSDictionary*)safeAreaValues:(peach_node)node { return _safeAreas[@(node)].values; }
- (void)rebuildPresentedContent {
  _presentedContent.clear();
  for (PeachMacPresentation* presentation in _presentations.objectEnumerator)
    if (presentation.content) _presentedContent.insert(presentation.content);
}
- (void)presentation:(peach_node)node spec:(const peach_container::DesktopPresentation&)spec
    request:(BOOL (^)(NSUInteger))request dismissed:(void (^)(NSUInteger, NSUInteger))dismissed
    wake:(void (^)(void))wake {
  NSNumber* key = @(node);
  PeachMacPresentation* presentation = _presentations[key];
  if (!presentation)
    _presentations[key] = presentation = [[PeachMacPresentation alloc] initWithCore:_core popover:spec.popover sheet:spec.sheet];
  presentation.wake = wake;
  [presentation configure:spec request:request dismissed:dismissed];
  [self rebuildPresentedContent];
  if (presentation.content) [_safeAreas[@(presentation.content)] bindSize];
  [self dirtyAttachment:key];
}
- (void)iframe:(peach_node)node html:(NSString*)html title:(NSString*)title
    emit:(void (^)(NSString*, NSDictionary*))emit {
  NSNumber* key = @(node);
  PeachWebView* view = _webViews[key];
  if (!view) {
    Class webViewClass = NSClassFromString(@"PeachWebView");
    if (!webViewClass) [NSException raise:NSInvalidArgumentException format:@"this app does not link WebView"];
    _webViews[key] = view = [[webViewClass alloc] initWithProps:@{}];
  }
  view.emit = emit;
  [view configureIFrame:html title:title];
  [self dirtyAttachment:key];
}
- (void)clearPresentation:(peach_node)node {
  NSNumber* key = @(node);
  PeachMacPresentation* presentation = _presentations[key];
  if (!presentation) return;
  [presentation close];
  [_presentations removeObjectForKey:key];
  [self rebuildPresentedContent];
  peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::placement, false);
}
- (BOOL)container:(peach_node)node record:(peach_container::Reader&)record
    emit:(void (^)(NSString*, NSDictionary*))emit {
  using namespace peach_container;
  NSNumber* key = @(node);
  switch (record.kind()) {
    case kDomSelect: {
      if (!record.flag()) {
        if (!record.ok()) return NO;
        [self nativeView:node view:nil];
        return YES;
      }
      const auto selected = record.stringOr(""), label = record.stringOr("");
      MacControl spec;
      spec.kind = MacControl::Kind::picker;
      spec.disabled = record.flag();
      const double acknowledged = record.number();
      if (!macHandle(acknowledged)) return NO;
      spec.acknowledged = int64_t(acknowledged);
      spec.value = -1;
      NSMutableArray<NSString*>* keys = [NSMutableArray array];
      NSMutableIndexSet* disabled = [NSMutableIndexSet indexSet];
      const auto count = record.count();
      for (uint32_t index = 0; index < count && record.ok(); ++index) {
        const auto option = record.stringOr("");
        if (option == selected) spec.value = index;
        [keys addObject:MacRecordString(option)];
        spec.labels.emplace_back(record.stringOr(""));
        if (record.flag()) [disabled addIndex:index];
      }
      if (!record.ok()) return NO;
      [self control:node spec:spec emit:^(NSString* event, NSDictionary* payload) {
        const NSUInteger index = [payload[@"value"] unsignedIntegerValue];
        if (index < keys.count)
          emit(event, @{@"key": keys[index], @"eventCount": payload[@"count"]});
      }];
      NSPopUpButton* picker = (NSPopUpButton*)_controls[key].subviews.firstObject;
      picker.accessibilityLabel = MacRecordString(label);
      picker.menu.autoenablesItems = NO;
      for (NSInteger i = 0; i < picker.numberOfItems; ++i)
        [picker itemAtIndex:i].enabled = ![disabled containsIndex:i];
      return YES;
    }
    case kMacControl: {
      const auto spec = readMacControl(record);
      if (!spec) return NO;
      [self control:node spec:*spec emit:emit];
      return YES;
    }
    case kMacTableList: {
      const auto spec = readMacTableList(record);
      if (!spec) return NO;
      PeachMacTable* table = _tables[key];
      if (!table) {
        _tables[key] = table = [PeachMacTable new];
        table.owner = self;
        table.core = _core;
        table.node = node;
      }
      table.emit = emit;
      [table configure:*spec];
      break;
    }
    case kContextMenu: {
      // the Mac opens a tap menu from its own view; a press-and-hold interaction is iOS only
      const auto spec = readContextMenu(record);
      if (!spec || (!spec->primaryAction && !spec->triggerNode)) return NO;
      // a tap menu owns its trigger view; a context menu attaches to the child the record names
      const peach_node triggerNode = spec->primaryAction ? node : peach_node(*spec->triggerNode);
      NSNumber* trigger = spec->primaryAction ? key : @(triggerNode);
      if (!spec->menu) {
        if (_menus[trigger].owner == node) {
          [_menus removeObjectForKey:trigger];
          _menuNodes.erase(triggerNode);
        }
        return YES;
      }
      PeachMacTapMenu* menu = _menus[trigger];
      if (!menu) _menus[trigger] = menu = [PeachMacTapMenu new];
      _menuNodes.insert(triggerNode);
      [menu setEntries:spec->menu->children];
      menu.disabled = spec->disabled;
      menu.context = !spec->primaryAction;
      menu.owner = node;
      menu.emit = emit;
      // only primary-action tap menus need their own NSView; right-click context menus hit-test directly in C++
      if (spec->primaryAction) [self dirtyAttachment:trigger];
      return YES;
    }
    case kTooltip: {
      const auto spec = readTooltip(record);
      if (!spec) return NO;
      NSString* text = MacOptionalRecordString(*spec);
      _tooltips[key] = text;
      if (text) _tooltipNodes.insert(node); else _tooltipNodes.erase(node);
      _views[key].toolTip = text;
      if (!text.length) return YES;
      break;
    }
    case kMacGlass: {
      const auto spec = readMacGlass(record);
      if (!spec) return NO;
      NSGlassEffectView* glass = _glass[key];
      if (!glass) {
        _glass[key] = glass = [NSGlassEffectView new];
        glass.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        PeachMacView* content = [PeachMacView new];
        content.wantsLayer = YES;
        content.accessibilityMount = self;
        content.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        glass.contentView = content;
      }
      glass.cornerRadius = spec->radius;
      if (@available(macOS 27.0, *)) glass.effectIsInteractive = spec->interactive;
      break;
    }
    case kMacTabs: {
      const auto spec = readMacTabs(record);
      if (!spec) return NO;
      PeachMacTabsChrome* tabs = _tabHosts[key];
      if (!tabs) _tabHosts[key] = tabs = [[PeachMacTabsChrome alloc] initWithChrome:_navigation];
      [tabs configure:*spec emit:emit];
      auto& prevScreens = _tabHostScreens[node];
      if (prevScreens != spec->screenNodes) {
        prevScreens = spec->screenNodes;
        _tabScreenNodes.clear();
        for (const auto& [hostNode, screens] : _tabHostScreens)
          for (uint64_t screen : screens) _tabScreenNodes.insert(screen);
        for (uint64_t screenNode : spec->screenNodes) [self dirtyAttachment:@(screenNode)];
      }
      break;
    }
    case kMacSplit: {
      const auto spec = readMacSplit(record);
      if (!spec) return NO;
      PeachMacSplit* split = _splits[key];
      if (!split) _splits[key] = split = [[PeachMacSplit alloc] initWithCore:_core chrome:_navigation];
      [split configure:*spec emit:emit];
      auto& prevHeader = _splitHeaders[node];
      if (prevHeader != spec->sidebarHeader) {
        prevHeader = spec->sidebarHeader;
        _splitHeaderNodes.clear();
        for (const auto& [splitNode, headerNode] : _splitHeaders)
          if (headerNode) _splitHeaderNodes.insert(headerNode);
        if (spec->sidebarHeader) [self dirtyAttachment:@(spec->sidebarHeader)];
      }
      break;
    }
    case kMacStack: {
      const auto spec = readMacStack(record);
      if (!spec) return NO;
      PeachMacNavigation* navigation = _containers[key];
      if (!navigation) _containers[key] = navigation = [[PeachMacNavigation alloc] initWithChrome:_navigation];
      [navigation configure:*spec emit:emit];
      break;
    }
    case kMacSearchCommand: {
      const auto command = readMacSearchCommand(record);
      if (!command) return NO;
      [_containers[key] searchCommand:*command];
      return YES;
    }
    default: return NO;
  }
  [self dirtyAttachment:key];
  return YES;
}
- (void)safeArea:(peach_node)node changed:(void (^)(NSDictionary*))changed {
  PeachSafeAreaScope* scope = _safeAreas[@(node)];
  if (!scope) {
    scope = [[PeachSafeAreaScope alloc] initWithCore:_core node:node];
    if (!scope) return;
    _safeAreas[@(node)] = scope;
  }
  scope.changed = changed;
  [self dirtyAttachment:@(node)];
  PeachMacSafeAreaView* view = static_cast<PeachMacSafeAreaView*>(_views[@(node)]);
  NSAssert(!view || [view isKindOfClass:PeachMacSafeAreaView.class], @"safe area providers must attach before mounting");
  view.scope = scope;
  [scope setAttached:view.window != nil];
  [view scheduleInsets];
}
- (void)retire:(uint32_t)layer {
  auto found = _nodes.find(layer);
  _elided.erase(layer);
  if (found == _nodes.end()) return;
  const peach_node retiredNode = found->second;
  if (_webViews.count) [self releaseWebView:retiredNode];
  [_text forget:retiredNode];
  if (auto it = _layers.find(retiredNode); it != _layers.end()) {
    if ([it->second isKindOfClass:PeachMacParagraphLayer.class])
      [(PeachMacParagraphLayer*)it->second cancelFade];
    [it->second removeFromSuperlayer];
    _layers.erase(it);
  }
  if (auto it = _clipLayers.find(retiredNode); it != _clipLayers.end()) {
    [it->second removeFromSuperlayer];
    _clipLayers.erase(it);
  }
  NSView* viewObj = findObj(_viewIndex, retiredNode);
  if (viewObj) {
    if ([viewObj.layer isKindOfClass:PeachMacParagraphLayer.class])
      [(PeachMacParagraphLayer*)viewObj.layer cancelFade];
    // if an ancestor is retiring in the same batch, it is already detached off-window; skip per-child superview churn
    if (!_retiringViews || !viewObj.superview || !_retiringViews->contains((__bridge const void*)viewObj.superview))
      [viewObj removeFromSuperview];
    if ([viewObj isMemberOfClass:PeachMacScroll.class] && _idleScrolls.count < 6) {
      PeachMacScroll* scroll = (PeachMacScroll*)viewObj;
      [scroll removeFromSuperview];
      [scroll resetForPool];
      [_idleScrolls addObject:scroll];
    }
    _viewIndex.erase(retiredNode);
  }
  if (auto it = _clipHosts.find(retiredNode); it != _clipHosts.end()) {
    NSView* clip = it->second;
    if (!_retiringViews || !clip.superview || !_retiringViews->contains((__bridge const void*)clip.superview))
      [clip removeFromSuperview];
    _clipHosts.erase(it);
  }
  NSNumber* key = nil;
  auto nodeKey = [&]() -> NSNumber* { return key ?: (key = @(retiredNode)); };
  if (viewObj) [_views removeObjectForKey:nodeKey()];
  using namespace peach_core_impl;
  // layersRetire already cleared core platformFacts for removed nodes before mount runs
  const bool hasAttachment = _attachmentNodes.erase(retiredNode) > 0 ||
      layersHasPlatformFact(_core, retiredNode, LayerPlatformFact::attachment);
  if (hasAttachment) {
    [_inputs forget:retiredNode];
#if PEACH_NATIVE_VIDEO
    if (_videos.count) {
      [_videos[nodeKey()] detach];
      [_videos removeObjectForKey:nodeKey()];
    }
#endif
    if (_controls.count) {
      NSView* control = _controls[nodeKey()];
      if (control) {
        if ([control isMemberOfClass:NSClassFromString(@"OneMacButtonHostView")]) {
          NSView<OneMacosButtonHosting>* host = (id)control;
          NSButton* button = (NSButton*)host.subviews.firstObject;
          host.onPress = nil;
          if (!button.highlighted && button.window.firstResponder != button) {
            [host removeFromSuperview];
            if (_idleButtons.count == 8) [_idleButtons removeObjectAtIndex:0];
            [_idleButtons addObject:host];
          }
        }
        [_controls removeObjectForKey:nodeKey()];
      }
    }
    if (_tables.count) [_tables removeObjectForKey:nodeKey()];
    if (_symbols.count) [_symbols removeObjectForKey:nodeKey()];
    if (_safeAreas.count) {
      if (PeachSafeAreaScope* scope = _safeAreas[nodeKey()]) { [scope close]; [_safeAreas removeObjectForKey:nodeKey()]; }
    }
    if (_containers.count) {
      if (PeachMacNavigation* nav = _containers[nodeKey()]) { [nav close]; [_containers removeObjectForKey:nodeKey()]; }
    }
    if (_tabHosts.count) {
      if (PeachMacTabsChrome* tabs = _tabHosts[nodeKey()]) { [tabs close]; [_tabHosts removeObjectForKey:nodeKey()]; }
    }
    if (_presentations.count) [self clearPresentation:retiredNode];
    if (_splits.count) {
      if (PeachMacSplit* split = _splits[nodeKey()]) { [split close]; [_splits removeObjectForKey:nodeKey()]; }
    }
    if (_glass.count) [_glass removeObjectForKey:nodeKey()];
    if (_attachments.count) [_attachments removeObject:nodeKey()];
    if (_portalNames.count) [_portalNames removeObjectForKey:nodeKey()];
    layersSetPlatformFact(_core, retiredNode, LayerPlatformFact::attachment, false);
    layersSetPlatformFact(_core, retiredNode, LayerPlatformFact::placement, false);
  }
  if (_menuNodes.erase(retiredNode)) [_menus removeObjectForKey:nodeKey()];
  if (_tooltipNodes.erase(retiredNode)) [_tooltips removeObjectForKey:nodeKey()];
  if (_axNodes.erase(retiredNode)) [_axElements removeObjectForKey:nodeKey()];
  if (_tabHostScreens.erase(retiredNode)) {
    _tabScreenNodes.clear();
    for (const auto& [hostNode, screens] : _tabHostScreens)
      for (uint64_t screen : screens) _tabScreenNodes.insert(screen);
  }
  if (_splitHeaders.erase(retiredNode)) {
    _splitHeaderNodes.clear();
    for (const auto& [splitNode, headerNode] : _splitHeaders)
      if (headerNode) _splitHeaderNodes.insert(headerNode);
  }
  [_gpu remove:retiredNode]; _nodes.erase(found);
}
- (NSView*)container:(uint32_t)layer {
  if (layer <= kFrameLayer) return _root;
  if (auto elided = _elided.find(layer); elided != _elided.end()) return [self container:elided->second.host];
  auto found = _nodes.find(layer);
  if (found == _nodes.end()) return nil;
  const peach_node node = found->second;
  NSView* parent = (_glass.count ? _glass[@(node)].contentView : nil) ?: findObj(_viewIndex, node);
  return [parent isKindOfClass:PeachMacScroll.class] ? ((NSScrollView*)parent).documentView : parent;
}
- (CALayer*)hostLayer:(uint32_t)layer {
  if (layer <= kFrameLayer) return _root.layer;
  if (auto elided = _elided.find(layer); elided != _elided.end()) return [self hostLayer:elided->second.host];
  auto found = _nodes.find(layer);
  if (found == _nodes.end()) return nil;
  const peach_node node = found->second;
  if (NSView* view = (_glass.count ? _glass[@(node)].contentView : nil) ?: findObj(_viewIndex, node)) {
    NSView* container = [view isKindOfClass:PeachMacScroll.class] ? ((NSScrollView*)view).documentView : view;
    return container.layer;
  }
  return findObj(_layers, node);
}
- (BOOL)placesChildren:(uint32_t)layer {
  using namespace peach_core_impl;
  auto found = _nodes.find(layer);
  return found != _nodes.end() && layersHasPlatformFact(_core, found->second, LayerPlatformFact::placement);
}
// a presentation shows its content in its own window, so the content keeps no place in the layer tree
- (BOOL)presents:(peach_node)node {
  return _presentedContent.contains(node);
}
- (BOOL)presentsWindow:(NSWindow*)window {
  if (!_presentations.count) return NO;
  for (PeachMacPresentation* presentation in _presentations.objectEnumerator)
    if (presentation.window == window) return YES;
  return NO;
}
static void applyLayerGeometry(CALayer* layer, NSRect frame) {
  const CGPoint pos = CGPointMake(frame.origin.x, frame.origin.y);
  const CGRect bnd = CGRectMake(0, 0, frame.size.width, frame.size.height);
  if (!CGPointEqualToPoint(layer.position, pos)) layer.position = pos;
  if (!CGRectEqualToRect(layer.bounds, bnd)) layer.bounds = bnd;
}
static bool isScrollViewport(const LayerModel& model, peach_node_kind kind, double x, double y, double scale, bool alreadyMounted) {
  if (kind == PEACH_NODE_SCROLL) {
    if (alreadyMounted || x || y) return true;
    if (model.scroll->size() >= kScrollValues) {
      const auto& values = *model.scroll;
      const uint32_t flags = uint32_t(values[kScrollFlags]);
      // a non-overflowing horizontal scroll box (e.g. markdown code blocks and tables)
      // needs no native NSScrollView until its content actually exceeds its frame
      if ((flags & kScrollHorizontal) && !(flags & kScrollCssUserY)) {
        const double viewportW = model.fields[kWidth] / scale;
        if (viewportW > 0 && values[kScrollContentWidth] <= viewportW + 0.5) return false;
      }
    }
    return true;
  }
  // css overflow boxes use the same native scroll view
  return kind == PEACH_NODE_BOX && !model.scroll->empty() &&
    ((uint32_t((*model.scroll)[kScrollFlags]) & kScrollEnabled) || x || y);
}
static CALayer* lastDecorationLayer(CALayer* layer) {
  NSArray<CALayer*>* boxShadows = objc_getAssociatedObject(layer, &boxShadowKey);
  if (boxShadows.count) return boxShadows.lastObject;
  PeachMacBorders* borders = objc_getAssociatedObject(layer, &borderKey);
  if (borders) {
    if (borders->strips.count) return borders->strips.lastObject;
    if (borders->sides.count) return borders->sides.lastObject;
  }
  return nil;
}
// the layers a host holds for these children: an elided child gives its own children in its place
- (void)hosted:(const std::vector<uint32_t>&)list into:(std::vector<uint32_t>&)out {
  for (uint32_t child : list) {
    LayerModel model;
    if (_elided.contains(child) && _tree.model(child, model)) [self hosted:*model.children into:out];
    else out.push_back(child);
  }
}
// a box that paints, clips and moves nothing of its own is layout alone, like react native's
// flattened views: it mounts no layer, so core animation composites only what draws
- (BOOL)elides:(int)slot model:(const LayerModel&)model node:(peach_node)node
    projection:(const peach_paint::ProjectedPlacement&)projection {
  const auto* integers = _core->table->integers(slot);
  if (_core->table->slot(slot).kind != PEACH_NODE_BOX || model.kind != kBackingLayer ||
      (integers[peach_scene::kPaintBits] & peach_scene::kPaintClip) || projection.clips ||
      !model.paint->empty() || !model.scroll->empty() || model.fields[kOpacity] != 1) return NO;
  static constexpr double identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  if (!std::equal(identity, identity + 16, model.fields + kMatrix)) return NO;
  const auto& cold = _core->cold[slot];
  const auto* values = _core->values;
  if (cold.listRow || cold.hasTransform || cold.hasMotions() ||
      (values && uint32_t(node) < values->bindings.size() && !values->bindings[uint32_t(node)].empty()) ||
      (size_t(slot) < peach_paint::paintNodeFacts.size() && peach_paint::paintNodeFacts[slot].cssBlendIsolation) ||
      peach_core_impl::layersHasPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::attachment)) return NO;
  if (_tabScreenNodes.contains(node) || _splitHeaderNodes.contains(node)) return NO;
  const int parent = integers[peach_scene::kParent];
  if (parent >= 0 && peach_core_impl::transformStylePreservesDepth(_core, parent)) return NO;
  peach_accessibility_record accessibility{};
  return ![self readAccessibility:node record:&accessibility kind:nullptr] || !(accessibility.flags &
      (PEACH_ACCESSIBILITY_ELEMENT | PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED));
}
- (void)mount:(uint32_t)layer changed:(const std::unordered_set<uint32_t>&)changed
    visited:(std::unordered_set<uint32_t>&)visited
    viewRequired:(const std::unordered_set<uint32_t>&)viewRequired
    reorderedParents:(std::unordered_set<uint32_t>&)reorderedParents scale:(CGFloat)scale {
  if (!visited.insert(layer).second) return;
  LayerModel model;
  if (!_tree.model(layer, model)) { [self retire:layer]; return; }
  // an elided parent's origin sums every elided box up to its host, so it settles before a child reads it
  if (model.parent > kFrameLayer && (changed.contains(model.parent) || !_nodes.contains(model.parent) ||
      _elided.contains(model.parent)))
    [self mount:model.parent changed:changed visited:visited viewRequired:viewRequired reorderedParents:reorderedParents scale:scale];
  peach_mount_node node;
  if (peach_layers_node(_core, layer, &node) != PEACH_OK) return;
  const auto mountChildren = [&] {
    for (uint32_t child : *model.children)
      [self mount:child changed:changed visited:visited viewRequired:viewRequired reorderedParents:reorderedParents scale:scale];
  };
  const bool wasElided = _elided.contains(layer);
  auto found = _nodes.find(layer);
  if (found != _nodes.end() && found->second != node.node) [self retire:layer];
  _nodes[layer] = node.node;
  NSNumber* key = @(node.node);
  const BOOL isInput = peach_core_impl::layersHasPlatformFact(_core, node.node, peach_core_impl::LayerPlatformFact::attachment) && [_inputs holds:node.node];
  auto existingView = _viewIndex.find(node.node);
  const bool mountedScroll = existingView != _viewIndex.end() && [existingView->second isKindOfClass:PeachMacScroll.class];
  const BOOL scrolls = isScrollViewport(model, node.kind, node.scroll_x, node.scroll_y, scale, mountedScroll);
  const BOOL needsView = viewRequired.contains(layer) || _viewIndex.contains(node.node);
  const double* f = model.fields;
  const BOOL placed = [self placesChildren:model.parent] || [self presents:node.node] || _splitHeaderNodes.contains(node.node);
  NSRect frame = NSMakeRect(f[kTranslateX] / scale, f[kTranslateY] / scale, f[kWidth] / scale, f[kHeight] / scale);
  const int slot = int((layer - 2) / 2);
  const auto projection = peach_paint::projectedPlacement(slot);
  uint32_t host = model.parent;
  CGPoint offset = CGPointZero;
  if (auto elided = _elided.find(model.parent); elided != _elided.end()) {
    host = elided->second.host;
    offset = elided->second.origin;
  }
  if (!needsView && !placed && [self elides:slot model:model node:node.node projection:projection]) {
    if (auto it = _layers.find(node.node); it != _layers.end()) {
      [it->second removeFromSuperlayer];
      _layers.erase(it);
    }
    if (auto it = _clipLayers.find(node.node); it != _clipLayers.end()) {
      [it->second removeFromSuperlayer];
      _clipLayers.erase(it);
    }
    if (_axNodes.erase(node.node)) [_axElements removeObjectForKey:key];
    const PeachMacElided place{host, CGPointMake(frame.origin.x + offset.x, frame.origin.y + offset.y)};
    const auto previous = _elided.find(layer);
    const bool hostChanged = previous == _elided.end() || previous->second.host != place.host;
    const bool moved = hostChanged || !CGPointEqualToPoint(previous->second.origin, place.origin);
    _elided[layer] = place;
    if (hostChanged) reorderedParents.insert(host);
    if (moved) mountChildren();
    return;
  }
  // a box that gains a layer takes back the children its host held
  if (wasElided) {
    _elided.erase(layer);
    reorderedParents.insert(host);
    reorderedParents.insert(layer);
  }

  CATransform3D transform;
  std::copy(f + kMatrix, f + kMatrix + 16, reinterpret_cast<double*>(&transform));
  transform.m41 /= scale; transform.m42 /= scale; transform.m43 /= scale;
  transform.m14 *= scale; transform.m24 *= scale; transform.m34 *= scale;
  if (std::abs(transform.m13) > 1e-6 || std::abs(transform.m23) > 1e-6) _has3DDepth = true;

  const auto clipBounds = [&](CALayer* parent) {
    const BOOL finite = std::isfinite(projection.left) && std::isfinite(projection.top) &&
        std::isfinite(projection.right) && std::isfinite(projection.bottom);
    const NSRect viewport = finite ? NSZeroRect
        : NSOffsetRect([parent convertRect:_root.layer.bounds fromLayer:_root.layer], -offset.x, -offset.y);
    const CGFloat left = std::isfinite(projection.left) ? projection.left : NSMinX(viewport);
    const CGFloat top = std::isfinite(projection.top) ? projection.top : NSMinY(viewport);
    const CGFloat right = std::isfinite(projection.right) ? projection.right : NSMaxX(viewport);
    const CGFloat bottom = std::isfinite(projection.bottom) ? projection.bottom : NSMaxY(viewport);
    return NSMakeRect(left, top, std::max(0.0, right - left), std::max(0.0, bottom - top));
  };

  // appkit resets each backing layer's transform whenever it updates the view's frame.
  // the enclosing clip host owns the coordinate system of its one child.
  const bool transformedHost = needsView && !placed && (projection.clips || !CATransform3DIsIdentity(transform));
  NSView* view = nil;
  PeachMacScroll* scroll = nil;
  NSPoint preMountScrollOffset = NSZeroPoint;
  CALayer* backing = nil;
  NSAppearance* appearance = nil;
  if (node.interface_style == PEACH_MOUNT_INTERFACE_DARK) appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  else if (node.interface_style == PEACH_MOUNT_INTERFACE_LIGHT) appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];

  if (needsView) {
    if (auto it = _layers.find(node.node); it != _layers.end()) {
      [it->second removeFromSuperlayer];
      _layers.erase(it);
    }
    if (auto it = _clipLayers.find(node.node); it != _clipLayers.end()) {
      [it->second removeFromSuperlayer];
      _clipLayers.erase(it);
    }
    if (_axNodes.erase(node.node)) [_axElements removeObjectForKey:key];
    view = findObj(_viewIndex, node.node);
    if (view && node.kind == PEACH_NODE_BOX && !_safeAreas[key] && scrolls != [view isKindOfClass:PeachMacScroll.class]) {
      NSView* replaced = view;
      NSView* children = [replaced isKindOfClass:PeachMacScroll.class] ? ((NSScrollView*)replaced).documentView : replaced;
      view = scrolls ? [PeachMacScroll new] : [PeachMacView new];
      view.wantsLayer = YES;
      view.identifier = replaced.identifier;
      view.frame = replaced.frame;
      if ([view isKindOfClass:PeachMacScroll.class])
        static_cast<PeachMacView*>(((NSScrollView*)view).documentView).accessibilityMount = self;
      else if ([view isKindOfClass:PeachMacView.class]) {
        static_cast<PeachMacView*>(view).accessibilityMount = self;
        static_cast<PeachMacView*>(view).accessibilityNode = node.node;
      }
      NSView* container = scrolls ? ((NSScrollView*)view).documentView : view;
      for (NSView* child in children.subviews.copy) [container addSubview:child];
      [replaced.superview replaceSubview:replaced with:view];
      _views[key] = view;
      _viewIndex[node.node] = view;
      if (NSString* tip = _tooltips[key]) view.toolTip = tip;
    }
    if (!view) {
      if (scrolls) {
        if (_idleScrolls.count) {
          NSUInteger pick = _idleScrolls.count - 1;
          if (model.scroll->size() >= kScrollValues) {
            const uint32_t sflags = uint32_t((*model.scroll)[kScrollFlags]);
            const BOOL scss = node.kind != PEACH_NODE_SCROLL;
            const BOOL sind = !(sflags & kScrollCssHideIndicators);
            const BOOL svert = scss ? sind && (sflags & kScrollCssUserY) : !(sflags & kScrollHorizontal);
            const BOOL shoriz = scss ? sind && (sflags & kScrollCssUserX) : bool(sflags & kScrollHorizontal);
            for (NSUInteger si = _idleScrolls.count; si-- > 0;) {
              PeachMacScroll* cand = _idleScrolls[si];
              if (cand.hasVerticalScroller == svert && cand.hasHorizontalScroller == shoriz) {
                pick = si;
                break;
              }
            }
          }
          view = _idleScrolls[pick];
          [_idleScrolls removeObjectAtIndex:pick];
        } else {
          view = [PeachMacScroll new];
        }
      } else {
        view = node.kind == PEACH_NODE_TEXT && !isInput ? [PeachMacParagraph new]
          : _safeAreas[key] ? [PeachMacSafeAreaView new] : [PeachMacView new];
      }
      view.wantsLayer = YES;
      view.identifier = [NSString stringWithFormat:@"peach-%llu", node.node];
      _views[key] = view;
      _viewIndex[node.node] = view;
      if (NSString* tip = _tooltips[key]) view.toolTip = tip;
      if ([view isKindOfClass:PeachMacScroll.class])
        static_cast<PeachMacView*>(((NSScrollView*)view).documentView).accessibilityMount = self;
      else if ([view isKindOfClass:PeachMacView.class]) {
        static_cast<PeachMacView*>(view).accessibilityMount = self;
        static_cast<PeachMacView*>(view).accessibilityNode = node.node;
      }
      if (_safeAreas[key]) static_cast<PeachMacSafeAreaView*>(view).scope = _safeAreas[key];
    }
    if (view.appearance != appearance) view.appearance = appearance;
    if ([view isKindOfClass:PeachMacView.class] && static_cast<PeachMacView*>(view).peachHit != node.hit)
      static_cast<PeachMacView*>(view).peachHit = node.hit;
    scroll = [view isKindOfClass:PeachMacScroll.class] ? (PeachMacScroll*)view : nil;
    preMountScrollOffset = scroll ? scroll.contentView.bounds.origin : NSZeroPoint;
    scroll.mounting = YES;
    NSView* parent = [self container:host];
    NSView* clipHost = findObj(_clipHosts, node.node);
    if (transformedHost) {
      if (!clipHost) {
        clipHost = [PeachMacClipHost new];
        _clipHosts[node.node] = clipHost;
        static_cast<PeachMacView*>(clipHost).accessibilityMount = self;
        clipHost.wantsLayer = YES;
        if (view.superview == parent) [parent replaceSubview:view with:clipHost];
        [clipHost addSubview:view];
      }
      if (clipHost.superview != parent && !reorderedParents.contains(model.parent) && !reorderedParents.contains(host))
        [parent addSubview:clipHost];
      const NSRect clipFrame = projection.clips ? clipBounds(parent.layer) : frame;
      const NSRect hostedClipFrame = NSOffsetRect(clipFrame, offset.x, offset.y);
      if (!NSEqualRects(clipHost.frame, hostedClipFrame)) clipHost.frame = hostedClipFrame;
      clipHost.clipsToBounds = projection.clips;
      CGPathRef clipShape = projection.clips ? PeachCreateProjectedClipPath(slot, clipFrame) : nullptr;
      PeachMaskProjectedClip(clipHost.layer, clipShape, clipFrame);
      if (clipShape) CGPathRelease(clipShape);
      frame.origin.x -= clipFrame.origin.x;
      frame.origin.y -= clipFrame.origin.y;
      CATransform3D local = transform;
      if (projection.clips && !CATransform3DIsIdentity(transform)) {
        const auto [x, y] = frame.origin;
        local = CATransform3DConcat(CATransform3DTranslate(transform, -x, -y, 0), CATransform3DMakeTranslation(x, y, 0));
      }
      if (!CATransform3DEqualToTransform(clipHost.layer.sublayerTransform, local)) clipHost.layer.sublayerTransform = local;
    } else {
      if (clipHost) {
        [view removeFromSuperview];
        if (!placed && clipHost.superview == parent) [parent replaceSubview:clipHost with:view];
        else [clipHost removeFromSuperview];
        _clipHosts.erase(node.node);
      }
      if (!placed && view.superview != parent && !reorderedParents.contains(model.parent) && !reorderedParents.contains(host))
        [parent addSubview:view];
    }
    if (!placed) {
      const NSRect targetFrame = transformedHost ? frame : NSOffsetRect(frame, offset.x, offset.y);
      const NSRect previous = view.frame;
      const BOOL moved = !NSEqualPoints(previous.origin, targetFrame.origin);
      const BOOL resized = !NSEqualSizes(previous.size, targetFrame.size);
      if (moved && resized) view.frame = targetFrame;
      else if (moved) [view setFrameOrigin:targetFrame.origin];
      else if (resized) [view setFrameSize:targetFrame.size];
    }
    NSGlassEffectView* glass = _glass.count ? _glass[key] : nil;
    if (glass && glass.superview != view) {
      glass.frame = view.bounds;
      [view addSubview:glass];
    }
    if (glass && !NSEqualRects(glass.contentView.frame, glass.bounds))
      glass.contentView.frame = glass.bounds;
    backing = view.layer;
  } else {
    backing = findObj(_layers, node.node);
    const BOOL isText = node.kind == PEACH_NODE_TEXT && !isInput;
    if (backing && isText != [backing isKindOfClass:PeachMacParagraphLayer.class]) {
      [backing removeFromSuperlayer];
      backing = nil;
    }
    if (!backing) {
      if (isText) {
        PeachMacParagraphLayer* paragraph = [PeachMacParagraphLayer layer];
        paragraph.peachNode = node.node;
        backing = paragraph;
      } else {
        PeachMacLayer* box = [PeachMacLayer layer];
        box.peachNode = node.node;
        backing = box;
      }
      _layers[node.node] = backing;
    }
    CALayer* parentLayer = [self hostLayer:model.parent];
    CALayer* clipLayer = findObj(_clipLayers, node.node);
    if (!placed && projection.clips) {
      if (!clipLayer) {
        clipLayer = [PeachMacLayer layer];
        clipLayer.masksToBounds = YES;
        _clipLayers[node.node] = clipLayer;
        [clipLayer addSublayer:backing];
      }
      if (clipLayer.superlayer != parentLayer && !reorderedParents.contains(model.parent) && !reorderedParents.contains(host))
        [parentLayer addSublayer:clipLayer];
      const NSRect clipFrame = clipBounds(parentLayer);
      applyLayerGeometry(clipLayer, NSOffsetRect(clipFrame, offset.x, offset.y));
      CGPathRef clipShape = PeachCreateProjectedClipPath(slot, clipFrame);
      PeachMaskProjectedClip(clipLayer, clipShape, clipFrame);
      CGPathRelease(clipShape);
      frame.origin.x -= clipFrame.origin.x;
      frame.origin.y -= clipFrame.origin.y;
    } else {
      if (clipLayer) {
        [backing removeFromSuperlayer];
        [clipLayer removeFromSuperlayer];
        _clipLayers.erase(node.node);
      }
      if (!placed && backing.superlayer != parentLayer && !reorderedParents.contains(model.parent) &&
          !reorderedParents.contains(host))
        [parentLayer addSublayer:backing];
      frame.origin.x += offset.x;
      frame.origin.y += offset.y;
    }
    if (!placed) applyLayerGeometry(backing, frame);
  }
  if (wasElided) mountChildren();

  if (backing.opacity != float(f[kOpacity])) backing.opacity = f[kOpacity];
  if (transformedHost) transform = CATransform3DIdentity;
  if (!CATransform3DEqualToTransform(backing.transform, transform)) backing.transform = transform;
  LayerModel paint;
  if (model.kind == kGroupLayer && _tree.model(layer + 1, paint)) model.paint = paint.paint;
  auto [cssRadii, curves] = PeachLayerCssCorners(model, scale);
  if (!cssRadii && std::any_of(f + kCornerRadii, f + kCornerRadii + 3, [&](double radius) { return radius != f[kRadius]; })) {
    cssRadii.emplace();
    for (size_t i = 0; i < cssRadii->size(); ++i)
      (*cssRadii)[i] = std::max(0.0, double(i < 2 ? f[kRadius] : f[kCornerRadii + i / 2 - 1]) / scale);
  }
  const auto contour = [&](CGRect rect, const std::array<CGSize, 4>& radii) {
    return roundedPath(rect, radii, curves ? &*curves : nullptr);
  };
  std::array<CGSize, 4> corners;
  for (size_t i = 0; i < corners.size(); ++i) {
    const double radius = std::max(0.0, f[kRadius] / scale);
    corners[i] = cssRadii ? CGSizeMake((*cssRadii)[2 * i], (*cssRadii)[2 * i + 1])
                         : CGSizeMake(radius, radius);
  }
  const bool uniform = !curves && (!cssRadii || std::all_of(cssRadii->begin() + 1, cssRadii->end(),
      [&](double radius) { return radius == (*cssRadii)[0]; }));
  const CGFloat cornerRadius = uniform
    ? std::clamp(double(corners[0].width), 0.0, std::min(frame.size.width, frame.size.height) / 2) : 0;
  if (backing.cornerRadius != cornerRadius) backing.cornerRadius = cornerRadius;
  // a view's backing layer turns on its view's clipping whenever its corner radius is set, which
  // would cut away box shadows and overflow, so clipping follows the node after the radius
  // AppKit owns a scroll view's layer and repaints its background and border, so the
  // box paints on a layer of ours beneath the transparent clip view
  CALayer* fill = backing;
  if (scroll) {
    fill = objc_getAssociatedObject(backing, &scrollFillKey);
    if (!fill) {
      fill = [CALayer layer];
      fill.zPosition = -1;
      objc_setAssociatedObject(backing, &scrollFillKey, fill, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      [backing insertSublayer:fill atIndex:0];
    }
    if (!CGRectEqualToRect(fill.frame, backing.bounds)) fill.frame = backing.bounds;
    if (fill.cornerRadius != cornerRadius) fill.cornerRadius = cornerRadius;
  }
  // a scroll view's clip view clips its content, so its own layer keeps the box's shadow
  const BOOL clips = !scroll && (node.clips || node.kind == PEACH_NODE_IMAGE);
  if (view && view.clipsToBounds != clips) view.clipsToBounds = clips;
  if (backing.masksToBounds != clips) backing.masksToBounds = clips;
  if (scroll && scroll.contentView.layer.cornerRadius != cornerRadius) scroll.contentView.layer.cornerRadius = cornerRadius;
  // clip-path, masks and a list row's reveal wrap the corner mask, so they come off while it changes
  PeachMacMasks* masks = objc_getAssociatedObject(backing, &masksKey);
  if (masks && masks->outer) {
    CALayer* corner = masks->inner.mask;
    masks->inner.mask = nil;
    if (backing.mask == masks->outer) backing.mask = corner;
    masks->outer = masks->inner = nil;
  }
  const auto addMask = [&](CALayer* mask) {
    if (!masks) {
      masks = [PeachMacMasks new];
      objc_setAssociatedObject(backing, &masksKey, masks, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (!masks->inner) masks->inner = mask;
    mask.mask = masks->outer;
    masks->outer = mask;
  };
  const auto installImages = [&](int from, bool background) {
    for (const auto id : peach_core_impl::painterMissingPaintImages(_core, from, background)) {
      CGImageRef pixels = [resourceImage(_core, id) CGImageForProposedRect:nullptr context:nil hints:nil];
      if (pixels) peach_core_impl::painterInstallPaintImage(_core, id, PeachSkRasterImage(pixels));
    }
  };
  CALayer* clipped = scroll ? scroll.contentView.layer : backing;
  CAShapeLayer* radiusMask = objc_getAssociatedObject(clipped, &radiusMaskKey);
  if (!uniform && node.clips) {
    if (!radiusMask) {
      radiusMask = [CAShapeLayer layer];
      objc_setAssociatedObject(clipped, &radiusMaskKey, radiusMask, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    radiusMask.frame = clipped.bounds;
    CGPathRef path = contour(clipped.bounds, corners);
    radiusMask.path = path;
    CGPathRelease(path);
    if (clipped.mask != radiusMask) clipped.mask = radiusMask;
  } else if (radiusMask && clipped.mask == radiusMask) {
    clipped.mask = nil;
  }
  const BOOL doubleSided = model.paint->empty() || model.paint->front() != double(kPaintHideBackfaceItem);
  if (backing.doubleSided != doubleSided) backing.doubleSided = doubleSided;
  __attribute__((objc_precise_lifetime)) NSColor* background = nil;
  float shadowOpacity = 0;
  NSArray<CALayer*>* oldDecorations = objc_getAssociatedObject(backing, &boxShadowKey);
  for (CALayer* decoration in oldDecorations) [decoration removeFromSuperlayer];
  NSMutableArray<CALayer*>* boxShadows = model.paint->empty() ? nil : [NSMutableArray array];
  BOOL hasBorders = NO;
  std::array<CGFloat, 4> shadowWidths{};
  BOOL resolvedShadowWidths = NO;
  int borderAreaSlot = -1;
  std::span<const double> fragments;
  bool clone = false, rtl = false;
  std::array<sk_sp<SkImage>, 2> borderAreaRasters;
  for (size_t at = 0; at < model.paint->size();) {
    const int raw = int((*model.paint)[at]), count = int((*model.paint)[at + 1]);
    const bool area = (raw & kPaintBorderAreaClipped) != 0;
    const bool text = (raw & kPaintGlyphClipped) != 0;
    const int kind = area ? raw & kPaintKindMask : raw & ~kPaintNearest;
    const double* v = model.paint->data() + at + 2;
    if (kind == kPaintInlineFragmentsItem) {
      clone = v[0];
      rtl = v[1];
      fragments = {v + 2, size_t(count - 2)};
    } else if (!fragments.empty() && !area && (kind == kPaintFillItem || kind == kPaintBorderItem)) {
      for (size_t i = 0; i < fragments.size(); i += 4) {
        const bool first = i == 0, last = i + 4 == fragments.size();
        const bool left = clone || (rtl ? last : first);
        const bool right = clone || (rtl ? first : last);
        auto radii = corners;
        if (!left) radii[0] = radii[3] = CGSizeZero;
        if (!right) radii[1] = radii[2] = CGSizeZero;
        CAShapeLayer* line = [CAShapeLayer layer];
        const double x = std::round(fragments[i]), y = std::round(fragments[i + 1]);
        line.frame = CGRectMake(x / scale, y / scale,
            (std::round(fragments[i + 2]) - x) / scale, (std::round(fragments[i + 3]) - y) / scale);
        if (kind == kPaintFillItem) {
          CGPathRef path = contour(line.bounds, radii);
          line.path = path;
          CGPathRelease(path);
          line.fillColor = [NSColor colorWithSRGBRed:v[0] green:v[1] blue:v[2] alpha:v[3]].CGColor;
        } else {
          std::array<double, 21> border;
          std::copy_n(v, border.size(), border.begin());
          if (!left) border[3] = 0;
          if (!right) border[1] = 0;
          std::array<double, 8> sizes;
          for (size_t i = 0; i < radii.size(); ++i) {
            sizes[2 * i] = radii[i].width;
            sizes[2 * i + 1] = radii[i].height;
          }
          applyBorders(line, 0, border.data(), scale, sizes, curves);
        }
        [backing insertSublayer:line atIndex:unsigned(boxShadows.count)];
        [boxShadows addObject:line];
      }
    } else if (kind == kPaintBorderAreaMaskItem) {
      borderAreaSlot = int(v[0]);
    } else if (kind == kPaintClipPathItem) {
      CAShapeLayer* mask = [CAShapeLayer layer];
      mask.frame = backing.bounds;
      if (v[0]) mask.fillRule = kCAFillRuleEvenOdd;
      CGPathRef path = PeachPaintClipPath(v, count, scale);
      mask.path = path;
      CGPathRelease(path);
      addMask(mask);
    } else if (kind == kPaintGradientMaskItem) {
      // a list row's reveal, cut at the end of its fade
      CALayer* mask = [CALayer layer];
      mask.backgroundColor = NSColor.whiteColor.CGColor;
      mask.frame = CGRectMake(0, 0, (v[7] ?: 1) * v[3] / scale, (v[8] ?: 1) * v[4] / scale);
      addMask(mask);
    } else if (kind == kPaintRasterMaskItem) {
      CALayer* mask = [CALayer layer];
      mask.frame = backing.bounds;
      addMask(mask);
      installImages(int(v[0]), false);
      auto& raster = masks->raster;
      peach_paint::rasterCssMask(int(v[0]), scale, raster);
      if (CGImageRef pixels = PeachRasterCGImage(raster.image)) {
        CALayer* draw = [CALayer layer];
        draw.frame = CGRectMake(raster.pixels.x() / scale, raster.pixels.y() / scale,
                                raster.pixels.width() / scale, raster.pixels.height() / scale);
        draw.contentsScale = scale;
        draw.contents = (__bridge id)pixels;
        CGImageRelease(pixels);
        [mask addSublayer:draw];
      }
    } else if (kind == kPaintBlendedBackgroundItem) {
      const int slot = int(v[0]);
      installImages(slot, true);
      CALayer* decoration = PeachRasterBackgroundLayer(backing.bounds, slot, scale, v[2] != 0);
      [backing insertSublayer:decoration atIndex:unsigned(boxShadows.count)];
      [boxShadows addObject:decoration];
    } else if (kind == kPaintFillItem && count == 4 && uniform && !area) {
      background = [NSColor colorWithSRGBRed:v[0] green:v[1] blue:v[2] alpha:v[3]];
    } else if (kind == kPaintFillItem || kind == kPaintGradientItem || kind == kPaintBackgroundImageItem) {
      const auto path = [&](CGRect rect, const std::array<CGSize, 4>& radii) {
        if (area) return CGPathCreateWithRect(rect, nullptr);
        return curves ? PeachInsetCssCornerPath(backing.bounds, rect, corners, *curves) : roundedPath(rect, radii);
      };
      CALayer* decoration;
      if (kind == kPaintGradientItem) {
        decoration = PeachGradient(v, count, backing.bounds,
            area ? std::array<CGSize, 4>{} : corners, false, path);
      } else if (kind == kPaintBackgroundImageItem) {
        const auto resource = peach_resource(v[0]);
        NSImage* source = resourceImage(_core, resource);
        CALayer* image = [CALayer layer];
        if (raw & kPaintNearest) PeachApplyImageSampling(image, true);
        decoration = PeachPlaceBackgroundLayer(image, backing.bounds, v + 1,
            count == 13 ? v + 9 : nullptr, area ? std::array<CGSize, 4>{} : corners, path);
        if (CGImageRef pixels = PeachSvgCGImage(_core, resource, image.bounds.size, scale)) {
          image.contents = (__bridge id)pixels;
          CGImageRelease(pixels);
        } else image.contents = (__bridge id)[source CGImageForProposedRect:nullptr context:nil hints:nil];
      } else {
        CGColorRef color = [NSColor colorWithSRGBRed:v[0] green:v[1] blue:v[2] alpha:v[3]].CGColor;
        CGPathRef fillPath = PeachBackgroundPath(backing.bounds, corners, !area && count == 8 ? v + 4 : nullptr, path);
        CAShapeLayer* fill = [CAShapeLayer layer];
        fill.path = fillPath; fill.fillColor = color;
        CGPathRelease(fillPath);
        decoration = fill;
      }
      if (area)
        PeachApplyBorderAreaMask(decoration, backing.bounds.size, borderAreaSlot, scale, text,
                                 borderAreaRasters[text]);
      [backing insertSublayer:decoration atIndex:unsigned(boxShadows.count)];
      [boxShadows addObject:decoration];
    }
    else if (kind == kPaintCssBorderImageItem || kind == kPaintGeneratedBorderImageItem) {
      const bool generated = kind == kPaintGeneratedBorderImageItem;
      NSImage* source = generated ? nil : resourceImage(_core, peach_resource(v[4]));
      CGImageRef contents = generated ? PeachBorderImageCGImage(int(v[4]))
          : [source CGImageForProposedRect:nullptr context:nil hints:nil];
      for (size_t offset = kBorderImageHeader; offset < size_t(count); offset += kBorderImagePiece) {
        const double* piece = v + offset;
        CALayer* image = [CALayer layer];
        if (raw & kPaintNearest) PeachApplyImageSampling(image, true);
        image.contents = (__bridge id)contents;
        image.contentsRect = CGRectMake(piece[0], piece[1], piece[2], piece[3]);
        CALayer* decoration = PeachPlaceBorderImagePiece(image, piece, scale);
        [backing insertSublayer:decoration atIndex:unsigned(boxShadows.count)];
        [boxShadows addObject:decoration];
      }
      if (generated && contents) CGImageRelease(contents);
    }
    else if (kind == kPaintBorderItem) {
      applyBorders(fill, fill == backing ? boxShadows.count : 0, v, scale, uniform ? std::nullopt : cssRadii, curves);
      hasBorders = YES;
    }
    else if (kind == kPaintOutlineItem) {
      CAShapeLayer* outline = PeachOutline(v, scale, backing.bounds, corners, contour);
      if (outline) { [backing insertSublayer:outline atIndex:unsigned(boxShadows.count)]; [boxShadows addObject:outline]; }
    }
    else if (kind == kPaintShadowItem) { backing.shadowOffset = CGSizeMake(v[0] / scale, v[1] / scale); backing.shadowRadius = v[2] / scale;
      backing.shadowColor = [NSColor colorWithSRGBRed:v[4] green:v[5] blue:v[6] alpha:1].CGColor; shadowOpacity = v[7]; }
    else if (kind == kPaintBoxShadowItem) {
      if (v[8] && !resolvedShadowWidths) {
        shadowWidths = PeachBoxShadowBorderWidths(*model.paint, kPaintBorderItem, scale);
        resolvedShadowWidths = YES;
      }
      auto shadowCorners = corners;
      if (!cssRadii)
        shadowCorners.fill(CGSizeMake(backing.cornerRadius, backing.cornerRadius));
      CALayer* shadow = PeachBoxShadow(v, scale, backing.bounds, shadowCorners, [&](CGRect rect, const std::array<CGSize, 4>& radii, bool reverse) {
        CGPathRef path = contour(rect, radii);
        if (!reverse) return path;
        CGPathRef reversed = CGPathCreateCopy([NSBezierPath bezierPathWithCGPath:path].bezierPathByReversingPath.CGPath);
        CGPathRelease(path);
        return reversed;
      }, shadowWidths, nil, bool(cssRadii), bool(curves));
      if (shadow) {
        [backing insertSublayer:shadow atIndex:unsigned(boxShadows.count)];
        [boxShadows addObject:shadow];
      }
    }
    at += count + 2;
  }
  if (masks && masks->outer) {
    CALayer* corner = backing.mask;
    backing.mask = nil;
    masks->inner.mask = corner;
    backing.mask = masks->outer;
  }
  if (oldDecorations || boxShadows.count)
    objc_setAssociatedObject(backing, &boxShadowKey, boxShadows.count ? boxShadows : nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  const CGColorRef color = background.CGColor, current = fill.backgroundColor;
  if (color != current && (!color || !current || !CGColorEqualToColor(color, current)))
    fill.backgroundColor = color;
  if (backing.shadowOpacity != shadowOpacity) backing.shadowOpacity = shadowOpacity;
  if (!hasBorders) {
    if (fill.borderWidth) fill.borderWidth = 0;
    clearBorders(fill);
  }
  if (node.kind == PEACH_NODE_TEXT && !isInput) {
    const peach_text_record* record;
    PeachMacParagraphLayer* paragraph = [backing isKindOfClass:PeachMacParagraphLayer.class]
      ? (PeachMacParagraphLayer*)backing : nil;
    if (paragraph) {
      NSView* selectionView = view.window ? view : _root;
      if (peach_text_record_read(_core, node.node, &record) == PEACH_OK) {
        [paragraph update:_text record:record scale:scale];
        [paragraph showSelection:node.node core:_core inView:selectionView];
      } else [paragraph showInline:node core:_core scale:scale inView:selectionView];
    }
  } else if (scroll) {
    const auto& values = *model.scroll;
    if (values.size() >= kScrollValues) {
      scroll.core = _core; scroll.node = node.node; scroll.surface = _surface;
      const uint32_t flags = uint32_t(values[kScrollFlags]);
      scroll.enabled = flags & kScrollEnabled;
      const BOOL css = node.kind != PEACH_NODE_SCROLL;
      const BOOL indicators = !(flags & kScrollCssHideIndicators);
      const BOOL vertical = css ? indicators && (flags & kScrollCssUserY) : !(flags & kScrollHorizontal);
      const BOOL horizontal = css ? indicators && (flags & kScrollCssUserX) : bool(flags & kScrollHorizontal);
      if (scroll.hasVerticalScroller != vertical) scroll.hasVerticalScroller = vertical;
      if (scroll.hasHorizontalScroller != horizontal) scroll.hasHorizontalScroller = horizontal;
      const auto bounce = [&](uint32_t axis) {
        return flags & (css ? axis : kScrollBounces) ? NSScrollElasticityAutomatic : NSScrollElasticityNone;
      };
      const auto verticalElasticity = bounce(kScrollCssBounceY), horizontalElasticity = bounce(kScrollCssBounceX);
      if (scroll.verticalScrollElasticity != verticalElasticity) scroll.verticalScrollElasticity = verticalElasticity;
      if (scroll.horizontalScrollElasticity != horizontalElasticity) scroll.horizontalScrollElasticity = horizontalElasticity;
      scroll.horizontal = css ? bool((flags & kScrollCssUserX) && !(flags & kScrollCssUserY)) : bool(flags & kScrollHorizontal);
      scroll.css = css;
      scroll.cssAxes = flags & (kScrollCssUserX | kScrollCssUserY);
      const NSPoint shift = NSMakePoint(values[kScrollContentShiftX], values[kScrollContentShiftY]);
      const NSPoint previousShift = scroll.appliedContentShift;
      scroll.appliedContentShift = shift;
      const NSPoint contentShift = NSMakePoint(shift.x - previousShift.x, shift.y - previousShift.y);
      const NSRect document = NSMakeRect(0, 0, values[kScrollContentWidth], values[kScrollContentHeight]);
      if (!NSEqualRects(scroll.documentView.frame, document)) scroll.documentView.frame = document;
      const BOOL wasMounted = scroll.mounted;
      scroll.mounted = YES;
      NSPoint target = NSMakePoint(node.scroll_x, node.scroll_y);
      BOOL applyTarget = YES;
      if (!css && wasMounted) {
        // appkit can deliver wheel movement before the core's anchor shift mounts.
        const double correction = scroll.horizontal ? contentShift.x : contentShift.y;
        if (correction != 0) {
          const NSSize clipSize = scroll.contentView.bounds.size;
          const CGFloat maxX = std::max(0.0, document.size.width - clipSize.width);
          const CGFloat maxY = std::max(0.0, document.size.height - clipSize.height);
          target = scroll.horizontal
            ? NSMakePoint(std::clamp(preMountScrollOffset.x + correction, 0.0, maxX), preMountScrollOffset.y)
            : NSMakePoint(preMountScrollOffset.x, std::clamp(preMountScrollOffset.y + correction, 0.0, maxY));
        } else {
          applyTarget = NO;
          target = scroll.contentView.bounds.origin;
        }
      }
      scroll.mountedOffset = target;
      if (applyTarget && !NSEqualPoints(scroll.contentView.bounds.origin, target)) {
        [scroll.contentView scrollToPoint:target];
        [scroll reflectScrolledClipView:scroll.contentView];
      }
      const NSPoint after = scroll.contentView.bounds.origin;
      if (!NSEqualPoints(after, preMountScrollOffset)) {
        const NSPoint prev = scroll.mountTravel;
        scroll.mountTravel = NSMakePoint(prev.x + (after.x - preMountScrollOffset.x),
                                         prev.y + (after.y - preMountScrollOffset.y));
      }
    }
  }
  scroll.mounting = NO;
  if (node.kind == PEACH_NODE_VECTOR) peachVectorShow(backing, _core, node.node, backing.bounds.size, scale);
  if (node.kind == PEACH_NODE_IMAGE) {
    peach_image_draw draw;
    CALayer* imageLayer = objc_getAssociatedObject(backing, &imageLayerKey);
    if (peach_image_read(_core, node.node, &draw) == PEACH_OK) {
      if (!imageLayer) {
        imageLayer = [CALayer layer];
        imageLayer.actions = peachNoLayerActions();
        [backing addSublayer:imageLayer];
        objc_setAssociatedObject(backing, &imageLayerKey, imageLayer, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      }
      const auto viewport = CGSizeMake(draw.place.width, draw.place.height);
      if (CGImageRef pixels = PeachSvgCGImage(_core, draw.resource, viewport, scale)) {
        imageLayer.contents = (__bridge id)pixels;
        CGImageRelease(pixels);
      } else {
        imageLayer.contents = (__bridge id)[resourceImage(_core, draw.resource) CGImageForProposedRect:nullptr context:nil hints:nil];
      }
      PeachApplyImageSampling(imageLayer, peach_core_impl::imagePixelated(_core, node.node));
      imageLayer.contentsScale = scale;
      const CGRect imgFrame = CGRectMake(draw.place.x, draw.place.y, draw.place.width, draw.place.height);
      if (!CGRectEqualToRect(imageLayer.frame, imgFrame)) imageLayer.frame = imgFrame;
    } else if (imageLayer) {
      [imageLayer removeFromSuperlayer];
      objc_setAssociatedObject(backing, &imageLayerKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
  }
  if (PeachMacSymbol* symbol = _symbols[key]) {
    NSString* tint = symbol.cssTintColor;
    double rgba[4];
    if (tint) {
      NSColor* color = peach_node_css_color(_core, node.node, tint.UTF8String, [tint lengthOfBytesUsingEncoding:NSUTF8StringEncoding], rgba)
        ? [NSColor colorWithSRGBRed:rgba[0] green:rgba[1] blue:rgba[2] alpha:rgba[3]] : nil;
      [symbol setResolvedTintColor:color];
    }
    CALayer* symbolLayer = objc_getAssociatedObject(backing, &symbolLayerKey);
    if (!symbolLayer) {
      symbolLayer = [CALayer layer];
      symbolLayer.actions = peachNoLayerActions();
      [backing addSublayer:symbolLayer];
      objc_setAssociatedObject(backing, &symbolLayerKey, symbolLayer, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    [symbol renderIntoLayer:symbolLayer bounds:backing.bounds scale:scale appearance:appearance ?: _root.effectiveAppearance];
  } else if (CALayer* symbolLayer = objc_getAssociatedObject(backing, &symbolLayerKey)) {
    [symbolLayer removeFromSuperlayer];
    objc_setAssociatedObject(backing, &symbolLayerKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  if (!view) return;
  if (PeachMacTable* table = _tables[key]) {
    table.surface = _surface;
    [table mountIn:view];
  } else if (PeachMacTable* table = _tables[@(node.parent)]) {
    peach_list_row_record row{};
    if (peach_list_row_read(_core, node.node, &row) == PEACH_OK)
      [table placeRow:node.node index:row.index frame:frame];
  }
  NSView* control = _webViews[key] ?: [self videoView:key] ?: _controls[key];
  NSView* editor = isInput ? [_inputs show:view node:node.node] : nil;
  NSView* button = _controls[key].subviews.firstObject;
  NSView* peer = isInput ? editor : [button isKindOfClass:NSButton.class] ? button : nil;
  if (peer) {
    [peer setAccessibilityIdentifier:[self accessibilityIdentifierForNode:node.node]];
    [peer setAccessibilityLabel:[self accessibilityLabelForNode:node.node]];
    [peer setAccessibilityHelp:[self accessibilityHelpForNode:node.node]];
  }
  if (NSView* gpu = [_gpu view:node.node]) control = gpu;
  if (!isInput && control) {
    if (control.superview != view) [view addSubview:control];
    if (!NSEqualRects(control.frame, view.bounds)) control.frame = view.bounds;
  }
}

static NSString* axString(peach_accessibility_string value) {
  return value.len ? [[NSString alloc] initWithBytes:value.utf8 length:value.len encoding:NSUTF8StringEncoding] : nil;
}
static NSString* axComputed(peach_core* core, peach_node node, size_t (*read)(peach_core*, peach_node, char*, size_t)) {
  const size_t length = read(core, node, nullptr, 0);
  if (!length) return nil;
  std::string value(length, '\0');
  read(core, node, value.data(), value.size());
  return axString({value.data(), value.size()});
}
- (BOOL)readAccessibility:(peach_node)node record:(peach_accessibility_record*)record kind:(peach_node_kind*)kind {
  if (!node || !_core) return NO;
  if (peach_accessibility_read(_core, node, record) != PEACH_OK) return NO;
  if (kind) {
    peach_mount_node mountNode{};
    *kind = peach_layers_node(_core, peach_layers_id(node), &mountNode) == PEACH_OK ? mountNode.kind : PEACH_NODE_BOX;
  }
  return YES;
}
- (BOOL)isAccessibilityElementForNode:(peach_node)node {
  peach_accessibility_record a{}; peach_node_kind kind{};
  if (![self readAccessibility:node record:&a kind:&kind]) return NO;
  if ([_inputs holds:node] || [_controls[@(node)].subviews.firstObject isKindOfClass:NSButton.class]) return NO;
  return kind == PEACH_NODE_TEXT
    ? !(a.flags & (PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED))
    : (a.flags & PEACH_ACCESSIBILITY_ELEMENT) != 0;
}
- (NSAccessibilityRole)accessibilityRoleForNode:(peach_node)node {
  peach_accessibility_record a{}; peach_node_kind kind{};
  if (![self readAccessibility:node record:&a kind:&kind]) return NSAccessibilityUnknownRole;
  NSString* semantic = axString(a.semantic_role);
  if (@available(macOS 26, *)) {
    if ([semantic isEqualToString:@"heading"]) return NSAccessibilityHeadingRole;
  }
  if (kind == PEACH_NODE_TEXT && ![_inputs holds:node]) return NSAccessibilityStaticTextRole;
  static NSDictionary<NSString*, NSAccessibilityRole>* const roles = @{
    @"button": NSAccessibilityButtonRole, @"link": NSAccessibilityLinkRole, @"image": NSAccessibilityImageRole,
    @"checkbox": NSAccessibilityCheckBoxRole, @"switch": NSAccessibilityCheckBoxRole,
    @"radio": NSAccessibilityRadioButtonRole, @"radiogroup": NSAccessibilityRadioGroupRole,
    @"combobox": NSAccessibilityComboBoxRole, @"listbox": NSAccessibilityListRole,
    @"list": NSAccessibilityListRole, @"slider": NSAccessibilitySliderRole,
    @"progressbar": NSAccessibilityProgressIndicatorRole, @"tablist": NSAccessibilityTabGroupRole,
    @"tab": NSAccessibilityRadioButtonRole, @"tabpanel": NSAccessibilityGroupRole, @"group": NSAccessibilityGroupRole,
    @"menu": NSAccessibilityMenuRole, @"menubar": NSAccessibilityMenuBarRole,
    @"menuitem": NSAccessibilityMenuItemRole, @"menuitemcheckbox": NSAccessibilityMenuItemRole,
    @"menuitemradio": NSAccessibilityMenuItemRole, @"toolbar": NSAccessibilityToolbarRole,
  };
  NSAccessibilityRole fallback = NSAccessibilityUnknownRole;
  if (a.role == PEACH_ACCESSIBILITY_ROLE_BUTTON) fallback = NSAccessibilityButtonRole;
  if (a.role == PEACH_ACCESSIBILITY_ROLE_IMAGE) fallback = NSAccessibilityImageRole;
  if (a.role == PEACH_ACCESSIBILITY_ROLE_ADJUSTABLE) fallback = NSAccessibilitySliderRole;
  return (semantic ? roles[semantic] : nil) ?: fallback;
}
- (NSString*)accessibilityLabelForNode:(peach_node)node {
  peach_accessibility_record a{}; peach_node_kind kind{};
  if (![self readAccessibility:node record:&a kind:&kind]) return nil;
  const bool named = kind == PEACH_NODE_TEXT || a.label.len ||
    (a.flags & (PEACH_ACCESSIBILITY_ELEMENT | PEACH_ACCESSIBILITY_GROUP)) ||
    a.relation_count[PEACH_ACCESSIBILITY_LABELLED_BY] || a.html_label;
  return named ? axComputed(_core, node, peach_accessibility_label) : nil;
}
- (NSString*)accessibilityHelpForNode:(peach_node)node {
  peach_accessibility_record a{};
  if (![self readAccessibility:node record:&a kind:nullptr]) return nil;
  return (a.hint.len || a.relation_count[PEACH_ACCESSIBILITY_DESCRIBED_BY])
    ? axComputed(_core, node, peach_accessibility_description) : nil;
}
- (NSString*)accessibilityIdentifierForNode:(peach_node)node {
  peach_accessibility_record a{};
  if (![self readAccessibility:node record:&a kind:nullptr]) return nil;
  return axString(a.identifier);
}
- (id)accessibilityValueForNode:(peach_node)node {
  peach_accessibility_record a{}; peach_node_kind kind{};
  if (![self readAccessibility:node record:&a kind:&kind]) return nil;
  if (kind == PEACH_NODE_TEXT && ![_inputs holds:node]) {
    const peach_text_record* record = nullptr;
    if (peach_text_record_read(_core, node, &record) == PEACH_OK && record->len)
      return [[NSString alloc] initWithBytes:record->utf8 length:record->len encoding:NSUTF8StringEncoding];
    peach_mount_node mountNode{};
    if (peach_layers_node(_core, peach_layers_id(node), &mountNode) == PEACH_OK && mountNode.text_len)
      return [[NSString alloc] initWithBytes:mountNode.text length:mountNode.text_len encoding:NSUTF8StringEncoding];
    return @"";
  }
  if (a.has_range) return @(a.range[2]);
  if (a.flags & PEACH_ACCESSIBILITY_MIXED) return @2;
  if (a.flags & (PEACH_ACCESSIBILITY_CHECKED | PEACH_ACCESSIBILITY_UNCHECKED))
    return @((a.flags & PEACH_ACCESSIBILITY_CHECKED) != 0);
  return axString(a.value);
}
- (BOOL)isAccessibilityEnabledForNode:(peach_node)node {
  peach_accessibility_record a{};
  return ![self readAccessibility:node record:&a kind:nullptr] || !(a.flags & PEACH_ACCESSIBILITY_DISABLED);
}
- (BOOL)isAccessibilitySelectedForNode:(peach_node)node {
  peach_accessibility_record a{};
  return [self readAccessibility:node record:&a kind:nullptr] && (a.flags & PEACH_ACCESSIBILITY_SELECTED) != 0;
}
- (BOOL)isAccessibilityExpandedForNode:(peach_node)node {
  peach_accessibility_record a{};
  return [self readAccessibility:node record:&a kind:nullptr] && (a.flags & PEACH_ACCESSIBILITY_EXPANDED) != 0;
}
- (id)accessibilityMinValueForNode:(peach_node)node {
  peach_accessibility_record a{};
  return [self readAccessibility:node record:&a kind:nullptr] && a.has_range ? @(a.range[0]) : nil;
}
- (id)accessibilityMaxValueForNode:(peach_node)node {
  peach_accessibility_record a{};
  return [self readAccessibility:node record:&a kind:nullptr] && a.has_range ? @(a.range[1]) : nil;
}
- (BOOL)popUpMenuForNode:(peach_node)node from:(NSView*)view {
  PeachMacTapMenu* menu = _menus[@(node)];
  if (!menu || menu.context || menu.disabled) return NO;
  [menu popUpFrom:view];
  return YES;
}
// walk the DOM parent chain so a context menu still answers when CSS projection hoists a child view
- (NSMenu*)contextMenuForNode:(peach_node)node {
  if (!_menus.count) return nil;
  for (int slot = peach_core_impl::slotOf(_core, node); slot >= 0;
       slot = _core->table->integers(slot)[peach_scene::kParent]) {
    PeachMacTapMenu* menu = _menus[@(_core->table->handle(slot))];
    if (menu && menu.context && !menu.disabled) return [menu prepareMenu];
  }
  return nil;
}
- (NSMenu*)contextMenuAtEvent:(NSEvent*)event fallbackNode:(peach_node)fallback {
  if (!_menus.count) return nil;
  if (_root && event && _surface && event.window == _root.window) {
    const NSPoint point = [_root convertPoint:event.locationInWindow fromView:nil];
    const peach_node hit = peach_mount_hit_test(_core, _surface, point.x, point.y);
    if (hit) {
      if (NSMenu* menu = [self contextMenuForNode:hit]) return menu;
    }
  }
  return fallback ? [self contextMenuForNode:fallback] : nil;
}
- (BOOL)accessibilityActivatableForNode:(peach_node)node {
  peach_accessibility_record a{};
  if (![self readAccessibility:node record:&a kind:nullptr]) return NO;
  const bool available = !(a.flags & (PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED | PEACH_ACCESSIBILITY_DISABLED));
  return available && (a.flags & PEACH_ACCESSIBILITY_ACTIVATE);
}
- (BOOL)accessibilityAdjustableForNode:(peach_node)node {
  peach_accessibility_record a{};
  if (![self readAccessibility:node record:&a kind:nullptr]) return NO;
  const bool available = !(a.flags & (PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED | PEACH_ACCESSIBILITY_DISABLED));
  return available && (a.flags & PEACH_ACCESSIBILITY_ADJUST);
}
- (BOOL)isAccessibilityHiddenForNode:(peach_node)node {
  peach_accessibility_record a{};
  return [self readAccessibility:node record:&a kind:nullptr] &&
    (a.flags & (PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED)) != 0;
}
// retain one NSAccessibilityElement per exposed layer node so macOS AX IPC handles
// stay valid across calls, and flatten ignored layout wrappers just like NSView does
- (NSArray*)accessibilityLayerChildrenForLayer:(CALayer*)layer container:(NSView*)container parent:(id)parent {
  NSMutableArray* result = nil;
  for (CALayer* sub in layer.sublayers) {
    if (sub.hidden || [sub.delegate isKindOfClass:NSView.class]) continue;
    peach_node subNode = 0;
    if ([sub isKindOfClass:PeachMacLayer.class]) {
      subNode = static_cast<PeachMacLayer*>(sub).peachNode;
    } else if ([sub isKindOfClass:PeachMacParagraphLayer.class]) {
      subNode = static_cast<PeachMacParagraphLayer*>(sub).peachNode;
    } else {
      continue;
    }
    if (!subNode) {
      NSArray* nested = [self accessibilityLayerChildrenForLayer:sub container:container parent:parent];
      if (nested.count) {
        if (!result) result = [NSMutableArray array];
        [result addObjectsFromArray:nested];
      }
      continue;
    }
    if ([self isAccessibilityHiddenForNode:subNode]) continue;
    if (![self isAccessibilityElementForNode:subNode]) {
      NSArray* nested = [self accessibilityLayerChildrenForLayer:sub container:container parent:parent];
      if (nested.count) {
        if (!result) result = [NSMutableArray array];
        [result addObjectsFromArray:nested];
      }
      continue;
    }
    NSNumber* key = @(subNode);
    PeachMacAccessibilityElement* element = _axElements[key];
    if (!element) {
      element = [PeachMacAccessibilityElement new];
      element.mount = self;
      element.node = subNode;
      _axElements[key] = element;
      _axNodes.insert(subNode);
    }
    element.layer = sub;
    element.container = container;
    element.accessibilityParent = parent;
    if (!result) result = [NSMutableArray array];
    [result addObject:element];
  }
  return result ?: @[];
}
- (BOOL)performAccessibilityAction:(uint32_t)action forNode:(peach_node)node {
  return peach_accessibility_perform(_core, node, action) == PEACH_OK;
}
- (void)flushSplitLayouts {
  for (PeachMacSplit* split in _splits.objectEnumerator) [split flushLayout];
}
- (BOOL)settleSplitLayoutsDuringLiveResize:(BOOL)liveResize {
  BOOL sent = NO;
  for (PeachMacSplit* split in _splits.objectEnumerator) sent |= [split settleLayoutDuringLiveResize:liveResize];
  return sent;
}

static bool acceptsBackdrop(CALayer* layer) {
  return layer && !layer.hidden && layer.opacity == 1 && !layer.mask && !layer.cornerRadius &&
      CATransform3DIsIdentity(layer.transform) && !layer.compositingFilter && !layer.filters.count;
}

static CALayer* opaqueBackground(CALayer* layer) {
  if (!acceptsBackdrop(layer)) return nil;
  const CGColorRef color = layer.backgroundColor;
  if (color && CGColorGetAlpha(color) == 1) return layer;
  if (!CATransform3DIsIdentity(layer.sublayerTransform)) return nil;
  for (CALayer* child in layer.sublayers) {
    if (!CGRectContainsRect(child.frame, layer.bounds)) continue;
    if (CALayer* fill = opaqueBackground(child)) return fill;
  }
  return nil;
}

static bool retainsOpaqueBackground(CALayer* root, CALayer* paint) {
  const CGColorRef color = paint.backgroundColor;
  if (!color || CGColorGetAlpha(color) != 1) return false;
  for (CALayer* layer = paint; acceptsBackdrop(layer); layer = layer.superlayer)
    if (layer == root) return true;
  return false;
}

- (void)updateWindowBackdrop {
  NSWindow* window = _root.window;
  NSView* content = window.contentView;
  if (![content isKindOfClass:NSVisualEffectView.class] || _root.superview != content) {
    [_windowBackdrop removeFromSuperview];
    return;
  }
  const NSRect bounds = content.bounds;
  NSRect frame = bounds;
  NSView* source = nil;
  CALayer* paint = nil;
  for (PeachMacSplit* split in _splits.objectEnumerator) {
    NSView* pane = split.detailPane;
    if (pane.window != window || pane.hiddenOrHasHiddenAncestor) continue;
    const NSRect rect = [pane convertRect:pane.bounds toView:content];
    const CGFloat leading = NSMinX(rect);
    const NSRect trailing = NSMakeRect(leading, NSMinY(bounds), NSMaxX(bounds) - leading, NSHeight(bounds));
    if (NSIsEmptyRect(trailing) || !NSContainsRect(rect, trailing) || (paint && leading < NSMinX(frame))) continue;
    if (CALayer* fill = opaqueBackground(pane.subviews.firstObject.layer)) {
      paint = fill;
      source = pane;
      frame = trailing;
    }
  }
  if (!paint) {
    // the detail's active paint still owns the backdrop while its native size crosses the breakpoint.
    NSView* previousSource = _backdropSource;
    CALayer* previous = _backdropPaint;
    CALayer* previousRoot = previousSource == _root ? _root.layer : previousSource.subviews.firstObject.layer;
    if ((previousSource != _root || _root.inLiveResize) && _windowBackdrop.superview == content &&
        previousSource.window == window && !previousSource.hiddenOrHasHiddenAncestor &&
        retainsOpaqueBackground(previousRoot, previous)) {
      source = previousSource;
      paint = previous;
      frame = _windowBackdrop.frame;
    } else {
      source = _root;
      paint = opaqueBackground(_root.layer);
    }
    if (!paint) {
      [_windowBackdrop removeFromSuperview];
      return;
    }
  }
  _backdropSource = source;
  _backdropPaint = paint;
  if (!_windowBackdrop) {
    _windowBackdrop = [NSView new];
    _windowBackdrop.wantsLayer = YES;
    _windowBackdrop.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever;
    _windowBackdrop.layer.opaque = YES;
    _windowBackdrop.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  }
  if (!NSEqualRects(_windowBackdrop.frame, frame)) _windowBackdrop.frame = frame;
  const CGColorRef color = paint.backgroundColor, current = _windowBackdrop.layer.backgroundColor;
  if (!current || !CGColorEqualToColor(current, color)) _windowBackdrop.layer.backgroundColor = color;
  if (_windowBackdrop.superview != content)
    [content addSubview:_windowBackdrop positioned:NSWindowBelow relativeTo:nil];
}

- (peach_status)update:(peach_surface)surface {
  using namespace peach_core_impl;
  _surface = surface;
  const peach_core_impl::SurfaceScope scope(_core, surface);
  if (!scope) return PEACH_E_INVALID;
  const bool hasPlacementContainers = _containers.count || _splits.count || _presentations.count || _tables.count;
  peach_core_impl::layersSetAccessibilityClient(_core, surface, _accessibilityNeedsTree);
  struct Changes { PeachMacMount* owner; std::unordered_set<uint32_t> nodes, parents; bool valid = true; } changes{self};
  peach_status status = peach_layers_read(_core, surface, [](void* user, const double* ops, size_t count) {
    auto& c = *static_cast<Changes*>(user);
    for (size_t at = 0; at < count;) {
      int op = int(ops[at]); uint32_t id = uint32_t(ops[at + 1]);
      if (op == kOpParent) c.parents.insert(uint32_t(ops[at + 2]));
      if (op != kOpSurface) c.nodes.insert(id & ~uint32_t(1));
      at += 1 + LayerTree::operands(ops, at);
    }
    c.valid &= c.owner->_tree.apply(ops, count);
  }, &changes);
  if (status != PEACH_OK || !changes.valid) return status == PEACH_OK ? PEACH_E_INVALID : status;
  for (NSNumber* key in _attachments) changes.nodes.insert(peach_layers_id(key.unsignedLongLongValue));
  [_attachments removeAllObjects];
  changes.parents.merge(_portalParents);
  _portalParents.clear();

  // compute the minimal NSView spine (nodes hosting native AppKit controls/scroll/glass/split/input and their ancestors);
  // every other box/text/vector/image/symbol mounts directly as a pure CALayer to keep AppKit's AutoLayout tree tiny
  auto slotForLayer = [&](uint32_t layer) {
    if (layer <= kFrameLayer || layer % 2) return -1;
    const int slot = int((layer - 2) / 2);
    return live(_core, slot) && surfaceOwns(_core, slot) ? slot : -1;
  };
  std::unordered_set<uint32_t> placementLayers;
  if (hasPlacementContainers) {
    auto addPlacement = [&](NSNumber* k) {
      const uint32_t lid = peach_layers_id(k.unsignedLongLongValue);
      if (lid > kFrameLayer) placementLayers.insert(lid);
    };
    for (NSNumber* k in _containers) addPlacement(k);
    for (NSNumber* k in _splits) addPlacement(k);
    for (NSNumber* k in _tables) addPlacement(k);
    for (NSNumber* k in _presentations) {
      if (_presentations[k].open) addPlacement(k);
    }
  }
  auto isPlacementContainer = [&](uint32_t parentLayer) -> BOOL {
    return !placementLayers.empty() && placementLayers.contains(parentLayer);
  };
  std::unordered_set<uint32_t> viewRequired;
  std::unordered_set<uint32_t> skippedElided;
  std::vector<uint32_t> promoted;
  auto canElideAncestor = [&](uint32_t cur, const LayerModel& m) -> BOOL {
    const int slot = slotForLayer(cur);
    if (slot < 0 || isPlacementContainer(m.parent)) return NO;
    const auto node = _core->table->handle(slot);
    if ([self presents:node]) return NO;
    if (_viewIndex.contains(node) || _layers.contains(node)) return NO;
    return [self elides:slot model:m node:node projection:peach_paint::projectedPlacement(slot)];
  };
  auto markViewChain = [&](uint32_t startLayer) {
    for (uint32_t cur = startLayer; cur > kFrameLayer;) {
      LayerModel m;
      if (!_tree.model(cur, m)) break;
      if (cur != startLayer && canElideAncestor(cur, m)) {
        skippedElided.insert(cur);
        cur = m.parent;
        continue;
      }
      if (!viewRequired.insert(cur).second) break;
      auto found = _nodes.find(cur);
      if (found != _nodes.end() && !_viewIndex.contains(found->second) && (_layers.contains(found->second) || _elided.contains(cur))) {
        promoted.push_back(cur);
        changes.parents.insert(cur);
        changes.parents.insert(m.parent);
      }
      cur = m.parent;
    }
  };
  for (NSNumber* pkey in _presentations) {
    PeachMacPresentation* presentation = _presentations[pkey];
    if (!presentation.open) continue;
    markViewChain(peach_layers_id(pkey.unsignedLongLongValue));
    if (presentation.source) markViewChain(peach_layers_id(presentation.source));
    if (presentation.content) {
      const uint32_t contentLayer = peach_layers_id(presentation.content);
      markViewChain(contentLayer);
      changes.nodes.insert(contentLayer);
    }
  }
  const CGFloat updateScale = _root.window.backingScaleFactor ?: 1;
  const bool needsAttachmentLookup = peach_core_impl::layersHavePlatformAttachments(_core) || hasPlacementContainers;
  for (uint32_t layer : changes.nodes) {
    LayerModel model;
    if (!_tree.model(layer, model)) continue;
    if (!needsAttachmentLookup && model.scroll->empty() && !_elided.contains(layer)) {
      const auto existing = _nodes.find(layer);
      if (existing != _nodes.end() && _viewIndex.contains(existing->second) && peach_core_impl::slotOf(_core, existing->second) >= 0)
        markViewChain(layer);
      continue;
    }
    const int slot = slotForLayer(layer);
    if (slot < 0) continue;
    const auto node = _core->table->handle(slot);
    const auto kind = _core->table->slot(slot).kind;
    const auto* values = _core->table->doubles(slot);
    auto existingView = _viewIndex.find(node);
    const bool mountedScroll = existingView != _viewIndex.end() && [existingView->second isKindOfClass:PeachMacScroll.class];
    const BOOL scrolls = isScrollViewport(model, kind, values[peach_scene::kScrollX], values[peach_scene::kScrollY], updateScale, mountedScroll);
    const BOOL ownTabScreen = _tabScreenNodes.contains(node) || _splitHeaderNodes.contains(node);
    BOOL ownView = scrolls || ownTabScreen || _viewIndex.contains(node) || (_portalNames.count && _portalNames[@(node)] != nil) ||
      (layersHasPlatformFact(_core, node, LayerPlatformFact::attachment) && ({
        NSNumber* key = @(node);
        PeachMacTapMenu* tapMenu = _menus[key];
        _safeAreas[key] != nil || _glass[key] != nil ||
        _splits[key] != nil || _containers[key] != nil || _tabHosts[key] != nil || _presentations[key].open ||
        [_inputs holds:node] || _controls[key] != nil || [_gpu view:node] != nil ||
        _webViews[key] != nil || [self videoView:key] != nil || _tables[key] != nil || (tapMenu != nil && !tapMenu.context);
      })) ||
      isPlacementContainer(model.parent);
    // if an elided box stops being elidable while it has hosted NSView descendants, promote it to a view
    if (!ownView && _elided.contains(layer) &&
        ![self elides:slot model:model node:node projection:peach_paint::projectedPlacement(slot)]) {
      std::vector<uint32_t> hostedKids;
      [self hosted:*model.children into:hostedKids];
      for (uint32_t kid : hostedKids) {
        auto kf = _nodes.find(kid);
        if (viewRequired.contains(kid) ||
            (kf != _nodes.end() && (_viewIndex.contains(kf->second) || _clipHosts.contains(kf->second)))) {
          ownView = YES;
          break;
        }
      }
    }
    if (ownView) markViewChain(layer);
  }
  // appkit keeps a view's subview layers above any sublayer added to it by hand, so every child
  // drawn after an overlapping sibling with its own view needs a view too. disjoint VirtualList
  // rows never overlap, so pure-CALayer rows stay out of AppKit's NSView/tracking-area tree.
  auto isElidedParent = [&](uint32_t layer) -> bool {
    return !viewRequired.contains(layer) && (_elided.contains(layer) || skippedElided.contains(layer));
  };
  auto resolveHost = [&](uint32_t layer) -> uint32_t {
    uint32_t cur = layer;
    while (cur > kFrameLayer && isElidedParent(cur)) {
      // the previous host can refer to a slot that this frame has already reused
      LayerModel m;
      if (!_tree.model(cur, m)) break;
      cur = m.parent;
    }
    return cur;
  };
  std::unordered_set<uint32_t> parents;
  for (const auto* layers : {&changes.nodes, &viewRequired})
    for (uint32_t layer : *layers) {
      LayerModel model;
      if (_tree.model(layer, model)) parents.insert(resolveHost(model.parent));
    }
  auto isBoundedSibling = [&](uint32_t layer, CGPoint offset, NSRect& rectOut) -> bool {
    if (layer <= kFrameLayer) return false;
    const int slot = int((layer - 2) / 2);
    if (slot < 0 || size_t(slot) >= _core->cold.size()) return false;
    const auto& cold = _core->cold[slot];
    if (cold.hasTransform || cold.hasMotions()) return false;
    const auto kind = _core->table->slot(slot).kind;
    const int paintBits = _core->table->integers(slot)[peach_scene::kPaintBits];
    if (!cold.listRow && kind != PEACH_NODE_TEXT && kind != PEACH_NODE_SCROLL &&
        !(paintBits & peach_scene::kPaintClip)) return false;
    LayerModel cm;
    if (!_tree.model(layer, cm)) return false;
    rectOut = NSMakeRect(cm.fields[kTranslateX] + offset.x, cm.fields[kTranslateY] + offset.y,
        cm.fields[kWidth], cm.fields[kHeight]);
    return true;
  };
  std::vector<uint32_t> following;
  std::vector<std::pair<uint32_t, CGPoint>> hostedScan;
  auto collectHosted = [&](auto&& selfRef, const std::vector<uint32_t>& list, CGPoint offset) -> void {
    for (uint32_t c : list) {
      LayerModel cm;
      if (isElidedParent(c) && _tree.model(c, cm))
        selfRef(selfRef, *cm.children, CGPointMake(offset.x + cm.fields[kTranslateX], offset.y + cm.fields[kTranslateY]));
      else hostedScan.push_back({c, offset});
    }
  };
  for (uint32_t parent : parents) {
    if (parent == kFrameLayer || (hasPlacementContainers && [self placesChildren:parent])) continue;
    LayerModel model;
    if (parent != kRootLayer && !_tree.model(parent, model)) continue;
    hostedScan.clear();
    collectHosted(collectHosted, parent == kRootLayer ? _tree.roots() : *model.children, CGPointZero);
    bool unboundedView = false;
    std::vector<NSRect> boundedViewRects;
    CGFloat minViewY = std::numeric_limits<CGFloat>::infinity();
    CGFloat maxViewY = -std::numeric_limits<CGFloat>::infinity();
    auto recordView = [&](bool bounded, NSRect rect) {
      if (bounded) {
        boundedViewRects.push_back(rect);
        minViewY = std::min(minViewY, NSMinY(rect));
        maxViewY = std::max(maxViewY, NSMaxY(rect));
      } else {
        unboundedView = true;
      }
    };
    for (const auto& [child, childOffset] : hostedScan) {
      auto found = _nodes.find(child);
      const bool hasView = viewRequired.contains(child) ||
        (found != _nodes.end() && (_viewIndex.contains(found->second) || _clipHosts.contains(found->second)));
      if (hasView) {
        NSRect rowRect = NSZeroRect;
        const bool bounded = isBoundedSibling(child, childOffset, rowRect);
        recordView(bounded, rowRect);
      } else if (child > kFrameLayer) {
        if (unboundedView) {
          following.push_back(child);
        } else if (!boundedViewRects.empty()) {
          NSRect rowRect = NSZeroRect;
          const bool bounded = isBoundedSibling(child, childOffset, rowRect);
          bool overlaps = !bounded;
          if (!overlaps && NSMaxY(rowRect) > minViewY && NSMinY(rowRect) < maxViewY) {
            for (const NSRect& prev : boundedViewRects) {
              if (NSIntersectsRect(rowRect, prev)) {
                overlaps = true;
                break;
              }
            }
          }
          if (overlaps) {
            following.push_back(child);
            recordView(bounded, rowRect);
          }
        }
      }
    }
  }
  for (uint32_t layer : following) {
    markViewChain(layer);
    changes.nodes.insert(layer);
  }
  for (uint32_t layer : promoted) changes.nodes.insert(layer);

  [CATransaction begin]; [CATransaction setDisableActions:YES];
  // detach root-most retiring subtrees first so descendants leave the window in one AppKit pass instead of per-child
  std::unordered_set<const void*> retiringViews;
  std::vector<uint32_t> retiringLayers;
  std::vector<uint32_t> deletedLayers;
  NSMutableArray<NSView*>* retiringViewList = nil;
  for (uint32_t layer : changes.nodes) {
    auto found = _nodes.find(layer);
    LayerModel probe;
    const bool alive = _tree.model(layer, probe);
    if (alive) {
      if (found == _nodes.end()) continue;
      const int slot = slotForLayer(layer);
      if (slot >= 0 && _core->table->handle(slot) == found->second) continue;
    }
    retiringLayers.push_back(layer);
    if (!alive) deletedLayers.push_back(layer);
    if (found == _nodes.end()) continue;
    const peach_node rnode = found->second;
    if (NSView* v = findObj(_viewIndex, rnode)) {
      if (!retiringViewList) retiringViewList = [NSMutableArray array];
      retiringViews.insert((__bridge const void*)v);
      [retiringViewList addObject:v];
      if ([v isKindOfClass:PeachMacScroll.class]) {
        // the document hosts retiring children but stays attached to the pooled scroll's clip view
        if (NSView* doc = ((NSScrollView*)v).documentView)
          retiringViews.insert((__bridge const void*)doc);
      }
      if (_glass.count) {
        if (NSGlassEffectView* glass = _glass[@(rnode)]) {
          retiringViews.insert((__bridge const void*)glass);
          if (glass.contentView) retiringViews.insert((__bridge const void*)glass.contentView);
        }
      }
    }
    if (NSView* c = findObj(_clipHosts, rnode)) {
      if (!retiringViewList) retiringViewList = [NSMutableArray array];
      retiringViews.insert((__bridge const void*)c);
      [retiringViewList addObject:c];
    }
  }
  for (NSView* v in retiringViewList) {
    if (v.superview && !retiringViews.contains((__bridge const void*)v.superview))
      [v removeFromSuperview];
  }
  // retire all removed and reused layers before mounting new ones so pooled scrolls/buttons are reusable on the same frame
  _retiringViews = retiringViews.empty() ? nullptr : &retiringViews;
  for (uint32_t layer : retiringLayers) [self retire:layer];
  _retiringViews = nullptr;
  std::unordered_set<uint32_t> visited;
  visited.reserve(changes.nodes.size());
  // only mark deleted layers visited; reused layer IDs still need mount: for their new node
  for (uint32_t layer : deletedLayers) visited.insert(layer);
  const CGFloat scale = _root.window.backingScaleFactor ?: 1;
  for (uint32_t layer : changes.nodes)
    [self mount:layer changed:changes.nodes visited:visited viewRequired:viewRequired reorderedParents:changes.parents scale:scale];
  // defer off-window retired NSView deallocation off the active switch frame
  if (retiringViewList.count) {
    NSArray<NSView*>* deferred = retiringViewList;
    dispatch_async(dispatch_get_main_queue(), ^{ (void)deferred; });
  }
  const bool hasPresentations = _presentations.count != 0;
  // an elided box's children sit in its host, in its place among the host's children
  std::unordered_set<uint32_t> hosts;
  for (uint32_t parent : changes.parents) {
    const auto elided = _elided.find(parent);
    hosts.insert(elided == _elided.end() ? parent : elided->second.host);
  }
  // order hosts deepest-first so newly mounted view subtrees assemble off-window and attach in one pass
  std::vector<std::pair<int, uint32_t>> orderedHosts;
  orderedHosts.reserve(hosts.size());
  for (uint32_t parent : hosts) {
    int depth = 0;
    for (uint32_t cur = parent; cur > kRootLayer && depth < 64; ++depth) {
      LayerModel pm;
      if (!_tree.model(cur, pm)) break;
      cur = pm.parent;
    }
    orderedHosts.push_back({depth, parent});
  }
  std::sort(orderedHosts.begin(), orderedHosts.end(),
    [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<uint32_t> children;
  for (const auto& [_, parent] : orderedHosts) {
    if (hasPlacementContainers && [self placesChildren:parent]) continue;
    LayerModel model;
    if (parent != kRootLayer && !_tree.model(parent, model)) continue;
    children.clear();
    [self hosted:parent == kRootLayer ? _tree.roots() : *model.children into:children];
    NSView* hostView = [self container:parent];
    if (hostView) {
      NSView* previousView = nil;
      NSArray<NSView*>* existingSubviews = hostView.subviews;
      NSUInteger viewCursor = 0;
      for (uint32_t child : children) {
        auto found = _nodes.find(child);
        if (found == _nodes.end() || (hasPresentations && [self presents:found->second])) continue;
        const peach_node childNode = found->second;
        if (_portalNames.count && _portalNames[@(childNode)]) continue;
        if (_splitHeaderNodes.contains(childNode)) continue;
        NSView* childView = findObj(_clipHosts, childNode) ?: findObj(_viewIndex, childNode);
        if (!childView) continue;
        if (viewCursor < existingSubviews.count && existingSubviews[viewCursor] == childView) {
          ++viewCursor;
        } else {
          [hostView addSubview:childView positioned:NSWindowAbove relativeTo:previousView];
          existingSubviews = hostView.subviews;
          viewCursor = [existingSubviews indexOfObjectIdenticalTo:childView] + 1;
        }
        previousView = childView;
      }
    }
    CALayer* hostLayer = [self hostLayer:parent];
    if (!hostLayer) continue;
    CALayer* previousLayer = lastDecorationLayer(hostLayer);
    NSArray<CALayer*>* sublayers = hostLayer.sublayers;
    NSUInteger layerCursor = previousLayer ? [sublayers indexOfObjectIdenticalTo:previousLayer] + 1 : 0;
    for (uint32_t child : children) {
      auto found = _nodes.find(child);
      if (found == _nodes.end() || (hasPresentations && [self presents:found->second])) continue;
      const peach_node childNode = found->second;
      if (_portalNames.count && _portalNames[@(childNode)]) continue;
      if (_splitHeaderNodes.contains(childNode)) continue;
      if (NSView* childView = findObj(_clipHosts, childNode) ?: findObj(_viewIndex, childNode)) {
        previousLayer = childView.layer;
        layerCursor = previousLayer ? [sublayers indexOfObjectIdenticalTo:previousLayer] + 1 : 0;
        continue;
      }
      CALayer* childLayer = findObj(_clipLayers, childNode) ?: findObj(_layers, childNode);
      if (!childLayer) continue;
      if (layerCursor < sublayers.count && sublayers[layerCursor] == childLayer) {
        ++layerCursor;
      } else {
        if (previousLayer) [hostLayer insertSublayer:childLayer above:previousLayer];
        else [hostLayer insertSublayer:childLayer atIndex:0];
        sublayers = hostLayer.sublayers;
        layerCursor = [sublayers indexOfObjectIdenticalTo:childLayer] + 1;
      }
      previousLayer = childLayer;
    }
  }
  for (NSNumber* key in _portalNames) {
    const peach_node pnode = key.unsignedLongLongValue;
    NSView* content = findObj(_clipHosts, pnode) ?: findObj(_viewIndex, pnode);
    if (!content) continue;
    NSView* portal = self.portalView ? self.portalView(_portalNames[key]) : nil;
    if (content.superview != portal) {
      if (portal) [portal addSubview:content];
      else [content removeFromSuperview];
    }
    if (portal && !NSEqualRects(content.frame, portal.bounds)) content.frame = portal.bounds;
  }
  [_navigation beginUpdates];
  BOOL tabVisibilityChanged = NO;
  for (NSNumber* key in _tabHosts) tabVisibilityChanged |= [_tabHosts[key] applyVisibilityInViews:_views];
  for (NSNumber* key in _splits) [_splits[key] mountIn:_views[key] views:_views surface:surface];
  for (NSNumber* key in _containers) [_containers[key] mountIn:_views[key] views:_views];
  if (!changes.nodes.empty() || !changes.parents.empty())
    for (PeachMacTable* table in _tables.objectEnumerator) [table updateSelectedTextContrast];
  for (NSNumber* key in _tabHosts) [_tabHosts[key] mountChromeIn:_views[key] visibilityChanged:tabVisibilityChanged];
  [_navigation endUpdates];
  if (tabVisibilityChanged) [self updateWindowBackdrop];
  if (_presentations.count) {
    NSArray<NSNumber*>* presentationKeys = [_presentations.allKeys sortedArrayUsingComparator:^NSComparisonResult(NSNumber* a, NSNumber* b) {
      const uint64_t oa = _presentations[a].order, ob = _presentations[b].order;
      return oa < ob ? NSOrderedAscending : oa > ob ? NSOrderedDescending : NSOrderedSame;
    }];
    for (NSNumber* key in presentationKeys) {
      PeachMacPresentation* presentation = _presentations[key];
      NSView* anchor = _views[@(presentation.source)] ?: _views[key];
      [presentation mountIn:anchor host:_root content:_views[@(presentation.content)] surface:surface];
    }
  }
  if (!changes.nodes.empty() || !changes.parents.empty() || _root.inLiveResize)
    [self updateWindowBackdrop];
  if (_has3DDepth && _root.layer) {
    const PeachZSpan span = sync3DLayerDepths(_root.layer);
    if (span.maxZ - span.minZ <= 1e-3) _has3DDepth = false;
  }
  [CATransaction commit];
  [self flushScrollCommands];
  return [_gpu draw:_core];
}
- (PeachMacParagraphLayer*)paragraphLayerForNode:(peach_node)node {
  CALayer* layer = findObj(_layers, node) ?: findObj(_viewIndex, node).layer;
  return [layer isKindOfClass:PeachMacParagraphLayer.class] ? (PeachMacParagraphLayer*)layer : nil;
}
- (void)applyTextFades {
  peach_core_impl::textVisitFades(_core, _surface, (__bridge void*)self,
    [](void* context, peach_node node, std::span<const peach_text::WordFadeSpan> fades) {
      PeachMacMount* mount = (__bridge PeachMacMount*)context;
      [[mount paragraphLayerForNode:node] applyFades:fades];
    });
}
- (void)seekStarted:(PeachMacScroll*)scroll {
  if (!_seeking) _seeking = [NSHashTable weakObjectsHashTable];
  [_seeking addObject:scroll];
  if (_requestFrame) _requestFrame();
}
- (void)seekEnded:(PeachMacScroll*)scroll { [_seeking removeObject:scroll]; }
- (void)stepScrolls {
  for (PeachMacScroll* scroll in _seeking.allObjects) [scroll seekFrame];
}
- (BOOL)hasActiveScrolls { return _seeking.count > 0; }
- (NSString*)imageZoomSource:(peach_node)node {
  NSRect frame = NSZeroRect;
  if (![self frameInRoot:node out:&frame]) return nil;
  return [NSString stringWithFormat:@"{\"x\":%.2f,\"y\":%.2f,\"width\":%.2f,\"height\":%.2f}",
          frame.origin.x, frame.origin.y, frame.size.width, frame.size.height];
}
- (void)scroll:(ScrollCommand)command {
  _scrollCommands.push_back(command);
}
- (void)flushScrollCommands {
  if (_scrollCommands.empty()) return;
  std::vector<ScrollCommand> commands;
  commands.swap(_scrollCommands);
  for (const auto& command : commands) {
    NSView* view = _views[@(command.node)];
    if (![view isKindOfClass:PeachMacScroll.class]) continue;
    PeachMacScroll* scroll = (PeachMacScroll*)view;
    if (command.kind == ScrollCommand::Flash) {
      [scroll flashScrollers];
      continue;
    }
    const BOOL seek = command.kind == ScrollCommand::SeekEnd && !scroll.css && scroll.window;
    const BOOL quiet = !command.animated && !seek;
    if (quiet) scroll.suppressScrollerFlash = YES;
    [scroll tile];
    if (seek) {
      [scroll seekEnd];
      continue;
    }
    [scroll endSeek];
    const NSSize docSize = scroll.documentView.frame.size;
    const NSSize clipSize = scroll.contentView.bounds.size;
    const CGFloat maxX = std::max(0.0, docSize.width - clipSize.width);
    const CGFloat maxY = std::max(0.0, docSize.height - clipSize.height);
    NSPoint point = command.kind != ScrollCommand::To
      ? (scroll.horizontal ? NSMakePoint(maxX, 0) : NSMakePoint(0, maxY))
      : NSMakePoint(command.x, command.y);
    point.x = std::clamp(point.x, 0.0, maxX);
    point.y = std::clamp(point.y, 0.0, maxY);
    if (command.animated) {
      [NSAnimationContext runAnimationGroup:^(NSAnimationContext* context) {
        context.duration = 0.25;
        [scroll.contentView.animator setBoundsOrigin:point];
      }];
    } else {
      [scroll.contentView scrollToPoint:point];
    }
    [scroll reflectScrolledClipView:scroll.contentView];
    if (quiet) scroll.suppressScrollerFlash = NO;
  }
}
- (void)holdWindow:(NSWindow*)window { [_hold holdWindow:window]; }
- (void)skinRipple:(NSWindow*)window source:(NSString*)source duration:(double)duration {
  [_gpu skinRipple:window source:source duration:duration];
}
- (BOOL)settleHold { return [_hold settleHold]; }
@end
