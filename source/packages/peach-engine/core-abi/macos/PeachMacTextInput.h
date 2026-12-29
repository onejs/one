#pragma once
#import <AppKit/AppKit.h>
#include "../../native/core/peach_core_text.h"
@interface PeachMacTextInput : NSObject
+ (BOOL)containsView:(NSView*)view;
- (instancetype)initWithCore:(peach_core*)core;
- (void)configure:(peach_node)node props:(NSDictionary*)props emit:(void (^)(NSString*, NSDictionary*))emit;
- (void)command:(peach_node)node name:(NSString*)name args:(NSArray*)args;
- (BOOL)holds:(peach_node)node;
- (BOOL)focused:(peach_node)node;
- (NSView*)show:(NSView*)host node:(peach_node)node;
- (void)restyle;
- (void)forget:(peach_node)node;
@end
