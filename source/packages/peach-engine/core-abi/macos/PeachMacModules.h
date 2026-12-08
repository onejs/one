#pragma once
#import <AppKit/AppKit.h>
#include <jsi/jsi.h>
#include <functional>

namespace peach {
void installMacModules(facebook::jsi::Runtime&, NSView*, std::function<void()> reload);
}
