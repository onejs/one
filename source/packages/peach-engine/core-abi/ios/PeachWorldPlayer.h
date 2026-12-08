#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#include "../world/interaction.h"
#include <JavaScriptCore/JavaScript.h>

@interface PeachWorldPan : UIPanGestureRecognizer
@end

@interface PeachWorldPlayer : NSObject
- (BOOL)queueFrameAt:(CFTimeInterval)time;
- (void)stop;
- (JSValueRef)call:(JSContextRef)context count:(size_t)count arguments:(const JSValueRef*)args
    exception:(JSValueRef*)exception;
@end

JSValueRef PeachMakeWorldPlayer(JSContextRef context, peach_core* core, peach_node node, peach_world* world,
    UIView* view, const wgpu::Surface& surface, JSValueRef shader, JSValueRef schema, JSValueRef resources,
    JSValueRef* exception, void (^requestFrame)(void), void (^invoke)(JSObjectRef), PeachWorldPlayer** player);
