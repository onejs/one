#import "PeachMacWindowHold.h"
#import <QuartzCore/QuartzCore.h>
#include <dlfcn.h>

CGImageRef PeachMacWindowImage(NSWindow* window) {
  using Capture = CGImageRef (*)(CGRect, CGWindowListOption, CGWindowID, CGWindowImageOption);
  // obsoleted in the macos 15 sdk for screen capture; an app may still image its own windows
  static const auto capture = reinterpret_cast<Capture>(dlsym(RTLD_DEFAULT, "CGWindowListCreateImage"));
  return capture ? capture(CGRectNull, kCGWindowListOptionIncludingWindow, CGWindowID(window.windowNumber),
      kCGWindowImageBoundsIgnoreFraming | kCGWindowImageBestResolution) : nullptr;
}

@implementation PeachMacWindowHold
- (BOOL)holdWindow:(NSWindow*)window { return [self holdWindow:window includingHold:NO]; }

- (BOOL)holdWindow:(NSWindow*)window includingHold:(BOOL)includingHold {
  if (!(window.occlusionState & NSWindowOcclusionStateVisible)) return NO;
  using CaptureList = CGImageRef (*)(CGRect, CFArrayRef, CGWindowImageOption);
  static const auto captureList = reinterpret_cast<CaptureList>(dlsym(RTLD_DEFAULT, "CGWindowListCreateImageFromArray"));
  CGImageRef image = nullptr;
  if (includingHold && _held.visible && captureList) {
    NSArray* windows = @[@(_held.windowNumber), @(window.windowNumber)];
    image = captureList(CGRectNull, (__bridge CFArrayRef)windows,
        kCGWindowImageBoundsIgnoreFraming | kCGWindowImageBestResolution);
  } else {
    image = PeachMacWindowImage(window);
  }
  if (!image) return NO;
  _heldImage = CFBridgingRelease(image);
  if (!_held) {
    _held = [[NSWindow alloc] initWithContentRect:window.frame styleMask:NSWindowStyleMaskBorderless
                                          backing:NSBackingStoreBuffered defer:NO];
    _held.releasedWhenClosed = NO;
    _held.opaque = NO;
    _held.backgroundColor = NSColor.clearColor;
    _held.hasShadow = NO;
    _held.ignoresMouseEvents = YES;
    _held.animationBehavior = NSWindowAnimationBehaviorNone;
    NSView* content = _held.contentView;
    _heldFrame = [[NSView alloc] initWithFrame:content.bounds];
    _heldFrame.layer = [CALayer layer];
    _heldFrame.wantsLayer = YES;
    _heldFrame.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [content addSubview:_heldFrame];
    [window addChildWindow:_held ordered:NSWindowAbove];
  }
  [_held setFrame:window.frame display:NO];
  _heldFrame.layer.contents = _heldImage;
  _heldFrame.hidden = NO;
  _heldTicks = 8;
  return YES;
}

- (BOOL)settleHold {
  if (!_held) return NO;
  if (--_heldTicks > 0) return YES;
  [self releaseHold];
  return NO;
}

- (void)releaseHold {
  [_held.parentWindow removeChildWindow:_held];
  [_held orderOut:nil];
  _held = nil; _heldImage = nil; _heldFrame = nil;
}
@end
