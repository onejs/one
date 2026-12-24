#include "../../source/packages/peach-engine/core-abi/linux/embed.h"
#include "../../source/packages/peach-engine/core-abi/native/PeachHostLoop.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {
using Call = std::function<void()>;
using Log = std::vector<std::string>;

// the main thread's clock, in ms. it stands but for the check
double now;
JSGlobalContextRef context;
Log log;

void expect(const Log& wanted, const char* what) {
  if (log == wanted) {
    log.clear();
    return;
  }
  std::fprintf(stderr, "%s:\n", what);
  for (const auto& [name, lines] : {std::pair{"wanted", &wanted}, std::pair{"got", static_cast<const Log*>(&log)}}) {
    std::fprintf(stderr, "  %s", name);
    for (const auto& line : *lines) std::fprintf(stderr, " | %s", line.c_str());
    std::fputc('\n', stderr);
  }
  std::exit(1);
}

JSObjectRef function(Call call) {
  static const JSClassRef type = [] {
    JSClassDefinition definition = kJSClassDefinitionEmpty;
    definition.finalize = [](JSObjectRef function) { delete static_cast<Call*>(JSObjectGetPrivate(function)); };
    definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t, const JSValueRef[],
                                   JSValueRef*) {
      (*static_cast<Call*>(JSObjectGetPrivate(function)))();
      return JSValueMakeUndefined(context);
    };
    return JSClassCreate(&definition);
  }();
  return JSObjectMake(context, type, new Call(std::move(call)));
}

JSValueRef call(JSValueRef function, std::initializer_list<JSValueRef> arguments = {}) {
  return JSObjectCallAsFunction(context, JSValueToObject(context, function, nullptr), nullptr, arguments.size(),
      arguments.begin(), nullptr);
}

JSValueRef property(JSValueRef object, const char* name) {
  const auto key = JSStringCreateWithUTF8CString(name);
  const auto value = JSObjectGetProperty(context, JSValueToObject(context, object, nullptr), key, nullptr);
  JSStringRelease(key);
  return value;
}

JSValueRef global(const char* name) { return property(JSContextGetGlobalObject(context), name); }

// bun's timers and microtasks
struct Bun {
  std::map<uint32_t, std::pair<double, JSObjectRef>> timers;
  std::vector<JSObjectRef> microtasks;
  uint32_t lastTimer = 0;

  void runMicrotasks() {
    for (size_t next = 0; next < microtasks.size(); next++) call(microtasks[next]);
    microtasks.clear();
  }
};
Bun* bun;

void installBun() {
  const auto define = [](const char* name, JSObjectCallAsFunctionCallback callback) {
    JSClassDefinition definition = kJSClassDefinitionEmpty;
    definition.callAsFunction = callback;
    const auto key = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(context, JSContextGetGlobalObject(context), key,
        JSObjectMake(context, JSClassCreate(&definition), nullptr), kJSPropertyAttributeNone, nullptr);
    JSStringRelease(key);
  };
  define("setTimeout", [](JSContextRef context, JSObjectRef, JSObjectRef, size_t, const JSValueRef arguments[], JSValueRef*) {
    bun->timers[++bun->lastTimer] = {now + JSValueToNumber(context, arguments[1], nullptr),
        JSValueToObject(context, arguments[0], nullptr)};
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

void nextFrame(Call callback) { call(global("requestAnimationFrame"), {function(std::move(callback))}); }
void promise(Call settled) { call(global("queueMicrotask"), {function(std::move(settled))}); }
void timer(double delay, Call callback) {
  call(global("setTimeout"), {function(std::move(callback)), JSValueMakeNumber(context, delay)});
}
void schedule(Call work) {
  call(property(global("nativeRuntimeScheduler"), "unstable_scheduleCallback"),
      {JSValueMakeNumber(context, 3), function(std::move(work))});
}
bool takesUpdates() {
  const auto answers = global("__peachFrameTakesUpdates");
  return JSValueIsObject(context, answers) && JSValueToNumber(context, call(answers), nullptr) != 0;
}

void note(const std::string& line) { log.push_back(line); }

// what react does with an update, as far as the loop can see. it notes who made it and whether the frame under way takes it
void update(const std::string& by, Call effects = [] {}) {
  note(by + (takesUpdates() ? " in time" : " too late"));
  schedule([by, effects = std::move(effects)] {
    note("renders " + by);
    effects();
  });
}

// a host whose display ticks when the check has it
class Host {
 public:
  explicit Host(bool fixed = false) {
    now = 1000;
    context = &engine;
    bun = &timers;
    installBun();
    peach::host::LoopHost host;
    host.user = this;
    host.displayNowMs = [] { return now; };
    host.scheduleRuntime = [](void* user, double delay) { static_cast<Host*>(user)->wake = delay; };
    host.turn = [](void* user, double) {
      if (auto delivers = std::exchange(static_cast<Host*>(user)->delivers, nullptr)) delivers();
      return true;
    };
    host.frameworkTurn = [](void* user, double) {
      if (auto dispatches = std::exchange(static_cast<Host*>(user)->dispatches, nullptr)) dispatches();
    };
    host.frame = [](void*, double) {
      note("draws");
      return peach::host::FrameResult{};
    };
    loop = peach::host::loopCreate(&engine, host, {[](uint32_t) {}, [](double, double, double) -> uint64_t { return 1; },
        [](uint32_t, uint64_t, double) {}, [](uint64_t) {}, [] {}});
    if (fixed) peach::host::loopUseFixedClock(loop, now);
  }
  ~Host() {
    peach::host::loopDestroy(loop);
    javascript::values.clear();
    log.clear();
  }

  void frame() { peach::host::loopFrame(loop, now += 16, 16); }
  void turn() {
    wake = INFINITY;
    peach::host::loopRuntimeTurn(loop);
  }

  peach::host::Loop* loop;
  // when the loop asks for its next turn, in ms
  double wake = INFINITY;
  Call delivers, dispatches;

 private:
  OpaqueJSValue object{.object = true};
  OpaqueJSContext engine{&object};
  Bun timers;
};

void rendersInTheFrame() {
  Host host;
  nextFrame([] { update("callback"); });
  host.frame();
  expect({"callback in time", "renders callback", "draws"}, "an update made in a frame callback");

  nextFrame([] { promise([] { update("promise"); }); });
  host.frame();
  expect({"promise in time", "renders promise", "draws"}, "an update made by a promise of a frame callback");

  timer(10, [] { update("timer"); });
  host.frame();
  expect({"timer in time", "renders timer", "draws"}, "an update made by a timer that was due");

  host.dispatches = [] { update("event"); };
  host.frame();
  expect({"event in time", "renders event", "draws"}, "an update made by an event the framework dispatches");

  // a host's own delivery can end in a runtime turn before the frame's callbacks
  host.delivers = [&host] { host.turn(); };
  nextFrame([] { update("callback"); });
  host.frame();
  expect({"callback in time", "renders callback", "draws"}, "a runtime turn within the host's deliveries");
}

void goesOnBeforeTheFrameIsDrawn() {
  Host host;
  nextFrame([] { update("callback", [] { promise([] { update("effect"); }); }); });
  host.frame();
  expect({"callback in time", "renders callback", "effect too late", "draws"}, "a promise that a commit settled");
  if (host.wake != 0) std::fprintf(stderr, "work that a frame leaves gets its turn after %g ms\n", host.wake), std::exit(1);
  host.turn();
  expect({"renders effect"}, "work that a frame left");
}

void givesAFrameOneTask() {
  Host host;
  nextFrame([] {
    schedule([] { note("first"); });
    schedule([] { note("second"); });
    schedule([] { note("third"); });
  });
  host.frame();
  expect({"first", "draws"}, "the tasks of a frame");
  if (host.wake != 0) std::fprintf(stderr, "the tasks a frame leaves wait %g ms\n", host.wake), std::exit(1);
  host.turn();
  expect({"second", "third"}, "the tasks that a frame left");
}

void goesOnBetweenFrames() {
  Host host;
  timer(5, [] { update("timer", [] { promise([] { note("goes on"); }); }); });
  host.turn();
  if (host.wake != 5) std::fprintf(stderr, "a timer due in 5 ms wakes the loop after %g\n", host.wake), std::exit(1);
  now += 5;
  host.turn();
  expect({"timer too late", "renders timer", "goes on"}, "a promise that a commit settled between frames");
  if (std::isfinite(host.wake)) std::fprintf(stderr, "a loop with nothing left wakes after %g ms\n", host.wake), std::exit(1);
}

// there react's turns are timers, which run before a frame's callbacks
void waitsOnAFixedClock() {
  Host host(true);
  nextFrame([] { update("callback"); });
  host.frame();
  expect({"callback too late", "draws"}, "an update made on a fixed clock");
  host.frame();
  expect({"renders callback", "draws"}, "the frame after it");
}
}  // namespace

extern "C" int bun_embed_run_entry(JSValueRef*) { return 0; }

extern "C" double bun_embed_next_timeout() {
  double next = INFINITY;
  for (const auto& [id, timer] : bun->timers) next = std::min(next, timer.first - now);
  return next;
}

extern "C" void bun_embed_tick() {
  std::vector<uint32_t> due;
  for (const auto& [id, timer] : bun->timers)
    if (timer.first <= now) due.push_back(id);
  for (const auto id : due) {
    const auto timer = bun->timers.extract(id);
    if (!timer.empty()) call(timer.mapped().second);
    bun->runMicrotasks();
  }
  bun->runMicrotasks();
}

int main() {
  rendersInTheFrame();
  goesOnBeforeTheFrameIsDrawn();
  givesAFrameOneTask();
  goesOnBetweenFrames();
  waitsOnAFixedClock();
  std::puts("react renders the updates of a frame before it is drawn");
}
