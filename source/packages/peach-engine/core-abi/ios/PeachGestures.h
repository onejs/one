#import <UIKit/UIKit.h>
#import <JavaScriptCore/JavaScriptCore.h>
#import "PeachContainer.h"
#import "PeachReactViewController.h"
#include "../peach_core_gesture.h"
@class PeachJSC;
@class PeachMount;

@interface PeachProjectedInputView : PeachInputView <PeachInputProjection>
@property(nonatomic) peach_node inputOriginNode;
@end

@interface PeachGestures : NSObject
- (void)attachInput:(UIView*)root;
- (NSSet<NSNumber*>*)nodes;
- (void)synchronizeAfterLayout:(BOOL)layoutChanged;
@end

void PeachPrepareGestures(PeachJSC* runtime, JSGlobalContextRef context);
void PeachCloseGestures(PeachJSC* runtime);
void PeachBeginGestureEvent(void);
void PeachDeliverViewTouches(UIView<PeachInputRoot>* root, peach_touch_phase phase, NSSet<UITouch*>* touches, UIEvent* event);
void PeachHighlightControl(UIControl* control, BOOL highlighted);
BOOL PeachGestureOwnsDrag(PeachInputView* view, UIGestureRecognizer* recognizer);
peach_node PeachRangeTextAtPoint(UIView* hitView, UIView* coordinateView, CGPoint point);
void PeachCancelTouchesInView(UIView<PeachInputRoot>* view);
void PeachCancelTouchesContainingView(UIView* view);
void PeachCancelAllTouchesContainingView(UIView* view);
BOOL PeachGestureCall(PeachJSC* runtime, JSContextRef context, size_t count,
    const JSValueRef* args, JSValueRef* exception, JSValueRef* result);
