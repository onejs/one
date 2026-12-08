#import <UIKit/UIKit.h>
#import "PeachContainer.h"
#include "../../native/core/peach_core_text.h"

@class PeachText;
@class PeachKeyboard;

typedef void (^PeachTextInputEmit)(NSString* event, NSDictionary* payload);

// TextInput on a device: React Native's RCTUITextField and RCTUITextView driven as
// RCTTextInputComponentView drives them. multiline height is measured from the
// live editor while the core lays out its text root.
@interface PeachTextInput : NSObject
- (instancetype)initWithKeyboard:(PeachKeyboard*)keyboard;
@property(nonatomic) peach_core* core;
@property(nonatomic, weak) PeachText* text;
// a field became first responder or resigned it
@property(nonatomic, copy) void (^onNativeFocus)(peach_node node, BOOL focused);
- (void)configure:(peach_node)node props:(NSDictionary*)props emit:(PeachTextInputEmit)emit;
- (void)command:(peach_node)node name:(NSString*)name args:(NSArray*)args;
- (BOOL)holds:(peach_node)node;
- (BOOL)measureMultiline:(peach_node)node width:(CGFloat)width height:(double*)height;
// changes whenever a node gains or loses its input
- (UIView*)accessibilityView:(peach_node)node;
- (void)show:(UIView*)view node:(peach_node)node;
- (void)forget:(peach_node)node;
@end

@interface PeachInputAccessory : NSObject <PeachContainer>
- (instancetype)initWithInputs:(PeachTextInput*)inputs;
@end
