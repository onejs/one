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
// a node is a gesture node while it has a recognizer or a switch. visits each node whose
// membership may have changed since `revision`, or every member when `revision` is from no
// earlier call, and returns the revision to pass next time
- (uint64_t)gestureNodesSince:(uint64_t)revision visit:(void (^)(peach_node node, BOOL member))visit;
// whether gesture nodes or recognizer bindings changed since `revision`
- (BOOL)changedSinceGestureNodes:(uint64_t)revision;
- (void)synchronizeAfterLayout:(BOOL)layoutChanged;
@end

void PeachPrepareGestures(PeachJSC* runtime, JSGlobalContextRef context);
void PeachCloseGestures(PeachJSC* runtime);
void PeachBeginGestureEvent(void);
UIView<PeachInputRoot>* PeachInputRootOf(UIView* view);
void PeachDeliverViewTouches(UIView<PeachInputRoot>* root, peach_touch_phase phase, NSSet<UITouch*>* touches, UIEvent* event);
void PeachHighlightControl(UIControl* control, BOOL highlighted);
BOOL PeachContentOwnsPan(PeachInputView* view, UIGestureRecognizer* recognizer, uint8_t direction);
peach_node PeachRangeTextAtPoint(UIView* hitView, UIView* coordinateView, CGPoint point);
void PeachCancelTouchesInView(UIView<PeachInputRoot>* view);
void PeachCancelTouchesContainingView(UIView* view);
void PeachCancelAllTouchesContainingView(UIView* view);
BOOL PeachGestureCall(PeachJSC* runtime, JSContextRef context, size_t count,
    const JSValueRef* args, JSValueRef* exception, JSValueRef* result);
