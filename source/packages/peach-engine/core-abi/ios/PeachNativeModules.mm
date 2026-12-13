#include "PeachNativeModules.h"
#import <React/RCTBridgeModule.h>
#import <React/RCTEventEmitter.h>
#import <React/RCTBridge.h>
#import <objc/runtime.h>
#include <NitroModules/Dispatcher.hpp>
#include <ReactCommon/CallInvoker.h>
#include <algorithm>
#include <atomic>
#include <unordered_map>

@interface PeachBridgeContext : NSObject
@property(nonatomic, assign) void* runtime;
@property(nonatomic) std::shared_ptr<facebook::react::CallInvoker> jsCallInvoker;
@end
@implementation PeachBridgeContext
@end

namespace {
namespace jsi = facebook::jsi;
std::vector<Class>& registeredClasses() {
  static std::vector<Class> classes;
  return classes;
}
id foundation(jsi::Runtime& runtime, const jsi::Value& value) {
  if (value.isNull() || value.isUndefined()) return NSNull.null;
  if (value.isBool()) return @(value.getBool());
  if (value.isNumber()) return @(value.getNumber());
  if (value.isString()) {
    auto text = value.getString(runtime).utf8(runtime);
    return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
  }
  auto object = value.getObject(runtime);
  if (object.isArray(runtime)) {
    auto array = object.getArray(runtime);
    auto result = [NSMutableArray arrayWithCapacity:array.size(runtime)];
    for (size_t index = 0; index < array.size(runtime); ++index)
      [result addObject:foundation(runtime, array.getValueAtIndex(runtime, index))];
    return result;
  }
  if (object.isFunction(runtime) || object.isArrayBuffer(runtime))
    throw jsi::JSError(runtime, "a bridge object must contain JSON values");
  auto result = [NSMutableDictionary dictionary];
  auto names = object.getPropertyNames(runtime);
  for (size_t index = 0; index < names.size(runtime); ++index) {
    auto key = names.getValueAtIndex(runtime, index).getString(runtime);
    auto property = object.getProperty(runtime, key);
    if (!property.isUndefined()) result[foundation(runtime, jsi::Value(runtime, key))] = foundation(runtime, property);
  }
  return result;
}
jsi::Value javascript(jsi::Runtime& runtime, id value) {
  if (!value) return jsi::Value::undefined();
  if (value == NSNull.null) return jsi::Value::null();
  if ([value isKindOfClass:NSString.class]) {
    NSData* bytes = [value dataUsingEncoding:NSUTF8StringEncoding];
    return jsi::String::createFromUtf8(runtime, static_cast<const uint8_t*>(bytes.bytes), bytes.length);
  }
  if ([value isKindOfClass:NSNumber.class])
    return CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()
      ? jsi::Value([value boolValue]) : jsi::Value([value doubleValue]);
  if ([value isKindOfClass:NSArray.class]) {
    jsi::Array result(runtime, [value count]);
    for (NSUInteger index = 0; index < [value count]; ++index)
      result.setValueAtIndex(runtime, index, javascript(runtime, value[index]));
    return result;
  }
  if ([value isKindOfClass:NSDictionary.class]) {
    jsi::Object result(runtime);
    for (NSString* key in value) result.setProperty(runtime, key.UTF8String, javascript(runtime, value[key]));
    return result;
  }
  throw jsi::JSError(runtime, "a native bridge returned a value that is not JSON");
}
// an NSString argument, not a collection whose elements are strings
bool stringType(NSString* type) {
  static NSRegularExpression* pattern = [NSRegularExpression
    regularExpressionWithPattern:@"^\\s*(?:(?:nonnull|nullable|_Nonnull|_Nullable|const)\\s+)*NSString\\s*\\*" options:0 error:nil];
  return [pattern firstMatchInString:type options:0 range:NSMakeRange(0, type.length)] != nil;
}
struct Pending {
  std::unique_ptr<jsi::Function> resolve;
  std::unique_ptr<jsi::Function> reject;
};
struct Callbacks {
  std::vector<std::unique_ptr<jsi::Function>> functions;
};
struct Module {
  id instance;
  dispatch_queue_t queue;
};
struct ObjectiveCModules final : peach::NativeModuleProvider, std::enable_shared_from_this<ObjectiveCModules> {
  jsi::Runtime* runtime;
  std::shared_ptr<margelo::nitro::Dispatcher> dispatcher;
  std::unordered_map<std::string, Class> classes;
  std::unordered_map<std::string, Module> modules;
  dispatch_queue_t defaultQueue = nil;
  std::shared_ptr<std::atomic<bool>> active = std::make_shared<std::atomic<bool>>(true);
  RCTCallableJSModules* callable = [RCTCallableJSModules new];
  PeachBridgeContext* bridge = [PeachBridgeContext new];
  std::vector<std::shared_ptr<Pending>> pending;
  std::vector<std::shared_ptr<Callbacks>> callbacks;
  ObjectiveCModules(jsi::Runtime& runtime, std::shared_ptr<margelo::nitro::Dispatcher> dispatcher)
    : runtime(&runtime), dispatcher(std::move(dispatcher)) {
    for (Class klass : registeredClasses()) {
      NSString* name = [klass moduleName];
      if (!name.length) name = NSStringFromClass(klass);
      classes.emplace(name.UTF8String, klass);
    }
  }
  jsi::Value get(jsi::Runtime&, const std::string&) override;
  std::vector<std::string> names() override {
    std::vector<std::string> names;
    for (auto& [name, klass] : classes) names.push_back(name);
    return names;
  }
  ~ObjectiveCModules() override {
    active->store(false);
    bridge.runtime = nullptr;
    bridge.jsCallInvoker = nullptr;
    runtime = nullptr;
    [callable setBridgelessJSModuleMethodInvoker:nil];
    for (auto& [name, module] : modules) {
      id instance = module.instance;
      if (![instance respondsToSelector:@selector(invalidate)]) continue;
      if (module.queue == RCTJSThread) [instance invalidate];
      else dispatch_async(module.queue, ^{ [instance invalidate]; });
    }
    for (auto& call : pending) { call->resolve.reset(); call->reject.reset(); }
    for (auto& call : callbacks) call->functions.clear();
  }
  static void callback(std::weak_ptr<ObjectiveCModules> weak, std::weak_ptr<margelo::nitro::Dispatcher> dispatcher,
      std::shared_ptr<Callbacks> call, size_t index, NSArray* arguments) {
    if (auto target = dispatcher.lock()) target->runAsync([weak, call, index, arguments] {
      auto owner = weak.lock();
      if (!owner || !owner->runtime) return;
      if (!call->functions[index]) throw jsi::JSError(*owner->runtime, "a native callback can only be invoked once");
      auto function = std::move(call->functions[index]);
      if (std::none_of(call->functions.begin(), call->functions.end(), [](const auto& value) { return bool(value); }))
        std::erase(owner->callbacks, call);
      std::vector<jsi::Value> values;
      for (id argument in arguments) values.push_back(javascript(*owner->runtime, argument));
      const jsi::Value* parameters = values.data();
      function->call(*owner->runtime, parameters, values.size());
    });
  }
  static void settle(std::weak_ptr<ObjectiveCModules> weak, std::weak_ptr<margelo::nitro::Dispatcher> dispatcher,
      std::shared_ptr<Pending> call, id result, NSString* code, NSString* message) {
    if (auto target = dispatcher.lock()) target->runAsync([weak, call, result, code, message] {
      auto owner = weak.lock();
      if (!owner || !owner->runtime || !call->resolve) return;
      auto& runtime = *owner->runtime;
      if (code || message) {
        auto error = runtime.global().getPropertyAsFunction(runtime, "Error").callAsConstructor(
          runtime, javascript(runtime, message ?: @"native bridge rejected")).getObject(runtime);
        error.setProperty(runtime, "code", javascript(runtime, code));
        call->reject->call(runtime, error);
      } else call->resolve->call(runtime, javascript(runtime, result));
      call->resolve.reset(); call->reject.reset();
      std::erase(owner->pending, call);
    });
  }
  static void emit(std::weak_ptr<ObjectiveCModules> weak, std::weak_ptr<margelo::nitro::Dispatcher> dispatcher,
      NSString* module, NSString* method, NSArray* arguments, dispatch_block_t completion) {
    if (auto target = dispatcher.lock()) target->runAsync([weak, module, method, arguments, completion] {
      auto owner = weak.lock();
      if (!owner || !owner->runtime) return;
      auto& runtime = *owner->runtime;
      auto callback = runtime.global().getProperty(runtime, "__peachCallJSModule");
      if (!callback.isObject() || !callback.getObject(runtime).isFunction(runtime))
        throw jsi::JSError(runtime, "the native JS module receiver is not installed");
      callback.getObject(runtime).getFunction(runtime).call(runtime,
        javascript(runtime, module), javascript(runtime, method), javascript(runtime, arguments));
      if (completion) completion();
    });
  }
};
struct Method {
  NSString* name;
  SEL selector;
  bool promise;
  bool sync;
  std::vector<bool> strings;
  std::vector<bool> callbacks;
  NSMethodSignature* signature;
};
std::vector<Method> exportedMethods(Class module) {
  static NSRegularExpression* pattern = [NSRegularExpression regularExpressionWithPattern:@"([A-Za-z_][A-Za-z_0-9]*)\\s*:\\s*\\(([^)]+)\\)" options:0 error:nil];
  std::vector<Method> methods;
  for (Class current = module; current && current != NSObject.class; current = class_getSuperclass(current)) {
    unsigned count = 0;
    auto list = class_copyMethodList(object_getClass(current), &count);
    for (unsigned index = 0; index < count; ++index) {
      auto metadataSelector = method_getName(list[index]);
      if (strncmp(sel_getName(metadataSelector), "__rct_export__", 14) != 0) continue;
      auto get = reinterpret_cast<const RCTMethodInfo* (*)(id, SEL)>(method_getImplementation(list[index]));
      auto info = get(current, metadataSelector);
      // the export macro expands __unused into an attribute whose parentheses would end the type early
      NSString* exported = [NSString stringWithUTF8String:info->objcName];
      NSString* declaration = [exported stringByReplacingOccurrencesOfString:@"__attribute__\\s*\\(\\(.*?\\)\\)\\s*"
        withString:@"" options:NSRegularExpressionSearch range:NSMakeRange(0, exported.length)];
      NSMutableString* selectorName = [NSMutableString string];
      std::vector<NSString*> types;
      for (NSTextCheckingResult* match in [pattern matchesInString:declaration options:0 range:NSMakeRange(0, declaration.length)]) {
        [selectorName appendFormat:@"%@:", [declaration substringWithRange:[match rangeAtIndex:1]]];
        types.push_back([declaration substringWithRange:[match rangeAtIndex:2]]);
      }
      if (!selectorName.length) selectorName = [declaration mutableCopy];
      NSString* name = strlen(info->jsName) ? [NSString stringWithUTF8String:info->jsName]
        : [[selectorName componentsSeparatedByString:@":"] firstObject];
      if (std::any_of(methods.begin(), methods.end(), [&](const Method& method) { return [method.name isEqualToString:name]; })) continue;
      auto selector = NSSelectorFromString(selectorName);
      auto signature = [module instanceMethodSignatureForSelector:selector];
      if (!signature || signature.numberOfArguments != types.size() + 2)
        throw std::invalid_argument(std::string("invalid native export: ") + selectorName.UTF8String);
      bool promise = [declaration containsString:@"RCTPromiseResolveBlock"];
      if (promise && (types.size() < 2 || ![types[types.size() - 2] containsString:@"RCTPromiseResolveBlock"] ||
          ![types.back() containsString:@"RCTPromiseRejectBlock"] || info->isSync))
        throw std::invalid_argument(std::string("invalid native promise: ") + selectorName.UTF8String);
      std::vector<bool> strings;
      std::vector<bool> callbacks;
      for (NSString* type : types) strings.push_back(stringType(type));
      for (NSString* type : types) callbacks.push_back([type containsString:@"RCTResponseSenderBlock"]);
      methods.push_back({name, selector, promise, info->isSync != NO, std::move(strings), std::move(callbacks), signature});
    }
    free(list);
  }
  return methods;
}
void argument(jsi::Runtime& runtime, NSInvocation* invocation, NSUInteger index, const jsi::Value& value) {
  const char* type = [invocation.methodSignature getArgumentTypeAtIndex:index];
  while (*type == 'r' || *type == 'n' || *type == 'N' || *type == 'o' || *type == 'O' || *type == 'R' || *type == 'V') ++type;
  if (*type == '@') {
    id native = value.isNull() || value.isUndefined() ? nil : foundation(runtime, value);
    [invocation setArgument:&native atIndex:index];
    return;
  }
  if (*type == 'B' || *type == 'c') {
    if (!value.isBool()) throw jsi::JSError(runtime, "a native boolean argument requires a boolean");
    BOOL native = value.getBool();
    [invocation setArgument:&native atIndex:index];
    return;
  }
  if (!value.isNumber()) throw jsi::JSError(runtime, "a native numeric argument requires a number");
#define NUMBER(encoding, Type) case encoding: { Type number = static_cast<Type>(value.getNumber()); \
    [invocation setArgument:&number atIndex:index]; return; }
  switch (*type) {
    NUMBER('d', double) NUMBER('f', float) NUMBER('i', int) NUMBER('I', unsigned)
    NUMBER('s', short) NUMBER('S', unsigned short) NUMBER('l', long) NUMBER('L', unsigned long)
    NUMBER('q', long long) NUMBER('Q', unsigned long long)
    default: throw jsi::JSError(runtime, "unsupported native bridge argument encoding");
  }
#undef NUMBER
}
jsi::Value result(jsi::Runtime& runtime, NSInvocation* invocation) {
  const char* type = invocation.methodSignature.methodReturnType;
  if (*type == 'v') return jsi::Value::undefined();
  if (*type == '@') {
    __unsafe_unretained id value;
    [invocation getReturnValue:&value];
    return javascript(runtime, value);
  }
  if (*type == 'B' || *type == 'c') {
    BOOL value; [invocation getReturnValue:&value]; return jsi::Value(value != NO);
  }
#define NUMBER(encoding, Type) case encoding: { Type number; [invocation getReturnValue:&number]; \
    return jsi::Value(static_cast<double>(number)); }
  switch (*type) {
    NUMBER('d', double) NUMBER('f', float) NUMBER('i', int) NUMBER('I', unsigned)
    NUMBER('s', short) NUMBER('S', unsigned short) NUMBER('l', long) NUMBER('L', unsigned long)
    NUMBER('q', long long) NUMBER('Q', unsigned long long)
    default: throw jsi::JSError(runtime, "unsupported native bridge return encoding");
  }
#undef NUMBER
}
void perform(jsi::Runtime& runtime, NSInvocation* invocation) {
  @try { [invocation invoke]; }
  @catch (NSException* exception) { throw jsi::JSError(runtime, (exception.reason ?: @"native bridge exception").UTF8String); }
}
void enqueue(std::shared_ptr<ObjectiveCModules> owner, dispatch_queue_t queue, NSInvocation* invocation,
    std::shared_ptr<Pending> call = nullptr) {
  if (queue == RCTJSThread) {
    perform(*owner->runtime, invocation);
    return;
  }
  auto weak = std::weak_ptr<ObjectiveCModules>(owner);
  auto dispatcher = std::weak_ptr<margelo::nitro::Dispatcher>(owner->dispatcher);
  auto active = owner->active;
  dispatch_async(queue, ^{
    if (!active->load()) return;
    @try { [invocation invoke]; }
    @catch (NSException* exception) {
      NSString* message = exception.reason ?: @"native bridge exception";
      if (call) ObjectiveCModules::settle(weak, dispatcher, call, nil, @"E_NATIVE_EXCEPTION", message);
      else if (auto target = dispatcher.lock()) target->runAsync([weak, message] {
        if (auto owner = weak.lock()) throw jsi::JSError(*owner->runtime, message.UTF8String);
      });
    }
  });
}
jsi::Value invoke(std::shared_ptr<ObjectiveCModules> owner, id module, dispatch_queue_t queue, const Method& method,
    jsi::Runtime& runtime, const jsi::Value* args, size_t count) {
  NSMethodSignature* signature = method.signature;
  const auto expected = signature.numberOfArguments - 2 - (method.promise ? 2 : 0);
  if (count != expected) throw jsi::JSError(runtime, std::string(method.name.UTF8String) + ": incorrect argument count");
  NSInvocation* invocation = [NSInvocation invocationWithMethodSignature:signature];
  invocation.target = module; invocation.selector = method.selector;
  [invocation retainArguments];
  auto weak = std::weak_ptr<ObjectiveCModules>(owner);
  auto dispatcher = std::weak_ptr<margelo::nitro::Dispatcher>(owner->dispatcher);
  std::shared_ptr<Callbacks> callbacks;
  if (std::find(method.callbacks.begin(), method.callbacks.end(), true) != method.callbacks.end()) {
    callbacks = std::make_shared<Callbacks>();
    callbacks->functions.resize(count);
  }
  for (size_t index = 0; index < count; ++index) {
    if (method.callbacks[index]) {
      if (!args[index].isObject() || !args[index].getObject(runtime).isFunction(runtime))
        throw jsi::JSError(runtime, std::string(method.name.UTF8String) + ": a callback argument is required");
      callbacks->functions[index] = std::make_unique<jsi::Function>(args[index].getObject(runtime).getFunction(runtime));
      RCTResponseSenderBlock callback = ^(NSArray* arguments) { ObjectiveCModules::callback(weak, dispatcher, callbacks, index, arguments); };
      [invocation setArgument:&callback atIndex:index + 2];
      continue;
    }
    if (method.strings[index] && !args[index].isString() && !args[index].isNull())
      throw jsi::JSError(runtime, std::string(method.name.UTF8String) + ": a string argument is required");
    argument(runtime, invocation, index + 2, args[index]);
  }
  if (callbacks) owner->callbacks.push_back(callbacks);
  if (!method.promise) {
    if (!method.sync) {
      enqueue(owner, queue, invocation);
      return jsi::Value::undefined();
    }
    perform(runtime, invocation);
    return result(runtime, invocation);
  }
  auto executor = jsi::Function::createFromHostFunction(runtime, jsi::PropNameID::forAscii(runtime, "nativePromise"), 2,
    [weak, queue, invocation](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t) {
      auto owner = weak.lock();
      if (!owner) throw jsi::JSError(runtime, "the native bridge has closed");
      auto call = std::make_shared<Pending>();
      call->resolve = std::make_unique<jsi::Function>(args[0].getObject(runtime).getFunction(runtime));
      call->reject = std::make_unique<jsi::Function>(args[1].getObject(runtime).getFunction(runtime));
      owner->pending.push_back(call);
      auto dispatcher = std::weak_ptr<margelo::nitro::Dispatcher>(owner->dispatcher);
      RCTPromiseResolveBlock resolve = ^(id result) { ObjectiveCModules::settle(weak, dispatcher, call, result, nil, nil); };
      RCTPromiseRejectBlock reject = ^(NSString* code, NSString* message, NSError* error) {
        ObjectiveCModules::settle(weak, dispatcher, call, nil, code ?: error.domain, message ?: error.localizedDescription);
      };
      auto total = invocation.methodSignature.numberOfArguments;
      [invocation setArgument:&resolve atIndex:total - 2];
      [invocation setArgument:&reject atIndex:total - 1];
      [invocation retainArguments]; enqueue(owner, queue, invocation, call);
      return jsi::Value::undefined();
    });
  return runtime.global().getPropertyAsFunction(runtime, "Promise").callAsConstructor(runtime, executor);
}
jsi::Value ObjectiveCModules::get(jsi::Runtime& runtime, const std::string& name) {
  auto found = classes.find(name);
  if (found == classes.end()) return jsi::Value::undefined();
  id module = [found->second new];
  if ([module respondsToSelector:@selector(bridge)]) [module setValue:bridge forKey:@"bridge"];
  dispatch_queue_t queue = [module respondsToSelector:@selector(methodQueue)] ? [module methodQueue] : nil;
  if (!queue) {
    if (!defaultQueue) defaultQueue = dispatch_queue_create("dev.one.native-modules", DISPATCH_QUEUE_SERIAL);
    queue = defaultQueue;
    if ([module respondsToSelector:@selector(methodQueue)]) {
      @try { [module setValue:queue forKey:@"methodQueue"]; }
      @catch (NSException*) { }
    }
  }
  if ([module respondsToSelector:@selector(setCallableJSModules:)]) [module setCallableJSModules:callable];
  jsi::Object object(runtime);
  auto weak = weak_from_this();
  for (auto& method : exportedMethods(found->second)) {
    auto function = jsi::Function::createFromHostFunction(runtime, jsi::PropNameID::forUtf8(runtime, method.name.UTF8String), 0,
      [weak, module, queue, method](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
        auto owner = weak.lock();
        if (!owner) throw jsi::JSError(runtime, "the native bridge has closed");
        return invoke(owner, module, queue, method, runtime, args, count);
      });
    object.setProperty(runtime, method.name.UTF8String, function);
  }
  if ([module respondsToSelector:@selector(constantsToExport)] && !object.hasProperty(runtime, "getConstants")) {
    NSDictionary* constants = [module constantsToExport];
    object.setProperty(runtime, "getConstants", jsi::Function::createFromHostFunction(runtime,
      jsi::PropNameID::forAscii(runtime, "getConstants"), 0,
      [constants](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value*, size_t) {
        return javascript(runtime, constants);
      }));
  }
  modules.emplace(name, Module{module, queue});
  return jsi::Value(std::move(object));
}
}

extern "C" void RCTRegisterModule(Class module) {
  auto& classes = registeredClasses();
  if (std::find(classes.begin(), classes.end(), module) == classes.end()) classes.push_back(module);
}
namespace peach {
void installObjectiveCModules(jsi::Runtime& runtime, std::shared_ptr<margelo::nitro::Dispatcher> dispatcher) {
  _RCTInitializeJSThreadConstantInternal();
  auto owner = std::make_shared<ObjectiveCModules>(runtime, dispatcher);
  owner->bridge.runtime = &runtime;
  owner->bridge.jsCallInvoker = nativeCallInvoker(runtime);
  auto weak = std::weak_ptr<ObjectiveCModules>(owner);
  auto weakDispatcher = std::weak_ptr<margelo::nitro::Dispatcher>(dispatcher);
  [owner->callable setBridgelessJSModuleMethodInvoker:^(NSString* module, NSString* method, NSArray* arguments, dispatch_block_t completion) {
    ObjectiveCModules::emit(weak, weakDispatcher, module, method, arguments, completion);
  }];
  setNativeModuleProvider(runtime, owner);
}
}
