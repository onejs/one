#import "PeachSystemBars.h"
#import "PeachReactViewController.h"
#include "../native/PeachModuleRegistry.h"
#include <cmath>

@implementation PeachSystemBars {
  __weak PeachReactViewController* _controller;
  NSInteger _listeners;
}
- (instancetype)initWithController:(PeachReactViewController*)controller {
  self = [super init];
  if (!self) return nil;
  _controller = controller;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  for (NSString* name in @[UIApplicationWillChangeStatusBarFrameNotification, UIApplicationDidChangeStatusBarFrameNotification])
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(frameChanged:) name:name object:nil];
#pragma clang diagnostic pop
  return self;
}
- (void)dealloc { [NSNotificationCenter.defaultCenter removeObserver:self]; }
- (CGFloat)height { return _controller.view.window.windowScene.statusBarManager.statusBarFrame.size.height; }
- (void)style:(UIStatusBarStyle)style animated:(BOOL)animated { [_controller setSystemBarStyle:style animated:animated]; }
- (void)hidden:(BOOL)hidden animation:(UIStatusBarAnimation)animation { [_controller setSystemBarHidden:hidden animation:animation]; }
- (void)listenersChanged:(NSInteger)delta { _listeners = MAX(0, _listeners + delta); }
- (void)frameChanged:(NSNotification*)notification {
  if (!_listeners || !self.event) return;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  const CGRect frame = [notification.userInfo[UIApplicationStatusBarFrameUserInfoKey] CGRectValue];
  NSString* name = [notification.name isEqualToString:UIApplicationWillChangeStatusBarFrameNotification]
    ? @"statusBarFrameWillChange" : @"statusBarFrameDidChange";
#pragma clang diagnostic pop
  self.event(name, @{@"frame": @{@"x": @(frame.origin.x), @"y": @(frame.origin.y),
    @"width": @(frame.size.width), @"height": @(frame.size.height)}});
}
@end

namespace peach {
namespace {
namespace jsi = facebook::jsi;
class StatusBarManager final : public jsi::HostObject {
  __weak PeachSystemBars* bars_;
public:
  explicit StatusBarManager(PeachSystemBars* bars) : bars_(bars) {}
  jsi::Value get(jsi::Runtime& runtime, const jsi::PropNameID& property) override {
    const auto name = property.utf8(runtime);
    if (name != "getConstants" && name != "getHeight" && name != "setStyle" && name != "setHidden" &&
        name != "addListener" && name != "removeListeners") return jsi::Value::undefined();
    __weak PeachSystemBars* bars = bars_;
    return jsi::Function::createFromHostFunction(runtime, property, 2,
      [bars, name](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) -> jsi::Value {
        PeachSystemBars* owner = bars;
        if (!owner) throw jsi::JSError(runtime, "the system bars host is closed");
        if (name == "getConstants" || name == "getHeight") {
          jsi::Object result(runtime);
          result.setProperty(runtime, name == "getConstants" ? "HEIGHT" : "height", owner.height);
          if (name == "getConstants") return result;
          if (count != 1 || !args[0].isObject() || !args[0].getObject(runtime).isFunction(runtime))
            throw jsi::JSError(runtime, "getHeight requires a callback");
          args[0].getObject(runtime).getFunction(runtime).call(runtime, result);
        } else if (name == "setStyle") {
          if (count != 2 || (!args[0].isString() && !args[0].isNull() && !args[0].isUndefined()) || !args[1].isBool())
            throw jsi::JSError(runtime, "invalid status bar style arguments");
          const auto style = args[0].isString() ? args[0].getString(runtime).utf8(runtime) : "default";
          if (style != "default" && style != "light-content" && style != "dark-content")
            throw jsi::JSError(runtime, "invalid status bar style");
          [owner style:style == "light-content" ? UIStatusBarStyleLightContent
            : style == "dark-content" ? UIStatusBarStyleDarkContent : UIStatusBarStyleDefault animated:args[1].getBool()];
        } else if (name == "setHidden") {
          if (count != 2 || !args[0].isBool() || !args[1].isString()) throw jsi::JSError(runtime, "invalid status bar visibility arguments");
          const auto animation = args[1].getString(runtime).utf8(runtime);
          if (animation != "none" && animation != "fade" && animation != "slide")
            throw jsi::JSError(runtime, "invalid status bar animation");
          [owner hidden:args[0].getBool() animation:animation == "fade" ? UIStatusBarAnimationFade
            : animation == "slide" ? UIStatusBarAnimationSlide : UIStatusBarAnimationNone];
        } else {
          const bool add = name == "addListener";
          if (count != 1 || (add ? !args[0].isString() : !args[0].isNumber()))
            throw jsi::JSError(runtime, "invalid status bar listener argument");
          const double delta = add ? 1 : args[0].getNumber();
          if (!std::isfinite(delta) || delta < 0 || std::floor(delta) != delta || delta > INT32_MAX)
            throw jsi::JSError(runtime, "status bar listener count must be a nonnegative integer");
          [owner listenersChanged:NSInteger(add ? delta : -delta)];
        }
        return jsi::Value::undefined();
      });
  }
};
}
void installSystemBars(jsi::Runtime& runtime, PeachSystemBars* bars) {
  NSCParameterAssert(bars);
  registerNativeModule(runtime, "StatusBarManager", std::make_shared<StatusBarManager>(bars));
}
}
