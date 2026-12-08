#import "../../../one-v3/native/apple/macos/OneMacAppHome.h"
#include "PeachMacModules.h"
#include <ReactCommon/CallInvoker.h>
#import "PeachMac.h"
#import "PeachMacImage.h"
#include "../native/PeachModuleRegistry.h"
#include "../native/PeachSettings.h"
#include <algorithm>
#include <vector>
#include <map>
#import <Carbon/Carbon.h>
#if PEACH_MAC_SQLITE
#include "OPSqlite.hpp"
#endif
#include "OneMacosAppCommands.h"
#import <objc/runtime.h>

@interface PeachMacCommands : NSObject
@property(nonatomic) OneMacosAppCommandConfig* config;
@property(nonatomic, copy) NSSet<NSString*>* commandIds;
@property(nonatomic) BOOL listening;
@property(nonatomic) BOOL menuRegistered;
@property(nonatomic) BOOL menuSyncScheduled;
@property(nonatomic) std::function<void(const std::string&, id)> emit;
@end
@implementation PeachMacCommands
@end

namespace {
char commandContext;
PeachMacCommands* commands(NSView* view) { return objc_getAssociatedObject(view, &commandContext); }
void scheduleMenuCommands(NSView* root, PeachMacCommands* state) {
  if (state.menuRegistered) {
    OneMacosUpdateAppCommands();
    return;
  }
  if (state.menuSyncScheduled) return;
  state.menuSyncScheduled = YES;
  __weak NSView* weakRoot = root;
  // order 2000002 runs right after host.mm installs default menus at 2000001 (post-CA commit)
  CFRunLoopObserverRef observer = CFRunLoopObserverCreateWithHandler(
    kCFAllocatorDefault, kCFRunLoopBeforeWaiting, false, 2000002,
    ^(CFRunLoopObserverRef selfObserver, CFRunLoopActivity) {
      CFRunLoopRemoveObserver(CFRunLoopGetMain(), selfObserver, kCFRunLoopCommonModes);
      dispatch_async(dispatch_get_main_queue(), ^{
        NSView* live = weakRoot;
        PeachMacCommands* current = live ? commands(live) : nil;
        if (!current) return;
        current.menuSyncScheduled = NO;
        if (!current.menuRegistered) {
          current.menuRegistered = YES;
          OneMacosRegisterAppCommandTarget((NSView<OneMacosAppCommandTarget>*)live);
        }
        OneMacosUpdateAppCommands();
      });
    });
  if (observer) {
    CFRunLoopAddObserver(CFRunLoopGetMain(), observer, kCFRunLoopCommonModes);
    CFRelease(observer);
  }
}

}
@implementation PeachMacView (ModuleCommands)
- (OneMacosAppCommandConfig*)oneMacosAppCommandConfig { return commands(self).config; }
- (BOOL)oneMacosCanPerformAppCommand:(NSString*)command {
  PeachMacCommands* state = commands(self);
  return state.listening && [state.commandIds containsObject:command];
}
- (void)oneMacosPerformAppCommand:(NSString*)command {
  if ([self oneMacosCanPerformAppCommand:command]) commands(self).emit("oneMacAppCommand", command);
}
@end

@interface PeachMacSystem : NSObject
@property(nonatomic, weak) NSView* root;
@property(nonatomic) NSMutableDictionary<NSString*, NSNumber*>* listeners;
@property(nonatomic) std::function<void(const std::string&, id)> emit;
@property(nonatomic, copy) NSString* initialURL;
- (instancetype)initWithRoot:(NSView*)root;
- (NSString*)appState;
- (NSString*)colorScheme;
@end
@implementation PeachMacSystem {
  NSMutableArray* _observers;
}
- (instancetype)initWithRoot:(NSView*)root {
  if ((self = [super init])) {
    _root = root; _listeners = [NSMutableDictionary dictionary]; _observers = [NSMutableArray array];
    [root addObserver:self forKeyPath:@"effectiveAppearance" options:0 context:nil];
    [NSAppleEventManager.sharedAppleEventManager setEventHandler:self andSelector:@selector(openURL:reply:) forEventClass:kInternetEventClass andEventID:kAEGetURL];
    __weak PeachMacSystem* weak = self;
    for (NSNotificationName name in @[NSApplicationDidBecomeActiveNotification, NSApplicationDidResignActiveNotification,
        NSApplicationDidHideNotification, NSApplicationDidUnhideNotification])
      [_observers addObject:[NSNotificationCenter.defaultCenter addObserverForName:name object:NSApp queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*) {
        PeachMacSystem* owner = weak;
        if ([owner.listeners[@"AppState"] integerValue] > 0 && owner.emit)
          owner.emit("appStateDidChange", @{@"app_state": owner.appState});
      }]];
  }
  return self;
}
- (NSString*)appState { return NSApp.hidden ? @"background" : NSApp.active ? @"active" : @"inactive"; }
- (void)openURL:(NSAppleEventDescriptor*)event reply:(NSAppleEventDescriptor*)reply {
  NSString* url = [event paramDescriptorForKeyword:keyDirectObject].stringValue;
  if (!url) return;
  if (!_initialURL) _initialURL = url;
  if ([_listeners[@"LinkingManager"] integerValue] > 0 && _emit) _emit("url", @{@"url": url});
}
- (NSString*)colorScheme {
  return [[_root.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua] ? @"dark" : @"light";
}
- (void)observeValueForKeyPath:(NSString*)key ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
  if ([key isEqualToString:@"effectiveAppearance"]) {
    if ([_listeners[@"Appearance"] integerValue] > 0 && _emit) _emit("appearanceChanged", @{@"colorScheme": self.colorScheme});
  } else [super observeValueForKeyPath:key ofObject:object change:change context:context];
}
- (void)dealloc {
  [NSAppleEventManager.sharedAppleEventManager removeEventHandlerForEventClass:kInternetEventClass andEventID:kAEGetURL];
  [_root removeObserver:self forKeyPath:@"effectiveAppearance"];
  for (id observer in _observers) [NSNotificationCenter.defaultCenter removeObserver:observer];
}
@end
namespace peach {
namespace {
namespace jsi = facebook::jsi;
jsi::Value javascript(jsi::Runtime& runtime, id value) {
  if (!value) return jsi::Value::undefined();
  NSData* data = [NSJSONSerialization dataWithJSONObject:value options:NSJSONWritingFragmentsAllowed error:nil];
  if (!data) throw jsi::JSError(runtime, "native value must be JSON");
  return jsi::Value::createFromJsonUtf8(runtime, static_cast<const uint8_t*>(data.bytes), data.length);
}
id foundation(jsi::Runtime& runtime, const jsi::Value& value) {
  auto encoded = runtime.global().getPropertyAsObject(runtime, "JSON").getPropertyAsFunction(runtime, "stringify").call(runtime, value);
  if (!encoded.isString()) throw jsi::JSError(runtime, "native argument must be JSON");
  auto text = encoded.getString(runtime).utf8(runtime);
  return [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:text.data() length:text.size()] options:NSJSONReadingFragmentsAllowed error:nil];
}
using Method = std::function<jsi::Value(jsi::Runtime&, const jsi::Value*, size_t)>;
void method(jsi::Runtime& runtime, jsi::Object& module, const char* name, unsigned count, Method call) {
  module.setProperty(runtime, name, jsi::Function::createFromHostFunction(runtime, jsi::PropNameID::forAscii(runtime, name), count,
    [call = std::move(call)](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t size) { return call(rt, args, size); }));
}
void constants(jsi::Runtime& runtime, jsi::Object& module, id value) {
  method(runtime, module, "getConstants", 0, [value](jsi::Runtime& rt, const jsi::Value*, size_t) { return javascript(rt, value); });
}
void listeners(jsi::Runtime& runtime, jsi::Object& module, PeachMacSystem* state, NSString* name) {
  method(runtime, module, "addListener", 1, [state, name](jsi::Runtime&, const jsi::Value*, size_t) {
    state.listeners[name] = @([state.listeners[name] integerValue] + 1); return jsi::Value::undefined();
  });
  method(runtime, module, "removeListeners", 1, [state, name](jsi::Runtime&, const jsi::Value* args, size_t) {
    state.listeners[name] = @(std::max(0, state.listeners[name].intValue - int(args[0].getNumber()))); return jsi::Value::undefined();
  });
}
jsi::Value resolved(jsi::Runtime& runtime, id value) {
  auto promise = runtime.global().getPropertyAsObject(runtime, "Promise");
  return promise.getPropertyAsFunction(runtime, "resolve").callWithThis(runtime, promise, javascript(runtime, value));
}
struct PendingPromises {
  uint64_t next = 0;
  std::map<uint64_t, std::pair<jsi::Function, jsi::Function>> callbacks;
};
class MacModules final : public NativeModuleProvider {
  std::shared_ptr<facebook::react::CallInvoker> invoker_;
  __weak NSView* root_;
  PeachMacSystem* system_;
  std::function<void()> reload_;
  std::shared_ptr<PendingPromises> pending_ = std::make_shared<PendingPromises>();
  jsi::Value imageRequest(jsi::Runtime& rt, NSString* uri, NSDictionary* headers, bool size, bool dictionary) {
    auto executor = jsi::Function::createFromHostFunction(rt, jsi::PropNameID::forAscii(rt, "imageRequest"), 2,
      [pending = pending_, invoker = invoker_, uri, headers, size, dictionary](jsi::Runtime& r, const jsi::Value&, const jsi::Value* args, size_t) {
        const uint64_t ticket = ++pending->next;
        pending->callbacks.emplace(ticket, std::make_pair(args[0].getObject(r).getFunction(r), args[1].getObject(r).getFunction(r)));
        std::weak_ptr<PendingPromises> weak = pending;
        void (^deliver)(id, NSString*) = ^(id result, NSString* failure) {
          invoker->invokeAsync([weak, ticket, result, failure, size](jsi::Runtime& runtime) {
            auto owner = weak.lock();
            if (!owner) return;
            auto found = owner->callbacks.find(ticket);
            if (found == owner->callbacks.end()) return;
            auto callbacks = std::move(found->second); owner->callbacks.erase(found);
            if (failure) {
              auto error = runtime.global().getPropertyAsFunction(runtime, "Error").callAsConstructor(runtime, javascript(runtime, failure)).getObject(runtime);
              error.setProperty(runtime, "code", jsi::String::createFromAscii(runtime, size ? "E_GET_SIZE_FAILURE" : "E_PREFETCH_FAILURE"));
              callbacks.second.call(runtime, error);
            } else callbacks.first.call(runtime, javascript(runtime, result));
          });
        };
        if (size) {
          [PeachMacImageStore.shared sizeForAddress:uri headers:headers done:^(CGSize dimensions, NSError* error) {
            NSString* failure = error.localizedDescription;
            if (!failure && (dimensions.width <= 0 || dimensions.height <= 0)) failure = @"invalid image data";
            id result = dictionary ? id(@{@"width": @(dimensions.width), @"height": @(dimensions.height)}) : id(@[@(dimensions.width), @(dimensions.height)]);
            deliver(result, failure);
          }];
        } else {
          [PeachMacImageStore.shared prefetch:uri maxPixels:0 done:^(BOOL ok) {
            deliver(@YES, ok ? nil : @"image prefetch failed");
          }];
        }
        return jsi::Value::undefined();
      });
    return rt.global().getPropertyAsFunction(rt, "Promise").callAsConstructor(rt, executor);
  }
#if PEACH_MAC_SQLITE
  std::shared_ptr<std::atomic<bool>> sqlite_;
  NSString* dataPath(jsi::Runtime& runtime, NSSearchPathDirectory directory) {
    NSString* path = OneMacBundleDirectory(directory, NSBundle.mainBundle.bundleIdentifier ?: NSProcessInfo.processInfo.processName).path;
    NSError* error;
    if (![NSFileManager.defaultManager createDirectoryAtPath:path withIntermediateDirectories:YES attributes:nil error:&error])
      throw jsi::JSError(runtime, error.localizedDescription.UTF8String);
    return path;
  }
#endif
public:
  MacModules(jsi::Runtime& runtime, NSView* root, std::function<void()> reload)
      : invoker_(nativeCallInvoker(runtime)), root_(root), system_([[PeachMacSystem alloc] initWithRoot:root]), reload_(std::move(reload)) {
    auto emit = [invoker = invoker_](const std::string& event, id payload) {
      invoker->invokeAsync([event, payload](jsi::Runtime& rt) {
        auto receiver = rt.global().getProperty(rt, "__peachCallJSModule");
        if (!receiver.isObject() || !receiver.getObject(rt).isFunction(rt)) return;
        jsi::Array args(rt, 2); args.setValueAtIndex(rt, 0, jsi::String::createFromUtf8(rt, event)); args.setValueAtIndex(rt, 1, javascript(rt, payload));
        receiver.getObject(rt).getFunction(rt).call(rt, jsi::String::createFromAscii(rt, "RCTDeviceEventEmitter"), jsi::String::createFromAscii(rt, "emit"), args);
      });
    };
    system_.emit = emit;
    PeachMacCommands* state = [PeachMacCommands new]; state.emit = emit;
    objc_setAssociatedObject(root, &commandContext, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  ~MacModules() override {
#if PEACH_MAC_SQLITE
    if (sqlite_) opsqlite::invalidate(sqlite_);
#endif
    pending_->callbacks.clear(); pending_.reset();
    system_.emit = {}; system_ = nil;
    PeachMacCommands* state = commands(root_);
    const BOOL registered = state.menuRegistered;
    objc_setAssociatedObject(root_, &commandContext, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (registered) OneMacosUpdateAppCommands();
  }
  jsi::Value get(jsi::Runtime& rt, const std::string& name) override {
    jsi::Object module(rt);
    NSView* root = root_; PeachMacSystem* state = system_;
    if (name == "Appearance") {
      method(rt, module, "getColorScheme", 0, [state](jsi::Runtime& r, const jsi::Value*, size_t) { return javascript(r, state.colorScheme); });
      method(rt, module, "setColorScheme", 1, [root](jsi::Runtime& r, const jsi::Value* args, size_t) {
        id scheme = foundation(r, args[0]);
        if (scheme == NSNull.null || [scheme isEqual:@"unspecified"]) root.window.appearance = nil;
        else if ([scheme isEqual:@"light"] || [scheme isEqual:@"dark"])
          root.window.appearance = [NSAppearance appearanceNamed:[scheme isEqual:@"dark"] ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        else throw jsi::JSError(r, "unsupported native color scheme");
        return jsi::Value::undefined();
      });
      listeners(rt, module, state, @"Appearance");
    } else if (name == "AppState") {
      constants(rt, module, @{@"initialAppState": state.appState});
      method(rt, module, "getCurrentAppState", 2, [state](jsi::Runtime& r, const jsi::Value* args, size_t) {
        args[0].getObject(r).getFunction(r).call(r, javascript(r, @{@"app_state": state.appState})); return jsi::Value::undefined();
      });
      listeners(rt, module, state, @"AppState");
    } else if (name == "SettingsManager") {
      NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
      method(rt, module, "getConstants", 0, [defaults](jsi::Runtime& r, const jsi::Value*, size_t) {
        return javascript(r, @{@"settings": PeachSettingsJSON(defaults.dictionaryRepresentation)});
      });
      method(rt, module, "setValues", 1, [defaults](jsi::Runtime& r, const jsi::Value* args, size_t) {
        PeachSetSettings(defaults, foundation(r, args[0]));
        return jsi::Value::undefined();
      });
      method(rt, module, "deleteValues", 1, [defaults](jsi::Runtime& r, const jsi::Value* args, size_t) {
        for (NSString* key in foundation(r, args[0])) [defaults removeObjectForKey:key];
        return jsi::Value::undefined();
      });
    } else if (name == "I18nManager") {
      NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
      const BOOL allowed = ![defaults objectForKey:@"RCTI18nUtil_allowRTL"] || [defaults boolForKey:@"RCTI18nUtil_allowRTL"];
      const BOOL forced = [defaults boolForKey:@"RCTI18nUtil_forceRTL"];
      const BOOL rtl = forced || (allowed && root.userInterfaceLayoutDirection == NSUserInterfaceLayoutDirectionRightToLeft);
      constants(rt, module, @{@"isRTL": @(rtl), @"doLeftAndRightSwapInRTL": @([defaults objectForKey:@"RCTI18nUtil_makeRTLFlipLeftAndRightStyles"] == nil || [defaults boolForKey:@"RCTI18nUtil_makeRTLFlipLeftAndRightStyles"]), @"localeIdentifier": NSLocale.currentLocale.localeIdentifier});
      for (const auto& [action, key] : std::vector<std::pair<const char*, NSString*>>{{"allowRTL", @"RCTI18nUtil_allowRTL"}, {"forceRTL", @"RCTI18nUtil_forceRTL"}, {"swapLeftAndRightInRTL", @"RCTI18nUtil_makeRTLFlipLeftAndRightStyles"}})
        method(rt, module, action, 1, [defaults, key](jsi::Runtime&, const jsi::Value* args, size_t) { [defaults setBool:args[0].getBool() forKey:key]; return jsi::Value::undefined(); });
    } else if (name == "LinkingManager") {
      method(rt, module, "getInitialURL", 0, [state](jsi::Runtime& r, const jsi::Value*, size_t) { return resolved(r, state.initialURL ?: NSNull.null); });
      listeners(rt, module, state, @"LinkingManager");
      for (const char* action : {"canOpenURL", "openURL"}) {
        const bool open = std::string(action) == "openURL";
        method(rt, module, action, 1, [open](jsi::Runtime& r, const jsi::Value* args, size_t) {
          NSURL* url = [NSURL URLWithString:foundation(r, args[0])];
          return resolved(r, @(url && (open ? [NSWorkspace.sharedWorkspace openURL:url] : [NSWorkspace.sharedWorkspace URLForApplicationToOpenURL:url] != nil)));
        });
      }
      method(rt, module, "openSettings", 0, [](jsi::Runtime& r, const jsi::Value*, size_t) { return resolved(r, @([NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:"]])); });
    } else if (name == "OneNativeSafeAreaContext") {
      NSEdgeInsets insets = root.safeAreaInsets;
      constants(rt, module, @{@"initialWindowMetrics": @{@"insets": @{@"top": @(insets.top), @"left": @(insets.left), @"bottom": @(insets.bottom), @"right": @(insets.right)}, @"frame": @{@"x": @0, @"y": @0, @"width": @(root.bounds.size.width), @"height": @(root.bounds.size.height)}}});
    } else if (name == "ImageLoader") {
      constants(rt, module, @{});
      for (const char* action : {"getSize", "getSizeWithHeaders", "prefetchImage", "prefetchImageWithMetadata"}) {
        const bool size = std::string(action).find("getSize") == 0;
        const bool headers = std::string(action) == "getSizeWithHeaders";
        method(rt, module, action, headers ? 2 : 1, [this, size, headers](jsi::Runtime& r, const jsi::Value* args, size_t) {
          return imageRequest(r, foundation(r, args[0]), headers ? foundation(r, args[1]) : nil, size, headers);
        });
      }
      method(rt, module, "queryCache", 1, [](jsi::Runtime& r, const jsi::Value* args, size_t) {
        NSMutableDictionary* cached = [NSMutableDictionary dictionary];
        for (NSString* uri in foundation(r, args[0])) if ([PeachMacImageStore.shared holds:uri]) cached[uri] = @"memory";
        return resolved(r, cached);
      });
    } else if (name == "DevSettings") {
      method(rt, module, "reload", 0, [reload = reload_](jsi::Runtime&, const jsi::Value*, size_t) { reload(); return jsi::Value::undefined(); });
    } else if (name == "OneMacAppCommands") {
      method(rt, module, "configure", 1, [root](jsi::Runtime& r, const jsi::Value* args, size_t) {
        NSDictionary* value = foundation(r, args[0]);
        if (![value isKindOfClass:NSDictionary.class])
          throw jsi::JSError(r, "AppCommands.configure: config must be an object");
        std::string error;
        OneMacosAppCommandConfig* parsed = OneMacosParseAppCommands(value, error);
        if (!parsed) throw jsi::JSError(r, "AppCommands.configure: " + error);
        PeachMacCommands* state = commands(root);
        state.config = parsed;
        state.commandIds = parsed.commandIds;
        scheduleMenuCommands(root, state);
        return jsi::Value::undefined();
      });
      method(rt, module, "setListening", 1, [root](jsi::Runtime&, const jsi::Value* args, size_t) {
        PeachMacCommands* state = commands(root);
        state.listening = args[0].getBool();
        return jsi::Value::undefined();
      });
#if PEACH_MAC_SQLITE
    } else if (name == "OPSQLite") {
      constants(rt, module, @{@"IOS_DOCUMENT_PATH": dataPath(rt, NSDocumentDirectory), @"IOS_LIBRARY_PATH": dataPath(rt, NSApplicationSupportDirectory)});
      method(rt, module, "install", 0, [this](jsi::Runtime& r, const jsi::Value*, size_t) { sqlite_ = opsqlite::install(r, invoker_, dataPath(r, NSApplicationSupportDirectory).UTF8String, ""); return jsi::Value(true); });
#endif
    } else return jsi::Value::undefined();
    return jsi::Value(std::move(module));
  }
  std::vector<std::string> names() override { return {"Appearance", "AppState", "SettingsManager", "I18nManager", "LinkingManager", "OneNativeSafeAreaContext", "OneMacAppCommands", "DevSettings", "ImageLoader"
#if PEACH_MAC_SQLITE
    , "OPSQLite"
#endif
  }; }
};
}
void installMacModules(jsi::Runtime& runtime, NSView* root, std::function<void()> reload) {
  setNativeModuleProvider(runtime, std::make_shared<MacModules>(runtime, root, std::move(reload)));
}
}
