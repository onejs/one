#import "PeachMacSwiftEvents.h"

NSNotificationName const PeachMacSwiftEvent = @"PeachMacSwiftEvent";

void OneNativeSourceSendEvent(NSString* channel, NSString* arguments) {
  [NSNotificationCenter.defaultCenter postNotificationName:PeachMacSwiftEvent
    object:nil userInfo:@{@"channel": channel, @"arguments": arguments}];
}
