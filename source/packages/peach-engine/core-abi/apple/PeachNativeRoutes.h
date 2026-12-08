#pragma once
#import <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
typedef NSView PeachRoutePlatformView;
typedef NSViewController PeachRoutePlatformController;
#else
#import <UIKit/UIKit.h>
typedef UIView PeachRoutePlatformView;
typedef UIViewController PeachRoutePlatformController;
#endif

@protocol PeachNativeRouteRoot <NSObject>
+ (id<PeachNativeRouteRoot>)shared;
- (PeachRoutePlatformController*)makeRootViewController;
@optional
- (void)observe:(void (^)(NSString* requests))callback;
- (BOOL)navigate:(NSString*)operation path:(NSString*)path error:(NSError**)error;
- (void)installSurfaceFactory:(PeachRoutePlatformView* (^)(NSString* name))factory;
@end
