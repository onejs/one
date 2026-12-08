#pragma once
#import <AppKit/AppKit.h>
#include "PeachMacFont.h"
#include "../../native/core/peach_core_text.h"
#include "../peach_core_mount.h"
#include <span>

namespace peach_text { struct WordFadeSpan; }

NSAttributedString* PeachMacAttributedText(peach_core* core, const peach_text_record* record);

@interface PeachMacText : NSObject
- (instancetype)initWithCore:(peach_core*)core;
- (void)forget:(peach_node)node;
@end

@interface PeachMacParagraphLayer : CALayer
- (void)showSelection:(peach_node)node core:(peach_core*)core inView:(NSView*)view;
@property(nonatomic) peach_node peachNode;
@property(nonatomic) BOOL tableRowEmphasized;
- (void)update:(PeachMacText*)text record:(const peach_text_record*)record scale:(CGFloat)scale;
// text in an inline formatting context, which the core laid out and shaped
- (void)showInline:(const peach_mount_node&)node core:(peach_core*)core scale:(CGFloat)scale inView:(NSView*)view;
- (void)applyFades:(std::span<const peach_text::WordFadeSpan>)fades;
- (void)cancelFade;
@end

@interface PeachMacParagraph : NSView
- (void)update:(PeachMacText*)text record:(const peach_text_record*)record;
// text in an inline formatting context, which the core laid out and shaped
- (void)showInline:(const peach_mount_node&)node core:(peach_core*)core;
@end
