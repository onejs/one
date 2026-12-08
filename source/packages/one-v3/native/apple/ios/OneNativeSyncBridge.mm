#import <Foundation/Foundation.h>
#include "OneNativeSyncBridge.h"
#import "One-Swift.h"
#include <memory>

#if PEACH_DEFER_SWIFTUI
#include "PeachSwiftUILink.h"
#define OneAnimationClass PEACH_SWIFTUI_CLASS(OneNativeAnimation, @"OneNativeAnimation")
#else
#define OneAnimationClass OneNativeAnimation.class
#endif

using namespace facebook;

static NSString *syncString(const std::string &text) {
  return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}

static NSObject *NSObjectFromJSI(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isString()) {
    return syncString(value.asString(runtime).utf8(runtime));
  }
  if (value.isBool()) {
    return @(value.getBool());
  }
  if (value.isNumber()) {
    return @(value.getNumber());
  }
  throw jsi::JSError(runtime, "OneNativeSyncState value must be a string, number, or boolean");
}

static jsi::Value JSIFromNSObject(jsi::Runtime &runtime, NSObject *value) {
  if ([value isKindOfClass:[NSString class]]) {
    return jsi::Value(
        runtime, jsi::String::createFromUtf8(runtime, [(NSString *)value UTF8String]));
  }
  if ([value isKindOfClass:[NSNumber class]]) {
    // CFBoolean is the only reliable bool test: numeric comparison equates 1 with YES.
    if (CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) {
      return jsi::Value([(NSNumber *)value boolValue]);
    }
    return jsi::Value([(NSNumber *)value doubleValue]);
  }
  throw jsi::JSError(runtime, "OneNativeSyncState stored an unsupported value");
}

int32_t OneNativeSyncCreate(jsi::Runtime &runtime, const jsi::Value &initial) {
  return [OneNativeSyncRegistry create:NSObjectFromJSI(runtime, initial)];
}

void OneNativeSyncRelease(int32_t stateId) {
  [OneNativeSyncRegistry destroy:stateId];
}

jsi::Value OneNativeSyncGet(jsi::Runtime &runtime, int32_t stateId) {
  NSObject *value = [OneNativeSyncRegistry get:stateId];
  if (!value) {
    throw jsi::JSError(runtime, "OneNativeSyncState was released");
  }
  return JSIFromNSObject(runtime, value);
}

void OneNativeSyncSet(jsi::Runtime &runtime, int32_t stateId, const jsi::Value &value) {
  // a set racing release is a no-op: the registry drops unknown ids, so teardown
  // never throws out of an in-flight event.
  [OneNativeSyncRegistry set:stateId value:NSObjectFromJSI(runtime, value)];
}

// writes between begin and commit reach their bound views together in one SwiftUI transaction.
void installOneNativeAnimation(
    jsi::Runtime &runtime,
    OneNativeSyncScheduler scheduleOnJS) {
  jsi::Object animation(runtime);
  animation.setProperty(
      runtime,
      "begin",
      jsi::Function::createFromHostFunction(
          runtime,
          jsi::PropNameID::forAscii(runtime, "begin"),
          0,
          [](jsi::Runtime &, const jsi::Value &, const jsi::Value *, size_t) {
            [OneAnimationClass begin];
            return jsi::Value::undefined();
          }));
  animation.setProperty(
      runtime,
      "commit",
      jsi::Function::createFromHostFunction(
          runtime,
          jsi::PropNameID::forAscii(runtime, "commit"),
          3,
          [scheduleOnJS = std::move(scheduleOnJS)](jsi::Runtime &rt, const jsi::Value &, const jsi::Value *args, size_t count) {
            if (count < 2 || !args[1].isString()) {
              throw jsi::JSError(rt, "OneNativeAnimation.commit needs an animation and completion criteria");
            }
            NSString *name = args[0].isString()
                ? syncString(args[0].asString(rt).utf8(rt))
                : nil;
            NSString *criteria = syncString(args[1].asString(rt).utf8(rt));
            void (^completion)(void) = nil;
            if (count > 2 && args[2].isObject() && args[2].asObject(rt).isFunction(rt)) {
              auto callback = std::make_shared<jsi::Function>(args[2].asObject(rt).asFunction(rt));
              completion = ^{
                scheduleOnJS([callback](jsi::Runtime &runtime) { callback->call(runtime); });
              };
            }
            [OneAnimationClass commit:name completionCriteria:criteria completion:completion];
            return jsi::Value::undefined();
          }));
  runtime.global().setProperty(runtime, "__OneNativeAnimation", std::move(animation));
}
