#import <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
@class WKNavigation;
@class WKWebView;
@class WKWebViewConfiguration;
#else
#import <UIKit/UIKit.h>
#endif

#if TARGET_OS_OSX
@interface PeachWebView : NSView
#else
@interface PeachWebView : UIView
#endif
@property(nonatomic, copy) void (^emit)(NSString* event, NSDictionary* payload);
- (instancetype)initWithProps:(NSDictionary*)props;
- (void)configure:(NSDictionary*)props;
- (void)command:(NSString*)command arguments:(NSArray*)arguments;
- (void)close;
+ (void)policy:(NSInteger)identifier allowed:(BOOL)allowed;
#if TARGET_OS_OSX
@property(nonatomic, readonly) WKWebView* nativeWebView;
- (instancetype)initWithConfiguration:(WKWebViewConfiguration*)configuration;
- (void)setScrollEnabled:(BOOL)enabled;
- (WKNavigation*)loadSource:(NSDictionary*)source;
- (void)configureIFrame:(NSString*)html title:(NSString*)title;
#endif
@end
