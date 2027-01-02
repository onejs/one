#import "../../../one-v3/native/apple/macos/OneMacAppHome.h"
#import "PeachMac.h"
#import "PeachMacSwift.h"
#import "../apple/PeachNativeRoutes.h"
#include "../apple/DisplayClock.h"
#import "PeachMacNavigation.h"
#import "OneMacosAppCommands.h"
#import <Security/Security.h>
#import <objc/runtime.h>
#include "../peach_core_gesture.h"
#include "../closure/inline-text.h"
#include "../peach_core_mount.h"
#include "peach_core_closure_fields.h"
#include "../native/PeachHostLoop.h"
#import "PeachMacWindowHold.h"
#include "embed.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>
#include <os/signpost.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <memory>
#include <string>
#import "../apple/PeachUpdates.h"
#ifndef PEACH_MAC_INITIAL_CONTENT_SIZE
#define PEACH_MAC_INITIAL_CONTENT_SIZE NSMakeSize(960, 720)
#endif
static constexpr double idleHeapCollectionInterval = 15;

// instruments points of interest: launch, each display frame and input age
static os_log_t peachMacTrace() {
  static os_log_t log = os_log_create("dev.peach.mac", OS_LOG_CATEGORY_POINTS_OF_INTEREST);
  return log;
}

static FILE* testFrameLog() {
  static FILE* file = [] {
    const char* path = std::getenv("ONE_TEST_FRAMES");
    return path && *path ? std::fopen(path, "a") : nullptr;
  }();
  return file;
}

@interface PeachMacRoot : PeachMacSelectionView
@property(nonatomic, weak) PeachMacRuntime* runtime;
@property(nonatomic) BOOL hoverWhenInactive;
@property(nonatomic) NSPoint coreOrigin;
- (void)pointer:(NSEvent*)event phase:(peach_pointer_phase)phase;
@end

@interface PeachMacWindow : NSWindow
@property(nonatomic, copy) NSString* windowId;
@property(nonatomic, copy) NSString* kind;
@property(nonatomic, copy) NSString* pendingTitle;
@property(nonatomic, copy) NSString* pendingSubtitle;
@property(nonatomic) PeachMacRoot* root;
@property(nonatomic) PeachMacRuntime* runtime;
@property(nonatomic, copy) void (^publishGeometry)(PeachMacWindow*);
@property(nonatomic) BOOL liveResizing;
@property(nonatomic) BOOL flushingResizeDrag;
@property(nonatomic) BOOL geometryPending;
@property(nonatomic) BOOL awaitingClose;
// the root a left press went down in, which gets that press's drags and release
@property(nonatomic, weak) PeachMacRoot* pressRoot;
// only transparent-background windows have an arbitrary alpha silhouette whose shadow changes per frame
@property(nonatomic) BOOL dynamicShadow;
// the app's display link has drawn this window
@property(nonatomic) BOOL linked;
@property(nonatomic) CGFloat snap;
@property(nonatomic, weak) PeachMacWindow* dockOwner;
@property(nonatomic) BOOL hasPendingHandoffTarget;
@property(nonatomic) BOOL awaitingHandoffShow;
@property(nonatomic) NSRect pendingHandoffTarget;
@property(nonatomic) BOOL aspectLockActive;
@property(nonatomic) CGFloat aspectLockRatio;
@property(nonatomic) CGFloat aspectLockExtraWidth;
@property(nonatomic) CGFloat aspectLockExtraHeight;
- (void)draw:(double)time;
- (void)flushResizeDrag;
- (void)suspendZoomMenu;
- (void)resumeZoomMenu;
- (void)wake;
- (void)dragWithEvent:(NSEvent*)event;
- (void)peachAnimateFrameTo:(NSRect)target duration:(NSTimeInterval)duration done:(void (^)(void))done;
- (void)peachCancelFrameAnimation;
- (void)peachSetAspectLockRatio:(CGFloat)ratio extraWidth:(CGFloat)extraWidth extraHeight:(CGFloat)extraHeight;
- (void)peachClearAspectLock;
@end
static BOOL pasteboardCarriesDroppableFiles(NSPasteboard* pasteboard) {
  return pasteboard != nil &&
    [pasteboard availableTypeFromArray:@[NSPasteboardTypeFileURL, NSPasteboardTypePNG, NSPasteboardTypeTIFF]] != nil;
}

static NSArray<NSString*>* extractDroppablePaths(NSPasteboard* pasteboard) {
  if (!pasteboard) return @[];
  NSArray<NSURL*>* urls = [pasteboard readObjectsForClasses:@[NSURL.class]
    options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
  NSMutableArray<NSString*>* paths = [NSMutableArray array];
  for (NSURL* url in urls) {
    if (url.isFileURL && url.path.length) [paths addObject:url.path];
  }
  if (paths.count) return paths;
  NSData* png = [pasteboard dataForType:NSPasteboardTypePNG];
  if (!png.length) {
    NSData* tiff = [pasteboard dataForType:NSPasteboardTypeTIFF];
    if (tiff.length) {
      NSBitmapImageRep* rep = [NSBitmapImageRep imageRepWithData:tiff];
      png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    }
  }
  if (png.length) {
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:
      [NSString stringWithFormat:@"one-drop-%@.png", NSUUID.UUID.UUIDString]];
    if ([png writeToFile:path atomically:YES]) return @[path];
  }
  return @[];
}

@implementation PeachMacRoot {
  NSTrackingArea* _tracking;
}
- (instancetype)initWithFrame:(NSRect)frameRect {
  if ((self = [super initWithFrame:frameRect])) {
    [self registerForDraggedTypes:@[NSPasteboardTypeFileURL, NSPasteboardTypePNG, NSPasteboardTypeTIFF]];
  }
  return self;
}
- (NSString*)dropWindowId {
  return [self.window isKindOfClass:PeachMacWindow.class]
    ? (((PeachMacWindow*)self.window).windowId ?: @"main") : @"main";
}
- (BOOL)dispatchFileDropPhase:(NSString*)phase paths:(NSArray<NSString*>*)paths {
  if (!_runtime) return NO;
  id result = [_runtime callGlobal:"__peachMacFileDrop" arguments:@[phase, [self dropWindowId], paths ?: @[]]];
  return [result isKindOfClass:NSNumber.class] && [result boolValue];
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
  if (!pasteboardCarriesDroppableFiles(sender.draggingPasteboard)) return NSDragOperationNone;
  return [self dispatchFileDropPhase:@"enter" paths:@[]] ? NSDragOperationCopy : NSDragOperationNone;
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender {
  if (!pasteboardCarriesDroppableFiles(sender.draggingPasteboard)) return NSDragOperationNone;
  return NSDragOperationCopy;
}
- (void)draggingExited:(id<NSDraggingInfo>)sender {
  [self dispatchFileDropPhase:@"leave" paths:@[]];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
  NSArray<NSString*>* paths = extractDroppablePaths(sender.draggingPasteboard);
  if (!paths.count) {
    [self dispatchFileDropPhase:@"leave" paths:@[]];
    return NO;
  }
  return [self dispatchFileDropPhase:@"drop" paths:paths];
}
- (BOOL)peachHandlePastedFiles:(NSPasteboard*)pasteboard {
  const BOOL hasFileUrl = [pasteboard availableTypeFromArray:@[NSPasteboardTypeFileURL]] != nil;
  const BOOL hasText = !hasFileUrl && [pasteboard availableTypeFromArray:@[NSPasteboardTypeString]] != nil;
  if (hasText || !pasteboardCarriesDroppableFiles(pasteboard)) return NO;
  NSArray<NSString*>* paths = extractDroppablePaths(pasteboard);
  if (!paths.count) return NO;
  return [self dispatchFileDropPhase:@"drop" paths:paths];
}
- (void)setFrameSize:(NSSize)size {
  const NSSize previous = self.frame.size;
  [super setFrameSize:size];
  PeachMacWindow* window = [self.window isKindOfClass:PeachMacWindow.class] ? (PeachMacWindow*)self.window : nil;
  if (!NSEqualSizes(previous, size) && window && window.root == self &&
      !window.flushingResizeDrag && (window.liveResizing || self.inLiveResize || window.linked)) {
    [_runtime syncLiveResize];
  }
  if (_runtime.wake) _runtime.wake();
}
- (void)viewDidChangeEffectiveAppearance {
  [super viewDidChangeEffectiveAppearance];
  [_runtime holdFrame];
  if (_runtime.wake) _runtime.wake();
}
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return _hoverWhenInactive; }
- (void)updateTrackingAreas {
  [super updateTrackingAreas];
  if (_tracking) [self removeTrackingArea:_tracking];
  const NSTrackingAreaOptions active = _hoverWhenInactive
    ? NSTrackingActiveAlways : NSTrackingActiveInKeyWindow;
  _tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
    options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingInVisibleRect | active
      owner:self userInfo:nil];
  [self addTrackingArea:_tracking];
}
- (peach_core*)selectionCore { return _runtime.core; }
- (peach_surface)selectionSurface { return _runtime.surface; }
- (NSPoint)selectionOrigin { return _coreOrigin; }
- (void)pointer:(NSEvent*)event phase:(peach_pointer_phase)phase {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  peach_input_pointer(_runtime.core, _runtime.surface, phase, 1,
      point.x + _coreOrigin.x, point.y + _coreOrigin.y, event.timestamp * 1000);
  if (phase == PEACH_POINTER_DOWN) {
    if ([self.window isKindOfClass:PeachMacWindow.class]) static_cast<PeachMacWindow*>(self.window).pressRoot = self;
    [self focusDrawingSelection];
  }
  if (_runtime.wake) _runtime.wake();
  if ([NSApp.delegate respondsToSelector:@selector(noteUserInput)])
    [NSApp.delegate performSelector:@selector(noteUserInput)];
}
- (void)mouseDown:(NSEvent*)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  const uint32_t region = peach_mount_app_region_at(_runtime.core, _runtime.surface, point.x, point.y);
  if (region == PEACH_ENUM_appRegion_drag ||
      (point.y < self.safeAreaInsets.top && region != PEACH_ENUM_appRegion_no_drag)) {
    if (event.clickCount == 2) {
      NSString* action = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
      if ([action isEqualToString:@"Minimize"]) [self.window performMiniaturize:nil];
      else if (![action isEqualToString:@"None"]) [self.window performZoom:nil];
    } else {
      [(PeachMacWindow*)self.window dragWithEvent:event];
    }
    return;
  }
  [self pointer:event phase:PEACH_POINTER_DOWN];
}
- (void)mouseDragged:(NSEvent*)event { [self pointer:event phase:PEACH_POINTER_MOVE]; }
- (void)mouseUp:(NSEvent*)event {
  [self pointer:event phase:PEACH_POINTER_UP];
  if ([NSApp.delegate respondsToSelector:@selector(flushClickFrame)])
    [NSApp.delegate performSelector:@selector(flushClickFrame)];
}
- (void)hover:(NSEvent*)event phase:(peach_hover_phase)phase {
  // an inactive window's tracking area delivers mouseMoved with a nil window and screen coordinates
  NSPoint inWindow = event.window == self.window
    ? event.locationInWindow
    : [self.window convertPointFromScreen:NSEvent.mouseLocation];
  NSPoint point = [self convertPoint:inWindow fromView:nil];
  const size_t pendingBefore = peach_core_pending_events(_runtime.core);
  peach_input_hover(_runtime.core, _runtime.surface, phase, 1,
      point.x + _coreOrigin.x, point.y + _coreOrigin.y, event.timestamp * 1000);
  PeachMacPointerOverText(peach_input_hover_text(_runtime.core, _runtime.surface));
  if (peach_core_pending_events(_runtime.core) > pendingBefore && _runtime.wake) {
    _runtime.wake();
    if ([NSApp.delegate respondsToSelector:@selector(flushInputFrame)])
      [NSApp.delegate performSelector:@selector(flushInputFrame)];
  }
}
- (void)mouseEntered:(NSEvent*)event { [self hover:event phase:PEACH_HOVER_MOVE]; }
- (void)mouseMoved:(NSEvent*)event { [self hover:event phase:PEACH_HOVER_MOVE]; }
- (void)mouseExited:(NSEvent*)event { [self hover:event phase:PEACH_HOVER_EXIT]; }
@end

@interface PeachMacRoutePortal : PeachMacRoot
@property(nonatomic, copy) void (^layoutChanged)(void);
@end

@implementation PeachMacRoutePortal
- (void)setFrameSize:(NSSize)size { [super setFrameSize:size]; if (_layoutChanged) _layoutChanged(); }
- (void)viewDidMoveToWindow { [super viewDidMoveToWindow]; if (_layoutChanged) _layoutChanged(); }
- (void)mouseDown:(NSEvent*)event { [self pointer:event phase:PEACH_POINTER_DOWN]; }
@end

static NSMenu* addMenu(NSMenu* main, NSString* title) {
  NSMenu* menu = [[NSMenu alloc] initWithTitle:title];
  [main addItemWithTitle:title action:nil keyEquivalent:@""].submenu = menu;
  return menu;
}

static NSMenuItem* addAction(NSMenu* menu, NSString* title, SEL action, NSString* key, NSString* symbol) {
  NSMenuItem* item = [menu addItemWithTitle:title action:action keyEquivalent:key];
  item.image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil];
  return item;
}

static SEL commandAction(NSString* role) {
  NSString* selector = @{
    @"undo": @"undo:", @"redo": @"redo:", @"cut": @"cut:", @"copy": @"copy:",
    @"paste": @"paste:", @"pasteAndMatchStyle": @"pasteAsPlainText:",
    @"delete": @"delete:", @"selectAll": @"selectAll:", @"close": @"performClose:",
    @"minimize": @"performMiniaturize:", @"zoom": @"performZoom:",
    @"toggleFullScreen": @"toggleFullScreen:", @"bringAllToFront": @"arrangeInFront:",
    @"about": @"orderFrontStandardAboutPanel:", @"settings": @"showSettings:",
    @"hide": @"hide:", @"hideOthers": @"hideOtherApplications:", @"showAll": @"unhideAllApplications:",
    @"quit": @"terminate:",
  }[role];
  return selector ? NSSelectorFromString(selector) : nullptr;
}

// two frames share an edge and overlap along it
static BOOL docked(NSRect a, NSRect b) {
  const CGFloat e = 0.5;
  const BOOL alongY = std::min(NSMaxY(a), NSMaxY(b)) - std::max(NSMinY(a), NSMinY(b)) > e;
  const BOOL alongX = std::min(NSMaxX(a), NSMaxX(b)) - std::max(NSMinX(a), NSMinX(b)) > e;
  const BOOL sideX = std::fabs(NSMaxX(a) - NSMinX(b)) <= e || std::fabs(NSMaxX(b) - NSMinX(a)) <= e;
  const BOOL sideY = std::fabs(NSMaxY(a) - NSMinY(b)) <= e || std::fabs(NSMaxY(b) - NSMinY(a)) <= e;
  return (sideX && alongY) || (sideY && alongX);
}

static CGFloat nearer(CGFloat best, CGFloat offset) { return std::fabs(offset) < std::fabs(best) ? offset : best; }

static NSTextField* toolbarTitleField(NSView* view) {
  if ([NSStringFromClass(view.class) isEqualToString:@"_NSToolbarTitleField"]) return (NSTextField*)view;
  for (NSView* child in view.subviews)
    if (NSTextField* field = toolbarTitleField(child)) return field;
  return nil;
}

@implementation PeachMacWindow {
  BOOL _shadowed;
  NSEvent* _pendingResizeDrag;
  NSView* _resizeZoomMenu;
  __weak NSButton* _resizeZoomButton;
  __weak NSView* _resizeZoomMenuPrevious;
  CADisplayLink* _frameAnimLink;
  CFTimeInterval _frameAnimStart;
  NSTimeInterval _frameAnimDuration;
  NSRect _frameAnimFrom;
  NSRect _frameAnimTo;
  BOOL _frameAnimLive;
  void (^_frameAnimDone)(void);
  __weak NSTextField* _compactTitle;
}
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
- (NSButton*)standardWindowButton:(NSWindowButton)button {
  // skip AppKit's full contentView walk (_NSViewStandardButtonSearch) for absent titlebar buttons
  if (button == NSWindowToolbarButton || button == NSWindowDocumentVersionsButton ||
      (button == NSWindowDocumentIconButton && !self.representedURL)) {
    return nil;
  }
  return [super standardWindowButton:button];
}
// appkit stacks the compact title at 13pt over its subtitle on a 14pt baseline step, high in the
// 40pt band; 12pt on a 13pt step centres the pair. appkit resets the font with each title change.
- (void)applyCompactTitleMetrics {
  if (self.toolbarStyle != NSWindowToolbarStyleUnifiedCompact || !self.subtitle.length) return;
  NSTextField* title = _compactTitle;
  if (!title || title.window != self)
    _compactTitle = title = toolbarTitleField([self standardWindowButton:NSWindowCloseButton].superview);
  if (!title || title.font.pointSize == 12) return;
  title.font = [NSFont fontWithDescriptor:title.font.fontDescriptor size:12];
  for (NSView* view = title.superview; view; view = view.superview)
    for (NSLayoutConstraint* constraint in view.constraints)
      if (constraint.firstItem == title && constraint.firstAttribute == NSLayoutAttributeFirstBaseline &&
          constraint.constant != -13)
        constraint.constant = -13;
}
- (void)layoutIfNeeded {
  [self applyCompactTitleMetrics];
  [super layoutIfNeeded];
  [self applyCompactTitleMetrics];
}
- (void)setLiveResizing:(BOOL)liveResizing {
  _liveResizing = liveResizing;
  if (!liveResizing) _pendingResizeDrag = nil;
}
- (void)peachCancelFrameAnimation {
  if (!_frameAnimLink) return;
  void (^done)(void) = _frameAnimDone;
  [_frameAnimLink invalidate];
  _frameAnimLink = nil;
  _frameAnimDone = nil;
  if (_frameAnimLive) {
    _frameAnimLive = NO;
    self.liveResizing = NO;
  }
  if (done) done();
}
- (void)peachAnimateFrameTo:(NSRect)target duration:(NSTimeInterval)duration done:(void (^)(void))done {
  [self peachCancelFrameAnimation];
  const NSRect from = self.frame;
  const BOOL still = duration <= 0 || !self.visible ||
      NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion ||
      (std::fabs(NSMinX(from) - NSMinX(target)) < 0.5 && std::fabs(NSMinY(from) - NSMinY(target)) < 0.5 &&
       std::fabs(NSWidth(from) - NSWidth(target)) < 0.5 && std::fabs(NSHeight(from) - NSHeight(target)) < 0.5);
  if (still) {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [self setFrame:target display:NO animate:NO];
    [CATransaction commit];
    if (self.dynamicShadow) [self invalidateShadow];
    if (self.publishGeometry) self.publishGeometry(self);
    if (done) done();
    return;
  }
  _frameAnimFrom = from;
  _frameAnimTo = target;
  _frameAnimStart = 0;
  _frameAnimDuration = duration;
  _frameAnimDone = [done copy];
  _frameAnimLive = YES;
  self.liveResizing = YES;
  NSView* hostView = self.root ?: self.contentView;
  _frameAnimLink = [hostView displayLinkWithTarget:self selector:@selector(stepFrameAnimation:)];
  const float rate = (self.screen ?: NSScreen.mainScreen).maximumFramesPerSecond;
  _frameAnimLink.preferredFrameRateRange = CAFrameRateRangeMake(rate, rate, rate);
  [_frameAnimLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)stepFrameAnimation:(CADisplayLink*)link {
  // the glide starts on its first frame. the click's own work can hold that one back for longer than the whole glide
  if (!_frameAnimStart) _frameAnimStart = link.timestamp;
  const double p = std::clamp((link.targetTimestamp - _frameAnimStart) / _frameAnimDuration, 0.0, 1.0);
  // smooth ease-in-out cubic so position and size glide together without a harsh start or end
  const double eased = p < 0.5 ? 4.0 * p * p * p : 1.0 - std::pow(-2.0 * p + 2.0, 3.0) * 0.5;
  const NSRect cur = p >= 1.0 ? _frameAnimTo : NSMakeRect(
      std::round(NSMinX(_frameAnimFrom) + (NSMinX(_frameAnimTo) - NSMinX(_frameAnimFrom)) * eased),
      std::round(NSMinY(_frameAnimFrom) + (NSMinY(_frameAnimTo) - NSMinY(_frameAnimFrom)) * eased),
      std::round(NSWidth(_frameAnimFrom) + (NSWidth(_frameAnimTo) - NSWidth(_frameAnimFrom)) * eased),
      std::round(NSHeight(_frameAnimFrom) + (NSHeight(_frameAnimTo) - NSHeight(_frameAnimFrom)) * eased));
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  [self setFrame:cur display:NO animate:NO];
  [CATransaction commit];
  if (self.dynamicShadow) [self invalidateShadow];
  [self wake];
  if (p >= 1.0) {
    void (^done)(void) = _frameAnimDone;
    _frameAnimDone = nil;
    [self peachCancelFrameAnimation];
    if (self.publishGeometry) self.publishGeometry(self);
    if (done) done();
  }
}
- (void)peachSetAspectLockRatio:(CGFloat)ratio extraWidth:(CGFloat)extraWidth extraHeight:(CGFloat)extraHeight {
  _aspectLockActive = ratio > 0;
  _aspectLockRatio = ratio;
  _aspectLockExtraWidth = extraWidth;
  _aspectLockExtraHeight = extraHeight;
}
- (void)peachClearAspectLock {
  _aspectLockActive = NO;
  _aspectLockRatio = 0;
  _aspectLockExtraWidth = 0;
  _aspectLockExtraHeight = 0;
}
// without a title bar there are no buttons for appkit to press
- (void)performClose:(id)sender {
  if (self.styleMask & NSWindowStyleMaskTitled) return [super performClose:sender];
  id<NSWindowDelegate> delegate = self.delegate;
  if (![delegate respondsToSelector:@selector(windowShouldClose:)] || [delegate windowShouldClose:self]) [self close];
}
- (void)performMiniaturize:(id)sender {
  if (self.styleMask & NSWindowStyleMaskTitled) return [super performMiniaturize:sender];
  [self miniaturize:sender];
}
// docking as winamp does it: the main window carries the windows docked to it,
// any other window moves alone, and the moving edges snap to the app's other
// windows and to the screen
- (void)dragWithEvent:(NSEvent*)event {
  if (_snap <= 0) return [self performWindowDragWithEvent:event];
  NSMutableArray<NSWindow*>* group = [NSMutableArray arrayWithObject:self];
  NSMutableArray<PeachMacWindow*>* anchors = [NSMutableArray new];
  for (NSWindow* window in NSApp.windows)
    if (window != self && window.visible && !window.miniaturized && [window isKindOfClass:PeachMacWindow.class])
      [anchors addObject:(PeachMacWindow*)window];
  for (BOOL grew = [_kind isEqualToString:@"main"]; grew;) {
    grew = NO;
    for (PeachMacWindow* window in anchors.copy) {
      if (window.snap <= 0) continue;
      for (NSWindow* member in group.copy)
        if (docked(window.frame, member.frame)) {
          [group addObject:window];
          [anchors removeObject:window];
          grew = YES;
          break;
        }
    }
  }
  std::vector<NSPoint> origins;
  for (NSWindow* window in group) origins.push_back(window.frame.origin);
  const NSPoint start = NSEvent.mouseLocation;
  const NSRect from = self.frame;
  for (;;) {
    NSEvent* next = [self nextEventMatchingMask:NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp];
    if (next.type == NSEventTypeLeftMouseUp) break;
    const NSPoint now = NSEvent.mouseLocation;
    const NSRect moved = NSOffsetRect(from, now.x - start.x, now.y - start.y);
    CGFloat dx = _snap, dy = _snap;
    for (NSWindow* anchor in anchors) {
      const NSRect r = anchor.frame;
      if (NSMinY(moved) < NSMaxY(r) + _snap && NSMinY(r) < NSMaxY(moved) + _snap)
        for (CGFloat offset : {NSMinX(r) - NSMaxX(moved), NSMaxX(r) - NSMinX(moved), NSMinX(r) - NSMinX(moved),
               NSMaxX(r) - NSMaxX(moved)})
          dx = nearer(dx, offset);
      if (NSMinX(moved) < NSMaxX(r) + _snap && NSMinX(r) < NSMaxX(moved) + _snap)
        for (CGFloat offset : {NSMinY(r) - NSMaxY(moved), NSMaxY(r) - NSMinY(moved), NSMinY(r) - NSMinY(moved),
               NSMaxY(r) - NSMaxY(moved)})
          dy = nearer(dy, offset);
    }
    const NSRect screen = (self.screen ?: NSScreen.mainScreen).visibleFrame;
    for (CGFloat offset : {NSMinX(screen) - NSMinX(moved), NSMaxX(screen) - NSMaxX(moved)}) dx = nearer(dx, offset);
    for (CGFloat offset : {NSMinY(screen) - NSMinY(moved), NSMaxY(screen) - NSMaxY(moved)}) dy = nearer(dy, offset);
    const CGFloat x = now.x - start.x + (std::fabs(dx) < _snap ? dx : 0);
    const CGFloat y = now.y - start.y + (std::fabs(dy) < _snap ? dy : 0);
    for (NSUInteger index = 0; index < group.count; index++)
      [group[index] setFrameOrigin:NSMakePoint(origins[index].x + x, origins[index].y + y)];
  }
}
static NSView* zoomMenuBridge(NSButton* button) {
  for (NSView* child in button.subviews)
    if ([NSStringFromClass(child.class) isEqualToString:@"NSThemeWidgetZoomMenuRemoteView"]) return child;
  return nil;
}
- (void)suspendZoomMenu {
  if (_resizeZoomMenu) return;
  NSButton* button = [self standardWindowButton:NSWindowZoomButton];
  NSView* menu = zoomMenuBridge(button);
  if (!menu) return;
  NSArray<NSView*>* children = button.subviews;
  const NSUInteger index = [children indexOfObjectIdenticalTo:menu];
  _resizeZoomMenu = menu;
  _resizeZoomButton = button;
  _resizeZoomMenuPrevious = (index != NSNotFound && index > 0) ? children[index - 1] : nil;
  // viewbridge waits on a compositor fence for each geometry change while the drag owns input.
  [menu removeFromSuperview];
}
- (void)resumeZoomMenu {
  if (!_resizeZoomMenu) return;
  NSButton* button = [self standardWindowButton:NSWindowZoomButton];
  if (button && button == _resizeZoomButton && !zoomMenuBridge(button)) {
    NSView* previous = _resizeZoomMenuPrevious;
    [button addSubview:_resizeZoomMenu positioned:NSWindowAbove relativeTo:previous.superview == button ? previous : nil];
  }
  _resizeZoomMenu = nil;
  _resizeZoomButton = nil;
  _resizeZoomMenuPrevious = nil;
}
- (void)flushResizeDrag {
  NSEvent* event = _pendingResizeDrag;
  if (!event) return;
  _pendingResizeDrag = nil;
  _flushingResizeDrag = YES;
  [super sendEvent:event];
  _flushingResizeDrag = NO;
}
- (void)sendEvent:(NSEvent*)event {
  os_signpost_event_emit(peachMacTrace(), OS_SIGNPOST_ID_EXCLUSIVE, "Input", "%lu %.3f", (unsigned long)event.type,
    (CACurrentMediaTime() - event.timestamp) * 1000);
  const NSEventType type = event.type;
  if (_liveResizing && _linked && type == NSEventTypeLeftMouseDragged) {
    _pendingResizeDrag = event;
    [self wake];
    return;
  }
  if (type == NSEventTypeLeftMouseUp || type == NSEventTypeFlagsChanged) [self flushResizeDrag];
  if (type == NSEventTypeLeftMouseDown) _pressRoot = nil;
  // appkit sends a release to the view the press went down in, which the mount may have
  // moved since (an :active transform reparents a clipped view), so the root takes it here
  if (PeachMacRoot* root = _pressRoot) {
    if (type == NSEventTypeLeftMouseDragged) {
      [root pointer:event phase:PEACH_POINTER_MOVE];
      return;
    }
    if (type == NSEventTypeLeftMouseUp) {
      _pressRoot = nil;
      [root pointer:event phase:PEACH_POINTER_UP];
      return;
    }
  }
  if (_root && _runtime && type == NSEventTypeLeftMouseDown) {
    const NSPoint point = [_root convertPoint:event.locationInWindow fromView:nil];
    const CGFloat titlebarTop = MAX(_root.safeAreaInsets.top, NSHeight(self.frame) - NSMaxY(self.contentLayoutRect));
    if (point.y >= 0 && point.y < titlebarTop &&
        peach_mount_app_region_at(_runtime.core, _runtime.surface, point.x, point.y) == PEACH_ENUM_appRegion_no_drag) {
      if (!self.isKeyWindow) [self makeKeyAndOrderFront:nil];
      // bypass the title bar, but let the hit view handle the press like any other content
      NSView* target = [_root hitTest:[_root.superview convertPoint:event.locationInWindow fromView:nil]];
      [target mouseDown:event];
      return;
    }
  }
  [super sendEvent:event];
}
- (void)wake {
  if (_runtime.wake) _runtime.wake();
}
- (BOOL)applyPendingTitle {
  if (!_pendingTitle && !_pendingSubtitle) return NO;
  if (_pendingTitle && ![self.title isEqualToString:_pendingTitle]) self.title = _pendingTitle;
  if (_pendingSubtitle && ![self.subtitle isEqualToString:_pendingSubtitle]) self.subtitle = _pendingSubtitle;
  _pendingTitle = nil;
  _pendingSubtitle = nil;
  if (self.titleVisibility != NSWindowTitleVisible) self.titleVisibility = NSWindowTitleVisible;
  return YES;
}
- (void)setToolbar:(NSToolbar*)toolbar {
  if (!_linked && toolbar && !self.toolbar) [self applyPendingTitle];
  [super setToolbar:toolbar];
}
- (void)draw:(double)time {
  const os_signpost_id_t frame = os_signpost_id_make_with_pointer(peachMacTrace(), (__bridge void*)self);
  os_signpost_interval_begin(peachMacTrace(), frame, "Frame");
  if (_geometryPending) {
    _geometryPending = NO;
    _publishGeometry(self);
  }
  // open an implicit runloop transaction so nested [CATransaction begin]/[commit] blocks
  // coalesce with AppKit's display cycle and still present the scene and title bar together.
  const BOOL animated = _runtime.needsFrames;
  [CATransaction setAnimationDuration:CATransaction.animationDuration];
  [_runtime frame:time];
  if ([self applyPendingTitle]) {
    [self.contentView.superview layoutSubtreeIfNeeded];
    [self displayIfNeeded];
  }
  if (!self.opaque && (!_shadowed || (self.dynamicShadow && !self.inLiveResize && (animated || _runtime.needsFrames)))) {
    _shadowed = YES;
    dispatch_async(dispatch_get_main_queue(), ^{ [self invalidateShadow]; });
  }
  os_signpost_interval_end(peachMacTrace(), frame, "Frame", "%lu views", (unsigned long)_runtime.mount.viewCount);
}
@end

static char kPendingHandoffsKey;

@implementation NSApplication (PeachWindowHandoffs)
- (NSMutableDictionary<NSString*, NSDictionary*>*)peachPendingWindowHandoffs {
  NSMutableDictionary* map = objc_getAssociatedObject(self, &kPendingHandoffsKey);
  if (!map) {
    map = [NSMutableDictionary dictionary];
    objc_setAssociatedObject(self, &kPendingHandoffsKey, map, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  return map;
}
@end

// ONE_TEST_INPUT=<socket path> lets a test drive a window of this app without focusing it.
// each line acts in one window, in top-left points, and answers `ok` or `error <reason>`:
// `down|drag|up <window> <x> <y> [clicks]` hands the view under the press the mouse event
// appkit would send it, `scroll <window> <x> <y> <dy> [dx]` a pixel wheel event, and
// `action <window> <selector>` (copy:, selectAll:) goes up the window's responder chain
// `screenshot <file>` saves the front window as a PNG.
// `unsettled` alone answers what still moves or loads, an empty line once the app rests.
// `identified` alone answers the elements with a test id as JSON
static __weak NSView* testPressView;

static NSString* runTestInput(NSString* line) {
  NSArray<NSString*>* parts = [line componentsSeparatedByString:@" "];
  NSString* verb = parts[0];
  if ([verb isEqualToString:@"unsettled"]) {
    NSMutableSet<NSString*>* left = [NSMutableSet set];
    for (NSWindow* window in NSApp.windows) {
      if (!window.visible || ![window isKindOfClass:PeachMacWindow.class]) continue;
      NSString* moving = static_cast<PeachMacWindow*>(window).runtime.unsettled;
      if (moving.length) [left addObject:moving];
    }
    return [left.allObjects componentsJoinedByString:@", "];
  }
  if ([verb isEqualToString:@"identified"]) {
    NSMutableArray<NSDictionary*>* found = [NSMutableArray array];
    for (NSWindow* window in NSApp.windows)
      if (window.visible && [window isKindOfClass:PeachMacWindow.class])
        [found addObjectsFromArray:static_cast<PeachMacWindow*>(window).runtime.identified];
    NSData* json = [NSJSONSerialization dataWithJSONObject:found options:0 error:nil];
    return [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
  }
  if ([verb isEqualToString:@"screenshot"] && parts.count > 1) {
    for (NSWindow* window in NSApp.orderedWindows) {
      if (![window isKindOfClass:PeachMacWindow.class]) continue;
      const id image = CFBridgingRelease(PeachMacWindowImage(window));
      if (!image) return @"error no picture";
      NSBitmapImageRep* pixels = [[NSBitmapImageRep alloc] initWithCGImage:(__bridge CGImageRef)image];
      NSData* png = [pixels representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
      return [png writeToFile:[line substringFromIndex:verb.length + 1] atomically:YES] ? @"ok" : @"error cannot write the file";
    }
    return @"error no window";
  }
  if (parts.count < 3) return @"error usage";
  NSWindow* window = [NSApp windowWithWindowNumber:parts[1].integerValue];
  if (!window) return @"error no window";
  if ([verb isEqualToString:@"action"])
    return [window.firstResponder tryToPerform:NSSelectorFromString(parts[2]) with:nil] ? @"ok" : @"error unhandled";
  if (parts.count < 4) return @"error usage";
  NSView* frame = window.contentView.superview ?: window.contentView;
  const NSPoint point = NSMakePoint(parts[2].doubleValue, NSHeight(window.frame) - parts[3].doubleValue);
  if ([verb isEqualToString:@"scroll"]) {
    if (parts.count < 5) return @"error usage";
    CGEventRef wheel = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitPixel, 2,
        int32_t(parts[4].intValue), int32_t(parts.count > 5 ? parts[5].intValue : 0));
    NSEvent* event = [NSEvent eventWithCGEvent:wheel];
    CFRelease(wheel);
    NSView* view = [frame hitTest:point];
    if (!view) return @"error no view";
    [view scrollWheel:event];
    return @"ok";
  }
  const NSDictionary<NSString*, NSNumber*>* types = @{
    @"down": @(NSEventTypeLeftMouseDown), @"drag": @(NSEventTypeLeftMouseDragged), @"up": @(NSEventTypeLeftMouseUp)};
  NSNumber* type = types[verb];
  if (!type) return @"error usage";
  NSEvent* event = [NSEvent mouseEventWithType:(NSEventType)type.unsignedIntegerValue location:point
      modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
      context:nil eventNumber:0 clickCount:parts.count > 4 ? parts[4].integerValue : 1
      pressure:[verb isEqualToString:@"up"] ? 0 : 1];
  if ([verb isEqualToString:@"down"]) testPressView = [frame hitTest:point];
  NSView* view = testPressView;
  if (!view) return @"error no press";
  if ([verb isEqualToString:@"down"]) [view mouseDown:event];
  else if ([verb isEqualToString:@"drag"]) [view mouseDragged:event];
  else {
    testPressView = nil;
    [view mouseUp:event];
  }
  return @"ok";
}

static void startTestInput() {
  const char* path = std::getenv("ONE_TEST_INPUT");
  sockaddr_un address{};
  if (!path || !*path || std::strlen(path) >= sizeof address.sun_path) return;
  address.sun_family = AF_UNIX;
  std::strcpy(address.sun_path, path);
  // a stale socket from an earlier run, never another file at that path
  struct stat existing{};
  if (lstat(path, &existing) == 0 && S_ISSOCK(existing.st_mode)) unlink(path);
  const int server = socket(AF_UNIX, SOCK_STREAM, 0);
  if (server < 0 || bind(server, reinterpret_cast<sockaddr*>(&address), sizeof address) || listen(server, 4)) {
    std::fprintf(stderr, "ONE_TEST_INPUT: cannot listen at %s\n", path);
    if (server >= 0) close(server);
    return;
  }
  static dispatch_source_t accepts;
  accepts = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, server, 0, dispatch_get_main_queue());
  dispatch_source_set_event_handler(accepts, ^{
    const int client = accept(server, nullptr, nullptr);
    if (client < 0) return;
    auto pending = std::make_shared<std::string>();
    __block dispatch_source_t reads = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, client, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(reads, ^{
      char chunk[4096];
      const ssize_t count = read(client, chunk, sizeof chunk);
      if (count <= 0) return dispatch_source_cancel(reads);
      pending->append(chunk, size_t(count));
      for (size_t end; (end = pending->find('\n')) != std::string::npos; pending->erase(0, end + 1)) {
        const std::string reply = std::string(runTestInput(@(pending->substr(0, end).c_str())).UTF8String) + "\n";
        if (write(client, reply.data(), reply.size()) < 0) return dispatch_source_cancel(reads);
      }
    });
    dispatch_source_set_cancel_handler(reads, ^{
      close(client);
      reads = nil;
    });
    dispatch_resume(reads);
  });
  dispatch_resume(accepts);
}

@interface PeachMacApp : NSObject <NSApplicationDelegate, NSWindowDelegate, NSMenuItemValidation>
@end
@implementation PeachMacApp {
  NSMutableDictionary<NSString*, PeachMacWindow*>* _windows;
  NSDictionary* _desktop;
  PeachMacRuntime* _runtime;
  PeachMacRoot* _mainRoot;
  id<PeachNativeRouteRoot> _nativeRoutes;
  NSMapTable<NSString*, PeachMacRoutePortal*>* _routePortals;
  NSMutableArray<NSString*>* _routePortalOrder;
  double _nextIdleHeapCollection;
  peach::host::Loop* _loop;
  // the one display link, made from one window's view and following its screen
  CADisplayLink* _displayLink;
  __weak PeachMacWindow* _linkWindow;
  std::atomic<bool> _frameQueued;
  BOOL _frameArmed;
  BOOL _linked;
  BOOL _immediateFrameQueued;
  double _lastFrameTime;
  double _lastInputFlush;
  double _lastUserInputTime;
  NSArray<NSMenuItem*>* _defaultMenus;
  NSMutableArray<NSMenuItem*>* _desktopMenus;
  BOOL _running;
  BOOL _didFinishLaunching;
  BOOL _firstFrameShown;
  BOOL _launchScreenHeld;
  __weak PeachMacWindow* _launchWindow;
  BOOL _menusScheduled;
  BOOL _desktopTasksScheduled;
}
// defer default menu bar construction and its SF Symbol loads until after frame 1
// so AppKit's finishLaunching skips synchronous _customizeMainMenu / WritingToolsUI dlopen
- (void)installDefaultMenus {
  if (_defaultMenus) return;
  NSString* name = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleName"];
  NSMenu* main = [NSMenu new];
  NSMenu* app = addMenu(main, name);
  [app addItemWithTitle:[@"About " stringByAppendingString:name]
                action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
  [app addItem:NSMenuItem.separatorItem];
  NSMenuItem* settings = [app addItemWithTitle:@"Settings…" action:@selector(showSettings:) keyEquivalent:@","];
  settings.target = self;
  [app addItem:NSMenuItem.separatorItem];
  NSApp.servicesMenu = addMenu(app, @"Services");
  [NSApp registerServicesMenuSendTypes:@[NSPasteboardTypeString] returnTypes:@[]];
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:[@"Hide " stringByAppendingString:name]
                action:@selector(hide:) keyEquivalent:@"h"];
  [app addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:) keyEquivalent:@"h"]
    .keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
  [app addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:[@"Quit " stringByAppendingString:name]
                action:@selector(terminate:) keyEquivalent:@"q"];

  NSMenu* edit = addMenu(main, @"Edit");
  addAction(edit, @"Undo", NSSelectorFromString(@"undo:"), @"z", @"arrow.uturn.backward");
  addAction(edit, @"Redo", NSSelectorFromString(@"redo:"), @"Z", @"arrow.uturn.forward");
  [edit addItem:NSMenuItem.separatorItem];
  addAction(edit, @"Cut", @selector(cut:), @"x", @"scissors");
  addAction(edit, @"Copy", @selector(copy:), @"c", @"document.on.document");
  addAction(edit, @"Paste", @selector(paste:), @"v", @"clipboard");
  [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];

  NSMenu* view = addMenu(main, @"View");
  addAction(view, @"Enter Full Screen", @selector(toggleFullScreen:), @"f", @"arrow.up.left.and.arrow.down.right")
    .keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
  NSMenu* window = addMenu(main, @"Window");
  addAction(window, @"Close", @selector(performClose:), @"w", @"xmark");
  addAction(window, @"Minimize", @selector(performMiniaturize:), @"m", @"minus");
  [window addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""];
  [window addItem:NSMenuItem.separatorItem];
  [window addItemWithTitle:@"Bring All to Front" action:@selector(arrangeInFront:) keyEquivalent:@""];
  NSApp.windowsMenu = window;
  NSApp.helpMenu = addMenu(main, @"Help");
  NSApp.mainMenu = main;
  _defaultMenus = main.itemArray;
  _desktopMenus = [NSMutableArray new];
  [self refreshMenus];
  // pre-populate AppKit's lazy Window/Services menus on the next turn after frame 1 using an
  // unbindable CGEvent-backed key (F20 + all modifiers) so the first user shortcut skips the fill stall.
  dispatch_async(dispatch_get_main_queue(), ^{
    if (!NSApp.mainMenu || !NSApp.isRunning) return;
    CGEventRef cg = CGEventCreateKeyboardEvent(nullptr, (CGKeyCode)90, true);
    if (!cg) return;
    CGEventSetFlags(cg, kCGEventFlagMaskCommand | kCGEventFlagMaskAlternate |
                        kCGEventFlagMaskControl | kCGEventFlagMaskShift);
    NSEvent* event = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    if (event) [NSApp.mainMenu performKeyEquivalent:event];
  });
}
- (void)scheduleDefaultMenus {
  if (_menusScheduled || !_didFinishLaunching || (!_firstFrameShown && _windows.count > 0)) return;
  _menusScheduled = YES;
  __weak PeachMacApp* weak = self;
  // order 2000001 runs right after Core Animation's 2000000 commit observer so default menus
  // and their SF Symbol loads never block the first presented frame
  CFRunLoopObserverRef observer = CFRunLoopObserverCreateWithHandler(
    kCFAllocatorDefault, kCFRunLoopBeforeWaiting, false, 2000001,
    ^(CFRunLoopObserverRef selfObserver, CFRunLoopActivity) {
      CFRunLoopRemoveObserver(CFRunLoopGetMain(), selfObserver, kCFRunLoopCommonModes);
      dispatch_async(dispatch_get_main_queue(), ^{ [weak installDefaultMenus]; });
    });
  if (observer) {
    CFRunLoopAddObserver(CFRunLoopGetMain(), observer, kCFRunLoopCommonModes);
    CFRelease(observer);
  }
}
- (void)applicationWillFinishLaunching:(NSNotification*)notification {
  NSString* testAppearance = NSProcessInfo.processInfo.environment[@"ONE_TEST_APPEARANCE"];
  if ([testAppearance isEqualToString:@"light"])
    NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
  else if ([testAppearance isEqualToString:@"dark"])
    NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  startTestInput();
  [self startHost];
}
- (PeachMacWindow*)makeWindow:(NSString*)identifier kind:(NSString*)kind root:(PeachMacRoot*)existingRoot {
  NSDictionary* definition = _desktop[@"windows"][kind];
  NSString* titleBar = definition[@"titleBar"];
  const BOOL borderless = [titleBar isEqualToString:@"none"];
  const BOOL compactToolbar = [titleBar isEqualToString:@"unifiedCompact"];
  const BOOL unifiedToolbar = compactToolbar || [titleBar isEqualToString:@"unified"];
  NSWindowStyleMask style = borderless
    ? (NSWindowStyleMaskBorderless | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
    : (NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable);
  if (!borderless && (unifiedToolbar || [titleBar isEqualToString:@"content"]))
    style |= NSWindowStyleMaskFullSizeContentView;
  if (definition[@"resizable"] && ![definition[@"resizable"] boolValue]) style &= ~NSWindowStyleMaskResizable;

  NSSize contentSize = PEACH_MAC_INITIAL_CONTENT_SIZE;
  NSArray<NSNumber*>* size = definition[@"size"];
  if (size.count == 2) {
    const auto available = NSScreen.mainScreen.visibleFrame.size;
    if (available.width > 0 && available.height > 28)
      contentSize = NSMakeSize(std::min(size[0].doubleValue, available.width),
        std::min(size[1].doubleValue, available.height - 28));
  }
  PeachMacWindow* window = [[PeachMacWindow alloc] initWithContentRect:NSMakeRect(160, 180, contentSize.width, contentSize.height)
    styleMask:style backing:NSBackingStoreBuffered defer:NO];
  NSString* title = definition[@"title"];
  window.title = title.length ? title : [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleName"];
  window.windowId = identifier;
  window.kind = kind;
  window.tabbingIdentifier = kind;
  NSString* tabbing = definition[@"tabbing"];
  if ([tabbing isEqualToString:@"preferred"]) window.tabbingMode = NSWindowTabbingModePreferred;
  else if ([tabbing isEqualToString:@"disallowed"]) window.tabbingMode = NSWindowTabbingModeDisallowed;
  else window.tabbingMode = NSWindowTabbingModeAutomatic;
  window.identifier = identifier;
  window.snap = [definition[@"snap"] doubleValue];
  if ([definition[@"level"] isEqualToString:@"floating"]) window.level = NSFloatingWindowLevel;
  NSArray<NSNumber*>* minimum = definition[@"minSize"];
  window.contentMinSize = minimum.count == 2
    ? NSMakeSize(minimum[0].doubleValue, minimum[1].doubleValue)
    : NSMakeSize(360, 320);
  const BOOL contentTitleBar = [titleBar isEqualToString:@"content"];
  const NSWindowTitleVisibility declaredTitle = title.length ? NSWindowTitleVisible : NSWindowTitleHidden;
  if (!borderless) {
    if (unifiedToolbar) {
      window.titleVisibility = declaredTitle;
      window.toolbarStyle = compactToolbar ? NSWindowToolbarStyleUnifiedCompact : NSWindowToolbarStyleUnified;
    } else if (titleBar) {
      window.titleVisibility = contentTitleBar ? declaredTitle : NSWindowTitleVisible;
      window.toolbarStyle = NSWindowToolbarStyleAutomatic;
    }
    if (contentTitleBar) window.titlebarAppearsTransparent = YES;
  }
  window.acceptsMouseMovedEvents = YES;
  window.releasedWhenClosed = NO;

  const NSRect initialBounds = NSMakeRect(0, 0, contentSize.width, contentSize.height);
  PeachMacRoot* root = existingRoot ?: [[PeachMacRoot alloc] initWithFrame:initialBounds];
  peachMacSetRouterToolbarEnabled(root, !borderless && ![titleBar isEqualToString:@"content"]);
  root.frame = initialBounds;
  root.wantsLayer = YES;
  root.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  window.root = root;

  NSString* background = definition[@"background"];
  root.hoverWhenInactive = [definition[@"hoverWhenInactive"] boolValue] ||
    (borderless && [background isEqualToString:@"transparent"]);
  NSViewController* controller = [NSViewController new];
  if ([background isEqualToString:@"transparent"]) {
    window.opaque = NO;
    window.dynamicShadow = YES;
    window.backgroundColor = NSColor.clearColor;
    // a transparent borderless window left at its default lets hover and presses on clear bands fall through
    window.ignoresMouseEvents = NO;
    controller.view = root;
  } else if ([background isEqualToString:@"translucent"]) {
    window.opaque = NO;
    window.backgroundColor = NSColor.clearColor;
    NSVisualEffectView* effect = [[NSVisualEffectView alloc] initWithFrame:initialBounds];
    effect.material = NSVisualEffectMaterialUnderWindowBackground;
    effect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    [effect addSubview:root];
    controller.view = effect;
  } else if ([background isEqualToString:@"glass"]) {
    window.opaque = NO;
    window.backgroundColor = NSColor.clearColor;
    NSGlassEffectView* glassView = [[NSGlassEffectView alloc] initWithFrame:initialBounds];
    [glassView setContentView:root];
    controller.view = glassView;
  } else {
    window.backgroundColor = NSColor.textBackgroundColor;
    controller.view = root;
  }
  window.contentViewController = controller;

  BOOL restored = NO;
  NSMutableDictionary* handoffs = [NSApp peachPendingWindowHandoffs];
  NSDictionary* handoff = handoffs[identifier];
  if (handoff) {
    [handoffs removeObjectForKey:identifier];
    const NSRect startFrame = [handoff[@"startFrame"] rectValue];
    const NSRect targetFrame = [handoff[@"targetFrame"] rectValue];
    if (!NSIsEmptyRect(startFrame)) {
      window.animationBehavior = NSWindowAnimationBehaviorNone;
      [window setFrame:startFrame display:NO animate:NO];
      restored = YES;
      if (!NSIsEmptyRect(targetFrame)) {
        window.hasPendingHandoffTarget = YES;
        window.pendingHandoffTarget = targetFrame;
      }
    }
  }
  if (!restored && [definition[@"restore"] boolValue]) {
    restored = [window setFrameUsingName:identifier];
    [window setFrameAutosaveName:identifier];
  }
  if (!restored && definition) [window center];
  window.delegate = self;
  return window;
}
- (void)connectWindow:(PeachMacWindow*)window runtime:(PeachMacRuntime*)runtime {
  if (!window.contentViewController) {
    NSViewController* controller = [NSViewController new];
    controller.view = window.root;
    window.contentViewController = controller;
  }
  PeachMacRoot* root = window.root;
  window.runtime = runtime;
  root.runtime = runtime;
  __weak PeachMacApp* weak = self;
  runtime.wake = ^{ PeachMacApp* owner = weak; if (owner) peach::host::loopRequestFrame(owner->_loop, peach::host::kFrameExternal); };
  window.publishGeometry = ^(PeachMacWindow* updated) { [weak stateChanged:updated]; };
  _windows[window.windowId] = window;
  if (!_displayLink) {
    if (_firstFrameShown) [self linkDisplayTo:window];
    else dispatch_async(dispatch_get_main_queue(), ^{
      PeachMacApp* owner = weak;
      if (owner && owner->_running && !owner->_displayLink)
        [owner linkDisplayTo:owner->_windows.allValues.firstObject];
    });
  }
}
- (void)scheduleDesktopTasks {
  if (_desktopTasksScheduled) return;
  _desktopTasksScheduled = YES;
  dispatch_async(dispatch_get_main_queue(), ^{
    self->_desktopTasksScheduled = NO;
    [self runTasks];
  });
}
- (void)dispatchDesktop:(const char*)name arguments:(NSArray*)arguments {
  [_runtime callGlobal:name arguments:arguments];
  [self scheduleDesktopTasks];
}
- (NSDictionary*)windowState:(PeachMacWindow*)window {
  NSWindow* owner = window;
  const NSRect frame = owner.frame, bounds = [owner contentRectForFrameRect:frame];
  NSString* mode = (owner.styleMask & NSWindowStyleMaskFullScreen) ? @"fullscreen" :
    owner.miniaturized ? @"minimized" : owner.zoomed ? @"maximized" : @"normal";
  NSNumber* display = owner.screen.deviceDescription[@"NSScreenNumber"];
  return @{@"focused": @(owner.keyWindow), @"visible": @(owner.visible && !owner.miniaturized), @"mode": mode,
    @"size": @[@(bounds.size.width), @(bounds.size.height)], @"position": @[@(frame.origin.x), @(frame.origin.y)],
    @"scale": @(owner.backingScaleFactor), @"display": display.stringValue ?: @""};
}
- (void)stateChanged:(PeachMacWindow*)window {
  if (!window) return;
  window.geometryPending = NO;
  [window wake];
  if (_desktop) [self dispatchDesktop:"peachDesktopUpdate" arguments:@[window.windowId, [self windowState:window]]];
}
- (void)placeDockedWindow:(PeachMacWindow*)window below:(PeachMacWindow*)owner {
  const NSRect visible = (owner.screen ?: NSScreen.mainScreen).visibleFrame;
  const NSRect main = owner.frame;
  NSMutableArray<PeachMacWindow*>* column = [NSMutableArray arrayWithObject:owner];
  CGFloat bottom = NSMinY(main);
  for (BOOL extended = YES; extended;) {
    extended = NO;
    for (PeachMacWindow* panel in _windows.allValues) {
      const NSRect frame = panel.frame;
      if (panel.dockOwner != owner || !panel.visible || panel.miniaturized ||
          std::fabs(NSMinX(frame) - NSMinX(main)) > 0.5 || std::fabs(NSMaxY(frame) - bottom) > 0.5) continue;
      [column addObject:panel];
      bottom = NSMinY(frame);
      extended = YES;
      break;
    }
  }
  const NSSize size = window.frame.size;
  const CGFloat y = bottom - size.height;
  const CGFloat shift = std::max<CGFloat>(0, NSMinY(visible) - y);
  if (NSMaxY(main) + shift <= NSMaxY(visible)) {
    for (PeachMacWindow* panel in column)
      if (shift > 0) [panel setFrameOrigin:NSMakePoint(NSMinX(panel.frame), NSMinY(panel.frame) + shift)];
    [window setFrameOrigin:NSMakePoint(NSMinX(main), y + shift)];
  } else {
    const CGFloat right = NSMaxX(main) + size.width;
    const CGFloat x = right <= NSMaxX(visible) ? NSMaxX(main) : NSMinX(main) - size.width;
    [window setFrameOrigin:NSMakePoint(std::max(NSMinX(visible), x),
      std::max(NSMinY(visible), NSMaxY(main) - size.height))];
  }
}
- (void)showNewWindow:(PeachMacWindow*)window {
  if (_launchScreenHeld && !_firstFrameShown && [window.windowId isEqualToString:@"main"]) {
    _launchWindow = window;
    return;
  }
  if (window.hasPendingHandoffTarget && !window.awaitingHandoffShow) {
    // defer ordering front until the display link draws this window's first frame
    // (same pattern as _launchWindow) so pop-out never flashes an empty or misaligned frame
    window.awaitingHandoffShow = YES;
    [window wake];
    return;
  }
  window.awaitingHandoffShow = NO;
  [window makeKeyAndOrderFront:nil];
  if (!_firstFrameShown) [CATransaction flush];
  if (window.hasPendingHandoffTarget) {
    const NSRect target = window.pendingHandoffTarget;
    window.hasPendingHandoffTarget = NO;
    [window peachAnimateFrameTo:target duration:0.24 done:nil];
  }
  if (!_firstFrameShown)
    os_signpost_event_emit(peachMacTrace(), OS_SIGNPOST_ID_EXCLUSIVE, "Launch Window",
      "%lu views", (unsigned long)window.runtime.mount.viewCount);
  _firstFrameShown = YES;
}
- (PeachMacWindow*)presentWindow:(NSDictionary*)request {
  NSString* identifier = request[@"id"], *kind = request[@"kind"], *path = request[@"route"];
  PeachMacWindow* window = _windows[identifier];
  const BOOL isNew = window == nil;
  if (isNew) {
    PeachMacRoot* existingRoot = [identifier isEqualToString:@"main"] ? _mainRoot : nil;
    if (existingRoot) _mainRoot = nil;
    window = [self makeWindow:identifier kind:kind root:existingRoot];
    PeachMacRuntime* runtime = [[PeachMacRuntime alloc] initWithRoot:window.root runtime:_runtime];
    if (![runtime startWindow:identifier route:path]) return nil;
    [self connectWindow:window runtime:runtime];
    NSString* ownerID = request[@"owner"];
    PeachMacWindow* owner = ownerID ? _windows[ownerID] : nil;
    NSString* presentation = request[@"presentation"];
    if ([presentation isEqualToString:@"tab"]) {
      NSWindow* target = owner ?: NSApp.keyWindow;
      if (target && target != window && target.tabbingMode != NSWindowTabbingModeDisallowed &&
          window.tabbingMode != NSWindowTabbingModeDisallowed &&
          (target.styleMask & NSWindowStyleMaskTitled) && (window.styleMask & NSWindowStyleMaskTitled)) {
        [target addTabbedWindow:window ordered:NSWindowAbove];
      }
    } else if (owner) {
      if ([presentation isEqualToString:@"sheet"]) {
        [owner beginSheet:window completionHandler:nil];
        return window;
      }
      if ([presentation isEqualToString:@"window"] && owner.snap > 0 && window.snap > 0) {
        window.dockOwner = owner;
        [self placeDockedWindow:window below:owner];
      } else {
        [owner addChildWindow:window ordered:NSWindowAbove];
      }
    }
    if (!_firstFrameShown && !_launchScreenHeld && _loop) {
      peach::host::loopRuntimeTurn(_loop);
      peach::host::loopFrame(_loop, CACurrentMediaTime() * 1000);
    }
    [self showNewWindow:window];
    return window;
  }
  if (window == _launchWindow) return window;
  if (window.miniaturized) [window deminiaturize:nil];
  [window makeKeyAndOrderFront:nil];
  [self stateChanged:window];
  return window;
}
- (id)desktopRequest:(NSArray*)args {
  NSString* request = args.firstObject;
  if ([request isEqualToString:@"holdLaunchScreen"]) {
    if (!_firstFrameShown) _launchScreenHeld = YES;
    return nil;
  }
  if ([request isEqualToString:@"hideLaunchScreen"]) {
    _launchScreenHeld = NO;
    if (_launchWindow) {
      [_launchWindow wake];
      [self scheduleDesktopTasks];
    }
    return nil;
  }
  if ([request isEqualToString:@"configure"]) {
    _desktop = args[1];
    return nil;
  }
  if ([request isEqualToString:@"open"]) {
    NSDictionary* record = args[1];
    if (!_desktop[@"windows"][record[@"kind"]]) return nil;
    PeachMacWindow* window = [self presentWindow:record];
    return window ? [self windowState:window] : nil;
  }
  if ([request isEqualToString:@"colorScheme"]) {
    NSString* scheme = args[1];
    NSApp.appearance = [scheme isEqualToString:@"dark"] ? [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]
      : [scheme isEqualToString:@"light"] ? [NSAppearance appearanceNamed:NSAppearanceNameAqua] : nil;
    for (PeachMacWindow* window in _windows.allValues) [window wake];
    return nil;
  }
  if ([request isEqualToString:@"quit"]) {
    [NSApp terminate:nil];
    return nil;
  }
  if ([request isEqualToString:@"finishQuit"]) {
    [NSApp replyToApplicationShouldTerminate:[args[1] boolValue]];
    return nil;
  }
  if ([request isEqualToString:@"commandRole"]) {
    SEL action = commandAction(args[1]);
    if (!action) return @NO;
    if (action == @selector(showSettings:)) {
      if ([args[2] boolValue]) [self showSettings:nil];
      return @([self hasSettings]);
    }
    if (![args[2] boolValue]) return @([NSApp targetForAction:action] != nil);
    return @([NSApp sendAction:action to:nil from:nil]);
  }
  PeachMacWindow* window = _windows[args[1]];
  if (!window) return nil;
  if ([request isEqualToString:@"focus"]) {
    if (window == _launchWindow) return @NO;
    if (window.miniaturized) [window deminiaturize:nil];
    [window makeKeyAndOrderFront:nil];
    return @(window.keyWindow);
  }
  if ([request isEqualToString:@"close"]) [window performClose:nil];
  else if ([request isEqualToString:@"finishClose"]) {
    window.awaitingClose = NO;
    if ([args[2] boolValue]) [window close];
  } else if ([request isEqualToString:@"title"]) {
    window.pendingTitle = args[2];
    [window wake];
  } else if ([request isEqualToString:@"subtitle"]) {
    window.pendingSubtitle = args[2];
    [window wake];
  } else if ([request isEqualToString:@"size"]) {
    NSArray* size = args[2];
    NSDictionary* options = args.count > 3 && [args[3] isKindOfClass:NSDictionary.class] ? args[3] : nil;
    const BOOL animate = [options[@"animate"] boolValue];
    const BOOL centerAnchor = [options[@"anchor"] isEqualToString:@"center"];
    const NSRect visible = (window.screen ?: NSScreen.mainScreen).visibleFrame;
    const NSSize available = visible.size;
    const NSRect before = window.frame;
    // the windows docked below follow the bottom edge, as winamp's do when its player shades
    NSMutableArray<NSWindow*>* column = [NSMutableArray arrayWithObject:window];
    for (BOOL grew = window.snap > 0; grew;) {
      grew = NO;
      for (NSWindow* other in NSApp.windows) {
        if ([column containsObject:other] || !other.visible || other.miniaturized ||
            ![other isKindOfClass:PeachMacWindow.class] || ((PeachMacWindow*)other).snap <= 0) continue;
        const NSRect frame = other.frame;
        for (NSWindow* member in column) {
          const NSRect above = member.frame;
          if (std::fabs(NSMaxY(frame) - NSMinY(above)) > 0.5 ||
              std::min(NSMaxX(frame), NSMaxX(above)) - std::max(NSMinX(frame), NSMinX(above)) <= 0.5) continue;
          [column addObject:other];
          grew = YES;
          break;
        }
        if (grew) break;
      }
    }
    const NSSize clamped = NSMakeSize(
      std::clamp([size[0] doubleValue], std::min(window.contentMinSize.width, available.width), available.width),
      std::clamp([size[1] doubleValue], std::min(window.contentMinSize.height, available.height), available.height));
    NSRect nextFrame = [window frameRectForContentRect:NSMakeRect(0, 0, clamped.width, clamped.height)];
    if (centerAnchor) {
      nextFrame.origin.x = std::round(NSMidX(before) - NSWidth(nextFrame) * 0.5);
      nextFrame.origin.y = std::round(NSMidY(before) - NSHeight(nextFrame) * 0.5);
    } else {
      nextFrame.origin.x = NSMinX(before);
      nextFrame.origin.y = NSMaxY(before) - NSHeight(nextFrame);
    }
    if (!NSIsEmptyRect(visible)) {
      if (NSWidth(nextFrame) <= NSWidth(visible))
        nextFrame.origin.x = std::clamp(nextFrame.origin.x, NSMinX(visible), NSMaxX(visible) - NSWidth(nextFrame));
      if (NSHeight(nextFrame) <= NSHeight(visible))
        nextFrame.origin.y = std::clamp(nextFrame.origin.y, NSMinY(visible), NSMaxY(visible) - NSHeight(nextFrame));
    }
    if (animate && column.count <= 1) {
      [window peachAnimateFrameTo:nextFrame duration:0.24 done:nil];
      return @[@(clamped.width), @(clamped.height)];
    }
    [window peachCancelFrameAnimation];
    [window setFrame:nextFrame display:YES animate:animate];
    const CGFloat dy = NSHeight(before) - NSHeight(window.frame);
    for (NSWindow* member in column)
      if (member != window)
        [member setFrameOrigin:NSMakePoint(NSMinX(member.frame), NSMinY(member.frame) + dy)];
    if (window.dynamicShadow) [window invalidateShadow];
    return [self windowState:window][@"size"];
  } else if ([request isEqualToString:@"level"]) {
    NSString* level = args[2];
    window.level = [level isEqualToString:@"floating"] ? NSFloatingWindowLevel : NSNormalWindowLevel;
    return nil;
  } else if ([request isEqualToString:@"appearance"]) {
    NSString* scheme = args[2];
    if ([scheme isEqualToString:@"dark"])
      window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    else if ([scheme isEqualToString:@"light"])
      window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    else
      window.appearance = nil;
    [window wake];
    return nil;
  } else if ([request isEqualToString:@"mode"]) {
    NSString* mode = args[2];
    const bool fullScreen = (window.styleMask & NSWindowStyleMaskFullScreen) != 0;
    if ([mode isEqualToString:@"fullscreen"] != fullScreen) {
      [window toggleFullScreen:nil];
      return nil;
    }
    if ([mode isEqualToString:@"minimized"]) [window miniaturize:nil];
    else {
      if (window.miniaturized) [window deminiaturize:nil];
      if ([mode isEqualToString:@"maximized"] != window.zoomed) [window zoom:nil];
    }
    return [self windowState:window][@"mode"];
  }
  return nil;
}
- (void)showSettings:(id)sender {
  [self dispatchDesktop:"peachDesktopShowSettings" arguments:@[]];
}
- (BOOL)hasSettings {
  for (NSDictionary* definition in [_desktop[@"windows"] allValues])
    if ([definition[@"role"] isEqualToString:@"settings"]) return YES;
  return NO;
}
- (PeachMacWindow*)focusedWindow {
  NSWindow* key = NSApp.keyWindow ?: NSApp.mainWindow;
  if (key) return [key isKindOfClass:PeachMacWindow.class] ? (PeachMacWindow*)key : nil;
  for (NSWindow* window in NSApp.orderedWindows)
    if (window.visible && [window isKindOfClass:PeachMacWindow.class]) return (PeachMacWindow*)window;
  return nil;
}
- (NSDictionary*)commandSnapshot {
  PeachMacWindow* window = [self focusedWindow];
  return [_runtime callGlobal:"peachReadCommands"
    arguments:@[window.windowId ?: @"", window.kind ?: @""]];
}
- (void)populateMenu:(NSMenu*)menu items:(NSArray*)items commands:(NSDictionary*)commands {
  for (id entry in items) {
    if ([entry isKindOfClass:NSDictionary.class]) {
      NSString* subLabel = entry[@"label"];
      NSArray* subItems = [entry[@"items"] isKindOfClass:NSArray.class] ? entry[@"items"] : nil;
      if (![subLabel isKindOfClass:NSString.class] || !subLabel.length || !subItems.count) continue;
      NSMenu* subMenu = [[NSMenu alloc] initWithTitle:subLabel];
      [self populateMenu:subMenu items:subItems commands:commands];
      if (!subMenu.numberOfItems) continue;
      NSMenuItem* subItem = [[NSMenuItem alloc] initWithTitle:subLabel action:nil keyEquivalent:@""];
      subItem.submenu = subMenu;
      [menu addItem:subItem];
      continue;
    }
    if (![entry isKindOfClass:NSString.class]) continue;
    NSString* identifier = entry;
    if ([identifier isEqualToString:@"-"]) {
      [menu addItem:NSMenuItem.separatorItem];
      continue;
    }
    NSDictionary* command = commands[identifier];
    if (!command) continue;
    NSString* role = command[@"role"];
    NSDictionary* shortcut = command[@"shortcut"];
    NSString* key = OneMacosKeyEquivalent([shortcut[@"key"] isKindOfClass:NSString.class] ? shortcut[@"key"] : @"");
    SEL action = role ? commandAction(role) : @selector(runMenuCommand:);
    NSMenuItem* item = [menu addItemWithTitle:command[@"label"] action:action keyEquivalent:key];
    if (!role || action == @selector(showSettings:)) item.target = self;
    item.representedObject = identifier;
    const NSUInteger flags = [shortcut[@"modifiers"] unsignedIntegerValue];
    item.keyEquivalentModifierMask =
      (flags & 1 ? NSEventModifierFlagShift : 0) |
      (flags & 2 ? NSEventModifierFlagControl : 0) |
      (flags & 4 ? NSEventModifierFlagOption : 0) |
      (flags & 8 ? NSEventModifierFlagCommand : 0);
    if (role) for (NSMenuItem* standard in _defaultMenus)
      for (NSMenuItem* defaultItem in standard.submenu.itemArray)
        if (defaultItem.action == action) defaultItem.hidden = YES;
  }
}
- (void)refreshMenus {
  if (!_defaultMenus) return;
  NSMenu* main = NSApp.mainMenu;
  NSMenu* windowsMenu = _defaultMenus[_defaultMenus.count - 2].submenu;
  NSMenu* helpMenu = _defaultMenus.lastObject.submenu;
  NSDictionary* snapshot = [self commandSnapshot];
  NSMutableDictionary* commands = [NSMutableDictionary new];
  for (NSDictionary* command in snapshot[@"commands"]) commands[command[@"id"]] = command;
  for (NSMenuItem* item in _desktopMenus) if (item.menu == main) [main removeItem:item];
  [_desktopMenus removeAllObjects];
  for (NSMenuItem* item in _defaultMenus) {
    item.hidden = NO;
    for (NSMenuItem* child in item.submenu.itemArray) child.hidden = NO;
  }
  PeachMacWindow* focused = [self focusedWindow];
  NSDictionary* definition = focused ? _desktop[@"windows"][focused.kind] : nil;
  for (NSString* label in definition[@"hideMenu"])
    [main itemWithTitle:label].hidden = YES;
  NSInteger customInsertIndex = [main indexOfItem:_defaultMenus[2]] + 1;
  for (NSDictionary* group in snapshot[@"menu"]) {
    NSString* label = group[@"label"];
    NSMenuItem* previous = [main itemWithTitle:label];
    if (previous) previous.hidden = YES;
    NSMenu* menu = [[NSMenu alloc] initWithTitle:label];
    NSMenuItem* top = [[NSMenuItem alloc] initWithTitle:label action:nil keyEquivalent:@""];
    top.submenu = menu;
    NSInteger position;
    if (previous) {
      position = [main indexOfItem:previous] + 1;
    } else if ([label isEqualToString:@"File"]) {
      position = [main indexOfItem:_defaultMenus[0]] + 1;
      customInsertIndex++;
    } else {
      position = customInsertIndex++;
    }
    [main insertItem:top atIndex:position];
    [_desktopMenus addObject:top];
    top.hidden = [definition[@"hideMenu"] containsObject:label];
    if ([label isEqualToString:@"Window"]) windowsMenu = menu;
    if ([label isEqualToString:@"Help"]) helpMenu = menu;
    [self populateMenu:menu items:group[@"items"] commands:commands];
  }
  NSApp.windowsMenu = windowsMenu;
  NSApp.helpMenu = helpMenu;
}
- (void)runMenuCommand:(NSMenuItem*)item {
  [self dispatchDesktop:"peachRunCommand" arguments:@[item.representedObject, [self focusedWindow].windowId ?: @""]];
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
  if (item.action == @selector(showSettings:)) return [self hasSettings];
  if (item.action == @selector(runMenuCommand:)) {
    for (NSDictionary* command in [self commandSnapshot][@"commands"]) {
      if (![item.representedObject isEqual:command[@"id"]]) continue;
      item.state = [command[@"checked"] boolValue] ? NSControlStateValueOn : NSControlStateValueOff;
      return [command[@"enabled"] boolValue];
    }
    return NO;
  }
  return YES;
}
- (void)finishHostStart {
  if (_running) return;
  _running = YES;
  if (_desktop) {
    [_runtime callGlobal:"peachDesktopStart" arguments:@[]];
    [self runTasks];
  } else {
    PeachMacRoot* root = _mainRoot;
    _mainRoot = nil;
    PeachMacWindow* window = [self makeWindow:@"main" kind:@"main" root:_nativeRoutes ? nil : root];
    [self connectWindow:window runtime:_runtime];
    if (_nativeRoutes) {
      root.frame = window.root.bounds;
      root.hidden = YES;
      [window.root addSubview:root];
      NSViewController* controller = [_nativeRoutes makeRootViewController];
      [window.contentViewController addChildViewController:controller];
      controller.view.frame = window.root.bounds;
      controller.view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
      [window.root addSubview:controller.view];
    }
    peach::host::loopFrame(_loop, CACurrentMediaTime() * 1000, 0);
    [self showNewWindow:window];
  }
  [self runTasks];
}
- (void)routePortalLayoutChanged {
  NSMutableArray* frames = [NSMutableArray new];
  double x = 0;
  for (NSString* name in _routePortalOrder.copy) {
    PeachMacRoutePortal* view = [_routePortals objectForKey:name];
    if (!view) { [_routePortalOrder removeObject:name]; continue; }
    const NSSize size = view.bounds.size;
    if (!view.window || size.width <= 0 || size.height <= 0) continue;
    view.coreOrigin = NSMakePoint(x, 0);
    [frames addObject:@{@"name": name, @"x": @(x), @"width": @(size.width), @"height": @(size.height)}];
    x += size.width;
  }
  NSData* json = [NSJSONSerialization dataWithJSONObject:frames options:NSJSONWritingSortedKeys error:nil];
  [_runtime portalFramesChanged:[[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding]];
}
- (NSView*)viewForRoutePortal:(NSString*)name {
  PeachMacRoutePortal* view = [_routePortals objectForKey:name];
  if (!view) {
    view = [PeachMacRoutePortal new];
    view.runtime = _runtime;
    view.wantsLayer = YES;
    __weak PeachMacApp* weak = self;
    view.layoutChanged = ^{ [weak routePortalLayoutChanged]; };
    [_routePortals setObject:view forKey:name];
    if (![_routePortalOrder containsObject:name]) [_routePortalOrder addObject:name];
  }
  return view;
}
- (BOOL)prepareNativeRoutes {
  NSString* package = [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachNativeRoutePackage"];
  if (!package.length) return YES;
  PeachMacLoadSwiftPackage(package);
  Class<PeachNativeRouteRoot> bridgeClass = NSClassFromString(@"OneNativeRouteBridge");
  _nativeRoutes = [bridgeClass shared];
  if (!_nativeRoutes) {
    fprintf(stderr, "could not load the Swift route root from %s\n", package.UTF8String);
    return NO;
  }
  if ([_nativeRoutes respondsToSelector:@selector(installSurfaceFactory:)]) {
    _routePortals = [NSMapTable strongToWeakObjectsMapTable];
    _routePortalOrder = [NSMutableArray new];
    __weak PeachMacApp* weak = self;
    __weak PeachMacRuntime* runtime = _runtime;
    _runtime.mount.portalView = ^NSView*(NSString* name) {
      PeachMacApp* owner = weak;
      return owner ? [owner->_routePortals objectForKey:name] : nil;
    };
    [_nativeRoutes installSurfaceFactory:^NSView*(NSString* name) { return [weak viewForRoutePortal:name]; }];
    [_nativeRoutes observe:^(NSString* requests) { [runtime routeRequestsChanged:requests]; }];
    id<PeachNativeRouteRoot> routes = _nativeRoutes;
    _runtime.onNavigate = ^NSString*(NSString* operation, NSString* path) {
      NSError* error;
      return [routes navigate:operation path:path error:&error] ? nil : error.localizedDescription;
    };
  }
  return YES;
}
- (void)startHost {
  if (_running) return;
  _nextIdleHeapCollection = CACurrentMediaTime() + idleHeapCollectionInterval;
  _windows = [NSMutableDictionary new];
  const NSSize contentSize = PEACH_MAC_INITIAL_CONTENT_SIZE;
  _mainRoot = [[PeachMacRoot alloc] initWithFrame:NSMakeRect(0, 0, contentSize.width, contentSize.height)];
  _mainRoot.wantsLayer = YES;
  _mainRoot.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  _runtime = [[PeachMacRuntime alloc] initWithRoot:_mainRoot];
  if (!_runtime || ![self prepareNativeRoutes]) { [NSApp terminate:nil]; return; }
  __weak PeachMacApp* weak = self;
  [_runtime setFunction:^id(NSArray* args) { return [weak desktopRequest:args]; } forGlobal:@"__peachDesktop"];
  _loop = peach::host::loopCreate(_runtime.context, [self loopHost]);
  _runtime.loop = _loop;
  const BOOL devMode = [NSBundle.mainBundle objectForInfoDictionaryKey:@"PeachBundleURL"] != nil;
  if (devMode) _runtime.onDevLoaded = ^{ [weak finishHostStart]; };
  os_signpost_interval_begin(peachMacTrace(), OS_SIGNPOST_ID_EXCLUSIVE, "Start");
  const BOOL started = [_runtime start];
  os_signpost_interval_end(peachMacTrace(), OS_SIGNPOST_ID_EXCLUSIVE, "Start");
  if (!started) { [NSApp terminate:nil]; return; }
  if (!devMode) [self finishHostStart];
}
- (void)applicationDidFinishLaunching:(NSNotification*)notification {
  _didFinishLaunching = YES;
  peachAppleStartUpdates();
  [self startHost];
  [self scheduleDefaultMenus];
}
- (void)runTasks {
  if (!_running) return;
  peach::host::loopRuntimeTurn(_loop);
  [self didWakeRuntime];
}
- (void)didWakeRuntime {
  if (!_running) return;
  if (_firstFrameShown && !_frameArmed) {
    const double now = CACurrentMediaTime();
    if (now >= _nextIdleHeapCollection) {
      bun_embed_collect_idle();
      _nextIdleHeapCollection = now + idleHeapCollectionInterval;
    }
  }
  // the display link first fires once the window server shows a window, so until then each task draws the frame
  if (!_linked && _frameArmed) peach::host::loopFrame(_loop, CACurrentMediaTime() * 1000, 0);
}
- (void)linkDisplayTo:(PeachMacWindow*)window {
  [_displayLink invalidate];
  _displayLink = nil;
  _linkWindow = window;
  if (!window) return;
  _displayLink = [window.root displayLinkWithTarget:self selector:@selector(frame:)];
  const float rate = (window.screen ?: NSScreen.mainScreen).maximumFramesPerSecond;
  _displayLink.preferredFrameRateRange = CAFrameRateRangeMake(rate, rate, rate);
  _displayLink.paused = !_frameArmed;
  // a display link on appkit's event loop can defer wheel delivery to the next vblank.
  peach::apple::scheduleDisplayLink(_displayLink);
}
static std::atomic<double> latestMacFrameTargetSec{0};
static std::atomic<double> latestMacFrameIntervalSec{0};

static void noteMacFrameDeadline(double targetSec, double intervalSec) {
  if (!(targetSec > 0) || intervalSec < 0.004 || intervalSec > 0.05) return;
  const double previous = latestMacFrameTargetSec.load(std::memory_order_relaxed);
  if (targetSec >= previous) {
    latestMacFrameTargetSec.store(targetSec, std::memory_order_relaxed);
    latestMacFrameIntervalSec.store(intervalSec, std::memory_order_relaxed);
  }
}

static bool readMacFrameDeadline(peach::runtime::FrameDeadline& frame) {
  frame.nowSec = CACurrentMediaTime();
  frame.targetSec = latestMacFrameTargetSec.load(std::memory_order_relaxed);
  frame.intervalSec = latestMacFrameIntervalSec.load(std::memory_order_relaxed);
  return frame.targetSec > 0 && frame.intervalSec > 0;
}

- (void)frame:(CADisplayLink*)display {
  if (_frameQueued.exchange(true)) return;
  const double timestamp = display.timestamp;
  const double targetTimestamp = display.targetTimestamp;
  const double intervalSec = targetTimestamp - timestamp;
  noteMacFrameDeadline(targetTimestamp, intervalSec);
  const double refreshIntervalMs = intervalSec * 1000;
  __weak PeachMacApp* weak = self;
  CFRunLoopRef main = CFRunLoopGetMain();
  CFRunLoopPerformBlock(main, kCFRunLoopCommonModes, ^{
    PeachMacApp* owner = weak;
    if (!owner) return;
    owner->_frameQueued = false;
    if (owner->_displayLink != display || display.paused) return;
    owner->_linked = YES;
    const double began = CACurrentMediaTime();
    owner->_lastFrameTime = began;
    peach::host::loopFrame(owner->_loop, timestamp * 1000, refreshIntervalMs);
    const double elapsedMs = (CACurrentMediaTime() - began) * 1000;
    // display time, refresh interval, main-thread work for the frame (ms)
    if (FILE* testFrames = testFrameLog()) {
      std::fprintf(testFrames, "%.3f %.3f %.3f\n", timestamp * 1000, refreshIntervalMs, elapsedMs);
      std::fflush(testFrames);
    }
  });
  CFRunLoopWakeUp(main);
}
- (void)noteUserInput {
  _lastUserInputTime = CACurrentMediaTime();
}
- (void)scheduleImmediateFrame {
  if (_immediateFrameQueued || !_running || !_linked || !_frameArmed || testFrameLog() != nullptr) return;
  _immediateFrameQueued = YES;
  __weak PeachMacApp* weak = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachMacApp* owner = weak;
    if (!owner) return;
    owner->_immediateFrameQueued = NO;
    if (!owner->_running || !owner->_frameArmed) return;
    const double now = CACurrentMediaTime();
    owner->_lastFrameTime = now;
    const double intervalSec = latestMacFrameIntervalSec.load(std::memory_order_relaxed);
    const double refreshMs = (intervalSec > 0.004 && intervalSec < 0.05) ? intervalSec * 1000.0 : 0.0;
    peach::host::loopFrame(owner->_loop, now * 1000.0, refreshMs);
    // flush CoreAnimation immediately for recent user input; let timer/animation wakes coalesce with vsync
    if (now - owner->_lastUserInputTime < 0.05) [CATransaction flush];
  });
}
- (void)flushClickFrame {
  const double now = CACurrentMediaTime();
  _lastUserInputTime = now;
  if (!_running || !_linked || !_frameArmed || testFrameLog() != nullptr ||
      _immediateFrameQueued || _frameQueued.load(std::memory_order_relaxed)) return;
  _lastInputFlush = now;
  [self scheduleImmediateFrame];
}
// runs the frame inside the scroll's own turn, so appkit commits the new offset and its rows together
- (void)drawScrolledRows {
  if (!_running || !_linked || testFrameLog() != nullptr) return;
  const double now = CACurrentMediaTime();
  _lastUserInputTime = _lastFrameTime = now;
  const double intervalSec = latestMacFrameIntervalSec.load(std::memory_order_relaxed);
  peach::host::loopFrame(_loop, now * 1000, intervalSec > 0.004 && intervalSec < 0.05 ? intervalSec * 1000 : 0);
}
- (void)flushInputFrame {
  const double now = CACurrentMediaTime();
  _lastUserInputTime = now;
  if (!_running || !_linked || !_frameArmed || testFrameLog() != nullptr ||
      _immediateFrameQueued || _frameQueued.load(std::memory_order_relaxed)) return;
  if (now - _lastInputFlush < 0.002) return;
  _lastInputFlush = now;
  [self scheduleImmediateFrame];
}
- (peach::host::LoopHost)loopHost {
  peach::host::LoopHost host;
  host.user = (__bridge void*)self;
  host.displayNowMs = [] { return CACurrentMediaTime() * 1000; };
  host.schedulerSliceMs = 2;
  host.schedulerFrameClock = readMacFrameDeadline;
  host.armFrame = [](void* user, double delayMs) {
    const bool armed = !std::isnan(delayMs);
    PeachMacApp* app = (__bridge PeachMacApp*)user;
    dispatch_block_t arm = ^{
      const BOOL wasArmed = app->_frameArmed;
      app->_frameArmed = armed;
      if (app->_displayLink) app->_displayLink.paused = !armed;
      // when waking from idle, run a coalesced frame on this runloop turn rather than
      // waiting a full vsync for the paused display link to resume.
      if (armed && !wasArmed && delayMs == 0 && app->_linked && testFrameLog() == nullptr &&
          !app->_immediateFrameQueued && !app->_frameQueued.load(std::memory_order_relaxed)) {
        const double now = CACurrentMediaTime();
        const double interval = latestMacFrameIntervalSec.load(std::memory_order_relaxed);
        const double minGap = (interval > 0.004 && interval < 0.05) ? interval * 0.5 : 0.008;
        if (now - app->_lastFrameTime >= minGap) [app scheduleImmediateFrame];
      }
    };
    if (NSThread.isMainThread) arm();
    else dispatch_async(dispatch_get_main_queue(), arm);
  };
  host.afterRuntimeWake = [](void* user) { [(__bridge PeachMacApp*)user didWakeRuntime]; };
  // the framework's turn also steps web animations, so it runs on every frame the loop runs
  host.turn = [](void* user, double timeMs) {
    PeachMacApp* app = (__bridge PeachMacApp*)user;
    NSArray<PeachMacWindow*>* windows = app->_windows.allValues;
    // resize the native window before the runtime samples its viewport
    for (PeachMacWindow* window in windows) [window flushResizeDrag];
    [app->_runtime turn:timeMs];
    for (PeachMacWindow* window in windows)
      if (window.runtime && window.runtime != app->_runtime) [window.runtime turn:timeMs];
    return true;
  };
  host.frameworkTurn = [](void* user, double timeMs) {
    [((__bridge PeachMacApp*)user)->_runtime frameworkTurn:timeMs];
  };
  host.frame = [](void* user, double timeMs) {
    PeachMacApp* app = (__bridge PeachMacApp*)user;
    const bool logging = testFrameLog() != nullptr;
    bool due = logging;
    for (PeachMacWindow* window in app->_windows.allValues) {
      if (!window.runtime) continue;
      const bool needed = window.liveResizing || window.geometryPending || window.runtime.needsFrames;
      if (app->_linked) window.linked = YES;
      if (!logging || needed || window.awaitingHandoffShow) [window draw:timeMs];
      if (window.awaitingHandoffShow && window.runtime.mount.viewCount > 0) {
        [app showNewWindow:window];
      }
      if (window == app->_launchWindow && !app->_launchScreenHeld) {
        app->_launchWindow = nil;
        [app showNewWindow:window];
        [app scheduleDefaultMenus];
      }
      due |= window.liveResizing || window.geometryPending || window.runtime.needsFrames;
    }
    peach::host::FrameResult result;
    result.nextDueMs = due ? INFINITY : NAN;
    return result;
  };
  return host;
}
- (void)geometryChanged:(PeachMacWindow*)window {
  if (_desktop && window.liveResizing && window.linked) {
    window.geometryPending = YES;
    [window wake];
  } else {
    [self stateChanged:window];
  }
}
- (void)windowDidResize:(NSNotification*)notification {
  PeachMacWindow* window = notification.object;
  [self geometryChanged:window];
}
- (void)windowDidMove:(NSNotification*)notification { [self geometryChanged:notification.object]; }
- (void)windowDidChangeScreen:(NSNotification*)notification {
  PeachMacWindow* window = notification.object;
  if (window == _linkWindow) {
    const float rate = (window.screen ?: NSScreen.mainScreen).maximumFramesPerSecond;
    _displayLink.preferredFrameRateRange = CAFrameRateRangeMake(rate, rate, rate);
  }
  [self stateChanged:window];
}
- (NSSize)windowWillResize:(NSWindow*)sender toSize:(NSSize)frameSize {
  if (![sender isKindOfClass:PeachMacWindow.class]) return frameSize;
  PeachMacWindow* window = (PeachMacWindow*)sender;
  if (!window.aspectLockActive || !(window.aspectLockRatio > 0)) return frameSize;
  const NSRect proposedContent = [window contentRectForFrameRect:NSMakeRect(0, 0, frameSize.width, frameSize.height)];
  const NSRect currentContent = [window contentRectForFrameRect:window.frame];
  const CGFloat extraW = window.aspectLockExtraWidth;
  const CGFloat extraH = window.aspectLockExtraHeight;
  const CGFloat ratio = window.aspectLockRatio;
  const CGFloat dw = std::fabs(NSWidth(proposedContent) - NSWidth(currentContent));
  const CGFloat dh = std::fabs(NSHeight(proposedContent) - NSHeight(currentContent));
  CGFloat devW = std::max<CGFloat>(160.0, NSWidth(proposedContent) - extraW);
  CGFloat devH = std::max<CGFloat>(160.0, NSHeight(proposedContent) - extraH);
  if (dw >= dh) {
    devH = devW / ratio;
  } else {
    devW = devH * ratio;
  }
  const NSRect visible = (window.screen ?: NSScreen.mainScreen).visibleFrame;
  const CGFloat maxDevW = std::max<CGFloat>(200.0, NSWidth(visible) - extraW);
  const CGFloat maxDevH = std::max<CGFloat>(200.0, NSHeight(visible) - extraH);
  if (devW > maxDevW) { devW = maxDevW; devH = devW / ratio; }
  if (devH > maxDevH) { devH = maxDevH; devW = devH * ratio; }
  const CGFloat minW = std::max(window.contentMinSize.width, extraW + 160.0);
  const CGFloat minH = std::max(window.contentMinSize.height, extraH + 160.0);
  if (devW + extraW < minW) { devW = minW - extraW; devH = devW / ratio; }
  if (devH + extraH < minH) { devH = minH - extraH; devW = devH * ratio; }
  const NSRect snapped = [window frameRectForContentRect:NSMakeRect(0, 0, std::round(devW + extraW), std::round(devH + extraH))];
  return snapped.size;
}
- (void)windowWillStartLiveResize:(NSNotification*)notification {
  PeachMacWindow* window = notification.object;
  [window peachCancelFrameAnimation];
  [window suspendZoomMenu];
  window.liveResizing = YES;
  [window.runtime liveResizeChanged:YES];
  [window wake];
}
- (void)windowDidEndLiveResize:(NSNotification*)notification {
  PeachMacWindow* window = notification.object;
  window.liveResizing = NO;
  [window resumeZoomMenu];
  [window.runtime liveResizeChanged:NO];
  [self stateChanged:window];
}
- (void)windowDidChangeBackingProperties:(NSNotification*)notification { [self stateChanged:notification.object]; }
- (void)windowDidBecomeKey:(NSNotification*)notification {
  PeachMacWindow* window = notification.object;
  [window.runtime becameKeyWindow];
  [self stateChanged:window];
  [self refreshMenus];
}
- (void)windowDidResignKey:(NSNotification*)notification { [self stateChanged:notification.object]; }
- (void)windowDidMiniaturize:(NSNotification*)notification { [self stateChanged:notification.object]; }
- (void)windowDidDeminiaturize:(NSNotification*)notification { [self stateChanged:notification.object]; }
- (void)windowDidEnterFullScreen:(NSNotification*)notification { [self stateChanged:notification.object]; }
- (void)windowDidExitFullScreen:(NSNotification*)notification { [self stateChanged:notification.object]; }
- (BOOL)windowShouldClose:(PeachMacWindow*)window {
  if (!_desktop) return YES;
  if (!window.awaitingClose) {
    window.awaitingClose = YES;
    [self dispatchDesktop:"peachDesktopCloseRequested" arguments:@[window.windowId]];
  }
  return NO;
}
- (void)windowWillClose:(NSNotification*)notification {
  PeachMacWindow* window = notification.object;
  [window peachCancelFrameAnimation];
  for (NSWindow* child in window.childWindows.copy) [child close];
  for (PeachMacWindow* panel in _windows.allValues)
    if (panel.dockOwner == window) [panel close];
  if (window.sheetParent) [window.sheetParent endSheet:window];
  [_windows removeObjectForKey:window.windowId];
  if (window == _linkWindow) [self linkDisplayTo:_windows.allValues.firstObject];
  PeachMacRuntime* runtime = window.runtime;
  window.runtime = nil;
  __weak PeachMacApp* weak = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachMacApp* owner = weak;
    if (!owner || !owner->_running) return;
    if (runtime != owner->_runtime) [runtime stop];
    [owner dispatchDesktop:"peachDesktopClosed" arguments:@[window.windowId]];
  });
}
- (BOOL)applicationShouldHandleReopen:(NSApplication*)application hasVisibleWindows:(BOOL)visible {
  if (_desktop) [self dispatchDesktop:"peachDesktopReopen" arguments:@[]];
  return YES;
}
- (void)application:(NSApplication*)application openURLs:(NSArray<NSURL*>*)urls {
  for (NSURL* url in urls) [self dispatchDesktop:"peachDesktopOpenURL" arguments:@[url.absoluteString]];
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)application {
  return !_desktop || [_desktop[@"lastWindowClosed"] isEqualToString:@"quit"];
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)application {
  if (!_desktop || !_running) return NSTerminateNow;
  [self dispatchDesktop:"peachDesktopQuitRequested" arguments:@[]];
  return NSTerminateLater;
}
- (void)applicationWillTerminate:(NSNotification*)notification {
  _running = NO;
  [_displayLink invalidate]; _displayLink = nil;
  peach::host::loopDestroy(_loop); _loop = nullptr;
  _runtime.loop = nullptr;
  [_runtime stop];
}
@end

int main(int argc, const char* argv[]) {
  @autoreleasepool {
    NSURL* appHome = OneMacIsolatedAppHome();
    if (appHome) setenv("PEACH_APP_HOME", appHome.path.fileSystemRepresentation, 1);
    if (appHome || [NSProcessInfo.processInfo.environment[@"PEACH_NO_KEYCHAIN_PROMPT"] isEqualToString:@"1"]) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      SecKeychainSetUserInteractionAllowed(false);
#pragma clang diagnostic pop
    }
    peach_core_impl::painterPrepareCoreText();
    NSApplication* app = NSApplication.sharedApplication;
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    PeachMacApp* delegate = [PeachMacApp new]; app.delegate = delegate;
    [app run];
  }
  return 0;
}
