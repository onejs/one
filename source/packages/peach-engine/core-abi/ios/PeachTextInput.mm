#import "PeachTextInput.h"
#include "../../native/core/containers/keyboard_record.h"
#import "PeachTextInputTraits.h"
#import "PeachTextarea.h"
#import "PeachContainer.h"
#import "PeachText.h"
#import "PeachKeyboard.h"
#import "PeachReactViewController.h"
#import <React/RCTBackedTextInputDelegate.h>
#import <React/RCTBackedTextInputViewProtocol.h>
#import <React/RCTInputAccessoryContentView.h>
#import <React/RCTUITextField.h>
#import <React/RCTUITextView.h>
#include "../peach_core_leaf.h"
#include "../mount/stream.h"

namespace {
// the string values TextInput passes, mapped as RCTTextInputUtils maps their parsed enums
template <typename T>
T lookup(NSDictionary* table, id value, T fallback) {
  NSNumber* found = [value isKindOfClass:NSString.class] ? table[value] : nil;
  return found ? static_cast<T>(found.integerValue) : fallback;
}

UIKeyboardType keyboardType(id value) {
  return lookup(@{
    @"default": @(UIKeyboardTypeDefault), @"email-address": @(UIKeyboardTypeEmailAddress),
    @"numeric": @(UIKeyboardTypeDecimalPad), @"phone-pad": @(UIKeyboardTypePhonePad),
    @"number-pad": @(UIKeyboardTypeNumberPad), @"decimal-pad": @(UIKeyboardTypeDecimalPad),
    @"ascii-capable": @(UIKeyboardTypeASCIICapable),
    @"numbers-and-punctuation": @(UIKeyboardTypeNumbersAndPunctuation), @"url": @(UIKeyboardTypeURL),
    @"name-phone-pad": @(UIKeyboardTypeNamePhonePad), @"twitter": @(UIKeyboardTypeTwitter),
    @"web-search": @(UIKeyboardTypeWebSearch),
    @"ascii-capable-number-pad": @(UIKeyboardTypeASCIICapableNumberPad),
    @"visible-password": @(UIKeyboardTypeDefault),
  }, value, UIKeyboardTypeDefault);
}

UITextAutocapitalizationType autocapitalization(id value) {
  return lookup(@{
    @"none": @(UITextAutocapitalizationTypeNone), @"words": @(UITextAutocapitalizationTypeWords),
    @"characters": @(UITextAutocapitalizationTypeAllCharacters),
  }, value, UITextAutocapitalizationTypeSentences);
}

UIKeyboardAppearance keyboardAppearance(id value) {
  return lookup(@{@"light": @(UIKeyboardAppearanceLight), @"dark": @(UIKeyboardAppearanceDark)}, value,
                UIKeyboardAppearanceDefault);
}

UITextFieldViewMode clearButtonMode(id value) {
  return lookup(@{
    @"while-editing": @(UITextFieldViewModeWhileEditing), @"unless-editing": @(UITextFieldViewModeUnlessEditing),
    @"always": @(UITextFieldViewModeAlways),
  }, value, UITextFieldViewModeNever);
}

// RCTUITextAutocorrectionTypeFromOptionalBool and its spell check twin
NSInteger optionalBool(id value, NSInteger unset, NSInteger yes, NSInteger no) {
  return [value isKindOfClass:NSNumber.class] ? ([value boolValue] ? yes : no) : unset;
}

UIDataDetectorTypes dataDetectorTypes(id value) {
  NSArray* names = [value isKindOfClass:NSArray.class] ? value : [value isKindOfClass:NSString.class] ? @[value] : @[];
  NSDictionary* types = @{
    @"link": @(UIDataDetectorTypeLink), @"phoneNumber": @(UIDataDetectorTypePhoneNumber),
    @"address": @(UIDataDetectorTypeAddress), @"calendarEvent": @(UIDataDetectorTypeCalendarEvent),
    @"trackingNumber": @(UIDataDetectorTypeShipmentTrackingNumber),
    @"flightNumber": @(UIDataDetectorTypeFlightNumber), @"lookupSuggestion": @(UIDataDetectorTypeLookupSuggestion),
    @"all": @(UIDataDetectorTypeAll),
  };
  UIDataDetectorTypes result = UIDataDetectorTypeNone;
  for (NSString* name in names) result |= [types[name] unsignedIntegerValue];
  return result;
}

BOOL flag(NSDictionary* props, NSString* key, BOOL fallback) {
  id value = props[key];
  return [value isKindOfClass:NSNumber.class] ? [value boolValue] : fallback;
}

BOOL changed(NSDictionary* old, NSDictionary* props, NSString* key) {
  id before = old[key], after = props[key];
  return before != after && ![before isEqual:after];
}
}  // namespace

// RCTTextInputComponentView over the core's props and attributes
@interface PeachTextInputView : UIView <RCTBackedTextInputDelegate>
@property(nonatomic, copy) PeachTextInputEmit emit;
@property(nonatomic, copy) NSString* nativeId;
@property(nonatomic, weak) PeachKeyboard* keyboard;
@property(nonatomic, copy) void (^focusChanged)(BOOL focused);
@property(nonatomic, copy) void (^intrinsicChanged)(void);
- (instancetype)initWithMultiline:(BOOL)multiline;
- (BOOL)measureMultilineWithWidth:(CGFloat)width height:(double*)height;
- (NSString*)accessoryID;
- (void)updateAccessory:(UIView*)view;
@end

@implementation PeachTextInputView {
  UIView<RCTBackedTextInputViewProtocol>* _backedTextInputView;
  NSDictionary* _props;
  NSInteger _mostRecentEventCount;
  NSAttributedString* _lastStringStateWasUpdatedWith;
  BOOL _ignoreNextTextInputCall;
  BOOL _comingFromJS;
  BOOL _didMoveToWindow;
  BOOL _hasInputAccessoryView;
  BOOL _revealCaret;
  UIView* _customAccessory;
  CGSize _previousContentSize;
  UIEdgeInsets _border;
  UIEdgeInsets _padding;
}

- (instancetype)initWithMultiline:(BOOL)multiline {
  self = [super initWithFrame:CGRectZero];
  if (!self) return nil;
  _props = @{};
  _backedTextInputView = multiline ? [RCTUITextView new] : [RCTUITextField new];
  _backedTextInputView.textInputDelegate = self;
  _backedTextInputView.textContainerInset = UIEdgeInsetsZero;
  [self addSubview:_backedTextInputView];
  return self;
}

- (NSString*)submitBehavior {
  NSString* behavior = _props[@"submitBehavior"];
  if ([behavior isKindOfClass:NSString.class]) return behavior;
  return flag(_props, @"multiline", NO) ? @"newline" : @"blurAndSubmit";
}

- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window && !_didMoveToWindow) {
    if (flag(_props, @"autoFocus", NO)) {
      [_backedTextInputView becomeFirstResponder];
      [self scrollCursorIntoView];
    }
    _didMoveToWindow = YES;
  }
  [self restoreTextSelectionIgnoringCaretChange:NO];
}

- (void)updateProps:(NSDictionary*)props {
  NSDictionary* old = _props;
  const BOOL textChanged = changed(old, props, @"text");
  _props = props;
  self.tag = [props[@"_nativeTag"] integerValue];
  self.nativeId = props[@"nativeID"];
  if (flag(props, @"multiline", NO) != [_backedTextInputView isKindOfClass:RCTUITextView.class]) {
    [self setMultiline];
    old = @{};
  }
  auto* field = _backedTextInputView;
  if (changed(old, props, @"autoCapitalize")) field.autocapitalizationType = autocapitalization(props[@"autoCapitalize"]);
  if (changed(old, props, @"autoCorrect"))
    field.autocorrectionType = static_cast<UITextAutocorrectionType>(optionalBool(props[@"autoCorrect"],
      UITextAutocorrectionTypeDefault, UITextAutocorrectionTypeYes, UITextAutocorrectionTypeNo));
  if (changed(old, props, @"contextMenuHidden")) field.contextMenuHidden = flag(props, @"contextMenuHidden", NO);
  if (changed(old, props, @"editable")) field.editable = flag(props, @"editable", YES);
  if (flag(props, @"multiline", NO) && changed(old, props, @"dataDetectorTypes"))
    field.dataDetectorTypes = dataDetectorTypes(props[@"dataDetectorTypes"]);
  if (changed(old, props, @"enablesReturnKeyAutomatically"))
    field.enablesReturnKeyAutomatically = flag(props, @"enablesReturnKeyAutomatically", NO);
  if (changed(old, props, @"keyboardAppearance")) field.keyboardAppearance = keyboardAppearance(props[@"keyboardAppearance"]);
  if (changed(old, props, @"spellCheck"))
    field.spellCheckingType = static_cast<UITextSpellCheckingType>(optionalBool(props[@"spellCheck"],
      UITextSpellCheckingTypeDefault, UITextSpellCheckingTypeYes, UITextSpellCheckingTypeNo));
  if (changed(old, props, @"caretHidden")) field.caretHidden = flag(props, @"caretHidden", NO);
  if (changed(old, props, @"clearButtonMode")) field.clearButtonMode = clearButtonMode(props[@"clearButtonMode"]);
  if (changed(old, props, @"scrollEnabled")) field.scrollEnabled = flag(props, @"scrollEnabled", YES);
  if (changed(old, props, @"secureTextEntry")) field.secureTextEntry = flag(props, @"secureTextEntry", NO);
  if (changed(old, props, @"keyboardType")) {
    field.keyboardType = keyboardType(props[@"keyboardType"]);
    if (field.isFirstResponder) [field reloadInputViews];
  }
  if (changed(old, props, @"returnKeyType")) {
    field.returnKeyType = PeachReturnKeyType(props[@"returnKeyType"]);
    if (field.isFirstResponder) [field reloadInputViews];
  }
  if (changed(old, props, @"textContentType")) field.textContentType = PeachTextContentType(props[@"textContentType"]);
  if (changed(old, props, @"passwordRules")) {
    NSString* rules = props[@"passwordRules"];
    field.passwordRules = [rules isKindOfClass:NSString.class] && rules.length
      ? [UITextInputPasswordRules passwordRulesWithDescriptor:rules] : nil;
  }
  if (changed(old, props, @"smartInsertDelete"))
    field.smartInsertDeleteType = static_cast<UITextSmartInsertDeleteType>(optionalBool(props[@"smartInsertDelete"],
      UITextSmartInsertDeleteTypeDefault, UITextSmartInsertDeleteTypeYes, UITextSmartInsertDeleteTypeNo));
  if (changed(old, props, @"showSoftInputOnFocus")) {
    // an empty input view hides the keyboard and keeps the caret
    field.inputView = flag(props, @"showSoftInputOnFocus", YES) ? nil : [UIView new];
    if (field.isFirstResponder) [field reloadInputViews];
  }
  if (changed(old, props, @"placeholder")) {
    NSString* placeholder = props[@"placeholder"];
    field.placeholder = [placeholder isKindOfClass:NSString.class] ? placeholder : nil;
  }
  if (changed(old, props, @"placeholderTextColor")) field.placeholderColor = PeachProcessedColor(props[@"placeholderTextColor"]);
  if (changed(old, props, @"selectionColor")) field.tintColor = PeachProcessedColor(props[@"selectionColor"]);
  if (changed(old, props, @"disableKeyboardShortcuts"))
    field.disableKeyboardShortcuts = flag(props, @"disableKeyboardShortcuts", NO);
  if (changed(old, props, @"acceptDragAndDropTypes")) {
    NSArray* types = props[@"acceptDragAndDropTypes"];
    field.acceptDragAndDropTypes = [types isKindOfClass:NSArray.class] ? types : nil;
  }
  [self setDefaultInputAccessoryView];
  // acknowledging a native edit does not change the react tree's authored text
  NSString* text = props[@"text"];
  if ([text isKindOfClass:NSString.class] && [props[@"mostRecentEventCount"] integerValue] == _mostRecentEventCount) {
    if (textChanged && ![text isEqualToString:field.attributedText.string ?: @""]) {
      _comingFromJS = YES;
      [self setAttributedString:[[NSAttributedString alloc] initWithString:text
                                                                 attributes:field.defaultTextAttributes ?: @{}]];
      _comingFromJS = NO;
    }
    [self restoreTextSelectionIgnoringCaretChange:NO];
  }
  if (changed(old, props, @"placeholder") || changed(old, props, @"multiline"))
    [self invalidateMultilineHeight];
}

- (void)updateAttributes:(NSDictionary*)attributes border:(UIEdgeInsets)border padding:(UIEdgeInsets)padding {
  const BOOL insetsChanged = !UIEdgeInsetsEqualToEdgeInsets(border, _border) || !UIEdgeInsetsEqualToEdgeInsets(padding, _padding);
  if (insetsChanged) {
    _border = border;
    _padding = padding;
    _backedTextInputView.textContainerInset = padding;
    [self setNeedsLayout];
  }
  if ([_backedTextInputView.defaultTextAttributes isEqualToDictionary:attributes]) {
    if (insetsChanged) [self invalidateMultilineHeight];
    return;
  }
  _backedTextInputView.defaultTextAttributes = attributes;
  // fabric's state string carries the new attributes; restyle what the field holds the same way
  NSString* string = _backedTextInputView.attributedText.string;
  if (string.length && !_backedTextInputView.markedTextRange) {
    _comingFromJS = YES;
    [self setAttributedString:[[NSAttributedString alloc] initWithString:string attributes:attributes]];
    _comingFromJS = NO;
  }
  [self invalidateMultilineHeight];
}

- (void)invalidateMultilineHeight {
  if ([_backedTextInputView isKindOfClass:RCTUITextView.class] && self.intrinsicChanged)
    self.intrinsicChanged();
}

- (BOOL)measureMultilineWithWidth:(CGFloat)width height:(double*)height {
  if (![_backedTextInputView isKindOfClass:RCTUITextView.class]) return NO;
  const CGFloat horizontal = _padding.left + _padding.right;
  const CGSize size = [_backedTextInputView sizeThatFits:CGSizeMake(width + horizontal, CGFLOAT_MAX)];
  *height = MAX(0, size.height - _padding.top - _padding.bottom);
  return YES;
}

- (void)revealMultilineCaretAfterLayout {
  if (![_backedTextInputView isKindOfClass:RCTUITextView.class]) return;
  _revealCaret = YES;
  [self setNeedsLayout];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  _backedTextInputView.frame = UIEdgeInsetsInsetRect(self.bounds, _border);
  if (_revealCaret) {
    _revealCaret = NO;
    [_backedTextInputView layoutIfNeeded];
    if (_backedTextInputView.isFirstResponder) PeachRevealMultilineCaret((RCTUITextView*)_backedTextInputView);
  }
  if (!CGSizeEqualToSize(_previousContentSize, _backedTextInputView.contentSize)) {
    _previousContentSize = _backedTextInputView.contentSize;
    const CGSize size = _previousContentSize;
    self.emit(@"contentSizeChange", @{@"contentSize": @{@"width": @(size.width), @"height": @(size.height)}});
  }
}

#pragma mark - RCTBackedTextInputDelegate

- (BOOL)textInputShouldBeginEditing { return YES; }
- (void)textInputDidBeginEditing {
  [_keyboard focus:_backedTextInputView dismissPadding:0];
  if (self.focusChanged) self.focusChanged(YES);
  self.emit(@"focus", [self metrics:NO]);
}
- (BOOL)textInputShouldEndEditing { return YES; }

- (void)textInputDidEndEditing {
  [_keyboard blur:_backedTextInputView];
  if (self.focusChanged) self.focusChanged(NO);
  self.emit(@"endEditing", [self metrics:NO]);
  self.emit(@"blur", [self metrics:NO]);
}

- (BOOL)textInputShouldSubmitOnReturn {
  NSString* behavior = [self submitBehavior];
  const BOOL submit = [behavior isEqualToString:@"submit"] || [behavior isEqualToString:@"blurAndSubmit"];
  if (submit) self.emit(@"submitEditing", [self metrics:NO]);
  return submit;
}

- (BOOL)textInputShouldReturn { return [[self submitBehavior] isEqualToString:@"blurAndSubmit"]; }
- (void)textInputDidReturn {}

- (NSString*)textInputShouldChangeText:(NSString*)text inRange:(NSRange)range {
  if (!_backedTextInputView.textWasPasted) {
    NSString* key = !text.length ? @"Backspace"
      : [text hasPrefix:@"\n"] ? @"Enter" : [text hasPrefix:@"\t"] ? @"Tab"
      : [text hasPrefix:@"\x1B"] ? @"Escape" : text;
    self.emit(@"keyPress", @{@"key": key, @"eventCount": @(_mostRecentEventCount)});
  }
  id limit = _props[@"maxLength"];
  if (!text.length) return text;
  if (![limit isKindOfClass:NSNumber.class]) return text;
  NSInteger allowedLength = [limit integerValue] - _backedTextInputView.attributedText.string.length + range.length;
  if (allowedLength > 0 && text.length > (NSUInteger)allowedLength) {
    // keep a composed character that crosses the limit out whole
    NSRange cut = [text rangeOfComposedCharacterSequenceAtIndex:allowedLength - 1];
    if (NSInteger(cut.location + cut.length) > allowedLength) allowedLength = cut.location;
  }
  if (allowedLength <= 0) return nil;
  return (NSUInteger)allowedLength > text.length ? text : [text substringToIndex:allowedLength];
}

- (void)textInputDidChange {
  if (_comingFromJS) return;
  if (_ignoreNextTextInputCall && [_lastStringStateWasUpdatedWith isEqual:_backedTextInputView.attributedText]) {
    _ignoreNextTextInputCall = NO;
    return;
  }
  [self updateState];
  [self invalidateMultilineHeight];
  [self revealMultilineCaretAfterLayout];
  self.emit(@"change", [self metrics:YES]);
}

- (void)textInputDidChangeSelection {
  if (_comingFromJS) return;
  [self updateTypingAttributes];
  if (flag(_props, @"multiline", NO) && ![_lastStringStateWasUpdatedWith isEqual:_backedTextInputView.attributedText]) {
    [self textInputDidChange];
    _ignoreNextTextInputCall = YES;
  }
  self.emit(@"selectionChange", [self metrics:YES]);
  [_keyboard reveal];
}

- (void)scrollViewDidScroll:(UIScrollView*)scrollView {
  const CGPoint offset = _backedTextInputView.contentOffset;
  const UIEdgeInsets inset = _backedTextInputView.contentInset;
  const CGSize content = _backedTextInputView.contentSize, layout = _backedTextInputView.bounds.size;
  self.emit(@"scroll", @{
    @"contentOffset": @{@"x": @(offset.x), @"y": @(offset.y)},
    @"contentInset": @{@"top": @(inset.top), @"left": @(inset.left), @"bottom": @(inset.bottom), @"right": @(inset.right)},
    @"contentSize": @{@"width": @(content.width), @"height": @(content.height)},
    @"layoutMeasurement": @{@"width": @(layout.width), @"height": @(layout.height)},
    @"zoomScale": @(_backedTextInputView.zoomScale ?: 1),
    @"responderIgnoreScroll": @(!(scrollView.isDragging || scrollView.isDecelerating)),
  });
}

#pragma mark - Native Commands

- (void)focus {
  [_backedTextInputView becomeFirstResponder];
  if (flag(_props, @"clearTextOnFocus", NO)) {
    _backedTextInputView.attributedText = nil;
    [self textInputDidChange];
  }
  if (flag(_props, @"selectTextOnFocus", NO)) {
    [_backedTextInputView selectAll:nil];
    [self textInputDidChangeSelection];
  }
  [self scrollCursorIntoView];
}

- (void)blur { [_backedTextInputView resignFirstResponder]; }

- (void)setTextAndSelection:(NSInteger)eventCount value:(NSString*)value start:(NSInteger)start end:(NSInteger)end {
  if (_mostRecentEventCount != eventCount) return;
  _comingFromJS = YES;
  if (value && ![value isEqualToString:_backedTextInputView.attributedText.string]) {
    [self setAttributedString:[[NSAttributedString alloc] initWithString:value
                                                               attributes:_backedTextInputView.defaultTextAttributes ?: @{}]];
    [self updateState];
  }
  UITextPosition* beginning = _backedTextInputView.beginningOfDocument;
  UITextPosition* startPosition = [_backedTextInputView positionFromPosition:beginning offset:start];
  UITextPosition* endPosition = [_backedTextInputView positionFromPosition:beginning offset:end];
  if (startPosition && endPosition) {
    UITextRange* range = [_backedTextInputView textRangeFromPosition:startPosition toPosition:endPosition];
    [_backedTextInputView setSelectedTextRange:range notifyDelegate:NO];
    const NSInteger offsetEnd = [_backedTextInputView offsetFromPosition:beginning toPosition:range.end];
    if ([_backedTextInputView isKindOfClass:RCTUITextView.class]) [self revealMultilineCaretAfterLayout];
    else [_backedTextInputView scrollRangeToVisible:NSMakeRange(offsetEnd, 0)];
  }
  _comingFromJS = NO;
}

#pragma mark - Default input accessory view

- (NSString*)accessoryID {
  NSString* identifier = _props[@"inputAccessoryViewID"];
  return [identifier isKindOfClass:NSString.class] ? identifier : nil;
}

- (void)updateAccessory:(UIView*)view {
  if (view == _customAccessory) return;
  if (!view && _backedTextInputView.inputAccessoryView == _customAccessory) {
    _backedTextInputView.inputAccessoryView = nil;
    if (_backedTextInputView.isFirstResponder) [_backedTextInputView reloadInputViews];
  }
  _customAccessory = view;
  _hasInputAccessoryView = NO;
  [self setDefaultInputAccessoryView];
}

- (void)setDefaultInputAccessoryView {
  if (self.accessoryID) {
    if (_hasInputAccessoryView || _backedTextInputView.inputAccessoryView != _customAccessory) {
      _hasInputAccessoryView = NO;
      _backedTextInputView.inputAccessoryView = _customAccessory;
      if (_backedTextInputView.isFirstResponder) [_backedTextInputView reloadInputViews];
    }
    return;
  }
  // number pads have no return key, so a return key type or button label adds a toolbar with one
  const UIKeyboardType type = _backedTextInputView.keyboardType;
  id label = _props[@"inputAccessoryViewButtonLabel"];
  const BOOL labelled = [label isKindOfClass:NSString.class];
  const BOOL numberPad = type == UIKeyboardTypeNumberPad || type == UIKeyboardTypePhonePad
    || type == UIKeyboardTypeDecimalPad || type == UIKeyboardTypeASCIICapableNumberPad;
  const BOOL returnKey = [_props[@"returnKeyType"] isKindOfClass:NSString.class]
    && _backedTextInputView.returnKeyType != UIReturnKeyDefault;
  const BOOL shouldHave = numberPad && (returnKey || labelled);
  if (_hasInputAccessoryView == shouldHave) return;
  _hasInputAccessoryView = shouldHave;
  if (shouldHave) {
    NSString* title = labelled ? label : [self returnKeyTitle:_backedTextInputView.returnKeyType];
    UIToolbar* toolbar = [UIToolbar new];
    [toolbar sizeToFit];
    toolbar.items = @[
      [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFlexibleSpace target:nil action:nil],
      [[UIBarButtonItem alloc] initWithTitle:title style:UIBarButtonItemStylePlain target:self
                                      action:@selector(handleInputAccessoryDoneButton)],
    ];
    _backedTextInputView.inputAccessoryView = toolbar;
  } else {
    _backedTextInputView.inputAccessoryView = nil;
  }
  if (_backedTextInputView.isFirstResponder) [_backedTextInputView reloadInputViews];
}

- (NSString*)returnKeyTitle:(UIReturnKeyType)type {
  switch (type) {
    case UIReturnKeyGo: return @"Go";
    case UIReturnKeyNext: return @"Next";
    case UIReturnKeySearch: return @"Search";
    case UIReturnKeySend: return @"Send";
    case UIReturnKeyYahoo: return @"Yahoo";
    case UIReturnKeyGoogle: return @"Google";
    case UIReturnKeyRoute: return @"Route";
    case UIReturnKeyJoin: return @"Join";
    case UIReturnKeyEmergencyCall: return @"Emergency Call";
    default: return @"Done";
  }
}

- (void)handleInputAccessoryDoneButton {
  [self textInputShouldSubmitOnReturn];
  if ([self textInputShouldReturn]) [_backedTextInputView endEditing:YES];
}

#pragma mark - Other

- (NSDictionary*)metrics:(BOOL)selection {
  NSMutableDictionary* payload = [@{
    @"text": _backedTextInputView.attributedText.string ?: @"",
    @"eventCount": @(_mostRecentEventCount),
  } mutableCopy];
  if (selection) {
    UITextRange* range = _backedTextInputView.selectedTextRange;
    UITextPosition* beginning = _backedTextInputView.beginningOfDocument;
    const NSInteger start = [_backedTextInputView offsetFromPosition:beginning toPosition:range.start];
    const NSInteger end = [_backedTextInputView offsetFromPosition:beginning toPosition:range.end];
    payload[@"selection"] = @{@"start": @(start), @"end": @(end)};
  }
  return payload;
}

- (void)updateState {
  _lastStringStateWasUpdatedWith = _backedTextInputView.attributedText;
  _mostRecentEventCount += _comingFromJS ? 0 : 1;
}

- (void)restoreTextSelectionIgnoringCaretChange:(BOOL)ignore {
  NSDictionary* selection = _props[@"selection"];
  if (![selection isKindOfClass:NSDictionary.class]) return;
  UITextPosition* beginning = _backedTextInputView.beginningOfDocument;
  const NSInteger start = [selection[@"start"] integerValue];
  const NSInteger end = selection[@"end"] ? [selection[@"end"] integerValue] : start;
  UITextPosition* from = [_backedTextInputView positionFromPosition:beginning offset:start];
  UITextPosition* to = [_backedTextInputView positionFromPosition:beginning offset:end];
  if (!from || !to || end < start) return;
  UITextRange* range = [_backedTextInputView
    textRangeFromPosition:from toPosition:to];
  if (ignore && range.empty) return;
  [_backedTextInputView setSelectedTextRange:range notifyDelegate:YES];
}

- (void)setAttributedString:(NSAttributedString*)attributedString {
  if ([self text:attributedString equals:_backedTextInputView.attributedText]) return;
  UITextRange* selectedRange = _backedTextInputView.selectedTextRange;
  const NSInteger oldTextLength = _backedTextInputView.attributedText.string.length;
  const NSInteger offsetStart = selectedRange
    ? [_backedTextInputView offsetFromPosition:_backedTextInputView.beginningOfDocument toPosition:selectedRange.start]
    : oldTextLength;
  _backedTextInputView.attributedText = attributedString;
  // setting the text moves the caret to the end; keep it at the same distance from the end
  UITextPosition* beginning = _backedTextInputView.beginningOfDocument;
  const NSInteger newOffset = MAX(0, NSInteger(attributedString.string.length) - (oldTextLength - offsetStart));
  UITextPosition* position = [_backedTextInputView positionFromPosition:beginning offset:newOffset];
  [_backedTextInputView setSelectedTextRange:[_backedTextInputView textRangeFromPosition:position toPosition:position]
                              notifyDelegate:YES];
  if ([_backedTextInputView isKindOfClass:RCTUITextView.class]) {
    [self invalidateMultilineHeight];
    [self revealMultilineCaretAfterLayout];
  } else {
    [_backedTextInputView scrollRangeToVisible:NSMakeRange(MIN(offsetStart, NSInteger(attributedString.length)), 0)];
  }
  [self restoreTextSelectionIgnoringCaretChange:YES];
  [self updateTypingAttributes];
  _lastStringStateWasUpdatedWith = attributedString;
}

// new text takes the attributes left of the caret, or right of it at the start
- (void)updateTypingAttributes {
  if (!_backedTextInputView.attributedText.length || !_backedTextInputView.selectedTextRange) return;
  const NSUInteger offsetStart = [_backedTextInputView offsetFromPosition:_backedTextInputView.beginningOfDocument
                                                               toPosition:_backedTextInputView.selectedTextRange.start];
  _backedTextInputView.typingAttributes =
    [_backedTextInputView.attributedText attributesAtIndex:offsetStart == 0 ? 0 : offsetStart - 1 effectiveRange:NULL];
}

- (void)scrollCursorIntoView {
  UITextRange* selectedRange = _backedTextInputView.selectedTextRange;
  if (!selectedRange.empty) return;
  const NSInteger offsetStart = [_backedTextInputView offsetFromPosition:_backedTextInputView.beginningOfDocument
                                                              toPosition:selectedRange.start];
  [_backedTextInputView scrollRangeToVisible:NSMakeRange(offsetStart, 0)];
}

- (void)setMultiline {
  UIView<RCTBackedTextInputViewProtocol>* old = _backedTextInputView;
  UITextRange* selection = old.selectedTextRange;
  const NSInteger start = selection ? [old offsetFromPosition:old.beginningOfDocument toPosition:selection.start] : 0;
  const NSInteger end = selection ? [old offsetFromPosition:old.beginningOfDocument toPosition:selection.end] : 0;
  const BOOL focused = old.isFirstResponder;
  [old removeFromSuperview];
  UIView<RCTBackedTextInputViewProtocol>* field =
    flag(_props, @"multiline", NO) ? [RCTUITextView new] : [RCTUITextField new];
  field.frame = old.frame;
  // RCTCopyBackedTextInput
  field.attributedText = old.attributedText;
  field.placeholder = old.placeholder;
  field.placeholderColor = old.placeholderColor;
  field.textContainerInset = old.textContainerInset;
  field.inputAccessoryView = old.inputAccessoryView;
  field.textInputDelegate = self;
  field.defaultTextAttributes = old.defaultTextAttributes;
  _backedTextInputView = field;
  _revealCaret = NO;
  [self addSubview:field];
  UITextPosition* from = [field positionFromPosition:field.beginningOfDocument offset:start];
  UITextPosition* to = [field positionFromPosition:field.beginningOfDocument offset:end];
  if (from && to) [field setSelectedTextRange:[field textRangeFromPosition:from toPosition:to] notifyDelegate:NO];
  if (focused) [field becomeFirstResponder];
  _hasInputAccessoryView = NO;
}

// dictation, marked text, secure entry and system font substitution all restyle the field's
// string, so only its characters are compared then
- (BOOL)text:(NSAttributedString*)newText equals:(NSAttributedString*)oldText {
  __block BOOL substituted = NO;
  [oldText enumerateAttribute:@"NSOriginalFont" inRange:NSMakeRange(0, oldText.length) options:0
                   usingBlock:^(id value, NSRange, BOOL* stop) {
    if (value) *stop = substituted = YES;
  }];
  NSString* language = _backedTextInputView.textInputMode.primaryLanguage;
  if ([language isEqualToString:@"dictation"] || [language isEqualToString:@"ko-KR"] ||
      _backedTextInputView.markedTextRange || _backedTextInputView.isSecureTextEntry || substituted)
    return [newText.string isEqualToString:oldText.string];
  return [newText isEqualToAttributedString:oldText];
}

- (void)command:(NSString*)name args:(NSArray*)args {
  if ([name isEqualToString:@"focus"]) [self focus];
  else if ([name isEqualToString:@"blur"]) [self blur];
  else if ([name isEqualToString:@"setTextAndSelection"] && args.count == 4) {
    id value = args[1];
    [self setTextAndSelection:[args[0] integerValue] value:[value isKindOfClass:NSString.class] ? value : nil
                        start:[args[2] integerValue] end:[args[3] integerValue]];
  } else NSAssert(NO, @"TextInput has no command %@", name);
}

- (void)reset {
  [_backedTextInputView resignFirstResponder];
}
- (UIView*)accessibilityView { return _backedTextInputView; }
@end

@implementation PeachTextInput {
  NSMutableDictionary<NSNumber*, PeachTextInputView*>* _inputs;
  NSMutableDictionary<NSString*, UIView*>* _accessories;
  PeachKeyboard* _keyboard;
}
- (instancetype)initWithKeyboard:(PeachKeyboard*)keyboard {
  self = [super init];
  if (self) {
    _inputs = [NSMutableDictionary dictionary];
    _accessories = [NSMutableDictionary dictionary];
    _keyboard = keyboard;
  }
  return self;
}

- (void)configure:(peach_node)node props:(NSDictionary*)props emit:(PeachTextInputEmit)emit {
  PeachTextInputView* input = _inputs[@(node)];
  if (!input) {
    input = [[PeachTextInputView alloc] initWithMultiline:flag(props, @"multiline", NO)];
    input.keyboard = _keyboard;
    __weak PeachTextInput* owner = self;
    input.focusChanged = ^(BOOL focused) {
      if (owner.onNativeFocus) owner.onNativeFocus(node, focused);
    };
    input.intrinsicChanged = ^{
      PeachTextInput* current = owner;
      if (current.core) peach_leaf_invalidate(current.core, node);
    };
    _inputs[@(node)] = input;
    peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::input, true);
  }
  input.emit = emit;
  [input updateProps:props];
  [input updateAccessory:input.accessoryID ? _accessories[input.accessoryID] : nil];
}

- (void)setAccessory:(UIView*)accessory replacing:(UIView*)previous identifier:(NSString*)identifier {
  if (!identifier || _accessories[identifier] == accessory ||
      (!accessory && _accessories[identifier] != previous)) return;
  _accessories[identifier] = accessory;
  for (PeachTextInputView* input in _inputs.objectEnumerator)
    if ([input.accessoryID isEqualToString:identifier]) [input updateAccessory:accessory];
}

- (void)command:(peach_node)node name:(NSString*)name args:(NSArray*)args {
  [_inputs[@(node)] command:name args:args];
}

- (BOOL)holds:(peach_node)node { return _inputs[@(node)] != nil; }
- (BOOL)measureMultiline:(peach_node)node width:(CGFloat)width height:(double*)height {
  return [_inputs[@(node)] measureMultilineWithWidth:width height:height];
}
- (UIView*)accessibilityView:(peach_node)node { return [_inputs[@(node)] accessibilityView]; }

- (void)show:(UIView*)view node:(peach_node)node {
  PeachTextInputView* input = _inputs[@(node)];
  if (input.superview != view) [view addSubview:input];
  if (!CGRectEqualToRect(input.frame, view.bounds)) input.frame = view.bounds;
  const peach_text_record* record = nullptr;
  if (peach_text_record_read(_core, node, &record) != PEACH_OK || !record->run_count) return;
  const double* insets = record->content_insets;
  const double* border = record->border_insets;
  [input updateAttributes:[_text attributes:&record->runs[0] paragraph:&record->paragraph]
                   border:UIEdgeInsetsMake(border[0], border[3], border[2], border[1])
                  padding:UIEdgeInsetsMake(insets[0] - border[0], insets[3] - border[3],
                                           insets[2] - border[2], insets[1] - border[1])];
}

- (void)forget:(peach_node)node {
  PeachTextInputView* input = _inputs[@(node)];
  if (!input) return;
  [input reset];
  [input removeFromSuperview];
  [_inputs removeObjectForKey:@(node)];
  peach_core_impl::layersSetPlatformFact(_core, node, peach_core_impl::LayerPlatformFact::input, false);
}
@end

@interface PeachAccessoryContent : PeachInputView
@property(nonatomic, copy) void (^visibilityChanged)(BOOL);
@end

@implementation PeachAccessoryContent
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.visibilityChanged) self.visibilityChanged(self.window != nil);
}
@end

@interface PeachAccessoryAnchor : UIView
@property(nonatomic, weak) UIView* accessory;
@end

@implementation PeachAccessoryAnchor
- (BOOL)canBecomeFirstResponder { return YES; }
- (UIView*)inputAccessoryView { return self.accessory; }
- (void)didMoveToWindow {
  [super didMoveToWindow];
  if (self.window) [self becomeFirstResponder];
}
@end

@implementation PeachInputAccessory {
  __weak PeachTextInput* _inputs;
  PeachAccessoryContent* _view;
  RCTInputAccessoryContentView* _presentation;
  PeachAccessoryAnchor* _anchor;
  NSString* _identifier;
  NSMutableArray<NSNumber*>* _nodes;
  PeachContainerEmit _emit;
}

- (instancetype)initWithInputs:(PeachTextInput*)inputs {
  if (!(self = [super init])) return nil;
  _inputs = inputs;
  _view = [PeachAccessoryContent new];
  _presentation = [RCTInputAccessoryContentView new];
  [_presentation insertSubview:_view atIndex:0];
  _nodes = [NSMutableArray new];
  __weak PeachInputAccessory* weakSelf = self;
  _view.visibilityChanged = ^(BOOL visible) {
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachInputAccessory* owner = weakSelf;
      if (owner && owner->_emit) owner->_emit(@"visibility", @{@"visible": @(visible)});
    });
  };
  return self;
}

- (void)configureRecord:(NSData*)record emit:(PeachContainerEmit)emit {
  auto spec = peach_container::readInputAccessory({static_cast<const uint8_t*>(record.bytes), record.length});
  if (!spec) [NSException raise:NSInvalidArgumentException format:@"invalid input accessory record"];
  _emit = emit;
  NSString* identifier = PeachRecordString(spec->nativeID);
  if (identifier != _identifier && ![identifier isEqualToString:_identifier]) {
    [_inputs setAccessory:nil replacing:_presentation identifier:_identifier];
    [_anchor resignFirstResponder];
    [_anchor removeFromSuperview];
    _anchor = nil;
    _identifier = identifier;
  }
  _presentation.backgroundColor = PeachRecordColor(spec->backgroundColor);
}

- (void)child:(peach_node)node { [_nodes addObject:@(node)]; }
- (PeachInputView*)inputView { return _view; }
- (BOOL)ownsView:(UIView*)view { return view.superview == _view; }

- (void)mountIn:(UIView*)container views:(id<PeachViewLookup>)views {
  const CGSize size = container.bounds.size;
  if (!CGSizeEqualToSize(size, _view.bounds.size)) {
    CGRect frame = _presentation.frame;
    frame.size = size;
    _presentation.frame = frame;
    _view.frame = CGRectMake(0, 0, size.width, size.height);
  }
  NSMutableSet<UIView*>* children = [NSMutableSet set];
  for (NSNumber* node in _nodes) {
    UIView* child = [views viewForNode:node.unsignedLongLongValue];
    if (!child) continue;
    [children addObject:child];
    if (child.superview != _view) [_view addSubview:child];
  }
  for (UIView* child in _view.subviews)
    if (![children containsObject:child]) [child removeFromSuperview];
  [_nodes removeAllObjects];
  if (_identifier) {
    [_inputs setAccessory:_presentation replacing:nil identifier:_identifier];
  } else if (!_anchor) {
    _anchor = [PeachAccessoryAnchor new];
    _anchor.accessory = _presentation;
    _anchor.hidden = YES;
    [container addSubview:_anchor];
  }
}

- (void)detach {
  [_inputs setAccessory:nil replacing:_presentation identifier:_identifier];
  [_anchor resignFirstResponder];
  [_anchor removeFromSuperview];
  _anchor = nil;
  _emit = nil;
  [_presentation removeFromSuperview];
}
@end
