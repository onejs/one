#import "PeachMacSwift.h"
#include <dlfcn.h>

static bool loadSwiftLibrary(NSString* name) {
  NSString* frameworks = NSBundle.mainBundle.privateFrameworksPath;
  if (!frameworks) return false;
  NSString* dylib = [frameworks stringByAppendingPathComponent:name];
  if (![NSFileManager.defaultManager fileExistsAtPath:dylib]) return false;
  if (dlopen(dylib.fileSystemRepresentation, RTLD_NOW | RTLD_GLOBAL)) return true;
  fprintf(stderr, "%s load failed: %s\n", name.UTF8String, dlerror());
  return false;
}

void PeachMacLoadSwiftPackages(void) {
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    loadSwiftLibrary(@"OneSwiftPackages.dylib");
  });
}

void PeachMacLoadSwiftPackage(NSString* package) {
  static NSMutableSet<NSString*>* loaded = [NSMutableSet new];
  static NSCharacterSet* invalid =
    [[NSCharacterSet characterSetWithCharactersInString:
      @"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_"] invertedSet];
  if (!package.length || [package rangeOfCharacterFromSet:invalid].location != NSNotFound) return;
  PeachMacLoadSwiftPackages();
  @synchronized (loaded) {
    if ([loaded containsObject:package]) return;
    if (loadSwiftLibrary([NSString stringWithFormat:@"OneSwiftPackage_%@.dylib", package]))
      [loaded addObject:package];
  }
}
