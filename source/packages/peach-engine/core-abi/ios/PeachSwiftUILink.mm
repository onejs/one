#import "PeachSwiftUI.h"
#include <dlfcn.h>

std::atomic<void*> peachLoadedSwiftUIClass{nullptr};

static void* swiftUIImage() {
  static void* image = [] {
    auto handle = dlopen("@rpath/OneSwiftUI.framework/OneSwiftUI", RTLD_NOW | RTLD_LOCAL);
    if (!handle) [NSException raise:NSInternalInconsistencyException format:@"Cannot load OneSwiftUI: %s", dlerror()];
    peachLoadedSwiftUIClass.store((__bridge void*)NSClassFromString(@"PeachSwiftUI"), std::memory_order_release);
    return handle;
  }();
  return image;
}

Class PeachRequireSwiftUIClass(NSString* name) {
  swiftUIImage();
  Class type = NSClassFromString(name);
  if (!type) [NSException raise:NSInternalInconsistencyException format:@"OneSwiftUI did not register %@", name];
  return type;
}

static const PeachSwiftUIBindings& swiftUIBindings() {
  static const auto* bindings = [] {
    auto entry = reinterpret_cast<const PeachSwiftUIBindings*(*)()>(dlsym(swiftUIImage(), "OneSwiftUIBindings"));
    if (!entry) [NSException raise:NSInternalInconsistencyException format:@"OneSwiftUI has no native bindings"];
    return entry();
  }();
  return *bindings;
}

NSDictionary* PeachSwiftUIControl(NSString* name) { return swiftUIBindings().control(name); }
void PeachSwiftUICompleteAction(NSString* identifier, NSDictionary* result) {
  swiftUIBindings().complete(identifier, result);
}
