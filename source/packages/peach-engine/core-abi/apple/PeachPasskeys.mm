#import "PeachPasskeys.h"
#include "../native/JscApiLock.h"
#include <dlfcn.h>

namespace {
void* authServicesHandle() {
  static void* handle = dlopen("/System/Library/Frameworks/AuthenticationServices.framework/AuthenticationServices", RTLD_LAZY);
  return handle;
}
Class authClass(NSString* name) {
  (void)authServicesHandle();
  return NSClassFromString(name);
}
NSString* authString(const char* symbol, NSString* fallback) {
  void* handle = authServicesHandle();
  NSString* __unsafe_unretained* ptr = handle
    ? static_cast<NSString* __unsafe_unretained*>(dlsym(handle, symbol)) : nullptr;
  return ptr && *ptr ? *ptr : fallback;
}
NSString* authErrorDomain() {
  static NSString* domain = authString("ASAuthorizationErrorDomain", @"com.apple.AuthenticationServices.AuthorizationError");
  return domain;
}
NSString* authAttestationNone() {
  static NSString* value = authString("ASAuthorizationPublicKeyCredentialAttestationKindNone", @"none");
  return value;
}
NSString* authVerificationRequired() {
  static NSString* value = authString("ASAuthorizationPublicKeyCredentialUserVerificationPreferenceRequired", @"required");
  return value;
}

NSString* encoded(NSData* data) {
  NSString* value = [data base64EncodedStringWithOptions:0];
  value = [value stringByReplacingOccurrencesOfString:@"+" withString:@"-"];
  value = [value stringByReplacingOccurrencesOfString:@"/" withString:@"_"];
  return [value stringByReplacingOccurrencesOfString:@"=" withString:@""];
}

NSData* decoded(id value) {
  if (![value isKindOfClass:NSString.class] || [value length] == 0) return nil;
  NSString* base64 = [value stringByReplacingOccurrencesOfString:@"-" withString:@"+"];
  base64 = [base64 stringByReplacingOccurrencesOfString:@"_" withString:@"/"];
  NSUInteger length = (base64.length + 3) & ~NSUInteger(3);
  base64 = [base64 stringByPaddingToLength:length withString:@"=" startingAtIndex:0];
  return [[NSData alloc] initWithBase64EncodedString:base64 options:0];
}

JSValueRef text(JSContextRef context, NSString* message) {
  auto string = JSStringCreateWithUTF8CString(message.UTF8String);
  auto result = JSValueMakeString(context, string);
  JSStringRelease(string);
  return result;
}

JSObjectRef failure(JSContextRef context, NSString* message) {
  JSValueRef value = text(context, message);
  return JSObjectMakeError(context, 1, &value, nullptr);
}

ASAuthorizationRequest* authorizationRequest(NSString* json, BOOL registerKey) {
  id value = [NSJSONSerialization JSONObjectWithData:[json dataUsingEncoding:NSUTF8StringEncoding]
      options:0 error:nil];
  if (![value isKindOfClass:NSDictionary.class]) return nil;
  NSDictionary* options = value;
  NSData* challenge = decoded(options[@"challenge"]);
  if (!challenge) return nil;
  NSDictionary* rp = [options[@"rp"] isKindOfClass:NSDictionary.class] ? options[@"rp"] : nil;
  NSString* rpId = registerKey ? rp[@"id"] : options[@"rpId"];
  if (![rpId isKindOfClass:NSString.class] || !rpId.length) return nil;
  Class providerClass = authClass(@"ASAuthorizationPlatformPublicKeyCredentialProvider");
  ASAuthorizationPlatformPublicKeyCredentialProvider* provider =
      providerClass ? [[providerClass alloc] initWithRelyingPartyIdentifier:rpId] : nil;
  if (!provider) return nil;
  if (registerKey) {
    NSDictionary* user = [options[@"user"] isKindOfClass:NSDictionary.class] ? options[@"user"] : nil;
    NSData* userID = decoded(user[@"id"]);
    NSString* name = user[@"name"];
    if (!userID || userID.length > 64 || ![name isKindOfClass:NSString.class] || !name.length) return nil;
    auto request = [provider createCredentialRegistrationRequestWithChallenge:challenge name:name userID:userID];
    if ([user[@"displayName"] isKindOfClass:NSString.class]) request.displayName = user[@"displayName"];
    request.attestationPreference = authAttestationNone();
    request.userVerificationPreference = authVerificationRequired();
    return request;
  }
  auto request = [provider createCredentialAssertionRequestWithChallenge:challenge];
  request.userVerificationPreference = authVerificationRequired();
  id allowed = options[@"allowCredentials"];
  if (allowed) {
    if (![allowed isKindOfClass:NSArray.class]) return nil;
    NSMutableArray* credentials = [NSMutableArray array];
    Class descriptorClass = authClass(@"ASAuthorizationPlatformPublicKeyCredentialDescriptor");
    for (id entry in allowed) {
      NSData* identifier = [entry isKindOfClass:NSDictionary.class] ? decoded(entry[@"id"]) : nil;
      if (!identifier) return nil;
      [credentials addObject:[[descriptorClass alloc] initWithCredentialID:identifier]];
    }
    request.allowedCredentials = credentials;
  }
  return request;
}
}

@interface PeachPasskeys () <ASAuthorizationControllerDelegate, ASAuthorizationControllerPresentationContextProviding>
@end

@implementation PeachPasskeys {
  ASAuthorizationController* _controller;
  ASPresentationAnchor _anchor;
  JSContextRef _context;
  JSObjectRef _resolve;
  JSObjectRef _reject;
  dispatch_block_t _wake;
}

- (JSValueRef)request:(JSContextRef)context json:(NSString*)json registerKey:(BOOL)registerKey
    anchor:(ASPresentationAnchor)anchor wake:(dispatch_block_t)wake exception:(JSValueRef*)exception {
  if (_controller || !anchor) {
    *exception = failure(context, _controller ? @"A passkey request is already in progress" : @"Passkeys need an active app window");
    return JSValueMakeUndefined(context);
  }
  ASAuthorizationRequest* request = authorizationRequest(json, registerKey);
  if (!request) {
    *exception = failure(context, @"Invalid passkey request options");
    return JSValueMakeUndefined(context);
  }
  Class controllerClass = authClass(@"ASAuthorizationController");
  ASAuthorizationController* controller =
      controllerClass ? [[controllerClass alloc] initWithAuthorizationRequests:@[request]] : nil;
  if (!controller) {
    *exception = failure(context, @"Could not create a passkey authorization controller");
    return JSValueMakeUndefined(context);
  }
  JSObjectRef promise = JSObjectMakeDeferredPromise(context, &_resolve, &_reject, exception);
  if (!promise) return JSValueMakeUndefined(context);
  _context = context;
  JSValueProtect(context, _resolve);
  JSValueProtect(context, _reject);
  _anchor = anchor;
  _wake = [wake copy];
  _controller = controller;
  controller.delegate = self;
  controller.presentationContextProvider = self;
  __weak PeachPasskeys* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachPasskeys* owner = weakSelf;
    if (owner && owner->_controller == controller) [controller performRequests];
  });
  return promise;
}

- (ASPresentationAnchor)presentationAnchorForAuthorizationController:(ASAuthorizationController*)controller {
  return _anchor;
}

- (void)authorizationController:(ASAuthorizationController*)controller
    didCompleteWithAuthorization:(ASAuthorization*)authorization {
  if (controller != _controller) return;
  id credential = authorization.credential;
  NSData* credentialID = nil;
  NSDictionary* response = nil;
  ASAuthorizationPublicKeyCredentialAttachment attachment = ASAuthorizationPublicKeyCredentialAttachmentPlatform;
  Class registrationClass = authClass(@"ASAuthorizationPlatformPublicKeyCredentialRegistration");
  Class assertionClass = authClass(@"ASAuthorizationPlatformPublicKeyCredentialAssertion");
  if (registrationClass && [credential isKindOfClass:registrationClass]) {
    ASAuthorizationPlatformPublicKeyCredentialRegistration* registration = credential;
    if (registration.rawAttestationObject) {
      credentialID = registration.credentialID;
      attachment = registration.attachment;
      response = @{@"clientDataJSON": encoded(registration.rawClientDataJSON),
                   @"attestationObject": encoded(registration.rawAttestationObject)};
    }
  } else if (assertionClass && [credential isKindOfClass:assertionClass]) {
    ASAuthorizationPlatformPublicKeyCredentialAssertion* assertion = credential;
    credentialID = assertion.credentialID;
    attachment = assertion.attachment;
    response = @{@"clientDataJSON": encoded(assertion.rawClientDataJSON),
                 @"authenticatorData": encoded(assertion.rawAuthenticatorData),
                 @"signature": encoded(assertion.signature), @"userHandle": encoded(assertion.userID)};
  }
  if (!credentialID || !response) {
    [self finish:nil error:@"AuthenticationServices returned an incomplete credential"];
    return;
  }
  NSString* identifier = encoded(credentialID);
  NSDictionary* result = @{@"id": identifier, @"rawId": identifier, @"type": @"public-key",
                            @"authenticatorAttachment":
                                attachment == ASAuthorizationPublicKeyCredentialAttachmentCrossPlatform
                                    ? @"cross-platform" : @"platform",
                            @"response": response, @"clientExtensionResults": @{}};
  NSError* error = nil;
  NSData* data = [NSJSONSerialization dataWithJSONObject:result options:0 error:&error];
  [self finish:[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] error:error.localizedDescription];
}

- (void)authorizationController:(ASAuthorizationController*)controller didCompleteWithError:(NSError*)error {
  if (controller != _controller) return;
  BOOL canceled = [error.domain isEqualToString:authErrorDomain()] && error.code == ASAuthorizationErrorCanceled;
  [self finish:nil error:canceled ? nil : error.localizedDescription];
}

- (void)finish:(NSString*)json error:(NSString*)message {
  auto context = _context;
  auto callback = message ? _reject : _resolve;
  auto wake = _wake;
  peach::JscApiLock lock(context);
  JSValueRef value = message ? failure(context, message) : json ? text(context, json) : JSValueMakeNull(context);
  JSValueProtect(context, callback);
  [self reset];
  JSObjectCallAsFunction(context, callback, nullptr, 1, &value, nullptr);
  JSValueUnprotect(context, callback);
  if (wake) wake();
}

- (void)close {
  if (!_controller) return;
  auto controller = _controller;
  [self reset];
  [controller cancel];
}

- (void)reset {
  _controller.delegate = nil;
  _controller = nil;
  JSValueUnprotect(_context, _resolve);
  JSValueUnprotect(_context, _reject);
  _resolve = _reject = nullptr;
  _context = nullptr;
  _anchor = nil;
  _wake = nil;
}
@end
