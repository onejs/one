#import "PeachMacSwiftEvents.h"
#import "PeachMacSwift.h"
#include "HybridOneNativeModulesSpec.hpp"
#include <NitroModules/HybridObjectRegistry.hpp>

NSNotificationName const PeachMacSwiftEvent = @"PeachMacSwiftEvent";

namespace margelo::nitro::one {
class MacNativeModules final : public HybridOneNativeModulesSpec {
public:
  MacNativeModules() : HybridObject(TAG) {}

  std::shared_ptr<Promise<std::string>> call(const std::string& module,
    const std::string& method, const std::string& args, const std::string& hash) override {
    auto promise = Promise<std::string>::create();
    NSString* moduleName = [NSString stringWithUTF8String:module.c_str()];
    NSString* methodName = [NSString stringWithUTF8String:method.c_str()];
    NSString* arguments = [NSString stringWithUTF8String:args.c_str()];
    NSString* contractHash = [NSString stringWithUTF8String:hash.c_str()];
    const NSRange dot = [moduleName rangeOfString:@"."];
    if (dot.location != NSNotFound && dot.location > 0)
      PeachMacLoadSwiftPackage([moduleName substringToIndex:dot.location]);
    Class commands = NSClassFromString(@"PeachMacSwiftCommands");
    if (!commands) {
      promise->reject(std::make_exception_ptr(std::runtime_error("Swift package host is unavailable")));
      return promise;
    }
    [commands callWithModule:moduleName method:methodName args:arguments
      hash:contractHash completion:^(NSString* value, NSString* error) {
        if (error) promise->reject(std::make_exception_ptr(std::runtime_error(error.UTF8String)));
        else promise->resolve(std::string(value.UTF8String));
      }];
    return promise;
  }
};

__attribute__((constructor)) static void registerNativeSources() {
  HybridObjectRegistry::registerHybridObjectConstructor("OneNativeModules", [] {
    return std::make_shared<MacNativeModules>();
  });
}
}
