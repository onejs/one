#import "PeachSwiftUI.h"
#import "PeachGestures.h"
#import "PeachPlatform.h"
#include "../../native/core/containers/swift_ui_record.h"
#include "PeachSwiftUIControls.h"
#include "../peach_core_css.h"
#include <utility>
#include <vector>

static NSDictionary* swiftUIControl(NSString* name) {
  if (NSArray* generated = PeachSwiftUIControls()[name]) return generated[4];
  return PeachSwiftUIContainers()[name][1];
}

template <typename Props>
static OneNativeArrangementModifiers* PeachArrangementModifiers(const Props& p) {
  auto number = [](double value) -> NSNumber* { return value >= 0 ? @(value) : nil; };
  return [[OneNativeArrangementModifiers alloc] initWithSplitRatio:number(p.splitRatio)
    splitMinHorizontal:number(p.splitMinHorizontal) splitIdealHorizontal:number(p.splitIdealHorizontal)
    splitMaxHorizontal:number(p.splitMaxHorizontal) splitMinVertical:number(p.splitMinVertical)
    splitIdealVertical:number(p.splitIdealVertical) splitMaxVertical:number(p.splitMaxVertical)
    splitMinWidth:number(p.splitMinWidth) splitIdealWidth:number(p.splitIdealWidth)
    splitMaxWidth:number(p.splitMaxWidth) splitMinHeight:number(p.splitMinHeight)
    splitIdealHeight:number(p.splitIdealHeight) splitMaxHeight:number(p.splitMaxHeight)
    splitFixedHorizontal:p.splitFixedHorizontal ? @YES : nil splitFixedVertical:p.splitFixedVertical ? @YES : nil
    overlayEdge:p.overlayEdge.length ? p.overlayEdge : nil];
}

// OneNativeContainerComponentView's composableFor: rejects a React Native view in every build;
// each Fabric component view is an RCTViewComponentView.
static void raiseInvalidChild(NSString* container, UIView* child) {
  [NSException raise:@"OneNativeInvalidChild"
              format:@"RCTViewComponentView (testID %@) is not a One Native control. The One Native "
                     @"container %@ takes One Native children; wrap React Native content in iOS.Slot.",
                     child.accessibilityIdentifier ?: @"none", container];
}

static void completeAction(NSString* identifier, NSDictionary* result) {
  OneNativeAsyncActionModule* action = [OneNativeAsyncActionModule new];
  if (!result) [action complete:identifier];
  else {
    NSString* value = [result[@"value"] isKindOfClass:NSString.class] ? result[@"value"] : nil;
    NSString* error = [result[@"error"] isKindOfClass:NSString.class] ? result[@"error"] : nil;
    [action completeString:identifier value:value error:error];
  }
}

#if PEACH_DEFER_SWIFTUI
extern "C" __attribute__((visibility("default"))) const PeachSwiftUIBindings* OneSwiftUIBindings() {
  static const PeachSwiftUIBindings bindings = {swiftUIControl, completeAction};
  return &bindings;
}
#else
NSDictionary* PeachSwiftUIControl(NSString* name) { return swiftUIControl(name); }
void PeachSwiftUICompleteAction(NSString* identifier, NSDictionary* result) {
  completeAction(identifier, result);
}
#endif

@implementation PeachSwiftUI {
  UIView* _view;
  __weak UIView* _deferredView;
  OneNativeDeferredRow* _deferredRow;
  OneNativeArrangementItem* _arrangementItem;
  OneNativeTabItem* _tabItem;
  NSArray<OneNativeTabItem*>* _pages;
  Class _kind;
  NSString* _type;
  struct Child { peach_node node; __weak PeachSwiftUI* control; };
  std::vector<Child> _nodes;
  std::vector<Child> _placedNodes;
  __weak id<PeachViewLookup> _placedViews;
  NSArray* _children;
  NSArray<UIView*>* _portableViews;
  BOOL _portableFillsBounds;
  NSArray<UIView*>* _options;
  UIView* _content;
  peach_node _contentNode;
  PeachProjectedInputView* _presentedInput;
  OneNativeContentMount* _uikitContent;
  PeachContainerEmit _emit;
  NSData* _record;
  std::optional<peach_container::SwiftUIHeader> _header;
  // the record's props, after its header and swiftStyle
  std::optional<peach_container::Reader> _props;
  NSDictionary* _swiftStyle;
  NSString* _sdkModifiers;
  std::vector<peach_container::SwiftUIOption> _optionsSource;
  NSDictionary* _style;
  NSDictionary<NSString*, NSString*>* _cssColorSources;
  NSDictionary<NSString*, NSString*>* _cssColors;
  NSDictionary<NSString*, UIColor*>* _platformColors;
  NSDictionary<NSString*, UIColor*>* _resolvedCSSColors;
  PeachSwiftUIConfigure _generated;
  BOOL _nativeLayout;
  BOOL _composed;
  BOOL _coreMeasuredLeaf;
  BOOL _deferred;
  BOOL _measurementChanged;
  BOOL _splitColumnPending;
  BOOL _measuresHeight;
  BOOL _respectsProposedHeight;
  BOOL _initialHeightLaidOut;
  CGFloat _measuredHeight;
  CALayer* _contentPaint;
  PeachLeafMeasure* _intrinsic;
  CGFloat _intrinsicWidth;
  BOOL _intrinsicDirty;
  BOOL _hasReportedLayout;
  CGRect _reportedLayout;
}
- (instancetype)init {
  if ((self = [super init])) {
    _children = @[];
    _measuredHeight = NAN;
    _intrinsicDirty = YES;
  }
  return self;
}
- (void)setHeightChanged:(void (^)(CGFloat))heightChanged {
  _heightChanged = [heightChanged copy];
  if (heightChanged && isfinite(_measuredHeight)) heightChanged(_measuredHeight);
}
- (BOOL)usesSectionRowBoundaryIn:(id<PeachContainer>)parent {
  return [_type isEqual:@"OneNativeSwipeActions"] && [(id)parent isKindOfClass:PeachSwiftUI.class] &&
    [((PeachSwiftUI*)parent)->_type isEqual:@"OneNativeSection"];
}
- (BOOL)composeIn:(id<PeachContainer>)parent rowChildren:(NSArray*)children measuredLeaf:(BOOL)measuredLeaf {
  _coreMeasuredLeaf = measuredLeaf;
  PeachSwiftUI* composer = [(id)parent isKindOfClass:PeachSwiftUI.class] ? (PeachSwiftUI*)parent : nil;
  _composed = composer && !composer->_nativeLayout;
  PeachSwiftUI* rowContent = nil;
  for (id child in children) {
    if (![child isKindOfClass:PeachSwiftUI.class]) { rowContent = nil; break; }
    NSString* type = ((PeachSwiftUI*)child)->_type;
    if ([type isEqual:@"OneNativeSwipeActionsActions"]) continue;
    if (![type isEqual:@"OneNativeButton"] || rowContent) { rowContent = nil; break; }
    rowContent = (PeachSwiftUI*)child;
  }
  const BOOL deferredRow = _composed && rowContent;
  const BOOL deferred = _composed && (composer->_deferred || deferredRow);
  if (_deferred != deferred) {
    UIView* view = [self existingView];
    _view = deferred ? nil : view;
    _deferredView = deferred ? view : nil;
    _deferred = deferred;
  }
  if (deferredRow && !_deferredRow) {
    __weak PeachSwiftUI* weakSelf = self;
    _deferredRow = [[OneNativeDeferredRow alloc] initWithCreateView:^UIView* {
      return [weakSelf realize];
    } releaseView:^(UIView* view) {
      [weakSelf releaseDeferredView:view];
    }];
  }
  if (deferredRow) {
    [_deferredRow configureListRowModifiers:_sdkModifiers contentModifiers:rowContent->_sdkModifiers];
  } else {
    _deferredRow = nil;
  }
  if (_composed) {
    _intrinsic = nil;
    // a composed label contributes its intrinsic size to its parent
    if (std::exchange(_intrinsicDirty, NO)) composer->_intrinsicDirty = YES;
  }
  return _composed;
}
- (CALayer*)contentPaintLayer { return _contentPaint; }
- (OneNativeGlassView*)glassViewAffectedByLayer:(CALayer*)changed {
  UIView* view = [self existingView];
  if (![view isKindOfClass:OneNativeGlassView.class] || !view.window) return nil;
  if (changed && view.layer.superlayer != changed.superlayer) {
    CALayer* ancestor = view.layer;
    while (ancestor && ancestor != changed) ancestor = ancestor.superlayer;
    if (!ancestor) return nil;
  }
  return static_cast<OneNativeGlassView*>(view);
}
- (UIView*)existingView { return _view ?: _deferredView; }
- (UIView*)accessibilityView { return [self existingView]; }
- (BOOL)usesCSSColors { return _cssColors.count != 0; }
- (BOOL)composed { return _composed; }
- (BOOL)coreMeasuredLeaf { return _coreMeasuredLeaf; }
- (BOOL)measuresIntrinsicWidth {
  static NSSet<NSString*>* const intrinsicLeaves = [NSSet setWithArray:@[
    @"OneNativeButton", @"OneNativeText", @"OneNativeLabel", @"OneNativeImage",
  ]];
  return _type != nil && [intrinsicLeaves containsObject:_type];
}
- (void)markIntrinsicDirty { _intrinsicDirty = YES; }
- (BOOL)safeAreaFree {
  static NSSet<NSString*>* const leafControls = [NSSet setWithArray:@[
    @"OneNativeImage", @"OneNativeText", @"OneNativeButton", @"OneNativeLabel",
    @"OneNativeProgressView", @"OneNativeToggle", @"OneNativeSlider", @"OneNativeStepper",
    @"OneNativeSystemSwitch", @"OneNativeSystemRadio", @"OneNativeSystemSlider", @"OneNativeSystemDatePicker",
    @"OneNativeSystemColorPicker",
    @"OneNativePicker", @"OneNativeMenu", @"OneNativeShareLink",
    @"OneNativeGlass", @"OneNativeGlassEffectContainer",
    @"OneNativeRectangle", @"OneNativeRoundedRectangle", @"OneNativeUnevenRoundedRectangle",
    @"OneNativeConcentricRectangle", @"OneNativeLinearGradient", @"OneNativeRadialGradient",
    @"OneNativeAngularGradient",
    @"OneNativeCircle", @"OneNativeCapsule", @"OneNativeEllipse",
    @"OneNativeSpacer", @"OneNativeDivider", @"OneNativeEmptyView", @"OneNativeContentUnavailableView",
  ]];
  return _type != nil && [leafControls containsObject:_type];
}
// a control of the page's own takes no style of swiftui's, which could draw it anywhere
- (BOOL)staysInFrame { return _header && _header->domControl && self.safeAreaFree; }
- (void)updateCSSColors:(peach_node)node core:(peach_core*)core {
#ifndef PEACH_NO_CSS_CASCADE
  NSMutableDictionary<NSString*, UIColor*>* colors = [NSMutableDictionary dictionaryWithCapacity:_cssColors.count];
  for (NSString* field in _cssColors) {
    NSString* value = _cssColors[field];
    double rgba[4];
    if (peach_node_css_color(core, node, value.UTF8String, [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding], rgba))
      colors[field] = [UIColor colorWithRed:rgba[0] green:rgba[1] blue:rgba[2] alpha:rgba[3]];
  }
  if ([_resolvedCSSColors isEqual:colors]) return;
  _resolvedCSSColors = colors;
  _intrinsicDirty = YES;
  if (_splitColumnPending) return;
  if (UIView* view = [self existingView]) [self configureView:view previous:&*_props changed:NO];
#endif
}
- (BOOL)canWaitFor:(NSString*)kind record:(NSData*)record {
  // the form controls that are as large whatever their value
  static NSSet<NSString*>* const controls = [NSSet setWithArray:@[
    @"OneNativeSystemSwitch", @"OneNativeSystemRadio", @"OneNativeSystemSlider", @"OneNativeSystemColorPicker",
  ]];
  if (!_type || ![controls containsObject:_type] || ![kind isEqualToString:@"swiftUI"]) return NO;
  auto in = peach_container::Reader::open({static_cast<const uint8_t*>(record.bytes), record.length});
  const auto next = in ? peach_container::readSwiftUIHeader(*in) : std::nullopt;
  return next && next->domControl && [_type isEqual:PeachRecordString(next->control)];
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  NSData* bytes = [record copy];
  auto in = peach_container::Reader::open({static_cast<const uint8_t*>(bytes.bytes), bytes.length});
  auto header = in ? peach_container::readSwiftUIHeader(*in) : std::nullopt;
  if (!header) [NSException raise:NSInvalidArgumentException format:@"invalid SwiftUI control record"];
  NSString* control = PeachRecordString(header->control);
  if (_type && header->domControl && ![_type isEqual:control]) [self detach];
  // the previous props read from the previous record, which stays alive until configured
  NSData* previous = _record;
  const auto previousProps = _props;
  _emit = emit;
  const BOOL changed = !previous || ![previous isEqualToData:bytes];
  _measurementChanged = changed;
  if (changed) _intrinsicDirty = YES;
  if (!changed && [self existingView]) return;
  const auto style = PeachSwiftUIReadStyle(*in);
  if (!in->ok()) [NSException raise:NSInvalidArgumentException format:@"invalid SwiftUI control record"];
  _record = bytes;
  _header = std::move(header);
  _props = in;
  _tabItem = nil;
  _swiftStyle = style.style;
  _sdkModifiers = style.style[@"sdkModifiers"];
  NSDictionary* colors = style.cssColors;
  if (_cssColorSources != colors && ![_cssColorSources isEqual:colors]) {
    _cssColorSources = colors;
    NSMutableDictionary* css = nil;
    NSMutableDictionary* platform = nil;
    for (NSString* field in colors) {
      NSString* source = colors[field];
      if (UIColor* color = PeachPlatformColor(source)) {
        if (!platform) platform = [NSMutableDictionary dictionary];
        platform[field] = color;
      } else {
        if (!css) css = [NSMutableDictionary dictionary];
        css[field] = source;
      }
    }
    _platformColors = platform;
    _cssColors = css;
    _resolvedCSSColors = nil;
  }
  if (!_kind) {
    _type = control;
    NSArray* generated = PeachSwiftUIControls()[_type];
    _kind = generated ? generated[0] : PeachSwiftUIContainers()[_type][0];
    if (!_kind) [NSException raise:NSInvalidArgumentException format:@"SwiftUI control %@ is not linked", _type];
    _generated = generated ? (PeachSwiftUIConfigure)[generated[1] pointerValue] : nil;
    _nativeLayout = generated && [generated[2] boolValue];
    _measuresHeight = generated && [generated[5] boolValue];
    _respectsProposedHeight = generated && [generated[6] boolValue];
  }
  NSAssert([_type isEqual:control], @"a SwiftUI control cannot change type");
  if (UIView* view = [self existingView]) {
    // the core can defer layout after accepting the record. publish column chrome during
    // placement so a title cannot reach swiftui while its content is still awaiting mount.
    if ([view isKindOfClass:OneNativeNavigationSplitViewColumnView.class]) _splitColumnPending = YES;
    else [self configureView:view previous:previousProps ? &*previousProps : nullptr changed:YES];
  } else if (_nativeLayout) [self realize];
}
- (NSString*)type { return _type; }
- (BOOL)intrinsicHeight { return _header && (_header->intrinsicHeight || !_respectsProposedHeight); }
- (UIView*)realize {
  if (UIView* existing = [self existingView]) return existing;
  if (!_kind) return nil;
  UIView* view = [_kind new];
  if (_deferred) _deferredView = view;
  else _view = view;
  if (_nativeLayout) {
    _contentPaint = [CALayer layer];
    [view.layer insertSublayer:_contentPaint atIndex:0];
  }
  [self configureView:view previous:nullptr changed:YES];
  if (_deferred) [self placeView:view in:nil views:_placedViews];
  return view;
}
- (void)releaseDeferredView:(UIView*)view {
  if (!_deferred || !view || _deferredView != view) return;
  for (const auto& child : _placedNodes) {
    PeachSwiftUI* control = child.control;
    if (control) [control releaseDeferredView:control->_deferredView];
  }
  _deferredView = nil;
  _arrangementItem = nil;
  _tabItem = nil;
  _pages = nil;
  _children = @[];
  _portableViews = nil; _portableFillsBounds = NO; _intrinsicDirty = YES;
  _options = nil; _content = nil; _contentNode = 0; _style = nil; _contentPaint = nil;
}
- (void)configureView:(UIView*)nativeView previous:(const peach_container::Reader*)previous changed:(BOOL)changed {
  _tabItem = nil;
  const auto& header = *_header;
  NSMutableDictionary* style = [_swiftStyle mutableCopy] ?: [NSMutableDictionary new];
  if (_platformColors) [style addEntriesFromDictionary:_platformColors];
  if (_resolvedCSSColors) [style addEntriesFromDictionary:_resolvedCSSColors];
  _style = style;
  __weak PeachSwiftUI* weakSelf = self;
  PeachSwiftUIEmit forward = ^(NSString* name, NSDictionary* payload) {
    PeachSwiftUI* owner = weakSelf;
    if (!owner) return;
    if ([name isEqual:@"height"]) {
      // OneNativeMeasuredComponentDescriptor overrides explicit RN style.height whenever RespectProposedHeight is false
      const BOOL overridesHeight =
          !owner->_respectsProposedHeight && owner->_header && !owner->_header->intrinsicHeight;
      if (!owner->_composed && (!owner->_coreMeasuredLeaf || overridesHeight) &&
          owner->_view.bounds.size.width > 0) {
        owner->_initialHeightLaidOut = YES;
        owner->_measuredHeight = [payload[@"height"] doubleValue];
        if (owner.heightChanged) owner.heightChanged(owner->_measuredHeight);
      }
    } else if (owner->_emit) owner->_emit(name, payload);
  };
  NSString* identifier = PeachRecordString(header.identifier);
  if (_generated) {
    _generated(nativeView, header, *_props, previous, style, forward);
    if (header.domOptions && (!_options || *header.domOptions != _optionsSource)) {
      NSMutableArray* children = [NSMutableArray arrayWithCapacity:header.domOptions->size()];
      for (const auto& option : *header.domOptions) {
        OneNativeTextView* text = [OneNativeTextView new];
        [text configure:PeachRecordString(option.label)];
        NSArray* modifiers = @[@[@"tag", PeachRecordString(option.key)],
          @[@"disabled", option.disabled ? @"true" : @"false"]];
        NSData* data = [NSJSONSerialization dataWithJSONObject:modifiers options:0 error:nil];
        [text configureStyle:@{@"sdkModifiers": [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]}];
        [children addObject:text];
      }
      _options = children;
      _optionsSource = *header.domOptions;
    }
    if (![nativeView respondsToSelector:@selector(configureAccessibility:hint:value:identifier:)])
      nativeView.accessibilityIdentifier = identifier;
    // a presentation sizes itself from its React content's laid-out size
    if (header.contentWidth && header.contentHeight && [nativeView isKindOfClass:OneNativePopoverView.class])
      [(OneNativePopoverView*)nativeView setMeasuredSize:CGSizeMake(*header.contentWidth, *header.contentHeight)];
    return;
  }
  void (^sdkEvent)(NSString*, NSString*) = ^(NSString* name, NSString* value) {
    forward(@"onNativeSDKEvent", @{@"name": name, @"value": value});
  };
  auto props = *_props;
  if (header.domControl &&
      ([nativeView isKindOfClass:OneNativeSystemSliderView.class] ||
       [nativeView isKindOfClass:OneNativeSystemDatePickerView.class])) {
    UIView* control = nativeView.accessibilityElements.firstObject;
    control.accessibilityIdentifier = identifier;
    control.accessibilityValue = PeachRecordString(header.value);
  }
  if ([nativeView isKindOfClass:OneNativeSwitchView.class]) {
    OneNativeSwitchView* view = static_cast<OneNativeSwitchView*>(nativeView);
    const auto p = peach_swiftui::readOneNativeSystemSwitch(props);
    [view setCheckbox:p.checkbox];
    [view configure:p.value acknowledgedEvent:PeachSwiftUIInteger(p.acknowledged)
      revision:PeachSwiftUIInteger(p.revision) label:p.label ?: @""
      hidesLabel:p.hidesLabel disabled:p.disabled hint:p.hint ?: @"" tint:p.tint];
    if (header.domControl) {
      UIView* target = view.isAccessibilityElement ? view : view.accessibilityElements.firstObject;
      target.accessibilityIdentifier = identifier;
      if (NSString* value = PeachRecordString(header.value); value.length)
        target.accessibilityValue = value;
    }
    view.onChange = ^(BOOL value, NSInteger count, NSInteger revision) {
      forward(@"toggleChanged", @{@"value": @(value), @"eventCount": @(count), @"revision": @(revision)});
    };
  } else if ([nativeView isKindOfClass:OneNativeSystemRadioView.class]) {
    const auto p = peach_swiftui::readOneNativeSystemRadio(props);
    [static_cast<OneNativeSystemRadioView*>(nativeView) configure:p.value label:p.label ?: @"" hint:p.hint ?: @""
      disabled:p.disabled tint:p.tint];
  } else if ([nativeView isKindOfClass:OneNativeSystemSliderView.class]) {
    OneNativeSystemSliderView* view = static_cast<OneNativeSystemSliderView*>(nativeView);
    const auto p = peach_swiftui::readOneNativeSystemSlider(props);
    view.onChange = ^(double value, NSInteger count, NSInteger revision) {
      forward(@"onSystemSliderChange", @{@"value": @(value), @"eventCount": @(count), @"revision": @(revision)});
    };
    [view configure:p.value acknowledgedEvent:PeachSwiftUIInteger(p.acknowledgedEvent)
      revision:PeachSwiftUIInteger(p.revision) minimum:p.minimum maximum:p.maximum step:p.step
      ticks:p.ticks label:p.label ?: @"" hint:p.hint ?: @"" disabled:p.disabled tint:p.tint];
  } else if ([nativeView isKindOfClass:OneNativeSystemColorPickerView.class]) {
    OneNativeSystemColorPickerView* view = static_cast<OneNativeSystemColorPickerView*>(nativeView);
    const auto p = peach_swiftui::readOneNativeSystemColorPicker(props);
    view.onChange = ^(NSString* value, NSInteger count, NSInteger revision) {
      forward(@"onSystemColorChange", @{@"value": value, @"eventCount": @(count), @"revision": @(revision)});
    };
    [view configure:p.value ?: @"" acknowledgedEvent:PeachSwiftUIInteger(p.acknowledgedEvent)
      revision:PeachSwiftUIInteger(p.revision) label:p.label ?: @"" hint:p.hint ?: @""
      identifier:identifier ?: @"" disabled:p.disabled];
  } else if ([nativeView isKindOfClass:OneNativeSystemDatePickerView.class]) {
    OneNativeSystemDatePickerView* view = static_cast<OneNativeSystemDatePickerView*>(nativeView);
    const auto p = peach_swiftui::readOneNativeSystemDatePicker(props);
    view.onChange = ^(double value, NSInteger count, NSInteger revision) {
      forward(@"onSystemDateChange", @{@"value": @(value), @"eventCount": @(count), @"revision": @(revision)});
    };
    [view configure:p.value acknowledgedEvent:PeachSwiftUIInteger(p.acknowledgedEvent)
      revision:PeachSwiftUIInteger(p.revision) minimum:p.minimum maximum:p.maximum
      components:p.components ?: @"" label:p.label ?: @"" hint:p.hint ?: @"" disabled:p.disabled];
  } else if ([nativeView isKindOfClass:PeachSystemDialogView.class]) {
    PeachSystemDialogView* view = static_cast<PeachSystemDialogView*>(nativeView);
    const auto p = peach_swiftui::readPeachSystemDialog(props);
    view.onChange = ^(BOOL value, NSInteger count, NSInteger revision) {
      forward(@"onSystemDialogChange", @{@"value": @(value), @"eventCount": @(count), @"revision": @(revision)});
    };
    view.onAction = ^(NSString* identifier) { forward(@"onSystemDialogAction", @{@"id": identifier}); };
    if (changed) [view setActions:p.actions];
    [view configure:p.value acknowledgedEvent:PeachSwiftUIInteger(p.acknowledgedEvent)
      revision:PeachSwiftUIInteger(p.revision) title:p.title ?: @"" message:p.message ?: @""
      asSheet:p.asSheet];
  } else if ([nativeView isKindOfClass:OneNativeArrangementView.class]) {
    OneNativeArrangementView* view = (OneNativeArrangementView*)nativeView;
    if (changed) {
      const auto p = peach_swiftui::readOneNativeArrangementView(props);
      [view configureWithStyle:p.arrangementViewStyle ?: @"automatic"
        splitAxes:p.splitAxes ?: @"both" overlayAxes:p.overlayAxes ?: @"both"
        modifiers:PeachArrangementModifiers(p)];
    }
    [view configureStyle:style]; view.onSDKEvent = sdkEvent;
    view.accessibilityIdentifier = identifier;
  } else if ([_type isEqual:@"OneNativeArrangementSlot"]) {
    if (changed) _arrangementItem = nil;
    nativeView.accessibilityIdentifier = identifier;
  } else if ([nativeView isKindOfClass:OneNativeNavigationSplitViewView.class]) {
    OneNativeNavigationSplitViewView* view = (OneNativeNavigationSplitViewView*)nativeView;
    const auto p = peach_swiftui::readOneNativeNavigationSplitView(props);
    [view configureWithColumnVisibility:p.columnVisibility ?: @"automatic"
      columnVisibilityIsControlled:p.columnVisibilityIsControlled
      preferredCompactColumn:p.preferredCompactColumn ?: @"sidebar"
      preferredCompactColumnIsControlled:p.preferredCompactColumnIsControlled];
    [view configureStyle:style]; view.onSDKEvent = sdkEvent;
    view.onColumnVisibilityChange = ^(NSString* visibility) {
      forward(@"onNativeNavigationSplitViewColumnVisibilityChange", @{@"visibility": visibility});
    };
    view.onPreferredCompactColumnChange = ^(NSString* column) {
      forward(@"onNativeNavigationSplitViewPreferredCompactColumnChange", @{@"column": column});
    };
  } else if ([nativeView isKindOfClass:OneNativeNavigationSplitViewColumnView.class]) {
    OneNativeNavigationSplitViewColumnView* view = (OneNativeNavigationSplitViewColumnView*)nativeView;
    [view configureWithColumn:peach_swiftui::readOneNativeNavigationSplitViewColumn(props).column ?: @""
      style:style];
    view.onSDKEvent = sdkEvent;
  } else if ([nativeView isKindOfClass:OneNativeTabViewView.class]) {
    OneNativeTabViewView* view = (OneNativeTabViewView*)nativeView;
    const auto p = peach_swiftui::readOneNativeTabView(props);
    [view configureWithTabViewStyle:p.tabViewStyle ?: @"automatic"
      tabBarVisibility:p.tabBarVisibility ?: @"automatic" customization:p.customization ?: @""
      customizable:p.customizable bottomAccessoryEnabled:p.bottomAccessoryEnabled];
    [view configureStyle:style];
    [view setSelection:p.selection ?: @"" acknowledgedEvent:PeachSwiftUIInteger(p.acknowledgedEvent)
      revision:PeachSwiftUIInteger(p.revision)];
    view.onSDKEvent = sdkEvent;
    view.onSelection = ^(NSString* selection, NSInteger count, NSInteger revision) {
      forward(@"onNativeTabViewSelectionChange", @{@"selection": selection, @"eventCount": @(count), @"revision": @(revision)});
    };
    view.onAction = ^(NSString* tabId) { forward(@"onNativeTabViewAction", @{@"tabId": tabId}); };
    view.onCustomization = ^(NSString* customization) {
      forward(@"onNativeTabViewCustomizationChange", @{@"customization": customization});
    };
  } else if ([nativeView isKindOfClass:OneNativeNavigationStackView.class]) {
    OneNativeNavigationStackView* view = (OneNativeNavigationStackView*)nativeView;
    [view configureStyle:style]; view.onSDKEvent = sdkEvent;
  } else if ([nativeView isKindOfClass:OneNativeToolbarMarkerView.class]) {
    NSString *kind = @"item", *placement = nil, *sizing = nil, *label = nil, *systemImage = nil, *defaultItem = nil;
    if ([_type isEqual:@"OneNativeToolbarItem"]) {
      placement = peach_swiftui::readOneNativeToolbarItem(props).placement;
    } else if ([_type isEqual:@"OneNativeToolbarItemGroup"]) {
      const auto p = peach_swiftui::readOneNativeToolbarItemGroup(props);
      kind = @"group"; placement = p.placement; label = p.label; systemImage = p.systemImage;
    } else if ([_type isEqual:@"OneNativeToolbarSpacer"]) {
      const auto p = peach_swiftui::readOneNativeToolbarSpacer(props);
      kind = @"spacer"; placement = p.placement; sizing = p.sizing;
    } else {
      const auto p = peach_swiftui::readOneNativeToolbarDefaultItem(props);
      kind = @"defaultItem"; placement = p.placement; defaultItem = p.kind;
    }
    OneNativeToolbarMarkerView* view = (OneNativeToolbarMarkerView*)nativeView;
    [view configureWithKind:kind placement:placement ?: @"automatic"
      sizing:sizing ?: @"flexible" label:label ?: @""
      systemImage:systemImage ?: @"" defaultItem:defaultItem ?: @""];
    [view configureStyle:style]; [view setOnSDKEvent:sdkEvent];
  } else if ([nativeView isKindOfClass:OneNativeUIKitHostView.class]) {
    OneNativeUIKitHostView* view = (OneNativeUIKitHostView*)nativeView;
    [view configureAccessibility:PeachRecordString(header.label) ?: @"" hint:PeachRecordString(header.hint) ?: @""
      value:PeachRecordString(header.value) ?: @"" identifier:identifier ?: @""];
    [view configureWithViewId:PeachSwiftUIDouble(peach_swiftui::readOneNativeUIKitHost(props).viewId)];
  } else if ([_type isEqual:@"OneNativeContent"]) {
    const auto p = peach_swiftui::readOneNativeContent(props);
    if (!_uikitContent) _uikitContent = [OneNativeContentMount new];
    [_uikitContent configureWithContentId:(NSInteger)PeachSwiftUIDouble(p.contentId)
      sourceId:(NSInteger)PeachSwiftUIDouble(p.sourceId) item:(NSInteger)PeachSwiftUIDouble(p.item)
      height:PeachSwiftUIDouble(p.height) estimatedHeight:PeachSwiftUIDouble(p.estimatedHeight)];
  } else if ([nativeView isKindOfClass:OneNativeContainerSlotView.class]) {
    OneNativeContainerSlotView* view = (OneNativeContainerSlotView*)nativeView;
    const auto p = peach_swiftui::readOneNativeContainerSlot(props);
    [view configureWithHeight:PeachSwiftUIDouble(p.height) width:PeachSwiftUIDouble(p.width)];
    [view configureSwiftStyle:style]; view.onSwiftStyleEvent = sdkEvent;
  }
  if ([nativeView isKindOfClass:OneNativeContainerView.class]) {
    OneNativeContainerView* view = (OneNativeContainerView*)nativeView;
    [view configureSwiftStyle:style]; view.onSwiftStyleEvent = sdkEvent;
    view.accessibilityIdentifier = identifier;
  }
}
- (void)child:(peach_node)node { [self child:node control:nil]; }
- (void)child:(peach_node)node control:(PeachSwiftUI*)control { _nodes.push_back({node, control}); }
- (BOOL)usesSlottedBounds {
  return [_type isEqual:@"OneNativeTab"] || [_type isEqual:@"OneNativeArrangementSlot"];
}
- (OneNativeArrangementItem*)arrangementItem {
  UIView* view = [self realize];
  if (!_arrangementItem) {
    __weak PeachSwiftUI* weakSelf = self;
    auto props = *_props;
    const auto p = peach_swiftui::readOneNativeArrangementSlot(props);
    _arrangementItem = [[OneNativeArrangementItem alloc] initWithPlacement:p.placement ?: @""
      view:view onLayout:^(CGRect frame) { [weakSelf layout:frame]; }
      modifiers:PeachArrangementModifiers(p)];
  }
  return _arrangementItem;
}
- (OneNativeTabItem*)tabItem {
  if (_tabItem) return _tabItem;
  UIView* view = [self realize];
  view.accessibilityElementsHidden = _header->accessibilityElementsHidden;
  __weak PeachSwiftUI* weakSelf = self;
  auto props = *_props;
  const auto p = peach_swiftui::readOneNativeTab(props);
  OneNativeTabItem* item = [[OneNativeTabItem alloc] initWithId:p.tabId kind:p.kind
    title:p.title systemImage:p.systemImage badge:p.badge role:p.tabRole
    slotHeight:PeachSwiftUIDouble(p.slotHeight) tabModifiers:p.tabModifiers view:view
    onLayout:^(CGRect frame) { [weakSelf layout:frame]; }];
  [item configureStyle:_style];
  item.emit = ^(NSString* name, NSString* value) {
    PeachSwiftUI* owner = weakSelf;
    if (owner && owner->_emit) owner->_emit(@"sdk", @{@"name": name, @"value": value});
  };
  return _tabItem = item;
}
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  _placedNodes.swap(_nodes);
  _nodes.clear();
  _placedViews = views;
  UIView* view = _deferred ? [self existingView] : [self realize];
  if (view) {
    [self placeView:view in:container views:views];
    if (std::exchange(_splitColumnPending, NO))
      [self configureView:view previous:nullptr changed:YES];
  }
  if (!_deferred) {
    _placedNodes.clear();
    _placedViews = nil;
  }
}
- (void)placeView:(UIView*)nativeView in:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_nativeLayout) {
    NSMutableArray<UIView*>* children = [NSMutableArray arrayWithCapacity:_placedNodes.size()];
    for (const auto& child : _placedNodes) if (UIView* view = [views viewForNode:child.node]) [children addObject:view];
    if (![_children isEqualToArray:children]) {
      for (UIView* child in _children) if (child.superview == nativeView) [child removeFromSuperview];
      for (UIView* child in children) [nativeView addSubview:child];
      _children = children;
    }
    if (container) {
      if (nativeView.superview != container) [container addSubview:nativeView];
      if (!CGRectEqualToRect(nativeView.frame, container.bounds)) nativeView.frame = container.bounds;
    }
    return;
  }
  NSMutableArray* next = _options ? [_options mutableCopy] : [NSMutableArray new];
  NSMutableArray<OneNativeTabItem*>* pages = [NSMutableArray new];
  const BOOL tabs = [nativeView isKindOfClass:OneNativeTabViewView.class];
  const BOOL pager = [nativeView isKindOfClass:OneNativeSwiftPagerView.class];
  const BOOL glass = [nativeView isKindOfClass:OneNativeGlassView.class];
  OneNativeArrangementView* arrangement = [nativeView isKindOfClass:OneNativeArrangementView.class]
    ? (OneNativeArrangementView*)nativeView : nil;
  OneNativeArrangementItem *primary = nil, *secondary = nil;
  UIView* content = nil;
  peach_node contentNode = 0;
  NSMutableArray<UIView*>* portableViews = glass ? [NSMutableArray new] : nil;
  const BOOL composes = [nativeView isKindOfClass:OneNativeContainerView.class] && !pager &&
    ![nativeView isKindOfClass:OneNativePopoverView.class] && ![self usesSlottedBounds];
  for (const auto& child : _placedNodes) {
    if (_options || _header->domReplaced) break;
    PeachSwiftUI* owner = child.control;
    if ((tabs || pager) && owner && [owner->_type isEqual:@"OneNativeTab"])
      [pages addObject:[owner tabItem]];
    else if (arrangement && owner && [owner->_type isEqual:@"OneNativeArrangementSlot"]) {
      OneNativeArrangementItem* item = [owner arrangementItem];
      if ([item.placement isEqual:@"primary"]) primary = item;
      else secondary = item;
    }
    else if (owner) [next addObject:(id)owner->_deferredRow ?: [owner realize]];
    else if (glass) {
      UIView* proxy = [views viewForNode:child.node];
      if (proxy) [portableViews addObject:proxy];
    }
    else if (composes) raiseInvalidChild(_type, [views viewForNode:child.node]);
    else {
      UIView* proxy = [views viewForNode:child.node];
      NSAssert(!content && proxy, @"a SwiftUI slot requires one React content container");
      content = proxy;
      contentNode = child.node;
    }
  }
  _contentNode = contentNode;
  if (arrangement) {
    NSAssert(!content && !next.count, @"an arrangement requires pane children");
    [arrangement setPanesWithPrimary:primary secondary:secondary];
  } else if ([nativeView isKindOfClass:OneNativeNavigationSplitViewView.class]) {
    NSAssert(!content, @"a split view requires column children");
    OneNativeNavigationSplitViewView* view = (OneNativeNavigationSplitViewView*)nativeView;
    if (![_children isEqualToArray:next]) {
      for (UIView* child in _children) [view unmountColumn:(OneNativeNavigationSplitViewColumnView*)child];
      for (UIView* child in next) {
        NSAssert([child isKindOfClass:OneNativeNavigationSplitViewColumnView.class], @"a split view requires column children");
        [child removeFromSuperview]; [view mountColumn:(OneNativeNavigationSplitViewColumnView*)child];
      }
    }
  } else if (tabs) {
    NSAssert(!content, @"a tab view requires tab or toolbar children");
    OneNativeTabViewView* view = (OneNativeTabViewView*)nativeView;
    if (![_children isEqualToArray:next]) {
      for (UIView* child in _children) [view unmountToolbar:(OneNativeToolbarView*)child];
      for (UIView* child in next) {
        NSAssert([child isKindOfClass:OneNativeToolbarView.class], @"a tab view requires toolbar children");
        [child removeFromSuperview]; [view mountToolbar:(OneNativeToolbarView*)child];
      }
    }
    if (![_pages isEqualToArray:pages]) {
      [view setPages:pages];
      _pages = pages;
    }
    [view pageContentChanged];
  } else if (pager) {
    NSAssert(!content && !next.count, @"a SwiftUI pager requires page children");
    if (![_pages isEqualToArray:pages]) {
      [(OneNativeSwiftPagerView*)nativeView setPages:pages];
      _pages = pages;
    }
  } else if ([self usesSlottedBounds]) {
    NSAssert(content && !next.count, @"a SwiftUI pane requires React content");
    if (_content != content) {
      if (_content.superview == nativeView) [_content removeFromSuperview];
      [content removeFromSuperview];
      [nativeView addSubview:content];
    }
    content.frame = nativeView.bounds;
  } else if ([nativeView isKindOfClass:OneNativeNavigationStackView.class] ||
             [nativeView isKindOfClass:OneNativeNavigationSplitViewColumnView.class]) {
    id view = nativeView;
    if (![_children isEqualToArray:next]) {
      for (UIView* child in _children) [view unmountToolbar:(OneNativeToolbarView*)child];
      for (UIView* child in next) {
        NSAssert([child isKindOfClass:OneNativeToolbarView.class], @"a navigation bar requires toolbar children");
        [child removeFromSuperview]; [view mountToolbar:(OneNativeToolbarView*)child];
      }
    }
    if (_content != content) {
      if (_content) [view unmountContent:_content];
      NSAssert(content, @"a navigation stack requires React content");
      [content removeFromSuperview];
      __weak PeachSwiftUI* weakSelf = self;
      [view mountContent:content onLayout:^(CGRect frame) { [weakSelf layout:frame]; }];
    }
  } else if (_uikitContent) {
    NSAssert(!next.count, @"UIKit content requires a React content container");
    if (_content != content) {
      if (_content.superview == _presentedInput) [_content removeFromSuperview];
      if (content) {
        if (!_presentedInput) _presentedInput = [PeachProjectedInputView new];
        [_presentedInput addSubview:content];
      } else {
        [_presentedInput removeFromSuperview];
        _presentedInput = nil;
      }
    }
    _presentedInput.inputOriginNode = contentNode;
    OneNativeContentView* view = _uikitContent.content;
    if (_presentedInput && _presentedInput.superview != view) {
      [view addSubview:_presentedInput];
      __weak PeachSwiftUI* weakSelf = self;
      view.onWidth = ^(CGFloat width) {
        // uikit supplies the width while the core measures the content height.
        [weakSelf layout:CGRectMake(0, 0, width, NAN)];
      };
    }
    _content = content;
    [self layoutUIKitContentWithViews:views];
  } else if ([nativeView isKindOfClass:OneNativeContainerSlotView.class]) {
    NSAssert(content && !next.count, @"a slot requires React content");
    OneNativeContainerSlotView* view = (OneNativeContainerSlotView*)nativeView;
    if (_content != content) { [_content removeFromSuperview]; [content removeFromSuperview]; view.content = content; }
    __weak PeachSwiftUI* weakSelf = self;
    view.onLayout = ^(CGRect frame) { [weakSelf layout:frame]; };
  } else if (glass && (portableViews.count || _portableViews.count)) {
    NSAssert(!next.count, @"portable glass cannot mix SwiftUI and portable children");
    const BOOL fillsBounds = self.slotContentLayout != nil;
    const BOOL viewsUnchanged = (!_portableViews && !portableViews.count) ||
      [_portableViews isEqualToArray:portableViews];
    if (!viewsUnchanged || fillsBounds != _portableFillsBounds) {
      [(OneNativeGlassView*)nativeView setPortableContentViews:portableViews fillsBounds:fillsBounds];
      _portableViews = portableViews.count ? [portableViews copy] : nil;
      _portableFillsBounds = fillsBounds;
    }
    content = fillsBounds ? portableViews.firstObject : nil;
  } else if ([nativeView isKindOfClass:OneNativeContainerView.class] ||
             [nativeView respondsToSelector:@selector(insertChild:at:)]) {
    NSAssert(!content || [nativeView isKindOfClass:OneNativePopoverView.class],
      @"SwiftUI composition requires native controls or a slot");
    id view = nativeView;
    if (_content != content) {
      OneNativePopoverView* popover = (OneNativePopoverView*)nativeView;
      if (_presentedInput) {
        [popover unmountContent:_presentedInput];
        if (_content.superview == _presentedInput) [_content removeFromSuperview];
        _presentedInput = nil;
      }
      if (content) {
        _presentedInput = [PeachProjectedInputView new];
        [_presentedInput addSubview:content];
        __weak PeachSwiftUI* weakSelf = self;
        [popover mountContent:_presentedInput onLayout:^(CGRect frame) { [weakSelf layout:frame]; }];
      }
    }
    _presentedInput.inputOriginNode = contentNode;
    if (![_children isEqualToArray:next]) {
      _intrinsicDirty = YES;
      if ([view isKindOfClass:OneNativeLazyVStackView.class] ||
          [view isKindOfClass:OneNativeLazyHStackView.class] ||
          [view isKindOfClass:OneNativeLazyVGridView.class] ||
          [view isKindOfClass:OneNativeLazyHGridView.class] ||
          [view isKindOfClass:OneNativeListView.class] || [view isKindOfClass:OneNativeSectionView.class] ||
          [view isKindOfClass:OneNativeFormView.class]) {
        [view reconcileComposedChildren:next];
      } else {
        NSUInteger prefix = 0;
        while (prefix < MIN(_children.count, next.count) && _children[prefix] == next[prefix]) ++prefix;
        for (NSUInteger at = _children.count; at > prefix; --at) [view removeChild:_children[at - 1]];
        for (NSUInteger at = prefix; at < next.count; ++at) {
          [next[at] removeFromSuperview]; [view insertChild:next[at] at:at];
        }
      }
    }
  } else NSAssert(!next.count && !content, @"a SwiftUI leaf takes no children");
  _content = content; _children = next;
  if (_intrinsicDirty && !_composed && !_coreMeasuredLeaf) {
    if (self.measuresIntrinsicWidth) {
      // an unmounted UIHostingController does not flush @Published updates during sizeThatFits
      _intrinsic = [[PeachLeafMeasure alloc] initWithView:nativeView];
      const CGSize size = [_intrinsic sizeWithWidth:CGFLOAT_MAX height:CGFLOAT_MAX];
      if (isfinite(size.width) && size.width > 0 && fabs(size.width - _intrinsicWidth) >= 0.1) {
        _intrinsicWidth = size.width;
        if (_emit) _emit(@"intrinsicWidth", @{@"width": @(size.width)});
      }
    }
    _intrinsicDirty = NO;
  }
  if (container && ![self usesSlottedBounds]) {
    if (nativeView.superview != container) {
      if (glass) nativeView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
      [container addSubview:nativeView];
    }
    if (!CGRectEqualToRect(nativeView.frame, container.bounds)) nativeView.frame = container.bounds;
  }
}
- (void)layoutUIKitContentWithViews:(id<PeachViewLookup>)views {
  if (!_uikitContent || !_contentNode) return;
  OneNativeContentView* view = _uikitContent.content;
  const CGSize size = [views layoutSizeForNode:_contentNode];
  const CGFloat width = view.bounds.size.width;
  if (width <= 0) return;
  const CGRect frame = CGRectMake(0, 0, width, size.height);
  if (!CGRectEqualToRect(_presentedInput.frame, frame)) _presentedInput.frame = frame;
  if (!CGRectEqualToRect(_content.frame, frame)) _content.frame = frame;
  if (size.width > 0) [view setMeasuredHeight:size.height];
}
- (void)layout:(CGRect)frame {
  if (!_uikitContent && (_presentedInput || [self usesSlottedBounds]))
    _content.frame = (CGRect){CGPointZero, frame.size};
  if (self.slotContentLayout) {
    if (_contentNode) self.slotContentLayout(_contentNode, frame);
    return;
  }
  if (!_emit || (_hasReportedLayout && CGRectEqualToRect(frame, _reportedLayout))) return;
  _hasReportedLayout = YES;
  _reportedLayout = frame;
  _emit(@"layout", @{@"x": @(frame.origin.x), @"y": @(frame.origin.y),
    @"width": @(frame.size.width), @"height": @(frame.size.height)});
}
- (BOOL)ownsView:(UIView*)view { return view == _content; }
- (BOOL)needsInitialHeight {
  return !_initialHeightLaidOut && _measuresHeight && !_composed && !_coreMeasuredLeaf &&
    self.heightChanged && _view.bounds.size.width > 0 &&
    ([_view isKindOfClass:OneNativeContainerView.class] ||
     [_view isKindOfClass:OneNativePickerView.class]);
}
- (void)layoutInitialHeightInTable:(BOOL)inTable {
  if ([_view isKindOfClass:OneNativeContainerView.class]) {
    auto* view = static_cast<OneNativeContainerView*>(_view);
    if (inTable) {
      // table rows can compose before uikit gives them a window or their measured bounds.
      const CGFloat height = [view measureHostedHeight];
      if (isfinite(height) && height >= 0) {
        _initialHeightLaidOut = YES;
        _measuredHeight = height;
        self.heightChanged(height);
      }
    } else if (view.window) {
      [view layoutHostedContent];
    }
    return;
  }
  const CGSize size = [self sizeThatFits:CGSizeMake(_view.bounds.size.width, CGFLOAT_MAX)];
  if (isfinite(size.height) && size.height >= 0) {
    _initialHeightLaidOut = YES;
    _measuredHeight = size.height;
    self.heightChanged(size.height);
  }
}
- (PeachInputView*)inputView { return _presentedInput; }
// a page's control of these kinds is as large as its record says, so one that is never shown measures each
// whose row is still far from the screen. its own is made as the row comes near
- (UIView*)ruler {
  static NSSet<NSString*>* const kinds = [NSSet setWithArray:@[
    @"OneNativeSystemSwitch", @"OneNativeSystemRadio", @"OneNativeSystemSlider", @"OneNativeSystemDatePicker",
    @"OneNativeSystemColorPicker",
  ]];
  if (!_header || !_header->domControl || ![kinds containsObject:_type]) return nil;
  static NSMutableDictionary<NSString*, UIView*>* const rulers = [] {
    NSMutableDictionary* made = [NSMutableDictionary dictionary];
    // a view in no window keeps the text size it was made with
    [NSNotificationCenter.defaultCenter addObserverForName:UIContentSizeCategoryDidChangeNotification
                                                    object:nil
                                                     queue:NSOperationQueue.mainQueue
                                                usingBlock:^(NSNotification*) { [made removeAllObjects]; }];
    return made;
  }();
  UIView* ruler = rulers[_type];
  if (!ruler) rulers[_type] = ruler = [_kind new];
  [self configureView:ruler previous:nullptr changed:YES];
  return ruler;
}
// on a leaf node the control is measured as SwiftUI sizes it for the proposal
- (CGSize)sizeThatFits:(CGSize)proposal {
  if (UIView* ruler = [self existingView] ? nil : [self ruler])
    return [[[PeachLeafMeasure alloc] initWithView:ruler] sizeWithWidth:proposal.width height:proposal.height];
  UIView* view = [self realize];
  if (!view) return CGSizeZero;
  if (std::exchange(_intrinsicDirty, NO)) _intrinsic = nil;
  if (!_intrinsic) _intrinsic = [[PeachLeafMeasure alloc] initWithView:view];
  return [_intrinsic sizeWithWidth:proposal.width height:proposal.height];
}
- (BOOL)measurementChanged { return _measurementChanged; }
- (void)command:(NSString*)name payload:(NSDictionary*)payload {
  NSArray* generated = PeachSwiftUIControls()[_type];
  auto run = generated ? (PeachSwiftUICommand)[generated[3] pointerValue] : nullptr;
  if (!run) [NSException raise:NSInvalidArgumentException format:@"%@ has no commands", _type];
  run([self realize], name, payload[@"args"]);
}
- (void)unmount {
  UIView* view = [self existingView];
  _uikitContent.content.onWidth = nil;
  if (![self usesSlottedBounds] && [view respondsToSelector:@selector(reset)]) [(OneNativeContainerView*)view reset];
  if (_nativeLayout) for (UIView* child in _children)
    if (child.superview == view) [child removeFromSuperview];
  [view removeFromSuperview];
  if (_content.superview == view || _content.superview == _presentedInput) [_content removeFromSuperview];
  [_presentedInput removeFromSuperview]; _presentedInput = nil;
  _children = @[]; _portableViews = nil; _portableFillsBounds = NO; _options = nil; _content = nil; _contentNode = 0; _contentPaint = nil; _view = nil;
  _deferred = NO; _deferredView = nil; _deferredRow = nil; _style = nil;
  _arrangementItem = nil;
  _tabItem = nil;
  _pages = nil;
  _placedNodes.clear(); _nodes.clear(); _placedViews = nil;
  _intrinsic = nil; _intrinsicWidth = 0; _intrinsicDirty = YES; _measurementChanged = NO;
  _splitColumnPending = NO;
  _hasReportedLayout = NO; _reportedLayout = CGRectZero;
  _initialHeightLaidOut = NO;
  _measuredHeight = NAN;
}
- (void)detach {
  [self unmount];
  [_uikitContent retire];
  _uikitContent = nil;
  _measuresHeight = NO;
  _respectsProposedHeight = NO;
  _emit = nil; _kind = nil; _type = nil;
  _record = nil; _header.reset(); _props.reset(); _swiftStyle = nil; _sdkModifiers = nil;
}
- (void)dealloc { [self detach]; }
@end
