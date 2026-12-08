#import "PeachLanguageModel.h"
#include "PeachAppleAsync.h"
#if TARGET_OS_OSX
#import "../macos/PeachMacSwift.h"
#endif

@interface PeachLanguageModel : NSObject
+ (NSString*)status;
+ (void)generate:(NSString*)prompt instructions:(NSString*)instructions
    completion:(void (^)(NSString*, NSString*))completion;
@end

namespace {
#if TARGET_OS_OSX
Class languageModelClass() {
  PeachMacLoadSwiftPackages();
  return NSClassFromString(@"PeachLanguageModel");
}
#endif

NSString* readString(JSContextRef context, JSValueRef value) {
  JSStringRef string = JSValueToStringCopy(context, value, nullptr);
  if (!string) return @"";
  NSString* result = [NSString stringWithCharacters:JSStringGetCharactersPtr(string)
      length:JSStringGetLength(string)];
  JSStringRelease(string);
  return result;
}

}

NSString* PeachLanguageModelStatus() {
#if TARGET_OS_OSX
  Class cls = languageModelClass();
  return cls ? [cls status] : @"unsupported";
#else
  return [PeachLanguageModel status];
#endif
}

JSValueRef PeachLanguageModelGenerate(JSContextRef context, JSValueRef prompt,
    JSValueRef instructions, dispatch_block_t wake, JSValueRef* exception) {
  NSString* input = readString(context, prompt);
  NSString* system = readString(context, instructions);
  return peach::appleAsync(context, wake, exception, ^(peach::AppleAsyncReply reply) {
#if TARGET_OS_OSX
    Class cls = languageModelClass();
    if (!cls) { reply(nil, @"The on-device language model is unsupported."); return; }
    [cls generate:input instructions:system completion:reply];
#else
    [PeachLanguageModel generate:input instructions:system completion:reply];
#endif
  });
}
