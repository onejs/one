#include "../../native/core/containers/desktop_record.h"
#import "PeachMacNavigation.h"
#include "../../native/core/peach_core_controls.h"
#import "PeachMac.h"
#include "../native/PeachHostLoop.h"
#include "../native/Unsettled.h"
#include "../apple/LayerAnimating.h"
#include "../peach_core_vector.h"
#import "PeachMacText.h"
#include "../closure/inline-text.h"
#import "PeachMacImage.h"
#import "PeachMacDevLoader.h"
#import "../apple/PeachLanguageModel.h"
#include "../apple/PeachAppleAsync.h"
#import "../apple/PeachPasskeys.h"
#if PEACH_NATIVE_WEBGPU
#include "../gpu/webgpu_jsc.h"
#endif
#import "../ios/PeachWebView.h"
#if PEACH_NATIVE_MARKDOWN
#import "../ios/PeachMarkdown.h"
#endif
#if PEACH_NATIVE_DRAWING
#import "../apple/PeachDrawing.h"
#include "../native/jsi/JscRuntime.h"
#endif
#include "../core/core.h"
#include "../mount/PeachMeasurement.h"
#include "../value/jsc.h"
#include "../native/JscFontTypography.h"
#include "../peach_core_closure.h"
#include "../peach_core_focus.h"
#include "../mount/stream.h"
#import "PeachMacKeys.h"
#import "PeachMacTextInput.h"
#include "../peach_core_gesture.h"
#include "../peach_core_image.h"
#include "../peach_core_list.h"
#include "../peach_core_mount.h"
#include "../paint/record.h"
#import <CoreText/CoreText.h>
#import <LocalAuthentication/LocalAuthentication.h>
#include "../ios/PeachCommit.h"
#include "../peach_core_css.h"
#include "../core/bridge-records.h"
#include "../../native/core/peach_core_scroll.h"
#include "../peach_core_accessibility.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <dlfcn.h>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include "../core/calls.h"
#include "../native/JscApiLock.h"
#include "../native/JscCoreCalls.h"
#include "../native/JscEventObjects.h"
#include "../native/BunContext.h"
#include "../native/PeachNitro.h"
#include "../native/VirtualViewTracker.h"
#include "../native/PeachAssets.h"
#include "../native/PeachDispatcher.h"
#if PEACH_APP_NATIVE_MODULES
#include "PeachMacModules.h"
#endif
#import "PeachMacSwift.h"
#if PEACH_APP_SWIFT_PACKAGES
#import "PeachMacSwiftEvents.h"
#endif

namespace {
// drops the surface's open transaction, as the app's abandon would
void abandon(peach_core* core, peach_surface surface) {
  peach::core_calls::Value none;
  peach::core_calls::call(core, surface, uint32_t(PeachCoreOp::abandon), {}, none);
}
struct Measurement {
  peach_node node;
  JSObjectRef callback;
};
std::unordered_map<std::string, std::array<double, 4>>& macSystemColorCache() {
  static auto* colorCache = new std::unordered_map<std::string, std::array<double, 4>>();
  return *colorCache;
}
uint32_t resolveMacSystemColor(const char* keyword, size_t length, uint32_t dark,
    uint32_t traits, double rgba[4]) {
  const bool highContrast = (traits & PEACH_CSS_COLOR_HIGH_CONTRAST) != 0;
  std::string cacheKey;
  cacheKey.reserve(length + 3);
  cacheKey.push_back(dark ? '1' : '0');
  cacheKey.push_back(highContrast ? '1' : '0');
  cacheKey.push_back(':');
  cacheKey.append(keyword, length);
  auto& colorCache = macSystemColorCache();
  if (auto found = colorCache.find(cacheKey); found != colorCache.end()) {
    std::copy_n(found->second.data(), 4, rgba);
    return 1;
  }
  NSString* name = [[NSString alloc] initWithBytes:keyword length:length encoding:NSUTF8StringEncoding];
  static NSDictionary<NSString*, NSColor*>* const colors = @{
    @"-apple-system-label": NSColor.labelColor,
    @"-apple-system-secondary-label": NSColor.secondaryLabelColor,
    @"-apple-system-tertiary-label": NSColor.tertiaryLabelColor,
    @"-apple-system-text": NSColor.textColor,
    @"-apple-system-placeholder-text": NSColor.placeholderTextColor,
    @"-apple-system-separator": NSColor.separatorColor,
    @"-apple-system-background": NSColor.textBackgroundColor,
    @"-apple-system-secondary-background": NSColor.controlBackgroundColor,
    @"-apple-system-tertiary-background": NSColor.windowBackgroundColor,
    @"-apple-system-grouped-background": NSColor.windowBackgroundColor,
    @"-apple-system-secondary-grouped-background": NSColor.controlBackgroundColor,
    @"-apple-system-tertiary-fill": NSColor.quaternaryLabelColor,
    @"-apple-system-control-background": NSColor.controlBackgroundColor,
    @"-apple-system-window-background": NSColor.windowBackgroundColor,
    @"-apple-system-selected-content-background": NSColor.selectedContentBackgroundColor,
    @"-apple-system-unemphasized-selected-content-background": NSColor.unemphasizedSelectedContentBackgroundColor,
    @"-apple-system-alternate-selected-control-text": NSColor.alternateSelectedControlTextColor,
    @"-apple-system-blue": NSColor.systemBlueColor,
    @"-apple-system-cyan": NSColor.systemCyanColor,
    @"-apple-system-gray": NSColor.systemGrayColor,
    @"-apple-system-gray-3": NSColor.tertiaryLabelColor,
    @"-apple-system-green": NSColor.systemGreenColor,
    @"-apple-system-indigo": NSColor.systemIndigoColor,
    @"-apple-system-orange": NSColor.systemOrangeColor,
    @"-apple-system-pink": NSColor.systemPinkColor,
    @"-apple-system-purple": NSColor.systemPurpleColor,
    @"-apple-system-red": NSColor.systemRedColor,
    @"-apple-system-teal": NSColor.systemTealColor,
    @"-apple-system-yellow": NSColor.systemYellowColor,
  };
  NSColor* color = colors[name];
  if (!color) return 0;
  NSAppearance* appearance = [NSAppearance appearanceNamed:dark
    ? (highContrast ? NSAppearanceNameAccessibilityHighContrastDarkAqua : NSAppearanceNameDarkAqua)
    : (highContrast ? NSAppearanceNameAccessibilityHighContrastAqua : NSAppearanceNameAqua)];
  __block NSColor* resolved;
  [appearance performAsCurrentDrawingAppearance:^{
    resolved = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
  }];
  if (!resolved) return 0;
  [resolved getRed:rgba green:rgba + 1 blue:rgba + 2 alpha:rgba + 3];
  colorCache.emplace(std::move(cacheKey), std::array<double, 4>{rgba[0], rgba[1], rgba[2], rgba[3]});
  return 1;
}
uint32_t resolveMacSystemFont(const char* keyword, size_t length, uint32_t, double sizeWeight[2]) {
  static NSDictionary<NSString*, NSFontTextStyle>* const styles = @{
    @"-apple-system-body": NSFontTextStyleBody, @"-apple-system-headline": NSFontTextStyleHeadline,
    @"-apple-system-subheadline": NSFontTextStyleSubheadline, @"-apple-system-footnote": NSFontTextStyleFootnote,
    @"-apple-system-caption1": NSFontTextStyleCaption1, @"-apple-system-caption2": NSFontTextStyleCaption2,
    @"-apple-system-title1": NSFontTextStyleTitle1, @"-apple-system-title2": NSFontTextStyleTitle2,
    @"-apple-system-title3": NSFontTextStyleTitle3,
  };
  NSString* name = [[NSString alloc] initWithBytes:keyword length:length encoding:NSUTF8StringEncoding];
  NSFontTextStyle style = name ? styles[name] : nil;
  if (!style) return 0;
  NSFont* font = [NSFont preferredFontForTextStyle:style options:@{}];
  NSDictionary* traits = CFBridgingRelease(CTFontCopyTraits((__bridge CTFontRef)font));
  const double weight = [traits[(__bridge NSString*)kCTFontWeightTrait] doubleValue];
  const CGFloat weights[] = {NSFontWeightUltraLight, NSFontWeightThin, NSFontWeightLight,
    NSFontWeightRegular, NSFontWeightMedium, NSFontWeightSemibold, NSFontWeightBold,
    NSFontWeightHeavy, NSFontWeightBlack};
  const auto nearest = std::min_element(std::begin(weights), std::end(weights), [weight](CGFloat a, CGFloat b) {
    return std::abs(a - weight) < std::abs(b - weight);
  });
  sizeWeight[0] = font.pointSize;
  sizeWeight[1] = 100 * (nearest - weights + 1);
  return 1;
}
NSDictionary* rect(peach_rect frame) {
  return @{@"x": @(frame.x), @"y": @(frame.y), @"width": @(frame.width), @"height": @(frame.height)};
}
NSString* string(JSContextRef context, JSValueRef value) {
  JSStringRef text = JSValueToStringCopy(context, value, nullptr);
  NSString* result = [[NSString alloc] initWithCharacters:JSStringGetCharactersPtr(text) length:JSStringGetLength(text)];
  JSStringRelease(text);
  return result;
}
JSValueRef text(JSContextRef context, NSString* value) {
  NSData* bytes = [value dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
  JSStringRef source = JSStringCreateWithCharacters(static_cast<const JSChar*>(bytes.bytes), bytes.length / sizeof(JSChar));
  JSValueRef result = JSValueMakeString(context, source);
  JSStringRelease(source);
  return result;
}
JSValueRef nativeValue(JSContextRef context, id value) {
  if (!value) return JSValueMakeUndefined(context);
  if (value == NSNull.null) return JSValueMakeNull(context);
  if ([value isKindOfClass:NSString.class]) return text(context, value);
  if ([value isKindOfClass:NSNumber.class]) return CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()
    ? JSValueMakeBoolean(context, [value boolValue]) : JSValueMakeNumber(context, [value doubleValue]);
  const BOOL array = [value isKindOfClass:NSArray.class];
  JSObjectRef object = array ? JSObjectMakeArray(context, 0, nullptr, nullptr) : JSObjectMake(context, nullptr, nullptr);
  JSValueProtect(context, object);
  if (array) {
    unsigned index = 0;
    for (id item in value) JSObjectSetPropertyAtIndex(context, object, index++, nativeValue(context, item), nullptr);
  } else for (NSString* key in value) {
    JSStringRef name = JSStringCreateWithUTF8CString(key.UTF8String);
    JSObjectSetProperty(context, object, name, nativeValue(context, value[key]), kJSPropertyAttributeNone, nullptr);
    JSStringRelease(name);
  }
  JSValueUnprotect(context, object);
  return object;
}
id foundationValue(JSContextRef context, JSValueRef value) {
  if (JSValueIsNull(context, value) || JSValueIsUndefined(context, value)) return NSNull.null;
  if (JSValueIsString(context, value)) return string(context, value);
  if (JSValueIsBoolean(context, value)) return @(JSValueToBoolean(context, value));
  if (JSValueIsNumber(context, value)) return @(JSValueToNumber(context, value, nullptr));
  JSStringRef json = JSValueCreateJSONString(context, value, 0, nullptr);
  if (!json) return NSNull.null;
  NSString* source = [[NSString alloc] initWithCharacters:JSStringGetCharactersPtr(json) length:JSStringGetLength(json)];
  JSStringRelease(json);
  return [NSJSONSerialization JSONObjectWithData:[source dataUsingEncoding:NSUTF8StringEncoding] options:NSJSONReadingFragmentsAllowed error:nil];
}
}


// the dom dispatches the click and reconciles checkedness after its handlers run.
@interface PeachMacCheckable : NSButton
@end
@implementation PeachMacCheckable
- (NSView*)hitTest:(NSPoint)point { return nil; }
- (BOOL)acceptsFirstResponder { return NO; }
@end

@interface PeachMacSDKView : NSObject
+ (NSView*)takeView:(NSInteger)viewID;
@end

@implementation PeachMacRuntime {
  peach::jsc::NodeEventListeners _nodeEvents;
  peach::jsc::FrameEventCallbacks _frameEvents;
  peach::jsc::ObserverDelivery _observerDelivery;
  __weak PeachMacRuntime* _shared;
  BOOL _secondary;
  NSHashTable<PeachMacRuntime*>* _windows;
  NSMutableDictionary<NSNumber*, dispatch_block_t>* _imageLoads;
  JSObjectRef _windowCallbacks;
  LAContext* _localAuthentication;
  PeachPasskeys* _passkeys;
  JSObjectRef _localAuthenticationCallback;
  peach_device _device;
  NSView* _root;
  NSString* _routeRequests;
  NSString* _portalFrames;
  JSObjectRef _function, _commitFunction, _commitBufferGuard;
  PeachCommitStream* _commitStream;
  JSObjectRef _gpuAPI;
  uint32_t _nextCallback;
  std::map<uint32_t, Measurement> _measurements;
  peach::native::VirtualViewTracker _virtualViews;
  BOOL _requested;
  BOOL _liveResize;
  BOOL _syncingResize;
  BOOL _deviceJsDirty;
  bool _resizeObservationsPending;
  NSMutableArray* _appObservers;
  id _accessibilityObserver;
  id _inputMonitor;
  BOOL _nativeTextPointer;
  NSMutableDictionary<NSNumber*, NSEvent*>* _heldWheels;
  NSMutableDictionary<NSNumber*, NSNumber*>* _appKitViews;
  double _magnifyScale;
  std::shared_ptr<peach::MainDispatcher> _dispatcher;
  std::unique_ptr<facebook::jsi::Runtime> _nativeRuntime;
#if PEACH_NATIVE_MARKDOWN
  PeachMarkdown* _markdown;
#endif
#if PEACH_APP_SWIFT_PACKAGES
  id _swiftEvents;
#endif
}
- (void)observeTextPointer:(NSEvent*)event {
  if (!_surface || event.window != _root.window) return;
  const NSPoint point = [_root convertPoint:event.locationInWindow fromView:nil];
  peach_pointer_phase phase;
  if (event.type == NSEventTypeLeftMouseDown) {
    if (_nativeTextPointer)
      peach_input_pointer(_core, _surface, PEACH_POINTER_CANCEL, 1, point.x, point.y, event.timestamp * 1000);
    NSPoint parentPoint = [_root.superview convertPoint:event.locationInWindow fromView:nil];
    _nativeTextPointer = [PeachMacTextInput containsView:[_root hitTest:parentPoint]];
    phase = PEACH_POINTER_DOWN;
  } else {
    // appkit owns the drag once a press in the editor starts moving.
    phase = event.type == NSEventTypeLeftMouseUp ? PEACH_POINTER_UP : PEACH_POINTER_CANCEL;
  }
  if (!_nativeTextPointer) return;
  if (phase != PEACH_POINTER_DOWN) _nativeTextPointer = NO;
  peach_input_pointer(_core, _surface, phase, 1, point.x, point.y, event.timestamp * 1000);
  if (_wake) _wake();
}
- (BOOL)handleKey:(NSEvent*)event {
  if (!_surface || !_context) return NO;
  NSWindow* window = event.window ?: (NSApp.keyWindow ?: NSApp.mainWindow);
  if (!window || (window != _root.window && ![_mount presentsWindow:window])) return NO;
  if (PeachMacLookUpKey(event, window)) return YES;
  const auto key = PeachMacKeyFor(event.keyCode);
  const BOOL flagsChanged = event.type == NSEventTypeFlagsChanged;
  if (flagsChanged && !key.side) return NO;
  const NSEventModifierFlags flags = event.modifierFlags;
  const bool down = flagsChanged ? (flags & key.side) != 0 : event.type == NSEventTypeKeyDown;
  NSString* name = key.name;
  if (!name) {
    NSString* characters = event.characters;
    if (!characters.length || (flags & NSEventModifierFlagControl)) characters = event.charactersIgnoringModifiers;
    name = characters.length ? characters : @"Unidentified";
  }
  id<NSTextInputClient> editor = (id)window.firstResponder;
  const BOOL composing = [editor respondsToSelector:@selector(hasMarkedText)] && editor.hasMarkedText;
  const char* utf8 = name.UTF8String;
  const peach_key_event input{down ? PEACH_KEY_DOWN : PEACH_KEY_UP,
    PeachMacKeyModifiers(flags), uint32_t(event.type == NSEventTypeKeyDown && event.isARepeat), uint32_t(composing),
    utf8, strlen(utf8), key.code, strlen(key.code), event.timestamp * 1000};
  uint32_t handled = 0;
  if (peach_input_key(_core, _surface, &input, &handled) != PEACH_OK) return NO;
  if (_wake) _wake();
  return handled != 0;
}
- (BOOL)holdsWheel:(NSEvent*)event {
  // chromium sends no wheel event for a phase that only ends or may begin a gesture
  const NSEventPhase silent = NSEventPhaseEnded | NSEventPhaseCancelled | NSEventPhaseMayBegin;
  if (!_surface || event.window != _root.window || ((event.phase | event.momentumPhase) & silent)) return NO;
  const NSPoint point = [_root convertPoint:event.locationInWindow fromView:nil];
  if (!NSPointInRect(point, _root.bounds)) return NO;
  // chromium's deltas: a trackpad's points, or 40 for each line of a wheel
  const BOOL precise = event.hasPreciseScrollingDeltas;
  const double dx = precise ? event.scrollingDeltaX : event.deltaX * 40;
  const double dy = precise ? event.scrollingDeltaY : event.deltaY * 40;
  uint32_t held = (event.modifierFlags & NSEventModifierFlagControl) ? PEACH_WHEEL_PINCH_DELTA_FLAG : 0u;
  const auto result = peach_input_wheel(_core, _surface, point.x, point.y, -dx, -dy, event.timestamp * 1000, &held);
  if (result != PEACH_WHEEL_PASSED && _wake) _wake();
  if (result == PEACH_WHEEL_PREVENTED) return YES;
  if (result != PEACH_WHEEL_HELD) return NO;
  _heldWheels[@(held)] = event;
  return YES;
}
- (BOOL)handleMagnify:(NSEvent*)event {
  if (!_surface || event.window != _root.window) return NO;
  const NSPoint point = [_root convertPoint:event.locationInWindow fromView:nil];
  if (!NSPointInRect(point, _root.bounds)) return NO;
  int phase = 1;
  if (event.phase == NSEventPhaseBegan) {
    _magnifyScale = 1.0;
    phase = 0;
  } else if (event.phase == NSEventPhaseEnded || event.phase == NSEventPhaseCancelled) {
    phase = 2;
  } else if (_magnifyScale <= 0.0) {
    _magnifyScale = 1.0;
  }
  _magnifyScale = std::max(0.01, _magnifyScale * (1.0 + event.magnification));
  const double scale = _magnifyScale;
  if (phase == 2) _magnifyScale = 1.0;
  uint32_t held = PEACH_WHEEL_MAGNIFY_FLAG | uint32_t(phase);
  const auto result = peach_input_wheel(_core, _surface, point.x, point.y, scale, 0.0,
                                        event.timestamp * 1000, &held);
  if (result != PEACH_WHEEL_PASSED && _wake) _wake();
  return result == PEACH_WHEEL_PREVENTED;
}
- (PeachMacRuntime*)windowForSurface:(peach_surface)surface {
  if (surface && surface == _surface) return self;
  for (PeachMacRuntime* window in _windows)
    if (window.surface == surface) return window;
  return nil;
}

- (instancetype)initWithRoot:(NSView*)root runtime:(PeachMacRuntime*)runtime {
  if ((self = [super init])) {
    _secondary = YES;
    _shared = runtime;
    _core = runtime.core;
    _context = runtime.context;
    _mount = [[PeachMacMount alloc] initWithRoot:root core:_core];
    __weak PeachMacRuntime* weakMount = self;
    _mount.requestFrame = ^{ void (^wake)(void) = weakMount.wake; if (wake) wake(); };
    _mount.text = runtime.mount.text;
    [runtime->_windows addObject:self];
    [self installWindow:root];
  }
  return self;
}

- (void)loadImage:(peach_resource)resource address:(NSString*)address data:(NSData*)data {
  __weak PeachMacRuntime* weak = self;
  dispatch_block_t cancel = [PeachMacImageStore.shared load:address data:data
      done:^(NSData* bytes, PeachMacDecodedImage* decoded) {
    PeachMacRuntime* host = weak;
    if (!host || !host->_core) return;
    [host->_imageLoads removeObjectForKey:@(resource)];
    [host.mount image:resource data:bytes decoded:decoded.image pixelSize:decoded.pixelSize];
  }];
  if (cancel) _imageLoads[@(resource)] = cancel;
}

- (instancetype)initWithRoot:(NSView*)root {
  if ((self = [super init])) {
    _root = root;
    _windows = [NSHashTable weakObjectsHashTable];
    _imageLoads = [NSMutableDictionary dictionary];
    peach_host_services services{}; services.user = (__bridge void*)self;
    services.now_ms = [](void*) { return CACurrentMediaTime() * 1000; };
    services.request_frame = [](void* user, peach_surface surface) {
      PeachMacRuntime* owner = (__bridge PeachMacRuntime*)user;
      PeachMacRuntime* window = [owner windowForSurface:surface];
      if (!window) return;
      window->_requested = YES;
      if (window.wake) window.wake();
    };
    services.load_resource = [](void* user, peach_resource resource, const char* url, size_t len) {
      PeachMacRuntime* owner = (__bridge PeachMacRuntime*)user;
      NSString* address = [[NSString alloc] initWithBytes:url length:len encoding:NSUTF8StringEncoding];
      // blob urls name bytes held by the javascript runtime, which reads them
      if ([address hasPrefix:@"blob:"]) {
        __weak PeachMacRuntime* weak = owner;
        dispatch_async(dispatch_get_main_queue(), ^{
          PeachMacRuntime* host = weak;
          if (!host || !host->_context || !peach_core_impl::resourceOf(host->_core, resource)) return;
          peach::JscApiLock lock(host->_context);
          [host callGlobal:"peachLoadBlob" arguments:@[@(resource), address]];
        });
        return;
      }
      [owner loadImage:resource address:address data:nil];
    };
    if (peach_core_create(&services, &_core) != PEACH_OK) return nil;
    peach_core_resource_canceller(_core, [](void* user, peach_resource resource) {
      PeachMacRuntime* owner = (__bridge PeachMacRuntime*)user;
      dispatch_block_t cancel = owner->_imageLoads[@(resource)];
      [owner->_imageLoads removeObjectForKey:@(resource)];
      if (cancel) cancel();
    }, services.user);
    _core->hostPlacement = [core = _core](peach_node node, double& x, double& y) {
      if (!NSThread.isMainThread) return false;
      PeachMacRuntime* owner = (__bridge PeachMacRuntime*)core->services.user;
      PeachMacRuntime* window = [owner windowForSurface:core->active->surface];
      NSPoint origin;
      if (![window.mount tableRow:node origin:&origin]) return false;
      x = origin.x;
      y = origin.y;
      return true;
    };
    peach::core_calls::attach(_core, {
      (__bridge void*)self,
      [](void* user, const peach::core_calls::Value& function, std::span<const peach::core_calls::Value> args,
          peach::core_calls::Value& result) {
        PeachMacRuntime* owner = (__bridge PeachMacRuntime*)user;
        peach::JscApiLock lock(owner->_context);
        JSValueRef error = nullptr;
        const bool ran = peach::jsc::invokeHeld(owner->_context, function, args, result, &error);
        if (error) [owner report:error];
        return ran;
      },
      [](void*, std::string_view selection) {
        [NSPasteboard.generalPasteboard clearContents];
        [NSPasteboard.generalPasteboard setString:[[NSString alloc] initWithBytes:selection.data()
            length:selection.size() encoding:NSUTF8StringEncoding] forType:NSPasteboardTypeString];
      },
      nullptr,
      nullptr,
      nullptr,
      // the window draws text with Core Text, which takes the face before the core records its family
      [](void*, std::span<const uint8_t> bytes) {
        NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
        CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
        CGFontRef font = provider ? CGFontCreateWithDataProvider(provider) : nullptr;
        const bool registered = font && CTFontManagerRegisterGraphicsFont(font, nullptr);
        if (font) CGFontRelease(font);
        if (provider) CGDataProviderRelease(provider);
        return registered;
      },
    });
    peach_core_impl::painterHostDrawsInlineGlyphs(_core);
    peach_css_platform_fonts(_core, resolveMacSystemFont, 0);
    [self accessibilityPreferencesChanged];
    _mount = [[PeachMacMount alloc] initWithRoot:root core:_core];
    __weak PeachMacRuntime* weakMount = self;
    _mount.requestFrame = ^{ void (^wake)(void) = weakMount.wake; if (wake) wake(); };
    _mount.text = [[PeachMacText alloc] initWithCore:_core];
    if (!_mount.text) return nil;
    peach_leaf_measurer leaves{}; leaves.user = (__bridge void*)self;
    leaves.measure = [](void* user, peach_node node, double width, peach_measure_mode widthMode,
      double height, peach_measure_mode heightMode, double* outWidth, double* outHeight) {
      if (widthMode == PEACH_MEASURE_EXACTLY && heightMode == PEACH_MEASURE_EXACTLY) {
        *outWidth = width;
        *outHeight = height;
        return PEACH_OK;
      }
      PeachMacRuntime* owner = (__bridge PeachMacRuntime*)user;
      PeachMacRuntime* window = [owner windowForSurface:peach_core_impl::nodeSurface(owner.core, node)];
      CGSize size = [window.mount measure:node];
      *outWidth = peach::clampMeasure(size.width, width, widthMode);
      *outHeight = peach::clampMeasure(size.height, height, heightMode);
      return PEACH_OK;
    };
    if (peach_core_set_leaf_measurer(_core, &leaves) != PEACH_OK) return nil;
    static const char* const arguments[] = {"one-mac", nullptr};
    if (setenv("BUN_JSC_useJIT", "false", 1) != 0) return nil;
    _context = peach::createBunContext(1, arguments);
    if (!_context) return nil;
    JSGlobalContextRetain(_context);
    // the engine is linked without webassembly, and libraries look for the global before they use it
    JSStringRef wasm = JSStringCreateWithUTF8CString("WebAssembly");
    JSObjectDeleteProperty(_context, JSContextGetGlobalObject(_context), wasm, nullptr);
    JSStringRelease(wasm);
    peachInstallValues(_context, _core, PeachMacTextOutline);
    __weak PeachMacRuntime* weak = self;
    _accessibilityObserver = [NSWorkspace.sharedWorkspace.notificationCenter
      addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
      object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*) {
        [weak accessibilityPreferencesChanged];
      }];
    _dispatcher = std::make_shared<peach::MainDispatcher>([](const char* message) {
      fprintf(stderr, "Mac native module: %s\n", message);
    }, [weak](bool) { [weak runTasks]; });
    try {
      _nativeRuntime = peach::createNitroRuntime(_context, _dispatcher);
#if PEACH_APP_NATIVE_MODULES
      peach::installMacModules(*_nativeRuntime, root, [] { PeachMacReloadDev(); });
#endif
    }
    catch (const std::exception& error) {
      fprintf(stderr, "Mac native runtime initialization failed: %s\n", error.what());
      return nil;
    }
    JSStringRef name = JSStringCreateWithUTF8CString("One");
    JSGlobalContextSetName(_context, name); JSStringRelease(name);
    JSGlobalContextSetInspectable(_context, true);
    _commitBufferGuard = peachCommitBufferGuard(_context);
    if (!_commitBufferGuard) return nil;
    JSValueProtect(_context, _commitBufferGuard);
    [self installWindow:root];
    [self setGlobal:@"__peachCall" value:_function];
    [self setGlobal:@"__peachCommit" value:_commitFunction];
    const peach_gesture_host gestures{(__bridge void*)self, nullptr,
      [](void* user, peach_recognizer recognizer, peach_pointer_phase phase,
         const peach_gesture_pointer* points, size_t count, double, uint32_t contentTouch) {
        PeachMacRuntime* owner = (__bridge PeachMacRuntime*)user;
        JSContextRef context = owner.context;
        peach::JscApiLock lock(context);
        peach::jsc::gesturePointers(context, recognizer, phase, points, count, contentTouch,
            [&](const char* name, size_t length, const JSValueRef* args) {
              [owner invoke:name count:length args:args];
            });
      }};
    peach_core_set_gesture_host(_core, &gestures);
#if PEACH_APP_SWIFT_PACKAGES
    _swiftEvents = [NSNotificationCenter.defaultCenter addObserverForName:PeachMacSwiftEvent
      object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* event) {
        PeachMacRuntime* owner = weak;
        if (!owner.context) return;
        NSData* json = [event.userInfo[@"arguments"] dataUsingEncoding:NSUTF8StringEncoding];
        NSArray* args = [NSJSONSerialization JSONObjectWithData:json options:0 error:nil];
        if (![args isKindOfClass:NSArray.class]) return;
        peach::JscApiLock lock(owner.context);
        JSValueRef values[] = {text(owner.context, @"RCTDeviceEventEmitter"), text(owner.context, @"emit"),
          nativeValue(owner.context, @[event.userInfo[@"channel"], args])};
        [owner invoke:"__peachCallJSModule" count:3 args:values];
      }];
#endif
  }
  return self;
}
- (void)installWindow:(NSView*)root {
  _root = root;
  _heldWheels = [NSMutableDictionary new];
  __weak PeachMacRuntime* inputOwner = self;
  _inputMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskScrollWheel |
      NSEventMaskMagnify | NSEventMaskKeyDown | NSEventMaskKeyUp | NSEventMaskFlagsChanged |
      NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp | NSEventMaskLeftMouseDragged
      handler:^NSEvent*(NSEvent* event) {
    switch (event.type) {
      case NSEventTypeScrollWheel: return [inputOwner holdsWheel:event] ? nil : event;
      case NSEventTypeMagnify: return [inputOwner handleMagnify:event] ? nil : event;
      case NSEventTypeKeyDown: case NSEventTypeKeyUp: case NSEventTypeFlagsChanged:
        return [inputOwner handleKey:event] ? nil : event;
      default: [inputOwner observeTextPointer:event]; return event;
    }
  }];
  __weak PeachMacRuntime* weak = self;
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count, const JSValueRef args[], JSValueRef* exception) -> JSValueRef {
    PeachMacRuntime* owner = (__bridge PeachMacRuntime*)JSObjectGetPrivate(function);
    if (!owner) { *exception = text(context, @"the native host has closed"); return JSValueMakeUndefined(context); }
    JSValueRef jsResult = nullptr;
    id result = [owner call:context count:count args:args exception:exception jsResult:&jsResult];
    return jsResult ? jsResult : nativeValue(context, result);
  };
  JSClassRef klass = JSClassCreate(&definition);
  _function = JSObjectMake(_context, klass, (__bridge void*)self); JSClassRelease(klass);
  JSValueProtect(_context, _function);

  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count, const JSValueRef args[], JSValueRef* exception) -> JSValueRef {
    PeachMacRuntime* owner = (__bridge PeachMacRuntime*)JSObjectGetPrivate(function);
    if (!owner) { *exception = text(context, @"the native host has closed"); return JSValueMakeUndefined(context); }
    PeachMacRuntime* shared = owner->_shared;
    __block NSString* containerError = nil;
    const auto result = peachApplyCommit(context, owner.core, owner.surface, count, args, exception,
      shared ? shared->_commitBufferGuard : owner->_commitBufferGuard,
      ^(peach_node node, const uint8_t* payload, size_t length, size_t kindLength) {
        NSString* kind = [[NSString alloc] initWithBytes:payload length:kindLength encoding:NSUTF8StringEncoding];
        if (!containerError)
          containerError = [owner configureContainer:node kind:kind
              bytes:{payload + kindLength, length - kindLength}];
      }, nullptr, owner->_commitStream);
    if (containerError) {
      *exception = text(context, containerError);
      return JSValueMakeUndefined(context);
    }
    return result;
  };
  klass = JSClassCreate(&definition);
  _commitFunction = JSObjectMake(_context, klass, (__bridge void*)self); JSClassRelease(klass);
  JSValueProtect(_context, _commitFunction);

  _appObservers = [NSMutableArray array];
  for (NSNotificationName name in @[NSApplicationDidBecomeActiveNotification, NSApplicationDidResignActiveNotification,
      NSApplicationDidHideNotification, NSApplicationDidUnhideNotification,
      NSWindowDidMiniaturizeNotification, NSWindowDidDeminiaturizeNotification])
    [_appObservers addObject:[NSNotificationCenter.defaultCenter addObserverForName:name object:nil
      queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* note) {
        PeachMacRuntime* owner = weak;
        if (owner && (![note.object isKindOfClass:NSWindow.class] || note.object == owner->_root.window))
          [owner appStateChanged];
      }]];
  if (!_secondary) {
    [_appObservers addObject:[NSNotificationCenter.defaultCenter addObserverForName:NSSystemColorsDidChangeNotification
      object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*) {
        [weak accessibilityPreferencesChanged];
      }]];
  }
}

- (PeachMacRuntime*)animationWindow {
  NSWindow* key = NSApp.keyWindow;
  PeachMacRuntime* visible = nil;
  for (PeachMacRuntime* child in _windows) {
    NSWindow* window = child->_root.window;
    if (window == key) return child;
    if (window.occlusionState & NSWindowOcclusionStateVisible) visible = child;
  }
  return visible;
}

- (NSString*)unsettled {
  auto left = peach::host::unsettled(_core, _surface, self.loop);
  if (_root.inLiveResize || [_mount hasActiveScrolls]) peach::host::addUnsettled(left, "a scroll view");
  if (PeachLayerAnimating(_root.layer)) peach::host::addUnsettled(left, "a native animation");
  return @(left.c_str());
}

- (NSArray<NSDictionary*>*)identified { return [_mount identified]; }

- (BOOL)needsFrames {
  double next = NAN;
  if (_surface) peach_mount_next_frame(_core, _surface, CACurrentMediaTime() * 1000, &next);
  return _requested
    || _deviceJsDirty
    || peach_value_take_changed(_core, 0)
    || _root.inLiveResize || [_mount hasActiveScrolls] || std::isfinite(next)
    || _root.bounds.size.width != _device.width || _root.bounds.size.height != _device.height;
}
- (facebook::jsi::Runtime&)nativeRuntime { return _shared ? [_shared nativeRuntime] : *_nativeRuntime; }
- (NSDictionary*)deviceMetrics {
  const NSSize screen = _root.window.screen.frame.size;
  const NSEdgeInsets insets = _root.safeAreaInsets;
  return @{@"window": @{@"width": @(_device.width), @"height": @(_device.height), @"scale": @(_device.scale)},
    @"screen": @{@"width": @(screen.width), @"height": @(screen.height), @"scale": @(_device.scale)},
    @"contentSizeCategory": @0, @"dark": @(_device.dark != 0), @"isIPhoneX_deprecated": @NO,
    @"reducedMotion": @(NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion),
    @"highContrast": @(NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast),
    @"cornerRadii": @[@(_device.corner_radii[0]), @(_device.corner_radii[1]),
                      @(_device.corner_radii[2]), @(_device.corner_radii[3])],
    @"safeArea": @{@"top": @(insets.top), @"right": @(insets.right), @"bottom": @(insets.bottom), @"left": @(insets.left)}};
}
- (BOOL)notifyDeviceMetrics {
  if (!_context) return NO;
  peach::JscApiLock lock(_context);
  if (![self function:"peachDeviceMetricsChanged" on:JSContextGetGlobalObject(_context)])
    return NO;
  JSValueRef metrics = nativeValue(_context, [self deviceMetrics]);
  [self invoke:"peachDeviceMetricsChanged" count:1 args:&metrics];
  return YES;
}
- (void)publishDeviceToJS {
  if (_shared) {
    if (!_context) return;
    peach::JscApiLock lock(_context);
    JSValueRef metrics[] = {JSValueMakeNumber(_context, _device.width), JSValueMakeNumber(_context, _device.height),
      JSValueMakeNumber(_context, _device.scale), JSValueMakeBoolean(_context, _device.dark != 0),
      JSValueMakeNumber(_context, _device.safe_top), JSValueMakeNumber(_context, _device.safe_right),
      JSValueMakeNumber(_context, _device.safe_bottom), JSValueMakeNumber(_context, _device.safe_left),
      JSValueMakeNumber(_context, _device.corner_radii[0]), JSValueMakeNumber(_context, _device.corner_radii[1]),
      JSValueMakeNumber(_context, _device.corner_radii[2]), JSValueMakeNumber(_context, _device.corner_radii[3])};
    [self invokeWindow:"resize" count:std::size(metrics) args:metrics];
  } else {
    [self notifyDeviceMetrics];
  }
}
- (void)publishDevice {
  peach_surface_set_device(_core, _surface, &_device);
  _deviceJsDirty = NO;
  [self publishDeviceToJS];
}
- (void)accessibilityPreferencesChanged {
  macSystemColorCache().clear();
  NSWorkspace* workspace = NSWorkspace.sharedWorkspace;
  peach_css_platform_colors(_core, resolveMacSystemColor,
    workspace.accessibilityDisplayShouldIncreaseContrast ? PEACH_CSS_COLOR_HIGH_CONTRAST : 0);
  peach_css_set_reduced_motion(_core, workspace.accessibilityDisplayShouldReduceMotion);
  if (_surface) [self publishDevice];
  else if (!_shared) [self notifyDeviceMetrics];
  for (PeachMacRuntime* window in _windows.allObjects)
    if (window->_surface) [window publishDevice];
}
- (BOOL)updateDeviceMetrics:(BOOL)notifyJS {
  NSWindow* window = _root.window;
  peach_device device{};
  device.personality = PEACH_PERSONALITY_NONE;
  const NSSize rootSize = _root.bounds.size;
  device.width = _windowCallbacks && window ? NSWidth([window contentRectForFrameRect:window.frame]) : rootSize.width;
  device.height = rootSize.height;
  device.scale = window ? (window.backingScaleFactor ?: 1) : (NSScreen.mainScreen.backingScaleFactor ?: 1);
  const NSEdgeInsets safeArea = _root.safeAreaInsets;
  device.safe_top = safeArea.top;
  device.safe_right = safeArea.right;
  device.safe_bottom = safeArea.bottom;
  device.safe_left = safeArea.left;
  NSAppearance* appearance = window ? window.effectiveAppearance : NSApp.effectiveAppearance;
  device.dark = [[appearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua];
  const BOOL changed = device.width != _device.width || device.height != _device.height || device.scale != _device.scale || device.dark != _device.dark ||
    device.safe_top != _device.safe_top || device.safe_right != _device.safe_right ||
    device.safe_bottom != _device.safe_bottom || device.safe_left != _device.safe_left;
  if (changed) {
    _device = device;
    if (_surface) {
      peach_surface_set_device(_core, _surface, &_device);
      _deviceJsDirty = YES;
    }
  }
  if (notifyJS) {
    if (_surface && _deviceJsDirty) {
      _deviceJsDirty = NO;
      [self publishDeviceToJS];
    } else if (!_surface && changed && !_shared && ![self notifyDeviceMetrics]) {
      [self setValue:@{@"personality": @0, @"width": @(device.width), @"height": @(device.height),
        @"scale": @(device.scale), @"safeTop": @(device.safe_top), @"safeRight": @(device.safe_right),
        @"safeBottom": @(device.safe_bottom), @"safeLeft": @(device.safe_left),
        @"dark": @(device.dark != 0),
        @"cornerRadii": @[@(device.corner_radii[0]), @(device.corner_radii[1]),
                          @(device.corner_radii[2]), @(device.corner_radii[3])]} forGlobal:@"peachDevice"];
    }
  }
  return changed;
}
- (void)resize {
  [self updateDeviceMetrics:YES];
}
- (BOOL)syncLiveResize {
  if (!_surface || _syncingResize) return NO;
  if (self.loop && peach::host::loopAppPhase(self.loop) != peach::host::AppPhase::Idle) return NO;
  if (peach::core_calls::transaction(_core, _surface)) return NO;
  _syncingResize = YES;
  const BOOL changed = [self updateDeviceMetrics:NO];
  if (changed) {
    const double time = CACurrentMediaTime() * 1000;
    [_mount flushSplitLayouts];
    peach_status status = peach_mount_frame(_core, _surface, time);
    if (status == PEACH_OK) status = [_mount update:_surface];
    if (status == PEACH_OK && [_mount settleSplitLayoutsDuringLiveResize:_liveResize || _root.inLiveResize])
      status = [_mount update:_surface];
    if (status == PEACH_OK) {
      [_mount applyTextFades];
#if PEACH_NATIVE_WEBGPU
      if (_gpuAPI || (_shared && _shared->_gpuAPI)) PeachWebGPUPresentLayerFrames(_context);
#endif
      [self updateVirtualViews];
      [self didMount];
    } else {
      fprintf(stderr, "Mac live-resize frame refused: %u\n", status);
    }
  }
  _syncingResize = NO;
  return changed;
}
// an appearance change restyles the layers before the app hears of it, so the window keeps
// its previous frame over it until a shader takes over or a few frames pass
- (void)holdFrame {
  NSWindow* window = _root.window;
  if (!_surface || !_device.width || !window) return;
  const BOOL dark = [[window.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua];
  if (dark != (_device.dark != 0)) [_mount holdWindow:window];
}
- (void)setGlobal:(NSString*)name value:(JSValueRef)value {
  JSStringRef key = JSStringCreateWithUTF8CString(name.UTF8String);
  JSObjectSetProperty(_context, JSContextGetGlobalObject(_context), key, value, kJSPropertyAttributeNone, nullptr);
  JSStringRelease(key);
}
- (void)setValue:(id)value forGlobal:(NSString*)name { [self setGlobal:name value:nativeValue(_context, value)]; }
- (void)setCallback:(void (^)(NSArray*))callback forGlobal:(NSString*)name {
  [self setFunction:^id(NSArray* args) { callback(args); return nil; } forGlobal:name];
}
- (void)setFunction:(id (^)(NSArray*))callback forGlobal:(NSString*)name {
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.finalize = [](JSObjectRef function) { CFRelease(JSObjectGetPrivate(function)); };
  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count, const JSValueRef args[], JSValueRef*) -> JSValueRef {
    peachCommitStreamSettle();
    id (^callback)(NSArray*) = (__bridge id)JSObjectGetPrivate(function);
    NSMutableArray* values = [NSMutableArray arrayWithCapacity:count];
    for (size_t index = 0; index < count; ++index) [values addObject:foundationValue(context, args[index])];
    return nativeValue(context, callback(values));
  };
  JSClassRef klass = JSClassCreate(&definition);
  JSObjectRef function = JSObjectMake(_context, klass, (void*)CFBridgingRetain([callback copy]));
  JSClassRelease(klass);
  [self setGlobal:name value:function];
}
- (void)report:(JSValueRef)exception {
  NSString* message = string(_context, exception);
  if (JSValueIsObject(_context, exception)) {
    JSStringRef key = JSStringCreateWithUTF8CString("stack");
    JSValueRef stack = JSObjectGetProperty(_context, JSValueToObject(_context, exception, nullptr), key, nullptr);
    JSStringRelease(key);
    if (JSValueIsString(_context, stack)) message = [message stringByAppendingFormat:@"\n%@", string(_context, stack)];
  }
  fprintf(stderr, "Mac JavaScript: %s\n", message.UTF8String);
}
- (BOOL)invoke:(const char*)name count:(size_t)count args:(const JSValueRef*)args {
  if (!_context) return NO;
  peach::JscApiLock lock(_context);
  JSStringRef key = JSStringCreateWithUTF8CString(name);
  JSValueRef value = JSObjectGetProperty(_context, JSContextGetGlobalObject(_context), key, nullptr);
  JSStringRelease(key);
  if (JSValueIsUndefined(_context, value)) return NO;
  JSValueRef exception = nullptr;
  JSValueRef result = JSObjectCallAsFunction(_context, JSValueToObject(_context, value, &exception), nullptr, count, args, &exception);
  if (exception) [self report:exception];
  if (_wake) _wake();
  return result && !exception && JSValueToBoolean(_context, result);
}
- (NSString*)configureContainer:(peach_node)target kind:(NSString*)kind
    bytes:(std::span<const uint8_t>)bytes {
  using namespace peach_container;
  if ([kind isEqualToString:@"refreshControl"]) return nil;
  auto reader = Reader::open(bytes);
  if (!reader) return [@"invalid Mac container record: " stringByAppendingString:kind];
  __weak PeachMacRuntime* weak = self;
  switch (reader->kind()) {
    case kDomCheckable: {
      const auto field = readDomCheckable(*reader);
      if (!field) break;
      if (!field->mounted) {
        [_mount nativeView:target view:nil];
        return nil;
      }
      NSView* existing = [_mount nativeViewForNode:target];
      PeachMacCheckable* button = [existing isKindOfClass:PeachMacCheckable.class] ? (PeachMacCheckable*)existing : nil;
      if (!button) {
        button = [PeachMacCheckable new];
        [_mount nativeView:target view:button];
      }
      [button setButtonType:field->radio ? NSButtonTypeRadio : NSButtonTypeSwitch];
      button.title = @"";
      button.enabled = !field->disabled;
      button.state = field->checked ? NSControlStateValueOn : NSControlStateValueOff;
      button.contentTintColor = field->tint.type == peach_container::Color::Type::argb ? PeachMacColor(@(field->tint.argb)) : nil;
      button.accessibilityLabel = MacRecordString(field->label);
      button.accessibilityHelp = MacRecordString(field->hint);
      return nil;
    }
    case kIFrame: {
      if (const auto spec = readIFrame(*reader)) {
        [_mount iframe:target html:MacRecordString(spec->html) title:MacRecordString(spec->title)
            emit:^(NSString* event, NSDictionary* payload) {
              [weak containerEvent:event node:target payload:payload];
            }];
        return nil;
      }
      break;
    }
    case kDesktopPresentation: {
      if (const auto spec = readDesktopPresentation(*reader)) {
        [_mount presentation:target spec:*spec
          request:^BOOL(NSUInteger revision) {
            return [weak containerEvent:@"shouldDismiss" node:target payload:@{@"revision": @(revision)}];
          } dismissed:^(NSUInteger count, NSUInteger revision) {
            [weak containerEvent:@"presentedChange" node:target payload:@{
              @"revision": @(revision), @"eventCount": @(count), @"isPresented": @NO
            }];
          } wake:^{
            void (^wake)(void) = weak.wake;
            if (wake) wake();
          }];
        return nil;
      }
      break;
    }
    case kVideo: {
      [_mount video:target record:[NSData dataWithBytes:bytes.data() length:bytes.size()]
          emit:^(NSString* event, NSDictionary* payload) {
            [weak containerEvent:event node:target payload:payload];
          }];
      return nil;
    }
    case kMacAppKitView: {
      const auto viewID = readMacAppKitView(*reader);
      if (!viewID) break;
      if (*viewID == 0) {
        [_appKitViews removeObjectForKey:@(target)];
        [_mount nativeView:target view:nil];
        return nil;
      }
      // the view this node already hosts, sent again to be measured again
      if ([_appKitViews[@(target)] isEqual:@(*viewID)]) {
        peach_leaf_invalidate(_core, target);
        return nil;
      }
      Class registry = NSClassFromString(@"PeachMacSDKView");
      NSView* view = [registry takeView:NSInteger(*viewID)];
      if (!view || view.superview)
        return view ? @"AppKitView is already attached" : @"AppKitView handle is unavailable";
      NSView* wrapper = [NSView new];
      view.translatesAutoresizingMaskIntoConstraints = YES;
      view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
      view.frame = wrapper.bounds;
      [wrapper addSubview:view];
      [_mount nativeView:target view:wrapper];
      if (!_appKitViews) _appKitViews = [NSMutableDictionary new];
      _appKitViews[@(target)] = @(*viewID);
      return nil;
    }
    default:
      if ([_mount container:target record:*reader emit:^(NSString* event, NSDictionary* payload) {
        [weak containerEvent:event node:target payload:payload];
      }]) return nil;
      break;
  }
  return [@"invalid Mac container record: " stringByAppendingString:kind];
}
- (BOOL)containerEvent:(NSString*)event node:(peach_node)node payload:(NSDictionary*)payload {
  if (!_context) return NO;
  peach::JscApiLock lock(_context);
  NSData* json = [NSJSONSerialization dataWithJSONObject:payload options:0 error:nil];
  JSValueRef values[] = {JSValueMakeNumber(_context, uint32_t(node)),
    JSValueMakeNumber(_context, uint32_t(node >> 32)),
    text(_context, event), text(_context, [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding])};
  return [self invoke:"peachContainerEvent" count:4 args:values];
}
- (JSObjectRef)function:(const char*)name on:(JSObjectRef)object {
  JSStringRef key = JSStringCreateWithUTF8CString(name);
  JSValueRef value = JSObjectGetProperty(_context, object, key, nullptr);
  JSStringRelease(key);
  if (!JSValueIsObject(_context, value)) return nullptr;
  auto function = JSValueToObject(_context, value, nullptr);
  return JSObjectIsFunction(_context, function) ? function : nullptr;
}

- (id)callGlobal:(const char*)name arguments:(NSArray*)arguments {
  auto function = [self function:name on:JSContextGetGlobalObject(_context)];
  if (!function) return nil;
  peach::jsc::HeldValues args(_context, arguments.count);
  for (id item in arguments) args.add(nativeValue(_context, item));
  JSValueRef exception = nullptr;
  auto result = JSObjectCallAsFunction(_context, function, nullptr, args.size(), args.data(), &exception);
  if (exception) { [self report:exception]; return nil; }
  return result ? foundationValue(_context, result) : nil;
}

- (void)invokeWindow:(const char*)name count:(size_t)count args:(const JSValueRef*)args {
  if (!_windowCallbacks || !_context) return;
  peach::JscApiLock lock(_context);
  auto function = [self function:name on:_windowCallbacks];
  if (!function) return;
  JSValueRef exception = nullptr;
  JSObjectCallAsFunction(_context, function, _windowCallbacks, count, args, &exception);
  if (exception) [self report:exception];
}
- (void)becameKeyWindow { [self invokeWindow:"becameKey" count:0 args:nullptr]; }
- (void)liveResizeChanged:(BOOL)active {
  _liveResize = active;
  if (!active && _surface && _deviceJsDirty) [self resize];
  if (!_windowCallbacks || !_context) return;
  peach::JscApiLock lock(_context);
  NSWindow* window = _root.window;
  const double width = NSWidth([window contentRectForFrameRect:window.frame]);
  const JSValueRef args[] = {JSValueMakeBoolean(_context, active), JSValueMakeNumber(_context, width)};
  [self invokeWindow:"liveResize" count:std::size(args) args:args];
}

- (BOOL)startWindow:(NSString*)identifier route:(NSString*)route {
  [self resize];
  if (!_context) return NO;
  peach::JscApiLock lock(_context);
  auto attach = [self function:"peachMountMacWindow" on:JSContextGetGlobalObject(_context)];
  if (!attach) return NO;
  JSValueRef exception = nullptr;
  const JSValueRef args[] = {text(_context, identifier), text(_context, route),
    nativeValue(_context, [self deviceMetrics]), _function, _commitFunction};
  const auto result = JSObjectCallAsFunction(_context, attach, nullptr, 5, args, &exception);
  if (exception) { [self report:exception]; return NO; }
  if (!result || !JSValueIsObject(_context, result) || !_surface) return NO;
  _windowCallbacks = JSValueToObject(_context, result, nullptr);
  JSValueProtect(_context, _windowCallbacks);
  return YES;
}

- (BOOL)start {
  [self resize];
  NSString* address = [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"];
  if (address) return PeachMacStartDev(self, address);
  JSValueRef exception = nullptr;
  const int status = peach::host::loopRunEntry(self.loop, &exception);
  if (exception) [self report:exception];
  if (status != 0) { fprintf(stderr, "Bun entry refused: %d\n", status); return NO; }
  [self runTasks];
  return _surface != 0 || [self function:"peachDesktopStart" on:JSContextGetGlobalObject(_context)] != nullptr;
}
- (peach::host::Loop*)loop { return _shared ? _shared.loop : _loop; }
- (void)runTasks { if (self.loop) peach::host::loopRuntimeTurn(self.loop); }

#if PEACH_NATIVE_WEBGPU
- (JSObjectRef)gpuAPI {
  if (_shared) return [_shared gpuAPI];
  if (!_gpuAPI) {
    __weak PeachMacRuntime* weak = self;
    _gpuAPI = [_mount gpuAPI:_context post:^(void (^task)(void)) {
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachMacRuntime* owner = weak;
        if (!owner.context) return;
        task();
        [owner runTasks];
        void (^wake)(void) = owner.wake ?: [owner animationWindow].wake;
        if (wake) wake();
      });
    }];
    JSValueProtect(_context, _gpuAPI);
  }
  return _gpuAPI;
}
#endif
- (NSDictionary*)geometry:(peach_node)node {
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  if (!scope) return nil;
  peach_mount_node record{};
  NSRect page = NSZeroRect;
  if (peach_layers_node(_core, peach_layers_id(node), &record) != PEACH_OK || record.node != node) return nil;
  if (![_mount frameInRoot:node out:&page]) {
    const int slot = peach_core_impl::surfaceSlot(_core, node);
    peach_rect bounds{};
    if (!peach_core_impl::layersNodeCulled(_core, slot) ||
        peach_node_bounding_client_rect(_core, node, &bounds) != PEACH_OK) return nil;
    page = NSMakeRect(bounds.x, bounds.y, bounds.width, bounds.height);
  }
  return @{ @"x": @(record.frame.x), @"y": @(record.frame.y), @"width": @(page.size.width),
    @"height": @(page.size.height), @"pageX": @(page.origin.x), @"pageY": @(page.origin.y) };
}
- (void)didMount {
  if (_measurements.empty()) return;
  std::vector<uint32_t> ready;
  for (const auto& [id, measurement] : _measurements) ready.push_back(id);
  __weak PeachMacRuntime* weak = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachMacRuntime* owner = weak;
    if (!owner.context) return;
    peach::JscApiLock lock(owner.context);
    for (uint32_t id : ready) {
      const auto found = owner->_measurements.find(id);
      if (found == owner->_measurements.end()) continue;
      const auto measurement = found->second;
      owner->_measurements.erase(found);
      NSDictionary* geometry = [owner geometry:measurement.node];
      JSValueRef value = geometry ? nativeValue(owner.context, geometry) : JSValueMakeNull(owner.context);
      JSValueRef exception = nullptr;
      JSObjectCallAsFunction(owner.context, measurement.callback, nullptr, 1, &value, &exception);
      JSValueUnprotect(owner.context, measurement.callback);
      if (exception) [owner report:exception];
    }
    if (owner.wake) owner.wake();
  });
}
- (void)updateVirtualViews {
  NSMutableArray<NSArray*>* changes = nil;
  _virtualViews.update(_core, [&](peach_node node, const peach_virtual_view_record& record) {
    if (!changes) changes = [NSMutableArray array];
    [changes addObject:@[[NSString stringWithFormat:@"%llu", node],
      @{@"mode": @(record.mode), @"targetRect": rect(record.target), @"thresholdRect": rect(record.threshold)}]];
  });
  if (!changes.count) return;
  __weak PeachMacRuntime* weak = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachMacRuntime* owner = weak;
    if (!owner.context) return;
    peach::JscApiLock lock(owner.context);
    for (NSArray* change in changes) {
      JSValueRef values[] = {text(owner.context, change[0]), nativeValue(owner.context, change[1])};
      [owner invoke:"peachVirtualViewEvent" count:2 args:values];
    }
  });
}
- (void)turn:(double)time {
  _requested = NO;
  [_mount flushSplitLayouts];
  [self resize];
  if (peach_value_take_changed(_core, 1)) [self invoke:"peachSampleValues" count:0 args:nullptr];
}
- (JSObjectRef)drainHostEvents:(JSContextRef)context keyboard:(JSValueRef)keyboard
                    exception:(JSValueRef*)exception delivered:(size_t*)delivered {
  PeachMacRuntime* owner = _shared ?: self;
  const auto core = _core;
  const auto surface = _surface;
  return peach::jsc::drainHostEvents(
      context, keyboard, exception, owner->_nodeEvents,
      owner.loop ? peach::host::loopTimeOriginMs(owner.loop) : 0,
      [core, surface](peach_event* events, size_t capacity) {
        return peach_core_impl::drainSurfaceEvents(core, surface, events, capacity);
      }, [](const peach_event&) { return true; }, delivered, delivered ? &_observerDelivery : nullptr);
}

- (void)deliverFrameEvents {
  const auto dispatch = _frameEvents.dispatch;
  if (!dispatch) return;
  bool needsDrain;
  {
    const peach_core_impl::SurfaceScope scope(_core, _surface);
    needsDrain = scope && (_core->active->pendingEvents || _core->active->commitLayoutPending ||
      _core->active->leafLayoutPending);
  }
  const bool resizeRequested = std::exchange(_resizeObservationsPending, false);
  if (!needsDrain && !resizeRequested) return;
  peach::JscApiLock lock(_context);
  JSValueRef exception = nullptr;
  _observerDelivery.dispatch(_context, resizeRequested, &exception,
      [&](JSObjectRef work, size_t& delivered) -> JSValueRef {
    const JSValueRef events = needsDrain
        ? [self drainHostEvents:_context keyboard:_frameEvents.keyboard exception:&exception delivered:&delivered]
        : JSObjectMakeArray(_context, 0, nullptr, &exception);
    if (exception || !(delivered || resizeRequested || _resizeObservationsPending)) return nullptr;
    const JSValueRef args[]{events, work};
    return JSObjectCallAsFunction(_context, dispatch, nullptr, std::size(args), args, &exception);
  });
  if (exception) [self report:exception];
}

- (void)frameworkTurn:(double)time {
  if (!_frameEvents.dispatch) return;
  const auto status = peach_mount_frame(_core, _surface, time);
  if (status == PEACH_OK) [self deliverFrameEvents];
  else
    [self report:text(_context, [NSString stringWithFormat:@"frame refused (%u)", status])];
}
- (void)frame:(double)time {
  if (!_surface) return;
  [_mount stepScrolls];
  peach_status status = peach_mount_frame(_core, _surface, time);
  if (peach_value_take_changed(_core, 1)) [self invoke:"peachSampleValues" count:0 args:nullptr];
  if (_shared) [self deliverFrameEvents];
  if (status == PEACH_OK) status = [_mount update:_surface];
  if (status == PEACH_OK && [_mount settleSplitLayoutsDuringLiveResize:_liveResize]) status = [_mount update:_surface];
  if (status == PEACH_OK) {
    [_mount applyTextFades];
#if PEACH_NATIVE_WEBGPU
    if (_gpuAPI || (_shared && _shared->_gpuAPI)) PeachWebGPUPresentLayerFrames(_context);
#endif
    [self updateVirtualViews];
    [self didMount];
  } else fprintf(stderr, "Mac frame refused: %u\n", status);
  if ([_mount settleHold] && _wake) _wake();
}
// a covered window still has an open native session, including across spaces.
// deliver app state immediately because a minimised window cannot drain a display frame.
- (void)appStateChanged {
  if (_secondary) { [_shared appStateChanged]; return; }
  if (!_core || !_context) return;
  NSWindow* window = _root.window;
  bool hasUnminimizedWindow = !window || !window.miniaturized;
  for (PeachMacRuntime* child in _windows) {
    NSWindow* childWindow = child->_root.window;
    if (childWindow && !childWindow.miniaturized) { hasUnminimizedWindow = true; break; }
  }
  const double time = CACurrentMediaTime() * 1000;
  const size_t pending = peach_core_pending_events(_core);
  peach_core_app_state(_core, NSApp.hidden || !hasUnminimizedWindow ? PEACH_APP_BACKGROUND : NSApp.active ? PEACH_APP_ACTIVE : PEACH_APP_INACTIVE, time);
  if (peach_core_pending_events(_core) > pending) {
    peach::host::loopFrame(self.loop, time, 0);
  }
}
- (void)stop {
  _wake = nil;
  if (!_secondary)
    for (PeachMacRuntime* window in _windows.allObjects) [window stop];
  for (id observer in _appObservers) [NSNotificationCenter.defaultCenter removeObserver:observer];
  _appObservers = nil;
  if (_accessibilityObserver) [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:_accessibilityObserver];
  _accessibilityObserver = nil;
  if (_inputMonitor) [NSEvent removeMonitor:_inputMonitor];
  _inputMonitor = nil;
  [_heldWheels removeAllObjects];
  if (_windowCallbacks && _context) {
    peach::JscApiLock lock(_context);
    [self invokeWindow:"close" count:0 args:nullptr];
    JSValueUnprotect(_context, _windowCallbacks);
    _windowCallbacks = nullptr;
  } else {
    _windowCallbacks = nullptr;
  }
#if PEACH_APP_SWIFT_PACKAGES
  if (_swiftEvents) [NSNotificationCenter.defaultCenter removeObserver:_swiftEvents];
  _swiftEvents = nil;
#endif
  if (!_secondary) peach::core_calls::detach(_core);
  else if (const peach_core_impl::SurfaceScope scope(_core, _surface); scope)
    peach::core_calls::detachSurface(_core, _surface);
  if (_context) {
    {
      peach::JscApiLock lock(_context);
      _frameEvents.clear(_context);
      _observerDelivery.clear(_context);
      [_passkeys close];
      [_localAuthentication invalidate];
      _localAuthentication = nil;
      if (_localAuthenticationCallback) {
        JSValueUnprotect(_context, _localAuthenticationCallback);
        _localAuthenticationCallback = nullptr;
      }
      for (const auto& [id, measurement] : _measurements) JSValueUnprotect(_context, measurement.callback);
      _measurements.clear();
      if (_commitStream) peachCommitStreamDestroy(std::exchange(_commitStream, nullptr));
      for (auto* function : {&_function, &_commitFunction}) if (*function) {
        JSObjectSetPrivate(*function, nullptr); JSValueUnprotect(_context, *function); *function = nullptr;
      }
      if (_commitBufferGuard) JSValueUnprotect(_context, _commitBufferGuard);
      if (!_secondary) {
        if (_dispatcher) _dispatcher->close();
        _nativeRuntime.reset(); _dispatcher.reset();
        peachCloseValues(_context);
#if PEACH_NATIVE_WEBGPU
        if (_gpuAPI) {
          PeachWebGPUClose(_context);
          JSValueUnprotect(_context, _gpuAPI);
          _gpuAPI = nullptr;
        }
#endif
        _nodeEvents.clear(_context);
      }
    }
    if (!_secondary) JSGlobalContextRelease(_context);
    _context = nullptr;
  }
  [[maybe_unused]] __attribute__((objc_precise_lifetime)) PeachMacText* text = _mount.text;
  _mount = nil;
#if PEACH_NATIVE_MARKDOWN
  _markdown = nil;
#endif
  if (_surface) { peach_surface_destroy(_core, _surface); _surface = 0; }
  PeachMacRuntime* shared = _shared;
  if (shared) [shared->_windows removeObject:self];
  if (!_secondary && _core) {
    peach_core_resource_canceller(_core, nullptr, nullptr);
    for (dispatch_block_t cancel in _imageLoads.allValues) cancel();
    [_imageLoads removeAllObjects];
    peach_core_destroy(_core);
  }
  _core = nullptr;
}
- (void)dealloc { [self stop]; }
- (void)routeRequestsChanged:(NSString*)requests {
  if ([_routeRequests isEqualToString:requests]) return;
  _routeRequests = [requests copy];
  if (_context) {
    peach::JscApiLock lock(_context);
    [self callGlobal:"peachRouteRequestsChanged" arguments:@[requests]];
  }
}
- (void)portalFramesChanged:(NSString*)frames {
  if ([_portalFrames isEqualToString:frames]) return;
  _portalFrames = [frames copy];
  if (_context) {
    peach::JscApiLock lock(_context);
    [self callGlobal:"peachPortalFramesChanged" arguments:@[]];
  }
  if (_wake) _wake();
}
- (id)call:(JSContextRef)context count:(size_t)count args:(const JSValueRef*)args exception:(JSValueRef*)exception jsResult:(JSValueRef*)jsResult {
  peach::JscApiLock lock(context);
  NSString* op = count ? string(context, args[0]) : @"";
  // the schema is fixed for the binary, so reading it leaves a streaming commit open
  if (![op isEqualToString:@"styleSchema"]) peachCommitStreamSettle();
  if ([op isEqualToString:@"destroy"]) {
    dispatch_async(dispatch_get_main_queue(), ^{ [self stop]; });
    return nil;
  }
  if ([op isEqualToString:@"requestFrame"]) {
    _resizeObservationsPending = true;
    _observerDelivery.request(context, peach::jsc::ObserverDelivery::resize);
    _requested = YES;
    if (_wake) _wake();
    return nil;
  }
  auto number = [&](NSUInteger i) { return i < count ? JSValueToNumber(context, args[i], exception) : 0; };
  auto node = [&](NSUInteger i) -> peach_node { return i < count ? JSValueToUInt64(context, args[i], exception) : 0; };
  if ([op isEqualToString:@"routeRequests"]) return _routeRequests ?: @"[]";
  if ([op isEqualToString:@"portalFrames"]) return _portalFrames ?: @"[]";
  if ([op isEqualToString:@"routeNavigate"] && count == 3 && _onNavigate) {
    NSString* error = _onNavigate(::string(context, args[1]), ::string(context, args[2]));
    if (error) *exception = text(context, error);
    return nil;
  }
  if (!_secondary && count > 1) {
    static NSSet<NSString*>* nodeOperations = [NSSet setWithArray:@[
      @"activityIndicator", @"clearPresentation", @"container", @"containerCommand", @"portal",
      @"safeAreaValues", @"systemImage", @"swiftView",
      @"textInput", @"textInputCommand", @"textInputRelease", @"webView", @"webViewCommand", @"webViewRelease",
      @"safeAreaProvider", @"scrollTo", @"scrollToEnd", @"animateScroll", @"flashScrollIndicators",
      @"listItemFrame", @"virtualView", @"measure", @"uiMeasure", @"toggle", @"layerShader", @"layerShaderUniforms",
      @"gpuCanvas", @"skinRipple", @"markdown", @"markdownTask",
      @"markdownImageSource", @"markdownRelease",
      @"drawingAttach", @"drawingDetach", @"drawingPicture",
    ]];
    if ([nodeOperations containsObject:op]) {
      PeachMacRuntime* window = [self windowForSurface:peach_core_impl::nodeSurface(_core, node(1))];
      if (window && window != self) return [window call:context count:count args:args exception:exception jsResult:jsResult];
    }
  }
  if ([op isEqualToString:@"portal"] && count == 3) {
    [_mount portal:node(1) name: ::string(context, args[2])];
    return nil;
  }
  // the main window takes a large commit while javascript is still writing it (PeachCommit.h)
  if (!_secondary && count == 2 && [op isEqualToString:@"extension"] &&
      [::string(context, args[1]) isEqualToString:@"streamed-commit-v1"]) {
    if (!_commitStream) _commitStream = peachCommitStreamCreate(_core, _surface);
    *jsResult = JSValueMakeNumber(context, 1);
    return nil;
  }
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  if ([op isEqualToString:@"nodeEventListener"]) {
    PeachMacRuntime* owner = _shared ?: self;
    *jsResult = peach::jsc::updateNodeEventListener(context, owner->_nodeEvents, count, args, exception);
    return nil;
  }
  if ([op isEqualToString:@"setFrameEventDispatch"]) {
    *jsResult = _frameEvents.update(context, count, args, exception);
    return nil;
  }
  if ([op isEqualToString:@"drainHostEvents"]) {
    *jsResult = [self drainHostEvents:context keyboard:count == 2 ? args[1] : nullptr exception:exception delivered:nullptr];
    return nil;
  }
  const std::string_view operation(op.UTF8String);
  if (const uint32_t code = peach_op_code(operation); peach::core_calls::answers(code)) {
    *jsResult = peach::jsc::callCore(context, _core, _surface, code, operation, count - 1, args + 1, exception);
    return nil;
  }
  auto string = [&](NSUInteger i) { return i < count ? ::string(context, args[i]) : @""; };
  auto record = [&](NSUInteger i) -> NSDictionary* {
    NSData* bytes = [string(i) dataUsingEncoding:NSUTF8StringEncoding];
    id value = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
    return [value isKindOfClass:NSDictionary.class] ? value : nil;
  };
  auto bytes = [&](NSUInteger i) -> NSData* {
    JSValueRef exception = nullptr;
    if (i >= count || JSValueGetTypedArrayType(context, args[i], &exception) != kJSTypedArrayTypeUint8Array) return nil;
    JSObjectRef array = JSValueToObject(context, args[i], &exception);
    const size_t length = JSObjectGetTypedArrayByteLength(context, array, &exception), offset = JSObjectGetTypedArrayByteOffset(context, array, &exception);
    JSObjectRef buffer = JSObjectGetTypedArrayBuffer(context, array, &exception);
    const auto* data = static_cast<uint8_t*>(JSObjectGetArrayBufferBytesPtr(context, buffer, &exception));
    return exception ? nil : [NSData dataWithBytes:data + offset length:length];
  };
  peach_status status = PEACH_OK;
  id result = nil;
  if ([op isEqualToString:@"fontRegistered"] && count == 2) {
    NSString* name = string(1);
    const char* key = name.UTF8String;
    if (key) {
      CTFontRef font = CTFontCreateWithName((__bridge CFStringRef)name, 12, nullptr);
      peach_core_impl::painterCoreTextFontRegistered(_core, font, key);
      if (font) CFRelease(font);
      [NSNotificationCenter.defaultCenter postNotificationName:@"PeachFontFamilyLoaded" object:name];
      if (_wake) _wake();
      for (PeachMacRuntime* window in _windows) {
        window->_requested = YES;
        if (window.wake) window.wake();
      }
    }
    return @YES;
  }
  if ([op isEqualToString:@"languageModelStatus"]) return PeachLanguageModelStatus();
  if ([op isEqualToString:@"languageModelGenerate"] && count == 3 &&
      JSValueIsString(context, args[1]) && JSValueIsString(context, args[2])) {
    __weak PeachMacRuntime* weakHost = _shared ?: self;
    *jsResult = PeachLanguageModelGenerate(context, args[1], args[2], ^{
      PeachMacRuntime* owner = weakHost;
      if (owner && owner->_wake) owner->_wake();
    }, exception);
    return nil;
  }
  if ([op isEqualToString:@"passkeysAvailable"]) return @YES;
  if ([op isEqualToString:@"notificationsPushEnabled"])
    return @([[NSBundle.mainBundle objectForInfoDictionaryKey:@"OneNativeNotificationsPush"] boolValue]);
  if (([op isEqualToString:@"passkeysCreate"] || [op isEqualToString:@"passkeysGet"]) &&
      count == 2 && JSValueIsString(context, args[1])) {
    PeachMacRuntime* host = _shared ?: self;
    if (!host->_passkeys) host->_passkeys = [[PeachPasskeys alloc] init];
    __weak PeachMacRuntime* weakHost = host;
    *jsResult = [host->_passkeys request:context json:string(1)
        registerKey:[op isEqualToString:@"passkeysCreate"] anchor:NSApp.keyWindow ?: _root.window
        wake:^{ PeachMacRuntime* owner = weakHost; if (owner && owner->_wake) owner->_wake(); }
        exception:exception];
    return nil;
  }
  if ([op isEqualToString:@"fontWeightAxis"] || [op isEqualToString:@"fontOpticalSizeAxis"] ||
      [op isEqualToString:@"fontTracking"]) {
    *jsResult = peachJscFontTypography(context, operation, count, args, exception);
    return nil;
  }
  if ([op isEqualToString:@"hasHybridView"]) return @NO;
  if ([op isEqualToString:@"swiftUIControl"]) return NSNull.null;
  if ([op isEqualToString:@"assetURL"]) {
    NSError* error = nil;
    NSURL* file = PeachAssetURL(string(1), count > 2 ? string(2) : nil, &error);
    if (!file) { *exception = text(context, error.localizedDescription); return nil; }
    return file.absoluteString;
  }
  if ([op isEqualToString:@"activityIndicator"]) { [_mount activityIndicator:node(1) props:record(2)]; return nil; }
  if ([op isEqualToString:@"startup"]) return NSNull.null;
  if ([op isEqualToString:@"installedApp"]) {
    NSBundle* bundle = NSBundle.mainBundle;
    id (^info)(NSString*) = ^id(NSString* key) {
      id value = [bundle objectForInfoDictionaryKey:key];
      return [value isKindOfClass:NSString.class] && [value length] ? value : NSNull.null;
    };
    return @{@"version": info(@"CFBundleShortVersionString"), @"build": info(@"CFBundleVersion"),
             @"applicationId": bundle.bundleIdentifier ?: NSNull.null};
  }
  if ([op isEqualToString:@"bundleURL"]) return [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"] ?: NSBundle.mainBundle.executableURL.absoluteString;
  if ([op isEqualToString:@"clearPresentation"]) {
    [_mount clearPresentation:node(1)];
    return nil;
  }
  if ([op isEqualToString:@"container"]) {
    NSData* data = bytes(3);
    if (NSString* error = [self configureContainer:node(1) kind:string(2)
        bytes:{static_cast<const uint8_t*>(data.bytes), data.length}])
      *exception = text(context, error);
    return nil;
  }
  if ([op isEqualToString:@"containerCommand"]) {
    [_mount containerCommand:node(1) name:string(2) payload:record(3)];
    return nil;
  }
  if ([op isEqualToString:@"safeAreaValues"]) return [_mount safeAreaValues:node(1)];
  if ([op isEqualToString:@"resolveColor"]) {
    __block NSArray<NSNumber*>* channels;
    NSAppearance* appearance = [NSAppearance appearanceNamed:number(2) ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    [appearance performAsCurrentDrawingAppearance:^{
      NSColor* color = [PeachMacColor(record(1)) colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
      if (!color) [NSException raise:NSInvalidArgumentException format:@"AppKit color cannot resolve to sRGB"];
      channels = @[@(color.redComponent), @(color.greenComponent), @(color.blueComponent), @(color.alphaComponent)];
    }];
    return channels;
  }
  if ([op isEqualToString:@"systemImage"]) { [_mount systemImage:node(1) props:record(2)]; return nil; }
#if PEACH_APP_SWIFT_PACKAGES
  if ([op isEqualToString:@"swiftView"]) {
    const peach_node target = node(1);
    __weak PeachMacRuntime* weak = self;
    [_mount swiftView:target package:string(2) view:string(3) hash:string(4) props:string(5) fill:number(6)
      emit:^(NSString* name, NSString* args) {
        dispatch_async(dispatch_get_main_queue(), ^{
          PeachMacRuntime* owner = weak;
          if (!owner.context) return;
          peach::JscApiLock lock(owner.context);
          JSValueRef values[] = {text(owner.context, [NSString stringWithFormat:@"%llu", target]),
            text(owner.context, name), text(owner.context, args)};
          [owner invoke:"peachSwiftEvent" count:3 args:values];
        });
      }];
    return nil;
  }
#endif
  if ([op isEqualToString:@"textInput"]) {
    const peach_node target = node(1);
    __weak PeachMacRuntime* weak = self;
    NSMutableDictionary* config = [record(2) mutableCopy];
    // paste needs a synchronous result, before AppKit edits the selection
    config[@"pasteHandler"] = ^BOOL(NSArray* items) {
      PeachMacRuntime* owner = weak;
      if (!owner || owner.context != context) return NO;
      peach::JscApiLock lock(context);
      NSData* data = [NSJSONSerialization dataWithJSONObject:@{@"items":items} options:0 error:nil];
      if (!data) return NO;
      NSString* json = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
      const JSValueRef values[] = {text(context, [NSString stringWithFormat:@"%llu", target]),
        text(context, @"paste"), text(context, json)};
      return [owner invoke:"peachTextInputEvent" count:3 args:values];
    };
    [_mount textInput:target props:config emit:^(NSString* name, NSDictionary* payload) {
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachMacRuntime* owner = weak;
        if (!owner || owner.context != context) return;
        const BOOL focus = [name isEqualToString:@"focus"];
        if ((focus || [name isEqualToString:@"blur"]) && focus != [owner.mount textInputFocused:target]) return;
        peach::JscApiLock lock(context);
        NSData* data = [NSJSONSerialization dataWithJSONObject:payload options:0 error:nil];
        NSString* json = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        const JSValueRef values[] = {text(context, [NSString stringWithFormat:@"%llu", target]),
          text(context, name), text(context, json)};
        [owner invoke:"peachTextInputEvent" count:3 args:values];
      });
    }];
    return nil;
  }
  if ([op isEqualToString:@"textInputRelease"]) { [_mount releaseTextInput:node(1)]; return nil; }
  if ([op isEqualToString:@"textInputCommand"]) {
    id arguments = [NSJSONSerialization JSONObjectWithData:[string(3) dataUsingEncoding:NSUTF8StringEncoding]
      options:0 error:nil];
    if (![arguments isKindOfClass:NSArray.class]) {
      *exception = text(context, @"text input commands require an argument array");
      return nil;
    }
    [_mount textInputCommand:node(1) name:string(2) args:arguments];
    return nil;
  }
  if ([op isEqualToString:@"webView"]) {
    const peach_node target = node(1);
    __weak PeachMacRuntime* weak = self;
    [_mount webView:target props:record(2) emit:^(NSString* event, NSDictionary* payload) {
      PeachMacRuntime* owner = weak;
      if (!owner.context) return;
      peach::JscApiLock lock(owner.context);
      NSData* json = [NSJSONSerialization dataWithJSONObject:payload options:0 error:nil];
      JSValueRef values[] = {text(owner.context, [NSString stringWithFormat:@"%llu", target]),
        text(owner.context, event), text(owner.context, [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding])};
      [owner invoke:"peachWebViewEvent" count:3 args:values];
    }];
    return nil;
  }
  if ([op isEqualToString:@"webViewCommand"]) {
    NSArray* arguments = [NSJSONSerialization JSONObjectWithData:[string(3) dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    [_mount webViewCommand:node(1) command:string(2) arguments:arguments];
    return nil;
  }
  if ([op isEqualToString:@"webViewPolicy"]) { [NSClassFromString(@"PeachWebView") policy:number(2) allowed:number(1)]; return nil; }
  if ([op isEqualToString:@"webViewRelease"]) { [_mount releaseWebView:node(1)]; return nil; }
  if ([op isEqualToString:@"safeAreaProvider"]) {
    const peach_node target = node(1);
    __weak PeachMacRuntime* weak = self;
    const BOOL notifyInsets = number(2) != 0;
    const BOOL notifyAttachment = number(3) != 0;
    void (^changed)(NSDictionary*) = ^(NSDictionary* metrics) {
      if (metrics[@"attached"] ? !notifyAttachment : !notifyInsets) return;
      PeachMacRuntime* owner = weak;
      if (!owner.context) return;
      peach::JscApiLock lock(owner.context);
      JSValueRef values[] = {text(owner.context, [NSString stringWithFormat:@"%llu", target]), nativeValue(owner.context, metrics)};
      [owner invoke:"peachSafeAreaChanged" count:2 args:values];
    };
    [_mount safeArea:target changed:changed];
    return nil;
  }
  if ([op isEqualToString:@"reload"]) { PeachMacReloadDev(); return nil; }
  if ([op isEqualToString:@"deviceMetrics"]) return [self deviceMetrics];
  if ([op isEqualToString:@"platformConstants"]) return @{@"interfaceIdiom": @"mac", @"osVersion": NSProcessInfo.processInfo.operatingSystemVersionString,
    @"systemName": @"macOS", @"isTesting": @NO, @"forceTouchAvailable": @NO, @"isMacCatalyst": @NO,
    @"isRTL": @(_root.userInterfaceLayoutDirection == NSUserInterfaceLayoutDirectionRightToLeft)};
  if ([op isEqualToString:@"log"] || [op isEqualToString:@"error"]) { fprintf(stderr, "%s\n", string(1).UTF8String); return nil; }
  if ([op isEqualToString:@"createSurface"]) {
    status = _surface ? PEACH_E_STATE : peach_surface_create(_core, &_device, &_surface);
    if (status == PEACH_OK) status = peach_scroll_host(_core, _surface, PEACH_SCROLL_HOST_PLATFORM);
    if (const peach_core_impl::SurfaceScope created(_core, _surface); status == PEACH_OK && created) {
      __weak PeachMacMount* mount = _mount;
      _core->active->requestScroll = [mount](peach_node node, double x, double y) {
        [mount scroll:{node, peach::core_calls::ScrollCommand::To, x, y}];
      };
      status = peach_focus_set_native_handler(_core, +[](void* user, peach_node node, uint32_t focused) {
        [((__bridge PeachMacRuntime*)user).mount textInputCommand:node name:focused ? @"focus" : @"blur" args:@[]];
      }, (__bridge void*)self);
    }
    result = @(_surface);
  } else if ([op isEqualToString:@"setDevice"]) { [self resize]; }
  else if ([op isEqualToString:@"resourceData"]) {
    const auto resource = peach::jsc::resourceId(context, count > 1 ? args[1] : nullptr);
    const auto* entry = peach_core_impl::resourceOf(_core, resource);
    NSData* data = entry ? bytes(2) : nil;
    if (entry && data.length) {
      [(_shared ?: self) loadImage:resource address:@(entry->url.c_str()) data:data];
    } else if (entry) peach_core_resource_size(_core, resource, 0, 0, 0);
  }
  else if ([op isEqualToString:@"animateScroll"]) status = peach_core_animate_scroll(_core, node(1), number(2), number(3));
  else if (const auto command = peach::jsc::scrollCommand(context, operation, number, exception)) {
    if (*exception) return nil;
    [_mount scroll:*command];
    _requested = YES;
    if (_wake) _wake();
  }
  else if ([op isEqualToString:@"frame"]) status = peach_mount_frame(_core, _surface, number(1));
#if PEACH_NATIVE_MARKDOWN
  else if ([op isEqualToString:@"markdown"]) {
    JSObjectRef present = count == 11 && JSValueIsObject(context, args[10])
      ? JSValueToObject(context, args[10], exception) : nullptr;
    if (!present || !JSObjectIsFunction(context, present) || peach::core_calls::transaction(_core, _surface) || _core->active->layoutBatch) {
      *exception = text(context, @"markdown requires a presentation callback outside a transaction");
      return nil;
    }
    const double edit = number(4), first = number(8), end = number(9);
    if (!(edit >= 0 && edit <= 2 && std::floor(edit) == edit &&
          first >= -1 && first <= UINT32_MAX && std::floor(first) == first &&
          end >= 0 && end <= UINT32_MAX && std::floor(end) == end)) {
      *exception = text(context, @"invalid markdown edit or window");
      return nil;
    }
    const auto mode = static_cast<PeachMarkdownEdit>(edit);
    NSData* configData = [string(3) dataUsingEncoding:NSUTF8StringEncoding];
    const std::string_view configuration(
        configData.length ? static_cast<const char*>(configData.bytes) : "", configData.length);
    NSData* source = [string(2) dataUsingEncoding:NSUTF8StringEncoding];
    const std::string_view bytes(source.length ? static_cast<const char*>(source.bytes) : "", source.length);
    if (!_markdown) _markdown = [[PeachMarkdown alloc] initWithCore:_core];
    if (first < 0) _core->active->layoutBatch.emplace();
    NSDictionary* update = nil;
    size_t sealedSource = 0;
    const BOOL streaming = JSValueToBoolean(context, args[5]);
    status = [_markdown update:node(1) surface:_surface bytes:bytes configuration:configuration edit:mode
                      streaming:streaming full:JSValueToBoolean(context, args[6])
                     taskToggle:JSValueToBoolean(context, args[7]) firstRow:int64_t(first) endRow:uint32_t(end)
                   sealedSource:&sealedSource result:&update];
    if (!status && update) {
      JSValueRef response = nativeValue(context, update);
      JSObjectCallAsFunction(context, present, nullptr, 1, &response, exception);
    } else if (!status) result = @(sealedSource);
    abandon(_core, _surface);
    if (first < 0) peach_core_impl::finishLayoutBatch(_core);
  } else if ([op isEqualToString:@"markdownTask"]) {
    NSDictionary* event = nil;
    status = _markdown ? [_markdown toggleTask:node(1) block:uint32_t(number(2)) result:&event] : PEACH_E_STATE;
    result = event;
  } else if ([op isEqualToString:@"markdownImageSource"]) {
    result = [_mount imageZoomSource:node(1)];
  } else if ([op isEqualToString:@"markdownRelease"]) {
    status = [_markdown releaseNode:node(1)];
  } else if ([op isEqualToString:@"markdownPrefetch"] && count >= 2) {
    NSData* source = [string(1) dataUsingEncoding:NSUTF8StringEncoding];
    const std::string_view bytes(source.length ? static_cast<const char*>(source.bytes) : "", source.length);
    const BOOL streaming = count >= 3 && JSValueToBoolean(context, args[2]);
    [PeachMarkdown prefetch:bytes streaming:streaming];
  }
#else
  else if ([op isEqualToString:@"markdownPrefetch"]) {}
#endif
  else if ([op isEqualToString:@"localAuthenticationStatus"]) {
    static void* laHandle = dlopen("/System/Library/Frameworks/LocalAuthentication.framework/LocalAuthentication", RTLD_LAZY);
    (void)laHandle;
    Class laContextClass = NSClassFromString(@"LAContext");
    LAContext* authentication = laContextClass ? [[laContextClass alloc] init] : nil;
    NSError* error = nil;
    BOOL available = authentication && [authentication canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
                                                  error:&error];
    NSMutableDictionary* current = [@{
      @"available": @(available),
      @"biometryType": authentication.biometryType == LABiometryTypeTouchID ? @"touchID" : @"none",
    } mutableCopy];
    if (error) current[@"errorCode"] = @(error.code);
    result = current;
  }
  else if ([op isEqualToString:@"localAuthenticate"]) {
    PeachMacRuntime* host = _shared ?: self;
    JSObjectRef callback = count == 3 && JSValueIsString(context, args[1]) && JSValueIsObject(context, args[2])
      ? JSValueToObject(context, args[2], exception) : nullptr;
    if (!callback || !JSObjectIsFunction(context, callback) || host->_localAuthentication) return @NO;
    static void* laHandle = dlopen("/System/Library/Frameworks/LocalAuthentication.framework/LocalAuthentication", RTLD_LAZY);
    Class laContextClass = NSClassFromString(@"LAContext");
    LAContext* authentication = laContextClass ? [[laContextClass alloc] init] : nil;
    if (!authentication) return @NO;
    authentication.localizedFallbackTitle = @"";
    host->_localAuthentication = authentication;
    host->_localAuthenticationCallback = callback;
    JSValueProtect(context, callback);
    __weak PeachMacRuntime* weakHost = host;
    [authentication evaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
                   localizedReason:string(1)
                             reply:^(BOOL success, NSError* error) {
      dispatch_async(dispatch_get_main_queue(), ^{
        PeachMacRuntime* owner = weakHost;
        if (!owner || owner->_localAuthentication != authentication) return;
        owner->_localAuthentication = nil;
        owner->_localAuthenticationCallback = nullptr;
        NSString* code = nil;
        if (!success) {
          static NSString* laDomain = ^{
            NSString* __unsafe_unretained* sym = laHandle
              ? static_cast<NSString* __unsafe_unretained*>(dlsym(laHandle, "LAErrorDomain")) : nullptr;
            return sym ? *sym : @"com.apple.LocalAuthentication";
          }();
          switch ([error.domain isEqualToString:laDomain] ? error.code : 0) {
            case LAErrorUserCancel: case LAErrorAppCancel: case LAErrorSystemCancel: case LAErrorUserFallback: break;
            case LAErrorBiometryLockout: code = @"E_LOCAL_AUTH_LOCKOUT"; break;
            case LAErrorBiometryNotEnrolled: code = @"E_LOCAL_AUTH_NOT_ENROLLED"; break;
            case LAErrorPasscodeNotSet: code = @"E_LOCAL_AUTH_PASSCODE_NOT_SET"; break;
            default: code = @"E_LOCAL_AUTH_FAILED"; break;
          }
        }
        peach::JscApiLock lock(context);
        const auto null = JSValueMakeNull(context);
        const JSValueRef values[] = {JSValueMakeBoolean(context, success),
          code ? text(context, code) : null, error ? text(context, error.localizedDescription) : null};
        JSValueRef failure = nullptr;
        JSObjectCallAsFunction(context, callback, nullptr, 3, values, &failure);
        JSValueUnprotect(context, callback);
        if (failure) [owner report:failure];
        if (owner->_wake) owner->_wake();
      });
    }];
    result = @YES;
  }
  else if ([op isEqualToString:@"getImageSize"]) {
    const double request = number(1);
    __weak PeachMacRuntime* weakSelf = self;
    [PeachMacImageStore.shared sizeForAddress:string(2) headers:nil done:^(CGSize size, NSError*) {
      PeachMacRuntime* owner = weakSelf;
      if (!owner || owner->_context != context) return;
      peach::JscApiLock lock(context);
      JSValueRef values[] = {JSValueMakeNumber(context, request),
        JSValueMakeNumber(context, size.width), JSValueMakeNumber(context, size.height)};
      [owner invoke:"peachImageSizeResult" count:3 args:values];
    }];
  }
  else if ([op isEqualToString:@"imagePrefetch"] && count >= 2) {
    const double width = count >= 3 ? number(2) : 0;
    const double height = count >= 4 ? number(3) : 0;
    const CGFloat scale = _root.window.backingScaleFactor ?: NSScreen.mainScreen.backingScaleFactor ?: 2.0;
    const double maxSide = std::max(width, height);
    const double maxPixels = maxSide > 0 && std::isfinite(maxSide) ? std::ceil(maxSide * scale) : 0;
    if (JSValueIsString(context, args[1])) {
      NSString* url = string(1);
      if (url.length) [PeachMacImageStore.shared prefetch:url maxPixels:maxPixels done:nil];
    } else if (JSValueIsArray(context, args[1])) {
      JSObjectRef arr = JSValueToObject(context, args[1], nullptr);
      JSStringRef lenKey = JSStringCreateWithUTF8CString("length");
      const double len = JSValueToNumber(context, JSObjectGetProperty(context, arr, lenKey, nullptr), nullptr);
      JSStringRelease(lenKey);
      const uint32_t limit = std::isfinite(len) && len > 0 ? std::min<uint32_t>(uint32_t(len), 64) : 0;
      for (uint32_t i = 0; i < limit; ++i) {
        JSValueRef item = JSObjectGetPropertyAtIndex(context, arr, i, nullptr);
        if (!JSValueIsString(context, item)) continue;
        NSString* url = ::string(context, item);
        if (url.length) [PeachMacImageStore.shared prefetch:url maxPixels:maxPixels done:nil];
      }
    }
  }
  else if ([op isEqualToString:@"virtualView"]) {
    if (_virtualViews.configure(node(1), number(2) != 0, static_cast<int>(number(3)))) {
      _requested = YES;
      if (_wake) _wake();
    }
  }
  else if ([op isEqualToString:@"measure"]) {
    JSObjectRef callback = JSValueToObject(context, args[2], exception);
    JSValueProtect(context, callback);
    _measurements.emplace(++_nextCallback, Measurement{node(1), callback});
    _requested = YES;
    if (self.wake) self.wake();
  }
  else if ([op isEqualToString:@"uiMeasure"]) result = [self geometry:node(1)] ?: NSNull.null;
  else if ([op isEqualToString:@"wheelResolve"]) {
    NSNumber* held = @(uint32_t(number(1)));
    NSEvent* event = _heldWheels[held];
    [_heldWheels removeObjectForKey:held];
    // sending directly to the window bypasses the local monitor
    if (event && peach_input_wheel_resolve(_core, _surface, held.unsignedIntValue, number(2) != 0) == PEACH_WHEEL_PASSED)
      [event.window sendEvent:event];
  }
  else if ([op isEqualToString:@"toggle"]) {
    const peach_node target = node(1);
    __weak PeachMacRuntime* weak = self;
    [_mount toggle:target label:string(2) value:number(3) acknowledged:number(4) revision:number(5) changed:^(BOOL value, NSInteger count, NSInteger revision) {
      PeachMacRuntime* owner = weak;
      if (!owner.context) return;
      peach::JscApiLock lock(owner.context);
      JSValueRef args[] = {text(owner.context, [NSString stringWithFormat:@"%llu", target]), JSValueMakeBoolean(owner.context, value), JSValueMakeNumber(owner.context, count), JSValueMakeNumber(owner.context, revision)};
      [owner invoke:"peachControlEvent" count:4 args:args];
    }];
#if PEACH_NATIVE_WEBGPU
  } else if ([op isEqualToString:@"gpuAPI"]) {
    *jsResult = [self gpuAPI];
  } else if ([op isEqualToString:@"gpuCanvas"] && count == 3 && JSValueIsObject(context, args[2])) {
    [self gpuAPI];
    __weak PeachMacRuntime* weak = self;
    JSObjectRef canvas = [_mount gpuCanvas:_context node:node(1) requestFrame:^{
      PeachMacRuntime* owner = weak;
      if (owner.wake) owner.wake();
    }];
    if (canvas) {
      JSStringRef key = JSStringCreateWithUTF8CString("canvas");
      JSObjectSetProperty(context, canvas, key, args[2], kJSPropertyAttributeReadOnly, nullptr);
      JSStringRelease(key);
      if (_wake) _wake();
      *jsResult = canvas;
    } else *jsResult = JSValueMakeNull(context);
  } else if ([op isEqualToString:@"resetGPUCanvas"] && count == 2 && JSValueIsObject(context, args[1])) {
    PeachWebGPUResetHTMLCanvasContext(context, JSValueToObject(context, args[1], exception));
#endif
  } else if ([op isEqualToString:@"layerShader"] && (count == 5 || count == 6)) {
    if (count == 6 && JSValueIsNull(context, args[2])) {
      [_mount shaderAnimation:node(1) active:JSValueToBoolean(context, args[5])];
      _requested = YES;
      if (_wake) _wake();
      return nil;
    }
    status = [_mount shader:node(1) source:string(2) backdrop:JSValueToBoolean(context, args[3])
        size:number(4)] ? PEACH_OK : PEACH_E_HOST;
  } else if ([op isEqualToString:@"layerShaderUniforms"] && count == 3) {
    [_mount shaderUniforms:node(1) data:bytes(2)];
    _requested = YES;
    if (_wake) _wake();
#if PEACH_NATIVE_DRAWING
  } else if ([op isEqualToString:@"drawingAPI"]) {
    auto& runtime = static_cast<peach::JscRuntime&>([self nativeRuntime]);
    facebook::jsi::Value api(peach::drawingAPI(runtime, _device.scale,
        [core = _core] { return peach_core_impl::painterAppFonts(core); }));
    *jsResult = runtime.ref(api);
  } else if ([op isEqualToString:@"drawingAttach"]) {
    [_mount nativeView:node(1) view:peach::drawingView()];
  } else if ([op isEqualToString:@"drawingDetach"]) {
    [_mount nativeView:node(1) view:nil];
  } else if ([op isEqualToString:@"drawingPicture"]) {
    auto& runtime = static_cast<peach::JscRuntime&>([self nativeRuntime]);
    if (count != 3) {
      *exception = text(context, @"drawingPicture requires a node and picture");
      return nil;
    }
    try {
      peach::drawingPicture([_mount nativeViewForNode:node(1)], runtime, runtime.value(args[2]));
    } catch (const std::exception& error) {
      *exception = text(context, [NSString stringWithUTF8String:error.what()]);
    }
#endif
  } else if ([op isEqualToString:@"skinRipple"] && count == 4) {
    [_mount skinRipple:_root.window source:string(2) duration:number(3)];
    if (_wake) _wake();
  } else if ([op isEqualToString:@"destroySurface"]) {
    peach::core_calls::detachSurface(_core, _surface);
    peach_surface_destroy(_core, _surface);
    _surface = 0;
  } else *exception = text(context, [@"unsupported Mac core operation: " stringByAppendingString:op]);
  if (status != PEACH_OK) *exception = text(context, [NSString stringWithFormat:@"%@ refused (%u)", op, status]);
  return result;
}
@end
