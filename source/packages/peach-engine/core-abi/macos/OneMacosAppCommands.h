#pragma once

#import <AppKit/AppKit.h>

#include <string>

NS_ASSUME_NONNULL_BEGIN

// building the validated menu config touches no AppKit state
@interface OneMacosAppCommandConfig : NSObject
@property (nonatomic, readonly) NSSet<NSString *> *commandIds;
@end

// a menu key equivalent for a shortcut key: one character, or a named key such as `left`,
// `enter` or `f5`; empty for a key AppKit menus cannot bind
NSString *OneMacosKeyEquivalent(NSString *key);

// nil, with `error` set, for a config the menu bar cannot represent
OneMacosAppCommandConfig *_Nullable OneMacosParseAppCommands(NSDictionary *config, std::string &error);

// A root view runs the commands its window's runtime configured.
@protocol OneMacosAppCommandTarget <NSObject>
- (nullable OneMacosAppCommandConfig *)oneMacosAppCommandConfig;
- (BOOL)oneMacosCanPerformAppCommand:(NSString *)commandId;
- (void)oneMacosPerformAppCommand:(NSString *)commandId;
@end

// main thread. Shows the commands of the current root, the key window's or else
// the frontmost one's, in the menu bar. Call it when a root's config changes;
// window changes and SwiftUI menu rebuilds are followed on their own. Every
// other menu item, such as Edit, Window and Services, stays in place.
void OneMacosUpdateAppCommands(void);

// main thread; the registry holds views weakly
void OneMacosRegisterAppCommandTarget(NSView<OneMacosAppCommandTarget> *view);

NS_ASSUME_NONNULL_END
