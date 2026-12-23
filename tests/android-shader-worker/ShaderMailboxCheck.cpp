#include "../../source/packages/peach-engine/core-abi/android/PeachShaderMailbox.h"

#include <algorithm>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <unistd.h>

namespace {

struct Frame {
  int callback = 0;
  std::shared_ptr<int> window = nullptr;
};
using Mailbox = peach::android::ShaderMailbox<int, Frame, int>;

void expect(const std::string& what, const std::string& expected, const std::string& actual) {
  if (expected == actual) return;
  std::fprintf(stderr, "%s: \"%s\", expected \"%s\"\n", what.c_str(), actual.c_str(), expected.c_str());
  std::exit(1);
}

// writes down what the worker does, a frame as node:callback
struct Recorder {
  std::string done;
  bool hasTarget = true;

  int device() { return 7; }
  bool draw(int node, const Frame& frame) {
    note("draw", node, frame);
    return hasTarget;
  }
  void queue(int node, const Frame& frame) { note("queue", node, frame); }
  void remove(int node) { done += "remove " + std::to_string(node) + ". "; }
  void discard() { done += "discard. "; }

  void note(const char* what, int node, const Frame& frame) {
    done += std::string(what) + " " + std::to_string(node) + ":" + std::to_string(frame.callback) + ". ";
  }
};

void keepsItsOrder() {
  Mailbox mailbox;
  Recorder worker;
  // a preparation, so that the worker wakes where it was handed nothing
  const auto turn = [&](const char* what, const std::string& expected) {
    mailbox.prepare([](int) {});
    worker.done.clear();
    mailbox.turn(worker);
    expect(what, expected, worker.done);
  };
  constexpr double kRefresh = 8, kEarly = 4, kLate = 5;

  mailbox.submit(1, {1});
  mailbox.start(kEarly, kRefresh);
  turn("half a refresh before the next vsync, while the window draws", "");
  mailbox.present();
  turn("and once it drew", "draw 1:1. queue 1:1. ");
  mailbox.submit(1, {2});
  mailbox.start(kLate, kRefresh);
  turn("later in the refresh, while the window draws", "draw 1:2. ");
  mailbox.present();
  turn("and once it drew", "queue 1:2. ");

  mailbox.submit(1, {3});
  mailbox.start(kLate, kRefresh);
  mailbox.present();
  turn("a worker that wakes once the window drew", "draw 1:3. queue 1:3. ");
  mailbox.submit(1, {4});
  mailbox.start(kLate, kRefresh);
  turn("a frame drawn", "draw 1:4. ");
  mailbox.present();
  mailbox.submit(1, {5});
  mailbox.start(kLate, kRefresh);
  turn("a worker a callback behind", "queue 1:4. draw 1:5. ");
  mailbox.present();
  turn("and once that window drew", "queue 1:5. ");
  mailbox.submit(1, {6});
  mailbox.start(kLate, kRefresh);
  mailbox.present();
  mailbox.submit(1, {7});
  mailbox.start(kLate, kRefresh);
  turn("a frame never drawn gives way to the next", "draw 1:7. ");

  mailbox.submit(2, {8});
  mailbox.remove(2);
  turn("a view that goes while another's frame waits", "remove 2. ");
  mailbox.present();
  turn("the other's frame alone", "queue 1:7. ");
  mailbox.submit(1, {9});
  mailbox.start(kLate, kRefresh);
  turn("a frame drawn", "draw 1:9. ");
  mailbox.remove(1);
  mailbox.retire([&] { worker.done += "release. "; });
  turn("its view goes", "remove 1. release. ");
  mailbox.present();
  turn("nothing of it is left", "");

  worker.hasTarget = false;
  mailbox.submit(1, {10});
  mailbox.present();
  turn("a view without a target", "draw 1:10. ");
  worker.hasTarget = true;
  mailbox.prepare([&](int device) { worker.done += "prepare on " + std::to_string(device) + ". "; });
  mailbox.submit(1, {11});
  mailbox.start(kLate, kRefresh);
  turn("a device is ready before its frames", "prepare on 7. draw 1:11. ");
  mailbox.retire([&] { worker.done += "release. "; });
  mailbox.stop();
  worker.done.clear();
  if (mailbox.turn(worker)) expect("a stopped worker", "ends", "goes on");
  expect("the end", "discard. release. ", worker.done);
}

// a release gives android its window back
void letsGoOfAWindowBeforeItsRelease() {
  Mailbox mailbox;
  Recorder worker;
  const auto window = std::make_shared<int>();
  long holders = 0;
  const auto release = [&] { holders = window.use_count(); };
  mailbox.submit(1, {1, window});
  mailbox.start(5, 8);
  mailbox.turn(worker);
  mailbox.remove(1);
  mailbox.retire(release);
  mailbox.turn(worker);
  expect("who holds the window of a view that went", "1", std::to_string(holders));
  mailbox.submit(1, {2, window});
  mailbox.present();
  mailbox.retire(release);
  mailbox.stop();
  mailbox.turn(worker);
  expect("who holds the window of a frame a stopped worker never drew", "1", std::to_string(holders));
}

using Lengths = std::function<int(int)>;

Lengths always(int length) {
  return [length](int) { return length; };
}

Lengths random(int most) {
  return [most, seed = 1203u](int) mutable { return int(1 + (seed = uint32_t(seed * 48271ull % 2147483647)) % most); };
}

// a phone's display, main thread and shader worker, in us. a frame callback runs for the latest vsync and learns how
// long the refresh before it was, its window's draw takes the newest frame queued, and the next callback follows once
// its vsync has come. while the worker is at something the main thread goes on, and while it waits the clock jumps
class Phone {
 public:
  static constexpr int kDraw = 1200, kQueue = 100;

  Phone(Lengths refresh, Lengths callback, Lengths worker)
      : refresh_(std::move(refresh)), callback_(std::move(callback)), worker_(std::move(worker)) {}

  // how many callbacks old the frame each draw takes is, . where it finds none new
  std::string draws(int callbacks) {
    callbacks_ = callbacks;
    begin();
    for (;;) {
      while (!posted_ && next_) step();
      if (!posted_) break;
      posted_ = false;
      mailbox_.turn(*this);
    }
    if (waiting_ != callbacks) expect("the last frame", "queued", "lost");
    return shown_;
  }

  // the callbacks after which the display's next vsync came sooner than the one before
  int speedUps() const { return speedUps_; }

  int device() { return 0; }
  bool draw(int, const Frame& frame) {
    pass(worker_(frame.callback));
    return true;
  }
  void queue(int, const Frame& frame) {
    if (frame.callback > drew_) expect("frame " + std::to_string(frame.callback), "queued once its window drew", "queued before");
    pass(kQueue);
    waiting_ = frame.callback;
  }
  void remove(int) {}
  void discard() {}

 private:
  static constexpr int kSync = 300;

  void begin() {
    do {
      known_ = length_;
      vsync_ += length_;
      length_ = refresh_(++vsyncs_);
    } while (vsync_ + length_ <= now_);
    if (length_ < known_) ++speedUps_;
    ++running_;
    at(std::max(vsync_, now_) + callback_(running_), [this] {
      mailbox_.submit(1, {running_});
      mailbox_.start((now_ - vsync_) / 1000., known_ / 1000.);
      wake();
      at(now_ + kSync, [this] {
        shown_ += waiting_ ? std::to_string(running_ - std::exchange(waiting_, 0)) : ".";
        at(now_ + kDraw - kSync, [this] {
          drew_ = running_;
          mailbox_.present();
          wake();
          if (running_ < callbacks_) begin();
        });
      });
    });
  }

  // the main thread may have posted nothing, and a turn waits for something
  void wake() {
    mailbox_.prepare([](int) {});
    posted_ = true;
  }

  void at(int time, std::function<void()> next) {
    time_ = time;
    next_ = std::move(next);
  }
  void step() {
    now_ = std::max(now_, time_);
    std::exchange(next_, nullptr)();
  }
  void pass(int duration) {
    const int until = now_ + duration;
    while (next_ && time_ <= until) {
      now_ = time_;
      std::exchange(next_, nullptr)();
    }
    now_ = until;
  }

  const Lengths refresh_, callback_, worker_;
  Mailbox mailbox_;
  std::string shown_;
  std::function<void()> next_;
  int callbacks_ = 0, running_ = 0, drew_ = 0, waiting_ = 0, speedUps_ = 0;
  int now_ = 0, time_ = 0, vsync_ = 0, vsyncs_ = 0, length_ = refresh_(0), known_ = 0;
  bool posted_ = false;
};

void everyDrawTakesTheFrameBeforeIt() {
  constexpr int kQuick = Phone::kDraw - Phone::kQueue * 2;
  for (const int hertz : {24, 48, 60, 90, 120, 144, 240}) {
    const int refresh = 1'000'000 / hertz;
    const auto on = " at " + std::to_string(hertz) + " Hz";
    const Lengths everyOther = [refresh](int callback) { return callback % 2 ? refresh * 9 / 10 : 200; };
    expect("a page at rest" + on, ".11111111111", Phone(always(refresh), always(500), always(kQuick)).draws(12));
    expect("a page whose every other callback is long" + on, ".11111111111",
        Phone(always(refresh), everyOther, always(kQuick)).draws(12));
    // whatever the callbacks take, a worker as quick as the window's own draw is in time for the next one
    expect("random callbacks" + on, "." + std::string(4999, '1'),
        Phone(always(refresh), random(refresh * 8 / 5), random(kQuick)).draws(5000));
    // a slower one is late now and then, and Phone fails by itself where a frame goes out too soon or is lost
    Phone(always(refresh), random(refresh * 8 / 5), random(refresh * 4)).draws(5000);
  }
}

// a callback learns of a quicker display only at its first vsync, so the one before may misjudge what is left
void missesOneAtMostAsTheDisplaySpeedsUp() {
  constexpr int kRefreshes[] = {8333, 16667, 6944, 20833, 11111};
  const Lengths refresh = [&](int vsync) { return kRefreshes[vsync / 40 % std::size(kRefreshes)]; };
  Phone phone(refresh, random(13000), random(Phone::kDraw - Phone::kQueue * 2));
  const auto shown = phone.draws(5000);
  const auto missed = std::ranges::count(shown, '.') - 1;
  if (missed > phone.speedUps())
    expect("misses as the display changes its rate", "at most " + std::to_string(phone.speedUps()), std::to_string(missed));
}

void crossesThreads() {
  constexpr int kCallbacks = 20000;
  struct Last {
    int callback = 0;
    int device() { return 0; }
    bool draw(int, const Frame&) { return true; }
    void queue(int, const Frame& frame) { callback = frame.callback; }
    void remove(int) {}
    void discard() {}
  } last;
  Mailbox mailbox;
  std::thread worker([&] {
    while (mailbox.turn(last)) {}
  });
  for (int callback = 1; callback <= kCallbacks; ++callback) {
    mailbox.submit(1, {callback});
    mailbox.start(callback % 3, 3);
    mailbox.present();
  }
  std::promise<void> done;
  mailbox.retire([&] { done.set_value(); });
  done.get_future().wait();
  mailbox.stop();
  worker.join();
  expect("the last frame queued", std::to_string(kCallbacks), std::to_string(last.callback));
}
}

int main() {
  std::signal(SIGALRM, [](int) {
    constexpr char message[] = "the worker sleeps on what it was handed\n";
    std::ignore = write(STDERR_FILENO, message, sizeof message - 1);
    _exit(1);
  });
  alarm(20);
  keepsItsOrder();
  letsGoOfAWindowBeforeItsRelease();
  everyDrawTakesTheFrameBeforeIt();
  missesOneAtMostAsTheDisplaySpeedsUp();
  crossesThreads();
  std::puts("every window draw takes the shader frame made for the vsync before it");
}
