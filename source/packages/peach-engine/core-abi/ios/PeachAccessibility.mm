#import "PeachAccessibility.h"
#import "PeachScroll.h"
#import "PeachViewPool.h"
#import "PeachText.h"
#import <objc/runtime.h>
#include "../accessibility/accessibility.h"
#include "../core/core.h"
#include "peach_core_closure_fields.h"
#include <charconv>
#include <cstring>
#include <vector>

@interface PeachWorldElement : UIAccessibilityElement
@property(nonatomic, copy) BOOL (^activate)(void);
@end

@implementation PeachWorldElement
- (BOOL)accessibilityActivate { return self.activate && self.activate(); }
@end

@implementation PeachWorldAccessibility {
  __weak UIView* _view;
  peach_core* _core;
  peach_node _node;
  NSMutableDictionary<NSNumber*, PeachWorldElement*>* _elements;
}

- (instancetype)initWithView:(UIView*)view core:(peach_core*)core node:(peach_node)node {
  self = [super init];
  if (!self) return nil;
  _view = view;
  _core = core;
  _node = node;
  _elements = [NSMutableDictionary dictionary];
  return self;
}

- (BOOL)activate:(uint32_t)entity {
  return _view.window && peach::hit::activateWorldEntity(_core, _node, entity);
}

- (NSArray*)elements {
  UIView* view = _view;
  if (!view.window || view.hidden || PeachViewAccessibilityHidden(view)) return @[];
  const auto entities = peach::hit::worldElements(_core, _node);
  NSMutableArray* result = [NSMutableArray arrayWithCapacity:entities.size()];
  NSMutableSet* retained = [NSMutableSet setWithCapacity:entities.size()];
  const auto size = view.bounds.size;
  for (const auto& entity : entities) {
    const uint32_t id = entity.hit.entity;
    NSNumber* key = @(id);
    PeachWorldElement* element = _elements[key];
    if (!element) {
      element = [[PeachWorldElement alloc] initWithAccessibilityContainer:view];
      element.accessibilityTraits = UIAccessibilityTraitButton;
      element.accessibilityIdentifier = [NSString stringWithFormat:@"peach-world-%llu-%u", _node, id];
      __weak PeachWorldAccessibility* owner = self;
      element.activate = ^BOOL { return [owner activate:id]; };
      _elements[key] = element;
    }
    element.accessibilityLabel = [[NSString alloc] initWithBytes:entity.label.data() length:entity.label.size()
        encoding:NSUTF8StringEncoding];
    const auto& bounds = entity.bounds;
    element.accessibilityFrameInContainerSpace = CGRectMake(bounds.x * size.width, bounds.y * size.height,
        bounds.width * size.width, bounds.height * size.height);
    [retained addObject:key];
    [result addObject:element];
  }
  for (NSNumber* key in _elements.allKeys) if (![retained containsObject:key]) [_elements removeObjectForKey:key];
  return result;
}
@end

namespace {
bool displayContents(PeachBoxView* box) {
  // display: contents boxes generate no layout rect and never hit-test self.
  if ((box.peachHit & PEACH_MOUNT_HIT_SELF) || !CGRectIsEmpty(box.bounds)) return false;
  auto* core = box.hitLifetime ? box.hitCore : nullptr;
  const int slot = peach_core_impl::slotOf(core, box.peachNode);
  if (slot < 0) return false;
  const auto& layout = core->cold[slot].layout();
  return layout.unit[peach_core_style::k_display] &&
      layout.value[peach_core_style::k_display] == PEACH_ENUM_display_contents;
}

// a box with no accessibility semantics is a generic div, which webkit leaves out of the tree.
bool generic(PeachBoxView* box) {
  static const IMP base = class_getMethodImplementation(PeachBoxView.class, @selector(accessibilityElements));
  // automation keeps an explicitly listed zero-opacity view, so only a visible box dissolves.
  return !box.peachAccessibilityMask && !box.accessibilityOrder && box.alpha >= 0.01 &&
      class_getMethodImplementation(object_getClass(box), @selector(accessibilityElements)) == base;
}

PeachBoxView* transparentBox(id view) {
  if (![view isKindOfClass:PeachBoxView.class]) return nil;
  PeachBoxView* box = static_cast<PeachBoxView*>(view);
  return generic(box) || displayContents(box) ? box : nil;
}

void appendAccessibilityChild(NSMutableArray* result, id child) {
  PeachBoxView* box = transparentBox(child);
  if (!box) {
    [result addObject:child];
    return;
  }
  if (box.hidden || box.peachAccessibilityElementsHidden) return;
  NSArray* children = box.accessibilityOrder ? box.accessibilityOrder() :
      (PeachAccessibilityChildren(box) ?: box.subviews);
  for (id descendant in children)
    appendAccessibilityChild(result, descendant);
}

NSString* string(peach_accessibility_string value) {
  return value.len ? [[NSString alloc] initWithBytes:value.utf8 length:value.len encoding:NSUTF8StringEncoding] : nil;
}
NSString* valueForRecord(const peach_accessibility_record& record) {
  const auto flags = record.flags;
  if (record.role == PEACH_ACCESSIBILITY_ROLE_SWITCH) {
    if (flags & PEACH_ACCESSIBILITY_CHECKED) return @"1";
    if (flags & PEACH_ACCESSIBILITY_UNCHECKED) return @"0";
  }
  // webkit reads a toggle button's state and a heading's level as its value
  if (record.pressed) return @[@"0", @"1", @"2"][record.pressed - 1];
  NSString* value = string(record.value);
  if (!value && record.role == PEACH_ACCESSIBILITY_ROLE_HEADER && record.level)
    value = [NSString stringWithFormat:@"%u", record.level];
  const double span = record.range[1] - record.range[0];
  if (!value && record.has_range && span > 0)
    value = [NSNumberFormatter localizedStringFromNumber:@(record.range[2] / span)
      numberStyle:NSNumberFormatterPercentStyle];
  const auto state = PEACH_ACCESSIBILITY_CHECKED | PEACH_ACCESSIBILITY_UNCHECKED |
    PEACH_ACCESSIBILITY_MIXED | PEACH_ACCESSIBILITY_EXPANDED | PEACH_ACCESSIBILITY_BUSY;
  if (!(flags & state) && record.role != PEACH_ACCESSIBILITY_ROLE_CHECKBOX &&
      record.role != PEACH_ACCESSIBILITY_ROLE_RADIO) return value;
  NSMutableArray<NSString*>* parts = [NSMutableArray array];
  if (record.role == PEACH_ACCESSIBILITY_ROLE_CHECKBOX) [parts addObject:NSLocalizedString(@"checkbox", nil)];
  if (record.role == PEACH_ACCESSIBILITY_ROLE_RADIO) [parts addObject:NSLocalizedString(@"radio button", nil)];
  if (flags & PEACH_ACCESSIBILITY_CHECKED) [parts addObject:NSLocalizedString(@"checked", nil)];
  if (flags & PEACH_ACCESSIBILITY_UNCHECKED) [parts addObject:NSLocalizedString(@"unchecked", nil)];
  if (flags & PEACH_ACCESSIBILITY_MIXED) [parts addObject:NSLocalizedString(@"mixed", nil)];
  if (flags & PEACH_ACCESSIBILITY_EXPANDED) [parts addObject:NSLocalizedString(@"expanded", nil)];
  if (flags & PEACH_ACCESSIBILITY_BUSY) [parts addObject:NSLocalizedString(@"busy", nil)];
  if (value) [parts addObject:value];
  return [parts componentsJoinedByString:@", "];
}
}

NSArray* PeachAccessibilityFlattenContents(NSArray* children) {
  const NSUInteger count = children.count;
  if (!count) return nil;
  NSUInteger first = NSNotFound;
  for (NSUInteger index = 0; index < count; ++index) {
    if (transparentBox(children[index])) {
      first = index;
      break;
    }
  }
  if (first == NSNotFound) return nil;
  // uikit would also prune a contents box's descendants for its empty bounds.
  NSMutableArray* result = [NSMutableArray arrayWithCapacity:count];
  for (NSUInteger index = 0; index < first; ++index) [result addObject:children[index]];
  for (NSUInteger index = first; index < count; ++index)
    appendAccessibilityChild(result, children[index]);
  return result;
}

// reading UIView.accessibilityElementsHidden hits UIKit's AXSideStorage lock on every view
// and triggers a SpringBoard passcode IPC on UIWindow; peach views mirror the flag locally.
BOOL PeachViewAccessibilityHidden(UIView* view) {
  if ([view isKindOfClass:PeachBoxView.class])
    return static_cast<PeachBoxView*>(view).peachAccessibilityElementsHidden;
  if ([view isKindOfClass:PeachScrollView.class])
    return static_cast<PeachScrollView*>(view).peachAccessibilityElementsHidden;
  if ([view isKindOfClass:UIWindow.class]) return NO;
  return view.accessibilityElementsHidden;
}

namespace {
// hoist the host view's ancestor visibility and clip rects once per container walk instead
// of re-walking the UIView hierarchy up to UIWindow for every passive paragraph layer.
struct FlatAccessibilityAncestors {
  UIView* host;
  bool resolved = false;
  bool hidden = false;
  std::vector<CGRect> clips;

  void resolve() {
    if (resolved) return;
    resolved = true;
    for (UIView* ancestor = host; ancestor && ![ancestor isKindOfClass:UIWindow.class]; ancestor = ancestor.superview) {
      if (PeachViewAccessibilityHidden(ancestor)) {
        hidden = true;
        return;
      }
      const BOOL clipsBounds = [ancestor isKindOfClass:PeachScrollView.class]
        ? static_cast<PeachScrollView*>(ancestor).clipsProgrammaticScroll : ancestor.clipsToBounds;
      if (clipsBounds) clips.push_back([ancestor convertRect:ancestor.bounds toView:host]);
    }
  }
};

bool hasFlatAccessibility(CALayer* layer) {
  if (layer.hidden || layer.opacity < 0.01) return false;
  if ([layer isKindOfClass:PeachPassiveParagraphLayer.class]) return true;
  for (CALayer* child in layer.sublayers)
    if (hasFlatAccessibility(child)) return true;
  return false;
}

void appendFlatAccessibility(NSMutableArray* result, CALayer* layer, FlatAccessibilityAncestors& ancestors) {
  if (layer.hidden || layer.opacity < 0.01) return;
  if ([layer isKindOfClass:PeachPassiveParagraphLayer.class]) {
    PeachPassiveParagraphLayer* para = static_cast<PeachPassiveParagraphLayer*>(layer);
    if (!para.hasRasterLayout) ancestors.resolve();
    if (UIAccessibilityElement* text = [para
        accessibilityElementInView:ancestors.host
                    ancestorHidden:ancestors.hidden
                     ancestorClips:ancestors.clips.data()
                         clipCount:ancestors.clips.size()])
      [result addObject:text];
    return;
  }
  for (CALayer* child in layer.sublayers) appendFlatAccessibility(result, child, ancestors);
}
}

// uikit keeps the container recorded by the last read of a parent's accessibilityElements after a pooled
// or reparented view leaves that parent; once the old parent sits below the view, uikit's upward
// container walk (custom actions, frames) never ends
id PeachAccessibilityContainer(UIView* view, id recorded) {
  return recorded != view && [recorded isKindOfClass:UIView.class] && [view isDescendantOfView:recorded]
    ? recorded : view.superview;
}

NSArray* PeachAccessibilityChildren(UIView* view) {
  if (PeachViewAccessibilityHidden(view)) return @[];
  NSArray<CALayer*>* sublayers = view.layer.sublayers;
  const NSUInteger sublayerCount = sublayers.count;
  if (!sublayerCount) return nil;
  NSArray<UIView*>* subviews = view.subviews;
  // common case: every sublayer is a direct subview's backing layer, so no flat text exists.
  if (sublayerCount == subviews.count) {
    bool allDirect = true;
    for (NSUInteger i = 0; i < sublayerCount; ++i) {
      if (sublayers[i] != subviews[i].layer) {
        allDirect = false;
        break;
      }
    }
    if (allDirect) return PeachAccessibilityFlattenContents(subviews);
  }
  bool foundFlatLayer = false;
  for (CALayer* layer in sublayers) {
    id delegate = layer.delegate;
    UIView* child = [delegate isKindOfClass:UIView.class] ? delegate : nil;
    if (child && child.superview == view && child.layer == layer) continue;
    if (hasFlatAccessibility(layer)) {
      foundFlatLayer = true;
      break;
    }
  }
  if (!foundFlatLayer) return PeachAccessibilityFlattenContents(subviews);
  NSMutableArray* children = [NSMutableArray arrayWithCapacity:sublayerCount];
  FlatAccessibilityAncestors ancestors{view};
  bool foundFlatText = false;
  for (CALayer* layer in sublayers) {
    id delegate = layer.delegate;
    UIView* child = [delegate isKindOfClass:UIView.class] ? delegate : nil;
    if (child && child.superview == view && child.layer == layer) {
      [children addObject:child];
    } else {
      const NSUInteger previous = children.count;
      appendFlatAccessibility(children, layer, ancestors);
      foundFlatText |= children.count != previous;
    }
  }
  if (!foundFlatText) return PeachAccessibilityFlattenContents(subviews);
  // an explicit array bypasses uikit's leading-edge order for text on the same line.
  const BOOL rtl = view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
  for (NSUInteger start = 0; start < children.count;) {
    id first = children[start];
    if (![first isKindOfClass:UIAccessibilityElement.class]) {
      ++start;
      continue;
    }
    const CGFloat y = CGRectGetMinY([first accessibilityFrameInContainerSpace]);
    NSUInteger end = start + 1;
    for (; end < children.count; ++end) {
      id sibling = children[end];
      if (![sibling isKindOfClass:UIAccessibilityElement.class] ||
          CGRectGetMinY([sibling accessibilityFrameInContainerSpace]) != y) break;
    }
    if (end - start > 1) {
      const NSRange line = NSMakeRange(start, end - start);
      NSArray* ordered = [[children subarrayWithRange:line] sortedArrayWithOptions:NSSortStable
        usingComparator:^NSComparisonResult(UIAccessibilityElement* left, UIAccessibilityElement* right) {
          const CGRect a = left.accessibilityFrameInContainerSpace, b = right.accessibilityFrameInContainerSpace;
          const CGFloat leading = rtl ? CGRectGetMaxX(b) - CGRectGetMaxX(a) : CGRectGetMinX(a) - CGRectGetMinX(b);
          return leading < 0 ? NSOrderedAscending : leading > 0 ? NSOrderedDescending : NSOrderedSame;
        }];
      [children replaceObjectsInRange:line withObjectsFromArray:ordered];
    }
    start = end;
  }
  return PeachAccessibilityFlattenContents(children) ?: children;
}

namespace {
NSString* computed(size_t (*read)(peach_core*, peach_node, char*, size_t), peach_core* core, peach_node node) {
  const size_t length = read(core, node, nullptr, 0);
  if (!length) return nil;
  std::vector<char> text(length);
  read(core, node, text.data(), text.size());
  return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}
}
NSString* PeachAccessibilityLabel(peach_core* core, peach_node node) {
  return computed(peach_accessibility_label, core, node);
}
// the words of a box that holds only text, nil for a container of other elements
NSString* PeachAccessibilityText(peach_core* core, peach_node node) {
  const int slot = peach_core_impl::slotOf(core, node);
  if (slot < 0) return nil;
  auto& table = *core->table;
  const int first = table.integers(slot)[peach_scene::kFirstChild];
  for (int child = first; child >= 0; child = table.integers(child)[peach_scene::kNextSibling])
    if (table.slot(child).kind != PEACH_NODE_TEXT) return nil;
  return first >= 0 ? computed(peach_accessibility_text, core, node) : nil;
}
namespace {
size_t formatDefaultIdentifier(peach_node node, char (&buf)[32]) {
  std::memcpy(buf, "peach-", 6);
  const auto result = std::to_chars(buf + 6, buf + sizeof(buf) - 1, static_cast<unsigned long long>(node));
  *result.ptr = '\0';
  return static_cast<size_t>(result.ptr - buf);
}
} // namespace

NSString* PeachAccessibilityDefaultIdentifier(peach_node node) {
  char buf[32];
  const size_t length = formatDefaultIdentifier(node, buf);
  return [[NSString alloc] initWithBytes:buf length:length encoding:NSASCIIStringEncoding];
}

AXCustomContentReturnBlock PeachAccessibilityRowContent(peach_core* core, peach_node node, id lifetime) {
  __weak id active = lifetime;
  return ^NSArray<AXCustomContent*>* {
    peach_accessibility_record record;
    if (!active || peach_accessibility_read(core, node, &record) != PEACH_OK ||
        !record.position_in_set || record.set_size <= 0) return nil;
    NSString* position = [NSNumberFormatter localizedStringFromNumber:@(record.position_in_set)
      numberStyle:NSNumberFormatterDecimalStyle];
    NSString* count = [NSNumberFormatter localizedStringFromNumber:@(record.set_size)
      numberStyle:NSNumberFormatterDecimalStyle];
    NSString* value = [NSString stringWithFormat:NSLocalizedString(@"%@ of %@", nil), position, count];
    AXCustomContent* content = [AXCustomContent customContentWithLabel:NSLocalizedString(@"Row", nil) value:value];
    content.importance = AXCustomContentImportanceHigh;
    return @[content];
  };
}

namespace {
char interactionKey;
char largeTitleKey;

enum PeachAxBit : uint32_t {
  kAxElement = 1u << 0,
  kAxHidden = 1u << 1,
  kAxTraits = 1u << 2,
  kAxIdentifier = 1u << 3,
  kAxLabel = 1u << 4,
  kAxLanguage = 1u << 5,
  kAxValue = 1u << 6,
  kAxHint = 1u << 7,
  kAxCustomActions = 1u << 8,
  kAxPerformAction = 1u << 9,
  kAxNameBlock = 1u << 10,
  kAxDescBlock = 1u << 11,
  kAxCustomContent = 1u << 12,
  kAxModal = 1u << 13,
  kAxGroup = 1u << 14,
  kAxContainer = 1u << 15,
  kAxIgnoresInvert = 1u << 16,
  kAxNoInteraction = 1u << 17,
  kAxLargeViewer = 1u << 18,
  kAxLargeTitle = 1u << 19,
};
} // namespace

void PeachResetBoxAccessibility(PeachBoxView* box) {
  if (!box.peachAccessibilityApplied) return;
  const uint32_t mask = box.peachAccessibilityMask;
  box.peachAccessibilityApplied = NO;
  box.peachAccessibilityMask = 0;
  if (!mask) {
    if (box.peachAccessibilityElementsHidden) box.accessibilityElementsHidden = NO;
    return;
  }
  if (mask & kAxElement) box.isAccessibilityElement = NO;
  if ((mask & kAxHidden) || box.peachAccessibilityElementsHidden) box.accessibilityElementsHidden = NO;
  if (mask & kAxTraits) box.accessibilityTraits = UIAccessibilityTraitNone;
  if (mask & kAxIdentifier) box.accessibilityIdentifier = nil;
  if (mask & kAxLabel) box.accessibilityLabel = nil;
  if (mask & kAxLanguage) box.accessibilityLanguage = nil;
  if (mask & kAxValue) box.accessibilityValue = nil;
  if (mask & kAxHint) box.accessibilityHint = nil;
  if (mask & kAxCustomActions) box.accessibilityCustomActions = nil;
  if (mask & kAxPerformAction) box.performAccessibilityAction = nil;
  if (mask & kAxNameBlock) box.accessibilityName = nil;
  if (mask & kAxDescBlock) box.accessibilityDescription = nil;
  if (mask & kAxCustomContent) box.accessibilityCustomContentBlock = nil;
  if (mask & kAxModal) box.accessibilityViewIsModal = NO;
  if (mask & kAxGroup) box.shouldGroupAccessibilityChildren = NO;
  if (mask & kAxContainer) box.accessibilityContainerType = UIAccessibilityContainerTypeNone;
  if (mask & kAxIgnoresInvert) box.accessibilityIgnoresInvertColors = NO;
  if (mask & kAxNoInteraction) box.accessibilityRespondsToUserInteraction = YES;
  if (mask & kAxLargeViewer) {
    box.showsLargeContentViewer = NO;
    for (id<UIInteraction> interaction in box.interactions.copy)
      if ([interaction isKindOfClass:UILargeContentViewerInteraction.class])
        [box removeInteraction:interaction];
  }
  if (mask & kAxLargeTitle) box.largeContentTitle = nil;
}

void PeachApplyAccessibility(UIView* view, peach_core* core, peach_node node,
    const peach_accessibility_record& record, id lifetime) {
  __weak id active = lifetime;
  PeachBoxView* box = [view isKindOfClass:PeachBoxView.class] ? static_cast<PeachBoxView*>(view) : nil;
  const uint32_t oldMask = box ? box.peachAccessibilityMask : 0;
  uint32_t newMask = 0;
  if (box) box.peachAccessibilityApplied = YES;
  const auto flags = record.flags;
  BOOL isElement = NO;
  if (flags & (PEACH_ACCESSIBILITY_ELEMENT | PEACH_ACCESSIBILITY_EXCLUDED)) {
    isElement = (flags & PEACH_ACCESSIBILITY_ELEMENT) != 0;
    if (!box || isElement || (oldMask & kAxElement)) view.isAccessibilityElement = isElement;
    if (isElement) newMask |= kAxElement;
  } else if (box) {
    if (oldMask & kAxElement) view.isAccessibilityElement = NO;
  } else {
    isElement = view.isAccessibilityElement;
  }
  const BOOL hidden = (flags & PEACH_ACCESSIBILITY_HIDDEN) != 0;
  if (!box || box.peachAccessibilityElementsHidden != hidden) view.accessibilityElementsHidden = hidden;
  if (hidden) newMask |= kAxHidden;
  const BOOL isModal = (flags & PEACH_ACCESSIBILITY_MODAL) != 0;
  if (!box || isModal || (oldMask & kAxModal)) view.accessibilityViewIsModal = isModal;
  if (isModal) newMask |= kAxModal;
  const BOOL shouldGroup = (flags & PEACH_ACCESSIBILITY_GROUP) != 0;
  if (!box || shouldGroup || (oldMask & kAxGroup)) view.shouldGroupAccessibilityChildren = shouldGroup;
  if (shouldGroup) newMask |= kAxGroup;
  static const UIAccessibilityContainerType containers[] = {UIAccessibilityContainerTypeNone,
    UIAccessibilityContainerTypeList, UIAccessibilityContainerTypeDataTable,
    UIAccessibilityContainerTypeLandmark, UIAccessibilityContainerTypeSemanticGroup};
  const UIAccessibilityContainerType containerType = containers[record.container];
  if (!box || containerType != UIAccessibilityContainerTypeNone || (oldMask & kAxContainer))
    view.accessibilityContainerType = containerType;
  if (containerType != UIAccessibilityContainerTypeNone) newMask |= kAxContainer;
  static const UIAccessibilityTraits roles[] = {UIAccessibilityTraitNone, UIAccessibilityTraitButton,
    UIAccessibilityTraitLink, UIAccessibilityTraitImage, UIAccessibilityTraitStaticText, UIAccessibilityTraitHeader,
    UIAccessibilityTraitSearchField, UIAccessibilityTraitAdjustable,
    0x20000000000001ULL, // react native's switch trait in rctconversions.h
    UIAccessibilityTraitKeyboardKey, UIAccessibilityTraitNone, UIAccessibilityTraitSummaryElement,
    UIAccessibilityTraitNone, UIAccessibilityTraitNone, UIAccessibilityTraitImage | UIAccessibilityTraitButton,
    UIAccessibilityTraitTabBar, UIAccessibilityTraitUpdatesFrequently};
  UIAccessibilityTraits baseTraits = UIAccessibilityTraitNone;
  if (!box) {
    static char baselineKey;
    NSNumber* baseline = objc_getAssociatedObject(view, &baselineKey);
    if (!baseline) { baseline = @(view.accessibilityTraits); objc_setAssociatedObject(view, &baselineKey, baseline, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
    baseTraits = baseline.unsignedLongLongValue;
  }
  UIAccessibilityTraits traits = record.role ? roles[record.role] : baseTraits;
  if (flags & PEACH_ACCESSIBILITY_DISABLED) traits |= UIAccessibilityTraitNotEnabled;
  if (flags & PEACH_ACCESSIBILITY_SELECTED) traits |= UIAccessibilityTraitSelected;
  if (record.pressed) traits |= UIAccessibilityTraitToggleButton;
  if (!box || traits != UIAccessibilityTraitNone || (oldMask & kAxTraits)) view.accessibilityTraits = traits;
  if (traits != UIAccessibilityTraitNone) newMask |= kAxTraits;
  // elements it names by id label and describe it, read from the core as they stand
  const BOOL labelled = record.relation_count[PEACH_ACCESSIBILITY_LABELLED_BY] != 0 ||
    record.html_label == PEACH_ACCESSIBILITY_HTML_LABELABLE ||
    record.html_label == PEACH_ACCESSIBILITY_HTML_FIELDSET;
  const BOOL described = record.relation_count[PEACH_ACCESSIBILITY_DESCRIBED_BY] != 0;
  NSString* label = labelled ? PeachAccessibilityLabel(core, node) : string(record.label);
  if (!box || label || (oldMask & kAxLabel)) view.accessibilityLabel = label;
  if (label) newMask |= kAxLabel;
  NSString* hint = described ? computed(peach_accessibility_description, core, node) : string(record.hint);
  if (!box || hint || (oldMask & kAxHint)) view.accessibilityHint = hint;
  if (hint) newMask |= kAxHint;
  NSString* language = string(record.language);
  if (!box || language || (oldMask & kAxLanguage)) view.accessibilityLanguage = language;
  if (language) newMask |= kAxLanguage;
  NSString* value = valueForRecord(record);
  if (!box || value || (oldMask & kAxValue)) view.accessibilityValue = value;
  if (value) newMask |= kAxValue;
  NSString* identifier = string(record.identifier);
  if (!identifier && (!box || isElement ||
      record.container || (flags & PEACH_ACCESSIBILITY_GROUP))) {
    char buf[32];
    const size_t length = formatDefaultIdentifier(node, buf);
    NSString* existing = (!box || (oldMask & kAxIdentifier)) ? view.accessibilityIdentifier : nil;
    const char* existingUtf8 = existing ? existing.UTF8String : nullptr;
    if (existingUtf8 && std::strcmp(existingUtf8, buf) == 0) {
      identifier = existing;
    } else {
      identifier = [[NSString alloc] initWithBytes:buf length:length encoding:NSASCIIStringEncoding];
    }
  }
  if (!box || identifier || (oldMask & kAxIdentifier)) {
    NSString* current = (!box || (oldMask & kAxIdentifier)) ? view.accessibilityIdentifier : nil;
    if (current != identifier && !(identifier && [current isEqualToString:identifier])) {
      view.accessibilityIdentifier = identifier;
    }
  }
  if (identifier) newMask |= kAxIdentifier;
  const BOOL ignoresInvert = (flags & PEACH_ACCESSIBILITY_IGNORES_INVERT_COLORS) != 0;
  if (!box || ignoresInvert || (oldMask & kAxIgnoresInvert)) view.accessibilityIgnoresInvertColors = ignoresInvert;
  if (ignoresInvert) newMask |= kAxIgnoresInvert;
  const BOOL noInteraction = (flags & PEACH_ACCESSIBILITY_NO_INTERACTION) != 0;
  if (box) {
    if (noInteraction != ((oldMask & kAxNoInteraction) != 0)) {
      view.accessibilityRespondsToUserInteraction = !noInteraction;
    }
    if (noInteraction) newMask |= kAxNoInteraction;
  } else if (noInteraction != [objc_getAssociatedObject(view, &interactionKey) boolValue]) {
    view.accessibilityRespondsToUserInteraction = !noInteraction;
    objc_setAssociatedObject(view, &interactionKey, noInteraction ? @YES : nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  const BOOL showsLargeContent = (flags & PEACH_ACCESSIBILITY_LARGE_CONTENT_VIEWER) != 0;
  if (box) {
    if (showsLargeContent != ((oldMask & kAxLargeViewer) != 0)) {
      view.showsLargeContentViewer = showsLargeContent;
      if (showsLargeContent) [view addInteraction:[UILargeContentViewerInteraction new]];
      else for (id<UIInteraction> interaction in view.interactions.copy)
        if ([interaction isKindOfClass:UILargeContentViewerInteraction.class]) [view removeInteraction:interaction];
    }
    if (showsLargeContent) newMask |= kAxLargeViewer;
  } else if (showsLargeContent != view.showsLargeContentViewer) {
    view.showsLargeContentViewer = showsLargeContent;
    if (showsLargeContent) [view addInteraction:[UILargeContentViewerInteraction new]];
    else for (id<UIInteraction> interaction in view.interactions.copy)
      if ([interaction isKindOfClass:UILargeContentViewerInteraction.class]) [view removeInteraction:interaction];
  }
  NSString* largeTitle = string(record.large_content_title);
  if (box) {
    if (largeTitle || (oldMask & kAxLargeTitle)) view.largeContentTitle = largeTitle;
    if (largeTitle) newMask |= kAxLargeTitle;
  } else if (largeTitle || objc_getAssociatedObject(view, &largeTitleKey)) {
    view.largeContentTitle = largeTitle;
    objc_setAssociatedObject(view, &largeTitleKey, largeTitle ? @YES : nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  NSMutableArray* actions = record.action_count ? [NSMutableArray arrayWithCapacity:record.action_count] : nil;
  for (uint32_t index = 0; index < record.action_count; ++index) {
    peach_accessibility_action action{};
    peach_accessibility_action_read(core, node, index, &action);
    NSString* name = string(action.name);
    [actions addObject:[[UIAccessibilityCustomAction alloc] initWithName:string(action.label) ?: name
      actionHandler:^BOOL(UIAccessibilityCustomAction*) { return active && peach_accessibility_perform(core, node, index) == PEACH_OK; }]];
  }
  if (!box || actions || (oldMask & kAxCustomActions)) view.accessibilityCustomActions = actions;
  if (actions) newMask |= kAxCustomActions;
  if (box) {
    if (isElement) {
      box.accessibilityCustomContentBlock = PeachAccessibilityRowContent(core, node, lifetime);
      newMask |= kAxCustomContent;
    } else if (oldMask & kAxCustomContent) {
      box.accessibilityCustomContentBlock = nil;
    }
    if (flags & (PEACH_ACCESSIBILITY_ACTIVATE | PEACH_ACCESSIBILITY_ESCAPE |
        PEACH_ACCESSIBILITY_MAGIC_TAP | PEACH_ACCESSIBILITY_ADJUST)) {
      box.performAccessibilityAction = ^BOOL(uint32_t action) {
        return active && peach_accessibility_perform(core, node, action) == PEACH_OK;
      };
      newMask |= kAxPerformAction;
    } else if (oldMask & kAxPerformAction) {
      box.performAccessibilityAction = nil;
    }
    const int slot = peach_core_impl::slotOf(core, node);
    const bool textRuns = slot >= 0 && peach_core_impl::accessibilityTextRuns(core, slot);
    if (textRuns && !labelled && !record.label.len) {
      box.accessibilityName = ^NSString* {
        return active ? computed(peach_accessibility_text, core, node) : nil;
      };
      newMask |= kAxNameBlock;
    } else if (labelled || ((flags & PEACH_ACCESSIBILITY_ELEMENT) && !record.label.len)) {
      box.accessibilityName = ^NSString* {
        return active ? PeachAccessibilityLabel(core, node) : nil;
      };
      newMask |= kAxNameBlock;
    } else if (oldMask & kAxNameBlock) {
      box.accessibilityName = nil;
    }
    if (described) {
      box.accessibilityDescription = ^NSString* {
        return active ? computed(peach_accessibility_description, core, node) : nil;
      };
      newMask |= kAxDescBlock;
    } else if (oldMask & kAxDescBlock) {
      box.accessibilityDescription = nil;
    }
    box.peachAccessibilityMask = newMask;
  }
}
