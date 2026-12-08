#import "PeachReservedRegions.h"
#import "../../../one-v3/native/apple/ios/OneNativeReservedRegionsSnapshot.h"

@implementation PeachReservedRegions {
  NSMutableDictionary<id<NSCopying>, NSString*>* _regionIds;
  NSDictionary* _snapshot;
}

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    _regionIds = [NSMutableDictionary new];
    self.userInteractionEnabled = NO;
    self.accessibilityElementsHidden = YES;
    OneNativeObserveHinge(self);
  }
  return self;
}

- (void)didMoveToWindow {
  [super didMoveToWindow];
  [self setNeedsLayout];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  const CGSize size = self.bounds.size;
  if (!self.window || !self.emit || CGSizeEqualToSize(size, CGSizeZero)) return;
  NSDictionary* snapshot = @{
    @"regions": OneNativeReadReservedRegions(self, _regionIds),
    @"width": @(size.width),
    @"height": @(size.height),
  };
  if ([_snapshot isEqualToDictionary:snapshot]) return;
  _snapshot = snapshot;
  self.emit(@"onNativeReservedRegionsChange", snapshot);
}
@end
