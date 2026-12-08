#define NOMINMAX
#define JS_NO_EXPORT
#include <windows.h>

#include "BunContext.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace {
using Clock = std::chrono::steady_clock;

JSValueRef lookup(JSGlobalContextRef context, const char* name, JSValueRef* exception) {
  const auto property = JSStringCreateWithUTF8CString(name);
  const auto value = JSObjectGetProperty(context, JSContextGetGlobalObject(context), property, exception);
  JSStringRelease(property);
  return value;
}

int report(JSGlobalContextRef context, JSValueRef exception, const char* fallback) {
  if (exception) {
    const auto description = JSValueToStringCopy(context, exception, nullptr);
    if (description) {
      char text[2048];
      JSStringGetUTF8CString(description, text, sizeof text);
      JSStringRelease(description);
      std::fprintf(stderr, "%s\n", text);
      return 1;
    }
  }
  std::fprintf(stderr, "%s\n", fallback);
  return 1;
}
}

int main(int argc, char** argv) {
  const auto started = Clock::now();
  const auto context = peach::createBunContext(argc, argv);
  if (!context) return 1;
  JSValueRef exception = nullptr;
  if (bun_embed_run_entry(&exception) || exception)
    return report(context, exception, "Bun could not start One");
  const auto addon = GetModuleHandleW(L"peach-windows.node");
  if (!addon) return report(context, nullptr, "One's Windows addon could not be found");
  using Frame = int (*)(double);
  const auto frame = reinterpret_cast<Frame>(GetProcAddress(addon, "peach_windows_frame"));
  if (!frame) return report(context, nullptr, "One's Windows frame entry could not be found");
  const auto after = JSValueToObject(context, lookup(context, "peachWindowsAfterFrame", &exception), &exception);
  const auto finish = JSValueToObject(context, lookup(context, "peachWindowsFinish", &exception), &exception);
  if (exception || !after || !finish)
    return report(context, exception, "One's Windows bootstrap is incomplete");

  int result = 0;
  do {
    bun_embed_tick();
    const auto duration = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
    bun_embed_lock(context);
    result = frame(duration);
    bun_embed_unlock(context);
    if (result <= 0) break;
    const JSValueRef time = JSValueMakeNumber(context, duration);
    JSObjectCallAsFunction(context, after, nullptr, 1, &time, &exception);
    if (exception) break;
    const double next = bun_embed_next_timeout();
    const auto timeout = std::isfinite(next) ? DWORD(std::ceil(std::clamp(next, 0., 8.))) : DWORD(8);
    if (MsgWaitForMultipleObjectsEx(0, nullptr, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) {
      result = -1;
      break;
    }
  } while (result > 0);

  if (exception) report(context, exception, "One's Windows frame callback failed");
  JSValueRef closeError = nullptr;
  JSObjectCallAsFunction(context, finish, nullptr, 0, nullptr, &closeError);
  if (closeError) return report(context, closeError, "One could not close");
  return result < 0 || exception ? 1 : 0;
}
