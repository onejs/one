#import "OneNativeReservedRegionsProviderComponentView.h"
#import "OneNativeReservedRegionsSnapshot.h"
#import <react/renderer/components/OneNativeSpec/ComponentDescriptors.h>
#import <react/renderer/components/OneNativeSpec/EventEmitters.h>

using namespace facebook::react;

// view-scoped reserved regions. queries UIKit's reservedRegions on this view
// for both kinds, inactive ones included, so every frame is already in the
// provider's own coordinates. UIKit posts no reserved-region change
// notification, so layout, window moves, origin-only moves and hinge updates
// (UIHingeInteraction on this view) schedule the re-query, and an unchanged
// result never emits.
//
// the first reading is flushed synchronously so descendants lay out against
// real regions before the first frame; later readings replace any pending
// one, so a hinge sweep delivers only the latest.
//
// UIViewReservedRegionIdentifier is opaque, so the view hands out stable
// string ids per identifier for as long as it lives.
@implementation OneNativeReservedRegionsProviderComponentView {
  NSArray<NSDictionary *> *_currentRegions;
  CGSize _currentSize;
  NSMutableDictionary<id<NSCopying>, NSString *> *_regionIds;
  BOOL _hasDispatchedRegions;
}

+ (ComponentDescriptorProvider)componentDescriptorProvider {
  return concreteComponentDescriptorProvider<OneNativeReservedRegionsProviderComponentDescriptor>();
}

- (instancetype)initWithFrame:(CGRect)frame {
  if (self = [super initWithFrame:frame]) {
    _props = std::make_shared<const OneNativeReservedRegionsProviderProps>();
    _regionIds = [NSMutableDictionary new];
    OneNativeObserveHinge(self);
  }
  return self;
}

- (void)layoutSubviews {
  [super layoutSubviews];
  [self updateRegions];
}

- (void)didMoveToWindow {
  [super didMoveToWindow];
  [self setNeedsLayout];
}

- (void)updateLayoutMetrics:(LayoutMetrics const &)layoutMetrics
           oldLayoutMetrics:(LayoutMetrics const &)oldLayoutMetrics {
  [super updateLayoutMetrics:layoutMetrics oldLayoutMetrics:oldLayoutMetrics];
  // fabric applies layout through center and bounds, so an origin-only move
  // never reaches layoutSubviews, yet it moves every region in our space.
  if (layoutMetrics.frame.origin != oldLayoutMetrics.frame.origin) {
    [self setNeedsLayout];
  }
}

- (void)updateEventEmitter:(EventEmitter::Shared const &)eventEmitter {
  [super updateEventEmitter:eventEmitter];
  [self setNeedsLayout];
}

- (void)updateRegions {
  if (!self.window || !_eventEmitter || CGSizeEqualToSize(self.bounds.size, CGSizeZero)) {
    return;
  }
  NSArray<NSDictionary *> *regions = OneNativeReadReservedRegions(self, _regionIds);
  CGSize size = self.bounds.size;
  if (_hasDispatchedRegions && CGSizeEqualToSize(_currentSize, size) && [_currentRegions isEqualToArray:regions]) {
    return;
  }
  _currentRegions = regions;
  _currentSize = size;

  auto payload = folly::dynamic::array();
  for (NSDictionary *region in regions) {
    payload.push_back(folly::dynamic::object("id", [region[@"id"] UTF8String])(
        "kind", [region[@"kind"] UTF8String])("x", [region[@"x"] doubleValue])("y", [region[@"y"] doubleValue])(
        "width", [region[@"width"] doubleValue])("height", [region[@"height"] doubleValue])(
        "marginTop", [region[@"marginTop"] doubleValue])("marginLeft", [region[@"marginLeft"] doubleValue])(
        "marginBottom", [region[@"marginBottom"] doubleValue])("marginRight", [region[@"marginRight"] doubleValue])(
        "isActive", [region[@"isActive"] boolValue]));
  }
  auto eventEmitter = _eventEmitter;
  if (_hasDispatchedRegions) {
    eventEmitter->dispatchUniqueEvent(
        "nativeReservedRegionsChange", folly::dynamic::object("regions", std::move(payload))(
            "width", size.width)("height", size.height));
    return;
  }
  _hasDispatchedRegions = YES;
  eventEmitter->experimental_flushSync([eventEmitter, regions = std::move(payload), size]() mutable {
    eventEmitter->dispatchEvent(
        "nativeReservedRegionsChange",
        folly::dynamic::object("regions", std::move(regions))("width", size.width)("height", size.height),
        RawEvent::Category::Discrete);
  });
}

- (void)prepareForRecycle {
  [super prepareForRecycle];
  _currentRegions = nil;
  _currentSize = CGSizeZero;
  [_regionIds removeAllObjects];
  _hasDispatchedRegions = NO;
}

@end
