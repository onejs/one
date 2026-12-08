#import <React/RCTAssert.h>
#import <React/RCTBridge+Private.h>
#import <React/RCTBridgeModule.h>
#import <React/RCTCallInvoker.h>
#import <React/RCTCallInvokerModule.h>
#import <React/RCTView.h>

#import <worklets/NativeModules/WorkletsModuleProxy.h>
#import <worklets/WorkletRuntime/WorkletRuntime.h>
#import <worklets/apple/WorkletsModule.h>

#import "OneNativeSyncBridge.h"
#import "OneNativeSyncHost.h"
#include <ReactCommon/CallInvoker.h>

// the concrete bridge exposes its jsi runtime; the category keeps the compiler
// quiet. same declaration react-native-worklets uses for its own installer.
@interface RCTBridge (JSIRuntime)
- (void *)runtime;
@end

@interface OneNativeSyncModule : NSObject <RCTBridgeModule, RCTCallInvokerModule>
@end

@implementation OneNativeSyncModule

@synthesize bridge = _bridge;
@synthesize callInvoker = callInvoker_;

RCT_EXPORT_MODULE(OneNativeSyncState)

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(install)
{
  RCTBridge *bridge = self.bridge;
  RCTAssert(bridge, @"OneNativeSyncState.install needs a bridge");
  facebook::jsi::Runtime &rnRuntime = *reinterpret_cast<facebook::jsi::Runtime *>(bridge.runtime);
  WorkletsModule *worklets = [bridge moduleForName:@"WorkletsModule"];
  RCTAssert(worklets, @"OneNativeSyncState requires react-native-worklets");
  std::shared_ptr<worklets::WorkletRuntime> uiRuntime =
      [worklets getWorkletsModuleProxy]->getUIWorkletRuntime();
  RCTAssert(uiRuntime, @"OneNativeSyncState requires the worklets UI runtime");
  auto scheduleOnJS = [invoker = [callInvoker_ callInvoker]](OneNativeSyncTask task) {
    invoker->invokeAsync(std::move(task));
  };
  installOneNativeSyncState(rnRuntime, scheduleOnJS, OneNativeSyncWorklets{
    &uiRuntime->getJSIRuntime(),
    [uiRuntime](OneNativeSyncTask task) { uiRuntime->schedule(std::move(task)); },
    [uiRuntime](OneNativeSyncTask task) { uiRuntime->runSync(std::move(task)); },
  });
  installOneNativeAnimation(rnRuntime, scheduleOnJS);
  return @YES;
}

@end
