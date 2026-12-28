#pragma once
#import <AppKit/AppKit.h>
#import <JavaScriptCore/JavaScript.h>
#import <QuartzCore/QuartzCore.h>
#include "../peach_core_layers.h"
#include "../peach_core_gpu.h"
#ifdef __cplusplus
namespace facebook::jsi { class Runtime; }
namespace peach::host { class Loop; }
namespace peach::core_calls { struct ScrollCommand; }
namespace peach_container { struct DesktopPresentation; class Reader; }
#endif

@interface PeachMacView : NSView
@end

// drawn content has no cursor rects, so hover reports whether the pointer is over selectable text
void PeachMacPointerOverText(BOOL text);
BOOL PeachMacLookUpKey(NSEvent* event, NSWindow* window);

@interface PeachMacSelectionView : PeachMacView <NSServicesMenuRequestor>
@property(nonatomic, readonly) peach_core* selectionCore;
@property(nonatomic, readonly) peach_surface selectionSurface;
@property(nonatomic, readonly) NSPoint selectionOrigin;
- (void)focusDrawingSelection;
@end

@class PeachMacText;
@interface PeachMacMount : NSObject
@property(nonatomic) PeachMacText* text;
@property(nonatomic, readonly) NSView* root;
- (instancetype)initWithRoot:(NSView*)root core:(peach_core*)core;
- (void)flushSplitLayouts;
- (BOOL)settleSplitLayoutsDuringLiveResize:(BOOL)liveResize;
- (peach_status)update:(peach_surface)surface;
- (void)applyTextFades;
// scroll deceleration steps inside the frame at its time
- (void)stepScrolls;
- (BOOL)hasActiveScrolls;
@property(nonatomic, copy) void (^requestFrame)(void);
- (NSString*)imageZoomSource:(peach_node)node;
- (void)holdWindow:(NSWindow*)window;
- (void)skinRipple:(NSWindow*)window source:(NSString*)source duration:(double)duration;
// whether the held window needs another frame
- (BOOL)settleHold;
- (NSView*)view:(peach_node)node;
- (BOOL)tableRow:(peach_node)node origin:(NSPoint*)origin;
- (void)nativeView:(peach_node)node view:(NSView*)view;
- (NSView*)nativeViewForNode:(peach_node)node;
@property(nonatomic, copy) NSView* (^portalView)(NSString* name);
- (void)portal:(peach_node)node name:(NSString*)name;
- (BOOL)frameInRoot:(peach_node)node out:(NSRect*)out;
- (NSArray<NSDictionary*>*)identified;
- (NSUInteger)viewCount;
- (CGSize)measure:(peach_node)node;
- (void)activityIndicator:(peach_node)node props:(NSDictionary*)props;
- (void)systemImage:(peach_node)node props:(NSDictionary*)props;
- (void)image:(peach_resource)resource data:(NSData*)data decoded:(NSImage*)decoded pixelSize:(CGSize)pixelSize;
- (void)toggle:(peach_node)node label:(NSString*)label value:(BOOL)value acknowledged:(NSInteger)ack
      revision:(NSInteger)revision changed:(void (^)(BOOL, NSInteger, NSInteger))changed;
- (void)textInput:(peach_node)node props:(NSDictionary*)props emit:(void (^)(NSString*, NSDictionary*))emit;
- (void)textInputCommand:(peach_node)node name:(NSString*)name args:(NSArray*)args;
- (void)releaseTextInput:(peach_node)node;
- (BOOL)textInputFocused:(peach_node)node;
- (BOOL)presentsWindow:(NSWindow*)window;
#if PEACH_APP_SWIFT_PACKAGES
- (void)swiftView:(peach_node)node package:(NSString*)package view:(NSString*)name hash:(NSString*)hash
    props:(NSString*)props fill:(BOOL)fill emit:(void (^)(NSString*, NSString*))emit;
#endif
- (BOOL)shader:(peach_node)node source:(NSString*)source backdrop:(BOOL)backdrop size:(NSUInteger)size;
- (void)shaderUniforms:(peach_node)node data:(NSData*)data;
- (void)shaderAnimation:(peach_node)node active:(BOOL)active;
- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post;
- (JSObjectRef)gpuCanvas:(JSGlobalContextRef)context node:(peach_node)node requestFrame:(void (^)(void))requestFrame;
- (void)safeArea:(peach_node)node changed:(void (^)(NSDictionary*))changed;
- (NSDictionary<NSString*, NSString*>*)safeAreaValues:(peach_node)node;
#ifdef __cplusplus
- (void)scroll:(peach::core_calls::ScrollCommand)command;
- (BOOL)container:(peach_node)node record:(peach_container::Reader&)record
    emit:(void (^)(NSString*, NSDictionary*))emit;
- (void)presentation:(peach_node)node spec:(const peach_container::DesktopPresentation&)spec
    request:(BOOL (^)(NSUInteger))request dismissed:(void (^)(NSUInteger, NSUInteger))dismissed
    wake:(void (^)(void))wake;
#endif
- (void)iframe:(peach_node)node html:(NSString*)html title:(NSString*)title
    emit:(void (^)(NSString*, NSDictionary*))emit;
- (void)clearPresentation:(peach_node)node;
- (void)webView:(peach_node)node props:(NSDictionary*)props emit:(void (^)(NSString*, NSDictionary*))emit;
- (void)webViewCommand:(peach_node)node command:(NSString*)command arguments:(NSArray*)arguments;
- (void)releaseWebView:(peach_node)node;
- (void)video:(peach_node)node record:(NSData*)record emit:(void (^)(NSString*, NSDictionary*))emit;
- (void)containerCommand:(peach_node)node name:(NSString*)name payload:(NSDictionary*)payload;
@end

#import "PeachMacGPU.h"

@interface PeachMacRuntime : NSObject
@property(nonatomic, readonly) peach_core* core;
@property(nonatomic, readonly) peach_surface surface;
@property(nonatomic, readonly) PeachMacMount* mount;
@property(nonatomic, readonly) JSGlobalContextRef context;
@property(nonatomic, readonly) BOOL needsFrames;
// what a test still waits for in this window, empty once it rests
@property(nonatomic, readonly) NSString* unsettled;
// each drawn element with a test id, its text and its box on the screen from the top left
@property(nonatomic, readonly) NSArray<NSDictionary*>* identified;
@property(nonatomic, copy) void (^wake)(void);
@property(nonatomic, copy) void (^onDevLoaded)(void);
@property(nonatomic, copy) NSString* (^onNavigate)(NSString* operation, NSString* path);
- (void)routeRequestsChanged:(NSString*)requests;
- (void)portalFramesChanged:(NSString*)frames;
- (instancetype)initWithRoot:(NSView*)root;
- (instancetype)initWithRoot:(NSView*)root runtime:(PeachMacRuntime*)runtime;
#ifdef __cplusplus
- (facebook::jsi::Runtime&)nativeRuntime;
#endif
- (void)setValue:(id)value forGlobal:(NSString*)name;
- (void)setCallback:(void (^)(NSArray*))callback forGlobal:(NSString*)name;
- (void)setFunction:(id (^)(NSArray*))function forGlobal:(NSString*)name;
- (id)callGlobal:(const char*)name arguments:(NSArray*)arguments;
- (BOOL)start;
- (BOOL)startWindow:(NSString*)identifier route:(NSString*)route;
- (void)becameKeyWindow;
- (void)liveResizeChanged:(BOOL)active;
#ifdef __cplusplus
// the app's one host loop; a secondary window's runtime shares its main runtime's
@property(nonatomic) peach::host::Loop* loop;
#endif
- (void)runTasks;
// the loop's frame, for this runtime and its secondary windows: turn before the app's frame
// callbacks and frame turn, frame after them
- (void)turn:(double)time;
- (void)frameworkTurn:(double)time;
- (void)frame:(double)time;
- (void)resize;
- (BOOL)syncLiveResize;
- (void)holdFrame;
- (void)stop;
@end
