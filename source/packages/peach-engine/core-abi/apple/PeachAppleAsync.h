#pragma once

#import <Foundation/Foundation.h>
#import <JavaScriptCore/JavaScriptCore.h>
#include "../native/JscApiLock.h"
#include <vector>

namespace peach {
using AppleAsyncReply = void (^)(NSString* result, NSString* error);

inline JSValueRef appleAsync(JSContextRef context, dispatch_block_t wake, JSValueRef* exception,
    void (^start)(AppleAsyncReply)) {
  JSObjectRef resolve = nullptr, reject = nullptr;
  JSObjectRef promise = JSObjectMakeDeferredPromise(context, &resolve, &reject, exception);
  if (!promise) return JSValueMakeUndefined(context);
  const auto retained = JSGlobalContextRetain(JSContextGetGlobalContext(context));
  JSValueProtect(context, resolve);
  JSValueProtect(context, reject);
  start(^(NSString* result, NSString* error) {
    {
      JscApiLock lock(retained);
      NSString* message = error ?: result ?: @"";
      std::vector<JSChar> characters(message.length);
      [message getCharacters:characters.data() range:NSMakeRange(0, characters.size())];
      const auto string = JSStringCreateWithCharacters(characters.data(), characters.size());
      JSValueRef value = JSValueMakeString(retained, string);
      JSStringRelease(string);
      if (error) value = JSObjectMakeError(retained, 1, &value, nullptr);
      JSObjectCallAsFunction(retained, error ? reject : resolve, nullptr, 1, &value, nullptr);
      JSValueUnprotect(retained, resolve);
      JSValueUnprotect(retained, reject);
    }
    JSGlobalContextRelease(retained);
    wake();
  });
  return promise;
}
}
