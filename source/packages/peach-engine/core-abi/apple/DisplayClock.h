#pragma once

#import <Foundation/Foundation.h>
#import <QuartzCore/CADisplayLink.h>

namespace peach::apple {

inline void scheduleDisplayLink(CADisplayLink* link) {
  static CFRunLoopRef clock;
  static dispatch_group_t ready = [] {
    dispatch_group_t group = dispatch_group_create();
    dispatch_group_enter(group);
    [NSThread detachNewThreadWithBlock:^{
      NSThread.currentThread.name = @"One display clock";
      NSRunLoop* loop = NSRunLoop.currentRunLoop;
      [loop addPort:NSMachPort.port forMode:NSDefaultRunLoopMode];
      clock = loop.getCFRunLoop;
      dispatch_group_leave(group);
      for (;;) {
        @autoreleasepool {
          [loop runMode:NSDefaultRunLoopMode beforeDate:NSDate.distantFuture];
        }
      }
    }];
    return group;
  }();
  dispatch_group_notify(ready, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
    CFRunLoopPerformBlock(clock, kCFRunLoopDefaultMode, ^{
      [link addToRunLoop:NSRunLoop.currentRunLoop forMode:NSDefaultRunLoopMode];
    });
    CFRunLoopWakeUp(clock);
  });
}

}  // namespace peach::apple
