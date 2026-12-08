#import "PeachNativeHandles.h"

@implementation PeachNativeHandles

static NSLock* leaseLock() {
  static NSLock* lock = [NSLock new];
  return lock;
}

static NSMapTable<NSString*, id>* leases() {
  static NSMapTable<NSString*, id>* table = [NSMapTable strongToWeakObjectsMapTable];
  return table;
}

+ (NSString*)lease:(id)object {
  static uint64_t next = 0;
  NSLock* lock = leaseLock();
  [lock lock];
  NSString* lease = [NSString stringWithFormat:@"peach-lease-%llu", ++next];
  [leases() setObject:object forKey:lease];
  [lock unlock];
  return lease;
}

+ (id)objectForLease:(NSString*)lease {
  NSLock* lock = leaseLock();
  [lock lock];
  id object = [leases() objectForKey:lease];
  [lock unlock];
  return object;
}

+ (void)revoke:(NSString*)lease {
  NSLock* lock = leaseLock();
  [lock lock];
  [leases() removeObjectForKey:lease];
  [lock unlock];
}

@end
