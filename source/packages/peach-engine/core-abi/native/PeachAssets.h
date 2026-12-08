#pragma once
#import <Foundation/Foundation.h>

inline NSURL* PeachAssetURL(NSString* name, NSString* base64, NSError** error) {
  if (![name isEqualToString:name.lastPathComponent]) {
    *error = [NSError errorWithDomain:@"PeachAssets" code:1 userInfo:@{NSLocalizedDescriptionKey: @"invalid asset name"}];
    return nil;
  }
  if (!base64) {
    NSURL* directory = [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:@"one-native-assets" isDirectory:YES];
    return [directory URLByAppendingPathComponent:name];
  }
  NSURL* directory = [[NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject URLByAppendingPathComponent:@"PeachAssets" isDirectory:YES];
  NSURL* file = [directory URLByAppendingPathComponent:name];
  if ([NSFileManager.defaultManager fileExistsAtPath:file.path]) return file;
  NSData* data = [[NSData alloc] initWithBase64EncodedString:base64 options:0];
  if (!data) {
    *error = [NSError errorWithDomain:@"PeachAssets" code:2 userInfo:@{NSLocalizedDescriptionKey: @"invalid embedded asset bytes"}];
    return nil;
  }
  if (![NSFileManager.defaultManager createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:error] ||
      ![data writeToURL:file options:NSDataWritingAtomic error:error]) return nil;
  return file;
}
