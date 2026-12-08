#import "OneMacosAppCommands.h"
#include "OneHostCommandPredicate.h"

#import <Carbon/Carbon.h>
#import <objc/runtime.h>

#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

namespace {

using peach::commands::Predicate;
using peach::commands::PredicateParser;

unichar namedKey(const std::string &name)
{
  static const std::unordered_map<std::string, unichar> keys = {
      {"up", NSUpArrowFunctionKey},
      {"down", NSDownArrowFunctionKey},
      {"left", NSLeftArrowFunctionKey},
      {"right", NSRightArrowFunctionKey},
      {"enter", '\r'},
      {"tab", '\t'},
      {"escape", 0x1b},
      {"space", ' '},
      {"backspace", NSBackspaceCharacter},
      {"delete", NSDeleteFunctionKey},
      {"home", NSHomeFunctionKey},
      {"end", NSEndFunctionKey},
      {"pageup", NSPageUpFunctionKey},
      {"pagedown", NSPageDownFunctionKey},
  };
  auto found = keys.find(name);
  if (found != keys.end()) {
    return found->second;
  }
  if (name.size() >= 2 && name[0] == 'f') {
    int number = atoi(name.c_str() + 1);
    if (number >= 1 && number <= 20 && name == "f" + std::to_string(number)) {
      return NSF1FunctionKey + number - 1;
    }
  }
  return 0;
}

// a GPUI keystroke such as `cmd-shift-[`, `ctrl-tab` or `up`
bool parseKeystroke(const std::string &keystroke, NSString *__strong *keyEquivalent, NSEventModifierFlags *modifiers)
{
  if (keystroke.empty() || keystroke.find(' ') != std::string::npos) {
    return false;
  }
  std::string rest = keystroke;
  std::string key;
  // `cmd--` binds the minus key
  if (rest == "-" || (rest.size() >= 2 && rest.compare(rest.size() - 2, 2, "--") == 0)) {
    key = "-";
    rest = rest.size() > 2 ? rest.substr(0, rest.size() - 2) : "";
  } else {
    size_t split = rest.rfind('-');
    key = split == std::string::npos ? rest : rest.substr(split + 1);
    rest = split == std::string::npos ? "" : rest.substr(0, split);
  }

  NSEventModifierFlags flags = 0;
  size_t start = 0;
  while (start < rest.size()) {
    size_t end = rest.find('-', start);
    std::string modifier = rest.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (modifier == "cmd") {
      flags |= NSEventModifierFlagCommand;
    } else if (modifier == "ctrl") {
      flags |= NSEventModifierFlagControl;
    } else if (modifier == "alt") {
      flags |= NSEventModifierFlagOption;
    } else if (modifier == "shift") {
      flags |= NSEventModifierFlagShift;
    } else if (modifier == "fn") {
      flags |= NSEventModifierFlagFunction;
    } else {
      return false;
    }
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }

  NSString *equivalent = nil;
  if (unichar named = namedKey(key)) {
    equivalent = [NSString stringWithCharacters:&named length:1];
  } else {
    NSString *character = [NSString stringWithUTF8String:key.c_str()];
    if (character.length == 0 || [character rangeOfComposedCharacterSequenceAtIndex:0].length != character.length) {
      return false;
    }
    equivalent = character.lowercaseString;
  }
  *keyEquivalent = equivalent;
  *modifiers = flags;
  return true;
}

id member(id object, const char *name)
{
  return [object isKindOfClass:NSDictionary.class] ? object[@(name)] : nil;
}

bool stringMember(id object, const char *name, std::string &out)
{
  id value = member(object, name);
  if (![value isKindOfClass:NSString.class] || [value length] == 0) {
    return false;
  }
  out.assign([value UTF8String], [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
  return true;
}

} // namespace

// one key equivalent, or a menu action with none
@interface OneMacosAppCommandBinding : NSObject {
 @public
  std::shared_ptr<const Predicate> _context;
}
@property (nonatomic, copy) NSString *commandId;
@property (nonatomic, copy) NSString *keyEquivalent;
@property (nonatomic) NSEventModifierFlags modifiers;
@end

@implementation OneMacosAppCommandBinding
@end

@implementation OneMacosAppCommandConfig {
 @public
  NSArray<NSDictionary *> *_menus;
  NSArray<OneMacosAppCommandBinding *> *_bindings;
  NSSet<NSString *> *_commandIds;
}

- (NSSet<NSString *> *)commandIds
{
  return _commandIds;
}

@end

static bool OneMacosCheckMenuItems(id items, const std::string &path, NSMutableSet<NSString *> *ids, std::string &error)
{
  if (![items isKindOfClass:NSArray.class]) {
    error = path + " must be an array";
    return false;
  }
  for (size_t index = 0; index < [items count]; index++) {
    id item = items[index];
    std::string itemPath = path + "[" + std::to_string(index) + "]";
    std::string kind, label, commandId;
    stringMember(item, "kind", kind);
    if (kind == "separator") {
      continue;
    }
    if (!stringMember(item, "label", label)) {
      error = itemPath + ".label must be a non-empty string";
      return false;
    }
    if (kind == "action") {
      if (!stringMember(item, "id", commandId)) {
        error = itemPath + ".id must be a non-empty string";
        return false;
      }
      [ids addObject:@(commandId.c_str())];
    } else if (kind == "submenu") {
      id children = member(item, "items");
      if (!children || !OneMacosCheckMenuItems(children, itemPath + ".items", ids, error)) {
        if (!children) {
          error = itemPath + ".items must be an array";
        }
        return false;
      }
    } else {
      error = itemPath + ".kind must be action, separator or submenu";
      return false;
    }
  }
  return true;
}

OneMacosAppCommandConfig *OneMacosParseAppCommands(NSDictionary *config, std::string &error)
{
  id bindings = member(config, "bindings");
  id menus = member(config, "menus");
  if (![bindings isKindOfClass:NSArray.class] || ![menus isKindOfClass:NSArray.class]) {
    error = "config must have bindings and menus arrays";
    return nil;
  }

  NSMutableSet<NSString *> *ids = [NSMutableSet new];
  NSMutableArray<OneMacosAppCommandBinding *> *parsed = [NSMutableArray new];
  for (size_t index = 0; index < [bindings count]; index++) {
    id binding = bindings[index];
    std::string path = "bindings[" + std::to_string(index) + "]";
    std::string commandId, key;
    if (!stringMember(binding, "id", commandId) || !stringMember(binding, "key", key)) {
      error = path + " needs a non-empty id and key";
      return nil;
    }
    OneMacosAppCommandBinding *entry = [OneMacosAppCommandBinding new];
    entry.commandId = @(commandId.c_str());
    NSString *keyEquivalent = nil;
    NSEventModifierFlags modifiers = 0;
    if (!parseKeystroke(key, &keyEquivalent, &modifiers)) {
      error = path + ": unsupported key '" + key + "'";
      return nil;
    }
    entry.keyEquivalent = keyEquivalent;
    entry.modifiers = modifiers;
    id context = member(binding, "context");
    if (context && context != NSNull.null) {
      auto predicate = std::make_shared<Predicate>();
      if (![context isKindOfClass:NSString.class] || !PredicateParser([context UTF8String]).parse(*predicate, error)) {
        error = path + ": " + ([context isKindOfClass:NSString.class] ? error : "context must be a string");
        return nil;
      }
      entry->_context = predicate;
    }
    [ids addObject:entry.commandId];
    [parsed addObject:entry];
  }

  for (size_t index = 0; index < [menus count]; index++) {
    id menu = menus[index];
    std::string path = "menus[" + std::to_string(index) + "]";
    std::string label;
    if (!stringMember(menu, "label", label)) {
      error = path + ".label must be a non-empty string";
      return nil;
    }
    id items = member(menu, "items");
    if (!items) {
      error = path + ".items must be an array";
      return nil;
    }
    if (!OneMacosCheckMenuItems(items, path + ".items", ids, error)) {
      return nil;
    }
  }

  if (![NSJSONSerialization isValidJSONObject:config]) {
    error = "config must contain only JSON values";
    return nil;
  }
  NSDictionary *snapshot = [NSJSONSerialization JSONObjectWithData:
      [NSJSONSerialization dataWithJSONObject:config options:0 error:nil] options:0 error:nil];
  OneMacosAppCommandConfig *result = [OneMacosAppCommandConfig new];
  result->_menus = snapshot[@"menus"];
  result->_bindings = parsed;
  result->_commandIds = ids;
  return result;
}

static NSHashTable<NSView<OneMacosAppCommandTarget> *> *OneMacosAppCommandTargets()
{
  static NSHashTable *targets = [NSHashTable weakObjectsHashTable];
  return targets;
}

static BOOL OneMacosPerformControlTab(NSEvent *event);
static BOOL OneMacosAppCommandsDirty = YES;
static __weak NSWindow *OneMacosLastCommandKeyWindow = nil;
static __weak NSWindow *OneMacosLastCommandMainWindow = nil;

void OneMacosRegisterAppCommandTarget(NSView<OneMacosAppCommandTarget> *view)
{
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    // AppKit posts the update after each pass of the event loop. An inactive
    // app can change its main window, and SwiftUI edits the menus it owns,
    // outside that pass, so those changes schedule one update after they settle.
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    [center addObserverForName:NSApplicationDidUpdateNotification
                        object:NSApp
                         queue:nil
                    usingBlock:^(NSNotification *) {
                      if (!OneMacosAppCommandsDirty && NSApp.keyWindow == OneMacosLastCommandKeyWindow &&
                          NSApp.mainWindow == OneMacosLastCommandMainWindow) {
                        return;
                      }
                      OneMacosUpdateAppCommands();
                    }];
    static BOOL scheduled;
    for (NSNotificationName name in @[
           NSMenuDidAddItemNotification, NSMenuDidRemoveItemNotification, NSWindowDidBecomeKeyNotification,
           NSWindowDidBecomeMainNotification, NSWindowDidResignMainNotification, NSWindowWillCloseNotification
         ]) {
      [center addObserverForName:name
                          object:nil
                           queue:nil
                      usingBlock:^(NSNotification *) {
                        OneMacosAppCommandsDirty = YES;
                        if (!scheduled) {
                          scheduled = YES;
                          dispatch_async(dispatch_get_main_queue(), ^{
                            scheduled = NO;
                            OneMacosUpdateAppCommands();
                          });
                        }
                      }];
    }
    // appkit clears a control-tab key equivalent from its menu items and
    // keeps the chord for the key view loop, so the binding's item runs here
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                          handler:^NSEvent *(NSEvent *event) {
                                            return OneMacosPerformControlTab(event) ? nil : event;
                                          }];
  });
  OneMacosAppCommandsDirty = YES;
  [OneMacosAppCommandTargets() addObject:view];
}

static NSView<OneMacosAppCommandTarget> *OneMacosAppCommandTargetInWindow(NSWindow *window)
{
  for (NSView<OneMacosAppCommandTarget> *view in OneMacosAppCommandTargets()) {
    if (window && view.window == window) {
      return view;
    }
  }
  return nil;
}

static NSView<OneMacosAppCommandTarget> *OneMacosCurrentAppCommandTarget()
{
  if (NSView<OneMacosAppCommandTarget> *view = OneMacosAppCommandTargetInWindow(NSApp.keyWindow)) {
    return view;
  }
  if (NSView<OneMacosAppCommandTarget> *view = OneMacosAppCommandTargetInWindow(NSApp.mainWindow)) {
    return view;
  }
  // avoid NSApp.orderedWindows (synchronous WindowServer IPC) unless multiple visible windows host targets
  NSView<OneMacosAppCommandTarget> *soleVisible = nil;
  NSWindow *soleWindow = nil;
  for (NSView<OneMacosAppCommandTarget> *view in OneMacosAppCommandTargets()) {
    NSWindow *window = view.window;
    if (!window || !window.isVisible) {
      continue;
    }
    if (!soleWindow) {
      soleWindow = window;
      soleVisible = view;
    } else if (window != soleWindow) {
      soleVisible = nil;
      break;
    }
  }
  if (!soleWindow) {
    return nil;
  }
  if (soleVisible) {
    return soleVisible;
  }
  for (NSWindow *window in NSApp.orderedWindows) {
    NSView<OneMacosAppCommandTarget> *view = window.isVisible ? OneMacosAppCommandTargetInWindow(window) : nil;
    if (view) {
      return view;
    }
  }
  return nil;
}

@interface OneMacosAppCommandRouter : NSObject <NSMenuItemValidation>
@end

@implementation OneMacosAppCommandRouter

+ (instancetype)shared
{
  static OneMacosAppCommandRouter *router = [OneMacosAppCommandRouter new];
  return router;
}

- (void)performAppCommand:(NSMenuItem *)item
{
  OneMacosAppCommandBinding *binding = item.representedObject;
  NSView<OneMacosAppCommandTarget> *target = OneMacosCurrentAppCommandTarget();
  if ([target oneMacosCanPerformAppCommand:binding.commandId]) {
    [target oneMacosPerformAppCommand:binding.commandId];
  }
}

// a binding's context only gates its key equivalent, so a menu click still runs
// the command; a gated key goes on to the focused view
- (BOOL)validateMenuItem:(NSMenuItem *)item
{
  OneMacosAppCommandBinding *binding = item.representedObject;
  NSView<OneMacosAppCommandTarget> *target = OneMacosCurrentAppCommandTarget();
  if (![target oneMacosCanPerformAppCommand:binding.commandId]) {
    return NO;
  }
  if (binding->_context && NSApp.currentEvent.type == NSEventTypeKeyDown) {
    BOOL inputFocused = [target.window.firstResponder conformsToProtocol:@protocol(NSTextInputClient)];
    return binding->_context->matches(inputFocused);
  }
  return YES;
}

@end

static NSMenuItem *OneMacosAppCommandItem(NSString *title, OneMacosAppCommandBinding *binding)
{
  NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title action:@selector(performAppCommand:) keyEquivalent:binding.keyEquivalent ?: @""];
  item.keyEquivalentModifierMask = binding.modifiers;
  item.target = [OneMacosAppCommandRouter shared];
  item.representedObject = binding;
  return item;
}

static NSArray<NSMenuItem *> *OneMacosAppCommandMenuItems(
    NSArray<NSDictionary *> *items, NSDictionary<NSString *, OneMacosAppCommandBinding *> *shown)
{
  NSMutableArray<NSMenuItem *> *result = [NSMutableArray new];
  for (NSDictionary *item in items) {
    NSString *kind = item[@"kind"];
    if ([kind isEqualToString:@"separator"]) {
      [result addObject:NSMenuItem.separatorItem];
      continue;
    }
    NSString *label = item[@"label"];
    if ([kind isEqualToString:@"submenu"]) {
      NSMenuItem *parent = [[NSMenuItem alloc] initWithTitle:label action:nil keyEquivalent:@""];
      parent.submenu = [[NSMenu alloc] initWithTitle:label];
      for (NSMenuItem *child in OneMacosAppCommandMenuItems(item[@"items"], shown)) {
        [parent.submenu addItem:child];
      }
      [result addObject:parent];
      continue;
    }
    NSString *commandId = item[@"id"];
    OneMacosAppCommandBinding *binding = shown[commandId];
    if (!binding) {
      binding = [OneMacosAppCommandBinding new];
      binding.commandId = commandId;
    }
    [result addObject:OneMacosAppCommandItem(label, binding)];
  }
  return result;
}

static NSMutableArray<NSMenuItem *> *OneMacosInstalledAppCommandItems()
{
  static NSMutableArray<NSMenuItem *> *installed = [NSMutableArray new];
  return installed;
}

static BOOL OneMacosPerformControlTab(NSEvent *event)
{
  NSEventModifierFlags flags = event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagShift |
                                                      NSEventModifierFlagOption | NSEventModifierFlagControl);
  if (event.keyCode != kVK_Tab || !(flags & NSEventModifierFlagControl)) {
    return NO;
  }
  for (NSMenuItem *item in OneMacosInstalledAppCommandItems()) {
    OneMacosAppCommandBinding *binding = item.action == @selector(performAppCommand:) ? item.representedObject : nil;
    if ([binding.keyEquivalent isEqualToString:@"\t"] && binding.modifiers == flags &&
        [OneMacosAppCommandRouter.shared validateMenuItem:item]) {
      [item.menu performActionForItemAtIndex:[item.menu indexOfItem:item]];
      return YES;
    }
  }
  return NO;
}

static BOOL OneMacosInMainMenu(NSMenuItem *item)
{
  NSMenu *menu = item.menu;
  while (menu.supermenu) {
    menu = menu.supermenu;
  }
  return menu && menu == NSApp.mainMenu;
}

static void OneMacosApplyAppCommands(OneMacosAppCommandConfig *_Nullable config)
{
  NSMutableArray<NSMenuItem *> *installed = OneMacosInstalledAppCommandItems();
  for (NSMenuItem *item in installed) {
    [item.menu removeItem:item];
  }
  [installed removeAllObjects];
  if (!config) {
    return;
  }

  NSMenu *mainMenu = NSApp.mainMenu;
  if (!mainMenu) {
    mainMenu = [NSMenu new];
    NSApp.mainMenu = mainMenu;
  }

  // each menu item shows the first key of its command
  NSMutableDictionary<NSString *, OneMacosAppCommandBinding *> *shown = [NSMutableDictionary new];
  for (OneMacosAppCommandBinding *binding in config->_bindings) {
    if (!shown[binding.commandId]) {
      shown[binding.commandId] = binding;
    }
  }

  auto insert = ^(NSMenu *menu, NSInteger index, NSArray<NSMenuItem *> *items) {
    for (NSMenuItem *item in items) {
      [menu insertItem:item atIndex:index++];
      [installed addObject:item];
    }
  };

  // as in GPUI the first menu is the application menu; it takes the commands
  // after About, so Settings, Services, Hide and Quit stay below them
  NSMenu *applicationMenu = mainMenu.numberOfItems > 0 ? mainMenu.itemArray.firstObject.submenu : nil;
  NSInteger insertTopLevelAt = NSApp.windowsMenu ? [mainMenu indexOfItemWithSubmenu:NSApp.windowsMenu] : -1;
  if (insertTopLevelAt < 0) {
    insertTopLevelAt = mainMenu.numberOfItems;
  }

  for (size_t index = 0; index < config->_menus.count; index++) {
    NSDictionary *menu = config->_menus[index];
    NSString *label = menu[@"label"];
    NSMutableArray<NSMenuItem *> *items = [OneMacosAppCommandMenuItems(menu[@"items"], shown) mutableCopy];
    NSMenu *existing = nil;
    if (index == 0) {
      existing = applicationMenu;
    } else {
      for (NSInteger top = 1; top < mainMenu.numberOfItems && !existing; top++) {
        NSMenuItem *item = [mainMenu itemAtIndex:top];
        if ([item.submenu.title isEqualToString:label]) {
          existing = item.submenu;
        }
      }
    }
    if (existing == applicationMenu && applicationMenu) {
      NSInteger about = [applicationMenu.itemArray indexOfObjectPassingTest:^BOOL(NSMenuItem *item, NSUInteger, BOOL *) {
        return item.separatorItem;
      }];
      [items addObject:NSMenuItem.separatorItem];
      insert(applicationMenu, about == NSNotFound ? 0 : about + 1, items);
    } else if (existing) {
      [items insertObject:NSMenuItem.separatorItem atIndex:0];
      insert(existing, existing.numberOfItems, items);
    } else {
      NSMenuItem *top = [[NSMenuItem alloc] initWithTitle:label action:nil keyEquivalent:@""];
      top.submenu = [[NSMenu alloc] initWithTitle:label];
      for (NSMenuItem *item in items) {
        [top.submenu addItem:item];
      }
      insert(mainMenu, insertTopLevelAt++, @[ top ]);
    }
  }

  // every key also gets a hidden item at the top of the menu bar, which AppKit
  // searches first, so a binding wins over a standard item with the same key
  NSMenu *hiddenMenu = applicationMenu;
  if (!hiddenMenu) {
    NSMenuItem *top = [NSMenuItem new];
    top.submenu = [NSMenu new];
    top.hidden = YES;
    insert(mainMenu, 0, @[ top ]);
    hiddenMenu = top.submenu;
  }
  NSMutableArray<NSMenuItem *> *hidden = [NSMutableArray new];
  for (OneMacosAppCommandBinding *binding in config->_bindings) {
    NSMenuItem *item = OneMacosAppCommandItem(binding.commandId, binding);
    item.hidden = YES;
    item.allowsKeyEquivalentWhenHidden = YES;
    [hidden addObject:item];
  }
  insert(hiddenMenu, 0, hidden);
}

void OneMacosUpdateAppCommands(void)
{
  NSCAssert(NSThread.isMainThread, @"update app commands on the main thread");
  static OneMacosAppCommandConfig *shown;
  OneMacosAppCommandConfig *config = [OneMacosCurrentAppCommandTarget() oneMacosAppCommandConfig];
  BOOL attached = YES;
  for (NSMenuItem *item in OneMacosInstalledAppCommandItems()) {
    attached = attached && OneMacosInMainMenu(item);
  }
  // SwiftUI rebuilds the menus it owns, such as the application and View
  // menus, as scenes and windows change, so this also restores detached items
  if (config != shown || !attached) {
    shown = config;
    OneMacosApplyAppCommands(config);
  }
  OneMacosAppCommandsDirty = NO;
  OneMacosLastCommandKeyWindow = NSApp.keyWindow;
  OneMacosLastCommandMainWindow = NSApp.mainWindow;
}

NSString *OneMacosKeyEquivalent(NSString *key)
{
  if (key.length == 1) {
    return key;
  }
  const unichar named = namedKey(key.lowercaseString.UTF8String ?: "");
  return named ? [NSString stringWithCharacters:&named length:1] : @"";
}
