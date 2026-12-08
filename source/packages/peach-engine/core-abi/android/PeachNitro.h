#pragma once
#include <JavaScriptCore/JavaScript.h>
#include <jsi/jsi.h>
#include <functional>

namespace peach {
std::unique_ptr<facebook::jsi::Runtime> installAndroidNitro(
    JSGlobalContextRef context, std::function<void()> wake,
    std::function<void(bool, bool)> splash);
}
