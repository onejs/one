# Android late frames check

Run `tests/android-late-frames/run.sh` with a JDK installed.

`LateFramesCheck.java` drives the actual `PeachFrameLoop` and `PeachDisplayLink` over small JVM stubs of Android's message queue, `Choreographer` and window, on a clock of its own. Its display takes one picture a refresh, in their order:

- frames on time follow at every refresh, and the loop asks Android for nothing more;
- after a late frame the loop passes over as many refreshes as a picture stood too long in the display's line, the display has a new picture at each of them, and the next ones are taken at their deadline;
- four late frames in a row begin as soon as each is through, and the line is measured once behind them;
- an app whose every frame is late never has its line measured and begins each frame at once;
- where the measured frame draws nothing, or the app rests or is hidden meanwhile, no refresh is passed over.

It cannot verify when a display takes a picture; record a page with a frame timeline on a device for that.
