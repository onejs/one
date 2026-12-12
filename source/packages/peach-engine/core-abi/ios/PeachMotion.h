#import <QuartzCore/QuartzCore.h>
#include "../peach_core_closure.h"

// a layer whose element transform turns its sublayers rather than itself
@protocol PeachSublayerTransform
@end

@interface PeachMotion : NSObject <CAAnimationDelegate>
@property(nonatomic, copy) void (^completed)(void);
+ (instancetype)motion:(const peach_kernel*)kernel output:(uint32_t)output;
+ (instancetype)motion:(const peach_kernel*)kernel property:(peach_motion_property)property
                outputs:(const uint32_t*)outputs count:(uint32_t)count;
- (void)mount:(CALayer*)layer;
- (void)cancel;
@end
