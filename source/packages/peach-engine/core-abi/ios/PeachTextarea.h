#import "PeachContainer.h"
#include "../../native/core/containers/text_control_record.h"

@class PeachKeyboard;

void PeachRevealMultilineCaret(UITextView* view);

@interface PeachTextarea : NSObject <PeachContainer, UITextViewDelegate, UITextFieldDelegate>
- (instancetype)initWithKeyboard:(PeachKeyboard*)keyboard core:(peach_core*)core
                         surface:(peach_surface)surface
                            node:(peach_node)node multiline:(BOOL)multiline
                    requestMount:(void (^)(void))requestMount
                         catchUp:(void (^)(void))catchUp;
- (void)configureControl:(const peach_container::TextControl&)spec emit:(PeachContainerEmit)emit;
- (CGSize)sizeThatFits:(CGSize)proposal widthExact:(BOOL)widthExact;
@end
