#import <UIKit/UIKit.h>
#include "../peach_core_dom_text.h"

NS_ASSUME_NONNULL_BEGIN
@class PeachJSC;

// a paragraph's selection as this host applies it: 0 none, 1 a copy menu, 2 a range
// a range selection over the selectable paragraphs of one scope (peach_text_selection_scope),
// drawn by UIKit: a read-only UITextInput mounted over the scope carries UITextSelectionDisplayInteraction
// for the highlight and handles, UITextLoupeSession for the loupe, and UIEditMenuInteraction with a
// non-editable UITextInteraction for the menu and its system actions.
// a long press mounts it and it leaves when the selection ends, so at rest no paragraph holds a view or
// gesture for selection.
@interface PeachTextSelection : NSObject
- (instancetype)initWithRuntime:(PeachJSC*)runtime;
- (void)press:(UILongPressGestureRecognizer*)press paragraph:(peach_node)paragraph;
// selects within the text of `content` while a context menu shows `lifted`, a copy of it at any scale, from a
// window of its own above the menu. `dismiss` closes the menu
- (void)liftText:(peach_node)paragraph content:(UIView*)content lifted:(UIView*)lifted dismiss:(void (^)(void))dismiss;
// after a mount: ends the selection when its text changed, else follows the new geometry
- (void)mounted;
- (void)end;
@end

NS_ASSUME_NONNULL_END
