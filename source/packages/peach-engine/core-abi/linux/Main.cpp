#include "../native/BunContext.h"
#include "../native/PeachHostLoop.h"
#include "Runtime.h"

#include <glib.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <unistd.h>

namespace {
using namespace peach;
using namespace peach::linux_host;

int report(JSGlobalContextRef ctx, JSValueRef exception) {
  if (!exception) return 1;
  const auto text = JSValueToStringCopy(ctx, exception, nullptr);
  if (!text) return 1;
  char message[2048];
  JSStringGetUTF8CString(text, message, sizeof message);
  JSStringRelease(text);
  std::fprintf(stderr, "%s\n", message);
  return 1;
}

void setSourceDeadline(GSource* source, double delay) {
  const auto deadline = std::isfinite(delay)
      ? g_get_monotonic_time() + gint64(std::ceil(std::clamp(delay, 0., double(G_MAXUINT)) * 1000.))
      : -1;
  g_source_set_ready_time(source, deadline);
}

struct Launcher {
  JSGlobalContextRef context;
  const Addon* addon = nullptr;
  host::Loop* loop = nullptr;
  GSource* wake = nullptr;
  GSource* displayDeadline = nullptr;
  GThread* thread = g_thread_self();
  bool failed = false;

  void armFrame(double delay) {
    if (g_thread_self() != thread) {
      setSourceDeadline(displayDeadline, delay);
      return;
    }
    setSourceDeadline(displayDeadline, delay == 0 ? NAN : delay);
    addon->armFrame(delay == 0);
  }
};

}

extern "C" int __wrap_main(int argc, const char* const* argv) {
  std::array<char, PATH_MAX> executable{};
  const auto bytes = readlink("/proc/self/exe", executable.data(), executable.size() - 1);
  if (bytes < 0 || size_t(bytes) == executable.size() - 1) return 1;
  const auto* slash = std::strrchr(executable.data(), '/');
  if (!slash) return 1;
  const std::string path = std::string(executable.data(), size_t(slash + 1 - executable.data())) +
      "peach-linux.node";
  const auto ctx = peach::createBunContext(argc, argv);
  if (!ctx) return 1;
  auto* addon = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!addon) {
    std::fprintf(stderr, "%s\n", dlerror());
    return 1;
  }
  using Bind = const Addon* (*)(const Runtime*);
  const auto bind = reinterpret_cast<Bind>(dlsym(addon, "peach_linux_bind"));
  const int fd = bun_embed_poll_fd();
  if (!bind || fd < 0) return 1;

  Launcher launcher{ctx};
  const Runtime runtime{&launcher,
      [](void* user, double time, double refreshInterval) {
        host::loopFrame(static_cast<Launcher*>(user)->loop, time, refreshInterval);
      },
      [](void* user) {
        host::loopRequestFrame(static_cast<Launcher*>(user)->loop, host::kFramePaint);
      },
      [](void* user) { setSourceDeadline(static_cast<Launcher*>(user)->wake, 0); }};
  launcher.addon = bind(&runtime);
  static GSourceFuncs sourceFuncs{nullptr, nullptr, [](GSource*, GSourceFunc callback, void* user) {
    return callback(user);
  }, nullptr, nullptr, nullptr};
  launcher.wake = g_source_new(&sourceFuncs, sizeof(GSource));
  g_source_add_unix_fd(launcher.wake, fd, G_IO_IN);
  g_source_set_callback(launcher.wake, [](void* user) -> gboolean {
    host::loopRuntimeTurn(static_cast<Launcher*>(user)->loop);
    return G_SOURCE_CONTINUE;
  }, &launcher, nullptr);
  g_source_attach(launcher.wake, nullptr);
  launcher.displayDeadline = g_source_new(&sourceFuncs, sizeof(GSource));
  g_source_set_callback(launcher.displayDeadline, [](void* user) -> gboolean {
    auto& launcher = *static_cast<Launcher*>(user);
    g_source_set_ready_time(launcher.displayDeadline, -1);
    launcher.addon->armFrame(true);
    return G_SOURCE_CONTINUE;
  }, &launcher, nullptr);
  g_source_attach(launcher.displayDeadline, nullptr);
  launcher.loop = host::loopCreate(ctx, {
      .user = &launcher,
      .displayNowMs = [] { return g_get_monotonic_time() / 1000.0; },
      .armFrame = [](void* user, double delay) { static_cast<Launcher*>(user)->armFrame(delay); },
      .scheduleRuntime = [](void* user, double delay) {
        setSourceDeadline(static_cast<Launcher*>(user)->wake, delay);
      },
      .turn = [](void* user, double time) { return static_cast<Launcher*>(user)->addon->turn(time); },
      .frame = [](void* user, double time) {
        host::FrameResult result;
        result.nextDueMs = static_cast<Launcher*>(user)->addon->frame(time, result.appEvents);
        return result;
      },
      .report = [](void* user, JSValueRef exception) {
        auto& launcher = *static_cast<Launcher*>(user);
        report(launcher.context, exception);
        launcher.failed = true;
      },
  }, launcher.addon->clock);

  JSValueRef exception = nullptr;
  int status = host::loopRunEntry(launcher.loop, &exception);
  if (!status && !exception) {
    host::loopRuntimeTurn(launcher.loop);
    do {
      status = launcher.addon->iterate(ctx, [](void* value) {
        bun_embed_lock(static_cast<JSGlobalContextRef>(value));
      }, [](void* value) { bun_embed_unlock(static_cast<JSGlobalContextRef>(value)); });
    } while (status > 0 && !launcher.failed);

    const auto name = JSStringCreateWithUTF8CString("peachLinuxFinish");
    const auto finish = JSObjectGetProperty(ctx, JSContextGetGlobalObject(ctx), name, &exception);
    JSStringRelease(name);
    if (!exception && JSValueIsObject(ctx, finish))
      JSObjectCallAsFunction(ctx, JSValueToObject(ctx, finish, &exception), nullptr, 0, nullptr, &exception);
  } else {
    launcher.failed = true;
  }
  bind(nullptr);
  host::loopDestroy(launcher.loop);
  g_source_destroy(launcher.displayDeadline);
  g_source_unref(launcher.displayDeadline);
  g_source_destroy(launcher.wake);
  g_source_unref(launcher.wake);
  dlclose(addon);
  if (exception) return report(ctx, exception);
  return launcher.failed || status < 0 ? 1 : 0;
}
