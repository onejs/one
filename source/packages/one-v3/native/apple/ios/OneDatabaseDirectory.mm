#import <Foundation/Foundation.h>
#if TARGET_OS_OSX
#import "../macos/OneMacAppHome.h"
#endif

#include "OneStorageDirectory.hpp"
#include <stdexcept>

namespace margelo::nitro::one {

std::string databaseDirectory() {
  @autoreleasepool {
    NSError* error = nil;
#if TARGET_OS_OSX
    NSURL* directory = OneMacBundleDirectory(NSApplicationSupportDirectory, NSBundle.mainBundle.bundleIdentifier ?: NSProcessInfo.processInfo.processName);
    if (![NSFileManager.defaultManager createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:&error])
      throw std::runtime_error(error.localizedDescription.UTF8String);
    return directory.fileSystemRepresentation;
#else
    NSURL* library = [NSFileManager.defaultManager URLForDirectory:NSLibraryDirectory inDomain:NSUserDomainMask
                                                 appropriateForURL:nil create:YES error:&error];
    if (!library) throw std::runtime_error(error.localizedDescription.UTF8String);
    return library.fileSystemRepresentation;
#endif
  }
}

}
