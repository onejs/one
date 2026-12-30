#import "PeachViewPool.h"
#import "PeachAccessibility.h"
#import "PeachLayerStyle.h"
#import <objc/runtime.h>
#include <algorithm>
#include <unordered_map>

BOOL PeachIsHitView(UIView* view) {
  if (!view) return NO;
  Class cls = object_getClass(view);
  if (cls == PeachBoxView.class) return YES;
  static auto* cache = new std::unordered_map<const void*, BOOL>();
  if (const auto it = cache->find((__bridge const void*)cls); it != cache->end()) return it->second;
  const BOOL conforms = [cls conformsToProtocol:@protocol(PeachHitView)];
  cache->emplace((__bridge const void*)cls, conforms);
  return conforms;
}

@implementation PeachBoxView {
  BOOL _peachAccessibilityElementsHidden;
}
- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    _peachHit = PEACH_MOUNT_HIT_SELF | PEACH_MOUNT_HIT_CHILDREN;
    self.insetsLayoutMarginsFromSafeArea = NO;
  }
  return self;
}
- (BOOL)peachAccessibilityElementsHidden { return _peachAccessibilityElementsHidden; }
- (void)setAccessibilityElementsHidden:(BOOL)hidden {
  _peachAccessibilityElementsHidden = hidden;
  [super setAccessibilityElementsHidden:hidden];
}
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  if (_ancestorClip && ![_ancestorClip containsPoint:point]) return nil;
  return PeachHitTest(self, _peachHit, point, event, _hitLifetime ? _hitCore : nullptr, _peachNode, _hitChildren);
}
- (BOOL)canBecomeFocused { return self.canFocus && self.canFocus(self.peachNode); }
- (NSString*)accessibilityLabel { return self.accessibilityName ? self.accessibilityName() : super.accessibilityLabel; }
// Detox reads an element's words from text, as it does a UILabel's
- (NSString*)text { return self.hitLifetime ? PeachAccessibilityText(self.hitCore, self.peachNode) : nil; }
- (NSString*)accessibilityHint { return self.accessibilityDescription ? self.accessibilityDescription() : super.accessibilityHint; }
- (id)accessibilityContainer { return PeachAccessibilityContainer(self, super.accessibilityContainer); }
- (NSArray*)accessibilityElements {
  if (self.accessibilityOrder) {
    NSArray* order = self.accessibilityOrder();
    return PeachAccessibilityFlattenContents(order) ?: order;
  }
  if (self.isAccessibilityElement) return @[];
  return super.accessibilityElements ?: PeachAccessibilityChildren(self);
}
// a grid's aria-rowcount and aria-colcount, and a cell's aria-rowindex and aria-colindex
- (peach_accessibility_record)peachGridRecord {
  peach_accessibility_record record{};
  if (self.hitLifetime) peach_accessibility_read(self.hitCore, self.peachNode, &record);
  return record;
}
- (NSUInteger)accessibilityRowCount { return std::max(self.peachGridRecord.row_count, 0); }
- (NSUInteger)accessibilityColumnCount { return std::max(self.peachGridRecord.column_count, 0); }
- (NSRange)accessibilityRowRange {
  const uint32_t row = self.peachGridRecord.row_index;
  return row ? NSMakeRange(row - 1, 1) : NSMakeRange(NSNotFound, 0);
}
- (NSRange)accessibilityColumnRange {
  const uint32_t column = self.peachGridRecord.column_index;
  return column ? NSMakeRange(column - 1, 1) : NSMakeRange(NSNotFound, 0);
}
- (id<UIAccessibilityContainerDataTableCell>)accessibilityDataTableCellElementForRow:(NSUInteger)row
                                                                              column:(NSUInteger)column {
  for (UIView* child in self.subviews) {
    if (![child isKindOfClass:PeachBoxView.class]) continue;
    PeachBoxView* box = static_cast<PeachBoxView*>(child);
    const auto record = box.peachGridRecord;
    if (record.row_index == row + 1 && record.column_index == column + 1) return box;
    // a nested grid answers for its own cells
    if (record.row_count || record.column_count) continue;
    if (id cell = [box accessibilityDataTableCellElementForRow:row column:column]) return cell;
  }
  return nil;
}
- (BOOL)accessibilityActivate {
  return (self.performAccessibilityAction && self.performAccessibilityAction(PEACH_ACCESSIBILITY_ACTION_ACTIVATE)) ||
    [super accessibilityActivate];
}
- (BOOL)accessibilityPerformEscape {
  return (self.performAccessibilityAction && self.performAccessibilityAction(PEACH_ACCESSIBILITY_ACTION_ESCAPE)) ||
    [super accessibilityPerformEscape];
}
- (BOOL)accessibilityPerformMagicTap {
  return (self.performAccessibilityAction && self.performAccessibilityAction(PEACH_ACCESSIBILITY_ACTION_MAGIC_TAP)) ||
    [super accessibilityPerformMagicTap];
}
- (void)accessibilityIncrement {
  if (self.performAccessibilityAction) self.performAccessibilityAction(PEACH_ACCESSIBILITY_ACTION_INCREMENT);
}
- (void)accessibilityDecrement {
  if (self.performAccessibilityAction) self.performAccessibilityAction(PEACH_ACCESSIBILITY_ACTION_DECREMENT);
}

- (void)resetForReuse {
  // clear the view before its layer so UIKit discards the saved color.
  if (self.backgroundColor) self.backgroundColor = nil;
  PeachResetMountedLayer(self.layer);
  if (!self.userInteractionEnabled) self.userInteractionEnabled = YES;
  self.peachHit = PEACH_MOUNT_HIT_SELF | PEACH_MOUNT_HIT_CHILDREN;
  self.peachNode = 0;
  self.hitCore = nullptr;
  self.hitLifetime = nil;
  self.canFocus = nil;
  self.ancestorClip = nil;
  self.hitChildren = nil;
  self.multipleTouchEnabled = NO;
  if (self.exclusiveTouch) self.exclusiveTouch = NO;
  if (self.tag) self.tag = 0;
  self.tintColor = nil;
  self.accessibilityOrder = nil;
  PeachResetBoxAccessibility(self);
}
@end

void PeachResetMountedLayer(CALayer* layer) {
  // a reset inside a uikit animation would hand its animations to the layer's next owner.
  PeachDisableActionsScope noActions;
  PeachResetLayerStyle(layer);
  if (layer.animationKeys.count) [layer removeAllAnimations];
  if (!CATransform3DIsIdentity(layer.transform)) layer.transform = CATransform3DIdentity;
  if (!CATransform3DIsIdentity(layer.sublayerTransform)) layer.sublayerTransform = CATransform3DIdentity;
  if (!CGPointEqualToPoint(layer.anchorPoint, CGPointMake(0.5, 0.5))) layer.anchorPoint = CGPointMake(0.5, 0.5);
  if (layer.anchorPointZ != 0) layer.anchorPointZ = 0;
  if (layer.zPosition != 0) layer.zPosition = 0;
  if (!CGPointEqualToPoint(layer.position, CGPointZero)) layer.position = CGPointZero;
  if (!CGRectEqualToRect(layer.bounds, CGRectZero)) layer.bounds = CGRectZero;
  if (layer.contents) layer.contents = nil;
  if (layer.opacity != 1) layer.opacity = 1;
  if (layer.speed != 1) layer.speed = 1;
  if (layer.timeOffset != 0) layer.timeOffset = 0;
  if (layer.beginTime != 0) layer.beginTime = 0;
}

static __weak UIResponder* peachCurrentFirstResponder = nil;

@interface UIResponder (PeachFirstResponderLookup)
- (void)peach_captureFirstResponder:(id)sender;
@end

@implementation UIResponder (PeachFirstResponderLookup)
- (void)peach_captureFirstResponder:(id)sender {
  peachCurrentFirstResponder = self;
}
@end

BOOL PeachViewContainsFirstResponder(UIView* view) {
  if (!view || !view.window) return NO;
  peachCurrentFirstResponder = nil;
  [UIApplication.sharedApplication sendAction:@selector(peach_captureFirstResponder:) to:nil from:nil forEvent:nil];
  UIResponder* first = peachCurrentFirstResponder;
  peachCurrentFirstResponder = nil;
  if ([first isKindOfClass:UIView.class]) return [static_cast<UIView*>(first) isDescendantOfView:view];
  if ([first isKindOfClass:UIViewController.class]) return [static_cast<UIViewController*>(first).view isDescendantOfView:view];
  return NO;
}

static void detachRow(id root) {
  if ([root isKindOfClass:UIView.class]) [root removeFromSuperview];
  else [root removeFromSuperlayer];
}

@implementation PeachViewPool {
  NSMutableArray<PeachBoxView*>* _views;
  NSMutableDictionary<NSData*, NSMutableArray<NSArray*>*>* _rows;
  NSUInteger _pooledRowNodes;
}
- (instancetype)init {
  self = [super init];
  if (self) {
    _views = [NSMutableArray array];
    _rows = [NSMutableDictionary dictionary];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(clear)
      name:UIApplicationDidReceiveMemoryWarningNotification object:nil];
  }
  return self;
}
- (NSUInteger)count { return _views.count; }
- (void)clear {
  [_views removeAllObjects];
  [_rows removeAllObjects];
  _pooledRowNodes = 0;
}
- (PeachBoxView*)take {
  PeachBoxView* view = _views.lastObject;
  if (view) { [_views removeLastObject]; ++_reused; }
  else { view = [PeachBoxView new]; ++_created; }
  return view;
}
- (void)put:(PeachBoxView*)view {
  if (_views.count >= 256 || UIAccessibilityIsVoiceOverRunning() || UIAccessibilityIsSwitchControlRunning() ||
      PeachViewContainsFirstResponder(view) || view.gestureRecognizers.count || view.interactions.count) return;
  NSArray<UIView*>* children = view.subviews;
  for (NSUInteger i = children.count; i > 0; --i) [children[i - 1] removeFromSuperview];
  if (view.layer.sublayers.count) view.layer.sublayers = nil;
  [view resetForReuse];
  if (view.hidden) view.hidden = NO;
  [_views addObject:view];
}
- (NSArray*)takeRow:(NSData*)shape {
  if (UIAccessibilityIsVoiceOverRunning() || UIAccessibilityIsSwitchControlRunning()) return nil;
  NSMutableArray<NSArray*>* rows = _rows[shape];
  NSArray* row = rows.lastObject;
  if (!row) return nil;
  [rows removeLastObject];
  if (!rows.count) [_rows removeObjectForKey:shape];
  _pooledRowNodes -= row.count;
  ++_reusedRows;
  return row;
}
- (BOOL)putRow:(NSArray*)backings shape:(NSData*)shape {
  if (_pooledRowNodes + backings.count > 512) return NO;
  NSMutableArray<NSArray*>* rows = _rows[shape];
  if (rows.count >= 8) return NO;
  if (!rows) _rows[shape] = rows = [NSMutableArray array];
  detachRow(backings.firstObject);
  [rows addObject:backings];
  _pooledRowNodes += backings.count;
  return YES;
}
- (void)dealloc {
  [NSNotificationCenter.defaultCenter removeObserver:self];
  [self clear];
}
@end
