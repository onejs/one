# Android frame loop check

Run `tests/android-frame-loop/run.sh` with a JDK installed.

It refuses a `Choreographer` in `core-abi/android` outside `PeachFrameLoop`, then compiles the actual `PeachFrameLoop` over JVM stubs of `Choreographer`, `Handler` and `Looper` and runs vsyncs. A frame the core asks for has to run once, at the first vsync it is due by, and none while the activity is stopped, whatever order asks, vsyncs and stops come in; one asked for meanwhile runs once the activity is started again. The first frame, which the activity runs without a vsync, takes the place of one asked for before it.

It cannot verify that Android stops and starts the activity as it should; leave an app with an animation for the home screen and trace a device for that.
