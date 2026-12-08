#pragma once
#import <AppKit/AppKit.h>
#import <JavaScriptCore/JavaScript.h>
#include "../../native/core/peach_core.h"

@interface PeachMacGPU : NSObject
- (instancetype)initWithRoot:(NSView*)root;
- (NSView*)view:(peach_node)node;
- (BOOL)shader:(peach_node)node source:(NSString*)source backdrop:(BOOL)backdrop size:(NSUInteger)size;
- (void)shaderUniforms:(peach_node)node data:(NSData*)data;
- (void)shaderAnimation:(peach_node)node active:(BOOL)active;
- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post;
- (JSObjectRef)canvas:(JSGlobalContextRef)context core:(peach_core*)core
                node:(peach_node)node requestFrame:(void (^)(void))requestFrame;
- (peach_status)draw:(peach_core*)core;
- (void)remove:(peach_node)node;
- (BOOL)holdWindow:(NSWindow*)window;
- (void)skinRipple:(NSWindow*)window source:(NSString*)source duration:(double)duration;
- (BOOL)settleHold;
@end
