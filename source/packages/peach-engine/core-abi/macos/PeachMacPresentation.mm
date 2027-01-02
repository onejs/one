#import "PeachMacPresentation.h"
#include "../core/core.h"
#include "../peach_core_gesture.h"
#include "../peach_core_mount.h"
#include <cmath>


@interface PeachMacPresentationView : PeachMacSelectionView
@property(nonatomic) peach_core* core;
@property(nonatomic) peach_surface surface;
@property(nonatomic) peach_node content;
@property(nonatomic) BOOL inWindow;
@property(nonatomic, weak) NSView* keyTarget;
@property(nonatomic, copy) void (^wake)(void);
@property(nonatomic, copy) void (^cancel)(void);
@end

@implementation PeachMacPresentationView {
  NSTrackingArea* _tracking;
}
- (void)updateTrackingAreas {
  [super updateTrackingAreas];
  if (_tracking) {
    [self removeTrackingArea:_tracking];
    _tracking = nil;
  }
  if (_inWindow) return;
  _tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
    options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingInVisibleRect |
      NSTrackingActiveInKeyWindow owner:self userInfo:nil];
  [self addTrackingArea:_tracking];
}
- (peach_core*)selectionCore { return _core; }
- (peach_surface)selectionSurface { return _surface; }
- (NSPoint)selectionOrigin {
  if (_inWindow) return NSZeroPoint;
  peach_element_geometry geometry{};
  if (peach_node_read_geometry(_core, _content, &geometry) != PEACH_OK) return NSMakePoint(NAN, NAN);
  return NSMakePoint(geometry.client_rect.x, geometry.client_rect.y);
}
- (void)pointer:(NSEvent*)event phase:(peach_pointer_phase)phase {
  const NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  const NSPoint origin = self.selectionOrigin;
  if (!std::isfinite(origin.x)) return;
  const peach_pointer_point at{1, 0, origin.x + point.x, origin.y + point.y};
  peach_mount_input_pointers_in_root(_core, _surface, _inWindow ? PEACH_NODE_NONE : _content,
      phase, &at, 1, event.timestamp * 1000);
  if (phase == PEACH_POINTER_DOWN) [self focusDrawingSelection];
  if (_wake) _wake();
}
- (void)mouseDown:(NSEvent*)event { [self pointer:event phase:PEACH_POINTER_DOWN]; }
- (void)mouseDragged:(NSEvent*)event { [self pointer:event phase:PEACH_POINTER_MOVE]; }
- (void)mouseUp:(NSEvent*)event { [self pointer:event phase:PEACH_POINTER_UP]; }
- (void)scrollWheel:(NSEvent*)event {
  if (!_inWindow) [super scrollWheel:event];
}
- (void)hover:(NSEvent*)event phase:(peach_hover_phase)phase {
  if (_inWindow) return;
  peach_element_geometry geometry{};
  if (peach_node_read_geometry(_core, _content, &geometry) != PEACH_OK) return;
  const NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  const double x = geometry.client_rect.x + point.x, y = geometry.client_rect.y + point.y;
  peach_core_impl::hoverInput(_core, _surface, phase, 1, x, y, event.timestamp * 1000,
    peach_mount_hit_test_in_root(_core, _surface, _content, x, y));
  PeachMacPointerOverText(peach_input_hover_text(_core, _surface));
  if (_wake) _wake();
}
- (void)mouseMoved:(NSEvent*)event { [self hover:event phase:PEACH_HOVER_MOVE]; }
- (void)mouseExited:(NSEvent*)event { [self hover:event phase:PEACH_HOVER_EXIT]; }
- (void)keyDown:(NSEvent*)event {
  if (event.keyCode == 53 && _cancel) _cancel();
  else [_keyTarget keyDown:event];
}
- (void)keyUp:(NSEvent*)event { [_keyTarget keyUp:event]; }
- (void)cancelOperation:(id)sender { if (_cancel) _cancel(); }
@end

@interface PeachMacPresentation () <NSPopoverDelegate, NSWindowDelegate>
@end

static uint64_t nextPresentationOrder = 0;

@implementation PeachMacPresentation {
  peach_core* _core;
  PeachMacPresentationView* _surfaceView;
  NSView* _mounted;
  NSPopover* _popover;
  NSPanel* _sheet;
  BOOL _isPopover, _isSheet, _open, _notify;
  NSUInteger _revision, _eventCount, _closingRevision;
  NSSize _size;
  BOOL (^_request)(NSUInteger);
  void (^_dismissed)(NSUInteger, NSUInteger);
}
- (instancetype)initWithCore:(peach_core*)core popover:(BOOL)popover sheet:(BOOL)sheet {
  if ((self = [super init])) {
    _core = core;
    _isPopover = popover;
    _isSheet = !popover && sheet;
  }
  return self;
}
- (BOOL)isOpen { return _open; }
- (PeachMacPresentationView*)ensureSurfaceView {
  if (!_surfaceView) {
    _surfaceView = [PeachMacPresentationView new];
    _surfaceView.wantsLayer = YES;
    _surfaceView.core = _core;
    __weak PeachMacPresentation* weak = self;
    _surfaceView.cancel = ^{ [weak requestClose]; };
  }
  return _surfaceView;
}
- (NSWindow*)window { return (_isPopover || _isSheet) ? _surfaceView.window : nil; }
- (void)configure:(const peach_container::DesktopPresentation&)spec request:(BOOL (^)(NSUInteger))request
    dismissed:(void (^)(NSUInteger, NSUInteger))dismissed {
  _request = request;
  _dismissed = dismissed;
  _content = spec.content;
  _source = spec.source;
  const NSUInteger revision = spec.revision;
  if (revision != _revision) {
    _revision = revision;
    _eventCount = 0;
  }
  if (spec.acknowledged >= _eventCount) {
    if (!_open && spec.open) _order = ++nextPresentationOrder;
    _open = spec.open;
  }
  _size = NSMakeSize(spec.width, spec.height);
}
- (void)mountIn:(NSView*)anchor host:(NSView*)host content:(NSView*)content surface:(peach_surface)surface {
  const BOOL inWindow = !_isPopover && !_isSheet;
  if (!_open) {
    _notify = NO;
    [_popover close];
    if (_sheet) [_sheet.sheetParent endSheet:_sheet];
    if (inWindow) {
      [_surfaceView removeFromSuperview];
      [_mounted removeFromSuperview];
      _mounted = nil;
    }
    return;
  }
  NSWindow* ownerWindow = inWindow ? host.window : anchor.window;
  if (!ownerWindow || !content || _size.width <= 0 || _size.height <= 0) return;
  PeachMacPresentationView* surfaceView = [self ensureSurfaceView];
  surfaceView.inWindow = inWindow;
  surfaceView.content = _content;
  surfaceView.surface = surface;
  surfaceView.keyTarget = host ?: ownerWindow.contentView;
  surfaceView.wake = _wake;
  if (_mounted != content) {
    [_mounted removeFromSuperview];
    _mounted = content;
    [surfaceView addSubview:content];
    content.autoresizingMask = inWindow ? NSViewNotSizable : (NSViewWidthSizable | NSViewHeightSizable);
  }
  if (inWindow) {
    peach_element_geometry geometry{};
    const NSPoint origin = peach_node_read_geometry(_core, _content, &geometry) == PEACH_OK
      ? NSMakePoint(geometry.client_rect.x, geometry.client_rect.y) : NSZeroPoint;
    content.frame = (NSRect){origin, _size};
    const BOOL newlyMounted = surfaceView.superview != host;
    surfaceView.frame = host.bounds;
    surfaceView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    if (newlyMounted || host.subviews.lastObject != surfaceView)
      [host addSubview:surfaceView positioned:NSWindowAbove relativeTo:nil];
    if (newlyMounted) {
      NSResponder* responder = ownerWindow.firstResponder;
      if (![responder isKindOfClass:NSView.class] || ![(NSView*)responder isDescendantOf:surfaceView])
        [ownerWindow makeFirstResponder:surfaceView];
      if (_wake) _wake();
    }
    return;
  }
  content.frame = (NSRect){NSZeroPoint, _size};
  if (_isPopover) {
    if (!_popover) {
      _popover = [NSPopover new];
      _popover.behavior = NSPopoverBehaviorTransient;
      _popover.delegate = self;
      _popover.contentViewController = [NSViewController new];
      _popover.contentViewController.view = _surfaceView;
    }
    _popover.contentSize = _size;
    if (!_popover.isShown) {
      [_popover showRelativeToRect:anchor.bounds ofView:anchor preferredEdge:NSRectEdgeMaxY];
      NSWindow* window = _surfaceView.window;
      if (window.firstResponder == window) [window makeFirstResponder:_surfaceView];
    }
  } else if (!_sheet) {
    _sheet = [[NSPanel alloc] initWithContentRect:(NSRect){NSZeroPoint, _size}
      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
      backing:NSBackingStoreBuffered defer:NO];
    NSViewController* controller = [NSViewController new];
    controller.view = _surfaceView;
    _sheet.contentViewController = controller;
    _sheet.delegate = self;
    if (_sheet.firstResponder == _sheet) [_sheet makeFirstResponder:_surfaceView];
    __weak PeachMacPresentation* weak = self;
    [ownerWindow beginSheet:_sheet completionHandler:^(NSModalResponse) {
      [weak didClose];
    }];
    if (_wake) _wake();
  } else {
    [_sheet setContentSize:_size];
  }
}
- (BOOL)shouldClose {
  const NSUInteger revision = _revision;
  if (!_open || !_request || !_request(revision) || !_open || revision != _revision) return NO;
  _notify = YES;
  _closingRevision = revision;
  return YES;
}
- (void)requestClose {
  if (![self shouldClose]) return;
  if (_popover) [_popover close];
  else if (_sheet) [_sheet.sheetParent endSheet:_sheet];
  else {
    [_surfaceView removeFromSuperview];
    [self didClose];
  }
}
- (BOOL)popoverShouldClose:(NSPopover*)popover { return [self shouldClose]; }
- (void)popoverDidClose:(NSNotification*)notification { [self didClose]; }
- (BOOL)windowShouldClose:(NSWindow*)window {
  [self requestClose];
  return NO;
}
- (void)didClose {
  _sheet = nil;
  [_mounted removeFromSuperview];
  _mounted = nil;
  const BOOL notify = _notify && _open && _closingRevision == _revision;
  _notify = NO;
  if (notify) {
    _open = NO;
    if (_dismissed) _dismissed(++_eventCount, _revision);
  }
}
- (void)close {
  _open = NO;
  _notify = NO;
  _request = nil;
  _dismissed = nil;
  _popover.delegate = nil;
  [_popover close];
  _popover = nil;
  _sheet.delegate = nil;
  if (_sheet) [_sheet.sheetParent endSheet:_sheet];
  _sheet = nil;
  [_surfaceView removeFromSuperview];
  [_mounted removeFromSuperview];
  _mounted = nil;
}
@end
