#import <AppKit/AppKit.h>
#include <cassert>
#include "../../source/packages/peach-engine/core-abi/macos/PeachMacAccessibilityRole.h"

int main() {
  @autoreleasepool {
    assert([peachMacAccessibilityRole(@"image", 0, false) isEqualToString:NSAccessibilityImageRole]);
    assert([peachMacAccessibilityRole(nil, PEACH_ACCESSIBILITY_ROLE_IMAGE, false) isEqualToString:NSAccessibilityImageRole]);
    assert([peachMacAccessibilityRole(@"button", PEACH_ACCESSIBILITY_ROLE_IMAGE, false) isEqualToString:NSAccessibilityButtonRole]);
    assert([peachMacAccessibilityRole(nil, 0, true) isEqualToString:NSAccessibilityStaticTextRole]);
    assert([peachMacAccessibilityRole(nil, 0, false) isEqualToString:NSAccessibilityUnknownRole]);
  }
}
