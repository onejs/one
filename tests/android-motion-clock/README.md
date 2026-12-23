# Android motion clock check

Run `tests/android-motion-clock/run.sh` with a C++20 compiler and a JDK installed.

- `MotionCheck.cpp` drives the actual host loop, built without JavaScript, on a simulated display:
  - over each change between ten rates from 24 to 240 Hz, motion moves by the time its pictures stand, within a quarter of it, and is back on the vsync once four times the change went by;
  - while the display keeps its rate, motion and whatever begins between two frames stand at the vsync's time to the bit, however many frames the app drops;
  - as a display wakes from 24 to 120 Hz, a transition ends with a timer of its length or soon after it, and rows that timers begin one after the other do not wait;
  - a spinner stays on the clock for an hour, and a picture's time that is missing or cannot be changes nothing;
  - on 2,000 random displays of 1,000 frames each, a loop told of its pictures runs the same frames with the same delays as one that is not, and motion never goes back.
- `DisplayLinkCheck.java` compiles the actual `PeachDisplayLink` over small JVM stubs of Android's `Choreographer` and `Handler`.
- `FrameLoopCheck.java` drives the actual `PeachFrameLoop` on it, below Android 13 and from it on: a frame asked for has to come once, with its picture's time, and none while the window does not show or its last picture is held for a skin change.

It cannot verify when a display shows a picture; record a trace on a device for that.
