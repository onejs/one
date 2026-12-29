#import <Foundation/Foundation.h>
#import <JavaScriptCore/JSValueRef.h>
#import <TargetConditionals.h>
#include "../../native/core/peach_core.h"
#include "../peach_core_focus.h"
#include "../native/PeachHostLoop.h"
@class PeachMount;
@class PeachText;
@class PeachImage;
@class PeachRenderHighlights;
@class PeachSystemBars;
struct PeachTableWindowReport;

@interface PeachJSC : NSObject
@property(nonatomic, readonly) peach_core* core;
@property(nonatomic, readonly) peach_surface surface;
@property(nonatomic, readonly) PeachText* text;
@property(nonatomic, readonly) PeachImage* images;
@property(nonatomic, strong) PeachMount* mount;
@property(nonatomic, readonly) PeachRenderHighlights* renderHighlights;
@property(nonatomic) PeachSystemBars* systemBars;
@property(nonatomic) BOOL headless;
@property(nonatomic, copy) void (^onError)(NSString* message);
@property(nonatomic, copy) void (^onReload)();
// a development status line, such as a rebuild in progress; empty hides it
@property(nonatomic, copy) void (^onDevStatus)(NSString* text);
@property(nonatomic, copy) void (^onDevErrorCleared)();
@property(nonatomic, copy) void (^onDevMenu)();
@property(nonatomic, copy) void (^onDevMenuEnabled)(BOOL enabled);
@property(nonatomic, copy) void (^onWake)();
@property(nonatomic, copy) void (^onInputMount)();
// core focus moved; the host brings UIKit's focused item along
@property(nonatomic, copy) void (^onFocusMoved)();
// the host's hooks into the shared loop, set before start; the loop exists from the context's creation
@property(nonatomic) peach::host::LoopHost loopHost;
@property(nonatomic, readonly) peach::host::Loop* loop;
@property(nonatomic, copy) void (^onCommandsChanged)(BOOL structure);
@property(nonatomic, copy) NSString* (^onNavigate)(NSString* operation, NSString* path);
#if TARGET_OS_SIMULATOR
@property(nonatomic, copy) void (^onSimulatorTestRoute)(NSString* route);
#endif
@property(nonatomic, copy) NSString* routeRequests;
@property(nonatomic, copy) NSString* portalFrames;
- (void)routeRequestsChanged:(NSString*)requests;
- (void)portalFramesChanged:(NSString*)frames;
- (BOOL)start:(NSString*)source device:(peach_device)device;
- (BOOL)startUpdate:(NSString*)source device:(peach_device)device;
- (BOOL)prewarmContextWithDevice:(peach_device)device;
- (BOOL)startCompiledWithDevice:(peach_device)device;
- (BOOL)evaluate:(NSString*)source sourceURL:(NSString*)sourceURL;
- (void)reportException:(JSValueRef)exception;
- (BOOL)invoke:(const char*)name count:(size_t)count args:(const JSValueRef*)args;
- (BOOL)canConnectReactDevTools;
- (void)connectReactDevTools;
- (BOOL)enqueueTableWindow:(peach_node)node report:(PeachTableWindowReport&&)report;
- (void)tick:(double)time;
- (void)runTasks:(double)time advancingFrame:(BOOL)advanceFrame;
- (void)flushReactWork;
- (void)flushFrame:(double)time;
- (void)collectIdleHeap;
- (void)collectRetiredHeap;
// the display link's tick at its display time T
- (void)frame:(double)time refreshInterval:(double)refreshInterval;
- (BOOL)hasPendingFrameWork;
- (NSString*)unsettled:(BOOL)images;
- (void)didMount;
- (double)nextFrame:(double)time;
- (double)nextTask;
- (void)setDevice:(peach_device)device;
- (void)setTitlebarArea:(peach_rect)area;
// the page's own color-scheme, unspecified while it follows the device
- (UIUserInterfaceStyle)pageStyle;
- (void)pageStyleChanged:(UIUserInterfaceStyle)style;
- (void)contentSizeChanged;
- (NSDictionary*)commands;
- (BOOL)runCommand:(NSString*)identifier;
// YES when the app's dev menu opened
- (BOOL)openDevMenu;
- (void)pointers:(peach_pointer_phase)phase points:(const peach_pointer_point*)points count:(size_t)count
           time:(double)time hits:(const peach_node*)hits delaysContentTouches:(const uint8_t*)delaysContentTouches;
- (void)viewTouches:(peach_touch_phase)phase points:(const peach_pointer_point*)points count:(size_t)count time:(double)time;
// a hardware key for the core's focus owner; YES when the app or a core default consumed it
- (BOOL)key:(const peach_key_event*)key;
// the VoiceOver escape gesture or another close request; NO when nothing closable is open
- (BOOL)closeRequest;
// a platform focus change: UIKit's focus system or a native field moved focus to node, or left with 0
- (void)focus:(peach_node)node origin:(peach_focus_origin)origin;
@end
