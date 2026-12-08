#import <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
#include "../peach_core_mount.h"

// a DOM video element on AppKit; the Mac mount places its view
@interface PeachVideo : NSObject
@property(nonatomic, readonly) NSView* view;
- (instancetype)initWithCore:(peach_core*)core node:(peach_node)node;
- (void)configureRecord:(NSData*)record emit:(void (^)(NSString* event, NSDictionary* payload))emit;
- (void)command:(NSString*)name payload:(NSDictionary*)payload;
- (void)detach;
@end
#else
#import "PeachContainer.h"

@interface PeachVideo : NSObject <PeachContainer>
- (instancetype)initWithCore:(peach_core*)core node:(peach_node)node;
@end
#endif
