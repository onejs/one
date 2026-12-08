#pragma once
#import <Foundation/Foundation.h>

FOUNDATION_EXPORT NSNotificationName const PeachMacSwiftEvent;
FOUNDATION_EXPORT void OneNativeSourceSendEvent(NSString* channel, NSString* arguments);
