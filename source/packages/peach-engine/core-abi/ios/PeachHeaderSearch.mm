#import "PeachHeaderSearch.h"

@implementation PeachHeaderSearch {
  UISearchController* _controller;
  std::optional<peach_container::StackSearchBar> _options;
}
- (instancetype)init {
  if ((self = [super init])) {
    _controller = [[UISearchController alloc] initWithSearchResultsController:nil];
    _controller.delegate = self;
    _controller.searchBar.delegate = self;
  }
  return self;
}
- (void)configure:(const peach_container::StackSearchBar&)spec inItem:(UINavigationItem*)item {
  if (_options == spec) return;
  _options = spec;
  UISearchBar* bar = _controller.searchBar;
  bar.placeholder = PeachRecordString(spec.placeholder);
  NSDictionary* capitalize = @{@"none": @(UITextAutocapitalizationTypeNone), @"words": @(UITextAutocapitalizationTypeWords),
    @"sentences": @(UITextAutocapitalizationTypeSentences), @"characters": @(UITextAutocapitalizationTypeAllCharacters)};
  NSNumber* style = capitalize[PeachRecordString(spec.autoCapitalize) ?: @"systemDefault"];
  bar.autocapitalizationType = style ? (UITextAutocapitalizationType)style.integerValue : UITextAutocapitalizationTypeSentences;
  NSDictionary* keyboards = @{@"text": @(UIKeyboardTypeDefault), @"number": @(UIKeyboardTypeNumberPad),
    @"email": @(UIKeyboardTypeEmailAddress), @"phone": @(UIKeyboardTypePhonePad)};
  if (spec.inputType) bar.keyboardType = (UIKeyboardType)[keyboards[PeachRecordString(spec.inputType)] integerValue];
  if (spec.obscureBackground) _controller.obscuresBackgroundDuringPresentation = *spec.obscureBackground;
  if (spec.hideNavigationBar) _controller.hidesNavigationBarDuringPresentation = *spec.hideNavigationBar;
  if (spec.barTintColor) bar.searchTextField.backgroundColor = PeachRecordColor(spec.barTintColor);
  if (spec.tintColor) bar.tintColor = PeachRecordColor(spec.tintColor);
  if (spec.textColor) bar.searchTextField.textColor = PeachRecordColor(spec.textColor);
  item.hidesSearchBarWhenScrolling = spec.hideWhenScrolling.value_or(true);
  NSMutableDictionary* placements = [@{@"automatic": @(UINavigationItemSearchBarPlacementAutomatic),
    @"inline": @(UINavigationItemSearchBarPlacementInline), @"stacked": @(UINavigationItemSearchBarPlacementStacked),
    @"integrated": @(UINavigationItemSearchBarPlacementInline), @"integratedButton": @(UINavigationItemSearchBarPlacementInline),
    @"integratedCentered": @(UINavigationItemSearchBarPlacementInline)} mutableCopy];
  if (@available(iOS 26.0, *)) {
    placements[@"integrated"] = @(UINavigationItemSearchBarPlacementIntegrated);
    placements[@"integratedButton"] = @(UINavigationItemSearchBarPlacementIntegratedButton);
    placements[@"integratedCentered"] = @(UINavigationItemSearchBarPlacementIntegratedCentered);
  } else if (spec.cancelButtonText) {
    [bar setValue:PeachRecordString(spec.cancelButtonText) forKey:@"cancelButtonText"];
  }
  NSString* placementName = PeachRecordString(spec.placement) ?: @"automatic";
  NSNumber* placement = placements[placementName];
  NSAssert(placement, @"search bar placement %@ has no UIKit value", placementName);
  item.preferredSearchBarPlacement = (UINavigationItemSearchBarPlacement)placement.integerValue;
  if (@available(iOS 26.0, *))
    item.searchBarPlacementAllowsToolbarIntegration = item.preferredSearchBarPlacement != UINavigationItemSearchBarPlacementStacked &&
      spec.allowToolbarIntegration.value_or(true);
  if (item.searchController != _controller) item.searchController = _controller;
}
- (void)perform:(const peach_container::StackSearchCommand&)command {
  UISearchBar* bar = _controller.searchBar;
  const std::string& name = command.name;
  if (name == "focus") [bar becomeFirstResponder];
  else if (name == "blur") [bar resignFirstResponder];
  else if (name == "clearText") bar.text = @"";
  else if (name == "setText") bar.text = PeachRecordString(command.text);
  else if (name == "toggleCancelButton") [bar setShowsCancelButton:command.show.value_or(false) animated:YES];
  else if (name == "cancelSearch") {
    [self searchBarCancelButtonClicked:bar];
    _controller.active = NO;
  }
}
- (void)searchBarTextDidBeginEditing:(UISearchBar*)searchBar {
  if (!_controller.automaticallyShowsCancelButton) [searchBar setShowsCancelButton:YES animated:YES];
  if (searchBar.isFirstResponder) _emit(@"onFocus", searchBar.text ?: @"");
}
- (void)searchBarTextDidEndEditing:(UISearchBar*)searchBar {
  _emit(@"onBlur", searchBar.text ?: @"");
  if (!_controller.automaticallyShowsCancelButton) [searchBar setShowsCancelButton:NO animated:YES];
}
- (void)searchBar:(UISearchBar*)searchBar textDidChange:(NSString*)text { _emit(@"onChangeText", searchBar.text ?: @""); }
- (void)searchBarSearchButtonClicked:(UISearchBar*)searchBar { _emit(@"onSearchButtonPress", searchBar.text ?: @""); }
- (void)searchBarCancelButtonClicked:(UISearchBar*)searchBar {
  searchBar.text = @"";
  [searchBar resignFirstResponder];
  if (!_controller.automaticallyShowsCancelButton) [searchBar setShowsCancelButton:NO animated:YES];
  _emit(@"onCancelButtonPress", @"");
  _emit(@"onChangeText", @"");
}
- (void)didPresentSearchController:(UISearchController*)controller {
  _emit(@"onOpen", controller.searchBar.text ?: @"");
}
- (void)didDismissSearchController:(UISearchController*)controller {
  _emit(@"onClose", controller.searchBar.text ?: @"");
}
@end
