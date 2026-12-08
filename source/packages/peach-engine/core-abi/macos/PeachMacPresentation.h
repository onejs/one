#import "PeachMac.h"
#include "../../native/core/containers/desktop_record.h"

@interface PeachMacPresentation : NSObject
@property(nonatomic, readonly) peach_node content;
@property(nonatomic, readonly) peach_node source;
@property(nonatomic, readonly) NSWindow* window;
@property(nonatomic, readonly) uint64_t order;
@property(nonatomic, readonly, getter=isOpen) BOOL open;
@property(nonatomic, copy) void (^wake)(void);
- (instancetype)initWithCore:(peach_core*)core popover:(BOOL)popover sheet:(BOOL)sheet;
- (void)configure:(const peach_container::DesktopPresentation&)spec request:(BOOL (^)(NSUInteger))request
    dismissed:(void (^)(NSUInteger, NSUInteger))dismissed;
- (void)mountIn:(NSView*)anchor host:(NSView*)host content:(NSView*)content surface:(peach_surface)surface;
- (void)close;
@end
