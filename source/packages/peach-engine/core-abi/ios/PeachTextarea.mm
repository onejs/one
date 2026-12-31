#import "PeachTextarea.h"
#import "PeachText.h"
#import "PeachKeyboard.h"
#import "PeachProfiler.h"
#import "PeachSimulatorTestSession.h"
#include "../peach_core_dom_text.h"
#include "../peach_core_focus.h"
#include <cstring>
#include <vector>

static CGFloat peachMultilineBottomOffset(UITextView* view, UIEdgeInsets inset) {
  return view.contentSize.height + inset.bottom - CGRectGetHeight(view.bounds);
}

void PeachRevealMultilineCaret(UITextView* view) {
  if (!view.scrollEnabled || view.isTracking || view.isDecelerating) return;
  const UIEdgeInsets inset = view.adjustedContentInset;
  const CGFloat bottom = peachMultilineBottomOffset(view, inset);
  if (bottom <= -inset.top) return;
  if (!view.isFirstResponder) {
    const CGPoint offset = view.contentOffset;
    if (offset.y != bottom) [view setContentOffset:CGPointMake(offset.x, bottom) animated:NO];
    return;
  }
  const NSRange selection = view.selectedRange;
  if (selection.location == NSNotFound) return;
  if (!selection.length && selection.location == view.textStorage.length) {
    const CGPoint offset = view.contentOffset;
    if (offset.y != bottom) [view setContentOffset:CGPointMake(offset.x, bottom) animated:NO];
  } else {
    [view scrollRangeToVisible:NSMakeRange(NSMaxRange(selection), 0)];
  }
}

static UITextAutocapitalizationType peachCapitalization(NSString* value) {
  value = value.lowercaseString;
  if ([value isEqualToString:@"none"] || [value isEqualToString:@"off"] || [value isEqualToString:@"never"])
    return UITextAutocapitalizationTypeNone;
  if ([value isEqualToString:@"words"]) return UITextAutocapitalizationTypeWords;
  if ([value isEqualToString:@"characters"]) return UITextAutocapitalizationTypeAllCharacters;
  return UITextAutocapitalizationTypeSentences;
}

static UIKeyboardType peachTextKeyboard(NSString* mode, NSString* type) {
  NSString* choice = mode.length ? mode : type;
  if ([choice isEqualToString:@"numeric"]) return UIKeyboardTypeNumberPad;
  if ([choice isEqualToString:@"decimal"] || [choice isEqualToString:@"number"]) return UIKeyboardTypeDecimalPad;
  if ([choice isEqualToString:@"tel"]) return UIKeyboardTypePhonePad;
  if ([choice isEqualToString:@"email"]) return UIKeyboardTypeEmailAddress;
  if ([choice isEqualToString:@"url"]) return UIKeyboardTypeURL;
  if ([choice isEqualToString:@"search"]) return UIKeyboardTypeWebSearch;
  return UIKeyboardTypeDefault;
}

static UIReturnKeyType peachReturnKey(NSString* hint) {
  if ([hint isEqualToString:@"done"]) return UIReturnKeyDone;
  if ([hint isEqualToString:@"go"]) return UIReturnKeyGo;
  if ([hint isEqualToString:@"next"]) return UIReturnKeyNext;
  if ([hint isEqualToString:@"search"]) return UIReturnKeySearch;
  if ([hint isEqualToString:@"send"]) return UIReturnKeySend;
  return UIReturnKeyDefault;
}

static UITextContentType peachTextContent(NSString* autocomplete) {
  if (!autocomplete.length) return nil;
  NSCharacterSet* ws = NSCharacterSet.whitespaceAndNewlineCharacterSet;
  NSUInteger end = autocomplete.length;
  while (end > 0 && [ws characterIsMember:[autocomplete characterAtIndex:end - 1]]) --end;
  if (end == 0) return nil;
  NSUInteger start = end;
  while (start > 0 && ![ws characterIsMember:[autocomplete characterAtIndex:start - 1]]) --start;
  NSString* token = (start == 0 && end == autocomplete.length)
    ? autocomplete
    : [autocomplete substringWithRange:NSMakeRange(start, end - start)];
  if ([token isEqualToString:@"webauthn"]) return UITextContentTypeUsername;
  static NSDictionary<NSString*, UITextContentType>* types = @{
    @"off": @"",
    @"name": UITextContentTypeName, @"given-name": UITextContentTypeGivenName, @"family-name": UITextContentTypeFamilyName,
    @"email": UITextContentTypeEmailAddress, @"tel": UITextContentTypeTelephoneNumber, @"url": UITextContentTypeURL,
    @"username": UITextContentTypeUsername, @"current-password": UITextContentTypePassword,
    @"new-password": UITextContentTypeNewPassword, @"one-time-code": UITextContentTypeOneTimeCode,
    @"street-address": UITextContentTypeFullStreetAddress, @"postal-code": UITextContentTypePostalCode,
    @"organization": UITextContentTypeOrganizationName, @"cc-number": UITextContentTypeCreditCardNumber,
  };
  return types[token];
}

// focus can land before the editor joins a window (a screen still being pushed or
// presented), and becomeFirstResponder refuses until then. the editor fills the
// node's border box, so its own hit area also takes the node's hit slop.
static BOOL peachEditorContains(UIView* editor, peach_core* core, peach_node node, CGPoint point) {
  const CGPoint origin = editor.bounds.origin;
  return peach_mount_hit_slop_contains(core, node, point.x - origin.x, point.y - origin.y);
}
typedef BOOL (^PeachComposition)(NSString*, BOOL);
#define PEACH_MARKED_TEXT_METHODS \
- (void)setMarkedText:(NSString*)text selectedRange:(NSRange)range { \
  if (!_composition || _composition(text ?: @"", YES)) { \
    [super setMarkedText:text selectedRange:range]; \
    if (_composition) _composition(text ?: @"", NO); \
  } \
} \
- (void)unmarkText { \
  [super unmarkText]; \
  if (_composition) _composition(nil, NO); \
}

@interface PeachTextareaView : UITextView
@property(nonatomic, copy) PeachComposition composition;
@property(nonatomic, copy) void (^attached)(void);
@property(nonatomic) peach_core* core;
@property(nonatomic) peach_node node;
@property(nonatomic) BOOL pullsKeyboardWhenTextFits;
@property(nonatomic, strong) NSTextContainer* sizingContainer;
@end
@implementation PeachTextareaView
PEACH_MARKED_TEXT_METHODS
- (void)didMoveToWindow { [super didMoveToWindow]; if (self.window && _attached) _attached(); }
- (void)setPullsKeyboardWhenTextFits:(BOOL)pulls {
  if (_pullsKeyboardWhenTextFits == pulls) return;
  _pullsKeyboardWhenTextFits = pulls;
  [self setNeedsLayout];
}
- (void)layoutSubviews {
  [super layoutSubviews];
  if (!_pullsKeyboardWhenTextFits && !self.alwaysBounceVertical) return;
  const UIEdgeInsets inset = self.adjustedContentInset;
  const BOOL pulls = _pullsKeyboardWhenTextFits && peachMultilineBottomOffset(self, inset) <= -inset.top;
  if (self.alwaysBounceVertical == pulls) return;
  self.alwaysBounceVertical = pulls;
  self.keyboardDismissMode = pulls ? UIScrollViewKeyboardDismissModeInteractive : UIScrollViewKeyboardDismissModeNone;
}
- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent*)event {
  return [super pointInside:point withEvent:event] || peachEditorContains(self, _core, _node, point);
}
@end

// the blocks unicode keeps for the scripts read from right to left, and the marks that turn a text
static NSCharacterSet* PeachRightToLeftCharacters() {
  static NSCharacterSet* const characters = [] {
    NSMutableCharacterSet* set = [NSMutableCharacterSet characterSetWithCharactersInString:@"\u200f\u202b\u202e\u2067"];
    for (const NSRange block : {NSMakeRange(0x590, 0x370), NSMakeRange(0xFB1D, 0x2E3), NSMakeRange(0xFE70, 0x90),
                                NSMakeRange(0x10800, 0x800), NSMakeRange(0x1E800, 0x800)})
      [set addCharactersInRange:block];
    return [set copy];
  }();
  return characters;
}

// uikit lays each text it is given out in an editor, with a caret and a selection, though nobody is in the field.
// a label draws the text of a field at rest, and the editor takes it once somebody comes to it
@interface PeachTextareaField : UITextField
@property(nonatomic) UIEdgeInsets textContainerInset;
@property(nonatomic, copy) PeachComposition composition;
@property(nonatomic, copy) void (^attached)(void);
@property(nonatomic) peach_core* core;
@property(nonatomic) peach_node node;
- (BOOL)readsLeftToRight:(NSString*)text;
- (void)rest:(NSString*)text;
- (void)wake;
@end
@implementation PeachTextareaField {
  UILabel* _label;
  NSString* _resting;
}
PEACH_MARKED_TEXT_METHODS
- (BOOL)readsLeftToRight:(NSString*)text {
  return self.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionLeftToRight &&
    ![text rangeOfCharacterFromSet:PeachRightToLeftCharacters()].length;
}
- (void)rest:(NSString*)text {
  if (!_label) {
    _label = [[UILabel alloc] initWithFrame:[self textRectForBounds:self.bounds]];
    _label.isAccessibilityElement = NO;
    _label.font = self.font;
    _label.textColor = self.textColor;
    _label.textAlignment = self.textAlignment;
    [self addSubview:_label];
  }
  if ([super text].length) [super setText:@""];
  _resting = [text copy];
  NSNumber* spacing = self.defaultTextAttributes[NSKernAttributeName];
  if (spacing) _label.attributedText = [[NSAttributedString alloc] initWithString:_resting
      attributes:@{NSKernAttributeName: spacing, NSFontAttributeName: self.font}];
  else _label.text = _resting;
  _label.hidden = NO;
}
- (void)setLetterSpacing:(CGFloat)spacing {
  NSMutableDictionary* attrs = [self.defaultTextAttributes mutableCopy];
  attrs[NSKernAttributeName] = spacing ? @(spacing) : nil;
  self.defaultTextAttributes = attrs;
  if (_resting) [self rest:_resting];
}
- (void)wake {
  if (_resting) self.text = _resting;
}
- (NSString*)text { return _resting ?: [super text]; }
- (void)setText:(NSString*)text {
  _resting = nil;
  _label.hidden = YES;
  [super setText:text];
}
- (NSString*)accessibilityValue { return _resting ?: [super accessibilityValue]; }
- (void)setFont:(UIFont*)font { [super setFont:font]; _label.font = font; }
- (void)setTextAlignment:(NSTextAlignment)alignment { [super setTextAlignment:alignment]; _label.textAlignment = alignment; }
- (void)setTextColor:(UIColor*)color { [super setTextColor:color]; _label.textColor = color; }
- (void)layoutSubviews {
  [super layoutSubviews];
  if (_label) _label.frame = [self textRectForBounds:self.bounds];
}
// a tap places the caret, and a drop its text, by the editor's own
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  UIView* hit = [super hitTest:point withEvent:event];
  if (hit) [self wake];
  return hit;
}
- (CGRect)textRectForBounds:(CGRect)bounds {
  return UIEdgeInsetsInsetRect([super textRectForBounds:bounds], _textContainerInset);
}
- (CGRect)editingRectForBounds:(CGRect)bounds { return [self textRectForBounds:bounds]; }
- (CGRect)placeholderRectForBounds:(CGRect)bounds { return [self textRectForBounds:bounds]; }
- (void)didMoveToWindow { [super didMoveToWindow]; if (self.window && _attached) _attached(); }
- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent*)event {
  return [super pointInside:point withEvent:event] || peachEditorContains(self, _core, _node, point);
}
@end

#undef PEACH_MARKED_TEXT_METHODS

static std::vector<uint16_t> utf16(NSString* text) {
  std::vector<uint16_t> units(text.length);
  if (!units.empty()) [text getCharacters:units.data() range:NSMakeRange(0, units.size())];
  return units;
}

static NSRange peachMarkedRange(id<UITextInput> editor, UITextRange* marked, NSUInteger length) {
  if (marked) {
    UITextPosition* beginning = editor.beginningOfDocument;
    const NSInteger start = [editor offsetFromPosition:beginning toPosition:marked.start];
    const NSInteger end = [editor offsetFromPosition:beginning toPosition:marked.end];
    if (start >= 0 && end >= start && NSUInteger(end) <= length)
      return NSMakeRange(start, end - start);
  }
  return NSMakeRange(length, 0);
}

static NSString* peachTextValue(NSString* text, NSRange prediction) {
  return prediction.length ? [text stringByReplacingCharactersInRange:prediction withString:@""] : text;
}

static NSMutableArray<PeachTextareaView*>* PeachTextareaViewPool() {
  static NSMutableArray<PeachTextareaView*>* pool = [NSMutableArray arrayWithCapacity:2];
  return pool;
}

static NSTextContainer* PeachSizingContainer(NSTextStorage* storage) {
  NSLayoutManager* layout = [NSLayoutManager new];
  NSTextContainer* container = [[NSTextContainer alloc] initWithSize:CGSizeMake(0, CGFLOAT_MAX)];
  container.lineFragmentPadding = 0;
  [layout addTextContainer:container];
  [storage addLayoutManager:layout];
  return container;
}

static CGSize PeachMeasureTextareaContent(PeachTextareaView* view, CGFloat width) {
  NSTextContainer* container;
  NSTextStorage* source = view.textStorage;
  if (source.length) {
    // a second layout manager shares the editor's incremental edits without asking the keyboard for layout.
    if (!view.sizingContainer) view.sizingContainer = PeachSizingContainer(source);
    container = view.sizingContainer;
  } else {
    static NSTextStorage* blank = [NSTextStorage new];
    static NSTextContainer* empty = PeachSizingContainer(blank);
    NSDictionary* typing = view.typingAttributes;
    NSDictionary* attrs = typing.count ? typing : (view.font ? @{NSFontAttributeName: view.font} : @{});
    [blank setAttributedString:[[NSAttributedString alloc] initWithString:@" " attributes:attrs]];
    container = empty;
  }
  const CGFloat containerWidth = isfinite(width) && width > 0 ? width : CGFLOAT_MAX;
  if (container.size.width != containerWidth) container.size = CGSizeMake(containerWidth, CGFLOAT_MAX);
  NSLayoutManager* layout = container.layoutManager;
  [layout ensureLayoutForTextContainer:container];
  CGRect used = [layout usedRectForTextContainer:container];
  if ([source.string hasSuffix:@"\n"]) {
    const CGRect extra = layout.extraLineFragmentRect;
    if (!CGRectIsEmpty(extra)) used = CGRectUnion(used, extra);
  }
  return CGSizeMake(ceil(used.size.width), ceil(used.size.height));
}

static PeachTextareaView* PeachAcquireTextareaView() {
  NSMutableArray<PeachTextareaView*>* pool = PeachTextareaViewPool();
  PeachTextareaView* view = pool.lastObject;
  if (view) {
    [pool removeLastObject];
    return view;
  }
  view = [PeachTextareaView textViewUsingTextLayoutManager:NO];
  view.backgroundColor = UIColor.clearColor;
  view.textContainerInset = UIEdgeInsetsZero;
  // a textarea's padding is its only inset; the safe area is the page's to place
  view.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
  view.textContainer.lineFragmentPadding = 0;
  return view;
}

static void PeachRecycleTextareaView(PeachTextareaView* view) {
  if (!view) return;
  view.delegate = nil;
  view.core = nullptr;
  view.node = 0;
  view.attached = nil;
  view.composition = nil;
  if (view.isFirstResponder) [view resignFirstResponder];
  if (view.markedTextRange) [view unmarkText];
  if (view.textStorage.length) view.text = @"";
  view.typingAttributes = @{};
  view.inputView = nil;
  view.inputAccessoryView = nil;
  view.editable = YES;
  view.selectable = YES;
  view.pullsKeyboardWhenTextFits = NO;
  view.alwaysBounceVertical = NO;
  view.keyboardDismissMode = UIScrollViewKeyboardDismissModeNone;
  view.contentOffset = CGPointZero;
  view.keyboardType = UIKeyboardTypeDefault;
  view.returnKeyType = UIReturnKeyDefault;
  view.textContentType = nil;
  view.autocapitalizationType = UITextAutocapitalizationTypeSentences;
  view.autocorrectionType = UITextAutocorrectionTypeDefault;
  view.spellCheckingType = UITextSpellCheckingTypeDefault;
  view.accessibilityIdentifier = nil;
  view.accessibilityLabel = nil;
  view.accessibilityHint = nil;
  view.tintColor = nil;
  view.font = nil;
  view.textColor = nil;
  [view removeFromSuperview];
  view.frame = CGRectZero;
  NSMutableArray<PeachTextareaView*>* pool = PeachTextareaViewPool();
  if (pool.count < 2) [pool addObject:view];
}

@implementation PeachTextarea {
  __weak PeachKeyboard* _keyboard;
  peach_core* _core;
  peach_surface _surface;
  peach_node _node;
  UIView<UITextInput>* _editor;
  PeachTextareaField* _field;
  PeachTextareaView* _view;
  UILabel* _placeholder;
  CGFloat _spacing;
  UIColor* _caret;
  BOOL _measurementChanged;
  BOOL _sizedByText;
  BOOL _paragraphPending;
  BOOL _placeholderFitValid;
  CGFloat _placeholderFitWidth;
  CGSize _placeholderFit;
  BOOL _fitValid;
  BOOL _fitWidthExact;
  CGFloat _fitWidth;
  UIEdgeInsets _fitInset;
  CGSize _fitSize;
  UIView* _emptyKeyboard;
  PeachContainerEmit _emit;
  BOOL _focused;
  BOOL _focusOnAttach;
  BOOL _configuring;
  BOOL _revealAfterMount;
  void (^_requestMount)(void);
  void (^_catchUp)(void);
  BOOL _marking;
  NSString* _marked;
  NSInteger _focusCount;
  NSInteger _focusRevision;
  NSInteger _selectionRevision;
  BOOL _pendingSelectionApply;
  NSUInteger _pendingSelectionStart;
  NSUInteger _pendingSelectionEnd;
  uint64_t _keyboardSyncGeneration;
  peach_dom_edit_kind _editKind;
  NSString* _replacement;
  std::optional<peach_container::TextControl> _spec;
#if TARGET_OS_SIMULATOR
  NSArray<UIMenuElement*>* _testEditActions;
#endif
}

- (instancetype)initWithKeyboard:(PeachKeyboard*)keyboard core:(peach_core*)core
                         surface:(peach_surface)surface
                            node:(peach_node)node multiline:(BOOL)multiline
                    requestMount:(void (^)(void))requestMount
                         catchUp:(void (^)(void))catchUp {
  if ((self = [super init])) {
    _keyboard = keyboard;
    _core = core;
    _surface = surface;
    _node = node;
    _requestMount = [requestMount copy];
    _catchUp = [catchUp copy];
    __weak PeachTextarea* weak = self;
    PeachComposition composition = ^BOOL(NSString* text, BOOL before) {
      return [weak markedText:text before:before];
    };
    dispatch_block_t attached = ^{ [weak applyFocusAfterAttachment]; };
    if (multiline) {
      PeachTextareaView* view = PeachAcquireTextareaView();
      view.core = core;
      view.node = node;
      view.attached = attached;
      view.composition = composition;
      _view = view;
      _editor = _view;
      _view.delegate = self;
      _placeholder = [UILabel new];
      _placeholder.textColor = UIColor.placeholderTextColor;
      _placeholder.numberOfLines = 0;
      _placeholder.isAccessibilityElement = NO;
      _placeholder.userInteractionEnabled = NO;
      [_view addSubview:_placeholder];
    } else {
      PeachTextareaField* field = [PeachTextareaField new];
      field.core = core;
      field.node = node;
      field.attached = attached;
      field.composition = composition;
      _field = field;
      _editor = _field;
      _field.delegate = self;
      [_field addTarget:self action:@selector(fieldChanged:) forControlEvents:UIControlEventEditingChanged];
    }
    _focusRevision = _selectionRevision = -1;
    _editKind = PEACH_DOM_EDIT_INSERT;
  }
  return self;
}

- (NSString*)text { return _view ? _view.textStorage.string : _field.text; }

- (void)scheduleCaretReveal {
  if (!_view || _revealAfterMount) return;
  if (!_view.scrollEnabled) return;
  if (!_measurementChanged &&
      peachMultilineBottomOffset(_view, _view.adjustedContentInset) <= -_view.adjustedContentInset.top)
    return;
  _revealAfterMount = YES;
  _requestMount();
}

static BOOL PeachSystemFillsIn(const peach_container::TextControl& spec) {
  return spec.kind == "password" || peachTextContent(PeachRecordString(spec.autoComplete)).length;
}
- (BOOL)staysInFrame { return _spec && !PeachSystemFillsIn(*_spec); }

- (BOOL)canWaitFor:(NSString*)kind record:(NSData*)record {
  if (!_spec || _sizedByText || _editor.isFirstResponder || ![kind isEqualToString:@"domText"]) return NO;
  // in sight or not, the system fills in a field it knows and the keyboard moves focus past a disabled one
  if (PeachSystemFillsIn(*_spec)) return NO;
  const auto next = peach_container::readTextControl({static_cast<const uint8_t*>(record.bytes), record.length});
  return next && !PeachSystemFillsIn(*next) && !next->focused && NSInteger(next->focusRevision) == _focusRevision &&
    next->disabled == _spec->disabled && next->fontSize == _spec->fontSize;
}
- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  const auto control = peach_container::readTextControl({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!control) [NSException raise:NSInvalidArgumentException format:@"invalid text control record"];
  [self configureControl:*control emit:emit];
}
- (void)configureControl:(const peach_container::TextControl&)spec emit:(PeachContainerEmit)emit {
  _emit = emit;
  _configuring = YES;
  const auto changed = [&](auto field) { return !_spec || (*_spec).*field != spec.*field; };
  using Spec = peach_container::TextControl;
  const BOOL disabled = spec.disabled;
  const BOOL readOnly = spec.readOnly;
  if (_field.enabled != !disabled) _field.enabled = !disabled;
  if (_view.editable != (!disabled && !readOnly)) _view.editable = !disabled && !readOnly;
  if (_view.selectable != !disabled) _view.selectable = !disabled;
  id<UITextInputTraits> traits = _editor;
  if (changed(&Spec::inputMode) || changed(&Spec::type))
    traits.keyboardType = peachTextKeyboard(PeachRecordString(spec.inputMode), PeachRecordString(spec.type));
  if (changed(&Spec::enterKeyHint)) traits.returnKeyType = peachReturnKey(PeachRecordString(spec.enterKeyHint));
  if (changed(&Spec::autoComplete)) traits.textContentType = peachTextContent(PeachRecordString(spec.autoComplete));
  if (changed(&Spec::autoCapitalize))
    traits.autocapitalizationType = peachCapitalization(PeachRecordString(spec.autoCapitalize));
  if (changed(&Spec::autoCorrect))
    traits.autocorrectionType = !spec.autoCorrect ? UITextAutocorrectionTypeDefault :
      *spec.autoCorrect ? UITextAutocorrectionTypeYes : UITextAutocorrectionTypeNo;
  if (changed(&Spec::spellCheck))
    traits.spellCheckingType = !spec.spellCheck ? UITextSpellCheckingTypeDefault :
      *spec.spellCheck ? UITextSpellCheckingTypeYes : UITextSpellCheckingTypeNo;
  const BOOL secure = spec.kind == "password";
  if (_field && _field.secureTextEntry != secure) {
    [_field wake];
    _field.secureTextEntry = secure;
  }
  const BOOL noKeyboard = readOnly || spec.inputMode == "none";
  if (noKeyboard && !_emptyKeyboard) _emptyKeyboard = [UIView new];
  UIView* inputView = noKeyboard ? _emptyKeyboard : nil;
  if ((_view ? _view.inputView : _field.inputView) != inputView) {
    _view.inputView = inputView;
    _field.inputView = inputView;
    if (_editor.isFirstResponder) [_editor reloadInputViews];
  }
  if (changed(&Spec::keyboardDismissOffset))
    _view.pullsKeyboardWhenTextFits = spec.keyboardDismissOffset.value_or(0) > 0;
  if (changed(&Spec::id)) _editor.accessibilityIdentifier = PeachRecordString(spec.id);
  const BOOL firstSpec = !_spec;
  const BOOL placeholderChanged =
    firstSpec || changed(&Spec::placeholder) || changed(&Spec::cssPlaceholder);
  NSString* placeholder = nil;
  if (placeholderChanged || changed(&Spec::label)) {
    NSString* label = PeachRecordString(spec.label);
    placeholder = spec.cssPlaceholder ? @"" : PeachRecordString(spec.placeholder);
    NSString* previousPlaceholder = firstSpec ? nil : _spec->cssPlaceholder ? @"" : PeachRecordString(_spec->placeholder);
    NSString* previousLabel = _spec ? PeachRecordString(_spec->label) : nil;
    NSString* accessibleLabel = label.length ? label : placeholder;
    NSString* previousAccessibleLabel = previousLabel.length ? previousLabel : previousPlaceholder;
    if (firstSpec || (accessibleLabel != previousAccessibleLabel && ![accessibleLabel isEqual:previousAccessibleLabel]))
      _editor.accessibilityLabel = accessibleLabel;
  }
  if (changed(&Spec::hint)) _editor.accessibilityHint = PeachRecordString(spec.hint);
  const BOOL fontChanged = changed(&Spec::fontSize);
  if (fontChanged) {
    UIFont* font = [UIFont systemFontOfSize:spec.fontSize];
    _field.font = _view.font = _placeholder.font = font;
    _placeholderFitValid = NO;
  }
  if (changed(&Spec::textColor)) {
    UIColor* color = PeachRecordColor(spec.textColor);
    _field.textColor = _view.textColor = color ?: UIColor.labelColor;
    _placeholder.textColor = color ? [color colorWithAlphaComponent:0.5] : UIColor.placeholderTextColor;
  }
  if (changed(&Spec::tint)) _editor.tintColor = PeachRecordColor(spec.tint);
  if (placeholderChanged) {
    [_field wake];
    _field.placeholder = _placeholder.text = placeholder;
    _placeholderFitValid = NO;
  }
  const NSInteger selectionRevision = NSInteger(spec.selectionRevision);
  const BOOL selectionChanged = firstSpec ? selectionRevision > 0 : _selectionRevision != selectionRevision;
  if (firstSpec) _selectionRevision = selectionRevision;
  const BOOL lineHeightChanged = changed(&Spec::lineHeight);
  _measurementChanged = firstSpec || fontChanged || placeholderChanged || lineHeightChanged;
  _spec = spec;
  NSString* value = PeachRecordString(spec.value);
  NSString* currentText = [self text] ?: @"";
  UITextRange* marked = _editor.markedTextRange;

  // inline predictions arrive as attributed marked text outside the IME callbacks.
  const BOOL replaced = !_marking && !(marked && _marked) &&
    ![peachTextValue(currentText, peachMarkedRange(_editor, marked, currentText.length)) isEqualToString:value];
  _paragraphPending = _view && (_paragraphPending || fontChanged || lineHeightChanged || firstSpec);
  if (!_marking && (replaced || (!marked && (_paragraphPending || selectionChanged)))) {
    NSMutableDictionary* typing = nil;
    if (_view && (replaced || _paragraphPending)) {
      const CGFloat lineHeight = spec.lineHeight.value_or(0);
      NSDictionary* attributes = _view.typingAttributes;
      NSParagraphStyle* current = attributes[NSParagraphStyleAttributeName];
      typing = [attributes mutableCopy] ?: [NSMutableDictionary dictionary];
      if (!typing[NSFontAttributeName] && _view.font) typing[NSFontAttributeName] = _view.font;
      if (!typing[NSForegroundColorAttributeName] && _view.textColor)
        typing[NSForegroundColorAttributeName] = _view.textColor;
      const BOOL lineHeightDiffers = lineHeight != current.minimumLineHeight;
      if (lineHeightDiffers) {
        NSMutableParagraphStyle* paragraph = [NSParagraphStyle.defaultParagraphStyle mutableCopy];
        paragraph.minimumLineHeight = paragraph.maximumLineHeight = lineHeight;
        typing[NSParagraphStyleAttributeName] = paragraph;
        _view.typingAttributes = typing;
        if (_view.textStorage.length) {
          [_view.textStorage addAttribute:NSParagraphStyleAttributeName
                                    value:paragraph
                                    range:NSMakeRange(0, _view.textStorage.length)];
          _measurementChanged = YES;
        }
      } else if (_paragraphPending) {
        _view.typingAttributes = typing;
      }
      _paragraphPending = NO;
    }
    // an edit leaves a text on the side of the one before it, and a new text goes to the side its letters read from
    if (replaced && _field && !_field.isFirstResponder && [_field readsLeftToRight:value]) {
      // nobody is in the field, so there is no caret an edit would have to keep. a password shows its dots, and a
      // placeholder of the field's own shows wherever the editor has no text
      if (_sizedByText || _field.secureTextEntry || _field.placeholder.length) _field.text = value;
      else [_field rest:value];
      _measurementChanged |= _sizedByText;
    } else if (replaced) {
      [_field wake];
      const NSUInteger oldLen = currentText.length;
      const NSUInteger newLen = value.length;
      NSUInteger prefix = 0;
      // a whole-document replacement discards the active prediction.
      const NSUInteger minLen = marked ? 0 : MIN(oldLen, newLen);
      while (prefix < minLen && [currentText characterAtIndex:prefix] == [value characterAtIndex:prefix])
        ++prefix;
      if (prefix > 0 && CFStringIsSurrogateHighCharacter([currentText characterAtIndex:prefix - 1]))
        --prefix;
      const NSUInteger desiredStart = MIN(newLen, NSUInteger(spec.selectionStart));
      const NSUInteger desiredEnd = MIN(newLen, MAX(desiredStart, NSUInteger(spec.selectionEnd)));
      const BOOL keepSuffix = _view != nil || !(selectionChanged && desiredStart == newLen && desiredEnd == newLen);
      NSUInteger suffix = 0;
      if (keepSuffix) {
        while (suffix < minLen - prefix &&
               [currentText characterAtIndex:oldLen - 1 - suffix] == [value characterAtIndex:newLen - 1 - suffix])
          ++suffix;
        if (suffix > 0 && CFStringIsSurrogateLowCharacter([currentText characterAtIndex:oldLen - suffix]))
          --suffix;
      }
      NSString* delta = [value substringWithRange:NSMakeRange(prefix, newLen - prefix - suffix)];
      if (_view) {
        if (marked) [_view unmarkText];
        NSTextStorage* storage = _view.textStorage;
        const NSRange range = NSMakeRange(prefix, storage.length - prefix - suffix);
        // replaceRange: runs keyboard autocorrection and tokenizer work for a programmatic edit.
        [storage replaceCharactersInRange:range
                     withAttributedString:[[NSAttributedString alloc] initWithString:delta attributes:typing]];
        if (!newLen) _view.typingAttributes = typing;
        [_view setNeedsLayout];
      } else {
        UITextPosition* beginning = _field.beginningOfDocument;
        UITextPosition* from = [_field positionFromPosition:beginning offset:prefix];
        UITextPosition* to = [_field positionFromPosition:beginning offset:oldLen - suffix];
        UITextRange* range = from && to ? [_field textRangeFromPosition:from toPosition:to] : nil;
        if (range) {
          NSUndoManager* undo = _field.undoManager;
          [undo disableUndoRegistration];
          [_field replaceRange:range withText:delta];
          [undo enableUndoRegistration];
        } else {
          _field.text = value;
        }
      }
      _measurementChanged = YES;
      if (_view.isFirstResponder || (_view.window && _view.editable)) [self scheduleCaretReveal];
    }
    if (selectionChanged) {
      _selectionRevision = selectionRevision;
      const NSUInteger length = [self text].length;
      const NSUInteger start = MIN(length, NSUInteger(spec.selectionStart));
      const NSUInteger end = MIN(length, NSUInteger(spec.selectionEnd));
      if (!_editor.isFirstResponder) {
        _pendingSelectionApply = YES;
        _pendingSelectionStart = start;
        _pendingSelectionEnd = end;
      } else {
        _pendingSelectionApply = NO;
        [self applySelectionStart:start end:end deferKeyboardSync:replaced && _view != nil];
      }
    }
  }
  const NSInteger focusRevision = NSInteger(spec.focusRevision);
  if (_focusRevision != focusRevision) {
    _focusRevision = focusRevision;
    _focusCount = 0;
    _focused = spec.focused;
    [self applyFocus];
  }
  _configuring = NO;
  if (_measurementChanged) {
    if (_view && _fitValid && !firstSpec && !fontChanged && !placeholderChanged && !lineHeightChanged &&
        UIEdgeInsetsEqualToEdgeInsets(_fitInset, _view.textContainerInset)) {
      CGSize content = PeachMeasureTextareaContent(_view, _fitWidth);
      if (!_view.textStorage.length && _placeholder.text.length) {
        const CGSize placeholder = [self placeholderFitForWidth:_fitWidth];
        content.width = MAX(content.width, placeholder.width);
        content.height = MAX(content.height, placeholder.height);
      }
      const BOOL same = _fitWidthExact
        ? _fitSize.height == content.height
        : CGSizeEqualToSize(_fitSize, content);
      _fitSize = content;
      if (same) _measurementChanged = NO;
    } else {
      _fitValid = NO;
    }
    [self updatePlaceholder];
  }
}

- (BOOL)usesCSSTextStyle { return _spec && _spec->cssTextStyle; }
- (BOOL)applyCSSTextStyle:(const peach_css_text_style&)style {
  const auto uiColor = [](const double* rgba) {
    return [UIColor colorWithRed:rgba[0] green:rgba[1] blue:rgba[2] alpha:rgba[3]];
  };
  UIColor* color = uiColor(style.color);
  UIColor* caret = style.has_caret ? uiColor(style.caret) : nil;
  UIColor* placeholder = style.has_placeholder ? uiColor(style.placeholder) : nil;
  const auto alignment = PeachTextAlignment(style.text_align);
  const CGFloat spacing = style.letter_spacing;
  NSString* family = style.font_family_size ? [[NSString alloc] initWithBytes:style.font_family
      length:style.font_family_size encoding:NSUTF8StringEncoding] : nil;
  UIFont* font = PeachResolveBarFont(family, MAX(style.font_size, 0.01), PeachFontWeight(style.font_weight),
      style.italic);
  const BOOL resized = ![font isEqual:(_view ? _view.font : _field.font)] || spacing != _spacing;
  if (resized) {
    _field.font = _view.font = font;
    _placeholder.font = _view.font;
    _placeholderFitValid = NO;
  }
  if (spacing != _spacing) {
    _spacing = spacing;
    [_field setLetterSpacing:spacing];
    if (_view) {
      NSMutableDictionary* typing = [_view.typingAttributes mutableCopy];
      typing[NSKernAttributeName] = spacing ? @(spacing) : nil;
      NSRange range = NSMakeRange(0, _view.textStorage.length);
      if (spacing) [_view.textStorage addAttribute:NSKernAttributeName value:@(spacing) range:range];
      else [_view.textStorage removeAttribute:NSKernAttributeName range:range];
      _view.typingAttributes = typing;
    }
  }
  if ((_view ? _view.textAlignment : _field.textAlignment) != alignment)
    _field.textAlignment = _view.textAlignment = _placeholder.textAlignment = alignment;
  UIColor* currentColor = _view ? _view.textColor : _field.textColor;
  if (![currentColor isEqual:color]) _field.textColor = _view.textColor = color;
  if (_caret != caret && ![_caret isEqual:caret]) _editor.tintColor = _caret = caret;
  UIColor* placeholderColor = placeholder ?: UIColor.placeholderTextColor;
  if (![_placeholder.textColor isEqual:placeholderColor]) _placeholder.textColor = placeholderColor;
  if (resized) {
    _fitValid = NO;
    [self updatePlaceholder];
  }
  return resized;
}

- (CGSize)placeholderFitForWidth:(CGFloat)width {
  if (!_placeholderFitValid || _placeholderFitWidth != width) {
    _placeholderFit = [_placeholder sizeThatFits:CGSizeMake(width, CGFLOAT_MAX)];
    _placeholderFitWidth = width;
    _placeholderFitValid = YES;
  }
  return _placeholderFit;
}

- (CGSize)sizeThatFits:(CGSize)proposal {
  return [self sizeThatFits:proposal widthExact:NO];
}

- (CGSize)sizeThatFits:(CGSize)proposal widthExact:(BOOL)widthExact {
  // the one line of a field of a given width is as tall whatever it says
  if (_view || !widthExact) {
    _sizedByText = YES;
    [_field wake];
  }
  if (_field) return [_field sizeThatFits:proposal];
  _fitWidthExact = widthExact;
  const UIEdgeInsets inset = _view.textContainerInset;
  const CGFloat width = proposal.width;
  if (_fitValid && _fitWidth == width && UIEdgeInsetsEqualToEdgeInsets(_fitInset, inset))
    return _fitSize;
  // measure with headless text kit so sizing never touches UITextInputController or selection.
  CGSize content = PeachMeasureTextareaContent(_view, width);
  if (!_view.textStorage.length && _placeholder.text.length) {
    const CGSize placeholder = [self placeholderFitForWidth:width];
    content.width = MAX(content.width, placeholder.width);
    content.height = MAX(content.height, placeholder.height);
  }
  _fitValid = YES;
  _fitWidth = width;
  _fitInset = inset;
  _fitSize = content;
  return content;
}

- (BOOL)measurementChanged { return _measurementChanged; }

- (void)updatePlaceholder {
  if (!_placeholder) return;
  _placeholder.hidden = _view.text.length != 0 || _placeholder.text.length == 0;
  if (_placeholder.hidden) return;
  NSParagraphStyle* paragraph = _view.typingAttributes[NSParagraphStyleAttributeName];
  NSAttributedString* attributed = _placeholder.attributedText;
  NSParagraphStyle* previous = attributed.length
    ? [attributed attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:nullptr] : nil;
  NSNumber* kern = attributed.length
    ? [attributed attribute:NSKernAttributeName atIndex:0 effectiveRange:nullptr] : nil;
  if (paragraph.minimumLineHeight != previous.minimumLineHeight || kern.doubleValue != _spacing) {
    NSMutableDictionary* attributes = [@{
      NSFontAttributeName: _placeholder.font,
      NSForegroundColorAttributeName: _placeholder.textColor,
      NSParagraphStyleAttributeName: paragraph ?: NSParagraphStyle.defaultParagraphStyle,
    } mutableCopy];
    if (_spacing) attributes[NSKernAttributeName] = @(_spacing);
    _placeholder.attributedText = [[NSAttributedString alloc] initWithString:_placeholder.text attributes:attributes];
    _placeholderFitValid = NO;
  }
  const UIEdgeInsets inset = _view.textContainerInset;
  const CGFloat width = MAX(0, CGRectGetWidth(_view.bounds) - inset.left - inset.right);
  const CGSize fit = [self placeholderFitForWidth:width];
  const CGRect frame = CGRectMake(inset.left, inset.top, width, fit.height);
  if (!CGRectEqualToRect(_placeholder.frame, frame)) _placeholder.frame = frame;
}

- (void)applyFocus {
  if (!_editor.window) {
    _focusOnAttach = _focused;
    return;
  }
  _focusOnAttach = NO;
  if (_focused && !_editor.isFirstResponder) {
    // uikit's own tap focuses the editor and places the caret, and focusing first cancels it.
    for (UIGestureRecognizer* gesture in _editor.gestureRecognizers)
      if (gesture.numberOfTouches) return [self focusAfterTouch];
    [_editor becomeFirstResponder];
  }
  if (!_focused && _editor.isFirstResponder) [_editor resignFirstResponder];
}

- (void)focusAfterTouch {
  __weak PeachTextarea* weak = self;
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachTextarea* owner = weak;
    if (owner && owner->_focused && !owner->_editor.isFirstResponder) [owner->_editor becomeFirstResponder];
  });
}

- (void)applyFocusAfterAttachment {
  if (!_focusOnAttach) return;
  __weak PeachTextarea* weak = self;
  // becomeFirstResponder can lay out the keyboard while uikit is still attaching the page.
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachTextarea* owner = weak;
    if (owner && owner->_focusOnAttach) [owner applyFocus];
  });
}

- (void)child:(peach_node)node { NSAssert(NO, @"a native text control is a leaf"); }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  if (_editor.superview != container) [container addSubview:_editor];
  const CGRect bounds = container.bounds;
  if (!CGRectEqualToRect(_editor.frame, bounds)) _editor.frame = bounds;
  // the view fills the border box, and the border and padding inset its text
  // and scroll with it, as a textarea's do
  peach_element_geometry geometry;
  if (peach_node_read_geometry(_core, _node, &geometry) == PEACH_OK) {
    const peach_rect box = geometry.content_box;
    const UIEdgeInsets inset = UIEdgeInsetsMake(box.y, box.x,
      MAX(0, CGRectGetHeight(bounds) - box.y - box.height),
      MAX(0, CGRectGetWidth(bounds) - box.x - box.width));
    if (_view) {
      if (!UIEdgeInsetsEqualToEdgeInsets(_view.textContainerInset, inset)) _view.textContainerInset = inset;
    } else if (!UIEdgeInsetsEqualToEdgeInsets(_field.textContainerInset, inset)) {
      _field.textContainerInset = inset;
      [_field setNeedsLayout];
    }
  }
  [self updatePlaceholder];
  // content-sized fields can grow after text kit has already laid out the edit
  if (_revealAfterMount) {
    _revealAfterMount = NO;
    [_view layoutIfNeeded];
    PeachRevealMultilineCaret(_view);
  }
}

- (BOOL)ownsView:(UIView*)view { return NO; }
- (UIView*)accessibilityView { return _editor; }

- (void)detach {
  _focusOnAttach = NO;
  _fitValid = NO;
  ++_keyboardSyncGeneration;
  [_keyboard blur:_editor];
  _emit = nil;
  _field.delegate = nil;
  [_placeholder removeFromSuperview];
  if (_view) {
    PeachRecycleTextareaView(_view);
    _view = nil;
    _editor = nil;
  } else {
    [_editor removeFromSuperview];
  }
}

- (void)scheduleKeyboardSelectionSync {
  const uint64_t generation = ++_keyboardSyncGeneration;
  __weak PeachTextarea* weak = self;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 350 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
    PeachTextarea* owner = weak;
    if (!owner || owner->_keyboardSyncGeneration != generation) return;
    if (!owner->_view || !owner->_view.isFirstResponder || owner->_view.inputView) return;
    if (owner->_view.textStorage.length != 0) return;
    id<UITextInputDelegate> delegate = owner->_view.inputDelegate;
    if (!delegate) return;
    [delegate selectionWillChange:owner->_view];
    [delegate selectionDidChange:owner->_view];
  });
}

- (void)applySelectionStart:(NSUInteger)start end:(NSUInteger)end deferKeyboardSync:(BOOL)deferKeyboardSync {
  const NSUInteger length = _view ? _view.textStorage.length : _field.text.length;
  const NSUInteger clampedStart = MIN(length, start);
  const NSUInteger clampedEnd = MIN(length, MAX(clampedStart, end));
  if (_view) {
    const NSRange current = _view.selectedRange;
    if (current.location == clampedStart && current.length == clampedEnd - clampedStart) return;
    if (deferKeyboardSync) {
      // programmatic text updates bypass UITextInputController via textStorage, which leaves
      // selectedRange unchanged; calling selectionDidChange: on _UIKeyboardStateManager
      // synchronously blocks ~100 ms in UIKeyboardTaskQueue during dictation pauses. update
      // selectedRange directly and only notify the keyboard when cleared to empty (to reset
      // auto-capitalization for the next message).
      id<UITextInputDelegate> saved = _view.inputDelegate;
      _view.inputDelegate = nil;
      _view.selectedRange = NSMakeRange(clampedStart, clampedEnd - clampedStart);
      _view.inputDelegate = saved;
      if (saved && length == 0 && !_view.inputView) [self scheduleKeyboardSelectionSync];
      else ++_keyboardSyncGeneration;
      if (_view.isFirstResponder) [self scheduleCaretReveal];
      return;
    }
  }
  ++_keyboardSyncGeneration;
  UITextPosition* beginning = _editor.beginningOfDocument;
  UITextPosition* first = [_editor positionFromPosition:beginning offset:clampedStart];
  UITextPosition* last = [_editor positionFromPosition:beginning offset:clampedEnd];
  UITextRange* current = _editor.selectedTextRange;
  if (first && last && (!current ||
      [_editor comparePosition:current.start toPosition:first] != NSOrderedSame ||
      [_editor comparePosition:current.end toPosition:last] != NSOrderedSame)) {
    _editor.selectedTextRange = [_editor textRangeFromPosition:first toPosition:last];
    if (_view.isFirstResponder) [self scheduleCaretReveal];
  }
}

- (BOOL)textViewShouldBeginEditing:(UITextView*)view { _catchUp(); return YES; }
- (BOOL)textFieldShouldBeginEditing:(UITextField*)view { _catchUp(); [_field wake]; return YES; }
- (void)textViewDidBeginEditing:(UITextView*)view { [self focusChanged:YES]; }
- (void)textViewDidEndEditing:(UITextView*)view { [self focusChanged:NO]; }
- (void)textFieldDidBeginEditing:(UITextField*)view { [self focusChanged:YES]; }
- (void)textFieldDidEndEditing:(UITextField*)view { [self focusChanged:NO]; }

- (void)focusChanged:(BOOL)focused {
  _focusOnAttach = NO;
  if (focused) {
    if (_pendingSelectionApply) {
      _pendingSelectionApply = NO;
      const BOOL wasConfiguring = _configuring;
      _configuring = YES;
      [self applySelectionStart:_pendingSelectionStart end:_pendingSelectionEnd deferKeyboardSync:_view != nil];
      _configuring = wasConfiguring;
    }
    const CGFloat padding = _editor.inputView || _editor.inputAccessoryView || !_spec
      ? 0 : _spec->keyboardDismissOffset.value_or(0);
    [_keyboard focus:_editor dismissPadding:padding];
  } else {
    ++_keyboardSyncGeneration;
    [_keyboard blur:_editor];
  }
  if (_focused == focused) return;
  _focused = focused;
  if (_emit && !_configuring)
    _emit(@"focus", @{@"value": @(focused), @"eventCount": @(++_focusCount), @"revision": @(_focusRevision)});
}

- (BOOL)textFieldShouldReturn:(UITextField*)field {
  if (peach_focus_current(_core, _surface, nullptr) != _node) return NO;
  peach_key_event key{PEACH_KEY_DOWN, 0, 0, 0, "Enter", 5, "Enter", 5, CACurrentMediaTime() * 1000};
  uint32_t handled;
  peach_input_key(_core, _surface, &key, &handled);
  key.phase = PEACH_KEY_UP;
  peach_input_key(_core, _surface, &key, &handled);
  return NO;
}

- (BOOL)markedText:(NSString*)text before:(BOOL)before {
  if (_configuring) return YES;
  if (before) {
    _marking = YES;
    const BOOL starting = !_marked;
    if (starting && !peach_dom_text_composition(_core, _node, PEACH_DOM_COMPOSITION_START, nullptr, 0)) {
      _marking = NO;
      return NO;
    }
    const auto data = utf16(text);
    peach_dom_text_composition(_core, _node, PEACH_DOM_COMPOSITION_UPDATE, data.data(), data.size());
    UITextRange* range = _editor.markedTextRange ?: _editor.selectedTextRange;
    UITextPosition* beginning = _editor.beginningOfDocument;
    const uint32_t start = range ? [_editor offsetFromPosition:beginning toPosition:range.start] : 0;
    const uint32_t end = range ? [_editor offsetFromPosition:beginning toPosition:range.end] : start;
    if (!peach_dom_text_will_edit(_core, _node, start, end, PEACH_DOM_EDIT_COMPOSITION, data.data(), data.size())) {
      _marking = NO;
      if (starting) peach_dom_text_composition(_core, _node, PEACH_DOM_COMPOSITION_END, nullptr, 0);
      return NO;
    }
    _marked = [text copy];
  } else if (text) {
    _fitValid = NO;
    [self didEdit:PEACH_DOM_EDIT_COMPOSITION replacement:text];
    _marking = NO;
    [self updatePlaceholder];
  } else if (_marked) {
    const auto data = utf16(_marked);
    _marked = nil;
    peach_dom_text_composition(_core, _node, PEACH_DOM_COMPOSITION_END, data.data(), data.size());
    [self selectionChanged];
  }
  return YES;
}

- (BOOL)shouldChange:(NSRange)range text:(NSString*)text {
  if (_configuring || _marking || _editor.markedTextRange) return YES;
  const auto kind = !text.length ? PEACH_DOM_EDIT_BACKSPACE :
    (_view && [text isEqualToString:@"\n"]) ? PEACH_DOM_EDIT_NEWLINE : PEACH_DOM_EDIT_INSERT;
  const auto data = utf16(text);
  NSString* before = [[self text] copy];
  if (!peach_dom_text_will_edit(_core, _node, range.location, NSMaxRange(range), kind, data.data(), data.size())) {
    NSString* after = [[self text] copy];
    uint32_t header[4];
    std::vector<uint8_t> field(peach_dom_text(_core, _node, PEACH_DOM_TEXT_READ, nullptr, 0, nullptr, 0));
    if ([before isEqualToString:after] || field.size() < sizeof(header)) return NO;
    peach_dom_text(_core, _node, PEACH_DOM_TEXT_READ, nullptr, 0, field.data(), field.size());
    std::memcpy(header, field.data(), sizeof(header));
    const uint32_t start = header[1], end = header[2];
    // the core cut the text to maxLength and set it itself. a refused paste then puts the caret back where it
    // began, so the core's caret goes in once the paste is over
    __weak PeachTextarea* weak = self;
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachTextarea* owner = weak;
      if (owner && [[owner text] isEqualToString:after])
        [owner applySelectionStart:start end:end deferKeyboardSync:owner->_view != nil];
    });
    return NO;
  }
  _editKind = kind;
  _replacement = kind == PEACH_DOM_EDIT_INSERT ? text : nil;
  return YES;
}

- (BOOL)textView:(UITextView*)view shouldChangeTextInRange:(NSRange)range replacementText:(NSString*)text {
  return [self shouldChange:range text:text];
}

- (BOOL)textField:(UITextField*)field shouldChangeCharactersInRange:(NSRange)range replacementString:(NSString*)text {
  return [self shouldChange:range text:text];
}

- (void)textViewDidChange:(UITextView*)view { [self nativeTextChanged]; }
- (void)fieldChanged:(UITextField*)field { [self nativeTextChanged]; }

- (void)nativeTextChanged {
  if (_configuring) return;
  _fitValid = NO;
  [self updatePlaceholder];
  if (!_emit || _marking || _marked) return;
  const auto kind = _editKind;
  NSString* replacement = _replacement;
  _editKind = PEACH_DOM_EDIT_INSERT;
  _replacement = nil;
  [self didEdit:kind replacement:replacement];
}

- (void)didEdit:(peach_dom_edit_kind)kind replacement:(NSString*)text {
  ++_keyboardSyncGeneration;
  PeachDiagnosticEvent(PeachDiagnosticKind::Input);
  if (PeachProfilerActive) PeachProfilerInput(PeachInteractionKind::Type, _core, _node);
  NSString* rawText = [self text];
  const NSRange prediction = peachMarkedRange(_editor,
    kind == PEACH_DOM_EDIT_COMPOSITION ? nil : _editor.markedTextRange, rawText.length);
  const auto value = utf16(peachTextValue(rawText, prediction));
  const auto data = utf16(text);
  UITextRange* selection = _editor.selectedTextRange;
  UITextPosition* beginning = _editor.beginningOfDocument;
  const auto offset = [&](UITextPosition* position) -> uint32_t {
    const NSUInteger index = [_editor offsetFromPosition:beginning toPosition:position];
    return index > prediction.location ? index - MIN(index - prediction.location, prediction.length) : index;
  };
  const uint32_t start = selection ? offset(selection.start) : value.size();
  const uint32_t end = selection ? offset(selection.end) : value.size();
  [self scheduleCaretReveal];
  peach_dom_text_did_edit(_core, _node, value.data(), value.size(), start, end, kind,
    data.empty() ? nullptr : data.data(), data.size());
}

- (void)textViewDidChangeSelection:(UITextView*)view { [self selectionChanged]; }
- (void)textFieldDidChangeSelection:(UITextField*)field { [self selectionChanged]; }

#if TARGET_OS_SIMULATOR
- (UIMenu*)textView:(UITextView*)view editMenuForTextInRange:(NSRange)range
   suggestedActions:(NSArray<UIMenuElement*>*)actions {
  if (PeachSimulatorTestActive(view)) _testEditActions = actions;
  return nil;
}
- (UIMenu*)textField:(UITextField*)field editMenuForCharactersInRange:(NSRange)range
    suggestedActions:(NSArray<UIMenuElement*>*)actions {
  if (PeachSimulatorTestActive(field)) _testEditActions = actions;
  return nil;
}
- (void)textView:(UITextView*)view willPresentEditMenuWithAnimator:(id<UIEditMenuInteractionAnimating>)animator {
  PeachSimulatorTestMenu(view, _testEditActions ?: @[]);
}
- (void)textField:(UITextField*)field willPresentEditMenuWithAnimator:(id<UIEditMenuInteractionAnimating>)animator {
  PeachSimulatorTestMenu(field, _testEditActions ?: @[]);
}
- (void)textView:(UITextView*)view willDismissEditMenuWithAnimator:(id<UIEditMenuInteractionAnimating>)animator {
  PeachSimulatorTestMenu(view, nil);
  _testEditActions = nil;
}
- (void)textField:(UITextField*)field willDismissEditMenuWithAnimator:(id<UIEditMenuInteractionAnimating>)animator {
  PeachSimulatorTestMenu(field, nil);
  _testEditActions = nil;
}
#endif

- (void)selectionChanged {
  if (!_emit || _configuring || _marking) return;
  ++_keyboardSyncGeneration;
  UITextRange* range = _editor.selectedTextRange;
  if (!range || _editor.markedTextRange) return;
  UITextPosition* beginning = _editor.beginningOfDocument;
  _emit(@"selection", @{@"start": @([_editor offsetFromPosition:beginning toPosition:range.start]),
    @"end": @([_editor offsetFromPosition:beginning toPosition:range.end]), @"revision": @(_selectionRevision)});
}
@end
