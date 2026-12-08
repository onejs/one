#import "PeachAlert.h"
#import "One-Swift.h"
#import "PeachSwiftUILink.h"
#if !PEACH_PLAIN_IOS
#import <React/RCTBridgeModule.h>
#import <React/RCTUtils.h>
#endif

namespace {
NSString* text(const std::string& value) {
  return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding];
}

NSString* localized(NSString* text) {
  return [[NSBundle bundleForClass:UIApplication.class] localizedStringForKey:text value:text table:nil];
}
UIUserInterfaceStyle interfaceStyle(NSString* name) {
  if ([name isEqualToString:@"light"]) return UIUserInterfaceStyleLight;
  if ([name isEqualToString:@"dark"]) return UIUserInterfaceStyleDark;
  return UIUserInterfaceStyleUnspecified;
}
}

UIViewController* PeachPresentAlert(UIWindow* window, const peach::apple_alert::Options& options,
                                    void (^callback)(NSArray*)) {
  if (!window.windowScene) return nil;
  using peach::apple_alert::Input;
  NSString* title = options.title ? text(*options.title) : nil;
  NSString* message = options.message ? text(*options.message) : nil;
  NSString* defaultValue = text(options.initialValue);
  const auto keyboard = static_cast<UIKeyboardType>(options.keyboardType);
  const auto input = options.input;
  PeachAlertController* alert = [PEACH_SWIFTUI_CLASS(PeachAlertController, @"PeachOneControls.PeachAlertController") makeWithTitle:title message:nil
    style:UIAlertControllerStyleAlert anchor:nil];
  alert.overrideUserInterfaceStyle = interfaceStyle(text(options.appearance));
  if (input == Input::plainText)
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
      field.secureTextEntry = NO;
      field.text = defaultValue;
      field.keyboardType = keyboard;
    }];
  else if (input == Input::secureText)
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
      field.placeholder = localized(@"Password");
      field.secureTextEntry = YES;
      field.text = defaultValue;
      field.keyboardType = keyboard;
    }];
  else if (input == Input::loginPassword) {
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
      field.placeholder = localized(@"Login");
      field.text = defaultValue;
      field.keyboardType = keyboard;
    }];
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
      field.placeholder = localized(@"Password");
      field.secureTextEntry = YES;
    }];
  }
  alert.message = message;
  for (const auto& button : options.actions) {
    NSString* key = text(button.key);
    NSString* label = text(button.label);
    if (options.defaultActions) label = localized(label);
    const UIAlertActionStyle style = button.cancel ? UIAlertActionStyleCancel
      : button.destructive ? UIAlertActionStyleDestructive : UIAlertActionStyleDefault;
    __weak PeachAlertController* weakAlert = alert;
    UIAlertAction* action = [UIAlertAction actionWithTitle:label style:style handler:^(UIAlertAction*) {
      PeachAlertController* owner = weakAlert;
      if (!owner) return;
      NSArray* payload;
      if (input == Input::loginPassword)
        payload = @[key, @{@"login": owner.textFields.firstObject.text ?: @"",
                           @"password": owner.textFields.lastObject.text ?: @""}];
      else if (input == Input::none) payload = @[key];
      else payload = @[key, owner.textFields.firstObject.text ?: @""];
      if (owner.view.window) owner.deliver = ^{ callback(payload); };
      else {
        [owner hide];
        callback(payload);
      }
    }];
    [alert addAction:action];
    if (button.preferred) alert.preferredAction = action;
  }
  [alert showInWindow:window];
  return alert;
}

#if !PEACH_PLAIN_IOS
namespace {
peach::services::Value alertValue(id value) {
  using peach::services::Value;
  if ([value isKindOfClass:NSString.class]) {
    NSData* bytes = [(NSString*)value dataUsingEncoding:NSUTF8StringEncoding];
    return Value(bytes.length ? std::string(static_cast<const char*>(bytes.bytes), bytes.length) :
                               std::string{});
  }
  if ([value isKindOfClass:NSArray.class]) {
    auto out = Value::array();
    for (id item in (NSArray*)value) out.items.push_back(alertValue(item));
    return out;
  }
  if ([value isKindOfClass:NSDictionary.class]) {
    auto out = Value::object();
    for (NSString* key in (NSDictionary*)value)
      if ([key isKindOfClass:NSString.class])
        out.set(key.UTF8String, alertValue([(NSDictionary*)value objectForKey:key]));
    return out;
  }
  if ([value isKindOfClass:NSNumber.class]) return Value([(NSNumber*)value doubleValue]);
  return Value();
}
}

@interface PeachAlertManager : NSObject <RCTBridgeModule>
@end
@implementation PeachAlertManager {
  NSHashTable<UIViewController*>* _controllers;
}
RCT_EXPORT_MODULE(AlertManager)
+ (BOOL)requiresMainQueueSetup { return YES; }
- (dispatch_queue_t)methodQueue { return dispatch_get_main_queue(); }
- (void)invalidate {
  for (UIViewController* controller in _controllers)
    [controller.presentingViewController dismissViewControllerAnimated:YES completion:nil];
}
RCT_EXPORT_METHOD(alertWithArgs:(NSDictionary*)args callback:(RCTResponseSenderBlock)callback) {
  const auto options = peach::apple_alert::decode(alertValue(args));
  if (!options) return;
  UIViewController* alert = PeachPresentAlert(RCTKeyWindow(), *options, callback);
  if (!alert) return;
  _controllers = _controllers ?: [NSHashTable weakObjectsHashTable];
  [_controllers addObject:alert];
}
@end
#endif
