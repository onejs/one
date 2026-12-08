#pragma once

#import <AuthenticationServices/AuthenticationServices.h>
#import <JavaScriptCore/JavaScript.h>

@interface PeachPasskeys : NSObject
- (JSValueRef)request:(JSContextRef)context json:(NSString*)json registerKey:(BOOL)registerKey
    anchor:(ASPresentationAnchor)anchor wake:(dispatch_block_t)wake exception:(JSValueRef*)exception;
- (void)close;
@end
