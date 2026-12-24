#pragma once
#import <Foundation/Foundation.h>
#import <objc/runtime.h>

static inline NSURL* _Nullable OneMacIsolatedAppHome(void) {
  NSArray<NSString*>* args = NSProcessInfo.processInfo.arguments;
  // read live: a host that is its own parent picks its home after launch
  const char* selected = getenv("PEACH_APP_HOME");
  NSString* path = selected ? @(selected) : nil;
  for (NSUInteger i = 1; i + 1 < args.count; ++i) {
    if ([args[i] isEqualToString:@"--peach-app-home"] && args[i + 1].length) {
      path = args[i + 1];
      break;
    }
  }
  return path.length ? [NSURL fileURLWithPath:path.stringByExpandingTildeInPath isDirectory:YES] : nil;
}

// the app a shared host runs, which only that host's own process can record, before the app starts
static inline NSString* _Nullable OneMacHostedAppIdentifier(void) {
  return objc_getAssociatedObject(NSBundle.mainBundle, sel_registerName("oneMacHostedAppIdentifier"));
}

static inline void OneMacRecordHostedApp(NSString* _Nonnull identifier) {
  objc_setAssociatedObject(NSBundle.mainBundle, sel_registerName("oneMacHostedAppIdentifier"), identifier,
                           OBJC_ASSOCIATION_COPY);
}

// names the app's own data: a built app is its bundle, a hosted app is not its host
static inline NSString* _Nullable OneMacAppIdentifier(void) {
  return OneMacHostedAppIdentifier() ?: NSBundle.mainBundle.bundleIdentifier;
}

static inline NSURL* _Nonnull OneMacBundleDirectory(NSSearchPathDirectory kind, NSString* _Nonnull bundle) {
  NSURL* home = OneMacIsolatedAppHome();
  NSURL* base;
  if (home) {
    NSString* subdirectory;
    switch (kind) {
      case NSDocumentDirectory: subdirectory = @"Documents"; break;
      case NSCachesDirectory: subdirectory = @"Library/Caches"; break;
      case NSApplicationSupportDirectory: subdirectory = @"Library/Application Support"; break;
      default:
        [NSException raise:NSInvalidArgumentException format:@"unsupported app directory %lu", (unsigned long)kind];
        __builtin_unreachable();
    }
    base = [home URLByAppendingPathComponent:subdirectory isDirectory:YES];
  } else {
    base = [NSFileManager.defaultManager URLsForDirectory:kind inDomains:NSUserDomainMask].firstObject;
  }
  return [base URLByAppendingPathComponent:bundle isDirectory:YES];
}
