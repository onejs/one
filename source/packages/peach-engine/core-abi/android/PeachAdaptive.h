#pragma once
#include <JavaScriptCore/JavaScript.h>

namespace peach {
void registerAndroidAdaptive(JSGlobalContextRef context, double width, double height,
    bool hasHingeSensor, float hingeAngle);
void updateAndroidAdaptiveWindow(double width, double height);
void updateAndroidAdaptiveHinge(float angle);
}
