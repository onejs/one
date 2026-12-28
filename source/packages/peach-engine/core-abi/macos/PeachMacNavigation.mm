#import "PeachMacNavigation.h"
#import <objc/runtime.h>

using namespace peach_container;

using ItemKind = MacToolbarItem::Kind;

@interface PeachMacToolbarDefinition : NSObject {
@public
  MacToolbarItem item;
  std::optional<MacSearch> search;
  BOOL navigational, routerTabs, hidden;
}
@end
static void addMenuEntries(const std::vector<MenuElement>& entries, NSMenu* menu, id target, SEL action) {
  BOOL afterGroup = NO;
  for (const auto& entry : entries) {
    if (entry.attributes & MenuElement::kHidden) continue;
    const BOOL group = entry.menu && (entry.options & MenuElement::kDisplayInline);
    // an inline menu is a group within its parent, set off by separators
    if ((group || afterGroup) && menu.numberOfItems && !menu.itemArray.lastObject.separatorItem)
      [menu addItem:NSMenuItem.separatorItem];
    afterGroup = group;
    if (group) {
      if (!entry.title.empty()) [menu addItem:[NSMenuItem sectionHeaderWithTitle:MacRecordString(entry.title)]];
      addMenuEntries(entry.children, menu, target, action);
      continue;
    }
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:MacRecordString(entry.title) action:nil keyEquivalent:@""];
    if (entry.menu) item.submenu = PeachMacMenu(entry.children, target, action);
    else {
      item.target = target;
      item.action = action;
      item.representedObject = MacOptionalRecordString(entry.identifier);
      item.enabled = !(entry.attributes & MenuElement::kDisabled);
      if (entry.state == 1) item.state = NSControlStateValueOn;
      else if (entry.state == 2) item.state = NSControlStateValueMixed;
    }
    if (entry.subtitle) item.subtitle = MacRecordString(*entry.subtitle);
    if (entry.image && !entry.image->name.empty())
      item.image = [NSImage imageWithSystemSymbolName:MacRecordString(entry.image->name) accessibilityDescription:nil];
    [menu addItem:item];
  }
}

NSMenu* PeachMacMenu(const std::vector<MenuElement>& entries, id target, SEL action) {
  NSMenu* menu = [NSMenu new];
  menu.autoenablesItems = NO;
  addMenuEntries(entries, menu, target, action);
  return menu;
}

@implementation PeachMacToolbarDefinition
@end

@interface PeachMacRouteCommand : NSObject {
@public
  MacChrome spec;
}
@property(nonatomic, copy) void (^back)(void);
@property(nonatomic, copy) void (^activate)(void);
@property(nonatomic, weak) NSSplitView* splitView;
@property(nonatomic, copy) PeachMacContainerEmit emit;
@end
@implementation PeachMacRouteCommand
@end

@interface PeachMacRouteState : NSObject
@property(nonatomic, readonly) PeachMacRouteCommand* active;
@property(nonatomic, readonly) PeachMacRouteCommand* tabs;
@property(nonatomic, readonly) PeachMacRouteCommand* split;
@property(nonatomic, readonly, weak) NSView* splitScope;
@property(nonatomic, readonly) void (^back)(void);
- (instancetype)initWithRoot:(NSView*)root changed:(void (^)(void))changed;
- (void)update:(NSView*)scope spec:(const MacChrome*)spec back:(void (^)(void))back
    activate:(void (^)(void))activate splitView:(NSSplitView*)splitView emit:(PeachMacContainerEmit)emit;
- (void)applyWindowChrome;
- (void)close;
@end

@implementation PeachMacRouteState {
  __weak NSView* _root;
  NSMapTable<NSView*, PeachMacRouteCommand*>* _routes;
  __weak NSView* _activeScope;
  __weak NSView* _tabScope;
  __weak NSView* _splitScope;
  NSString* _baseTitle;
  NSString* _baseSubtitle;
  NSString* _lastTitle;
  NSString* _lastSubtitle;
  NSWindowTitleVisibility _baseTitleVisibility;
  BOOL _baseTitlebarTransparent;
  BOOL _setTitlebarTransparent;
  void (^_changed)(void);
}
- (instancetype)initWithRoot:(NSView*)root changed:(void (^)(void))changed {
  if ((self = [super init])) {
    _root = root;
    _routes = [NSMapTable weakToStrongObjectsMapTable]; _changed = [changed copy];
  }
  return self;
}
- (NSView*)splitScope { return _splitScope; }
- (void)applyWindowChrome {
  NSWindow* window = _root.window;
  if (!window) return;
  if (!_lastTitle || ![window.title isEqualToString:_lastTitle]) _baseTitle = window.title;
  if (!_lastSubtitle || ![window.subtitle isEqualToString:_lastSubtitle]) _baseSubtitle = window.subtitle;
  if (!_lastTitle) _baseTitleVisibility = window.titleVisibility;
  NSString* title = _active ? MacOptionalRecordString(_active->spec.title) : nil;
  NSString* subtitle = _active ? MacOptionalRecordString(_active->spec.subtitle) : nil;
  if (title || subtitle || _lastTitle) {
    NSString* nextTitle = title ?: _baseTitle;
    NSString* nextSubtitle = subtitle ?: (title ? @"" : _baseSubtitle);
    const BOOL titleChanged = ![window.title isEqualToString:nextTitle ?: @""];
    const BOOL subtitleChanged = ![window.subtitle isEqualToString:nextSubtitle ?: @""];
    const NSWindowTitleVisibility nextVisibility = title ? NSWindowTitleVisible : _baseTitleVisibility;
    const BOOL visibilityChanged = window.titleVisibility != nextVisibility;
    if (titleChanged || subtitleChanged || visibilityChanged) {
      [NSAnimationContext beginGrouping];
      NSAnimationContext.currentContext.duration = 0;
      NSAnimationContext.currentContext.allowsImplicitAnimation = NO;
      if (titleChanged) window.title = nextTitle ?: @"";
      if (subtitleChanged) window.subtitle = nextSubtitle ?: @"";
      if (visibilityChanged) window.titleVisibility = nextVisibility;
      [NSAnimationContext endGrouping];
    }
    _lastTitle = title || subtitle ? window.title : nil;
    _lastSubtitle = title || subtitle ? window.subtitle : nil;
  }
  const BOOL transparent = _active && _active->spec.headerTransparent;
  if (transparent != _setTitlebarTransparent) {
    if (transparent) _baseTitlebarTransparent = window.titlebarAppearsTransparent;
    window.titlebarAppearsTransparent = transparent || _baseTitlebarTransparent;
    _setTitlebarTransparent = transparent;
  }
}
- (void)update:(NSView*)scope spec:(const MacChrome*)spec back:(void (^)(void))back
    activate:(void (^)(void))activate splitView:(NSSplitView*)splitView emit:(PeachMacContainerEmit)emit {
  PeachMacRouteCommand* route = nil;
  BOOL updated = NO;
  if (spec) {
    route = [_routes objectForKey:scope];
    if (!route) { route = [PeachMacRouteCommand new]; [_routes setObject:route forKey:scope]; }
    updated = route->spec != *spec || route.back != back;
    if (updated) route->spec = *spec;
    route.back = back;
    route.activate = activate;
    route.splitView = splitView;
    route.emit = emit;
  } else if (scope) [_routes removeObjectForKey:scope];
  NSView* active = nil;
  NSView* tabs = nil;
  NSView* split = nil;
  NSUInteger depth = 0, tabDepth = 0, splitDepth = 0;
  for (NSView* candidate in _routes.keyEnumerator) {
    if (!candidate.window || candidate.window != _root.window || candidate.hiddenOrHasHiddenAncestor) continue;
    NSUInteger count = 0;
    NSView* ancestor = candidate;
    while (ancestor && ancestor != _root) { ++count; ancestor = ancestor.superview; }
    if (ancestor != _root) continue;
    PeachMacRouteCommand* command = [_routes objectForKey:candidate];
    if (command->spec.role == MacChrome::Role::split) {
      if (count >= splitDepth) { split = candidate; splitDepth = count; }
    } else if (command->spec.role == MacChrome::Role::tabs) {
      if (count >= tabDepth) { tabs = candidate; tabDepth = count; }
    } else if (count >= depth) { active = candidate; depth = count; }
  }
  PeachMacRouteCommand* selected = active ? [_routes objectForKey:active] : nil;
  void (^activeBack)(void) = nil;
  if (selected && !selected->spec.headerHidden && selected->spec.backVisible) {
    for (NSView* ancestor = active; ancestor && !activeBack; ancestor = ancestor.superview)
      activeBack = [_routes objectForKey:ancestor].back;
  }
  if (_activeScope == active && _tabScope == tabs && _splitScope == split && _back == activeBack &&
      !(updated && (scope == active || scope == tabs || scope == split))) return;
  const BOOL splitChanged = _splitScope != split;
  _activeScope = active;
  _tabScope = tabs;
  _splitScope = split;
  _split = split ? [_routes objectForKey:split] : nil;
  _active = selected;
  _tabs = tabs ? [_routes objectForKey:tabs] : nil;
  _back = activeBack;
  // promote the newly visible split before the toolbar refreshes its tracking separator
  if (splitChanged && _split.activate) _split.activate();
  if (_changed) _changed();
  else [self applyWindowChrome];
}
- (void)close {
  _changed = nil;
  [_routes removeAllObjects];
  _active = nil;
  _tabs = nil;
  _split = nil;
  _back = nil;
  if (_lastTitle && [_root.window.title isEqualToString:_lastTitle]) {
    _root.window.title = _baseTitle ?: @"";
    _root.window.subtitle = _baseSubtitle ?: @"";
    _root.window.titleVisibility = _baseTitleVisibility;
  }
  if (_setTitlebarTransparent) _root.window.titlebarAppearsTransparent = _baseTitlebarTransparent;
}
@end

@interface PeachMacWindowToolbar : NSObject <NSToolbarDelegate, NSToolbarItemValidation, NSSearchFieldDelegate, NSMenuDelegate>
- (instancetype)initWithRoot:(NSView*)root;
- (void)update;
- (void)beginUpdates;
- (void)endUpdates;
- (void)rebindSidebarTrackingSeparator;
- (void)searchCommand:(const MacSearchCommand&)command;
@property(nonatomic) BOOL routerToolbarDisabled;
@property(nonatomic, readonly) PeachMacRouteState* navigation;
@property(nonatomic, copy) NSImage* (^nodeImage)(uint64_t node);
@end

@implementation PeachMacWindowToolbar {
  __weak NSWindow* _window;
  __weak NSView* _root;
  NSToolbar* _toolbar;
  NSToolbar* _previousToolbar;
  NSArray<NSToolbarItemIdentifier>* _identifiers;
  NSDictionary<NSString*, PeachMacToolbarDefinition*>* _definitions;
  NSMutableSet<NSString*>* _dirtyMenus;
  __weak NSView* _trackedSplitScope;
  NSUInteger _batchDepth;
  BOOL _needsUpdate;
  BOOL _rebindTrackingSeparator;
}
static NSString* const backIdentifier = @"One.Navigation.Back";
static char toolbarMenuIdKey;

- (instancetype)initWithRoot:(NSView*)root {
  if ((self = [super init])) {
    _root = root;
    _dirtyMenus = [NSMutableSet set];
    __weak PeachMacWindowToolbar* weak = self;
    _navigation = [[PeachMacRouteState alloc] initWithRoot:root changed:^{ [weak update]; }];
  }
  return self;
}

- (void)detach {
  if (_toolbar && _window.toolbar == _toolbar) _window.toolbar = _previousToolbar;
  _toolbar = nil;
  _previousToolbar = nil;
  _identifiers = nil;
  _definitions = nil;
  [_dirtyMenus removeAllObjects];
  _trackedSplitScope = nil;
}

- (NSArray<NSToolbarItemIdentifier>*)toolbarDefaultItemIdentifiers:(NSToolbar*)toolbar {
  return _identifiers ?: @[];
}
- (NSArray<NSToolbarItemIdentifier>*)toolbarAllowedItemIdentifiers:(NSToolbar*)toolbar {
  return _identifiers ?: @[];
}
static BOOL toolbarGroupStructureEqual(const MacToolbarItem& current, const MacToolbarItem& previous) {
  if (current.items.size() != previous.items.size()) return NO;
  for (size_t index = 0; index < current.items.size(); ++index) {
    const auto& left = current.items[index];
    const auto& right = previous.items[index];
    if (left.id != right.id || left.label != right.label || left.image != right.image || left.iconNode != right.iconNode)
      return NO;
  }
  return YES;
}

static NSImage* toolbarImage(const MacToolbarChoice& choice, NSString* label, NSImage* (^nodeImage)(uint64_t)) {
  if (choice.iconNode) {
    NSImage* image = nodeImage(uint64_t(*choice.iconNode));
    image.accessibilityDescription = label;
    return image;
  }
  NSString* symbol = MacOptionalRecordString(choice.image);
  return symbol.length ? [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:label] : nil;
}

static NSItemBadge* toolbarBadge(const MacToolbarChoice& choice) API_AVAILABLE(macos(26.0)) {
  NSString* text = MacOptionalRecordString(choice.badgeText);
  if (text.length) return [NSItemBadge badgeWithText:text];
  if (choice.badgeCount && *choice.badgeCount >= 1 && *choice.badgeCount < double(NSIntegerMax))
    return [NSItemBadge badgeWithCount:NSInteger(*choice.badgeCount)];
  return nil;
}

static void applyToolbarGroupBadges(NSToolbarItemGroup* group, const MacToolbarItem& current, const MacToolbarItem* previous) {
  if (@available(macOS 26.0, *)) {
    NSArray<NSToolbarItem*>* nativeItems = group.subitems;
    const size_t count = std::min(nativeItems.count, current.items.size());
    for (size_t index = 0; index < count; ++index) {
      const auto& choice = current.items[index];
      if (previous && index < previous->items.size()) {
        const auto& old = previous->items[index];
        if (choice.badgeText == old.badgeText && choice.badgeCount == old.badgeCount) continue;
      }
      nativeItems[index].badge = toolbarBadge(choice);
    }
  }
}

- (NSToolbarItem*)toolbar:(NSToolbar*)toolbar itemForItemIdentifier:(NSToolbarItemIdentifier)identifier willBeInsertedIntoToolbar:(BOOL)inserted {
  if ([identifier isEqualToString:NSToolbarFlexibleSpaceItemIdentifier] ||
      [identifier isEqualToString:NSToolbarSpaceItemIdentifier]) return nil;
  PeachMacToolbarDefinition* definition = _definitions[identifier];
  if (!definition) return [[NSToolbarItem alloc] initWithItemIdentifier:identifier];
  const auto& data = definition->item;
  if (data.kind == ItemKind::group) {
    NSMutableArray<NSImage*>* images = [NSMutableArray arrayWithCapacity:data.items.size()];
    NSMutableArray<NSString*>* labels = [NSMutableArray arrayWithCapacity:data.items.size()];
    for (const auto& entry : data.items) {
      NSString* label = MacRecordString(entry.label);
      NSImage* image = toolbarImage(entry, label, _nodeImage);
      if (image) [images addObject:image];
      [labels addObject:label];
    }
    NSToolbarItemGroup* group = images.count == labels.count
      ? [NSToolbarItemGroup groupWithItemIdentifier:identifier images:images
          selectionMode:NSToolbarItemGroupSelectionModeSelectOne labels:labels target:self
          action:@selector(performToolbarGroupCommand:)]
      : [NSToolbarItemGroup groupWithItemIdentifier:identifier titles:labels
          selectionMode:NSToolbarItemGroupSelectionModeSelectOne labels:labels target:self
          action:@selector(performToolbarGroupCommand:)];
    if (definition->hidden) group.hidden = YES;
    group.bordered = YES;
    group.controlRepresentation = NSToolbarItemGroupControlRepresentationAutomatic;
    if (@available(macOS 27.0, *))
      group.role = definition->routerTabs ? NSToolbarItemGroupRoleTabs : NSToolbarItemGroupRoleValueSelection;
    if (data.selectedIndex >= 0 && data.selectedIndex < data.items.size())
      group.selectedIndex = NSInteger(data.selectedIndex);
    for (NSUInteger index = 0; index < MIN(group.subitems.count, labels.count); ++index)
      group.subitems[index].toolTip = labels[index];
    applyToolbarGroupBadges(group, data, nullptr);
    return group;
  }
  if (definition->search) {
    const auto& search = *definition->search;
    NSSearchToolbarItem* item = [[NSSearchToolbarItem alloc] initWithItemIdentifier:identifier];
    item.label = @"Search";
    item.searchField.placeholderString = MacOptionalRecordString(search.placeholder);
    item.searchField.sendsSearchStringImmediately = NO;
    item.searchField.sendsWholeSearchString = YES;
    item.searchField.delegate = self;
    item.searchField.target = self;
    item.searchField.action = @selector(submitSearch:);
    if (search.autoFocus) {
      __weak NSSearchToolbarItem* weak = item;
      dispatch_async(dispatch_get_main_queue(), ^{ [weak beginSearchInteraction]; });
    }
    return item;
  }
  NSMenuToolbarItem* menuItem = data.kind == ItemKind::menu
    ? [[NSMenuToolbarItem alloc] initWithItemIdentifier:identifier] : nil;
  NSToolbarItem* item = menuItem ?: [[NSToolbarItem alloc] initWithItemIdentifier:identifier];
  item.target = self;
  if (menuItem) {
    // populate toolbar menus lazily when opened so route switches skip NSMenu rebuilds and toolbar relayouts
    NSMenu* menu = [NSMenu new];
    menu.autoenablesItems = NO;
    menu.delegate = self;
    objc_setAssociatedObject(menu, &toolbarMenuIdKey, identifier, OBJC_ASSOCIATION_COPY_NONATOMIC);
    [_dirtyMenus addObject:identifier];
    menuItem.menu = menu;
  } else item.action = @selector(performToolbarCommand:);
  item.bordered = YES;
  NSString* label = MacRecordString(data.choice.label);
  item.label = label;
  item.paletteLabel = label;
  item.toolTip = MacOptionalRecordString(data.hint) ?: label;
  item.image = toolbarImage(data.choice, MacOptionalRecordString(data.accessibilityLabel) ?: label, _nodeImage);
  item.navigational = definition->navigational;
  if (@available(macOS 26.0, *)) item.badge = toolbarBadge(data.choice);
  item.enabled = [self validateToolbarItem:item];
  return item;
}
- (void)menuNeedsUpdate:(NSMenu*)menu {
  NSString* identifier = objc_getAssociatedObject(menu, &toolbarMenuIdKey);
  if (!identifier || ![_dirtyMenus containsObject:identifier]) return;
  [_dirtyMenus removeObject:identifier];
  [menu removeAllItems];
  PeachMacToolbarDefinition* definition = _definitions[identifier];
  if (!definition) return;
  // the toolbar pull-down reserves its first item for the button title
  [menu addItemWithTitle:MacRecordString(definition->item.choice.label) action:nil keyEquivalent:@""].hidden = YES;
  addMenuEntries(definition->item.menu, menu, self, @selector(performMenuCommand:));
}
- (void)emit:(NSString*)event payload:(NSDictionary*)payload {
  NSString* identifier = payload[@"id"];
  PeachMacContainerEmit emit = [identifier hasPrefix:@"sidebar."] ? _navigation.split.emit : _navigation.active.emit;
  if (emit) dispatch_async(dispatch_get_main_queue(), ^{ emit(event, payload); });
}
- (void)performMenuCommand:(NSMenuItem*)item {
  if (item.representedObject) [self emit:@"toolbarAction" payload:@{@"id": item.representedObject}];
}
- (void)emitSearch:(NSString*)event field:(NSSearchField*)field {
  [self emit:@"search" payload:@{@"event": event, @"text": field.stringValue}];
}
- (void)submitSearch:(NSSearchField*)field {
  [self emitSearch:@"onSearchButtonPress" field:field];
}
- (void)controlTextDidBeginEditing:(NSNotification*)notification {
  [self emitSearch:@"onFocus" field:notification.object];
}
- (void)controlTextDidChange:(NSNotification*)notification {
  [self emitSearch:@"onChangeText" field:notification.object];
}
- (void)controlTextDidEndEditing:(NSNotification*)notification {
  [self emitSearch:@"onBlur" field:notification.object];
}
- (void)searchFieldDidStartSearching:(NSSearchField*)field {
  [self emitSearch:@"onOpen" field:field];
}
- (void)searchFieldDidEndSearching:(NSSearchField*)field {
  [self emitSearch:@"onClose" field:field];
}
- (void)searchCommand:(const MacSearchCommand&)command {
  NSSearchToolbarItem* item = nil;
  for (NSToolbarItem* candidate in _toolbar.items)
    if ([candidate isKindOfClass:NSSearchToolbarItem.class]) item = (NSSearchToolbarItem*)candidate;
  if (!item) return;
  switch (command.kind) {
    case MacSearchCommand::Kind::focus: [item beginSearchInteraction]; break;
    case MacSearchCommand::Kind::blur: [item endSearchInteraction]; break;
    case MacSearchCommand::Kind::setText: item.searchField.stringValue = MacRecordString(command.text); break;
    case MacSearchCommand::Kind::cancel:
      item.searchField.stringValue = @"";
      [item endSearchInteraction];
      [self emitSearch:@"onCancelButtonPress" field:item.searchField];
      break;
    case MacSearchCommand::Kind::showCancel:
      [(NSSearchFieldCell*)item.searchField.cell resetCancelButtonCell];
      break;
    case MacSearchCommand::Kind::hideCancel:
      ((NSSearchFieldCell*)item.searchField.cell).cancelButtonCell = nil;
      break;
  }
}
- (void)performToolbarCommand:(NSToolbarItem*)item {
  if ([item.itemIdentifier isEqualToString:backIdentifier]) {
    void (^back)(void) = _navigation.back;
    if (back) back();
    return;
  }
  PeachMacToolbarDefinition* definition = _definitions[item.itemIdentifier];
  if (definition && !definition->item.choice.disabled)
    [self emit:@"toolbarAction" payload:@{@"id": MacRecordString(definition->item.choice.id)}];
}
- (void)performToolbarGroupCommand:(NSToolbarItemGroup*)group {
  PeachMacToolbarDefinition* definition = _definitions[group.itemIdentifier];
  const NSInteger index = group.selectedIndex;
  if (!definition || index < 0 || size_t(index) >= definition->item.items.size()) return;
  const auto& choice = definition->item.items[size_t(index)];
  NSString* commandId = MacRecordString(choice.id);
  const NSInteger selected = NSInteger(definition->item.selectedIndex);
  if (!definition->routerTabs && selected != index) group.selectedIndex = selected;
  if (definition->routerTabs) {
    PeachMacContainerEmit emit = _navigation.tabs.emit;
    if (emit) dispatch_async(dispatch_get_main_queue(), ^{ emit(@"tabPress", @{@"id": commandId}); });
  } else if (!choice.disabled)
    [self emit:@"toolbarAction" payload:@{@"id": commandId}];
}
- (BOOL)validateToolbarItem:(NSToolbarItem*)item {
  if ([item.itemIdentifier isEqualToString:backIdentifier]) return _navigation.back != nil;
  PeachMacToolbarDefinition* definition = _definitions[item.itemIdentifier];
  return !definition || definition->item.kind == ItemKind::group || !definition->item.choice.disabled;
}
- (void)beginUpdates {
  ++_batchDepth;
}
- (void)endUpdates {
  if (_batchDepth == 0) return;
  if (--_batchDepth == 0 && _needsUpdate) {
    _needsUpdate = NO;
    [self update];
  }
}
- (void)rebindSidebarTrackingSeparator {
  if (_trackedSplitScope == _navigation.splitScope) return;
  _rebindTrackingSeparator = YES;
  [self update];
}
- (void)update {
  if (_batchDepth > 0) {
    _needsUpdate = YES;
    return;
  }
  [_navigation applyWindowChrome];
  NSWindow* window = _root.window;
  if (_window != window) {
    [self detach];
    _window = window;
  }
  const MacChrome empty;
  PeachMacRouteCommand* active = self.routerToolbarDisabled ? nil : _navigation.active;
  PeachMacRouteCommand* tabHost = self.routerToolbarDisabled ? nil : _navigation.tabs;
  PeachMacRouteCommand* split = self.routerToolbarDisabled ? nil : _navigation.split;
  const auto& route = active ? active->spec : empty;
  const auto& tabs = tabHost ? tabHost->spec : empty;
  const BOOL toggleSidebar = split != nil || tabs.toggleSidebar;
  const BOOL sidebarCollapsed = split ? split->spec.sidebarCollapsed : tabs.sidebarCollapsed;
  const bool visibleTabs = tabs.tabs && !tabs.tabsHidden;
  const BOOL back = active && _navigation.back;
  if (!window || (!back && route.left.empty() && route.right.empty() && !route.search && !visibleTabs && !toggleSidebar)) {
    [self detach];
    return;
  }
  NSMutableArray<NSToolbarItemIdentifier>* identifiers = [NSMutableArray array];
  NSMutableDictionary<NSString*, PeachMacToolbarDefinition*>* definitions = [NSMutableDictionary dictionary];
  auto appendRouteItems = [&](const std::vector<MacToolbarItem>& items, BOOL navigational) {
    for (const auto& item : items) {
      if (item.kind == ItemKind::space) {
        [identifiers addObject:NSToolbarSpaceItemIdentifier];
        continue;
      }
      if (item.kind == ItemKind::flexibleSpace) {
        [identifiers addObject:NSToolbarFlexibleSpaceItemIdentifier];
        continue;
      }
      NSString* identifier = [@"One.Navigation." stringByAppendingString:MacRecordString(item.choice.id)];
      PeachMacToolbarDefinition* definition = [PeachMacToolbarDefinition new];
      definition->item = item;
      definition->navigational = navigational;
      [identifiers addObject:identifier];
      definitions[identifier] = definition;
    }
  };
  if (toggleSidebar) {
    [identifiers addObject:NSToolbarToggleSidebarItemIdentifier];
    if (!sidebarCollapsed) {
      if (split) appendRouteItems(split->spec.left, NO);
      [identifiers addObject:NSToolbarSidebarTrackingSeparatorItemIdentifier];
    }
  }
  if (back) {
    [identifiers addObject:backIdentifier];
    PeachMacToolbarDefinition* definition = [PeachMacToolbarDefinition new];
    definition->item.choice.label = "Back";
    definition->item.choice.image = "chevron.left";
    definition->navigational = YES;
    definitions[backIdentifier] = definition;
  }
  appendRouteItems(route.left, YES);
  if (!route.left.empty() || !route.right.empty() || route.search || visibleTabs)
    [identifiers addObject:NSToolbarFlexibleSpaceItemIdentifier];
  if (visibleTabs) {
    NSString* identifier = @"One.Navigation.Tabs";
    PeachMacToolbarDefinition* definition = [PeachMacToolbarDefinition new];
    definition->item = *tabs.tabs;
    definition->routerTabs = YES;
    definition->hidden = NO;
    definitions[identifier] = definition;
    [identifiers addObject:identifier];
  }
  appendRouteItems(route.right, NO);
  if (route.search) {
    NSString* identifier = [@"One.Navigation.Search." stringByAppendingString:MacRecordString(route.search->key)];
    PeachMacToolbarDefinition* definition = [PeachMacToolbarDefinition new];
    definition->search = route.search;
    definitions[identifier] = definition;
    [identifiers addObject:identifier];
  }
  auto previous = _definitions;
  _definitions = definitions;
  _identifiers = identifiers;
  if (!_toolbar) {
    _previousToolbar = window.toolbar;
    _trackedSplitScope = _navigation.splitScope;
    // attach once with all default identifiers ready so AppKit builds and lays out the toolbar in a single pass
    _toolbar = [[NSToolbar alloc] initWithIdentifier:[@"One.Navigation." stringByAppendingString:NSUUID.UUID.UUIDString]];
    _toolbar.delegate = self;
    _toolbar.displayMode = NSToolbarDisplayModeIconOnly;
    _toolbar.allowsUserCustomization = NO;
    _window.toolbar = _toolbar;
    return;
  }
  if (_window.toolbar != _toolbar) _window.toolbar = _toolbar;
  NSView* splitScope = _navigation.splitScope;
  const BOOL shouldRebind = _rebindTrackingSeparator && _trackedSplitScope != splitScope;
  _rebindTrackingSeparator = NO;
  if (shouldRebind) {
    _trackedSplitScope = splitScope;
    NSSplitView* activeSplitView = _navigation.split.splitView;
    NSArray<NSToolbarItem*>* currentItems = _toolbar.items;
    for (NSUInteger index = currentItems.count; index > 0; --index) {
      NSToolbarItem* item = currentItems[index - 1];
      if ([item.itemIdentifier isEqualToString:NSToolbarSidebarTrackingSeparatorItemIdentifier]) {
        if (activeSplitView && [item isKindOfClass:NSTrackingSeparatorToolbarItem.class]) {
          ((NSTrackingSeparatorToolbarItem*)item).splitView = activeSplitView;
        } else {
          [_toolbar removeItemAtIndex:(NSInteger)index - 1];
        }
      }
    }
  }
  NSArray<NSToolbarItem*>* existingItems = _toolbar.items;
  if (![[existingItems valueForKey:@"itemIdentifier"] isEqual:identifiers]) {
    // snap toolbar items with the route switch so macOS does not animate item insertions across frames
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* context) {
      context.duration = 0;
      context.allowsImplicitAnimation = NO;
      NSCountedSet<NSToolbarItemIdentifier>* remaining = [[NSCountedSet alloc] initWithArray:identifiers];
      for (NSUInteger index = existingItems.count; index > 0; --index) {
        NSToolbarItemIdentifier identifier = existingItems[index - 1].itemIdentifier;
        if ([remaining countForObject:identifier]) [remaining removeObject:identifier];
        else [_toolbar removeItemAtIndex:(NSInteger)index - 1];
      }
      for (NSUInteger index = 0; index < identifiers.count; ++index) {
        NSArray<NSToolbarItem*>* current = _toolbar.items;
        NSToolbarItemIdentifier identifier = identifiers[index];
        if (index < current.count && [current[index].itemIdentifier isEqualToString:identifier]) continue;
        for (NSUInteger from = index + 1; from < current.count; ++from) {
          if (![current[from].itemIdentifier isEqualToString:identifier]) continue;
          [_toolbar removeItemAtIndex:(NSInteger)from];
          break;
        }
        [_toolbar insertItemWithItemIdentifier:identifier atIndex:(NSInteger)index];
      }
    }];
  }
  for (NSToolbarItem* item in _toolbar.items) {
    PeachMacToolbarDefinition* definition = definitions[item.itemIdentifier];
    if (!definition || [existingItems indexOfObjectIdenticalTo:item] == NSNotFound) continue;
    PeachMacToolbarDefinition* old = previous[item.itemIdentifier];
    const auto& current = definition->item;
    const MacToolbarItem emptyItem;
    const auto& prior = old ? old->item : emptyItem;
    if (definition->search && [item isKindOfClass:NSSearchToolbarItem.class]) {
      ((NSSearchToolbarItem*)item).searchField.placeholderString = MacOptionalRecordString(definition->search->placeholder);
      continue;
    }
    if ([item isKindOfClass:NSMenuToolbarItem.class] && current.menu != prior.menu)
      [_dirtyMenus addObject:item.itemIdentifier];
    if (current.kind == ItemKind::group && [item isKindOfClass:NSToolbarItemGroup.class]) {
      NSToolbarItemGroup* group = (NSToolbarItemGroup*)item;
      if (!old || definition->routerTabs != old->routerTabs || !toolbarGroupStructureEqual(current, prior)) {
        NSUInteger index = [_toolbar.items indexOfObject:item];
        if (index != NSNotFound) {
          [_toolbar removeItemAtIndex:(NSInteger)index];
          [_toolbar insertItemWithItemIdentifier:item.itemIdentifier atIndex:(NSInteger)index];
        }
        continue;
      }
      if (group.hidden != definition->hidden) group.hidden = definition->hidden;
      if (current.selectedIndex >= 0 && current.selectedIndex < current.items.size() &&
          group.selectedIndex != current.selectedIndex)
        group.selectedIndex = NSInteger(current.selectedIndex);
      applyToolbarGroupBadges(group, current, &prior);
      continue;
    }
    if (current.choice.label != prior.choice.label) {
      item.label = MacRecordString(current.choice.label);
      item.paletteLabel = item.label;
    }
    if (current.hint != prior.hint || current.choice.label != prior.choice.label)
      item.toolTip = MacOptionalRecordString(current.hint) ?: item.label;
    if (current.choice.image != prior.choice.image || current.choice.iconNode != prior.choice.iconNode ||
        current.accessibilityLabel != prior.accessibilityLabel)
      item.image = toolbarImage(current.choice, MacOptionalRecordString(current.accessibilityLabel) ?: item.label, _nodeImage);
    if (!old || definition->navigational != old->navigational)
      item.navigational = definition->navigational;
    if (@available(macOS 26.0, *)) {
      if (current.choice.badgeCount != prior.choice.badgeCount || current.choice.badgeText != prior.choice.badgeText)
        item.badge = toolbarBadge(current.choice);
    }
    const BOOL enabled = [self validateToolbarItem:item];
    if (item.isEnabled != enabled) item.enabled = enabled;
  }
}
- (void)dealloc {
  [_navigation close];
  [self detach];
}
@end

static PeachMacWindowToolbar* windowToolbar(NSView* root) {
  static char toolbarKey;
  PeachMacWindowToolbar* toolbar = objc_getAssociatedObject(root, &toolbarKey);
  if (!toolbar) {
    toolbar = [[PeachMacWindowToolbar alloc] initWithRoot:root];
    objc_setAssociatedObject(root, &toolbarKey, toolbar, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  return toolbar;
}

void peachMacSetRouterToolbarEnabled(NSView* root, BOOL enabled) {
  windowToolbar(root).routerToolbarDisabled = !enabled;
}

@implementation PeachMacNavigationChrome {
  __weak NSView* _root;
  NSMapTable<NSView*, NSView*>* _anchors;
}
- (instancetype)initWithRoot:(NSView*)root {
  if ((self = [super init])) {
    _root = root;
    _anchors = [NSMapTable weakToWeakObjectsMapTable];
  }
  return self;
}
- (void)update:(NSView*)scope spec:(const MacChrome*)spec back:(void (^)(void))back emit:(PeachMacContainerEmit)emit {
  [self update:scope spec:spec back:back activate:nil splitView:nil emit:emit];
}
- (void)update:(NSView*)scope spec:(const MacChrome*)spec back:(void (^)(void))back
    activate:(void (^)(void))activate splitView:(NSSplitView*)splitView emit:(PeachMacContainerEmit)emit {
  NSView* previous = [_anchors objectForKey:scope];
  NSWindow* window = scope.window;
  NSView* anchor = spec && window ? (window == _root.window ? _root : window.contentView) : nil;
  if (previous && previous != anchor) {
    [windowToolbar(previous).navigation update:scope spec:nullptr back:nil activate:nil splitView:nil emit:nil];
    [_anchors removeObjectForKey:scope];
  }
  if (anchor) {
    [_anchors setObject:anchor forKey:scope];
    windowToolbar(anchor).nodeImage = _nodeImage;
    [windowToolbar(anchor).navigation update:scope spec:spec back:back activate:activate splitView:splitView emit:emit];
  }
}
- (void)beginUpdates {
  if (_root.window) [windowToolbar(_root) beginUpdates];
}
- (void)endUpdates {
  if (_root.window) [windowToolbar(_root) endUpdates];
}
- (void)rebindSidebarTrackingSeparator {
  if (_root.window) [windowToolbar(_root) rebindSidebarTrackingSeparator];
}
- (void)refresh {
  if (_root.window) [windowToolbar(_root).navigation update:nil spec:nullptr back:nil activate:nil splitView:nil emit:nil];
}
- (void)searchCommand:(const MacSearchCommand&)command scope:(NSView*)scope {
  if (NSView* anchor = [_anchors objectForKey:scope]) [windowToolbar(anchor) searchCommand:command];
}
@end

@implementation PeachMacTabsChrome {
  PeachMacNavigationChrome* _chrome;
  MacChrome _spec;
  PeachMacContainerEmit _emit;
  __weak NSView* _scope;
  __weak NSWindow* _window;
  BOOL _dirty;
}
- (instancetype)initWithChrome:(PeachMacNavigationChrome*)chrome {
  if ((self = [super init])) _chrome = chrome;
  return self;
}
- (void)configure:(const MacChrome&)spec emit:(PeachMacContainerEmit)emit {
  _spec = spec;
  _emit = emit;
  _dirty = YES;
}
- (BOOL)ownsScreenNode:(uint64_t)node {
  return std::find(_spec.screenNodes.begin(), _spec.screenNodes.end(), node) != _spec.screenNodes.end();
}
- (BOOL)applyVisibilityInViews:(NSDictionary<NSNumber*, NSView*>*)views {
  BOOL visibilityChanged = NO;
  for (uint64_t screenNode : _spec.screenNodes) {
    NSView* view = views[@(screenNode)];
    if (!view) continue;
    const BOOL shouldHide = screenNode != _spec.activeScreenNode;
    if (view.hidden != shouldHide) {
      view.hidden = shouldHide;
      visibilityChanged = YES;
    }
  }
  return visibilityChanged;
}
- (void)mountChromeIn:(NSView*)scope visibilityChanged:(BOOL)visibilityChanged {
  if (_scope && _scope != scope) [_chrome update:_scope spec:nullptr back:nil emit:nil];
  const BOOL scopeChanged = _scope != scope;
  _scope = scope;
  NSWindow* window = scope.window;
  if (scope && (_dirty || scopeChanged || _window != window || visibilityChanged)) {
    _dirty = NO;
    _window = window;
    [_chrome update:scope spec:&_spec back:nil emit:_emit];
  }
}
- (BOOL)mountIn:(NSView*)scope views:(NSDictionary<NSNumber*, NSView*>*)views {
  const BOOL visibilityChanged = [self applyVisibilityInViews:views];
  [self mountChromeIn:scope visibilityChanged:visibilityChanged];
  return visibilityChanged;
}
- (void)close {
  if (_scope) [_chrome update:_scope spec:nullptr back:nil emit:nil];
  _scope = nil;
  _window = nil;
  _dirty = NO;
}
@end

@implementation PeachMacNavigation {
  NSViewController* _controller;
  __weak NSWindow* _window;
  NSMutableDictionary<NSString*, NSViewController*>* _routes;
  NSViewController* _selected;
  PeachMacNavigationChrome* _chrome;
  void (^_backAction)(void);
  MacStack _spec;
  MacChrome _selectedChrome;
  NSArray<NSString*>* _keys;
  PeachMacContainerEmit _emit;
  BOOL _dirty;
}
- (instancetype)initWithChrome:(PeachMacNavigationChrome*)chrome {
  if ((self = [super init])) {
    NSAssert(chrome, @"navigation requires the native window command provider");
    _chrome = chrome;
    _routes = [NSMutableDictionary dictionary];
    _controller = [NSViewController new];
    __weak PeachMacNavigation* weak = self;
    _backAction = ^{ [weak back:nil]; };
  }
  return self;
}
- (void)configure:(const MacStack&)spec emit:(PeachMacContainerEmit)emit {
  _spec = spec;
  _emit = emit;
  _dirty = YES;
}
- (void)searchCommand:(const MacSearchCommand&)command {
  if (NSView* host = _controller.viewIfLoaded) [_chrome searchCommand:command scope:host];
}
- (void)send:(NSString*)event key:(NSString*)key closing:(BOOL)closing {
  PeachMacContainerEmit emit = _emit;
  if (emit) dispatch_async(dispatch_get_main_queue(), ^{ emit(event, @{@"key": key, @"closing": @(closing)}); });
}
- (void)back:(id)sender {
  if (_keys.count > 1) [self send:@"dismissed" key:_keys[_keys.count - 2] closing:YES];
}
- (void)layout {
  NSRect bounds = _controller.view.bounds;
  if (_selected && _chrome) {
    const BOOL hidden = _selectedChrome.headerHidden;
    const BOOL backVisible = _selectedChrome.backVisible;
    void (^back)(void) = nil;
    if (!hidden && backVisible && _keys.count > 1) back = _backAction;
    [_chrome update:_controller.view spec:&_selectedChrome back:back emit:_emit];
  }
  if (_selected) _selected.view.frame = bounds;
}
- (void)retire {
  for (NSString* key in _routes.allKeys) {
    NSViewController* route = _routes[key];
    if ([_keys containsObject:key] || route == _selected) continue;
    [route.view removeFromSuperview]; [route removeFromParentViewController];
    [_routes removeObjectForKey:key];
    [self send:@"retired" key:key closing:YES];
  }
}
- (void)mountIn:(NSView*)container views:(NSDictionary<NSNumber*, NSView*>*)views {
  if (!container) return;
  NSView* previous = _controller.viewIfLoaded;
  if (previous != container) {
    NSResponder* responder = container.nextResponder;
    while (responder && ![responder isKindOfClass:NSViewController.class]) responder = responder.nextResponder;
    if (!responder) return;
    if (previous) [_chrome update:previous spec:nullptr back:nil emit:nil];
    NSViewController* parent = static_cast<NSViewController*>(responder);
    const BOOL parentChanged = _controller.parentViewController != parent;
    if (parentChanged) [_controller removeFromParentViewController];
    _controller.view = container;
    if (parentChanged) [parent addChildViewController:_controller];
  }
  NSWindow* window = container.window;
  if (previous != container || _window != window) {
    _window = window;
    [self layout];
  }
  if (!_dirty) return;
  _dirty = NO;
  NSMutableArray<NSString*>* keys = [NSMutableArray array];
  for (const auto& spec : _spec.routes) {
    NSString* key = MacRecordString(spec.key);
    if (!_routes[key]) {
      NSViewController* route = [NSViewController new];
      route.view = views[@(spec.node)];
      NSAssert(route.view, @"navigation route must be mounted");
      route.view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
      [_controller addChildViewController:route];
      _routes[key] = route;
    }
    [keys addObject:key];
  }
  NSString* key = keys.lastObject;
  NSViewController* next = _routes[key];
  if (!next) return;
  NSString* previousKey = _keys.lastObject;
  _keys = keys;
  _selectedChrome = _spec.chrome;
  if (_selected == next) { [self layout]; [self retire]; return; }
  NSViewController* leaving = _selected;
  _selected = next;
  [self layout];
  [self send:@"transitionStart" key:key closing:NO];
  if (previousKey) [self send:@"transitionStart" key:previousKey closing:YES];
  // mac routes swap in place without horizontal slide transitions or blocking commands
  if (leaving) [leaving.view removeFromSuperview];
  [_controller.view addSubview:next.view];
  [self send:@"transitionEnd" key:key closing:NO];
  if (previousKey) [self send:@"transitionEnd" key:previousKey closing:YES];
  [self retire];
}
- (void)close {
  _emit = nil;
  if (NSView* host = _controller.viewIfLoaded) [_chrome update:host spec:nullptr back:nil emit:nil];
  _chrome = nil;
  for (NSViewController* route in _routes.allValues) [route.view removeFromSuperview];
  [_controller removeFromParentViewController];
}
- (void)dealloc { [self close]; }
@end
