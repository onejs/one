#import "PeachSimulatorTestSession.h"

#if TARGET_OS_SIMULATOR
#import "PeachAccessibility.h"
#import "PeachDevSocket.h"
#import "PeachPlatform.h"
#import "../apple/LayerAnimating.h"
#include <cmath>
#import <objc/runtime.h>

@interface UIApplication (PeachSimulatorTestInput)
- (void)_cancelAllTouches;
@end

namespace {
char testSessionKey;

bool finiteRect(CGRect bounds) {
  return std::isfinite(bounds.origin.x) && std::isfinite(bounds.origin.y) &&
    std::isfinite(bounds.size.width) && std::isfinite(bounds.size.height);
}

NSDictionary* rectangle(CGRect bounds) {
  return @{
    @"x": @(bounds.origin.x), @"y": @(bounds.origin.y),
    @"width": @(bounds.size.width), @"height": @(bounds.size.height),
  };
}

NSString* role(id node) {
  if ([node conformsToProtocol:@protocol(UITextInput)]) return @"textbox";
  const UIAccessibilityTraits traits = [node accessibilityTraits];
  if (traits & UIAccessibilityTraitButton) return @"button";
  if (traits & UIAccessibilityTraitLink) return @"link";
  if (traits & UIAccessibilityTraitHeader) return @"heading";
  if (traits & UIAccessibilityTraitImage) return @"img";
  if (traits & UIAccessibilityTraitStaticText) return @"text";
  if ([node isKindOfClass:UISwitch.class]) return @"switch";
  if ([node isKindOfClass:UISlider.class]) return @"slider";
  return @"group";
}

CGRect elementBounds(id node, UIWindow* window) {
  // uikit resolves an element's frame in its container only while an assistive app runs
  if ([node isKindOfClass:UIAccessibilityElement.class]) {
    UIAccessibilityElement* element = static_cast<UIAccessibilityElement*>(node);
    const CGRect frame = element.accessibilityFrameInContainerSpace;
    if (!CGRectIsEmpty(frame) && [element.accessibilityContainer isKindOfClass:UIView.class])
      return [static_cast<UIView*>(element.accessibilityContainer) convertRect:frame toView:window];
  }
  return [window convertRect:[node accessibilityFrame] fromCoordinateSpace:window.screen.coordinateSpace];
}

void visit(id node, UIWindow* window, NSHashTable* visited, NSMutableArray* nodes) {
  if ([visited containsObject:node]) return;
  [visited addObject:node];
  UIView* view = [node isKindOfClass:UIView.class] ? node : nil;
  if (view && (view.hidden || view.alpha <= 0.01 || PeachViewAccessibilityHidden(view))) return;
  const BOOL accessible = [node isAccessibilityElement];
  NSString* identifier = [node respondsToSelector:@selector(accessibilityIdentifier)]
    ? [node accessibilityIdentifier] : nil;
  if (accessible || identifier.length) {
    const CGRect bounds = view ? [view convertRect:view.bounds toView:window] : elementBounds(node, window);
    if (finiteRect(bounds) && !CGRectIsEmpty(bounds) && CGRectIntersectsRect(window.bounds, bounds)) {
      NSString* name = [node accessibilityLabel] ?: @"";
      NSString* value = [node accessibilityValue] ?: @"";
      [nodes addObject:@{
        @"id": identifier ?: @"", @"role": role(node), @"name": name,
        @"text": name.length ? name : value,
        @"x": @(bounds.origin.x), @"y": @(bounds.origin.y),
        @"width": @(bounds.size.width), @"height": @(bounds.size.height),
      }];
    }
  }
  if (accessible) return;
  const NSUInteger parent = nodes.count;
  NSArray* children = [node accessibilityElements];
  if (children) {
    for (id child in children) visit(child, window, visited, nodes);
  } else if (view) {
    const NSInteger count = [view accessibilityElementCount];
    if (count == NSNotFound || count <= 0) {
      for (UIView* child in view.subviews) visit(child, window, visited, nodes);
    } else {
      for (NSInteger index = 0; index < count; ++index) {
        id child = [view accessibilityElementAtIndex:index];
        if (child) visit(child, window, visited, nodes);
      }
    }
  }
  // a container found by its test ID reads as the text inside it, as on the web
  if (!identifier.length || !parent || nodes.count == parent) return;
  NSMutableDictionary* container = [nodes[parent - 1] mutableCopy];
  if (![container[@"id"] isEqualToString:identifier]) return;
  NSMutableArray<NSString*>* text = [NSMutableArray array];
  for (NSUInteger index = parent; index < nodes.count; ++index)
    if ([nodes[index][@"text"] length]) [text addObject:nodes[index][@"text"]];
  container[@"content"] = [text componentsJoinedByString:@"\n"];
  nodes[parent - 1] = container;
}

void visitSwipeActionButtons(UIView* view, UIWindow* window, NSMutableArray* nodes,
                             BOOL inSwipeActions = NO) {
  if (view.hidden || view.alpha <= 0.01) return;
  static Class pullView = NSClassFromString(@"UISwipeActionDynamicPullView");
  const BOOL swipeActions = inSwipeActions || [view isKindOfClass:pullView];
  if (swipeActions && [view isKindOfClass:UIButton.class]) {
    UIButton* button = static_cast<UIButton*>(view);
    NSString* name = button.configuration.title ?: button.configuration.attributedTitle.string ?: button.currentTitle ?: button.accessibilityLabel;
    const CGRect bounds = [button convertRect:button.bounds toView:window];
    if (name.length && finiteRect(bounds) && !CGRectIsEmpty(bounds) && CGRectIntersectsRect(window.bounds, bounds)) {
      const BOOL represented = [nodes indexOfObjectPassingTest:^BOOL(NSDictionary* node, NSUInteger, BOOL*) {
        return [node[@"name"] isEqualToString:name] && [node[@"x"] doubleValue] == bounds.origin.x &&
          [node[@"y"] doubleValue] == bounds.origin.y;
      }] != NSNotFound;
      if (!represented) [nodes addObject:@{
        @"id": button.accessibilityIdentifier ?: @"", @"role": @"button", @"name": name, @"text": name,
        @"x": @(bounds.origin.x), @"y": @(bounds.origin.y), @"width": @(bounds.size.width), @"height": @(bounds.size.height),
      }];
    }
  }
  for (UIView* child in view.subviews) visitSwipeActionButtons(child, window, nodes, swipeActions);
}

BOOL transitioning(UIViewController* controller) {
  if (controller.transitionCoordinator) return YES;
  if (controller.presentedViewController && transitioning(controller.presentedViewController)) return YES;
  for (UIViewController* child in controller.childViewControllers)
    if (child.viewIfLoaded.window && transitioning(child)) return YES;
  return NO;
}

// uikit does not say that an animated setContentOffset: runs, so offsets are compared with the last look's
BOOL scrolling(UIView* view, NSMapTable<UIScrollView*, NSValue*>* offsets) {
  if (view.hidden) return NO;
  BOOL moving = NO;
  if ([view isKindOfClass:UIScrollView.class]) {
    UIScrollView* scroll = static_cast<UIScrollView*>(view);
    NSValue* offset = [NSValue valueWithCGPoint:scroll.contentOffset];
    NSValue* last = [offsets objectForKey:scroll];
    moving = scroll.dragging || scroll.decelerating || (last && ![last isEqualToValue:offset]);
    [offsets setObject:offset forKey:scroll];
  }
  for (UIView* child in view.subviews) moving |= scrolling(child, offsets);
  return moving;
}

void findViews(UIView* view, NSString* identifier, NSMutableArray<UIView*>* matches) {
  if (view.hidden || view.alpha <= 0.01 || PeachViewAccessibilityHidden(view)) return;
  if ([view.accessibilityIdentifier isEqualToString:identifier]) [matches addObject:view];
  for (UIView* child in view.subviews) findViews(child, identifier, matches);
}

UIView<UITextInput>* textInput(UIView* view) {
  if ([view conformsToProtocol:@protocol(UITextInput)]) return (UIView<UITextInput>*)view;
  for (UIView* child in view.subviews) {
    if (child.hidden) continue;
    if (UIView<UITextInput>* input = textInput(child)) return input;
  }
  return nil;
}

UIView<UITextInput>* focusedTextInput(UIView* view) {
  if (view.isFirstResponder && [view conformsToProtocol:@protocol(UITextInput)])
    return (UIView<UITextInput>*)view;
  for (UIView* child in view.subviews) {
    if (UIView<UITextInput>* input = focusedTextInput(child)) return input;
  }
  return nil;
}

id selection(UIView<UITextInput>* input, UIWindow* window) {
  UITextRange* range = input.selectedTextRange;
  if (!range) return NSNull.null;
  NSMutableArray* rects = [NSMutableArray array];
  for (UITextSelectionRect* rect in [input selectionRectsForRange:range]) {
    const CGRect bounds = [input convertRect:rect.rect toView:window];
    if (finiteRect(bounds)) [rects addObject:rectangle(bounds)];
  }
  return @{
    @"start": @([input offsetFromPosition:input.beginningOfDocument toPosition:range.start]),
    @"end": @([input offsetFromPosition:input.beginningOfDocument toPosition:range.end]),
    @"rects": rects,
  };
}

void menuTitles(NSArray<UIMenuElement*>* items, NSMutableArray<NSString*>* titles) {
  for (UIMenuElement* item in items) {
    if ([item isKindOfClass:UIMenu.class] && ((UIMenu*)item).options & UIMenuOptionsDisplayInline) {
      menuTitles(((UIMenu*)item).children, titles);
      continue;
    }
    if (([item isKindOfClass:UIAction.class] && ((UIAction*)item).attributes & UIMenuElementAttributesHidden) ||
        ([item isKindOfClass:UICommand.class] && ((UICommand*)item).attributes & UIMenuElementAttributesHidden))
      continue;
    if (item.title.length) [titles addObject:item.title];
  }
}
}

@interface PeachSimulatorTestSession ()
- (void)recordHaptic:(NSString*)kind;
- (void)menuItems:(NSArray<UIMenuElement*>*)items source:(UIView*)view;
@end

BOOL PeachSimulatorTestActive(UIView* view) {
  return objc_getAssociatedObject(view.window, &testSessionKey) != nil;
}

void PeachSimulatorTestMenu(UIView* view, NSArray<UIMenuElement*>* items) {
  [objc_getAssociatedObject(view.window, &testSessionKey) menuItems:items source:view];
}

NSString* PeachSimulatorTestValue(NSString* name) {
  if (![[NSBundle.mainBundle objectForInfoDictionaryKey:@"OneV3InternalDiagnostics"] boolValue] &&
      ![NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"]) return nil;
  return NSProcessInfo.processInfo.environment[name];
}

@implementation PeachSimulatorTestSession {
  __weak UIWindow* _window;
  NSString* (^_pendingWork)(BOOL images);
  BOOL _waitsForImages;
  NSMapTable<UIScrollView*, NSValue*>* _offsets;
  CGRect (^_keyboardFrame)(void);
  PeachDevSocket* _socket;
  CADisplayLink* _link;
  NSMutableDictionary<NSNumber*, NSDictionary*>* _fences;
  NSMutableArray<NSDictionary*>* _events;
  __weak UIView* _menuSource;
  NSArray<NSString*>* _menuItems;
  NSUInteger _touches[4];
  NSUInteger _settledFrames;
  BOOL _keyboardMoving;
  BOOL _arrived;
}

@synthesize route = _route;

- (instancetype)initWithWindow:(UIWindow*)window pendingWork:(NSString* (^)(BOOL images))pendingWork
                  keyboardFrame:(CGRect (^)(void))keyboardFrame {
  NSURL* url = [NSURL URLWithString:PeachSimulatorTestValue(@"ONE_SIMULATOR_TEST_URL") ?: @""];
  if (![url.scheme isEqualToString:@"ws"] || ![url.host isEqualToString:@"127.0.0.1"] || !url.port)
    return nil;
  if (!(self = [super init])) return nil;
  _window = window;
  _pendingWork = [pendingWork copy];
  _keyboardFrame = [keyboardFrame copy];
  _fences = [NSMutableDictionary dictionary];
  _events = [NSMutableArray array];
  _offsets = [NSMapTable weakToStrongObjectsMapTable];
  objc_setAssociatedObject(window, &testSessionKey, self, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  __weak PeachSimulatorTestSession* weakSelf = self;
  _socket = [[PeachDevSocket alloc] initWithURL:url protocols:@[] headers:@{} event:^(NSDictionary* event) {
    if ([event[@"type"] isEqualToString:@"message"] && [event[@"data"] isKindOfClass:NSString.class])
      [weakSelf receive:event[@"data"]];
    if ([event[@"type"] isEqualToString:@"close"]) [weakSelf close];
  }];
  for (NSString* name in @[UIKeyboardWillChangeFrameNotification, UIKeyboardDidChangeFrameNotification]) {
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(keyboardMoved:)
      name:name object:nil];
  }
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(sdkHaptic:)
    name:@"PeachSimulatorTestHaptic" object:nil];
  return self;
}

- (void)setRoute:(NSString*)route {
  _arrived = YES;
  if ([_route isEqualToString:route]) return;
  _route = [route copy];
  if (_route) [_events addObject:@{@"type": @"navigation", @"route": _route}];
}

- (void)recordHaptic:(NSString*)kind {
  [_events addObject:@{@"type": @"haptic", @"kind": kind}];
}

- (void)sdkHaptic:(NSNotification*)notification {
  if ([notification.object isKindOfClass:NSString.class]) [self recordHaptic:notification.object];
}

- (void)menuItems:(NSArray<UIMenuElement*>*)items source:(UIView*)view {
  if (items) {
    NSMutableArray<NSString*>* titles = [NSMutableArray array];
    menuTitles(items, titles);
    _menuItems = titles;
    _menuSource = view;
  } else if (_menuSource == view) {
    _menuSource = nil;
    _menuItems = nil;
  }
}

- (void)keyboardMoved:(NSNotification*)notification {
  _keyboardMoving = [notification.name isEqualToString:UIKeyboardWillChangeFrameNotification];
}

- (void)touchPhase:(UITouchPhase)phase {
  switch (phase) {
    case UITouchPhaseBegan: ++_touches[0]; break;
    case UITouchPhaseMoved: ++_touches[1]; break;
    case UITouchPhaseEnded: ++_touches[2]; break;
    case UITouchPhaseCancelled: ++_touches[3]; break;
    default: break;
  }
}

- (void)reply:(NSNumber*)identifier result:(id)result error:(NSString*)error {
  NSDictionary* reply = error ? @{@"id": identifier, @"error": error} :
    @{@"id": identifier, @"result": result};
  NSData* data = [NSJSONSerialization dataWithJSONObject:reply options:0 error:nil];
  if (data) [_socket send:[[NSURLSessionWebSocketMessage alloc] initWithString:
    [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]]];
}

- (void)receive:(NSString*)message {
  NSData* data = [message dataUsingEncoding:NSUTF8StringEncoding];
  id body = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
  if (![body isKindOfClass:NSDictionary.class]) return;
  NSNumber* identifier = body[@"id"];
  NSString* method = body[@"method"];
  if (![identifier isKindOfClass:NSNumber.class] || ![method isKindOfClass:NSString.class]) return;
  NSDictionary* params = [body[@"params"] isKindOfClass:NSDictionary.class] ? body[@"params"] : nil;
  if ([method isEqualToString:@"snapshot"]) {
    NSMutableArray* nodes = [NSMutableArray array];
    UIWindow* window = _window;
    if (window) {
      NSHashTable* visited = [NSHashTable hashTableWithOptions:NSPointerFunctionsObjectPointerPersonality];
      visit(window, window, visited, nodes);
      visitSwipeActionButtons(window, window, nodes);
    }
    [self reply:identifier result:nodes error:nil];
  } else if ([method isEqualToString:@"openURL"]) {
    NSURL* url = [params[@"url"] isKindOfClass:NSString.class] ? [NSURL URLWithString:params[@"url"]] : nil;
    if (!url.scheme.length) {
      [self reply:identifier result:nil error:@"Invalid test deep link"];
      return;
    }
    _arrived = NO;
    [NSNotificationCenter.defaultCenter postNotificationName:PeachURLReceivedNotification
      object:url userInfo:@{@"simulatorTestReset": @([params[@"reset"] boolValue])}];
    [self reply:identifier result:@YES error:nil];
  } else if ([method isEqualToString:@"inputCounts"]) {
    [self reply:identifier result:@[@(_touches[0]), @(_touches[1]), @(_touches[2]), @(_touches[3])] error:nil];
  } else if ([method isEqualToString:@"cancelTouch"]) {
    UIApplication* app = UIApplication.sharedApplication;
    if ([app respondsToSelector:@selector(_cancelAllTouches)]) {
      [app _cancelAllTouches];
      [self reply:identifier result:@YES error:nil];
    } else {
      [self reply:identifier result:nil error:@"UIKit touch cancellation is unavailable on this simulator"];
    }
  } else if ([method isEqualToString:@"fill"]) {
    NSString* text = [params[@"text"] isKindOfClass:NSString.class] ? params[@"text"] : nil;
    UIView<UITextInput>* input = focusedTextInput(_window);
    UITextRange* range = [input textRangeFromPosition:input.beginningOfDocument toPosition:input.endOfDocument];
    if (!text || !range) {
      [self reply:identifier result:nil error:@"No focused iOS text input to fill"];
      return;
    }
    input.selectedTextRange = range;
    if (text.length) [input insertText:text];
    else if (!range.empty) [input deleteBackward];
    [self reply:identifier result:@YES error:nil];
  } else if ([method isEqualToString:@"events"]) {
    [self reply:identifier result:_events error:nil];
  } else if ([method isEqualToString:@"resetEvents"]) {
    [_events removeAllObjects];
    [self reply:identifier result:@YES error:nil];
  } else if ([method isEqualToString:@"state"]) {
    NSString* testId = [params[@"testId"] isKindOfClass:NSString.class] ? params[@"testId"] : nil;
    UIWindow* window = _window;
    NSMutableArray<UIView*>* views = [NSMutableArray array];
    if (testId && window) findViews(window, testId, views);
    if (views.count > 1) {
      [self reply:identifier result:nil error:[@"More than one native view has test ID " stringByAppendingString:testId]];
      return;
    }
    UIView* view = views.firstObject;
    UIView<UITextInput>* input = view ? textInput(view) : nil;
    UIScrollView* scroll = [input isKindOfClass:UIScrollView.class] ? (UIScrollView*)input :
      ([view isKindOfClass:UIScrollView.class] ? (UIScrollView*)view : nil);
    const CGPoint offset = scroll ? scroll.contentOffset : CGPointZero;
    id element = view ? @{
      @"focused": @((input ?: view).isFirstResponder),
      @"selection": selection(input, window),
      @"scrollOffset": scroll && std::isfinite(offset.x) && std::isfinite(offset.y) ? @{@"x": @(offset.x), @"y": @(offset.y)} : NSNull.null,
    } : NSNull.null;
    const CGRect frame = _keyboardFrame();
    [self reply:identifier result:@{
      @"route": self.route ?: @"", @"element": element, @"unsettled": [self unsettled],
      @"keyboardFrame": !finiteRect(frame) || CGRectIsEmpty(frame) ? NSNull.null : rectangle(frame),
      @"menu": _menuSource.window ? @{@"items": _menuItems} : NSNull.null,
      @"ranScript": @(PeachSimulatorTestValue(@"ONE_SIMULATOR_TEST_SCRIPT") != nil),
    } error:nil];
  } else if ([method isEqualToString:@"settle"]) {
    NSNumber* minimum = [params[@"afterCompletedTouches"] isKindOfClass:NSNumber.class]
      ? params[@"afterCompletedTouches"] : @0;
    NSString* route = [params[@"route"] isKindOfClass:NSString.class] ? params[@"route"] : nil;
    _fences[identifier] = route ? @{@"minimum": minimum, @"route": route} : @{@"minimum": minimum};
    _waitsForImages = [params[@"images"] boolValue];
    _settledFrames = 0;
    if (!_link) {
      _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(checkIdle:)];
      [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
  } else {
    [self reply:identifier result:nil error:@"Unknown simulator test request"];
  }
}

- (NSString*)unsettled {
  UIWindow* window = _window;
  if (!window) return @"the window";
  NSMutableArray<NSString*>* left = [NSMutableArray array];
  NSString* work = _pendingWork(_waitsForImages);
  if (work.length) [left addObject:work];
  if (_keyboardMoving) [left addObject:@"the keyboard"];
  if (transitioning(window.rootViewController)) [left addObject:@"a screen transition"];
  if (scrolling(window, _offsets)) [left addObject:@"a scroll view"];
  if (PeachLayerAnimating(window.layer)) [left addObject:@"a native animation"];
  return [left componentsJoinedByString:@", "];
}

- (void)checkIdle:(CADisplayLink*)link {
  if ([self unsettled].length) {
    _settledFrames = 0;
    return;
  }
  if (++_settledFrames < 2) return;
  const NSUInteger completed = _touches[2] + _touches[3];
  for (NSNumber* identifier in _fences.allKeys) {
    NSDictionary* fence = _fences[identifier];
    if ([fence[@"minimum"] unsignedIntegerValue] > completed) continue;
    // a page that redirects never rests at the route the test opened
    if (fence[@"route"] && !_arrived && ![self.route isEqualToString:fence[@"route"]]) continue;
    [self reply:identifier result:@YES error:nil];
    [_fences removeObjectForKey:identifier];
  }
  if (!_fences.count) {
    [link invalidate];
    _link = nil;
  }
}

- (void)close {
  UIWindow* window = _window;
  if (window) objc_setAssociatedObject(window, &testSessionKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  [NSNotificationCenter.defaultCenter removeObserver:self];
  [_link invalidate];
  _link = nil;
  PeachDevSocket* socket = _socket;
  _socket = nil;
  [socket close:1000 reason:@"Simulator test session closed"];
  [_fences removeAllObjects];
}
@end
#endif
