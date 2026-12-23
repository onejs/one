#include "../../source/packages/peach-engine/core-abi/native/PeachHostLoop.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

namespace {
using peach::host::FrameResult;

constexpr double kEveryFrame = INFINITY;
constexpr double kRates[] = {24, 30, 48, 60, 80, 90, 120, 144, 165, 240};

std::string scene;

void expect(bool right, const char* what, double value, double wanted) {
  if (right) return;
  std::fprintf(stderr, "%s: %s: %.9g ms, expected %.9g\n", scene.c_str(), what, value, wanted);
  std::exit(1);
}

// to the bit
void same(double value, double wanted, const char* what) {
  expect(value == wanted || (std::isnan(value) && std::isnan(wanted)), what, value, wanted);
}

void between(double value, double least, double most, const char* what) {
  expect(value >= least - 1e-6, what, value, least);
  expect(value <= most + 1e-6, what, value, most);
}

// a display that shows a frame's picture some of its refreshes after the vsync, each a refresh after the last or later
struct Display {
  int latency = 2;
  double period = 1000.0 / 120, vsync = 1000, shown = 1000 + 2 * period;

  double lead() const { return shown - vsync; }
  void refresh(double hertz, int refreshes = 1) {
    const double before = period;
    period = 1000 / hertz;
    // a frame cannot begin sooner than its picture allows
    vsync = std::max(vsync + refreshes * std::min(before, period), shown + period - latency * period);
    shown = vsync + latency * period;
  }
  void refresh() { refresh(1000 / period); }
  void rest(double hertz, double time) {
    period = 1000 / hertz;
    vsync += time;
    shown = vsync + latency * period;
  }
};

struct App {
  peach::host::Loop* loop;
  double frameTime = 0, motion = 0, due = NAN, delay = NAN;

  App() {
    peach::host::LoopHost host;
    host.user = this;
    host.armFrame = [](void* user, double delayMs) { static_cast<App*>(user)->delay = delayMs; };
    host.frame = [](void* user, double timeMs) {
      auto& app = *static_cast<App*>(user);
      app.frameTime = timeMs;
      app.motion = peach::host::loopMotionTime(app.loop, timeMs);
      return FrameResult{0, app.due};
    };
    loop = peach::host::loopCreate(nullptr, host, {[](uint32_t) {},
        [](double, double, double) -> uint64_t { return 1; }, [](uint32_t, uint64_t, double) {}, [](uint64_t) {}, [] {}});
  }
  ~App() { peach::host::loopDestroy(loop); }

  void frame(double vsync, double shown, double next = kEveryFrame) {
    due = next;
    peach::host::loopFrame(loop, vsync, 0, shown);
  }
  void frame(const Display& display) { frame(display.vsync, display.shown); }
  // where what begins at this time begins on the motion's clock
  double begin(double time) const { return peach::host::loopMotionTime(loop, time); }
};

// what motion may still be off its vsync by: a change of the time a display takes, less a quarter of what went by since
struct Off {
  double most = 0;
  bool back = true;
  void picture(const Display& before, const Display& now) {
    const bool was = most == 0;
    most = std::max(0.0, most + std::fabs(now.lead() - before.lead()) - (now.shown - before.shown) / 4);
    back = was && most == 0;
  }
};

// motion begins after a rest at one rate, and the display goes to another at its second picture and to and fro after it
void changes(int latency, double from, double to) {
  scene = "from " + std::to_string(int(from)) + " to " + std::to_string(int(to)) + " Hz";
  Display display{latency};
  App app;
  display.rest(from, 500);
  app.frame(display);
  same(app.motion, display.vsync, "motion begins at");
  Off off;
  for (int picture = 1; picture < 360; ++picture) {
    const Display before = display;
    const double motion = app.motion;
    display.refresh((picture - 1) % 120 < 60 ? to : from);
    app.frame(display);
    const double stood = display.shown - before.shown;
    between(app.motion - motion, stood * 3 / 4, stood * 5 / 4, "motion moves by");
    off.picture(before, display);
    between(app.motion - display.vsync, -off.most, off.most, "motion stands off its vsync by");
    if (off.back) same(app.motion, display.vsync, "motion comes back to");
    same(app.frameTime, display.vsync, "the frame's own time is");
  }
}

// nothing tells this clock from the vsync's while the display keeps its rate, whatever frames the app drops
void keepsTheVsync(double hertz) {
  scene = "at " + std::to_string(int(hertz)) + " Hz";
  Display display;
  App app;
  display.rest(hertz, 500);
  for (int picture = 0; picture < 2000; ++picture, display.refresh(hertz, picture % 97 ? 1 : 1 + picture % 40)) {
    app.frame(display);
    same(app.motion, display.vsync, "motion stands at");
    for (const double after : {1.0, display.period / 2, 3 * display.period})
      same(app.begin(display.vsync + after), display.vsync + after, "what begins between two frames begins at");
  }
}

// an app opens at 120 Hz and rests, and its display goes down to 24, as a phone's does
Display rested(App& app) {
  Display display;
  app.frame(display);
  display.refresh();
  app.frame(display.vsync, display.shown, NAN);
  display.rest(24, 3000);
  return display;
}

// a transition and a timer of the same length begin as the display wakes: the transition's longest step, and how long
// after the timer it ends. by the vsync alone where the loop is not told of the pictures
struct Ending { double step, after; };
Ending ends(double length, bool told) {
  scene = "a transition of " + std::to_string(int(length)) + " ms";
  App app;
  Display display = rested(app);
  const double clock = display.vsync - 5, begun = app.begin(clock);
  Ending ending{0, 0};
  double timer = NAN;
  for (double motion = NAN;; display.refresh(120)) {
    app.frame(display.vsync, told ? display.shown : NAN);
    if (!std::isnan(motion)) ending.step = std::max(ending.step, app.motion - motion);
    motion = app.motion;
    if (std::isnan(timer) && display.vsync - clock >= length) timer = display.vsync;
    if (motion - begun >= length) return {ending.step, display.vsync - timer};
  }
}

// rows that timers begin a millisecond apart while the display wakes: none waits for its turn, or begins far on
void rows() {
  scene = "rows that begin one after the other";
  App app;
  Display display = rested(app);
  app.frame(display);
  for (int picture = 0; picture < 60; ++picture) {
    const Display before = display;
    display.refresh(120);
    double begins[200];
    int count = 0;
    for (double time = before.vsync + 1; time < display.vsync; time += 1) begins[count++] = app.begin(time);
    app.frame(display);
    for (int row = 0; row < count; ++row) {
      const double byVsync = display.vsync - (before.vsync + 1 + row), stood = display.shown - before.shown;
      between(app.motion - begins[row], 0, std::max(byVsync, stood * 5 / 4), "a row's first picture is");
    }
  }
}

// a spinner that turns for an hour over a display that changes its rate every few seconds
void spinner() {
  scene = "an hour of a spinner";
  std::mt19937 random(1);
  Display display;
  App app;
  app.frame(display);
  while (display.vsync < 3'600'000) {
    const double hertz = kRates[random() % std::size(kRates)];
    const double until = display.vsync + 1000 + random() % 9000;
    while (display.vsync < until) {
      display.refresh(hertz);
      app.frame(display);
    }
    same(app.motion, display.vsync, "a second or more after a change it stands at");
  }
}

// nobody says when a picture is shown, or it cannot be then, as in a frame Android runs because no vsync came
void wrongTimes() {
  const double times[] = {NAN, INFINITY, -INFINITY, 0, -1, 9'223'372'036'854.775807, 1.5};
  for (const double wrong : times) {
    scene = "a picture said to be shown at " + std::to_string(wrong);
    for (const int every : {1, 2, 7}) {
      Display display;
      App app;
      for (int picture = 0; picture < 200; ++picture, display.refresh()) {
        app.frame(display.vsync, picture % every ? display.shown : wrong, picture % 50 == 49 ? NAN : kEveryFrame);
        same(app.motion, display.vsync, "motion stands at");
        same(app.begin(display.vsync + 3), display.vsync + 3, "what begins after it begins at");
      }
    }
  }
}

// any display, beside a loop that is told of no picture: the frames and their delays are the same, motion never goes
// back, moves by the time its pictures stand and stays by its vsync, and nothing begins past its first frame
void anyDisplay(unsigned seed) {
  scene = "display " + std::to_string(seed);
  std::mt19937 random(seed);
  const auto any = [&](int count) { return int(random() % count); };
  const auto rate = [&](const Display& now, int often) {
    return any(often) ? 1000 / now.period : kRates[any(std::size(kRates))];
  };
  Display display{1 + any(3)};
  App told, untold;
  Off off;
  bool moving = false, known = false;
  double least = INFINITY;
  for (int frame = 0; frame < 1000; ++frame) {
    const Display before = display;
    const double motion = told.motion;
    if (moving) display.refresh(rate(display, 20), any(30) ? 1 : 1 + any(12));
    else display.rest(rate(display, 3), 1 + any(3000));
    const double begun = told.begin(before.vsync + (display.vsync - before.vsync) * (1 + any(100)) / 100);
    const bool says = any(50) > 0;
    const double next = any(40) ? kEveryFrame : any(2) ? NAN : display.vsync + 1 + any(500);
    told.frame(display.vsync, says ? display.shown : any(2) ? NAN : 0, next);
    untold.frame(display.vsync, NAN, next);

    same(untold.motion, display.vsync, "untold, motion stands at");
    same(told.frameTime, untold.frameTime, "the frame's own time is");
    same(told.delay, untold.delay, "the next frame is asked for in");
    if (frame > 0) between(told.motion, motion, INFINITY, "motion goes on from");
    if (moving && known && says) {
      const double stood = display.shown - before.shown;
      between(told.motion - motion, stood * 3 / 4, stood * 5 / 4, "motion moves by");
      off.picture(before, display);
    } else {
      off.most = std::max(moving ? off.most : 0, told.motion - display.vsync);
    }
    between(told.motion - display.vsync, -off.most, off.most, "motion stands off its vsync by");
    // but once, as the display first shows how fast it can be
    if (frame > 0 && (!says || display.lead() >= least))
      between(told.motion - begun, 0, INFINITY, "what began since the last frame is");
    if (says) least = std::min(least, display.lead());
    moving = next == kEveryFrame;
    known = says && moving;
  }
}
}  // namespace

int main() {
  for (const double from : kRates) {
    keepsTheVsync(from);
    for (const double to : kRates)
      for (const int latency : {1, 2, 3}) changes(latency, from, to);
  }
  rows();
  spinner();
  wrongTimes();
  for (unsigned seed = 0; seed < 2000; ++seed) anyDisplay(seed);

  std::puts("over each change between 24 and 240 Hz motion moves by the time its pictures stand, and is back on the vsync");
  std::puts("a transition on a display that wakes from 24 to 120 Hz:  longest step, and its end after a timer's");
  for (const double length : {150.0, 200.0, 300.0, 500.0}) {
    const auto before = ends(length, false), now = ends(length, true);
    std::printf("  %3g ms   by the vsync %5.1f ms, %4.1f ms    by its pictures %5.1f ms, %4.1f ms\n",
        length, before.step, before.after, now.step, now.after);
    between(now.step, 0, before.step / 4, "its longest step is");
    between(now.after, 0, std::max(0.0, 68 - length / 5) + 1000.0 / 120, "it ends after its timer by");
  }
}
