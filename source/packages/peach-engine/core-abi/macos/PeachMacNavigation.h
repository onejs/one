#pragma once
#import "PeachMac.h"
#include "../../native/core/containers/mac_record.h"

static inline NSString* MacRecordString(std::string_view text) {
  return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}
static inline NSString* MacOptionalRecordString(const std::optional<std::string>& text) {
  return text ? MacRecordString(*text) : nil;
}

typedef void (^PeachMacContainerEmit)(NSString*, NSDictionary*);

// an NSMenu for menu record entries; an action item sends action to target with its identifier
// as the item's representedObject
NSMenu* PeachMacMenu(const std::vector<peach_container::MenuElement>& entries, id target, SEL action);

@interface PeachMacNavigationChrome : NSObject
- (instancetype)initWithRoot:(NSView*)root;
// the template image a toolbar choice's icon node draws
@property(nonatomic, copy) NSImage* (^nodeImage)(uint64_t node);
- (void)update:(NSView*)scope spec:(const peach_container::MacChrome*)spec
    back:(void (^)(void))back emit:(PeachMacContainerEmit)emit;
- (void)update:(NSView*)scope spec:(const peach_container::MacChrome*)spec
    back:(void (^)(void))back activate:(void (^)(void))activate
    splitView:(NSSplitView*)splitView emit:(PeachMacContainerEmit)emit;
- (void)searchCommand:(const peach_container::MacSearchCommand&)command scope:(NSView*)scope;
- (void)beginUpdates;
- (void)endUpdates;
- (void)rebindSidebarTrackingSeparator;
- (void)refresh;
@end

void peachMacSetRouterToolbarEnabled(NSView* root, BOOL enabled);

@interface PeachMacNavigation : NSObject
- (instancetype)initWithChrome:(PeachMacNavigationChrome*)chrome;
- (void)configure:(const peach_container::MacStack&)spec emit:(PeachMacContainerEmit)emit;
- (void)searchCommand:(const peach_container::MacSearchCommand&)command;
- (void)mountIn:(NSView*)container views:(NSDictionary<NSNumber*, NSView*>*)views;
- (void)close;
@end

@interface PeachMacTabsChrome : NSObject
- (instancetype)initWithChrome:(PeachMacNavigationChrome*)chrome;
- (void)configure:(const peach_container::MacChrome&)spec emit:(PeachMacContainerEmit)emit;
- (BOOL)applyVisibilityInViews:(NSDictionary<NSNumber*, NSView*>*)views;
- (void)mountChromeIn:(NSView*)scope visibilityChanged:(BOOL)visibilityChanged;
- (BOOL)mountIn:(NSView*)scope views:(NSDictionary<NSNumber*, NSView*>*)views;
- (BOOL)ownsScreenNode:(uint64_t)node;
- (void)close;
@end
