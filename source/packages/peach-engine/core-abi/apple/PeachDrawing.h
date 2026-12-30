#pragma once
#import <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
#else
#import <UIKit/UIKit.h>
#endif
#include <jsi/jsi.h>
#include <functional>
#include "include/core/SkFontMgr.h"

namespace peach {
#if TARGET_OS_OSX
using DrawingView = NSView;
#else
using DrawingView = UIView;
#endif
facebook::jsi::Object drawingAPI(facebook::jsi::Runtime&, double scale,
  std::function<sk_sp<SkFontMgr>()> appFonts);
DrawingView* drawingView();
void drawingPicture(DrawingView*, facebook::jsi::Runtime&, const facebook::jsi::Value&);
}
