#include "../../native/core/peach_core_controls.h"
#include "../../native/core/services/storage.h"
#import "PeachJSC.h"
#import "PeachDiagnostics.h"
#import "PeachProfiler.h"
#import "PeachRenderHighlights.h"
#if PEACH_NATIVE_MARKDOWN
#import "PeachMarkdown.h"
#include "../../native/layout/layout.h"
#endif
#if PEACH_NATIVE_DRAWING
#import "../apple/PeachDrawing.h"
#endif
#import "PeachMount.h"
#import "PeachNavigation.h"
#import "PeachTableList.h"
#include <array>
#include <malloc/malloc.h>
#include <os/log.h>
#include <memory>
#if PEACH_NATIVE_WEBGPU
#include "../gpu/webgpu_jsc.h"
#include "../world/image-jsc.h"
#endif
#import "PeachSafeArea.h"
#import "PeachGestures.h"
#include "PeachCommit.h"
#include "../native/JscOneScrollReports.h"
#include "../core/PeachCoreOp.h"
#include "../core/bridge-records.h"
#include "../peach_core_css.h"
#include "../native/jsi/JscRuntime.h"
#include "../native/BridgeWatch.h"
#include "../native/Unsettled.h"
#include "../core/core.h"
#include "../text/text_record.h"
#include "../../native/core/containers/container_record.h"
#include "../value/jsc.h"
#include "../value/values.h"
#include "../world/jsc.h"
void PeachInstallWorldLibraries(JSContextRef);
#import "PeachWorldAudio.h"
#include "../paint/record.h"
#import "PeachDevSocket.h"
#import "PeachText.h"
#include "../closure/inline-text.h"
#import "PeachImage.h"
#import "PeachTextInput.h"
#import "PeachKeyboard.h"
#import "PeachGPU.h"
#import "PeachLaunchScreen.h"
#import "PeachSimulatorTestSession.h"
#import "PeachSystemBars.h"
#import "PeachMenu.h"
#import "PeachPlatform.h"
#import "PeachAlert.h"
#if ONE_GROUP_LANGUAGEMODEL
#import "../apple/PeachLanguageModel.h"
#endif
#import "../apple/PeachPasskeys.h"
#if ONE_GROUP_WEB
#import "PeachWebView.h"
#endif
#import "PeachSwiftUI.h"
#import <OneNativeSourceEventsBridge.h>
#include "../peach_core_accessibility.h"
#import "PeachScroll.h"
#include "../native/PeachNitro.h"
#include "../native/PeachModuleRegistry.h"
#if PEACH_NATIVE_SQLITE
#include <OPSqlite.hpp>
#endif
#include "OneNativeSyncBridge.h"
#include "OneNativeSyncHost.h"
#include "../native/PeachHybridView.h"
#include "../native/PeachAssets.h"
#include <NitroModules/JSIConverter.hpp>
#include <NitroModules/Dispatcher.hpp>
#import <JavaScriptCore/JavaScript.h>
#import <QuartzCore/QuartzCore.h>
#include <TargetConditionals.h>
#include <unordered_set>

#include "../peach_core_closure.h"
#include "../peach_core_gesture.h"
#include "../../native/core/peach_core_text.h"
#include "../native/JscFontTypography.h"
#include "peach_core_closure_fields.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <unordered_map>
#include "../native/JscApiLock.h"
#include "../native/JscCoreCalls.h"
#include <map>
#include <optional>
#include <mutex>
#include <string>
#include <string_view>
#include <span>
#include <vector>

#include "../native/BunContext.h"
#include "../native/PeachDispatcher.h"
#import "OneV3Updates.h"
#if !PEACH_PLAIN_IOS
#include "PeachNativeModules.h"
#endif

namespace {
struct JavaScriptScope {
  unsigned& depth;
  explicit JavaScriptScope(unsigned& depth) : depth(depth) { ++depth; }
  ~JavaScriptScope() { --depth; }
};

std::string string(JSContextRef context, JSValueRef value) {
  JSStringRef text = JSValueToStringCopy(context, value, nullptr);
  if (!text) return {};
  std::string result(JSStringGetMaximumUTF8CStringSize(text), '\0');
  const auto length = JSStringGetUTF8CString(text, result.data(), result.size());
  JSStringRelease(text);
  result.resize(length ? length - 1 : 0);
  peach::bridge_watch::count("__peachCall.toUtf8", result.size());
  return result;
}
JSValueRef text(JSContextRef context, const char* value) {
  if (peach::bridge_watch::listening()) peach::bridge_watch::count("__peachCall.fromUtf8", std::strlen(value));
  JSStringRef text = JSStringCreateWithUTF8CString(value);
  JSValueRef result = JSValueMakeString(context, text);
  JSStringRelease(text);
  return result;
}
JSValueRef nativeValue(JSContextRef context, id value) {
  if (!value || value == NSNull.null) return JSValueMakeNull(context);
  if ([value isKindOfClass:NSString.class]) return text(context, [value UTF8String]);
  if ([value isKindOfClass:NSData.class]) {
    // javascript owns a writable copy independent of the session's frame.
    NSMutableData* bytes = [value mutableCopy];
    return JSObjectMakeArrayBufferWithBytesNoCopy(context, bytes.mutableBytes, bytes.length,
      [](void*, void* owner) { CFRelease(owner); }, (__bridge_retained void*)bytes, nullptr);
  }
  if ([value isKindOfClass:NSNumber.class])
    return CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()
      ? JSValueMakeBoolean(context, [value boolValue]) : JSValueMakeNumber(context, [value doubleValue]);
  const bool array = [value isKindOfClass:NSArray.class];
  JSObjectRef object = array ? JSObjectMakeArray(context, 0, nullptr, nullptr) : JSObjectMake(context, nullptr, nullptr);
  JSValueProtect(context, object);
  if (array) {
    uint32_t index = 0;
    for (id item in value) JSObjectSetPropertyAtIndex(context, object, index++, nativeValue(context, item), nullptr);
  } else {
    for (NSString* key in value) {
      JSStringRef name = JSStringCreateWithUTF8CString(key.UTF8String);
      JSObjectSetProperty(context, object, name, nativeValue(context, value[key]), kJSPropertyAttributeNone, nullptr);
      JSStringRelease(name);
    }
  }
  JSValueUnprotect(context, object);
  return object;
}
id parseJSON(const void* source, size_t length) {
  NSData* bytes = [NSData dataWithBytes:source length:length];
  return [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
}
NSDictionary* record(const void* source, size_t length) {
  id parsed = parseJSON(source, length);
  return [parsed isKindOfClass:NSDictionary.class] ? parsed : nil;
}
NSDictionary* record(JSContextRef context, JSValueRef value) {
  const auto source = string(context, value);
  return record(source.data(), source.size());
}
NSData* recordBytes(JSContextRef context, JSValueRef value, JSValueRef* exception) {
  const auto array = JSValueToObject(context, value, exception);
  const size_t length = JSObjectGetTypedArrayByteLength(context, array, exception);
  const size_t offset = JSObjectGetTypedArrayByteOffset(context, array, exception);
  const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, exception));
  return bytes ? [NSData dataWithBytes:bytes + offset length:length] : nil;
}
enum class FrameDelivery { plain, events, resize };
enum class TableReport { scroll, window };
struct TableRowEdit {
  size_t start{}, removed{};
  std::vector<uint32_t> inserted;
};

std::vector<TableRowEdit> tableRowEdits(const std::vector<uint32_t>& before,
                                       const std::vector<uint32_t>& after) {
  std::vector<TableRowEdit> edits;
  size_t from = 0, to = 0;
  while (from < before.size() || to < after.size()) {
    if (from < before.size() && to < after.size() && before[from] == after[to]) {
      ++from;
      ++to;
      continue;
    }
    auto& edit = edits.emplace_back();
    edit.start = to;
    while (from < before.size() || to < after.size()) {
      if (from < before.size() && to < after.size() && before[from] == after[to]) break;
      if (to == after.size() || (from < before.size() && before[from] < after[to])) {
        ++edit.removed;
        ++from;
      } else {
        edit.inserted.push_back(after[to++]);
      }
    }
  }
  return edits;
}

struct TableWindowDelivery {
  PeachTableWindowReport report;
  std::optional<std::vector<TableRowEdit>> urgent;
  std::vector<TableRowEdit> next;
};

struct Measurement {
  peach_node node;
  JSObjectRef callback;
};
}

@interface PeachJSC ()
- (BOOL)prepare:(peach_device)device publishDevice:(BOOL)publish;
- (void)publishDevice:(peach_device)device;
- (void)report:(NSString*)message;
- (void)report:(NSString*)message status:(peach_status)status;
- (JSValueRef)call:(JSContextRef)context count:(size_t)count args:(const JSValueRef*)args exception:(JSValueRef*)exception;
- (JSValueRef)callCore:(JSContextRef)context count:(size_t)count args:(const JSValueRef*)args exception:(JSValueRef*)exception;
- (void)configureContainer:(peach_node)target kind:(NSString*)kind record:(NSData*)record context:(JSContextRef)context;
- (BOOL)invoke:(const char*)name count:(size_t)count args:(const JSValueRef*)args;
- (BOOL)callNativeCallback:(JSObjectRef)callback count:(size_t)count args:(const JSValueRef*)args
              frameDelivery:(FrameDelivery)delivery;
- (void)wakeIfNeeded;
- (void)runEmbeddedTasks;
- (JSObjectRef)gpuAPI;
- (void (^)(void (^)(void)))gpuTaskPoster;
- (NSDictionary*)deviceMetrics;
- (void)contentSizeChanged;
- (void)appStateChanged:(NSNotification*)notification;
@end


static UIView* commandFirstResponder(UIView* view) {
  if (view.isFirstResponder) return view;
  for (UIView* child in view.subviews)
    if (UIView* responder = commandFirstResponder(child)) return responder;
  return nil;
}

static BOOL commandRole(NSString* role, BOOL perform, UIWindow* window) {
  UIApplication* app = UIApplication.sharedApplication;
  if ([role isEqualToString:@"close"]) {
    UISceneSession* session = window.windowScene.session;
    if (!session || !app.supportsMultipleScenes) return NO;
    if (perform) [app requestSceneSessionDestruction:session options:nil errorHandler:nil];
    return YES;
  }
  static NSDictionary<NSString*, NSString*>* actions = @{
    @"undo": @"undo:", @"redo": @"redo:", @"cut": @"cut:", @"copy": @"copy:",
    @"paste": @"paste:", @"pasteAndMatchStyle": @"pasteAndMatchStyle:",
    @"delete": @"delete:", @"selectAll": @"selectAll:",
  };
  NSString* actionName = actions[role];
  if (!actionName || !window) return NO;
  SEL action = NSSelectorFromString(actionName);
  UIResponder* responder = commandFirstResponder(window) ?: window;
  id target = [responder targetForAction:action withSender:nil];
  return target && (!perform || [app sendAction:action to:target from:nil forEvent:nil]);
}

struct DiagnosticReactPass {
  uint32_t id;
  double start;
  uint32_t batch = 0;
};


// javascript console lines reach the unified log that Console.app and `log` read, under the app's subsystem
static void PeachConsoleLog(os_log_type_t type, const char* message) {
  static const os_log_t log = os_log_create(NSBundle.mainBundle.bundleIdentifier.UTF8String ?: "One", "console");
  os_log_with_type(log, type, "%{public}s", message);
}

@implementation PeachJSC {
  peach::jsc::NodeEventListeners _nodeEvents;
  peach::jsc::FrameEventCallbacks _frameEvents;
  peach::jsc::ObserverDelivery _observerDelivery;
  peach::jsc::OneScrollReports _scrollReports;
  struct TableReportBinding {
    JSObjectRef callback;
    uint64_t generation;
    std::optional<uint32_t> revision;
    std::vector<uint32_t> rows;
  };
  std::array<std::unordered_map<peach_node, TableReportBinding>, 2> _tableReports;
  uint64_t _tableWindowGeneration;
  std::unordered_map<peach_node, UIEdgeInsets> _pendingScrollInsets;
  peach_rect _titlebarArea;
  UIUserInterfaceStyle _pageStyle;
  NSDictionary* _commands;
  PeachPasskeys* _passkeys;
  JSGlobalContextRef _context;
  bool _nativeFocusing;
  JSObjectRef _gpuAPI;
  JSObjectRef _createWorld;
  JSObjectRef _startWorldRenderer;
  JSObjectRef _function;
  // the core called back into app code since the host last ticked
  BOOL _appCalled;
  JSObjectRef _viewTransitionDone;
  uint64_t _viewTransitionGeneration;
  JSObjectRef _commitFunction;
  JSObjectRef _commitBufferGuard;
  JSObjectRef _diagnosticCommitFunction;
  JSObjectRef _journalReactFunction;
  std::vector<DiagnosticReactPass> _journalPasses;
  bool _embedded;
  peach::host::Loop* _loop;
  // display times handed to javascript move onto Bun's performance.now timeline
  double _timeOriginMs;
  unsigned _jsDepth;
  bool _developmentSource;
  peach_core* _core;
  peach_surface _surface;
  PeachKeyboard* _keyboard;
  bool _overlaysKeyboard;
#if !PEACH_PLAIN_IOS
  PeachTextInput* _inputs;
#endif
#if PEACH_NATIVE_MARKDOWN
  PeachMarkdown* _markdown;
#endif
  uint32_t _nextMeasurement;
  BOOL _frameRequested;
  uint64_t _commitRevision;
  double _scale;
  double _cornerRadii[4];
  double _diagnosticCommitStarted;
  PeachCommitObservation _diagnosticCommitObservation;
  NSMutableDictionary<NSNumber*, PeachDevSocket*>* _sockets;
  std::map<uint32_t, Measurement> _measurements;
  uint32_t _nextSocket;
  NSMutableDictionary<NSNumber*, void (^)(NSData*)>* _blobReads;
  uint32_t _nextBlobRead;
  std::shared_ptr<peach::MainDispatcher> _dispatcher;
  std::unique_ptr<facebook::jsi::Runtime> _nitro;
#if PEACH_NATIVE_SQLITE
  std::shared_ptr<std::atomic<bool>> _sqliteGeneration;
#endif
  std::map<peach_node, peach::HybridView> _hybridViews;
  PeachPresentation* _presentation;
  peach_host_services _platformServices;
}

- (peach_core*)core { return _core; }
- (peach_surface)surface { return _surface; }

- (BOOL)prepareCoreWithDevice:(peach_device)device {
  if (_core) return YES;
  _scale = device.scale;
  _images = [[PeachImage alloc] initWithScale:device.scale];
  [_images fillServices:&_platformServices];
  _blobReads = [NSMutableDictionary dictionary];
  __weak PeachJSC* weakSelf = self;
  PeachSetImageBlobReader(^(NSString* url, void (^done)(NSData*)) {
    // the core asks for images while javascript is committing
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachJSC* owner = weakSelf;
      if (!owner || !owner->_context) { done(nil); return; }
      NSNumber* read = @(++owner->_nextBlobRead);
      owner->_blobReads[read] = done;
      JSValueRef arguments[] = {JSValueMakeNumber(owner->_context, read.unsignedIntValue), text(owner->_context, url.UTF8String)};
      // it answers through resourceData, with no bytes when the blob is gone
      [owner invoke:"peachLoadBlob" count:2 args:arguments];
    });
  });
  peach_host_services services{};
  services.user = (__bridge void*)self;
  services.now_ms = [](void*) { return CACurrentMediaTime() * 1000; };
  services.load_resource = [](void* user, peach_resource resource, const char* url, size_t length) {
    PeachJSC* owner = (__bridge PeachJSC*)user;
    owner->_platformServices.load_resource(owner->_platformServices.user, resource, url, length);
  };
  services.request_frame = [](void* user, peach_surface) {
    PeachJSC* owner = (__bridge PeachJSC*)user;
    if (owner.onWake) owner.onWake();
  };
  if (peach_core_create(&services, &_core) != PEACH_OK) return NO;
  peach::core_calls::attach(_core, {
    (__bridge void*)self,
    [](void* user, const peach::core_calls::Value& function, std::span<const peach::core_calls::Value> args,
        peach::core_calls::Value& result) {
      PeachJSC* owner = (__bridge PeachJSC*)user;
      owner->_appCalled = YES;
      const JavaScriptScope scope(owner->_jsDepth);
      peach::JscApiLock lock(owner->_context);
      JSValueRef exception = nullptr;
      const bool ran = peach::jsc::invokeHeld(owner->_context, function, args, result, &exception);
      if (exception) [owner reportException:exception];
      return ran;
    },
    [](void*, std::string_view selection) {
      UIPasteboard.generalPasteboard.string = [[NSString alloc] initWithBytes:selection.data()
          length:selection.size() encoding:NSUTF8StringEncoding];
    },
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    [](void* user) {
      PeachJSC* owner = (__bridge PeachJSC*)user;
      if (owner.onFocusMoved) owner.onFocusMoved();
    },
    [](void*, peach_event* events, size_t count) {
      if (PeachDiagnosticsEnabled)
        for (size_t index = 0; index < count; ++index)
          if (events[index].type == PEACH_EVENT_PRESS) PeachDiagnosticEvent(PeachDiagnosticKind::Input, 1);
      return count;
    },
  });
  peach_css_set_reduced_motion(_core, UIAccessibilityIsReduceMotionEnabled());
  peach_css_set_dom_capabilities(_core, PEACH_DOM_OPENS_LINKS | PEACH_DOM_NATIVE_CHECKBOX |
                                       PEACH_DOM_UIKIT_SWITCH | PEACH_DOM_UIKIT_BUTTON);
  peach_core_impl::painterUseCoreText(_core);
  _images.core = _core;
  _text = [[PeachText alloc] initWithCore:_core];
  [self.mount bindCore:_core];
  _images.onDecoded = ^(peach_node node, NSString* url, CGSize pixels) {
    PeachJSC* owner = weakSelf;
    if (!owner || !owner->_context) return;
    JSContextRef context = owner->_context;
    JSValueRef args[] = {text(context, std::to_string(node).c_str()), text(context, url.UTF8String),
      JSValueMakeNumber(context, pixels.width), JSValueMakeNumber(context, pixels.height)};
    [owner invoke:"peachNativeImageDecoded" count:4 args:args];
  };
  // uikit sets insets during the mount visit; javascript hears them on the next main turn.
  self.mount.onScrollInsetsChanged = ^(peach_node node, UIEdgeInsets inset) {
    PeachJSC* owner = weakSelf;
    if (!owner || !owner->_context) return;
    const bool scheduled = !owner->_pendingScrollInsets.empty();
    owner->_pendingScrollInsets[node] = inset;
    if (!scheduled)
      dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf deliverScrollInsets]; });
  };
  self.mount.onScrollReportRemoved = ^(peach_node node) {
    PeachJSC* owner = weakSelf;
    if (owner && owner->_context) owner->_scrollReports.unbind(owner->_context, node);
  };
  _keyboard = [PeachKeyboard new];
  self.mount.keyboard = _keyboard;
#if !PEACH_PLAIN_IOS
  _inputs = [[PeachTextInput alloc] initWithKeyboard:_keyboard];
  _inputs.core = _core;
  _inputs.text = _text;
  _inputs.onNativeFocus = ^(peach_node node, BOOL focused) {
    PeachJSC* owner = weakSelf;
    if (!owner || !owner->_core) return;
    if (focused) [owner focus:node origin:PEACH_FOCUS_ORIGIN_NATIVE];
    else if (peach_focus_current(owner->_core, owner->_surface, nullptr) == node)
      [owner focus:0 origin:PEACH_FOCUS_ORIGIN_NATIVE];
  };
  peach_focus_set_native_handler(_core, [](void* user, peach_node node, uint32_t focused) {
    PeachJSC* owner = (__bridge PeachJSC*)user;
    owner->_nativeFocusing = true;
    [owner->_inputs command:node name:focused ? @"focus" : @"blur" args:@[]];
    owner->_nativeFocusing = false;
  }, (__bridge void*)self);
  self.mount.inputs = _inputs;
#endif
  peach_leaf_measurer leaves{};
  leaves.user = (__bridge void*)self;
  leaves.measures_dom_text = true;
#if !PEACH_PLAIN_IOS
  leaves.measure_text_input = [](void* user, peach_node node, double width,
      peach_measure_mode widthMode, double* outHeight) -> uint32_t {
    PeachJSC* owner = (__bridge PeachJSC*)user;
    return [owner->_inputs measureMultiline:node
      width:widthMode == PEACH_MEASURE_UNDEFINED ? CGFLOAT_MAX : width height:outHeight];
  };
#endif
  leaves.measure = [](void* user, peach_node node, double width, peach_measure_mode widthMode,
      double height, peach_measure_mode heightMode, double* outWidth, double* outHeight) {
    PeachJSC* owner = (__bridge PeachJSC*)user;
    const CGSize size = [owner.mount measure:node width:width mode:widthMode height:height mode:heightMode];
    *outWidth = size.width; *outHeight = size.height;
    return PEACH_OK;
  };
  if (peach_core_set_leaf_measurer(_core, &leaves) != PEACH_OK) return NO;
  return _text != nil;
}

- (BOOL)start:(NSString*)source device:(peach_device)device {
  NSAssert(NSThread.isMainThread, @"javascript must run on main");
  if (![self startCompiledWithDevice:device]) return NO;
  _developmentSource = true;
  return [self evaluate:source sourceURL:@"peach://app.js"];
}

- (BOOL)startUpdate:(NSString*)source device:(peach_device)device {
  if (![self createContextWithDevice:device] || ![self loadSourcePrelude]) return NO;
  if (![self evaluate:source sourceURL:@"peach://update/app.js"]) return NO;
  peach::host::loopRuntimeTurn(_loop);
  return YES;
}

- (BOOL)prewarmContextWithDevice:(peach_device)device {
  return [self createContextWithDevice:device publishDevice:NO];
}

- (BOOL)createContextWithDevice:(peach_device)device {
  return [self createContextWithDevice:device publishDevice:YES];
}

- (BOOL)createContextWithDevice:(peach_device)device publishDevice:(BOOL)publish {
  NSAssert(NSThread.isMainThread, @"javascript must run on main");
  // bun's jsc defaults its structure heap to 4 GiB, which exhausts iOS virtual address space
  // without extended-virtual-addressing; cap to 256 MiB unless overridden.
  setenv("BUN_JSC_structureHeapSizeInKB", "262144", 0);
  // the controller sweeps the heap itself once the app goes quiet; bun's 1 s heap-check timer
  // would only wake an idle app.
  setenv("BUN_GC_TIMER_DISABLE", "1", 0);
  // a simulator build carries the CA its build machine's local https stack uses
  NSString* extraCA = [NSBundle.mainBundle pathForResource:@"OneExtraCACerts" ofType:@"pem"];
  if (extraCA) setenv("NODE_EXTRA_CA_CERTS", extraCA.fileSystemRepresentation, 0);
  static const char* const arguments[] = {"peach-react-host", nullptr};
  _context = peach::createBunContext(1, arguments);
  if (!_context) { [self report:@"Bun could not load the compiled program"]; return NO; }
  JSGlobalContextRetain(_context);
  // the engine is linked without webassembly, and libraries look for the global before they use it
  JSStringRef wasm = JSStringCreateWithUTF8CString("WebAssembly");
  JSObjectDeleteProperty(_context, JSContextGetGlobalObject(_context), wasm, nullptr);
  JSStringRelease(wasm);
  _embedded = true;
  // the loop installs requestAnimationFrame and Bun's wake before the app's entry runs
  _loop = peach::host::loopCreate(_context, _loopHost);
  _timeOriginMs = peach::host::loopTimeOriginMs(_loop);
  if (![self prepare:device publishDevice:publish]) return NO;
#if TARGET_OS_SIMULATOR
  NSString* script = PeachSimulatorTestValue(@"ONE_SIMULATOR_TEST_SCRIPT");
  if (script) return [self evaluate:script sourceURL:@"peach://test.js"];
#endif
  return YES;
}

- (BOOL)startCompiledWithDevice:(peach_device)device {
  if (_context) {
    _scale = device.scale;
    [self publishDevice:device];
    if (_surface)
      if (const auto status = peach_surface_set_device(_core, _surface, &device); status != PEACH_OK)
        [self report:@"the core could not update the app window" status:status];
  } else if (![self createContextWithDevice:device]) {
    return NO;
  }
  JSValueRef exception = nullptr;
  const int status = peach::host::loopRunEntry(_loop, &exception);
  if (status != 0) {
    if (exception) [self reportException:exception];
    else [self report:@"Bun could not run the compiled entry"];
    return NO;
  }
  peach::host::loopRuntimeTurn(_loop);
  return YES;
}

- (void)nativeSourceEvent:(NSNotification*)notification {
  NSString* channel = notification.userInfo[@"channel"];
  NSString* json = notification.userInfo[@"arguments"];
  id args = [NSJSONSerialization JSONObjectWithData:[json dataUsingEncoding:NSUTF8StringEncoding]
    options:0 error:nil];
  if (![args isKindOfClass:NSArray.class]) return;
  JSValueRef values[] = {text(_context, "RCTDeviceEventEmitter"), text(_context, "emit"),
    nativeValue(_context, @[channel, args])};
  [self invoke:"__peachCallJSModule" count:3 args:values];
}

- (BOOL)prepare:(peach_device)device publishDevice:(BOOL)publish {
  NSAssert(NSThread.isMainThread, @"javascript must run on main");
  _scale = device.scale;
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(contentSizeChanged)
    name:UIContentSizeCategoryDidChangeNotification object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(contentSizeChanged)
    name:UIAccessibilityReduceMotionStatusDidChangeNotification object:nil];
  for (NSString* name in @[UIApplicationDidBecomeActiveNotification, UIApplicationDidEnterBackgroundNotification,
      UIApplicationWillResignActiveNotification, UIApplicationWillEnterForegroundNotification])
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(appStateChanged:) name:name object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(memoryWarning)
    name:UIApplicationDidReceiveMemoryWarningNotification object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(urlReceived:)
    name:PeachURLReceivedNotification object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(nativeSourceEvent:)
    name:@"OneNativeSourceEvent" object:nil];
  __weak PeachJSC* weakSelf = self;
  _dispatcher = std::make_shared<peach::MainDispatcher>([weakSelf](const char* message) {
    [weakSelf report:[NSString stringWithUTF8String:message]];
  }, [weakSelf](bool completedAsync) {
    PeachJSC* owner = weakSelf;
    if (completedAsync && owner) [owner runEmbeddedTasks];
    [owner wakeIfNeeded];
  });
  self.mount.onPopoverDismissRequest = ^BOOL(peach_node node, NSInteger revision) {
    PeachJSC* owner = weakSelf;
    if (!owner || !owner->_context) return NO;
    JSContextRef context = owner->_context;
    peach::JscApiLock lock(context);
    JSValueRef payloadValue = nativeValue(context, @{@"revision": @(revision)});
    JSValueProtect(context, payloadValue);
    JSValueRef values[] = {
      JSValueMakeNumber(context, uint32_t(node)), JSValueMakeNumber(context, uint32_t(node >> 32)),
      text(context, "shouldDismiss"), payloadValue,
    };
    const BOOL handled = [owner invoke:"peachContainerEvent" count:4 args:values];
    JSValueUnprotect(context, payloadValue);
    return handled;
  };
  try {
    _nitro = peach::createNitroRuntime(_context, _dispatcher);
#if !PEACH_PLAIN_IOS
    peach::installObjectiveCModules(*_nitro, _dispatcher);
#endif
#if PEACH_NATIVE_SQLITE
    NSString* appGroup = [NSBundle.mainBundle objectForInfoDictionaryKey:@"OPSQLite_AppGroup"];
    NSURL* storage = appGroup
      ? [NSFileManager.defaultManager containerURLForSecurityApplicationGroupIdentifier:appGroup]
      : [NSFileManager.defaultManager URLsForDirectory:NSLibraryDirectory inDomains:NSUserDomainMask].firstObject;
    if (!storage) throw std::runtime_error("One.Database storage directory is unavailable");
    _sqliteGeneration = opsqlite::install(*_nitro, peach::nativeCallInvoker(*_nitro), storage.path.UTF8String, "");
#endif
    auto scheduleOnJS = peach::nativeRuntimeScheduler(*_nitro);
    installOneNativeSyncState(*_nitro, scheduleOnJS);
    installOneNativeAnimation(*_nitro, std::move(scheduleOnJS));
  }
  catch (const std::exception& error) {
    [self report:[NSString stringWithUTF8String:error.what()]];
    return NO;
  }
  if (![self prepareCoreWithDevice:device]) return NO;
  PeachPrepareGestures(self, _context);
  _keyboard.core = _core;
  peach::installKeyboard(*_nitro, _keyboard);
  peach::installSystemBars(*_nitro, _systemBars);
#if !PEACH_PLAIN_IOS
  _systemBars.event = ^(NSString* name, NSDictionary* payload) {
    PeachJSC* owner = weakSelf;
    if (!owner) return;
    JSValueRef args[] = {text(owner->_context, "RCTDeviceEventEmitter"), text(owner->_context, "emit"),
      nativeValue(owner->_context, @[name, payload])};
    [owner invoke:"__peachCallJSModule" count:3 args:args];
  };
#endif
  if (publish) [self publishDevice:device];
  if (self.headless) {
    JSStringRef key = JSStringCreateWithUTF8CString("peachHeadless");
    JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key,
      JSValueMakeBoolean(_context, true), kJSPropertyAttributeNone, nullptr);
    JSStringRelease(key);
  }
  {
    JSStringRef key = JSStringCreateWithUTF8CString("__oneConcurrentStoreUpdates");
    JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key,
      JSValueMakeBoolean(_context, true), kJSPropertyAttributeReadOnly, nullptr);
    JSStringRelease(key);
  }
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
                                const JSValueRef args[], JSValueRef* exception) -> JSValueRef {
    PeachJSC* owner = (__bridge PeachJSC*)JSObjectGetPrivate(function);
    if (!owner) { *exception = text(context, "the native host has closed"); return JSValueMakeUndefined(context); }
    const JavaScriptScope scope(owner->_jsDepth);
    return [owner call:context count:count args:args exception:exception];
  };
  JSClassRef klass = JSClassCreate(&definition);
  _function = JSObjectMake(_context, klass, (__bridge void*)self);
  JSClassRelease(klass);
  JSStringRef key = JSStringCreateWithUTF8CString("__peachCall");
  JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key, _function,
    kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
  peachInstallValues(_context, _core, PeachTextOutline);
  _createWorld = peach::world::jsc::install(_context, _core);
  PeachInstallWorldLibraries(_context);
  PeachInstallWorldAudio(_context);
  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
      const JSValueRef args[], JSValueRef* exception) -> JSValueRef {
    PeachJSC* owner = (__bridge PeachJSC*)JSObjectGetPrivate(function);
    double value;
    if (!owner || !owner.core || count != 5 ||
        !peach::world::jsc::integer(context, args[0], 9007199254740991.0, value) || value == 0)
      return peach::world::jsc::failure(context, exception, PEACH_E_INVALID);
    const auto node = static_cast<peach_node>(value);
    const auto world = peach::world::jsc::unwrap(context, args[1]);
    __weak PeachJSC* weakOwner = owner;
    return [owner.mount worldRenderer:context node:node scale:owner->_scale world:world shader:args[2] schema:args[3]
        resources:args[4] exception:exception invoke:^(JSObjectRef callback) {
          PeachJSC* runtime = weakOwner;
          [runtime callNativeCallback:callback count:0 args:nullptr];
        }];
  };
  klass = JSClassCreate(&definition);
  _startWorldRenderer = JSObjectMake(_context, klass, (__bridge void*)self);
  JSClassRelease(klass);
  key = JSStringCreateWithUTF8CString("__peachStartWorldRenderer");
  JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key, _startWorldRenderer,
    kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
#if PEACH_NATIVE_WEBGPU
  key = JSStringCreateWithUTF8CString("__peachDecodeWorldImage");
  JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key,
    JSObjectMakeFunctionWithCallback(_context, key, peach::world::jsc::decodeImage),
    kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
#endif
  _commitBufferGuard = peachCommitBufferGuard(_context);
  if (!_commitBufferGuard) { [self report:@"Bun could not install the commit bridge"]; return NO; }
  JSValueProtect(_context, _commitBufferGuard);
  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
                                const JSValueRef args[], JSValueRef* exception) -> JSValueRef {
    PeachJSC* owner = (__bridge PeachJSC*)JSObjectGetPrivate(function);
    if (!owner) { *exception = text(context, "the native host has closed"); return JSValueMakeUndefined(context); }
    const JavaScriptScope scope(owner->_jsDepth);
    if (count && JSValueIsNumber(context, args[0]))
      return [owner callCore:context count:count args:args exception:exception];
    const peach::bridge_watch::Scope crossing("__peachCommit");
    JSValueRef result = peachApplyCommit(context, owner.core, owner.surface, count, args, exception,
      owner->_commitBufferGuard,
      ^(peach_node node, const uint8_t* payload, size_t length, size_t kindLength) {
        NSString* kind = [[NSString alloc] initWithBytes:payload length:kindLength encoding:NSUTF8StringEncoding];
        const std::span<const uint8_t> spec{payload + kindLength, length - kindLength};
        [owner configureContainer:node kind:kind record:[NSData dataWithBytes:spec.data() length:spec.size()]
          context:context];
      }, owner->_diagnosticCommitStarted ? &owner->_diagnosticCommitObservation : nullptr);
    if (!*exception) {
      ++owner->_commitRevision;
      if (!owner->_journalPasses.empty() && PeachDiagnosticsEnabled) {
        PeachMount* mount = owner.mount;
        if (!mount.diagnosticReactMountBatch) mount.diagnosticReactMountBatch = PeachDiagnosticNextMountBatch();
        owner->_journalPasses.back().batch = mount.diagnosticReactMountBatch;
      }
    }
    return result;
  };
  klass = JSClassCreate(&definition);
  _commitFunction = JSObjectMake(_context, klass, (__bridge void*)self);
  JSClassRelease(klass);
  key = JSStringCreateWithUTF8CString("__peachCommit");
  JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key, _commitFunction,
    kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef,
      size_t count, const JSValueRef args[], JSValueRef*) -> JSValueRef {
    PeachJSC* owner = (__bridge PeachJSC*)JSObjectGetPrivate(function);
    if (owner && count == 1 && (PeachWorkTrackingEnabled || PeachDiagnosticsEnabled || PeachDevStallEnabled || PeachProfilerActive)) {
      const bool begin = JSValueToBoolean(context, args[0]);
      if (begin) {
        owner->_diagnosticCommitObservation = {};
        if (PeachDevStallEnabled || PeachProfilerActive) PeachDevStallPushPhase(PeachStallPhase::ReactCommit);
        if (PeachWorkTrackingEnabled || PeachDiagnosticsEnabled) owner->_diagnosticCommitStarted = CACurrentMediaTime();
      } else {
        if (PeachDevStallEnabled || PeachProfilerActive) PeachDevStallPopPhase(PeachStallPhase::ReactCommit);
        if (PeachProfilerActive) PeachProfilerRecordReactCommit();
        if (owner->_diagnosticCommitStarted) {
          const double end = CACurrentMediaTime();
          const double duration = end - owner->_diagnosticCommitStarted;
          if (PeachDiagnosticsEnabled) PeachDiagnosticEvent(PeachDiagnosticKind::ReactCommit, uint32_t(duration * 1e6));
          if (PeachWorkTrackingEnabled) {
            const char* driver = "react commit";
            const auto phase = peach::host::loopAppPhase(owner->_loop);
            if (phase == peach::host::AppPhase::Runtime)
              driver = "runtime task";
            else if (phase == peach::host::AppPhase::FrameCallbacks)
              driver = "animation frame";
            PeachDiagnosticWork(PeachWorkKind::Commit, end, duration, driver,
              owner->_diagnosticCommitObservation.node, owner->_diagnosticCommitObservation.property);
          }
          owner->_diagnosticCommitStarted = 0;
        }
      }
    }
    return JSValueMakeUndefined(context);
  };
  klass = JSClassCreate(&definition);
  _diagnosticCommitFunction = JSObjectMake(_context, klass, (__bridge void*)self);
  JSClassRelease(klass);
  key = JSStringCreateWithUTF8CString("__oneInternalReactCommit");
  JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key, _diagnosticCommitFunction,
    kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
  if ([[NSBundle.mainBundle objectForInfoDictionaryKey:@"OneV3InternalDiagnostics"] isEqual:@YES]) {
    definition.callAsFunction = [](JSContextRef ctx, JSObjectRef function, JSObjectRef,
        size_t count, const JSValueRef args[], JSValueRef*) -> JSValueRef {
      using K = PeachDiagnosticKind;
      PeachJSC* owner = (__bridge PeachJSC*)JSObjectGetPrivate(function);
      if (!owner) return JSValueMakeBoolean(ctx, false);
      const double now = CACurrentMediaTime();
      if (count == 6) {
        if (!PeachDiagnosticsEnabled) return JSValueMakeBoolean(ctx, false);
        static uint32_t sequence = 0;
        sequence = sequence % 0xffffff + 1;
        owner->_journalPasses.push_back({sequence, now});
        const auto number = [&](int index, double scale) {
          const double value = JSValueToNumber(ctx, args[index], nullptr) * scale;
          return uint32_t(std::clamp(std::isfinite(value) ? value : 0.0, 0.0, double(0xffffff)));
        };
        PeachDiagnosticEvent(K::ReactPass, sequence);
        PeachDiagnosticEvent(K::ReactPassFlags, number(0, 1) | (number(1, 1) << 2) |
          (PeachDiagnosticsInteraction(now).scrolling ? 1 << 16 : 0));
        PeachDiagnosticReactFramePhase(now);
        PeachDiagnosticEvent(K::ReactRenderUs, number(2, 1000));
        PeachDiagnosticEvent(K::ReactRenderYields, number(3, 1));
        PeachDiagnosticEvent(K::ReactUpdateAgeUs, number(5, 1000));
        JSStringRef name = JSValueToStringCopy(ctx, args[4], nullptr);
        char bytes[64]{};
        const size_t size = JSStringGetUTF8CString(name, bytes, sizeof(bytes));
        JSStringRelease(name);
        for (size_t i = 0; i + 1 < size; i += 3) {
          uint32_t word = uint8_t(bytes[i]);
          if (i + 2 < size) word |= uint32_t(uint8_t(bytes[i + 1])) << 8;
          if (i + 3 < size) word |= uint32_t(uint8_t(bytes[i + 2])) << 16;
          PeachDiagnosticEvent(K::ReactComponentBytes, word);
        }
        return JSValueMakeBoolean(ctx, true);
      }
      if (!owner->_journalPasses.empty()) {
        const DiagnosticReactPass pass = owner->_journalPasses.back();
        if (count == 0) {
          PeachDiagnosticEvent(K::ReactMutationEnd, pass.id);
          PeachDiagnosticEvent(K::ReactMutationUs, uint32_t(std::min((now - pass.start) * 1e6, double(0xffffff))));
          PeachDiagnosticEvent(K::ReactMountBatch, pass.batch);
        } else if (count == 1) {
          owner->_journalPasses.pop_back();
          if (JSValueToBoolean(ctx, args[0]) && PeachDiagnosticsEnabled) {
            PeachDiagnosticEvent(K::ReactPassEnd, pass.id);
            PeachDiagnosticEvent(K::ReactPassUs, uint32_t(std::min((now - pass.start) * 1e6, double(0xffffff))));
            PeachDiagnosticReactFramePhase(now);
          }
        }
      }
      return JSValueMakeUndefined(ctx);
    };
    klass = JSClassCreate(&definition);
    _journalReactFunction = JSObjectMake(_context, klass, (__bridge void*)self);
    JSClassRelease(klass);
    key = JSStringCreateWithUTF8CString("__oneJournalReactPass");
    JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key, _journalReactFunction,
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
    JSStringRelease(key);
  }
  PeachProfilerAttachRuntime(_context, _core, _timeOriginMs);
  return YES;
}

- (BOOL)loadSourcePrelude {
  NSString* prelude = [NSString stringWithContentsOfFile:[NSBundle.mainBundle pathForResource:@"host" ofType:@"js"]
                                               encoding:NSUTF8StringEncoding error:nil];
  if (!prelude) { [self report:@"the host prelude is missing"]; return NO; }
  return [self evaluate:prelude sourceURL:@"peach://host.js"];
}

- (void)report:(NSString*)message {
  if (self.onError) self.onError(message);
  std::fprintf(stderr, "peach javascript: %s\n", message.UTF8String);
  PeachConsoleLog(OS_LOG_TYPE_ERROR, message.UTF8String);
}

- (void)report:(NSString*)message status:(peach_status)status {
  char error[256]{};
  peach_core_last_error(_core, error, sizeof error);
  [self report:[NSString stringWithFormat:@"%@: %s (%u)", message, error, status]];
}

// the window's error listeners hear it first, as in a browser; one that cancels it keeps it out of the log
- (void)reportException:(JSValueRef)exception {
  JSStringRef reporterKey = JSStringCreateWithUTF8CString("__oneReportError");
  JSObjectRef global = JSContextGetGlobalObject(_context);
  JSValueRef reporter = JSObjectGetProperty(_context, global, reporterKey, nullptr);
  JSStringRelease(reporterKey);
  if (reporter && JSValueIsObject(_context, reporter)) {
    JSObjectRef function = JSValueToObject(_context, reporter, nullptr);
    JSValueRef thrown = nullptr;
    if (function && JSObjectIsFunction(_context, function)) {
      JSValueRef handled = JSObjectCallAsFunction(_context, function, global, 1, &exception, &thrown);
      if (!thrown && handled && JSValueToBoolean(_context, handled)) return;
    }
  }
  [self logException:exception];
}

- (void)logException:(JSValueRef)exception {
  PeachDiagnosticEvent(PeachDiagnosticKind::JavaScriptError, 1);
  JSValueProtect(_context, exception);
  const auto description = string(_context, exception);
  std::string stack;
  if (JSValueIsObject(_context, exception)) {
    JSStringRef key = JSStringCreateWithUTF8CString("stack");
    JSValueRef value = JSObjectGetProperty(_context, JSValueToObject(_context, exception, nullptr), key, nullptr);
    JSStringRelease(key);
    if (value && JSValueIsString(_context, value)) stack = string(_context, value);
  }
  JSValueUnprotect(_context, exception);
  std::string message = description.empty() ? "JavaScript exception" : description;
  if (!stack.empty()) {
    if (stack == description || stack.starts_with(description + "\n")) message = stack;
    else message += "\n" + stack;
  }
  [self report:[NSString stringWithUTF8String:message.c_str()]];
}

- (BOOL)canConnectReactDevTools {
  if (!_context || !_developmentSource) return NO;
  JSStringRef key = JSStringCreateWithUTF8CString("__oneConnectReactDevTools");
  JSValueRef value = JSObjectGetProperty(_context, JSContextGetGlobalObject(_context), key, nullptr);
  JSStringRelease(key);
  return value && JSValueIsObject(_context, value) &&
    JSObjectIsFunction(_context, JSValueToObject(_context, value, nullptr));
}

- (void)connectReactDevTools {
  if (_context && _developmentSource) [self invoke:"__oneConnectReactDevTools" count:0 args:nullptr];
}

- (BOOL)evaluate:(NSString*)source sourceURL:(NSString*)sourceURL {
  NSAssert(NSThread.isMainThread, @"script evaluation must run on main");
  const PeachDiagnosticSpan span(PeachDiagnosticKind::JavaScriptTask, 0.05);
  JSStringRef script = JSStringCreateWithUTF8CString(source.UTF8String);
  JSStringRef url = JSStringCreateWithUTF8CString(sourceURL.UTF8String);
  JSValueRef exception = nullptr;
  JSEvaluateScript(_context, script, nullptr, url, 1, &exception);
  JSStringRelease(script);
  JSStringRelease(url);
  if (exception) {
    [self reportException:exception];
    return NO;
  }
  return YES;
}


- (JSObjectRef)drainHostEvents:(JSContextRef)context keyboard:(JSValueRef)keyboard
                    exception:(JSValueRef*)exception delivered:(size_t*)delivered
                       routes:(peach::jsc::AppleEventRoutes*)routes {
  const auto core = _core;
  return peach::jsc::drainHostEvents(
      context, keyboard, exception, _nodeEvents, _timeOriginMs,
      [core](peach_event* events, size_t capacity) {
        return peach_core_drain_events(core, events, capacity);
      }, [](const peach_event& event) {
        if (PeachDiagnosticsEnabled && event.type == PEACH_EVENT_PRESS)
          PeachDiagnosticEvent(PeachDiagnosticKind::Input, 1);
        return true;
      }, delivered, delivered ? &_observerDelivery : nullptr,
      [&](const peach_event& event, const auto& raw, bool& compact) {
        return _scrollReports.encode(context, event, raw, compact, routes != nullptr);
      }, routes);
}

- (JSValueRef)call:(JSContextRef)context count:(size_t)count args:(const JSValueRef*)args exception:(JSValueRef*)exception {
  peach::JscApiLock lock(context);
  NSAssert(NSThread.isMainThread, @"the core must run on main");
  if (!count) return JSValueMakeUndefined(context);
  const auto op = string(context, args[0]);
  const peach::bridge_watch::Scope crossing("__peachCall", op.data(), op.size());
  const auto number = [&](size_t at) { return at < count ? JSValueToNumber(context, args[at], exception) : 0; };
  const auto node = [&](size_t at) { return at < count ? JSValueToUInt64(context, args[at], exception) : 0; };
  if (op == "observeTableScrollReport" || op == "observeTableWindowReport") {
    const bool window = op == "observeTableWindowReport";
    auto& reports = _tableReports[size_t(window ? TableReport::window : TableReport::scroll)];
    const auto target = node(1);
    const auto callback = count == 3 && JSValueIsObject(context, args[2])
        ? JSValueToObject(context, args[2], exception) : nullptr;
    if (*exception) return JSValueMakeUndefined(context);
    if (count != 3 || !target || (callback ? !JSObjectIsFunction(context, callback) : !JSValueIsNull(context, args[2]))) {
      *exception = text(context, "table report requires a node and callback or null");
      return JSValueMakeUndefined(context);
    }
    const auto previous = reports.find(target);
    if (callback) JSValueProtect(context, callback);
    if (previous != reports.end()) {
      JSValueUnprotect(context, previous->second.callback);
      reports.erase(previous);
    }
    if (callback) reports.emplace(target, TableReportBinding{callback, window ? ++_tableWindowGeneration : 0, {}, {}});
    return JSValueMakeUndefined(context);
  }
  if (op == "nodeEventListener")
    return peach::jsc::updateNodeEventListener(context, _nodeEvents, count, args, exception);
  if (op == "drainHostEvents")
    return [self drainHostEvents:context keyboard:count == 2 ? args[1] : nullptr exception:exception delivered:nullptr routes:nullptr];
  if (op == "setFrameEventDispatch")
    return _frameEvents.update(context, count, args, exception, true);
  if (const uint32_t code = peach_op_code(op); peach::core_calls::answers(code))
    return peach::jsc::callCore(context, _core, _surface, code, op, count - 1, args + 1, exception);
#if ONE_GROUP_LANGUAGEMODEL
  if (op == "languageModelStatus") return text(context, PeachLanguageModelStatus().UTF8String);
  if (op == "languageModelGenerate" && count == 3 && JSValueIsString(context, args[1]) &&
      JSValueIsString(context, args[2])) {
    __weak PeachJSC* weakSelf = self;
    return PeachLanguageModelGenerate(context, args[1], args[2], ^{
      [weakSelf wakeIfNeeded];
    }, exception);
  }
#endif
  if (op == "passkeysAvailable") return JSValueMakeBoolean(context, true);
  if (op == "notificationsPushEnabled")
    return JSValueMakeBoolean(context,
        [[NSBundle.mainBundle objectForInfoDictionaryKey:@"OneNativeNotificationsPush"] boolValue]);
  if ((op == "passkeysCreate" || op == "passkeysGet") && count == 2 && JSValueIsString(context, args[1])) {
    if (!_passkeys) _passkeys = [[PeachPasskeys alloc] init];
    __weak PeachJSC* weakSelf = self;
    return [_passkeys request:context json:@(string(context, args[1]).c_str())
                  registerKey:op == "passkeysCreate" anchor:self.mount.window
                         wake:^{ [weakSelf wakeIfNeeded]; }
                    exception:exception];
  }
  peach_status status = PEACH_OK;
  JSValueRef result = JSValueMakeUndefined(context);
  if (PeachGestureCall(self, context, count, args, exception, &result)) return result;
  if (op == "commandsChanged") {
    _commands = record(context, args[2]);
    if (self.onCommandsChanged) self.onCommandsChanged(number(1) != 0);
  }
  else if (op == "commandRole") {
    result = JSValueMakeBoolean(context,
      commandRole(@(string(context, args[1]).c_str()), number(2) != 0, self.mount.window));
  }
  else if (op == "assetURL") {
    NSError* error = nil;
    NSURL* file = PeachAssetURL([NSString stringWithUTF8String:string(context, args[1]).c_str()],
      count > 2 ? [NSString stringWithUTF8String:string(context, args[2]).c_str()] : nil, &error);
    if (!file) { *exception = text(context, error.localizedDescription.UTF8String); return result; }
    return text(context, file.absoluteString.UTF8String);
  }
  else if (op == "fontRegistered") {
    const auto key = string(context, args[1]);
    NSString* name = [NSString stringWithUTF8String:key.c_str()];
    UIFont* face = [UIFont fontWithName:name size:12];
    peach_core_impl::painterCoreTextFontRegistered(_core, (__bridge CTFontRef)face, key.c_str());
    PeachClearBarFontCache();
    [NSNotificationCenter.defaultCenter postNotificationName:PeachFontFamilyLoaded object:name];
    if (self.onWake) self.onWake();
  }
  else if (op == "assetScale") return JSValueMakeNumber(context, _scale);
  else if (op == "resolveColor") {
    UIColor* color = PeachProcessedColor(record(context, args[1]));
    UITraitCollection* traits = [UITraitCollection traitCollectionWithTraitsFromCollections:@[
      self.mount.traitCollection,
      [UITraitCollection traitCollectionWithUserInterfaceStyle:number(2) ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight]]];
    color = [color resolvedColorWithTraitCollection:traits];
    CGFloat red, green, blue, alpha;
    if (![color getRed:&red green:&green blue:&blue alpha:&alpha]) {
      *exception = text(context, "UIKit color cannot resolve to RGB");
      return result;
    }
    return nativeValue(context, @[@(std::clamp(double(red), 0.0, 1.0)),
      @(std::clamp(double(green), 0.0, 1.0)), @(std::clamp(double(blue), 0.0, 1.0)),
      @(std::clamp(double(alpha), 0.0, 1.0))]);
  }
  else if (op == "uiMeasure") {
    NSDictionary* geometry = [self.mount geometryForNode:node(1)];
    return geometry ? nativeValue(context, geometry) : JSValueMakeNull(context);
  }
  else if (op == "routeRequests") return text(context, self.routeRequests.UTF8String);
  else if (op == "appleAppState") return text(context, PeachAppleAppState(nil).UTF8String);
  else if (op == "setAppleAppearance")
    PeachSetWindowAppearance(self.mount.window, @(string(context, args[1]).c_str()));
  else if (op == "holdLaunchScreen") OneLaunchScreenPreventAutoHide();
  else if (op == "hideLaunchScreen") OneLaunchScreenHide(number(1) != 0);
  else if (op == "presentAppleAlert") {
    if (count != 3 || !JSValueIsNumber(context, args[1]) || !JSValueIsString(context, args[2]))
      return JSValueMakeBoolean(context, false);
    const double request = number(1);
    if (!peach::apple_alert::validRequestId(request))
      return JSValueMakeBoolean(context, false);
    const auto options = peach::apple_alert::decode(std::string_view{string(context, args[2])});
    if (!options) return JSValueMakeBoolean(context, false);
    __weak PeachJSC* weakSelf = self;
    UIViewController* alert = PeachPresentAlert(self.mount.window, *options, ^(NSArray* response) {
      PeachJSC* owner = weakSelf;
      if (!owner) return;
      JSGlobalContextRef current = owner->_context;
      JSValueRef values[] = {JSValueMakeNumber(current, request), nativeValue(current, response)};
      [owner invoke:"peachAppleAlertResult" count:2 args:values];
    });
    return JSValueMakeBoolean(context, alert != nil);
  }
  else if (op == "initialAppleURL") {
    NSString* address = PeachLaunchURL().absoluteString;
    return address ? text(context, address.UTF8String) : JSValueMakeNull(context);
  }
  else if (op == "openAppleURL" || op == "openAppleSettings") {
    const double request = number(1);
    NSString* address = op == "openAppleSettings"
      ? UIApplicationOpenSettingsURLString
      : @(string(context, args[2]).c_str());
    NSURL* url = [NSURL URLWithString:address];
    if (!url.scheme.length) {
      JSValueRef values[] = {JSValueMakeNumber(context, request), JSValueMakeBoolean(context, false)};
      [self invoke:"peachAppleURLResult" count:2 args:values];
      return result;
    }
    __weak PeachJSC* weakSelf = self;
    auto retained = JSGlobalContextRetain(JSContextGetGlobalContext(context));
    PeachOpenExternalURL(url, ^(BOOL opened) {
      PeachJSC* owner = weakSelf;
      // a released host destroyed its runtime, so the context is gone with it
      if (!owner) return;
      if (owner->_context == retained) {
        JSValueRef values[] = {JSValueMakeNumber(retained, request), JSValueMakeBoolean(retained, opened)};
        [owner invoke:"peachAppleURLResult" count:2 args:values];
      }
      JSGlobalContextRelease(retained);
    });
  }
  else if (op == "measure") {
    JSObjectRef callback = JSValueToObject(context, args[2], exception);
    JSValueProtect(context, callback);
    _measurements.emplace(++_nextMeasurement, Measurement{node(1), callback});
    if (self.onWake) self.onWake();
  }
  else if (op == "portalFrames") return text(context, self.portalFrames.UTF8String);
  else if (op == "accessibilityEvent") {
    [self.mount accessibilityEvent:node(1) name:[NSString stringWithUTF8String:string(context, args[2]).c_str()]];
  }
  else if (op == "routeNavigate") {
    NSString* error = self.onNavigate(
      [NSString stringWithUTF8String:string(context, args[1]).c_str()],
      [NSString stringWithUTF8String:string(context, args[2]).c_str()]);
    if (error) *exception = text(context, error.UTF8String);
    return result;
  }
  else if (op == "presentShare" || op == "presentActionSheet") {
    if (!_presentation) _presentation = [[PeachPresentation alloc] initWithRoot:self.mount.rootView];
    NSMutableDictionary* options = [record(context, args[2]) mutableCopy];
    if (NSNumber* anchor = options[@"anchor"]) {
      UIView* source = [self.mount viewForNode:anchor.unsignedLongLongValue];
      if (!source) { *exception = text(context, "presentation anchor has no mounted core view"); return result; }
      options[@"anchorView"] = source;
    }
    const double request = number(1);
    __weak PeachJSC* weakSelf = self;
    void (^emit)(NSDictionary*) = ^(NSDictionary* result) {
      PeachJSC* owner = weakSelf;
      if (!owner) return;
      NSString* json = [[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:result options:0 error:nil] encoding:NSUTF8StringEncoding];
      JSValueRef values[] = {JSValueMakeNumber(context, request), text(context, json.UTF8String)};
      [owner invoke:"peachPresentationResult" count:2 args:values];
    };
    if (op == "presentShare") [_presentation share:options emit:emit];
    else [_presentation actionSheet:options emit:emit];
  }
  else if (op == "dismissActionSheet") {
    [_presentation dismissActionSheet];
  }
  else if (op == "activityIndicator") {
    [self.mount activityIndicator:node(1) props:record(context, args[2])];
  }
  else if (op == "getImageSize") {
    const double request = number(1);
    __weak PeachJSC* weakSelf = self;
    PeachGetImageSize(@(string(context, args[2]).c_str()), nil, ^(CGSize size) {
      PeachJSC* owner = weakSelf;
      if (!owner || owner->_context != context) return;
      peach::JscApiLock lock(context);
      JSValueRef values[] = {JSValueMakeNumber(context, request),
        JSValueMakeNumber(context, size.width), JSValueMakeNumber(context, size.height)};
      [owner invoke:"peachImageSizeResult" count:3 args:values];
    });
  }
#if PEACH_NATIVE_MARKDOWN
  else if (op == "markdown") {
    @autoreleasepool {
      JSObjectRef present = count == 11 && JSValueIsObject(context, args[10])
          ? JSValueToObject(context, args[10], exception) : nullptr;
      if (!present || !JSObjectIsFunction(context, present) || peach::core_calls::transaction(_core, _surface) ||
          _core->active->layoutBatch) {
        *exception = text(context, "markdown requires a presentation callback outside a transaction");
        return result;
      }
      const double edit = number(4), first = number(8), end = number(9);
      if (!(edit >= 0 && edit <= 2 && std::floor(edit) == edit &&
            first >= -1 && first <= UINT32_MAX && std::floor(first) == first &&
            end >= 0 && end <= UINT32_MAX && std::floor(end) == end)) {
        *exception = text(context, "invalid markdown edit or window");
        return result;
      }
      if (!_markdown) _markdown = [[PeachMarkdown alloc] initWithCore:_core];
      const auto mode = static_cast<PeachMarkdownEdit>(edit);
      const auto configuration = string(context, args[3]);
      const auto bytes = string(context, args[2]);
      const bool streaming = JSValueToBoolean(context, args[5]);
      const peach_node parent = node(1);
      const bool deferLayout = first < 0;
      // a layout owed from before spans more than this document
      const bool scopable = !_core->active->commitLayoutPending && !_core->active->leafLayoutPending;
      if (deferLayout) _core->active->layoutBatch.emplace();
      NSDictionary* update = nil;
      size_t sealedSource = 0;
      status = [_markdown update:parent surface:_surface bytes:bytes configuration:configuration
                              edit:mode
                         streaming:streaming
                              full:JSValueToBoolean(context, args[6])
                        taskToggle:JSValueToBoolean(context, args[7]) firstRow:int64_t(first) endRow:uint32_t(end)
                      sealedSource:&sealedSource result:&update];
      if (!status) {
        if (update) {
          JSValueRef response = nativeValue(context, update);
          JSObjectCallAsFunction(context, present, nullptr, 1, &response, exception);
        } else {
          result = JSValueMakeNumber(context, sealedSource);
        }
      }
      if (peach::core_calls::transaction(_core, _surface)) {
        peach::core_calls::Value none;
        peach::core_calls::call(_core, _surface, uint32_t(PeachCoreOp::abandon), {}, none);
      }
      if (deferLayout) {
        if (!status && !*exception && !streaming && mode == PeachMarkdownEdit::reset && peach_layout::hasOnlyNativeFrames())
          [_markdown prepareColdText:parent shaper:self.mount.text];
        const auto root = scopable && !status && mode != PeachMarkdownEdit::reset &&
                peach_layout::hasOnlyNativeFrames() &&
                !peach_core_impl::textHasAttachments(_core)
            ? [_markdown naturalHeightRoot:parent] : 0;
        peach_core_impl::finishLayoutBatch(_core);
        if (root) {
          peach_layout::setNaturalHeightRoot(peach_core_impl::slotOf(_core, root));
          peach_core_impl::settleLayout(_core);
          peach_layout::setNaturalHeightRoot(-1);
        }
      }
      if (*exception) return result;
    }
  }
  else if (op == "markdownTask") {
    NSDictionary* event;
    status = [_markdown toggleTask:node(1) block:uint32_t(number(2)) result:&event];
    if (!status) result = nativeValue(context, event);
  }
  else if (op == "markdownImageSource") {
    NSString* identifier = [self.mount imageZoomSource:node(1)];
    return identifier ? text(context, identifier.UTF8String) : JSValueMakeUndefined(context);
  }
  else if (op == "markdownRelease") {
    status = [_markdown releaseNode:node(1)];
  }
  else if (op == "markdownPrefetch" && count >= 2) {
    const auto bytes = string(context, args[1]);
    const bool streaming = count >= 3 && JSValueToBoolean(context, args[2]);
    [PeachMarkdown prefetch:bytes streaming:streaming];
  }
#else
  else if (op == "markdownPrefetch") {}
#endif
  else if (op == "imagePrefetch" && count >= 2) {
    const double width = count >= 3 ? number(2) : 0;
    const double height = count >= 4 ? number(3) : 0;
    NSMutableArray<NSString*>* urls = [NSMutableArray array];
    if (JSValueIsString(context, args[1])) {
      const auto url = string(context, args[1]);
      if (!url.empty()) [urls addObject:@(url.c_str())];
    } else if (JSValueIsArray(context, args[1])) {
      JSObjectRef arr = JSValueToObject(context, args[1], nullptr);
      JSStringRef lenKey = JSStringCreateWithUTF8CString("length");
      const double len = JSValueToNumber(context, JSObjectGetProperty(context, arr, lenKey, nullptr), nullptr);
      JSStringRelease(lenKey);
      const uint32_t limit = std::isfinite(len) && len > 0 ? std::min<uint32_t>(uint32_t(len), 64) : 0;
      for (uint32_t i = 0; i < limit; ++i) {
        JSValueRef item = JSObjectGetPropertyAtIndex(context, arr, i, nullptr);
        if (!JSValueIsString(context, item)) continue;
        const auto url = string(context, item);
        if (!url.empty()) [urls addObject:@(url.c_str())];
      }
    }
    if (urls.count) [_images prefetch:urls width:width height:height];
  }
#if ONE_GROUP_WEB
  else if (op == "webView") {
    const peach_node target = node(1);
    __weak PeachJSC* weakSelf = self;
    [self.mount webView:target props:record(context, args[2]) emit:^(NSString* event, NSDictionary* payload) {
      PeachJSC* owner = weakSelf;
      if (!owner) return;
      NSString* json = [[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:payload options:0 error:nil] encoding:NSUTF8StringEncoding];
      JSValueRef values[] = {text(context, std::to_string(target).c_str()), text(context, event.UTF8String), text(context, json.UTF8String)};
      [owner invoke:"peachWebViewEvent" count:3 args:values];
    }];
  }
  else if (op == "webViewCommand") {
    NSString* command = [NSString stringWithUTF8String:string(context, args[2]).c_str()];
    const auto encoded = string(context, args[3]);
    NSArray* arguments = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:encoded.data() length:encoded.size()] options:0 error:nil];
    [self.mount webViewCommand:node(1) command:command arguments:arguments];
  }
  else if (op == "webViewPolicy") {
    [PeachWebView policy:number(2) allowed:number(1)];
  }
  else if (op == "webViewRelease") {
    [self.mount releaseWebView:node(1)];
  }
#endif
  else if (op == "portal") {
    [self.mount portal:node(1) name:[NSString stringWithUTF8String:string(context, args[2]).c_str()]];
  }
#if PEACH_NATIVE_DRAWING
  else if (op == "drawingAPI") {
    auto& runtime = *static_cast<peach::JscRuntime*>(_nitro.get());
    facebook::jsi::Value api(peach::drawingAPI(runtime, _scale,
      [core = _core] { return peach_core_impl::painterAppFonts(core); }));
    return runtime.ref(api);
  }
  else if (op == "drawingAttach") {
    [self.mount nativeView:node(1) view:peach::drawingView()];
  }
  else if (op == "drawingDetach") {
    [self.mount nativeView:node(1) view:nil];
  }
  else if (op == "drawingPicture") {
    auto& runtime = *static_cast<peach::JscRuntime*>(_nitro.get());
    if (count != 3) { *exception = text(context, "drawingPicture requires a node and picture"); return result; }
    try {
      peach::drawingPicture([self.mount nativeViewForNode:node(1)], runtime, runtime.value(args[2]));
    } catch (const std::exception& error) {
      *exception = text(context, error.what());
    }
  }
#endif
  else if (op == "swiftUIControl") {
    NSDictionary* layout = PeachSwiftUIControl([NSString stringWithUTF8String:string(context, args[1]).c_str()]);
    return layout ? nativeValue(context, layout) : JSValueMakeNull(context);
  }
  else if (op == "swiftUIAsyncAction") {
    PeachSwiftUICompleteAction([NSString stringWithUTF8String:string(context, args[1]).c_str()],
      count > 2 ? record(context, args[2]) : nil);
  }
  else if (op == "hasHybridView") return JSValueMakeBoolean(context, peach::hasHybridView(string(context, args[1])));
  else if (op == "hybridViewAttach") {
    auto value = static_cast<peach::JscRuntime*>(_nitro.get())->value(args[3]);
    auto object = margelo::nitro::JSIConverter<std::shared_ptr<margelo::nitro::HybridObject>>::fromJSI(*_nitro, value);
    auto view = peach::hybridView(string(context, args[2]), std::move(object));
    UIView* native = (__bridge_transfer UIView*)view.view();
    _hybridViews.emplace(node(1), std::move(view));
    [self.mount nativeView:node(1) view:native];
  }
  else if (op == "hybridViewBefore") _hybridViews.at(node(1)).before();
  else if (op == "hybridViewAfter") _hybridViews.at(node(1)).after();
  else if (op == "hybridViewDrop") {
    auto view = _hybridViews.find(node(1));
    if (view != _hybridViews.end()) { view->second.drop(); _hybridViews.erase(view); }
    [self.mount nativeView:node(1) view:nil];
  }
  else if (op == "deviceMetrics") return nativeValue(context, [self deviceMetrics]);
  else if (op == "bundleURL") {
    NSString* address = [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"];
    return text(context, (address ?: [NSBundle.mainBundle URLForResource:@"app" withExtension:@"js"].absoluteString).UTF8String);
  }
  else if (op == "platformConstants") {
    UIDevice* device = UIDevice.currentDevice;
    NSString* idiom = @"unknown";
    switch (device.userInterfaceIdiom) {
      case UIUserInterfaceIdiomPhone: idiom = @"phone"; break;
      case UIUserInterfaceIdiomPad: idiom = @"pad"; break;
      case UIUserInterfaceIdiomTV: idiom = @"tv"; break;
      case UIUserInterfaceIdiomCarPlay: idiom = @"carplay"; break;
      case UIUserInterfaceIdiomMac: idiom = @"mac"; break;
      case UIUserInterfaceIdiomVision: idiom = @"vision"; break;
      default: break;
    }
    return nativeValue(context, @{@"interfaceIdiom": idiom, @"osVersion": device.systemVersion,
      @"systemName": device.systemName, @"isTesting": @NO,
      @"isRTL": @([UIView userInterfaceLayoutDirectionForSemanticContentAttribute:UISemanticContentAttributeUnspecified] ==
        UIUserInterfaceLayoutDirectionRightToLeft),
      @"forceTouchAvailable": @(self.mount.traitCollection.forceTouchCapability == UIForceTouchCapabilityAvailable),
      @"isMacCatalyst": @(TARGET_OS_MACCATALYST != 0)});
  }
  else if (op == "prepareCommitSlots" && count == 2) {
    const double minimum = number(1);
    if (!_core || peach::core_calls::transaction(_core, _surface) || !(minimum >= 0 && minimum <= 64 && std::floor(minimum) == minimum))
      return JSValueMakeUndefined(context);
    const peach_core_impl::SurfaceScope scope(_core, _surface);
    if (!scope || (!minimum && _core->active->commitLayoutPending))
      return JSValueMakeBoolean(context, false);
    return JSValueMakeBoolean(context, peach_core_impl::prepareDetachedTextSlice(_core) &&
        (!minimum || _core->table->prepareFreeSlots(size_t(minimum))));
  }
  else if (op == "diagnosticsEnabled") return JSValueMakeBoolean(context, PeachDiagnosticsEnabled);
  else if (op == "diagnosticsMark") return JSValueMakeBoolean(context, PeachMarkDiagnosticMoment());
  else if (op == "diagnosticsDestination" && count == 3 && PeachDiagnosticsEnabled) {
    NSDictionary* headers = record(context, args[2]);
    if (!headers) return JSValueMakeUndefined(context);
    for (id value in headers.allValues) {
      if (![value isKindOfClass:NSString.class]) return JSValueMakeUndefined(context);
    }
    PeachSetDiagnosticsDestination(@(string(context, args[1]).c_str()), headers);
  }
  else if (op == "diagnosticsRoute" && count >= 2) {
    // the caller always passes committed and reloadUrl, so read committed's value
    const bool committed = count >= 4 && JSValueToBoolean(context, args[3]);
    if (!committed) PeachDiagnosticRoute(PeachDiagnosticKind::Route, @(string(context, args[1]).c_str()));
#if TARGET_OS_SIMULATOR
    if (committed && self.onSimulatorTestRoute)
      self.onSimulatorTestRoute(@(string(context, args[2]).c_str()));
#endif
  }
  else if (op == "renderHighlightsEnabled") {
    if (count == 2 && JSValueIsNumber(context, args[1])) {
      const double enabled = number(1);
      if (enabled == 0) _renderHighlights = nil;
      else if (enabled == 1 && !_renderHighlights) _renderHighlights = [PeachRenderHighlights new];
    }
  }
  else if (op == "renderHighlights") {
    if (_renderHighlights && count == 2 && JSValueIsString(context, args[1])) {
      const auto source = string(context, args[1]);
      id batch = parseJSON(source.data(), source.size());
      if ([batch isKindOfClass:NSArray.class] && [_renderHighlights enqueue:batch] && self.onWake)
        self.onWake();
    }
  }
  else if (op == "profilerStart") {
    NSDictionary* opts = count >= 2 && JSValueIsString(context, args[1]) ? record(context, args[1]) : nil;
    return JSValueMakeBoolean(context, PeachProfilerStart(opts));
  }
  else if (op == "profilerStop") {
    NSDictionary* opts = count >= 2 && JSValueIsString(context, args[1]) ? record(context, args[1]) : nil;
    NSDictionary* report = PeachProfilerStop(opts);
    return report ? nativeValue(context, report) : JSValueMakeNull(context);
  }
  else if (op == "profilerIsActive") {
    return JSValueMakeBoolean(context, PeachProfilerIsActive());
  }
  else if (op == "profilerSnapshot" || op == "profilerPresentationMarker") {
    const bool marker = op == "profilerPresentationMarker";
    if (!marker && count >= 3 && JSValueToBoolean(context, args[2]))
      return nativeValue(context, PeachProfilerSnapshot(NO, YES));
    if (marker || (count >= 2 && JSValueToBoolean(context, args[1]))) {
      JSObjectRef resolve = nullptr;
      JSObjectRef promise = JSObjectMakeDeferredPromise(context, &resolve, nullptr, exception);
      if (!promise) return JSValueMakeUndefined(context);
      JSGlobalContextRef retainedContext = JSGlobalContextRetain(_context);
      JSValueProtect(context, resolve);
      __weak PeachJSC* weakSelf = self;
      auto finish = ^(JSValueRef (^makeValue)(JSGlobalContextRef)) {
        // a released host destroyed its runtime, so there is nothing to lock or unprotect
        PeachJSC* owner = weakSelf;
        if (!owner) return;
        {
          peach::JscApiLock lock(retainedContext);
          if (owner->_context == retainedContext) {
            JSValueRef result = makeValue(retainedContext);
            [owner callNativeCallback:resolve count:1 args:&result];
          }
          JSValueUnprotect(retainedContext, resolve);
        }
        JSGlobalContextRelease(retainedContext);
      };
      BOOL started = marker
        ? PeachMeasurePresentationMarker(self.mount.window, count == 2 ? number(1) : 0, ^(NSDictionary* snapshot) {
            finish(^JSValueRef(JSGlobalContextRef ctx) { return nativeValue(ctx, snapshot); });
          })
        : PeachProfilerTakeTelemetrySnapshot(^(NSString* json) {
            finish(^JSValueRef(JSGlobalContextRef ctx) {
              if (!json.length) return JSValueMakeNull(ctx);
              JSStringRef raw = JSStringCreateWithUTF8CString(json.UTF8String);
              JSValueRef parsed = JSValueMakeFromJSONString(ctx, raw);
              JSStringRelease(raw);
              return parsed ?: JSValueMakeNull(ctx);
            });
          });
      if (started) return promise;
      JSValueUnprotect(context, resolve);
      JSGlobalContextRelease(retainedContext);
      return JSValueMakeNull(context);
    }
    return nativeValue(context, PeachProfilerSnapshot(YES));
  }
  else if (op == "profilerOverlay") {
    BOOL next = !PeachProfilerIsOverlayVisible();
    if (count >= 2 && JSValueIsBoolean(context, args[1])) next = JSValueToBoolean(context, args[1]);
    NSDictionary* opts = count >= 3 && JSValueIsString(context, args[2]) ? record(context, args[2]) : nil;
    PeachProfilerSetOverlayVisible(next, opts);
    return JSValueMakeBoolean(context, PeachProfilerIsOverlayVisible());
  }
  else if (op == "devStallStats") {
    PeachDevStallStats stats{};
    if (!PeachDevStallGetStats(&stats)) return JSValueMakeUndefined(context);
    return nativeValue(context, @{
      @"turnsOver8ms": @(stats.turnsOver8ms),
      @"turnsOver16ms": @(stats.turnsOver16ms),
      @"maxTurnMs": @(stats.maxTurnMs),
      @"totalStallMs": @(stats.totalStallMs),
      @"phases": @{
        @"mountMs": @(stats.phaseMs[static_cast<size_t>(PeachStallPhase::Mount)]),
        @"reactCommitMs": @(stats.phaseMs[static_cast<size_t>(PeachStallPhase::ReactCommit)]),
        @"jsTaskMs": @(stats.phaseMs[static_cast<size_t>(PeachStallPhase::JavaScriptTask)]),
        @"markdownMs": @(stats.phaseMs[static_cast<size_t>(PeachStallPhase::Markdown)]),
        @"imageMs": @(stats.phaseMs[static_cast<size_t>(PeachStallPhase::Image)]),
      },
    });
  }
  else if (op == "devStallReset") {
    PeachDevStallResetStats();
  }
  else if (op == "diagnosticsMetadata" && count == 2 && PeachDiagnosticsEnabled) {
    PeachSetDiagnosticMetadata(record(context, args[1]));
  }
  else if (op == "log") {
    const auto message = string(context, args[1]);
    std::fprintf(stderr, "peach: %s\n", message.c_str());
    PeachConsoleLog(OS_LOG_TYPE_DEFAULT, message.c_str());
  }
  else if (op == "reload") {
    if ([NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"] && self.onReload)
      self.onReload();
  }
  else if (op == "reloadApp") {
    if (self.onReload) self.onReload();
  }
  else if (op == "moduleUpdate") {
    NSString* source = [OneV3Updates sourceForModules];
    if (!source) return result;
    JSStringRef script = JSStringCreateWithUTF8CString(source.UTF8String);
    JSStringRef url = JSStringCreateWithUTF8CString("peach://update/modules.js");
    JSValueRef failure = nullptr;
    JSValueRef value = JSEvaluateScript(context, script, nullptr, url, 1, &failure);
    JSStringRelease(script);
    JSStringRelease(url);
    if (!failure && value) return value;
    [OneV3Updates moduleUpdateFailed];
    if (failure) [self reportException:failure];
  }
  else if (op == "moduleUpdateFailed") {
    [OneV3Updates moduleUpdateFailed];
  }
  else if (op == "startupFailed") {
    if ([OneV3Updates trialFailed] && self.onReload) self.onReload();
  }
  else if (op == "firstRouteRendered") {
    [OneV3Updates markLaunchSuccessful];
  }
  else if (op == "devMenu") {
    if (self.onDevMenu) dispatch_async(dispatch_get_main_queue(), self.onDevMenu);
  }
  else if (op == "devMenuEnabled") {
    if (count == 2 && self.onDevMenuEnabled) self.onDevMenuEnabled(JSValueToBoolean(context, args[1]));
  }
  else if (op == "error") {
    PeachDiagnosticEvent(PeachDiagnosticKind::JavaScriptError, 2);
    [self report:[NSString stringWithUTF8String:string(context, args[1]).c_str()]];
  }
  else if (op == "clearError") {
    if (self.onDevErrorCleared) self.onDevErrorCleared();
  }
  else if (op == "devStatus") {
    if (count == 2 && self.onDevStatus)
      self.onDevStatus([NSString stringWithUTF8String:string(context, args[1]).c_str()]);
  }
  // an unhandled rejection the window's listeners left uncancelled
  else if (op == "exception") {
    [self logException:args[1]];
  }
  else if (op == "socketOpen") {
    if (count != 3) return result;
    NSString* address = [NSString stringWithUTF8String:string(context, args[1]).c_str()];
    NSURL* url = [NSURL URLWithString:address];
    if (!url.host || !([url.scheme isEqualToString:@"ws"] || [url.scheme isEqualToString:@"wss"])) {
      *exception = text(context, "a WebSocket requires a ws or wss URL");
      return result;
    }
    NSDictionary* options = record(context, args[2]);
    const uint32_t id = ++_nextSocket;
    if (!_sockets) _sockets = [NSMutableDictionary dictionary];
    __weak PeachJSC* weakSelf = self;
    _sockets[@(id)] = [[PeachDevSocket alloc] initWithURL:url protocols:options[@"protocols"]
        headers:options[@"headers"] event:^(NSDictionary* event) {
      PeachJSC* owner = weakSelf;
      if (!owner) return;
      JSValueRef arguments[] = {JSValueMakeNumber(context, id), nativeValue(context, event)};
      [owner invoke:"peachSocketEvent" count:2 args:arguments];
      if ([event[@"type"] isEqualToString:@"close"]) [owner->_sockets removeObjectForKey:@(id)];
    }];
    return JSValueMakeNumber(context, id);
  }
  else if (op == "socketSend") {
    NSURLSessionWebSocketMessage* message;
    if (JSValueGetTypedArrayType(context, args[2], exception) == kJSTypedArrayTypeUint8Array) {
      NSData* data = recordBytes(context, args[2], exception);
      message = [[NSURLSessionWebSocketMessage alloc] initWithData:data ?: NSData.data];
    } else {
      NSString* value = [NSString stringWithUTF8String:string(context, args[2]).c_str()];
      message = [[NSURLSessionWebSocketMessage alloc] initWithString:value];
    }
    [_sockets[@(number(1))] send:message];
  }
  else if (op == "socketClose") {
    [_sockets[@(number(1))] close:number(2) reason:[NSString stringWithUTF8String:string(context, args[3]).c_str()]];
  }
  else if (op == "resourceData") {
    NSNumber* read = @(uint32_t(number(1)));
    void (^done)(NSData*) = _blobReads[read];
    [_blobReads removeObjectForKey:read];
    NSData* data = recordBytes(context, args[2], exception);
    if (done) done(data.length ? data : nil);
  }
  else if (op == "virtualView") {
    const peach_node target = node(1);
    __weak PeachJSC* weakSelf = self;
    [self.mount virtualView:target initialHidden:number(2) != 0 renderState:number(3) changed:^(NSDictionary* payload) {
      PeachJSC* owner = weakSelf;
      if (!owner || owner->_context != context) return;
      JSValueRef values[] = {text(context, std::to_string(target).c_str()), nativeValue(context, payload)};
      [owner invoke:"peachVirtualViewEvent" count:2 args:values];
    }];
  }
#if !PEACH_PLAIN_IOS
  else if (op == "textInput") {
    const peach_node target = node(1);
    __weak PeachJSC* weakSelf = self;
    [_inputs configure:target props:record(context, args[2]) emit:^(NSString* event, NSDictionary* payload) {
      PeachJSC* owner = weakSelf;
      if (!owner || owner->_context != context) return;
      if ([event isEqualToString:@"change"]) {
        const peach_core_impl::SurfaceScope scope(owner->_core, target);
        if (scope && owner->_core->active->leafLayoutPending) peach_core_impl::settleLayout(owner->_core);
      }
      NSString* json = [[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:payload options:0 error:nil]
                                             encoding:NSUTF8StringEncoding];
      void (^deliver)() = ^{
        PeachJSC* owner = weakSelf;
        if (!owner || owner->_context != context) return;
        JSValueRef values[] = {text(context, std::to_string(target).c_str()), text(context, event.UTF8String), text(context, json.UTF8String)};
        [owner invoke:"peachTextInputEvent" count:3 args:values];
      };
      // a focus move the core made reaches the field first, so its blur precedes the core's focus events
      if (owner->_nativeFocusing) deliver();
      else dispatch_async(dispatch_get_main_queue(), deliver);
    }];
  }
  else if (op == "textInputCommand") {
    const auto name = string(context, args[2]);
    const auto json = string(context, args[3]);
    NSData* data = [NSData dataWithBytes:json.data() length:json.size()];
    id arguments = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![arguments isKindOfClass:NSArray.class]) status = PEACH_E_INVALID;
    else [_inputs command:node(1) name:[NSString stringWithUTF8String:name.c_str()] args:arguments];
  }
#endif
  else if (op == "toggle") {
    const peach_node target = node(1);
    NSString* label = [NSString stringWithUTF8String:string(context, args[2]).c_str()];
    __weak PeachJSC* weakSelf = self;
    NSString* hint = count > 8 ? [NSString stringWithUTF8String:string(context, args[8]).c_str()] : @"";
    [self.mount toggle:target label:label value:number(3) acknowledged:number(4) revision:number(5)
      hidesLabel:number(6) disabled:number(7) hint:hint
      changed:^(BOOL value, NSInteger count, NSInteger revision) {
        PeachJSC* owner = weakSelf;
        if (!owner) return;
        JSValueRef arguments[] = {text(context, std::to_string(target).c_str()), JSValueMakeBoolean(context, value),
          JSValueMakeNumber(context, count), JSValueMakeNumber(context, revision)};
        [owner invoke:"peachControlEvent" count:4 args:arguments];
      }];
  }
  else if (op == "observeScrollReport")
    return _scrollReports.observe(context, count, args, exception);
  else if (op == "scrollReportInteraction")
    return JSValueMakeBoolean(context, _scrollReports.interacting());
  else if (op == "scrollInsetAdjustment") {
    const auto target = node(1);
    NSDictionary* options = count > 5 ? record(context, args[5]) : nil;
    if (count > 6) {
      NSDictionary* anchor = options[@"maintainVisibleContentPosition"];
      if (anchor && ![anchor isKindOfClass:NSDictionary.class]) status = PEACH_E_INVALID;
      else {
        NSNumber* minIndex = anchor[@"minIndexForVisible"];
        NSNumber* threshold = anchor[@"autoscrollToTopThreshold"];
        if ((anchor && (![minIndex isKindOfClass:NSNumber.class] ||
            minIndex.doubleValue != minIndex.unsignedIntValue)) ||
            (threshold && ![threshold isKindOfClass:NSNumber.class])) status = PEACH_E_INVALID;
        else status = peach_mount_scroll_anchor(_core, target, anchor ? node(6) : 0,
            minIndex.unsignedIntValue, threshold ? threshold.doubleValue : -1);
      }
    }
    if (status == PEACH_OK) {
      if (count > 6 && [options[@"reportsOneScroll"] boolValue])
        _scrollReports.bind(context, target, node(6));
      else _scrollReports.unbind(context, target);
      [self.mount scrollInsetAdjustment:target
        behavior:static_cast<UIScrollViewContentInsetAdjustmentBehavior>(number(2)) tag:number(4)
        options:options];
    }
  }
  else if (op == "scrollListToIndex") {
    const auto list = node(1);
    const double index = number(2), position = number(3), offset = number(4);
    const BOOL animated = number(5) != 0, clampToContent = number(6) != 0;
    if (*exception) return result;
    if (count != 7 || !list || !(0 <= index && index <= UINT32_MAX && index == std::floor(index)) ||
        !std::isfinite(position) || !std::isfinite(offset)) {
      *exception = text(context, "scrollListToIndex requires a list, an index and finite offsets");
      return result;
    }
    status = [self.mount scrollList:list index:uint32_t(index) position:position
                             offset:offset animated:animated clampToContent:clampToContent];
    if (status == PEACH_OK && self.onWake) self.onWake();
  }
  else if (const auto command = peach::jsc::scrollCommand(context, op, number, exception)) {
    if (*exception) return result;
    [self.mount scroll:*command];
    if (self.onWake) self.onWake();
  }
  else if (op == "safeAreaProvider") {
    const peach_node target = node(1);
    __weak PeachJSC* weakSelf = self;
    const BOOL notifyInsets = number(2) != 0;
    const BOOL notifyAttachment = number(3) != 0;
    void (^changed)(NSDictionary*) = ^(NSDictionary* metrics) {
      if (metrics[@"attached"] ? !notifyAttachment : !notifyInsets) return;
      PeachJSC* owner = weakSelf;
      if (!owner) return;
      JSValueRef values[] = {text(context, std::to_string(target).c_str()), nativeValue(context, metrics)};
      [owner invoke:"peachSafeAreaChanged" count:2 args:values];
    };
    [self.mount safeArea:target changed:changed];
  }
  else if (op == "nativeHandle") {
    const peach_node target = node(1);
    if (number(2) == 0) [self.mount nativeHandle:target changed:nil];
    else {
      __weak PeachJSC* weakSelf = self;
      [self.mount nativeHandle:target changed:^(NSDictionary<NSString*, NSString*>* leases) {
        // delivered after the mount pass, so the handler can change subscriptions
        dispatch_async(dispatch_get_main_queue(), ^{
          PeachJSC* owner = weakSelf;
          if (!owner) return;
          JSValueRef values[] = {text(context, std::to_string(target).c_str()),
            leases ? nativeValue(context, leases) : JSValueMakeNull(context)};
          [owner invoke:"peachNativeHandleChanged" count:2 args:values];
        });
      }];
    }
  }
  else if (op == "safeAreaValues") {
    return nativeValue(context, [self.mount safeAreaValues:node(1)]);
  }
  else if (op == "swiftView") {
    const peach_node target = node(1);
    const auto argument = [&](size_t at) { return [NSString stringWithUTF8String:string(context, args[at]).c_str()]; };
    __weak PeachJSC* weakSelf = self;
    [self.mount swiftView:target package:argument(2) view:argument(3) hash:argument(4)
      props:argument(5) fill:number(6) changed:^(NSString* name, NSString* args) {
        PeachJSC* owner = weakSelf;
        if (!owner) return;
        JSValueRef values[] = {text(context, std::to_string(target).c_str()), text(context, name.UTF8String), text(context, args.UTF8String)};
        [owner invoke:"peachSwiftEvent" count:3 args:values];
      }];
  }
  else if (op == "clearControl") {
    [self.mount clearControl:node(1)];
  }
  else if (op == "systemButton") {
    [self.mount systemButton:node(1)];
  }
  else if (op == "container") {
    // a container record (native/core/containers) crosses as bytes
    NSData* record = recordBytes(context, args[3], exception);
    if (*exception) return JSValueMakeUndefined(context);
    [self configureContainer:node(1) kind:[NSString stringWithUTF8String:string(context, args[2]).c_str()]
      record:record context:context];
  }
  else if (op == "containerCommand") {
    NSString* name = [NSString stringWithUTF8String:string(context, args[2]).c_str()];
    [self.mount containerCommand:node(1) name:name payload:record(context, args[3])];
  }
  else if (op == "documentDirection" && count == 2) {
    PeachSetDocumentDirection(self.mount.rootView.window.windowScene,
                              [NSString stringWithUTF8String:string(context, args[1]).c_str()]);
  }
  else if (op == "keyboardDismiss") {
    [_keyboard dismiss];
  }
  else if (op == "keyboardFocus") {
    [_keyboard refocus];
  }
  else if (op == "virtualKeyboardOverlaysContent" && count == 2) {
    _overlaysKeyboard = JSValueToBoolean(context, args[1]);
    peach_css_keyboard_overlays_content(_core, _surface, _overlaysKeyboard);
    const CGRect frame = _keyboard.frame;
    return nativeValue(context, @[@(frame.origin.x), @(frame.origin.y), @(frame.size.width), @(frame.size.height)]);
  }
  else if (op == "gpu") {
    status = [self.mount gpu:_core surface:_surface node:node(1) scale:_scale] ? PEACH_OK : PEACH_E_HOST;
  }
  else if (op == "skinRipple" && count == 4) {
    const auto source = string(context, args[2]);
    [self.mount skinRipple:@(source.c_str()) duration:number(3)];
  }
  else if (op == "captureElement" && count == 8) {
#if PEACH_NATIVE_WEBGPU
    if (!node(1)) {
      [PeachGPU prewarmLayerCopy];
      return result;
    }
    JSObjectRef resolve = nullptr;
    JSObjectRef promise = JSObjectMakeDeferredPromise(context, &resolve, nullptr, exception);
    if (!promise) return JSValueMakeUndefined(context);
    JSGlobalContextRef retained = JSGlobalContextRetain(_context);
    __weak PeachJSC* weakSelf = self;
    const PeachCapture capture = [self.mount captureElement:node(1)
        hasRect:JSValueToBoolean(context, args[2])
        rect:CGRectMake(number(3), number(4), number(5), number(6))
        maxDimension:number(7)
        done:^(IOSurfaceRef surface, id<MTLSharedEvent> event, uint64_t value, CGRect bounds) {
          PeachJSC* owner = weakSelf;
          if (!owner) return;
          {
            peach::JscApiLock lock(retained);
            if (owner->_context == retained) {
              JSValueRef shot = JSValueMakeNull(retained);
              if (surface) {
                JSObjectRef out = JSObjectMake(retained, nullptr, nullptr);
                JSStringRef imageKey = JSStringCreateWithUTF8CString("image");
                JSObjectSetProperty(retained, out, imageKey,
                    PeachWebGPUMakeSurfaceBitmap(retained, surface, (__bridge void*)event, value, true),
                    kJSPropertyAttributeNone, nullptr);
                JSStringRelease(imageKey);
                JSStringRef boundsKey = JSStringCreateWithUTF8CString("bounds");
                JSObjectSetProperty(retained, out, boundsKey, nativeValue(retained, @{
                  @"x": @(bounds.origin.x), @"y": @(bounds.origin.y),
                  @"width": @(bounds.size.width), @"height": @(bounds.size.height)}),
                    kJSPropertyAttributeNone, nullptr);
                JSStringRelease(boundsKey);
                shot = out;
              }
              [owner callNativeCallback:resolve count:1 args:&shot];
            }
            JSValueUnprotect(retained, resolve);
          }
          JSGlobalContextRelease(retained);
        }];
    if (capture == PeachCaptureStarted) {
      JSValueProtect(context, resolve);
      return promise;
    }
    JSGlobalContextRelease(retained);
    return capture == PeachCaptureNextFrame ? JSValueMakeUndefined(context) : JSValueMakeNull(context);
#else
    return JSValueMakeNull(context);
#endif
  }
  else if (op == "layerShader" && (count == 5 || count == 6)) {
    if (count == 6 && JSValueIsNull(context, args[2])) {
      [self.mount shaderAnimation:node(1) active:JSValueToBoolean(context, args[5])];
      return result;
    }
    const auto source = string(context, args[2]);
    const auto sampling = JSValueIsString(context, args[3]) ? string(context, args[3]) : "";
    const auto targetNode = node(1);
    if (targetNode == 0) {
      [self.mount prewarmShader:@(source.c_str()) backdrop:JSValueToBoolean(context, args[3])
                        content:sampling == "content" size:number(4)];
      return result;
    }
    status = [self.mount shader:_core surface:_surface node:targetNode scale:_scale
        source:@(source.c_str()) backdrop:JSValueToBoolean(context, args[3]) live:sampling == "live"
          content:sampling == "content" size:number(4)]
        ? PEACH_OK : PEACH_E_HOST;
    if (status == PEACH_OK && count == 6)
      [self.mount shaderAnimation:node(1) active:JSValueToBoolean(context, args[5])];
  }
  else if (op == "layerShaderEffect" && count == 5) {
    const bool bound = JSValueIsString(context, args[4]);
    const auto binding = bound ? string(context, args[4]) : "";
    const uint64_t activeValue = bound ? std::strtoull(binding.c_str(), nullptr, 10) : 0;
    status = [self.mount shaderEffect:node(1) content:node(2) prepare:JSValueToBoolean(context, args[3])
        active:!bound && JSValueToBoolean(context, args[4]) activeValue:activeValue
        automatic:binding == "auto"] ? PEACH_OK : PEACH_E_HOST;
  }
  else if (op == "layerShaderBind" && count == 5) {
    const double offset = number(2), components = number(4);
    if (!(offset >= 0 && offset <= UINT32_MAX && offset == std::floor(offset) &&
          components >= 1 && components <= 4 && components == std::floor(components))) {
      status = PEACH_E_INVALID;
    } else {
      status = [self.mount shaderBind:node(1) offset:uint32_t(offset)
          value:std::strtoull(string(context, args[3]).c_str(), nullptr, 10) components:uint32_t(components)]
          ? PEACH_OK : PEACH_E_HOST;
    }
  }
  else if (op == "layerShaderUniforms" && count == 3) {
    if (JSValueGetTypedArrayType(context, args[2], exception) != kJSTypedArrayTypeUint8Array)
      status = PEACH_E_INVALID;
    else {
      const auto target = node(1);
      JSObjectRef data = JSValueToObject(context, args[2], exception);
      const size_t size = JSObjectGetTypedArrayByteLength(context, data, exception);
      const void* bytes = JSObjectGetTypedArrayBytesPtr(context, data, exception);
      if (bytes) [self.mount shaderUniforms:target bytes:bytes size:size];
    }
  }
  else if (op == "gpuCanvas") {
    if (count < 3 || !JSValueIsObject(context, args[2])) {
      *exception = text(context, "gpuCanvas requires a canvas object");
      return JSValueMakeUndefined(context);
    }
    [self gpuAPI];
    __weak PeachJSC* weakSelf = self;
    JSObjectRef canvas = [self.mount gpuCanvas:_context core:_core surface:_surface node:node(1) scale:_scale
      post:[self gpuTaskPoster] requestFrame:^{
        PeachJSC* owner = weakSelf;
        if (owner.onWake) owner.onWake();
      }];
    if (canvas) {
      JSStringRef key = JSStringCreateWithUTF8CString("canvas");
      JSObjectSetProperty(context, canvas, key, args[2], kJSPropertyAttributeReadOnly, nullptr);
      JSStringRelease(key);
      if (self.onWake) self.onWake();
      return canvas;
    }
    status = PEACH_E_HOST;
  }
  else if (op == "gpuAPI") {
    return [self gpuAPI];
  }
  else if (op == "resetGPUCanvas") {
#if PEACH_NATIVE_WEBGPU
    if (count > 1 && JSValueIsObject(context, args[1]))
      PeachWebGPUResetHTMLCanvasContext(context, JSValueToObject(context, args[1], exception));
#endif
  }
  else if (op == "requestFrame") {
    _frameRequested = YES;
    _observerDelivery.request(context, peach::jsc::ObserverDelivery::resize);
    if (self.onWake) self.onWake();
  }
  else if (op == "fontWeightAxis" || op == "fontOpticalSizeAxis" || op == "fontTracking") {
    return peachJscFontTypography(context, op, count, args, exception);
  } else {
    *exception = text(context, ("unsupported native core call: " + op).c_str());
    return JSValueMakeUndefined(context);
  }
  if (status != PEACH_OK) {
    char error[256]{};
    peach_core_last_error(_core, error, sizeof error);
    *exception = text(context, (op + ": " + error + " (" + std::to_string(status) + ")").c_str());
  }
  return result;
}

- (JSObjectRef)gpuAPI {
  if (!_gpuAPI) {
    _gpuAPI = [self.mount gpuAPI:_context post:[self gpuTaskPoster]];
    if (_gpuAPI) JSValueProtect(_context, _gpuAPI);
  }
  return _gpuAPI;
}

- (void (^)(void (^)(void)))gpuTaskPoster {
  __weak PeachJSC* weakSelf = self;
  return ^(void (^task)(void)) {
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachJSC* owner = weakSelf;
      if (!owner) return;
      task();
      [owner runEmbeddedTasks];
      [owner wakeIfNeeded];
    });
  };
}

- (void)configureContainer:(peach_node)target kind:(NSString*)kind record:(NSData*)record context:(JSContextRef)context {
  __weak PeachJSC* weakSelf = self;
  // uikit reports during the mount visit; javascript hears it on the next main turn.
  // user-initiated tab switches deliver immediately so the already-visible tab mounts before commit.
  [self.mount container:target surface:_surface kind:kind record:record emit:^(NSString* event, NSDictionary* payload) {
    NSString* eventCopy = [event copy];
    NSDictionary* payloadCopy = [payload copy];
    const BOOL immediateTab = [eventCopy isEqualToString:@"tabSelected"] &&
      [payloadCopy[@"actionOrigin"] isEqualToString:@"user"];
    const BOOL tableEvent = [kind isEqualToString:@"tableList"];
    const BOOL tableScroll = tableEvent && [eventCopy isEqualToString:@"scroll"];
    const BOOL immediateSelection = tableEvent && [eventCopy isEqualToString:@"select"];
    const BOOL immediatePress = tableEvent && [eventCopy isEqualToString:@"highlight"] &&
      [payloadCopy[@"pressIntent"] boolValue] && [payloadCopy[@"active"] boolValue];
    void (^deliver)(void) = ^{
      PeachJSC* owner = weakSelf;
      if (!owner || !owner->_context) return;
      const auto revision = owner->_commitRevision;
      JSContextRef ctx = owner->_context;
      peach::JscApiLock lock(ctx);
      JSValueRef payloadValue = nativeValue(ctx, payloadCopy);
      JSValueProtect(ctx, payloadValue);
      if (tableScroll) {
        const auto& reports = owner->_tableReports[size_t(TableReport::scroll)];
        const auto direct = reports.find(target);
        if (direct != reports.end()) {
          [owner callNativeCallback:direct->second.callback count:1 args:&payloadValue];
          JSValueUnprotect(ctx, payloadValue);
          [owner wakeIfNeeded];
          return;
        }
      }
      JSValueRef values[] = {
        JSValueMakeNumber(ctx, uint32_t(target)), JSValueMakeNumber(ctx, uint32_t(target >> 32)),
        text(ctx, eventCopy.UTF8String), payloadValue
      };
      [owner invoke:"peachContainerEvent" count:4 args:values];
      JSValueUnprotect(ctx, payloadValue);
      if (immediateSelection && !owner->_jsDepth && owner.mount.hasUnappliedPush) {
        if (owner.onInputMount) owner.onInputMount();
      } else if (immediateTab && !owner->_jsDepth &&
          (revision != owner->_commitRevision || [owner hasPendingFrameWork] ||
           [owner.mount hasPendingInitialSafeAreaInsets])) {
        [owner flushFrame:CACurrentMediaTime() * 1000];
        if (owner.onInputMount) owner.onInputMount();
      }
    };
    PeachJSC* current = weakSelf;
    if ((immediateTab || immediateSelection || immediatePress) &&
        current && !current.mount.updating && !current->_jsDepth) deliver();
    else dispatch_async(dispatch_get_main_queue(), deliver);
  }];
}

- (JSValueRef)callCore:(JSContextRef)context count:(size_t)count args:(const JSValueRef*)args exception:(JSValueRef*)exception {
  peach::JscApiLock lock(context);
  NSAssert(NSThread.isMainThread, @"the core must run on main");
  const auto code = peach::uint32Field(JSValueToNumber(context, args[0], exception));
  if (!code) {
    *exception = text(context, "invalid core operation");
    return JSValueMakeUndefined(context);
  }
  // the core answers every op in its call table; the host answers its surface, storage,
  // url launcher and mount view
  const char* name = peach::core_calls::name(*code);
  if (*code == uint32_t(PeachCoreOp::extension) && count == 2 && JSValueIsString(context, args[1])) {
    const auto capability = string(context, args[1]);
    if (capability == "direct-scroll-reports-v1" || capability == "native-table-scroll-reports-v1" ||
        capability == "native-table-window-reports-v2")
      return JSValueMakeNumber(context, 1);
  }
  if (peach::core_calls::answers(*code))
    return peach::jsc::callCore(context, _core, _surface, *code, name, count - 1, args + 1, exception);
  const auto op = static_cast<PeachCoreOp>(*code);
  const auto number = [&](size_t at) { return at < count ? JSValueToNumber(context, args[at], exception) : 0; };
  const auto node = [&](size_t at) { return at < count ? JSValueToUInt64(context, args[at], exception) : 0; };
  peach_status status = PEACH_OK;
  JSValueRef result = JSValueMakeUndefined(context);
  switch (op) {
    case PeachCoreOp::openDOMLink: {
      const auto address = string(context, args[1]);
      NSString* href = [[NSString alloc] initWithBytes:address.data()
                                               length:address.size()
                                             encoding:NSUTF8StringEncoding];
      NSURL* url = href ? [NSURL URLWithString:href] : nil;
      NSString* scheme = url.scheme.lowercaseString;
      if (scheme.length && ![scheme isEqualToString:@"javascript"] &&
          ![scheme isEqualToString:@"data"] && ![scheme isEqualToString:@"file"])
        PeachOpenExternalURL(url, nil);
      break;
    }
    case PeachCoreOp::localStorage: {
      using namespace peach::services;
      NSString* const name = @"Peach.DOM.LocalStorage";
      NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
      static WorkerStorage storage = [&] {
        Value values = Value::array();
        for (NSArray<NSString*>* pair in [defaults arrayForKey:name]) {
          if (![pair isKindOfClass:NSArray.class] || pair.count != 2 ||
              ![pair[0] isKindOfClass:NSString.class] || ![pair[1] isKindOfClass:NSString.class]) continue;
          Value entry = Value::array();
          for (NSString* item in pair) {
            NSData* data = [item dataUsingEncoding:NSUTF8StringEncoding];
            entry.items.emplace_back(data.length ? std::string(static_cast<const char*>(data.bytes), data.length) : std::string{});
          }
          values.items.push_back(std::move(entry));
        }
        return WorkerStorage(values, "local", {});
      }();
      const auto operation = string(context, args[1]);
      const auto key = count > 2 ? string(context, args[2]) : std::string{};
      if (operation == "length") return JSValueMakeNumber(context, storage.length());
      const auto nativeString = [](const std::string& value) {
        return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding];
      };
      if (operation == "key" || operation == "get") {
        const auto value = operation == "key" ? storage.key(number(2)) : storage.get(key);
        if (value.kind != PEACH_SERVICE_TEXT) return JSValueMakeNull(context);
        NSString* source = nativeString(value.text);
        std::vector<JSChar> chars(source.length);
        if (chars.size()) [source getCharacters:chars.data() range:NSMakeRange(0, chars.size())];
        JSStringRef str = JSStringCreateWithCharacters(chars.data(), chars.size());
        result = JSValueMakeString(context, str);
        JSStringRelease(str);
        return result;
      }
      auto change = peach::services::record({{"op", operation}, {"key", key}});
      if (operation == "set" && count > 3) change.set("value", string(context, args[3]));
      storage.apply(std::move(change), true);
      NSMutableArray* snapshot = [NSMutableArray array];
      for (size_t index = 0; index < storage.length(); ++index) {
        const auto key = storage.key(index).text;
        [snapshot addObject:@[nativeString(key), nativeString(storage.get(key).text)]];
      }
      [defaults setObject:snapshot forKey:name];
      break;
    }
    case PeachCoreOp::createSurface:
    case PeachCoreOp::setDevice: {
      peach_device device{};
      device.personality = PEACH_PERSONALITY_IOS;
      device.width = number(1); device.height = number(2); device.scale = number(3);
      device.safe_top = number(4); device.safe_right = number(5);
      device.safe_bottom = number(6); device.safe_left = number(7); device.dark = number(8);
      for (size_t i = 0; i < 4; ++i) device.corner_radii[i] = number(9 + i);
      status = op == PeachCoreOp::createSurface ? peach_surface_create(_core, &device, &_surface)
                                               : peach_surface_set_device(_core, _surface, &device);
      if (status == PEACH_OK && op == PeachCoreOp::createSurface) {
        if (_titlebarArea.width > 0 && _titlebarArea.height > 0)
          peach_css_titlebar_area(_core, _surface, &_titlebarArea);
        if (self.mount)
          status = peach_scroll_host(_core, _surface, PEACH_SCROLL_HOST_PLATFORM);
      }
      result = JSValueMakeNumber(context, _surface);
      break;
    }
    case PeachCoreOp::destroySurface: {
#if PEACH_NATIVE_MARKDOWN
      _markdown = nil;
#endif
      peach::core_calls::detachSurface(_core, _surface);
      peach_surface_destroy(_core, _surface);
      _surface = 0;
      break;
    }
    case PeachCoreOp::uiMeasure: {
      NSDictionary* geometry = [self.mount geometryForNode:node(1)];
      return geometry ? nativeValue(context, geometry) : JSValueMakeNull(context);
    }
    case PeachCoreOp::cssViewTransition: {
      const auto stage = static_cast<peach_css_view_transition_stage>(number(1));
      if (_viewTransitionDone) {
        JSValueUnprotect(context, _viewTransitionDone);
        _viewTransitionDone = nullptr;
      }
      const auto generation = ++_viewTransitionGeneration;
      if (stage == PEACH_CSS_TRANSITION_CAPTURE_NEW && count > 2 && JSValueIsObject(context, args[2])) {
        _viewTransitionDone = JSValueToObject(context, args[2], exception);
        if (_viewTransitionDone) JSValueProtect(context, _viewTransitionDone);
      }
      NSString* types = count > 3 && JSValueIsString(context, args[3])
          ? [NSString stringWithUTF8String:string(context, args[3]).c_str()] : nil;
      __weak PeachJSC* weakSelf = self;
      const BOOL started = [self.mount cssViewTransition:stage types:types completed:^{
        PeachJSC* owner = weakSelf;
        if (!owner || generation != owner->_viewTransitionGeneration) return;
        if (JSObjectRef callback = std::exchange(owner->_viewTransitionDone, nullptr)) {
          [owner callNativeCallback:callback count:0 args:nullptr];
          JSValueUnprotect(owner->_context, callback);
        }
      }];
      if (!started && _viewTransitionDone) {
        JSValueUnprotect(context, _viewTransitionDone);
        _viewTransitionDone = nullptr;
      }
      result = JSValueMakeBoolean(context, started);
      break;
    }
    case PeachCoreOp::frame: {
      [_images flushLocalLoads];
      status = peach_mount_frame(_core, _surface, number(1));
      break;
    }
    case PeachCoreOp::destroy: {
#if PEACH_NATIVE_MARKDOWN
      _markdown = nil;
#endif
      PeachCloseGestures(self);
      peach::core_calls::detach(_core);
      [self.mount bindCore:nullptr];
      peachCloseValues(_context);
      if (_createWorld) JSObjectSetPrivate(_createWorld, nullptr);
      [_images close];
      PeachProfilerDetachRuntime(nullptr, _core);
      [_keyboard bindCore:nullptr root:nil];
      peach_core_destroy(_core);
      _text = nil;
      _core = nullptr; _surface = 0;
      break;
    }
    default:
      *exception = text(context, (std::string("the iPhone host has no answer for core operation ") + name).c_str());
      return result;
  }
  if (status != PEACH_OK) {
    char error[256]{};
    peach_core_last_error(_core, error, sizeof error);
    *exception = text(context, [NSString stringWithFormat:@"%s: %s (%u)", name, error, status].UTF8String);
  }
  return result;
}

- (BOOL)enqueueTableWindow:(peach_node)node report:(PeachTableWindowReport&&)report {
  auto& reports = _tableReports[size_t(TableReport::window)];
  const auto listener = reports.find(node);
  if (listener == reports.end()) return NO;
  auto& registration = listener->second;
  const auto generation = registration.generation;
  TableWindowDelivery delivery{std::move(report), {}, {}};
  auto& window = delivery.report;
  if (window.plan.rows || !window.plan.urgent.empty()) {
    if (registration.revision != window.revision) {
      registration.revision = window.revision;
      registration.rows = window.plan.rows ? *window.plan.rows : window.plan.urgent;
    } else {
      auto& prior = registration.rows;
      if (!window.plan.urgent.empty()) {
        delivery.urgent = tableRowEdits(prior, window.plan.urgent);
        prior.swap(window.plan.urgent);
        window.plan.urgent.clear();
      }
      if (window.plan.rows) {
        delivery.next = tableRowEdits(prior, *window.plan.rows);
        prior.swap(*window.plan.rows);
        window.plan.rows.reset();
      }
      if (!delivery.urgent && delivery.next.empty() && !window.range && window.prefetch.empty()) return YES;
    }
  }
  auto pending = std::make_shared<const TableWindowDelivery>(std::move(delivery));
  __weak PeachJSC* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachJSC* owner = weakSelf;
    if (!owner || !owner->_context) return;
    const auto& reports = owner->_tableReports[size_t(TableReport::window)];
    const auto target = reports.find(node);
    if (target == reports.end() || target->second.generation != generation) return;
    JSContextRef ctx = owner->_context;
    peach::JscApiLock lock(ctx);
    using peach::jsc::eventName;
    using peach::jsc::setEventProperty;
    const auto object = JSObjectMake(ctx, nullptr, nullptr);
    JSValueProtect(ctx, object);
    const auto indices = [&](JSStringRef name, const std::vector<uint32_t>& rows) {
      std::vector<JSValueRef> values;
      values.reserve(rows.size());
      for (uint32_t row : rows) values.push_back(JSValueMakeNumber(ctx, row));
      setEventProperty(ctx, object, name, JSObjectMakeArray(ctx, values.size(), values.data(), nullptr));
    };
    const auto& window = pending->report;
    const auto edits = [&](JSStringRef name, const std::vector<TableRowEdit>& changes) {
      const auto array = JSObjectMakeArray(ctx, 0, nullptr, nullptr);
      setEventProperty(ctx, object, name, array);
      uint32_t at = 0;
      for (const auto& change : changes) {
        std::vector<JSValueRef> values;
        values.reserve(2 + change.inserted.size());
        values.push_back(JSValueMakeNumber(ctx, change.start));
        values.push_back(JSValueMakeNumber(ctx, change.removed));
        for (const auto index : change.inserted) values.push_back(JSValueMakeNumber(ctx, index));
        JSObjectSetPropertyAtIndex(ctx, array, at++, JSObjectMakeArray(ctx, values.size(), values.data(), nullptr), nullptr);
      }
    };
    setEventProperty(ctx, object, eventName<"revision">(), JSValueMakeNumber(ctx, window.revision));
    if (window.range) {
      const auto range = JSObjectMake(ctx, nullptr, nullptr);
      setEventProperty(ctx, object, eventName<"range">(), range);
      setEventProperty(ctx, range, eventName<"first">(), JSValueMakeNumber(ctx, window.range->first));
      setEventProperty(ctx, range, eventName<"end">(), JSValueMakeNumber(ctx, window.range->end));
    }
    if (window.plan.rows) indices(eventName<"rows">(), *window.plan.rows);
    if (!window.plan.urgent.empty()) indices(eventName<"urgentRows">(), window.plan.urgent);
    if (!window.prefetch.empty()) indices(eventName<"prefetch">(), window.prefetch);
    if (pending->urgent) edits(eventName<"urgentEdits">(), *pending->urgent);
    if (!pending->next.empty()) edits(eventName<"edits">(), pending->next);
    JSValueRef value = object;
    [owner callNativeCallback:target->second.callback count:1 args:&value];
    JSValueUnprotect(ctx, object);
    [owner wakeIfNeeded];
  });
  return YES;
}

- (void)deliverScrollInsets {
  const auto pending = std::exchange(_pendingScrollInsets, {});
  if (!_context) return;
  JSContextRef context = _context;
  peach::JscApiLock lock(context);
  for (const auto& [node, inset] : pending) {
    JSValueRef args[] = {text(context, std::to_string(node).c_str()),
      nativeValue(context, @{@"top": @(inset.top), @"left": @(inset.left),
        @"bottom": @(inset.bottom), @"right": @(inset.right)}),
      JSValueMakeBoolean(context, true)};
    [self invoke:"peachScrollInsetsChanged" count:3 args:args];
  }
}

- (void)runEmbeddedTasks {
  if (!_embedded || _jsDepth) return;
  const JavaScriptScope scope(_jsDepth);
  const PeachDiagnosticSpan span(PeachDiagnosticKind::JavaScriptTask, 0.05);
  peach::host::loopRuntimeTurn(_loop);
}

- (BOOL)callNativeCallback:(JSObjectRef)callback count:(size_t)count args:(const JSValueRef*)args {
  return [self callNativeCallback:callback count:count args:args
                    frameDelivery:FrameDelivery::plain];
}

- (BOOL)callNativeCallback:(JSObjectRef)callback count:(size_t)count args:(const JSValueRef*)args
              frameDelivery:(FrameDelivery)delivery {
  NSAssert(NSThread.isMainThread, @"callbacks must run on main");
  const PeachDiagnosticSpan span(PeachDiagnosticKind::JavaScriptTask, 0.05);
  JSValueRef exception = nullptr;
  BOOL handled;
  {
    const JavaScriptScope scope(_jsDepth);
    JSValueRef result;
    if (delivery == FrameDelivery::plain) {
      result = JSObjectCallAsFunction(_context, callback, nullptr, count, args, &exception);
    } else {
      const bool requested = delivery == FrameDelivery::resize || _frameRequested;
      result = _observerDelivery.dispatch(_context, requested, &exception, [&](JSObjectRef work, size_t& delivered) -> JSValueRef {
        peach::jsc::AppleEventRoutes routes(_context);
        {
          peach::JscApiLock lock(_context);
          [self drainHostEvents:_context keyboard:args[0] exception:&exception delivered:&delivered routes:&routes];
        }
        if (exception || !(delivered || requested || _frameRequested)) return nullptr;
        return peach::jsc::deliverScrollRoutes(_context, _frameEvents, callback, _observerDelivery, _scrollReports, routes, work, delivered, exception);
      });
    }
    handled = !exception && result && JSValueToBoolean(_context, result);
    if (exception) [self reportException:exception];
  }
  // the embedded vm suppresses automatic microtask draining at jsc api lock exit.
  [self runEmbeddedTasks];
  return handled;
}

- (BOOL)hasPendingFrameWork {
  if (_frameRequested || !_measurements.empty() || (_loop && peach::host::loopHasFrameCallbacks(_loop))) return YES;
  if (self.mount.hasPendingWork) return YES;
  if (!_core) return NO;
  if (peach_core_pending_events(_core) || peach_value_take_changed(_core, 0)) return YES;
  if (_surface) {
    const peach_core_impl::SurfaceScope scope(_core, _surface);
    if (scope && (_core->active->commitLayoutPending || _core->active->leafLayoutPending)) return YES;
  }
  return NO;
}

- (void)wakeIfNeeded {
  if (self.onWake && [self hasPendingFrameWork]) self.onWake();
}

- (BOOL)invoke:(const char*)name count:(size_t)count args:(const JSValueRef*)args {
  JSStringRef key = JSStringCreateWithUTF8CString(name);
  JSValueRef exception = nullptr;
  JSValueRef value = JSObjectGetProperty(_context, JSContextGetGlobalObject(_context), key, &exception);
  JSStringRelease(key);
  if (exception) [self reportException:exception];
  JSObjectRef callback = !exception && JSValueIsObject(_context, value)
    ? JSValueToObject(_context, value, nullptr) : nullptr;
  const BOOL handled = callback && JSObjectIsFunction(_context, callback) &&
    [self callNativeCallback:callback count:count args:args];
  [self wakeIfNeeded];
  return handled;
}

- (NSDictionary*)commands { return _commands; }

- (BOOL)runCommand:(NSString*)identifier {
  if (!_context) return NO;
  peach::JscApiLock lock(_context);
  const JSValueRef idValue = text(_context, identifier.UTF8String);
  return [self invoke:"peachRunCommand" count:1 args:&idValue];
}

- (BOOL)openDevMenu {
  if (!_context) return NO;
  peach::JscApiLock lock(_context);
  return [self invoke:"__oneDevMenuOpen" count:0 args:nullptr];
}

- (NSDictionary*)deviceMetrics {
  UIWindow* window = self.mount.window;
  NSArray* cornerRadii = @[@(_cornerRadii[0]), @(_cornerRadii[1]), @(_cornerRadii[2]), @(_cornerRadii[3])];
  if (!window && self.headless) {
    NSDictionary* size = @{@"width": @1, @"height": @1, @"scale": @1};
    return @{@"window": size, @"screen": size, @"contentSizeCategory": @3,
      @"isIPhoneX_deprecated": @NO, @"dark": @NO, @"safeAreaCornerRadius": @0,
      @"cornerRadii": cornerRadii,
      @"reducedMotion": @(UIAccessibilityIsReduceMotionEnabled()),
      @"safeArea": @{@"top": @0, @"right": @0, @"bottom": @0, @"left": @0}};
  }
  UIScreen* screen = window ? window.screen : UIScreen.mainScreen;
  NSArray* categories = @[UIContentSizeCategoryExtraSmall, UIContentSizeCategorySmall,
    UIContentSizeCategoryMedium, UIContentSizeCategoryLarge, UIContentSizeCategoryExtraLarge,
    UIContentSizeCategoryExtraExtraLarge, UIContentSizeCategoryExtraExtraExtraLarge,
    UIContentSizeCategoryAccessibilityMedium, UIContentSizeCategoryAccessibilityLarge,
    UIContentSizeCategoryAccessibilityExtraLarge, UIContentSizeCategoryAccessibilityExtraExtraLarge,
    UIContentSizeCategoryAccessibilityExtraExtraExtraLarge];
  UITraitCollection* traits = window ? window.traitCollection : screen.traitCollection;
  UIContentSizeCategory category = window ? traits.preferredContentSizeCategory
    : UIApplication.sharedApplication.preferredContentSizeCategory;
  const auto index = (!category || [category isEqualToString:UIContentSizeCategoryUnspecified])
    ? 3 : [categories indexOfObject:category];
  if (!screen || index == NSNotFound)
    [NSException raise:NSInternalInconsistencyException format:@"device metrics require an attached window and a known content size category"];
  const auto metrics = ^NSDictionary*(CGSize size) {
    return @{@"width": @(size.width), @"height": @(size.height), @"scale": @(screen.scale)};
  };
  const auto safe = window ? window.safeAreaInsets : UIEdgeInsetsZero;
  const CGSize windowSize = window ? window.bounds.size : screen.bounds.size;
  return @{@"window": metrics(windowSize), @"screen": metrics(screen.bounds.size),
    @"contentSizeCategory": @(index), @"isIPhoneX_deprecated": @(safe.top > 20),
    @"dark": @(traits.userInterfaceStyle == UIUserInterfaceStyleDark),
    @"pageScheme": _pageStyle == UIUserInterfaceStyleDark ? @"dark"
        : _pageStyle == UIUserInterfaceStyleLight ? @"light" : NSNull.null,
    @"reducedMotion": @(UIAccessibilityIsReduceMotionEnabled()),
    @"safeAreaCornerRadius": @(window ? PeachConcentricCornerRadius(window) : 0),
    @"cornerRadii": cornerRadii,
    @"safeArea": @{@"top": @(safe.top), @"right": @(safe.right), @"bottom": @(safe.bottom), @"left": @(safe.left)}};
}

- (void)contentSizeChanged {
  if (!_context) return;
  peach_css_set_reduced_motion(_core, UIAccessibilityIsReduceMotionEnabled());
  JSValueRef metrics = nativeValue(_context, [self deviceMetrics]);
  [self invoke:"peachDeviceMetricsChanged" count:1 args:&metrics];
}

// delivered at once: a backgrounded app gets no display frames to drain it
- (void)appStateChanged:(NSNotification*)notification {
  NSString* state = PeachAppleAppState(notification.name);
  if (notification && _context) {
    JSValueRef value = text(_context, state.UTF8String);
    [self invoke:"peachAppleAppStateChanged" count:1 args:&value];
  }
  if (!_core) return;
  const double time = CACurrentMediaTime() * 1000;
  const size_t pending = peach_core_pending_events(_core);
  peach_core_app_state(_core, [state isEqualToString:@"background"] ? PEACH_APP_BACKGROUND
      : [state isEqualToString:@"inactive"] ? PEACH_APP_INACTIVE : PEACH_APP_ACTIVE, time);
  if (peach_core_pending_events(_core) > pending) [self flushFrame:time];
}

- (void)urlReceived:(NSNotification*)notification {
  if (!_context) return;
  NSURL* url = notification.object;
  if (!url.absoluteString.length) return;
  JSValueRef value = text(_context, url.absoluteString.UTF8String);
#if TARGET_OS_SIMULATOR
  if ([notification.userInfo[@"simulatorTestReset"] boolValue]) {
    JSValueRef args[] = {value, JSValueMakeBoolean(_context, true)};
    [self invoke:"peachAppleURLReceived" count:2 args:args];
    return;
  }
#endif
  [self invoke:"peachAppleURLReceived" count:1 args:&value];
}

- (void)routeRequestsChanged:(NSString*)requests {
  self.routeRequests = requests;
  if (!_context) return;
  JSValueRef payload = text(_context, requests.UTF8String);
  [self invoke:"peachRouteRequestsChanged" count:1 args:&payload];
}

- (void)portalFramesChanged:(NSString*)frames {
  if ([self.portalFrames isEqualToString:frames]) return;
  self.portalFrames = frames;
  if (_context) [self invoke:"peachPortalFramesChanged" count:0 args:nullptr];
}

- (void)publishDevice:(peach_device)device {
  std::copy_n(device.corner_radii, 4, _cornerRadii);
  JSStringRef deviceKey = JSStringCreateWithUTF8CString("peachDevice");
  JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), deviceKey,
    nativeValue(_context, @{@"width": @(device.width), @"height": @(device.height), @"scale": @(device.scale),
      @"safeTop": @(device.safe_top), @"safeRight": @(device.safe_right),
      @"safeBottom": @(device.safe_bottom), @"safeLeft": @(device.safe_left), @"dark": @(device.dark != 0),
      @"cornerRadii": @[@(device.corner_radii[0]), @(device.corner_radii[1]),
                        @(device.corner_radii[2]), @(device.corner_radii[3])]}),
    self.headless ? kJSPropertyAttributeNone : kJSPropertyAttributeReadOnly, nullptr);
  JSStringRelease(deviceKey);
}

- (void)setDevice:(peach_device)device {
  if (!_context) return;
  if (self.headless) [self publishDevice:device];
  _scale = device.scale;
  if (_surface)
    if (const auto status = peach_surface_set_device(_core, _surface, &device); status != PEACH_OK)
      [self report:@"the core could not update the app window" status:status];
  [self contentSizeChanged];
}

- (UIUserInterfaceStyle)pageStyle {
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  if (!scope) return UIUserInterfaceStyleUnspecified;
  using Style = peach_core_impl::CssInterfaceStyle;
  const auto style = _core->active->pageStyle;
  return style == Style::Dark ? UIUserInterfaceStyleDark
      : style == Style::Light ? UIUserInterfaceStyleLight : UIUserInterfaceStyleUnspecified;
}

- (void)pageStyleChanged:(UIUserInterfaceStyle)style {
  _pageStyle = style;
  [self contentSizeChanged];
}

- (void)setTitlebarArea:(peach_rect)area {
  _titlebarArea = area;
  if (_core && _surface) peach_css_titlebar_area(_core, _surface, &_titlebarArea);
}

- (void)tick:(double)time {
  [self runTasks:time advancingFrame:YES];
}

- (void)runTasks:(double)time advancingFrame:(BOOL)advanceFrame {
  NSAssert(NSThread.isMainThread, @"javascript must run on main");
  if (!_core) return;
  [self runEmbeddedTasks];
  if (!advanceFrame || ![self advanceFrame:time]) [self runEmbeddedTasks];
}

- (BOOL)advanceFrame:(double)time {
  NSAssert(NSThread.isMainThread, @"the core and javascript belong to main");
  if (!_core) return NO;
  const bool resizeRequested = std::exchange(_frameRequested, NO);
  BOOL dispatch = resizeRequested || peach_core_pending_events(_core);
  if (!dispatch && _surface) {
    const peach_core_impl::SurfaceScope scope(_core, _surface);
    dispatch = scope && _core->active->commitLayoutPending;
  }
  const auto mountFrame = [&] {
    [_images flushLocalLoads];
    if (!_surface) return true;
    const auto status = peach_mount_frame(_core, _surface, time);
    if (status == PEACH_OK) return true;
    [self report:@"the core could not advance the frame" status:status];
    return false;
  };
  if (!dispatch && !mountFrame()) return NO;
  BOOL ran = NO;
  if (peach_value_take_changed(_core, 1)) {
    [self invoke:"peachSampleValues" count:0 args:nullptr];
    ran = YES;
  }
  if (dispatch || peach_core_pending_events(_core)) {
    if (mountFrame()) {
      if (_frameEvents.dispatch) {
        const auto delivery = resizeRequested ? FrameDelivery::resize : FrameDelivery::events;
        const JSValueRef keyboard = _frameEvents.keyboard;
        [self callNativeCallback:_frameEvents.dispatch count:1 args:&keyboard
                     frameDelivery:delivery];
      }
      [self wakeIfNeeded];
    }
    ran = YES;
  }
  if (peach_value_take_changed(_core, 1)) {
    [self invoke:"peachSampleValues" count:0 args:nullptr];
    ran = YES;
  }
  return ran;
}

- (void)flushReactWork {
  if (_frameEvents.flush) [self callNativeCallback:_frameEvents.flush count:0 args:nullptr];
  [self wakeIfNeeded];
}

- (void)flushFrame:(double)time {
  [self advanceFrame:time];
}

- (void)frame:(double)time refreshInterval:(double)refreshInterval {
  if (!_loop) return;
  const double start = PeachProfilerActive ? CACurrentMediaTime() : 0;
  peach::host::loopFrame(_loop, time, refreshInterval);
  if (start) PeachProfilerRecordHostFrame(start, CACurrentMediaTime());
}

- (void)collectIdleHeap {
  NSAssert(NSThread.isMainThread, @"the javascript heap belongs to main");
  if (_embedded) bun_embed_collect_idle();
}
- (void)collectRetiredHeap {
  if (_core) peach_core_impl::painterPurgeTextCaches(_core);
  if (_embedded) bun_embed_collect_full();
  malloc_zone_pressure_relief(nullptr, 0);
}

- (void)memoryWarning {
  __weak PeachJSC* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachJSC* owner = weakSelf;
    if (!owner || !owner->_core) return;
    if (owner->_context) [owner invoke:"peachMemoryWarning" count:0 args:nullptr];
    [owner collectRetiredHeap];
  });
}

- (void)didMount {
  // a launch into the background, for a background task, starts hidden
  if (UIApplication.sharedApplication.applicationState == UIApplicationStateBackground) [self appStateChanged:nil];
  _keyboard.window = self.mount.window;
  [_keyboard bindCore:_core root:self.mount.rootView];
  if (!_keyboard.mount) {
    __weak PeachJSC* weakSelf = self;
    _keyboard.mount = ^(CAPropertyAnimation* motion) {
      PeachJSC* owner = weakSelf;
      PeachMount* mount = owner.mount;
      if (!owner || !owner->_core || !mount) return;
      // keyboard values are already committed. mount them in UIKit's animation,
      // then deliver pending app and scroll events through the regular frame.
      mount.keyboardMotion = motion;
      const peach_status status = [mount update:owner->_core surface:owner.surface reason:"keyboard animation"];
      mount.keyboardMotion = nil;
      if (status != PEACH_OK) [NSException raise:NSInternalInconsistencyException format:@"the core could not mount the keyboard frame"];
      if (owner->_overlaysKeyboard) {
        const CGRect frame = owner->_keyboard.frame;
        JSContextRef context = owner->_context;
        JSValueRef values[] = {JSValueMakeNumber(context, frame.origin.x), JSValueMakeNumber(context, frame.origin.y),
          JSValueMakeNumber(context, frame.size.width), JSValueMakeNumber(context, frame.size.height)};
        [owner invoke:"peachVirtualKeyboardGeometry" count:4 args:values];
      }
      if (owner.onWake) owner.onWake();
    };
  }
  if (_measurements.empty()) return;
  std::vector<uint32_t> ready;
  for (const auto& [id, measurement] : _measurements) ready.push_back(id);
  __weak PeachJSC* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachJSC* owner = weakSelf;
    if (!owner) return;
    for (uint32_t id : ready) {
      const auto found = owner->_measurements.find(id);
      if (found == owner->_measurements.end()) continue;
      const auto measurement = found->second;
      owner->_measurements.erase(found);
      NSDictionary* geometry = [owner.mount geometryForNode:measurement.node];
      JSValueRef value = geometry ? nativeValue(owner->_context, geometry) : JSValueMakeNull(owner->_context);
      [owner callNativeCallback:measurement.callback count:1 args:&value];
      JSValueUnprotect(owner->_context, measurement.callback);
    }
  });
}

- (double)nextFrame:(double)time {
  if (!_core || !_surface) return NAN;
  if (peach::host::loopHasFrameCallbacks(_loop) || peach_value_take_changed(_core, 0)) return time;
  double deadline = NAN;
  if (peach_mount_next_frame(_core, _surface, time, &deadline) != PEACH_OK)
    [NSException raise:NSInternalInconsistencyException format:@"the core frame clock is invalid"];
  return deadline;
}

- (NSString*)unsettled:(BOOL)images {
  return @(peach::host::unsettled(_core, _surface, _loop, images).c_str());
}

- (double)nextTask {
  return _loop ? CACurrentMediaTime() * 1000 + peach::host::loopNextRuntimeDelay(_loop) : NAN;
}

- (BOOL)key:(const peach_key_event*)key {
  if (!_context) return NO;
  uint32_t handled = 0;
  _appCalled = NO;
  if (peach_input_key(_core, _surface, key, &handled) != PEACH_OK) return NO;
  if (_appCalled) [self tick:CACurrentMediaTime() * 1000];
  return handled != 0;
}

- (void)focus:(peach_node)node origin:(peach_focus_origin)origin {
  if (!_context || peach_focus_current(_core, _surface, nullptr) == node) return;
  peach_focus_change change{};
  _appCalled = NO;
  if (peach_focus_set(_core, _surface, node, origin, &change) != PEACH_OK) return;
  if (_appCalled) [self tick:CACurrentMediaTime() * 1000];
}

- (BOOL)closeRequest {
  if (!_context) return NO;
  uint32_t handled = 0;
  _appCalled = NO;
  if (peach_input_close_request(_core, _surface, &handled) != PEACH_OK) return NO;
  if (_appCalled) [self tick:CACurrentMediaTime() * 1000];
  return handled != 0;
}

- (void)pointers:(peach_pointer_phase)phase points:(const peach_pointer_point*)points count:(size_t)count
           time:(double)time hits:(const peach_node*)hits delaysContentTouches:(const uint8_t*)delaysContentTouches {
  if (!_context) return;
  const auto revision = _commitRevision;
  peach_mount_input_pointers(_core, _surface, phase, points, count, time, hits, delaysContentTouches);
  // a pan driving a bound value can move a view without posting any javascript event.
  bool mountValues = false;
  if (phase == PEACH_POINTER_MOVE) {
    const peach_core_impl::SurfaceScope scope(_core, _surface);
    mountValues = scope && peach_core_impl::valuesPending(_core);
    if (mountValues) {
      if (const auto status = peach_value_flush(_core); status != PEACH_OK)
        [self report:@"the core could not commit gesture values" status:status];
    }
  }
  if (phase != PEACH_POINTER_MOVE || peach_core_pending_events(_core)) [self tick:time];
  if (!_jsDepth && (mountValues || revision != _commitRevision) && self.onInputMount) self.onInputMount();
}

- (void)viewTouches:(peach_touch_phase)phase points:(const peach_pointer_point*)points count:(size_t)count time:(double)time {
  if (!_context) return;
  const auto revision = _commitRevision;
  uint32_t beganContentGesture = 0;
  peach_mount_input_view_touches(_core, _surface, phase, points, count, time, &beganContentGesture);
  if (beganContentGesture) [self invoke:"peachFlushContentPress" count:0 args:nullptr];
  if (beganContentGesture || peach_core_pending_events(_core)) [self tick:time];
  if (!_jsDepth && (beganContentGesture || revision != _commitRevision) && self.onInputMount)
    self.onInputMount();
}

- (void)dealloc {
  if (_core) _core->services.request_frame = nullptr;
  [_passkeys close];
  peach::host::loopDestroy(_loop);
  PeachProfilerDetachRuntime(_context, _core);
  [NSNotificationCenter.defaultCenter removeObserver:self];
  for (PeachDevSocket* socket in _sockets.allValues) [socket close:1001 reason:@"host closed"];
  if (_function) JSObjectSetPrivate(_function, nullptr);
  if (_commitFunction) JSObjectSetPrivate(_commitFunction, nullptr);
  if (_createWorld) JSObjectSetPrivate(_createWorld, nullptr);
  if (_startWorldRenderer) JSObjectSetPrivate(_startWorldRenderer, nullptr);
  if (_commitBufferGuard) JSValueUnprotect(_context, _commitBufferGuard);
  if (_diagnosticCommitFunction) JSObjectSetPrivate(_diagnosticCommitFunction, nullptr);
  if (_journalReactFunction) JSObjectSetPrivate(_journalReactFunction, nullptr);
  if (_core) peach::core_calls::detach(_core);
  for (const auto& [id, measurement] : _measurements) JSValueUnprotect(_context, measurement.callback);
#if PEACH_NATIVE_SQLITE
  opsqlite::invalidate(_sqliteGeneration);
#endif
  if (_dispatcher) _dispatcher->close();
  if (_gpuAPI) {
#if PEACH_NATIVE_WEBGPU
    PeachWebGPUClose(_context);
#endif
    JSValueUnprotect(_context, _gpuAPI);
  }
  [_keyboard bindCore:nullptr root:nil];
  for (auto& [node, view] : _hybridViews) view.drop();
  _hybridViews.clear();
  _nitro.reset();
#if PEACH_NATIVE_MARKDOWN
  _markdown = nil;
#endif
  [self.mount bindCore:nullptr];
  self.mount = nil;
  peachCloseValues(_context);
  [_images close];
  PeachCloseGestures(self);
  if (_core) peach_core_destroy(_core);
  _text = nil;
  if (_viewTransitionDone) JSValueUnprotect(_context, _viewTransitionDone);
  if (_context) {
    _frameEvents.clear(_context);
    _observerDelivery.clear(_context);
    _nodeEvents.clear(_context);
    _scrollReports.clear(_context);
    for (const auto& reports : _tableReports)
      for (const auto& entry : reports) JSValueUnprotect(_context, entry.second.callback);
    JSGlobalContextRelease(_context);
  }
  if (_embedded) bun_embed_destroy();
}
@end

void OneNativeSourceSendEvent(NSString* channel, NSString* arguments) {
  [NSNotificationCenter.defaultCenter postNotificationName:@"OneNativeSourceEvent"
    object:nil userInfo:@{@"channel": channel, @"arguments": arguments}];
}
