#pragma once
#import <Foundation/Foundation.h>

static inline NSURL* _Nullable OneMacIsolatedAppHome(void) {
  NSProcessInfo* process = NSProcessInfo.processInfo;
  NSArray<NSString*>* args = process.arguments;
  NSString* path = process.environment[@"PEACH_APP_HOME"];
  for (NSUInteger i = 1; i + 1 < args.count; ++i) {
    if ([args[i] isEqualToString:@"--peach-app-home"] && args[i + 1].length) {
      path = args[i + 1];
      break;
    }
  }
  return path.length ? [NSURL fileURLWithPath:path.stringByExpandingTildeInPath isDirectory:YES] : nil;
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
