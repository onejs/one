// shared Sparkle auto-update wrapper for macOS hosts (Peach Desktop, Duo, One Mac).
// active when compiled with -DONE_SPARKLE=1; otherwise provides no-op stubs.
#import "PeachUpdates.h"
#import <AppKit/AppKit.h>

static PeachAppleUpdateCallback gUpdateCallback = nil;

void peachAppleSetUpdateCallback(PeachAppleUpdateCallback callback) {
  gUpdateCallback = [callback copy];
}

#if ONE_SPARKLE
#import <Sparkle/Sparkle.h>

@interface PeachAppleUpdater : NSObject <SPUUpdaterDelegate>
@property(nonatomic, strong) SPUStandardUpdaterController* controller;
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

  self.controller = [[SPUStandardUpdaterController alloc] initWithStartingUpdater:NO
                                                                  updaterDelegate:self
                                                               userDriverDelegate:nil];
  if (!self.controller) return;
  NSError* error = nil;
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

- (void)updater:(SPUUpdater*)updater didFindValidUpdate:(SUAppcastItem*)item {
  if (gUpdateCallback) gUpdateCallback(@"update-available");
}

- (BOOL)updater:(SPUUpdater*)updater willInstallUpdateOnQuit:(SUAppcastItem*)item
    immediateInstallationBlock:(void (^)(void))install {
  // only signal readiness once Sparkle has verified and prepared the installation.
  self.installBlock = install;
  if (gUpdateCallback) gUpdateCallback(@"update-downloaded");
  return YES;
}

- (void)updater:(SPUUpdater*)updater didAbortWithError:(NSError*)error {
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

#else

void peachAppleStartUpdates(void) {}
void peachAppleCheckForUpdates(void) {}
void peachAppleInstallUpdate(void) {}
BOOL peachAppleSupportsUpdates(void) { return NO; }

#endif
