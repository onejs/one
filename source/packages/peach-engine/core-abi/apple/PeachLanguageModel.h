#import <Foundation/Foundation.h>
#import <JavaScriptCore/JavaScriptCore.h>

NSString* PeachLanguageModelStatus();
JSValueRef PeachLanguageModelGenerate(JSContextRef context, JSValueRef prompt,
    JSValueRef instructions, dispatch_block_t wake, JSValueRef* exception);
