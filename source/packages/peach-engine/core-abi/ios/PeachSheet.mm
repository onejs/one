#import "PeachSheet.h"
#import "PeachProfiler.h"
#import "PeachSafeArea.h"
#include "One-Swift.h"
#include "PeachSwiftUILink.h"
#include "../../native/core/containers/sheet_record.h"

#if defined(__wasm__)
// the swift header omits these exported selectors.
@interface UISheetPresentationController (PeachStackSheetSelectors)
@property(nonatomic) UIView* sourceView;
@property(nonatomic) NSString* selectedDetentIdentifier;
@property(nonatomic) NSString* largestUndimmedDetentIdentifier;
@property(nonatomic) CGFloat preferredCornerRadius;
@end

@interface UISheetPresentationControllerDetent (PeachStackSheetSelectors)
@property(nonatomic, readonly) NSString* identifier;
+ (instancetype)customDetentWithIdentifier:(NSString*)identifier
  resolver:(CGFloat (^)(id<UISheetPresentationControllerDetentResolutionContext>))resolver;
@end
#endif

@implementation PeachSheet {
  OneNativeSheetView* _view;
  UIView* _content;
  CGSize _reportedSize;
  peach_node _child;
  std::optional<peach_container::NativeSheet> _spec;
  PeachContainerEmit _emit;
  BOOL _needsConfiguration;
}
@synthesize placeContent = _placeContent;
- (instancetype)init {
  self = [super init];
  if (self) {
    _view = [PEACH_SWIFTUI_CLASS(OneNativeSheetView, @"PeachOneControls.OneNativeSheetView") new];
    __weak PeachSheet* weakSelf = self;
    _view.onChange = ^(BOOL value, NSInteger count, NSInteger revision) {
      PeachSheet* owner = weakSelf;
      if (owner && PeachProfilerActive) PeachProfilerSheet(owner->_child);
      if (owner && owner->_emit) owner->_emit(@"presentedChange", @{
        @"isPresented": @(value), @"eventCount": @(count), @"revision": @(revision)});
    };
    _view.onDismiss = ^(NSInteger revision) {
      PeachSheet* owner = weakSelf;
      if (owner && owner->_emit) owner->_emit(@"dismiss", @{@"revision": @(revision)});
    };
    _view.onDetentChange = ^(NSString* type, double value, NSInteger count, NSInteger revision) {
      PeachSheet* owner = weakSelf;
      if (owner && owner->_emit) owner->_emit(@"detentChange", @{
        @"type": type, @"value": @(value), @"eventCount": @(count), @"revision": @(revision)});
    };
  }
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readNativeSheet({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid sheet record"];
  [self apply:std::move(*spec) emit:emit];
}
- (void)apply:(peach_container::NativeSheet)spec emit:(PeachContainerEmit)emit {
  if (_needsConfiguration || !_spec || _spec->detents != spec.detents) {
    NSMutableArray<NSDictionary*>* detents = [NSMutableArray arrayWithCapacity:spec.detents.size()];
    for (const auto& detent : spec.detents)
      [detents addObject:@{@"type": PeachRecordString(detent.type), @"value": @(detent.value)}];
    [_view setDetents:detents];
  }
  _needsConfiguration = NO;
  if (PeachProfilerActive && (_spec && _spec->isPresented) != spec.isPresented) PeachProfilerSheet(_child);
  _spec = std::move(spec);
  _emit = emit;
  const auto& next = *_spec;
  [_view setMeasuredHeight:next.measuredHeight];
  [_view configure:next.isPresented
    acknowledgedEvent:NSInteger(next.acknowledgedEvent)
    revision:NSInteger(next.revision)
    selectedDetentType:PeachRecordString(next.selectedDetentType)
    selectedDetentValue:next.selectedDetentValue
    acknowledgedDetentEvent:NSInteger(next.acknowledgedDetentEvent)
    detentRevision:NSInteger(next.detentRevision)
    interactiveDismissDisabled:next.interactiveDismissDisabled
    presentationDragIndicator:PeachRecordString(next.presentationDragIndicator)
    presentationBackground:PeachRecordColor(next.presentationBackground)
    presentationCornerRadius:next.presentationCornerRadius.value_or(-1)
    presentationBackgroundInteraction:PeachRecordString(next.presentationBackgroundInteraction)
    presentationBackgroundInteractionDetentType:PeachRecordString(next.presentationBackgroundInteractionDetentType)
    presentationBackgroundInteractionDetentValue:next.presentationBackgroundInteractionDetentValue
    presentationContentInteraction:PeachRecordString(next.presentationContentInteraction)
    presentationSizing:PeachRecordString(next.presentationSizing)
    presentation:PeachRecordString(next.presentation) colorScheme:PeachRecordString(next.colorScheme)];
}
- (void)child:(peach_node)node { _child = node; }
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_needsConfiguration && _spec) [self apply:*_spec emit:_emit];
  UIView* content = [views viewForNode:_child];
  NSAssert(content, @"a sheet requires one content container");
  if (_content != content) {
    if (_content) [_view unmountContent:_content];
    _content = content;
    _reportedSize = CGSizeZero;
    [content removeFromSuperview];
    __weak PeachSheet* weakSelf = self;
    [_view mountContent:content onLayout:^(CGRect frame) {
      PeachSheet* owner = weakSelf;
      if (!owner || !owner.placeContent || CGSizeEqualToSize(owner->_reportedSize, frame.size)) return;
      owner->_reportedSize = frame.size;
      // the content keeps its own input root beside the app surface, one width to the right
      owner.placeContent(owner->_child,
        CGRectMake(frame.size.width, 0, frame.size.width, frame.size.height));
    }];
  }
  if (_view.superview != container) [container addSubview:_view];
  if (!CGRectEqualToRect(_view.frame, container.bounds)) _view.frame = container.bounds;
}
- (BOOL)ownsView:(UIView*)view { return view == _content; }
- (PeachInputView*)inputView {
  return [_content isKindOfClass:PeachSafeAreaView.class] ? static_cast<PeachSafeAreaView*>(_content) : nil;
}
- (void)unmount {
  if (_content) [_view unmountContent:_content];
  [_view reset];
  [_view removeFromSuperview];
  _content = nil;
  _needsConfiguration = YES;
}
- (void)detach {
  [self unmount];
  _spec.reset();
  _emit = nil;
}
- (void)dealloc { [self detach]; }
@end

using peach_container::StackSheet;

static bool PeachSheetFitsContent(const StackSheet& options) {
  return options.detents && options.detents->size() == 1 && options.detents->front() == -1;
}

@implementation PeachStackSheetConfiguration {
  std::optional<StackSheet> _options;
  __weak UISheetPresentationController* _sheet;
  BOOL _initialDetentSet;
  BOOL _defaultPageSizing;
  CGFloat _defaultCornerRadius;
}
- (BOOL)needsContentMeasurement {
  return _options && PeachSheetFitsContent(*_options) && _options->contentHeight <= 0;
}
- (CGFloat)contentHeight { return _options ? _options->contentHeight : 0; }
- (void)configure:(const std::optional<StackSheet>&)options
  sheet:(UISheetPresentationController*)sheet presented:(UIViewController*)presented
  from:(UIViewController*)presenter nativeDefaults:(BOOL)nativeDefaults defaultSize:(CGSize)defaultSize {
  if (!sheet || (!options && !_options)) return;
  if (sheet != _sheet) {
    _sheet = sheet;
    _defaultPageSizing = sheet.prefersPageSizing;
    _defaultCornerRadius = sheet.preferredCornerRadius;
    _options.reset();
    _initialDetentSet = NO;
  }
  const StackSheet previous = _options.value_or(StackSheet{});
  const StackSheet next = options.value_or(StackSheet{});
  NSString* sourceIdentifier = PeachRecordString(next.sourceIdentifier);
  UIView* source = sourceIdentifier.length ? [PEACH_SWIFTUI_CLASS(PeachZoomMarker, @"PeachOneControls.PeachZoomMarker") sourceViewForIdentifier:sourceIdentifier] : nil;
  if (options && options == _options && sheet.sourceView == source) return;
  const auto& fractions = next.detents;
  const BOOL updateDetents = fractions != previous.detents;
  const auto& effects = next.backgroundEffects;
  const BOOL updateEffects = (updateDetents && effects && !effects->empty()) || effects != previous.backgroundEffects;
  const std::optional<double> selected = next.selected;
  const BOOL updateSelection = (selected || previous.selected) && (updateDetents || selected != previous.selected);
  _options = options;
  const BOOL fitsContent = PeachSheetFitsContent(next);
  const CGFloat preferredWidth = next.preferredWidth.value_or(0) > 0
    ? *next.preferredWidth : defaultSize.width;
  if (next.preferredWidth || previous.preferredWidth || fitsContent || PeachSheetFitsContent(previous)) {
    CGFloat preferredHeight = fitsContent ? next.contentHeight : defaultSize.height;
    if (preferredWidth > 0 && preferredHeight <= 0)
      preferredHeight = presenter.view.window.bounds.size.height ?: presenter.view.bounds.size.height;
    presented.preferredContentSize = CGSizeMake(preferredWidth, preferredHeight);
  }
  const std::optional<bool> widthFollowsPreference = next.widthFollowsPreferredContentSizeWhenEdgeAttached;
  if (widthFollowsPreference || previous.widthFollowsPreferredContentSizeWhenEdgeAttached || !nativeDefaults)
    sheet.widthFollowsPreferredContentSizeWhenEdgeAttached = widthFollowsPreference
      ? *widthFollowsPreference : !nativeDefaults && preferredWidth > 0;
  if (next.edgeAttached || previous.edgeAttached)
    sheet.prefersEdgeAttachedInCompactHeight = next.edgeAttached.value_or(false);
  if (next.prefersPageSizing || previous.prefersPageSizing)
    sheet.prefersPageSizing = next.prefersPageSizing.value_or(_defaultPageSizing);
  if (@available(iOS 27.0, *)) if (next.placement || previous.placement) {
    NSDictionary* placements = @{
      @"automatic": @(UISheetPresentationControllerPlacementAutomatic),
      @"leading": @(UISheetPresentationControllerPlacementLeading),
      @"center": @(UISheetPresentationControllerPlacementCenter),
      @"trailing": @(UISheetPresentationControllerPlacementTrailing),
    };
    sheet.preferredPlacement =
      (UISheetPresentationControllerPlacement)[placements[PeachRecordString(next.placement) ?: @""] integerValue];
  }
  __weak PeachStackSheetConfiguration* weakSelf = self;
  const std::optional<double> initial = next.initial, undimmed = next.undimmed, radius = next.cornerRadius;
  const BOOL initialDetentSet = _initialDetentSet;
  const CGFloat defaultCornerRadius = _defaultCornerRadius;
  void (^apply)(void) = ^{
    if (sheet.sourceView != source) sheet.sourceView = source;
    if (updateDetents && !fractions) {
      sheet.detents = @[[UISheetPresentationControllerDetent largeDetent]];
    } else if (updateDetents) {
      NSMutableArray<UISheetPresentationControllerDetent*>* detents = [NSMutableArray arrayWithCapacity:fractions->size()];
      for (size_t index = 0; index < fractions->size(); ++index) {
        const double fraction = (*fractions)[index];
        [detents addObject:[UISheetPresentationControllerDetent customDetentWithIdentifier:@(index).stringValue
          resolver:^CGFloat(id<UISheetPresentationControllerDetentResolutionContext> context) {
            if (fraction == -1) return MIN(context.maximumDetentValue, [weakSelf contentHeight]);
            return MIN(context.maximumDetentValue, context.maximumDetentValue * fraction);
          }]];
      }
      sheet.detents = detents;
    } else if (fitsContent && previous.contentHeight != next.contentHeight) [sheet invalidateDetents];
    if (@available(iOS 26.1, *)) {
      if (updateEffects) [sheet.detents enumerateObjectsUsingBlock:^(UISheetPresentationControllerDetent* detent, NSUInteger index, BOOL*) {
        const peach_container::StackSheetEffect* effect = nullptr;
        if (effects) for (const auto& candidate : *effects)
          if (candidate.detent == index) effect = &candidate;
        if (effect && !effect->blur) {
          UIGlassEffect* glass = [UIGlassEffect effectWithStyle:effect->glassStyle == "clear"
            ? UIGlassEffectStyleClear : UIGlassEffectStyleRegular];
          glass.tintColor = PeachRecordColor(effect->tintColor);
          glass.interactive = effect->interactive.value_or(false);
          detent.backgroundEffect = glass;
        } else detent.backgroundEffect = effect ? PeachBlurEffect(PeachRecordString(effect->blur)) : nil;
      }];
    }
    const std::optional<double> selection = updateSelection ? selected : initialDetentSet ? std::nullopt : initial;
    if (selection || updateSelection || updateDetents) {
      const NSInteger index = NSInteger(selection.value_or(0));
      sheet.selectedDetentIdentifier = selection && index >= 0 && index < sheet.detents.count
        ? sheet.detents[index].identifier : nil;
    }
    if (next.expandsWhenScrolledToEdge || previous.expandsWhenScrolledToEdge)
      sheet.prefersScrollingExpandsWhenScrolledToEdge = next.expandsWhenScrolledToEdge.value_or(true);
    if (next.grabberVisible || previous.grabberVisible)
      sheet.prefersGrabberVisible = next.grabberVisible.value_or(false);
    if (radius || previous.cornerRadius)
      sheet.preferredCornerRadius = radius && *radius >= 0 ? *radius : defaultCornerRadius;
    if (undimmed || previous.undimmed) {
      const NSInteger index = NSInteger(undimmed.value_or(0));
      sheet.largestUndimmedDetentIdentifier = undimmed && index >= 0 && index < sheet.detents.count
        ? sheet.detents[index].identifier : nil;
    }
  };
  if (presented.presentingViewController && !presented.isBeingPresented && _initialDetentSet)
    [sheet animateChanges:apply];
  else apply();
  _initialDetentSet = YES;
}
@end
