#include "../../source/packages/peach-engine/core-abi/linux/embed.h"
#include "../../source/packages/peach-engine/core-abi/native/PeachHostLoop.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

namespace {
// the main thread's clock, in ms
double now;
peach::host::Loop* loop;

void expect(bool holds, const char* what, double hertz, double component, double value) {
  if (holds) return;
  std::fprintf(stderr, "%s at %g Hz with components of %g ms: %g\n", what, hertz, component, value);
  std::exit(1);
}

JSValueRef call(JSContextRef context, JSValueRef function, std::initializer_list<JSValueRef> arguments = {}) {
  return JSObjectCallAsFunction(context, JSValueToObject(context, function, nullptr), nullptr, arguments.size(),
      arguments.begin(), nullptr);
}

JSValueRef property(JSContextRef context, JSValueRef object, const char* name) {
  const auto key = JSStringCreateWithUTF8CString(name);
  const auto value = JSObjectGetProperty(context, JSValueToObject(context, object, nullptr), key, nullptr);
  JSStringRelease(key);
  return value;
}

JSObjectRef function(JSContextRef context, JSObjectCallAsFunctionCallback callback, void* data = nullptr) {
  JSClassDefinition definition = kJSClassDefinitionEmpty;
  definition.callAsFunction = callback;
  return JSObjectMake(context, JSClassCreate(&definition), data);
}

// bun's timers take whole milliseconds, one at least
struct Bun {
  struct Timer {
    double due;
    JSObjectRef callback;
  };
  JSGlobalContextRef context;
  std::map<uint32_t, Timer> timers;
  std::vector<JSObjectRef> microtasks;
  uint32_t lastTimer = 0;

  void runMicrotasks() {
    for (size_t next = 0; next < microtasks.size(); next++) call(context, microtasks[next]);
    microtasks.clear();
  }
};
Bun* bun;

void installBun(JSGlobalContextRef context) {
  const auto define = [&](const char* name, JSObjectCallAsFunctionCallback callback) {
    const auto key = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(context, JSContextGetGlobalObject(context), key, function(context, callback),
        kJSPropertyAttributeNone, nullptr);
    JSStringRelease(key);
  };
  define("setTimeout", [](JSContextRef context, JSObjectRef, JSObjectRef, size_t, const JSValueRef arguments[], JSValueRef*) {
    const double delay = std::max(1.0, std::floor(JSValueToNumber(context, arguments[1], nullptr)));
    bun->timers.emplace(++bun->lastTimer, Bun::Timer{now + delay, JSValueToObject(context, arguments[0], nullptr)});
    return JSValueMakeNumber(context, bun->lastTimer);
  });
  define("clearTimeout", [](JSContextRef context, JSObjectRef, JSObjectRef, size_t, const JSValueRef arguments[], JSValueRef*) {
    bun->timers.erase(uint32_t(JSValueToNumber(context, arguments[0], nullptr)));
    return JSValueMakeUndefined(context);
  });
  define("queueMicrotask", [](JSContextRef context, JSObjectRef, JSObjectRef, size_t, const JSValueRef arguments[], JSValueRef*) {
    bun->microtasks.push_back(JSValueToObject(context, arguments[0], nullptr));
    return JSValueMakeUndefined(context);
  });
}
}  // namespace

extern "C" int bun_embed_run_entry(JSValueRef*) { return 0; }

extern "C" double bun_embed_next_timeout() {
  double next = INFINITY;
  for (const auto& [id, timer] : bun->timers) next = std::min(next, timer.due - now);
  return next;
}

extern "C" void bun_embed_tick() {
  std::vector<uint32_t> due;
  for (const auto& [id, timer] : bun->timers)
    if (timer.due <= now) due.push_back(id);
  for (const auto id : due) {
    const auto timer = bun->timers.extract(id);
    if (!timer.empty()) call(bun->context, timer.mapped().callback);
    bun->runMicrotasks();
  }
  bun->runMicrotasks();
}

namespace {
// what react renders and how long after its vsync a frame callback comes, in ms
constexpr double kWork = 200, kDelivery = 0.3;

struct Page {
  double hertz;
  // what one of its components and one of its frames take, in ms
  double component = 0.3, frame = 1;
  bool moves = true;
  // the host tells react when the display's next frame comes
  bool frameClock = true;
  // the display gives no frame from here on
  double displayEnds = INFINITY;
};

struct Render {
  // how long a frame callback waited for react, react held its frame up from within it and react waited after it
  double late = 0, held = 0, idle = 0;
  double took = 0;
  // vsyncs without a frame, and how often react asked for the time before its turn's was up
  int missed = 0, early = 0;
};

// android's main thread: bun's wake-ups, on whole milliseconds, and the display's frames, each at the first vsync after
// the last one's work. the one due first runs first
class MainThread {
 public:
  explicit MainThread(const Page& page) : page(page), refresh(1000 / page.hertz) {}

  Render render() {
    now = 0;
    OpaqueJSContext engine{JSObjectMake(nullptr, nullptr, nullptr)};
    Bun timers{&engine};
    bun = &timers;
    installBun(&engine);
    peach::host::LoopHost host;
    host.user = this;
    host.displayNowMs = [] { return now; };
    if (page.frameClock) {
      host.schedulerSliceMs = 2;
      host.schedulerFrameClock = [](double* nowSec, double* targetSec, double* intervalSec) {
        return peach::host::loopNextFrame(loop, nowSec, targetSec, intervalSec);
      };
    }
    host.armFrame = [](void* user, double delay) { self(user).wanted = !std::isnan(delay); };
    host.scheduleRuntime = [](void* user, double delay) {
      self(user).wakeAt = std::isfinite(delay) ? std::floor(now) + std::ceil(delay) : INFINITY;
    };
    host.frame = [](void* user, double) {
      MainThread& thread = self(user);
      thread.result.held = std::max(thread.result.held, now - thread.frameBegan);
      now += thread.page.frame;
      peach::host::FrameResult result;
      if (thread.page.moves) result.nextDueMs = INFINITY;
      return result;
    };
    loop = peach::host::loopCreate(&engine, host, {[](uint32_t) {}, [](double, double, double) -> uint64_t { return 1; },
        [](uint32_t, uint64_t, double) {}, [](uint64_t) {}, [] {}});
    peach::host::loopRequestFrame(loop, peach::host::kFrameAnimation);
    // the page has shown frames by the time react begins
    timers.timers.emplace(++timers.lastTimer, Bun::Timer{3 * refresh + 1, function(&engine, begin, this)});
    peach::host::loopRuntimeTurn(loop);
    while (left > 0 && now < kWork * 100) step();
    result.took = left > 0 ? INFINITY : now - beganAt;
    peach::host::loopDestroy(loop);
    javascript::values.clear();
    return result;
  }

 private:
  const Page page;
  const double refresh;
  Render result;
  double left = kWork, beganAt = 0, wakeAt = INFINITY, askedAt = 0, lastVsync = 0, frameBegan = 0;
  bool wanted = false, turned = true;

  static MainThread& self(void* user) { return *static_cast<MainThread*>(user); }

  static JSValueRef scheduler(JSContextRef context, const char* method) {
    return property(context, property(context, JSContextGetGlobalObject(context), "nativeRuntimeScheduler"), method);
  }

  static JSValueRef begin(JSContextRef context, JSObjectRef timer, JSObjectRef, size_t, const JSValueRef[], JSValueRef*) {
    self(JSObjectGetPrivate(timer)).beganAt = now;
    self(JSObjectGetPrivate(timer)).turned = true;
    return call(context, scheduler(context, "unstable_scheduleCallback"),
        {JSValueMakeNumber(context, 3), function(context, renderTurn, JSObjectGetPrivate(timer))});
  }

  // react reads the clock after each component, and asks once the time it was told is up
  static JSValueRef renderTurn(JSContextRef context, JSObjectRef work, JSObjectRef, size_t, const JSValueRef arguments[], JSValueRef*) {
    MainThread& thread = self(JSObjectGetPrivate(work));
    if (!std::exchange(thread.turned, true)) thread.result.idle = std::max(thread.result.idle, now - thread.askedAt);
    const double end = now + JSValueToNumber(context, arguments[1], nullptr);
    for (;;) {
      now += thread.page.component;
      thread.left -= thread.page.component;
      if (thread.left <= 0) return JSValueMakeUndefined(context);
      if (now < end) continue;
      if (JSValueToNumber(context, call(context, scheduler(context, "unstable_shouldYield")), nullptr) != 0) return work;
      thread.result.early++;
    }
  }

  void step() {
    const double vsync = (std::floor(askedAt / refresh) + 1) * refresh;
    const double signal = wanted && vsync < page.displayEnds ? vsync + kDelivery : INFINITY;
    now = std::max(now, std::min(wakeAt, signal));
    if (signal <= now && std::floor(vsync) < wakeAt) {
      result.late = std::max(result.late, now - signal);
      result.missed += int(std::round((vsync - lastVsync) / refresh)) - 1;
      lastVsync = vsync;
      frameBegan = now;
      peach::host::loopFrame(loop, std::max(vsync, std::floor(now / refresh) * refresh), refresh);
      askedAt = now;
      turned = false;
    } else {
      wakeAt = INFINITY;
      peach::host::loopRuntimeTurn(loop);
    }
  }
};

Render render(const Page& page) { return MainThread(page).render(); }
}  // namespace

int main() {
  // a turn's time, and what has to be left before the next frame for one to begin
  constexpr double kTurn = 2, kLeft = 2;
  for (const double component : {0.3, 1.4}) {
    for (const double hertz : {24, 48, 60, 90, 120, 144, 165, 240}) {
      const auto check = [&](bool holds, const char* what, double value) { expect(holds, what, hertz, component, value); };
      for (const double frame : {0.3, 1.0, 3.0, 6.0, 9.0, 12.0}) {
        const auto moving = render({.hertz = hertz, .component = component, .frame = frame});
        check(moving.held == 0, "a render under way holds up a frame from within, in ms,", moving.held);
        check(moving.idle == 0, "react waits after a frame that is out, in ms,", moving.idle);
        check(moving.early == 0, "asks for the time before a turn's is up", moving.early);
        const double refresh = 1000 / hertz, work = kDelivery + frame;
        // a frame, react's turn after it and the component that ends the turn
        const double period = std::ceil((work + kTurn + component) / refresh) * refresh;
        if (period == refresh) {
          check(moving.late == 0, "a frame callback waits for react, in ms,", moving.late);
          check(moving.missed == 0, "vsyncs without a frame while react renders", moving.missed);
        }
        // react has the time until the first refresh after the frame's work, and one turn at least
        const double share = std::max(kTurn, std::ceil(work / refresh) * refresh - work - kLeft);
        check(moving.took <= (kWork / share + 1) * period, "react renders 200 ms beside an animation, in ms,", moving.took);
      }
      const auto still = render({.hertz = hertz, .component = component, .moves = false});
      check(still.took < kWork + 2 * component, "react renders 200 ms on a page that stands still, in ms,", still.took);
      const auto unseen = render({.hertz = hertz, .component = component, .displayEnds = 3000 / hertz});
      check(unseen.took < kWork * 3, "react renders 200 ms with the display off, in ms,", unseen.took);
      const auto blind = render({.hertz = hertz, .component = component, .frameClock = false});
      check(blind.late > 5, "no frame callback waits for a turn of 16 ms, in ms,", blind.late);
    }
  }
  std::puts("react renders between the display's frames, whatever its rate");
}
