#pragma once
#import <Foundation/Foundation.h>
#include "../peach_core_value.h"

struct PeachSafeAreaMetrics {
  double top, right, bottom, left;
  peach_rect frame;
  double cornerRadius = 0;
};

@interface PeachSafeAreaScope : NSObject
@property(nonatomic, copy) void (^changed)(NSDictionary*);
@property(nonatomic, readonly) NSDictionary<NSString*, NSString*>* values;
- (instancetype)initWithCore:(peach_core*)core node:(peach_node)node;
- (void)bindSize;
- (void)setAttached:(BOOL)attached;
- (dispatch_block_t)stageUpdate:(PeachSafeAreaMetrics)metrics;
- (void)update:(PeachSafeAreaMetrics)metrics;
- (void)close;
@end
