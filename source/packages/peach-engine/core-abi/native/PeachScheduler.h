#pragma once

#include <JavaScriptCore/JavaScript.h>
#include <limits>
#include "../../native/frame/frame_policy.h"

namespace peach {

// the guest scheduler's operations (packages/one-runtime/src/core/native/runtime-scheduler.ts).
inline double schedulerPolicy(runtime::Scheduler& scheduler, int op, double a, double b, double c) {
  const auto latest = scheduler.latest();
  switch (op) {
    case 10: return scheduler.schedule(a >= 1 && a <= 5 ? int(a) : 3, b);
    case 11: if (a >= 1 && a <= latest) scheduler.cancel(uint32_t(a)); return 0;
    case 12: return latest;
    case 13: return a >= 1 && scheduler.pending(a < latest ? uint32_t(a) : latest);
    case 14: return scheduler.arm();
    case 15: return scheduler.restart();
    case 17: return scheduler.begin(int(a), b, c != 0);
    case 18: return scheduler.expired(a);
    case 19: return scheduler.finish(int(a), int(b), c);
    case 20: return scheduler.delayToFrame();
    case 21: return scheduler.yield(a);
    case 22: return scheduler.level();
    default: return 0;
  }
}

inline void installSchedulerPolicy(JSGlobalContextRef context, double sliceMs = 16,
                                   runtime::Scheduler::FrameClock frameClock = nullptr) {
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.finalize = [](JSObjectRef object) {
    delete static_cast<runtime::Scheduler*>(JSObjectGetPrivate(object));
  };
  definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef,
                                  size_t count, const JSValueRef* args, JSValueRef*) -> JSValueRef {
    if (count != 4 || !JSValueIsNumber(context, args[0]) || !JSValueIsNumber(context, args[1]) ||
        !JSValueIsNumber(context, args[2]) || !JSValueIsNumber(context, args[3])) {
      return JSValueMakeUndefined(context);
    }
    const double op = JSValueToNumber(context, args[0], nullptr);
    if (!(op >= 10 && op <= 22) || std::trunc(op) != op) return JSValueMakeUndefined(context);
    auto& scheduler = *static_cast<runtime::Scheduler*>(JSObjectGetPrivate(function));
    const double a = JSValueToNumber(context, args[1], nullptr);
    const double b = JSValueToNumber(context, args[2], nullptr);
    const double c = JSValueToNumber(context, args[3], nullptr);
    if ((op == 17 || op == 19) &&
        (!(a >= 0 && a <= std::numeric_limits<int>::max()) || std::trunc(a) != a))
      return JSValueMakeUndefined(context);
    if (op == 19 && b != 0 && b != 1 && b != 3) return JSValueMakeUndefined(context);
    return JSValueMakeNumber(context, schedulerPolicy(scheduler, int(op), a, b, c));
  };
  const auto klass = JSClassCreate(&definition);
  const auto policy = JSObjectMake(context, klass, new runtime::Scheduler(sliceMs, frameClock));
  JSClassRelease(klass);
  const auto name = JSStringCreateWithUTF8CString("__peachSchedulerPolicy");
  JSObjectSetProperty(context, JSContextGetGlobalObject(context), name, policy,
    kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(name);
}

}
