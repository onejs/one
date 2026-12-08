#import "PeachMacDevLoader.h"
#import "PeachMac.h"

namespace {
BOOL evaluate(PeachMacRuntime* runtime, NSString* source, NSString* address) {
  JSStringRef script = JSStringCreateWithUTF8CString(source.UTF8String);
  JSStringRef url = JSStringCreateWithUTF8CString(address.UTF8String);
  JSValueRef exception = nullptr;
  JSEvaluateScript(runtime.context, script, nullptr, url, 1, &exception);
  JSStringRelease(url); JSStringRelease(script);
  if (exception) {
    JSStringRef message = JSValueToStringCopy(runtime.context, exception, nullptr);
    NSString* text = [[NSString alloc] initWithCharacters:JSStringGetCharactersPtr(message) length:JSStringGetLength(message)];
    JSStringRelease(message);
    fprintf(stderr, "%s: %s\n", address.UTF8String, text.UTF8String);
    return NO;
  }
  [runtime runTasks];
  return YES;
}
}

BOOL PeachMacStartDev(PeachMacRuntime* runtime, NSString* address) {
  NSURL* url = [NSURL URLWithString:address];
  if (!url.host || !([url.scheme isEqualToString:@"http"] || [url.scheme isEqualToString:@"https"]))
    [NSException raise:NSInvalidArgumentException format:@"PeachBundleURL requires an http or https URL"];
  NSURL* prelude = [NSBundle.mainBundle URLForResource:@"host" withExtension:@"js"];
  NSString* source = prelude ? [NSString stringWithContentsOfURL:prelude encoding:NSUTF8StringEncoding error:nil] : nil;
  if (!source || !evaluate(runtime, source, @"peach://host.js")) return NO;
  __weak PeachMacRuntime* weak = runtime;
  [[NSURLSession.sharedSession dataTaskWithURL:url completionHandler:^(NSData* bytes, NSURLResponse* response, NSError* error) {
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachMacRuntime* owner = weak;
      if (!owner.context) return;
      if (error || ![response isKindOfClass:NSHTTPURLResponse.class] || static_cast<NSHTTPURLResponse*>(response).statusCode != 200) {
        NSLog(@"native bundle could not load: %@", error ?: response);
        return;
      }
      NSString* source = [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding];
      if (!source) { NSLog(@"native bundle is not UTF-8"); return; }
      if (evaluate(owner, source, address) && owner.onDevLoaded) {
        void (^loaded)(void) = owner.onDevLoaded;
        owner.onDevLoaded = nil;
        loaded();
      }
      if (owner.wake) owner.wake();
    });
  }] resume];
  return YES;
}

void PeachMacReloadDev(void) {
  static BOOL launching = NO;
  if (launching) return;
  launching = YES;
  NSWorkspaceOpenConfiguration* configuration = NSWorkspaceOpenConfiguration.configuration;
  configuration.createsNewApplicationInstance = YES;
  configuration.activates = NO;
  [NSWorkspace.sharedWorkspace openApplicationAtURL:NSBundle.mainBundle.bundleURL configuration:configuration
    completionHandler:^(NSRunningApplication* app, NSError* error) {
      dispatch_async(dispatch_get_main_queue(), ^{
        if (error) {
          launching = NO;
          NSLog(@"native reload failed: %@", error);
        } else [NSApp terminate:nil];
      });
    }];
}
