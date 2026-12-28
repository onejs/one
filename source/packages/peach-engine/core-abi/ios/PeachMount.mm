#if PEACH_ONE_KEYBOARD
#import "PeachKeyboardViews.h"
#endif
#import "PeachEffects.h"
#import "PeachSystemButton.h"
#import "PeachMotion.h"
#if ONE_GROUP_MEDIA
#import "PeachCamera.h"
#endif
#if ONE_GROUP_WEB
#import "PeachIFrame.h"
#endif
#import "PeachReactViewController.h"
#import "PeachSafeArea.h"
#import "PeachReservedRegions.h"
#import "PeachMount.h"
#include "../core/calls.h"
#import "PeachDiagnostics.h"
#import "PeachDrawnRow.h"
#import "PeachGestures.h"
#include "One-Swift.h"
#import "PeachGPU.h"
#include "PeachShapeBatch.h"
#include "PeachImageAtlas.h"
#import "PeachNavigation.h"
#import "PeachScroll.h"
#import "PeachTabs.h"
#import "PeachText.h"
#include "../text/text_record.h"
#import "PeachTextSelection.h"
#import "PeachImage.h"
#import "PeachTextInput.h"
#import "PeachAccessibility.h"
#include "../accessibility/accessibility.h"
#import "PeachLayerStyle.h"
#include "../peach_core_focus.h"
#include "../peach_core_dom_text.h"
#include "../../native/paint/paint_facts.h"
#include "../../native/core/containers/tooltip_record.h"
#include "../../native/core/containers/zoom_record.h"
#include "../../native/core/containers/text_control_record.h"
#import "../mount/PeachRasterImage.h"
#import "PeachViewPool.h"
#import "../vector/PeachVector.h"
#import "PeachMenu.h"
#import "PeachSwipeActions.h"
#import "PeachTableList.h"
#import "PeachPager.h"
#if ONE_GROUP_VIDEO
#import "PeachPictureInPicture.h"
#endif
#import "PeachPlatform.h"
#import "PeachPopover.h"
#import "PeachSheet.h"
#import "PeachSplitView.h"
#import "PeachSwiftUI.h"
#import "PeachTextarea.h"
#import "PeachToolbar.h"
#import "PeachNativeHandles.h"
#if ONE_GROUP_VIDEO
#import "PeachVideo.h"
#endif
#if ONE_GROUP_WEB
#import "PeachWebView.h"
#endif
#include "../core/core.h"
#include "../peach_core_closure.h"
#include "../closure/inline-text.h"
#include "../input/host_scroll.h"
#include "../mount/PeachProjectedClip.h"
#include "../mount/stream.h"
#include "../peach_core_layers.h"
#include "../style/text_style.h"
#include "../style/transform_style.h"
#include "../core/css.h"
#include "../../native/composite/layer_tree.h"
#include "../../native/core/style/style_fields.h"
#include "../../native/layout/layout.h"
#include "../../native/paint/css_backdrop.h"
#include "../../native/paint/css_view_transition.h"
#include "../../native/paint/walk_order.h"
#include "../../native/scene_table.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <span>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
using namespace peach_composite;
using peach::core_calls::ScrollCommand;

static void runDiscardDetachedRasters(__weak UIView* detached, int deferRemaining) {
  UIView* candidate = detached;
  if (candidate.window) return;
  const PeachInteractionState interaction = PeachDiagnosticsInteraction(CACurrentMediaTime());
  if ((interaction.touching || interaction.scrolling) && deferRemaining > 0) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      runDiscardDetachedRasters(detached, deferRemaining - 1);
    });
    return;
  }
  if (candidate) PeachDiscardTextRasters(candidate.layer);
  PeachTrimDecodedImageCache();
}

void PeachDiscardDetachedRasters(UIView* view) {
  if (!view) return;
  // uikit can detach the old view after delivering viewDidDisappear; wait for active scroll/touch to settle.
  __weak UIView* detached = view;
  dispatch_async(dispatch_get_main_queue(), ^{
    runDiscardDetachedRasters(detached, 40);
  });
}

@interface PeachCubeTransformView : UIView
@end
@implementation PeachCubeTransformView
+ (Class)layerClass { return CATransformLayer.class; }
@end

static bool PeachIsCssPlaceholder(peach_core* core, peach_node node) {
  const int slot = peach_core_impl::slotOf(core, node);
  return slot >= 0 && (core->table->slot(slot).record->flags & peach_core_scene::kGeneratedPlaceholder);
}

static bool PeachIsSliderPart(peach_core* core, peach_node node) {
  const int slot = peach_core_impl::slotOf(core, node);
  return slot >= 0 && peach_layout::isSliderPart(slot);
}

// what the core draws in a control's own box: a field's placeholder above the control, a slider's parts below it
static bool PeachIsDrawnWithControl(peach_core* core, peach_node node) {
  return PeachIsCssPlaceholder(core, node) || PeachIsSliderPart(core, node);
}

static bool PeachNeedsAccessibilityView(const peach_accessibility_record& record, bool passiveLeaf) {
  // a passive leaf or childless box has no accessibility element or UIKit descendants to hide.
  const uint32_t passiveFlags = PEACH_ACCESSIBILITY_GROUP | (passiveLeaf ? PEACH_ACCESSIBILITY_HIDDEN : 0);
  return (record.flags & ~passiveFlags) ||
    record.role || record.identifier.len || record.label.len || record.hint.len ||
    record.value.len || record.language.len || record.large_content_title.len || record.native_id.len ||
    record.has_range || record.action_count || record.container || record.order_count ||
    record.row_index || record.column_index;
}

static bool PeachMayHavePassiveLeafBacking(peach_node_kind kind) {
  return kind == PEACH_NODE_VECTOR || kind == PEACH_NODE_IMAGE;
}

static bool PeachCanClipBoxInPlace(const LayerModel& model, peach_core* core, int slot) {
  const double* fields = model.fields;
  const double* borderWidths = core->table->doubles(slot) + peach_scene::kBorderWidths;
  return model.kind == kGroupLayer && model.paint->empty() &&
    fields[kRadius] <= 0 && fields[kCornerRadii] <= 0 &&
    fields[kCornerRadii + 1] <= 0 && fields[kCornerRadii + 2] <= 0 &&
    !peach_core_impl::layersNeedInputView(core, slot) &&
    std::all_of(borderWidths, borderWidths + 4, [](double width) { return width == 0; });
}

@interface PeachCSSClipView : PeachBoxView
@end

@implementation PeachCSSClipView
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  if (!PeachCSSViewportContainsPoint(self, point)) return nil;
  return [super hitTest:point withEvent:event];
}
@end

@interface PeachDepthView : PeachBoxView
@property(nonatomic, readonly) CALayer* depthPaint;
@property(nonatomic, copy) UIView* (^projectedHit)(CGPoint);
@end

@implementation PeachDepthView
+ (Class)layerClass { return CATransformLayer.class; }
- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    _depthPaint = [CALayer layer];
    _depthPaint.anchorPoint = CGPointZero;
    [self.layer addSublayer:_depthPaint];
  }
  return self;
}
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  if (!self.projectedHit || !self.userInteractionEnabled || self.hidden || self.alpha < 0.01 ||
      (self.ancestorClip && ![self.ancestorClip containsPoint:point])) return nil;
  UIView* target = self.projectedHit(point);
  if (target == self || !target.subviews.count) return target;
  return [target hitTest:[target convertPoint:point fromView:self] withEvent:event];
}
@end

// the element that starts a 3d context. css flattens the context into this element's
// parent plane, while a transform layer would share depth with every layer beside it, so
// this layer stays flat and turns its children by the element's transform instead.
@interface PeachDepthRootView : PeachDepthView <PeachSublayerTransform>
@end
@implementation PeachDepthRootView
+ (Class)layerClass { return CALayer.class; }
@end

static void PeachSetLayerTransform(CALayer* layer, const CATransform3D& transform, bool depthRoot) {
  if (depthRoot) layer.sublayerTransform = transform;
  else layer.transform = transform;
}

@interface PeachVirtualViewState : NSObject
@property(nonatomic) NSInteger mode, renderState;
@property(nonatomic, copy) void (^changed)(NSDictionary*);
@end
@implementation PeachVirtualViewState
@end

static void PeachFollow(CALayer* layer, CAPropertyAnimation* motion, NSString* path, NSValue* from, NSValue* to) {
  CAPropertyAnimation* follow = [motion copy];
  follow.keyPath = path;
  follow.additive = YES;
  if ([follow isKindOfClass:CABasicAnimation.class]) {
    static_cast<CABasicAnimation*>(follow).fromValue = from;
    static_cast<CABasicAnimation*>(follow).toValue = to;
  }
  [layer addAnimation:follow forKey:nil];
}
static void PeachFollowGeometry(CALayer* layer, CAPropertyAnimation* motion, CGPoint position, CGRect bounds, CATransform3D transform) {
  const CGPoint nowPosition = layer.position;
  const CGRect nowBounds = layer.bounds;
  if (!CGPointEqualToPoint(position, nowPosition))
    PeachFollow(layer, motion, @"position", [NSValue valueWithCGPoint:CGPointMake(position.x - nowPosition.x, position.y - nowPosition.y)],
      [NSValue valueWithCGPoint:CGPointZero]);
  if (!CGPointEqualToPoint(bounds.origin, nowBounds.origin))
    PeachFollow(layer, motion, @"bounds.origin", [NSValue valueWithCGPoint:CGPointMake(bounds.origin.x - nowBounds.origin.x,
      bounds.origin.y - nowBounds.origin.y)], [NSValue valueWithCGPoint:CGPointZero]);
  if (!CGSizeEqualToSize(bounds.size, nowBounds.size))
    PeachFollow(layer, motion, @"bounds.size", [NSValue valueWithCGSize:CGSizeMake(bounds.size.width - nowBounds.size.width,
      bounds.size.height - nowBounds.size.height)], [NSValue valueWithCGSize:CGSizeZero]);
  CATransform3D now = layer.transform;
  if (CATransform3DEqualToTransform(transform, now)) return;
  const CGSize moved = CGSizeMake(transform.m41 - now.m41, transform.m42 - now.m42);
  now.m41 = transform.m41; now.m42 = transform.m42;
  if (CATransform3DEqualToTransform(transform, now))
    PeachFollow(layer, motion, @"transform.translation", [NSValue valueWithCGSize:moved], [NSValue valueWithCGSize:CGSizeZero]);
}

static CATransform3D PeachLayerTransform(const double* fields, double scale) {
  CATransform3D transform;
  std::copy_n(fields + kMatrix, 16, reinterpret_cast<double*>(&transform));
  transform.m41 /= scale; transform.m42 /= scale; transform.m43 /= scale;
  transform.m14 *= scale; transform.m24 *= scale; transform.m34 *= scale;
  return transform;
}

// a transform about the layer's origin, as a layer that applies it about this anchor offset
static CATransform3D PeachAnchoredTransform(CATransform3D transform, CGPoint anchorOffset) {
  if (CGPointEqualToPoint(anchorOffset, CGPointZero) || CATransform3DIsIdentity(transform)) return transform;
  const auto uncenter = CATransform3DMakeTranslation(-anchorOffset.x, -anchorOffset.y, 0);
  return CATransform3DConcat(CATransform3DTranslate(transform, anchorOffset.x, anchorOffset.y, 0), uncenter);
}

static bool PeachFiniteProjectedClip(const peach_paint::ProjectedPlacement& placement) {
  return std::isfinite(placement.left) && std::isfinite(placement.top) &&
      std::isfinite(placement.right) && std::isfinite(placement.bottom);
}

static CGRect PeachProjectedClipRect(const peach_paint::ProjectedPlacement& placement,
                                     CGRect viewport = CGRectZero) {
  const CGFloat left = std::isfinite(placement.left) ? placement.left : CGRectGetMinX(viewport);
  const CGFloat top = std::isfinite(placement.top) ? placement.top : CGRectGetMinY(viewport);
  const CGFloat right = std::isfinite(placement.right) ? placement.right : CGRectGetMaxX(viewport);
  const CGFloat bottom = std::isfinite(placement.bottom) ? placement.bottom : CGRectGetMaxY(viewport);
  return CGRectMake(left, top, MAX(0, right - left), MAX(0, bottom - top));
}

// a clip shape in the mount parent's child space, or nil when the rect alone clips
static UIBezierPath* PeachProjectedClipShape(int32_t slot, CGRect clip) {
  CGPathRef path = PeachCreateProjectedClipPath(slot, clip);
  if (!path) return nil;
  UIBezierPath* shape = [UIBezierPath bezierPathWithCGPath:path];
  CGPathRelease(path);
  return shape;
}

static BOOL PeachSameClipShape(UIBezierPath* a, UIBezierPath* b) {
  return a == b || (a && b && CGPathEqualToPath(a.CGPath, b.CGPath));
}

static void PeachDetachMovedControllers(UIView* view, UIViewController* destination) {
  for (UIView* child in view.subviews) {
    UIResponder* responder = child.nextResponder;
    UIViewController* controller = [responder isKindOfClass:UIViewController.class]
        ? static_cast<UIViewController*>(responder) : nil;
    if (controller.viewIfLoaded != child) {
      PeachDetachMovedControllers(child, destination);
      continue;
    }
    if (!controller.parentViewController || controller.parentViewController == destination) continue;
    PeachDetachController(controller);
  }
}

static void PeachAttachView(UIView* host, UIView* view, UIView* sibling = nil, bool above = true) {
  if (host.window && view.superview != host && view.subviews.count) {
    UIViewController* destination = PeachContainingController(host);
    // an offscreen subtree can still contain a controller from its previous screen.
    if (PeachContainingController(view.superview) != destination)
      PeachDetachMovedControllers(view, destination);
  }
  if (!sibling) [host addSubview:view];
  else if (above) [host insertSubview:view aboveSubview:sibling];
  else [host insertSubview:view belowSubview:sibling];
}

static bool PeachIsPlainOpacityLayer(CALayer* layer) {
  if (![layer isMemberOfClass:CALayer.class] || layer.delegate || layer.mask || layer.masksToBounds ||
      layer.shouldRasterize || layer.backgroundColor || layer.borderWidth || layer.shadowOpacity ||
      layer.filters.count || layer.backgroundFilters.count || layer.compositingFilter ||
      layer.animationKeys.count || !CATransform3DIsIdentity(layer.sublayerTransform) ||
      !CATransform3DIsAffine(layer.transform)) return false;
  const CGAffineTransform transform = layer.affineTransform;
  return transform.a == 1 && transform.d == 1 && transform.b == 0 && transform.c == 0;
}

static void PeachRefreshGroupOpacity(CALayer* layer) {
  if (!layer || layer.delegate || (layer.opacity == 1 && layer.allowsGroupOpacity) ||
      ![layer isMemberOfClass:CALayer.class]) return;
  static const bool defaultsToGrouping = [] {
    id setting = [NSBundle.mainBundle objectForInfoDictionaryKey:@"UIViewGroupOpacity"];
    return !setting || [setting boolValue];
  }();
  if (!defaultsToGrouping) return;
  NSArray<CALayer*>* children = layer.sublayers;
  CALayer* child = children.count == 1 ? children.firstObject : nil;
  const bool needsGroup = !child.contents || child.sublayers.count || layer.contents ||
      !PeachIsPlainOpacityLayer(layer) || !PeachIsPlainOpacityLayer(child);
  if (layer.allowsGroupOpacity != needsGroup) layer.allowsGroupOpacity = needsGroup;
}

static void PeachSetMountedOpacity(UIView* view, CALayer* backing, float opacity) {
  // uikit refreshes native visual effects in descendants when view alpha changes.
  if (view) view.alpha = opacity;
  else backing.opacity = opacity;
}

@interface PeachCssBackdropLayer : CALayer {
@public
  peach_paint::CssBackdropCache capture;
}
@property(nonatomic) BOOL groupsContents;
@property(nonatomic, readonly) CALayer* pixels;
@end
@implementation PeachCssBackdropLayer
- (instancetype)init {
  if ((self = [super init])) {
    _pixels = [CALayer layer];
    _pixels.anchorPoint = CGPointZero;
    [self addSublayer:_pixels];
  }
  return self;
}
@end

@interface PeachZoomContainer : NSObject <PeachContainer>
- (instancetype)initWithAlignment:(BOOL)alignment;
@property(nonatomic, readonly) BOOL isSource;
@end

@implementation PeachZoomContainer {
  PeachZoomMarker* _marker;
  peach_node _child;
}
- (instancetype)initWithAlignment:(BOOL)alignment {
  if ((self = [super init])) {
    _isSource = !alignment;
    _marker = [[PEACH_SWIFTUI_CLASS(PeachZoomMarker, @"PeachOneControls.PeachZoomMarker") alloc] initWithDetectsAlignment:alignment];
  }
  return self;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  const auto spec = peach_container::readZoomMarker({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid zoom marker record"];
  const auto& rect = spec->alignment;
  [_marker configureWithIdentifier:PeachRecordString(spec->identifier)
    alignment:rect ? [NSValue valueWithCGRect:CGRectMake(rect->x, rect->y, rect->width, rect->height)] : nil
    animateAspectRatioChange:spec->animateAspectRatioChange];
}
- (void)child:(peach_node)node {
  NSAssert(!_child, @"zoom marker requires a single native child");
  _child = node;
}
- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  UIView* child = [views viewForNode:_child];
  _child = 0;
  if (child && child.superview != container) PeachAttachView(container, child);
  [_marker setContent:child];
}
- (BOOL)ownsView:(UIView*)view { return NO; }
- (void)detach { [_marker setContent:nil]; }
@end

enum class PeachLayerUpdate : uint8_t { Unchanged, Descendant, Full, Geometry, Placement, Fill, InlineText, Filter };
static constexpr uint32_t kDetachedParent = static_cast<uint32_t>(static_cast<int32_t>(kNoParent));

struct PeachInlineInkGroup {
  struct Label {
    uint32_t layer;
    peach_node node;
    uint64_t revision;
  };
  CALayer* tint = nil;
  std::vector<Label> labels;
  std::vector<uint32_t> members;
  std::array<float, 4> color{};
  bool repaint = false, invalidate = false;
};

struct PeachInlineInkMask {
  CALayer* layer;
  CGRect rect;
};

@interface PeachMount (ImageAccessibility)
- (CGRect)imageAccessibilityFrame:(peach_node)node;
- (NSString*)imageAccessibilityLabel:(peach_node)node;
@end

@interface PeachImageAccessibilityElement : UIAccessibilityElement
@property(nonatomic, weak) PeachMount* mount;
@property(nonatomic) peach_node node;
@end

@implementation PeachImageAccessibilityElement
- (CGRect)accessibilityFrameInContainerSpace { return self.mount ? [self.mount imageAccessibilityFrame:self.node] : CGRectNull; }
- (CGRect)accessibilityFrame {
  const CGRect frame = self.accessibilityFrameInContainerSpace;
  return CGRectIsNull(frame) ? CGRectZero : UIAccessibilityConvertFrameToScreenCoordinates(frame, self.mount.rootView);
}
- (NSString*)accessibilityLabel { return [self.mount imageAccessibilityLabel:self.node]; }
- (BOOL)isAccessibilityElement { return !CGRectIsEmpty(self.accessibilityFrameInContainerSpace); }
@end

namespace {
// these ancestor walks only insert, query and clear. keep non-owning identities
// in one allocation instead of allocating and freeing a hash node per view.
class MountViewSet {
  std::vector<uintptr_t> slots;
  size_t used = 0;

  size_t index(uintptr_t key) const {
    const size_t mask = slots.size() - 1;
    size_t i = (key * 0x9e3779b97f4a7c15ULL) >> std::countl_zero(mask);
    while (slots[i] && slots[i] != key) i = (i + 1) & mask;
    return i;
  }

public:
  void clear() {
    std::fill(slots.begin(), slots.end(), 0);
    used = 0;
  }
  bool insert(UIView* view) {
    if (used * 2 >= slots.size()) {
      std::vector<uintptr_t> old(std::max<size_t>(32, slots.size() * 2));
      slots.swap(old);
      for (auto key : old) if (key) slots[index(key)] = key;
    }
    const auto key = reinterpret_cast<uintptr_t>((__bridge void*)view);
    auto& slot = slots[index(key)];
    if (slot) return false;
    slot = key;
    ++used;
    return true;
  }
  bool contains(UIView* view) const {
    return used && slots[index(reinterpret_cast<uintptr_t>((__bridge void*)view))];
  }
};

struct MountedNode {
  peach_node handle = 0;
  peach_node_kind kind = PEACH_NODE_BOX;
  UIView* view = nil;
  CALayer* backing = nil;
  PeachParagraphView* paragraph = nil;
  PeachScrollView* cssScroll = nil;
  PeachBoxView* cssClip = nil;
  CALayer* cssClipLayer = nil;
  CGRect projectedClip = CGRectNull;
  CGPoint promotedTranslation = CGPointZero;
  CGPoint ancestorTranslation = CGPointZero;
  UIBezierPath* projectedClipShape = nil;
  uint64_t accessibilityRevision = 0;
  bool accessibilityView = false;
  bool accessibilityGroup = false;
  bool accessibilityOnlyHides = false;
  bool relatedAccessibility = false;
  bool textRuns = false;
  bool inTextRuns = false;
  bool layerBackedImageEligible = false;
  bool containerAccessibility = false;
  bool flat = false;
  bool elided = false;
  bool promotesChildren = false;
  bool placedAsWrapper = false;
  bool clipsInParent = false;
  bool clipsOwnBounds = false;
  bool row = false;
  bool pooled = false;

  UIView* childHost() const { return cssScroll ?: (UIView*)cssClip ?: view; }
  CALayer* childLayer() const { return cssScroll.layer ?: cssClip.layer ?: cssClipLayer ?: backing; }
};

struct MountedNodes {
  std::deque<MountedNode> rows;
  const MountedNode empty;

  const MountedNode& layer(uint32_t id) const {
    if (id <= kFrameLayer || id % 2) return empty;
    const size_t index = (id - 2) / 2;
    return index < rows.size() ? rows[index] : empty;
  }

  const MountedNode& operator[](peach_node node) const {
    const auto& entry = layer(peach_layers_id(node));
    return entry.handle == node ? entry : empty;
  }

  void appendPlacedLayers(const LayerTree& tree, uint32_t id, std::vector<uint32_t>& result) const {
    const auto& entry = layer(id);
    if (!entry.elided) {
      result.push_back(id);
      return;
    }
    LayerModel model;
    if (entry.promotesChildren && tree.model(id, model))
      for (const auto child : *model.children) appendPlacedLayers(tree, child, result);
  }

  std::span<const uint32_t> placedLayers(const LayerTree& tree, std::span<const uint32_t> children,
                                         std::vector<uint32_t>& expanded) const {
    if (std::ranges::none_of(children, [&](uint32_t child) { return layer(child).elided; })) return children;
    expanded.clear();
    for (const auto child : children) appendPlacedLayers(tree, child, expanded);
    return expanded;
  }

  MountedNode& slot(uint32_t id) {
    const size_t index = (id - 2) / 2;
    if (index >= rows.size()) rows.resize(index + 1);
    return rows[index];
  }
};

template<typename Item, typename Place>
void placeSiblings(NSArray* current, const std::vector<Item*>& desired, Place place) {
  if (desired.empty()) return;
  if (!current.count) {
    Item* previous = nil;
    for (Item* item : desired) {
      place(item, previous, previous != nil);
      previous = item;
    }
    return;
  }
  size_t matched = 0;
  for (Item* item in current)
    if (item == desired[matched] && ++matched == desired.size()) return;

  std::unordered_map<const void*, NSUInteger> positions;
  positions.reserve(current.count);
  NSUInteger position = 0;
  for (Item* item in current) positions.emplace((__bridge const void*)item, position++);
  std::vector<size_t> tails, predecessors(desired.size(), desired.size());
  std::vector<NSUInteger> tailPositions;
  for (size_t index = 0; index < desired.size(); ++index) {
    const auto found = positions.find((__bridge const void*)desired[index]);
    if (found == positions.end()) continue;
    const auto next = std::lower_bound(tailPositions.begin(), tailPositions.end(), found->second);
    const size_t length = next - tailPositions.begin();
    if (length) predecessors[index] = tails[length - 1];
    if (next == tailPositions.end()) {
      tails.push_back(index);
      tailPositions.push_back(found->second);
    } else {
      *next = found->second;
      tails[length] = index;
    }
  }
  std::vector<bool> stays(desired.size());
  size_t first = desired.size();
  for (size_t index = tails.empty() ? first : tails.back(); index != desired.size(); index = predecessors[index]) {
    stays[index] = true;
    first = index;
  }
  for (size_t index = 0; index < desired.size(); ++index) {
    if (stays[index]) continue;
    if (index) place(desired[index], desired[index - 1], true);
    else place(desired[index], first < desired.size() ? desired[first] : nil, false);
  }
}

struct MountedChildren {
  std::vector<UIView*> views;
  std::vector<CALayer*> layers;

  void append(UIView* view, CALayer* layer) {
    if (view) views.push_back(view);
    layers.push_back(layer);
  }

  void place(UIView* host, CALayer* layer) {
    // uikit walks the view order for hits and the layer order for drawing.
    if (!views.empty()) placeSiblings(host.subviews, views, [host](UIView* child, UIView* sibling, bool above) {
      PeachAttachView(host, child, sibling, above);
    });
    if (!layers.empty()) placeSiblings(layer.sublayers, layers, [layer](CALayer* child, CALayer* sibling, bool above) {
      if (!sibling) [layer addSublayer:child];
      else if (above) [layer insertSublayer:child above:sibling];
      else [layer insertSublayer:child below:sibling];
    });
    if (!host) PeachRefreshGroupOpacity(layer);
    views.clear();
    layers.clear();
  }
};

struct MountRow {
  struct Slot { uint32_t id; bool clips; };
  std::vector<Slot> layers;
  std::vector<uint8_t> shape;

  NSData* key() const { return [NSData dataWithBytes:shape.data() length:shape.size()]; }
};
}

// the named objects a node lends through onNativeHandle, each under its own lease. a change
// to any of them reissues the set, so javascript sees one notification per change.
@interface PeachNativeHandleSlot : NSObject
@property(nonatomic) NSMapTable<NSString*, id>* objects;
@property(nonatomic, copy) NSDictionary<NSString*, NSString*>* leases;
@property(nonatomic, copy) void (^changed)(NSDictionary<NSString*, NSString*>* leases);
@end

@implementation PeachNativeHandleSlot
- (void)publish:(NSDictionary<NSString*, id>*)objects {
  BOOL same = objects.count == self.leases.count;
  for (NSString* name in objects) same = same && [self.objects objectForKey:name] == objects[name];
  if (same) return;
  [self revoke];
  if (!objects.count) return self.changed(nil);
  NSMapTable<NSString*, id>* held = [NSMapTable strongToWeakObjectsMapTable];
  NSMutableDictionary<NSString*, NSString*>* leases = [NSMutableDictionary dictionary];
  for (NSString* name in objects) {
    [held setObject:objects[name] forKey:name];
    leases[name] = [PeachNativeHandles lease:objects[name]];
  }
  self.objects = held;
  self.leases = leases;
  self.changed(leases);
}
- (void)revoke {
  for (NSString* lease in self.leases.allValues) [PeachNativeHandles revoke:lease];
  self.leases = nil;
  self.objects = nil;
}
@end

template <class T>
static inline T PeachFindNodeObject(const std::unordered_map<peach_node, T>& objects, peach_node node) {
  const auto it = objects.find(node);
  return it != objects.end() ? it->second : nil;
}

static inline BOOL PeachHasDictNode(NSDictionary<NSNumber*, id>* dict, peach_node node) {
  return dict.count && dict[@(node)] != nil;
}

@implementation PeachMount {
  UIView* _root;
  void (^_requestFrame)(void);
  peach_node _pendingShaderRequest;
  MountedNodes _mounted;
  peach_node _imageZoomNode;
  PeachZoomMarker* _imageZoomMarker;
  NSMutableDictionary<NSNumber*, PeachCssBackdropLayer*>* _cssBackdrops;
  std::unordered_set<peach_node> _cssForegroundGroups;
  std::unordered_set<uint32_t> _cssDeferredForegroundLayers;
  BOOL _cssEffectsViewportDrawn;
  std::unordered_set<uint32_t> _dirtyCssForegrounds;
  // filtered layers waiting for their images' paint pixels, revisited on the next update
  std::unordered_set<uint32_t> _cssForegroundsAwaitingImages;
  BOOL _cssPaintImagesPending;
  NSMutableSet<CALayer*>* _cssCoveredLayers;
  PeachShapeBatch _cssShapes;
  PeachImageBatch _cssImageBatch;
  bool _cssImagesBatched;
  std::vector<uint32_t> _cssBatchLayers, _cssBatchCandidates;
  std::vector<bool> _cssBatchMembership;
  UIView* _cssViewTransitionOverlay;
  NSDictionary<NSString*, UIView*>* _cssViewTransitionOld;
  UIViewPropertyAnimator* _cssViewTransitionAnimator;
  std::unordered_set<peach_node> _cssTransitionNamed;
  BOOL _cssViewTransitionCapturing;
  NSHashTable<PeachScrollView*>* _scrollSeeks;
  NSMutableDictionary<NSNumber*, NSDictionary*>* _scrollOptions;
  NSMutableDictionary<NSNumber*, NSMutableArray<UIView*>*>* _projectionHosts;
  LayerTree _tree;
  std::vector<PeachLayerUpdate> _layerChanges;
  std::vector<uint32_t> _changedLayers;
  std::vector<uint8_t> _mountVisited;
  std::vector<uint32_t> _classifyStamp;
  uint32_t _classifyPass;
  std::unordered_map<uint32_t, PeachInlineInkGroup> _inlineInkGroups;
  std::vector<uint32_t> _inlineInkOwners, _restoredInlineInk;
  std::unordered_set<uint32_t> _changedHosts;
  std::unordered_set<uint32_t> _shiftedWrapperHosts;
  std::vector<std::pair<UIView*, CALayer*>> _wrappersToDetach;
  bool _restoredWrapperHost;
  std::unordered_set<peach_node> _dirtyAttachments;
  std::vector<peach_node> _dirtyContextMenus;
  uint64_t _gestureNodesRevision;
  std::unordered_set<peach_node> _gestureNodeSet;
  std::unordered_set<peach_node> _dirtyGestureNodes;
  std::unordered_set<peach_node> _attachments;
  // the attachments with one native part, which stays in its node's frame
  std::unordered_set<peach_node> _framedAttachments;
  std::unordered_set<peach_node> _retainedAttachments;
  NSMutableDictionary<NSNumber*, PeachContextMenu*>* _contextMenuInteractions;
  // zoom sources with no view of their own, keyed by the child node whose view they mark
  NSMutableDictionary<NSNumber*, PeachZoomMarker*>* _zoomInteractions;
  NSMutableDictionary<NSNumber*, OneNativeSwitchView*>* _controls;
  NSMutableDictionary<NSNumber*, UIActivityIndicatorView*>* _indicators;
  struct SystemButton {
    // what the system shows of it, 0 where the page draws the button
    uint32_t state = 0;
    PeachSystemButton* view = nil;
  };
  // each button element, with uikit's button once the core leaves the element to the system and its row is near
  std::unordered_map<peach_node, SystemButton> _systemButtons;
#if ONE_GROUP_WEB
  NSMutableDictionary<NSNumber*, PeachWebView*>* _webViews;
#endif
  NSMutableDictionary<NSNumber*, OneSwiftHostView*>* _swiftViews;
  NSMutableDictionary<NSNumber*, UIView*>* _nativeViews;
  NSMutableDictionary<NSNumber*, PeachLeafMeasure*>* _measurers;
  std::map<std::pair<peach_node, uint32_t>, peach_value> _boundStyles;
  BOOL _boundStyleChanged;
  BOOL _nestedUpdate;
  CAPropertyAnimation* _nestedKeyboardMotion;
  CGRect _backdropDirtyRect;
  NSMutableDictionary<NSNumber*, PeachSafeAreaScope*>* _safeAreas;
  NSMutableOrderedSet<PeachSafeAreaView*>* _pendingInsets;
  std::unordered_map<peach_node, id<PeachContainer>> _containers;
  struct ControlChange {
    NSString* kind;
    NSData* record;
    PeachContainerEmit emit;
    bool due = false;
  };
  // what each form control out of sight takes as it comes near
  std::unordered_map<peach_node, ControlChange> _controlChanges;
  NSHashTable<id<PeachBoundContainerValues>>* _boundValueContainers;
  NSHashTable<PeachSwiftUI*>* _glassControls;
  NSHashTable<PeachReservedRegions*>* _reservedRegions;
  NSMutableDictionary<NSNumber*, UIToolTipInteraction*>* _tooltips;
  NSMutableDictionary<NSNumber*, PeachNativeHandleSlot*>* _nativeHandles;
  NSMutableSet<NSNumber*>* _cssColoredControls;
  uint64_t _cssGeneration;
  uint64_t _safeAreaConsumerRevision;
  uint64_t _checkedSafeAreaRevision;
  std::unordered_set<peach_node> _safeAreaConsumerNodes;
  MountViewSet _safeAreaSubtreeAncestors;
  BOOL _safeAreaSubtreeCacheValid;
  BOOL _cssControlsConfigured;
  NSMutableSet<NSNumber*>* _cssTextControls;
  std::unordered_map<peach_node, NSHashTable<id<PeachContainer>>*> _placementOwners;
  NSMutableDictionary<NSNumber*, NSMutableDictionary<NSNumber*, PeachMotion*>*>* _motions;
  NSMutableDictionary<NSNumber*, NSMutableArray<PeachMotion*>*>* _endedMotions;
  std::unordered_map<peach_node, NSString*> _portalNames;
  PeachGPU* _gpu;
  PeachViewPool* _pool;
  NSObject* _accessibilityLifetime;
  std::unordered_set<peach_node> _layerBackedImages;
  NSMutableDictionary<NSNumber*, PeachImageAccessibilityElement*>* _imageAccessibilityElements;
  NSMutableDictionary<NSNumber*, id>* _liveRegions;
  peach_core* _core;
  peach_surface _surface;
  BOOL _accessibilityClientAttached;
  BOOL _paragraphAccessibilityChanged;
  BOOL _viewsMutated;
  BOOL _configuringContainer;
  NSMutableDictionary<NSNumber*, PeachVirtualViewState*>* _virtualViews;
  NSMutableOrderedSet<PeachTableList*>* _tablesAwaitingRefill;
  struct PreparingListRow {
    peach_node row;
    PeachTableList* __weak table;
    uint64_t frame;
    bool viewsPrepared = false;
    PeachScrollView* __weak scroll = nil;
    CGRect extent = CGRectNull;
    std::vector<uint32_t> backings;
    size_t nextBacking = 0;
    bool hasPreparedRasters = false;
  };
  std::unordered_map<uint32_t, PreparingListRow> _preparingListRows;
  std::vector<PeachScrollView*> _initialScrolls;
  uint64_t _listFrame;
  BOOL _coreListAdmissionPaused;
  struct ListScrollTarget {
    peach_node list;
    peach::list::ItemTarget item;
    double position, offset;
    BOOL clampToContent;
  };
  struct PendingScroll {
    ScrollCommand command;
    std::optional<ListScrollTarget> item;
  };
  std::vector<PendingScroll> _scrollCommands;
}

- (instancetype)initWithRoot:(UIView*)root requestFrame:(void (^)(void))requestFrame {
  self = [super init];
  if (self) {
    _root = root;
    _requestFrame = [requestFrame copy];
    _backdropDirtyRect = CGRectInfinite;
    _cssBackdrops = [NSMutableDictionary dictionary];
    _cssCoveredLayers = [NSMutableSet set];
    _scrollOptions = [NSMutableDictionary dictionary];
    _projectionHosts = [NSMutableDictionary dictionary];
    _contextMenuInteractions = [NSMutableDictionary dictionary];
    _zoomInteractions = [NSMutableDictionary dictionary];
    _controls = [NSMutableDictionary dictionary];
    _indicators = [NSMutableDictionary dictionary];
#if ONE_GROUP_WEB
    _webViews = [NSMutableDictionary dictionary];
#endif
    _swiftViews = [NSMutableDictionary dictionary];
    _nativeViews = [NSMutableDictionary dictionary];
    _measurers = [NSMutableDictionary dictionary];
    _safeAreas = [NSMutableDictionary dictionary];
    _tooltips = [NSMutableDictionary dictionary];
    _nativeHandles = [NSMutableDictionary dictionary];
    _motions = [NSMutableDictionary dictionary];
    _endedMotions = [NSMutableDictionary dictionary];
#if PEACH_NATIVE_WEBGPU
    __weak PeachMount* owner = self;
    _gpu = [[PeachGPU alloc] initWithCssForegroundReady:^{
      if (PeachMount* mount = owner; mount && !mount->_dirtyCssForegrounds.empty()) mount->_requestFrame();
    } requestFrame:^{
      if (PeachMount* mount = owner) mount->_requestFrame();
    }];
    _gpu.viewForNode = ^UIView*(peach_node node) { return [owner viewForNode:node]; };
    _gpu.contentRevision = ^double(peach_node node) { return [owner contentRevision:node]; };
#endif
    _pool = [PeachViewPool new];
    _liveRegions = [NSMutableDictionary dictionary];
    _virtualViews = [NSMutableDictionary dictionary];
    _accessibilityClientAttached = UIAccessibilityIsVoiceOverRunning() || UIAccessibilityIsSwitchControlRunning();
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(accessibilityChanged:)
      name:UIAccessibilityVoiceOverStatusDidChangeNotification object:nil];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(accessibilityChanged:)
      name:UIAccessibilitySwitchControlStatusDidChangeNotification object:nil];
  }
  return self;
}

- (NSDictionary<NSString*, NSNumber*>*)layoutForNode:(peach_node)node relativeTo:(peach_node)ancestor {
  peach_rect frame{};
  if (peach_mount_measure_layout(_core, node, ancestor, &frame) != PEACH_OK) return nil;
  return @{@"x": @(frame.x), @"y": @(frame.y), @"width": @(frame.width), @"height": @(frame.height)};
}

- (UIView*)viewForNode:(peach_node)node { return _mounted[node].view; }
// a container's cell moves this view with uikit's layout and scrolling, which the core never sees
- (BOOL)hostPlacement:(peach_node)node x:(double*)x y:(double*)y {
  const auto& entry = _mounted[node];
  if (!entry.row && (_placementOwners.empty() || !_placementOwners.contains(node))) return NO;
  UIView* view = entry.row ? [self viewForTableRow:node] : entry.view;
  // an elided row's cell holds its one child, which sits at its own frame inside the row
  CGPoint offset = CGPointZero;
  if (entry.row && entry.elided) {
    LayerModel row;
    peach_mount_node child;
    if (!_tree.model(peach_layers_id(node), row) || row.children->size() != 1 ||
        peach_layers_node(_core, row.children->front(), &child) != PEACH_OK)
      return NO;
    offset = CGPointMake(child.frame.x, child.frame.y);
  }
  UIView* space = view.superview;
  if (!space || !_root.window) return NO;
  const CGRect bounds = view.bounds;
  const CGPoint anchor = view.layer.anchorPoint;
  CGPoint origin = CGPointMake(view.center.x - bounds.size.width * anchor.x - offset.x,
                               view.center.y - bounds.size.height * anchor.y - offset.y);
  // a drawn row's cell shows its drawing while the live row waits on a shelf at the drawing's frame
  if (!view.window) {
    for (UIView* ancestor = space; ancestor; ancestor = ancestor.superview) {
      if (PeachDrawnRowView* drawn = PeachDrawnRowForShelf(ancestor)) {
        origin = [space convertPoint:origin toView:ancestor];
        space = drawn;
        break;
      }
    }
  }
  if (space.window != _root.window) return NO;
  origin = [space convertPoint:origin toView:_root];
  *x = origin.x;
  *y = origin.y;
  return YES;
}
- (double)contentRevision:(peach_node)node {
  const int slot = peach_core_impl::slotOf(_core, node);
  CALayer* layer = _mounted[node].view.layer;
  if (slot < 0 || !layer || [_images decodingUnder:layer]) return -1;
  return _core->table->doubles(slot)[peach_scene::kSubGen];
}
- (id<PeachContainer>)containerForNode:(peach_node)node {
  const auto found = _containers.find(node);
  return found == _containers.end() ? nil : found->second;
}
- (UIView*)viewForTableRow:(peach_node)node {
  const auto& row = _mounted[node];
  if (!row.elided) return row.view;
  LayerModel model;
  if (!_tree.model(peach_layers_id(node), model) || model.children->size() != 1) return nil;
  return _mounted.layer(model.children->front()).view;
}
- (CGSize)layoutSizeForNode:(peach_node)node {
  peach_rect frame{};
  if (peach_mount_measure_layout(_core, node, node, &frame) != PEACH_OK) return CGSizeZero;
  return CGSizeMake(frame.width, frame.height);
}
- (CALayer*)renderLayerForNode:(peach_node)node { return _mounted[node].backing; }
- (BOOL)subtreeChangedForNode:(peach_node)node {
  const uint32_t layer = peach_layers_id(node);
  return layer / 2 < _layerChanges.size() && _layerChanges[layer / 2] != PeachLayerUpdate::Unchanged;
}
- (void)consumeDirtyGestureNodes:(void (^)(peach_node node))visitor {
  if (_dirtyGestureNodes.empty()) return;
  std::unordered_set<peach_node> dirty;
  dirty.swap(_dirtyGestureNodes);
  for (const peach_node node : dirty) visitor(node);
}

- (void)setMountedView:(UIView*)view forEntry:(MountedNode&)entry {
  if (entry.view == view) return;
  entry.view = view;
  _viewsMutated = YES;
  if (_gestureNodeSet.contains(entry.handle)) _dirtyGestureNodes.insert(entry.handle);
}

- (NSString*)imageZoomSource:(peach_node)node {
  UIView* view = [self viewForNode:node];
  if (!view.window) return nil;
  [_imageZoomMarker setContent:nil];
  NSString* identifier = NSUUID.UUID.UUIDString;
  _imageZoomNode = node;
  _imageZoomMarker = [[PEACH_SWIFTUI_CLASS(PeachZoomMarker, @"PeachOneControls.PeachZoomMarker") alloc] initWithDetectsAlignment:NO];
  [_imageZoomMarker configureWithIdentifier:identifier alignment:nil animateAspectRatioChange:NO];
  [_imageZoomMarker setContent:view];
  return identifier;
}
- (void)queueScroll:(PendingScroll)pending {
  const auto& entry = _mounted[pending.command.node];
  if (entry.cssClip || entry.clipsOwnBounds || entry.flat) _dirtyAttachments.insert(pending.command.node);
  _scrollCommands.push_back(std::move(pending));
}
- (void)scroll:(ScrollCommand)command {
  [self queueScroll:{command, std::nullopt}];
}
- (peach_status)scrollList:(peach_node)list index:(uint32_t)index position:(double)position
                   offset:(double)offset animated:(BOOL)animated clampToContent:(BOOL)clampToContent {
  peach::list::ItemTarget item{index};
  const auto status = peach_core_impl::readListItem(_core, list, item, nullptr);
  if (status == PEACH_OK)
    [self queueScroll:{{item.scroll, ScrollCommand::To, 0, 0, bool(animated)},
                       ListScrollTarget{list, item, position, offset, clampToContent}}];
  return status;
}
- (void)flushScrollCommands {
  std::vector<PendingScroll> commands;
  commands.swap(_scrollCommands);
  for (auto& [command, target] : commands) {
    // a css scroll container scrolls in the scroll view inside its box
    const auto& entry = _mounted[command.node];
    PeachScrollView* view = entry.cssScroll ?: static_cast<PeachScrollView*>(entry.view);
    if (![view isKindOfClass:PeachScrollView.class]) continue;
    if (target) {
      peach_list_item_record item{};
      if (peach_core_impl::readListItem(_core, target->list, target->item, &item) == PEACH_OK)
        [view scrollToItem:item.frame position:target->position offset:target->offset
                  animated:command.animated clampToContent:target->clampToContent];
      continue;
    }
    switch (command.kind) {
      case ScrollCommand::To: [view scrollTo:CGPointMake(command.x, command.y) animated:command.animated]; break;
      case ScrollCommand::End: [view scrollToEnd:command.animated]; break;
      case ScrollCommand::SeekEnd: [view seekEnd]; break;
      case ScrollCommand::Flash: [view flashScrollIndicators]; break;
    }
  }
}
- (void)accessibilityChanged:(NSNotification*)notification {
  if ([notification.name isEqualToString:UIAccessibilityVoiceOverStatusDidChangeNotification])
    for (NSNumber* key in _liveRegions.allKeys) _liveRegions[key] = @NO;
  const BOOL attached = UIAccessibilityIsVoiceOverRunning() || UIAccessibilityIsSwitchControlRunning();
  if (attached != _accessibilityClientAttached) {
    _accessibilityClientAttached = attached;
    _paragraphAccessibilityChanged = YES;
    peach_core_impl::layersSetAccessibilityClient(_core, _surface, attached);
    [self applyControlChanges:YES];
    _requestFrame();
  }
}
- (void)attachNode:(peach_node)node {
  if (_attachments.insert(node).second)
    peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::attachment, true);
  [self unframeNode:node];
}
// its one native part is a field or a control that tab reaches, or framed alone
- (void)attachFramedNode:(peach_node)node part:(peach_core_impl::LayerPlatformFact)part {
  using Fact = peach_core_impl::LayerPlatformFact;
  if (!_framedAttachments.contains(node)) {
    // the node's other parts can draw anywhere
    if (_attachments.contains(node)) return;
    [self attachNode:node];
    _framedAttachments.insert(node);
    peach_core_impl::layersSetPlatformFact(_core, node, Fact::framed, true);
  }
  for (const Fact each : {Fact::field, Fact::control})
    peach_core_impl::layersSetPlatformFact(_core, node, each, each == part);
}
- (void)unframeNode:(peach_node)node {
  using Fact = peach_core_impl::LayerPlatformFact;
  if (!_framedAttachments.erase(node)) return;
  for (const Fact each : {Fact::field, Fact::control, Fact::framed})
    peach_core_impl::layersSetPlatformFact(_core, node, each, false);
}
- (void)scrollInsetAdjustment:(peach_node)node behavior:(UIScrollViewContentInsetAdjustmentBehavior)behavior
                          tag:(NSInteger)tag options:(NSDictionary*)options {
  NSMutableDictionary* configured = options ? [options mutableCopy] : [NSMutableDictionary dictionary];
  configured[@"insetAdjustment"] = @(behavior);
  configured[@"tag"] = @(tag);
  if ([_scrollOptions[@(node)] isEqualToDictionary:configured]) return;
  _scrollOptions[@(node)] = configured;
  if (behavior != UIScrollViewContentInsetAdjustmentNever) {
    if (_safeAreaConsumerNodes.insert(node).second) [self bumpSafeAreaConsumerRevision];
    if (UIView* view = _mounted[node].view) PeachTableListDisableSafeAreaIsolationForView(view);
  } else if (_safeAreaConsumerNodes.contains(node)) {
    [self refreshSafeAreaConsumer:node];
  }
  _dirtyAttachments.insert(node);
}
- (void)virtualView:(peach_node)node initialHidden:(BOOL)hidden renderState:(NSInteger)renderState
            changed:(void (^)(NSDictionary*))changed {
  NSNumber* key = @(node);
  PeachVirtualViewState* state = _virtualViews[key];
  if (!state) {
    state = [PeachVirtualViewState new];
    state.mode = hidden ? 2 : 0;
    _virtualViews[key] = state;
    peach_core_impl::layersObserveNativeScroll(_core, _cssBackdrops.count, true);
  }
  state.renderState = renderState;
  state.changed = changed;
}
- (void)updateVirtualViews {
  if (!_virtualViews.count) return;
  for (NSNumber* key in _virtualViews.allKeys) {
    peach_virtual_view_record record;
    if (peach_mount_virtual_view(_core, key.unsignedLongLongValue, &record) != PEACH_OK) {
      [_virtualViews removeObjectForKey:key];
      continue;
    }
    PeachVirtualViewState* state = _virtualViews[key];
    const NSInteger previous = state.mode;
    if (record.mode == previous) continue;
    state.mode = record.mode;
    if (record.mode == 0 && previous == 1 && state.renderState == 1) continue;
    const auto rect = [](peach_rect value) {
      return @{@"x": @(value.x), @"y": @(value.y), @"width": @(value.width), @"height": @(value.height)};
    };
    NSDictionary* event = @{@"mode": @(record.mode), @"targetRect": rect(record.target), @"thresholdRect": rect(record.threshold)};
    void (^changed)(NSDictionary*) = state.changed;
    dispatch_async(dispatch_get_main_queue(), ^{ changed(event); });
  }
}
- (void)applyTextFades {
  peach_core_impl::textVisitFades(_core, _surface, (__bridge void*)self,
    [](void* context, peach_node node, std::span<const peach_text::WordFadeSpan> fades) {
      PeachMount* mount = (__bridge PeachMount*)context;
      [mount->_mounted[node].paragraph applyFades:fades];
    });
}
- (UIView*)rootView { return _root; }
- (void)nativeView:(peach_node)node view:(UIView*)view {
  NSNumber* key = @(node);
  [_nativeViews[key] removeFromSuperview];
  if (view) {
    _nativeViews[key] = view;
    if (_safeAreaConsumerNodes.insert(node).second) [self bumpSafeAreaConsumerRevision];
    PeachTableListDisableSafeAreaIsolationForView(view);
  } else {
    [_nativeViews removeObjectForKey:key];
    if (_safeAreaConsumerNodes.contains(node)) [self refreshSafeAreaConsumer:node];
    _safeAreaSubtreeCacheValid = NO;
  }
  [self attachNode:node];
  _dirtyAttachments.insert(node);
}
- (UIView*)nativeViewForNode:(peach_node)node { return _nativeViews[@(node)]; }
- (CGRect)imageAccessibilityFrame:(peach_node)node {
  LayerModel model;
  if (!_core || !_layerBackedImages.contains(node) || !_tree.model(peach_layers_id(node), model) ||
      model.fields[kOpacity] < .01) return CGRectNull;
  const auto* fields = model.fields;
  const double scale = _root.window.screen.scale ?: UIScreen.mainScreen.scale;
  const auto transform = PeachLayerTransform(fields, scale);
  if (!CATransform3DIsAffine(transform)) return CGRectNull;
  const auto bounds = CGRectMake(0, 0, fields[kWidth] / scale, fields[kHeight] / scale);
  auto frame = CGRectOffset(CGRectApplyAffineTransform(bounds, CATransform3DGetAffineTransform(transform)),
                            fields[kTranslateX] / scale, fields[kTranslateY] / scale);
  const CGRect clip = _mounted[node].projectedClip;
  if (!CGRectIsNull(clip)) frame = CGRectIntersection(frame, clip);
  return frame;
}

- (NSString*)imageAccessibilityLabel:(peach_node)node {
  return _core && _layerBackedImages.contains(node) ? PeachAccessibilityLabel(_core, node) : nil;
}

- (UIAccessibilityElement*)imageAccessibilityElement:(peach_node)node {
  if (CGRectIsEmpty([self imageAccessibilityFrame:node])) return nil;
  NSNumber* key = @(node);
  PeachImageAccessibilityElement* element = _imageAccessibilityElements[key];
  if (!element) {
    if (!_imageAccessibilityElements) _imageAccessibilityElements = [NSMutableDictionary dictionary];
    element = [[PeachImageAccessibilityElement alloc] initWithAccessibilityContainer:_root];
    element.mount = self;
    element.node = node;
    element.accessibilityTraits = UIAccessibilityTraitImage;
    element.accessibilityIdentifier = PeachAccessibilityDefaultIdentifier(node);
    _imageAccessibilityElements[key] = element;
  }
  return element;
}

- (id)accessibilityElementAt:(CGPoint)point {
  PeachInputView* root = static_cast<PeachInputView*>(_root);
  const auto origin = root.coreOrigin;
  UIView* view = [self hitViewForNode:peach_mount_hit_test(_core, _surface, point.x + origin.x, point.y + origin.y)];
  for (; view && view != root; view = view.superview)
    if (view.isAccessibilityElement) return view;
  return nil;
}

- (NSArray*)mountedAccessibilityElements {
  if (!_core || _layerBackedImages.empty()) return nil;
  NSMutableOrderedSet* elements = [NSMutableOrderedSet orderedSet];
  for (const uint32_t layer : _tree.roots()) {
    const auto& entry = _mounted.layer(layer);
    const auto node = entry.handle;
    if (!node) continue;
    if (_layerBackedImages.contains(node)) {
      if (id element = [self imageAccessibilityElement:node]) [elements addObject:element];
    } else if (UIView* view = entry.view) {
      while (view.superview && view.superview != _root) view = view.superview;
      if (view.superview == _root) [elements addObject:view];
    }
  }
  [elements addObjectsFromArray:_root.subviews];
  return PeachAccessibilityFlattenContents(elements.array) ?: elements.array;
}

- (void)accessibilityEvent:(peach_node)node name:(NSString*)name {
  if (![name isEqualToString:@"focus"]) return;
  if (_layerBackedImages.contains(node)) {
    if (UIAccessibilityElement* target = [self imageAccessibilityElement:node])
      UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, target);
    return;
  }
  const auto& entry = _mounted[node];
  UIView* view = entry.view;
  if (!view.window || PeachViewAccessibilityHidden(view)) return;
  id target = nil;
#if !PEACH_PLAIN_IOS
  target = [_inputs accessibilityView:node];
#endif
  id<PeachContainer> container = PeachFindNodeObject(_containers, node);
  if (!target && [container respondsToSelector:@selector(accessibilityView)]) target = [container accessibilityView];
  if (!target) target = view.isAccessibilityElement ? view : entry.paragraph.accessibilityElements.firstObject;
  if (target) UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, target);
}
- (NSArray*)accessibilityOrderForNode:(peach_node)node {
  peach_accessibility_record record;
  if (peach_accessibility_read(_core, node, &record) != PEACH_OK || !record.order_count) return @[];
  std::vector<peach_node> order(record.order_count);
  const auto count = peach_accessibility_order(_core, node, order.data(), order.size());
  NSMutableArray* result = [NSMutableArray arrayWithCapacity:count];
  for (size_t index = 0; index < count; ++index) {
    UIView* child = _mounted[order[index]].view;
    if (child.window && !PeachViewAccessibilityHidden(child)) [result addObject:child];
  }
  return result;
}
- (void)announceChangedLiveRegions {
  if (!_liveRegions.count || !UIAccessibilityIsVoiceOverRunning()) return;
  for (NSNumber* key in _liveRegions.allKeys) {
    UIView* view = _mounted[key.unsignedLongLongValue].view;
    if (!view.window) continue;
    BOOL hidden = NO;
    for (UIView* ancestor = view; ancestor && ![ancestor isKindOfClass:UIWindow.class] && !hidden; ancestor = ancestor.superview)
      hidden = ancestor.hidden || PeachViewAccessibilityHidden(ancestor);
    if (hidden) {
      _liveRegions[key] = @NO;
      continue;
    }
    const auto node = key.unsignedLongLongValue;
    peach_accessibility_record record;
    if (peach_accessibility_read(_core, node, &record) != PEACH_OK) continue;
    id baseline = _liveRegions[key];
    if (record.flags & PEACH_ACCESSIBILITY_BUSY) {
      if (baseline == NSNull.null) _liveRegions[key] = @[];
      continue;
    }
    NSMutableArray<NSArray*>* current = [NSMutableArray array];
    peach_accessibility_live_content(_core, node, [](void* data, peach_node part, peach_accessibility_string string) {
      NSString* text = [[NSString alloc] initWithBytes:string.utf8 length:string.len encoding:NSUTF8StringEncoding];
      if (text.length) [(__bridge NSMutableArray*)data addObject:@[@(part), text]];
    }, (__bridge void*)current);
    _liveRegions[key] = current;
    const auto role = record.semantic_role;
    const BOOL alert = role.len == 5 && std::memcmp(role.utf8, "alert", 5) == 0;
    if ([baseline isEqual:@NO] || (baseline == NSNull.null && !alert)) continue;
    NSArray<NSArray*>* previous = baseline == NSNull.null ? @[] : baseline;
    NSMutableArray<NSString*>* all = [NSMutableArray arrayWithCapacity:current.count];
    NSMutableArray<NSString*>* oldText = [NSMutableArray arrayWithCapacity:previous.count];
    NSMutableDictionary<NSNumber*, NSString*>* old = [NSMutableDictionary dictionary];
    for (NSArray* part in previous) {
      [oldText addObject:part[1]];
      old[part[0]] = part[1];
    }
    const uint32_t relevant = record.relevant ?: (PEACH_ACCESSIBILITY_RELEVANT_ADDITIONS | PEACH_ACCESSIBILITY_RELEVANT_TEXT);
    NSMutableArray<NSString*>* changed = [NSMutableArray array];
    for (NSArray* part in current) {
      NSString* prior = old[part[0]];
      NSString* next = part[1];
      [all addObject:next];
      if ((prior && ![prior isEqual:next] && (relevant & PEACH_ACCESSIBILITY_RELEVANT_TEXT)) ||
          (!prior && (relevant & PEACH_ACCESSIBILITY_RELEVANT_ADDITIONS))) [changed addObject:next];
      [old removeObjectForKey:part[0]];
    }
    if (relevant & PEACH_ACCESSIBILITY_RELEVANT_REMOVALS)
      for (NSArray* part in previous) if (old[part[0]]) [changed addObject:part[1]];
    if (!changed.count || [all isEqual:oldText]) continue;
    NSString* label = [(record.atomic_state == PEACH_ACCESSIBILITY_STATE_TRUE ? all : changed)
        componentsJoinedByString:@" "];
    if (!label.length) continue;
    const BOOL polite = (record.flags & PEACH_ACCESSIBILITY_LIVE_POLITE) != 0;
    NSAttributedString* speech = [[NSAttributedString alloc] initWithString:label attributes:@{
      UIAccessibilitySpeechAttributeQueueAnnouncement: @(polite),
      UIAccessibilitySpeechAttributeAnnouncementPriority: polite ? UIAccessibilityPriorityLow : UIAccessibilityPriorityHigh
    }];
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, speech);
  }
}
- (NSDictionary<NSString*, NSNumber*>*)statistics {
  NSUInteger views = 0, layers = 0;
  for (const auto& entry : _mounted.rows) {
    views += entry.view != nil;
    layers += entry.backing != nil;
  }
  return @{@"views": @(views), @"pooledViews": @(_pool.count),
    @"layers": @(layers), @"flatLayers": @(layers - views),
    @"createdBoxes": @(_pool.created), @"reusedBoxes": @(_pool.reused), @"reusedRows": @(_pool.reusedRows)};
}
- (CGPoint)translationAcrossElidedParents:(uint32_t)id scale:(CGFloat)scale {
  CGPoint translation = CGPointZero;
  while (_mounted.layer(id).promotesChildren) {
    LayerModel wrapper;
    if (!_tree.model(id, wrapper)) break;
    translation.x += wrapper.fields[kTranslateX];
    translation.y += wrapper.fields[kTranslateY];
    id = wrapper.parent;
  }
  return CGPointMake(translation.x / scale, translation.y / scale);
}

- (uint32_t)placementHost:(uint32_t)id {
  while (_mounted.layer(id).promotesChildren) {
    LayerModel wrapper;
    if (!_tree.model(id, wrapper)) break;
    id = wrapper.parent;
  }
  return id;
}

- (NSDictionary<NSString*, NSNumber*>*)geometryForNode:(peach_node)node {
  peach_mount_node record;
  const auto& entry = _mounted[node];
  const auto id = peach_layers_id(node);
  CALayer* layer = entry.backing;
  UIWindow* window = self.window;
  if ((!layer && !entry.elided) || !window || peach_layers_node(_core, id, &record) != PEACH_OK || record.node != node)
    return nil;
  CGRect frame = CGRectZero;
  if (entry.elided) {
    LayerModel model;
    if (!_tree.model(id, model)) return nil;
    const auto parentId = [self placementHost:model.parent];
    const auto& parent = _mounted.layer(parentId);
    UIView* host = parentId == kRootLayer ? _root : parent.childHost();
    layer = host ? host.layer : parent.childLayer();
    if (!layer) return nil;
    const auto* f = model.fields;
    const double scale = window.screen.scale ?: UIScreen.mainScreen.scale;
    const CGPoint translation = [self translationAcrossElidedParents:model.parent scale:scale];
    frame = CGRectMake(f[kTranslateX] / scale + translation.x, f[kTranslateY] / scale + translation.y,
                       f[kWidth] / scale, f[kHeight] / scale);
  }
  CALayer* presented = layer.presentationLayer ?: layer;
  CALayer* target = presented == layer ? window.layer : window.layer.presentationLayer ?: window.layer;
  CGRect page = [presented convertRect:entry.elided ? frame : presented.bounds toLayer:target];
  return @{@"x": @(record.frame.x), @"y": @(record.frame.y),
    @"width": @(page.size.width), @"height": @(page.size.height),
    @"pageX": @(page.origin.x), @"pageY": @(page.origin.y)};
}
- (void)bindCore:(peach_core*)core {
  const bool changed = _core != core;
  if (changed) _accessibilityLifetime = core ? [NSObject new] : nil;
  if (changed && _core) {
    _core->hostPlacement = nullptr;
    peach_closure_motion_presenter(_core, nullptr, nullptr);
    peach_closure_property_motion_presenter(_core, nullptr, nullptr);
    [_gpu stopWorlds];
    _scrollCommands.clear();
    _layerBackedImages.clear();
    [_imageAccessibilityElements removeAllObjects];
    [_liveRegions removeAllObjects];
    [_virtualViews removeAllObjects];
    [_tablesAwaitingRefill removeAllObjects];
    _pendingInsets = nil;
    for (PeachSafeAreaScope* scope in _safeAreas.allValues) [scope close];
    NSArray<NSNumber*>* oldSafeAreas = _safeAreas.allKeys;
    [_safeAreas removeAllObjects];
    for (NSNumber* key in oldSafeAreas) [self refreshSafeAreaConsumer:key.unsignedLongLongValue];
    for (const auto& [key, value] : _boundStyles) peach_value_release(_core, value);
    _boundStyles.clear();
    for (PeachNativeHandleSlot* slot in _nativeHandles.allValues) [slot publish:nil];
    [_nativeHandles removeAllObjects];
    _retainedAttachments.clear();
  }
  _core = core;
  if (changed && core) {
    __weak PeachMount* weakSelf = self;
    // uikit answers only on main; a read elsewhere keeps the core's own placement
    core->hostPlacement = [weakSelf](peach_node node, double& x, double& y) {
      if (!NSThread.isMainThread) return false;
      PeachMount* mount = weakSelf;
      return mount && [mount hostPlacement:node x:&x y:&y];
    };
    peach_closure_motion_presenter(core, [](void* user, peach_node node, const peach_kernel* kernel, uint32_t output) {
      auto* mount = (__bridge PeachMount*)user;
      return int([mount motion:node property:PEACH_MOTION_TRANSLATE_Y kernel:kernel outputs:&output count:1]);
    }, (__bridge void*)self);
    peach_closure_property_motion_presenter(core, [](void* user, peach_node node, peach_motion_property property,
        const peach_kernel* kernel, const uint32_t* outputs, uint32_t count) {
      auto* mount = (__bridge PeachMount*)user;
      return int([mount motion:node property:property kernel:kernel outputs:outputs count:count]);
    }, (__bridge void*)self);
  }
  PeachUpdatePlatformText(core, self.traitCollection);
#ifndef PEACH_NO_CSS_CASCADE
  if (core) peach_css_platform_colors(core, PeachResolvePlatformColor, PeachColorTraits(self.traitCollection));
#endif
}
- (CGSize)measure:(peach_node)node width:(double)width mode:(peach_measure_mode)widthMode
           height:(double)height mode:(peach_measure_mode)heightMode {
  if (widthMode == PEACH_MEASURE_EXACTLY && heightMode == PEACH_MEASURE_EXACTLY)
    return CGSizeMake(width, height);
  NSNumber* key = @(node);
  id<PeachContainer> container = PeachFindNodeObject(_containers, node);
  const BOOL swiftAtMostHeight =
      heightMode == PEACH_MEASURE_AT_MOST && [container isKindOfClass:PeachSwiftUIClassIfLoaded()];
  const CGSize proposal = CGSizeMake(
      widthMode == PEACH_MEASURE_UNDEFINED ? CGFLOAT_MAX : width,
      heightMode == PEACH_MEASURE_UNDEFINED || swiftAtMostHeight ? CGFLOAT_MAX : height);
  // what is measured may be as wide as what it says, which it is still to be told
  if (const auto change = _controlChanges.find(node); change != _controlChanges.end())
    change->second.due = change->second.due || widthMode != PEACH_MEASURE_EXACTLY;
  CGSize size;
  if ([container isKindOfClass:PeachTextarea.class]) {
    size = [static_cast<PeachTextarea*>(container) sizeThatFits:proposal
                                                     widthExact:widthMode == PEACH_MEASURE_EXACTLY];
  } else if ([container respondsToSelector:@selector(sizeThatFits:)]) {
    size = [container sizeThatFits:proposal];
  } else if (UIView* view = _indicators[key] ?: _nativeViews[key]) {
    size = [view sizeThatFits:proposal];
  } else {
    size = [_measurers[key] sizeWithWidth:proposal.width height:proposal.height];
  }
  if (widthMode == PEACH_MEASURE_EXACTLY) size.width = width;
  else if (widthMode == PEACH_MEASURE_AT_MOST) size.width = MIN(width, size.width);
  if (heightMode == PEACH_MEASURE_EXACTLY) size.height = height;
  else if (heightMode == PEACH_MEASURE_AT_MOST) size.height = MIN(height, size.height);
  return size;
}
- (UITraitCollection*)traitCollection { return self.window.traitCollection; }
- (UIWindow*)window { return _portalWindow ?: _root.window ?: _hostWindow; }
- (BOOL)needsFrames { return self.frameDemand != nullptr; }
- (const char*)frameDemand {
  if (!_scrollCommands.empty()) return "display link: scroll command";
  if (_gpu.needsFrames) return "display link: gpu";
  if (_tablesAwaitingRefill.count) return "display link: table refill";
  if (!_preparingListRows.empty()) return "display link: list rows";
  return nullptr;
}
- (void)requestTableRangeRefill:(PeachTableList*)table {
  if (!_tablesAwaitingRefill) _tablesAwaitingRefill = [NSMutableOrderedSet orderedSet];
  if ([_tablesAwaitingRefill containsObject:table]) return;
  [_tablesAwaitingRefill addObject:table];
  _requestFrame();
}
- (BOOL)hasNativeMotion { return _scrollSeeks.count != 0; }

- (void)advanceNativeMotion {
  for (PeachScrollView* scroll in _scrollSeeks.allObjects)
    if (![scroll advanceSeek]) [_scrollSeeks removeObject:scroll];
}

- (BOOL)advanceWorldsAt:(CFTimeInterval)time { return [_gpu advanceWorldsAt:time]; }

- (void)beginListFrame {
  [_gpu beginFrame];
  ++_listFrame;
  const bool preparing = std::ranges::any_of(_preparingListRows, [](const auto& entry) {
    return entry.second.scroll != nil;
  });
  PeachTableList* table = _tablesAwaitingRefill.firstObject;
  bool grew = false;
  {
    const peach_core_impl::SurfaceScope scope(_core, _surface);
    if (scope) {
      // allow for two rows while keeping scene growth ahead of the core and mount walks.
      constexpr size_t kListAdmissionFreeSlots = 128;
      if (!_core->active->transaction && (table || (!preparing && peach_core_impl::listsPending(_core))))
        grew = _core->table->ensureFreeSlots(kListAdmissionFreeSlots);
      const bool paused = preparing || grew;
      if (paused || _coreListAdmissionPaused)
        peach_core_impl::layersSetListPreparationPending(_core, paused);
      _coreListAdmissionPaused = paused;
    }
  }
  if (!table) return;
  [_tablesAwaitingRefill removeObjectAtIndex:0];
  [table refillRangeForFrameAllowingSpeculation:!grew];
}
- (void)materializeApproachingRowsInTable:(PeachTableList*)table {
  if (_updating || !_onScrollMotion) return;
  for (const auto& [layer, pending] : _preparingListRows) {
    if (pending.table == table && ![table canPrepareRowOffscreen:pending.row]) {
      _onScrollMotion();
      return;
    }
  }
}
static bool PeachScrollCanPrepareListRow(PeachScrollView* scroll, CGRect extent, CGRect viewport) {
  if (!scroll.window || !scroll.clipsToBounds || scroll.zoomScale != 1 ||
      !scroll.isActivelyScrolling ||
      UIAccessibilityIsVoiceOverRunning() || UIAccessibilityIsSwitchControlRunning()) return false;
  return !CGRectIsEmpty(viewport) && !CGRectIsNull(extent) && !CGRectIntersectsRect(extent,
      CGRectInset(viewport, -CGRectGetWidth(viewport) * 0.5, -CGRectGetHeight(viewport) * 0.5));
}
- (void)materializeApproachingRowsInScroll:(PeachScrollView*)scroll {
  if (_updating || !_onScrollMotion) return;
  const CGRect viewport = scroll.bounds;
  bool needsFrame = false;
  for (const auto& [layer, pending] : _preparingListRows) {
    if (pending.scroll != scroll) continue;
    if (CGRectIntersectsRect(pending.extent, viewport)) {
      _onScrollMotion();
      return;
    }
    needsFrame = needsFrame || !PeachScrollCanPrepareListRow(scroll, pending.extent, viewport);
  }
  if (needsFrame) _requestFrame();
}
- (PeachScrollView*)scrollForPreparingRow:(peach_node)row extent:(CGRect&)out viewport:(CGRect&)viewport {
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  if (!scope) return nil;
  peach_rect extent;
  const int slot = peach_core_impl::layersListRowExtent(_core, peach_core_impl::slotOf(_core, row), extent);
  if (slot < 0) return nil;
  UIView* view = _mounted[_core->table->handle(slot)].view;
  if (![view isKindOfClass:PeachScrollView.class]) return nil;
  out = CGRectMake(extent.x, extent.y, extent.width, extent.height);
  viewport = view.bounds;
  // an anchor correction can be in the layout before the native view applies it.
  const auto* values = _core->table->doubles(slot);
  viewport.origin = CGPointMake(values[peach_scene::kScrollX], values[peach_scene::kScrollY]);
  return static_cast<PeachScrollView*>(view);
}
- (uint32_t)preparingListRowForLayer:(uint32_t)layer {
  for (LayerModel model; layer > kFrameLayer && layer != kDetachedParent && _tree.model(layer, model);
       layer = model.parent) {
    if (_preparingListRows.contains(layer)) return layer;
  }
  return 0;
}
- (void)skinRipple:(NSString*)source duration:(double)duration {
  [_gpu skinRipple:_root source:source duration:duration];
  _requestFrame();
}

- (PeachCapture)captureElement:(peach_node)node
                       hasRect:(BOOL)hasRect
                          rect:(CGRect)rect
                  maxDimension:(double)maxDimension
                          done:(void (^)(IOSurfaceRef surface, id<MTLSharedEvent> event, uint64_t value, CGRect bounds))done {
#if PEACH_NATIVE_WEBGPU
  if (!_gpu || !_core) return PeachCaptureNone;
  peach_mount_node record;
  const auto& entry = _mounted[node];
  const auto id = peach_layers_id(node);
  if (peach_layers_node(_core, id, &record) != PEACH_OK || record.node != node)
    return PeachCaptureNone;
  // an elided, flattened, or non-stacking element can paint into an ancestor or hoist positioned
  // descendants out of its layer; promote it to an attached capture host and retry next frame.
  const int slot = int((id - 2) / 2);
  const bool ownsSubtree = !entry.elided && !entry.flat && entry.backing != nil &&
      (!peach_layout::usesCssLayout(slot) ||
       peach_core_impl::layersHasPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::capture) ||
       peach_core_impl::cssStackingContext(_core, slot));
  if (!ownsSubtree) {
    [self attachNode:node];
    peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::capture, true);
    _dirtyAttachments.insert(node);
    if (!_updating) {
      if ([self update:_core surface:_surface reason:"capture"] != PEACH_OK) return PeachCaptureNone;
    } else {
      if (_requestFrame) _requestFrame();
      return PeachCaptureNextFrame;
    }
  }
  CALayer* layer = _mounted[node].backing;
  if (!layer) return PeachCaptureNone;
  UIWindow* window = nil;
  for (CALayer* cur = layer; cur; cur = cur.superlayer) {
    if ([cur.delegate isKindOfClass:UIWindow.class]) {
      window = (UIWindow*)cur.delegate;
      break;
    }
  }
  if (!window) return PeachCaptureNone;
  return [_gpu captureLayer:layer localRect:hasRect ? rect : layer.bounds window:window
               maxDimension:maxDimension done:done] ? PeachCaptureStarted : PeachCaptureNone;
#else
  (void)node; (void)hasRect; (void)rect; (void)maxDimension; (void)done;
  return PeachCaptureNone;
#endif
}

- (void)portal:(peach_node)node name:(NSString*)name {
  if (name.length) _portalNames[node] = name;
  else _portalNames.erase(node);
  [self attachNode:node];
  _dirtyAttachments.insert(node);
}

- (void)activityIndicator:(peach_node)node props:(NSDictionary*)props {
  UIActivityIndicatorView* indicator = _indicators[@(node)];
  if (!indicator) _indicators[@(node)] = indicator = [UIActivityIndicatorView new];
  indicator.activityIndicatorViewStyle = [props[@"size"] isEqualToString:@"large"] ? UIActivityIndicatorViewStyleLarge : UIActivityIndicatorViewStyleMedium;
  indicator.color = PeachProcessedColor(props[@"color"]);
  indicator.hidesWhenStopped = [props[@"hidesWhenStopped"] boolValue];
  if ([props[@"animating"] boolValue]) [indicator startAnimating];
  else [indicator stopAnimating];
  peach_leaf_invalidate(_core, node);
  [self attachFramedNode:node part:peach_core_impl::LayerPlatformFact::framed];
  _dirtyAttachments.insert(node);
}

- (NSDictionary*)safeAreaValues:(peach_node)node { return _safeAreas[@(node)].values; }
- (void)scheduleSafeAreaInsets:(PeachSafeAreaView*)view {
  if (!_pendingInsets) {
    NSMutableOrderedSet<PeachSafeAreaView*>* pending = [NSMutableOrderedSet orderedSet];
    _pendingInsets = pending;
    __weak PeachMount* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachMount* owner = weakSelf;
      if (!owner || owner->_pendingInsets != pending) return;
      owner->_pendingInsets = nil;
      if (!owner->_core) return;
      NSMutableArray<dispatch_block_t>* notifications = [NSMutableArray array];
      for (PeachSafeAreaView* candidate in pending)
        if (dispatch_block_t notify = [candidate stageInsets]) [notifications addObject:notify];
      if (!notifications.count) return;
      const auto status = peach_value_flush(owner->_core);
      if (status != PEACH_OK)
        [NSException raise:NSInternalInconsistencyException format:@"safe area value failed: %u", status];
      for (dispatch_block_t notify in notifications) notify();
    });
  }
  [_pendingInsets addObject:view];
}
- (BOOL)hasPendingInitialSafeAreaInsets {
  if (!_core || !_pendingInsets.count) return NO;
  for (PeachSafeAreaView* view in _pendingInsets)
    if (!view.hasSentInsets && view.window && view.scope) return YES;
  return NO;
}
- (BOOL)flushInitialSafeAreaInsets {
  return [self flushPendingSafeAreaInsets:YES];
}
- (BOOL)flushPendingSafeAreaInsets:(BOOL)initialOnly {
  if (!_core || !_pendingInsets.count) return NO;
  NSMutableArray<PeachSafeAreaView*>* targets = [NSMutableArray array];
  for (PeachSafeAreaView* view in _pendingInsets)
    if ((!initialOnly || !view.hasSentInsets) && view.window && view.scope) [targets addObject:view];
  if (!targets.count) return NO;
  // walk up through navigation and tab controllers and lay out top-down so UIKit
  // positions bars and propagates real safeAreaInsets before frame 1 presents.
  NSMutableOrderedSet<UIView*>* chain = [NSMutableOrderedSet orderedSet];
  for (PeachSafeAreaView* view in targets) {
    NSMutableArray<UIView*>* ancestors = [NSMutableArray array];
    UIResponder* responder = view;
    while (responder && ![responder isKindOfClass:UIViewController.class]) responder = responder.nextResponder;
    for (UIViewController* controller = static_cast<UIViewController*>(responder); controller; controller = controller.parentViewController) {
      if (controller.viewIfLoaded) [ancestors addObject:controller.viewIfLoaded];
      if ([controller isKindOfClass:UITabBarController.class]) break;
    }
    for (UIView* ancestor in ancestors.reverseObjectEnumerator) [chain addObject:ancestor];
    [chain addObject:view];
  }
  if (chain.count) {
    PeachDisableActionsScope noActions;
    for (UIView* target in chain) [target setNeedsLayout];
    for (UIView* target in chain) [target layoutIfNeeded];
  }
  NSMutableOrderedSet<PeachSafeAreaView*>* pending = _pendingInsets;
  _pendingInsets = nil;
  NSMutableArray<dispatch_block_t>* notifications = [NSMutableArray array];
  for (PeachSafeAreaView* candidate in [pending.array copy]) {
    if (dispatch_block_t notify = [candidate stageInsets]) [notifications addObject:notify];
  }
  if (!notifications.count) return NO;
  const auto status = peach_value_flush(_core);
  if (status != PEACH_OK)
    [NSException raise:NSInternalInconsistencyException format:@"safe area value failed: %u", status];
  for (dispatch_block_t notify in notifications) notify();
  return YES;
}
static BOOL PeachContainerIsSafeAreaFree(id<PeachContainer> container) {
  if ([container isKindOfClass:PeachSwiftUIClassIfLoaded()])
    return static_cast<PeachSwiftUI*>(container).safeAreaFree;
  return [container isKindOfClass:PeachSwipeActions.class] ||
         [container isKindOfClass:PeachMenu.class] ||
         [container isKindOfClass:PeachContextMenu.class] ||
         [container isKindOfClass:PeachMask.class] ||
         [container isKindOfClass:PeachBlur.class] ||
         [container isKindOfClass:PeachEdgeFade.class] ||
         [container isKindOfClass:PeachZoomContainer.class] ||
         [container isKindOfClass:PeachToolbarEntry.class] ||
         [container isKindOfClass:PeachRefreshControl.class] ||
#if ONE_GROUP_VIDEO
         [container isKindOfClass:PeachVideo.class] ||
#endif
         [container isKindOfClass:PeachTextarea.class];
}
- (uint64_t)safeAreaConsumerRevision { return _safeAreaConsumerRevision; }
- (void)bumpSafeAreaConsumerRevision {
  ++_safeAreaConsumerRevision;
  _safeAreaSubtreeCacheValid = NO;
}
- (void)refreshSafeAreaConsumer:(peach_node)node {
  NSNumber* key = @(node);
  BOOL consumes = _safeAreas[key] != nil || _nativeViews[key] != nil || _swiftViews[key] != nil;
#if ONE_GROUP_WEB
  if (!consumes) consumes = _webViews[key] != nil;
#endif
  if (!consumes) {
    NSNumber* behavior = _scrollOptions[key][@"insetAdjustment"];
    if (behavior && behavior.integerValue != UIScrollViewContentInsetAdjustmentNever) consumes = YES;
  }
  if (!consumes) {
    id<PeachContainer> container = PeachFindNodeObject(_containers, node);
    if (container && !PeachContainerIsSafeAreaFree(container)) consumes = YES;
  }
  const BOOL changed = consumes
    ? _safeAreaConsumerNodes.insert(node).second
    : (_safeAreaConsumerNodes.erase(node) > 0);
  if (changed) [self bumpSafeAreaConsumerRevision];
}
- (BOOL)subtreeUsesSafeArea:(UIView*)view {
  if (!view || _safeAreaConsumerNodes.empty()) return NO;
  if (!_safeAreaSubtreeCacheValid) {
    _safeAreaSubtreeAncestors.clear();
    for (const peach_node node : _safeAreaConsumerNodes) {
      for (UIView* current = _mounted[node].view; current; current = current.superview) {
        if (!_safeAreaSubtreeAncestors.insert(current)) break;
      }
    }
    _safeAreaSubtreeCacheValid = YES;
  }
  return _safeAreaSubtreeAncestors.contains(view);
}
#ifndef PEACH_NO_CSS_CASCADE
- (double)moveSlider:(peach_node)node to:(double)position {
  peach_slider_thumb thumb{};
  peach_core_slider_position(_core, node, position, &thumb);
  return thumb.right_to_left ? -thumb.width : thumb.width;
}
#endif
#if ONE_GROUP_WEB
- (void)webView:(peach_node)node props:(NSDictionary*)props emit:(PeachContainerEmit)emit {
  PeachWebView* view = _webViews[@(node)];
  if (!view) {
    _webViews[@(node)] = view = [[PeachWebView alloc] initWithProps:props];
    if (_safeAreaConsumerNodes.insert(node).second) [self bumpSafeAreaConsumerRevision];
  }
  view.emit = emit;
  [view configure:props];
  [self attachNode:node];
  _dirtyAttachments.insert(node);
}
- (void)webViewCommand:(peach_node)node command:(NSString*)command arguments:(NSArray*)arguments {
  [_webViews[@(node)] command:command arguments:arguments];
}
- (void)releaseWebView:(peach_node)node {
  [_webViews[@(node)] close];
  [_webViews[@(node)] removeFromSuperview];
  [_webViews removeObjectForKey:@(node)];
  if (_safeAreaConsumerNodes.contains(node)) [self refreshSafeAreaConsumer:node];
  _safeAreaSubtreeCacheValid = NO;
}
#endif
- (NSDictionary<NSString*, id>*)nativeHandlesForView:(UIView*)view container:(id<PeachContainer>)container {
  if ([view isKindOfClass:PeachScrollView.class]) return @{@"handle": view};
  if ([container respondsToSelector:@selector(nativeHandleObject)]) {
    id object = container.nativeHandleObject;
    return object ? @{@"handle": object} : nil;
  }
  if (!view) return nil;
  for (const auto& [containerNode, owner] : _containers) {
    (void)containerNode;
    if ([owner respondsToSelector:@selector(nativeHandlesForView:)])
      if (NSDictionary<NSString*, id>* handles = [owner nativeHandlesForView:view]) return handles;
  }
  return nil;
}

- (void)nativeHandle:(peach_node)node changed:(void (^)(NSDictionary<NSString*, NSString*>*))changed {
  NSNumber* key = @(node);
  if (!changed) {
    [_nativeHandles[key] revoke];
    [_nativeHandles removeObjectForKey:key];
    return;
  }
  PeachNativeHandleSlot* slot = _nativeHandles[key];
  if (!slot) _nativeHandles[key] = slot = [PeachNativeHandleSlot new];
  slot.changed = changed;
  [self attachNode:node];
  _dirtyAttachments.insert(node);
  _requestFrame();
}

- (void)safeArea:(peach_node)node changed:(void (^)(NSDictionary*))changed {
  PeachSafeAreaScope* scope = _safeAreas[@(node)];
  if (!scope) {
    scope = [[PeachSafeAreaScope alloc] initWithCore:_core node:node];
    if (!scope) return;
    _safeAreas[@(node)] = scope;
    if (_safeAreaConsumerNodes.insert(node).second) [self bumpSafeAreaConsumerRevision];
  }
  scope.changed = changed;
  [self attachNode:node];
  _dirtyAttachments.insert(node);
  UIView* view = _mounted[node].view;
  if ([view isKindOfClass:PeachSafeAreaView.class]) {
    PeachTableListDisableSafeAreaIsolationForView(view);
    PeachSafeAreaView* safeArea = static_cast<PeachSafeAreaView*>(view);
    safeArea.scope = scope;
    [safeArea invalidateSent];
    [scope setAttached:view.window != nil];
    [view setNeedsLayout];
  }
}

- (BOOL)gpu:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node scale:(double)scale {
  if (![_gpu attach:core surface:surface node:node scale:scale]) return NO;
  [self attachNode:node];
  _dirtyAttachments.insert(node);
  return YES;
}

- (JSObjectRef)gpuAPI:(JSGlobalContextRef)context post:(void (^)(void (^task)(void)))post {
  return [_gpu gpuAPI:context post:post];
}

- (BOOL)shader:(peach_core*)core surface:(peach_surface)surface node:(peach_node)node
         scale:(double)scale source:(NSString*)source backdrop:(BOOL)backdrop live:(BOOL)live
          content:(BOOL)content size:(double)size {
  if (![_gpu shader:core surface:surface node:node scale:scale source:source backdrop:backdrop live:live
             content:content size:size])
    return NO;
  [self attachNode:node];
  _dirtyAttachments.insert(node);
  _requestFrame();
  return YES;
}

- (void)prewarmShader:(NSString*)source backdrop:(BOOL)backdrop content:(BOOL)content size:(double)size {
  [_gpu prewarmShader:source backdrop:backdrop content:content size:size];
}

- (BOOL)hasPendingWork {
  for (id<PeachBoundContainerValues> container in _boundValueContainers)
    [container applyBoundValues:_core];
  if (!_dirtyAttachments.empty() || !_dirtyContextMenus.empty() || !_scrollCommands.empty() ||
      !_preparingListRows.empty() ||
      _pendingInsets.count ||
      _paragraphAccessibilityChanged || !_restoredInlineInk.empty() || !_dirtyCssForegrounds.empty() ||
      _safeAreaConsumerRevision != _checkedSafeAreaRevision || !CGRectIsNull(_backdropDirtyRect) ||
      _gpu.needsFrames || _gpu.hasPendingDraw)
    return YES;
  return NO;
}

- (BOOL)needsUpdateForCore:(peach_core*)core surface:(peach_surface)surface {
  if (_hasUnappliedPush || self.hasPendingWork || _virtualViews.count || _cssBackdrops.count ||
      (_gpu.hasBackdropShaders && _motions.count)) return YES;
  const peach_core_impl::SurfaceScope scope(core, surface);
  if (!scope || peach_core_impl::layersPending(core)) return YES;
#ifndef PEACH_NO_CSS_CASCADE
  if (_cssControlsConfigured || peach_css_generation(core) != _cssGeneration) return YES;
#endif
  return [self.gestures changedSinceGestureNodes:_gestureNodesRevision];
}

- (void)shaderUniforms:(peach_node)node bytes:(const void*)bytes size:(size_t)size {
  const double started = PeachWorkTrackingEnabled ? CACurrentMediaTime() : 0;
  const char* target = nullptr;
  const BOOL dirty = [_gpu shaderUniforms:node bytes:bytes size:size target:started ? &target : nullptr];
  if (dirty) {
    if (started && !_pendingShaderRequest) _pendingShaderRequest = node;
    _requestFrame();
  }
  if (started && dirty) {
    const double end = CACurrentMediaTime();
    PeachDiagnosticWork(PeachWorkKind::Shader, end, end - started, target ?: "shader uniform write", node, "uniforms");
  }
}
- (void)shaderAnimation:(peach_node)node active:(BOOL)active {
  [_gpu shaderAnimation:node active:active];
  _requestFrame();
}

- (BOOL)shaderEffect:(peach_node)node content:(peach_node)content prepare:(BOOL)prepare active:(BOOL)active
         activeValue:(uint64_t)activeValue automatic:(BOOL)automatic {
  if (![_gpu shaderEffect:node content:content prepare:prepare active:active activeValue:activeValue
                 automatic:automatic]) return NO;
  // the content keeps a view of its own for the effect to copy and hide
  [self attachNode:content];
  _dirtyAttachments.insert(content);
  _requestFrame();
  return YES;
}

- (BOOL)shaderBind:(peach_node)node offset:(uint32_t)offset value:(uint64_t)value components:(uint32_t)components {
  if (![_gpu shaderBind:node offset:offset value:value components:components]) return NO;
  _requestFrame();
  return YES;
}

- (void)unionBackdropDirtyRect:(CGRect)inWindow {
  if (CGRectIsNull(inWindow) || CGRectIsEmpty(inWindow)) return;
  _backdropDirtyRect = CGRectIsNull(_backdropDirtyRect) ? inWindow : CGRectUnion(_backdropDirtyRect, inWindow);
}

- (void)refreshGlassVisibilityForLayers:(std::span<CALayer* const>)layers {
  if (!_glassControls.count) return;
  NSMutableArray<OneNativeGlassView*>* views = nil;
  for (PeachSwiftUI* glass in _glassControls) {
    for (CALayer* changed : layers) {
      OneNativeGlassView* view = [glass glassViewAffectedByLayer:changed];
      if (!view) continue;
      if (!views) views = [NSMutableArray arrayWithCapacity:_glassControls.count];
      [views addObject:view];
      break;
    }
  }
  if (views)
    [PEACH_SWIFTUI_CLASS(OneNativeGlassView, @"PeachOneControls.OneNativeGlassView")
        refreshDirectGlassVisibilityForViews:views];
}

- (void)refreshGlassVisibilityForLayer:(CALayer*)changed {
  [self refreshGlassVisibilityForLayers:std::span(&changed, 1)];
}

- (void)markBackdropDirtyInView:(UIView*)view {
  if (!_updating && view.window) {
    for (PeachReservedRegions* regions in _reservedRegions)
      if ([regions isDescendantOfView:view]) [regions setNeedsLayout];
    [_gpu refreshShaderVisibilityInView:view];
  }
  if (_glassControls.count && !_updating && view.window) [self refreshGlassVisibilityForLayer:view.layer];
  if (!_gpu.hasBackdropShaders || !view || !view.window) return;
  const CGRect inWindow = [view.window convertRect:view.bounds fromView:view];
  if (_updating) {
    if ([_gpu layerMayAppearBehindBackdrop:view.layer order:nullptr]) [self unionBackdropDirtyRect:inWindow];
  } else {
    [_gpu invalidateBackdropShadersIntersectingRect:inWindow fromLayer:view.layer];
  }
}

- (void)markBackdropDirtyInLayer:(CALayer*)layer order:(PeachBackdropOrder*)order {
  if (!_gpu.hasBackdropShaders || !layer || CGRectIsInfinite(_backdropDirtyRect)) return;
  if (![_gpu layerMayAppearBehindBackdrop:layer order:order]) return;
  UIWindow* window = self.window;
  if (!window) return;
  CALayer* root = window.layer;
  __unsafe_unretained CALayer* probe = layer;
  while (probe && probe != root) probe = probe.superlayer;
  if (probe != root) return;
  [self unionBackdropDirtyRect:CGRectInset([root convertRect:layer.bounds fromLayer:layer], -2, -2)];
}

- (void)markBackdropDirtyForMotionsAndScrollCommands {
  if (!_gpu.hasBackdropShaders) return;
  for (const auto& pending : _scrollCommands) {
    const auto& entry = _mounted[pending.command.node];
    if (UIView* view = entry.cssScroll ?: entry.view) [self markBackdropDirtyInView:view];
    else if (entry.backing) [self markBackdropDirtyInLayer:entry.backing order:nullptr];
  }
  for (NSNumber* key in _motions) {
    const peach_node node = key.unsignedLongLongValue;
    if ([_gpu hasShaderForNode:node]) continue;
    CALayer* backing = _mounted[node].backing;
    if (!backing) continue;
    [self markBackdropDirtyInLayer:backing order:nullptr];
    if (CALayer* pres = backing.presentationLayer) [self markBackdropDirtyInLayer:pres order:nullptr];
  }
}

- (JSObjectRef)gpuCanvas:(JSGlobalContextRef)context core:(peach_core*)core surface:(peach_surface)surface
                   node:(peach_node)node scale:(double)scale post:(void (^)(void (^task)(void)))post
           requestFrame:(void (^)(void))requestFrame {
  JSObjectRef canvas = [_gpu canvas:context core:core surface:surface node:node scale:scale post:post
                      requestFrame:requestFrame];
  if (canvas) {
    [self attachNode:node];
    _dirtyAttachments.insert(node);
  }
  return canvas;
}

- (JSValueRef)worldRenderer:(JSContextRef)context node:(peach_node)node scale:(double)scale
    world:(peach_world*)world
    shader:(JSValueRef)shader schema:(JSValueRef)schema resources:(JSValueRef)resources
    exception:(JSValueRef*)exception invoke:(void (^)(JSObjectRef))invoke {
  JSValueRef player = [_gpu worldRenderer:context core:_core node:node scale:scale world:world shader:shader schema:schema
      resources:resources exception:exception invoke:invoke];
  if (player && JSValueIsObject(context, player)) {
    [self attachNode:node];
    _dirtyAttachments.insert(node);
  }
  return player;
}

- (BOOL)bindStyle:(uint32_t)field point:(double)number forNode:(peach_node)node {
  peach_value_data data{};
  data.number[0] = number;
  const std::pair key{node, field};
  auto slot = _boundStyles.find(key);
  if (slot == _boundStyles.end()) {
    peach_value value;
    if (peach_value_create(_core, &data, &value) != PEACH_OK) return NO;
    if (peach_value_bind_style(_core, node, field, PEACH_STYLE_POINT, value) != PEACH_OK) {
      peach_value_release(_core, value);
      return NO;
    }
    _boundStyles.emplace(key, value);
    return YES;
  }
  peach_value_data previous{};
  if (peach_value_get(_core, slot->second, &previous) != PEACH_OK || previous.number[0] == number) return NO;
  return peach_value_set(_core, slot->second, &data) == PEACH_OK;
}

// a container whose content uikit lays out (a split column, a sheet) places the content node in the
// core. outside a mount the placement mounts at once, inside uikit's layout pass, so the frame that
// first shows the content (a sheet's first slide frame) draws it laid out
- (void)placeNode:(peach_node)node frame:(CGRect)frame {
  const BOOL intrinsicHeight = isnan(frame.size.height);
  if (!_core || !isfinite(frame.origin.x) || !isfinite(frame.origin.y) || !isfinite(frame.size.width) ||
      (!intrinsicHeight && !isfinite(frame.size.height)) || frame.size.width < 0 || frame.size.height < 0) return;
  static const uint32_t fields[] = {peach_style_store::field("left"), peach_style_store::field("top"),
    peach_style_store::field("width"), peach_style_store::field("height")};
  const double values[] = {frame.origin.x, frame.origin.y, frame.size.width, frame.size.height};
  BOOL changed = NO;
  for (size_t i = 0; i < std::size(fields) - intrinsicHeight; ++i)
    changed = [self bindStyle:fields[i] point:values[i] forNode:node] || changed;
  if (!changed) return;
  _boundStyleChanged = YES;
  if (!_updating && !_configuringContainer &&
      [self update:_core surface:_surface reason:"content placement"] != PEACH_OK)
    [NSException raise:NSInternalInconsistencyException format:@"the core could not mount placed content"];
}

- (peach_node)enclosingTableForLayer:(uint32_t)layer row:(peach_node*)row {
  LayerModel model;
  while (_tree.model(layer, model) && model.parent > kFrameLayer && model.parent != kDetachedParent) {
    const auto parent = _mounted.layer(model.parent).handle;
    if (parent && [PeachFindNodeObject(_containers, parent) isKindOfClass:PeachTableList.class]) {
      if (row) *row = _mounted.layer(layer).handle;
      return parent;
    }
    layer = model.parent;
  }
  return PEACH_NODE_NONE;
}

- (void)setSwiftHeight:(CGFloat)height forNode:(peach_node)node {
  if (!_core || !isfinite(height) || height < 0) return;
  static const uint32_t height_field = peach_style_store::field("height");
  if (![self bindStyle:height_field point:height forNode:node]) return;
  _boundStyleChanged = YES;
  if (const auto table = [self enclosingTableForLayer:peach_layers_id(node) row:nullptr])
    _dirtyAttachments.insert(table);
}

- (void)releaseBoundStyles:(peach_node)node {
  auto slot = _boundStyles.lower_bound({node, 0});
  while (slot != _boundStyles.end() && slot->first.first == node) {
    peach_value_release(_core, slot->second);
    slot = _boundStyles.erase(slot);
  }
}

// a control out of sight takes the last of its changes as it comes near, so a change of a long form costs
// what shows of it
- (void)container:(peach_node)node surface:(peach_surface)surface
             kind:(NSString*)kind record:(NSData*)record emit:(PeachContainerEmit)emit {
  id<PeachContainer> container = PeachFindNodeObject(_containers, node);
  if ([container respondsToSelector:@selector(canWaitFor:record:)] && [self controlOutOfSight:node] &&
      [container canWaitFor:kind record:record]) {
    _controlChanges.insert_or_assign(node, ControlChange{kind, record, [emit copy]});
    return;
  }
  _controlChanges.erase(node);
  [self configureContainer:node surface:surface kind:kind record:record emit:emit];
}

// whether a control is farther outside a scroller's window than a quarter of that window
- (BOOL)controlOutOfSight:(peach_node)node {
  if (_accessibilityClientAttached) return NO;
  UIView* view = _mounted[node].view;
  // one that waits off the screen for its row
  if (!view && _framedAttachments.contains(node)) return YES;
  if (!view.window) return NO;
  CGRect extent = view.bounds;
  for (UIView* parent = view.superview; parent; view = parent, parent = parent.superview) {
    // what is turned or moving may show anywhere
    if (!CATransform3DIsIdentity(view.layer.transform) || view.layer.animationKeys.count) return NO;
    extent = [parent convertRect:extent fromView:view];
    if (![parent isKindOfClass:UIScrollView.class]) continue;
    // only the page's own scrollers say when they scroll
    if (![parent isKindOfClass:PeachScrollView.class]) return NO;
    PeachScrollView* scroll = static_cast<PeachScrollView*>(parent);
    if (!scroll.clipsToBounds || scroll.zoomScale != 1 || scroll.layer.animationKeys.count) return NO;
    const CGRect window = scroll.bounds;
    if (!CGRectIntersectsRect(extent, CGRectInset(window, -CGRectGetWidth(window) / 4, -CGRectGetHeight(window) / 4)))
      return YES;
  }
  return NO;
}

- (void)applyControlChange:(peach_node)node {
  auto change = _controlChanges.extract(node);
  if (change.empty()) return;
  const ControlChange& last = change.mapped();
  [self configureContainer:node surface:_surface kind:last.kind record:last.record emit:last.emit];
  // the record's colors are those of its commit, and the page's may have changed since
  _cssControlsConfigured = YES;
  _requestFrame();
}

- (void)applyControlChanges:(BOOL)all {
  if (_updating || _controlChanges.empty()) return;
  std::vector<peach_node> nodes;
  for (const auto& [node, change] : _controlChanges)
    if (all || change.due || ![self controlOutOfSight:node]) nodes.push_back(node);
  for (const peach_node node : nodes) [self applyControlChange:node];
}

- (void)configureContainer:(peach_node)node surface:(peach_surface)surface
                      kind:(NSString*)kind record:(NSData*)record emit:(PeachContainerEmit)emit {
  if ([kind isEqualToString:@"contextMenuInteraction"]) {
    auto interaction = peach_container::readContextMenu({static_cast<const uint8_t*>(record.bytes), record.length});
    if (!interaction || !interaction->triggerNode)
      [NSException raise:NSInvalidArgumentException format:@"invalid context menu interaction record"];
    NSNumber* trigger = @(*interaction->triggerNode);
    PeachContextMenu* menu = _contextMenuInteractions[trigger];
    if (!interaction->menu) {
      [menu detach];
      [_contextMenuInteractions removeObjectForKey:trigger];
      return;
    }
    if (!menu) _contextMenuInteractions[trigger] = menu = [PeachContextMenu new];
    [menu configureMenu:*interaction emit:emit];
    const peach_node triggerNode = trigger.unsignedLongLongValue;
    // a list that hides and shows again sends every row's menu again; a trigger that kept its
    // view only needs the menu back on it, and mounting it again would redraw the whole row.
    if (_attachments.contains(triggerNode) && [self viewForNode:triggerNode]) {
      _dirtyContextMenus.push_back(triggerNode);
      return;
    }
    [self attachNode:triggerNode];
    _dirtyAttachments.insert(triggerNode);
    return;
  }
  if ([kind isEqualToString:@"zoomSourceInteraction"]) {
    const auto spec = peach_container::readZoomMarker({static_cast<const uint8_t*>(record.bytes), record.length});
    if (!spec || !spec->target)
      [NSException raise:NSInvalidArgumentException format:@"invalid zoom source interaction record"];
    const peach_node target = static_cast<peach_node>(*spec->target);
    NSNumber* key = @(target);
    PeachZoomMarker* marker = _zoomInteractions[key];
    if (spec->identifier.empty()) {
      [marker setContent:nil];
      [_zoomInteractions removeObjectForKey:key];
      return;
    }
    if (!marker) _zoomInteractions[key] = marker = [[PEACH_SWIFTUI_CLASS(PeachZoomMarker, @"PeachOneControls.PeachZoomMarker") alloc] initWithDetectsAlignment:NO];
    [marker configureWithIdentifier:PeachRecordString(spec->identifier) alignment:nil
      animateAspectRatioChange:spec->animateAspectRatioChange];
    [self attachNode:target];
    _dirtyAttachments.insert(target);
    return;
  }
  if ([kind isEqualToString:@"tooltip"]) {
    NSNumber* key = @(node);
    const auto read = peach_container::readTooltip({static_cast<const uint8_t*>(record.bytes), record.length});
    if (!read) [NSException raise:NSInvalidArgumentException format:@"invalid tooltip record"];
    NSString* text = PeachRecordString(*read);
    UIToolTipInteraction* tooltip = _tooltips[key];
    if (text.length) {
      if (!tooltip) _tooltips[key] = tooltip = [[UIToolTipInteraction alloc] initWithDefaultToolTip:text];
      else tooltip.defaultToolTip = text;
      [self attachNode:node];
      _dirtyAttachments.insert(node);
    } else if (tooltip) {
      [tooltip.view removeInteraction:tooltip];
      [_tooltips removeObjectForKey:key];
    }
    return;
  }
  if ([kind isEqualToString:@"reservedRegions"]) {
    PeachReservedRegions* regions = static_cast<PeachReservedRegions*>(_nativeViews[@(node)]);
    if (!regions) {
      regions = [PeachReservedRegions new];
      [self nativeView:node view:regions];
      if (!_reservedRegions) _reservedRegions = NSHashTable.weakObjectsHashTable;
      [_reservedRegions addObject:regions];
    }
    regions.emit = emit;
    return;
  }
  Class effect = [kind isEqualToString:@"mask"] ? PeachMask.class
    : [kind isEqualToString:@"blur"] ? PeachBlur.class
    : [kind isEqualToString:@"edgeFade"] ? PeachEdgeFade.class : nil;
  const BOOL domText = [kind isEqualToString:@"domText"];
  id<PeachContainer> container = PeachFindNodeObject(_containers, node);
  // an input keeps its element when its type changes, and each host reads only its own record
  Class host = domText ? PeachTextarea.class
    : [kind isEqualToString:@"swiftUI"] ? PEACH_SWIFTUI_CLASS(PeachSwiftUI, @"PeachSwiftUI") : nil;
  if (container && (host ? ![(id)container isKindOfClass:host] : [(id)container isKindOfClass:PeachTextarea.class])) {
    [self dropContainer:node];
    container = nil;
  }
  if (!container && effect) _containers[node] = container = [effect new];
  const BOOL existed = container != nil;
  if (!container && [kind isEqualToString:@"popover"]) {
    __weak PeachMount* weakSelf = self;
    _containers[node] = container = [[PeachPopover alloc] initWithDismissRequest:^BOOL(NSInteger revision) {
      BOOL (^request)(peach_node, NSInteger) = weakSelf.onPopoverDismissRequest;
      return request && request(node, revision);
    }];
  }
  if (!container && ([kind isEqualToString:@"zoomSource"] || [kind isEqualToString:@"zoomAlignment"]))
    _containers[node] = container = [[PeachZoomContainer alloc] initWithAlignment:[kind isEqualToString:@"zoomAlignment"]];
  if (!container && [kind isEqualToString:@"scrollScope"]) _containers[node] = container = [PeachScrollScope new];
  if (!container && [kind isEqualToString:@"refreshControl"]) _containers[node] = container = [PeachRefreshControl new];
  if (!container && [kind isEqualToString:@"tableList"])
    _containers[node] = container = [[PeachTableList alloc] initWithCore:_core surface:surface
      node:node mount:self requestFrame:_requestFrame];
  std::optional<peach_container::TextControl> textControl;
  if (domText) {
    textControl = peach_container::readTextControl({static_cast<const uint8_t*>(record.bytes), record.length});
    if (!textControl) [NSException raise:NSInvalidArgumentException format:@"invalid text control record"];
  }
  if (!container && domText) {
#if PEACH_PLAIN_IOS
    PeachWarmKeyboardInputService(self.rootView);
#endif
    __weak PeachMount* weakSelf = self;
    _containers[node] = container = [[PeachTextarea alloc] initWithKeyboard:_keyboard core:_core
      surface:surface node:node multiline:textControl->kind == "textarea" requestMount:^{
        PeachMount* owner = weakSelf;
        if (!owner) return;
        owner->_dirtyAttachments.insert(node);
        owner->_requestFrame();
      } catchUp:^{ [weakSelf applyControlChange:node]; }];
  }
#if !PEACH_PLAIN_IOS
  if (!container && [kind isEqualToString:@"inputAccessory"])
    _containers[node] = container = [[PeachInputAccessory alloc] initWithInputs:_inputs];
#endif
  if (!container && ([kind isEqualToString:@"toolbarItem"] || [kind isEqualToString:@"menuAction"]))
    _containers[node] = container = [[PeachToolbarEntry alloc] initWithKind:kind];
#if PEACH_ONE_KEYBOARD
  if (!container && ([kind hasPrefix:@"keyboard"] || [kind isEqualToString:@"overKeyboard"]))
    _containers[node] = container = [[PeachKeyboardViews alloc] initWithKind:kind];
#endif
#if ONE_GROUP_VIDEO
  if (!container && [kind isEqualToString:@"video"])
    _containers[node] = container = [[PeachVideo alloc] initWithCore:_core node:node];
#endif
  if (!container && [kind isEqualToString:@"swiftUI"])
    _containers[node] = container = [PEACH_SWIFTUI_CLASS(PeachSwiftUI, @"PeachSwiftUI") new];
  if (!container) {
    NSDictionary<NSString*, Class>* kinds = @{@"stack": PeachNavigation.class, @"tabs": PeachTabs.class,
      @"splitView": PeachSplitView.class, @"menu": PeachMenu.class, @"contextMenu": PeachContextMenu.class,
      @"swipeActions": PeachSwipeActions.class,
      @"sheet": PeachSheet.class, @"toolbar": PeachToolbar.class,
#if ONE_GROUP_VIDEO
      @"pictureInPicture": PeachPictureInPicture.class,
#endif
#if ONE_GROUP_MEDIA
      @"camera": PeachCamera.class,
#endif
#if ONE_GROUP_WEB
      @"iframe": PeachIFrame.class,
#endif
      @"pager": PeachPager.class};
    NSAssert(kinds[kind], @"container kind %@ has no UIKit host", kind);
    container = [kinds[kind] new];
    _containers[node] = container;
  }
  // a native host places a container's children in its own geometry, so clips
  // above the container never cull them (a sheet presents its content elsewhere)
  if (!existed)
    peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::placement, true);
  PeachContainerEmit containerEmit = emit;
  if ([container isKindOfClass:PeachNavigation.class] ||
      [container isKindOfClass:PeachTabs.class] ||
      [container isKindOfClass:PeachSplitView.class]) {
    __weak PeachMount* weakSelf = self;
    containerEmit = ^(NSString* event, NSDictionary* payload) {
      if ([event isEqualToString:@"transitionStart"] || [event isEqualToString:@"transitionEnd"] ||
          [event isEqualToString:@"willAppear"] || [event isEqualToString:@"didAppear"] ||
          [event isEqualToString:@"onWillAppear"] || [event isEqualToString:@"onDidAppear"]) {
        // route transitions move views onto window.bounds without firing child layoutSubviews.
        dispatch_async(dispatch_get_main_queue(), ^{
          if (PeachMount* owner = weakSelf) [owner->_gpu refreshShaderVisibilityInView:nil];
        });
      }
      emit(event, payload);
    };
  } else if ([container isKindOfClass:PeachPager.class]) {
    __weak PeachMount* weakSelf = self;
    __weak UIView* pager = static_cast<PeachPager*>(container).view;
    containerEmit = ^(NSString* event, NSDictionary* payload) {
      PeachMount* owner = weakSelf;
      if (owner && !owner->_updating && pager.window && [event isEqualToString:@"onPageScroll"])
        [owner refreshGlassVisibilityForLayer:pager.layer];
      emit(event, payload);
    };
  }
  {
    struct Configuring {
      BOOL& flag;
      const BOOL previous = std::exchange(flag, YES);
      ~Configuring() { flag = previous; }
    } configuring{_configuringContainer};
    if (textControl) [static_cast<PeachTextarea*>(container) configureControl:*textControl emit:containerEmit];
    else [container configureRecord:record emit:containerEmit];
  }
  if ([container conformsToProtocol:@protocol(PeachBoundContainerValues)]) {
    id<PeachBoundContainerValues> values = (id)container;
    if (values.hasBoundValues) {
      if (!_boundValueContainers) _boundValueContainers = NSHashTable.weakObjectsHashTable;
      [_boundValueContainers addObject:values];
      [values applyBoundValues:_core];
    } else {
      [_boundValueContainers removeObject:values];
    }
  }
  if (!existed && !PeachContainerIsSafeAreaFree(container) && _safeAreaConsumerNodes.insert(node).second)
    [self bumpSafeAreaConsumerRevision];
  BOOL cssMembershipChanged = !existed;
  if (textControl && textControl->cssTextStyle) {
    if (!_cssTextControls) _cssTextControls = [NSMutableSet set];
    if (![_cssTextControls containsObject:@(node)]) {
      [_cssTextControls addObject:@(node)];
      cssMembershipChanged = YES;
    }
  } else if ([_cssTextControls containsObject:@(node)]) {
    [_cssTextControls removeObject:@(node)];
    cssMembershipChanged = YES;
  }
  if ([container conformsToProtocol:@protocol(PeachPlacesContent)]) {
    id<PeachPlacesContent> placing = (id)container;
    if (!placing.placeContent) {
      __weak PeachMount* weakSelf = self;
      placing.placeContent = ^(peach_node content, CGRect frame) { [weakSelf placeNode:content frame:frame]; };
    }
  }
  if ([kind isEqual:@"swiftUI"]) {
    auto* swift = static_cast<PeachSwiftUI*>(container);
    if ([swift.type isEqual:@"OneNativeContent"] && !swift.slotContentLayout) {
      __weak PeachMount* weakSelf = self;
      swift.slotContentLayout = ^(peach_node content, CGRect frame) { [weakSelf placeNode:content frame:frame]; };
    }
    if ([swift.type isEqual:@"OneNativeGlass"]) {
      if (!_glassControls) _glassControls = [NSHashTable weakObjectsHashTable];
      [_glassControls addObject:swift];
    } else [_glassControls removeObject:swift];
    if (swift.measuresHeight && swift.intrinsicHeight) {
      if (!swift.heightChanged) {
        __weak PeachMount* weakSelf = self;
        swift.heightChanged = ^(CGFloat height) { [weakSelf setSwiftHeight:height forNode:node]; };
      }
    } else if (swift.heightChanged) {
      swift.heightChanged = nil;
      [self releaseBoundStyles:node];
    }
#ifndef PEACH_NO_CSS_CASCADE
    if (!swift.sliderMoved && [swift.type isEqualToString:@"OneNativeSystemSlider"]) {
      __weak PeachMount* weakSelf = self;
      swift.sliderMoved = ^(double position) { return [weakSelf moveSlider:node to:position]; };
    }
#endif
  }
  const BOOL usesCSS = [container respondsToSelector:@selector(usesCSSColors)] && container.usesCSSColors;
  if (usesCSS) {
    if (!_cssColoredControls) _cssColoredControls = [NSMutableSet set];
    [_cssColoredControls addObject:@(node)];
    cssMembershipChanged = YES;
  } else if ([_cssColoredControls containsObject:@(node)]) {
    [_cssColoredControls removeObject:@(node)];
    cssMembershipChanged = YES;
  }
  if (cssMembershipChanged) _cssControlsConfigured = YES;
  const BOOL measuredChanged =
      [container respondsToSelector:@selector(measurementChanged)] && container.measurementChanged;
  if (measuredChanged) peach_leaf_invalidate(_core, node);
  if ([container isKindOfClass:PeachNavigation.class] &&
      static_cast<PeachNavigation*>(container).hasUnappliedPush)
    _hasUnappliedPush = YES;
  if ([container respondsToSelector:@selector(staysInFrame)] && container.staysInFrame)
    [self attachFramedNode:node part:textControl ? peach_core_impl::LayerPlatformFact::field
                                                 : peach_core_impl::LayerPlatformFact::control];
  else [self attachNode:node];
  // one that waits off the screen is mounted with its row
  if (!existed || !textControl || measuredChanged || (!_mounted[node].view && !_framedAttachments.contains(node)))
    _dirtyAttachments.insert(node);
}

- (void)dropContainer:(peach_node)node {
  [PeachFindNodeObject(_containers, node) detach];
  _containers.erase(node);
  _controlChanges.erase(node);
  NSNumber* key = @(node);
  [_cssColoredControls removeObject:key];
  [_cssTextControls removeObject:key];
  // without its control the node is no stop for tab, and still leaves with its row
  using Fact = peach_core_impl::LayerPlatformFact;
  for (const Fact each : {Fact::placement, Fact::field, Fact::control})
    peach_core_impl::layersSetPlatformFact(_core, node, each, false);
}

- (void)clearControl:(peach_node)node {
  id<PeachContainer> container = PeachFindNodeObject(_containers, node);
  if ([(id)container isKindOfClass:PeachTextarea.class] || [(id)container isKindOfClass:PeachSwiftUIClassIfLoaded()])
    [self dropContainer:node];
}

- (void)systemButton:(peach_node)node {
  // an input keeps its element when its type changes
  [self clearControl:node];
  if (_systemButtons.try_emplace(node).second) _cssControlsConfigured = YES;
}

// a button is a native control only while the system draws it
- (void)updateSystemButtons {
  for (auto it = _systemButtons.begin(); it != _systemButtons.end();) {
    auto& [node, button] = *it;
    if (peach_core_impl::slotOf(_core, node) < 0) {
      it = _systemButtons.erase(it);
      continue;
    }
    ++it;
    const BOOL drawn = button.state != 0;
    button.state = peach_node_system_button(_core, node);
    if (!button.state) {
      // one the page draws from now on is no stop for tab
      if (drawn && !_containers.contains(node))
        peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::control, false);
      [button.view removeFromSuperview];
      button.view = nil;
      continue;
    }
    if (button.view) {
      [button.view showState:button.state];
      continue;
    }
    // uikit's is made as the element is mounted
    [self attachFramedNode:node part:peach_core_impl::LayerPlatformFact::control];
    if (_mounted[node].backing) _dirtyAttachments.insert(node);
  }
}

- (void)containerCommand:(peach_node)node name:(NSString*)name payload:(NSDictionary*)payload {
  [self applyControlChange:node];
  id<PeachContainer> container = PeachFindNodeObject(_containers, node);
  if (![container respondsToSelector:@selector(command:payload:)])
    [NSException raise:NSInvalidArgumentException format:@"no native container for command %@", name];
  [container command:name payload:payload];
}

- (void)swiftView:(peach_node)node package:(NSString*)package view:(NSString*)view
            hash:(NSString*)hash props:(NSString*)props fill:(BOOL)fill
         changed:(void (^)(NSString*, NSString*))changed {
  OneSwiftHostView* host = _swiftViews[@(node)];
  if (!host) {
    host = [PEACH_SWIFTUI_CLASS(OneSwiftHostView, @"PeachOneControls.OneSwiftHostView") new];
    _swiftViews[@(node)] = host;
    if (_safeAreaConsumerNodes.insert(node).second) [self bumpSafeAreaConsumerRevision];
  }
  host.onEvent = changed;
  [host configureWithPackageName:package view:view contractHash:hash props:props fill:fill];
  if (!fill) {
    _measurers[@(node)] = [[PEACH_SWIFTUI_CLASS(PeachLeafMeasure, @"PeachOneControls.PeachLeafMeasure") alloc] initWithView:host];
    peach_leaf_invalidate(_core, node);
  }
  [self attachNode:node];
  _dirtyAttachments.insert(node);
}

- (void)toggle:(peach_node)node label:(NSString*)label value:(BOOL)value acknowledged:(NSInteger)acknowledged
      revision:(NSInteger)revision hidesLabel:(BOOL)hidesLabel disabled:(BOOL)disabled hint:(NSString*)hint
      changed:(void (^)(BOOL, NSInteger, NSInteger))changed {
  OneNativeSwitchView* control = _controls[@(node)];
  if (!control) {
    control = [[PEACH_SWIFTUI_CLASS(OneNativeSwitchView, @"PeachOneControls.OneNativeSwitchView") alloc] initWithFrame:CGRectZero];
    control.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _controls[@(node)] = control;
  }
  control.onChange = changed;
  [control configure:value acknowledgedEvent:acknowledged revision:revision label:label
       hidesLabel:hidesLabel disabled:disabled hint:hint tint:nil];
  _measurers[@(node)] = [[PEACH_SWIFTUI_CLASS(PeachLeafMeasure, @"PeachOneControls.PeachLeafMeasure") alloc] initWithView:control];
  peach_leaf_invalidate(_core, node);
  [self attachFramedNode:node part:peach_core_impl::LayerPlatformFact::control];
  _dirtyAttachments.insert(node);
}

static bool hasCssForegroundImage(const std::vector<double>& items) {
  for (size_t at = 0; at < items.size(); at += 2 + size_t(items[at + 1]))
    if (items[at] == kPaintFilterImageItem) return true;
  return false;
}

- (BOOL)canDrawCssChildren:(const std::vector<uint32_t>&)children skipping:(uint32_t)paintLayer
                    blend:(BOOL)blend captures:(int*)captures {
  BOOL ready = YES;
  for (uint32_t child : children) {
    if (child == paintLayer) continue;
    peach_mount_node metadata;
    LayerModel childModel;
    if (peach_layers_node(_core, child, &metadata) != PEACH_OK ||
        (metadata.kind != PEACH_NODE_BOX && metadata.kind != PEACH_NODE_TEXT &&
         metadata.kind != PEACH_NODE_IMAGE) ||
        !_tree.model(child, childModel) ||
        (!blend && !childModel.scroll->empty() &&
         (uint32_t((*childModel.scroll)[kScrollFlags]) & kScrollEnabled)))
      return NO;
    if (metadata.kind == PEACH_NODE_TEXT && !peach_layout::inBlockFlow(int((child - 2) / 2))) return NO;
    if ([self drawsNatively:metadata.node] || _portalNames.contains(metadata.node) ||
        PeachHasDictNode(_motions, metadata.node) || _cssTransitionNamed.contains(metadata.node)) return NO;
    if (metadata.kind == PEACH_NODE_IMAGE && ![_images prepareCssPaintImage:metadata.node]) {
      _cssPaintImagesPending = YES;
      ready = NO;
    }
    if (captures && *captures < 2) {
      const LayerModel* painted = &childModel;
      LayerModel paint;
      if (childModel.kind == kGroupLayer && _tree.model(child + 1, paint)) painted = &paint;
      if (hasCssForegroundImage(*painted->paint)) ++*captures;
    }
    if (![self canDrawCssChildren:*childModel.children skipping:child + 1 blend:blend captures:captures]) {
      if (!blend) return NO;
      ready = NO;
    }
  }
  return ready;
}

- (BOOL)canCaptureCssForeground:(const peach_mount_node&)node model:(const LayerModel&)model
                           layer:(uint32_t)layer hasChildren:(BOOL)hasChildren {
  const bool scroll = node.kind == PEACH_NODE_BOX && !model.scroll->empty() &&
      (uint32_t((*model.scroll)[kScrollFlags]) & kScrollEnabled);
  if (scroll || _containers.contains(node.parent) || [self drawsNatively:node.node]) return NO;
  if (node.kind == PEACH_NODE_IMAGE && ![_images prepareCssPaintImage:node.node]) {
    _cssPaintImagesPending = YES;
    return NO;
  }
  return !hasChildren || [self canDrawCssChildren:*model.children skipping:layer + 1 blend:NO captures:nullptr];
}

// a safe-area scope keeps its view only to measure insets; like a box, it draws just its children.
- (BOOL)drawsNatively:(peach_node)node {
  return _attachments.contains(node) && !PeachHasDictNode(_safeAreas, node);
}

- (BOOL)applyPlacement:(uint32_t)layer scale:(double)scale fillChanged:(BOOL)fillChanged
          coveredFilter:(BOOL)coveredFilter {
  const auto& entry = _mounted.layer(layer);
  LayerModel model;
  if (!entry.handle || !_tree.model(layer, model) || !model.scroll->empty()) return NO;
  LayerModel paint;
  if (model.kind == kGroupLayer) {
    if (!_tree.model(layer + 1, paint)) return NO;
    model.paint = paint.paint;
  } else if (model.kind != kBackingLayer) {
    return NO;
  }
  if (_attachments.contains(entry.handle) || _containers.contains(entry.handle) ||
      PeachHasDictNode(_safeAreas, entry.handle) || _portalNames.contains(entry.handle) ||
      PeachHasDictNode(_motions, entry.handle) || PeachFindNodeObject(_placementOwners, entry.handle).count ||
      PeachHasDictNode(_cssBackdrops, entry.handle) || entry.cssScroll || entry.cssClip || entry.cssClipLayer) return NO;
  const int slot = int((layer - 2) / 2);
  const auto kind = _core->table->slot(slot).kind;
  if (kind != PEACH_NODE_BOX && kind != PEACH_NODE_IMAGE) return NO;
  const auto placement = peach_paint::projectedPlacement(slot);
  const bool hadClip = !CGRectIsNull(entry.projectedClip);
  if (placement.clips != hadClip ||
      (hadClip && (!PeachFiniteProjectedClip(placement) ||
          !CGRectEqualToRect(PeachProjectedClipRect(placement), entry.projectedClip)))) return NO;
  CALayer* backing = entry.backing;
  if (!backing) return NO;
  if (!coveredFilter && hasCssForegroundImage(*model.paint)) {
    const CGSize size = CGSizeMake(model.fields[kWidth] / scale, model.fields[kHeight] / scale);
    if (!PeachHasCurrentCssForeground(backing, _core, slot, scale, size)) return NO;
  }
  if (fillChanged && (kind != PEACH_NODE_BOX || !PeachUpdateLayerFill(backing, *model.paint, scale))) return NO;
  const auto transform = PeachAnchoredTransform(PeachLayerTransform(model.fields, scale),
      CGPointMake(backing.anchorPoint.x * backing.bounds.size.width, backing.anchorPoint.y * backing.bounds.size.height));
  if (kind == PEACH_NODE_IMAGE && !CATransform3DIsAffine(transform) && _layerBackedImages.contains(entry.handle)) return NO;
  const bool geometryChanged = !entry.view && !CATransform3DEqualToTransform(backing.transform, transform);
  PeachSetLayerTransform(backing, transform, [entry.view isKindOfClass:PeachDepthRootView.class]);
  const float opacity = model.fields[kOpacity];
  const bool opacityChanged = backing.opacity != opacity;
  if (opacityChanged) PeachSetMountedOpacity(entry.view, backing, opacity);
  if (!entry.view && (fillChanged || geometryChanged || opacityChanged)) {
    PeachRefreshGroupOpacity(backing);
    PeachRefreshGroupOpacity(backing.superlayer);
  }
  return YES;
}

- (uint32_t)inlineInkOwner:(uint32_t)id {
  return id / 2 < _inlineInkOwners.size() ? _inlineInkOwners[id / 2] : 0;
}

- (void)releaseInlineInk:(uint32_t)root {
  const auto found = _inlineInkGroups.find(root);
  if (found == _inlineInkGroups.end()) return;
  auto& group = found->second;
  [group.tint removeFromSuperlayer];
  for (const auto member : group.members) _inlineInkOwners[member / 2] = 0;
  const auto& [r, g, b, a] = group.color;
  UIColor* color = [UIColor colorWithRed:r green:g blue:b alpha:a];
  for (const auto& label : group.labels) {
    PeachParagraphView* paragraph = _mounted[label.node].paragraph;
    [paragraph setInlineInkColor:color];
    [paragraph suppressInlineInk:NO];
    _restoredInlineInk.push_back(label.layer);
  }
  _inlineInkGroups.erase(found);
}

static bool inlineInkTranslation(const LayerModel& model, CATransform3D mounted, CGFloat scale) {
  const auto next = PeachLayerTransform(model.fields, scale);
  const auto dx = (next.m41 - mounted.m41) * scale, dy = (next.m42 - mounted.m42) * scale;
  auto linear = next;
  linear.m41 = linear.m42 = 0;
  return model.fields[kOpacity] == 1 && CATransform3DIsIdentity(linear) &&
      std::abs(dx - std::round(dx)) < 1e-6 && std::abs(dy - std::round(dy)) < 1e-6;
}

- (BOOL)collectInlineInk:(uint32_t)id root:(CALayer*)root parent:(CALayer*)parent scale:(CGFloat)scale
                   group:(PeachInlineInkGroup&)group masks:(std::vector<PeachInlineInkMask>&)masks {
  using Update = PeachLayerUpdate;
  const auto& entry = _mounted.layer(id);
  LayerModel model;
  if (!entry.handle || !_tree.model(id, model) || model.kind != kBackingLayer ||
      !model.scroll->empty() || model.fields[kOpacity] != 1) return NO;
  const auto change = id / 2 < _layerChanges.size() ? _layerChanges[id / 2] : Update::Unchanged;
  if (change != Update::Unchanged && change != Update::InlineText &&
      (parent || change != Update::Placement)) return NO;
  if (entry.elided) {
    group.members.push_back(id);
    if (entry.promotesChildren) for (const auto child : *model.children) {
      if (![self collectInlineInk:child root:root parent:parent scale:scale group:group masks:masks]) return NO;
    }
    return YES;
  }
  CALayer* layer = entry.backing;
  if (!layer || layer.hidden || _attachments.contains(entry.handle) ||
      PeachHasDictNode(_motions, entry.handle) || _portalNames.contains(entry.handle) ||
      PeachHasDictNode(_cssBackdrops, entry.handle) ||
      (parent && (layer.superlayer != parent || layer.mask || layer.masksToBounds ||
                  !CATransform3DIsIdentity(layer.transform)))) return NO;
  group.members.push_back(id);
  if (model.paint->empty()) {
    if (_core->table->slot((id - 2) / 2).kind != PEACH_NODE_BOX) return NO;
    for (const auto child : *model.children)
      if (![self collectInlineInk:child root:root parent:layer scale:scale group:group masks:masks]) return NO;
    return YES;
  }
  if (model.paint->size() != 4 || (*model.paint)[0] != kPaintTextItem ||
      (*model.paint)[3] >= 0 || !model.children->empty()) return NO;
  PeachParagraphView* text = entry.paragraph;
  uint64_t revision = 0;
  CALayer* mask = [text inlineInkMask:&revision];
  if (!mask || mask.contentsScale != scale) return NO;
  const auto* rgba = peach_core_impl::painterInlineTint(_core, entry.handle, revision);
  if (!rgba || rgba[3] != 1 || (!group.labels.empty() && !std::equal(rgba, rgba + 4, group.color.begin())))
    return NO;
  std::copy_n(rgba, 4, group.color.begin());
  group.labels.push_back({id, entry.handle, revision});
  masks.push_back({mask, [root convertRect:mask.frame fromLayer:text.layer]});
  return YES;
}

- (void)groupInlineInk:(uint32_t)id scale:(CGFloat)scale {
  LayerModel model;
  const auto& entry = _mounted.layer(id);
  if (!entry.handle || !_core->cold[(id - 2) / 2].hasTransform || !_tree.model(id, model)) return;
  CALayer* backing = entry.backing;
  if (!backing || !inlineInkTranslation(model, backing.transform, scale)) return;
  PeachInlineInkGroup group;
  std::vector<PeachInlineInkMask> masks;
  if (![self collectInlineInk:id root:backing parent:nil scale:scale group:group masks:masks] ||
      masks.size() < 4) return;
  CGRect bounds = CGRectNull;
  for (const auto& ink : masks) bounds = CGRectUnion(bounds, ink.rect);
  const double x = std::floor(CGRectGetMinX(bounds) * scale) / scale;
  const double y = std::floor(CGRectGetMinY(bounds) * scale) / scale;
  bounds = CGRectMake(x, y, std::ceil(CGRectGetMaxX(bounds) * scale) / scale - x,
                           std::ceil(CGRectGetMaxY(bounds) * scale) / scale - y);
  if (CGRectIsEmpty(bounds) || bounds.size.width * bounds.size.height * scale * scale > 4000000) return;

  auto* tint = group.tint = [CALayer layer];
  tint.frame = bounds;
  const auto& [r, g, b, a] = group.color;
  UIColor* color = [UIColor colorWithRed:r green:g blue:b alpha:a];
  tint.backgroundColor = color.CGColor;
  CALayer* mask = [CALayer layer];
  mask.bounds = bounds;
  mask.anchorPoint = CGPointZero;
  for (const auto& ink : masks) {
    CALayer* copy = [CALayer layer];
    copy.frame = ink.rect;
    copy.contentsScale = scale;
    copy.contents = ink.layer.contents;
    [mask addSublayer:copy];
  }
  tint.mask = mask;
  [backing addSublayer:tint];
  for (const auto& label : group.labels) {
    PeachParagraphView* paragraph = _mounted[label.node].paragraph;
    [paragraph setInlineInkColor:color];
    [paragraph suppressInlineInk:YES];
  }
  const size_t largest = *std::ranges::max_element(group.members) / 2;
  if (largest >= _inlineInkOwners.size()) _inlineInkOwners.resize(largest + 1);
  for (const auto member : group.members) _inlineInkOwners[member / 2] = id;
  _inlineInkGroups.emplace(id, std::move(group));
}

- (BOOL)recolorInlineInk:(PeachInlineInkGroup&)group {
  const float* color = nullptr;
  for (const auto& label : group.labels) {
    const auto* rgba = peach_core_impl::painterInlineTint(_core, label.node, label.revision);
    if (!rgba || rgba[3] != 1 || (color && !std::equal(color, color + 4, rgba))) return NO;
    color = rgba;
  }
  if (!std::equal(color, color + 4, group.color.begin())) {
    std::copy_n(color, 4, group.color.begin());
    group.tint.backgroundColor = [UIColor colorWithRed:color[0] green:color[1]
                                                blue:color[2] alpha:color[3]].CGColor;
  }
  return YES;
}

- (BOOL)applyInlineTextPaint:(uint32_t)layer scale:(CGFloat)scale {
  const auto& entry = _mounted.layer(layer);
  LayerModel model;
  if (!entry.handle || !_tree.model(layer, model) || model.kind != kBackingLayer ||
      !model.children->empty() || !model.scroll->empty()) return NO;
  peach_mount_node node;
  if (peach_layers_node(_core, layer, &node) != PEACH_OK ||
      node.node != entry.handle || node.kind != PEACH_NODE_TEXT) return NO;
  const int slot = int((layer - 2) / 2);
  if (!_core->cold[slot].accessibility().empty() || peach_paint::projectedPlacement(slot).clips) return NO;
  if ([_inputs holds:node.node] || _attachments.contains(node.node) ||
      _containers.contains(node.node) || PeachHasDictNode(_safeAreas, node.node) ||
      _portalNames.contains(node.node) || PeachFindNodeObject(_placementOwners, node.node).count ||
      PeachHasDictNode(_motions, node.node) || !CGRectIsNull(entry.projectedClip)) return NO;
  if (entry.flat && [entry.backing isKindOfClass:PeachPassiveParagraphLayer.class])
    return [static_cast<PeachPassiveParagraphLayer*>(entry.backing) retintInlineInk:node.node core:_core scale:scale];
  PeachParagraphView* paragraph = entry.paragraph;
  if (!paragraph) return NO;
  const peach_text_record* record = nullptr;
  const auto status = peach_text_record_read(_core, node.node, &record);
  if (paragraph.selectable != (status == PEACH_OK && peach_text_selectable(_core, node.node) == 1)) return NO;
  return [paragraph showInlineText:&node core:_core decorated:NO text:_text];
}

- (void)collectCssCirclesAtScale:(double)scale {
  auto& batch = _cssShapes;
  batch.circles.clear();
  batch.roundedFills.clear();
  _cssBatchCandidates.clear();
  const auto& roots = _tree.roots();
  constexpr size_t minimum = 512;
  if (roots.size() < minimum) return;
  batch.pixels = SkIRect::MakeWH(std::lround(_core->active->device.width * scale),
                                std::lround(_core->active->device.height * scale));
  const auto viewport = SkRect::Make(batch.pixels);
  for (auto id = roots.rbegin(); id != roots.rend(); ++id) {
    const uint32_t layer = *id;
    if (layer == kFrameLayer) continue;
    LayerModel model;
    if (layer <= kFrameLayer || (layer & 1) || !_tree.model(layer, model) ||
        model.kind != kBackingLayer || !model.children->empty() || !model.scroll->empty()) break;
    const auto* fields = model.fields;
    const auto& paint = *model.paint;
    const double diameter = fields[kWidth];
    if (diameter <= 0 || diameter != fields[kHeight] || fields[kContinuous] || fields[kTexture] ||
        paint.size() != 16 || paint[0] != double(kPaintCornerRadiiItem) || paint[1] != 8 ||
        paint[10] != double(kPaintFillItem) || paint[11] != 4 ||
        !std::all_of(paint.begin() + 2, paint.begin() + 10, [diameter](double r) { return r * 2 == diameter; }) ||
        !std::all_of(paint.begin() + 12, paint.end(), [](double c) { return c >= 0 && c <= 1; })) break;
    const int slot = int((layer - 2) / 2);
    if (_cssTransitionNamed.contains(_core->table->handle(slot))) break;
    const auto previous = layer / 2 < _cssBatchMembership.size() && _cssBatchMembership[layer / 2];
    if (!previous || (_layerChanges[layer / 2] != PeachLayerUpdate::Placement &&
                      _layerChanges[layer / 2] != PeachLayerUpdate::Unchanged)) {
      if (!peach_core_impl::live(_core, slot) || _core->table->slot(slot).kind != PEACH_NODE_BOX ||
          !peach_layout::usesCssLayout(slot) || peach_paint::cssPaintEffects(slot)) break;
      const auto node = _core->table->handle(slot);
      if (!_core->cold[slot].accessibility().empty() || _mounted[node].view || _containers.contains(node) ||
          PeachHasDictNode(_safeAreas, node) || PeachHasDictNode(_motions, node) ||
          _portalNames.contains(node) || _gestureNodeSet.contains(node) ||
          _attachments.contains(node) || PeachFindNodeObject(_placementOwners, node).count) break;
    }
    const auto matrix = PeachLayerTransform(fields, 1);
    if (!CATransform3DIsAffine(matrix) || matrix.m11 != matrix.m22 || matrix.m12 != -matrix.m21 ||
        std::abs(matrix.m11 * matrix.m11 + matrix.m12 * matrix.m12 - 1) > 1e-12) break;
    const auto placement = peach_paint::projectedPlacement(slot);
    auto clip = viewport;
    if (placement.clips && !clip.intersect(SkRect::MakeLTRB(placement.left * scale, placement.top * scale,
                                                          placement.right * scale, placement.bottom * scale))) break;
    const auto radius = float(diameter / 2);
    if (batch.circles.empty()) {
      batch.radius = radius;
      batch.clip = clip;
    } else if (batch.radius != radius || batch.clip != clip) break;
    if (_cssBatchCandidates.size() == PeachShapeBatch::maxShapes) {
      _cssBatchCandidates.clear();
      return;
    }
    const auto channel = [](double c) { return unsigned(std::lround(c * 255)); };
    batch.circles.push_back({
        float(fields[kTranslateX] + (matrix.m11 + matrix.m21) * radius + matrix.m41),
        float(fields[kTranslateY] + (matrix.m12 + matrix.m22) * radius + matrix.m42),
        SkColorSetARGB(channel(paint[15] * fields[kOpacity]), channel(paint[12]),
                       channel(paint[13]), channel(paint[14]))});
    _cssBatchCandidates.push_back(layer);
  }
  if (_cssBatchCandidates.size() < minimum) {
    _cssBatchCandidates.clear();
    return;
  }
  std::ranges::reverse(batch.circles);
  std::ranges::reverse(_cssBatchCandidates);
}

- (void)collectCssRoundedFillsAtScale:(double)scale {
  auto& batch = _cssShapes;
  auto& fills = batch.roundedFills;
  const auto& roots = _tree.roots();
  constexpr size_t minimum = 512;
  if (roots.size() < minimum) return;
  batch.pixels = SkIRect::MakeWH(std::lround(_core->active->device.width * scale),
                                std::lround(_core->active->device.height * scale));
  const auto viewport = SkRect::Make(batch.pixels);
  for (auto id = roots.rbegin(); id != roots.rend(); ++id) {
    const uint32_t layer = *id;
    if (layer == kFrameLayer) continue;
    LayerModel model{};
    if (layer <= kFrameLayer || (layer & 1) || !_tree.model(layer, model) ||
        model.kind != kBackingLayer || !model.children->empty() || !model.scroll->empty()) break;
    const auto* fields = model.fields;
    const auto width = fields[kWidth], height = fields[kHeight];
    if (width <= 0 || height <= 0 || fields[kContinuous] || fields[kTexture]) break;
    const auto& paint = *model.paint;
    SkVector radii[4]{};
    size_t fill = 0;
    if (paint.size() == 16 && paint[0] == kPaintCornerRadiiItem && paint[1] == 8) {
      for (size_t corner = 0; corner < 4; ++corner)
        radii[corner] = {float(paint[2 + 2 * corner]), float(paint[3 + 2 * corner])};
      fill = 10;
    } else if (paint.size() != 6) break;
    if (paint[fill] != kPaintFillItem || paint[fill + 1] != 4 ||
        !std::all_of(paint.begin() + fill + 2, paint.end(), [](double c) { return c >= 0 && c <= 1; })) break;
    const int slot = int((layer - 2) / 2);
    if (_cssTransitionNamed.contains(_core->table->handle(slot))) break;
    const bool retained = !_cssImagesBatched && layer / 2 < _cssBatchMembership.size() &&
        _cssBatchMembership[layer / 2] && (_layerChanges[layer / 2] == PeachLayerUpdate::Unchanged ||
                                          _layerChanges[layer / 2] == PeachLayerUpdate::Placement);
    if (!retained) {
      if (!peach_core_impl::live(_core, slot) || _core->table->slot(slot).kind != PEACH_NODE_BOX ||
          !peach_layout::usesCssLayout(slot) || peach_paint::cssPaintEffects(slot)) break;
      const auto node = _core->table->handle(slot);
      if (!_core->cold[slot].accessibility().empty() || _mounted[node].view || _containers.contains(node) ||
          PeachHasDictNode(_safeAreas, node) || PeachHasDictNode(_motions, node) ||
          _portalNames.contains(node) || _gestureNodeSet.contains(node) ||
          _attachments.contains(node) || PeachFindNodeObject(_placementOwners, node).count) break;
    }
    const auto matrix = PeachLayerTransform(fields, 1);
    if (!CATransform3DIsAffine(matrix)) break;
    const auto placement = peach_paint::projectedPlacement(slot);
    auto clip = viewport;
    if (placement.clips && (!clip.intersect(SkRect::MakeLTRB(placement.left * scale, placement.top * scale,
                                                          placement.right * scale, placement.bottom * scale)) ||
                            clip != SkRect::Make(clip.roundOut()))) break;
    if (!fills.empty() && batch.clip != clip) break;
    if (fills.size() == PeachShapeBatch::maxShapes) {
      _cssBatchCandidates.clear();
      return;
    }
    SkRRect shape;
    shape.setRectRadii(SkRect::MakeWH(width, height), radii);
    const auto transform = SkMatrix::MakeAll(matrix.m11, matrix.m21, fields[kTranslateX] + matrix.m41,
                                             matrix.m12, matrix.m22, fields[kTranslateY] + matrix.m42, 0, 0, 1);
    batch.clip = clip;
    fills.push_back({shape, transform, {float(paint[fill + 2]), float(paint[fill + 3]), float(paint[fill + 4]),
                                       float(paint[fill + 5] * fields[kOpacity])}});
    _cssBatchCandidates.push_back(layer);
  }
  if (_cssBatchCandidates.size() < minimum) {
    _cssBatchCandidates.clear();
    return;
  }
  std::ranges::reverse(fills);
  std::ranges::reverse(_cssBatchCandidates);
}

- (void)collectCssImagesAtScale:(double)scale {
  auto& batch = _cssImageBatch;
  batch.sprites.clear();
  _cssBatchCandidates.clear();
  const auto& roots = _tree.roots();
  constexpr size_t minimum = 512;
  if (roots.size() < minimum) return;
  batch.pixels = SkIRect::MakeWH(std::lround(_core->active->device.width * scale),
                                std::lround(_core->active->device.height * scale));
  const auto viewport = SkRect::Make(batch.pixels);
  for (auto id = roots.rbegin(); id != roots.rend(); ++id) {
    const uint32_t layer = *id;
    if (layer == kFrameLayer) continue;
    LayerModel model;
    if (layer <= kFrameLayer || (layer & 1) || !_tree.model(layer, model)) break;
    const auto slot = int((layer - 2) / 2);
    if (!peach_core_impl::live(_core, slot)) break;
    const auto node = _core->table->handle(slot);
    if (_cssTransitionNamed.contains(node)) break;
    const auto index = layer / 2;
    const bool retained = _cssImagesBatched && index < _cssBatchMembership.size() &&
        _cssBatchMembership[index] && (_layerChanges[index] == PeachLayerUpdate::Unchanged ||
                                      _layerChanges[index] == PeachLayerUpdate::Placement);
    const auto* fields = model.fields;
    const auto width = fields[kWidth], height = fields[kHeight];
    if (!retained) {
      if (!model.scroll->empty()) break;
      LayerModel paint = model;
      if (model.kind == kGroupLayer) {
        if (model.children->size() != 1 || model.children->front() != layer + 1 ||
            !_tree.model(layer + 1, paint)) break;
      } else if (model.kind != kBackingLayer || !model.children->empty()) break;
      const auto& items = *paint.paint;
      if (items.size() != 13 || items[0] != kPaintImageItem || items[1] != 11 ||
          _core->table->slot(slot).kind != PEACH_NODE_IMAGE || !peach_layout::usesCssLayout(slot) ||
          peach_paint::cssPaintEffects(slot)) break;
      if (_mounted[node].view || _containers.contains(node) || PeachHasDictNode(_safeAreas, node) ||
          PeachHasDictNode(_motions, node) || _portalNames.contains(node) ||
          _gestureNodeSet.contains(node) || _attachments.contains(node) ||
          PeachFindNodeObject(_placementOwners, node).count ||
          width <= 0 || height <= 0 || fields[kTexture] || fields[kRadius] ||
          fields[kCornerRadii] || fields[kCornerRadii + 1] || fields[kCornerRadii + 2]) break;
    }
    const auto matrix = PeachLayerTransform(fields, 1);
    if (!CATransform3DIsAffine(matrix)) break;
    auto clip = viewport;
    const auto placement = peach_paint::projectedPlacement(slot);
    if (placement.clips && (!clip.intersect(SkRect::MakeLTRB(placement.left * scale, placement.top * scale,
                                                          placement.right * scale, placement.bottom * scale)) ||
                            clip != SkRect::Make(clip.roundOut()))) break;
    if (!batch.sprites.empty() && batch.clip != clip) break;
    if (batch.sprites.size() == PeachImageBatch::maxSprites) {
      _cssBatchCandidates.clear();
      return;
    }
    const auto image = [_images cssAtlasImage:node];
    if (!image) break;
    batch.clip = clip;
    batch.sprites.push_back({
        image,
        {float(matrix.m11 * width), float(matrix.m12 * width), float(matrix.m21 * height), float(matrix.m22 * height)},
        float(fields[kTranslateX] + matrix.m41),
        float(fields[kTranslateY] + matrix.m42),
        float(fields[kOpacity])});
    _cssBatchCandidates.push_back(layer);
  }
  if (_cssBatchCandidates.size() < minimum) {
    _cssBatchCandidates.clear();
    return;
  }
  std::ranges::reverse(batch.sprites);
  std::ranges::reverse(_cssBatchCandidates);
}

- (void)orderCssBatch {
  if (_cssBatchLayers.empty()) return;
  CALayer* layer = _mounted.layer(_cssBatchLayers.back()).backing;
  if (!layer) return;
  while (layer.superlayer && layer.superlayer != _root.layer) layer = layer.superlayer;
  if (layer.superlayer == _root.layer) [_gpu orderCssViewportAbove:layer];
}

- (void)coverCssForegroundChildren {
  if (!_cssEffectsViewportDrawn && _cssBatchLayers.empty() && _cssForegroundGroups.empty() &&
      !_cssCoveredLayers.count) return;
  NSMutableSet<CALayer*>* covered = [NSMutableSet set];
  std::vector<uint32_t> expanded;
  const auto cover = [&](std::span<const uint32_t> children) {
    for (uint32_t child : _mounted.placedLayers(_tree, children, expanded)) {
      if (CALayer* backing = _mounted.layer(child).backing) {
        if (![_cssCoveredLayers containsObject:backing]) PeachCoverCssFilteredLayer(backing, YES);
        [covered addObject:backing];
      }
    }
  };
  if (_cssEffectsViewportDrawn) cover(_tree.roots());
  if (!_cssBatchLayers.empty()) cover(std::span(_cssBatchLayers).last(1));
  for (const peach_node node : _cssForegroundGroups) {
    LayerModel model;
    if (_tree.model(peach_layers_id(node), model)) cover(*model.children);
  }
  for (CALayer* backing in _cssCoveredLayers)
    if (![covered containsObject:backing]) PeachCoverCssFilteredLayer(backing, NO);
  _cssCoveredLayers = covered;
}

static UIImageView* PeachTransitionSnapshot(CALayer* layer, CGRect frame, CGFloat scale) {
  UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat preferredFormat];
  const CGRect bounds = layer.bounds;
  format.scale = scale;
  UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:bounds.size format:format];
  UIImage* image = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
    CGContextTranslateCTM(context.CGContext, -bounds.origin.x, -bounds.origin.y);
    [layer renderInContext:context.CGContext];
  }];
  UIImageView* snapshot = [[UIImageView alloc] initWithImage:image];
  snapshot.frame = frame;
  return snapshot;
}

- (UIView*)snapshotWindowContent:(UIWindow*)window excluding:(UIView*)excluded {
  UIView* container = [[UIView alloc] initWithFrame:window.bounds];
  container.backgroundColor = window.backgroundColor;
  for (UIView* subview in window.subviews) {
    if (subview == excluded || subview.hidden || subview.alpha <= 0) continue;
    UIView* snap = [subview snapshotViewAfterScreenUpdates:YES];
    if (snap) {
      snap.frame = subview.frame;
      [container addSubview:snap];
    }
  }
  return container;
}

- (NSDictionary<NSString*, UIView*>*)captureCssViewTransitionIn:(UIWindow*)window
                                                          order:(NSMutableArray<NSString*>*)order
                                                        overlay:(UIView*)overlay {
  const peach_core_impl::SurfaceScope scope(_core, _surface);
  if (!scope) return nil;
  CALayer* scene = window.layer;
  NSMutableDictionary<NSString*, CALayer*>* layers = [NSMutableDictionary dictionary];
  NSMutableDictionary<NSString*, UIView*>* views = [NSMutableDictionary dictionary];
  NSMutableDictionary<NSString*, UIView*>* snapshots = [NSMutableDictionary dictionary];
#ifndef PEACH_NO_CSS_CASCADE
  for (const auto& [slot, name] : peach_core_impl::cssStyleViewTransitionNames(_core)) {
    const auto& entry = _mounted[_core->table->handle(slot)];
    CALayer* layer = entry.backing;
    if (!layer || CGRectIsEmpty(layer.bounds)) continue;
    CALayer* ancestor = layer;
    for (; ancestor && ancestor != scene; ancestor = ancestor.superlayer) {
      if (ancestor.hidden || ancestor.opacity <= 0) break;
    }
    if (ancestor != scene) continue;
    const CGRect bounds = [scene convertRect:layer.bounds fromLayer:layer];
    if (!CGRectIntersectsRect(bounds, window.bounds)) continue;
    NSString* key = [[NSString alloc] initWithBytes:name.data() length:name.size() encoding:NSUTF8StringEncoding];
    if (!key || layers[key] || [key isEqualToString:@"root"]) return nil;
    layers[key] = layer;
    if (entry.view && entry.view.layer == layer) views[key] = entry.view;
  }
#endif
  [order addObject:@"root"];
  NSMapTable<CALayer*, NSString*>* names = [NSMapTable strongToStrongObjectsMapTable];
  for (NSString* key in layers) [names setObject:key forKey:layers[key]];
  // visit only branches that contain a named layer, keeping their compositing order.
  NSMutableSet<CALayer*>* branches = [NSMutableSet set];
  for (CALayer* layer in layers.objectEnumerator)
    for (CALayer* ancestor = layer; ancestor && ancestor != scene; ancestor = ancestor.superlayer)
      [branches addObject:ancestor];
  NSMutableArray<CALayer*>* pending = [NSMutableArray arrayWithObject:scene];
  while (pending.count) {
    CALayer* layer = pending.lastObject;
    [pending removeLastObject];
    if (NSString* key = [names objectForKey:layer]) [order addObject:key];
    for (CALayer* child in layer.sublayers.reverseObjectEnumerator)
      if ([branches containsObject:child]) [pending addObject:child];
  }
  // capture named elements first (top-down compositing order in reverse so nested names punch cleanly),
  // then hide them and snapshot the window content excluding the transition overlay so it never captures itself.
  for (NSString* key in order.reverseObjectEnumerator) {
    if ([key isEqualToString:@"root"]) continue;
    CALayer* layer = layers[key];
    UIView* view = views[key];
    const CGRect frame = [scene convertRect:layer.bounds fromLayer:layer];
    UIView* snapshot = view ? [view snapshotViewAfterScreenUpdates:YES] : nil;
    if (snapshot) {
      snapshot.frame = frame;
    } else {
      const CGFloat scale = window.screen.scale * std::min<CGFloat>({1,
          window.bounds.size.width / layer.bounds.size.width, window.bounds.size.height / layer.bounds.size.height});
      snapshot = PeachTransitionSnapshot(layer, frame, scale);
    }
    snapshots[key] = snapshot;
    layer.hidden = YES;
  }
  if (!overlay) {
    // place named snapshots over the hidden real views before flushing so CAPTURE_OLD never blinks.
    UIView* cover = [[UIView alloc] initWithFrame:window.bounds];
    cover.userInteractionEnabled = NO;
    cover.accessibilityElementsHidden = YES;
    cover.layer.zPosition = CGFLOAT_MAX;
    for (NSString* key in order)
      if (snapshots[key]) [cover addSubview:snapshots[key]];
    [window addSubview:cover];
    [CATransaction flush];
    snapshots[@"root"] = [self snapshotWindowContent:window excluding:cover];
    [cover insertSubview:snapshots[@"root"] atIndex:0];
    _cssViewTransitionOverlay = cover;
  } else {
    [CATransaction flush];
    snapshots[@"root"] = [self snapshotWindowContent:window excluding:overlay];
  }
  for (CALayer* layer in layers.objectEnumerator) layer.hidden = NO;
  return snapshots;
}

- (void)clearCssViewTransition {
  [_cssViewTransitionAnimator stopAnimation:YES];
  [_cssViewTransitionOverlay removeFromSuperview];
  _cssViewTransitionAnimator = nil;
  _cssViewTransitionOverlay = nil;
  _cssViewTransitionOld = nil;
  _cssViewTransitionCapturing = NO;
}

- (BOOL)cssViewTransition:(peach_css_view_transition_stage)stage
                    types:(nullable NSString*)types
                completed:(void (^)(void))completed {
  if (stage != PEACH_CSS_TRANSITION_CAPTURE_NEW) [self clearCssViewTransition];
  if (stage == PEACH_CSS_TRANSITION_SKIP || !_core || _updating) return NO;
  UIWindow* window = self.window;
  if (!window || CGRectIsEmpty(window.bounds) ||
      (stage == PEACH_CSS_TRANSITION_CAPTURE_NEW && _cssViewTransitionOverlay.superview != window)) return NO;
  if ([self update:_core surface:_surface reason:"view transition"] != PEACH_OK) return NO;
  if (stage == PEACH_CSS_TRANSITION_CAPTURE_NEW) {
    _cssViewTransitionCapturing = NO;
    [window layoutIfNeeded];
    if ([self flushPendingSafeAreaInsets:NO] &&
        [self update:_core surface:_surface reason:"view transition"] != PEACH_OK) return NO;
    [window layoutIfNeeded];
    [_gpu draw:_core backdropDirtyRect:CGRectInfinite];
    [_gpu flushShaderDraws];
  } else {
    [window layoutIfNeeded];
  }
  const BOOL cubeUp = types && [types containsString:@"cube-up"];
  const BOOL cubeDown = !cubeUp && types && [types containsString:@"cube-down"];
  UIView* fullWindowNext = nil;
  if (stage == PEACH_CSS_TRANSITION_CAPTURE_NEW && (cubeUp || cubeDown)) {
    // capture the complete destination window (including native nav bar & tab bar) before hiding named layers.
    fullWindowNext = [self snapshotWindowContent:window excluding:_cssViewTransitionOverlay];
  }
  NSMutableArray<NSString*>* order = [NSMutableArray array];
  auto* snapshots = [self captureCssViewTransitionIn:window order:order overlay:_cssViewTransitionOverlay];
  if (!snapshots) return NO;
  if (stage == PEACH_CSS_TRANSITION_CAPTURE_OLD) {
    _cssViewTransitionOld = snapshots;
    _cssViewTransitionCapturing = YES;
    return YES;
  }
  UIView* overlay = _cssViewTransitionOverlay;
  auto* old = _cssViewTransitionOld;
  NSString* cubeKey = nil;
  if (cubeUp || cubeDown) {
    for (NSString* key in order) {
      if (![key isEqualToString:@"root"] && old[key] && snapshots[key]) {
        cubeKey = key;
        break;
      }
    }
  }
  if (cubeKey) {
    UIView* prior = old[cubeKey];
    UIView* next = snapshots[cubeKey];
    const CGRect start = prior.frame;
    const CGRect target = next.frame;
    if (start.size.width > 0 && start.size.height > 0 && target.size.width > 0 && target.size.height > 0) {
      const BOOL nextIsFullWindow =
        CGRectGetWidth(target) >= window.bounds.size.width - 2.0 &&
        CGRectGetHeight(target) >= window.bounds.size.height - 2.0;
      if (cubeUp && nextIsFullWindow && fullWindowNext) {
        next = fullWindowNext;
      }
      const BOOL isDark = window.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark;
      const CGFloat winMidX = CGRectGetMidX(window.bounds);
      const CGFloat winMidY = CGRectGetMidY(window.bounds);
      const CFTimeInterval duration = 0.78;
      overlay.backgroundColor = UIColor.systemGroupedBackgroundColor;
      UIView* oldRoot = old[@"root"];
      UIView* newRoot = snapshots[@"root"];
      UIView* scrim = [[UIView alloc] initWithFrame:window.bounds];
      scrim.backgroundColor = UIColor.blackColor;
      scrim.alpha = cubeUp ? 0.0 : 0.32;
      if (oldRoot) [overlay insertSubview:scrim aboveSubview:oldRoot];
      else [overlay addSubview:scrim];
      if (newRoot && !(cubeUp && nextIsFullWindow)) {
        newRoot.alpha = 0;
        [overlay insertSubview:newRoot aboveSubview:scrim];
      }
      UIView* cubeStage = [[UIView alloc] initWithFrame:window.bounds];
      CATransform3D stagePerspective = CATransform3DIdentity;
      stagePerspective.m34 = -1.0 / 1500.0;
      cubeStage.layer.sublayerTransform = stagePerspective;
      [overlay addSubview:cubeStage];
      // rigid 6-face enclosed prism in canonical coordinates:
      // cubeUp: front=W0xH0 (exact aspect of start), bottom=W0xD0 (exact aspect of target), uniform scale s0->1.
      // cubeDown: front=W0xH0 (exact aspect of start), top=W0xD0 (exact aspect of target), uniform scale 1->s1.
      const CGFloat W0 = cubeUp ? target.size.width : start.size.width;
      const CGFloat sStart = cubeUp ? (start.size.width / W0) : 1.0;
      const CGFloat sEnd = cubeUp ? 1.0 : (target.size.width / W0);
      const CGFloat H0 = cubeUp ? (start.size.height / sStart) : start.size.height;
      const CGFloat D0 = cubeUp ? target.size.height : (target.size.height / sEnd);
      PeachCubeTransformView* cubeView = [[PeachCubeTransformView alloc] initWithFrame:CGRectZero];
      cubeView.center = CGPointMake(winMidX, winMidY);
      [cubeStage addSubview:cubeView];
      UIColor* edgeColor = isDark
        ? [UIColor colorWithWhite:1.0 alpha:0.20]
        : [UIColor colorWithWhite:0.0 alpha:0.12];
      UIColor* wallTop = isDark
        ? [UIColor colorWithRed:0.21 green:0.23 blue:0.27 alpha:1.0]
        : [UIColor colorWithRed:0.91 green:0.93 blue:0.95 alpha:1.0];
      UIColor* wallBottom = isDark
        ? [UIColor colorWithRed:0.10 green:0.11 blue:0.14 alpha:1.0]
        : [UIColor colorWithRed:0.77 green:0.80 blue:0.85 alpha:1.0];
      auto makeSolidWall = ^(CGFloat w, CGFloat h, CATransform3D placement, float baseShade) {
        UIView* wall = [[UIView alloc] initWithFrame:CGRectMake(0, 0, w, h)];
        wall.center = CGPointZero;
        wall.layer.doubleSided = NO;
        wall.layer.allowsEdgeAntialiasing = YES;
        wall.layer.transform = placement;
        wall.layer.borderWidth = 1.0;
        wall.layer.borderColor = edgeColor.CGColor;
        CAGradientLayer* grad = [CAGradientLayer layer];
        grad.frame = wall.bounds;
        grad.colors = @[(__bridge id)wallTop.CGColor, (__bridge id)wallBottom.CGColor];
        grad.startPoint = CGPointMake(0.2, 0.0);
        grad.endPoint = CGPointMake(0.8, 1.0);
        [wall.layer addSublayer:grad];
        if (baseShade > 0) {
          CALayer* dim = [CALayer layer];
          dim.frame = wall.bounds;
          dim.backgroundColor = UIColor.blackColor.CGColor;
          dim.opacity = baseShade;
          [wall.layer addSublayer:dim];
        }
        [cubeView addSubview:wall];
        return wall;
      };
      auto makeContentFace = ^(UIView* content, CGRect srcRect, CGFloat w, CGFloat h,
                               CATransform3D placement, UIColor* fill) {
        UIView* face = [[UIView alloc] initWithFrame:CGRectMake(0, 0, w, h)];
        face.center = CGPointZero;
        face.backgroundColor = fill;
        face.clipsToBounds = YES;
        face.layer.doubleSided = NO;
        face.layer.allowsEdgeAntialiasing = YES;
        face.layer.transform = placement;
        face.layer.borderColor = edgeColor.CGColor;
        [content removeFromSuperview];
        content.transform = CGAffineTransformIdentity;
        content.bounds = CGRectMake(0, 0, srcRect.size.width, srcRect.size.height);
        content.center = CGPointMake(w * 0.5, h * 0.5);
        content.transform = CGAffineTransformMakeScale(w / srcRect.size.width, h / srcRect.size.height);
        [face addSubview:content];
        CALayer* shade = [CALayer layer];
        shade.frame = face.bounds;
        shade.backgroundColor = UIColor.blackColor.CGColor;
        shade.opacity = 0;
        [face.layer addSublayer:shade];
        [cubeView addSubview:face];
        return std::pair<UIView*, CALayer*>{face, shade};
      };
      const CATransform3D frontPlace = CATransform3DMakeTranslation(0, 0, D0 * 0.5);
      const CATransform3D backPlace = CATransform3DConcat(
        CATransform3DMakeRotation(M_PI, 0, 1, 0), CATransform3DMakeTranslation(0, 0, -D0 * 0.5));
      const CATransform3D bottomPlace = CATransform3DConcat(
        CATransform3DMakeRotation(-M_PI_2, 1, 0, 0), CATransform3DMakeTranslation(0, H0 * 0.5, 0));
      const CATransform3D topPlace = CATransform3DConcat(
        CATransform3DMakeRotation(M_PI_2, 1, 0, 0), CATransform3DMakeTranslation(0, -H0 * 0.5, 0));
      const CATransform3D leftPlace = CATransform3DConcat(
        CATransform3DMakeRotation(-M_PI_2, 0, 1, 0), CATransform3DMakeTranslation(-W0 * 0.5, 0, 0));
      const CATransform3D rightPlace = CATransform3DConcat(
        CATransform3DMakeRotation(M_PI_2, 0, 1, 0), CATransform3DMakeTranslation(W0 * 0.5, 0, 0));
      const auto [frontFace, frontShade] = makeContentFace(
        prior, start, W0, H0, frontPlace, UIColor.secondarySystemGroupedBackgroundColor);
      const auto [nextFace, nextShade] = makeContentFace(
        next, cubeUp && nextIsFullWindow && fullWindowNext ? window.bounds : target,
        W0, D0, cubeUp ? bottomPlace : topPlace, UIColor.systemGroupedBackgroundColor);
      UIView* capWall = makeSolidWall(W0, D0, cubeUp ? topPlace : bottomPlace, 0.04f);
      UIView* backWall = makeSolidWall(W0, H0, backPlace, 0.18f);
      UIView* leftWall = makeSolidWall(D0, H0, leftPlace, 0.12f);
      UIView* rightWall = makeSolidWall(D0, H0, rightPlace, 0.16f);
      NSArray<UIView*>* enclosureWalls = @[capWall, backWall, leftWall, rightWall];
      constexpr int kSteps = 48;
      NSMutableArray<NSValue*>* cubeTransforms = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* frontShades = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* nextShades = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* frontRadii = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* frontBorders = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* nextBorders = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* wallOpacities = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* nextOpacities = [NSMutableArray arrayWithCapacity:kSteps + 1];
      NSMutableArray<NSNumber*>* rootAlphas = [NSMutableArray arrayWithCapacity:kSteps + 1];
      const CGFloat sideDir = (CGRectGetMidX(start) < winMidX - 10.0) ? -1.0 : 1.0;
      const CGFloat startCardRadius = cubeUp ? (16.0 / MAX(0.1, sStart)) : 0.0;
      for (int i = 0; i <= kSteps; ++i) {
        const double u = double(i) / double(kSteps);
        const double p = peach_motion::sampleCubicBezierEasing(u, 0.40, 0.0, 0.20, 1.0);
        const CGFloat scale = sStart + (sEnd - sStart) * p;
        const CGFloat theta = (cubeUp ? M_PI_2 : -M_PI_2) * p;
        const double arch = std::sin(M_PI * p);
        const CGFloat yaw = sideDir * 0.14 * arch * arch;
        const CGFloat cx = CGRectGetMidX(start) + (CGRectGetMidX(target) - CGRectGetMidX(start)) * p;
        const CGFloat cy = CGRectGetMidY(start) + (CGRectGetMidY(target) - CGRectGetMidY(start)) * p;
        const CGFloat absTheta = std::abs(theta);
        const CGFloat hingeZ = ((H0 * 0.5) * std::sin(absTheta) + (D0 * 0.5) * std::cos(absTheta)) * scale;
        const CGFloat pullBack = 150.0 * std::pow(MAX(0.0, arch), 1.5);
        CATransform3D t = CATransform3DMakeScale(scale, scale, scale);
        t = CATransform3DConcat(t, CATransform3DMakeRotation(theta, 1, 0, 0));
        t = CATransform3DConcat(t, CATransform3DMakeRotation(yaw, 0, 1, 0));
        t = CATransform3DConcat(t, CATransform3DMakeTranslation(cx - winMidX, cy - winMidY, -hingeZ - pullBack));
        [cubeTransforms addObject:[NSValue valueWithCATransform3D:t]];
        [frontShades addObject:@(float(0.36 * std::sin(absTheta)))];
        [nextShades addObject:@(float(0.30 * (1.0 - std::sin(absTheta))))];
        const double liftT = MIN(1.0, p / 0.10);
        const double landT = MAX(0.0, (p - 0.88) / 0.12);
        [frontRadii addObject:@(startCardRadius * (1.0 - liftT))];
        [frontBorders addObject:@(1.2 * liftT)];
        [nextBorders addObject:@(1.2 * (1.0 - landT))];
        const float liftIn = float(MIN(1.0, p / 0.07));
        const float wallA = liftIn * float(1.0 - MAX(0.0, (p - 0.94) / 0.06));
        [wallOpacities addObject:@(wallA)];
        [nextOpacities addObject:@(liftIn)];
        [rootAlphas addObject:@(float(p < 0.55 ? 0.0 : (p - 0.55) / 0.45))];
      }
      auto addKeyframe = ^(CALayer* layer, NSString* keyPath, NSArray* values) {
        CAKeyframeAnimation* anim = [CAKeyframeAnimation animationWithKeyPath:keyPath];
        anim.values = values;
        anim.duration = duration;
        anim.calculationMode = kCAAnimationLinear;
        anim.fillMode = kCAFillModeBoth;
        anim.removedOnCompletion = NO;
        [layer addAnimation:anim forKey:keyPath];
      };
      cubeView.layer.transform = cubeTransforms.lastObject.CATransform3DValue;
      frontShade.opacity = frontShades.lastObject.floatValue;
      nextShade.opacity = nextShades.lastObject.floatValue;
      frontFace.layer.cornerRadius = frontRadii.lastObject.doubleValue;
      frontFace.layer.borderWidth = frontBorders.lastObject.doubleValue;
      nextFace.layer.borderWidth = nextBorders.lastObject.doubleValue;
      nextFace.layer.opacity = nextOpacities.lastObject.floatValue;
      addKeyframe(cubeView.layer, @"transform", cubeTransforms);
      addKeyframe(frontShade, @"opacity", frontShades);
      addKeyframe(nextShade, @"opacity", nextShades);
      addKeyframe(frontFace.layer, @"cornerRadius", frontRadii);
      addKeyframe(frontFace.layer, @"borderWidth", frontBorders);
      addKeyframe(nextFace.layer, @"borderWidth", nextBorders);
      addKeyframe(nextFace.layer, @"opacity", nextOpacities);
      for (UIView* wall in enclosureWalls) {
        wall.layer.opacity = wallOpacities.lastObject.floatValue;
        addKeyframe(wall.layer, @"opacity", wallOpacities);
      }
      if (newRoot && !(cubeUp && nextIsFullWindow)) {
        newRoot.layer.opacity = 1.0f;
        addKeyframe(newRoot.layer, @"opacity", rootAlphas);
      }
      UICubicTimingParameters* cubeCurve = [[UICubicTimingParameters alloc]
        initWithControlPoint1:CGPointMake(0.40, 0.0)
        controlPoint2:CGPointMake(0.20, 1.0)];
      _cssViewTransitionAnimator = [[UIViewPropertyAnimator alloc] initWithDuration:duration
                                                                  timingParameters:cubeCurve];
      [_cssViewTransitionAnimator addAnimations:^{
        scrim.alpha = cubeUp ? 0.32 : 0.0;
        if (oldRoot) {
          oldRoot.transform = cubeUp ? CGAffineTransformMakeScale(0.93, 0.93) : CGAffineTransformIdentity;
        }
      }];
      __weak PeachMount* weakSelf = self;
      [_cssViewTransitionAnimator addCompletion:^(UIViewAnimatingPosition) {
        PeachMount* owner = weakSelf;
        if (owner && owner->_cssViewTransitionOverlay == overlay) {
          owner->_cssViewTransitionAnimator = nil;
          [owner clearCssViewTransition];
          if (completed) completed();
        }
      }];
      [_cssViewTransitionAnimator startAnimation];
      return YES;
    }
  }
  NSMutableDictionary<NSString*, NSValue*>* oldFrames = [NSMutableDictionary dictionary];
  NSMutableDictionary<NSString*, NSValue*>* newFrames = [NSMutableDictionary dictionary];
  for (NSString* key in old) oldFrames[key] = [NSValue valueWithCGRect:old[key].frame];
  for (NSString* key in order) {
    UIView* next = snapshots[key];
    const CGRect target = next.frame;
    newFrames[key] = [NSValue valueWithCGRect:target];
    next.alpha = 0;
    if (UIView* prior = old[key]) {
      const CGRect start = prior.frame;
      if (target.size.width > 0 && target.size.height > 0) {
        next.center = CGPointMake(CGRectGetMidX(start), CGRectGetMidY(start));
        next.transform = CGAffineTransformMakeScale(
          start.size.width / target.size.width,
          start.size.height / target.size.height);
      }
      [overlay insertSubview:next aboveSubview:prior];
    } else [overlay addSubview:next];
  }
  using Timing = peach_paint::CssViewTransition;
  UICubicTimingParameters* curve = [[UICubicTimingParameters alloc]
    initWithControlPoint1:CGPointMake(Timing::x1, Timing::y1)
    controlPoint2:CGPointMake(Timing::x2, Timing::y2)];
  _cssViewTransitionAnimator = [[UIViewPropertyAnimator alloc] initWithDuration:Timing::duration / 1000
                                                              timingParameters:curve];
  [_cssViewTransitionAnimator addAnimations:^{
    for (NSString* key in old) {
      UIView* prior = old[key];
      if (![key isEqualToString:@"root"]) prior.alpha = 0;
      if (NSValue* targetValue = newFrames[key]) {
        const CGRect target = targetValue.CGRectValue;
        const CGRect start = oldFrames[key].CGRectValue;
        if (start.size.width > 0 && start.size.height > 0) {
          prior.center = CGPointMake(CGRectGetMidX(target), CGRectGetMidY(target));
          prior.transform = CGAffineTransformMakeScale(
            target.size.width / start.size.width,
            target.size.height / start.size.height);
        }
      }
    }
    for (NSString* key in order) {
      UIView* next = snapshots[key];
      const CGRect target = newFrames[key].CGRectValue;
      next.alpha = 1;
      next.center = CGPointMake(CGRectGetMidX(target), CGRectGetMidY(target));
      next.transform = CGAffineTransformIdentity;
    }
  }];
  __weak PeachMount* weakSelf = self;
  [_cssViewTransitionAnimator addCompletion:^(UIViewAnimatingPosition) {
    PeachMount* owner = weakSelf;
    if (owner && owner->_cssViewTransitionOverlay == overlay) {
      owner->_cssViewTransitionAnimator = nil;
      [owner clearCssViewTransition];
      if (completed) completed();
    }
  }];
  [_cssViewTransitionAnimator startAnimation];
  return YES;
}

- (UIView*)hitViewForNode:(peach_node)node {
  while (node) {
    // inline runs can retain a detached backing view while an ancestor paints them.
    UIView* target = _mounted[node].view;
    if (PeachDrawnRowShows(target)) return target;
    peach_mount_node metadata;
    if (peach_layers_node(_core, peach_layers_id(node), &metadata) != PEACH_OK) break;
    node = metadata.parent;
  }
  return nil;
}

- (UITableView*)contextMenuTableForNode:(peach_node)node {
  if (!_mounted[node].handle) return nil;
  peach_node row = PEACH_NODE_NONE;
  const auto table = [self enclosingTableForLayer:peach_layers_id(node) row:&row];
  if (!table || !row) return nil;
  auto* list = static_cast<PeachTableList*>(PeachFindNodeObject(_containers, table));
  return [list tableForContextMenuInRow:[self viewForTableRow:row]];
}

- (UIView*)depthHit:(CGPoint)point inView:(PeachDepthView*)group {
  if (!group) return nil;
  PeachInputView* root = static_cast<PeachInputView*>(_root);
  point = [group convertPoint:point toView:root];
  const auto origin = root.coreOrigin;
  UIView* target = [self hitViewForNode:peach_mount_hit_test(_core, _surface, point.x + origin.x, point.y + origin.y)];
  return [target isDescendantOfView:group] ? target : nil;
}

- (void)visit:(const peach_mount_node*)node layer:(uint32_t)layer model:(LayerModel)model scale:(double)scale {
  _retainedAttachments.erase(node->node);
  id<PeachContainer> placer = PeachFindNodeObject(_containers, node->parent);
  if (placer) [self attachNode:node->node];
  const bool hasAttachment = placer || _attachments.contains(node->node);
  auto& entry = _mounted.slot(layer);
  id<PeachContainer> container = hasAttachment ? PeachFindNodeObject(_containers, node->node) : nil;
  PeachSwiftUI* swiftControl = [(id)container isKindOfClass:PeachSwiftUIClassIfLoaded()] ? (PeachSwiftUI*)container : nil;
  NSMutableArray* rowChildren = nil;
  if ([swiftControl usesSectionRowBoundaryIn:placer]) {
    rowChildren = [NSMutableArray arrayWithCapacity:model.children->size()];
    for (uint32_t child : *model.children) {
      peach_mount_node rowChild;
      if (peach_layers_node(_core, child, &rowChild) != PEACH_OK || rowChild.parent != node->node) continue;
      [rowChildren addObject:PeachFindNodeObject(_containers, rowChild.node) ?: NSNull.null];
    }
  }
  if ([swiftControl composeIn:placer rowChildren:rowChildren measuredLeaf:node->kind == PEACH_NODE_LEAF] &&
      !_gestureNodeSet.contains(node->node) && !PeachHasDictNode(_motions, node->node) &&
      !PeachFindNodeObject(_placementOwners, node->node).count) {
    _cssForegroundGroups.erase(node->node);
    [entry.view removeFromSuperview];
    [entry.backing removeFromSuperlayer];
    [self setMountedView:nil forEntry:entry];
    entry.paragraph = nil;
    entry.backing = nil;
    return;
  }
  peach_accessibility_record accessibility{};
  const int slot = (layer - 2) / 2;
  const BOOL hasChildren = model.children->size() > (model.kind == kGroupLayer ? 1 : 0);
  const bool textRuns = peach_core_impl::accessibilityTextRuns(_core, slot);
  const int textRunParent = node->kind == PEACH_NODE_TEXT
      ? _core->table->integers(slot)[peach_scene::kParent] : -1;
  const bool inTextRuns = textRunParent >= 0 &&
      peach_core_impl::accessibilityTextRuns(_core, textRunParent);
  const auto applyTextRunFlags = [&] {
    if (textRuns) {
      accessibility.flags |= PEACH_ACCESSIBILITY_ELEMENT;
      if (!accessibility.role) accessibility.role = PEACH_ACCESSIBILITY_ROLE_TEXT;
    } else if (inTextRuns) {
      accessibility.flags |= PEACH_ACCESSIBILITY_EXCLUDED;
    }
  };
  const auto revision = _core->cold[slot].accessibilityRevision();
  const bool textRunsChanged = entry.textRuns != textRuns;
  const bool readsAccessibility = entry.accessibilityRevision != revision || entry.relatedAccessibility ||
      textRunsChanged || entry.inTextRuns != inTextRuns;
  if (readsAccessibility) {
    peach_accessibility_read(_core, node->node, &accessibility);
    applyTextRunFlags();
    entry.accessibilityRevision = revision;
    entry.textRuns = textRuns;
    entry.inTextRuns = inTextRuns;
    const bool passiveLeaf = PeachMayHavePassiveLeafBacking(node->kind) &&
      (!hasChildren || node->kind == PEACH_NODE_VECTOR);
    entry.accessibilityView = PeachNeedsAccessibilityView(accessibility, passiveLeaf);
    entry.accessibilityGroup = accessibility.flags & PEACH_ACCESSIBILITY_GROUP;
    entry.accessibilityOnlyHides = !PeachNeedsAccessibilityView(accessibility, true);
    entry.relatedAccessibility = accessibility.relation_count[PEACH_ACCESSIBILITY_LABELLED_BY] ||
      accessibility.relation_count[PEACH_ACCESSIBILITY_DESCRIBED_BY] ||
      accessibility.html_label == PEACH_ACCESSIBILITY_HTML_LABELABLE ||
      accessibility.html_label == PEACH_ACCESSIBILITY_HTML_FIELDSET;
    entry.layerBackedImageEligible = node->kind == PEACH_NODE_IMAGE &&
      accessibility.role == PEACH_ACCESSIBILITY_ROLE_IMAGE && accessibility.flags == PEACH_ACCESSIBILITY_ELEMENT &&
      !accessibility.container && !accessibility.action_count && !accessibility.hint.len && !accessibility.value.len &&
      !accessibility.identifier.len && !accessibility.language.len && !accessibility.large_content_title.len &&
      !accessibility.native_id.len && !accessibility.has_range && !accessibility.order_count &&
      !accessibility.position_in_set && !accessibility.pressed && !accessibility.relation_count[PEACH_ACCESSIBILITY_DESCRIBED_BY];
  }
  LayerModel paint;
  if (model.kind == kGroupLayer && _tree.model(layer + 1, paint)) model.paint = paint.paint;
  PeachSafeAreaScope* safeAreaScope = hasAttachment && _safeAreas.count ? _safeAreas[@(node->node)] : nil;
  const BOOL swipeView = [(id)container isKindOfClass:PeachSwipeActions.class];
  BOOL preserveDepth = NO;
  if (hasChildren && node->kind == PEACH_NODE_BOX && !safeAreaScope && !container) {
    for (size_t at = 0; at < model.paint->size(); at += 2 + size_t((*model.paint)[at + 1]))
      if ((*model.paint)[at] == double(kPaintPreserveDepthItem)) { preserveDepth = YES; break; }
  }
  const int parentSlot = preserveDepth ? peach_core_impl::slotOf(_core, node->parent) : -1;
  const BOOL depthRoot = preserveDepth &&
      (parentSlot < 0 || !peach_core_impl::transformStylePreservesDepth(_core, parentSlot));
  PeachScrollView* cssScroll = entry.cssScroll;
  const BOOL projectsScroll = node->kind == PEACH_NODE_BOX && !model.scroll->empty();
  PeachBoxView* cssClip = entry.cssClip;
  CALayer* cssClipLayer = entry.cssClipLayer;
  const auto hasNodeExtras = [&] {
    return _portalNames.contains(node->node) ||
        PeachFindNodeObject(_placementOwners, node->node).count || PeachHasDictNode(_motions, node->node) ||
        _cssTransitionNamed.contains(node->node);
  };
  const bool flatImage = node->kind == PEACH_NODE_IMAGE && model.parent == kRootLayer &&
      peach_layout::usesCssLayout((layer - 2) / 2) &&
      !container && !safeAreaScope && !hasNodeExtras();
  const bool flatProjectedBox = node->kind == PEACH_NODE_BOX && model.parent == kRootLayer &&
      peach_paint::cssPaintParent((layer - 2) / 2) >= 0 && !container && !safeAreaScope &&
      !hasNodeExtras();
  const bool layerBackedImage = flatImage && [_root isKindOfClass:PeachInputView.class] &&
      entry.layerBackedImageEligible &&
      !peach_focus_tabbable(_core, node->node) && CATransform3DIsAffine(PeachLayerTransform(model.fields, 1));
  const BOOL flat = entry.flat || ((flatImage || flatProjectedBox) &&
      (!entry.accessibilityView || layerBackedImage) && !_gestureNodeSet.contains(node->node) &&
      !hasAttachment && !hasChildren && model.scroll->empty());
  if (flat && layerBackedImage) _layerBackedImages.insert(node->node);
  else if (_layerBackedImages.erase(node->node)) [_imageAccessibilityElements removeObjectForKey:@(node->node)];
  BOOL showsParagraph = node->kind == PEACH_NODE_TEXT;
#if !PEACH_PLAIN_IOS
  showsParagraph = showsParagraph && ![_inputs holds:node->node];
#endif
  UIView* view = entry.view;
  UIView* const previousView = entry.pooled ? nil : view;
  CALayer* backing = entry.backing;
  CALayer* const mounted = entry.pooled ? nil : backing;
  entry.pooled = false;
  PeachCoverCssFilteredLayer(backing, NO);
  if (backing) [_cssCoveredLayers removeObject:backing];
  if (view && (preserveDepth != [view isKindOfClass:PeachDepthView.class] ||
      depthRoot != [view isKindOfClass:PeachDepthRootView.class] ||
      swipeView != [view isKindOfClass:PeachSwipeView.class] ||
      (safeAreaScope && ![view isKindOfClass:PeachSafeAreaView.class]) ||
      showsParagraph != (entry.paragraph != nil))) {
    [view removeFromSuperview];
    [self setMountedView:nil forEntry:entry];
    entry.paragraph = nil;
    _changedHosts.insert(layer);
    view = nil;
    backing = nil;
  }
  if (flat && view) {
    [view removeFromSuperview];
    if ([view isMemberOfClass:PeachBoxView.class]) [_pool put:static_cast<PeachBoxView*>(view)];
    [self setMountedView:nil forEntry:entry];
    entry.paragraph = nil;
    view = nil;
    backing = nil;
  }
  if (flat && !backing) backing = showsParagraph ? [PeachPassiveParagraphLayer layer] : [CALayer layer];
  if (!flat && !view) {
    [backing removeFromSuperlayer];
    view = node->kind == PEACH_NODE_SCROLL ? [[PeachScrollView alloc] initWithCore:_core surface:_surface node:node->node]
      : depthRoot ? [PeachDepthRootView new]
      : preserveDepth ? [PeachDepthView new]
      : swipeView ? [PeachSwipeView new]
      : safeAreaScope ? [PeachSafeAreaView new]
      : showsParagraph ? [PeachParagraphView new]
      : node->kind == PEACH_NODE_BOX ? [_pool take] : [PeachBoxView new];
    if (node->kind == PEACH_NODE_SCROLL) {
      PeachScrollView* scroll = static_cast<PeachScrollView*>(view);
      __weak PeachMount* weakMount = self;
      __weak PeachScrollView* weakScroll = scroll;
      scroll.onSeekStarted = ^(PeachScrollView* seeking) {
        PeachMount* mount = weakMount;
        if (!mount) return;
        if (!mount->_scrollSeeks) mount->_scrollSeeks = [NSHashTable weakObjectsHashTable];
        [mount->_scrollSeeks addObject:seeking];
        mount->_requestFrame();
      };
      // keep uikit's default delaysContentTouches = YES so scroll drags do not flash row highlights
      scroll.onScrollJump = ^{
        PeachMount* mount = weakMount;
        if (!mount) return;
        [mount markBackdropDirtyInView:weakScroll];
        if (mount.onScrollJump) mount.onScrollJump();
      };
      scroll.onScrollMotion = ^{
        PeachMount* mount = weakMount;
        if (!mount) return;
        [mount markBackdropDirtyInView:weakScroll];
        if (mount.onScrollMotion) mount.onScrollMotion();
      };
      scroll.onScrollBackdrop = ^{
        PeachScrollView* view = weakScroll;
        PeachMount* mount = weakMount;
        [mount markBackdropDirtyInView:view];
        [mount materializeApproachingRowsInScroll:view];
        [mount applyControlChanges:NO];
      };
      scroll.onInsetsChanged = self.onScrollInsetsChanged;
    }
    [self setMountedView:view forEntry:entry];
    backing = view.layer;
  }
  if (view) {
    const auto style = node->interface_style == PEACH_MOUNT_INTERFACE_DARK ? UIUserInterfaceStyleDark
        : node->interface_style == PEACH_MOUNT_INTERFACE_LIGHT ? UIUserInterfaceStyleLight : UIUserInterfaceStyleUnspecified;
    if (view.overrideUserInterfaceStyle != style) view.overrideUserInterfaceStyle = style;
  }
  if (view && view != previousView) {
    if (showsParagraph) entry.paragraph = static_cast<PeachParagraphView*>(view);
    if (safeAreaScope) {
      PeachSafeAreaView* safeArea = static_cast<PeachSafeAreaView*>(view);
      safeArea.mount = self;
      safeArea.scope = safeAreaScope;
      [self.gestures attachInput:safeArea];
    }
    view.multipleTouchEnabled = YES;
    if (preserveDepth) {
      PeachDepthView* group = static_cast<PeachDepthView*>(view);
      __weak PeachMount* owner = self;
      __weak PeachDepthView* weakGroup = group;
      group.projectedHit = ^UIView*(CGPoint point) {
        return [owner depthHit:point inView:weakGroup];
      };
    }
    [(id<PeachHitView>)view setPeachNode:node->node];
    if ([view isKindOfClass:PeachBoxView.class]) {
      PeachBoxView* box = static_cast<PeachBoxView*>(view);
      box.hitCore = _core;
      box.hitLifetime = _accessibilityLifetime;
      peach_core* core = _core;
      __weak PeachTextInput* inputs = _inputs;
      // a native field is its own UIKit focus item
      box.canFocus = ^BOOL(peach_node focusNode) {
        return peach_focus_tabbable(core, focusNode) && ![inputs holds:focusNode];
      };
    }
  }
  const BOOL needsNativeScroll = !flat && projectsScroll &&
    (cssScroll || [self scrollsNatively:slot model:model]);
  entry.clipsOwnBounds = projectsScroll && !needsNativeScroll && !hasAttachment &&
    PeachCanClipBoxInPlace(model, _core, int((layer - 2) / 2));
  if (cssClip && (flat || !projectsScroll || needsNativeScroll || entry.clipsOwnBounds)) {
    [cssClip removeFromSuperview];
    entry.cssClip = nil;
    cssClip = nil;
    _changedHosts.insert(layer);
  }
  if (cssClipLayer && (!flat || !projectsScroll || entry.clipsOwnBounds)) {
    [cssClipLayer removeFromSuperlayer];
    entry.cssClipLayer = nil;
    cssClipLayer = nil;
    _changedHosts.insert(layer);
  }
  if (cssScroll && (flat || !projectsScroll)) {
    [cssScroll removeFromSuperview];
    entry.cssScroll = nil;
    cssScroll = nil;
    _viewsMutated = YES;
    _changedHosts.insert(layer);
  }
  if (needsNativeScroll && !cssScroll) {
    cssScroll = [[PeachScrollView alloc] initWithCore:_core surface:_surface node:node->node];
    cssScroll.peachHit = PEACH_MOUNT_HIT_CHILDREN;
    cssScroll.peachNode = node->node;
    cssScroll.multipleTouchEnabled = YES;
    cssScroll.isAccessibilityElement = NO;
    __weak PeachMount* weakMount = self;
    __weak PeachScrollView* weakCssScroll = cssScroll;
    cssScroll.onScrollMotion = ^{
      PeachMount* mount = weakMount;
      if (!mount) return;
      [mount markBackdropDirtyInView:weakCssScroll];
      if (mount.onScrollMotion) mount.onScrollMotion();
    };
    cssScroll.onScrollBackdrop = ^{
      [weakMount markBackdropDirtyInView:weakCssScroll];
      [weakMount applyControlChanges:NO];
    };
    entry.cssScroll = cssScroll;
    _viewsMutated = YES;
  } else if (!flat && projectsScroll && !cssScroll && !cssClip && !entry.clipsOwnBounds) {
    // hidden overflow still clips its children at the padding edge. only a scroll needs UIKit's recognizers.
    cssClip = [PeachCSSClipView new];
    cssClip.peachHit = PEACH_MOUNT_HIT_CHILDREN;
    cssClip.peachNode = node->node;
    cssClip.multipleTouchEnabled = YES;
    cssClip.isAccessibilityElement = NO;
    entry.cssClip = cssClip;
  } else if (flat && projectsScroll && !cssClipLayer && !entry.clipsOwnBounds) {
    cssClipLayer = [CALayer layer];
    entry.cssClipLayer = cssClipLayer;
  }
  UIView* cssViewport = cssScroll ?: (UIView*)cssClip;
  if (cssViewport && cssViewport.superview != view) {
    // the viewport now owns child hit testing.
    if ([view isKindOfClass:PeachBoxView.class]) static_cast<PeachBoxView*>(view).hitChildren = nil;
    [view addSubview:cssViewport];
    _changedHosts.insert(layer);
  }
  if (cssClipLayer && cssClipLayer.superlayer != backing) {
    [backing addSublayer:cssClipLayer];
    _changedHosts.insert(layer);
  }
  if (view && node->kind != PEACH_NODE_TEXT) {
    const BOOL interactive = !PeachIsSliderPart(_core, node->node) && (!placer || !PeachIsCssPlaceholder(_core, node->node));
    if (interactive != view.userInteractionEnabled) view.userInteractionEnabled = interactive;
  }
  if (entry.backing != backing) {
    if (!_preparingListRows.contains(layer)) _changedHosts.insert(model.parent);
    if (hasChildren) _changedHosts.insert(layer);
  }
  entry.backing = backing;
  const double* fields = model.fields;
  NSString* portal = hasAttachment ? PeachFindNodeObject(_portalNames, node->node) : nil;
  NSDictionary* scrollOptions = _scrollOptions.count ? _scrollOptions[@(node->node)] : nil;
  CGPoint origin = CGPointZero;
  const BOOL follows = _keyboardMotion && backing == mounted;
  const CGPoint position = backing.position;
  const CGRect priorBounds = backing.bounds;
  const bool turnsChildren = depthRoot && !flat;
  const CATransform3D placed = turnsChildren ? backing.sublayerTransform : backing.transform;
  CGPoint anchorOffset = CGPointZero;
  if (portal || safeAreaScope) {
    for (uint32_t id = layer; id > kFrameLayer;) {
      LayerModel ancestor;
      if (!_tree.model(id, ancestor)) break;
      const double* f = ancestor.fields;
      const double* m = f + kMatrix;
      const double x = origin.x * scale, y = origin.y * scale;
      const double w = m[3] * x + m[7] * y + m[15];
      origin = CGPointMake((m[0] * x + m[4] * y + m[12]) / w / scale + f[kTranslateX] / scale,
                           (m[1] * x + m[5] * y + m[13]) / w / scale + f[kTranslateY] / scale);
      peach_mount_node metadata;
      if (id != layer && peach_layers_node(_core, id, &metadata) == PEACH_OK) {
        origin.x -= metadata.scroll_x; origin.y -= metadata.scroll_y;
      }
      id = ancestor.parent;
    }
  }
  if (safeAreaScope) {
    PeachSafeAreaView* input = static_cast<PeachSafeAreaView*>(view);
    input.runtime = static_cast<PeachInputView*>(_root).runtime;
    if (!CGPointEqualToPoint(input.coreOrigin, origin)) {
      input.coreOrigin = origin;
      [self scheduleSafeAreaInsets:input];
    }
  }
  if (portal) {
    UIView* container = self.portalView(portal, origin);
    [self.gestures attachInput:container];
    if (container) {
      if (view.superview != container) PeachAttachView(container, view);
      if (!CGRectEqualToRect(view.frame, container.bounds)) view.frame = container.bounds;
    }
    const BOOL hidden = fields[kWidth] <= 0 || fields[kHeight] <= 0;
    if (hidden != view.hidden) view.hidden = hidden;
  } else if (!placer || ![placer ownsView:view] || !view.superview) {
    entry.ancestorTranslation = [self translationAcrossElidedParents:model.parent scale:scale];
    const CGRect frame = CGRectMake(fields[kTranslateX] / scale + entry.ancestorTranslation.x,
                                   fields[kTranslateY] / scale + entry.ancestorTranslation.y,
                                   fields[kWidth] / scale, fields[kHeight] / scale);
    if (node->kind == PEACH_NODE_SCROLL) {
      PeachScrollView* scroll = static_cast<PeachScrollView*>(view);
      if ([scroll mount:frame values:*model.scroll
        offset:CGPointMake(node->scroll_x, node->scroll_y) options:scrollOptions])
        _initialScrolls.push_back(scroll);
      if (scroll.contentInsetAdjustmentBehavior != UIScrollViewContentInsetAdjustmentNever)
        PeachTableListDisableSafeAreaIsolationForView(scroll);
    } else {
      // uikit rehosts the source layer during zoom using a centered anchor, and scales a
      // controller's view (the zoom's receding presenter) about its default centered anchor.
      const BOOL uikitAnchored = safeAreaScope || (view && _zoomInteractions[@(node->node)]) ||
        (view && [placer isKindOfClass:PeachZoomContainer.class] && static_cast<PeachZoomContainer*>(placer).isSource);
      CGPoint anchor = uikitAnchored ? CGPointMake(0.5, 0.5) : CGPointZero;
      // a layer animation scales and rotates about the anchor, so a transform motion anchors at
      // the transform-origin; the model transform below is compensated for any anchor.
      double pivot[2];
      if (!uikitAnchored && frame.size.width > 0 && frame.size.height > 0 && [self transformMotion:node->node] &&
          peach_closure_transform_origin(_core, node->node, pivot) == PEACH_OK)
        anchor = CGPointMake(pivot[0] / frame.size.width, pivot[1] / frame.size.height);
      if (!CGPointEqualToPoint(backing.anchorPoint, anchor)) backing.anchorPoint = anchor;
      anchorOffset = CGPointMake(anchor.x * frame.size.width, anchor.y * frame.size.height);
      const CGPoint offset = CGPointMake(node->scroll_x, node->scroll_y);
      const CGRect bounds = {(cssViewport || cssClipLayer) ? CGPointZero : offset, frame.size};
      const CGPoint origin = CGPointMake(frame.origin.x + anchorOffset.x, frame.origin.y + anchorOffset.y);
      if (safeAreaScope) {
        if (!CGPointEqualToPoint(view.center, origin)) view.center = origin;
        if (!CGRectEqualToRect(view.bounds, bounds)) view.bounds = bounds;
      } else {
        if (!CGPointEqualToPoint(position, origin)) backing.position = origin;
        if (!CGRectEqualToRect(priorBounds, bounds)) backing.bounds = bounds;
      }
      const CGRect viewport = {CGPointZero, frame.size};
      if (cssClip || cssClipLayer) {
        // the clip is the padding box itself, so core animation can crop to it without a mask layer.
        const double* border = _core->table->doubles(int((layer - 2) / 2)) + peach_scene::kBorderWidths;
        const CGRect padding = PeachPaddingBox(viewport, border);
        if (cssClip) {
          if (!CGRectEqualToRect(cssClip.bounds, padding)) {
            cssClip.bounds = padding;
            cssClip.center = CGPointMake(CGRectGetMidX(padding), CGRectGetMidY(padding));
          }
        } else {
          const CGPoint center = CGPointMake(CGRectGetMidX(padding), CGRectGetMidY(padding));
          if (!CGRectEqualToRect(cssClipLayer.bounds, padding)) cssClipLayer.bounds = padding;
          if (!CGPointEqualToPoint(cssClipLayer.position, center)) cssClipLayer.position = center;
        }
      }
      [cssScroll mountCSS:viewport values:*model.scroll offset:offset];
    }
    const auto transform = PeachAnchoredTransform(PeachLayerTransform(fields, scale), anchorOffset);
    if (!CATransform3DEqualToTransform(placed, transform)) PeachSetLayerTransform(backing, transform, turnsChildren);
  }
  if (follows) PeachFollowGeometry(backing, _keyboardMotion, position, priorBounds, placed);
  if (NSNumber* tag = scrollOptions[@"tag"]; tag && view.tag != tag.integerValue) view.tag = tag.integerValue;
  id<PeachHitView> hitView = (id<PeachHitView>)view;
  if (hitView.peachHit != node->hit) hitView.peachHit = node->hit;
  const bool containerAccessibility = [container respondsToSelector:@selector(accessibilityView)];
  const bool updatesAccessibility = view && (readsAccessibility || view != previousView ||
    containerAccessibility != entry.containerAccessibility);
  if (updatesAccessibility) {
    entry.containerAccessibility = containerAccessibility;
    if (!readsAccessibility && (revision || textRuns || inTextRuns)) {
      peach_accessibility_read(_core, node->node, &accessibility);
      applyTextRunFlags();
    }
    PeachBoxView* axBox = [view isKindOfClass:PeachBoxView.class] ? static_cast<PeachBoxView*>(view) : nil;
    if (containerAccessibility) {
      if (!axBox || axBox.peachAccessibilityApplied) {
        view.isAccessibilityElement = NO;
        view.accessibilityIdentifier = nil;
        view.accessibilityLabel = nil;
      }
    } else if (axBox && !revision && !textRuns && !inTextRuns) {
      PeachResetBoxAccessibility(axBox);
    } else {
      PeachApplyAccessibility(view, _core, node->node, accessibility, _accessibilityLifetime);
    }
    if (accessibility.flags & (PEACH_ACCESSIBILITY_LIVE_POLITE | PEACH_ACCESSIBILITY_LIVE_ASSERTIVE)) {
      NSNumber* liveKey = @(node->node);
      if (!_liveRegions[liveKey]) _liveRegions[liveKey] = NSNull.null;
    } else if (_liveRegions.count) {
      [_liveRegions removeObjectForKey:@(node->node)];
    }
    if (textRunsChanged) {
      for (int child = _core->table->integers(slot)[peach_scene::kFirstChild]; child >= 0;
           child = _core->table->integers(child)[peach_scene::kNextSibling]) {
        if (_core->table->slot(child).kind != PEACH_NODE_TEXT) continue;
        const uint32_t childLayer = uint32_t(child) * 2 + 2;
        const auto& childEntry = _mounted.layer(childLayer);
        if (!childEntry.handle || childEntry.flat || childEntry.inTextRuns == textRuns) continue;
        LayerModel childModel;
        peach_mount_node childNode;
        if (_tree.model(childLayer, childModel) && peach_layers_node(_core, childLayer, &childNode) == PEACH_OK)
          [self visit:&childNode layer:childLayer model:childModel scale:scale];
      }
    }
  }
  UIBezierPath* ancestorClip = nil;
  const auto placement = peach_paint::projectedPlacement(static_cast<int>((layer - 2) / 2));
  const auto& parent = _mounted.layer(model.parent);
  const BOOL mountsInTree = !portal && !placer &&
      (model.parent == kRootLayer || (parent.handle && !_containers.contains(parent.handle)));
  CGRect projectionClip = CGRectNull;
  if (placement.clips) {
    CGRect viewport = CGRectZero;
    if (!PeachFiniteProjectedClip(placement)) {
      CALayer* host = _root.layer;
      if (!mountsInTree && backing.superlayer) host = backing.superlayer;
      else if (parent.handle) host = parent.childLayer() ?: host;
      viewport = [host convertRect:_root.layer.bounds fromLayer:_root.layer];
    }
    projectionClip = PeachProjectedClipRect(placement, viewport);
  }
  const CGRect treeClip = mountsInTree ? projectionClip : CGRectNull;
  UIBezierPath* treeClipShape = CGRectIsNull(treeClip) ? nil
      : PeachProjectedClipShape(static_cast<int32_t>((layer - 2) / 2), treeClip);
  if (!CGRectEqualToRect(treeClip, entry.projectedClip) ||
      !PeachSameClipShape(treeClipShape, entry.projectedClipShape)) {
    entry.projectedClip = treeClip;
    entry.projectedClipShape = treeClipShape;
    _changedHosts.insert(model.parent);
  }
  if (placement.clips && !mountsInTree) {
    const CGPoint origin = backing.position;
    ancestorClip = [UIBezierPath bezierPathWithRect:CGRectOffset(projectionClip, -origin.x, -origin.y)];
    const CATransform3D transform = backing.transform;
    if (CATransform3DIsAffine(transform))
      [ancestorClip applyTransform:CGAffineTransformInvert(CATransform3DGetAffineTransform(transform))];
    const CGRect bounds = backing.bounds;
    [ancestorClip applyTransform:CGAffineTransformMakeTranslation(
      bounds.origin.x + anchorOffset.x, bounds.origin.y + anchorOffset.y)];
  }
  if ([view isKindOfClass:PeachBoxView.class]) {
    PeachBoxView* box = static_cast<PeachBoxView*>(view);
    if (ancestorClip || box.ancestorClip) box.ancestorClip = ancestorClip;
    if (updatesAccessibility) {
      if (box.accessibilityOrder) box.accessibilityOrder = nil;
      if (accessibility.order_count) {
        __weak PeachMount* owner = self;
        const auto handle = node->node;
        box.accessibilityOrder = ^NSArray* { return [owner accessibilityOrderForNode:handle]; };
      }
    }
  }
  const float opacity = backing.opacity;
  const float nextOpacity = fields[kOpacity];
  if (nextOpacity != opacity) {
    PeachSetMountedOpacity(view, backing, nextOpacity);
    if (follows) PeachFollow(backing, _keyboardMotion, @"opacity", @(opacity - nextOpacity), @0);
  }
  const BOOL doubleSided = model.paint->empty() || model.paint->front() != double(kPaintHideBackfaceItem);
  if (doubleSided != backing.doubleSided) backing.doubleSided = doubleSided;
  BOOL cssBackdrop = NO;
  BOOL cssForeground = NO;
  BOOL clipsBackdrop = NO;
  BOOL decoratesParagraph = NO;
  for (size_t at = 0; at < model.paint->size(); at += 2 + size_t((*model.paint)[at + 1])) {
    const int kind = int((*model.paint)[at]);
    if (kind != kPaintTextItem) decoratesParagraph = YES;
    if (kind == kPaintBackdropItem) cssBackdrop = YES;
    if (kind == kPaintFilterImageItem) cssForeground = YES;
    if (kind == kPaintClipPathItem || kind == kPaintGradientMaskItem ||
        kind == kPaintImageMaskItem || kind == kPaintRasterMaskItem) clipsBackdrop = YES;
  }
  const BOOL groupsBackdrop = cssBackdrop && (fields[kOpacity] < 1 || clipsBackdrop);
  if (cssBackdrop) {
    NSNumber* backdropKey = @(node->node);
    if (!_cssBackdrops[backdropKey]) _cssBackdrops[backdropKey] = [PeachCssBackdropLayer layer];
    PeachCssBackdropLayer* effect = _cssBackdrops[backdropKey];
    effect.groupsContents = groupsBackdrop;
    effect.bounds = backing.bounds;
    static const std::vector<double> empty;
    auto shape = model;
    shape.kind = kGroupLayer;
    shape.paint = &empty;
    PeachApplyLayerStyle(effect, shape, scale, nil, groupsBackdrop ? nil : ancestorClip);
  } else if (_cssBackdrops.count) {
    NSNumber* backdropKey = @(node->node);
    if (CALayer* previous = _cssBackdrops[backdropKey]) {
      [previous removeFromSuperlayer];
      [_cssBackdrops removeObjectForKey:backdropKey];
    }
  }
  std::vector<double> filteredFill;
  if (!hasChildren && !hasAttachment &&
      model.paint->size() >= 12 && (*model.paint)[6] == kPaintFilterFillItem) {
    const double* filtered = model.paint->data() + 8;
    const size_t count = size_t((*model.paint)[7]);
    filteredFill = *model.paint;
    std::copy_n(filtered, 4, filteredFill.begin() + 2);
    const auto item = filteredFill.erase(filteredFill.begin() + 6, filteredFill.begin() + 8 + count);
    if (count == 10)
      filteredFill.insert(item, {kPaintShadowItem, 9, filtered[4], filtered[5], 0,
        0, filtered[6], filtered[7], filtered[8], filtered[9], 0});
    model.paint = &filteredFill;
  }
  if (cssForeground && _cssEffectsViewportDrawn) _cssDeferredForegroundLayers.insert(layer);
  _cssPaintImagesPending = NO;
  const bool canDrawForeground = cssForeground && !_cssEffectsViewportDrawn &&
      [self canCaptureCssForeground:*node model:model layer:layer hasChildren:hasChildren];
  if (cssForeground && _cssPaintImagesPending) _cssForegroundsAwaitingImages.insert(layer);
  const int foregroundSlot = canDrawForeground ? int((layer - 2) / 2) : -1;
  void (^retryForeground)(void) = nil;
  if (canDrawForeground) {
    __weak PeachMount* owner = self;
    retryForeground = ^{
      if (PeachMount* mount = owner) mount->_dirtyCssForegrounds.insert(layer);
    };
  }
  const BOOL foregroundDrawn = PeachApplyCssForeground(backing, _core, foregroundSlot, scale, _gpu, retryForeground);
  if (foregroundDrawn && hasChildren) _cssForegroundGroups.insert(node->node);
  else _cssForegroundGroups.erase(node->node);
  if (foregroundDrawn) {
    static const std::vector<double> empty;
    model.paint = &empty;
    model.kind = kBackingLayer;
  }
  CALayer* contentPaint = [swiftControl contentPaintLayer];
  if (contentPaint) {
    contentPaint.frame = (CGRect){CGPointZero, backing.bounds.size};
    PeachApplyLayerStyle(contentPaint, model, scale, self.images);
    // a native effect applies to the React paint as well as its child views.
    static const std::vector<double> empty;
    model.paint = &empty;
  }
  if (preserveDepth) {
    PeachDepthView* group = static_cast<PeachDepthView*>(view);
    group.depthPaint.position = backing.bounds.origin;
    group.depthPaint.bounds = (CGRect){CGPointZero, backing.bounds.size};
    PeachApplyLayerStyle(group.depthPaint, model, scale, self.images, ancestorClip);
  } else {
    CALayer* scrollClipLayer = cssViewport ? cssViewport.layer : cssClipLayer;
    const double* scrollBorder = scrollClipLayer
      ? _core->table->doubles(int((layer - 2) / 2)) + peach_scene::kBorderWidths : nullptr;
    PeachApplyLayerStyle(backing, model, scale, self.images, ancestorClip, groupsBackdrop,
                        scrollClipLayer, scrollBorder);
  }
  [self cancelEndedMotions:node->node];
  if (_motions.count) {
    for (PeachMotion* motion in _motions[@(node->node)].allValues) [motion mount:backing];
  }
  if (hasAttachment) {
    NSNumber* key = @(node->node);
    if (const auto found = _systemButtons.find(node->node); found != _systemButtons.end() && found->second.state) {
      PeachSystemButton* __strong& button = found->second.view;
      if (!button) {
        button = [PeachSystemButton systemButton];
        [button showState:found->second.state];
      }
      if (button.superview != view) {
        [view insertSubview:button atIndex:0];
        // the content above it may be a layer with no view
        [backing insertSublayer:button.layer atIndex:0];
      }
      if (!CGRectEqualToRect(button.frame, view.bounds)) button.frame = view.bounds;
    }
    OneNativeSwitchView* control = _controls[key];
    if (control) {
      if (control.superview != view) [view addSubview:control];
      if (!CGRectEqualToRect(control.frame, view.bounds)) control.frame = view.bounds;
    }
    OneSwiftHostView* swift = _swiftViews[key];
    UIView* native = _nativeViews[key];
    if (native) {
      if (native.superview != view) {
        [view addSubview:native];
        PeachTableListDisableSafeAreaIsolationForView(native);
      }
      if (!CGRectEqualToRect(native.frame, view.bounds)) native.frame = view.bounds;
      if (native.clipsToBounds) {
        native.layer.cornerRadius = backing.cornerRadius;
        native.layer.cornerCurve = backing.cornerCurve;
      }
    }
#if ONE_GROUP_WEB
    PeachWebView* web = _webViews[key];
    if (web) {
      if (web.superview != view) {
        [view addSubview:web];
        PeachTableListDisableSafeAreaIsolationForView(web);
      }
      if (!CGRectEqualToRect(web.frame, view.bounds)) web.frame = view.bounds;
    }
#endif
    if (_contextMenuInteractions[key]) _dirtyContextMenus.push_back(node->node);
    UIActivityIndicatorView* indicator = _indicators[key];
    if (indicator) {
      if (indicator.superview != view) [view addSubview:indicator];
      if (!CGRectEqualToRect(indicator.frame, view.bounds)) indicator.frame = view.bounds;
    }
    if (swift) {
      if (swift.superview != view) {
        [view addSubview:swift];
        PeachTableListDisableSafeAreaIsolationForView(swift);
      }
      if (!CGRectEqualToRect(swift.frame, view.bounds)) swift.frame = view.bounds;
    }
    UIView* gpu = [_gpu viewForNode:node->node];
    if (gpu) {
      if (gpu.superview != view) [view addSubview:gpu];
      if (!CGRectEqualToRect(gpu.frame, view.bounds)) gpu.frame = view.bounds;
    }
  }
  if (node->kind == PEACH_NODE_VECTOR) peachVectorShow(backing, _core, node->node, backing.bounds.size, scale);
  if (node->kind == PEACH_NODE_IMAGE) {
    if (foregroundDrawn) [_images forget:node->node];
    else [_images show:backing node:node->node];
  }
  if (!view) {
    PeachRefreshGroupOpacity(backing);
    PeachRefreshGroupOpacity(backing.superlayer);
  }
  if (node->kind == PEACH_NODE_TEXT) {
    const peach_text_record* record = nullptr;
    const auto status = peach_text_record_read(_core, node->node, &record);
    if (flat) {
      [_text queuePassiveParagraph:static_cast<PeachPassiveParagraphLayer*>(backing) node:node
          record:record core:_core scale:scale tintColor:_root.tintColor lifetime:_accessibilityLifetime];
      return;
    }
#if !PEACH_PLAIN_IOS
    if (!showsParagraph) {
      if (!view.userInteractionEnabled) view.userInteractionEnabled = YES;
      [_inputs show:view node:node->node];
      if (![view isKindOfClass:PeachBoxView.class] || static_cast<PeachBoxView*>(view).peachAccessibilityApplied) {
        view.isAccessibilityElement = NO;
        view.accessibilityIdentifier = nil;
      }
      if (!updatesAccessibility && revision) peach_accessibility_read(_core, node->node, &accessibility);
      PeachApplyAccessibility([_inputs accessibilityView:node->node], _core, node->node, accessibility, _accessibilityLifetime);
      return;
    }
#endif
    PeachParagraphView* paragraph = entry.paragraph;
    if (updatesAccessibility) {
      const BOOL excluded = (accessibility.flags & PEACH_ACCESSIBILITY_EXCLUDED) != 0;
      paragraph.accessible = !(accessibility.flags & PEACH_ACCESSIBILITY_ELEMENT) && !excluded;
      const BOOL hasBoxIdentifier = ![view isKindOfClass:PeachBoxView.class] ||
          static_cast<PeachBoxView*>(view).peachAccessibilityApplied;
      paragraph.paragraphAccessibilityIdentifier = paragraph.accessible && hasBoxIdentifier ? view.accessibilityIdentifier : nil;
      if (paragraph.accessible && hasBoxIdentifier) view.accessibilityIdentifier = nil;
      if (excluded && !inTextRuns) {
        view.accessibilityTraits |= UIAccessibilityTraitStaticText;
        if (!accessibility.label.len) view.accessibilityLabel = PeachAccessibilityLabel(_core, node->node);
      }
      if (paragraph.accessible && revision)
        paragraph.accessibilityCustomContentBlock = PeachAccessibilityRowContent(_core, node->node, _accessibilityLifetime);
    }
    // a range selection needs no view of the paragraph's own (PeachTextSelection)
    const BOOL selectable = status == PEACH_OK && peach_text_selectable(_core, node->node) == 1;
    if (selectable != paragraph.isSelectable) paragraph.selectable = selectable;
    const BOOL links = [_text showLinksInParagraph:paragraph record:record];
    const BOOL interactive = hasChildren || selectable || links || _gestureNodeSet.contains(node->node);
    if (interactive != view.userInteractionEnabled) view.userInteractionEnabled = interactive;
    const auto& items = *model.paint;
    // a native rectangular fill and paragraph ink already share the same coordinates.
    const bool nativeTextBackground = decoratesParagraph && items.size() == 10 &&
        items[0] == kPaintFillItem && items[1] == 4 && items[6] == kPaintTextItem &&
        model.kind == kBackingLayer && !ancestorClip && !groupsBackdrop && !contentPaint &&
        backing.backgroundColor && !backing.mask && !backing.cornerRadius &&
        backing.opacity == 1 && !preserveDepth;
    if ([paragraph showInlineText:node core:_core decorated:decoratesParagraph && !nativeTextBackground
                          text:_text] || status != PEACH_OK) return;
    [paragraph showDocumentSelection:node->node core:_core];
    const double* insets = record->content_insets;
    const UIEdgeInsets contentInsets = UIEdgeInsetsMake(insets[0], insets[3], insets[2], insets[1]);
    if (!UIEdgeInsetsEqualToEdgeInsets(paragraph.contentInsets, contentInsets)) paragraph.contentInsets = contentInsets;
    [_text queueParagraph:paragraph record:record];
  }
}

- (void)retire:(peach_node)node {
  if (const auto owner = [self inlineInkOwner:peach_layers_id(node)]) [self releaseInlineInk:owner];
  _cssDeferredForegroundLayers.erase(peach_layers_id(node));
  const auto& entry = _mounted[node];
  if (_gpu.hasBackdropShaders && entry.backing && ![_gpu hasShaderForNode:node]) {
    [self markBackdropDirtyInLayer:entry.backing order:nullptr];
  }
  if (_layerBackedImages.erase(node)) [_imageAccessibilityElements removeObjectForKey:@(node)];
  _cssForegroundGroups.erase(node);
  [self cancelEndedMotions:node];
  if (_motions.count) {
    NSNumber* key = @(node);
    for (PeachMotion* motion in _motions[key].allValues) [motion cancel];
    [_motions removeObjectForKey:key];
  }
  UIView* view = entry.view;
  if (CALayer* backing = entry.backing; backing && [_cssCoveredLayers containsObject:backing]) {
    PeachCoverCssFilteredLayer(backing, NO);
    [_cssCoveredLayers removeObject:backing];
  }
  if (_imageZoomNode == node) {
    [_imageZoomMarker setContent:nil];
    _imageZoomMarker = nil;
    _imageZoomNode = 0;
  }
  const BOOL attachment = _attachments.contains(node);
  const int slot = peach_core_impl::slotOf(_core, node);
  const BOOL lives = slot >= 0 && peach_core_impl::live(_core, slot);
  // a control that stays in its frame waits off the screen for its row
  const BOOL waits = lives && _framedAttachments.contains(node);
  BOOL retainsAttachment = waits;
  BOOL owned = NO;
  if (auto* owners = PeachFindNodeObject(_placementOwners, node)) {
    if (view) {
      for (id<PeachContainer> container in owners) {
        if ((owned = [container ownsView:view])) break;
      }
    }
    _placementOwners.erase(node);
  }
  if (entry.pooled) {
    if (view) [static_cast<PeachBoxView*>(view) resetForReuse];
    else {
      PeachResetMountedLayer(entry.backing);
      if (entry.cssClipLayer) PeachResetMountedLayer(entry.cssClipLayer);
    }
  } else if (!owned) {
    [view removeFromSuperview];
    [entry.backing removeFromSuperlayer];
    if (!attachment && [view isMemberOfClass:PeachBoxView.class]) [_pool put:static_cast<PeachBoxView*>(view)];
  }
  if (_liveRegions.count) [_liveRegions removeObjectForKey:@(node)];
  if (_scrollOptions.count) {
    NSNumber* key = @(node);
    if (_onScrollReportRemoved && [_scrollOptions[key][@"reportsOneScroll"] boolValue])
      _onScrollReportRemoved(node);
    [_scrollOptions removeObjectForKey:key];
  }
  if (entry.handle == node && node) {
    const uint32_t layer = peach_layers_id(node);
    if (_projectionHosts.count) {
      NSNumber* parentId = @(layer);
      for (UIView* clippingHost in _projectionHosts[parentId]) [clippingHost removeFromSuperview];
      [_projectionHosts removeObjectForKey:parentId];
    }
    if (!entry.pooled) {
      [entry.cssClip removeFromSuperview];
      [entry.cssClipLayer removeFromSuperlayer];
    }
    if (entry.cssScroll) {
      [entry.cssScroll removeFromSuperview];
    }
    auto& retired = _mounted.slot(layer);
    [self setMountedView:nil forEntry:retired];
    retired = MountedNode{};
  }
  [_text forget:node];
  [_images forget:node];
  if (!attachment) [self releaseBoundStyles:node];
#if !PEACH_PLAIN_IOS
  [_inputs forget:node];
#endif
  if (attachment && !waits) {
    NSNumber* key = @(node);
    [_controls[key] removeFromSuperview];
    [_controls removeObjectForKey:key];
    const auto systemButton = _systemButtons.find(node);
    const BOOL drawsButton = systemButton != _systemButtons.end() && systemButton->second.state;
    if (drawsButton) [systemButton->second.view removeFromSuperview];
    [_indicators[key] stopAnimating];
    [_indicators[key] removeFromSuperview];
    [_indicators removeObjectForKey:key];
#if ONE_GROUP_WEB
    [self releaseWebView:node];
#endif
    [_swiftViews[key] dropHeldProps];
    [_swiftViews[key] removeFromSuperview];
    [_swiftViews removeObjectForKey:key];
    [_nativeViews[key] removeFromSuperview];
    [_nativeViews removeObjectForKey:key];
    [_measurers removeObjectForKey:key];
    [_nativeHandles[key] publish:nil];
    [_nativeHandles removeObjectForKey:key];
    PeachSafeAreaScope* safeArea = _safeAreas[key];
    id<PeachContainer> container = PeachFindNodeObject(_containers, node);
    PeachContextMenu* contextMenu = _contextMenuInteractions[key];
    const BOOL canUnmount = [container respondsToSelector:@selector(unmount)];
    if (safeArea || canUnmount || contextMenu || drawsButton || _portalNames.contains(node) ||
        [_gpu holdsNode:node])
      retainsAttachment = lives;
    if (!retainsAttachment) {
      _portalNames.erase(node);
      [_zoomInteractions[key] setContent:nil];
      [_zoomInteractions removeObjectForKey:key];
    }
    if (retainsAttachment) [contextMenu unmount];
    else if (contextMenu) {
      [contextMenu detach];
      [_contextMenuInteractions removeObjectForKey:key];
    }
    if (!retainsAttachment) {
      [safeArea close];
      [_safeAreas removeObjectForKey:key];
      [self releaseBoundStyles:node];
    }
    if (canUnmount && retainsAttachment) {
      [container unmount];
    } else {
      [container detach];
      _containers.erase(node);
      _controlChanges.erase(node);
      peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::placement, false);
      [_cssColoredControls removeObject:key];
      [_cssTextControls removeObject:key];
    }
    UIToolTipInteraction* tooltip = _tooltips[key];
    if (tooltip) {
      [tooltip.view removeInteraction:tooltip];
      [_tooltips removeObjectForKey:key];
    }
  }
  if (_safeAreaConsumerNodes.contains(node)) [self refreshSafeAreaConsumer:node];
  _safeAreaSubtreeCacheValid = NO;
  // gpu setup can fail after allocating a view but before registering the attachment.
  if (retainsAttachment) {
    [_gpu unmountNode:node];
    _retainedAttachments.insert(node);
  } else {
    [_gpu removeNode:node];
    _retainedAttachments.erase(node);
    [self unframeNode:node];
    if (_attachments.erase(node))
      peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::attachment, false);
    peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::capture, false);
  }
  if (_cssBackdrops.count) {
    NSNumber* key = @(node);
    [_cssBackdrops[key] removeFromSuperlayer];
    [_cssBackdrops removeObjectForKey:key];
  }
  _dirtyAttachments.erase(node);
}

- (bool)collectRowLayer:(uint32_t)id into:(MountRow&)row retiring:(const std::vector<bool>*)retiring {
  if (row.layers.size() >= 64) return false;
  if (retiring && (id / 2 >= retiring->size() || !(*retiring)[id / 2])) return false;
  LayerModel model;
  if (!_tree.model(id, model)) return false;
  const auto& entry = _mounted.layer(id);
  if (!entry.handle || entry.clipsInParent || (entry.kind != PEACH_NODE_BOX &&
      entry.kind != PEACH_NODE_TEXT && entry.kind != PEACH_NODE_IMAGE)) return false;
  const bool clips = !model.scroll->empty();
  if (entry.cssScroll || (clips && (uint32_t((*model.scroll)[kScrollFlags]) & kScrollEnabled))) return false;
  // incoming gesture peers bind after the new backing is placed.
  if (_attachments.contains(entry.handle) || (retiring && _gestureNodeSet.contains(entry.handle)) ||
      PeachFindNodeObject(_placementOwners, entry.handle).count ||
      _portalNames.contains(entry.handle)) return false;
  bool clipView = clips && !entry.clipsOwnBounds;
  if (clips && !retiring) {
    LayerModel paint;
    if (model.kind == kGroupLayer && _tree.model(id + 1, paint)) model.paint = paint.paint;
    clipView = !PeachCanClipBoxInPlace(model, _core, int((id - 2) / 2));
  }
  if (retiring) {
    UIView* view = entry.view;
    if (!entry.backing || clipView != (entry.flat ? entry.cssClipLayer != nil : entry.cssClip != nil) || view.isFirstResponder || view.isFocused ||
        view.gestureRecognizers.count || view.interactions.count)
      return false;
    if (entry.kind == PEACH_NODE_TEXT ? !entry.flat && !entry.paragraph :
        view && ![view isMemberOfClass:PeachBoxView.class])
      return false;
  } else {
    if (entry.backing) return false;
#if !PEACH_PLAIN_IOS
    if (entry.kind == PEACH_NODE_TEXT && [_inputs holds:entry.handle]) return false;
#endif
    if (entry.kind == PEACH_NODE_BOX && model.children->size() > (model.kind == kGroupLayer ? 1 : 0) &&
        peach_core_impl::transformStylePreservesDepth(_core, int((id - 2) / 2))) return false;
  }
  const auto children = model.children->size() - (model.kind == kGroupLayer ? 1 : 0);
  if (children >= 64) return false;
  row.layers.push_back({id, clipView});
  row.shape.push_back(uint8_t(entry.kind) * 4 + 2 * clipView + entry.flat);
  const auto childCount = row.shape.size();
  row.shape.push_back(0);
  std::vector<uint32_t> expanded;
  for (const auto child : _mounted.placedLayers(_tree, *model.children, expanded)) {
    if (child & 1u) continue;
    if (![self collectRowLayer:child into:row retiring:retiring]) return false;
    ++row.shape[childCount];
  }
  return true;
}

- (bool)scrollsNatively:(int)slot model:(const LayerModel&)model {
  if (model.scroll->empty()) return false;
  const auto node = _core->table->handle(slot);
  const auto* doubles = _core->table->doubles(slot);
  return (uint32_t((*model.scroll)[kScrollFlags]) & kScrollEnabled) ||
      doubles[peach_scene::kScrollX] != 0 || doubles[peach_scene::kScrollY] != 0 ||
      std::ranges::any_of(_scrollCommands, [&](const auto& pending) { return pending.command.node == node; });
}

- (void)classifyLayer:(uint32_t)id changed:(const std::vector<PeachLayerUpdate>&)changed {
  if (id >= _classifyStamp.size()) _classifyStamp.resize(id + 1, 0);
  if (_classifyStamp[id] == _classifyPass) return;
  _classifyStamp[id] = _classifyPass;
  LayerModel model;
  if (!_tree.model(id, model)) return;
  const int slot = (id - 2) / 2;
  const auto node = _core->table->handle(slot);
  auto& entry = _mounted.slot(id);
  if (entry.handle && entry.handle != node) [self retire:entry.handle];
  entry.handle = node;
  entry.kind = _core->table->slot(slot).kind;
  entry.row = _core->cold[slot].listRow;
  entry.clipsInParent = peach_paint::projectedPlacement(slot).clips;
  entry.flat = false;
  entry.elided = false;
  entry.promotesChildren = false;
  if (!_cssTransitionNamed.empty() && _cssTransitionNamed.contains(node)) return;
  const bool box = entry.kind == PEACH_NODE_BOX;
  const bool text = entry.kind == PEACH_NODE_TEXT;
  const bool passiveLeaf = PeachMayHavePassiveLeafBacking(entry.kind);
  if (!box && !text && !passiveLeaf) return;
  LayerModel paintModel;
  if (model.kind == kGroupLayer && _tree.model(id + 1, paintModel)) model.paint = paintModel.paint;
  if (!model.scroll->empty() && (passiveLeaf || [self scrollsNatively:slot model:model])) return;
  const int parent = _core->table->integers(slot)[peach_scene::kParent];
  if (parent < 0) return;
  const auto hasChildren = model.children->size() > (model.kind == kGroupLayer ? 1 : 0);
  if (passiveLeaf && hasChildren) return;
  if (hasChildren && peach_core_impl::transformStylePreservesDepth(_core, slot)) return;
  if (peach_core_impl::layersNeedInputView(_core, slot)) return;
  const auto bindingIndex = uint32_t(node);
  const auto* values = _core->values;
  if (_attachments.contains(node) || _gestureNodeSet.contains(node) ||
      _safeAreaConsumerNodes.contains(node) || _core->cold[slot].hasMotions() ||
      (values && bindingIndex < values->bindings.size() && !values->bindings[bindingIndex].empty()) ||
      PeachHasDictNode(_motions, node) || _portalNames.contains(node) ||
      PeachFindNodeObject(_placementOwners, node).count) return;

  const auto parentNode = _core->table->handle(parent);
  if (_containers.contains(parentNode)) return;
  const auto mountedParent = _mounted.layer(model.parent).handle;
  if (mountedParent && mountedParent != parentNode && _containers.contains(mountedParent)) return;
  if (text) {
    if (_accessibilityClientAttached || hasChildren || peach_core_impl::textFadeActive(_core, node) ||
        model.paint->size() != 4 || model.paint->front() != kPaintTextItem) return;
#if !PEACH_PLAIN_IOS
    if ([_inputs holds:node]) return;
#endif
    if (peach_text_selectable(_core, node) == 1) return;
    const peach_text_record* record = nullptr;
    if (!_core->textLinks.empty() && peach_text_record_read(_core, node, &record) == PEACH_OK &&
        PeachTextHasLinks(_core, record)) return;
  }
  const bool childlessBox = box && _core->table->integers(slot)[peach_scene::kFirstChild] < 0;
  if (!childlessBox && peach_core_impl::accessibilityTextRuns(_core, slot)) return;
  const bool ownsAccessibilityGroup = !childlessBox;
  if (entry.accessibilityRevision != _core->cold[slot].accessibilityRevision()) {
    peach_accessibility_record accessibility{};
    peach_accessibility_read(_core, node, &accessibility);
    if (PeachNeedsAccessibilityView(accessibility, passiveLeaf || childlessBox) ||
        (ownsAccessibilityGroup && (accessibility.flags & PEACH_ACCESSIBILITY_GROUP))) return;
  } else if ((entry.accessibilityView && !(childlessBox && entry.accessibilityOnlyHides)) || (ownsAccessibilityGroup && entry.accessibilityGroup)) return;
  const auto hit = peach_core_impl::hitStyle(_core, slot).mount;
  const bool paintlessBox = box && !entry.row && !entry.clipsInParent &&
      model.kind == kBackingLayer && model.paint->empty() && model.fields[kOpacity] == 1 &&
      !_core->cold[slot].hasTransform &&
      CATransform3DIsIdentity(PeachLayerTransform(model.fields, 1)) &&
      (size_t(slot) >= peach_paint::paintNodeFacts.size() || !peach_paint::paintNodeFacts[slot].cssBlendIsolation);
  if (paintlessBox && !hasChildren && (!(hit & PEACH_MOUNT_HIT_SELF) ||
      model.fields[kWidth] <= 0 || model.fields[kHeight] <= 0)) {
    entry.flat = entry.elided = true;
    return;
  }
  const bool canPromote = paintlessBox && hasChildren && (hit & PEACH_MOUNT_HIT_CHILDREN);
  bool childrenAreFlat = true;
  for (uint32_t child : *model.children) {
    if (child & 1u) continue;
    if (child / 2 < changed.size() && changed[child / 2] != PeachLayerUpdate::Unchanged)
      [self classifyLayer:child changed:changed];
    const auto& descendant = _mounted.layer(child);
    if (!descendant.flat || descendant.clipsInParent) {
      if (!canPromote) return;
      childrenAreFlat = false;
    }
  }
  entry.flat = childrenAreFlat;
  // the element that paints this one holds its children and takes the touches between them.
  LayerModel hostModel;
  const int host = model.parent > kFrameLayer && model.parent != kDetachedParent ? int((model.parent - 2) / 2) : -1;
  const bool canHostVirtualHits = !childrenAreFlat && host >= 0 && _tree.model(model.parent, hostModel) &&
      _core->table->slot(host).kind == PEACH_NODE_BOX && !_attachments.contains(_core->table->handle(host)) &&
      !_mounted.layer(model.parent).cssScroll && ![self scrollsNatively:host model:hostModel] &&
      !peach_core_impl::transformStylePreservesDepth(_core, host);
  if (canPromote && (childrenAreFlat || canHostVirtualHits) &&
      !peach_core_impl::transformStylePreservesDepth(_core, parent)) {
    std::vector<uint32_t> children;
    if (std::ranges::none_of(_mounted.placedLayers(_tree, *model.children, children),
        [&](uint32_t child) { return _mounted.layer(child).clipsInParent; }))
      entry.elided = entry.promotesChildren = true;
  }
}

- (UIView*)hitLayerChildren:(const std::vector<uint32_t>&)children host:(UIView*)host
                     point:(CGPoint)point translation:(CGPoint)translation scale:(CGFloat)scale
                     event:(UIEvent*)event {
  for (auto it = children.rbegin(); it != children.rend(); ++it) {
    const uint32_t child = *it;
    const auto& entry = _mounted.layer(child);
    if (!entry.handle) continue;
    if (entry.promotesChildren && !entry.flat) {
      LayerModel model;
      if (!_tree.model(child, model)) continue;
      const CGPoint childOrigin = CGPointMake(translation.x + model.fields[kTranslateX] / scale,
                                              translation.y + model.fields[kTranslateY] / scale);
      if (UIView* hit = [self hitLayerChildren:*model.children host:host point:point
                                  translation:childOrigin scale:scale event:event])
        return hit;
      const CGRect bounds = CGRectMake(childOrigin.x, childOrigin.y, model.fields[kWidth] / scale, model.fields[kHeight] / scale);
      if (CGRectContainsPoint(bounds, point) &&
          (peach_core_impl::hitStyle(_core, int((child - 2) / 2)).mount & PEACH_MOUNT_HIT_SELF))
        return host;
    } else if (!entry.elided) {
      UIView* view = entry.view;
      if (!CGRectIsNull(entry.projectedClip) && view.superview.superview == host) view = view.superview;
      if (view.superview == host)
        if (UIView* hit = [view hitTest:[view convertPoint:point fromView:host] withEvent:event]) return hit;
    }
  }
  return nil;
}

- (void)mountLayer:(uint32_t)id model:(const LayerModel&)model
     changedParents:(const std::unordered_set<uint32_t>&)parents scale:(double)scale {
  if (std::exchange(_mountVisited[id], 1)) return;
  if (!_mounted.layer(id).handle) return;
  auto& entry = _mounted.slot(id);
  if (entry.promotesChildren || entry.placedAsWrapper) {
    const CGPoint translation = entry.promotesChildren
      ? CGPointMake(model.fields[kTranslateX] / scale, model.fields[kTranslateY] / scale) : CGPointZero;
    if (entry.placedAsWrapper != entry.promotesChildren ||
        !CGPointEqualToPoint(translation, entry.promotedTranslation)) {
      _shiftedWrapperHosts.insert([self placementHost:model.parent]);
      if (!entry.promotesChildren) {
        _restoredWrapperHost = true;
        _shiftedWrapperHosts.insert(id);
      }
    }
    entry.promotedTranslation = translation;
    entry.placedAsWrapper = entry.promotesChildren;
  }
  if (entry.elided) {
    if (entry.backing) {
      if ([_cssCoveredLayers containsObject:entry.backing]) {
        PeachCoverCssFilteredLayer(entry.backing, NO);
        [_cssCoveredLayers removeObject:entry.backing];
      }
      _wrappersToDetach.emplace_back(entry.view, entry.backing);
      [self setMountedView:nil forEntry:entry];
      entry.backing = nil;
      entry.cssClip = nil;
      entry.cssClipLayer = nil;
      if (entry.cssScroll) {
        entry.cssScroll = nil;
        _viewsMutated = YES;
      }
      entry.clipsOwnBounds = false;
      _cssForegroundGroups.erase(entry.handle);
      _changedHosts.insert(model.parent);
    }
    return;
  }
  if (model.parent != kDetachedParent && model.parent > kFrameLayer && !_mountVisited[model.parent]) {
    const auto change = _layerChanges[model.parent / 2];
    if (change != PeachLayerUpdate::Unchanged || parents.contains(model.parent) || !_mounted.layer(model.parent).handle) {
      LayerModel parent;
      if (_tree.model(model.parent, parent))
        [self mountLayer:model.parent model:parent changedParents:parents scale:scale];
    }
  }
  const auto update = _layerChanges[id / 2];
  if (update == PeachLayerUpdate::Descendant && entry.kind == PEACH_NODE_BOX && entry.backing &&
      !entry.pooled && entry.flat == (entry.view == nil) && !entry.clipsInParent &&
      CGRectIsNull(entry.projectedClip) && !entry.relatedAccessibility && !entry.cssClip && !entry.cssClipLayer && !entry.cssScroll &&
      entry.textRuns == peach_core_impl::accessibilityTextRuns(_core, int((id - 2) / 2)) &&
      model.kind == kBackingLayer && model.paint->empty() && model.scroll->empty() &&
      !_keyboardMotion && !_cssEffectsViewportDrawn && _cssForegroundGroups.empty()) {
    if (!_attachments.contains(entry.handle) && !_gestureNodeSet.contains(entry.handle) &&
        !PeachHasDictNode(_motions, entry.handle) &&
        !PeachFindNodeObject(_placementOwners, entry.handle).count &&
        (_cssTransitionNamed.empty() || !_cssTransitionNamed.contains(entry.handle)) &&
        !_containers.contains(_mounted.layer(model.parent).handle) &&
        (!_cssCoveredLayers.count || ![_cssCoveredLayers containsObject:entry.backing])) return;
  }
  if (update == PeachLayerUpdate::Geometry && model.kind == kBackingLayer &&
      model.scroll->empty() && !_keyboardMotion && !_cssEffectsViewportDrawn &&
      _cssForegroundGroups.empty()) {
    const auto* fields = model.fields;
    const auto& paint = *model.paint;
    if (entry.kind == PEACH_NODE_BOX && entry.backing && !entry.pooled && entry.flat == (entry.view == nil) &&
        !entry.clipsInParent && CGRectIsNull(entry.projectedClip) && !entry.relatedAccessibility &&
        !entry.cssClip && !entry.cssClipLayer && !entry.cssScroll && fields[kWidth] > 0 && fields[kHeight] > 0 &&
        fields[kRadius] <= 0 && fields[kCornerRadii] <= 0 && fields[kCornerRadii + 1] <= 0 &&
        fields[kCornerRadii + 2] <= 0 && !fields[kContinuous] &&
        (paint.empty() || (paint.size() == 6 && paint.front() == kPaintFillItem))) {
      CALayer* backing = entry.backing;
      if (!_attachments.contains(entry.handle) && !PeachHasDictNode(_motions, entry.handle) &&
          !PeachFindNodeObject(_placementOwners, entry.handle).count &&
          !_containers.contains(_mounted.layer(model.parent).handle) &&
          CGPointEqualToPoint(backing.anchorPoint, CGPointZero) &&
          (!_cssCoveredLayers.count || ![_cssCoveredLayers containsObject:backing])) {
        entry.ancestorTranslation = [self translationAcrossElidedParents:model.parent scale:scale];
        const CGPoint position = CGPointMake(fields[kTranslateX] / scale + entry.ancestorTranslation.x,
                                            fields[kTranslateY] / scale + entry.ancestorTranslation.y);
        const CGRect previous = backing.bounds;
        const CGRect bounds = {previous.origin, CGSizeMake(fields[kWidth] / scale, fields[kHeight] / scale)};
        if (!CGPointEqualToPoint(backing.position, position)) backing.position = position;
        if (!CGRectEqualToRect(previous, bounds)) backing.bounds = bounds;
        return;
      }
    }
  }
  peach_mount_node node;
  if (peach_layers_node(_core, id, &node) == PEACH_OK) [self visit:&node layer:id model:model scale:scale];
}

- (void)drawCssBackdrops {
  peach_core_impl::layersObserveNativeScroll(_core, _cssBackdrops.count, _virtualViews.count);
  if (!_cssBackdrops.count) return;
  const CGFloat scale = self.window.screen.scale;
  if (!scale) return;
  const auto pixelScale = CGAffineTransformMakeScale(scale, scale);
  PeachDisableActionsScope noActions;
  for (NSNumber* key in _cssBackdrops) {
    CALayer* layer = _mounted[key.unsignedLongLongValue].backing;
    PeachCssBackdropLayer* effect = _cssBackdrops[key];
    CGRect rect = [_root.layer convertRect:layer.bounds fromLayer:layer];
    const CGRect visible = CGRectIntersection(_root.bounds, rect);
    BOOL represented = !_cssEffectsViewportDrawn && layer.superlayer != nil &&
        layer.opacity > 0 && !CGRectIsEmpty(visible);
    for (const peach_node native : _attachments) {
      if (!represented) break;
      if (![self drawsNatively:native]) continue;
      CALayer* attached = _mounted[native].backing;
      if (attached.superlayer && CGRectIntersectsRect(visible, [_root.layer convertRect:attached.bounds fromLayer:attached]))
        represented = NO;
    }
    const CGRect crop = CGRectIntegral(CGRectApplyAffineTransform(visible, pixelScale));
    if (!represented || !PeachApplyCssBackdrop(effect.pixels, _core,
        int((peach_layers_id(key.unsignedLongLongValue) - 2) / 2),
        crop, effect->capture)) {
      effect->capture = {};
      effect.pixels.contents = nil;
      [effect removeFromSuperlayer];
      continue;
    }
    effect.bounds = layer.bounds;
    if (effect.groupsContents) {
      effect.anchorPoint = CGPointZero;
      effect.position = layer.bounds.origin;
      effect.transform = CATransform3DIdentity;
      [layer insertSublayer:effect atIndex:0];
    } else {
      effect.anchorPoint = layer.anchorPoint;
      effect.position = layer.position;
      effect.transform = layer.transform;
      [layer.superlayer insertSublayer:effect below:layer];
    }
    // the capture already contains the transformed backdrop in screen pixels.
    const auto cropPoints = CGRectApplyAffineTransform(crop, CGAffineTransformMakeScale(1 / scale, 1 / scale));
    const auto origin = [effect convertPoint:cropPoints.origin fromLayer:_root.layer];
    const auto right = [effect convertPoint:CGPointMake(CGRectGetMaxX(cropPoints), cropPoints.origin.y)
                                  fromLayer:_root.layer];
    const auto bottom = [effect convertPoint:CGPointMake(cropPoints.origin.x, CGRectGetMaxY(cropPoints))
                                   fromLayer:_root.layer];
    const auto size = cropPoints.size;
    CALayer* pixels = effect.pixels;
    pixels.bounds = CGRectMake(0, 0, size.width, size.height);
    pixels.position = origin;
    pixels.contentsScale = scale;
    pixels.affineTransform = CGAffineTransformMake(
        (right.x - origin.x) / size.width, (right.y - origin.y) / size.width,
        (bottom.x - origin.x) / size.height, (bottom.y - origin.y) / size.height, 0, 0);
  }
}

- (NSUInteger)registeredContainerCount { return _containers.size(); }

- (BOOL)detachedCssBatchMember:(uint32_t)layer {
  return !_cssBatchLayers.empty() && layer != _cssBatchLayers.back() &&
      layer / 2 < _cssBatchMembership.size() && _cssBatchMembership[layer / 2];
}

- (BOOL)appendChildren:(std::span<const uint32_t>)children
               toHost:(UIView*)host
         trailingClip:(UIView*)clipHost {
  UIView* destination = host;
  CALayer* target = host.layer;
  NSArray<CALayer*>* mountedLayers = target.sublayers;
  NSUInteger mountedLayerCount = mountedLayers.count - [_gpu isBatchedCssViewport:mountedLayers.lastObject];
  NSArray<UIView*>* mountedViews = host.subviews;
  const CGRect clipBounds = clipHost ? clipHost.frame : CGRectNull;
  if (clipHost && (!mountedLayerCount || mountedLayers[mountedLayerCount - 1] != clipHost.layer ||
                   mountedViews.lastObject != clipHost))
    return NO;
  NSUInteger layerIndex = NSNotFound, viewIndex = NSNotFound;
  struct Child { UIView* view; CALayer* layer; };
  std::vector<Child> additions;
  CALayer* preceding = nil;
  for (uint32_t child : children) {
    if (_preparingListRows.contains(child)) continue;
    if (host == _root && [self detachedCssBatchMember:child]) continue;
    const auto& entry = _mounted.layer(child);
    CALayer* layer = entry.backing;
    if (!layer || _portalNames.contains(entry.handle)) continue;
    if (!CGRectIsNull(entry.projectedClip)) {
      if (!clipHost || !CGRectEqualToRect(entry.projectedClip, clipBounds) || entry.projectedClipShape)
        return NO;
      if (destination == host) {
        if (!additions.empty() ||
            (layerIndex != NSNotFound && layerIndex != mountedLayerCount - 1) ||
            (viewIndex != NSNotFound && viewIndex != mountedViews.count - 1)) return NO;
        destination = clipHost;
        target = clipHost.layer;
        mountedLayers = target.sublayers;
        mountedLayerCount = mountedLayers.count;
        mountedViews = clipHost.subviews;
        layerIndex = viewIndex = NSNotFound;
        preceding = nil;
      }
    } else if (destination == clipHost) {
      return NO;
    }
    UIView* view = entry.view;
    if (layer.superlayer != target) {
      if (view && (view.superview == destination || view.layer != layer)) return NO;
      additions.push_back({view, layer});
      continue;
    }
    if (!additions.empty()) return NO;
    if (layerIndex == NSNotFound) layerIndex = [mountedLayers indexOfObjectIdenticalTo:layer];
    if (layerIndex >= mountedLayerCount || mountedLayers[layerIndex++] != layer) return NO;
    if (view) {
      if (viewIndex == NSNotFound) viewIndex = [mountedViews indexOfObjectIdenticalTo:view];
      if (viewIndex >= mountedViews.count || mountedViews[viewIndex++] != view) return NO;
    }
    preceding = layer;
  }
  if ((clipHost && destination != clipHost) ||
      (layerIndex != NSNotFound && layerIndex != mountedLayerCount) ||
      (viewIndex != NSNotFound && viewIndex != mountedViews.count)) return NO;

  for (const auto& child : additions) {
    if (child.view) {
      PeachAttachView(destination, child.view);
      if (preceding) [target insertSublayer:child.layer above:preceding];
      else [target addSublayer:child.layer];
    } else [target addSublayer:child.layer];
    preceding = child.layer;
  }
  return YES;
}

- (peach_status)update:(peach_core*)core surface:(peach_surface)surface reason:(const char*)reason {
  // a pass owns its change set, classification and visit marks, and uikit layout it triggers
  // (a keyboard guide moving as focus leaves) can ask for a mount mid-pass. that request runs
  // after the pass, still inside the caller's animation, so the keyboard motion goes with it.
  if (_updating) {
    _nestedUpdate = YES;
    if (_keyboardMotion) _nestedKeyboardMotion = _keyboardMotion;
    return PEACH_OK;
  }
  constexpr double kListPreparationCutoff = 0.002;
  const double listDeadline = CACurrentMediaTime() + kListPreparationCutoff;
  PeachDiagnosticSpan span(PeachDiagnosticKind::Mount, 0, std::exchange(_diagnosticReactMountBatch, 0));
  const auto shader = std::exchange(_pendingShaderRequest, 0);
  span.setMountDriver(shader ? "shader requested a frame" : reason, shader);
  _boundStyleChanged = NO;
  _nestedUpdate = NO;
  auto status = [self updatePass:core surface:surface listDeadline:listDeadline];
  if (status != PEACH_OK) return status;
  const bool rowApproaching = std::ranges::any_of(_preparingListRows, [](const auto& entry) {
    const auto& pending = entry.second;
    PeachTableList* table = pending.table;
    return table ? ![table canPrepareRowOffscreen:pending.row]
                 : !PeachScrollCanPrepareListRow(pending.scroll, pending.extent, pending.scroll.bounds);
  });
  // composition can change the measured viewport before the run loop presents.
  if (_boundStyleChanged || rowApproaching) status = [self updatePass:core surface:surface listDeadline:listDeadline];
  CAPropertyAnimation* const motion = _keyboardMotion;
  while (status == PEACH_OK && std::exchange(_nestedUpdate, NO)) {
    _keyboardMotion = std::exchange(_nestedKeyboardMotion, nil) ?: motion;
    status = [self updatePass:core surface:surface listDeadline:listDeadline];
  }
  _keyboardMotion = motion;
  _nestedKeyboardMotion = nil;
  [self applyControlChanges:NO];
  return status;
}

- (peach_status)updatePass:(peach_core*)core surface:(peach_surface)surface
             listDeadline:(double)listDeadline {
  NSAssert(NSThread.isMainThread, @"mounting must run on main");
  struct Updating {
    BOOL& flag;
    const BOOL previous = std::exchange(flag, YES);
    ~Updating() { flag = previous; }
  } updating{_updating};
  _hasUnappliedPush = NO;
  _viewsMutated = NO;
  _core = core; _surface = surface;
  peach_core_impl::layersSetAccessibilityClient(core, surface, _accessibilityClientAttached);
  [self updateVirtualViews];
  [self.gestures attachInput:_root];
  _gestureNodesRevision = [self.gestures gestureNodesSince:_gestureNodesRevision
                                                      visit:^(peach_node node, BOOL member) {
    if (member ? self->_gestureNodeSet.insert(node).second : self->_gestureNodeSet.erase(node) > 0)
      self->_dirtyAttachments.insert(node);
  }];
  struct Changes {
    PeachMount* owner;
    std::vector<PeachLayerUpdate>& kinds;
    std::vector<uint32_t>& nodes;
    std::unordered_set<uint32_t> parents;
    std::unordered_map<uint32_t, uint32_t> parentRowAdds;
    std::vector<uint32_t> detachedRoots;
    std::vector<MountRow> retiredRows;
    std::vector<uint32_t> createdRows;
    std::vector<uint32_t> preparingBackings;
    std::vector<uint32_t> rasterizingRows;
    std::vector<peach_node> publishingRasters;
    std::vector<uint32_t> publishingParents;
    bool anyNonPaint = false;
    bool valid = true;

    PeachLayerUpdate& kind(uint32_t layer) {
      const size_t slot = layer / 2;
      if (slot >= kinds.size()) kinds.resize(std::max(slot + 1, kinds.size() * 2));
      return kinds[slot];
    }

    void full(uint32_t layer) {
      auto& entry = kind(layer);
      if (entry == PeachLayerUpdate::Unchanged) nodes.push_back(layer);
      entry = PeachLayerUpdate::Full;
    }
  };
  for (uint32_t layer : _changedLayers) _layerChanges[layer / 2] = PeachLayerUpdate::Unchanged;
  _changedLayers.clear();
  Changes changes{self, _layerChanges, _changedLayers};
#ifndef PEACH_NO_CSS_CASCADE
  const auto uiColor = [](const double* rgba) {
    return [UIColor colorWithRed:rgba[0] green:rgba[1] blue:rgba[2] alpha:rgba[3]];
  };
  const uint64_t cssGeneration = peach_css_generation(core);
  const bool cssMoved = _cssControlsConfigured || cssGeneration != _cssGeneration;
  _cssControlsConfigured = NO;
  _cssGeneration = cssGeneration;
  if (cssMoved) [self updateSystemButtons];
  if (cssMoved) for (NSNumber* key in _cssTextControls.allObjects) {
    const peach_node node = key.unsignedLongLongValue;
    peach_css_text_style style;
    if (!peach_node_css_text_style(core, node, &style)) continue;
    if ([PeachFindNodeObject(_containers, node) applyTextStyleWithFontSize:MAX(style.font_size, 0.01)
        color:uiColor(style.color) caret:style.has_caret ? uiColor(style.caret) : nil
        placeholder:style.has_placeholder ? uiColor(style.placeholder) : nil alignment:PeachTextAlignment(style.text_align)])
      peach_leaf_invalidate(core, node);
  }
#endif
  const auto status = peach_layers_read(core, surface, [](void* user, const double* ops, size_t count) {
    auto& changes = *static_cast<Changes*>(user);
    PeachMount* owner = changes.owner;
    std::vector<bool> destroyed;
    std::vector<uint32_t> retiredRows;
    for (size_t at = 0; at < count;) {
      const int op = int(ops[at]);
      const uint32_t id = uint32_t(ops[at + 1]);
      if (op != kOpPaint && op != kOpSurface) changes.anyNonPaint = true;
      LayerModel old;
      bool reorders = false;
      if (op == kOpParent || op == kOpDestroy) {
        const bool existed = owner->_tree.model(id, old);
        if (existed && old.parent != kDetachedParent) {
          changes.parents.insert(old.parent);
          changes.parentRowAdds.erase(old.parent);
        }
        if (op == kOpParent && ops[at + 2] != kNoParent) {
          const auto parent = uint32_t(ops[at + 2]);
          const bool first = changes.parents.insert(parent).second;
          if (first && !existed && id > kFrameLayer && !(id & 1u) &&
              owner->_core->cold[(id - 2) / 2].listRow)
            changes.parentRowAdds.emplace(parent, id);
          else if (!first)
            changes.parentRowAdds.erase(parent);
        } else if (op == kOpParent && existed && id > kFrameLayer && !(id & 1u)) {
          changes.detachedRoots.push_back(id);
        }
        reorders = op == kOpParent && existed && old.parent == ops[at + 2];
      }
      if (op != kOpSurface && !reorders) {
        using Update = PeachLayerUpdate;
        const uint32_t layer = id & ~uint32_t(1);
        auto& kind = changes.kind(layer);
        const bool first = kind == Update::Unchanged;
        auto update = Update::Full;
        if (id == layer && (op == kOpSet || op == kOpSetRange)) {
          const int field = int(ops[at + 2]);
          const int count = op == kOpSet ? 1 : int(ops[at + 3]);
          if ((field == kOpacity && count == 1) || (field >= kMatrix && field + count <= kMatrix + 16))
            update = Update::Placement;
          // a single width write can carry metadata and must visit the backing.
          else if ((field >= kTranslateX && field + count <= kTranslateY + 1) ||
                   (field == kWidth && count == 2) || (field == kHeight && count == 1))
            update = Update::Geometry;
        } else if (op == kOpPaint) {
          const auto length = size_t(ops[at + 2]);
          if (first && id == layer && length == 4 && ops[at + 3] == kPaintTextItem &&
              ops[at + 6] < 0 && owner->_tree.model(id, old) && old.paint->size() == 4 &&
              (*old.paint)[0] == kPaintTextItem && (*old.paint)[3] < 0) {
            update = Update::InlineText;
          } else if ((length == 6 && ops[at + 3] == kPaintFillItem) ||
                     ((length == 16 || length == 20) && ops[at + 3] == kPaintCornerRadiiItem)) {
            update = Update::Fill;
          } else if (length >= 3 && ops[at + length] == kPaintFilterImageItem &&
                     ops[at + length + 1] == 1 && owner->_tree.model(id, old) &&
                     old.paint->size() == length &&
                     std::equal(old.paint->begin(), old.paint->end() - 1, ops + at + 3)) {
            update = Update::Filter;
          }
        }
        if (first) {
          changes.nodes.push_back(layer);
          kind = update;
        } else if (kind == Update::Geometry || update == Update::Geometry) {
          if (kind != update) kind = Update::Full;
        } else if (kind == Update::Placement && (update == Update::Fill || update == Update::Filter)) {
          kind = update;
        } else if (update != Update::Placement || kind == Update::InlineText) {
          kind = Update::Full;
        }
      }
      if (op == kOpDestroy && !(id & 1u)) {
        if (id / 2 >= destroyed.size()) destroyed.resize(changes.kinds.size());
        destroyed[id / 2] = true;
        if (owner->_mounted.layer(id).row) retiredRows.push_back(id);
      }
      if (op == kOpCreate && id > kFrameLayer && !(id & 1u) &&
          owner->_core->cold[(id - 2) / 2].listRow) changes.createdRows.push_back(id);
      at += 1 + LayerTree::operands(ops, at);
    }
    if (!retiredRows.empty() && !UIAccessibilityIsVoiceOverRunning() && !UIAccessibilityIsSwitchControlRunning()) {
      for (uint32_t id : retiredRows) {
        MountRow row;
        if ([owner collectRowLayer:id into:row retiring:&destroyed]) changes.retiredRows.push_back(std::move(row));
      }
    }
    const auto errors = owner->_tree.errors();
    changes.valid = owner->_tree.apply(ops, count) && owner->_tree.errors() == errors;
  }, &changes);
  if (status != PEACH_OK) return status;
  if (!changes.valid) return PEACH_E_INVALID;
  if ([_images inLaunchImageWindow]) {
    for (uint32_t layer : changes.nodes) {
      if (layer <= kFrameLayer || (layer & 1u)) continue;
      const int slot = int((layer - 2) / 2);
      if (!peach_core_impl::live(core, slot) || core->table->slot(slot).kind != PEACH_NODE_IMAGE) continue;
      LayerModel model;
      if (!_tree.model(layer, model) || model.parent == kDetachedParent) continue;
      if (model.fields[kWidth] <= 0 || model.fields[kHeight] <= 0) continue;
      [_images prewarmNode:core->table->handle(slot)
                 pixelSize:CGSizeMake(model.fields[kWidth], model.fields[kHeight])];
    }
  }
  std::vector<uint32_t> detachedBackings;
  for (uint32_t root : changes.detachedRoots) {
    LayerModel model;
    if (!_tree.model(root, model) || model.parent != kDetachedParent) continue;
    detachedBackings.clear();
    _mounted.appendPlacedLayers(_tree, root, detachedBackings);
    for (uint32_t layer : detachedBackings) {
      const auto& entry = _mounted.layer(layer);
      [entry.view removeFromSuperview];
      [entry.backing removeFromSuperlayer];
    }
  }
  const auto dirtyWithFlatAncestors = [&](uint32_t layer) {
    changes.full(layer);
    LayerModel model;
    while (_tree.model(layer, model) && model.parent > kFrameLayer && model.parent != kDetachedParent) {
      const uint32_t parent = model.parent;
      changes.parents.insert(parent);
      const auto& parentEntry = _mounted.layer(parent);
      changes.full(parent);
      if (!parentEntry.flat && !parentEntry.elided) break;
      layer = parent;
    }
  };
#ifndef PEACH_NO_CSS_CASCADE
  if (cssMoved || peach_css_generation(core) != cssGeneration) {
    std::unordered_set<peach_node> next;
    const peach_core_impl::SurfaceScope scope(core, surface);
    for (const auto& [slot, name] : peach_core_impl::cssStyleViewTransitionNames(core)) {
      const auto node = core->table->handle(slot);
      next.insert(node);
      if (!_cssTransitionNamed.contains(node)) dirtyWithFlatAncestors(peach_layers_id(node));
    }
    for (const auto node : _cssTransitionNamed) {
      const int slot = peach_core_impl::slotOf(core, node);
      if (slot >= 0 && !next.contains(node) && peach_core_impl::live(core, slot))
        dirtyWithFlatAncestors(peach_layers_id(node));
    }
    _cssTransitionNamed = std::move(next);
  }
#endif
  if (std::exchange(_paragraphAccessibilityChanged, NO)) {
    for (const auto& entry : _mounted.rows)
      if (entry.handle && entry.kind == PEACH_NODE_TEXT) changes.full(peach_layers_id(entry.handle));
  }
  if (!_gpu || _gpu.cssForegroundIdle) {
    for (const auto layer : _dirtyCssForegrounds) changes.full(layer);
    _dirtyCssForegrounds.clear();
  }
  for (const auto layer : _cssForegroundsAwaitingImages) changes.full(layer);
  _cssForegroundsAwaitingImages.clear();
  if (!_retainedAttachments.empty()) {
    std::vector<peach_node> dead;
    for (const peach_node handle : _retainedAttachments) {
      const int slot = peach_core_impl::slotOf(core, handle);
      if (slot < 0 || !peach_core_impl::live(core, slot)) dead.push_back(handle);
    }
    for (const peach_node handle : dead) [self retire:handle];
  }
  std::vector<peach_node> deferredRetirements;
  std::vector<peach_node> dirtySnapshot;
  if (!_dirtyAttachments.empty()) {
    dirtySnapshot.assign(_dirtyAttachments.begin(), _dirtyAttachments.end());
    for (const peach_node handle : dirtySnapshot) {
      peach_mount_node node;
      const uint32_t layer = peach_layers_id(handle);
      if (peach_layers_node(core, layer, &node) != PEACH_OK || node.node != handle) {
        // whole rows need their backings intact until the pool has collected them.
        if (changes.retiredRows.empty()) [self retire:handle];
        else deferredRetirements.push_back(handle);
      } else {
        if (!_preparingListRows.empty()) {
          const auto row = [self preparingListRowForLayer:layer];
          if (row) {
            const auto& pending = _preparingListRows.at(row);
            const auto mounted = std::span(pending.backings).first(pending.nextBacking);
            if (pending.table && !mounted.empty() && !pending.viewsPrepared &&
                std::ranges::find(mounted, layer) == mounted.end()) continue;
          }
        }
        const auto& mounted = _mounted.layer(layer);
        LayerModel dm;
        const bool parentFlat = _tree.model(layer, dm) && dm.parent > kFrameLayer && dm.parent != kDetachedParent &&
            (_mounted.layer(dm.parent).flat || _mounted.layer(dm.parent).elided);
        if (mounted.flat || mounted.elided || !mounted.view || parentFlat) dirtyWithFlatAncestors(layer);
        else changes.full(layer);
        if (_containers.contains(handle)) {
          LayerModel model;
          if (_tree.model(layer, model)) {
            for (uint32_t child : *model.children) {
              const auto& mounted = _mounted.layer(child);
              if (mounted.elided || mounted.flat) changes.full(child);
            }
          }
        }
      }
    }
  }
#ifndef PEACH_NO_CSS_CASCADE
  if (cssMoved) for (NSNumber* key in _cssColoredControls.allObjects) {
    const peach_node node = key.unsignedLongLongValue;
    id<PeachContainer> target = PeachFindNodeObject(_containers, node);
    if ([target respondsToSelector:@selector(updateCSSColors:core:)])
      [target updateCSSColors:node core:core];
  }
#endif
  const auto restoreInlineInk = [&] {
    for (const auto layer : _restoredInlineInk) changes.full(layer);
    _restoredInlineInk.clear();
  };
  restoreInlineInk();
  const auto publishListRow = [&](const PreparingListRow& pending, const LayerModel& model) {
    changes.publishingParents.push_back(model.parent);
    if (!pending.table) return;
    // bind row-local swipe actions once the enclosing table has mounted the row.
    for (auto layer : pending.backings) {
      const auto node = _mounted.layer(layer).handle;
      if (_containers.contains(node)) changes.publishingParents.push_back(layer);
      if (PeachHasDictNode(_contextMenuInteractions, node)) _dirtyContextMenus.push_back(node);
    }
  };
  if (!_preparingListRows.empty() || !changes.createdRows.empty()) {
    const auto visitRow = [&](auto&& visit, uint32_t layer, auto&& use) -> void {
      LayerModel model;
      if (!_tree.model(layer, model)) return;
      use(layer, model);
      for (uint32_t child : *model.children)
        if (!(child & 1u)) visit(visit, child, use);
    };
    for (auto it = _preparingListRows.begin(); it != _preparingListRows.end();) {
      const auto layer = it->first;
      auto& pending = it->second;
      LayerModel model;
      if (!_tree.model(layer, model) || model.parent == kDetachedParent ||
          core->table->handle(int((layer - 2) / 2)) != pending.row) {
        [_text discardPreparedParagraphRastersForRow:pending.row];
        it = _preparingListRows.erase(it);
      } else {
        const bool frameAdvanced = pending.frame != _listFrame;
        bool remainsOffscreen;
        if (pending.table) {
          remainsOffscreen = PeachFindNodeObject(_containers, _mounted.layer(model.parent).handle) == pending.table &&
              [pending.table canPrepareRowOffscreen:pending.row];
        } else {
          CGRect extent, viewport;
          PeachScrollView* scroll = [self scrollForPreparingRow:pending.row extent:extent viewport:viewport];
          remainsOffscreen = scroll && scroll == pending.scroll && PeachScrollCanPrepareListRow(scroll, extent, viewport);
          if (remainsOffscreen) pending.extent = extent;
        }
        const auto belongs = [&](uint32_t candidate) {
          return [self preparingListRowForLayer:candidate] == layer;
        };
        const bool changed = (pending.viewsPrepared || pending.nextBacking != 0) &&
            (std::ranges::any_of(changes.nodes, belongs) || std::ranges::any_of(changes.parents, belongs));
        if (changed && remainsOffscreen) {
          [_text discardPreparedParagraphRastersForRow:pending.row];
          pending.backings.clear();
          pending.nextBacking = 0;
          pending.viewsPrepared = pending.hasPreparedRasters = false;
        }
        if (!frameAdvanced && remainsOffscreen) {
          ++it;
          continue;
        }
        std::erase(changes.createdRows, layer);
        if (pending.viewsPrepared && remainsOffscreen && (pending.table || pending.hasPreparedRasters)) {
          pending.frame = _listFrame;
          changes.rasterizingRows.push_back(layer);
          ++it;
          continue;
        }
        const bool prepare = !pending.viewsPrepared && remainsOffscreen;
        if (prepare && pending.backings.empty()) visitRow(visitRow, layer, [&](uint32_t id, const LayerModel&) {
          pending.backings.push_back(id);
        });
        const bool externallyPlaced = prepare && pending.nextBacking == 0 && std::ranges::any_of(pending.backings,
            [&](uint32_t candidate) {
              const auto node = core->table->handle(int((candidate - 2) / 2));
              id<PeachContainer> container = PeachFindNodeObject(_containers, node);
              return (container && !(pending.table && [container isKindOfClass:PeachSwipeActions.class])) ||
                  _portalNames.contains(node) || PeachFindNodeObject(_placementOwners, node).count;
            });
        if (prepare && !externallyPlaced) {
          for (auto id : std::span(pending.backings).subspan(pending.nextBacking)) changes.full(id);
          pending.frame = _listFrame;
          changes.preparingBackings.push_back(layer);
          ++it;
        } else {
          if (!pending.viewsPrepared || changed) visitRow(visitRow, layer, [&](uint32_t id, const LayerModel& item) {
            changes.full(id);
            if (item.parent != kDetachedParent) changes.parents.insert(item.parent);
          });
          if (changed || !pending.viewsPrepared) [_text discardPreparedParagraphRastersForRow:pending.row];
          else changes.publishingRasters.push_back(pending.row);
          if (pending.viewsPrepared || pending.nextBacking != 0) publishListRow(pending, model);
          it = _preparingListRows.erase(it);
        }
      }
    }
    for (uint32_t layer : changes.createdRows) {
      LayerModel model;
      if (_mounted.layer(layer).handle || !_tree.model(layer, model) || model.parent <= kFrameLayer ||
          model.parent == kDetachedParent) continue;
      id<PeachContainer> parent = PeachFindNodeObject(_containers, _mounted.layer(model.parent).handle);
      const auto row = core->table->handle(int((layer - 2) / 2));
      if ([(id)parent isKindOfClass:PeachTableList.class]) {
        PeachTableList* table = static_cast<PeachTableList*>(parent);
        if ([table canPrepareRowOffscreen:row])
          _preparingListRows.try_emplace(layer, PreparingListRow{row, table, _listFrame});
      } else {
        CGRect extent, viewport;
        PeachScrollView* scroll = [self scrollForPreparingRow:row extent:extent viewport:viewport];
        if (scroll && PeachScrollCanPrepareListRow(scroll, extent, viewport))
          _preparingListRows.try_emplace(layer, PreparingListRow{row, nil, _listFrame, false, scroll, extent});
      }
    }
    if (!_preparingListRows.empty()) {
      const auto deferred = [&](uint32_t layer) {
        const auto row = [self preparingListRowForLayer:layer];
        return row && std::ranges::find(changes.preparingBackings, row) == changes.preparingBackings.end();
      };
      std::erase_if(changes.nodes, [&](uint32_t layer) {
        if (!deferred(layer)) return false;
        changes.kind(layer) = PeachLayerUpdate::Unchanged;
        return true;
      });
      std::erase_if(changes.parents, deferred);
      for (const auto& [parent, row] : changes.parentRowAdds) {
        const auto it = _preparingListRows.find(row);
        if (it != _preparingListRows.end() && it->second.table) changes.parents.erase(parent);
      }
      _requestFrame();
    }
  }
  const auto effectsViewport = peach_paint::cssEffectsViewport(core);
  if (changes.nodes.empty() && changes.parents.empty() && changes.publishingParents.empty() &&
      changes.rasterizingRows.empty() && effectsViewport.slot < 0 && !_cssEffectsViewportDrawn) {
    if (_safeAreaConsumerRevision != _checkedSafeAreaRevision) {
      _checkedSafeAreaRevision = _safeAreaConsumerRevision;
      PeachTableListSyncSafeAreaIsolation(self);
    }
    [self markBackdropDirtyForMotionsAndScrollCommands];
    const CGRect dirty = _backdropDirtyRect;
    _backdropDirtyRect = CGRectNull;
    const bool scrollCommandsPending = !_scrollCommands.empty();
    [self flushScrollCommands];
    if (scrollCommandsPending) [self refreshGlassVisibilityForLayer:nil];
    [self.gestures synchronizeAfterLayout:NO];
    [self drawCssBackdrops];
    return [_gpu draw:core backdropDirtyRect:dirty];
  }
  const auto batchStatus = peach_value_batch_begin(core);
  if (batchStatus != PEACH_OK) return batchStatus;
  std::optional<PeachDisableActionsScope> noActions;
  noActions.emplace();
  std::vector<uint32_t> originalChangedNodes;
  if (_gpu.hasBackdropShaders) {
    originalChangedNodes = changes.nodes;
    PeachBackdropOrder order;
    for (uint32_t id : originalChangedNodes) {
      const auto& entry = _mounted.layer(id);
      if (entry.backing && ![_gpu hasShaderForNode:entry.handle] &&
          !(entry.handle && [PeachFindNodeObject(_containers, entry.handle) isKindOfClass:PeachTableList.class]))
        [self markBackdropDirtyInLayer:entry.backing order:&order];
    }
  }
  for (const auto& row : changes.retiredRows) {
    NSMutableArray* backings = [NSMutableArray arrayWithCapacity:row.layers.size()];
    size_t collected = 0;
    for (const auto [layerId, clips] : row.layers) {
      const auto& entry = _mounted.layer(layerId);
      LayerModel model;
      if (!entry.backing || (_tree.model(layerId, model) &&
          _core->table->handle(int((layerId - 2) / 2)) == entry.handle)) break;
      [backings addObject:entry.view ?: (id)entry.backing];
      if (clips) [backings addObject:entry.flat ? (NSObject*)entry.cssClipLayer : (NSObject*)entry.cssClip];
      ++collected;
    }
    if (collected != row.layers.size() || ![_pool putRow:backings shape:row.key()]) continue;
    for (const auto [id, clips] : row.layers) {
      auto& entry = _mounted.slot(id);
      entry.pooled = true;
      [self retire:entry.handle];
    }
  }
  for (const auto node : deferredRetirements)
    if (_dirtyAttachments.contains(node)) [self retire:node];
  const BOOL previouslyCovered = _cssEffectsViewportDrawn;
  const bool hadBatch = !_cssBatchLayers.empty();
  const CGFloat viewportScale = self.window.screen.scale ?: UIScreen.mainScreen.scale;
  if (effectsViewport.slot < 0 && !previouslyCovered && _cssForegroundGroups.empty() && !_keyboardMotion) {
    [self collectCssCirclesAtScale:viewportScale];
    if (_cssBatchCandidates.empty()) [self collectCssRoundedFillsAtScale:viewportScale];
  } else _cssBatchCandidates.clear();
  const bool tryImages = _cssBatchCandidates.empty() && effectsViewport.slot < 0 && !previouslyCovered &&
      _cssForegroundGroups.empty() && !_keyboardMotion;
  const bool carryImages = tryImages && _cssImagesBatched;
  if (!_cssBatchCandidates.empty() &&
      ![_gpu drawCssViewport:core slot:peach_core_impl::slotOf(core, core->active->container)
                    inLayer:_root.layer scale:viewportScale shapes:&_cssShapes images:nullptr]) {
    _cssBatchCandidates.clear();
  }
  const auto setBatchMembers = [&](auto restore) {
    if (_cssBatchLayers == _cssBatchCandidates) return false;
    for (uint32_t layer : _cssBatchLayers) _cssBatchMembership[layer / 2] = false;
    for (uint32_t layer : _cssBatchCandidates) {
      if (layer / 2 >= _cssBatchMembership.size()) _cssBatchMembership.resize(layer / 2 + 1);
      _cssBatchMembership[layer / 2] = true;
    }
    for (uint32_t layer : _cssBatchLayers)
      if (!_cssBatchMembership[layer / 2]) restore(layer);
    _cssBatchLayers.swap(_cssBatchCandidates);
    return true;
  };
  bool batchChanged = !carryImages && setBatchMembers([&](uint32_t layer) { changes.full(layer); });
  if (!carryImages) _cssImagesBatched = false;
  if (_cssBatchLayers.empty() && (effectsViewport.slot >= 0 || _cssEffectsViewportDrawn || hadBatch)) {
    const CGFloat scale = self.window.screen.scale ?: UIScreen.mainScreen.scale;
    int captures = 0;
    const BOOL drawViewport = effectsViewport.slot >= 0 &&
        [self canDrawCssChildren:_tree.roots() skipping:kFrameLayer
                          blend:effectsViewport.needsBlendBackdrop
                       captures:effectsViewport.needsBlendBackdrop ? nullptr : &captures] &&
        (effectsViewport.needsBlendBackdrop || captures >= 2);
    const int slot = drawViewport ? effectsViewport.slot : -1;
    const BOOL drawn = [_gpu drawCssViewport:core slot:slot inLayer:_root.layer scale:scale shapes:nullptr images:nullptr];
    const int rasterSlot = !drawn && effectsViewport.needsBlendBackdrop ? slot : -1;
    const BOOL raster = PeachApplyCssForeground(_root.layer, core, rasterSlot, scale, _gpu, nil);
    _cssEffectsViewportDrawn = drawn || raster;
  }
  if (!_keyboardMotion && _cssForegroundGroups.empty()) {
    using Update = PeachLayerUpdate;
    const double scale = self.window.screen.scale ?: UIScreen.mainScreen.scale;
    const bool ordinary = effectsViewport.slot < 0 && !_cssEffectsViewportDrawn;
    const bool covered = previouslyCovered && _cssEffectsViewportDrawn;
    size_t ungrouped = 0;
    if (!_inlineInkGroups.empty()) {
      for (const auto parent : changes.parents) {
        if (const auto root = [self inlineInkOwner:parent]) _inlineInkGroups.at(root).invalidate = true;
      }
      for (const auto layer : changes.nodes) {
        const auto root = [self inlineInkOwner:layer];
        const auto kind = changes.kind(layer);
        if (!root) {
          if (kind == Update::InlineText) ++ungrouped;
          continue;
        }
        auto& group = _inlineInkGroups.at(root);
        if (kind == Update::InlineText) group.repaint = true;
        else if (root == layer && kind == Update::Placement) {
          LayerModel model;
          CALayer* backing = group.tint.superlayer;
          if (!backing || !_tree.model(root, model) || !inlineInkTranslation(model, backing.transform, scale))
            group.invalidate = true;
        } else group.invalidate = true;
      }
    } else if (ordinary) {
      ungrouped = std::ranges::count_if(changes.nodes, [&](uint32_t layer) {
        return changes.kind(layer) == Update::InlineText;
      });
    }
    for (auto it = _inlineInkGroups.begin(); it != _inlineInkGroups.end();) {
      auto& group = it->second;
      if (!ordinary || group.invalidate || (group.repaint && ![self recolorInlineInk:group])) {
        const auto root = it++->first;
        [self releaseInlineInk:root];
      } else {
        group.repaint = false;
        ++it;
      }
    }
    restoreInlineInk();
    if (ordinary && ungrouped >= 4) {
      for (const auto root : _tree.roots()) {
        if (root > kFrameLayer && ![self inlineInkOwner:root] && !changes.parents.contains(root))
          [self groupInlineInk:root scale:scale];
      }
    }
    std::erase_if(changes.nodes, [&](uint32_t layer) {
      auto& kind = changes.kind(layer);
      if ((kind == Update::Placement || (!carryImages && kind == Update::Fill)) &&
          layer / 2 < _cssBatchMembership.size() && _cssBatchMembership[layer / 2]) {
        kind = Update::Unchanged;
        return true;
      }
      const bool filter = covered && kind == Update::Filter;
      const bool placement = (ordinary || covered) && kind == Update::Placement;
      const bool fill = ordinary && kind == Update::Fill;
      const bool applied = ordinary && kind == Update::InlineText
        ? [self inlineInkOwner:layer] || [self applyInlineTextPaint:layer scale:scale]
        : (filter || placement || fill) &&
            [self applyPlacement:layer scale:scale fillChanged:fill coveredFilter:covered];
      if (!applied) return false;
      if (filter) _cssDeferredForegroundLayers.insert(layer);
      kind = Update::Unchanged;
      return true;
    });
  } else if (!_inlineInkGroups.empty()) {
    while (!_inlineInkGroups.empty()) [self releaseInlineInk:_inlineInkGroups.begin()->first];
    restoreInlineInk();
  }
  if (!_cssEffectsViewportDrawn) {
    for (uint32_t layer : _cssDeferredForegroundLayers) changes.full(layer);
    _cssDeferredForegroundLayers.clear();
  }
  for (uint32_t parent : changes.parents)
    if (parent > kFrameLayer && !(parent & 1u)) changes.full(parent);
  std::vector<uint32_t> retiringLayers;
  for (size_t index = 0; index < changes.nodes.size(); ++index) {
    const auto layer = changes.nodes[index];
    LayerModel model;
    if (!_tree.model(layer, model)) {
      if (_mounted.layer(layer).view) retiringLayers.push_back(layer);
      continue;
    }
    if (model.parent != kDetachedParent && model.parent > kFrameLayer &&
        changes.kind(model.parent) == PeachLayerUpdate::Unchanged) {
      changes.kind(model.parent) = PeachLayerUpdate::Descendant;
      changes.nodes.push_back(model.parent);
    }
  }
  if (++_classifyPass == 0) {
    _classifyStamp.assign(_classifyStamp.size(), 0);
    _classifyPass = 1;
  }
  // a clipping box that starts to scroll moves its children into a scroller, where a wrapper needs its own view.
  for (size_t index = 0; index < changes.nodes.size(); ++index) {
    const uint32_t id = changes.nodes[index];
    const auto& entry = _mounted.layer(id);
    LayerModel model;
    if (!entry.handle || entry.cssScroll || (!entry.cssClip && !entry.clipsOwnBounds) ||
        !_tree.model(id, model) || ![self scrollsNatively:int((id - 2) / 2) model:model]) continue;
    for (const auto child : *model.children)
      if (_mounted.layer(child).promotesChildren) changes.full(child);
  }
  for (uint32_t id : changes.nodes) [self classifyLayer:id changed:_layerChanges];
  for (uint32_t id : changes.nodes) {
    const auto& root = _mounted.layer(id);
    if (!root.row || root.backing) continue;
    MountRow row;
    if (![self collectRowLayer:id into:row retiring:nullptr]) continue;
    NSArray* backings = [_pool takeRow:row.key()];
    if (!backings) continue;
    NSUInteger index = 0;
    for (const auto [id, clips] : row.layers) {
      auto& entry = _mounted.slot(id);
      if (entry.flat) entry.backing = backings[index++];
      else {
        [self setMountedView:backings[index++] forEntry:entry];
        entry.backing = entry.view.layer;
        if (entry.kind == PEACH_NODE_TEXT) entry.paragraph = static_cast<PeachParagraphView*>(entry.view);
      }
      if (clips) {
        if (entry.flat) entry.cssClipLayer = backings[index++];
        else {
          entry.cssClip = backings[index++];
          entry.cssClip.peachNode = entry.handle;
        }
      }
      entry.pooled = true;
    }
  }
  _mountVisited.assign(_layerChanges.size() * 2, 0);
  const auto mountChanged = [&](uint32_t id) {
    LayerModel model;
    if (!_tree.model(id, model)) {
      if (const auto node = _mounted.layer(id).handle) [self retire:node];
      return kDetachedParent;
    }
    [self mountLayer:id model:model changedParents:changes.parents scale:viewportScale];
    const auto mounted = _mounted.layer(id).handle;
    if (mounted && _containers.contains(mounted)) changes.parents.insert(id);
    if (model.parent != kDetachedParent && model.parent > kFrameLayer) {
      const auto parent = _mounted.layer(model.parent).handle;
      if (parent && _containers.contains(parent) && !_preparingListRows.contains(id))
        changes.parents.insert(model.parent);
    }
    return model.parent;
  };
  if (retiringLayers.size() > 1) {
    MountViewSet retiringViews;
    std::vector<UIView*> retiringOrdered;
    for (uint32_t layer : retiringLayers) {
      const auto& entry = _mounted.layer(layer);
      if (!entry.handle || entry.pooled || !entry.view || !entry.view.window) continue;
      if (PeachFindNodeObject(_placementOwners, entry.handle).count) continue;
      retiringViews.insert(entry.view);
      retiringOrdered.push_back(entry.view);
    }
    if (retiringOrdered.size() > 1) {
      for (UIView* view : retiringOrdered) {
        if (!view.window) continue;
        bool ancestorRetiring = false;
        for (UIView* p = view.superview; p && p != _root; p = p.superview) {
          if (retiringViews.contains(p)) {
            ancestorRetiring = true;
            break;
          }
        }
        if (!ancestorRetiring) {
          if (_gpu.hasBackdropShaders) [self markBackdropDirtyInLayer:view.layer order:nullptr];
          [view removeFromSuperview];
        }
      }
    }
  }
  for (uint32_t layer : changes.nodes) {
    if (!changes.preparingBackings.empty() && [self preparingListRowForLayer:layer]) continue;
    mountChanged(layer);
  }
  if (!changes.preparingBackings.empty() || !changes.rasterizingRows.empty()) {
    // remaining row work stays detached and resumes on the next display frame.
    constexpr double kListPreparationBudget = 0.001;
    const double deadline = std::min(CACurrentMediaTime() + kListPreparationBudget, listDeadline);
    for (uint32_t row : changes.rasterizingRows) {
      const auto& pending = _preparingListRows.at(row);
      if (![_text rasterPreparedParagraphsForRow:pending.row deadline:deadline]) continue;
      LayerModel model;
      if (_tree.model(row, model)) publishListRow(pending, model);
      _preparingListRows.erase(row);
    }
    for (uint32_t row : changes.preparingBackings) {
      auto& pending = _preparingListRows.at(row);
      std::vector<peach_node> rowTextNodes;
      while (pending.nextBacking < pending.backings.size() && CACurrentMediaTime() < deadline) {
        const auto layer = pending.backings[pending.nextBacking++];
        const auto parent = mountChanged(layer);
        if (layer != row && parent != kDetachedParent) changes.parents.insert(parent);
        const auto& backing = _mounted.layer(layer);
        if (backing.kind == PEACH_NODE_TEXT) rowTextNodes.push_back(backing.handle);
      }
      if (!rowTextNodes.empty()) {
        std::sort(rowTextNodes.begin(), rowTextNodes.end());
        pending.hasPreparedRasters |= [_text prepareParagraphRastersForRow:pending.row nodes:rowTextNodes];
      }
      pending.viewsPrepared = pending.nextBacking == pending.backings.size();
    }
  }
  while (!_restoredInlineInk.empty()) {
    auto restored = std::exchange(_restoredInlineInk, {});
    for (uint32_t layer : restored) {
      LayerModel model;
      if (!_tree.model(layer, model)) continue;
      if (layer < _mountVisited.size() && _mountVisited[layer]) continue;
      changes.full(layer);
      if (layer >= _mountVisited.size()) _mountVisited.resize(layer + 1, 0);
      [self classifyLayer:layer changed:_layerChanges];
      mountChanged(layer);
    }
  }
  if (tryImages) {
    if (!_cssForegroundGroups.empty()) _cssBatchCandidates.clear();
    else [self collectCssImagesAtScale:viewportScale];
    if (!_cssBatchCandidates.empty() &&
        ![_gpu drawCssViewport:core slot:peach_core_impl::slotOf(core, core->active->container)
                      inLayer:_root.layer scale:viewportScale shapes:nullptr images:&_cssImageBatch]) {
      _cssBatchCandidates.clear();
    }
    _cssImagesBatched = !_cssBatchCandidates.empty();
    if (carryImages && !_cssImagesBatched)
      [_gpu drawCssViewport:core slot:-1 inLayer:_root.layer scale:viewportScale shapes:nullptr images:nullptr];
    batchChanged |= setBatchMembers([&](uint32_t layer) {
      if (!_mountVisited[layer] && ![self applyPlacement:layer scale:viewportScale fillChanged:NO coveredFilter:NO])
        mountChanged(layer);
    });
  }
  for (uint32_t row : changes.preparingBackings) {
    const auto& pending = _preparingListRows.at(row);
    if (!pending.viewsPrepared || pending.hasPreparedRasters) continue;
    LayerModel model;
    if (_tree.model(row, model)) publishListRow(pending, model);
    _preparingListRows.erase(row);
  }
  for (peach_node row : changes.publishingRasters) [_text publishPreparedParagraphRastersForRow:row];
  [_text flushParagraphs];
  [_gpu flushCssForeground];
  std::unordered_set<peach_node> containers;
  changes.parents.insert(changes.publishingParents.begin(), changes.publishingParents.end());
  if (batchChanged && hadBatch) changes.parents.insert(kRootLayer);
  changes.parents.insert(_changedHosts.begin(), _changedHosts.end());
  _changedHosts.clear();
  for (uint32_t parent : changes.parents) {
    if (!_mounted.layer(parent).promotesChildren) continue;
    _changedHosts.insert([self placementHost:parent]);
  }
  changes.parents.insert(_changedHosts.begin(), _changedHosts.end());
  changes.parents.insert(_shiftedWrapperHosts.begin(), _shiftedWrapperHosts.end());
  _changedHosts.clear();
  const bool restoredWrapper = std::exchange(_restoredWrapperHost, false);
  std::vector<std::pair<size_t, uint32_t>> ordered;
  if (changes.parents.size() > 1) {
    ordered.reserve(changes.parents.size());
    for (uint32_t parentId : changes.parents) {
      size_t count = 0;
      uint32_t id = parentId;
      LayerModel model;
      while (_tree.model(id, model) && model.parent > kFrameLayer && model.parent != kDetachedParent) {
        ++count;
        id = model.parent;
      }
      ordered.emplace_back(count, parentId);
    }
    if (restoredWrapper) {
      std::ranges::stable_sort(ordered, {}, &std::pair<size_t, uint32_t>::first);
    } else {
      std::ranges::sort(ordered, [](const auto& a, const auto& b) { return a.first > b.first; });
    }
  }
  std::vector<uint32_t> placedChildren;
  for (size_t index = 0; index < changes.parents.size(); ++index) {
    const uint32_t parentId = ordered.empty() ? *changes.parents.begin() : ordered[index].second;
    LayerModel parent;
    if (parentId != kRootLayer && !_tree.model(parentId, parent)) continue;
    const auto& parentNode = _mounted.layer(parentId);
    if (parentNode.elided) continue;
    const auto& modelChildren = parentId == kRootLayer ? _tree.roots() : *parent.children;
    const auto children = _mounted.placedLayers(_tree, modelChildren, placedChildren);
    if (!_shiftedWrapperHosts.empty() && _shiftedWrapperHosts.contains(parentId)) for (uint32_t child : children) {
      const auto& mounted = _mounted.layer(child);
      if (!mounted.backing || _portalNames.contains(mounted.handle)) continue;
      auto& entry = _mounted.slot(child);
      CALayer* backing = entry.backing;
      if (children.data() == modelChildren.data() &&
          CGPointEqualToPoint(entry.ancestorTranslation, CGPointZero)) continue;
      LayerModel childModel;
      if (!_tree.model(child, childModel)) continue;
      const CGPoint translation = [self translationAcrossElidedParents:childModel.parent scale:viewportScale];
      if (CGPointEqualToPoint(translation, entry.ancestorTranslation)) continue;
      const CGPoint position = backing.position;
      backing.position = CGPointMake(position.x + translation.x - entry.ancestorTranslation.x,
                                    position.y + translation.y - entry.ancestorTranslation.y);
      entry.ancestorTranslation = translation;
    }
    UIView* host = parentId == kRootLayer ? _root : parentNode.childHost();
    CALayer* hostLayer = host ? host.layer : parentNode.childLayer();
    id<PeachContainer> container = parentNode.handle ? PeachFindNodeObject(_containers, parentNode.handle) : nil;
    if ([host isKindOfClass:PeachBoxView.class]) {
      PeachBoxView* box = static_cast<PeachBoxView*>(host);
      const bool virtualHits = !container && std::ranges::any_of(modelChildren, [&](uint32_t child) {
        const auto& entry = _mounted.layer(child);
        return entry.promotesChildren && !entry.flat;
      });
      if (virtualHits && !box.hitChildren) {
        __weak PeachBoxView* target = box;
        __weak PeachMount* owner = self;
        box.hitChildren = ^UIView*(CGPoint point, UIEvent* event) {
          PeachBoxView* view = target;
          PeachMount* mount = owner;
          LayerModel model;
          if (!view || !mount || !mount->_tree.model(parentId, model)) return nil;
          const double scale = view.window.screen.scale ?: UIScreen.mainScreen.scale;
          return [mount hitLayerChildren:*model.children host:view point:point
                             translation:CGPointZero scale:scale event:event];
        };
      } else if (!virtualHits && box.hitChildren) {
        box.hitChildren = nil;
      }
    }
    MountedChildren direct;
    std::vector<std::pair<UIView*, MountedChildren>> clipped;
    NSMutableArray<UIView*>* clipHosts = _projectionHosts.count ? _projectionHosts[@(parentId)] : nil;
    if (host && !container && clipHosts.count <= 1 && children.size() > 1 &&
        [self appendChildren:children toHost:host trailingClip:clipHosts.firstObject])
      continue;
    UIView* clippingHost = nil;
    CGRect clipBounds = CGRectNull;
    UIBezierPath* clipShape = nil;
    NSUInteger clipIndex = 0;
    for (uint32_t child : children) {
      if (_preparingListRows.contains(child)) continue;
      if (parentId == kRootLayer && [self detachedCssBatchMember:child]) continue;
      const auto& entry = _mounted.layer(child);
      if (!entry.handle) continue;
      UIView* view = entry.view;
      CALayer* layer = entry.backing;
      if ((container && !PeachIsDrawnWithControl(_core, entry.handle)) ||
          _portalNames.contains(entry.handle) || !layer) continue;
      const CGRect projectedClip = entry.projectedClip;
      if (CGRectIsNull(projectedClip)) {
        clippingHost = nil;
      } else if (!clippingHost || !CGRectEqualToRect(clipBounds, projectedClip) ||
                 !PeachSameClipShape(clipShape, entry.projectedClipShape)) {
        // keep uninterrupted runs together so stacking with other siblings is unchanged.
        clipBounds = projectedClip;
        clipShape = entry.projectedClipShape;
        if (clipIndex < clipHosts.count) {
          clippingHost = clipHosts[clipIndex];
        } else {
          PeachBoxView* box = [[PeachCSSClipView alloc] initWithFrame:CGRectZero];
          box.peachHit = PEACH_MOUNT_HIT_CHILDREN;
          clippingHost = box;
          clippingHost.clipsToBounds = YES;
          clippingHost.isAccessibilityElement = NO;
          if (!clipHosts) _projectionHosts[@(parentId)] = clipHosts = [NSMutableArray array];
          [clipHosts addObject:clippingHost];
        }
        if (!CGRectEqualToRect(clippingHost.frame, clipBounds)) {
          clippingHost.frame = clipBounds;
          clippingHost.bounds = clipBounds;
        }
        PeachMaskProjectedClip(clippingHost.layer, clipShape.CGPath, clipBounds, PeachSetIosProjectedPath);
        direct.append(clippingHost, clippingHost.layer);
        clipped.emplace_back(clippingHost, MountedChildren{});
        ++clipIndex;
      }
      (clippingHost ? clipped.back().second : direct).append(view, layer);
    }
    while (clipHosts.count > clipIndex) {
      [clipHosts.lastObject removeFromSuperview];
      [clipHosts removeLastObject];
    }
    if (clipHosts && !clipHosts.count) [_projectionHosts removeObjectForKey:@(parentId)];
    for (auto& [clip, contents] : clipped) contents.place(clip, clip.layer);
    direct.place(host, hostLayer);
    if (container) containers.insert(parentNode.handle);
  }
  // reparent the surviving views before their old wrapper leaves the window.
  for (const auto& [view, backing] : _wrappersToDetach) {
    [view removeFromSuperview];
    [backing removeFromSuperlayer];
  }
  _wrappersToDetach.clear();
  _shiftedWrapperHosts.clear();
  for (const peach_node node : _dirtyAttachments) {
    if (!_containers.contains(node)) continue;
    containers.insert(node);
    id<PeachContainer> current = PeachFindNodeObject(_containers, node);
    if (![(id)current isKindOfClass:PeachSwiftUIClassIfLoaded()]) continue;
    auto* swift = static_cast<PeachSwiftUI*>(current);
    if (!swift.composed) continue;
    // a composed child (e.g. a Button's Label) changes its enclosing SwiftUI container's intrinsic width
    uint32_t layer = peach_layers_id(node);
    LayerModel ancestor;
    while (_tree.model(layer, ancestor) && ancestor.parent > kFrameLayer && ancestor.parent != kDetachedParent) {
      layer = ancestor.parent;
      const peach_node parentNode = _mounted.layer(layer).handle;
      id<PeachContainer> parentContainer = parentNode ? PeachFindNodeObject(_containers, parentNode) : nil;
      if (![(id)parentContainer isKindOfClass:PeachSwiftUIClassIfLoaded()]) break;
      auto* parentSwift = static_cast<PeachSwiftUI*>(parentContainer);
      [parentSwift markIntrinsicDirty];
      if (!parentSwift.composed) {
        if (parentSwift.coreMeasuredLeaf) peach_leaf_invalidate(_core, parentNode);
        else if (parentSwift.measuresIntrinsicWidth) containers.insert(parentNode);
        break;
      }
    }
  }
  // uikit mounts each child controller into the owner of its ancestor view.
  std::vector<std::pair<unsigned, peach_node>> mountOrder;
  mountOrder.reserve(containers.size());
  for (const peach_node node : containers) {
    unsigned depth = 0;
    if (containers.size() > 1) {
      LayerModel ancestor;
      uint32_t layer = peach_layers_id(node);
      while (_tree.model(layer, ancestor) && ancestor.parent > kFrameLayer) {
        ++depth;
        layer = ancestor.parent;
      }
    }
    mountOrder.emplace_back(depth, node);
  }
  if (_viewsMutated || !_dirtyAttachments.empty()) _safeAreaSubtreeCacheValid = NO;
  std::sort(mountOrder.begin(), mountOrder.end());
  std::vector<PeachNavigation*> navigations;
  std::vector<std::pair<uint32_t, PeachSwiftUI*>> intrinsicControls;
  for (const auto& entry : mountOrder) {
    const peach_node containerNode = entry.second;
    const auto containerLayer = peach_layers_id(containerNode);
    LayerModel model;
    if (!_tree.model(containerLayer, model)) continue;
    id<PeachContainer> container = PeachFindNodeObject(_containers, containerNode);
    PeachSwiftUI* swift = [(id)container isKindOfClass:PeachSwiftUIClassIfLoaded()] ? (PeachSwiftUI*)container : nil;
    const auto& mounted = _mounted[containerNode];
    UIView* hostView = mounted.view;
    const BOOL placesChildren = [container isKindOfClass:PeachNavigation.class] ||
      [container isKindOfClass:PeachTabs.class] || [container isKindOfClass:PeachSplitView.class] ||
      [container isKindOfClass:PeachTableList.class];
    UIView* ordinaryHost = placesChildren ? mounted.childHost() : nil;
    NSArray<UIView*>* ordinaryClips = placesChildren ? _projectionHosts[@(containerLayer)] : nil;
    for (uint32_t layer : *model.children) {
      if (_preparingListRows.contains(layer)) continue;
      const auto& mountedChild = _mounted.layer(layer);
      const auto child = mountedChild.handle;
      if (child) {
        if (PeachIsDrawnWithControl(_core, child)) continue;
        if (placesChildren) {
          UIView* view = mountedChild.view;
          UIView* previousHost = view.superview;
          // a container can arrive after a pass placed its children as ordinary subviews.
          if (previousHost && (previousHost == hostView || previousHost == ordinaryHost ||
              [ordinaryClips containsObject:previousHost]) && ![container ownsView:view])
            [view removeFromSuperview];
        }
        if (!mountedChild.row || !mountedChild.elided) [self attachNode:child];
        if (swift) {
          id<PeachContainer> control = PeachFindNodeObject(_containers, child);
          [swift child:child control:[(id)control isKindOfClass:PeachSwiftUIClassIfLoaded()] ? (PeachSwiftUI*)control : nil];
        } else [container child:child];
      }
    }
    // a control comes in with the last of its changes, so it is set up once
    [self applyControlChange:containerNode];
    [container mountIn:hostView views:self];
    if (!PeachContainerIsSafeAreaFree(container)) PeachTableListDisableSafeAreaIsolationForView(hostView);
    if (swift.heightChanged) intrinsicControls.emplace_back(containerLayer, swift);
    if ([container isKindOfClass:PeachNavigation.class])
      navigations.push_back(static_cast<PeachNavigation*>(container));
    if ([container respondsToSelector:@selector(inputView)] && container.inputView) {
      PeachInputView* input = container.inputView;
      input.runtime = static_cast<PeachInputView*>(_root).runtime;
      if (![input isKindOfClass:PeachSafeAreaView.class]) {
        NSDictionary* geometry = [self geometryForNode:containerNode];
        input.coreOrigin = CGPointMake([geometry[@"pageX"] doubleValue], [geometry[@"pageY"] doubleValue]);
      }
      [self.gestures attachInput:input];
    }
    for (uint32_t layer : *model.children) {
      if (_preparingListRows.contains(layer)) continue;
      const auto& child = _mounted.layer(layer);
      if (!child.handle) continue;
      UIView* view = child.view;
      if (view && PeachIsCssPlaceholder(_core, child.handle)) {
        [view.superview bringSubviewToFront:view];
        continue;
      }
      if (PeachIsSliderPart(_core, child.handle)) {
        CALayer* control = swift.existingView.layer;
        // an input that clips holds its parts in a layer of their own beside the control
        CALayer* part = child.backing;
        while (part && part.superlayer != control.superlayer) part = part.superlayer;
        if (part && control.superlayer) [control.superlayer insertSublayer:part below:control];
        continue;
      }
      if (view && [container ownsView:view]) {
        auto& owners = _placementOwners[child.handle];
        if (!owners) owners = [NSHashTable weakObjectsHashTable];
        [owners addObject:container];
        [_safeAreas[@(child.handle)] bindSize];
      }
    }
  }
  if (!mountOrder.empty() || _viewsMutated) _safeAreaSubtreeCacheValid = NO;
  if (_safeAreaConsumerRevision != _checkedSafeAreaRevision) {
    _checkedSafeAreaRevision = _safeAreaConsumerRevision;
    PeachTableListSyncSafeAreaIsolation(self);
  }
  const BOOL hasDirtyAttachments = !_dirtyAttachments.empty();
  if (_viewsMutated || hasDirtyAttachments) {
    for (NSNumber* key in _tooltips) {
      UIToolTipInteraction* tooltip = _tooltips[key];
      UIView* view = [self viewForNode:key.unsignedLongLongValue];
      if (view == tooltip.view) continue;
      [tooltip.view removeInteraction:tooltip];
      [view addInteraction:tooltip];
    }
  }
  if (_viewsMutated || !containers.empty() || hasDirtyAttachments) {
    for (NSNumber* key in _nativeHandles) {
      const peach_node node = key.unsignedLongLongValue;
      const auto& entry = _mounted[node];
      [_nativeHandles[key] publish:[self nativeHandlesForView:entry.cssScroll ?: entry.view container:PeachFindNodeObject(_containers, node)]];
    }
  }
  if (_zoomInteractions.count) {
    for (const peach_node node : _dirtyAttachments)
      [_zoomInteractions[@(node)] setContent:[self viewForNode:node]];
  }
  if (_contextMenuInteractions.count) {
    const auto attachContextMenu = [&](peach_node node) {
      PeachContextMenu* menu = _contextMenuInteractions[@(node)];
      if (!menu) return;
      if (!_preparingListRows.empty()) {
        const auto row = [self preparingListRowForLayer:peach_layers_id(node)];
        if (row && _preparingListRows.at(row).table) return;
      }
      [menu attachToView:[self viewForNode:node] table:[self contextMenuTableForNode:node]];
    };
    for (const peach_node node : dirtySnapshot) attachContextMenu(node);
    for (const peach_node node : _dirtyContextMenus) attachContextMenu(node);
  }
  _dirtyContextMenus.clear();
  // keep attachments queued by re-entrant callbacks mid-pass and run a follow-up pass.
  for (const peach_node node : dirtySnapshot) {
    if (!_preparingListRows.empty()) {
      const auto layer = peach_layers_id(node);
      if ([self preparingListRowForLayer:layer] && (layer >= _mountVisited.size() || !_mountVisited[layer]))
        continue;
    }
    _dirtyAttachments.erase(node);
  }
  if (!_dirtyAttachments.empty()) {
    for (const peach_node node : _dirtyAttachments) {
      if (std::ranges::find(dirtySnapshot, node) == dirtySnapshot.end()) {
        _nestedUpdate = YES;
        break;
      }
    }
  }
  for (const auto& [layer, swift] : intrinsicControls) {
    if (![swift needsInitialHeight]) continue;
    [swift layoutInitialHeightInTable:[self enclosingTableForLayer:layer row:nullptr] != PEACH_NODE_NONE];
  }
  if (batchChanged || _cssBatchLayers.empty() ||
      _cssEffectsViewportDrawn || !_cssForegroundGroups.empty()) {
    [self coverCssForegroundChildren];
  } else {
    const uint32_t layer = _cssBatchLayers.back();
    if (layer < _classifyStamp.size() && _classifyStamp[layer] == _classifyPass) {
      if (CALayer* backing = _mounted.layer(layer).backing) {
        PeachCoverCssFilteredLayer(backing, YES);
        [_cssCoveredLayers addObject:backing];
      }
    }
  }
  if (batchChanged || changes.parents.contains(kRootLayer)) {
    [self orderCssBatch];
    // the last backing anchors the viewport in the native layer order.
    if (!_cssBatchLayers.empty()) {
      for (const auto layer : std::span(_cssBatchLayers).first(_cssBatchLayers.size() - 1)) {
        CALayer* backing = _mounted.layer(layer).backing;
        if (backing.superlayer) [backing removeFromSuperlayer];
      }
    }
  }
  const BOOL paintOnly = !changes.anyNonPaint && !_viewsMutated && changes.parents.empty() &&
      changes.publishingParents.empty() && containers.empty() && !hasDirtyAttachments &&
      _scrollCommands.empty() && !batchChanged && navigations.empty() && intrinsicControls.empty();
  if (!paintOnly && _contextMenuInteractions.count && [PeachContextMenu hasSettlingPress]) {
    for (PeachContextMenu* menu in _contextMenuInteractions.objectEnumerator) [menu settlePress];
  }
  std::vector<PeachScrollView*> mountedScrolls;
  mountedScrolls.swap(_initialScrolls);
  for (PeachScrollView* scroll : mountedScrolls) [scroll finishInitialMount];
  const auto valueStatus = peach_value_batch_end(core);
  if (valueStatus == PEACH_OK) {
    for (PeachScrollView* scroll : mountedScrolls) [scroll flushPendingScrollReport];
    [self flushScrollCommands];
  }
  noActions.reset();
  if (valueStatus != PEACH_OK) return valueStatus;
  [self announceChangedLiveRegions];
  if (!paintOnly) {
    // an ancestor can move a provider in window coordinates without changing its local bounds.
    for (PeachReservedRegions* regions in _reservedRegions) [regions setNeedsLayout];
    [self refreshGlassVisibilityForLayer:nil];
  } else if (_glassControls.count && changes.nodes.size() == 1) {
    if (CALayer* layer = _mounted.layer(changes.nodes.front()).backing) [self refreshGlassVisibilityForLayer:layer];
  } else if (_glassControls.count && !changes.nodes.empty()) {
    // several painted siblings can cover the same glass. share one clipping pass.
    std::vector<CALayer*> layers;
    layers.reserve(changes.nodes.size());
    for (uint32_t id : changes.nodes) {
      if (CALayer* backing = _mounted.layer(id).backing) layers.push_back(backing);
    }
    if (!layers.empty()) [self refreshGlassVisibilityForLayers:layers];
  }
  [self.gestures synchronizeAfterLayout:!paintOnly];
  if (_gpu.hasBackdropShaders) {
    if (_cssEffectsViewportDrawn || batchChanged) _backdropDirtyRect = CGRectInfinite;
    else {
      PeachBackdropOrder order;
      for (uint32_t id : originalChangedNodes) {
        const auto& entry = _mounted.layer(id);
        if (entry.backing && ![_gpu hasShaderForNode:entry.handle] &&
            !(entry.handle && [PeachFindNodeObject(_containers, entry.handle) isKindOfClass:PeachTableList.class]))
          [self markBackdropDirtyInLayer:entry.backing order:&order];
      }
      [self markBackdropDirtyForMotionsAndScrollCommands];
    }
  }
  const CGRect dirty = _backdropDirtyRect;
  _backdropDirtyRect = CGRectNull;
  [self drawCssBackdrops];
  const auto drawStatus = [_gpu draw:core backdropDirtyRect:dirty];
  for (PeachNavigation* navigation : navigations) {
    if (_cssViewTransitionCapturing && navigation.hasPendingStackTransition) {
      [navigation applyPendingStackAnimated:NO];
      if (UIWindow* window = self.window) {
        [window layoutIfNeeded];
        [self flushPendingSafeAreaInsets:NO];
      }
    } else if (navigation.hasPendingStackTransition) {
      __weak PeachNavigation* queued = navigation;
      const auto loop = CFRunLoopGetMain();
      const auto observer = CFRunLoopObserverCreateWithHandler(kCFAllocatorDefault,
        kCFRunLoopAfterWaiting, false, 1, ^(CFRunLoopObserverRef, CFRunLoopActivity) {
          [queued applyPendingStack];
        });
      CFRunLoopAddObserver(loop, observer, kCFRunLoopCommonModes);
      CFRelease(observer);
      CFRunLoopWakeUp(loop);
    } else [navigation applyPendingStack];
  }
  return drawStatus;
}
- (void)cancelEndedMotions:(peach_node)node {
  if (!_endedMotions.count) return;
  NSNumber* key = @(node);
  for (PeachMotion* motion in _endedMotions[key]) [motion cancel];
  [_endedMotions removeObjectForKey:key];
}
- (BOOL)transformMotion:(peach_node)node {
  for (NSNumber* property in _motions[@(node)])
    if (property.intValue <= PEACH_MOTION_ROTATE_Z) return YES;
  return NO;
}
- (BOOL)motion:(peach_node)node property:(peach_motion_property)property kernel:(const peach_kernel*)kernel
        outputs:(const uint32_t*)outputs count:(uint32_t)count {
  NSNumber* key = @(node);
  NSNumber* channel = @(property);
  if (PeachMotion* ended = _motions[key][channel]) {
    // the layer holds the value from before this motion until the next mount writes the
    // current one, and the app can stay busy for many frames before that.
    ended.completed = nil;
    if (!_endedMotions[key]) _endedMotions[key] = [NSMutableArray array];
    [_endedMotions[key] addObject:ended];
    [_motions[key] removeObjectForKey:channel];
    if (!_motions[key].count) [_motions removeObjectForKey:key];
    _dirtyAttachments.insert(node);
    _requestFrame();
  }
  if (!kernel) return YES;
  PeachMotion* motion = [PeachMotion motion:kernel property:property outputs:outputs count:count];
  if (!motion) return NO;
  __weak PeachMount* weakSelf = self;
  motion.completed = ^{
    PeachMount* owner = weakSelf;
    if (!owner) return;
    owner->_dirtyAttachments.insert(node);
    owner->_requestFrame();
  };
  if (!_motions[key]) {
    _motions[key] = [NSMutableDictionary dictionary];
  }
  _motions[key][channel] = motion;
  _dirtyAttachments.insert(node);
  return YES;
}
- (void)dealloc {
  [_imageZoomMarker setContent:nil];
  [self clearCssViewTransition];
  for (const auto& [containerNode, container] : _containers) {
    (void)containerNode;
    [container detach];
  }
#if ONE_GROUP_WEB
  for (PeachWebView* view in _webViews.allValues) [view close];
#endif
  for (const auto& entry : _mounted.rows) {
    if (entry.view) [entry.view removeFromSuperview];
    else [entry.backing removeFromSuperlayer];
  }
}
@end
