# Android drawn test ids check

Run `tests/android-drawn-test-ids/run.sh` with a JDK and a C++20 compiler installed, `JAVA_HOME` naming the JDK.

It compiles the actual `PeachDrawnAccessibility` over JVM stubs of Android's accessibility classes, with a small JNI library that answers for the core. A box a scroller draws and that is there for its test id alone has to be found by that id, at its place and around what it holds, while a screen reader neither stops at it nor hears it under a finger.

It cannot verify which boxes the core gives a node; read `uiautomator dump` on a device for that.
