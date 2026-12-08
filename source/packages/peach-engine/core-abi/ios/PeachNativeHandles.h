#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// weak, revocable leases on host-owned UIKit objects. One.SDK resolves a lease on
// each call, so a revoked or deallocated object rejects the call instead of
// reaching a view the host retired.
@interface PeachNativeHandles : NSObject
+ (NSString*)lease:(id)object;
+ (nullable id)objectForLease:(NSString*)lease;
+ (void)revoke:(NSString*)lease;
@end

NS_ASSUME_NONNULL_END
