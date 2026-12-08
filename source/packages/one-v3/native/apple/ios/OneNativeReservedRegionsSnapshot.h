#pragma once
#import <UIKit/UIKit.h>

static inline void OneNativeObserveHinge(UIView *view) {
#if defined(__IPHONE_27_1) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_27_1
  if (@available(iOS 27.1, *)) {
    __weak UIView *weakView = view;
    [view addInteraction:[[UIHingeInteraction alloc]
                           initWithUpdateHandler:^(UIHingeInteraction *, UIHingeInteractionUpdate *) {
                             [weakView setNeedsLayout];
                           }]];
  }
#endif
}

static inline NSArray<NSDictionary *> *OneNativeReadReservedRegions(
    UIView *view, NSMutableDictionary<id<NSCopying>, NSString *> *regionIds) {
  NSMutableArray<NSDictionary *> *regions = [NSMutableArray new];
#if defined(__IPHONE_27_1) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_27_1
  if (@available(iOS 27.1, *)) {
    NSArray<UIViewReservedRegionKind *> *kinds =
        @[ UIViewReservedRegionKind.divisionRegionKind, UIViewReservedRegionKind.occlusionRegionKind ];
    NSArray<NSString *> *names = @[ @"division", @"occlusion" ];
    for (NSUInteger index = 0; index < kinds.count; index++) {
      for (UIViewReservedRegion *region in
           [view reservedRegionsOfKind:kinds[index] options:UIViewReservedRegionQueryOptionsIncludeInactive]) {
        NSString *regionId = regionIds[region.identifier];
        if (!regionId) {
          regionId = [NSString stringWithFormat:@"%@-%lu", names[index], (unsigned long)regionIds.count + 1];
          regionIds[region.identifier] = regionId;
        }
        CGRect frame = region.frame;
        UIEdgeInsets margins = region.margins;
        [regions addObject:@{
          @"id" : regionId, @"kind" : names[index], @"isActive" : @(region.isActive),
          @"x" : @(frame.origin.x), @"y" : @(frame.origin.y),
          @"width" : @(frame.size.width), @"height" : @(frame.size.height),
          @"marginTop" : @(margins.top), @"marginLeft" : @(margins.left),
          @"marginBottom" : @(margins.bottom), @"marginRight" : @(margins.right),
        }];
      }
    }
  }
#endif
  return regions;
}
