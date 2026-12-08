#pragma once
#import <AppKit/AppKit.h>
#include "../../native/core/peach_core.h"
#import "PeachMacNavigation.h"

@interface PeachMacSplit : NSSplitViewController
@property(nonatomic, readonly) NSView* detailPane;
- (instancetype)initWithCore:(peach_core*)core chrome:(PeachMacNavigationChrome*)chrome;
- (void)configure:(const peach_container::MacSplit&)spec emit:(PeachMacContainerEmit)emit;
- (void)mountIn:(NSView*)host views:(NSDictionary<NSNumber*, NSView*>*)views surface:(peach_surface)surface;
- (BOOL)flushLayout;
- (BOOL)settleLayoutDuringLiveResize:(BOOL)liveResize;
- (void)close;
@end
