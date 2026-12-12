#pragma once
#import <AppKit/AppKit.h>
#include "../../native/core/accessibility/record_types.h"

static inline NSAccessibilityRole peachMacAccessibilityRole(NSString* semantic, uint32_t role, bool textNode) {
  if (@available(macOS 26, *)) {
    if ([semantic isEqualToString:@"heading"]) return NSAccessibilityHeadingRole;
  }
  if (textNode) return NSAccessibilityStaticTextRole;
  static NSDictionary<NSString*, NSAccessibilityRole>* const roles = @{
    @"button": NSAccessibilityButtonRole, @"link": NSAccessibilityLinkRole,
    @"image": NSAccessibilityImageRole,
    @"checkbox": NSAccessibilityCheckBoxRole, @"switch": NSAccessibilityCheckBoxRole,
    @"radio": NSAccessibilityRadioButtonRole, @"radiogroup": NSAccessibilityRadioGroupRole,
    @"combobox": NSAccessibilityComboBoxRole, @"listbox": NSAccessibilityListRole,
    @"list": NSAccessibilityListRole, @"slider": NSAccessibilitySliderRole,
    @"progressbar": NSAccessibilityProgressIndicatorRole, @"tablist": NSAccessibilityTabGroupRole,
    @"tab": NSAccessibilityRadioButtonRole, @"tabpanel": NSAccessibilityGroupRole, @"group": NSAccessibilityGroupRole,
    @"menu": NSAccessibilityMenuRole, @"menubar": NSAccessibilityMenuBarRole,
    @"menuitem": NSAccessibilityMenuItemRole, @"menuitemcheckbox": NSAccessibilityMenuItemRole,
    @"menuitemradio": NSAccessibilityMenuItemRole, @"toolbar": NSAccessibilityToolbarRole,
  };
  NSAccessibilityRole fallback = NSAccessibilityUnknownRole;
  if (role == PEACH_ACCESSIBILITY_ROLE_BUTTON) fallback = NSAccessibilityButtonRole;
  if (role == PEACH_ACCESSIBILITY_ROLE_IMAGE) fallback = NSAccessibilityImageRole;
  if (role == PEACH_ACCESSIBILITY_ROLE_ADJUSTABLE) fallback = NSAccessibilitySliderRole;
  return (semantic ? roles[semantic] : nil) ?: fallback;
}
