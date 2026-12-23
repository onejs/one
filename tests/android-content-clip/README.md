# Android content clip check

Run `tests/android-content-clip/run.sh` with a JDK installed.

It compiles the actual `PeachContentClip` over JVM stubs of a `View` and a `Canvas` that keeps its clip in the window's own pixels. A bordered box has to clip its children to its padding box wherever they are scrolled, move none of them and leave the canvas as it was, and a box without a border has to clip nothing.

It cannot verify which views ask for the clip; look at a scrolled list in a bordered box on a device for that.
