#import "PeachMacSplit.h"
#import "PeachMac.h"
#import <objc/runtime.h>
#include "../core/core.h"
#include "peach_core_closure_fields.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace {
enum Pane { Sidebar, Content, SidebarHeader, Middle, PaneCount };
enum Edge { Left, Top, Right, Bottom, Width, Height, EdgeCount };
using Edges = std::array<std::optional<double>, EdgeCount>;
constexpr uint32_t kEdgeFields[EdgeCount] = {PEACH_FIELD_left, PEACH_FIELD_top, PEACH_FIELD_right, PEACH_FIELD_bottom,
  PEACH_FIELD_width, PEACH_FIELD_height};

// each pane keeps its inset from the host edge it sits nearer to, so a window resize lays the pane out in
// the same pass as the host instead of waiting for AppKit to report the new pane frame
Edges paneEdges(NSRect frame, NSSize host) {
  const double right = host.width - NSMaxX(frame), bottom = host.height - NSMaxY(frame);
  const bool fullHeight = NSMinY(frame) < 0.5 && std::fabs(bottom) < 0.5;
  const bool fromBottom = !fullHeight && bottom < NSMinY(frame);
  Edges edges;
  edges[Left] = NSMinX(frame);
  if (right < NSMinX(frame)) edges[Right] = right;
  else edges[Width] = NSWidth(frame);
  if (!fromBottom) edges[Top] = NSMinY(frame);
  if (fullHeight || fromBottom) edges[Bottom] = fullHeight ? 0.0 : bottom;
  if (!fullHeight) edges[Height] = NSHeight(frame);
  return edges;
}

NSRect paneFrame(NSView* pane, NSView* host, CALayer* presentedHost) {
  NSRect frame = [pane convertRect:pane.bounds toView:host];
  // appkit can move the split's layers between view layout callbacks
  if (presentedHost) {
    CALayer* presented = pane.layer.presentationLayer;
    if (presented.superlayer) {
      const CGRect rect = [presented convertRect:presented.bounds toLayer:presentedHost];
      const CGFloat scale = host.window.backingScaleFactor;
      frame.origin.x = std::round(CGRectGetMinX(rect) * scale) / scale;
      frame.size.width = std::round(CGRectGetMaxX(rect) * scale) / scale - frame.origin.x;
    }
  }
  return frame;
}
}

@interface PeachMacSplitView : NSSplitView
@end

@implementation PeachMacSplitView
- (NSColor*)dividerColor {
  return NSColor.clearColor;
}
- (void)drawDividerInRect:(NSRect)rect {
  (void)rect;
}
@end

@interface PeachMacSplit (SharedWindowState)
- (void)applySharedSidebarWidth:(CGFloat)width;
- (BOOL)isSplitVisible;
@end

// keeps every tab's split in a window at one shared sidebar width and ensures
// AppKit's toolbar tracking separator sees only the currently visible split
@interface PeachMacWindowSplitState : NSObject {
@public
  BOOL hasSharedSidebarHeaderEdges;
  peach_node sharedSidebarHeaderNode;
  Edges sharedSidebarHeaderEdges;
}
@property(nonatomic) BOOL hasSidebarWidth;
@property(nonatomic) CGFloat sidebarWidth;
@property(nonatomic, weak) PeachMacSplit* activeSplit;
- (void)registerSplit:(PeachMacSplit*)split;
- (void)unregisterSplit:(PeachMacSplit*)split;
- (void)activateSplit:(PeachMacSplit*)split inWindow:(NSWindow*)window;
- (void)updateSidebarWidth:(CGFloat)width from:(PeachMacSplit*)source;
@end

@implementation PeachMacWindowSplitState {
  NSHashTable<PeachMacSplit*>* _splits;
}
- (instancetype)init {
  if ((self = [super init])) {
    _splits = [NSHashTable weakObjectsHashTable];
  }
  return self;
}
- (void)registerSplit:(PeachMacSplit*)split {
  if (split) [_splits addObject:split];
}
- (void)unregisterSplit:(PeachMacSplit*)split {
  if (!split) return;
  [_splits removeObject:split];
  if (_activeSplit == split) _activeSplit = nil;
}
- (void)activateSplit:(PeachMacSplit*)split inWindow:(NSWindow*)window {
  if (!split || !window) return;
  NSViewController* contentController = window.contentViewController;
  if (!contentController) return;
  for (PeachMacSplit* other in _splits.allObjects) {
    if (other != split && other.parentViewController == contentController) {
      [other removeFromParentViewController];
    }
  }
  if (split.parentViewController != contentController) {
    [contentController addChildViewController:split];
  }
  _activeSplit = split;
  if (_hasSidebarWidth) {
    [split applySharedSidebarWidth:_sidebarWidth];
  }
}
- (void)updateSidebarWidth:(CGFloat)width from:(PeachMacSplit*)source {
  if (!std::isfinite(width) || width <= 0) return;
  if (_hasSidebarWidth && std::fabs(_sidebarWidth - width) < 0.5) return;
  _hasSidebarWidth = YES;
  _sidebarWidth = width;
  for (PeachMacSplit* sibling in _splits.allObjects) {
    if (sibling != source) [sibling applySharedSidebarWidth:width];
  }
}
@end

static PeachMacWindowSplitState* windowSplitState(NSWindow* window) {
  if (!window) return nil;
  static char splitStateKey;
  PeachMacWindowSplitState* state = objc_getAssociatedObject(window, &splitStateKey);
  if (!state) {
    state = [PeachMacWindowSplitState new];
    objc_setAssociatedObject(window, &splitStateKey, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  return state;
}

@implementation PeachMacSplit {
  peach_core* _core;
  peach_surface _surface;
  __weak NSView* _host;
  NSView* _sidebar;
  NSView* _content;
  NSView* _middle;
  NSSplitViewItem* _middleItem;
  PeachMacNavigationChrome* _chrome;
  std::optional<peach_container::MacChrome> _chromeSpec;

  NSSplitViewItem* _sidebarItem;
  NSSplitViewItemAccessoryViewController* _sidebarHeader;
  NSLayoutConstraint* _sidebarHeaderHeight;
  __weak NSView* _sharedSidebarHeader;
  CGFloat _sidebarWidth;
  std::array<peach_node, PaneCount> _panes;
  std::array<Edges, PaneCount> _lastEdges;
  BOOL _hasLayout;
  BOOL _layoutPending;
  BOOL _animating;
  BOOL _syncingWidth;
  BOOL _collapsed;
  BOOL _chromeDirty;
  __weak NSWindow* _chromeWindow;
  NSUInteger _transition;
  PeachMacContainerEmit _emit;
}

- (NSView*)detailPane { return _content; }

- (instancetype)initWithCore:(peach_core*)core chrome:(PeachMacNavigationChrome*)chrome {
  if ((self = [super initWithNibName:nil bundle:nil])) {
    _core = core;
    _chrome = chrome;
  }
  return self;
}

- (void)loadView {
  self.splitView = [PeachMacSplitView new];
  [super loadView];
  self.splitView.vertical = YES;
  self.splitView.dividerStyle = NSSplitViewDividerStyleThin;
  // omit legacy NSVisualEffectView so AppKit renders macOS 26+ floating Liquid Glass sidebar
  _sidebar = [PeachMacView new];
  NSViewController* sidebar = [NSViewController new];
  sidebar.view = _sidebar;
  _sidebarItem = [NSSplitViewItem sidebarWithViewController:sidebar];
  _sidebarItem.allowsFullHeightLayout = YES;
  _sidebarItem.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
  _sidebarItem.canCollapse = NO;
  _sidebarItem.collapseBehavior = NSSplitViewItemCollapseBehaviorPreferResizingSiblingsWithFixedSplitView;
  [self addSplitViewItem:_sidebarItem];
  [_sidebarItem addObserver:self forKeyPath:@"collapsed" options:NSKeyValueObservingOptionNew context:nil];

  _content = [PeachMacView new];
  // the sidebar fills the area outside the detail's leading safe edge with its own backdrop
  NSView* container = [NSView new];
  _content.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  [container addSubview:_content];
  NSViewController* detail = [NSViewController new];
  detail.view = container;
  NSSplitViewItem* contentItem = [NSSplitViewItem splitViewItemWithViewController:detail];
  // on macOS 26 this makes NSSplitView throw while it constrains the panes
  if (@available(macOS 27.0, *)) contentItem.automaticallyAdjustsSafeAreaInsets = YES;
  contentItem.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
  [self addSplitViewItem:contentItem];

  _sidebarHeader = [NSSplitViewItemAccessoryViewController new];
  _sidebarHeader.view = [PeachMacView new];
  _sidebarHeader.hidden = YES;
  // a soft edge fades out across the picker, leaving scrolled row titles legible behind its icons
  if (@available(macOS 26.1, *)) _sidebarHeader.preferredScrollEdgeEffectStyle = NSScrollEdgeEffectStyle.hardStyle;
  _sidebarHeaderHeight = [_sidebarHeader.view.heightAnchor constraintEqualToConstant:0];
  _sidebarHeaderHeight.active = YES;
  // keep the picker tight under the toolbar
  _sidebarHeader.automaticallyAppliesContentInsets = NO;
}

- (BOOL)isSplitVisible {
  return _host.window != nil && !_host.hiddenOrHasHiddenAncestor;
}

- (void)applySharedSidebarWidth:(CGFloat)width {
  if (!_sidebarItem) return;
  const CGFloat minimum = _sidebarItem.minimumThickness;
  const CGFloat maximum = _sidebarItem.maximumThickness > 0 ? _sidebarItem.maximumThickness : width;
  const CGFloat clamped = std::clamp(width, minimum, std::max(minimum, maximum));
  BOOL changed = std::fabs(_sidebarWidth - clamped) >= 0.5;
  _sidebarWidth = clamped;
  const CGFloat hostWidth = NSWidth(_host.bounds);
  if (hostWidth > 1) {
    const CGFloat fraction = clamped / hostWidth;
    if (std::fabs(_sidebarItem.preferredThicknessFraction - fraction) >= 1e-4) {
      _sidebarItem.preferredThicknessFraction = fraction;
      changed = YES;
    }
  }
  if (!_collapsed && self.splitView.arrangedSubviews.count > 1 && NSWidth(self.splitView.bounds) > clamped) {
    if (std::fabs(NSWidth(_sidebar.frame) - clamped) >= 0.5) {
      _syncingWidth = YES;
      [self.splitView setPosition:clamped ofDividerAtIndex:0];
      _syncingWidth = NO;
      changed = YES;
    }
  }
  if (changed) [self reportLayout];
}

// the toggle sidebar item and view menu ask the split's owner, which may keep its column
// visibility (configure collapses the sidebar once the owner accepts)
- (void)toggleSidebar:(id)sender {
  PeachMacSplit* target = windowSplitState(_host.window).activeSplit ?: self;
  if (target != self) {
    [target toggleSidebar:sender];
    return;
  }
  if (_emit) _emit(@"sidebarCollapsed", @{@"collapsed": @(!_collapsed)});
}

// appkit collapses the sidebar itself from the divider
- (void)observeValueForKeyPath:(NSString*)keyPath ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
  const BOOL collapsed = _sidebarItem.isCollapsed;
  if (collapsed == _collapsed) return;
  _collapsed = collapsed;
  if (_emit) _emit(@"sidebarCollapsed", @{@"collapsed": @(collapsed)});
}

- (void)configure:(const peach_container::MacSplit&)spec emit:(PeachMacContainerEmit)emit {
  _emit = emit;
  const bool chromeVisibilityChanged = _chromeSpec.has_value() != spec.chrome.has_value();
  const bool chromeChanged = _chromeSpec != spec.chrome;
  if (_host && _chromeSpec && !spec.chrome) [_chrome update:_host spec:nullptr back:nil emit:nil];
  _chromeSpec = spec.chrome;
  if (chromeChanged) _chromeDirty = YES;
  const std::array<peach_node, PaneCount> panes = {
    spec.sidebar, spec.content, spec.sidebarHeader, spec.middle,
  };
  BOOL layoutChanged = !_hasLayout;
  if (_panes != panes) {
    _hasLayout = NO;
    layoutChanged = YES;
  }
  _panes = panes;
  (void)self.view;
  if (_panes[Middle] && !_middleItem) {
    NSViewController* controller = [NSViewController new];
    _middle = [PeachMacView new];
    controller.view = _middle;
    _middleItem = [NSSplitViewItem splitViewItemWithViewController:controller];
    _middleItem.canCollapse = YES;
    [self insertSplitViewItem:_middleItem atIndex:1];
    layoutChanged = YES;
  } else if (!_panes[Middle] && _middleItem) {
    [self removeSplitViewItem:_middleItem];
    _middleItem = nil;
    _middle = nil;
    layoutChanged = YES;
  }
  if (_middleItem && _middleItem.collapsed != spec.middleCollapsed) {
    _middleItem.collapsed = spec.middleCollapsed;
    layoutChanged = YES;
  }
  if (!_host) _sidebarWidth = spec.sidebarWidth;
  const CGFloat minimum = spec.minSidebarWidth;
  const CGFloat maximum = spec.maxSidebarWidth;
  if (_sidebarItem.minimumThickness != minimum) {
    _sidebarItem.minimumThickness = minimum;
    layoutChanged = YES;
  }
  if (_sidebarItem.maximumThickness != maximum) {
    _sidebarItem.maximumThickness = maximum;
    layoutChanged = YES;
  }

  if (_sidebarHeaderHeight.constant != spec.sidebarHeaderHeight) {
    _sidebarHeaderHeight.constant = spec.sidebarHeaderHeight;
    _sidebarHeader.hidden = spec.sidebarHeaderHeight == 0;
    layoutChanged = YES;
  }

  {
    if (!_sidebarItem.canCollapse) _sidebarItem.canCollapse = YES;
    const BOOL nextCollapsed = spec.sidebarCollapsed;
    if (_collapsed != nextCollapsed) {
      _collapsed = nextCollapsed;
      layoutChanged = YES;
      if (_hasLayout && self.view.window && !self.view.hiddenOrHasHiddenAncestor && !chromeVisibilityChanged) {
        const NSUInteger transition = ++_transition;
        _animating = YES;
        __weak PeachMacSplit* weak = self;
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext* context) {
          context.allowsImplicitAnimation = YES;
          self->_sidebarItem.animator.collapsed = nextCollapsed;
        } completionHandler:^{
          PeachMacSplit* split = weak;
          if (!split || split->_transition != transition) return;
          split->_animating = NO;
          [split reportLayout];
        }];
      } else {
        ++_transition;
        _animating = NO;
        _sidebarItem.collapsed = nextCollapsed;
      }
    }
  }
  if (layoutChanged) [self reportLayout];
}

static void mountPane(NSView* pane, NSView* view) {
  if (!view || view.superview == pane) return;
  view.frame = pane.bounds;
  view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  [pane addSubview:view];
}

- (void)mountIn:(NSView*)host views:(NSDictionary<NSNumber*, NSView*>*)views surface:(peach_surface)surface {
  if (!host.window) return;
  _surface = surface;
  PeachMacWindowSplitState* state = windowSplitState(host.window);
  if (_host != host) {
    if (_host.window && _host.window != host.window) {
      [windowSplitState(_host.window) unregisterSplit:self];
    }
    _host = host;
    _hasLayout = NO;
    _chromeDirty = YES;
    [state registerSplit:self];
    if (state.hasSidebarWidth) _sidebarWidth = state.sidebarWidth;
    const CGFloat minimum = _sidebarItem.minimumThickness;
    const CGFloat maximum = _sidebarItem.maximumThickness > 0 ? _sidebarItem.maximumThickness : _sidebarWidth;
    const CGFloat clamped = std::clamp(_sidebarWidth, minimum, std::max(minimum, maximum));
    _sidebarWidth = clamped;
    _syncingWidth = YES;
    _sidebarItem.preferredThicknessFraction = clamped / MAX(1, NSWidth(host.bounds));
    host.window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    self.view.frame = host.bounds;
    self.view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [host addSubview:self.view];
    [_sidebarItem addTopAlignedAccessoryViewController:_sidebarHeader];
    if (!host.hiddenOrHasHiddenAncestor) [state activateSplit:self inWindow:host.window];
    [self applySharedSidebarWidth:clamped];
    _syncingWidth = NO;
    [self reportLayout];
  } else if (!host.hiddenOrHasHiddenAncestor && state.activeSplit != self) {
    [state activateSplit:self inWindow:host.window];
    if (_sharedSidebarHeader) {
      // ensure the persistent header matches this tab's sidebar visibility without forcing Yoga relayout
      NSView* headerPane = _sidebarHeader.view;
      const BOOL hosted = headerPane && headerPane.window == host.window && !headerPane.hiddenOrHasHiddenAncestor;
      NSView* overlayHost = _sharedSidebarHeader.superview;
      if (overlayHost && hosted) {
        NSRect overlayFrame = paneFrame(headerPane, overlayHost, nil);
        if (_sharedSidebarHeader.hidden) _sharedSidebarHeader.hidden = NO;
        if (!NSEqualRects(_sharedSidebarHeader.frame, overlayFrame)) {
          _sharedSidebarHeader.frame = overlayFrame;
          [self reportLayout];
        } else if (!state->hasSharedSidebarHeaderEdges || state->sharedSidebarHeaderNode != _panes[SidebarHeader]) {
          [self reportLayout];
        }
      } else if (!_sharedSidebarHeader.hidden) {
        _sharedSidebarHeader.hidden = YES;
      }
    }
  }
  if (_chromeSpec && (_chromeDirty || _chromeWindow != host.window)) {
    _chromeDirty = NO;
    _chromeWindow = host.window;
    __weak PeachMacSplit* weak = self;
    [_chrome update:host spec:&*_chromeSpec back:nil activate:^{
      PeachMacSplit* split = weak;
      if (!split || !split->_host.window) return;
      [windowSplitState(split->_host.window) activateSplit:split inWindow:split->_host.window];
    } splitView:self.splitView emit:_emit];
  }
  mountPane(_sidebar, views[@(_panes[Sidebar])]);
  mountPane(_middle, views[@(_panes[Middle])]);
  mountPane(_content, views[@(_panes[Content])]);
  NSView* headerView = views[@(_panes[SidebarHeader])];
  if (headerView && [headerView isDescendantOf:_host]) {
    _sharedSidebarHeader = nil;
    mountPane(_sidebarHeader.view, headerView);
  } else {
    _sharedSidebarHeader = headerView;
    NSView* overlayHost = host.window.contentView;
    if (headerView && overlayHost && headerView.superview != overlayHost) {
      [overlayHost addSubview:headerView positioned:NSWindowAbove relativeTo:nil];
    }
  }
}

- (void)viewDidLayout {
  [super viewDidLayout];
  [self reportLayout];
}

- (void)splitViewDidResizeSubviews:(NSNotification*)notification {
  [super splitViewDidResizeSubviews:notification];
  if (!_syncingWidth && !_collapsed && !_animating && [self isSplitVisible]) {
    const CGFloat width = NSWidth(_sidebar.frame);
    const CGFloat minimum = _sidebarItem.minimumThickness;
    const CGFloat maximum = _sidebarItem.maximumThickness > 0 ? _sidebarItem.maximumThickness : width;
    if (width >= minimum - 1.0 && width <= std::max(minimum, maximum) + 1.0 &&
        std::fabs(_sidebarWidth - width) >= 0.5) {
      _sidebarWidth = width;
      [_chrome rebindSidebarTrackingSeparator];
      [windowSplitState(_host.window) updateSidebarWidth:width from:self];
    }
  }
  [self reportLayout];
}

- (void)reportLayout {
  if (!_host.window || _layoutPending) return;
  _layoutPending = YES;
  if (_core->services.request_frame) _core->services.request_frame(_core->services.user, _surface);
}

- (BOOL)flushLayout {
  if (!_layoutPending) return NO;
  if (!_host.window || _host.hiddenOrHasHiddenAncestor) return NO;
  _layoutPending = NO;
  const BOOL sent = [self sendLayout];
  if (_animating) [self reportLayout];
  return sent;
}

// panes the mount just resized send their new sizes now, so their content lays out in this frame
- (BOOL)settleLayoutDuringLiveResize:(BOOL)liveResize {
  NSView* host = _host;
  if (!host.window || host.hiddenOrHasHiddenAncestor) return NO;
  if (_hasLayout && (_animating || !_layoutPending)) return NO;
  if (_hasLayout && (liveResize || host.inLiveResize)) return NO;
  [host layoutSubtreeIfNeeded];
  return [self flushLayout];
}

- (BOOL)sendLayout {
  NSView* host = _host;
  if (!host.window || host.hiddenOrHasHiddenAncestor) return NO;
  NSView* container = _content.superview;
  NSRect detail = container.bounds;
  const NSEdgeInsets insets = container.safeAreaInsets;
  const BOOL rtl = container.userInterfaceLayoutDirection == NSUserInterfaceLayoutDirectionRightToLeft;
  const CGFloat leading = std::clamp(rtl ? insets.right : insets.left, 0.0, NSWidth(detail));
  if (!rtl) detail.origin.x += leading;
  detail.size.width -= leading;
  if (!NSEqualRects(_content.frame, detail)) _content.frame = detail;
  if (NSIsEmptyRect(_content.bounds)) return NO;
  CALayer* presentedHost = _animating ? host.layer.presentationLayer : nil;
  PeachMacWindowSplitState* state = windowSplitState(host.window);
  NSView* views[] = {_sidebar, _content, _sidebarHeader.view, _middle};
  std::array<Edges, PaneCount> edges;
  std::array<bool, PaneCount> changed;
  for (size_t index = 0; index < edges.size(); ++index) {
    NSView* pane = views[index];
    if (!pane) { changed[index] = false; continue; }
    const BOOL hosted = pane.window == host.window && !pane.hiddenOrHasHiddenAncestor;
    if (index == SidebarHeader && _sharedSidebarHeader) {
      NSView* overlayHost = _sharedSidebarHeader.superview;
      if (overlayHost && hosted) {
        CALayer* overlayPresented = _animating ? overlayHost.layer.presentationLayer : nil;
        NSRect overlayFrame = paneFrame(pane, overlayHost, overlayPresented);
        if (_sharedSidebarHeader.hidden) _sharedSidebarHeader.hidden = NO;
        if (!NSEqualRects(_sharedSidebarHeader.frame, overlayFrame)) _sharedSidebarHeader.frame = overlayFrame;
        edges[index] = {0.0, 0.0, std::nullopt, std::nullopt, NSWidth(overlayFrame), NSHeight(overlayFrame)};
      } else {
        if (!_sharedSidebarHeader.hidden) _sharedSidebarHeader.hidden = YES;
        edges[index] = _lastEdges[index];
      }
      const BOOL sharedMatches = state && state->hasSharedSidebarHeaderEdges &&
        state->sharedSidebarHeaderNode == _panes[index] && state->sharedSidebarHeaderEdges == edges[index];
      changed[index] = _panes[index] && hosted && !sharedMatches;
      continue;
    }
    NSRect frame = hosted ? paneFrame(pane, host, presentedHost) : pane.bounds;
    if (!hosted) frame.origin.x = -NSWidth(frame);
    if (index == Content && hosted) edges[index] = {NSMinX(frame), 0, 0, 0};
    else edges[index] = paneEdges(frame, host.bounds.size);
    changed[index] = _panes[index] && (!_hasLayout || edges[index] != _lastEdges[index]);
  }
  if (std::ranges::none_of(changed, [](bool changed) { return changed; })) {
    _hasLayout = YES;
    return NO;
  }

  peach_txn* txn;
  if (peach_txn_begin(_core, _surface, &txn) != PEACH_OK) return NO;
  txn->deferLayout = true;
  for (size_t index = 0; index < changed.size(); ++index) {
    if (!changed[index]) continue;
    peach_closure_style_entry style[EdgeCount];
    for (size_t edge = 0; edge < EdgeCount; ++edge) {
      const std::optional<double> value = edges[index][edge];
      style[edge] = {kEdgeFields[edge], value ? PEACH_STYLE_POINT : PEACH_STYLE_UNSET, {value.value_or(0)}};
    }
    if (peach_txn_set_style(txn, _panes[index], reinterpret_cast<const uint8_t*>(style), sizeof style) != PEACH_OK) {
      peach_txn_abandon(txn);
      return NO;
    }
  }
  if (peach_txn_commit(txn) != PEACH_OK) {
    peach_txn_abandon(txn);
    return NO;
  }
  if (state && changed[SidebarHeader] && _sharedSidebarHeader) {
    state->hasSharedSidebarHeaderEdges = YES;
    state->sharedSidebarHeaderNode = _panes[SidebarHeader];
    state->sharedSidebarHeaderEdges = edges[SidebarHeader];
  }
  _lastEdges = edges;
  _hasLayout = YES;
  return YES;
}

- (void)close {
  NSWindow* window = _host.window;
  if (window) [windowSplitState(window) unregisterSplit:self];
  if (_sharedSidebarHeader && (!window || !windowSplitState(window).activeSplit))
    _sharedSidebarHeader.hidden = YES;
  _sharedSidebarHeader = nil;
  if (_host && _chromeSpec) [_chrome update:_host spec:nullptr back:nil emit:nil];
  [_sidebarItem removeObserver:self forKeyPath:@"collapsed"];
  [self.view removeFromSuperview];
  [self removeFromParentViewController];
  _host = nil;
}
@end
