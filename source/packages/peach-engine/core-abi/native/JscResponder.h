#pragma once
#include <JavaScriptCore/JavaScript.h>
#include <cmath>
#include "../peach_core_gesture.h"

namespace peach {
inline peach_node negotiateResponder(peach_core* core, JSContextRef context,
    const JSValueRef* args, JSValueRef* exception) {
  struct Invocation {
    JSContextRef context;
    JSObjectRef invoke;
    JSValueRef* exception;
  } invocation{context, JSValueToObject(context, args[3], exception), exception};
  const double target = JSValueToNumber(context, args[1], exception);
  const double phase = JSValueToNumber(context, args[2], exception);
  if (*exception || !invocation.invoke || !JSObjectIsFunction(context, invocation.invoke) ||
      !(target > 0 && target <= 9007199254740991.0 && target == std::floor(target)) ||
      (phase != 0 && phase != 1)) return PEACH_NODE_NONE;
  peach_node responder = PEACH_NODE_NONE;
  peach_core_negotiate_responder(core, static_cast<peach_node>(target), static_cast<uint32_t>(phase),
    [](void* user, peach_node node, uint32_t action, uint32_t phase) -> int {
      auto& call = *static_cast<Invocation*>(user);
      if (*call.exception) return 0;
      const JSValueRef args[] = {JSValueMakeNumber(call.context, node), JSValueMakeNumber(call.context, action),
                                JSValueMakeNumber(call.context, phase)};
      const auto value = JSObjectCallAsFunction(call.context, call.invoke, nullptr, 3, args, call.exception);
      if (!value || *call.exception) return 0;
      const double reply = JSValueToNumber(call.context, value, call.exception);
      return reply == 1 || reply == 2 || reply == 3 ? static_cast<int>(reply) : 0;
    }, &invocation, &responder);
  return responder;
}
}
