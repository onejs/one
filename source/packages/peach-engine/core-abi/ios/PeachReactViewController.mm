#import "PeachReactViewController.h"
#import "PeachAccessibility.h"
#import "PeachDiagnostics.h"
#import "PeachDrawnRow.h"
#import "PeachProfiler.h"
#import "PeachRenderHighlights.h"
#import "PeachJSC.h"
#import "PeachImage.h"
#if TARGET_OS_SIMULATOR
#import "PeachKeyboard.h"
#endif
#import "PeachLaunchScreen.h"
#import "PeachMount.h"
#import "PeachNavigation.h"
#import "PeachPlatform.h"
#import "PeachSystemBars.h"
#import "PeachTableList.h"
#import "PeachViewPool.h"
#import "PeachGestures.h"
#import "PeachHitTest.h"
#import "PeachSimulatorTestSession.h"
#import <React/RCTRootView.h>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>
#include "../peach_core_css.h"
#include "../core/css.h"
#include "../native/PeachHostLoop.h"
#if PEACH_NATIVE_WEBGPU
#include "../gpu/webgpu_jsc.h"
#endif
#import "OneV3Updates.h"

NSString* const RCTContentDidAppearNotification = @"RCTContentDidAppearNotification";

#if TARGET_OS_SIMULATOR
@interface PeachReactViewController (SimulatorTest)
- (PeachSimulatorTestSession*)simulatorTest;
@end
#endif

// react-native-screens uses this duration for controller-owned status bar updates.
constexpr NSTimeInterval kSystemBarTransition = 0.4;

namespace {
struct FrameWork {
  double start;
  const char* driver = "display link";
  FrameWork() : start(PeachWorkTrackingEnabled ? CACurrentMediaTime() : 0) {}
  ~FrameWork() {
    if (!start) return;
    const double end = CACurrentMediaTime();
    PeachDiagnosticWork(PeachWorkKind::Tick, end, end - start, driver);
  }
};
}

#if PEACH_PLAIN_IOS
void PeachWarmKeyboardInputService(UIView* root) {
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    __weak UIView* weakRoot = root;
    OneLaunchScreenAfterRelease(^{
      dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        // a misspelling reaches the input daemon without creating a keyboard session.
        [[UITextChecker new] rangeOfMisspelledWordInString:@"helo wrld" range:NSMakeRange(0, 9)
          startingAt:0 wrap:NO language:@"en_US"];
      });
      [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer* timer) {
        UIView* view = weakRoot;
        UIWindow* window = view.window;
        const bool active = window.isKeyWindow && window.windowScene.activationState == UISceneActivationStateForegroundActive;
        const double now = CACurrentMediaTime();
        const auto input = PeachDiagnosticsInteraction(now);
        if (active && !input.idle) {
          if (std::isfinite(input.idleAt)) timer.fireDate = [NSDate dateWithTimeIntervalSinceNow:input.idleAt - now];
          return;
        }
        [timer invalidate];
        if (!active) return;
        // load TextInputUI and the shared toolbar symbols without taking first responder.
        (void)view.keyboardLayoutGuide;
        (void)view.inputAssistantItem;
      }];
    });
  });
}
#endif

static BOOL wantsCommandMenu(UIWindow* window) {
  return window.traitCollection.userInterfaceIdiom == UIUserInterfaceIdiomPad;
}

static BOOL hasRegisteredAppMenu;

@implementation PeachInputView
- (UIView*)inputCoordinateView { return self; }
- (NSArray*)accessibilityElements {
  NSArray* explicitElements = super.accessibilityElements;
  if (explicitElements) return explicitElements;
  PeachMount* mount = self.runtime.mount;
  // whoever reads the page's elements reads those out of sight too
  [mount applyControlChanges:YES];
  NSArray* elements = mount.rootView == self ? [mount mountedAccessibilityElements] : nil;
  return elements ?: PeachAccessibilityChildren(self);
}
// uikit's default walks the elements in document order, so an overlay lost to the content under it
- (id)accessibilityHitTest:(CGPoint)point withEvent:(UIEvent*)event API_AVAILABLE(ios(18.0)) {
  PeachMount* mount = self.runtime.mount;
  id hit = mount.rootView == self ? [mount accessibilityElementAt:point] : nil;
  return hit ?: [super accessibilityHitTest:point withEvent:event];
}
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (hasRegisteredAppMenu && self.window.rootViewController.viewIfLoaded == self && wantsCommandMenu(self.window))
    [UIMenuSystem.mainSystem setNeedsRebuild];
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_BEGAN, touches, event);
  [super touchesBegan:touches withEvent:event];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_MOVED, touches, event);
  [super touchesMoved:touches withEvent:event];
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_ENDED, touches, event);
  [super touchesEnded:touches withEvent:event];
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  PeachDeliverViewTouches(self, PEACH_TOUCH_CANCELLED, touches, event);
  [super touchesCancelled:touches withEvent:event];
}
@end

@interface PeachReactViewController (DevMenu)
- (void)showDevMenu;
- (void)openDevMenu;
- (BOOL)devMenuActive;
- (BOOL)hostKey:(const peach_key_event*)key;
- (NSDictionary*)commandSnapshot;
- (BOOL)runAppCommand:(NSString*)identifier;
- (void)mountAfterInput;
@end

// four fingers on the window, above whatever the app draws, open the dev menu;
// two quick four-finger taps reload. they recognize beside the app's own
// gestures, so a list's pan or a row's swipe never swallows them.
@interface PeachDevMenuGestures : NSObject <UIGestureRecognizerDelegate>
@property(nonatomic, weak) PeachReactViewController* owner;
@property(nonatomic, strong) UITapGestureRecognizer* open;
@property(nonatomic, strong) UITapGestureRecognizer* reload;
@end

@implementation PeachDevMenuGestures
- (instancetype)initWithOwner:(PeachReactViewController*)owner {
  if ((self = [super init])) {
    _owner = owner;
    _reload = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(reloadTapped)];
    _reload.numberOfTouchesRequired = 4;
    _reload.numberOfTapsRequired = 2;
    _open = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(openTapped)];
    _open.numberOfTouchesRequired = 4;
    [_open requireGestureRecognizerToFail:_reload];
    for (UITapGestureRecognizer* recognizer in @[_open, _reload]) {
      recognizer.delegate = self;
      recognizer.allowedTouchTypes = @[@(UITouchTypeDirect)];
    }
  }
  return self;
}
- (void)attachTo:(UIWindow*)window {
  if (_open.view == window) return;
  [self detach];
  [window addGestureRecognizer:_reload];
  [window addGestureRecognizer:_open];
}
- (void)detach {
  [_open.view removeGestureRecognizer:_open];
  [_reload.view removeGestureRecognizer:_reload];
}
- (void)openTapped { [_owner openDevMenu]; }
- (void)reloadTapped { [_owner reload]; }
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)recognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)other {
  return other != _open && other != _reload;
}
@end

@interface PeachInputWindow (Commands)
- (void)peachAppCommand:(UICommand*)command;
@end

static UICommand* appCommand(NSDictionary* command, BOOL withShortcut) {
  NSDictionary* shortcut = withShortcut ? command[@"shortcut"] : nil;
  NSString* title = command[@"label"];
  NSString* identifier = command[@"id"];
  SEL action = @selector(peachAppCommand:);
  UICommand* result;
  if (shortcut) {
    static NSDictionary<NSString*, NSString*>* inputs = @{
      @"arrowup": UIKeyInputUpArrow, @"arrowdown": UIKeyInputDownArrow,
      @"arrowleft": UIKeyInputLeftArrow, @"arrowright": UIKeyInputRightArrow,
      @"home": UIKeyInputHome, @"end": UIKeyInputEnd, @"pageup": UIKeyInputPageUp,
      @"pagedown": UIKeyInputPageDown, @"escape": UIKeyInputEscape,
      @"delete": UIKeyInputDelete, @"backspace": @"\b", @"tab": @"\t", @"enter": @"\r",
      @"f1": UIKeyInputF1, @"f2": UIKeyInputF2, @"f3": UIKeyInputF3, @"f4": UIKeyInputF4,
      @"f5": UIKeyInputF5, @"f6": UIKeyInputF6, @"f7": UIKeyInputF7, @"f8": UIKeyInputF8,
      @"f9": UIKeyInputF9, @"f10": UIKeyInputF10, @"f11": UIKeyInputF11, @"f12": UIKeyInputF12,
    };
    NSString* key = shortcut[@"key"];
    const NSUInteger flags = [shortcut[@"modifiers"] unsignedIntegerValue];
    UIKeyModifierFlags modifiers = (flags & PEACH_KEY_SHIFT ? UIKeyModifierShift : 0) |
      (flags & PEACH_KEY_CONTROL ? UIKeyModifierControl : 0) |
      (flags & PEACH_KEY_ALT ? UIKeyModifierAlternate : 0) |
      (flags & PEACH_KEY_META ? UIKeyModifierCommand : 0);
    UIKeyCommand* binding = [UIKeyCommand commandWithTitle:title image:nil action:action
      input:inputs[key] ?: key modifierFlags:modifiers propertyList:identifier];
    binding.discoverabilityTitle = title;
    binding.wantsPriorityOverSystemBehavior = YES;
    result = binding;
  } else {
    result = [UICommand commandWithTitle:title image:nil action:action propertyList:identifier];
  }
  result.attributes = [command[@"enabled"] boolValue] ? 0 : UIMenuElementAttributesDisabled;
  result.state = [command[@"checked"] boolValue] ? UIMenuElementStateOn : UIMenuElementStateOff;
  return result;
}

void PeachBuildCommandMenu(id<UIMenuBuilder> builder) {
  if (!hasRegisteredAppMenu || builder.system != UIMenuSystem.mainSystem) return;
  PeachReactViewController* owner = nil;
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if (![scene isKindOfClass:UIWindowScene.class]) continue;
    UIWindow* window = static_cast<UIWindowScene*>(scene).keyWindow;
    if (wantsCommandMenu(window) && [window.rootViewController isKindOfClass:PeachReactViewController.class]) {
      owner = static_cast<PeachReactViewController*>(window.rootViewController);
      break;
    }
  }
  NSDictionary* snapshot = [owner commandSnapshot];
  NSMutableDictionary<NSString*, NSDictionary*>* commands = [NSMutableDictionary dictionary];
  for (NSDictionary* command in snapshot[@"commands"]) commands[command[@"id"]] = command;
  NSDictionary* standard = @{@"File": UIMenuFile, @"Edit": UIMenuEdit, @"View": UIMenuView, @"Window": UIMenuWindow};
  for (NSDictionary* group in snapshot[@"menu"]) {
    NSMutableArray<UIMenuElement*>* sections = [NSMutableArray array];
    NSMutableArray<UICommand*>* items = [NSMutableArray array];
    for (NSString* identifier in group[@"items"]) {
      if ([identifier isEqualToString:@"-"]) {
        if (items.count) [sections addObject:[UIMenu menuWithTitle:@"" image:nil identifier:nil
          options:UIMenuOptionsDisplayInline children:[items copy]]];
        [items removeAllObjects];
      } else if (commands[identifier] && !commands[identifier][@"role"]) {
        [items addObject:appCommand(commands[identifier], YES)];
      }
    }
    if (items.count) [sections addObject:[UIMenu menuWithTitle:@"" image:nil identifier:nil
      options:UIMenuOptionsDisplayInline children:items]];
    if (!sections.count) continue;
    NSString* label = group[@"label"];
    NSString* parent = standard[label];
    UIMenu* menu = [UIMenu menuWithTitle:parent ? @"" : label image:nil identifier:nil
      options:parent ? UIMenuOptionsDisplayInline : 0 children:sections];
    if (parent && [builder menuForIdentifier:parent])
      [builder insertChildMenu:menu atStartOfMenuForIdentifier:parent];
    else if ([builder menuForIdentifier:UIMenuEdit])
      [builder insertSiblingMenu:menu beforeMenuForIdentifier:UIMenuEdit];
    else
      [builder insertChildMenu:menu atEndOfMenuForIdentifier:UIMenuRoot];
  }
}

// KeyboardEvent.key: a named key, else the character the press types
static NSString* domKey(UIKey* key) {
  switch (key.keyCode) {
    case UIKeyboardHIDUsageKeyboardTab: return @"Tab";
    case UIKeyboardHIDUsageKeyboardReturnOrEnter:
    case UIKeyboardHIDUsageKeypadEnter: return @"Enter";
    case UIKeyboardHIDUsageKeyboardEscape: return @"Escape";
    case UIKeyboardHIDUsageKeyboardSpacebar: return @" ";
    case UIKeyboardHIDUsageKeyboardDeleteOrBackspace: return @"Backspace";
    case UIKeyboardHIDUsageKeyboardDeleteForward: return @"Delete";
    case UIKeyboardHIDUsageKeyboardUpArrow: return @"ArrowUp";
    case UIKeyboardHIDUsageKeyboardDownArrow: return @"ArrowDown";
    case UIKeyboardHIDUsageKeyboardLeftArrow: return @"ArrowLeft";
    case UIKeyboardHIDUsageKeyboardRightArrow: return @"ArrowRight";
    case UIKeyboardHIDUsageKeyboardHome: return @"Home";
    case UIKeyboardHIDUsageKeyboardEnd: return @"End";
    case UIKeyboardHIDUsageKeyboardPageUp: return @"PageUp";
    case UIKeyboardHIDUsageKeyboardPageDown: return @"PageDown";
    case UIKeyboardHIDUsageKeyboardLeftShift:
    case UIKeyboardHIDUsageKeyboardRightShift: return @"Shift";
    case UIKeyboardHIDUsageKeyboardLeftControl:
    case UIKeyboardHIDUsageKeyboardRightControl: return @"Control";
    case UIKeyboardHIDUsageKeyboardLeftAlt:
    case UIKeyboardHIDUsageKeyboardRightAlt: return @"Alt";
    case UIKeyboardHIDUsageKeyboardLeftGUI:
    case UIKeyboardHIDUsageKeyboardRightGUI: return @"Meta";
    case UIKeyboardHIDUsageKeyboardCapsLock: return @"CapsLock";
    default: break;
  }
  // with control or command the character is the key's own, as chrome reports it
  const UIKeyModifierFlags flags = key.modifierFlags;
  NSString* typed = flags & (UIKeyModifierControl | UIKeyModifierCommand)
    ? (flags & UIKeyModifierShift ? key.charactersIgnoringModifiers.uppercaseString : key.charactersIgnoringModifiers)
    : key.characters;
  return typed.length ? typed : @"Unidentified";
}

static NSString* domCode(UIKeyboardHIDUsage usage) {
  if (usage >= UIKeyboardHIDUsageKeyboardA && usage <= UIKeyboardHIDUsageKeyboardZ)
    return [NSString stringWithFormat:@"Key%c", char('A' + (usage - UIKeyboardHIDUsageKeyboardA))];
  if (usage >= UIKeyboardHIDUsageKeyboard1 && usage <= UIKeyboardHIDUsageKeyboard9)
    return [NSString stringWithFormat:@"Digit%d", int(usage - UIKeyboardHIDUsageKeyboard1 + 1)];
  switch (usage) {
    case UIKeyboardHIDUsageKeyboard0: return @"Digit0";
    case UIKeyboardHIDUsageKeyboardTab: return @"Tab";
    case UIKeyboardHIDUsageKeyboardReturnOrEnter: return @"Enter";
    case UIKeyboardHIDUsageKeypadEnter: return @"NumpadEnter";
    case UIKeyboardHIDUsageKeyboardEscape: return @"Escape";
    case UIKeyboardHIDUsageKeyboardSpacebar: return @"Space";
    case UIKeyboardHIDUsageKeyboardDeleteOrBackspace: return @"Backspace";
    case UIKeyboardHIDUsageKeyboardDeleteForward: return @"Delete";
    case UIKeyboardHIDUsageKeyboardUpArrow: return @"ArrowUp";
    case UIKeyboardHIDUsageKeyboardDownArrow: return @"ArrowDown";
    case UIKeyboardHIDUsageKeyboardLeftArrow: return @"ArrowLeft";
    case UIKeyboardHIDUsageKeyboardRightArrow: return @"ArrowRight";
    case UIKeyboardHIDUsageKeyboardHome: return @"Home";
    case UIKeyboardHIDUsageKeyboardEnd: return @"End";
    case UIKeyboardHIDUsageKeyboardPageUp: return @"PageUp";
    case UIKeyboardHIDUsageKeyboardPageDown: return @"PageDown";
    case UIKeyboardHIDUsageKeyboardLeftShift: return @"ShiftLeft";
    case UIKeyboardHIDUsageKeyboardRightShift: return @"ShiftRight";
    case UIKeyboardHIDUsageKeyboardLeftControl: return @"ControlLeft";
    case UIKeyboardHIDUsageKeyboardRightControl: return @"ControlRight";
    case UIKeyboardHIDUsageKeyboardLeftAlt: return @"AltLeft";
    case UIKeyboardHIDUsageKeyboardRightAlt: return @"AltRight";
    case UIKeyboardHIDUsageKeyboardLeftGUI: return @"MetaLeft";
    case UIKeyboardHIDUsageKeyboardRightGUI: return @"MetaRight";
    case UIKeyboardHIDUsageKeyboardCapsLock: return @"CapsLock";
    default: return @"";
  }
}

// the mounted node under a released touch, for the profiler's tap span
static void profileTap(UITouch* touch) {
  peach_node node = 0;
  for (UIView* view = touch.view; view; view = view.superview) {
    if (!node && PeachIsHitView(view)) node = static_cast<id<PeachHitView>>(view).peachNode;
    if (node && [view isKindOfClass:PeachInputView.class]) {
      if (peach_core* core = static_cast<PeachInputView*>(view).runtime.core)
        PeachProfilerInput(PeachInteractionKind::Tap, core, node);
      return;
    }
  }
}

@implementation PeachInputWindow {
  BOOL _diagnosticTouchMoved;
  CGPoint _touchDownPoint;
  BOOL _deliveringTouches;
  NSMapTable<UITouch*, NSArray<PeachDrawnRowView*>*>* _touchedRows;
  __weak PeachReactViewController* _inputMountOwner;
  UIKey* _held;
  BOOL _heldFired;
  NSTimeInterval _activeSince;
  NSTimeInterval _shakeBegan;
}
- (instancetype)initWithWindowScene:(UIWindowScene*)scene {
  if ((self = [super initWithWindowScene:scene])) {
    _shakeBegan = -INFINITY;
    _activeSince = scene.activationState == UISceneActivationStateForegroundActive
      ? NSProcessInfo.processInfo.systemUptime : INFINITY;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(sceneActivated) name:UISceneDidActivateNotification object:scene];
    [center addObserver:self selector:@selector(sceneDeactivated) name:UISceneWillDeactivateNotification object:scene];
  }
  return self;
}
- (void)sceneActivated { _activeSince = NSProcessInfo.processInfo.systemUptime; }
- (void)sceneDeactivated { _activeSince = INFINITY; }
- (void)holdDrawnRowsForTouch:(UITouch*)touch {
  if ([_touchedRows objectForKey:touch]) return;
  NSMutableArray<PeachDrawnRowView*>* rows = nil;
  UIView* hit = touch.view;
  for (UIView* view = hit; view && view != self; view = view.superview) {
    if (![view isKindOfClass:PeachTableCell.class]) continue;
    auto* cell = static_cast<PeachTableCell*>(view);
    UIView* content = cell.contentView;
    if (hit != content && ![hit isDescendantOfView:content]) continue;
    if (!rows) rows = [NSMutableArray array];
    [cell.drawnRow beginTouch];
    [rows addObject:cell.drawnRow];
  }
  if (!rows) return;
  if (!_touchedRows) _touchedRows = [NSMapTable strongToStrongObjectsMapTable];
  [_touchedRows setObject:rows forKey:touch];
}
- (void)releaseDrawnRowsAfterTouches:(NSSet<UITouch*>*)touches {
  if (!_touchedRows.count) return;
  NSMutableArray<UITouch*>* finished = nil;
  for (UITouch* touch in _touchedRows) {
    // uikit overlays can take a touch without delivering its cancellation to this window.
    if (touch.phase != UITouchPhaseEnded && touch.phase != UITouchPhaseCancelled &&
        touch.window == self && [touches containsObject:touch]) continue;
    if (!finished) finished = [NSMutableArray array];
    [finished addObject:touch];
  }
  for (UITouch* touch in finished) {
    NSArray<PeachDrawnRowView*>* rows = [_touchedRows objectForKey:touch];
    [_touchedRows removeObjectForKey:touch];
    for (PeachDrawnRowView* row in rows) [row endTouch];
  }
}
- (void)sendEvent:(UIEvent*)event {
  PeachBeginGestureEvent();
  if (event.type != UIEventTypeTouches) {
    [super sendEvent:event];
    return;
  }
  NSSet<UITouch*>* touches = event.allTouches;
  for (UITouch* touch in touches) {
    if (touch.window != self) continue;
#if TARGET_OS_SIMULATOR
    [self.peachOwner.simulatorTest touchPhase:touch.phase];
#endif
    switch (touch.phase) {
      case UITouchPhaseBegan:
        [self holdDrawnRowsForTouch:touch];
        _diagnosticTouchMoved = NO;
        if (PeachProfilerActive) _touchDownPoint = [touch locationInView:self];
        PeachDiagnosticTouch(PeachDiagnosticTouchPhase::Down, touch.timestamp);
        break;
      case UITouchPhaseMoved:
        if (!_diagnosticTouchMoved) {
          _diagnosticTouchMoved = YES;
          PeachDiagnosticTouch(PeachDiagnosticTouchPhase::FirstMove, touch.timestamp);
        } else {
          PeachDiagnosticMotion();
        }
        break;
      case UITouchPhaseEnded:
        PeachDiagnosticTouch(PeachDiagnosticTouchPhase::Up, touch.timestamp);
        if (PeachProfilerActive) {
          const CGPoint point = [touch locationInView:self];
          // a touch that travelled is a drag even when nothing scrolled
          if (std::hypot(point.x - _touchDownPoint.x, point.y - _touchDownPoint.y) < 10)
            profileTap(touch);
        }
        break;
      case UITouchPhaseCancelled:
        PeachDiagnosticTouch(PeachDiagnosticTouchPhase::Cancel, touch.timestamp);
        break;
      default:
        break;
    }
  }
  const BOOL wasDelivering = _deliveringTouches;
  _deliveringTouches = YES;
  {
    const PeachStallPhaseScope inputPhase(PeachStallPhase::Input);
    [super sendEvent:event];
    [self releaseDrawnRowsAfterTouches:touches];
  }
  _deliveringTouches = wasDelivering;
  if (!wasDelivering) {
    PeachReactViewController* owner = _inputMountOwner;
    _inputMountOwner = nil;
    [owner mountAfterInput];
  }
}
- (BOOL)deferInputMount:(PeachReactViewController*)owner {
  if (!_deliveringTouches) return NO;
  _inputMountOwner = owner;
  return YES;
}
- (PeachReactViewController*)peachOwner {
  return [self.rootViewController isKindOfClass:PeachReactViewController.class]
    ? static_cast<PeachReactViewController*>(self.rootViewController) : nil;
}
// presses reach the window last in the responder chain, so a native text field keeps its own keys
- (NSSet<UIPress*>*)unconsumed:(NSSet<UIPress*>*)presses down:(BOOL)down {
  PeachReactViewController* owner = self.peachOwner;
  if (!owner) return presses;
  NSMutableSet<UIPress*>* rest = [NSMutableSet set];
  for (UIPress* press in presses) {
    UIKey* key = press.key;
    if (!key) {
      [rest addObject:press];
      continue;
    }
    if (down) {
      _held = key;
      _heldFired = NO;
    } else if (_held.keyCode == key.keyCode) _held = nil;
    if (![self send:key to:owner down:down repeat:NO time:press.timestamp]) [rest addObject:press];
  }
  return rest;
}
- (BOOL)send:(UIKey*)key to:(PeachReactViewController*)owner down:(BOOL)down repeat:(BOOL)repeat time:(NSTimeInterval)time {
  const UIKeyModifierFlags flags = key.modifierFlags;
  const char* name = domKey(key).UTF8String;
  const char* code = domCode(key.keyCode).UTF8String;
  const peach_key_event event{down ? PEACH_KEY_DOWN : PEACH_KEY_UP,
    uint32_t((flags & UIKeyModifierShift ? PEACH_KEY_SHIFT : 0) | (flags & UIKeyModifierControl ? PEACH_KEY_CONTROL : 0) |
      (flags & UIKeyModifierAlternate ? PEACH_KEY_ALT : 0) | (flags & UIKeyModifierCommand ? PEACH_KEY_META : 0) |
      (flags & UIKeyModifierAlphaShift ? PEACH_KEY_CAPS_LOCK : 0)),
    uint32_t(repeat), 0, name, std::strlen(name), code, std::strlen(code), time * 1000};
  return [owner hostKey:&event];
}
// uikit reports a held key only to key commands, at the user's key repeat rate; a focused native
// field outranks these, so it keeps its own keys. the system's fire at key down is the press itself
- (NSArray<UIKeyCommand*>*)keyCommands {
  static NSArray<UIKeyCommand*>* commands = ^{
    NSMutableArray<NSString*>* inputs = [NSMutableArray arrayWithArray:@[UIKeyInputUpArrow,
      UIKeyInputDownArrow, UIKeyInputLeftArrow, UIKeyInputRightArrow, UIKeyInputHome, UIKeyInputEnd,
      UIKeyInputPageUp, UIKeyInputPageDown, UIKeyInputDelete, @"\t", @"\r", @"\b"]];
    NSString* typed = @"abcdefghijklmnopqrstuvwxyz0123456789`-=[]\\;',./ ";
    for (NSUInteger index = 0; index < typed.length; index++)
      [inputs addObject:[typed substringWithRange:NSMakeRange(index, 1)]];
    NSMutableArray<UIKeyCommand*>* list = [NSMutableArray array];
    for (NSString* input in inputs)
      for (NSNumber* flags in @[@0, @(UIKeyModifierShift)])
        [list addObject:[UIKeyCommand keyCommandWithInput:input modifierFlags:flags.integerValue action:@selector(repeatKey:)]];
    return [list copy];
  }();
  PeachReactViewController* owner = self.peachOwner;
  if (!owner) return super.keyCommands;
  NSDictionary* snapshot = [owner commandSnapshot];
  NSMutableSet<NSString*>* menuCommands = [NSMutableSet set];
  if (wantsCommandMenu(self))
    for (NSDictionary* group in snapshot[@"menu"]) [menuCommands addObjectsFromArray:group[@"items"]];
  NSMutableArray<UIKeyCommand*>* bindings = [NSMutableArray array];
  for (NSDictionary* command in snapshot[@"commands"]) {
    if (!command[@"role"] && command[@"shortcut"] && [command[@"enabled"] boolValue] &&
        ![menuCommands containsObject:command[@"id"]])
      [bindings addObject:(UIKeyCommand*)appCommand(command, YES)];
  }
  if (owner.devMenuActive)
    [bindings addObject:[UIKeyCommand keyCommandWithInput:@"d" modifierFlags:UIKeyModifierCommand
      action:@selector(devMenuKey:)]];
  [bindings addObjectsFromArray:commands];
  return bindings;
}
- (void)validateCommand:(UICommand*)command {
  [super validateCommand:command];
  if (command.action != @selector(peachAppCommand:)) return;
  for (NSDictionary* entry in self.peachOwner.commandSnapshot[@"commands"]) {
    if (![entry[@"id"] isEqual:command.propertyList]) continue;
    command.attributes = [entry[@"enabled"] boolValue] ? 0 : UIMenuElementAttributesDisabled;
    command.state = [entry[@"checked"] boolValue] ? UIMenuElementStateOn : UIMenuElementStateOff;
    return;
  }
  command.attributes = UIMenuElementAttributesDisabled;
}
- (void)peachAppCommand:(UICommand*)command { [self.peachOwner runAppCommand:command.propertyList]; }
- (void)devMenuKey:(UIKeyCommand*)command { [self.peachOwner openDevMenu]; }
- (void)repeatKey:(UIKeyCommand*)command {
  PeachReactViewController* owner = self.peachOwner;
  UIKey* held = _held;
  if (!owner || ![held.charactersIgnoringModifiers isEqualToString:command.input]) return;
  if (!_heldFired) {
    _heldFired = YES;
    return;
  }
  [self send:held to:owner down:YES repeat:YES time:NSProcessInfo.processInfo.systemUptime];
}
- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
  NSSet* rest = [self unconsumed:presses down:YES];
  if (rest.count) [super pressesBegan:rest withEvent:event];
}
- (void)pressesEnded:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
  NSSet* rest = [self unconsumed:presses down:NO];
  if (rest.count) [super pressesEnded:rest withEvent:event];
}
- (void)pressesCancelled:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
  NSSet* rest = [self unconsumed:presses down:NO];
  if (rest.count) [super pressesCancelled:rest withEvent:event];
}
- (void)motionBegan:(UIEventSubtype)motion withEvent:(UIEvent*)event {
  [super motionBegan:motion withEvent:event];
  // the simulator leaves a motion event's timestamp at zero
  if (motion == UIEventSubtypeMotionShake)
    _shakeBegan = event.timestamp > 0 ? event.timestamp : NSProcessInfo.processInfo.systemUptime;
}
- (void)motionEnded:(UIEventSubtype)motion withEvent:(UIEvent*)event {
  [super motionEnded:motion withEvent:event];
  // a shake made with the phone locked or in another app can reach this one in the background
  // or as it returns, so the app has to be active for a second before one counts
  if (motion == UIEventSubtypeMotionShake && _shakeBegan >= _activeSince + 1 &&
      [self.rootViewController isKindOfClass:PeachReactViewController.class])
    [static_cast<PeachReactViewController*>(self.rootViewController) openDevMenu];
}
@end

@interface PeachDisplayLinkTarget : NSObject
@property(nonatomic, weak) PeachReactViewController* owner;
- (void)frame:(CADisplayLink*)link;
@end

@interface PeachReactViewController ()
- (void)frame:(CADisplayLink*)link;
- (void)portalLayoutChanged;
- (void)requestFrame;
- (void)armDisplayLink:(BOOL)armed;
- (BOOL)frameTurn:(double)timeMs;
- (peach::host::FrameResult)runDisplayFrameAt:(double)timeMs;
- (void)runTasks;
- (void)mountFrame:(const char*)reason;
- (void)runMount:(const char*)reason;
- (void)scheduleRuntime:(double)delayMs;
- (void)contentDidMount;
- (void)syncDiagnosticAnimation;
- (void)startSource:(NSString*)source update:(BOOL)update;
@end

@interface PeachPortalView : PeachInputView
@property(nonatomic, weak) PeachReactViewController* owner;
@end
@implementation PeachPortalView
- (void)layoutSubviews { [super layoutSubviews]; [self.owner portalLayoutChanged]; }
- (void)didMoveToWindow { [super didMoveToWindow]; [self.owner portalLayoutChanged]; }
@end

@implementation PeachDisplayLinkTarget
- (void)frame:(CADisplayLink*)link { [self.owner frame:link]; }
@end

@implementation PeachReactViewController {
  PeachJSC* _runtime;
  PeachMount* _mount;
  peach_rect _titlebarArea;
  CADisplayLink* _link;
  // this frame's work record and what its first step found
  FrameWork* _frameWork;
  BOOL _frameHasWork;
  BOOL _frameworkTurned;
  BOOL _frameHadNativeMotion;
  UIUpdateLink* _scrollFrameLink;
  double _pendingScrollFrameTime;
  BOOL _scrollFrameDispatching;
  NSTimer* _wakeTimer;
  NSTimer* _taskTimer;
  NSTimer* _heapSweepTimer;
  double _lastFrameAt;
  double _diagnosticFrameTimestamp;
  double _diagnosticFrameInterval;
  double _frameBurstStartedAt;
  double _heapSweepAt;
  double _lastHeapSweepAt;
  double _scrollCoastUntil;
  BOOL _appFrameRequested;
  NSUInteger _framesSinceHeapSweep;
  unsigned _heapSweeps;
  BOOL _retiredHeapPending;
  unsigned _framesSinceCollection;
  peach_device _device;
  uint32_t _colorTraits;
  NSURLSessionDataTask* _bundleTask;
  NSUInteger _loadGeneration;
  UIView* _devError;
  UIView* _devStatus;
  NSURLSessionDataTask* _symbolication;
  BOOL _started;
  BOOL _prewarmed;
  BOOL _reloadPending;
  BOOL _running;
  BOOL _headless;
  BOOL _devicePending;
  BOOL _contentAppeared;
  BOOL _scrollMountPending;
  BOOL _diagnosticCSSAnimation;
  NSMapTable<NSString*, PeachPortalView*>* _portals;
  NSMutableArray<NSString*>* _portalOrder;
  NSString* _routeRequests;
  NSString* _portalFrames;
  __weak UIWindow* _portalWindow;
  UIStatusBarStyle _systemBarStyle;
  BOOL _systemBarHidden;
  UIStatusBarAnimation _systemBarAnimation;
  BOOL _devMenuEnabled;
  PeachDevMenuGestures* _devMenuGestures;
#if TARGET_OS_SIMULATOR
  PeachSimulatorTestSession* _testSession;
#endif
}
#if TARGET_OS_SIMULATOR
- (PeachSimulatorTestSession*)simulatorTest { return _testSession; }
#endif
- (UIStatusBarStyle)preferredStatusBarStyle {
  NSNumber* style = PeachRouteWindowTrait(self, @"statusBarStyle");
  return style ? static_cast<UIStatusBarStyle>(style.integerValue) : _systemBarStyle;
}
- (BOOL)prefersStatusBarHidden {
  NSNumber* hidden = PeachRouteWindowTrait(self, @"statusBarHidden");
  return hidden ? hidden.boolValue : _systemBarHidden;
}
- (UIStatusBarAnimation)preferredStatusBarUpdateAnimation {
  NSNumber* animation = PeachRouteWindowTrait(self, @"statusBarAnimation");
  return animation ? static_cast<UIStatusBarAnimation>(animation.integerValue) : _systemBarAnimation;
}
- (BOOL)prefersHomeIndicatorAutoHidden { return PeachRouteWindowTrait(self, @"autoHideHomeIndicator").boolValue; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
  NSNumber* orientations = PeachRouteWindowTrait(self, @"orientation");
  return orientations ? static_cast<UIInterfaceOrientationMask>(orientations.unsignedIntegerValue) : [super supportedInterfaceOrientations];
}
- (void)setSystemBarStyle:(UIStatusBarStyle)style animated:(BOOL)animated {
  _systemBarStyle = style;
  if (animated) [UIView animateWithDuration:kSystemBarTransition animations:^{ [self setNeedsStatusBarAppearanceUpdate]; }];
  else [self setNeedsStatusBarAppearanceUpdate];
}
- (void)setSystemBarHidden:(BOOL)hidden animation:(UIStatusBarAnimation)animation {
  _systemBarHidden = hidden;
  _systemBarAnimation = animation;
  if (animation == UIStatusBarAnimationNone) [self setNeedsStatusBarAppearanceUpdate];
  else [UIView animateWithDuration:kSystemBarTransition animations:^{ [self setNeedsStatusBarAppearanceUpdate]; }];
}
- (void)loadView {
  // the launch screen's status bar holds until the app chooses one
  if ([[NSBundle.mainBundle objectForInfoDictionaryKey:@"UIStatusBarStyle"] isEqual:@"UIStatusBarStyleLightContent"])
    _systemBarStyle = UIStatusBarStyleLightContent;
  self.view = [PeachInputView new];
  self.view.backgroundColor = UIColor.systemBackgroundColor;
}
- (void)viewDidLoad {
  [super viewDidLoad];
  PeachStartDiagnostics();
  static dispatch_once_t symbolWarmOnce;
  dispatch_once(&symbolWarmOnce, ^{
    // warm both the base CoreGlyphs catalog and weight-interpolation master tables after first paint.
    OneLaunchScreenAfterRelease(^{
#if PEACH_NATIVE_WEBGPU
      PeachWebGPUPrewarmCache();
#endif
      dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        (void)[UIImage systemImageNamed:@"ellipsis"];
        UIImageSymbolConfiguration* interpolated =
            [UIImageSymbolConfiguration configurationWithPointSize:16
                                                            weight:UIImageSymbolWeightSemibold
                                                             scale:UIImageSymbolScaleMedium];
        (void)[UIImage systemImageNamed:@"ellipsis" withConfiguration:interpolated];
      });
    });
  });
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(reloadCommand:)
    name:@"RCTTriggerReloadCommandNotification" object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(applyPendingDevice)
    name:UIApplicationWillEnterForegroundNotification object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(collectInBackground)
    name:UIApplicationDidEnterBackgroundNotification object:nil];
  __weak PeachReactViewController* weakSelf = self;
  [self registerForTraitChanges:@[UITraitUserInterfaceStyle.class, UITraitAccessibilityContrast.class,
      UITraitUserInterfaceLevel.class, UITraitPreferredContentSizeCategory.class]
    withHandler:^(id<UITraitEnvironment> environment, UITraitCollection* previous) {
      PeachReactViewController* owner = weakSelf;
      if (!owner || !owner->_started) return;
      if (owner->_portals) [owner portalLayoutChanged];
      else [owner layoutChanged];
    }];
}
- (void)viewWillTransitionToSize:(CGSize)size
     withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator {
  [super viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
  PeachDiagnosticEvent(PeachDiagnosticKind::Rotation, size.width > size.height);
}
- (void)prewarmForLaunch {
  if (_started || _prewarmed || _portals) return;
  if ([NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"]) return;
  if ([OneV3Updates hasModuleSource] || [OneV3Updates sourceForLaunch]) return;
  NSString* source = [NSString stringWithContentsOfFile:[NSBundle.mainBundle pathForResource:@"app" ofType:@"js"]
                                              encoding:NSUTF8StringEncoding error:nil];
  if (![source isEqualToString:@"/*bun-compiled-entry*/"]) return;
  [self loadViewIfNeeded];
  UIScreen* screen = UIScreen.mainScreen;
  _device.personality = PEACH_PERSONALITY_IOS;
  _device.width = screen.bounds.size.width;
  _device.height = screen.bounds.size.height;
  _device.scale = screen.scale;
  _device.dark = screen.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark;
  [self prepareHost];
  if ([_runtime prewarmContextWithDevice:_device]) {
    [self updatePlatformTraits:screen.traitCollection];
    _prewarmed = YES;
  } else {
    _runtime = nil;
    _mount = nil;
  }
}
- (void)startIfWindowReady {
  if (_portals || (_started && !_headless)) return;
  UIWindow* window = self.viewIfLoaded.window;
  if (!window || self.view.bounds.size.width <= 0 || self.view.bounds.size.height <= 0) return;
  [self layoutChanged];
  const BOOL attaching = _headless;
  _headless = NO;
  PeachHoldLaunchScreen(window);
  [self attachDevMenuGestures];
  // a page with its own scheme hides the device's changes from this controller
  __weak PeachReactViewController* follower = self;
  [window registerForTraitChanges:@[UITraitUserInterfaceStyle.class]
    withHandler:^(id<UITraitEnvironment> environment, UITraitCollection* previous) { [follower layoutChanged]; }];
#if TARGET_OS_SIMULATOR
  __weak PeachReactViewController* owner = self;
  _testSession = [[PeachSimulatorTestSession alloc] initWithWindow:window pendingWork:^NSString*(BOOL images) {
    PeachReactViewController* current = owner;
    if (!current || !current->_contentAppeared) return @"the first screen";
    NSString* left = [current->_runtime unsettled:images];
    if (left.length) return left;
    if (current->_mount.hasNativeMotion) return @"a scroll view";
    return current->_scrollMountPending || current->_mount.needsFrames || [current->_runtime hasPendingFrameWork]
      ? @"a frame" : @"";
  } keyboardFrame:^CGRect {
    PeachReactViewController* current = owner;
    return current ? current->_mount.keyboard.frame : CGRectZero;
  }];
  if ((_prewarmed || attaching) && _runtime) {
    __weak PeachSimulatorTestSession* test = _testSession;
    _runtime.onSimulatorTestRoute = ^(NSString* route) { test.route = route; };
  }
#endif
  if (!attaching) {
    [self start];
  } else if (_running) {
    _runtime.headless = NO;
    // The entry may still be loading. A later startAppleRoot must see the scene.
    [_runtime evaluate:@"globalThis.peachHeadless = false; globalThis.peachAttachScene?.()" sourceURL:@"peach://scene"];
    [self requestFrame];
  }
}
- (void)viewDidLayoutSubviews {
  [super viewDidLayoutSubviews];
  if (_portals) return;
  if (!_started || _headless) { [self startIfWindowReady]; return; }
  if (!self.view.window || self.view.bounds.size.width <= 0 || self.view.bounds.size.height <= 0) return;
  [self layoutChanged];
}
- (void)startHeadless {
  if (_started) return;
  [self loadViewIfNeeded];
  _headless = YES;
  _device.width = 1;
  _device.height = 1;
  _device.scale = 1;
  [self start];
}
- (void)start {
  _started = YES;
  _device.personality = PEACH_PERSONALITY_IOS;
  PeachDisplayLinkTarget* target = [PeachDisplayLinkTarget new];
  target.owner = self;
  _link = [CADisplayLink displayLinkWithTarget:target selector:@selector(frame:)];
  _link.preferredFrameRateRange = CAFrameRateRangeMake(80, 120, 120);
  _link.paused = YES;
  [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
  [self loadBundle];
}
- (UIView*)viewForPortal:(NSString*)name {
  NSAssert(NSThread.isMainThread && (_portals || !_started), @"portal hosts must be selected before startup");
  if (!_portals) {
    _portals = [NSMapTable strongToWeakObjectsMapTable];
    _portalOrder = [NSMutableArray array];
  }
  PeachPortalView* view = [_portals objectForKey:name];
  if (!view) {
    view = [PeachPortalView new];
    view.owner = self;
    view.runtime = _runtime;
    [_portals setObject:view forKey:name];
    if (![_portalOrder containsObject:name]) [_portalOrder addObject:name];
  }
  return view;
}
- (void)setRouteRequests:(NSString*)requests {
  _routeRequests = [requests copy];
  [_runtime routeRequestsChanged:requests];
}
- (BOOL)updatePlatformTraits:(UITraitCollection*)traits {
  PeachUpdatePlatformText(_runtime.core, traits);
  const uint32_t next = PeachColorTraits(traits);
  if (next == _colorTraits) return NO;
  _colorTraits = next;
#ifndef PEACH_NO_CSS_CASCADE
  if (_runtime.core) peach_css_platform_colors(_runtime.core, PeachResolvePlatformColor, next);
#endif
  return YES;
}
- (void)portalLayoutChanged {
  NSMutableArray* frames = [NSMutableArray array];
  double x = 0;
  UIWindow* window = nil;
  for (NSString* name in _portalOrder.copy) {
    PeachPortalView* view = [_portals objectForKey:name];
    if (!view) { [_portalOrder removeObject:name]; [_portals removeObjectForKey:name]; continue; }
    if (view.bounds.size.width <= 0 || view.bounds.size.height <= 0) continue;
    if (view.window) window = view.window;
    [frames addObject:@{@"name": name, @"x": @(x), @"width": @(view.bounds.size.width), @"height": @(view.bounds.size.height)}];
    x += view.bounds.size.width;
  }
  _portalFrames = [[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:frames options:NSJSONWritingSortedKeys error:nil] encoding:NSUTF8StringEncoding];
  if (window) {
    _portalWindow = window;
    _mount.portalWindow = window;
    const auto safe = window.safeAreaInsets;
    const peach_device device = {PEACH_PERSONALITY_IOS, window.bounds.size.width, window.bounds.size.height, window.screen.scale,
      safe.top, safe.right, safe.bottom, safe.left,
      uint32_t(window.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark), 0, {}};
    const BOOL colorChanged = [self updatePlatformTraits:window.traitCollection];
    const BOOL changed = colorChanged || _device.width != device.width || _device.height != device.height || _device.scale != device.scale ||
      _device.safe_top != device.safe_top || _device.safe_right != device.safe_right ||
      _device.safe_bottom != device.safe_bottom || _device.safe_left != device.safe_left || _device.dark != device.dark;
    const peach_rect titlebar = [self titlebarAreaForView:window safeArea:safe];
    const BOOL titlebarChanged = _titlebarArea.x != titlebar.x || _titlebarArea.y != titlebar.y ||
      _titlebarArea.width != titlebar.width || _titlebarArea.height != titlebar.height;
    _titlebarArea = titlebar;
    _device = device;
    if (!_started) [self start];
    else {
      if (changed) [_runtime setDevice:_device];
      if (titlebarChanged) [_runtime setTitlebarArea:_titlebarArea];
    }
  }
  [_runtime portalFramesChanged:_portalFrames];
}
- (void)viewSafeAreaInsetsDidChange { [super viewSafeAreaInsetsDidChange]; if (_started && !_portals) [self layoutChanged]; }
- (void)reload {
  if (!_started || _reloadPending) return;
  _reloadPending = YES;
  __weak PeachReactViewController* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachReactViewController* owner = weakSelf;
    if (!owner) return;
    owner->_reloadPending = NO;
    [OneV3Updates resetForReload];
    [owner loadBundle];
  });
}
- (void)reloadCommand:(NSNotification*)notification {
  __weak PeachReactViewController* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf reload]; });
}
- (BOOL)hostKey:(const peach_key_event*)key { return [_runtime key:key]; }
- (NSDictionary*)commandSnapshot { return [_runtime commands]; }
- (BOOL)runAppCommand:(NSString*)identifier { return [_runtime runCommand:identifier]; }
// UIKit's focus system moves focus with a hardware keyboard (plans/one/one-v3/keyboard-focus.md, decision 2)
- (NSArray<id<UIFocusEnvironment>>*)preferredFocusEnvironments {
  const peach_node node = _runtime.core ? peach_focus_current(_runtime.core, _runtime.surface, nullptr) : 0;
  UIView* view = node ? [_mount viewForNode:node] : nil;
  return view ? @[view] : [super preferredFocusEnvironments];
}

- (void)didUpdateFocusInContext:(UIFocusUpdateContext*)context
       withAnimationCoordinator:(UIFocusAnimationCoordinator*)coordinator {
  [super didUpdateFocusInContext:context withAnimationCoordinator:coordinator];
  peach_node node = 0;
  for (UIView* view = context.nextFocusedView; view && !node; view = view.superview)
    if (PeachIsHitView(view)) node = [(id<PeachHitView>)view peachNode];
  [_runtime focus:node origin:PEACH_FOCUS_ORIGIN_KEYBOARD];
}

- (void)followCoreFocus {
  if (![UIFocusSystem focusSystemForEnvironment:self]) return;
  [self setNeedsFocusUpdate];
  [self updateFocusIfNeeded];
}

- (BOOL)accessibilityPerformEscape { return [_runtime closeRequest] || [super accessibilityPerformEscape]; }

- (BOOL)devMenuActive {
  return _devMenuEnabled || [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"];
}
- (void)setDevMenuEnabled:(BOOL)enabled {
  _devMenuEnabled = enabled;
  [self attachDevMenuGestures];
}
- (void)attachDevMenuGestures {
  UIWindow* window = self.view.window;
  if (!self.devMenuActive || !window) {
    [_devMenuGestures detach];
    return;
  }
  if (!_devMenuGestures) _devMenuGestures = [[PeachDevMenuGestures alloc] initWithOwner:self];
  [_devMenuGestures attachTo:window];
}
// the dev menu drawn by the app's runtime opens when it answers; a runtime that
// failed to load or whose menu is gone falls back to the native sheet
- (void)openDevMenu {
  if (!self.devMenuActive) return;
  BOOL opened = NO;
  if (_running) opened = [_runtime openDevMenu];
  if (!opened) [self showDevMenu];
}
- (void)showDevMenu {
  if (!self.devMenuActive || !self.view.window) return;
  UIViewController* presenter = self;
  while (presenter.presentedViewController) presenter = presenter.presentedViewController;
  if ([presenter isKindOfClass:UIAlertController.class]) return;
  UIAlertController* menu = [UIAlertController alertControllerWithTitle:@"Developer Menu"
    message:nil preferredStyle:UIAlertControllerStyleAlert];
  __weak PeachReactViewController* weakSelf = self;
  [menu addAction:[UIAlertAction actionWithTitle:@"Reload" style:UIAlertActionStyleDefault
    handler:^(UIAlertAction*) { [weakSelf reload]; }]];
  if ([_runtime canConnectReactDevTools]) {
    [menu addAction:[UIAlertAction actionWithTitle:@"Connect React DevTools" style:UIAlertActionStyleDefault
      handler:^(UIAlertAction*) {
        PeachReactViewController* owner = weakSelf;
        if (owner) [owner->_runtime connectReactDevTools];
      }]];
  }
  const BOOL profiling = PeachProfilerIsRecordingCapture();
  [menu addAction:[UIAlertAction actionWithTitle:profiling ? @"Stop Performance Profile" : @"Start Performance Profile"
    style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
      if (profiling) PeachProfilerStop(nil);
      else PeachProfilerStart(nil);
    }]];
  const BOOL overlayOn = PeachProfilerIsOverlayVisible();
  [menu addAction:[UIAlertAction actionWithTitle:overlayOn ? @"Hide Performance Overlay" : @"Show Performance Overlay"
    style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
      PeachProfilerSetOverlayVisible(!overlayOn, nil);
    }]];
  [menu addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
  [presenter presentViewController:menu animated:YES completion:nil];
}
- (void)contentDidMount {
  [_runtime.renderHighlights presentInMount:_mount];
  if (_contentAppeared || !self.view.window) return;
  BOOL hasContent = NO;
  for (UIView* child in _mount.rootView.subviews) {
    if (child.subviews.count > 0) { hasContent = YES; break; }
  }
  if (!hasContent) return;
  _contentAppeared = YES;
  if (!_retiredHeapPending) {
    _retiredHeapPending = YES;
    if (!_heapSweeps) _heapSweeps = 1;
    _heapSweepAt = CACurrentMediaTime() + 1.5;
    if (_link.paused) [self scheduleHeapSweep];
  }
  const NSUInteger generation = _loadGeneration;
  __weak PeachReactViewController* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachReactViewController* owner = weakSelf;
    if (owner && owner->_loadGeneration == generation) {
      PeachLaunchScreenDidMount(owner.view.window);
      [NSNotificationCenter.defaultCenter postNotificationName:RCTContentDidAppearNotification object:owner.view];
    }
  });
}
- (void)layoutChanged {
  [self updateDeviceFromView:self.view];
}
- (void)windowGeometryChanged:(UIWindow*)window {
  if (!_started || _portals) return;
  _mount.hostWindow = window;
  [self updateDeviceFromView:window];
}
- (void)applyPendingDevice {
  if (!_devicePending) return;
  _devicePending = NO;
  [self layoutChanged];
}
- (peach_rect)titlebarAreaForView:(UIView*)viewport safeArea:(UIEdgeInsets)safe {
  if (@available(iOS 26.0, *)) {
    const UIEdgeInsets adapted = [viewport edgeInsetsForLayoutRegion:
      [UIViewLayoutRegion safeAreaLayoutRegionWithCornerAdaptation:UIViewLayoutRegionAdaptivityAxisHorizontal]];
    if (adapted.left > safe.left || adapted.right > safe.right) {
      const CGFloat left = MAX(safe.left, adapted.left);
      const CGFloat right = MAX(safe.right, adapted.right);
      const CGFloat height = MAX(safe.top, adapted.top);
      const CGSize size = viewport.bounds.size;
      if (size.width > left + right && height > 0)
        return {left, 0, size.width - left - right, height};
    }
  }
  return {};
}
- (void)updateDeviceFromView:(UIView*)viewport {
  UIWindow* window = [viewport isKindOfClass:UIWindow.class] ? static_cast<UIWindow*>(viewport) : viewport.window;
  if (!window) return;
  // app switcher snapshots lay a backgrounded scene out under the other appearance and back; a restyle
  // there costs hundreds of ms and mounts only after the snapshot is taken.
  if (_started && !_headless && UIApplication.sharedApplication.applicationState == UIApplicationStateBackground) {
    _devicePending = YES;
    return;
  }
  const auto size = viewport.bounds.size;
  auto safe = viewport.safeAreaInsets;
  UIView* regionView = viewport;
  if (viewport != window && UIEdgeInsetsEqualToEdgeInsets(safe, UIEdgeInsetsZero)) {
    safe = window.safeAreaInsets;
    regionView = window;
  }
  const peach_rect titlebar = [self titlebarAreaForView:regionView safeArea:safe];
  const BOOL titlebarChanged = _titlebarArea.x != titlebar.x || _titlebarArea.y != titlebar.y ||
    _titlebarArea.width != titlebar.width || _titlebarArea.height != titlebar.height;
  _titlebarArea = titlebar;
  if (titlebarChanged) [_runtime setTitlebarArea:_titlebarArea];
  const auto scale = window.screen.scale;
  // the page's own scheme overrides this controller, so the device's comes from the window
  const bool dark = window.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark;
  const BOOL colorChanged = [self updatePlatformTraits:viewport.traitCollection];
  if (!colorChanged && _device.width == size.width && _device.height == size.height && _device.scale == scale &&
      _device.safe_top == safe.top && _device.safe_right == safe.right &&
      _device.safe_bottom == safe.bottom && _device.safe_left == safe.left && _device.dark == dark) return;
  _device.width = size.width; _device.height = size.height; _device.scale = scale;
  _device.safe_top = safe.top; _device.safe_right = safe.right;
  _device.safe_bottom = safe.bottom; _device.safe_left = safe.left; _device.dark = dark;
  [_runtime setDevice:_device];
}
- (void)showDevStatus:(NSString*)text {
  [_devStatus removeFromSuperview];
  _devStatus = nil;
  UIWindow* window = self.view.window;
  if (!text.length || !window || ![NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"]) return;
  UIVisualEffectView* pill = [[UIVisualEffectView alloc]
    initWithEffect:[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemMaterial]];
  pill.layer.cornerRadius = 17;
  pill.layer.cornerCurve = kCACornerCurveContinuous;
  pill.clipsToBounds = YES;
  pill.userInteractionEnabled = NO;
  pill.translatesAutoresizingMaskIntoConstraints = NO;
  UIActivityIndicatorView* spinner = [[UIActivityIndicatorView alloc]
    initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleMedium];
  [spinner startAnimating];
  UILabel* label = [UILabel new];
  label.text = text;
  label.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
  label.textColor = UIColor.labelColor;
  UIStackView* row = [[UIStackView alloc] initWithArrangedSubviews:@[spinner, label]];
  row.spacing = 8;
  row.alignment = UIStackViewAlignmentCenter;
  row.translatesAutoresizingMaskIntoConstraints = NO;
  [pill.contentView addSubview:row];
  [window addSubview:pill];
  [NSLayoutConstraint activateConstraints:@[
    [pill.topAnchor constraintEqualToAnchor:window.safeAreaLayoutGuide.topAnchor constant:8],
    [pill.centerXAnchor constraintEqualToAnchor:window.centerXAnchor],
    [row.topAnchor constraintEqualToAnchor:pill.contentView.topAnchor constant:7],
    [row.bottomAnchor constraintEqualToAnchor:pill.contentView.bottomAnchor constant:-7],
    [row.leadingAnchor constraintEqualToAnchor:pill.contentView.leadingAnchor constant:12],
    [row.trailingAnchor constraintEqualToAnchor:pill.contentView.trailingAnchor constant:-14],
  ]];
  _devStatus = pill;
}
- (void)dismissDevError {
  [_symbolication cancel];
  _symbolication = nil;
  [_devError removeFromSuperview];
  _devError = nil;
}
// the headline is the error's first line; a stack that starts by repeating it drops the repeat
static void PeachSplitDevError(NSString* message, NSString** title, NSString** detail, NSString** stack) {
  NSMutableArray<NSString*>* lines = [[message componentsSeparatedByString:@"\n"] mutableCopy];
  NSString* first = lines.firstObject ?: @"";
  [lines removeObjectAtIndex:0];
  if ([lines.firstObject isEqualToString:first]) [lines removeObjectAtIndex:0];
  NSRange colon = [first rangeOfString:@": "];
  NSString* kind = colon.location == NSNotFound ? nil : [first substringToIndex:colon.location];
  BOOL named = kind.length && [kind rangeOfCharacterFromSet:NSCharacterSet.whitespaceCharacterSet].location == NSNotFound;
  *title = named ? kind : @"Error";
  *detail = named ? [first substringFromIndex:NSMaxRange(colon)] : first;
  NSMutableArray<NSString*>* frames = [NSMutableArray array];
  for (NSString* line in lines) {
    NSString* trimmed = [line stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    if (trimmed.length) [frames addObject:trimmed];
  }
  *stack = [frames componentsJoinedByString:@"\n"];
}
// each frame as its function over its location, the locations shortened by the directory all of them share
static NSAttributedString* PeachDevErrorFrames(NSString* stack) {
  NSRegularExpression* framePattern = [NSRegularExpression
    regularExpressionWithPattern:@"^at (?:(.+?) \\()?(?:file://)?(.+?)\\)?$" options:0 error:nil];
  NSMutableArray<NSArray<NSString*>*>* frames = [NSMutableArray array];
  NSString* shared = nil;
  for (NSString* line in [stack componentsSeparatedByString:@"\n"]) {
    NSTextCheckingResult* match = [framePattern firstMatchInString:line options:0 range:NSMakeRange(0, line.length)];
    if (!match) {
      [frames addObject:@[line, @""]];
      continue;
    }
    NSRange name = [match rangeAtIndex:1];
    NSString* location = [line substringWithRange:[match rangeAtIndex:2]];
    [frames addObject:@[name.location == NSNotFound ? @"" : [line substringWithRange:name], location]];
    if (![location hasPrefix:@"/"]) continue;
    NSString* directory = [location stringByDeletingLastPathComponent];
    if (!shared) shared = directory;
    while (shared.length > 1 && ![directory isEqualToString:shared] && ![directory hasPrefix:[shared stringByAppendingString:@"/"]])
      shared = [shared stringByDeletingLastPathComponent];
  }
  NSString* prefix = shared.length > 1 ? [shared stringByAppendingString:@"/"] : nil;
  UIFont* nameFont = [UIFont monospacedSystemFontOfSize:12 weight:UIFontWeightSemibold];
  UIFont* locationFont = [UIFont monospacedSystemFontOfSize:11 weight:UIFontWeightRegular];
  NSMutableParagraphStyle* spacing = [NSMutableParagraphStyle new];
  spacing.paragraphSpacing = 8;
  spacing.hyphenationFactor = 0;
  NSMutableAttributedString* text = [NSMutableAttributedString new];
  for (NSArray<NSString*>* frame in frames) {
    NSString* location = prefix && [frame[1] hasPrefix:prefix] ? [frame[1] substringFromIndex:prefix.length] : frame[1];
    if (text.length) [text appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"]];
    if (frame[0].length)
      [text appendAttributedString:[[NSAttributedString alloc] initWithString:[frame[0] stringByAppendingString:location.length ? @"\n" : @""]
        attributes:@{NSFontAttributeName: nameFont, NSForegroundColorAttributeName: UIColor.labelColor}]];
    [text appendAttributedString:[[NSAttributedString alloc] initWithString:location
      attributes:@{NSFontAttributeName: locationFont, NSForegroundColorAttributeName: UIColor.secondaryLabelColor}]];
  }
  [text addAttribute:NSParagraphStyleAttributeName value:spacing range:NSMakeRange(0, text.length)];
  return text;
}
- (void)showDevError:(NSString*)message {
  NSString* address = [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"];
  UIWindow* window = self.view.window;
  if (!address || !message.length || !window) return;
  [self dismissDevError];
  NSString *title, *detail, *frames;
  PeachSplitDevError(message, &title, &detail, &frames);

  UIView* surface = [UIView new];
  surface.translatesAutoresizingMaskIntoConstraints = NO;
  surface.backgroundColor = [UIColor colorWithWhite:0 alpha:0.4];
  surface.accessibilityViewIsModal = YES;
  _devError = surface;

  UIView* card = [UIView new];
  card.translatesAutoresizingMaskIntoConstraints = NO;
  card.backgroundColor = UIColor.secondarySystemGroupedBackgroundColor;
  card.layer.cornerRadius = 26;
  card.layer.cornerCurve = kCACornerCurveContinuous;
  card.layer.shadowColor = UIColor.blackColor.CGColor;
  card.layer.shadowOpacity = 0.18;
  card.layer.shadowRadius = 24;
  card.layer.shadowOffset = CGSizeMake(0, 8);

  UIImageView* icon = [[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"exclamationmark.triangle.fill"]];
  icon.tintColor = UIColor.systemRedColor;
  icon.preferredSymbolConfiguration = [UIImageSymbolConfiguration configurationWithTextStyle:UIFontTextStyleHeadline];
  [icon setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
  UILabel* heading = [UILabel new];
  heading.text = title;
  heading.font = [UIFont preferredFontForTextStyle:UIFontTextStyleHeadline];
  heading.textColor = UIColor.labelColor;

  __weak PeachReactViewController* weakSelf = self;
  UIButtonConfiguration* closeStyle = [UIButtonConfiguration grayButtonConfiguration];
  closeStyle.image = [UIImage systemImageNamed:@"xmark"
    withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:12 weight:UIImageSymbolWeightBold]];
  closeStyle.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
  closeStyle.baseForegroundColor = UIColor.secondaryLabelColor;
  closeStyle.contentInsets = NSDirectionalEdgeInsetsMake(8, 8, 8, 8);
  UIButton* close = [UIButton buttonWithConfiguration:closeStyle
    primaryAction:[UIAction actionWithHandler:^(UIAction*) { [weakSelf dismissDevError]; }]];
  close.accessibilityLabel = @"Close";
  [close setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
  UIStackView* header = [[UIStackView alloc] initWithArrangedSubviews:@[icon, heading, close]];
  header.spacing = 8;
  header.alignment = UIStackViewAlignmentCenter;

  UILabel* summary = [UILabel new];
  NSMutableParagraphStyle* unhyphenated = [NSMutableParagraphStyle new];
  unhyphenated.hyphenationFactor = 0;
  summary.attributedText = [[NSAttributedString alloc] initWithString:detail attributes:@{
    NSFontAttributeName: [UIFont preferredFontForTextStyle:UIFontTextStyleBody],
    NSForegroundColorAttributeName: UIColor.labelColor,
    NSParagraphStyleAttributeName: unhyphenated,
  }];
  summary.numberOfLines = 0;

  UITextView* stack = [UITextView new];
  stack.backgroundColor = UIColor.tertiarySystemFillColor;
  stack.layer.cornerRadius = 12;
  stack.layer.cornerCurve = kCACornerCurveContinuous;
  stack.textContainerInset = UIEdgeInsetsMake(10, 8, 10, 8);
  stack.editable = NO;
  stack.attributedText = PeachDevErrorFrames(frames);
  stack.hidden = !frames.length;

  NSData* body = [NSJSONSerialization dataWithJSONObject:@{@"message": message} options:0 error:nil];
  NSURLComponents* endpoint = [NSURLComponents componentsWithString:address];
  endpoint.path = @"/native.symbolicate";
  NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:endpoint.URL];
  request.HTTPMethod = @"POST";
  request.HTTPBody = body;
  [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
  NSMutableURLRequest* openRequest = [request mutableCopy];
  endpoint.path = @"/native.open-source";
  openRequest.URL = endpoint.URL;
  const auto action = [](UIButtonConfiguration* style, NSString* label, void (^handler)(UIAction*)) {
    style.title = label;
    style.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
    style.buttonSize = UIButtonConfigurationSizeLarge;
    return [UIButton buttonWithConfiguration:style primaryAction:[UIAction actionWithHandler:handler]];
  };
  UIButton* open = action([UIButtonConfiguration grayButtonConfiguration], @"Open in Editor", ^(UIAction*) {
    [[NSURLSession.sharedSession dataTaskWithRequest:openRequest] resume];
  });
  open.hidden = YES;
  UIButton* reload = action([UIButtonConfiguration filledButtonConfiguration], @"Reload", ^(UIAction*) { [weakSelf reload]; });
  UIStackView* buttons = [[UIStackView alloc] initWithArrangedSubviews:@[open, reload]];
  buttons.spacing = 10;
  buttons.distribution = UIStackViewDistributionFillEqually;

  UIStackView* content = [[UIStackView alloc] initWithArrangedSubviews:@[header, summary, stack, buttons]];
  content.axis = UILayoutConstraintAxisVertical;
  content.spacing = 14;
  [content setCustomSpacing:10 afterView:header];
  content.translatesAutoresizingMaskIntoConstraints = NO;
  [card addSubview:content];
  [surface addSubview:card];
  [window addSubview:surface];
  UILayoutGuide* safe = surface.safeAreaLayoutGuide;
  NSLayoutConstraint* wide = [card.widthAnchor constraintEqualToConstant:520];
  wide.priority = UILayoutPriorityDefaultHigh;
  NSLayoutConstraint* tall = [stack.heightAnchor constraintEqualToConstant:stack.hidden ? 0 : 280];
  tall.priority = UILayoutPriorityDefaultLow;
  [NSLayoutConstraint activateConstraints:@[
    [surface.topAnchor constraintEqualToAnchor:window.topAnchor],
    [surface.bottomAnchor constraintEqualToAnchor:window.bottomAnchor],
    [surface.leadingAnchor constraintEqualToAnchor:window.leadingAnchor],
    [surface.trailingAnchor constraintEqualToAnchor:window.trailingAnchor],
    [card.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],
    [card.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor],
    [card.leadingAnchor constraintGreaterThanOrEqualToAnchor:safe.leadingAnchor constant:16],
    [card.trailingAnchor constraintLessThanOrEqualToAnchor:safe.trailingAnchor constant:-16],
    [card.topAnchor constraintGreaterThanOrEqualToAnchor:safe.topAnchor constant:16],
    [card.bottomAnchor constraintLessThanOrEqualToAnchor:safe.bottomAnchor constant:-16],
    wide,
    tall,
    [content.topAnchor constraintEqualToAnchor:card.topAnchor constant:18],
    [content.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-18],
    [content.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:20],
    [content.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-16],
  ]];
  UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, heading);
  __weak UIView* shown = surface;
  _symbolication = [NSURLSession.sharedSession dataTaskWithRequest:request
    completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
      if (error || !data.length) return;
      id payload = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
      if (![payload isKindOfClass:NSDictionary.class] ||
          ![payload[@"stack"] isKindOfClass:NSString.class] ||
          ![payload[@"canOpen"] isKindOfClass:NSNumber.class]) return;
      dispatch_async(dispatch_get_main_queue(), ^{
        if (!shown.superview) return;
        NSString *symbolTitle, *symbolDetail, *symbolFrames;
        PeachSplitDevError(payload[@"stack"], &symbolTitle, &symbolDetail, &symbolFrames);
        stack.attributedText = PeachDevErrorFrames(symbolFrames);
        open.hidden = ![payload[@"canOpen"] boolValue];
      });
    }];
  [_symbolication resume];
}
- (void)loadBundle {
  const NSUInteger generation = ++_loadGeneration;
  [self dismissDevError];
  [self showDevStatus:nil];
  [_bundleTask cancel];
  NSString* address = [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"];
  if (address) {
    NSURL* url = [NSURL URLWithString:address];
    if (!url.host || !([url.scheme isEqualToString:@"http"] || [url.scheme isEqualToString:@"https"]))
      [NSException raise:NSInvalidArgumentException format:@"PeachBundleURL requires an http or https URL"];
    __weak PeachReactViewController* weakSelf = self;
    _bundleTask = [NSURLSession.sharedSession dataTaskWithURL:url
      completionHandler:^(NSData* bytes, NSURLResponse* response, NSError* error) {
        if (error.code == NSURLErrorCancelled) return;
        dispatch_async(dispatch_get_main_queue(), ^{
          PeachReactViewController* owner = weakSelf;
          if (!owner || owner->_loadGeneration != generation) return;
          if (error || ![response isKindOfClass:NSHTTPURLResponse.class] ||
              static_cast<NSHTTPURLResponse*>(response).statusCode != 200) {
            NSString* detail = [[NSString alloc] initWithData:bytes ?: NSData.data encoding:NSUTF8StringEncoding];
            [owner showDevError:error.localizedDescription ?: (detail.length ? detail : @"Could not load the development bundle")];
            return;
          }
          NSString* source = [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding];
          if (!source) { [owner showDevError:@"The development bundle is not UTF-8"]; return; }
          if (generation > 1 && !owner->_portals && owner.view.window) PeachReloadLaunchScreen(owner.view.window);
          [owner startSource:source update:NO];
        });
      }];
    [_bundleTask resume];
    return;
  }
  if (NSString* update = [OneV3Updates sourceForLaunchHeadless:_headless]) {
    [self startSource:update update:YES];
    return;
  }
  [self loadBundledSource];
}
- (void)loadBundledSource {
  NSString* source = [NSString stringWithContentsOfFile:[NSBundle.mainBundle pathForResource:@"app" ofType:@"js"]
                                              encoding:NSUTF8StringEncoding error:nil];
  if (!source) [NSException raise:NSInternalInconsistencyException format:@"the app bundle has no app.js"];
  [self startSource:source update:NO];
}
- (void)prepareHost {
  _scrollFrameLink.enabled = NO;
  _pendingScrollFrameTime = 0;
  _scrollFrameDispatching = NO;
  [_taskTimer invalidate];
  _taskTimer = nil;
  // the next runtime's loop arms the link again
  _link.paused = YES;
  [_wakeTimer invalidate];
  _wakeTimer = nil;
  [_heapSweepTimer invalidate];
  _heapSweepTimer = nil;
  _heapSweeps = 0;
  _retiredHeapPending = NO;
  _framesSinceCollection = 0;
  _lastFrameAt = 0;
  _lastHeapSweepAt = 0;
  _framesSinceHeapSweep = 0;
  PeachInputView* root = static_cast<PeachInputView*>(self.view);
  _running = NO;
  _appFrameRequested = NO;
  _contentAppeared = NO;
  if (_diagnosticCSSAnimation) {
    _diagnosticCSSAnimation = NO;
    PeachDiagnosticAnimation(false);
  }
  _runtime = nil;
  _mount = nil;
  for (UIView* view in root.subviews) [view removeFromSuperview];
  _runtime = [PeachJSC new];
  _runtime.loopHost = {
    .user = (__bridge void*)self,
    .displayNowMs = [] { return CACurrentMediaTime() * 1000; },
    .schedulerSliceMs = 2,
    .schedulerFrameClock = [](peach::runtime::FrameDeadline& frame) {
      frame.nowSec = CACurrentMediaTime();
      return PeachDiagnosticFrameDeadline(&frame.targetSec, &frame.intervalSec);
    },
    .armFrame = [](void* user, double delayMs) {
      [(__bridge PeachReactViewController*)user armDisplayLink:!std::isnan(delayMs)];
    },
    // bun wakes the runtime from any thread
    .scheduleRuntime = [](void* user, double delayMs) {
      PeachReactViewController* owner = (__bridge PeachReactViewController*)user;
      if (NSThread.isMainThread) [owner scheduleRuntime:delayMs];
      else if (delayMs <= 0) dispatch_async(dispatch_get_main_queue(), ^{ [owner runTasks]; });
      else dispatch_async(dispatch_get_main_queue(), ^{ [owner scheduleRuntime:delayMs]; });
    },
    .turn = [](void* user, double timeMs) {
      return bool([(__bridge PeachReactViewController*)user frameTurn:timeMs]);
    },
    .frameworkTurn = [](void* user, double timeMs) {
      PeachReactViewController* owner = (__bridge PeachReactViewController*)user;
      owner->_frameworkTurned = YES;
      // scene ticks are published by the app frame callbacks. overlap rendering with the UI commit.
      [owner->_mount advanceWorldsAt:timeMs / 1000];
      [owner->_runtime flushFrame:timeMs];
    },
    .frame = [](void* user, double timeMs) {
      return [(__bridge PeachReactViewController*)user runDisplayFrameAt:timeMs];
    },
    .report = [](void* user, JSValueRef exception) {
      [((__bridge PeachReactViewController*)user)->_runtime reportException:exception];
    },
  };
  _runtime.headless = _headless;
  [_runtime setTitlebarArea:_titlebarArea];
  _runtime.systemBars = [[PeachSystemBars alloc] initWithController:self];
  __weak PeachReactViewController* weakSelf = self;
  _runtime.onReload = ^{ [weakSelf reload]; };
  _runtime.onDevStatus = ^(NSString* text) { [weakSelf showDevStatus:text]; };
  _runtime.onDevErrorCleared = ^{ [weakSelf dismissDevError]; };
  _runtime.onDevMenu = ^{ [weakSelf openDevMenu]; };
  _runtime.onDevMenuEnabled = ^(BOOL enabled) { [weakSelf setDevMenuEnabled:enabled]; };
  _runtime.onWake = ^{ [weakSelf requestFrame]; };
  _runtime.onInputMount = ^{
    PeachReactViewController* owner = weakSelf;
    if (!owner) return;
    UIWindow* window = owner->_mount.window;
    // let uikit finish delivering the event before changing its view hierarchy.
    if ([window isKindOfClass:PeachInputWindow.class] &&
        [static_cast<PeachInputWindow*>(window) deferInputMount:owner]) return;
    [owner mountAfterInput];
  };
  // after the core call that moved focus returns, since UIKit reports its update synchronously
  _runtime.onFocusMoved = ^{ dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf followCoreFocus]; }); };
  _runtime.onCommandsChanged = ^(BOOL structure) {
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachReactViewController* owner = weakSelf;
      if (!hasRegisteredAppMenu) hasRegisteredAppMenu = [owner.commandSnapshot[@"menu"] count] > 0;
      if (!hasRegisteredAppMenu || !wantsCommandMenu(owner.viewIfLoaded.window)) return;
      if (structure) [UIMenuSystem.mainSystem setNeedsRebuild];
      else [UIMenuSystem.mainSystem setNeedsRevalidate];
    });
  };
  _runtime.onError = ^(NSString* message) {
    PeachReactViewController* owner = weakSelf;
    [owner showDevError:message];
    if (owner.onError) owner.onError(message);
  };
  _runtime.onNavigate = ^NSString*(NSString* operation, NSString* path) {
    return weakSelf.onNavigate ? weakSelf.onNavigate(operation, path) : @"the route navigation bridge is not installed";
  };
#if TARGET_OS_SIMULATOR
  if (_testSession) {
    __weak PeachSimulatorTestSession* test = _testSession;
    _runtime.onSimulatorTestRoute = ^(NSString* route) { test.route = route; };
  }
#endif
  _runtime.routeRequests = _routeRequests ?: @"[]";
  _runtime.portalFrames = _portalFrames ?: @"[]";
  root.runtime = _runtime;
  for (PeachPortalView* view in _portals.objectEnumerator) view.runtime = _runtime;
  _mount = [[PeachMount alloc] initWithRoot:root requestFrame:^{ [weakSelf requestFrame]; }];
  _scrollMountPending = NO;
  _mount.onScrollJump = ^{ [weakSelf queueScrollMount]; };
  _mount.onScrollMotion = ^{ [weakSelf mountAfterInput]; };
  _mount.portalWindow = _portalWindow;
  _mount.portalView = ^UIView*(NSString* name, CGPoint origin) {
    PeachReactViewController* owner = weakSelf;
    PeachPortalView* view = owner ? [owner->_portals objectForKey:name] : nil;
    view.coreOrigin = origin;
    return view;
  };
  _runtime.mount = _mount;
}
- (void)startSource:(NSString*)source update:(BOOL)update {
  const double start = CACurrentMediaTime();
  const BOOL compiled = !update && [source isEqualToString:@"/*bun-compiled-entry*/"];
  const BOOL reusePrewarmed = _prewarmed && compiled;
  _prewarmed = NO;
  if (!reusePrewarmed) [self prepareHost];
  PeachInputView* root = static_cast<PeachInputView*>(self.view);
  const BOOL started = compiled ? [_runtime startCompiledWithDevice:_device]
    : update ? [_runtime startUpdate:source device:_device] : [_runtime start:source device:_device];
  if (!started) {
    root.runtime = nil;
    _runtime = nil;
    _mount = nil;
    if (update && [OneV3Updates trialFailed]) [self reload];
    return;
  }
  _mount.text = _runtime.text;
  _mount.images = _runtime.images;
  _running = YES;
  [_runtime tick:CACurrentMediaTime() * 1000];
  if (_headless || !_runtime.surface) return;
  [self followPageStyle];
  if ([_mount update:_runtime.core surface:_runtime.surface reason:"initial app mount"] != PEACH_OK)
    [NSException raise:NSInternalInconsistencyException format:@"the core could not mount the app"];
  [self settleInitialSafeArea];
  [_mount applyTextFades];
  [self syncDiagnosticAnimation];
  [self contentDidMount];
  std::fprintf(stderr, "PEACH_HOST {\"event\":\"initialMount\",\"ms\":%.3f,\"mainThread\":true,\"execution\":\"%s\"}\n",
               (CACurrentMediaTime() - start) * 1000,
               compiled ? "bundled-aot" : update ? "update-source" : "development-source");
  [self requestFrame];
}
- (void)runTasks {
  if (!_running) return;
  const double time = CACurrentMediaTime() * 1000;
  UIWindowScene* scene = self.viewIfLoaded.window.windowScene;
  const BOOL advanceFrame = !_contentAppeared || !scene ||
    scene.activationState != UISceneActivationStateForegroundActive;
  [_runtime runTasks:time advancingFrame:advanceFrame];
  if (_contentAppeared && _mount.hasUnappliedPush) {
    if (!advanceFrame) [_runtime flushFrame:time];
    [self mountFrame:"pending host changes after JS tasks"];
  }
  [self noteHeapActivityAt:CACurrentMediaTime()];
}
- (void)scheduleRuntime:(double)delayMs {
  if (!std::isfinite(delayMs)) {
    [_taskTimer invalidate];
    _taskTimer = nil;
    return;
  }
  const double delay = std::max(0.0, delayMs / 1000);
  if (_taskTimer) {
    _taskTimer.fireDate = [NSDate dateWithTimeIntervalSinceNow:delay];
    return;
  }
  __weak PeachReactViewController* weakSelf = self;
  _taskTimer = [NSTimer timerWithTimeInterval:delay repeats:NO block:^(NSTimer* timer) {
    PeachReactViewController* owner = weakSelf;
    if (!owner || owner->_taskTimer != timer) return;
    owner->_taskTimer = nil;
    [owner runTasks];
  }];
  [NSRunLoop.mainRunLoop addTimer:_taskTimer forMode:NSRunLoopCommonModes];
}
- (void)requestFrame {
  if (!_running || _headless) return;
  _appFrameRequested = YES;
  [_wakeTimer invalidate];
  _wakeTimer = nil;
  const double now = CACurrentMediaTime();
  if (PeachDiagnosticsInteraction(now).scrolling) _scrollCoastUntil = now + 0.25;
  if (peach::host::Loop* loop = _runtime.loop) peach::host::loopRequestFrame(loop, peach::host::kFrameExternal);
}

- (void)armDisplayLink:(BOOL)armed {
  if (armed) {
    if (PeachDiagnosticsEnabled) _diagnosticFrameTimestamp = 0;
    _link.paused = NO;
  } else {
    _link.paused = YES;
    if (_running) [self scheduleHeapSweep];
  }
}
- (void)settleInitialSafeArea {
  for (int pass = 0; pass < 2 && [_mount flushInitialSafeAreaInsets]; ++pass) {
    [_runtime flushReactWork];
    [_runtime flushFrame:CACurrentMediaTime() * 1000];
    if ([_mount update:_runtime.core surface:_runtime.surface reason:"safe area change"] != PEACH_OK)
      [NSException raise:NSInternalInconsistencyException format:@"the core could not mount the frame"];
  }
}
- (void)runMount:(const char*)reason {
  const NSUInteger before = _mount.registeredContainerCount;
  if ([_mount update:_runtime.core surface:_runtime.surface reason:reason] != PEACH_OK)
    [NSException raise:NSInternalInconsistencyException format:@"the core could not mount the frame"];
  [self settleInitialSafeArea];
  const NSUInteger after = _mount.registeredContainerCount;
  if (after < before / 2 && before - after >= 128) {
    _retiredHeapPending = YES;
    if (!_heapSweeps) _heapSweeps = 1;
    _heapSweepAt = CACurrentMediaTime();
    [self scheduleHeapSweep];
  }
}

// the window behind the page, its bars and presented screens take the page's own color-scheme
- (void)followPageStyle {
  const UIUserInterfaceStyle style = _runtime.pageStyle;
  if (_portals || self.overrideUserInterfaceStyle == style) return;
  self.overrideUserInterfaceStyle = style;
  [_runtime pageStyleChanged:style];
  [_runtime flushReactWork];
  [_runtime flushFrame:CACurrentMediaTime() * 1000];
}

- (void)mountFrame:(const char*)reason {
  // Headless tasks can schedule a frame before the React root creates a surface.
  if (!_runtime.surface) return;
  [self followPageStyle];
  if (!_contentAppeared || [_mount needsUpdateForCore:_runtime.core surface:_runtime.surface]) {
    [self runMount:reason];
  } else {
    _mount.diagnosticReactMountBatch = 0;
  }
  [self syncDiagnosticAnimation];
  [self contentDidMount];
  [_runtime didMount];
}

- (void)syncDiagnosticAnimation {
  const BOOL active = peach_core_impl::cssStyleAnimating(_runtime.core);
  if (active == _diagnosticCSSAnimation) return;
  _diagnosticCSSAnimation = active;
  PeachDiagnosticAnimation(active);
}

- (void)mountAfterInput {
  if (_running && _contentAppeared && !_mount.updating) [self mountFrame:"input delivery"];
}

- (void)queueScrollMount {
  if (!_running || _scrollMountPending) return;
  _scrollMountPending = YES;
  __weak PeachMount* mount = _mount;
  __weak PeachReactViewController* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachReactViewController* owner = weakSelf;
    if (!owner || owner->_mount != mount || !owner->_running) return;
    owner->_scrollMountPending = NO;
    [owner->_runtime flushFrame:CACurrentMediaTime() * 1000];
    [owner mountFrame:"scroll update"];
  });
}

- (void)noteHeapActivityAt:(double)time {
  if (_headless) return;
  ++_framesSinceHeapSweep;
  if (!_lastHeapSweepAt) _lastHeapSweepAt = time;
  if (!_heapSweeps && _framesSinceHeapSweep >= 20 && time - _lastHeapSweepAt >= 15.0) {
    // periodic zero/ws/timer turns never form a 250ms display burst; arm one quiet sweep so mimalloc purges dirty pages.
    _heapSweeps = 1;
    _heapSweepAt = time + 1.5;
    if (_link.paused) [self scheduleHeapSweep];
  }
}

// a full collection stops main until its helper threads finish, so garbage waits until nobody can touch the app
- (void)collectInBackground {
  if (!_running || (!_retiredHeapPending && _framesSinceCollection < 200)) return;
  _retiredHeapPending = NO;
  _framesSinceCollection = 0;
  [_runtime collectRetiredHeap];
}

- (void)scheduleHeapSweep {
  if (_heapSweepTimer || !_heapSweeps) return;
  const double delay = std::max(0.0, _heapSweepAt - CACurrentMediaTime());
  __weak PeachReactViewController* weakSelf = self;
  _heapSweepTimer = [NSTimer timerWithTimeInterval:delay repeats:NO block:^(NSTimer*) {
    PeachReactViewController* owner = weakSelf;
    if (!owner) return;
    owner->_heapSweepTimer = nil;
    if (!owner->_running || !owner->_link.paused) return;
    const double now = CACurrentMediaTime();
    if (owner->_heapSweepAt <= now) {
      const double sinceLastSweep = owner->_lastHeapSweepAt > 0 ? now - owner->_lastHeapSweepAt : 0;
      const double frameQuiet = sinceLastSweep >= 30.0 ? 0.25 : 1.5;
      if (!PeachDiagnosticsInteraction(now).idle) {
        owner->_heapSweepAt = now + 0.25;
      } else if (now - owner->_lastFrameAt < frameQuiet) {
        // defer allocator page purges while frames are still streaming or animating.
        owner->_heapSweepAt = owner->_lastFrameAt + frameQuiet;
      } else if ((owner->_taskTimer && owner->_taskTimer.fireDate.timeIntervalSinceNow < 0.008) ||
                 (owner->_wakeTimer && owner->_wakeTimer.fireDate.timeIntervalSinceNow < 0.008)) {
        owner->_heapSweepAt = now + 0.02;
      } else {
        [owner->_runtime collectIdleHeap];
        --owner->_heapSweeps;
        const double doneAt = CACurrentMediaTime();
        owner->_lastHeapSweepAt = doneAt;
        owner->_framesSinceHeapSweep = 0;
        // large pages can need another allocator epoch before their gaps are freed.
        owner->_heapSweepAt = doneAt + 0.9;
      }
    }
    [owner scheduleHeapSweep];
  }];
  [NSRunLoop.mainRunLoop addTimer:_heapSweepTimer forMode:NSDefaultRunLoopMode];
}

- (void)runRuntimeFrameAt:(double)timeMs {
  FrameWork work;
  _frameWork = &work;
  [_runtime frame:timeMs refreshInterval:(_link.targetTimestamp - _link.timestamp) * 1000];
  _frameWork = nullptr;
}

- (void)enableScrollFrameLink {
  if (!_scrollFrameLink) {
    __weak PeachReactViewController* weakSelf = self;
    _scrollFrameLink = [UIUpdateLink updateLinkForView:self.view];
    [_scrollFrameLink addActionToPhase:UIUpdateActionPhase.beforeCADisplayLinkDispatch
                              handler:^(UIUpdateLink*, UIUpdateInfo*) {
      if (PeachReactViewController* owner = weakSelf) owner->_scrollFrameDispatching = YES;
    }];
    [_scrollFrameLink addActionToPhase:UIUpdateActionPhase.afterCADisplayLinkDispatch
                              handler:^(UIUpdateLink* link, UIUpdateInfo*) {
      PeachReactViewController* owner = weakSelf;
      if (!owner) return;
      owner->_scrollFrameDispatching = NO;
      const auto time = std::exchange(owner->_pendingScrollFrameTime, 0.);
      if (time > 0) [owner runRuntimeFrameAt:time];
      if (!PeachImageIsScrolling()) link.enabled = NO;
    }];
  }
  _scrollFrameLink.enabled = YES;
}

- (void)frame:(CADisplayLink*)link {
  const auto time = link.targetTimestamp * 1000;
  if (_contentAppeared && PeachImageIsScrolling()) {
    if (_scrollFrameDispatching) {
      _pendingScrollFrameTime = time;
      return;
    }
    if (!_scrollFrameLink.enabled) [self enableScrollFrameLink];
  }
  [self runRuntimeFrameAt:time];
}

// step 1 of the shared frame, before the app's frame callbacks
- (BOOL)frameTurn:(double)timeMs {
  _frameworkTurned = NO;
  _frameHasWork = NO;
  if (!_running) return NO;
  const double linkTimestamp = _link.timestamp;
  const double linkTarget = timeMs / 1000;
  const double linkInterval = linkTarget - linkTimestamp;
  PeachDiagnosticNoteFrameDeadline(linkTarget, linkInterval);
  if (PeachDiagnosticsEnabled) {
    PeachDiagnosticFrame(linkTimestamp, linkInterval, _diagnosticFrameTimestamp, _diagnosticFrameInterval);
    _diagnosticFrameTimestamp = linkTimestamp;
    _diagnosticFrameInterval = linkInterval;
  }
  const double nowBefore = CACurrentMediaTime() * 1000;
  _frameHadNativeMotion = _mount.hasNativeMotion;
  _frameHasWork = YES;
  const char* mountDemand = _mount.frameDemand;
  if (_appFrameRequested) _frameWork->driver = "display link: request";
  else if (mountDemand) _frameWork->driver = mountDemand;
  else if ([_runtime hasPendingFrameWork]) _frameWork->driver = "display link: pending";
  else if ([_runtime nextFrame:nowBefore] <= nowBefore) _frameWork->driver = "display link: deadline";
  else { _frameHasWork = NO; _frameWork->driver = "display link: no work"; }
  if (_frameHasWork) {
    _appFrameRequested = NO;
    [_mount beginListFrame];
  }
  return _frameHasWork;
}

- (peach::host::FrameResult)runDisplayFrameAt:(double)timeMs {
  if (!_running) return {};
  const double nowSec = CACurrentMediaTime();
  const double linkTarget = timeMs / 1000;
  const BOOL hadNativeMotion = _frameHadNativeMotion;
  const BOOL hasWork = _frameHasWork || _frameworkTurned;
  if (hadNativeMotion) [_mount advanceNativeMotion];
  if (hasWork) {
    [self mountFrame:_frameWork->driver];
    const double time = CACurrentMediaTime();
    if (time - _lastFrameAt > 0.05) _frameBurstStartedAt = time;
    _lastFrameAt = time;
    if (time - _frameBurstStartedAt >= 0.25) {
      _heapSweeps = 2;
      _heapSweepAt = time + 1.5;
    } else {
      [self noteHeapActivityAt:time];
    }
    ++_framesSinceCollection;
  }
  const BOOL drawingWorlds = [_mount advanceWorldsAt:linkTarget];
  const double time = hasWork || hadNativeMotion ? CACurrentMediaTime() : nowSec;
  const double now = time * 1000;
  const double next = [_runtime nextFrame:now];
  if (_appFrameRequested || _mount.needsFrames || _mount.hasNativeMotion || drawingWorlds ||
      next <= now ||
      (hadNativeMotion && [_runtime hasPendingFrameWork]) ||
      (time < _scrollCoastUntil && PeachDiagnosticsInteraction(time).scrolling))
    return {.nextDueMs = INFINITY};
  [_wakeTimer invalidate];
  _wakeTimer = nil;
  if (std::isfinite(next)) {
    __weak PeachReactViewController* weakSelf = self;
    _wakeTimer = [NSTimer timerWithTimeInterval:(next - now) / 1000 repeats:NO block:^(NSTimer*) {
      [weakSelf requestFrame];
    }];
    [NSRunLoop.mainRunLoop addTimer:_wakeTimer forMode:NSRunLoopCommonModes];
  }
  return {};
}

- (void)dealloc {
#if TARGET_OS_SIMULATOR
  [_testSession close];
#endif
  if (_diagnosticCSSAnimation) PeachDiagnosticAnimation(false);
  [NSNotificationCenter.defaultCenter removeObserver:self];
  ++_loadGeneration;
  [_bundleTask cancel];
  [_symbolication cancel];
  [_devError removeFromSuperview];
  [_devStatus removeFromSuperview];
  [_taskTimer invalidate];
  [_wakeTimer invalidate];
  [_heapSweepTimer invalidate];
  _scrollFrameLink.enabled = NO;
  [_link invalidate];
}
@end
