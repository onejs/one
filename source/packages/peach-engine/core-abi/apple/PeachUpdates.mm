// shared Sparkle auto-update wrapper for macOS hosts (Peach Desktop, Duo, One Mac).
// an app built with an update feed embeds Sparkle, loaded here at launch: a prebuilt
// host is compiled before anyone knows whether its app has a feed.
#import "PeachUpdates.h"
#import <AppKit/AppKit.h>

static PeachAppleUpdateCallback gUpdateCallback = nil;

void peachAppleSetUpdateCallback(PeachAppleUpdateCallback callback) {
  gUpdateCallback = [callback copy];
}

@protocol PeachSparkleUpdater
@property(nonatomic) BOOL automaticallyChecksForUpdates;
- (BOOL)startUpdater:(NSError**)error;
- (void)checkForUpdatesInBackground;
@end

@protocol PeachSparkleController
@property(nonatomic, readonly) id<PeachSparkleUpdater> updater;
- (instancetype)initWithStartingUpdater:(BOOL)start
                        updaterDelegate:(id)updaterDelegate
                     userDriverDelegate:(id)userDriverDelegate;
- (void)checkForUpdates:(id)sender;
@end

@interface PeachAppleUpdater : NSObject
@property(nonatomic, strong) id<PeachSparkleController> controller;
@property(nonatomic, copy) void (^installBlock)(void);
- (void)start;
- (void)checkNow;
@end

static PeachAppleUpdater* gUpdater = nil;

@implementation PeachAppleUpdater
- (void)start {
  if (self.controller) return;
  NSBundle* bundle = NSBundle.mainBundle;
  NSString* feedURL = [bundle objectForInfoDictionaryKey:@"SUFeedURL"];
  if (![feedURL isKindOfClass:NSString.class] || !feedURL.length) return;
  NSURL* feed = [NSURL URLWithString:feedURL];
  if (![feed.scheme isEqualToString:@"https"]) return;
  NSString* channel = [bundle objectForInfoDictionaryKey:@"PeachUpdateChannel"];
  BOOL staging = [channel isKindOfClass:NSString.class] && [channel isEqualToString:@"staging"];
  BOOL production = !channel.length || [channel isEqualToString:@"production"];
  if (!production && !staging) return;
  NSString* pubKey = [bundle objectForInfoDictionaryKey:@"SUPublicEDKey"];
  if (production && (![pubKey isKindOfClass:NSString.class] || !pubKey.length)) return;

  NSError* error = nil;
  NSBundle* sparkle = [NSBundle
      bundleWithURL:[bundle.privateFrameworksURL URLByAppendingPathComponent:@"Sparkle.framework"]];
  if (![sparkle loadAndReturnError:&error]) {
    NSLog(@"[peach-updates] could not load Sparkle: %@", error);
    return;
  }
  self.controller = [[NSClassFromString(@"SPUStandardUpdaterController") alloc]
      initWithStartingUpdater:NO
              updaterDelegate:self
           userDriverDelegate:nil];
  if (!self.controller) return;
  if (![self.controller.updater startUpdater:&error]) {
    NSLog(@"[peach-updates] updater configuration rejected: %@", error);
    self.controller = nil;
    return;
  }
  if ([NSProcessInfo.processInfo.arguments containsObject:@"--check-for-updates"]) {
    [self.controller checkForUpdates:nil];
  } else if (self.controller.updater.automaticallyChecksForUpdates) {
    [self.controller.updater checkForUpdatesInBackground];
  }
}

- (void)checkNow {
  if (!self.controller) [self start];
  [self.controller checkForUpdates:nil];
}

- (void)updater:(id)updater didFindValidUpdate:(id)item {
  if (gUpdateCallback) gUpdateCallback(@"update-available");
}

- (BOOL)updater:(id)updater willInstallUpdateOnQuit:(id)item
    immediateInstallationBlock:(void (^)(void))install {
  // only signal readiness once Sparkle has verified and prepared the installation.
  self.installBlock = install;
  if (gUpdateCallback) gUpdateCallback(@"update-downloaded");
  return YES;
}

- (void)updater:(id)updater didAbortWithError:(NSError*)error {
  self.installBlock = nil;
}
@end

void peachAppleStartUpdates(void) {
  if (!gUpdater) gUpdater = [PeachAppleUpdater new];
  [gUpdater start];
}

void peachAppleCheckForUpdates(void) {
  if (!gUpdater) gUpdater = [PeachAppleUpdater new];
  [gUpdater checkNow];
}

void peachAppleInstallUpdate(void) {
  if (gUpdater.installBlock) gUpdater.installBlock();
}

BOOL peachAppleSupportsUpdates(void) {
  NSString* feedURL = [NSBundle.mainBundle objectForInfoDictionaryKey:@"SUFeedURL"];
  return [feedURL isKindOfClass:NSString.class] && feedURL.length > 0;
}
