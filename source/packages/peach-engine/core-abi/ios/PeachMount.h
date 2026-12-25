#include "../peach_core_leaf.h"
#include "../peach_core_closure.h"
#import <UIKit/UIKit.h>
#import <JavaScriptCore/JSObjectRef.h>
#import <IOSurface/IOSurfaceRef.h>
@protocol MTLSharedEvent;
#import "PeachContainer.h"
#include "../peach_core_mount.h"
#include "../peach_core_css.h"
@class PeachText;
@class PeachImage;
@class PeachTextInput;
@class PeachKeyboard;
@class PeachGestures;
@class PeachSafeAreaView;
@class PeachTableList;

void PeachDiscardDetachedRasters(UIView* view);

typedef NS_ENUM(NSInteger, PeachCapture) {
  // the element was given a layer of its own; capture it on the next frame.
  PeachCaptureNextFrame,
  PeachCaptureNone,
  PeachCaptureStarted,
};

typedef NS_ENUM(NSInteger, PeachScrollCommand) {
  PeachScrollCommandTo,
  PeachScrollCommandEnd,
  PeachScrollCommandSeekEnd,
  PeachScrollCommandFlash,
};

@interface PeachMount : NSObject <PeachViewLookup>
@property(nonatomic, readonly) UITraitCollection* traitCollection;
@property(nonatomic, readonly) UIWindow* window;
@property(nonatomic, readonly) UIView* rootView;
@property(nonatomic, readonly) BOOL needsFrames;
// which pending mount work keeps the display link running, for diagnostics.
@property(nonatomic, readonly) const char* frameDemand;
@property(nonatomic, readonly) BOOL hasNativeMotion;
@property(nonatomic) uint32_t diagnosticReactMountBatch;
- (void)skinRipple:(NSString*)source duration:(double)duration;
// once started, `done` runs on main with the pixels, or a null surface when nothing was drawn.
- (PeachCapture)captureElement:(peach_node)node
                       hasRect:(BOOL)hasRect
                          rect:(CGRect)rect
                  maxDimension:(double)maxDimension
                          done:(void (^)(IOSurfaceRef surface, id<MTLSharedEvent> event, uint64_t value, CGRect bounds))done;
@property(nonatomic, readonly, getter=isUpdating) BOOL updating;
@property(nonatomic, readonly) BOOL hasUnappliedPush;
@property(nonatomic, readonly) NSUInteger registeredContainerCount;
@property(nonatomic, readonly) BOOL hasPendingWork;
- (BOOL)needsUpdateForCore:(peach_core*)core surface:(peach_surface)surface;
// visits each gesture node that gained, lost or moved its view since the last call
- (void)consumeDirtyGestureNodes:(void (^)(peach_node node))visitor;
// changes whenever any safe-area consumer is added, removed or reconfigured
@property(nonatomic, readonly) uint64_t safeAreaConsumerRevision;
@property(nonatomic, weak) PeachText* text;
@property(nonatomic, weak) PeachImage* images;
@property(nonatomic, weak) PeachTextInput* inputs;
@property(nonatomic, weak) PeachKeyboard* keyboard;
@property(nonatomic, weak) PeachGestures* gestures;
@property(nonatomic, weak) UIWindow* hostWindow;
@property(nonatomic, weak) UIWindow* portalWindow;
@property(nonatomic, copy) UIView* (^portalView)(NSString* name, CGPoint origin);
@property(nonatomic, copy) void (^onScrollJump)(void);
@property(nonatomic, copy) void (^onScrollMotion)(void);
@property(nonatomic, copy) void (^onScrollInsetsChanged)(peach_node, UIEdgeInsets);
@property(nonatomic, copy) void (^onScrollReportRemoved)(peach_node);
@property(nonatomic, copy) BOOL (^onPopoverDismissRequest)(peach_node, NSInteger revision);
// while set, geometry a mount changes follows this animation, as views laid out inside UIKit's keyboard animation do.
@property(nonatomic, strong, nullable) CAPropertyAnimation* keyboardMotion;
- (void)portal:(peach_node)node name:(NSString*)name;
- (void)activityIndicator:(peach_node)node props:(NSDictionary*)props;
#if ONE_GROUP_WEB
- (void)webView:(peach_node)node props:(NSDictionary*)props emit:(PeachContainerEmit)emit;
- (void)webViewCommand:(peach_node)node command:(NSString*)command arguments:(NSArray*)arguments;
- (void)releaseWebView:(peach_node)node;
#endif
- (instancetype)initWithRoot:(UIView*)root requestFrame:(void (^)(void))requestFrame;
- (void)bindCore:(peach_core*)core;
- (CGSize)measure:(peach_node)node width:(double)width mode:(peach_measure_mode)widthMode
           height:(double)height mode:(peach_measure_mode)heightMode;
- (peach_status)update:(peach_core*)core surface:(peach_surface)surface reason:(const char*)reason;
- (void)requestTableRangeRefill:(PeachTableList*)table;
- (void)beginListFrame;
- (void)advanceNativeMotion;
- (BOOL)advanceWorldsAt:(CFTimeInterval)time;
- (void)materializeApproachingRowsInTable:(PeachTableList*)table;
- (nullable UIView*)viewForTableRow:(peach_node)node;
- (BOOL)cssViewTransition:(peach_css_view_transition_stage)stage
                    types:(nullable NSString*)types
                completed:(void (^)(void))completed;
- (UIView*)hitViewForNode:(peach_node)node;
- (CALayer*)renderLayerForNode:(peach_node)node;
// whether the node or anything under it changed in the current mount pass
- (BOOL)subtreeChangedForNode:(peach_node)node;
- (NSString*)imageZoomSource:(peach_node)node;
- (void)scroll:(peach_node)node command:(PeachScrollCommand)command offset:(CGPoint)offset animated:(BOOL)animated;
- (peach_status)scrollList:(peach_node)list index:(uint32_t)index position:(double)position
                   offset:(double)offset animated:(BOOL)animated clampToContent:(BOOL)clampToContent;
- (void)nativeView:(peach_node)node view:(UIView*)view;
- (UIView*)nativeViewForNode:(peach_node)node;
// reports the node's scroll view as a revocable lease after each mount, and nil once it goes away
- (void)nativeHandle:(peach_node)node changed:(nullable void (^)(NSDictionary<NSString*, NSString*>* _Nullable leases))changed;
- (void)scrollInsetAdjustment:(peach_node)node behavior:(UIScrollViewContentInsetAdjustmentBehavior)behavior
                          tag:(NSInteger)tag options:(NSDictionary*)options;
- (void)virtualView:(peach_node)node initialHidden:(BOOL)hidden renderState:(NSInteger)renderState
            changed:(void (^)(NSDictionary*))changed;
- (void)applyTextFades;
- (nullable NSArray*)mountedAccessibilityElements;
// the accessibility element a touch at a root point would reach, topmost first as touches are
- (nullable id)accessibilityElementAt:(CGPoint)point;
- (void)accessibilityEvent:(peach_node)node name:(NSString*)name;
- (NSDictionary<NSString*, NSNumber*>*)statistics;
- (NSDictionary<NSString*, NSNumber*>*)geometryForNode:(peach_node)node;
- (NSDictionary<NSString*, NSNumber*>*)layoutForNode:(peach_node)node relativeTo:(peach_node)ancestor;
- (void)safeArea:(peach_node)node changed:(void (^)(NSDictionary*))changed;
- (NSDictionary<NSString*, NSString*>*)safeAreaValues:(peach_node)node;
- (void)scheduleSafeAreaInsets:(PeachSafeAreaView*)view;
- (BOOL)hasPendingInitialSafeAreaInsets;
- (BOOL)flushInitialSafeAreaInsets;
- (BOOL)subtreeUsesSafeArea:(UIView*)view;
- (void)container:(peach_node)node surface:(peach_surface)surface
             kind:(NSString*)kind record:(NSData*)record emit:(PeachContainerEmit)emit;
- (void)containerCommand:(peach_node)node name:(NSString*)name payload:(NSDictionary*)payload;
// hands the form controls that came near the changes they wait for, or every control
- (void)applyControlChanges:(BOOL)all;
- (void)systemButton:(peach_node)node;
- (BOOL)gpu:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node scale:(double)scale;
- (BOOL)shader:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node
         scale:(double)scale source:(NSString*)source backdrop:(BOOL)backdrop live:(BOOL)live
          content:(BOOL)content size:(double)size;
- (void)prewarmShader:(NSString*)source backdrop:(BOOL)backdrop content:(BOOL)content size:(double)size;
- (void)shaderUniforms:(peach_node)node bytes:(const void*)bytes size:(size_t)size;
- (BOOL)shaderEffect:(peach_node)node content:(peach_node)content prepare:(BOOL)prepare active:(BOOL)active
         activeValue:(uint64_t)activeValue automatic:(BOOL)automatic;
- (BOOL)shaderBind:(peach_node)node offset:(uint32_t)offset value:(uint64_t)value components:(uint32_t)components;
- (void)shaderAnimation:(peach_node)node active:(BOOL)active;
- (void)markBackdropDirtyInView:(UIView*)view;
- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post;
- (JSValueRef)worldRenderer:(JSContextRef)context node:(peach_node)node scale:(double)scale
    world:(struct peach_world*)world
    shader:(JSValueRef)shader schema:(JSValueRef)schema resources:(JSValueRef)resources
    exception:(JSValueRef*)exception invoke:(void (^)(JSObjectRef))invoke;
- (JSObjectRef)gpuCanvas:(JSGlobalContextRef)context core:(peach_core*)core surface:(peach_surface)surface
                   node:(peach_node)node scale:(double)scale post:(void (^)(void (^task)(void)))post
           requestFrame:(void (^)(void))requestFrame;
- (void)swiftView:(peach_node)node package:(NSString*)package view:(NSString*)view
            hash:(NSString*)hash props:(NSString*)props fill:(BOOL)fill
         changed:(void (^)(NSString*, NSString*))changed;
- (void)toggle:(peach_node)node label:(NSString*)label value:(BOOL)value acknowledged:(NSInteger)acknowledged
      revision:(NSInteger)revision hidesLabel:(BOOL)hidesLabel disabled:(BOOL)disabled hint:(NSString*)hint
      changed:(void (^)(BOOL, NSInteger, NSInteger))changed;
@end
